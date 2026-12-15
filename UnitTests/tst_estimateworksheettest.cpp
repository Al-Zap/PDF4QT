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
#include "pdfmarkupslistwidget.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"

#include <QtTest>
#include <QBuffer>
#include <QLabel>
#include <QComboBox>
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

    QTemporaryDir m_temporaryDirectory;
};

void EstimateWorksheetTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    QLocale::setDefault(QLocale::c());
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

QTEST_MAIN(EstimateWorksheetTest)

#include "tst_estimateworksheettest.moc"
