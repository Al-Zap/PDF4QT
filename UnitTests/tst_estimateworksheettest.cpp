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
#include "pdfestimatelibrarydialog.h"
#include "pdfquotecheck.h"
#include "pdfplanreview.h"
#include "pdfaccountingexport.h"
#include "pdfaccountingexportdialog.h"
#include "pdfmarkupslistwidget.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumenttextflow.h"
#include "pdfdocumentwriter.h"

#include <QFontDatabase>
#include <QtTest>
#include <QBuffer>
#include <QLabel>
#include <QComboBox>
#include <QDateEdit>
#include <QSettings>
#include <QTreeView>
#include <QMenu>
#include <QLineEdit>
#include <QTextEdit>
#include <QCheckBox>
#include <QClipboard>
#include <QSpinBox>
#include <QPushButton>
#include <QTableWidget>
#include <QDoubleSpinBox>
#include <QListWidget>
#include <QMessageBox>
#include <QScrollBar>
#include <QTimer>
#include <QTemporaryDir>
#include <QStandardItemModel>
#include <QXmlStreamReader>
#include <QRegularExpression>

#include <map>
#include <numeric>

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
    void takeoffChangedAfterQuantity();
    void mergeChanges();
    void laborFollowsItem();
    void laborFollowsStateOfItem();
    void laborInSellPrice();
    void laborOfItemWithZeroQuantity();
    void centsOfBidParts();
    void scopeOfMoreTakeoffRows();
    void ruleLinesStayInBaseBid();
    void unknownLaborFactors();
    void dialogLaborOfLibraryLine();
    void dialogLaborBackToItem();
    void dialogGroupTotalsAndUnitCosts();
    void dialogNewLineWithoutCurrentRow();
    void dialogMenuKeepsAmpersand();
    void dialogQuestions();
    void uniqueAlternateNames();
    void dialogTaxRateOfLibrary();
    void dialogAlternateNames();
    void dialogNumbersOfOtherLocales();
    void extraLinesAndMarkups();
    void alternates();
    void grouping();
    void documentStorage();
    void xlsxWorkbook();
    void proposal();
    void proposalPages();
    void smallJobRules();
    void smallJobRulesWithAlternates();
    void scopeFollowsWorksheet();
    void itemizedProposal();
    void lumpSumQuote();
    void quoteCheck();
    void quoteCheckOfUnfinishedPrices();
    void dialogEdits();
    void dialogRatesJobAlternates();
    void dialogQuoteAndSmallJobs();
    void dialogKeepsChangesAndPlace();
    void dialogUndo();
    void markupsListWidget();
    void accountingLines();
    void accountingFiles();
    void accountingTextsAndRounding();
    void accountingDialog();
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

void EstimateWorksheetTest::takeoffChangedAfterQuantity()
{
    const PDFEstimateLibrary library = createLibrary();
    PDFEstimate estimate = createEstimate(library);
    pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, PDFEstimateWorksheet(), library, nullptr);
    const int pole = findRow(dialog.getResult(), "Pole, 20 ft");
    QVERIFY(pole >= 0);
    dialog.setQuantity(pole, 5.0);
    QVERIFY(dialog.getResult().changedTakeoffItems.isEmpty());

    // The quantity of the takeoff, for which the quantity was typed, is kept in the job
    PDFEstimateWorksheet worksheet = PDFEstimateWorksheet::fromJson(dialog.getWorksheet().toJson());
    QVERIFY(worksheet == dialog.getWorksheet());
    QCOMPARE(worksheet.overrides.size(), size_t(1));
    QCOMPARE(worksheet.overrides[0].takeoffQuantity, 4.0);

    // The plan has more poles now, the check of the quote says it
    estimate.lines[dialog.getResult().rows[pole].estimateLineIndex].quantity = 9.0;
    dialog.setEstimate(estimate);
    QCOMPARE(dialog.getResult().rows[pole].quantity, 5.0);
    const PDFWorksheetResult result = worksheet.calculate(estimate);
    QVERIFY(result.rows[pole].takeoffChanged);
    QCOMPARE(result.changedTakeoffItems.size(), 1);
    QVERIFY(result.changedTakeoffItems.front().contains("5 typed when the plan had 4, now it has 9"));
    const PDFQuoteCheckIssues issues = PDFQuoteCheck::check(result, PDFWorksheetJob(), PDFQuoteCheckInputs());
    QVERIFY(std::any_of(issues.cbegin(), issues.cend(), [](const PDFQuoteCheckIssue& issue) { return issue.severity == PDFQuoteCheckIssue::Severity::Warning && issue.message.contains("now it has 9"); }));

    // Not a warning: an excluded line, a quantity typed again, jobs of the older versions
    worksheet.overrides[0].excluded = true;
    QVERIFY(worksheet.calculate(estimate).changedTakeoffItems.isEmpty());
    dialog.setQuantity(pole, 6.0);
    QVERIFY(dialog.getResult().changedTakeoffItems.isEmpty());
    worksheet.overrides[0].excluded = false;
    worksheet.overrides[0].takeoffQuantity = qQNaN();
    QVERIFY(worksheet.calculate(estimate).changedTakeoffItems.isEmpty());

    // The quantity of the takeoff again
    dialog.setQuantity(pole, qQNaN());
    QVERIFY(dialog.getWorksheet().overrides.empty());
}

void EstimateWorksheetTest::mergeChanges()
{
    auto createLine = [](const QString& id, PDFReal cost)
    {
        PDFWorksheetExtraLine line;
        line.id = id;
        line.description = id;
        line.unitCost = cost;
        return line;
    };

    PDFEstimateWorksheet base;
    base.extraLines = { createLine("permit", 450.0), createLine("lift", 275.0), createLine("survey", 100.0) };
    base.getOverride("pole").quantity = 5.0;
    base.getOverride("fixture").unitCost = 700.0;
    base.alternates.push_back(PDFWorksheetAlternate{ "alt1", "LED upgrade", false, false });
    base.job.projectName = "Devon Park";
    base.job.addenda = "Addendum 1";
    base.job.addendaReviewed = true;
    base.notToExceed["Trench"] = 100.0;

    PDFEstimateWorksheet own = base;
    own.extraLines[0].unitCost = 500.0;
    own.extraLines.erase(own.extraLines.begin() + 1);
    own.extraLines.push_back(createLine("own", 1.0));
    own.getOverride("pole").unitCost = 900.0;
    own.getOverride("wire").excluded = true;
    own.job.client = "Turner";
    own.materialTaxPercent = 6.0;
    own.notToExceed["Conduit"] = 50.0;

    PDFEstimateWorksheet other = base;
    other.extraLines[2].unitCost = 120.0;
    other.extraLines.push_back(createLine("other", 2.0));
    other.getOverride("pole").quantity = 8.0;
    other.getOverride("pole").takeoffQuantity = 7.0;
    other.getOverride("fixture").unitCost = qQNaN();
    other.alternates[0].accepted = true;
    other.alternates.push_back(PDFWorksheetAlternate{ "alt2", "No restoration", true, false });
    other.job.projectName = "Devon Park Phase 2";
    other.job.addenda = "Addendum 1\nAddendum 2";
    other.job.addendaReviewed = false;
    other.contingencyPercent = 5.0;
    other.notToExceed.erase("Trench");

    // The changes of both are in the result, whoever saves first
    for (const bool isSwapped : { false, true })
    {
        const PDFEstimateWorksheet merged = isSwapped ? PDFEstimateWorksheet::merge(base, other, own) : PDFEstimateWorksheet::merge(base, own, other);
        QStringList ids;
        for (const PDFWorksheetExtraLine& line : merged.extraLines)
        {
            ids << line.id;
        }
        ids.sort();
        QCOMPARE(ids, QStringList({ "other", "own", "permit", "survey" }));
        PDFEstimateWorksheet lines = merged;
        QCOMPARE(lines.findExtraLine("permit")->unitCost, 500.0);
        QCOMPARE(lines.findExtraLine("survey")->unitCost, 120.0);
        QVERIFY(merged.findOverride("pole"));
        QCOMPARE(merged.findOverride("pole")->quantity, 8.0);
        QCOMPARE(merged.findOverride("pole")->takeoffQuantity, 7.0);
        QCOMPARE(merged.findOverride("pole")->unitCost, 900.0);
        QVERIFY(!merged.findOverride("fixture"));
        QVERIFY(merged.findOverride("wire") && merged.findOverride("wire")->excluded);
        QCOMPARE(merged.alternates.size(), size_t(2));
        QVERIFY(merged.findAlternate("alt1")->accepted);
        QCOMPARE(merged.job.projectName, QString("Devon Park Phase 2"));
        QCOMPARE(merged.job.client, QString("Turner"));
        QCOMPARE(merged.job.addenda, QString("Addendum 1\nAddendum 2"));
        QVERIFY(!merged.job.addendaReviewed);
        QCOMPARE(merged.materialTaxPercent, 6.0);
        QVERIFY(std::isnan(merged.overheadProfitPercent));
        QCOMPARE(merged.contingencyPercent, 5.0);
        QCOMPARE(merged.notToExceed.size(), size_t(1));
        QCOMPARE(merged.notToExceed.at("Conduit"), 50.0);
    }

    // The same value changed in both places: the own one wins
    own.job.projectName = "Own";
    QCOMPARE(PDFEstimateWorksheet::merge(base, own, other).job.projectName, QString("Own"));

    // Nothing to merge
    QVERIFY(PDFEstimateWorksheet::merge(base, own, base) == own);
    QVERIFY(PDFEstimateWorksheet::merge(base, base, other) == other);

    // All fields of the job are merged: a new field of the job must be added to merge too
    PDFEstimateWorksheet client = base;
    client.job.client = "Client";
    PDFEstimateWorksheet all = base;
    all.job = PDFWorksheetJob{ "a", "b", QString(), "c", "d", "e", "f", "g", "h", "i", "j", "k", 77, true, true, "l", "m", "n", "o", "p", "q", true, "r" };
    PDFEstimateWorksheet expected = all;
    expected.job.client = "Client";
    QVERIFY(PDFEstimateWorksheet::merge(base, client, all) == expected);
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

void EstimateWorksheetTest::laborOfItemWithZeroQuantity()
{
    // The formula of the pull box gives none, the estimator types two in the job
    PDFEstimateLibrary library = createLibrary();
    library.crews = { PDFLaborCrew{ "crew", "Lighting crew", 80.0 } };
    PDFCostItem box{ "box", "Pull box", PDFCostCategory::Material, "ea", 100.0 };
    box.laborHours = 1.5;
    library.items.push_back(box);
    PDFAssemblyComponent boxComponent;
    boxComponent.itemId = "box";
    boxComponent.formula = "0 * [LengthFt]";
    boxComponent.wastePercent = 25.0;
    library.assemblies[1].components.push_back(boxComponent);
    PDFAssemblyComponent hoursComponent;
    hoursComponent.itemId = "labor";
    hoursComponent.formula = "0 * [LengthFt]";
    library.assemblies[1].components.push_back(hoursComponent);
    const PDFEstimate estimate = createEstimate(library);

    PDFEstimateWorksheet worksheet;
    PDFWorksheetResult result = worksheet.calculate(estimate);
    const int boxRow = findRow(result, "Pull box");
    QVERIFY(boxRow >= 0);
    QCOMPARE(result.rows[boxRow].quantity, 0.0);
    QCOMPARE(result.rows[boxRow + 1].description, QString("Lighting crew"));
    QCOMPARE(result.rows[boxRow + 1].quantity, 0.0);

    // 2.5 boxes with the waste of 25 % are 2 installed ones: 3 hours
    worksheet.getOverride(result.rows[boxRow].key).quantity = 2.5;
    result = worksheet.calculate(estimate);
    QCOMPARE(result.rows[boxRow + 1].quantity, 3.0);
    QCOMPARE(result.rows[boxRow + 1].laborHours, 3.0);
    QCOMPARE(result.rows[boxRow + 1].total, 240.0);
    QVERIFY(qFuzzyCompare(result.base.total, worksheet.calculate(createEstimate(createLibrary())).base.total + 250.0 + 240.0));

    // Hours of a labor item typed over zero are labor hours
    const int hoursRow = boxRow + 2;
    QCOMPARE(result.rows[hoursRow].description, QString("Electrician"));
    worksheet.getOverride(result.rows[hoursRow].key).quantity = 4.0;
    result = worksheet.calculate(estimate);
    QCOMPARE(result.rows[hoursRow].laborHours, 4.0);
    QVERIFY(qFuzzyCompare(result.base.laborHours, 12.0 + 3.0 + 4.0));
}

void EstimateWorksheetTest::centsOfBidParts()
{
    // Each part is a fraction of a cent over whole dollars: the printed total is the sum of the printed parts
    PDFEstimateWorksheet worksheet;
    worksheet.alternates = { PDFWorksheetAlternate{ "alt", "Extra pole", false, true }, PDFWorksheetAlternate{ "deduct", "No patching", true, true } };
    PDFWorksheetExtraLine baseLine;
    baseLine.id = "base";
    baseLine.description = "Permit";
    baseLine.unitCost = 1000.004;
    PDFWorksheetExtraLine alternateLine = baseLine;
    alternateLine.id = "line";
    alternateLine.unitCost = 500.004;
    alternateLine.alternateId = "alt";
    PDFWorksheetExtraLine deductLine = baseLine;
    deductLine.id = "patching";
    deductLine.unitCost = 100.006;
    deductLine.alternateId = "deduct";
    worksheet.extraLines = { baseLine, alternateLine, deductLine };

    const PDFWorksheetResult result = worksheet.calculate(PDFEstimate());
    QCOMPARE(PDFEstimator::formatCurrency(result.base.total), QString("$1,000.00"));
    QCOMPARE(PDFEstimator::formatCurrency(result.alternates[0].amount), QString("$500.00"));
    QCOMPARE(PDFEstimator::formatCurrency(result.alternates[1].amount), PDFEstimator::formatCurrency(-100.01));
    QCOMPARE(PDFEstimator::formatCurrency(result.total), QString("$1,399.99"));

    // Excel rounds the parts too, when it computes the workbook again
    const std::map<QString, QByteArray> files = readZipArchive(PDFEstimateWorksheet::createXlsx(result, PDFWorksheetJob()));
    const std::map<QString, QString> summary = readSheet(files.at("xl/worksheets/sheet2.xml"));
    const int roundedCount = int(std::count_if(summary.cbegin(), summary.cend(), [](const auto& cell) { return cell.second.contains("ROUND("); }));
    QCOMPARE(roundedCount, 3);

    // The minimum charge is still reached exactly
    PDFEstimate estimate;
    estimate.smallJobRules.minimumCharge = 2500.0;
    worksheet.overheadProfitPercent = 13.7;
    worksheet.bondPercent = 1.3;
    QCOMPARE(PDFEstimator::formatCurrency(worksheet.calculate(estimate).total), QString("$2,500.00"));
}

void EstimateWorksheetTest::scopeOfMoreTakeoffRows()
{
    // The same trench is measured in feet on one sheet and in yards on another one
    PDFMarkupsSummaryItem feet;
    feet.label = "Trench";
    feet.kind = PDFMarkupKind::Length;
    feet.count = 1;
    feet.length = 100.0;
    feet.lengthUnit = "ft";
    feet.hasLength = true;
    PDFMarkupsSummaryItem yards = feet;
    yards.length = 50.0;
    yards.lengthUnit = "yd";
    const PDFEstimate estimate = PDFEstimator::calculate(createLibrary(), PDFMarkupsSummaryItems{ feet, yards });

    PDFWorksheetResult result = PDFEstimateWorksheet().calculate(estimate);
    QCOMPARE(result.scopeLines.size(), size_t(1));
    QVERIFY(qFuzzyCompare(result.scopeLines[0].quantity, 250.0));
    QVERIFY(qFuzzyCompare(result.scopeLines[0].unitPrice, 4.25));
    QVERIFY(qFuzzyCompare(result.base.total, 250.0 * 4.25));

    // A row priced by two assemblies is one row of the scope
    PDFEstimateLibrary library = createLibrary();
    PDFAssembly second = library.assemblies[1];
    second.id = "trench2";
    library.assemblies.push_back(second);
    result = PDFEstimateWorksheet().calculate(PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ feet }));
    QCOMPARE(result.scopeLines.size(), size_t(1));
    QVERIFY(qFuzzyCompare(result.scopeLines[0].quantity, 100.0));
}

void EstimateWorksheetTest::ruleLinesStayInBaseBid()
{
    PDFEstimateLibrary library = createLibrary();
    library.smallJobRules.travelPerCrewDay = 150.0;
    library.smallJobRules.crewDayHours = 8.0;
    const PDFEstimate estimate = createEstimate(library);

    PDFEstimateWorksheet worksheet;
    worksheet.alternates = { PDFWorksheetAlternate{ "alt", "Alternate 1" } };
    const PDFWorksheetResult original = worksheet.calculate(estimate);
    const int travel = findRow(original, "Travel");
    const int pole = findRow(original, "Pole, 20 ft");
    QVERIFY(travel >= 0 && pole >= 0);

    // The travel is a cost of the whole job, an alternate is not stored for it
    worksheet.setLineState(estimate, { travel, pole }, std::nullopt, QString("Phase 1"), QString("alt"));
    const PDFWorksheetResult result = worksheet.calculate(estimate);
    QVERIFY(result.rows[travel].alternateId.isEmpty());
    QCOMPARE(result.rows[travel].phase, QString("Phase 1"));
    QCOMPARE(result.rows[pole].alternateId, QString("alt"));
    QVERIFY(worksheet.findOverride(original.rows[travel].key)->alternateId.isEmpty());

    pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, worksheet, library, nullptr);
    QStandardItemModel* model = dialog.getModel();
    QVERIFY(!model->itemFromIndex(dialog.findIndex(travel, pdfviewer::PDFEstimateWorksheetDialog::AlternateColumn))->isEditable());
    QCOMPARE(PDFEstimateWorksheet::getGroupName(result, result.rows[travel], PDFWorksheetGrouping::Item), QString("Small Job Rules"));
    QVERIFY(model->itemFromIndex(dialog.findIndex(pole, pdfviewer::PDFEstimateWorksheetDialog::AlternateColumn))->isEditable());
}

void EstimateWorksheetTest::unknownLaborFactors()
{
    PDFEstimateLibrary library = createLibrary();
    PDFLaborFactor night;
    night.id = "night";
    night.name = "Night";
    night.percent = 25.0;
    library.laborFactors = { night };

    auto calculate = [&library](const QString& factor)
    {
        PDFMarkupsSummaryItem count;
        count.label = "A1";
        count.kind = PDFMarkupKind::Count;
        count.count = 4;
        count.markupIndices = { 0 };
        PDFMarkupsListItem markup;
        markup.kind = PDFMarkupKind::Count;
        PDFTakeoffProperty property;
        property.name = PDFEstimator::LABOR_FACTOR_PROPERTY;
        property.value = factor;
        markup.takeoffInputs = { property };
        const PDFMarkupsListItems markups = { markup };
        return PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ count }, &markups);
    };

    PDFEstimate estimate = calculate("Night");
    QVERIFY(qFuzzyCompare(estimate.laborHours, 15.0));
    QVERIFY(estimate.unknownLaborFactors.isEmpty());
    QVERIFY(calculate("1.5").unknownLaborFactors.isEmpty());

    // A misspelled factor is not silently left out of the price
    estimate = calculate("Nihgt");
    QVERIFY(qFuzzyCompare(estimate.laborHours, 12.0));
    QCOMPARE(estimate.unknownLaborFactors, QStringList() << "A1: Nihgt");
    const PDFWorksheetResult result = PDFEstimateWorksheet().calculate(estimate);
    QVERIFY(PDFQuoteCheck::getText(PDFQuoteCheck::check(result, PDFWorksheetJob(), PDFQuoteCheckInputs())).contains("A1: Nihgt"));
}

void EstimateWorksheetTest::dialogLaborOfLibraryLine()
{
    PDFEstimateLibrary library = createLibrary();
    library.crews = { PDFLaborCrew{ "crew", "Lighting crew", 80.0 } };
    library.items[1].laborHours = 2.0;  // pole: 2 hours each
    const PDFEstimate estimate = createEstimate(createLibrary());
    pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, PDFEstimateWorksheet(), library, nullptr);
    const QString alternate = dialog.addAlternate("Alternate 1", false);

    // A pole added from the library is installed by the crew, as the poles of the takeoff
    const QString id = dialog.addLibraryItem("pole");
    const int poleRow = int(estimate.lines.size());
    const int laborRow = poleRow + 1;
    QCOMPARE(dialog.getResult().rows.size(), size_t(laborRow + 1));
    QCOMPARE(dialog.getResult().rows[poleRow].extraLineId, id);
    QCOMPARE(dialog.getResult().rows[laborRow].description, QString("Lighting crew"));
    QCOMPARE(dialog.getResult().rows[laborRow].category, PDFCostCategory::Labor);
    QCOMPARE(dialog.getResult().rows[laborRow].total, 160.0);
    QVERIFY(qFuzzyCompare(dialog.getResult().base.total, estimate.total + 900.0 + 160.0));

    // The labor follows the quantity, the phase and the alternate of the pole
    dialog.setQuantity(poleRow, 5.0);
    QCOMPARE(dialog.getResult().rows[laborRow].quantity, 10.0);
    QCOMPARE(dialog.getResult().rows[laborRow].laborHours, 10.0);
    dialog.setPhase(poleRow, "Phase 2");
    dialog.setAlternate(poleRow, alternate);
    QCOMPARE(dialog.getResult().rows[laborRow].phase, QString("Phase 2"));
    QCOMPARE(dialog.getResult().rows[laborRow].alternateId, alternate);
    QVERIFY(qFuzzyCompare(dialog.getResult().alternates[0].totals.total, 5.0 * 900.0 + 800.0));

    // Stored with the job
    bool ok = false;
    const PDFEstimateWorksheet stored = PDFEstimateWorksheet::fromJson(dialog.getWorksheet().toJson(), &ok);
    QVERIFY(ok);
    QVERIFY(stored == dialog.getWorksheet());

    // Typed hours don't follow the pole any more
    dialog.setQuantity(laborRow, 7.0);
    dialog.setQuantity(poleRow, 1.0);
    QCOMPARE(dialog.getResult().rows[laborRow].quantity, 7.0);

    // The labor goes with its pole
    dialog.removeExtraLine(id);
    QVERIFY(dialog.getWorksheet().extraLines.empty());

    // An all-in sell price has the labor in it
    library.pricing = PDFEstimatePricing::Sell;
    library.items[1].sellPrice = 1500.0;
    pdfviewer::PDFEstimateWorksheetDialog sellDialog(estimate, PDFEstimateWorksheet(), library, nullptr);
    sellDialog.addLibraryItem("pole");
    QCOMPARE(sellDialog.getWorksheet().extraLines.size(), size_t(1));
    QCOMPARE(sellDialog.getWorksheet().extraLines[0].unitCost, 1500.0);
}

void EstimateWorksheetTest::dialogLaborBackToItem()
{
    PDFEstimateLibrary library = createLibrary();
    library.crews = { PDFLaborCrew{ "crew", "Lighting crew", 80.0 } };
    library.items[0].laborHours = 2.0;
    const PDFEstimate estimate = createEstimate(library);
    pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, PDFEstimateWorksheet(), library, nullptr);

    // Six fixtures instead of four need 12 hours, the estimator keeps the 8 hours of the takeoff
    const int fixture = findRow(dialog.getResult(), "LED area light");
    dialog.setQuantity(fixture, 6.0);
    QCOMPARE(dialog.getResult().rows[fixture + 1].quantity, 12.0);
    dialog.setQuantity(fixture + 1, 8.0);
    QCOMPARE(dialog.getResult().rows[fixture + 1].quantity, 8.0);
    QVERIFY(dialog.getResult().rows[fixture + 1].quantityOverridden);

    // The hours following the fixtures typed again are not a change
    dialog.setQuantity(fixture + 1, 12.0);
    QVERIFY(!dialog.getResult().rows[fixture + 1].quantityOverridden);
}

void EstimateWorksheetTest::dialogGroupTotalsAndUnitCosts()
{
    using Dialog = pdfviewer::PDFEstimateWorksheetDialog;
    PDFEstimateLibrary library = createLibrary();
    library.items[4].unitCost = 0.085;  // wire
    const PDFEstimate estimate = createEstimate(library);
    Dialog dialog(estimate, PDFEstimateWorksheet(), library, nullptr);
    QStandardItemModel* model = dialog.getModel();

    // Fractions of a cent are shown, $0.09 x 300 ft is not $25.50
    const int wire = findRow(dialog.getResult(), "THHN #10");
    QCOMPARE(dialog.findIndex(wire, Dialog::UnitCostColumn).data().toString(), QString("$0.085"));
    QCOMPARE(dialog.findIndex(wire, Dialog::TotalColumn).data().toString(), QString("$25.50"));
    const std::vector<QStringList> table = PDFEstimateWorksheet::createTable(dialog.getResult());
    QCOMPARE(table[wire + 1][5], QString("$0.085"));

    // A group shows what it adds to the bid: neither an option nor an alternate, which is not accepted
    QCOMPARE(model->item(0, Dialog::TotalColumn)->text(), QString("$7,400.00"));
    const QString option = dialog.addAlternate("Better poles", false, true);
    const int pole = findRow(dialog.getResult(), "Pole, 20 ft");
    dialog.setAlternate(pole, option);
    QCOMPARE(model->item(0, Dialog::TotalColumn)->text(), QString("$3,800.00"));

    // The groups of the alternates show their own costs
    dialog.setGrouping(PDFWorksheetGrouping::Alternate);
    bool isFound = false;
    for (int row = 0; row < model->rowCount(); ++row)
    {
        if (model->item(row, 0)->text().startsWith("Better poles"))
        {
            isFound = true;
            QCOMPARE(model->item(row, Dialog::TotalColumn)->text(), QString("$3,600.00"));
        }
    }
    QVERIFY(isFound);
}

void EstimateWorksheetTest::dialogNewLineWithoutCurrentRow()
{
    // The first row is in an option. A line added without a selected row goes to the base bid.
    const PDFEstimateLibrary library = createLibrary();
    const PDFEstimate estimate = createEstimate(library);
    PDFEstimateWorksheet worksheet;
    worksheet.alternates = { PDFWorksheetAlternate{ "option", "Option 1", false, false, true } };
    worksheet.setLineState(estimate, { 0 }, std::nullopt, QString("Phase 3"), QString("option"));
    pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, worksheet, library, nullptr);
    QTreeView* view = dialog.findChild<QTreeView*>("worksheetView");
    QVERIFY(view);
    view->setCurrentIndex(QModelIndex());
    dialog.findChild<QPushButton*>("worksheetAddLineButton")->click();
    QCOMPARE(dialog.getWorksheet().extraLines.size(), size_t(1));
    QVERIFY(dialog.getWorksheet().extraLines[0].alternateId.isEmpty());
    QVERIFY(dialog.getWorksheet().extraLines[0].phase.isEmpty());
}

void EstimateWorksheetTest::dialogMenuKeepsAmpersand()
{
    // An ampersand of a name is no shortcut of the menu, it was not shown
    const PDFEstimateLibrary library = createLibrary();
    const PDFEstimate estimate = createEstimate(library);
    PDFEstimateWorksheet worksheet;
    worksheet.alternates = { PDFWorksheetAlternate{ "alternate", "Smith & Sons", false, false, false } };
    pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, worksheet, library, nullptr);
    QTreeView* view = dialog.getView();
    view->setCurrentIndex(dialog.findIndex(0, pdfviewer::PDFEstimateWorksheetDialog::QuantityColumn));

    QStringList texts;
    QTimer::singleShot(0, &dialog, [&texts]()
    {
        if (QMenu* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget()))
        {
            for (const QMenu* submenu : menu->findChildren<QMenu*>())
            {
                for (const QAction* action : submenu->actions())
                {
                    texts << action->text();
                }
            }
            menu->close();
        }
    });
    Q_EMIT view->customContextMenuRequested(QPoint(5, 5));
    QVERIFY2(texts.contains("Smith && Sons"), qPrintable(texts.join("; ")));
}

void EstimateWorksheetTest::dialogQuestions()
{
    // Reset Changes without a selected line removes the changes of lines no longer in the takeoff, but not silently
    const PDFEstimateLibrary library = createLibrary();
    const PDFEstimate estimate = createEstimate(library);
    PDFEstimateWorksheet worksheet;
    worksheet.getOverride("gone|A9|a9|fixture").quantity = 5.0;
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "permit", "Permit", PDFCostCategory::Other, 1.0, "ls", 100.0, QString(), QString(), QString(), QString() });
    pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, worksheet, library, nullptr);
    QTreeView* view = dialog.getView();
    QPushButton* resetButton = dialog.findChild<QPushButton*>("worksheetResetButton");
    QVERIFY(resetButton);

    int messageCount = 0;
    auto answer = [&messageCount](QMessageBox::StandardButton button)
    {
        QTimer::singleShot(0, [&messageCount, button]()
        {
            if (QMessageBox* messageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
            {
                ++messageCount;
                messageBox->button(button)->click();
            }
        });
    };

    // Only a line not on the plan is selected: nothing to reset
    QVERIFY(dialog.selectRow(-1, "permit"));
    answer(QMessageBox::Ok);
    resetButton->click();
    QCOMPARE(messageCount, 1);
    QCOMPARE(dialog.getWorksheet().overrides.size(), size_t(1));

    view->selectionModel()->clear();
    answer(QMessageBox::No);
    resetButton->click();
    QCOMPARE(messageCount, 2);
    QCOMPARE(dialog.getWorksheet().overrides.size(), size_t(1));
    answer(QMessageBox::Yes);
    resetButton->click();
    QCOMPARE(messageCount, 3);
    QVERIFY(dialog.getWorksheet().overrides.empty());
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
    dialog.addAlternate("ALTERNATE 2", false);
    QCOMPARE(dialog.getWorksheet().alternates.back().name, QString("ALTERNATE 2 (2)"));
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

void EstimateWorksheetTest::laborFollowsStateOfItem()
{
    PDFEstimateLibrary library = createLibrary();
    library.crews = { PDFLaborCrew{ "crew", "Lighting crew", 80.0 } };
    library.items[0].laborHours = 2.0;   // fixture: 2 hours each
    const PDFEstimate estimate = createEstimate(library);

    PDFEstimateWorksheet worksheet;
    worksheet.alternates = { PDFWorksheetAlternate{ "led", "LED upgrade" } };
    const PDFWorksheetResult original = worksheet.calculate(estimate);
    const int fixture = findRow(original, "LED area light");
    QVERIFY(fixture >= 0);
    const int labor = fixture + 1;
    const PDFReal fixtureCost = original.rows[fixture].total;
    const PDFReal laborCost = original.rows[labor].total;
    QCOMPARE(laborCost, 640.0);
    QCOMPARE(original.rows[fixture].laborItemRowIndex, -1);
    QCOMPARE(original.rows[labor].laborItemRowIndex, fixture);

    // Excluded fixtures are not installed
    worksheet.setLineState(estimate, { fixture }, true, std::nullopt, std::nullopt);
    PDFWorksheetResult result = worksheet.calculate(estimate);
    QVERIFY(result.rows[labor].excluded);
    QCOMPARE(result.base.cost, original.base.cost - fixtureCost - laborCost);
    QCOMPARE(worksheet.overrides.size(), size_t(1));

    // Fixtures by others, installed by us: the labor is checked again
    worksheet.setLineState(estimate, { labor }, false, std::nullopt, std::nullopt);
    result = worksheet.calculate(estimate);
    QVERIFY(result.rows[fixture].excluded);
    QVERIFY(!result.rows[labor].excluded);
    QCOMPARE(result.base.cost, original.base.cost - fixtureCost);
    bool ok = false;
    QCOMPARE(PDFEstimateWorksheet::fromJson(worksheet.toJson(), &ok), worksheet);
    QVERIFY(ok);

    // The same state as the item: the labor follows it again
    worksheet.setLineState(estimate, { labor }, true, std::nullopt, std::nullopt);
    worksheet.setLineState(estimate, { fixture }, false, std::nullopt, std::nullopt);
    QVERIFY(worksheet.overrides.empty());

    // Alternate and phase of the fixture with its labor
    worksheet.setLineState(estimate, { fixture }, std::nullopt, QString("2"), QString("led"));
    result = worksheet.calculate(estimate);
    QCOMPARE(result.rows[labor].alternateId, QString("led"));
    QCOMPARE(result.rows[labor].phase, QString("2"));
    QCOMPARE(result.alternates[0].totals.cost, fixtureCost + laborCost);
    QCOMPARE(result.base.cost, original.base.cost - fixtureCost - laborCost);

    // Both selected and moved back, whatever the order of the selection
    worksheet.setLineState(estimate, { labor, fixture }, std::nullopt, QString(), QString());
    QVERIFY(worksheet.overrides.empty());
    QCOMPARE(worksheet.calculate(estimate).base.cost, original.base.cost);
}

void EstimateWorksheetTest::laborInSellPrice()
{
    PDFEstimateLibrary library = createLibrary();
    library.crews = { PDFLaborCrew{ "crew", "Lighting crew", 80.0 } };
    library.items[0].laborHours = 2.0;
    library.items[0].sellPrice = 1000.0;
    library.pricing = PDFEstimatePricing::Sell;
    library.markupPercent = 25.0;
    const PDFEstimate estimate = createEstimate(library);

    // The all-in price includes the labor, the hours stay for the schedule
    const auto line = std::find_if(estimate.lines.cbegin(), estimate.lines.cend(), [](const PDFEstimateLine& estimateLine) { return estimateLine.crewId == "crew"; });
    QVERIFY(line != estimate.lines.cend());
    QVERIFY(line->laborInSellPrice);
    QCOMPARE(line->laborHours, 8.0);
    QCOMPARE(line->total, 0.0);
    QCOMPARE(line->laborRate, 100.0);
    QVERIFY(line->note.contains("in the sell price"));

    PDFEstimateLibrary withoutLabor = library;
    withoutLabor.items[0].laborHours = 0.0;
    QCOMPARE(estimate.total, createEstimate(withoutLabor).total);
    for (const PDFAssembly& assembly : library.assemblies)
    {
        QCOMPARE(library.getUnitPrice(assembly), withoutLabor.getUnitPrice(assembly));
    }

    // Not reported as labor without a rate, but the hours added by the crew-days have it
    PDFEstimateWorksheet worksheet;
    QCOMPARE(worksheet.calculate(estimate).laborHoursWithoutRate, 0.0);
    library.items[0].sellPrice = qQNaN();
    QVERIFY(createEstimate(library).total > createEstimate(withoutLabor).total - 4 * 1000.0);
    PDFEstimate laborEstimate;
    laborEstimate.lines = { *line };
    laborEstimate.smallJobRules.roundUpToCrewDays = true;
    laborEstimate.smallJobRules.crewDayHours = 10.0;
    const PDFWorksheetResult result = worksheet.calculate(laborEstimate);
    const auto rule = std::find_if(result.rows.cbegin(), result.rows.cend(), [](const PDFWorksheetRow& row) { return row.rule; });
    QVERIFY(rule != result.rows.cend());
    QCOMPARE(rule->quantity, 2.0);
    QCOMPARE(rule->unitCost, 100.0);
}

void EstimateWorksheetTest::uniqueAlternateNames()
{
    const PDFEstimate estimate = createEstimate(createLibrary());
    PDFEstimateWorksheet worksheet;
    worksheet.alternates = { PDFWorksheetAlternate{ "a", "Poles" }, PDFWorksheetAlternate{ "b", "poles" }, PDFWorksheetAlternate{ "c", "Base Bid" } };
    QCOMPARE(worksheet.getUniqueAlternateName("Poles"), QString("Poles (2)"));
    QCOMPARE(worksheet.getUniqueAlternateName("Poles", "b"), QString("Poles (2)"));
    QCOMPARE(worksheet.getUniqueAlternateName("LED"), QString("LED"));

    // The parts of the workbook are summed by the names
    const PDFWorksheetResult result = worksheet.calculate(estimate);
    QCOMPARE(result.alternates[0].alternate.name, QString("Poles"));
    QCOMPARE(result.alternates[1].alternate.name, QString("poles (2)"));
    QCOMPARE(result.alternates[2].alternate.name, QString("Base Bid (2)"));

    // Dialog: a new alternate after a removed one, a name used twice
    pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, PDFEstimateWorksheet(), createLibrary(), nullptr);
    QPushButton* addButton = dialog.findChild<QPushButton*>("worksheetAddAlternateButton");
    QTableWidget* table = dialog.findChild<QTableWidget*>("worksheetAlternatesTable");
    QVERIFY(addButton && table);
    addButton->click();
    addButton->click();
    table->setCurrentCell(0, 0);
    dialog.findChild<QPushButton*>("worksheetRemoveAlternateButton")->click();
    addButton->click();
    QCOMPARE(dialog.getWorksheet().alternates.size(), size_t(2));
    QCOMPARE(dialog.getWorksheet().alternates[0].name, QString("Alternate 2"));
    QCOMPARE(dialog.getWorksheet().alternates[1].name, QString("Alternate 3"));
    table->item(1, 0)->setText("Alternate 2");
    QCoreApplication::processEvents();
    QCOMPARE(dialog.getWorksheet().alternates[1].name, QString("Alternate 2 (2)"));
    QCOMPARE(table->item(1, 0)->text(), QString("Alternate 2 (2)"));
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
    QCOMPARE(result.base.total, std::round((subtotal + overhead + contingency + bond) * 100.0) / 100.0);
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

    // The quote marks the accepted alternates and gives the total with them, the base bid stays
    auto getQuote = [&worksheet](const PDFWorksheetResult& quoteResult) { return PDFEstimateWorksheet::createProposalHtml(quoteResult, worksheet.job, QDate(2026, 3, 2)); };
    QVERIFY(getQuote(result).contains("Alternate 1 - LED upgrade (add) - accepted<"));
    QVERIFY(getQuote(result).contains("Alternate 2 - Owner restoration (deduct)<"));
    QVERIFY(getQuote(result).contains(QString("Total with Accepted Alternates</td><td align=\"right\" style=\"font-weight: bold;\">%1<").arg(PDFEstimator::formatCurrency(base + 1100.0))));
    const QStringList quoteLines = PDFEstimateWorksheet::createQuoteText(result, worksheet.job).split('\n');
    QCOMPARE(quoteLines.value(0), QString("Base bid\t%1").arg(PDFEstimator::formatCurrency(base)));
    QCOMPARE(quoteLines.value(1), QString("Alternate 1 - LED upgrade: %1 - accepted\t").arg(PDFEstimator::formatCurrency(1100.0)));
    QCOMPARE(quoteLines.value(2), QString("Alternate 2 - Owner restoration: %1\t").arg(PDFEstimator::formatCurrency(-200.0)));
    QCOMPARE(quoteLines.value(3), QString("Total with accepted alternates: %1\t").arg(PDFEstimator::formatCurrency(base + 1100.0)));

    // Without an accepted alternate there is no other total than the base bid
    worksheet.alternates[0].accepted = false;
    const PDFWorksheetResult notAccepted = worksheet.calculate(estimate);
    QVERIFY(!getQuote(notAccepted).contains("ccepted Alternates"));
    QVERIFY(!getQuote(notAccepted).contains("- accepted"));
    QVERIFY(!PDFEstimateWorksheet::createQuoteText(notAccepted, worksheet.job).contains("accepted"));
    worksheet.alternates[0].accepted = true;

    // Accepted deduct alternate
    worksheet.alternates[1].accepted = true;
    result = worksheet.calculate(estimate);
    QVERIFY(qFuzzyCompare(result.total, base + 1100.0 - 200.0));

    const std::vector<QStringList> summary = PDFEstimateWorksheet::createSummaryTable(result);
    QVERIFY(std::any_of(summary.cbegin(), summary.cend(), [](const QStringList& row) { return row.value(0) == "Deduct Alternate: Owner restoration (accepted)"; }));
    QVERIFY(std::any_of(summary.cbegin(), summary.cend(), [](const QStringList& row) { return row.value(0) == "Total with Accepted Alternates"; }));

    // An option is priced separately and never added into the total, even when accepted
    {
        PDFEstimateWorksheet optionWorksheet = worksheet;
        optionWorksheet.alternates[0].option = true;
        QVERIFY(!optionWorksheet.alternates[0].isInTotal());
        QCOMPARE(PDFWorksheetAlternate::fromJson(optionWorksheet.alternates[0].toJson()), optionWorksheet.alternates[0]);
        const PDFWorksheetResult optionResult = optionWorksheet.calculate(estimate);
        QVERIFY(qFuzzyCompare(optionResult.base.total, base));
        QVERIFY(qFuzzyCompare(optionResult.alternates[0].amount, 1000.0 * 1.1));
        QVERIFY(qFuzzyCompare(optionResult.total, base - 200.0));
        const std::vector<QStringList> optionSummary = PDFEstimateWorksheet::createSummaryTable(optionResult);
        QVERIFY(std::any_of(optionSummary.cbegin(), optionSummary.cend(), [](const QStringList& row) { return row.value(0) == "Option: LED upgrade (not in the total)"; }));
        const QString html = PDFEstimateWorksheet::createProposalHtml(optionResult, optionWorksheet.job, QDate(2026, 3, 2));
        QVERIFY(html.contains("Options are priced separately and are not included in the base bid."));
        QVERIFY(html.contains("Option 1 - LED upgrade (add)<"));
        QVERIFY(html.contains("Alternate 1 - Owner restoration (deduct) - accepted<"));
        QVERIFY(html.contains(PDFEstimator::formatCurrency(base - 200.0)));
    }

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

void EstimateWorksheetTest::smallJobRules()
{
    // Made-up rates: 4 x A1 (12 hr of labor) and 100 ft of trench, base cost 7825
    PDFEstimateLibrary library = createLibrary();
    library.smallJobRules.crewDayHours = 8.0;
    library.smallJobRules.roundUpToCrewDays = true;
    library.smallJobRules.travelPerCrewDay = 150.0;
    library.smallJobRules.mobilizationCharge = 400.0;

    bool ok = false;
    const PDFEstimateLibrary readLibrary = PDFEstimateLibrary::fromJson(library.toJson(), &ok);
    QVERIFY(ok);
    QCOMPARE(readLibrary.smallJobRules, library.smallJobRules);
    QVERIFY(PDFEstimateLibrary::fromJson(createLibrary().toJson()).smallJobRules.isEmpty());
    QCOMPARE(library.smallJobRules.getCrewDays(0.0), 0);
    QCOMPARE(library.smallJobRules.getCrewDays(1.0), 1);
    QCOMPARE(library.smallJobRules.getCrewDays(8.0), 1);
    QCOMPARE(library.smallJobRules.getCrewDays(8.5), 2);

    const PDFEstimate estimate = createEstimate(library);
    QCOMPARE(estimate.smallJobRules, library.smallJobRules);

    PDFEstimateWorksheet worksheet;
    PDFWorksheetResult result = worksheet.calculate(estimate);
    QCOMPARE(result.crewDays, 2);
    const int rounding = findRow(result, "Labor rounded up to 2 crew-day(s)");
    const int travel = findRow(result, "Travel");
    QVERIFY(rounding >= 0 && travel >= 0);
    QVERIFY(result.rows[rounding].rule);
    QCOMPARE(result.rows[rounding].key, QString("rule:crewdays"));
    QCOMPARE(result.rows[rounding].category, PDFCostCategory::Labor);
    QVERIFY(qFuzzyCompare(result.rows[rounding].quantity, 4.0));
    QVERIFY(qFuzzyCompare(result.rows[rounding].unitCost, 100.0));
    QVERIFY(qFuzzyCompare(result.rows[travel].quantity, 2.0));
    QVERIFY(qFuzzyCompare(result.rows[travel].total, 300.0));
    QCOMPARE(findRow(result, "Extra mobilization"), -1);     // no extra mobilization
    QVERIFY(qFuzzyCompare(result.base.total, 7825.0 + 400.0 + 300.0));
    QVERIFY(qFuzzyCompare(result.base.laborHours, 16.0));

    // Extra mobilizations of the job, written and read back
    worksheet.extraMobilizations = 2;
    QCOMPARE(PDFEstimateWorksheet::fromJson(worksheet.toJson()), worksheet);
    result = worksheet.calculate(estimate);
    QVERIFY(qFuzzyCompare(result.rows[findRow(result, "Extra mobilization")].total, 800.0));
    QVERIFY(qFuzzyCompare(result.base.total, 7825.0 + 400.0 + 300.0 + 800.0));

    // A rule line excluded for the job; the override is not stale
    worksheet.getOverride("rule:travel").excluded = true;
    result = worksheet.calculate(estimate);
    QVERIFY(result.rows[findRow(result, "Travel")].excluded);
    QVERIFY(qFuzzyCompare(result.base.total, 7825.0 + 400.0 + 800.0));
    QVERIFY(result.staleOverrides.isEmpty());

    // Minimum charge with overhead and profit: the base bid is the minimum exactly
    PDFEstimateLibrary minimumLibrary = createLibrary();
    minimumLibrary.smallJobRules.minimumCharge = 20000.0;
    minimumLibrary.markupPercent = 10.0;
    PDFEstimateWorksheet minimumWorksheet;
    minimumWorksheet.categoryMarkupPercents[size_t(PDFCostCategory::Other)] = 5.0;
    result = minimumWorksheet.calculate(createEstimate(minimumLibrary));
    const int minimum = findRow(result, "Minimum charge");
    QVERIFY(minimum >= 0);
    QCOMPARE(result.rows[minimum].category, PDFCostCategory::Other);
    QVERIFY(qAbs(result.base.total - 20000.0) < 0.001);
    QVERIFY(qAbs(result.total - 20000.0) < 0.001);
    QCOMPARE(findRow(result, "Travel"), -1);

    // A job above the minimum has no minimum line
    minimumLibrary.smallJobRules.minimumCharge = 5000.0;
    result = minimumWorksheet.calculate(createEstimate(minimumLibrary));
    QCOMPARE(findRow(result, "Minimum charge"), -1);

    // Rule lines are lines of the table of the worksheet
    library.smallJobRules.minimumCharge = 50000.0;
    result = worksheet.calculate(createEstimate(library));
    const std::vector<QStringList> table = PDFEstimateWorksheet::createTable(result);
    QVERIFY(std::any_of(table.cbegin(), table.cend(), [](const QStringList& row) { return row.contains("Minimum charge"); }));
}

void EstimateWorksheetTest::smallJobRulesWithAlternates()
{
    // Base cost 7825; an accepted alternate of 1000 counts into the minimum charge
    PDFEstimateLibrary library = createLibrary();
    library.smallJobRules.minimumCharge = 10000.0;
    PDFEstimateWorksheet worksheet;
    worksheet.alternates.push_back(PDFWorksheetAlternate{ "alt", "Extra poles", false, true });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "poles", "Extra poles", PDFCostCategory::Material, 1.0, "ls", 1000.0, QString(), QString(), "alt", QString() });
    PDFWorksheetResult result = worksheet.calculate(createEstimate(library));
    int minimum = findRow(result, "Minimum charge");
    QVERIFY(minimum >= 0);
    QVERIFY(qAbs(result.rows[minimum].total - 1175.0) < 0.001);
    QVERIFY(qAbs(result.total - 10000.0) < 0.001);
    QVERIFY(qAbs(result.base.total - 9000.0) < 0.001);

    // Above the minimum with the alternate
    worksheet.extraLines.front().unitCost = 3000.0;
    result = worksheet.calculate(createEstimate(library));
    QCOMPARE(findRow(result, "Minimum charge"), -1);
    QVERIFY(qAbs(result.total - 10825.0) < 0.001);

    // An alternate, which is not accepted, doesn't count
    worksheet.alternates.front().accepted = false;
    result = worksheet.calculate(createEstimate(library));
    QVERIFY(findRow(result, "Minimum charge") >= 0);
    QVERIFY(qAbs(result.total - 10000.0) < 0.001);

    // Crew-days: 12 hr of the base bid and 8 hr of the accepted alternate, a deduct is subtracted
    library.smallJobRules = PDFSmallJobRules();
    library.smallJobRules.crewDayHours = 8.0;
    library.smallJobRules.travelPerCrewDay = 100.0;
    worksheet.extraLines = { PDFWorksheetExtraLine{ "hours", "Electrician hours", PDFCostCategory::Labor, 8.0, "hr", 100.0, QString(), QString(), "alt", QString() } };
    QCOMPARE(worksheet.calculate(createEstimate(library)).crewDays, 2);
    worksheet.alternates.front().accepted = true;
    result = worksheet.calculate(createEstimate(library));
    QCOMPARE(result.crewDays, 3);
    QVERIFY(qFuzzyCompare(result.rows[findRow(result, "Travel")].total, 300.0));
    worksheet.alternates.front().deduct = true;
    QCOMPARE(worksheet.calculate(createEstimate(library)).crewDays, 1);
}

void EstimateWorksheetTest::scopeFollowsWorksheet()
{
    const PDFEstimate estimate = createEstimate(createLibrary());
    PDFEstimateWorksheet worksheet;
    worksheet.job.lumpSumQuote = true;
    auto findScope = [](const PDFWorksheetResult& result, const QString& label)
    {
        auto it = std::find_if(result.scopeLines.cbegin(), result.scopeLines.cend(), [&label](const PDFWorksheetScopeLine& line) { return line.label == label; });
        return it != result.scopeLines.cend() ? *it : PDFWorksheetScopeLine();
    };
    PDFWorksheetResult result = worksheet.calculate(estimate);
    QCOMPARE(findScope(result, "A1").quantity, 4.0);
    QVERIFY(!findScope(result, "A1").partlyChanged);

    // Six A1 in place of the four of the takeoff: the scope of the quote says six
    for (const PDFWorksheetRow& row : result.rows)
    {
        if (row.takeoffLabel == "A1")
        {
            worksheet.getOverride(row.key).quantity = row.quantity * 1.5;
        }
    }
    result = worksheet.calculate(estimate);
    QVERIFY(qFuzzyCompare(findScope(result, "A1").quantity, 6.0));
    QVERIFY(!findScope(result, "A1").partlyChanged);
    QCOMPARE(findScope(result, "Trench").quantity, 100.0);
    QVERIFY(PDFEstimateWorksheet::createQuoteText(result, worksheet.job).contains("(6) A1"));

    // Only the poles changed: the takeoff quantity stays and the check asks for it
    worksheet.overrides.clear();
    worksheet.getOverride(result.rows[findRow(result, "Pole, 20 ft")].key).quantity = 5.0;
    result = worksheet.calculate(estimate);
    QCOMPARE(findScope(result, "A1").quantity, 4.0);
    QVERIFY(findScope(result, "A1").partlyChanged);
    const QString partlyChanged = "A1: the quantity of some of its cost lines was changed";
    QVERIFY(PDFQuoteCheck::getText(PDFQuoteCheck::check(result, worksheet.job, PDFQuoteCheckInputs())).contains(partlyChanged));
    worksheet.job.lumpSumQuote = false;
    QVERIFY(!PDFQuoteCheck::getText(PDFQuoteCheck::check(result, worksheet.job, PDFQuoteCheckInputs())).contains(partlyChanged));
}

void EstimateWorksheetTest::itemizedProposal()
{
    PDFEstimateLibrary library = createLibrary();
    library.materialTaxPercent = 7.0;
    library.markupPercent = 13.0;
    PDFEstimateWorksheet worksheet;
    worksheet.contingencyPercent = 3.0;
    worksheet.bondPercent = 1.5;
    worksheet.job.projectName = "Devon Park";
    worksheet.job.itemizedProposal = true;
    const PDFWorksheetResult result = worksheet.calculate(createEstimate(library));
    const QString html = PDFEstimateWorksheet::createProposalHtml(result, worksheet.job, QDate(2026, 12, 15));

    // The customer sees no overhead and profit, the rows of the categories add up to the price
    QVERIFY(!html.contains("Overhead"));
    QVERIFY(!html.contains("profit", Qt::CaseInsensitive));
    QVERIFY(!html.contains("Contingency"));
    QVERIFY(html.contains("Material (sales tax included)"));
    QVERIFY(html.contains("Bond"));
    const QString table = html.mid(html.indexOf("<table"), html.indexOf("</table>") - html.indexOf("<table"));
    const QRegularExpression amountExpression("\\$([0-9,]+\\.[0-9]{2})");
    std::vector<PDFReal> amounts;
    QRegularExpressionMatchIterator it = amountExpression.globalMatch(table);
    while (it.hasNext())
    {
        amounts.push_back(it.next().captured(1).remove(',').toDouble());
    }
    QCOMPARE(amounts.size(), size_t(5));     // material, labor, equipment, bond, base bid
    QVERIFY(qAbs(amounts.back() - result.base.total) < 0.006);
    QVERIFY(qAbs(std::accumulate(amounts.cbegin(), std::prev(amounts.cend()), 0.0) - amounts.back()) < 0.001);

    // A proposal, which can't be written, leaves no file
    QString errorMessage;
    const QString fileName = m_temporaryDirectory.filePath("missing-directory/proposal.pdf");
    QVERIFY(!PDFEstimateWorksheet::writeProposal(fileName, result, worksheet.job, QDate(2026, 12, 15), &errorMessage));
    QVERIFY(!errorMessage.isEmpty());
    QVERIFY(!QFile::exists(fileName));
}

void EstimateWorksheetTest::lumpSumQuote()
{
    PDFEstimateLibrary library = createLibrary();
    library.quoteWording.intro = "Standard introduction of the company.";
    library.quoteWording.exclusions = "Rock excavation\nPermits";
    library.quoteWording.assumptions = "Work in one mobilization during normal hours.";
    library.quoteWording.terms = "Net 30.";
    bool ok = false;
    QCOMPARE(PDFEstimateLibrary::fromJson(library.toJson(), &ok).quoteWording, library.quoteWording);
    QVERIFY(ok);

    const PDFEstimate estimate = createEstimate(library);
    PDFEstimateWorksheet worksheet;
    worksheet.alternates.push_back(PDFWorksheetAlternate{ "led", "LED upgrade", false, true, true });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "upgrade", "Upgrade kits", PDFCostCategory::Material, 4.0, "ea", 250.0, QString(), QString(), "led", QString() });
    worksheet.job.projectName = "Devon Park";
    worksheet.job.lumpSumQuote = true;
    worksheet.job.drawings = "E-101 to E-104";
    worksheet.job.revision = "2";
    worksheet.job.exclusions = "Bonds";
    QCOMPARE(PDFWorksheetJob::fromJson(worksheet.job.toJson()), worksheet.job);

    // Standard wording fills the empty texts only
    const PDFWorksheetJob job = worksheet.job.withWording(library.quoteWording);
    QCOMPARE(job.intro, library.quoteWording.intro);
    QCOMPARE(job.exclusions, QString("Bonds"));
    QCOMPARE(job.assumptions, library.quoteWording.assumptions);

    const PDFWorksheetResult result = worksheet.calculate(estimate);
    QCOMPARE(result.scopeLines.size(), size_t(2));      // the unpriced revision clouds are no scope
    QCOMPARE(result.scopeLines[0].getText(), QString("(4) A1"));
    QCOMPARE(result.scopeLines[1].getText(), QString("Trench - 100 ft"));
    QVERIFY(qFuzzyCompare(result.total, 7825.0));      // the option is not in the total

    const QString html = PDFEstimateWorksheet::createProposalHtml(result, job, QDate(2026, 12, 15));
    QVERIFY(html.contains("Standard introduction of the company."));
    QVERIFY(html.contains("<li>(4) A1</li><li>Trench - 100 ft</li>"));
    QVERIFY(html.contains("Lump Sum"));
    QVERIFY(!html.contains("Base Bid"));
    QVERIFY(!html.contains("LED area light"));        // no prices of the items
    QVERIFY(html.contains(PDFEstimator::formatCurrency(7825.0)));
    QVERIFY(html.contains(QString("Bonds</td><td align=\"right\">%1").arg(PDFEstimator::formatCurrency(0.0))));
    QVERIFY(html.contains("<li>Based on drawings E-101 to E-104, revision 2.</li><li>Work in one mobilization during normal hours.</li>"));
    QVERIFY(html.contains("Net 30."));
    QVERIFY(html.contains("Option 1 - LED upgrade (add)"));

    // The proposal without the lump sum keeps the base bid and the list of the exclusions
    PDFWorksheetJob plainJob = job;
    plainJob.lumpSumQuote = false;
    const QString plainHtml = PDFEstimateWorksheet::createProposalHtml(result, plainJob, QDate(2026, 12, 15));
    QVERIFY(plainHtml.contains("Base Bid"));
    QVERIFY(plainHtml.contains("<li>Bonds</li>"));
    QVERIFY(!plainHtml.contains("<li>(4) A1</li>"));

    // Text for QuickBooks: lump sum, scope without amounts, the option in the text, exclusions at $0.00
    const QStringList lines = PDFEstimateWorksheet::createQuoteText(result, job).split('\n');
    QCOMPARE(lines.value(0), QString("Lump sum - Devon Park\t%1").arg(PDFEstimator::formatCurrency(7825.0)));
    QCOMPARE(lines.value(1), QString("(4) A1\t"));
    QCOMPARE(lines.value(2), QString("Trench - 100 ft\t"));
    QCOMPARE(lines.value(3), QString("Option 1 - LED upgrade (not included): %1\t").arg(PDFEstimator::formatCurrency(1000.0)));
    QCOMPARE(lines.value(4), QString("Excluded: Bonds\t%1").arg(PDFEstimator::formatCurrency(0.0)));
    QCOMPARE(lines.value(5), QString("Based on drawings E-101 to E-104, revision 2.\t"));
    QCOMPARE(lines.value(6), QString("Work in one mobilization during normal hours.\t"));
    QCOMPARE(lines.size(), 7);

    // Not-to-exceed footage: the price of the additional feet with the markups of the base bid
    worksheet.notToExceed["Trench"] = 90.0;
    worksheet.overheadProfitPercent = 10.0;
    QCOMPARE(PDFEstimateWorksheet::fromJson(worksheet.toJson()), worksheet);
    const PDFWorksheetResult limited = worksheet.calculate(estimate);
    const PDFWorksheetScopeLine& trench = limited.scopeLines[1];
    QCOMPARE(trench.notToExceed, 90.0);
    QVERIFY(trench.isOverNotToExceed());
    QVERIFY(!limited.scopeLines[0].hasNotToExceed());
    QVERIFY(qAbs(trench.unitPrice - 4.25 * 1.1) < 1e-9);
    QCOMPARE(trench.getText(), QString("Trench - 100 ft, not to exceed 90 ft"));
    const QString note = QString("Trench: the quote includes up to 90 ft, additional ft at %1 per ft.").arg(PDFEstimator::formatCurrency(trench.unitPrice));
    QCOMPARE(trench.getNotToExceedNote(), note);
    QVERIFY(PDFEstimateWorksheet::createProposalHtml(limited, job, QDate(2026, 12, 15)).contains(QString("<li>%1</li>").arg(note)));
    QVERIFY(PDFEstimateWorksheet::createQuoteText(limited, job).contains(note + "\t"));
}

void EstimateWorksheetTest::quoteCheck()
{
    const PDFEstimateLibrary library = createLibrary();
    const PDFEstimate estimate = createEstimate(library);
    PDFEstimateWorksheet worksheet;
    worksheet.job.projectName = "Devon Park";

    // The revision clouds of the takeoff have no price
    PDFWorksheetResult result = worksheet.calculate(estimate);
    PDFQuoteCheckInputs inputs;
    PDFQuoteCheckIssues issues = PDFQuoteCheck::check(result, worksheet.job, inputs);
    QCOMPARE(issues.size(), size_t(1));
    QCOMPARE(issues[0].severity, PDFQuoteCheckIssue::Severity::Error);
    QVERIFY(issues[0].message.contains("1 takeoff row(s) have no price"));
    QVERIFY(PDFQuoteCheck::hasErrors(issues));

    worksheet.getOverride(result.rows[findRow(result, "Revision")].key).excluded = true;
    result = worksheet.calculate(estimate);
    QVERIFY(PDFQuoteCheck::check(result, worksheet.job, inputs).empty());

    // Addenda, open questions, drawings of a lump sum quote, not-to-exceed footage, plan review
    worksheet.job.addenda = "Addendum 1\nAddendum 2";
    worksheet.job.openQuestions = "Who supplies the poles?";
    worksheet.job.lumpSumQuote = true;
    worksheet.notToExceed["Trench"] = 80.0;
    inputs.missingSheets = 2;
    inputs.reviewProblems = 1;
    result = worksheet.calculate(estimate);
    issues = PDFQuoteCheck::check(result, worksheet.job, inputs);
    QVERIFY(!PDFQuoteCheck::hasErrors(issues));
    const QString text = PDFQuoteCheck::getText(issues);
    QVERIFY2(text.contains("Warning: The drawings refer to 2 sheet(s) not in the set"), qPrintable(text));
    QVERIFY(text.contains("Warning: The plan review marked 1 problem(s) on the sheets."));
    QVERIFY(text.contains("Addenda not reviewed: Addendum 1, Addendum 2."));
    QVERIFY(text.contains("1 open question(s): Who supplies the poles?"));
    QVERIFY(text.contains("doesn't name the drawings"));
    QVERIFY(text.contains("doesn't name the revision"));
    QVERIFY(text.contains("Trench: 100 ft on the plan, more than the not-to-exceed 80 ft."));
    QCOMPARE(issues.size(), size_t(7));
    QVERIFY(PDFWorksheetJob::fromJson(worksheet.job.toJson()) == worksheet.job);

    worksheet.job.addendaReviewed = true;
    worksheet.job.openQuestions.clear();
    worksheet.job.drawings = "E-101";
    worksheet.job.revision = "3";
    worksheet.notToExceed["Trench"] = 120.0;
    inputs.missingSheets = 0;
    inputs.reviewProblems = 0;
    result = worksheet.calculate(estimate);
    QVERIFY(PDFQuoteCheck::check(result, worksheet.job, inputs).empty());

    // Price per base against the past quotes (made-up history): the job has 4 bases, 7825 / 4 = 1956.25 per base
    PDFPoleCounts counts;
    counts.bases = 4.0;
    inputs.poleCounts = counts;
    inputs.history.add(PDFQuoteHistoryEntry{ "Job A", QDate(2026, 1, 5), 4000.0, 4.0 });
    inputs.history.add(PDFQuoteHistoryEntry{ "Job B", QDate(2026, 2, 5), 10000.0, 10.0 });
    QVERIFY(PDFQuoteCheck::check(result, worksheet.job, inputs).empty());     // fewer than 3 past quotes
    inputs.history.add(PDFQuoteHistoryEntry{ "Job C", QDate(2026, 3, 5), 6000.0, 5.0 });
    inputs.history.add(PDFQuoteHistoryEntry{ "Devon Park", QDate(2026, 3, 9), 100.0, 4.0 });   // the same project is left out
    int count = 0;
    QCOMPARE(inputs.history.getMedianPricePerBase("Devon Park", 3, &count).value(), 1000.0);
    QCOMPARE(count, 3);
    issues = PDFQuoteCheck::check(result, worksheet.job, inputs);
    QCOMPARE(issues.size(), size_t(1));
    QVERIFY2(issues[0].message.contains(QString("The price per base %1 is 96 % above the median %2 of 3 past quotes.")
                                        .arg(PDFEstimator::formatCurrency(1956.25), PDFEstimator::formatCurrency(1000.0))), qPrintable(issues[0].message));
    inputs.pricePerBaseTolerance = 100.0;
    QVERIFY(PDFQuoteCheck::check(result, worksheet.job, inputs).empty());

    // A quote of the same project and date replaces the earlier one; the file round trip
    inputs.history.add(PDFQuoteHistoryEntry{ "Job C", QDate(2026, 3, 5), 6500.0, 5.0 });
    QCOMPARE(inputs.history.entries.size(), size_t(4));
    QCOMPARE(inputs.history.entries.back().total, 6500.0);
    const QString historyFile = m_temporaryDirectory.filePath("history/quote-history.json");
    QVERIFY(PDFQuoteHistory::save(inputs.history, historyFile));
    QCOMPARE(PDFQuoteHistory::load(historyFile).entries, inputs.history.entries);

    // Pole count warnings are in the check
    counts.issues.push_back(PDFPoleCountIssue{ 0, PDFObjectReference(), "E-101", "Pole Light", "Pole Light has 1 head, but 2 heads are marked at it" });
    inputs.poleCounts = counts;
    issues = PDFQuoteCheck::check(result, worksheet.job, inputs);
    QCOMPARE(issues.size(), size_t(1));
    QCOMPARE(issues[0].message, QString("E-101: Pole Light has 1 head, but 2 heads are marked at it"));

    // Clouds of the plan review in the markups
    PDFMarkupsListItem missing;
    missing.subject = PDFPlanReview::getCloudSubject();
    missing.contents = "Sheet C09.2 is referenced (\"SEE SHEET C09.2\"), but it is not in the set.";
    PDFMarkupsListItem duplicate = missing;
    duplicate.contents = "Tag P4 is used 2 times.";
    PDFMarkupsListItem other;
    other.subject = "Cloud";
    int missingSheets = -1;
    int otherProblems = -1;
    PDFQuoteCheck::countPlanReviewClouds({ missing, duplicate, other, missing }, &missingSheets, &otherProblems);
    QCOMPARE(missingSheets, 2);
    QCOMPARE(otherProblems, 1);

    // Lengths and areas measured before the scale was set (also without a measure at all)
    PDFMarkupsListItem scaled;
    scaled.kind = PDFMarkupKind::Length;
    scaled.scale = "1 in = 20 ft";
    PDFMarkupsListItem unscaled = scaled;
    unscaled.scale = "1 mm = 1 mm";
    PDFMarkupsListItem unscaledArea = unscaled;
    unscaledArea.kind = PDFMarkupKind::Area;
    PDFMarkupsListItem points = scaled;
    points.scale.clear();
    points.lengthUnit = "pt";
    PDFMarkupsListItem rejectedLength = unscaled;
    rejectedLength.status = PDFMarkupStatus::Rejected;
    PDFMarkupsListItem hiddenLength = unscaled;
    hiddenLength.hidden = true;     // hidden markups are priced
    PDFMarkupsListItem marker = unscaled;
    marker.kind = PDFMarkupKind::Count;
    QCOMPARE(PDFQuoteCheck::countUnscaledMeasurements({ scaled, rejectedLength, marker }), 0);
    QCOMPARE(PDFQuoteCheck::countUnscaledMeasurements({ scaled, unscaled, unscaledArea, points, hiddenLength, rejectedLength, marker }), 4);

    PDFQuoteCheckInputs unscaledInputs;
    unscaledInputs.unscaledMeasurements = 3;
    issues = PDFQuoteCheck::check(result, worksheet.job, unscaledInputs);
    QCOMPARE(issues.size(), size_t(1));
    QCOMPARE(issues[0].severity, PDFQuoteCheckIssue::Severity::Warning);
    QVERIFY(issues[0].message.contains("3 measurement(s) were drawn on sheets without a scale"));

    // The worksheet dialog records a sent quote in the history file of the environment variable
    qputenv("PDF4QT_QUOTE_HISTORY", m_temporaryDirectory.filePath("dialog-history.json").toUtf8());
    pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, worksheet, library, nullptr);
    PDFQuoteCheckInputs dialogInputs;
    dialogInputs.poleCounts = counts;
    dialog.setQuoteCheckInputs(dialogInputs);
    QCOMPARE(dialog.checkQuote().size(), size_t(1));
    dialog.findChild<QTextEdit*>("worksheetOpenQuestionsEdit")->setPlainText("Night work?");
    QCOMPARE(dialog.checkQuote().size(), size_t(2));
    QCOMPARE(dialog.findChild<QCheckBox*>("worksheetAddendaReviewedCheckBox")->isChecked(), worksheet.job.addendaReviewed);
    dialog.recordSentQuote(QDate(2026, 12, 20));
    const PDFQuoteHistory recorded = PDFQuoteHistory::load();
    QCOMPARE(recorded.entries.size(), size_t(1));
    QCOMPARE(recorded.entries[0].project, QString("Devon Park"));
    QCOMPARE(recorded.entries[0].bases, 4.0);
    QVERIFY(qFuzzyCompare(recorded.entries[0].total, dialog.getResult().base.total));
    qunsetenv("PDF4QT_QUOTE_HISTORY");
}

void EstimateWorksheetTest::quoteCheckOfUnfinishedPrices()
{
    const PDFEstimateLibrary library = createLibrary();
    PDFEstimateWorksheet worksheet;
    worksheet.getOverride(PDFEstimateWorksheet().calculate(createEstimate(library)).rows[findRow(PDFEstimateWorksheet().calculate(createEstimate(library)), "Revision")].key).excluded = true;
    auto check = [&worksheet](const PDFEstimate& estimate) { return PDFQuoteCheck::check(worksheet.calculate(estimate), worksheet.job, PDFQuoteCheckInputs()); };
    PDFEstimate estimate = createEstimate(library);
    QVERIFY(check(estimate).empty());

    // A plan file, which can't be read: no final quote, no workbook, a draft names the file
    estimate.unreadFiles << "E-102.pdf (missing)";
    PDFWorksheetResult result = worksheet.calculate(estimate);
    QVERIFY(!result.isFinalQuoteAllowed());
    QVERIFY(result.getFinalQuoteError().contains("E-102.pdf (missing)"));
    PDFQuoteCheckIssues issues = check(estimate);
    QCOMPARE(issues.size(), size_t(1));
    QCOMPARE(issues[0].severity, PDFQuoteCheckIssue::Severity::Error);
    QTemporaryDir directory;
    QString errorMessage;
    QVERIFY(!PDFEstimateWorksheet::writeProposal(directory.filePath("bid.html"), result, worksheet.job, QDate(2026, 1, 5), &errorMessage));
    QVERIFY(errorMessage.contains("E-102.pdf"));
    QVERIFY(!PDFEstimateWorksheet::writeXlsx(directory.filePath("bid.xlsx"), result, worksheet.job, &errorMessage));
    QVERIFY(!PDFEstimator::writeFile(directory.filePath("estimate.csv"), estimate, "Job", &errorMessage));
    QVERIFY(QDir(directory.path()).isEmpty());
    QVERIFY(PDFEstimateWorksheet::writeProposal(directory.filePath("draft.html"), result, worksheet.job, QDate(2026, 1, 5), &errorMessage, true));
    QVERIFY(PDFEstimateWorksheet::createProposalHtml(result, worksheet.job, QDate(2026, 1, 5), true).contains("E-102.pdf"));

    // A price of $0 of the library is a warning, a price changed to $0 for the job is wanted
    estimate = createEstimate(library);
    auto line = std::find_if(estimate.lines.begin(), estimate.lines.end(), [](const PDFEstimateLine& estimateLine) { return !estimateLine.itemId.isEmpty() && estimateLine.quantity > 0.0; });
    QVERIFY(line != estimate.lines.end());
    line->unitCost = 0.0;
    line->total = 0.0;
    issues = check(estimate);
    QCOMPARE(issues.size(), size_t(1));
    QCOMPARE(issues[0].severity, PDFQuoteCheckIssue::Severity::Warning);
    QVERIFY(issues[0].message.contains("The price is $0"));
    result = worksheet.calculate(estimate);
    QCOMPARE(result.zeroPriceItems.size(), 1);
    const PDFEstimateWorksheet oldWorksheet = worksheet;
    worksheet.getOverride(PDFEstimateWorksheet::getLineKey(*line, QString())).unitCost = 0.0;
    QVERIFY(check(estimate).empty());
    worksheet = oldWorksheet;

    // Labor hours without a rate and formulas, which failed for some markups
    line->itemId = QString("%1crew").arg(PDFEstimator::LABOR_LINE_PREFIX);
    line->laborHours = 12.0;
    issues = check(estimate);
    QCOMPARE(issues.size(), size_t(1));
    QCOMPARE(issues[0].severity, PDFQuoteCheckIssue::Severity::Error);
    QVERIFY2(issues[0].message.startsWith("12 hr of labor are priced at $0"), qPrintable(issues[0].message));

    estimate = createEstimate(library);
    estimate.lines.front().formulaErrorCount = 2;
    issues = check(estimate);
    QCOMPARE(issues.size(), size_t(1));
    QVERIFY(issues[0].message.contains("formula of the quantity fails"));

    // Changes of lines, which are no longer in the takeoff
    estimate = createEstimate(library);
    worksheet.getOverride("no such line").quantity = 5.0;
    issues = check(estimate);
    QCOMPARE(issues.size(), size_t(1));
    QCOMPARE(issues[0].severity, PDFQuoteCheckIssue::Severity::Warning);
    QVERIFY(issues[0].message.contains("no longer in the takeoff"));
}

void EstimateWorksheetTest::proposalPages()
{
    // However long the proposal is, no heading stays alone at the bottom of a page and the
    // signatures are on one page
    const PDFEstimate estimate = createEstimate(createLibrary());
    PDFEstimateWorksheet worksheet;
    worksheet.job.projectName = "Devon Park";
    worksheet.job.company = "Site Lighting LLC";
    worksheet.job.estimator = "Pat Estimator";
    worksheet.job.exclusions = "Bonds";
    worksheet.job.assumptions = "Normal hours.";
    worksheet.job.terms = "Net 30.";
    const PDFWorksheetResult result = worksheet.calculate(estimate);

    const QString fileName = m_temporaryDirectory.filePath("pages.pdf");
    const QStringList headings = { "Exclusions", "Assumptions", "Terms and Conditions" };
    int movedCount = 0;
    QStringList lastPages;
    for (int lines = 16; lines < 46; ++lines)
    {
        QStringList inclusions;
        for (int i = 0; i < lines; ++i)
        {
            inclusions << QString("Item %1").arg(i);
        }
        worksheet.job.inclusions = inclusions.join('\n');
        QString errorMessage;
        QVERIFY2(PDFEstimateWorksheet::writeProposal(fileName, result, worksheet.job, QDate(2026, 12, 15), &errorMessage), qPrintable(errorMessage));

        PDFDocumentReader reader(nullptr, nullptr, true, false);
        const PDFDocument document = reader.readFromFile(fileName);
        QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);

        // Lines of the pages without the numbers of the pages
        QList<QStringList> pages;
        PDFDocumentTextFlowFactory factory;
        const PDFDocumentTextFlow flow = factory.create(&document, PDFDocumentTextFlowFactory::Algorithm::Layout);
        for (const PDFDocumentTextFlow::Item& item : flow.getItems())
        {
            if (!item.isText())
            {
                continue;
            }
            pages.resize(qMax(pages.size(), qsizetype(item.pageIndex) + 1));
            for (const QString& text : item.text.split('\n', Qt::SkipEmptyParts))
            {
                if (text.trimmed() != QString::number(item.pageIndex + 1))
                {
                    pages[item.pageIndex] << text.trimmed();
                }
            }
        }
        QVERIFY(pages.size() <= 2);
        for (const QStringList& page : pages)
        {
            const QString text = page.join('\n');
            QVERIFY(!page.isEmpty());
            QVERIFY2(!headings.contains(page.back()), qPrintable(QString("%1: %2").arg(lines).arg(text)));
            QCOMPARE(text.contains("Respectfully submitted"), text.contains("Accepted by"));
        }
        lastPages << pages.back().join('/');
        movedCount += pages.size() == 2 && pages.back().front().startsWith("Respectfully submitted") ? 1 : 0;
    }
    QVERIFY2(movedCount > 0, qPrintable(lastPages.join('|')));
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
    QVERIFY(html.contains("valid for 30 day(s)"));

    // The text for QuickBooks has the scope and the inclusions of the job too
    const QString quoteText = PDFEstimateWorksheet::createQuoteText(result, worksheet.job);
    QVERIFY(quoteText.contains("\nSite lighting per sheets E1-E3.\t"));
    QVERIFY(quoteText.contains("\nIncluded: Poles and bases\t\nIncluded: Fixtures\t\n"));

    // The address of a client without a name does not start with an empty line
    PDFWorksheetJob addressJob = worksheet.job;
    addressJob.client.clear();
    addressJob.clientAddress = "12 Elm St.\nDover";
    QVERIFY(PDFEstimateWorksheet::createProposalHtml(result, addressJob, QDate(2026, 12, 15)).contains("<p>12 Elm St."));

    const QString fileName = m_temporaryDirectory.filePath("proposal.pdf");
    QString errorMessage;
    QVERIFY2(PDFEstimateWorksheet::writeProposal(fileName, result, worksheet.job, QDate(2026, 12, 15), &errorMessage), qPrintable(errorMessage));

    PDFDocumentReader reader(nullptr, [](bool*) { return QString(); }, true, false);
    const PDFDocument document = reader.readFromFile(fileName);
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);
    QVERIFY(document.getCatalog()->getPageCount() >= 1);
    QCOMPARE(document.getInfo()->title, QString("Proposal - Devon Park"));

    // A usual lump sum quote has one page, so the customer signs the page with the price (the
    // margins of the page and of the text were added together)
    // The font of the application is used, the build machines may have no fonts installed
    static const int fontId = QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/liberation-fonts-ttf/LiberationSans-Regular.ttf"));
    const QStringList families = QFontDatabase::applicationFontFamilies(fontId);
    QVERIFY(!families.isEmpty());
    QFont::insertSubstitution(QStringLiteral("sans-serif"), families.front());
    PDFWorksheetJob quoteJob;
    quoteJob.projectName = "Devon Park";
    quoteJob.company = "Example Lighting";
    quoteJob.client = "Example Builders";
    quoteJob.clientAddress = "100 Main St\nSpringfield, IL";
    quoteJob.drawings = "E-101 to E-104";
    quoteJob.revision = "Rev. 2";
    quoteJob.inclusions = "Poles\nBases\nFixtures\nConduit\nWire\nTrenching\nBackfill\nTesting";
    quoteJob.exclusions = "Permits\nBonds\nRock excavation";
    quoteJob.lumpSumQuote = true;
    QVERIFY(PDFEstimateWorksheet::createProposalHtml(result, quoteJob, QDate(2026, 12, 15)).contains("Based on drawings E-101 to E-104, Rev. 2."));
    QVERIFY2(PDFEstimateWorksheet::writeProposal(fileName, result, quoteJob, QDate(2026, 12, 15), &errorMessage), qPrintable(errorMessage));
    QCOMPARE(reader.readFromFile(fileName).getCatalog()->getPageCount(), size_t(1));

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

void EstimateWorksheetTest::dialogUndo()
{
    const PDFEstimateLibrary library = createLibrary();
    const PDFEstimate estimate = createEstimate(library);
    pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, PDFEstimateWorksheet(), library, nullptr);
    dialog.resize(1000, 520);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QPushButton* undoButton = dialog.findChild<QPushButton*>("worksheetUndoButton");
    QPushButton* redoButton = dialog.findChild<QPushButton*>("worksheetRedoButton");
    QVERIFY(undoButton && redoButton);
    QVERIFY(!undoButton->isEnabled());
    QVERIFY(!redoButton->isEnabled());
    const PDFReal total = dialog.getResult().total;

    // A line left out of the bid by a click into its check box
    const int trencher = findRow(dialog.getResult(), "Trencher");
    QVERIFY(dialog.selectRow(dialog.getResult().rows[trencher].estimateLineIndex));
    const QModelIndex index = dialog.getView()->currentIndex();
    QVERIFY(dialog.getView()->model()->setData(index.siblingAtColumn(0), Qt::Unchecked, Qt::CheckStateRole));
    QTRY_VERIFY(dialog.getResult().total < total);
    QVERIFY(dialog.canUndo());
    QVERIFY(dialog.isModified());

    // Ctrl + Z in the worksheet
    dialog.getView()->setFocus();
    QTest::keyClick(dialog.getView(), Qt::Key_Z, Qt::ControlModifier);
    QTRY_COMPARE(dialog.getResult().total, total);
    QVERIFY(!dialog.canUndo());
    QVERIFY(!dialog.isModified());
    QTest::keyClick(dialog.getView(), Qt::Key_Y, Qt::ControlModifier);
    QTRY_VERIFY(dialog.getResult().total < total);
    dialog.undo();
    QCOMPARE(dialog.getResult().total, total);

    // A rate: more steps of one box are one change, the texts of the job typed meanwhile stay
    QDoubleSpinBox* contingency = dialog.findChild<QDoubleSpinBox*>("worksheetContingencySpinBox");
    QLineEdit* client = dialog.findChild<QLineEdit*>("worksheetClientEdit");
    QVERIFY(contingency && client);
    contingency->setValue(1.0);
    contingency->setValue(12.0);
    QVERIFY(dialog.getResult().total > total);
    client->setText("Keystone Builders");
    dialog.undo();
    QCOMPARE(dialog.getResult().total, total);
    QCOMPARE(contingency->value(), 0.0);
    QCOMPARE(client->text(), QString("Keystone Builders"));
    QVERIFY(!dialog.canUndo());
    dialog.redo();
    QCOMPARE(contingency->value(), 12.0);

    // The wheel over a rate without the focus changes nothing
    client->setFocus();
    QWheelEvent wheelEvent(QPointF(5, 5), contingency->mapToGlobal(QPointF(5, 5)), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(contingency, &wheelEvent);
    QCOMPARE(contingency->value(), 12.0);

    // A text instead of a number is told, not swallowed
    QVERIFY(dialog.getMessageLabel()->isHidden());
    const int row = findRow(dialog.getResult(), "Trencher");
    QVERIFY(dialog.selectRow(dialog.getResult().rows[row].estimateLineIndex));
    const PDFReal quantity = dialog.getResult().rows[row].quantity;
    QVERIFY(dialog.getView()->model()->setData(dialog.getView()->currentIndex().siblingAtColumn(pdfviewer::PDFEstimateWorksheetDialog::QuantityColumn), QString("1o0"), Qt::EditRole));
    QTRY_VERIFY(!dialog.getMessageLabel()->isHidden());
    QVERIFY(dialog.getMessageLabel()->text().contains("'1o0' is not a number"));
    QCOMPARE(dialog.getResult().rows[findRow(dialog.getResult(), "Trencher")].quantity, quantity);

    // ... until the next change
    contingency->setValue(5.0);
    QVERIFY(dialog.getMessageLabel()->isHidden());
}

void EstimateWorksheetTest::dialogKeepsChangesAndPlace()
{
    const PDFEstimateLibrary library = createLibrary();
    const PDFEstimate estimate = createEstimate(library);

    QString question;
    auto answer = [&question](QMessageBox::StandardButton button)
    {
        question.clear();
        QTimer::singleShot(0, [&question, button]()
        {
            if (QMessageBox* messageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
            {
                question = messageBox->text();
                messageBox->button(button)->click();
            }
        });
    };

    // Unchanged job details are closed without a question
    {
        pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, PDFEstimateWorksheet(), library, nullptr);
        dialog.show();
        QVERIFY(!dialog.isModified());
        dialog.reject();
        QVERIFY(!dialog.isVisible());
        QCOMPARE(dialog.result(), int(QDialog::Rejected));
    }

    pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, PDFEstimateWorksheet(), library, nullptr);
    dialog.resize(1000, 520);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QTreeView* view = dialog.getView();

    // The line of the estimate is shown and selected (the estimate window opens the job details at it)
    const int trencher = findRow(dialog.getResult(), "Trencher");
    QVERIFY(trencher >= 0);
    QVERIFY(dialog.selectRow(dialog.getResult().rows[trencher].estimateLineIndex));
    QCOMPARE(view->currentIndex().data(pdfviewer::PDFEstimateWorksheetDialog::RowIndexRole).toInt(), trencher);
    QVERIFY(!dialog.selectRow(1000));
    QVERIFY(!dialog.selectRow(-1, "no such line"));
    QVERIFY(!dialog.isModified());

    // Lines of the library picked from a list with a search
    QStringList foundItems;
    int itemCount = 0;
    QTimer::singleShot(0, [&foundItems, &itemCount]()
    {
        QDialog* itemDialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!itemDialog || itemDialog->objectName() != "worksheetLibraryItemDialog")
        {
            return;
        }

        QListWidget* list = itemDialog->findChild<QListWidget*>("worksheetLibraryItemList");
        QLineEdit* filterEdit = itemDialog->findChild<QLineEdit*>("worksheetLibraryFilterEdit");
        itemCount = list->count();
        filterEdit->setText("ft pole");
        for (int i = 0; i < list->count(); ++i)
        {
            if (!list->item(i)->isHidden())
            {
                foundItems << list->item(i)->text();
            }
        }
        QTest::keyClick(filterEdit, Qt::Key_Return);
    });
    dialog.findChild<QPushButton*>("worksheetAddFromLibraryButton")->click();
    QCOMPARE(itemCount, int(library.items.size()));
    QCOMPARE(foundItems.size(), 1);
    QVERIFY(foundItems.front().startsWith("Pole, 20 ft ($900.00"));
    QCOMPARE(dialog.getWorksheet().extraLines.size(), size_t(1));
    QCOMPARE(dialog.getWorksheet().extraLines[0].description, QString("Pole, 20 ft"));
    QVERIFY(dialog.isVisible());

    // The new line is selected, its quantity is typed next
    const pdf::PDFWorksheetRow* currentRow = &dialog.getResult().rows[view->currentIndex().data(pdfviewer::PDFEstimateWorksheetDialog::RowIndexRole).toInt()];
    QCOMPARE(currentRow->extraLineId, dialog.getWorksheet().extraLines[0].id);
    QCOMPARE(view->currentIndex().column(), int(pdfviewer::PDFEstimateWorksheetDialog::QuantityColumn));
    QVERIFY(dialog.isModified());

    // A long worksheet stays at its place, when a line is changed
    for (int i = 0; i < 60; ++i)
    {
        dialog.addLibraryItem("pole");
    }
    QTRY_VERIFY(view->verticalScrollBar()->maximum() > 0);
    const int position = view->verticalScrollBar()->maximum() / 2;
    view->verticalScrollBar()->setValue(position);
    QVERIFY(position > 0);
    dialog.setQuantity(trencher, 50.0);
    QCOMPARE(view->verticalScrollBar()->value(), position);
    QVERIFY(dialog.getResult().rows[trencher].quantityOverridden);

    // Enter confirms a typed text, it does not close the dialog
    QLineEdit* projectNameEdit = dialog.findChild<QLineEdit*>("worksheetProjectNameEdit");
    QVERIFY(projectNameEdit);
    projectNameEdit->setText("Sample Job");
    QTest::keyClick(projectNameEdit, Qt::Key_Return);
    QTest::keyClick(view, Qt::Key_Enter);
    QVERIFY(dialog.isVisible());

    // Escape, Cancel and the close button ask, before the work is dropped
    answer(QMessageBox::Cancel);
    QTest::keyClick(&dialog, Qt::Key_Escape);
    QVERIFY(question.contains("job details have been changed"));
    QVERIFY(dialog.isVisible());
    answer(QMessageBox::Cancel);
    dialog.close();
    QVERIFY(!question.isEmpty());
    QVERIFY(dialog.isVisible());

    answer(QMessageBox::Save);
    dialog.reject();
    QVERIFY(!question.isEmpty());
    QVERIFY(!dialog.isVisible());
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QCOMPARE(dialog.getWorksheet().job.projectName, QString("Sample Job"));

    // Discard
    pdfviewer::PDFEstimateWorksheetDialog secondDialog(estimate, PDFEstimateWorksheet(), library, nullptr);
    secondDialog.show();
    secondDialog.setQuantity(trencher, 50.0);
    answer(QMessageBox::Discard);
    secondDialog.reject();
    QVERIFY(!question.isEmpty());
    QCOMPARE(secondDialog.result(), int(QDialog::Rejected));

    // Ctrl + Enter accepts
    pdfviewer::PDFEstimateWorksheetDialog thirdDialog(estimate, PDFEstimateWorksheet(), library, nullptr);
    thirdDialog.show();
    QTest::keyClick(thirdDialog.getView(), Qt::Key_Return, Qt::ControlModifier);
    QVERIFY(!thirdDialog.isVisible());
    QCOMPARE(thirdDialog.result(), int(QDialog::Accepted));

    // An empty price library has nothing to pick
    pdfviewer::PDFEstimateWorksheetDialog emptyDialog(PDFEstimate(), PDFEstimateWorksheet(), PDFEstimateLibrary(), nullptr);
    emptyDialog.show();
    answer(QMessageBox::Ok);
    emptyDialog.findChild<QPushButton*>("worksheetAddFromLibraryButton")->click();
    QVERIFY(question.contains("no cost items"));
    QVERIFY(emptyDialog.getWorksheet().extraLines.empty());
}

void EstimateWorksheetTest::dialogQuoteAndSmallJobs()
{
    // Price library: standard wording and small job rules
    PDFEstimateLibrary library;
    {
        pdfviewer::PDFEstimateLibraryDialog libraryDialog(createLibrary(), nullptr);
        QTabWidget* tabs = libraryDialog.getTabWidget();
        QCOMPARE(tabs->tabText(tabs->count() - 1), QString("Quote && Small Jobs"));
        libraryDialog.findChild<QTextEdit*>("quoteIntroEdit")->setPlainText("Standard introduction.");
        libraryDialog.findChild<QTextEdit*>("quoteExclusionsEdit")->setPlainText("Permits");
        libraryDialog.findChild<QDoubleSpinBox*>("travelPerCrewDaySpinBox")->setValue(150.0);
        libraryDialog.findChild<QDoubleSpinBox*>("mobilizationChargeSpinBox")->setValue(400.0);
        libraryDialog.findChild<QCheckBox*>("roundCrewDaysCheckBox")->setChecked(true);
        library = libraryDialog.getLibrary();
        QCOMPARE(library.quoteWording.intro, QString("Standard introduction."));
        QCOMPARE(library.quoteWording.exclusions, QString("Permits"));
        QCOMPARE(library.smallJobRules.travelPerCrewDay, 150.0);
        QCOMPARE(library.smallJobRules.mobilizationCharge, 400.0);
        QVERIFY(library.smallJobRules.roundUpToCrewDays);
        QCOMPARE(library.smallJobRules.crewDayHours, 8.0);

        // Wire sizing of the circuits
        QVERIFY(library.wireSizing.isDefault());
        libraryDialog.findChild<QDoubleSpinBox*>("wireVoltageSpinBox")->setValue(480.0);
        QComboBox* largestWire = libraryDialog.findChild<QComboBox*>("wireLargestComboBox");
        QCOMPARE(largestWire->currentText(), QString("#2"));
        largestWire->setCurrentIndex(largestWire->findText("#6"));
        QCOMPARE(libraryDialog.getLibrary().wireSizing.voltage, 480.0);
        QCOMPARE(libraryDialog.getLibrary().wireSizing.largestSize, QString("#6"));
        QCOMPARE(PDFEstimateLibrary::fromJson(libraryDialog.getLibrary().toJson()).wireSizing, libraryDialog.getLibrary().wireSizing);

        pdfviewer::PDFEstimateLibraryDialog secondDialog(library, nullptr);
        QCOMPARE(secondDialog.findChild<QTextEdit*>("quoteIntroEdit")->toPlainText(), QString("Standard introduction."));
        QCOMPARE(secondDialog.findChild<QDoubleSpinBox*>("travelPerCrewDaySpinBox")->value(), 150.0);
        QCOMPARE(secondDialog.getLibrary(), library);
    }

    // Worksheet: extra mobilizations, lump sum quote, standard wording, quote text
    const PDFEstimate estimate = createEstimate(library);
    pdfviewer::PDFEstimateWorksheetDialog dialog(estimate, PDFEstimateWorksheet(), library, nullptr);
    QVERIFY(qFuzzyCompare(dialog.getResult().base.total, 7825.0 + 400.0 + 300.0));
    QSpinBox* mobilizations = dialog.findChild<QSpinBox*>("worksheetMobilizationsSpinBox");
    QVERIFY(mobilizations->isEnabled());
    mobilizations->setValue(1);
    QCOMPARE(dialog.getWorksheet().extraMobilizations, 1);
    QVERIFY(qFuzzyCompare(dialog.getResult().base.total, 7825.0 + 400.0 + 300.0 + 400.0));

    // A note typed for a rule line is kept as its override
    const int travel = findRow(dialog.getResult(), "Travel");
    dialog.getModel()->itemFromIndex(dialog.findIndex(travel, pdfviewer::PDFEstimateWorksheetDialog::NoteColumn))->setText("Two trips");
    QTRY_VERIFY(dialog.getWorksheet().findOverride("rule:travel"));
    QCOMPARE(dialog.getWorksheet().findOverride("rule:travel")->note, QString("Two trips"));

    QCheckBox* lumpSum = dialog.findChild<QCheckBox*>("worksheetLumpSumCheckBox");
    lumpSum->setChecked(true);
    QVERIFY(dialog.getWorksheet().job.lumpSumQuote);
    QVERIFY(!dialog.findChild<QCheckBox*>("worksheetItemizedCheckBox")->isEnabled());
    dialog.findChild<QLineEdit*>("worksheetDrawingsEdit")->setText("E-101");
    dialog.findChild<QLineEdit*>("worksheetRevisionEdit")->setText("B");
    QCOMPARE(dialog.getWorksheet().job.drawings, QString("E-101"));
    QCOMPARE(dialog.getWorksheet().job.revision, QString("B"));

    // Empty texts get the standard wording in the quote, Insert Standard Wording copies it into the job
    QTextEdit* intro = dialog.findChild<QTextEdit*>("worksheetIntroEdit");
    QVERIFY(intro->placeholderText().contains("Standard introduction."));
    QVERIFY(dialog.getWorksheet().job.intro.isEmpty());
    QCOMPARE(dialog.getQuoteJob().intro, QString("Standard introduction."));
    dialog.findChild<QTextEdit*>("worksheetAssumptionsEdit")->setPlainText("Work in one phase.");
    dialog.findChild<QPushButton*>("worksheetStandardWordingButton")->click();
    QCOMPARE(dialog.getWorksheet().job.intro, QString("Standard introduction."));
    QCOMPARE(dialog.getWorksheet().job.exclusions, QString("Permits"));
    QCOMPARE(dialog.getWorksheet().job.assumptions, QString("Work in one phase."));

    const QString text = dialog.getQuoteText();
    QVERIFY(text.startsWith(QString("Lump sum\t%1").arg(PDFEstimator::formatCurrency(dialog.getResult().base.total))));
    QVERIFY(text.contains("(4) A1\t"));
    QVERIFY(text.contains(QString("Excluded: Permits\t%1").arg(PDFEstimator::formatCurrency(0.0))));
    QVERIFY(text.contains("Based on drawings E-101, revision B.\t"));

    // The text is a quote as the proposal: what the check found is shown before it is copied
    PDFQuoteCheckIssues issues = dialog.checkQuote();
    QVERIFY(!issues.empty());
    for (const QMessageBox::StandardButton button : { QMessageBox::No, QMessageBox::Yes })
    {
        QGuiApplication::clipboard()->setText("Before");
        QString question;
        QTimer::singleShot(0, &dialog, [&question, button]()
        {
            if (QMessageBox* messageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
            {
                question = messageBox->text();
                messageBox->button(button)->click();
            }
        });
        dialog.findChild<QPushButton*>("worksheetCopyQuoteTextButton")->click();
        QVERIFY2(question.contains(issues[0].message), qPrintable(question));
        QCOMPARE(QGuiApplication::clipboard()->text(), button == QMessageBox::Yes ? text : QString("Before"));
    }

    dialog.setNotToExceed("Trench", 120.0);
    QCOMPARE(dialog.getWorksheet().notToExceed.at("Trench"), 120.0);
    QVERIFY(dialog.getQuoteText().contains("Trench - 100 ft, not to exceed 120 ft\t"));
    dialog.setNotToExceed("Trench", 0.0);
    QVERIFY(dialog.getWorksheet().notToExceed.empty());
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
    QVERIFY(qAbs(upgrade->getUnitPrice() * 4.0 - upgrade->amount) < 0.001);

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
            QCOMPARE(fields[2], QString("ESTIMATES"));
            QCOMPARE(fields[3], QString("03/09/2026"));
            QCOMPARE(fields[4], QString("Construction Income"));
            QVERIFY(fields[9].toDouble() < 0.0);
            QVERIFY(items.count(fields[11]));
            QVERIFY(qAbs(fields[9].toDouble() * fields[10].toDouble() - fields[6].toDouble()) < 0.01);
            splitSum += fields[6].toDouble();
            ++splitCount;
        }
    }

    // Items stay in QuickBooks for other jobs, so they are not described by the takeoff of this one
    for (const PDFAccountingLine& line : lines)
    {
        QVERIFY2(items[line.item].value(3) == items[line.item].value(4) && !items[line.item].value(3).contains(" - "), qPrintable(items[line.item].value(3)));
        QVERIFY(!items[line.item].value(3).startsWith("Alternate"));
    }
    QCOMPARE(transaction.value(2), QString("ESTIMATES"));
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

    // The estimate without the amounts of a plan, which can't be read, is not exported; the list of the items is
    PDFWorksheetResult incompleteResult = result;
    incompleteResult.unreadFiles << "E-102.pdf";
    const QString incompleteFileName = m_temporaryDirectory.filePath("incomplete.iif");
    QVERIFY(!PDFAccountingExport::writeFile(incompleteFileName, incompleteResult, job, settings, &errorMessage));
    QVERIFY(errorMessage.contains("E-102.pdf"));
    QVERIFY(!QFile::exists(incompleteFileName));
    PDFAccountingExportSettings itemsSettings = settings;
    itemsSettings.format = PDFAccountingFormat::QuickBooksOnlineItems;
    QVERIFY(PDFAccountingExport::writeFile(m_temporaryDirectory.filePath("items.csv"), incompleteResult, job, itemsSettings, &errorMessage));

    for (int i = 0; i < int(PDFAccountingFormat::LastFormat); ++i)
    {
        QVERIFY(!PDFAccountingExport::getFormatName(PDFAccountingFormat(i)).isEmpty());
        QVERIFY(!PDFAccountingExport::getFormatDescription(PDFAccountingFormat(i)).isEmpty());
        QVERIFY(PDFAccountingExport::getFileFilter(PDFAccountingFormat(i)).contains(PDFAccountingExport::getFileSuffix(PDFAccountingFormat(i))));
    }
}

void EstimateWorksheetTest::accountingTextsAndRounding()
{
    PDFEstimateWorksheet worksheet;
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "a", "2\" PVC conduit", PDFCostCategory::Material, 100.0, "ft", 3.0, QString(), QString(), QString(), QString() });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "b", QString("Owner\u2019s allowance \u2013 18\" base, \u00BD\" bolts"), PDFCostCategory::Other, 1.0, "ls", 500.0, QString(), QString(), QString(), QString() });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "c", "Concrete", PDFCostCategory::Material, 1.0 / 3.0, "CY", 90000.0, QString(), QString(), QString(), QString() });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "d", "Wire", PDFCostCategory::Material, 125000.0, "ft", 1.0 / 3.0, QString(), QString(), QString(), QString() });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "e", "Plate 12\" x 12\"", PDFCostCategory::Material, 1.0, "ea", 10.0, QString(), QString(), QString(), QString() });
    worksheet.job.client = "Smith \"Smitty\" Jones";
    const PDFWorksheetResult result = worksheet.calculate(PDFEstimate());

    // Inches of the sizes are not written as feet, the typographic characters are kept in the code page of Windows
    PDFAccountingExportSettings settings;
    settings.date = QDate(2026, 3, 9);
    const QByteArray iif = PDFAccountingExport::createFile(result, worksheet.job, settings);
    QVERIFY(iif.contains("2 in. PVC conduit"));
    QVERIFY(!iif.contains("2' PVC"));
    QVERIFY(iif.contains("Owner\x92s allowance \x96 18 in. base, \xBD in. bolts"));
    QVERIFY(iif.contains("Plate 12 in. x 12 in."));
    QVERIFY(iif.contains("Smith 'Smitty' Jones"));
    QVERIFY(!iif.contains('?'));
    QVERIFY(!iif.contains('"'));

    // The price (5 decimals) multiplied by the written quantity is the written amount
    int count = 0;
    for (const QByteArray& line : iif.split('\n'))
    {
        const QList<QByteArray> fields = line.trimmed().split('\t');
        if (fields.front() == "SPL")
        {
            ++count;
            QVERIFY2(qAbs(fields[9].toDouble() * fields[10].toDouble() - fields[6].toDouble()) < 0.0051, line.constData());
        }
    }
    QCOMPARE(count, 5);

    settings.format = PDFAccountingFormat::QuickBooksOnlineEstimate;
    const std::vector<QStringList> table = readCsv(PDFAccountingExport::createFile(result, worksheet.job, settings));
    QCOMPARE(table.size(), size_t(6));
    for (size_t i = 1; i < table.size(); ++i)
    {
        QVERIFY2(qAbs(table[i][8].toDouble() * table[i][9].toDouble() - table[i][10].toDouble()) < 0.0051, qPrintable(table[i].join(" | ")));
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
        return qAbs(product - amount) < 0.00501;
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
        for (size_t i = 1; i < table.size(); ++i)
        {
            const PDFReal quantity = table[i][8].toDouble();
            const PDFReal rate = table[i][9].toDouble();
            const PDFReal amount = table[i][10].toDouble();
            QVERIFY2(isSameAmount(quantity * rate, amount), qPrintable(table[i].join(" | ")));
            QCOMPARE(table[i][10], QString::number(lines[i - 1].amount, 'f', 2));
            sum += amount;

            // The quantities stay, only the cents of the amounts follow the rates
            const PDFAccountingLine& line = lines[i - 1];
            QCOMPARE(table[i][7], line.description);
            QVERIFY2(qAbs(quantity - line.quantity) < 1e-4, qPrintable(table[i].join(" | ")));
        }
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
