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

#include "pdfestimateworksheet.h"
#include "pdfestimateworksheetdialog.h"
#include "pdfaccountingexport.h"
#include "pdfaccountingexportdialog.h"
#include "pdfmarkupslistwidget.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"

#include <QtTest>
#include <QBuffer>
#include <QLabel>
#include <QComboBox>
#include <QDateEdit>
#include <QSettings>
#include <QTreeView>
#include <QLineEdit>
#include <QTextEdit>
#include <QCheckBox>
#include <QPushButton>
#include <QTableWidget>
#include <QDoubleSpinBox>
#include <QTemporaryDir>
#include <QStandardItemModel>
#include <QXmlStreamReader>
#include <QRegularExpression>

#include <map>

#include <zlib.h>

using namespace pdf;

/// Tests of the estimate worksheet of a job (PDFEstimateWorksheet, PDFEstimateWorksheetDialog)
class EstimateWorksheetTest : public QObject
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
    void json();
    void noChanges();
    void overrides();
    void laborFollowsItem();
    void extraLinesAndMarkups();
    void alternates();
    void grouping();
    void documentStorage();
    void xlsxWorkbook();
    void proposal();
    void dialogEdits();
    void dialogRatesJobAlternates();
    void markupsListWidget();
    void accountingLines();
    void accountingFiles();
    void accountingDialog();
    void dialogTaxRateOfLibrary();
    void dialogAlternateNames();
    void dialogNumbersOfOtherLocales();
    void accountingRatesOfLongRuns();
    void accountingTexts();
    void accountingCentsOfParts();

private:
    /// Library: fixture, pole, labor, conduit, wire, trencher; assemblies A1 (count) and Trench (per foot)
    static PDFEstimateLibrary createLibrary();

    /// Estimate of 4 x A1 and 100 ft of Trench
    static PDFEstimate createEstimate(const PDFEstimateLibrary& library);

    /// Index of the row of the result with the description (-1 if there is none)
    static int findRow(const PDFWorksheetResult& result, const QString& description);

    /// Reads the files of a ZIP archive (stored or deflated)
    static std::map<QString, QByteArray> readZipArchive(const QByteArray& archive);

    /// Reads the cells of a worksheet: reference (A1) -> value / formula ("=F4*H4")
    static std::map<QString, QString> readSheet(const QByteArray& sheet, std::map<QString, QString>* cachedValues = nullptr);

    static PDFDocument writeAndRead(const PDFDocument& document);

    /// Worksheet with markups, tax, contingency, bond, an accepted alternate and an accepted deduct alternate
    static PDFWorksheetResult createAccountingResult(PDFWorksheetJob* job);

    /// Worksheet of long runs (quantities with decimals, small unit costs), markups and an accepted deduct alternate
    static PDFWorksheetResult createLongRunsResult();

    /// Reads a comma separated table (quoted fields)
    static std::vector<QStringList> readCsv(const QByteArray& data);

    QTemporaryDir m_temporaryDirectory;
};

void EstimateWorksheetTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    QLocale::setDefault(QLocale::c());

    // Remembered settings of the dialogs in a file of the test (the registry of Windows needs an organization)
    QCoreApplication::setOrganizationName("PDF4QT-Tests");
    QCoreApplication::setApplicationName("EstimateWorksheet");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_temporaryDirectory.path());
}

PDFEstimateLibrary EstimateWorksheetTest::createLibrary()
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

PDFEstimate EstimateWorksheetTest::createEstimate(const PDFEstimateLibrary& library)
{
    PDFMarkupsSummaryItem count;
    count.label = "A1";
    count.kind = PDFMarkupKind::Count;
    count.count = 4;

    PDFMarkupsSummaryItem length;
    length.label = "Trench";
    length.kind = PDFMarkupKind::Length;
    length.count = 1;
    length.length = 100.0;
    length.lengthUnit = "ft";
    length.hasLength = true;

    PDFMarkupsSummaryItem cloud;
    cloud.label = "Revision";
    cloud.kind = PDFMarkupKind::Count;
    cloud.count = 2;

    return PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ count, length, cloud });
}

int EstimateWorksheetTest::findRow(const PDFWorksheetResult& result, const QString& description)
{
    for (size_t i = 0; i < result.rows.size(); ++i)
    {
        if (result.rows[i].description == description)
        {
            return int(i);
        }
    }
    return -1;
}

PDFDocument EstimateWorksheetTest::writeAndRead(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QBuffer::ReadWrite);
    PDFDocumentWriter writer(nullptr);
    const PDFOperationResult result = writer.write(&buffer, &document);
    if (!result)
    {
        return PDFDocument();
    }
    buffer.close();

    PDFDocumentReader reader(nullptr, [](bool*) { return QString(); }, true, false);
    return reader.readFromBuffer(buffer.data());
}

std::map<QString, QByteArray> EstimateWorksheetTest::readZipArchive(const QByteArray& archive)
{
    std::map<QString, QByteArray> files;

    auto readUInt16 = [&archive](qsizetype offset) -> quint32
    {
        return quint32(quint8(archive[offset])) | (quint32(quint8(archive[offset + 1])) << 8);
    };
    auto readUInt32 = [&readUInt16](qsizetype offset) -> quint32
    {
        return readUInt16(offset) | (readUInt16(offset + 2) << 16);
    };

    if (archive.size() < 22 || readUInt32(archive.size() - 22) != 0x06054b50)
    {
        return files;
    }

    const qsizetype endOffset = archive.size() - 22;
    const quint32 count = readUInt16(endOffset + 10);
    qsizetype offset = qsizetype(readUInt32(endOffset + 16));

    for (quint32 i = 0; i < count; ++i)
    {
        if (readUInt32(offset) != 0x02014b50)
        {
            return { };
        }

        const quint32 method = readUInt16(offset + 10);
        const quint32 crc = readUInt32(offset + 16);
        const quint32 compressedSize = readUInt32(offset + 20);
        const quint32 size = readUInt32(offset + 24);
        const quint32 nameLength = readUInt16(offset + 28);
        const quint32 extraLength = readUInt16(offset + 30);
        const quint32 commentLength = readUInt16(offset + 32);
        const qsizetype localOffset = qsizetype(readUInt32(offset + 42));
        const QString name = QString::fromUtf8(archive.mid(offset + 46, nameLength));
        offset += 46 + nameLength + extraLength + commentLength;

        const qsizetype dataOffset = localOffset + 30 + readUInt16(localOffset + 26) + readUInt16(localOffset + 28);
        const QByteArray storedData = archive.mid(dataOffset, compressedSize);

        QByteArray data;
        if (method == 0)
        {
            data = storedData;
        }
        else if (method == 8)
        {
            data.resize(size);
            z_stream stream = { };
            if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)
            {
                return { };
            }
            stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(storedData.constData()));
            stream.avail_in = uInt(storedData.size());
            stream.next_out = reinterpret_cast<Bytef*>(data.data());
            stream.avail_out = uInt(data.size());
            const int result = inflate(&stream, Z_FINISH);
            inflateEnd(&stream);
            if (result != Z_STREAM_END)
            {
                return { };
            }
        }

        if (quint32(crc32(crc32(0L, Z_NULL, 0), reinterpret_cast<const Bytef*>(data.constData()), uInt(data.size()))) != crc)
        {
            return { };
        }

        files[name] = data;
    }

    return files;
}

std::map<QString, QString> EstimateWorksheetTest::readSheet(const QByteArray& sheet, std::map<QString, QString>* cachedValues)
{
    std::map<QString, QString> cells;
    QXmlStreamReader reader(sheet);
    QString reference;
    QString type;

    while (!reader.atEnd())
    {
        reader.readNext();
        if (reader.isStartElement())
        {
            if (reader.name() == QLatin1String("c"))
            {
                reference = reader.attributes().value("r").toString();
                type = reader.attributes().value("t").toString();
            }
            else if (reader.name() == QLatin1String("f"))
            {
                cells[reference] = QStringLiteral("=") + reader.readElementText();
            }
            else if (reader.name() == QLatin1String("v"))
            {
                const QString value = reader.readElementText();
                if (!cells.count(reference))
                {
                    cells[reference] = value;
                }
                if (cachedValues)
                {
                    (*cachedValues)[reference] = value;
                }
            }
            else if (reader.name() == QLatin1String("t") && type == QLatin1String("inlineStr"))
            {
                cells[reference] = reader.readElementText();
            }
        }
    }

    if (reader.hasError())
    {
        return { };
    }

    return cells;
}

void EstimateWorksheetTest::json()
{
    PDFEstimateWorksheet worksheet;
    QVERIFY(worksheet.isEmpty());

    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "permit", "Electrical permit", PDFCostCategory::Other, 1.0, "ls", 450.0, "Phase 1", "Lot 2", QString(), "City fee" });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "lift", "Lift rental", PDFCostCategory::Equipment, 3.0, "day", 275.0, QString(), QString(), "alt1", QString() });
    PDFWorksheetOverride quantity;
    quantity.key = "|A1|a1|pole";
    quantity.quantity = 5.0;
    quantity.phase = "Phase 2";
    worksheet.overrides.push_back(quantity);
    PDFWorksheetOverride price;
    price.key = "|A1|a1|fixture";
    price.unitCost = 700.0;
    price.excluded = true;
    price.note = "Owner furnished";
    worksheet.overrides.push_back(price);
    worksheet.alternates.push_back(PDFWorksheetAlternate{ "alt1", "LED upgrade", false, true });
    worksheet.alternates.push_back(PDFWorksheetAlternate{ "alt2", "No restoration", true, false });
    worksheet.job.projectName = "Devon Park";
    worksheet.job.client = "Acme Builders";
    worksheet.job.exclusions = "Bonds\nPermits";
    worksheet.job.validityDays = 45;
    worksheet.job.itemizedProposal = true;
    worksheet.materialTaxPercent = 6.0;
    worksheet.categoryMarkupPercents[size_t(PDFCostCategory::Labor)] = 20.0;
    worksheet.contingencyPercent = 5.0;
    worksheet.bondPercent = 1.5;
    QVERIFY(!worksheet.isEmpty());

    bool ok = false;
    const PDFEstimateWorksheet readWorksheet = PDFEstimateWorksheet::fromJson(worksheet.toJson(), &ok);
    QVERIFY(ok);
    QVERIFY(readWorksheet == worksheet);
    QVERIFY(std::isnan(readWorksheet.overheadProfitPercent));
    QVERIFY(std::isnan(readWorksheet.overrides[0].unitCost));

    // Invalid data, duplicate and empty entries
    PDFEstimateWorksheet::fromJson("not json", &ok);
    QVERIFY(!ok);
    const PDFEstimateWorksheet cleaned = PDFEstimateWorksheet::fromJson(R"({"overrides":[{"key":"a","quantity":2},{"key":"a","quantity":3},{"key":"b"},{"quantity":1}],
                                                                          "extraLines":[{"id":"x","description":"One"},{"id":"x","description":"Two"}],
                                                                          "alternates":[{"id":"q","name":"Q"},{"name":"No id"}]})", &ok);
    QVERIFY(ok);
    QCOMPARE(cleaned.overrides.size(), size_t(1));
    QCOMPARE(cleaned.overrides[0].quantity, 2.0);
    QCOMPARE(cleaned.extraLines.size(), size_t(2));
    QVERIFY(cleaned.extraLines[0].id != cleaned.extraLines[1].id);
    QCOMPARE(cleaned.alternates.size(), size_t(1));
}

void EstimateWorksheetTest::noChanges()
{
    PDFEstimateLibrary library = createLibrary();
    library.materialTaxPercent = 6.0;
    library.markupPercent = 10.0;
    const PDFEstimate estimate = createEstimate(library);

    // Without changes the worksheet is the estimate
    const PDFWorksheetResult result = PDFEstimateWorksheet().calculate(estimate);
    QCOMPARE(result.rows.size(), estimate.lines.size());
    QCOMPARE(result.materialTaxPercent, 6.0);
    QCOMPARE(result.overheadProfitPercent, 10.0);
    QVERIFY(qFuzzyCompare(result.base.cost, estimate.subtotal));
    QVERIFY(qFuzzyCompare(result.base.tax, estimate.tax));
    QVERIFY(qFuzzyCompare(result.base.overheadProfit, estimate.markup));
    QVERIFY(qFuzzyCompare(result.base.total, estimate.total));
    QVERIFY(qFuzzyCompare(result.total, estimate.total));
    QCOMPARE(result.unpricedCount, 1);
    QVERIFY(qFuzzyCompare(result.base.laborHours, 12.0));
    QVERIFY(result.staleOverrides.isEmpty());

    // Keys are unique
    std::set<QString> keys;
    for (const PDFWorksheetRow& row : result.rows)
    {
        QVERIFY(keys.insert(row.key).second);
    }
}

void EstimateWorksheetTest::overrides()
{
    const PDFEstimateLibrary library = createLibrary();
    const PDFEstimate estimate = createEstimate(library);
    PDFEstimateWorksheet worksheet;
    const PDFWorksheetResult original = worksheet.calculate(estimate);
    QVERIFY(qFuzzyCompare(original.base.total, 2600.0 + 3600.0 + 1200.0 + 150.0 + 75.0 + 200.0));

    const int pole = findRow(original, "Pole, 20 ft");
    const int fixture = findRow(original, "LED area light");
    const int trencher = findRow(original, "Trencher");
    const int revision = findRow(original, "Revision");
    QVERIFY(pole >= 0 && fixture >= 0 && trencher >= 0 && revision >= 0);
    QVERIFY(!original.rows[revision].priced);

    worksheet.getOverride(original.rows[pole].key).quantity = 5.0;
    worksheet.getOverride(original.rows[fixture].key).unitCost = 700.0;
    worksheet.getOverride(original.rows[trencher].key).excluded = true;
    worksheet.getOverride(original.rows[revision].key).excluded = true;
    worksheet.getOverride("gone|A9|a9|fixture").quantity = 3.0;

    const PDFWorksheetResult result = worksheet.calculate(estimate);
    QVERIFY(result.rows[pole].quantityOverridden);
    QCOMPARE(result.rows[pole].takeoffQuantity, 4.0);
    QCOMPARE(result.rows[pole].total, 4500.0);
    QVERIFY(result.rows[fixture].unitCostOverridden);
    QCOMPARE(result.rows[fixture].libraryUnitCost, 650.0);
    QCOMPARE(result.rows[fixture].total, 2800.0);
    QVERIFY(result.rows[trencher].excluded);
    QVERIFY(!result.rows[trencher].isInBid());
    QCOMPARE(result.unpricedCount, 0);
    QVERIFY(qFuzzyCompare(result.base.total, original.base.total + 900.0 + 200.0 - 200.0));
    QCOMPARE(result.staleOverrides, QStringList() << "gone|A9|a9|fixture");

    worksheet.removeOverrides(result.staleOverrides);
    QVERIFY(worksheet.calculate(estimate).staleOverrides.isEmpty());

    // Empty overrides are removed
    worksheet.getOverride(original.rows[pole].key).quantity = qQNaN();
    worksheet.removeEmptyOverrides();
    QCOMPARE(worksheet.overrides.size(), size_t(3));
}

void EstimateWorksheetTest::laborFollowsItem()
{
    PDFEstimateLibrary library = createLibrary();
    library.crews = { PDFLaborCrew{ "crew", "Lighting crew", 80.0 } };
    library.items[0].laborHours = 2.0;   // fixture: 2 hours each
    const PDFEstimate estimate = createEstimate(library);

    PDFEstimateWorksheet worksheet;
    const PDFWorksheetResult original = worksheet.calculate(estimate);
    const int fixture = findRow(original, "LED area light");
    QVERIFY(fixture >= 0);
    const PDFWorksheetRow& laborRow = original.rows[fixture + 1];
    QCOMPARE(laborRow.description, QString("Lighting crew"));
    QCOMPARE(laborRow.quantity, 8.0);
    QVERIFY(laborRow.key.startsWith(original.rows[fixture].key));

    // More fixtures in this job - more hours of the crew
    worksheet.getOverride(original.rows[fixture].key).quantity = 6.0;
    PDFWorksheetResult result = worksheet.calculate(estimate);
    QCOMPARE(result.rows[fixture + 1].quantity, 12.0);
    QCOMPARE(result.rows[fixture + 1].laborHours, 12.0);
    QCOMPARE(result.rows[fixture + 1].total, 960.0);
    QVERIFY(qFuzzyCompare(result.base.laborHours, 12.0 + 12.0));

    // Hours of the crew typed in the worksheet win
    worksheet.getOverride(original.rows[fixture + 1].key).quantity = 10.0;
    result = worksheet.calculate(estimate);
    QCOMPARE(result.rows[fixture + 1].quantity, 10.0);
    QCOMPARE(result.rows[fixture + 1].laborHours, 10.0);
}

void EstimateWorksheetTest::extraLinesAndMarkups()
{
    PDFEstimateLibrary library = createLibrary();
    library.materialTaxPercent = 6.0;
    library.markupPercent = 10.0;
    const PDFEstimate estimate = createEstimate(library);

    PDFEstimateWorksheet worksheet;
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "permit", "Electrical permit", PDFCostCategory::Other, 1.0, "ls", 500.0, QString(), QString(), QString(), QString() });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "lift", "Lift rental", PDFCostCategory::Equipment, 3.0, "day", 250.0, QString(), QString(), QString(), QString() });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "testing", "Testing", PDFCostCategory::Labor, 8.0, "hr", 90.0, QString(), QString(), QString(), QString() });
    worksheet.categoryMarkupPercents[size_t(PDFCostCategory::Material)] = 10.0;
    worksheet.categoryMarkupPercents[size_t(PDFCostCategory::Labor)] = 20.0;
    worksheet.materialTaxPercent = 5.0;
    worksheet.overheadProfitPercent = 12.0;
    worksheet.contingencyPercent = 5.0;
    worksheet.bondPercent = 2.0;

    const PDFWorksheetResult result = worksheet.calculate(estimate);
    QCOMPARE(result.rows.size(), estimate.lines.size() + 3);
    const PDFWorksheetRow& testing = result.rows.back();
    QVERIFY(testing.isExtraLine());
    QCOMPARE(testing.total, 720.0);
    QCOMPARE(testing.laborHours, 8.0);

    const PDFReal material = 2600.0 + 3600.0 + 150.0 + 75.0;
    const PDFReal labor = 1200.0 + 720.0;
    const PDFReal equipment = 200.0 + 750.0;
    const PDFReal other = 500.0;
    QVERIFY(qFuzzyCompare(result.base.categoryCosts[size_t(PDFCostCategory::Material)], material));
    QVERIFY(qFuzzyCompare(result.base.categoryCosts[size_t(PDFCostCategory::Labor)], labor));
    QVERIFY(qFuzzyCompare(result.base.categoryCosts[size_t(PDFCostCategory::Equipment)], equipment));
    QVERIFY(qFuzzyCompare(result.base.categoryCosts[size_t(PDFCostCategory::Other)], other));

    const PDFReal cost = material + labor + equipment + other;
    const PDFReal categoryMarkup = material * 0.10 + labor * 0.20;
    const PDFReal tax = material * 0.05;
    const PDFReal subtotal = cost + categoryMarkup + tax;
    const PDFReal overhead = subtotal * 0.12;
    const PDFReal contingency = (subtotal + overhead) * 0.05;
    const PDFReal bond = (subtotal + overhead + contingency) * 0.02;
    QVERIFY(qFuzzyCompare(result.base.cost, cost));
    QVERIFY(qFuzzyCompare(result.base.categoryMarkup, categoryMarkup));
    QVERIFY(qFuzzyCompare(result.base.tax, tax));
    QVERIFY(qFuzzyCompare(result.base.overheadProfit, overhead));
    QVERIFY(qFuzzyCompare(result.base.contingency, contingency));
    QVERIFY(qFuzzyCompare(result.base.bond, bond));
    QVERIFY(qFuzzyCompare(result.base.total, subtotal + overhead + contingency + bond));
    QVERIFY(qFuzzyCompare(result.base.laborHours, 12.0 + 8.0));

    // Summary table lists the markups and the base bid
    const std::vector<QStringList> summary = PDFEstimateWorksheet::createSummaryTable(result);
    auto findLabel = [&summary](const QString& prefix)
    {
        return std::any_of(summary.cbegin(), summary.cend(), [&prefix](const QStringList& row) { return row.value(0).startsWith(prefix); });
    };
    QVERIFY(findLabel("Markup on Labor (20 %)"));
    QVERIFY(findLabel("Contingency (5 %)"));
    QVERIFY(findLabel("Bond (2 %)"));
    QVERIFY(findLabel("Base Bid"));
    QVERIFY(!findLabel("Total with Accepted Alternates"));

    // Rows table
    const std::vector<QStringList> table = PDFEstimateWorksheet::createTable(result);
    QCOMPARE(table.size(), result.rows.size() + 1);
    QCOMPARE(table.back().value(0), QString("Testing"));
}

void EstimateWorksheetTest::alternates()
{
    const PDFEstimateLibrary library = createLibrary();
    const PDFEstimate estimate = createEstimate(library);

    PDFEstimateWorksheet worksheet;
    worksheet.alternates.push_back(PDFWorksheetAlternate{ "led", "LED upgrade", false, true });
    worksheet.alternates.push_back(PDFWorksheetAlternate{ "rest", "Owner restoration", true, false });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "upgrade", "Upgrade kits", PDFCostCategory::Material, 4.0, "ea", 250.0, QString(), QString(), "led", QString() });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "ghost", "Line of a removed alternate", PDFCostCategory::Other, 1.0, "ls", 10.0, QString(), QString(), "missing", QString() });
    worksheet.categoryMarkupPercents[size_t(PDFCostCategory::Material)] = 10.0;

    const PDFWorksheetResult original = worksheet.calculate(estimate);
    const int trencher = findRow(original, "Trencher");
    worksheet.getOverride(original.rows[trencher].key).alternateId = "rest";

    PDFWorksheetResult result = worksheet.calculate(estimate);
    QCOMPARE(result.alternates.size(), size_t(2));
    QCOMPARE(result.rows[trencher].alternateId, QString("rest"));
    QVERIFY(result.rows.back().alternateId.isEmpty());   // unknown alternate = base bid

    // Base bid: everything but the trencher and the upgrade kits
    const PDFReal material = 2600.0 + 3600.0 + 150.0 + 75.0;
    const PDFReal base = material * 1.1 + 1200.0 + 10.0;
    QVERIFY(qFuzzyCompare(result.base.total, base));
    QVERIFY(qFuzzyCompare(result.alternates[0].amount, 1000.0 * 1.1));
    QVERIFY(qFuzzyCompare(result.alternates[1].amount, -200.0));
    QVERIFY(qFuzzyCompare(result.acceptedAlternates, 1100.0));
    QVERIFY(qFuzzyCompare(result.total, base + 1100.0));

    // Accepted deduct alternate
    worksheet.alternates[1].accepted = true;
    result = worksheet.calculate(estimate);
    QVERIFY(qFuzzyCompare(result.total, base + 1100.0 - 200.0));

    const std::vector<QStringList> summary = PDFEstimateWorksheet::createSummaryTable(result);
    QVERIFY(std::any_of(summary.cbegin(), summary.cend(), [](const QStringList& row) { return row.value(0) == "Deduct Alternate: Owner restoration (accepted)"; }));
    QVERIFY(std::any_of(summary.cbegin(), summary.cend(), [](const QStringList& row) { return row.value(0) == "Total with Accepted Alternates"; }));

    // Removed alternate - its lines go back to the base bid
    worksheet.removeAlternate("rest");
    QVERIFY(!worksheet.findOverride(original.rows[trencher].key));
    result = worksheet.calculate(estimate);
    QVERIFY(qFuzzyCompare(result.base.total, base + 200.0));
}

void EstimateWorksheetTest::grouping()
{
    const PDFEstimateLibrary library = createLibrary();
    const PDFEstimate estimate = createEstimate(library);
    PDFEstimateWorksheet worksheet;
    worksheet.alternates.push_back(PDFWorksheetAlternate{ "led", "LED upgrade", false, false });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "permit", "Permit", PDFCostCategory::Other, 1.0, "ls", 100.0, "Phase 1", QString(), "led", QString() });
    const PDFWorksheetResult result = worksheet.calculate(estimate);

    const PDFWorksheetRow& fixture = result.rows[findRow(result, "LED area light")];
    const PDFWorksheetRow& permit = result.rows.back();
    QCOMPARE(PDFEstimateWorksheet::getGroupName(result, fixture, PDFWorksheetGrouping::Item), QString("A1"));
    QCOMPARE(PDFEstimateWorksheet::getGroupName(result, permit, PDFWorksheetGrouping::Item), QString("Additional Lines"));
    QCOMPARE(PDFEstimateWorksheet::getGroupName(result, fixture, PDFWorksheetGrouping::Phase), QString("(No phase)"));
    QCOMPARE(PDFEstimateWorksheet::getGroupName(result, permit, PDFWorksheetGrouping::Phase), QString("Phase 1"));
    QCOMPARE(PDFEstimateWorksheet::getGroupName(result, fixture, PDFWorksheetGrouping::Category), QString("Material"));
    QCOMPARE(PDFEstimateWorksheet::getGroupName(result, fixture, PDFWorksheetGrouping::Space), QString("(No space)"));
    QCOMPARE(PDFEstimateWorksheet::getGroupName(result, fixture, PDFWorksheetGrouping::Alternate), QString("Base Bid"));
    QCOMPARE(PDFEstimateWorksheet::getGroupName(result, permit, PDFWorksheetGrouping::Alternate), QString("LED upgrade"));
}

void EstimateWorksheetTest::documentStorage()
{
    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 612, 792));
    PDFDocument document = builder.build();
    QVERIFY(PDFEstimateWorksheet::load(&document).isEmpty());
    QVERIFY(PDFEstimateWorksheet::load(nullptr).isEmpty());

    PDFEstimateWorksheet worksheet;
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "permit", "Électrical permit", PDFCostCategory::Other, 1.0, "ls", 450.0, QString(), QString(), QString(), QString() });
    worksheet.job.projectName = "Millersville";
    worksheet.bondPercent = 1.0;

    PDFDocumentBuilder writer(&document);
    PDFEstimateWorksheet::store(&writer, worksheet);
    document = writeAndRead(writer.build());
    QVERIFY(document.getCatalog()->getPageCount() == 1);
    QVERIFY(PDFEstimateWorksheet::load(&document) == worksheet);

    // Stored again in the same stream
    worksheet.bondPercent = 2.0;
    PDFDocumentBuilder rewriter(&document);
    PDFEstimateWorksheet::store(&rewriter, worksheet);
    document = writeAndRead(rewriter.build());
    QCOMPARE(PDFEstimateWorksheet::load(&document).bondPercent, 2.0);

    // Empty worksheet removes the entry
    PDFDocumentBuilder remover(&document);
    PDFEstimateWorksheet::store(&remover, PDFEstimateWorksheet());
    document = writeAndRead(remover.build());
    QVERIFY(PDFEstimateWorksheet::load(&document).isEmpty());
    const PDFObjectStorage& storage = document.getStorage();
    const PDFDictionary* trailer = storage.getDictionaryFromObject(storage.getTrailerDictionary());
    const PDFDictionary* catalog = storage.getDictionaryFromObject(trailer->get("Root"));
    QVERIFY(!catalog->hasKey(PDFEstimateWorksheet::WORKSHEET_KEY));
}

void EstimateWorksheetTest::xlsxWorkbook()
{
    PDFEstimateLibrary library = createLibrary();
    library.materialTaxPercent = 6.0;
    library.markupPercent = 10.0;
    const PDFEstimate estimate = createEstimate(library);

    PDFEstimateWorksheet worksheet;
    worksheet.alternates.push_back(PDFWorksheetAlternate{ "led", "LED upgrade", false, true });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "upgrade", "Upgrade kits", PDFCostCategory::Material, 4.0, "ea", 250.0, QString(), QString(), "led", QString() });
    worksheet.bondPercent = 2.0;
    worksheet.job.projectName = "Devon Park";
    const PDFWorksheetResult result = worksheet.calculate(estimate);

    const std::map<QString, QByteArray> files = readZipArchive(PDFEstimateWorksheet::createXlsx(result, worksheet.job, true));
    QVERIFY(files.count("xl/worksheets/sheet1.xml"));
    QVERIFY(files.count("xl/worksheets/sheet2.xml"));
    QVERIFY(files.at("xl/workbook.xml").contains("Worksheet"));
    QVERIFY(files.at("xl/workbook.xml").contains("Bid Summary"));

    // Lines in the bid (the unpriced line is not there)
    const std::map<QString, QString> lines = readSheet(files.at("xl/worksheets/sheet1.xml"));
    QCOMPARE(lines.at("A2"), QString("LED area light"));
    QCOMPARE(lines.at("G2"), QString("=D2*F2"));
    QCOMPARE(lines.at("J2"), QString("Base Bid"));
    const int lineCount = int(result.rows.size()) - 1;
    QCOMPARE(lines.at(QString("A%1").arg(lineCount + 1)), QString("Upgrade kits"));
    QCOMPARE(lines.at(QString("J%1").arg(lineCount + 1)), QString("LED upgrade"));
    QVERIFY(!lines.count(QString("A%1").arg(lineCount + 2)));

    // Summary: formulas over the lines, cached values of the totals
    std::map<QString, QString> cached;
    const std::map<QString, QString> summary = readSheet(files.at("xl/worksheets/sheet2.xml"), &cached);
    QCOMPARE(summary.at("A1"), QString("Bid Summary - Devon Park"));
    bool hasSumifs = false;
    QString totalCell;
    for (const auto& [reference, value] : summary)
    {
        hasSumifs = hasSumifs || value.startsWith("=SUMIFS('Worksheet'!$G$2:$G$");
        if (value == "Bid Total (base bid and accepted alternates)")
        {
            totalCell = "C" + reference.mid(1);
        }
    }
    QVERIFY(hasSumifs);
    QVERIFY(!totalCell.isEmpty());
    QVERIFY(summary.at(totalCell).startsWith("=C"));
    QVERIFY(summary.at(totalCell).contains("+C"));
    QVERIFY(qAbs(cached.at(totalCell).toDouble() - result.total) < 0.01);

    const QString fileName = m_temporaryDirectory.filePath("worksheet.xlsx");
    QString errorMessage;
    QVERIFY(PDFEstimateWorksheet::writeXlsx(fileName, result, worksheet.job, &errorMessage));
    QVERIFY(QFileInfo(fileName).size() > 0);
    QVERIFY(!PDFEstimateWorksheet::writeXlsx(m_temporaryDirectory.filePath("missing/dir/worksheet.xlsx"), result, worksheet.job, &errorMessage));
    QVERIFY(!errorMessage.isEmpty());
}

void EstimateWorksheetTest::proposal()
{
    const PDFEstimateLibrary library = createLibrary();
    const PDFEstimate estimate = createEstimate(library);
    PDFEstimateWorksheet worksheet;
    worksheet.alternates.push_back(PDFWorksheetAlternate{ "rest", "Owner restoration", true, false });
    worksheet.job.projectName = "Devon Park";
    worksheet.job.client = "Acme <Builders>";
    worksheet.job.company = "Site Lighting LLC";
    worksheet.job.scope = "Site lighting per sheets E1-E3.";
    worksheet.job.inclusions = "Poles and bases\n\nFixtures";
    worksheet.job.exclusions = "Bonds";
    worksheet.job.itemizedProposal = true;
    const PDFWorksheetResult result = worksheet.calculate(estimate);

    const QString html = PDFEstimateWorksheet::createProposalHtml(result, worksheet.job, QDate(2026, 12, 15));
    QVERIFY(html.contains("Proposal - Devon Park"));
    QVERIFY(html.contains("Acme &lt;Builders&gt;"));
    QVERIFY(html.contains("<li>Poles and bases</li><li>Fixtures</li>"));
    QVERIFY(html.contains("<li>Bonds</li>"));
    QVERIFY(html.contains("Owner restoration (deduct)"));
    QVERIFY(html.contains(PDFEstimator::formatCurrency(result.base.total)));
    QVERIFY(html.contains("Material"));
    QVERIFY(html.contains("valid for 30 days"));

    const QString fileName = m_temporaryDirectory.filePath("proposal.pdf");
    QString errorMessage;
    QVERIFY2(PDFEstimateWorksheet::writeProposal(fileName, result, worksheet.job, QDate(2026, 12, 15), &errorMessage), qPrintable(errorMessage));

    PDFDocumentReader reader(nullptr, [](bool*) { return QString(); }, true, false);
    const PDFDocument document = reader.readFromFile(fileName);
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);
    QVERIFY(document.getCatalog()->getPageCount() >= 1);
    QCOMPARE(document.getInfo()->title, QString("Proposal - Devon Park"));

    QVERIFY(!PDFEstimateWorksheet::writeProposal(m_temporaryDirectory.filePath("missing/dir/proposal.pdf"), result, worksheet.job, QDate(2026, 12, 15), &errorMessage));
}

void EstimateWorksheetTest::dialogEdits()
{
    const PDFEstimateLibrary library = createLibrary();
    const PDFEstimate estimate = createEstimate(library);
    pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, PDFEstimateWorksheet(), library, nullptr);
    QStandardItemModel* model = dialog.getModel();

    // Groups of the takeoff items: A1, Trench, Revision (not priced)
    QCOMPARE(model->rowCount(), 3);
    QVERIFY(model->item(0, 0)->text().startsWith("A1"));
    QCOMPARE(model->item(0, 0)->rowCount(), 3);
    QVERIFY(qFuzzyCompare(dialog.getResult().base.total, estimate.total));

    // Quantity typed into the cell
    const int pole = findRow(dialog.getResult(), "Pole, 20 ft");
    QStandardItem* quantityItem = model->itemFromIndex(dialog.findIndex(pole, pdfviewer::PDFEstimateWorksheetDialog::QuantityColumn));
    QVERIFY(quantityItem && quantityItem->isEditable());
    quantityItem->setText("6");
    QTRY_VERIFY(dialog.getResult().rows[pole].quantityOverridden);
    QCOMPARE(dialog.getResult().rows[pole].quantity, 6.0);
    QCOMPARE(dialog.getWorksheet().overrides.size(), size_t(1));

    // Unit cost with a currency sign
    QStandardItem* costItem = model->itemFromIndex(dialog.findIndex(pole, pdfviewer::PDFEstimateWorksheetDialog::UnitCostColumn));
    costItem->setText("$1,000.00");
    QTRY_COMPARE(dialog.getResult().rows[pole].unitCost, 1000.0);

    // Invalid text is refused
    costItem = model->itemFromIndex(dialog.findIndex(pole, pdfviewer::PDFEstimateWorksheetDialog::UnitCostColumn));
    costItem->setText("abc");
    QTest::qWait(10);
    QCOMPARE(dialog.getResult().rows[pole].unitCost, 1000.0);

    // Back to the takeoff quantity: the change is gone
    dialog.setQuantity(pole, 4.0);
    QVERIFY(!dialog.getResult().rows[pole].quantityOverridden);
    dialog.resetRow(pole);
    QVERIFY(dialog.getWorksheet().overrides.empty());

    // Unchecked line is left out of the bid
    const int trencher = findRow(dialog.getResult(), "Trencher");
    QStandardItem* checkItem = model->itemFromIndex(dialog.findIndex(trencher, pdfviewer::PDFEstimateWorksheetDialog::DescriptionColumn));
    QVERIFY(checkItem->isCheckable());
    checkItem->setCheckState(Qt::Unchecked);
    QTRY_VERIFY(dialog.getResult().rows[trencher].excluded);
    QVERIFY(qFuzzyCompare(dialog.getResult().base.total, estimate.total - 200.0));

    // Phase typed into the cell
    model->itemFromIndex(dialog.findIndex(pole, pdfviewer::PDFEstimateWorksheetDialog::PhaseColumn))->setText("Phase 2");
    QTRY_COMPARE(dialog.getResult().rows[pole].phase, QString("Phase 2"));

    // Line not on the plan by the button, edited in the cells
    QPushButton* addLineButton = dialog.findChild<QPushButton*>("worksheetAddLineButton");
    QVERIFY(addLineButton);
    addLineButton->click();
    QCOMPARE(dialog.getWorksheet().extraLines.size(), size_t(1));
    const int extraRow = int(dialog.getResult().rows.size()) - 1;
    QVERIFY(dialog.getResult().rows[extraRow].isExtraLine());
    model->itemFromIndex(dialog.findIndex(extraRow, pdfviewer::PDFEstimateWorksheetDialog::DescriptionColumn))->setText("Mobilization");
    QTRY_COMPARE(dialog.getWorksheet().extraLines[0].description, QString("Mobilization"));
    model->itemFromIndex(dialog.findIndex(extraRow, pdfviewer::PDFEstimateWorksheetDialog::CategoryColumn))->setText("Equipment");
    QTRY_COMPARE(dialog.getWorksheet().extraLines[0].category, PDFCostCategory::Equipment);
    model->itemFromIndex(dialog.findIndex(extraRow, pdfviewer::PDFEstimateWorksheetDialog::QuantityColumn))->setText("2");
    QTRY_COMPARE(dialog.getWorksheet().extraLines[0].quantity, 2.0);
    model->itemFromIndex(dialog.findIndex(extraRow, pdfviewer::PDFEstimateWorksheetDialog::UnitCostColumn))->setText("350");
    QTRY_COMPARE(dialog.getResult().rows[extraRow].total, 700.0);

    // Line of a cost item of the library
    dialog.addLibraryItem("pole");
    QCOMPARE(dialog.getWorksheet().extraLines.size(), size_t(2));
    QCOMPARE(dialog.getWorksheet().extraLines[1].unitCost, 900.0);
    QVERIFY(dialog.addLibraryItem("missing").isEmpty());

    // Grouping by phase
    dialog.setGrouping(PDFWorksheetGrouping::Phase);
    QComboBox* groupingComboBox = dialog.findChild<QComboBox*>("worksheetGroupingComboBox");
    QCOMPARE(groupingComboBox->currentData().toInt(), int(PDFWorksheetGrouping::Phase));
    QCOMPARE(model->rowCount(), 2);
    groupingComboBox->setCurrentIndex(int(PDFWorksheetGrouping::Category));
    QVERIFY(model->rowCount() >= 3);

    // Removal of the line
    dialog.removeExtraLine(dialog.getWorksheet().extraLines[0].id);
    QCOMPARE(dialog.getWorksheet().extraLines.size(), size_t(1));

    QLabel* totalLabel = dialog.findChild<QLabel*>("worksheetTotalLabel");
    QVERIFY(totalLabel->text().contains("Base bid"));
}

void EstimateWorksheetTest::dialogRatesJobAlternates()
{
    PDFEstimateLibrary library = createLibrary();
    library.materialTaxPercent = 6.0;
    library.markupPercent = 10.0;
    const PDFEstimate estimate = createEstimate(library);
    pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, PDFEstimateWorksheet(), library, nullptr);

    // Rates start from the library and only changes are kept
    QDoubleSpinBox* taxSpinBox = dialog.findChild<QDoubleSpinBox*>("worksheetTaxSpinBox");
    QDoubleSpinBox* overheadSpinBox = dialog.findChild<QDoubleSpinBox*>("worksheetOverheadSpinBox");
    QCOMPARE(taxSpinBox->value(), 6.0);
    QCOMPARE(overheadSpinBox->value(), 10.0);
    QVERIFY(dialog.getWorksheet().isEmpty());
    overheadSpinBox->setValue(15.0);
    dialog.findChild<QDoubleSpinBox*>("worksheetBondSpinBox")->setValue(2.0);
    dialog.findChild<QDoubleSpinBox*>("worksheetMarkup_labor")->setValue(25.0);
    QCOMPARE(dialog.getWorksheet().overheadProfitPercent, 15.0);
    QVERIFY(std::isnan(dialog.getWorksheet().materialTaxPercent));
    QCOMPARE(dialog.getWorksheet().bondPercent, 2.0);
    QCOMPARE(dialog.getWorksheet().categoryMarkupPercents[size_t(PDFCostCategory::Labor)], 25.0);
    QCOMPARE(dialog.getResult().overheadProfitPercent, 15.0);
    QVERIFY(qFuzzyCompare(dialog.getResult().base.categoryMarkups[size_t(PDFCostCategory::Labor)], 300.0));

    // Job
    dialog.findChild<QLineEdit*>("worksheetProjectNameEdit")->setText("Rohers Quarry");
    dialog.findChild<QTextEdit*>("worksheetExclusionsEdit")->setPlainText("Bonds");
    dialog.findChild<QCheckBox*>("worksheetItemizedCheckBox")->setChecked(true);
    QCOMPARE(dialog.getWorksheet().job.projectName, QString("Rohers Quarry"));
    QCOMPARE(dialog.getWorksheet().job.exclusions, QString("Bonds"));
    QVERIFY(dialog.getWorksheet().job.itemizedProposal);

    // Alternates: a line moved into an alternate, accepted by the check box
    const QString alternateId = dialog.addAlternate("LED upgrade", false);
    QTableWidget* alternatesTable = dialog.findChild<QTableWidget*>("worksheetAlternatesTable");
    QCOMPARE(alternatesTable->rowCount(), 1);
    const int fixture = findRow(dialog.getResult(), "LED area light");
    const pdf::PDFReal baseBefore = dialog.getResult().base.total;
    dialog.getModel()->itemFromIndex(dialog.findIndex(fixture, pdfviewer::PDFEstimateWorksheetDialog::AlternateColumn))->setText("LED upgrade");
    QTRY_COMPARE(dialog.getResult().rows[fixture].alternateId, alternateId);
    QVERIFY(dialog.getResult().base.total < baseBefore);
    QVERIFY(qFuzzyCompare(dialog.getResult().total, dialog.getResult().base.total));

    alternatesTable->item(0, 2)->setCheckState(Qt::Checked);
    QTRY_VERIFY(dialog.getWorksheet().alternates[0].accepted);
    QTRY_VERIFY(qFuzzyCompare(dialog.getResult().total, dialog.getResult().base.total + dialog.getResult().alternates[0].amount));
    alternatesTable->item(0, 0)->setText("LED retrofit");
    QTRY_COMPARE(dialog.getWorksheet().alternates[0].name, QString("LED retrofit"));
    qobject_cast<QComboBox*>(alternatesTable->cellWidget(0, 1))->setCurrentIndex(1);
    QTRY_VERIFY(dialog.getWorksheet().alternates[0].deduct);
    QTRY_VERIFY(dialog.getResult().alternates[0].amount < 0.0);

    // Bid summary and exports
    QTableWidget* summaryTable = dialog.findChild<QTableWidget*>("worksheetSummaryTable");
    QVERIFY(summaryTable->rowCount() > 5);
    QCOMPARE(summaryTable->item(summaryTable->rowCount() - 2, 0)->text(), QString("Total with Accepted Alternates"));
    QString errorMessage;
    QVERIFY(dialog.exportXlsx(m_temporaryDirectory.filePath("dialog.xlsx"), &errorMessage));
    QVERIFY(dialog.exportProposal(m_temporaryDirectory.filePath("dialog.pdf"), &errorMessage));

    // Removal of the alternate
    alternatesTable->setCurrentCell(0, 0);
    dialog.findChild<QPushButton*>("worksheetRemoveAlternateButton")->click();
    QVERIFY(dialog.getWorksheet().alternates.empty());
    QVERIFY(dialog.getResult().rows[fixture].alternateId.isEmpty());
}

void EstimateWorksheetTest::markupsListWidget()
{
    // Document with four counted A1 fixtures
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 612, 792));
    for (int i = 0; i < 4; ++i)
    {
        const PDFObjectReference marker = builder.createAnnotationCircle(page, QRectF(100 + 30 * i, 100, 10, 10), 1.0, Qt::yellow, Qt::black, "Alice", "Fixture A1", "A1");
        const PDFDictionary* dictionary = builder.getStorage()->getDictionaryFromObject(builder.getObjectByReference(marker));
        PDFDictionaryBuilder dictionaryBuilder(*dictionary);
        dictionaryBuilder.setEntry(PDFInplaceOrMemoryString("PDF4QT_FixtureType"), PDFObject::createString("A1"));
        builder.setObject(marker, PDFObject::createDictionary(std::move(dictionaryBuilder)));
    }
    PDFDocument document = builder.build();

    const QString libraryFileName = m_temporaryDirectory.filePath("library.json");
    QVERIFY(PDFEstimateLibrary::save(createLibrary(), libraryFileName));

    pdfviewer::PDFMarkupsListWidget widget(nullptr, nullptr);
    widget.setEstimateLibraryFileName(libraryFileName);
    widget.setDocument(PDFModifiedDocument(&document, nullptr));

    std::unique_ptr<pdfviewer::PDFEstimateWorksheetDialog> dialog(widget.createEstimateWorksheetDialog());
    QVERIFY(dialog);
    const int fixture = findRow(dialog->getResult(), "LED area light");
    QVERIFY(fixture >= 0);
    QCOMPARE(dialog->getResult().rows[fixture].quantity, 4.0);

    // Changes written into the document as one modification
    dialog->setQuantity(fixture, 5.0);
    QSignalSpy spy(&widget, &pdfviewer::PDFMarkupsListWidget::documentModified);
    widget.applyEstimateWorksheet(dialog->getWorksheet());
    QCOMPARE(spy.count(), 1);
    const PDFModifiedDocument modified = spy.front().front().value<PDFModifiedDocument>();
    QVERIFY(modified.getDocument());
    QVERIFY(PDFEstimateWorksheet::load(modified.getDocument()) == dialog->getWorksheet());

    // Bid of the worksheet in the estimate view
    widget.setDocument(modified);
    widget.updateEstimate();
    QVERIFY(widget.getEstimateTotalLabel()->text().contains("Worksheet bid"));

    // Unchanged worksheet is not written
    std::unique_ptr<pdfviewer::PDFEstimateWorksheetDialog> secondDialog(widget.createEstimateWorksheetDialog());
    QVERIFY(secondDialog->getResult().rows[fixture].quantityOverridden);
    widget.applyEstimateWorksheet(secondDialog->getWorksheet());
    QCOMPARE(spy.count(), 1);

    // Without a document there is no worksheet
    widget.setDocument(PDFModifiedDocument());
    QVERIFY(!widget.createEstimateWorksheetDialog());
}

PDFWorksheetResult EstimateWorksheetTest::createAccountingResult(PDFWorksheetJob* job)
{
    const PDFEstimateLibrary library = createLibrary();
    const PDFEstimate estimate = createEstimate(library);

    PDFEstimateWorksheet worksheet;
    worksheet.materialTaxPercent = 8.25;
    worksheet.overheadProfitPercent = 12.0;
    worksheet.contingencyPercent = 5.0;
    worksheet.bondPercent = 1.5;
    worksheet.categoryMarkupPercents[size_t(PDFCostCategory::Material)] = 10.0;
    worksheet.alternates.push_back(PDFWorksheetAlternate{ "led", "LED upgrade", false, true });
    worksheet.alternates.push_back(PDFWorksheetAlternate{ "rest", "Owner restoration", true, true });
    worksheet.alternates.push_back(PDFWorksheetAlternate{ "no", "Not accepted", false, false });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "upgrade", "Upgrade kits", PDFCostCategory::Material, 4.0, "ea", 250.0, QString(), QString(), "led", QString() });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "sod", "Sod", PDFCostCategory::Subcontract, 1.0, "ls", 333.33, QString(), QString(), "no", QString() });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "permit", "Permit: city of Springfield", PDFCostCategory::Other, 1.0, "ls", 123.45, "Phase 1", QString(), QString(), QString() });
    worksheet.job.client = "Acme Builders";
    worksheet.job.clientAddress = "100 Main St\nSpringfield, IL 62701";
    worksheet.job.projectName = "Parking Lot Lighting";
    worksheet.job.validityDays = 30;

    const PDFWorksheetResult original = worksheet.calculate(estimate);
    worksheet.getOverride(original.rows[findRow(original, "Trencher")].key).alternateId = "rest";
    if (job)
    {
        *job = worksheet.job;
    }
    return worksheet.calculate(estimate);
}

std::vector<QStringList> EstimateWorksheetTest::readCsv(const QByteArray& data)
{
    QString text = QString::fromUtf8(data);
    if (text.startsWith(QChar(0xFEFF)))
    {
        text.remove(0, 1);
    }

    std::vector<QStringList> rows;
    QStringList row;
    QString field;
    bool quoted = false;
    for (int i = 0; i < text.size(); ++i)
    {
        const QChar c = text[i];
        if (quoted)
        {
            if (c == '"' && i + 1 < text.size() && text[i + 1] == '"')
            {
                field += '"';
                ++i;
            }
            else if (c == '"')
            {
                quoted = false;
            }
            else
            {
                field += c;
            }
        }
        else if (c == '"')
        {
            quoted = true;
        }
        else if (c == ',')
        {
            row << field;
            field.clear();
        }
        else if (c == '\n')
        {
            row << field;
            field.clear();
            rows.push_back(row);
            row.clear();
        }
        else if (c != '\r')
        {
            field += c;
        }
    }
    return rows;
}

void EstimateWorksheetTest::accountingLines()
{
    const PDFWorksheetResult result = createAccountingResult(nullptr);
    QCOMPARE(result.alternates.size(), size_t(3));
    QVERIFY(result.alternates[1].amount < 0.0);

    // Markups in the prices: the lines sum to the bid total in cents
    PDFAccountingExportSettings settings;
    std::vector<PDFAccountingLine> lines = PDFAccountingExport::createLines(result, settings);
    PDFReal sum = 0.0;
    for (const PDFAccountingLine& line : lines)
    {
        sum += line.amount;
        QVERIFY(!line.markupLine);
        QCOMPARE(std::round(line.amount * 100.0) / 100.0, line.amount);
        QVERIFY(!line.description.contains("Sod"));
        QVERIFY(line.item.size() <= 31);
        QVERIFY(!line.item.contains(':'));
    }
    QVERIFY(qAbs(sum - std::round(result.total * 100.0) / 100.0) < 0.001);

    // Lines of the base bid, of the accepted add alternate and of the deduct alternate
    int inBid = 0;
    for (const PDFWorksheetRow& row : result.rows)
    {
        inBid += (row.isInBid() && row.alternateId != "no") ? 1 : 0;
    }
    QCOMPARE(int(lines.size()), inBid);

    auto findLine = [&lines](const QString& item) -> const PDFAccountingLine*
    {
        auto it = std::find_if(lines.cbegin(), lines.cend(), [&item](const PDFAccountingLine& line) { return line.item == item; });
        return it != lines.cend() ? &*it : nullptr;
    };

    const PDFReal baseFactor = result.base.total / result.base.cost;
    const PDFAccountingLine* fixture = findLine("LED area light");
    QVERIFY(fixture);
    QVERIFY(qAbs(fixture->amount - 2600.0 * baseFactor) < 0.02);
    QCOMPARE(fixture->quantity, 4.0);
    QCOMPARE(fixture->unit, QString("ea"));
    QCOMPARE(fixture->cost, 2600.0);
    QCOMPARE(fixture->description, QString("A1 - LED area light"));
    QCOMPARE(fixture->costCode, QString("A1"));

    const PDFAccountingLine* trencher = findLine("Trencher");
    QVERIFY(trencher);
    QVERIFY(trencher->amount < 0.0);
    QCOMPARE(trencher->cost, -200.0);
    QVERIFY(trencher->description.startsWith("Alternate Owner restoration: "));
    QCOMPARE(trencher->alternate, QString("Owner restoration"));

    const PDFAccountingLine* permit = findLine("Permit- city of Springfield");
    QVERIFY(permit);
    QCOMPARE(permit->costCode, QString("Phase 1"));

    const PDFAccountingLine* upgrade = findLine("Upgrade kits");
    QVERIFY(upgrade);
    const PDFReal ledFactor = result.alternates[0].totals.total / result.alternates[0].totals.cost;
    QVERIFY(qAbs(upgrade->amount - 1000.0 * ledFactor) < 0.02);
    QVERIFY(qAbs(upgrade->getUnitPrice() * 4.0 - upgrade->amount) < 1e-9);

    // Markups as lines: the lines at cost and the markups after them
    settings.markupsAsLines = true;
    settings.costCode = "16 - Electrical";
    lines = PDFAccountingExport::createLines(result, settings);
    sum = 0.0;
    int markupLines = 0;
    for (const PDFAccountingLine& line : lines)
    {
        sum += line.amount;
        markupLines += line.markupLine ? 1 : 0;
        QCOMPARE(line.costCode, QString("16 - Electrical"));
        if (!line.markupLine)
        {
            QCOMPARE(line.amount, std::round(line.cost * 100.0) / 100.0);
        }
    }
    QVERIFY(qAbs(sum - result.total) < 0.006);
    QVERIFY(findLine("Overhead and Profit") && findLine("Contingency") && findLine("Bond") && findLine("Sales Tax on Material") && findLine("Markup - Material"));
    QCOMPARE(findLine("Overhead and Profit")->quantity, 1.0);
    QCOMPARE(markupLines, 5 + 5 + 3);   // the deduct alternate has no material (no markup of the material, no tax)
    QVERIFY(std::any_of(lines.cbegin(), lines.cend(), [](const PDFAccountingLine& line) { return line.markupLine && line.description == "Alternate Owner restoration: Bond" && line.amount < 0.0; }));

    // Item names of the accounting programs
    QStringList used;
    QCOMPARE(PDFAccountingExport::makeItemName("Cabinets:Pulls", used), QString("Cabinets-Pulls"));
    const QString longName = "Pole base, precast concrete, 24 inch diameter";
    const QString first = PDFAccountingExport::makeItemName(longName, used);
    QCOMPARE(first, longName.left(31).trimmed());
    const QString second = PDFAccountingExport::makeItemName(longName + " (2)", used);
    QVERIFY(second.size() <= 31);
    QVERIFY(second.endsWith(" 2"));
    QCOMPARE(PDFAccountingExport::makeItemName("Line\tone\ntwo", used), QString("Line one two"));
    QCOMPARE(PDFAccountingExport::makeItemName(QString(), used), QString("Item"));

    // Customer
    PDFWorksheetJob job;
    QCOMPARE(PDFAccountingExport::getCustomer(job, PDFAccountingExportSettings()), QString("Customer"));
    job.projectName = "Lot";
    QCOMPARE(PDFAccountingExport::getCustomer(job, PDFAccountingExportSettings()), QString("Lot"));
    job.client = "Acme: West";
    QCOMPARE(PDFAccountingExport::getCustomer(job, PDFAccountingExportSettings()), QString("Acme- West"));
    PDFAccountingExportSettings customerSettings;
    customerSettings.customer = "Other";
    QCOMPARE(PDFAccountingExport::getCustomer(job, customerSettings), QString("Other"));

    // Settings
    customerSettings.format = PDFAccountingFormat::Buildertrend;
    customerSettings.markupsAsLines = true;
    customerSettings.incomeAccount = "Sales";
    QCOMPARE(PDFAccountingExportSettings::fromJson(customerSettings.toJson()), customerSettings);
    QCOMPARE(PDFAccountingExportSettings::fromJson(QJsonObject()), PDFAccountingExportSettings());
}

void EstimateWorksheetTest::accountingFiles()
{
    PDFWorksheetJob job;
    const PDFWorksheetResult result = createAccountingResult(&job);
    PDFAccountingExportSettings settings;
    settings.estimateNumber = "1042";
    settings.date = QDate(2026, 3, 9);
    const std::vector<PDFAccountingLine> lines = PDFAccountingExport::createLines(result, settings);
    const PDFReal total = std::round(result.total * 100.0) / 100.0;

    // QuickBooks Desktop: customer, items and the estimate
    const QByteArray iif = PDFAccountingExport::createFile(result, job, settings);
    QVERIFY(!iif.contains("\r\r"));
    const QStringList iifLines = QString::fromLatin1(iif).split("\r\n", Qt::SkipEmptyParts);
    QCOMPARE(iifLines.value(0), QString("!CUST\tNAME\tBADDR1\tBADDR2\tBADDR3\tBADDR4\tBADDR5"));
    QCOMPARE(iifLines.value(1), QString("CUST\tAcme Builders\tAcme Builders\t100 Main St\tSpringfield, IL 62701\t\t"));
    QVERIFY(iifLines.value(2).startsWith("!INVITEM\tNAME\tINVITEMTYPE"));
    QVERIFY(iifLines.contains("!ENDTRNS"));
    QCOMPARE(iifLines.back(), QString("ENDTRNS"));

    std::map<QString, QStringList> items;
    QStringList transaction;
    PDFReal splitSum = 0.0;
    int splitCount = 0;
    for (const QString& line : iifLines)
    {
        const QStringList fields = line.split('\t');
        if (fields.front() == "INVITEM")
        {
            QCOMPARE(fields.size(), 10);
            QVERIFY(!items.count(fields[1]));
            items[fields[1]] = fields;
        }
        else if (fields.front() == "TRNS")
        {
            transaction = fields;
        }
        else if (fields.front() == "SPL")
        {
            QCOMPARE(fields.size(), 13);
            QCOMPARE(fields[2], QString("ESTIMATE"));
            QCOMPARE(fields[3], QString("03/09/2026"));
            QCOMPARE(fields[4], QString("Construction Income"));
            QVERIFY(fields[9].toDouble() < 0.0);
            QVERIFY(items.count(fields[11]));
            QVERIFY(qAbs(fields[9].toDouble() * fields[10].toDouble() - fields[6].toDouble()) < 0.01);
            splitSum += fields[6].toDouble();
            ++splitCount;
        }
    }
    QCOMPARE(transaction.value(2), QString("ESTIMATE"));
    QCOMPARE(transaction.value(4), QString("Estimates"));
    QCOMPARE(transaction.value(5), QString("Acme Builders"));
    QCOMPARE(transaction.value(6), QString::number(total, 'f', 2));
    QCOMPARE(transaction.value(7), QString("1042"));
    QCOMPARE(transaction.value(8), QString("Parking Lot Lighting"));
    QCOMPARE(splitCount, int(lines.size()));
    QVERIFY(qAbs(splitSum + total) < 0.005);
    QCOMPARE(items["LED area light"].value(2), QString("PART"));
    QCOMPARE(items["Electrician"].value(2), QString("SERV"));
    QCOMPARE(items["Electrician"].value(6), QString("Job Materials"));
    QCOMPARE(items["Electrician"].value(8), QString("100"));
    QCOMPARE(items["Permit- city of Springfield"].value(2), QString("OTHC"));

    // QuickBooks Online estimate
    settings.format = PDFAccountingFormat::QuickBooksOnlineEstimate;
    const QByteArray estimateCsv = PDFAccountingExport::createFile(result, job, settings);
    QVERIFY(estimateCsv.startsWith("\xEF\xBB\xBF"));
    std::vector<QStringList> table = readCsv(estimateCsv);
    QCOMPARE(table.size(), lines.size() + 1);
    QCOMPARE(table[0].value(0), QString("Estimate No"));
    QCOMPARE(table[0].value(10), QString("Product/Service Amount"));
    PDFReal csvSum = 0.0;
    for (size_t i = 1; i < table.size(); ++i)
    {
        QCOMPARE(table[i].size(), 12);
        QCOMPARE(table[i][0], QString("1042"));
        QCOMPARE(table[i][2], QString("03/09/2026"));
        QCOMPARE(table[i][3], QString("04/08/2026"));
        QCOMPARE(table[i][4], QString("100 Main St, Springfield, IL 62701"));
        csvSum += table[i][10].toDouble();
    }
    QVERIFY(qAbs(csvSum - total) < 0.005);
    QVERIFY(std::any_of(table.cbegin(), table.cend(), [](const QStringList& row) { return row.value(6) == "Pole, 20 ft"; }));
    // Negative amounts are numbers, not texts protected against formulas
    QVERIFY(std::any_of(table.cbegin(), table.cend(), [](const QStringList& row) { return row.value(10).startsWith('-'); }));

    // QuickBooks Online products and services
    settings.format = PDFAccountingFormat::QuickBooksOnlineItems;
    table = readCsv(PDFAccountingExport::createFile(result, job, settings));
    QCOMPARE(table[0].value(0), QString("Product/Service Name"));
    QCOMPARE(table.size(), items.size() + 1);
    for (size_t i = 1; i < table.size(); ++i)
    {
        const QString& type = table[i][3];
        if (table[i][0] == "LED area light" || table[i][0] == "Pole, 20 ft")
        {
            QCOMPARE(type, QString("Non-inventory"));
        }
        QVERIFY(type == "Service" || type == "Non-inventory");
        QVERIFY(table[i][4].toDouble() >= 0.0);
    }

    // Buildertrend
    settings.format = PDFAccountingFormat::Buildertrend;
    settings.costCode = "=16 Electrical";
    table = readCsv(PDFAccountingExport::createFile(result, job, settings));
    QCOMPARE(table[0], QStringList({ "Title", "Cost Code", "Description", "Quantity", "Unit", "Unit Cost", "Cost Type", "Markup", "Markup Type", "Builder Cost", "Owner Price" }));
    csvSum = 0.0;
    bool laborFound = false;
    for (size_t i = 1; i < table.size(); ++i)
    {
        QCOMPARE(table[i][1], QString("'=16 Electrical"));
        csvSum += table[i][10].toDouble();
        if (table[i][0] == "Electrician")
        {
            laborFound = true;
            QCOMPARE(table[i][6], QString("Labor"));
            QCOMPARE(table[i][9], QString("1200.00"));
            QVERIFY(table[i][7].toDouble() > 20.0);
        }
    }
    QVERIFY(laborFound);
    QVERIFY(qAbs(csvSum - total) < 0.005);

    // Files
    QString errorMessage;
    const QString fileName = m_temporaryDirectory.filePath("estimate.iif");
    settings.format = PDFAccountingFormat::QuickBooksDesktop;
    QVERIFY2(PDFAccountingExport::writeFile(fileName, result, job, settings, &errorMessage), qPrintable(errorMessage));
    QFile file(fileName);
    QVERIFY(file.open(QFile::ReadOnly));
    QCOMPARE(file.readAll(), PDFAccountingExport::createFile(result, job, settings));
    QVERIFY(!PDFAccountingExport::writeFile(m_temporaryDirectory.filePath("missing/estimate.iif"), result, job, settings, &errorMessage));
    QVERIFY(!errorMessage.isEmpty());

    for (int i = 0; i < int(PDFAccountingFormat::LastFormat); ++i)
    {
        QVERIFY(!PDFAccountingExport::getFormatName(PDFAccountingFormat(i)).isEmpty());
        QVERIFY(!PDFAccountingExport::getFormatDescription(PDFAccountingFormat(i)).isEmpty());
        QVERIFY(PDFAccountingExport::getFileFilter(PDFAccountingFormat(i)).contains(PDFAccountingExport::getFileSuffix(PDFAccountingFormat(i))));
    }
}

void EstimateWorksheetTest::accountingDialog()
{
    QSettings().remove("AccountingExport");

    PDFWorksheetJob job;
    const PDFWorksheetResult result = createAccountingResult(&job);
    pdfviewer::PDFAccountingExportDialog dialog(result, job, nullptr);
    QTableWidget* preview = dialog.findChild<QTableWidget*>("accountingPreviewTable");
    QComboBox* formatComboBox = dialog.findChild<QComboBox*>("accountingFormatComboBox");
    QCheckBox* markupsCheckBox = dialog.findChild<QCheckBox*>("accountingMarkupsAsLinesCheckBox");
    QLineEdit* customerEdit = dialog.findChild<QLineEdit*>("accountingCustomerEdit");
    QLineEdit* costCodeEdit = dialog.findChild<QLineEdit*>("accountingCostCodeEdit");
    QVERIFY(preview && formatComboBox && markupsCheckBox && customerEdit && costCodeEdit);
    QCOMPARE(formatComboBox->count(), int(PDFAccountingFormat::LastFormat));
    QCOMPARE(customerEdit->placeholderText(), QString("Acme Builders"));

    const int lineCount = preview->rowCount();
    QCOMPARE(size_t(lineCount), PDFAccountingExport::createLines(result, PDFAccountingExportSettings()).size());
    markupsCheckBox->setChecked(true);
    QVERIFY(preview->rowCount() > lineCount);
    markupsCheckBox->setChecked(false);
    QCOMPARE(preview->rowCount(), lineCount);

    // Fields of the formats
    QVERIFY(!costCodeEdit->isEnabled());
    formatComboBox->setCurrentIndex(formatComboBox->findData(int(PDFAccountingFormat::Buildertrend)));
    QVERIFY(costCodeEdit->isEnabled());
    QVERIFY(!customerEdit->isEnabled());
    QCOMPARE(dialog.getSettings().format, PDFAccountingFormat::Buildertrend);

    dialog.findChild<QLineEdit*>("accountingNumberEdit")->setText("77");
    dialog.findChild<QDateEdit*>("accountingDateEdit")->setDate(QDate(2026, 5, 1));
    costCodeEdit->setText("26 Electrical");
    QCOMPARE(dialog.getSettings().estimateNumber, QString("77"));
    QCOMPARE(dialog.getSettings().date, QDate(2026, 5, 1));

    const QString fileName = m_temporaryDirectory.filePath("buildertrend.csv");
    QString errorMessage;
    QVERIFY2(dialog.exportFile(fileName, &errorMessage), qPrintable(errorMessage));
    QFile file(fileName);
    QVERIFY(file.open(QFile::ReadOnly));
    QCOMPARE(readCsv(file.readAll()).at(1).value(1), QString("26 Electrical"));

    // Remembered: format and cost code, not the number of the estimate
    pdfviewer::PDFAccountingExportDialog secondDialog(result, job, nullptr);
    QCOMPARE(secondDialog.getSettings().format, PDFAccountingFormat::Buildertrend);
    QCOMPARE(secondDialog.getSettings().costCode, QString("26 Electrical"));
    QVERIFY(secondDialog.getSettings().estimateNumber.isEmpty());

    // The button of the worksheet dialog
    const PDFEstimateLibrary library = createLibrary();
    pdfviewer::PDFEstimateWorksheetDialog worksheetDialog(createEstimate(library), PDFEstimateWorksheet(), library, nullptr);
    QVERIFY(worksheetDialog.findChild<QPushButton*>("worksheetAccountingButton"));

    QSettings().remove("AccountingExport");
}

void EstimateWorksheetTest::dialogTaxRateOfLibrary()
{
    // A tax with three decimals of the price library is neither rounded nor stored in the job by a change of another rate
    PDFEstimateLibrary library = createLibrary();
    library.materialTaxPercent = 8.875;
    library.markupPercent = 12.125;
    const PDFEstimate estimate = createEstimate(library);
    pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, PDFEstimateWorksheet(), library, nullptr);

    QDoubleSpinBox* taxSpinBox = dialog.findChild<QDoubleSpinBox*>("worksheetTaxSpinBox");
    QDoubleSpinBox* overheadSpinBox = dialog.findChild<QDoubleSpinBox*>("worksheetOverheadSpinBox");
    QCOMPARE(taxSpinBox->value(), 8.875);
    QCOMPARE(overheadSpinBox->value(), 12.125);

    dialog.findChild<QDoubleSpinBox*>("worksheetContingencySpinBox")->setValue(5.0);
    QCOMPARE(dialog.getWorksheet().contingencyPercent, 5.0);
    QVERIFY(std::isnan(dialog.getWorksheet().materialTaxPercent));
    QVERIFY(std::isnan(dialog.getWorksheet().overheadProfitPercent));
    QCOMPARE(dialog.getResult().materialTaxPercent, 8.875);
    QCOMPARE(dialog.getResult().overheadProfitPercent, 12.125);

    // A tax of the library with more decimals than the spin box shows is not changed either
    library.materialTaxPercent = 8.8755;
    pdfviewer::PDFEstimateWorksheetDialog secondDialog(createEstimate(library), PDFEstimateWorksheet(), library, nullptr);
    secondDialog.findChild<QDoubleSpinBox*>("worksheetBondSpinBox")->setValue(1.0);
    QVERIFY(std::isnan(secondDialog.getWorksheet().materialTaxPercent));
    QCOMPARE(secondDialog.getResult().materialTaxPercent, 8.8755);

    // A tax typed by the user is the tax of the job, the tax of the library typed again follows the library
    taxSpinBox->setValue(8.625);
    QCOMPARE(dialog.getWorksheet().materialTaxPercent, 8.625);
    QCOMPARE(dialog.getResult().materialTaxPercent, 8.625);
    taxSpinBox->setValue(8.875);
    QVERIFY(std::isnan(dialog.getWorksheet().materialTaxPercent));

    // The tax of the job is shown, when the dialog is opened again
    PDFEstimateWorksheet worksheet;
    worksheet.materialTaxPercent = 7.375;
    pdfviewer::PDFEstimateWorksheetDialog thirdDialog(estimate, worksheet, library, nullptr);
    QCOMPARE(thirdDialog.findChild<QDoubleSpinBox*>("worksheetTaxSpinBox")->value(), 7.375);
    thirdDialog.findChild<QDoubleSpinBox*>("worksheetBondSpinBox")->setValue(1.0);
    QCOMPARE(thirdDialog.getWorksheet().materialTaxPercent, 7.375);
}

void EstimateWorksheetTest::dialogAlternateNames()
{
    const PDFEstimateLibrary library = createLibrary();
    const PDFEstimate estimate = createEstimate(library);
    pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, PDFEstimateWorksheet(), library, nullptr);
    QTableWidget* alternatesTable = dialog.findChild<QTableWidget*>("worksheetAlternatesTable");
    QPushButton* addButton = dialog.findChild<QPushButton*>("worksheetAddAlternateButton");
    QPushButton* removeButton = dialog.findChild<QPushButton*>("worksheetRemoveAlternateButton");
    QVERIFY(alternatesTable && addButton && removeButton);

    auto hasUniqueNames = [&dialog]()
    {
        QStringList names = { "Base Bid" };
        for (const PDFWorksheetAlternate& alternate : dialog.getWorksheet().alternates)
        {
            if (names.contains(alternate.name, Qt::CaseInsensitive))
            {
                return false;
            }
            names << alternate.name;
        }
        return true;
    };

    // Two alternates, the first one removed, a new one: its default name is not the name of the remaining one
    addButton->click();
    addButton->click();
    QCOMPARE(dialog.getWorksheet().alternates.size(), size_t(2));
    QCOMPARE(dialog.getWorksheet().alternates[1].name, QString("Alternate 2"));
    alternatesTable->setCurrentCell(0, 0);
    removeButton->click();
    QCOMPARE(dialog.getWorksheet().alternates.size(), size_t(1));
    addButton->click();
    QCOMPARE(dialog.getWorksheet().alternates.size(), size_t(2));
    QVERIFY(hasUniqueNames());

    // Lines go to the alternate of the name of their cell
    const QString secondId = dialog.getWorksheet().alternates[1].id;
    const QString secondName = dialog.getWorksheet().alternates[1].name;
    const int pole = findRow(dialog.getResult(), "Pole, 20 ft");
    dialog.getModel()->itemFromIndex(dialog.findIndex(pole, pdfviewer::PDFEstimateWorksheetDialog::AlternateColumn))->setText(secondName);
    QTRY_COMPARE(dialog.getResult().rows[pole].alternateId, secondId);

    // Names given by the user: of another alternate (in another case), of the base bid
    QCOMPARE(dialog.getWorksheet().findAlternate(dialog.addAlternate("ALTERNATE 2", false))->name == QString("ALTERNATE 2"), false);
    QVERIFY(hasUniqueNames());
    dialog.addAlternate("Base Bid", true);
    QVERIFY(hasUniqueNames());
    dialog.addAlternate("Canopy lights", false);
    QCOMPARE(dialog.getWorksheet().alternates.back().name, QString("Canopy lights"));

    // Rename in the table to the name of another alternate
    QCOMPARE(alternatesTable->rowCount(), int(dialog.getWorksheet().alternates.size()));
    alternatesTable->item(0, 0)->setText("Canopy Lights");
    QTest::qWait(20);
    QVERIFY(hasUniqueNames());
    QCOMPARE(alternatesTable->item(0, 0)->text(), dialog.getWorksheet().alternates[0].name);
    // An own name in another case is fine
    alternatesTable->item(alternatesTable->rowCount() - 1, 0)->setText("CANOPY LIGHTS");
    QTRY_COMPARE(dialog.getWorksheet().alternates.back().name, QString("CANOPY LIGHTS"));
    QVERIFY(hasUniqueNames());

    // Workbook of a worksheet with two alternates of one name (written by an older version):
    // each block of the summary sums its own lines
    PDFEstimateWorksheet worksheet;
    worksheet.alternates.push_back(PDFWorksheetAlternate{ "first", "Option", false, true });
    worksheet.alternates.push_back(PDFWorksheetAlternate{ "second", "Option", false, true });
    worksheet.alternates.push_back(PDFWorksheetAlternate{ "third", "Base Bid", false, false });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "kits", "Upgrade kits", PDFCostCategory::Material, 4.0, "ea", 250.0, QString(), QString(), "first", QString() });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "bases", "Pole bases", PDFCostCategory::Material, 2.0, "ea", 400.0, QString(), QString(), "second", QString() });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "sod", "Sod", PDFCostCategory::Material, 1.0, "ls", 300.0, QString(), QString(), "third", QString() });
    const PDFWorksheetResult result = worksheet.calculate(estimate);
    const std::map<QString, QByteArray> files = readZipArchive(PDFEstimateWorksheet::createXlsx(result, worksheet.job, true));
    const std::map<QString, QString> lines = readSheet(files.at("xl/worksheets/sheet1.xml"));
    const int lastRow = int(result.rows.size());   // one row is not priced, one row is the header
    QCOMPARE(lines.at(QString("A%1").arg(lastRow)), QString("Sod"));
    QStringList parts = { lines.at("J2"), lines.at(QString("J%1").arg(lastRow - 2)), lines.at(QString("J%1").arg(lastRow - 1)), lines.at(QString("J%1").arg(lastRow)) };
    QCOMPARE(parts[0], QString("Base Bid"));
    QCOMPARE(parts[1], QString("Option"));
    for (QString& part : parts)
    {
        part = part.toLower();
    }
    QCOMPARE(parts.removeDuplicates(), 0);

    QStringList materialFormulas;
    for (const auto& [reference, value] : readSheet(files.at("xl/worksheets/sheet2.xml")))
    {
        if (value.startsWith("=SUMIFS(") && value.contains("\"=Material\""))
        {
            materialFormulas << value.toLower();
        }
    }
    QCOMPARE(materialFormulas.size(), 4);
    QCOMPARE(materialFormulas.removeDuplicates(), 0);
}

void EstimateWorksheetTest::dialogNumbersOfOtherLocales()
{
    struct LocaleGuard
    {
        ~LocaleGuard() { QLocale::setDefault(QLocale::c()); }
    };
    LocaleGuard guard;

    const PDFEstimateLibrary library = createLibrary();
    const PDFEstimate estimate = createEstimate(library);

    auto typeText = [](pdfviewer::PDFEstimateWorksheetDialog& dialog, int row, int column, const QString& text)
    {
        dialog.getModel()->itemFromIndex(dialog.findIndex(row, column))->setText(text);
        QTest::qWait(20);
    };

    {
        // Decimal comma, the point groups the thousands
        QLocale::setDefault(QLocale(QLocale::German, QLocale::Germany));
        pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, PDFEstimateWorksheet(), library, nullptr);
        const int pole = findRow(dialog.getResult(), "Pole, 20 ft");
        const int quantityColumn = pdfviewer::PDFEstimateWorksheetDialog::QuantityColumn;
        const int costColumn = pdfviewer::PDFEstimateWorksheetDialog::UnitCostColumn;

        // The quantity is shown with a decimal point: a changed digit does not make it a thousand times larger
        dialog.setQuantity(pole, 1.25);
        QCOMPARE(dialog.getModel()->itemFromIndex(dialog.findIndex(pole, quantityColumn))->text(), QString("1.25"));
        typeText(dialog, pole, quantityColumn, "1.255");
        QCOMPARE(dialog.getResult().rows[pole].quantity, 1.255);
        typeText(dialog, pole, quantityColumn, "12.5");
        QCOMPARE(dialog.getResult().rows[pole].quantity, 12.5);
        typeText(dialog, pole, quantityColumn, "2,75");
        QCOMPARE(dialog.getResult().rows[pole].quantity, 2.75);

        // The unit cost as it is shown is the same unit cost
        dialog.setUnitCost(pole, 1250.5);
        const QString shown = dialog.getModel()->itemFromIndex(dialog.findIndex(pole, costColumn))->text();
        QVERIFY2(shown.contains("1.250,50"), qPrintable(shown));
        typeText(dialog, pole, costColumn, "7");
        QCOMPARE(dialog.getResult().rows[pole].unitCost, 7.0);
        typeText(dialog, pole, costColumn, shown);
        QCOMPARE(dialog.getResult().rows[pole].unitCost, 1250.5);
        typeText(dialog, pole, costColumn, "2.000,25");
        QCOMPARE(dialog.getResult().rows[pole].unitCost, 2000.25);
        typeText(dialog, pole, costColumn, "0.71");
        QCOMPARE(dialog.getResult().rows[pole].unitCost, 0.71);
    }

    {
        // Decimal point: a comma in a wrong place is not ignored
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, PDFEstimateWorksheet(), library, nullptr);
        const int pole = findRow(dialog.getResult(), "Pole, 20 ft");
        const int quantityColumn = pdfviewer::PDFEstimateWorksheetDialog::QuantityColumn;
        typeText(dialog, pole, quantityColumn, "1.5");
        QCOMPARE(dialog.getResult().rows[pole].quantity, 1.5);
        typeText(dialog, pole, quantityColumn, "1,5");
        QCOMPARE(dialog.getResult().rows[pole].quantity, 1.5);
        typeText(dialog, pole, quantityColumn, "1,234.5");
        QCOMPARE(dialog.getResult().rows[pole].quantity, 1234.5);
        typeText(dialog, pole, pdfviewer::PDFEstimateWorksheetDialog::UnitCostColumn, "$1,000.00");
        QCOMPARE(dialog.getResult().rows[pole].unitCost, 1000.0);
    }

    {
        // The locale of the tests (C, money shown as in the United States)
        QLocale::setDefault(QLocale::c());
        pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, PDFEstimateWorksheet(), library, nullptr);
        const int pole = findRow(dialog.getResult(), "Pole, 20 ft");
        const int quantityColumn = pdfviewer::PDFEstimateWorksheetDialog::QuantityColumn;
        typeText(dialog, pole, quantityColumn, "2.5");
        typeText(dialog, pole, quantityColumn, "1,5");
        QCOMPARE(dialog.getResult().rows[pole].quantity, 2.5);
        typeText(dialog, pole, quantityColumn, "12,345.5");
        QCOMPARE(dialog.getResult().rows[pole].quantity, 12345.5);
    }
}

PDFWorksheetResult EstimateWorksheetTest::createLongRunsResult()
{
    PDFEstimateWorksheet worksheet;
    worksheet.materialTaxPercent = 8.875;
    worksheet.overheadProfitPercent = 13.5;
    worksheet.contingencyPercent = 3.0;
    worksheet.bondPercent = 1.25;
    worksheet.categoryMarkupPercents[size_t(PDFCostCategory::Labor)] = 7.5;
    worksheet.alternates.push_back(PDFWorksheetAlternate{ "deduct", "Owner trench", true, true });

    const std::vector<std::pair<PDFReal, PDFReal>> runs = { { 12345.67, 0.71 }, { 98765.4321, 0.3333 }, { 33333.33, 1.2345 }, { 7.0, 1.0 / 3.0 },
                                                             { 250000.0, 0.0123 }, { 1234567.89, 0.4567 }, { 4321.125, 17.77 }, { 0.3333, 9999.99 },
                                                             { 55555.5555, 0.09 }, { 19999.99, 2.4999 }, { 76543.21, 0.0071 }, { 3.0, 0.005 } };
    int index = 0;
    for (const auto& [quantity, unitCost] : runs)
    {
        const PDFCostCategory category = (index % 3 == 2) ? PDFCostCategory::Labor : PDFCostCategory::Material;
        worksheet.extraLines.push_back(PDFWorksheetExtraLine{ QString("run%1").arg(index), QString("Run %1").arg(index + 1), category, quantity, "ft", unitCost,
                                                              QString(), QString(), (index % 4 == 3) ? QString("deduct") : QString(), QString() });
        ++index;
    }
    return worksheet.calculate(PDFEstimate());
}

void EstimateWorksheetTest::accountingRatesOfLongRuns()
{
    // The importing program computes the amount of a line from its quantity and rate:
    // the product must be the amount of the file in cents also for long runs of wire
    const PDFWorksheetResult result = createLongRunsResult();
    PDFWorksheetJob job;
    job.client = "Acme Builders";

    auto isSameAmount = [](PDFReal product, PDFReal amount)
    {
        return qAbs(product - amount) < 0.0045;
    };

    for (const bool markupsAsLines : { false, true })
    {
        PDFAccountingExportSettings settings;
        settings.markupsAsLines = markupsAsLines;
        const std::vector<PDFAccountingLine> lines = PDFAccountingExport::createLines(result, settings);
        const PDFReal total = std::round(result.total * 100.0) / 100.0;

        // QuickBooks Online
        settings.format = PDFAccountingFormat::QuickBooksOnlineEstimate;
        std::vector<QStringList> table = readCsv(PDFAccountingExport::createFile(result, job, settings));
        QCOMPARE(table.size(), lines.size() + 1);
        PDFReal sum = 0.0;
        bool lumpSumFound = false;
        for (size_t i = 1; i < table.size(); ++i)
        {
            const PDFReal quantity = table[i][8].toDouble();
            const PDFReal rate = table[i][9].toDouble();
            const PDFReal amount = table[i][10].toDouble();
            QVERIFY2(isSameAmount(quantity * rate, amount), qPrintable(table[i].join(" | ")));
            QCOMPARE(table[i][10], QString::number(lines[i - 1].amount, 'f', 2));
            sum += amount;

            const PDFAccountingLine& line = lines[i - 1];
            const QString quantityText = QString::number(line.quantity, 'f', 4).remove(QRegularExpression("\\.?0+$"));
            if (table[i][8] != quantityText)
            {
                // The rate of the quantity can't be written exactly enough: one lump sum, the quantity is in the description
                lumpSumFound = true;
                QCOMPARE(table[i][8], QString("1"));
                QCOMPARE(table[i][9].toDouble(), table[i][10].toDouble());
                QVERIFY2(table[i][7].endsWith(QString(" (%1 ft)").arg(quantityText)), qPrintable(table[i][7]));
            }
            else
            {
                QCOMPARE(table[i][7], line.description);
            }
        }
        QVERIFY(lumpSumFound);
        QVERIFY(qAbs(sum - total) < 0.005);

        // Buildertrend: builder cost = quantity x unit cost, owner price = builder cost with the markup
        settings.format = PDFAccountingFormat::Buildertrend;
        table = readCsv(PDFAccountingExport::createFile(result, job, settings));
        QCOMPARE(table.size(), lines.size() + 1);
        sum = 0.0;
        for (size_t i = 1; i < table.size(); ++i)
        {
            const PDFReal quantity = table[i][3].toDouble();
            const PDFReal unitCost = table[i][5].toDouble();
            const PDFReal markup = table[i][7].toDouble();
            const PDFReal builderCost = table[i][9].toDouble();
            const PDFReal ownerPrice = table[i][10].toDouble();
            QVERIFY2(isSameAmount(quantity * unitCost, builderCost), qPrintable(table[i].join(" | ")));
            QVERIFY2(isSameAmount(quantity * unitCost * (1.0 + markup / 100.0), ownerPrice), qPrintable(table[i].join(" | ")));
            QVERIFY2(isSameAmount(builderCost * (1.0 + markup / 100.0), ownerPrice), qPrintable(table[i].join(" | ")));
            sum += ownerPrice;
        }
        QVERIFY(qAbs(sum - total) < 0.005);

        // QuickBooks Desktop
        settings.format = PDFAccountingFormat::QuickBooksDesktop;
        int splitCount = 0;
        for (const QString& line : QString::fromLatin1(PDFAccountingExport::createFile(result, job, settings)).split("\r\n", Qt::SkipEmptyParts))
        {
            const QStringList fields = line.split('\t');
            if (fields.front() == "SPL")
            {
                ++splitCount;
                QVERIFY2(isSameAmount(fields[9].toDouble() * fields[10].toDouble(), fields[6].toDouble()), qPrintable(line));
            }
        }
        QCOMPARE(splitCount, int(lines.size()));
    }
}

void EstimateWorksheetTest::accountingTexts()
{
    PDFEstimateWorksheet worksheet;
    worksheet.job.client = QString::fromUtf8("Owner\xE2\x80\x99s Group");
    worksheet.job.projectName = QString::fromUtf8("Lot \xE2\x80\x9C" "B\xE2\x80\x9D \xE2\x80\x94 lighting");
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "emt", "3/4\" EMT conduit", PDFCostCategory::Material, 120.0, "ft", 1.1, QString(), QString(), QString(), QString() });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "pvc", "2\" PVC Sch 40", PDFCostCategory::Material, 80.0, "ft", 2.3, QString(), QString(), QString(), QString() });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "base", "24\" dia. pole base, \"heavy\"", PDFCostCategory::Material, 4.0, "ea", 310.0, QString(), QString(), QString(), QString() });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "pole", QString::fromUtf8("Pole \xE2\x80\x93 20 ft, 4000\xC2\xA0K \xE2\x84\xA2 \xE2\x82\xAC \xC3\xA9 \xE2\x89\xA4 5\xE2\x80\xB3"), PDFCostCategory::Material, 4.0, "ea", 900.0, QString(), QString(), QString(), QString() });
    const PDFWorksheetResult result = worksheet.calculate(PDFEstimate());

    // Item names keep the inch mark
    QStringList used;
    QCOMPARE(PDFAccountingExport::makeItemName("3/4\" EMT", used), QString("3/4\" EMT"));

    PDFAccountingExportSettings settings;
    settings.date = QDate(2026, 3, 9);

    // CSV files: the texts as they are, quoted
    settings.format = PDFAccountingFormat::QuickBooksOnlineEstimate;
    const QByteArray estimateCsv = PDFAccountingExport::createFile(result, worksheet.job, settings);
    QVERIFY(estimateCsv.contains("\"3/4\"\" EMT conduit\""));
    std::vector<QStringList> table = readCsv(estimateCsv);
    QCOMPARE(table.size(), size_t(5));
    QCOMPARE(table[1][6], QString("3/4\" EMT conduit"));
    QCOMPARE(table[1][7], QString("3/4\" EMT conduit"));
    QCOMPARE(table[2][6], QString("2\" PVC Sch 40"));
    QCOMPARE(table[3][6], QString("24\" dia. pole base, \"heavy\""));
    QCOMPARE(table[4][7], worksheet.extraLines[3].description);
    QCOMPARE(table[1][1], worksheet.job.client);

    settings.format = PDFAccountingFormat::QuickBooksOnlineItems;
    table = readCsv(PDFAccountingExport::createFile(result, worksheet.job, settings));
    QCOMPARE(table[2][0], QString("2\" PVC Sch 40"));

    settings.format = PDFAccountingFormat::Buildertrend;
    table = readCsv(PDFAccountingExport::createFile(result, worksheet.job, settings));
    QCOMPARE(table[1][0], QString("3/4\" EMT conduit"));
    QCOMPARE(table[1][2], QString("3/4\" EMT conduit"));

    // IIF has no quoting of a quote inside of a field: the inch mark is written as "in.", never as the foot mark
    settings.format = PDFAccountingFormat::QuickBooksDesktop;
    const QByteArray iif = PDFAccountingExport::createFile(result, worksheet.job, settings);
    QVERIFY(!iif.contains('"'));
    QVERIFY(!iif.contains("3/4'"));
    QVERIFY(!iif.contains("2'"));
    QVERIFY(!iif.contains("24'"));
    QVERIFY(iif.contains("\t3/4 in. EMT conduit\t"));
    QVERIFY(iif.contains("\t2 in. PVC Sch 40\t"));
    QVERIFY(iif.contains("\t24 in. dia. pole base, 'heavy'\t"));

    // Items of the splits are the items of the list
    QStringList itemNames;
    for (const QByteArray& line : iif.split('\n'))
    {
        const QList<QByteArray> fields = line.trimmed().split('\t');
        if (fields.front() == "INVITEM")
        {
            QVERIFY(fields[1].size() <= 31);
            QVERIFY(!itemNames.contains(QString::fromLatin1(fields[1]), Qt::CaseInsensitive));
            itemNames << QString::fromLatin1(fields[1]);
        }
        else if (fields.front() == "SPL")
        {
            QVERIFY(itemNames.contains(QString::fromLatin1(fields[11])));
        }
    }
    QCOMPARE(itemNames.size(), 4);

    // Code page 1252 of Windows: typographic punctuation is kept, other characters are replaced by similar ones
    QVERIFY(iif.contains(QByteArray("Owner\x92s Group")));
    QVERIFY(iif.contains(QByteArray("Lot \x93" "B\x94 \x97 lighting")));
    QVERIFY2(iif.contains(QByteArray("Pole \x96 20 ft, 4000 K \x99 \x80 \xE9 <= 5 in.\t")), iif.constData());
    QVERIFY(!iif.contains('?'));

    // A character without a similar one in the code page
    PDFWorksheetJob otherJob;
    otherJob.client = QString::fromUtf8("\xCE\xA9 Electric");
    QVERIFY(PDFAccountingExport::createFile(result, otherJob, settings).contains("\t? Electric\t"));

    // Names, which differ only in the inch mark and its replacement
    QStringList names;
    PDFEstimateWorksheet sameNames;
    sameNames.extraLines.push_back(PDFWorksheetExtraLine{ "a", "2\" PVC", PDFCostCategory::Material, 1.0, "ft", 2.0, QString(), QString(), QString(), QString() });
    sameNames.extraLines.push_back(PDFWorksheetExtraLine{ "b", "2 in. PVC", PDFCostCategory::Material, 1.0, "ft", 3.0, QString(), QString(), QString(), QString() });
    for (const QByteArray& line : PDFAccountingExport::createFile(sameNames.calculate(PDFEstimate()), PDFWorksheetJob(), settings).split('\n'))
    {
        const QList<QByteArray> fields = line.trimmed().split('\t');
        if (fields.front() == "INVITEM")
        {
            names << QString::fromLatin1(fields[1]);
        }
    }
    QCOMPARE(names, QStringList({ "2 in. PVC", "2 in. PVC 2" }));
}

void EstimateWorksheetTest::accountingCentsOfParts()
{
    // Base bid 1000.004 and an accepted alternate 500.004: the bid is 1500.01, not 1000.00 + 500.00
    for (const bool deduct : { false, true })
    {
        PDFWorksheetResult result;
        PDFWorksheetRow baseRow;
        baseRow.extraLineId = "base";
        baseRow.description = "Poles";
        baseRow.quantity = 1.0;
        baseRow.unit = "ls";
        baseRow.unitCost = baseRow.total = deduct ? 1000.006 : 1000.004;
        PDFWorksheetRow alternateRow = baseRow;
        alternateRow.extraLineId = "alternate";
        alternateRow.description = "Bollards";
        alternateRow.alternateId = "alt";
        alternateRow.unitCost = alternateRow.total = 500.004;
        result.rows = { baseRow, alternateRow };
        result.base.cost = result.base.total = baseRow.total;
        result.base.lineCount = 1;
        PDFWorksheetResult::AlternateTotal alternate;
        alternate.alternate = PDFWorksheetAlternate{ "alt", "Bollards", deduct, true };
        alternate.totals.cost = alternate.totals.total = alternateRow.total;
        alternate.totals.lineCount = 1;
        alternate.amount = deduct ? -alternateRow.total : alternateRow.total;
        result.alternates.push_back(alternate);
        result.acceptedAlternates = alternate.amount;
        result.total = result.base.total + result.acceptedAlternates;
        const PDFReal total = std::round(result.total * 100.0) / 100.0;
        QCOMPARE(total, deduct ? 500.0 : 1500.01);

        for (const bool markupsAsLines : { false, true })
        {
            PDFAccountingExportSettings settings;
            settings.markupsAsLines = markupsAsLines;
            PDFReal sum = 0.0;
            for (const PDFAccountingLine& line : PDFAccountingExport::createLines(result, settings))
            {
                sum += line.amount;
            }
            QCOMPARE(qRound64(sum * 100.0), qRound64(total * 100.0));

            const QByteArray iif = PDFAccountingExport::createIif(result, PDFWorksheetJob(), settings);
            QVERIFY(iif.contains(QString("\tCustomer\t%1\t").arg(total, 0, 'f', 2).toLatin1()));
        }
    }

    // A worksheet with many accepted alternates
    PDFEstimateWorksheet worksheet;
    worksheet.overheadProfitPercent = 11.11;
    worksheet.materialTaxPercent = 8.875;
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "base", "Poles", PDFCostCategory::Material, 3.0, "ea", 333.335, QString(), QString(), QString(), QString() });
    for (int i = 0; i < 12; ++i)
    {
        const QString id = QString("alt%1").arg(i);
        worksheet.alternates.push_back(PDFWorksheetAlternate{ id, QString("Option %1").arg(i + 1), i % 5 == 4, true });
        worksheet.extraLines.push_back(PDFWorksheetExtraLine{ id, QString("Item %1").arg(i + 1), PDFCostCategory::Material, 7.0, "ea", 12.3449 + 0.0101 * i, QString(), QString(), id, QString() });
    }
    const PDFWorksheetResult result = worksheet.calculate(PDFEstimate());
    for (const bool markupsAsLines : { false, true })
    {
        PDFAccountingExportSettings settings;
        settings.markupsAsLines = markupsAsLines;
        PDFReal sum = 0.0;
        for (const PDFAccountingLine& line : PDFAccountingExport::createLines(result, settings))
        {
            sum += line.amount;
        }
        QCOMPARE(qRound64(sum * 100.0), qRound64(result.total * 100.0));
    }
}

QTEST_MAIN(EstimateWorksheetTest)

#include "tst_estimateworksheettest.moc"
