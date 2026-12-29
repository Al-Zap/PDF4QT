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
#include "pdfestimateworksheet.h"
#include "pdfaccountingexport.h"
#include "pdfpricelist.h"
#include "pdfutils.h"
#include "pdfquotecheck.h"
#include "pdfestimatelibrarydialog.h"
#include "pdftakeoffitems.h"

#include <QtTest>
#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
#include <QListWidget>
#include <QTableWidget>
#include <QPushButton>
#include <QTabWidget>
#include <QHeaderView>
#include <QDoubleSpinBox>
#include <QMessageBox>
#include <QWheelEvent>
#include <QTimer>
#include <QJsonArray>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QXmlStreamReader>

#include <map>

#include <zlib.h>

using namespace pdf;

/// Tests of the priced estimates of the takeoff (PDFEstimateLibrary, PDFEstimator,
/// PDFEstimateLibraryDialog)
class EstimateTest : public QObject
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
    void libraryJson();
    void libraryLoadAndSave();
    void damagedLibrary();
    void exampleLibrary();
    void unitConversion();
    void estimateOfCounts();
    void estimateOfLengthsAndAreas();
    void estimateOfMarkups();
    void unpricedTakeoff();
    void assemblyAliases();
    void itemTotals();
    void table();
    void csvFile();
    void xlsxWorkbook();
    void exportedUnitPrices();
    void dialogEditsLibrary();
    void dialogAssemblies();
    void repeatedAssemblies();
    void laborJson();
    void placeholderCrews();
    void laborUnits();
    void laborImport();
    void laborDialog();
    void sellPricesAndPlaceholders();
    void rateFileLocation();
    void dialogSellPricesAndPlaceholders();
    void dialogKeepsTypedPrices();
    void dialogSearch();
    void missingChosenLibrary();
    void mergeLibraries();
    void dialogPricesAsInEstimate();
    void dialogImportLibraryKeepsPrices();

private:
    /// Library: fixture, pole, labor, conduit, wire; assemblies A1 (count) and Trench (per foot)
    static PDFEstimateLibrary createLibrary();

    static PDFMarkupsSummaryItem createCount(const QString& label, int count);
    static PDFMarkupsSummaryItem createLength(const QString& label, PDFReal length, const QString& unit);
    static PDFMarkupsSummaryItem createArea(const QString& label, PDFReal area, const QString& unit);

    /// Reads the files of a ZIP archive (stored or deflated)
    static std::map<QString, QByteArray> readZipArchive(const QByteArray& archive);

    /// Reads the cells of a worksheet: reference (A1) -> value / formula ("=F4*H4")
    static std::map<QString, QString> readSheet(const QByteArray& sheet, std::map<QString, QString>* cachedValues = nullptr);

    QTemporaryDir m_temporaryDirectory;
};

void EstimateTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    QLocale::setDefault(QLocale::c());
}

PDFEstimateLibrary EstimateTest::createLibrary()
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

PDFMarkupsSummaryItem EstimateTest::createCount(const QString& label, int count)
{
    PDFMarkupsSummaryItem item;
    item.label = label;
    item.kind = PDFMarkupKind::Count;
    item.count = count;
    return item;
}

PDFMarkupsSummaryItem EstimateTest::createLength(const QString& label, PDFReal length, const QString& unit)
{
    PDFMarkupsSummaryItem item;
    item.label = label;
    item.kind = PDFMarkupKind::Length;
    item.count = 1;
    item.length = length;
    item.lengthUnit = unit;
    item.hasLength = true;
    return item;
}

PDFMarkupsSummaryItem EstimateTest::createArea(const QString& label, PDFReal area, const QString& unit)
{
    PDFMarkupsSummaryItem item;
    item.label = label;
    item.kind = PDFMarkupKind::Area;
    item.count = 1;
    item.area = area;
    item.areaUnit = unit;
    item.hasArea = true;
    return item;
}

std::map<QString, QByteArray> EstimateTest::readZipArchive(const QByteArray& archive)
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

std::map<QString, QString> EstimateTest::readSheet(const QByteArray& sheet, std::map<QString, QString>* cachedValues)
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

void EstimateTest::libraryJson()
{
    PDFEstimateLibrary library = createLibrary();
    library.materialTaxPercent = 6.0;
    library.markupPercent = 15.0;
    library.assemblies.push_back(PDFAssembly{ "parking", "Parking", PDFAssemblyBasis::Area, "sq ft", { } });

    bool ok = false;
    const PDFEstimateLibrary readLibrary = PDFEstimateLibrary::fromJson(library.toJson(), &ok);
    QVERIFY(ok);
    QCOMPARE(readLibrary, library);

    // Invalid data
    PDFEstimateLibrary::fromJson("not a json", &ok);
    QVERIFY(!ok);
    PDFEstimateLibrary::fromJson("[1, 2]", &ok);
    QVERIFY(!ok);
    PDFEstimateLibrary::fromJson("{\"toolchest\": []}", &ok);
    QVERIFY(!ok);

    // Invalid entries are skipped: no id, no name, duplicate id, components without an item
    const QByteArray data = R"({
        "items": [ { "id": "a", "name": "Item", "category": "labor", "unit": "hr", "unitCost": 10 },
                   { "id": "a", "name": "Duplicate" },
                   { "name": "No id" },
                   { "id": "b", "category": "unknown" },
                   { "id": "c", "name": "Unknown category", "category": "something" } ],
        "assemblies": [ { "id": "x", "name": "X", "basis": "length", "unit": "m", "components": [ { "item": "a", "quantity": 2 }, { "quantity": 3 }, { "item": "c" } ] },
                        { "id": "y" } ]
    })";
    const PDFEstimateLibrary partial = PDFEstimateLibrary::fromJson(data, &ok);
    QVERIFY(ok);
    QCOMPARE(partial.items.size(), size_t(2));
    QCOMPARE(partial.items[0].category, PDFCostCategory::Labor);
    QCOMPARE(partial.items[0].unitCost, 10.0);
    QCOMPARE(partial.items[1].category, PDFCostCategory::Other);
    QCOMPARE(partial.assemblies.size(), size_t(1));
    QCOMPARE(partial.assemblies[0].basis, PDFAssemblyBasis::Length);
    QCOMPARE(partial.assemblies[0].components.size(), size_t(2));
    QCOMPARE(partial.assemblies[0].components[0].quantity, 2.0);
    QCOMPARE(partial.assemblies[0].components[1].quantity, 1.0);

    // Removal of an item removes it from the assemblies
    PDFEstimateLibrary removed = createLibrary();
    removed.removeItem("labor");
    QVERIFY(!removed.findItem("labor"));
    QCOMPARE(removed.findAssembly("a1")->components.size(), size_t(2));
    QCOMPARE(removed.getUnitPrice(*removed.findAssembly("a1")), 1550.0);
}

void EstimateTest::libraryLoadAndSave()
{
    const QString fileName = QDir(m_temporaryDirectory.path()).filePath("prices/library.json");
    QVERIFY(PDFEstimateLibrary::load(fileName).isEmpty());

    const PDFEstimateLibrary library = createLibrary();
    QVERIFY(PDFEstimateLibrary::save(library, fileName));
    QCOMPARE(PDFEstimateLibrary::load(fileName), library);

    // The library is kept next to the tool chest
    QCOMPARE(QFileInfo(PDFEstimateLibrary::getDefaultFileName()).fileName(), QString("estimate-library.json"));
    QVERIFY(PDFEstimateLibrary::createId() != PDFEstimateLibrary::createId());
}

void EstimateTest::damagedLibrary()
{
    const QString fileName = QDir(m_temporaryDirectory.path()).filePath("damaged/library.json");
    const QString backupFileName = PDFEstimateLibrary::getBackupFileName(fileName);
    auto readFile = [](const QString& name)
    {
        QFile file(name);
        return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
    };
    auto writeFile = [](const QString& name, const QByteArray& data)
    {
        QFile file(name);
        return file.open(QFile::WriteOnly) && file.write(data) == data.size();
    };

    // A missing file is an empty library, no error
    QVERIFY(PDFEstimateLibrary::getFileError(fileName).isEmpty());
    QVERIFY(!PDFEstimateLibrary::hasBackup(fileName));
    QVERIFY(!PDFEstimateLibrary::restoreBackup(fileName));

    // The library before the last change is in the backup, also when it is saved again unchanged
    PDFEstimateLibrary library = createLibrary();
    QVERIFY(PDFEstimateLibrary::save(library, fileName));
    QVERIFY(!QFileInfo::exists(backupFileName));
    const PDFEstimateLibrary firstLibrary = library;
    library.items.front().unitCost += 1.0;
    QVERIFY(PDFEstimateLibrary::save(library, fileName));
    QVERIFY(PDFEstimateLibrary::save(library, fileName));
    QCOMPARE(PDFEstimateLibrary::load(fileName), library);
    QCOMPARE(PDFEstimateLibrary::load(backupFileName), firstLibrary);

    // A file cut by a synchronization is reported and never overwritten
    QByteArray damagedData = readFile(fileName);
    damagedData.chop(5);
    QVERIFY(writeFile(fileName, damagedData));
    QVERIFY(PDFEstimateLibrary::getFileError(fileName).contains("damaged"));
    QVERIFY(!PDFEstimateLibrary::save(createLibrary(), fileName));
    QCOMPARE(readFile(fileName), damagedData);
    QCOMPARE(PDFEstimateLibrary::load(backupFileName), firstLibrary);

    // The backup is restored, the damaged file is kept
    QVERIFY(PDFEstimateLibrary::hasBackup(fileName));
    QVERIFY(PDFEstimateLibrary::restoreBackup(fileName));
    QVERIFY(PDFEstimateLibrary::getFileError(fileName).isEmpty());
    QCOMPARE(PDFEstimateLibrary::load(fileName), firstLibrary);
    QCOMPARE(readFile(fileName + ".damaged"), damagedData);
    QVERIFY(PDFEstimateLibrary::save(library, fileName));

    // A damaged backup is not offered
    QVERIFY(writeFile(backupFileName, "{"));
    QVERIFY(!PDFEstimateLibrary::hasBackup(fileName));
}

void EstimateTest::exampleLibrary()
{
    const PDFEstimateLibrary library = PDFEstimateLibrary::createExample();
    QVERIFY(!library.items.empty());
    QVERIFY(!library.assemblies.empty());

    for (const PDFAssembly& assembly : library.assemblies)
    {
        QVERIFY(!assembly.components.empty());
        for (const PDFAssemblyComponent& component : assembly.components)
        {
            QVERIFY(library.findItem(component.itemId));
        }
        QVERIFY(library.getUnitPrice(assembly) > 0.0);
    }

    // The pole light: area light, pole, base, auger truck, 3 h of the electrician and 2 h of the laborer by the labor units
    const std::vector<const PDFAssembly*> poleLight = library.findAssembliesByName("sl1");
    QCOMPARE(poleLight.size(), size_t(1));
    QCOMPARE(library.getUnitPrice(*poleLight.front()), 650.0 + 900.0 + 450.0 + 3 * 95.0 + 2 * 55.0 + 150.0);

    // Trench is priced per foot
    const std::vector<const PDFAssembly*> trench = library.findAssembliesByName(" Trench ");
    QCOMPARE(trench.size(), size_t(1));
    QCOMPARE(trench.front()->basis, PDFAssemblyBasis::Length);
    QCOMPARE(PDFEstimator::getAssemblyUnit(*trench.front()), QString("ft"));
    QVERIFY(library.findAssembliesByName(QString()).empty());
}

void EstimateTest::assemblyAliases()
{
    PDFEstimateLibrary library = createLibrary();

    // Plain markups of a plan (subject of the measurement, fixture type A) have no assembly
    const PDFMarkupsSummaryItems takeoff{ createCount("A", 3), createLength("Length Measurement", 727.0, "ft") };
    const PDFEstimate unpriced = PDFEstimator::calculate(library, takeoff);
    QCOMPARE(unpriced.unpricedCount, 2);
    QCOMPARE(unpriced.total, 0.0);

    // Suggestions: only assemblies of the kind, words shared with the label first (plural = singular)
    library.assemblies.push_back(PDFAssembly{ "pole20", "Pole 20 ft with Base", PDFAssemblyBasis::Count, QString(), { { "pole", 1.0 } } });
    std::vector<int> scores;
    std::vector<const PDFAssembly*> suggested = library.suggestAssemblies("Poles", PDFMarkupKind::Count, &scores);
    QCOMPARE(suggested.size(), size_t(2));
    QCOMPARE(suggested.front()->id, QString("pole20"));
    QCOMPARE(scores, std::vector<int>({ 1, 0 }));
    suggested = library.suggestAssemblies("Length Measurement", PDFMarkupKind::Length, &scores);
    QCOMPARE(suggested.size(), size_t(1));
    QCOMPARE(suggested.front()->id, QString("trench"));
    QCOMPARE(scores.front(), 0);
    QVERIFY(library.suggestAssemblies("Trench", PDFMarkupKind::Area).empty());

    // Sizes decide between the assemblies of the same words, another size is not suggested
    PDFEstimateLibrary sizes = createLibrary();
    sizes.assemblies.clear();
    for (const char* name : { "Conduit 1 in PVC, #10", "Conduit 1-1/4 in PVC, #8", "Conduit 2 in PVC, #6", "Trench and Conduit in Grass" })
    {
        sizes.assemblies.push_back(PDFAssembly{ name, name, PDFAssemblyBasis::Length, "ft", { { "pole", 1.0 } } });
    }
    auto suggest = [&sizes, &scores](const char* label)
    {
        const std::vector<const PDFAssembly*> assemblies = sizes.suggestAssemblies(label, PDFMarkupKind::Length, &scores);
        return scores.front() > 0 ? assemblies.front()->name : QString();
    };
    QCOMPARE(suggest("2\" PVC Conduit"), QString("Conduit 2 in PVC, #6"));
    QCOMPARE(suggest("PVC conduit 2 inch"), QString("Conduit 2 in PVC, #6"));
    QCOMPARE(suggest("1 1/4\" PVC"), QString("Conduit 1-1/4 in PVC, #8"));
    QCOMPARE(suggest("1.25 in PVC"), QString("Conduit 1-1/4 in PVC, #8"));
    QCOMPARE(suggest("1\" PVC"), QString("Conduit 1 in PVC, #10"));
    QCOMPARE(suggest("4\" PVC"), QString());
    QCOMPARE(suggest("PVC"), QString("Conduit 1 in PVC, #10"));
    QCOMPARE(suggest("Trench 24\""), QString("Trench and Conduit in Grass"));
    QVERIFY(library.suggestAssemblies("Trench", PDFMarkupKind::Cloud).empty());

    // The labels become aliases of the assemblies, the rows are priced
    QVERIFY(library.addAlias("a1", " A "));
    QVERIFY(library.addAlias("trench", "Length Measurement"));
    QVERIFY(library.addAlias("trench", "length measurement"));
    QVERIFY(library.addAlias("a1", "a1"));
    QVERIFY(!library.addAlias("missing", "A"));
    QVERIFY(!library.addAlias("a1", "  "));
    QCOMPARE(library.findAssembly("trench")->aliases, QStringList({ "Length Measurement" }));
    QCOMPARE(library.findAssembly("a1")->aliases, QStringList({ "A" }));
    QVERIFY(library.findAssembly("a1")->matchesLabel("a"));
    QCOMPARE(library.findAssembliesByName("a").size(), size_t(1));

    const PDFEstimate priced = PDFEstimator::calculate(library, takeoff);
    QCOMPARE(priced.unpricedCount, 0);
    const PDFReal expected = 3 * library.getUnitPrice(*library.findAssembly("a1")) + 727.0 * library.getUnitPrice(*library.findAssembly("trench"));
    QVERIFY(qAbs(priced.total - expected) < 0.01);

    // JSON round trip (no entry without aliases, duplicates and the name dropped)
    QVERIFY(!library.findAssembly("pole20")->toJson().contains("aliases"));
    QCOMPARE(PDFEstimateLibrary::fromJson(library.toJson()), library);
    QJsonObject object = library.findAssembly("a1")->toJson();
    object["aliases"] = QJsonArray({ "A", "a", "A1", " ", "SL-A" });
    QCOMPARE(PDFAssembly::fromJson(object).aliases, QStringList({ "A", "SL-A" }));

    // Plain markups priced by an alias get the properties of the takeoff item of the assembly
    library.assemblies[0].components.push_back(PDFAssemblyComponent{ "fixture", 1.0, "Heads" });
    PDFMarkupsListItems markups(2);
    for (PDFMarkupsListItem& markup : markups)
    {
        markup.kind = PDFMarkupKind::Count;
        markup.subject = "a";
    }
    PDFMarkupsListItem own = markups.front();
    own.subject = "A";
    own.takeoffInputs = { PDFTakeoffProperty{ "Heads", "4" } };
    markups.push_back(own);
    const PDFEstimate withoutItem = PDFEstimator::calculate(library, markups);
    QVERIFY(withoutItem.formulaErrorCount > 0);

    PDFTakeoffItemLibrary takeoffItems;
    PDFTakeoffItem item;
    item.id = "item-a1";
    item.name = "Pole light";
    item.assemblyId = "a1";
    item.properties = { PDFTakeoffProperty{ "Heads", "2" } };
    takeoffItems.items.push_back(item);
    PDFEstimator::applyAssemblyItemProperties(library, takeoffItems, markups);
    QCOMPARE(markups[0].takeoffProperties, item.properties);
    QCOMPARE(markups[1].takeoffProperties, item.properties);
    QVERIFY(markups[2].takeoffProperties.empty());
    QVERIFY(markups[0].takeoffItemId.isEmpty());
    const PDFEstimate withItem = PDFEstimator::calculate(library, markups);
    QCOMPARE(withItem.formulaErrorCount, 0);
    PDFReal heads = 0.0;
    for (const PDFEstimateLine& line : withItem.lines)
    {
        heads += line.formula == "Heads" ? line.quantity : 0.0;
    }
    QCOMPARE(heads, 2.0 + 2.0 + 4.0);
}

void EstimateTest::unitConversion()
{
    PDFReal result = 0.0;

    QVERIFY(PDFEstimator::convertLength(100.0, "m", "ft", result));
    QVERIFY(qAbs(result - 328.08398950131) < 1e-9);
    QVERIFY(PDFEstimator::convertLength(3.0, "yd", "FT", result));
    QVERIFY(qAbs(result - 9.0) < 1e-12);
    QVERIFY(PDFEstimator::convertLength(24.0, "in", "ft", result));
    QVERIFY(qAbs(result - 2.0) < 1e-12);
    QVERIFY(PDFEstimator::convertLength(1.0, "mi", "ft", result));
    QVERIFY(qAbs(result - 5280.0) < 1e-9);
    QVERIFY(PDFEstimator::convertLength(1.0, "km", "m", result));
    QVERIFY(qAbs(result - 1000.0) < 1e-12);
    QVERIFY(PDFEstimator::convertLength(10.0, "ft-in", "ft", result));
    QCOMPARE(result, 10.0);
    QVERIFY(PDFEstimator::convertLength(1500.0, "mm", "m.", result));
    QVERIFY(qAbs(result - 1.5) < 1e-12);

    // Same units and an assembly without a unit need no conversion
    QVERIFY(PDFEstimator::convertLength(7.0, "pt", "pt", result));
    QCOMPARE(result, 7.0);
    QVERIFY(PDFEstimator::convertLength(7.0, "pt", QString(), result));
    QCOMPARE(result, 7.0);

    // Unknown units
    QVERIFY(!PDFEstimator::convertLength(7.0, "pt", "ft", result));
    QVERIFY(!PDFEstimator::convertLength(7.0, "ft", "furlong", result));

    QVERIFY(PDFEstimator::convertArea(1.0, "sq m", "sq ft", result));
    QVERIFY(qAbs(result - 10.7639104167) < 1e-9);
    QVERIFY(PDFEstimator::convertArea(9.0, "sq ft", "sy", result));
    QVERIFY(qAbs(result - 1.0) < 1e-12);
    QVERIFY(PDFEstimator::convertArea(1.0, "m²", "ft2", result));
    QVERIFY(qAbs(result - 10.7639104167) < 1e-9);
    QVERIFY(PDFEstimator::convertArea(144.0, "sq. in", "SF", result));
    QVERIFY(qAbs(result - 1.0) < 1e-12);
    QVERIFY(PDFEstimator::convertArea(2.0, "square yards", "sq ft", result));
    QVERIFY(qAbs(result - 18.0) < 1e-12);
    QVERIFY(PDFEstimator::convertArea(1.0, "m^2", "sqm", result));
    QVERIFY(qAbs(result - 1.0) < 1e-12);
    QVERIFY(!PDFEstimator::convertArea(1.0, "sq pt", "sq ft", result));

    // An assembly without a unit prices feet and square feet as the dialog shows it
    {
        PDFEstimateLibrary library = createLibrary();
        PDFAssembly assembly;
        assembly.id = "fence";
        assembly.name = "Fence";
        assembly.basis = PDFAssemblyBasis::Length;
        assembly.components = { { library.items.front().id, 1.0 } };
        library.assemblies.push_back(assembly);
        PDFMarkupsSummaryItem fence;
        fence.label = "Fence";
        fence.kind = PDFMarkupKind::Length;
        fence.count = 1;
        fence.length = 10.0;
        fence.lengthUnit = "yd";
        fence.hasLength = true;
        const PDFEstimate estimate = PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ fence });
        QVERIFY(!estimate.lines.empty());
        QVERIFY(qAbs(estimate.lines.front().quantity - 30.0) < 1e-9);
    }

    // Units of the settings of the measurements without a length unit
    QVERIFY(PDFEstimator::convertArea(1.0, "acre", "sq ft", result));
    QVERIFY(qAbs(result - 43560.0) < 1e-6);
    QVERIFY(PDFEstimator::convertArea(4840.0, "SY", "Acres", result));
    QVERIFY(qAbs(result - 1.0) < 1e-9);
    QVERIFY(PDFEstimator::convertArea(2.0, "hectare", "sq m", result));
    QVERIFY(qAbs(result - 20000.0) < 1e-6);
    QVERIFY(PDFEstimator::convertArea(2500.0, "sq ft", "MSF", result));
    QVERIFY(qAbs(result - 2.5) < 1e-9);
}

void EstimateTest::estimateOfCounts()
{
    PDFEstimateLibrary library = createLibrary();
    library.materialTaxPercent = 6.0;
    library.markupPercent = 10.0;

    // Letter case and spaces of the label are ignored
    const PDFEstimate estimate = PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ createCount(" a1 ", 4) });
    QCOMPARE(estimate.lines.size(), size_t(3));
    QCOMPARE(estimate.unpricedCount, 0);

    const PDFEstimateLine& fixture = estimate.lines[0];
    QVERIFY(fixture.priced);
    QCOMPARE(fixture.takeoffLabel, QString(" a1 "));
    QCOMPARE(fixture.takeoffQuantity, 4.0);
    QCOMPARE(fixture.takeoffUnit, QString("ea"));
    QCOMPARE(fixture.assemblyId, QString("a1"));
    QCOMPARE(fixture.itemName, QString("LED area light"));
    QCOMPARE(fixture.quantity, 4.0);
    QCOMPARE(fixture.total, 2600.0);
    QCOMPARE(estimate.lines[2].quantity, 12.0);
    QCOMPARE(estimate.lines[2].category, PDFCostCategory::Labor);

    QCOMPARE(estimate.categoryTotals[size_t(PDFCostCategory::Material)], 6200.0);
    QCOMPARE(estimate.categoryTotals[size_t(PDFCostCategory::Labor)], 1200.0);
    QCOMPARE(estimate.subtotal, 7400.0);
    QCOMPARE(estimate.tax, 372.0);
    QCOMPARE(estimate.markup, 777.2);
    QCOMPARE(estimate.total, 8549.2);
}

void EstimateTest::estimateOfLengthsAndAreas()
{
    PDFEstimateLibrary library = createLibrary();
    library.items.push_back(PDFCostItem{ "asphalt", "Asphalt patch", PDFCostCategory::Subcontract, "sq yd", 45.0 });
    library.assemblies.push_back(PDFAssembly{ "patch", "Patch", PDFAssemblyBasis::Area, "sq yd", { { "asphalt", 1.0 } } });

    // 100 m of the trench is 328.08 ft, 27 sq ft of the patch is 3 sq yd
    const PDFEstimate estimate = PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ createLength("Trench", 100.0, "m"), createArea("Patch", 27.0, "sq ft") });
    QCOMPARE(estimate.unpricedCount, 0);
    QCOMPARE(estimate.lines.size(), size_t(4));

    const PDFReal feet = 100.0 / 0.3048;
    QVERIFY(qAbs(estimate.lines[0].takeoffQuantity - feet) < 1e-9);
    QCOMPARE(estimate.lines[0].takeoffUnit, QString("ft"));
    QVERIFY(qAbs(estimate.lines[1].quantity - 3.0 * feet) < 1e-9);
    QCOMPARE(estimate.lines[2].category, PDFCostCategory::Equipment);
    QVERIFY(qAbs(estimate.lines[3].quantity - 3.0) < 1e-12);
    QCOMPARE(estimate.lines[3].takeoffUnit, QString("sq yd"));
    QVERIFY(qAbs(estimate.subtotal - (feet * (1.5 + 0.75 + 2.0) + 135.0)) < 1e-9);

    // A count and a length assembly of the same name both price the measurement
    library.items.push_back(PDFCostItem{ "box", "Pull box", PDFCostCategory::Material, "ea", 80.0 });
    library.assemblies.push_back(PDFAssembly{ "trench-box", "trench", PDFAssemblyBasis::Count, QString(), { { "box", 1.0 } } });
    const PDFEstimate both = PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ createLength("Trench", 10.0, "ft") });
    QCOMPARE(both.lines.size(), size_t(4));
    QCOMPARE(both.subtotal, 10.0 * 4.25 + 80.0);
}

void EstimateTest::estimateOfMarkups()
{
    // Markups are summarized first: the counted fixtures of a type are summed up
    PDFMarkupsListItems markups;
    for (int i = 0; i < 3; ++i)
    {
        PDFMarkupsListItem item;
        item.kind = PDFMarkupKind::Count;
        item.subject = "A1";
        markups.push_back(item);
    }
    PDFMarkupsListItem length;
    length.kind = PDFMarkupKind::Length;
    length.subject = "Trench";
    length.length = 40.0;
    length.lengthUnit = "ft";
    markups.push_back(length);
    length.length = 60.0;
    markups.push_back(length);

    const PDFEstimate estimate = PDFEstimator::calculate(createLibrary(), markups);
    QCOMPARE(estimate.unpricedCount, 0);
    QCOMPARE(estimate.lines.front().takeoffQuantity, 3.0);
    QCOMPARE(estimate.lines.back().takeoffQuantity, 100.0);
    QCOMPARE(estimate.subtotal, 3 * 1850.0 + 100.0 * 4.25);
    QCOMPARE(estimate.rejectedCount, 0);

    // Rejected markups are not priced (also the last one of a row, a rejected note is not a
    // takeoff), hidden markups and markups with another status are
    markups[0].status = PDFMarkupStatus::Rejected;
    markups[1].status = PDFMarkupStatus::Accepted;
    markups[2].hidden = true;
    markups[3].status = PDFMarkupStatus::Rejected;
    PDFMarkupsListItem note;
    note.kind = PDFMarkupKind::Other;
    note.status = PDFMarkupStatus::Rejected;
    markups.push_back(note);
    const PDFEstimate reviewed = PDFEstimator::calculate(createLibrary(), markups);
    QCOMPARE(reviewed.rejectedCount, 2);
    QCOMPARE(reviewed.lines.front().takeoffQuantity, 2.0);
    QCOMPARE(reviewed.lines.back().takeoffQuantity, 60.0);
    QCOMPARE(reviewed.subtotal, 2 * 1850.0 + 60.0 * 4.25);

    markups[4].status = PDFMarkupStatus::Rejected;
    const PDFEstimate withoutTrench = PDFEstimator::calculate(createLibrary(), markups);
    QCOMPARE(withoutTrench.subtotal, 2 * 1850.0);
    QCOMPARE(withoutTrench.unpricedCount, 0);
}

void EstimateTest::unpricedTakeoff()
{
    PDFEstimateLibrary library = createLibrary();
    library.assemblies.push_back(PDFAssembly{ "empty", "Empty", PDFAssemblyBasis::Count, QString(), { } });
    library.assemblies.push_back(PDFAssembly{ "missing", "Missing", PDFAssemblyBasis::Count, QString(), { { "fixture", 1.0 }, { "deleted", 1.0 } } });

    PDFMarkupsSummaryItem cloud;
    cloud.label = "Revision";
    cloud.kind = PDFMarkupKind::Cloud;
    cloud.count = 5;

    PDFMarkupsSummaryItem uncalibrated = createLength("Trench", 500.0, "pt");

    PDFMarkupsSummaryItem countOfLengthAssembly = createCount("Trench", 2);

    const PDFEstimate estimate = PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ createCount("B2", 3), cloud, uncalibrated, countOfLengthAssembly,
                                                                                         createLength("Conduit", 12.0, "ft"), createArea("Lawn", 5.0, "sq ft"),
                                                                                         createCount("Empty", 1), createCount("Missing", 2) });

    // Clouds are not a takeoff, the rest is listed without a price
    auto findLine = [&estimate](const QString& label, int index = 0) -> const PDFEstimateLine*
    {
        for (const PDFEstimateLine& line : estimate.lines)
        {
            if (line.takeoffLabel == label && index-- == 0)
            {
                return &line;
            }
        }
        return nullptr;
    };

    QVERIFY(!findLine("Revision"));
    QVERIFY(findLine("B2") && !findLine("B2")->priced);
    QCOMPARE(findLine("B2")->note, QString("No assembly"));
    QCOMPARE(findLine("B2")->takeoffQuantity, 3.0);
    QCOMPARE(findLine("Trench")->note, QString("Can't convert pt to ft"));
    QCOMPARE(findLine("Trench")->assemblyId, QString("trench"));
    QCOMPARE(findLine("Trench", 1)->note, QString("No length measured"));
    QCOMPARE(findLine("Conduit")->takeoffQuantity, 12.0);
    QCOMPARE(findLine("Conduit")->takeoffUnit, QString("ft"));
    QCOMPARE(findLine("Lawn")->takeoffUnit, QString("sq ft"));
    QCOMPARE(findLine("Empty")->note, QString("Assembly has no items"));

    // The existing items of the assembly are priced
    QVERIFY(findLine("Missing", 0)->priced);
    QCOMPARE(findLine("Missing", 1)->note, QString("Missing cost item"));

    QCOMPARE(estimate.unpricedCount, 7);
    QCOMPARE(estimate.subtotal, 1300.0);

    // An area assembly needs an area
    library.assemblies.push_back(PDFAssembly{ "lawn", "Lawn", PDFAssemblyBasis::Area, "sq ft", { { "fixture", 1.0 } } });
    const PDFEstimate area = PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ createCount("Lawn", 1), createArea("Lawn", 2.0, "sq pt") });
    QCOMPARE(area.unpricedCount, 2);
    QCOMPARE(area.lines[0].note, QString("No area measured"));
    QCOMPARE(area.lines[1].note, QString("Can't convert sq pt to sq ft"));
}

void EstimateTest::itemTotals()
{
    PDFEstimateLibrary library = createLibrary();
    library.assemblies.push_back(PDFAssembly{ "b2", "B2", PDFAssemblyBasis::Count, QString(), { { "fixture", 2.0 }, { "labor", 1.0 } } });

    const PDFEstimate estimate = PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ createCount("A1", 2), createCount("B2", 1), createCount("C3", 1) });
    const std::vector<PDFEstimateItemTotal> totals = estimate.getItemTotals();

    // Material first (by name), then labor
    QCOMPARE(totals.size(), size_t(3));
    QCOMPARE(totals[0].itemName, QString("LED area light"));
    QCOMPARE(totals[0].quantity, 4.0);
    QCOMPARE(totals[0].total, 2600.0);
    QCOMPARE(totals[1].itemName, QString("Pole, 20 ft"));
    QCOMPARE(totals[2].itemName, QString("Electrician"));
    QCOMPARE(totals[2].quantity, 7.0);

    // Parts given by formulas, which are not needed by the takeoff (no elbows, no fixtures by
    // others), are not in the material list
    PDFAssemblyComponent elbows{ "pole", 1.0 };
    elbows.formula = "Qty * 0";
    library.assemblies.push_back(PDFAssembly{ "d4", "D4", PDFAssemblyBasis::Count, QString(), { { "fixture", 1.0 }, elbows } });
    const PDFEstimate formulaEstimate = PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ createCount("D4", 2) });
    QCOMPARE(formulaEstimate.formulaErrorCount, 0);
    const std::vector<PDFEstimateItemTotal> neededTotals = formulaEstimate.getItemTotals();
    QCOMPARE(neededTotals.size(), size_t(1));
    QCOMPARE(neededTotals[0].itemName, QString("LED area light"));
}

void EstimateTest::table()
{
    PDFEstimateLibrary library = createLibrary();
    library.materialTaxPercent = 6.5;
    library.markupPercent = 10.0;

    const PDFEstimate estimate = PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ createCount("A1", 2), createCount("B2", 1) });
    const std::vector<QStringList> table = PDFEstimator::createTable(estimate);

    // Header, 3 lines of A1, B2 without a price, empty row, labor hours, material, labor, subtotal, tax, markup, total
    QCOMPARE(table.size(), size_t(1 + 4 + 1 + 7));
    QCOMPARE(table[0].size(), 9);
    QCOMPARE(table[1], QStringList({ "A1", "2", "ea", "LED area light", "Material", "2", "ea", "650.00", "1300.00" }));
    QCOMPARE(table[4], QStringList({ "B2", "1", "ea", "No assembly", "", "", "", "", "" }));
    QVERIFY(table[5].isEmpty());
    QCOMPARE(table[6].at(7), QString("Labor Hours"));
    QCOMPARE(table[6].at(8), QString("6"));
    QCOMPARE(table[7].at(7), QString("Material"));
    QCOMPARE(table[7].at(8), QString("3100.00"));
    QCOMPARE(table[8].at(7), QString("Labor"));
    QCOMPARE(table[10].at(7), QString("Sales Tax on Material (6.5 %)"));
    QCOMPARE(table[10].at(8), QString("201.50"));
    QCOMPARE(table.back().at(7), QString("Total"));
    QCOMPARE(table.back().at(8), QString::number(estimate.total, 'f', 2));

    const std::vector<QStringList> itemsTable = PDFEstimator::createItemTotalsTable(estimate);
    QCOMPARE(itemsTable.size(), size_t(4));
    QCOMPARE(itemsTable[3], QStringList({ "Electrician", "Labor", "6", "hr", "100.00", "600.00" }));

    QCOMPARE(PDFEstimator::formatCurrency(1234.5), QString("$1,234.50"));
    QCOMPARE(PDFEstimator::getCategoryFromKey(PDFEstimator::getCategoryKey(PDFCostCategory::Subcontract)), PDFCostCategory::Subcontract);
}

void EstimateTest::csvFile()
{
    PDFEstimateLibrary library = createLibrary();
    library.items[0].name = "=HYPERLINK(\"http://example.com\")";

    const PDFEstimate estimate = PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ createCount("A1", 1), createLength("Trench", 10.0, "ft") });
    const QString fileName = QDir(m_temporaryDirectory.path()).filePath("estimate.csv");
    QString errorMessage;
    QVERIFY(PDFEstimator::writeFile(fileName, estimate, "Site", &errorMessage));

    QFile file(fileName);
    QVERIFY(file.open(QFile::ReadOnly));
    const QByteArray data = file.readAll();
    QVERIFY(data.startsWith("\xEF\xBB\xBF"));
    const QString text = QString::fromUtf8(data.mid(3));
    QVERIFY(text.startsWith("Takeoff Item,Takeoff Qty,Takeoff Unit,Cost Item,Category,Quantity,Unit,Unit Cost,Total\r\n"));
    QVERIFY(text.contains("Trench,10,ft,\"PVC conduit, 1 in\",Material,10,ft,1.50,15.00\r\n"));
    // A formula in a name of an item is written as a text
    QVERIFY(text.contains("\"'=HYPERLINK(\"\"http://example.com\"\")\""));
    QVERIFY(text.contains("Material List\r\n"));

    QVERIFY(!PDFEstimator::writeFile(QDir(m_temporaryDirectory.path()).filePath("missing/estimate.csv"), estimate, QString(), &errorMessage));
    QVERIFY(errorMessage.contains("estimate.csv"));
}

void EstimateTest::xlsxWorkbook()
{
    PDFEstimateLibrary library = createLibrary();
    library.materialTaxPercent = 8.0;
    library.markupPercent = 12.5;
    library.items[0].name = "=1+1 <light> & \"pole\"";

    const PDFEstimate estimate = PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ createCount("A1", 2), createLength("Trench", 10.0, "ft"), createCount("B2", 1) });

    for (const bool compress : { false, true })
    {
        const std::map<QString, QByteArray> files = readZipArchive(PDFEstimator::createXlsx(estimate, "Site Lighting", compress));
        QCOMPARE(files.size(), size_t(8));
        for (const char* part : { "[Content_Types].xml", "_rels/.rels", "xl/workbook.xml", "xl/_rels/workbook.xml.rels", "xl/styles.xml", "xl/worksheets/sheet1.xml", "xl/worksheets/sheet2.xml", "xl/worksheets/sheet3.xml" })
        {
            QVERIFY2(files.count(part), part);

            // Every part is a well formed XML document
            QXmlStreamReader reader(files.at(part));
            while (!reader.atEnd())
            {
                reader.readNext();
            }
            QVERIFY2(!reader.hasError(), part);
        }

        QVERIFY(files.at("xl/workbook.xml").contains("name=\"Estimate\""));
        QVERIFY(files.at("xl/workbook.xml").contains("name=\"Material List\""));
        QVERIFY(files.at("xl/workbook.xml").contains("r:id=\"rId2\""));
        QVERIFY(files.at("xl/styles.xml").contains("&quot;$&quot;#,##0.00"));

        std::map<QString, QString> cachedValues;
        const std::map<QString, QString> cells = readSheet(files.at("xl/worksheets/sheet1.xml"), &cachedValues);
        QCOMPARE(cells.at("A1"), QString("Estimate - Site Lighting"));
        QCOMPARE(cells.at("A3"), QString("Takeoff Item"));
        QCOMPARE(cells.at("I3"), QString("Total"));

        // Lines from the row 4: A1 has 3 items, trench 3 items, B2 has no price (row 10)
        QCOMPARE(cells.at("A4"), QString("A1"));
        QCOMPARE(cells.at("B4"), QString("2"));
        QCOMPARE(cells.at("D4"), QString("=1+1 <light> & \"pole\""));
        QCOMPARE(cells.at("H4"), QString("650"));
        QCOMPARE(cells.at("I4"), QString("=F4*H4"));
        QCOMPARE(cachedValues.at("I4"), QString("1300"));
        QCOMPARE(cells.at("A10"), QString("B2"));
        QCOMPARE(cells.at("D10"), QString("No assembly"));
        QVERIFY(!cells.count("I10"));

        // Totals: categories (rows 12 - 16), subtotal, tax, markup, total
        QCOMPARE(cells.at("G12"), QString("Material"));
        QCOMPARE(cells.at("I12"), QString("=SUMIF($E$4:$E$10,\"Material\",$I$4:$I$10)"));
        QCOMPARE(cachedValues.at("I12").toDouble(), estimate.categoryTotals[size_t(PDFCostCategory::Material)]);
        QCOMPARE(cells.at("G14"), QString("Equipment"));
        QCOMPARE(cachedValues.at("I14").toDouble(), 20.0);
        QCOMPARE(cells.at("G17"), QString("Subtotal"));
        QCOMPARE(cells.at("I17"), QString("=SUM($I$4:$I$10)"));
        QCOMPARE(cells.at("H18"), QString("0.08"));
        QCOMPARE(cells.at("I18"), QString("=I12*H18"));
        QCOMPARE(cells.at("H19"), QString("0.125"));
        QCOMPARE(cells.at("I19"), QString("=(I17+I18)*H19"));
        QCOMPARE(cells.at("G20"), QString("Total"));
        QCOMPARE(cells.at("I20"), QString("=I17+I18+I19"));
        QVERIFY(qAbs(cachedValues.at("I20").toDouble() - estimate.total) < 1e-9);

        const std::map<QString, QString> itemCells = readSheet(files.at("xl/worksheets/sheet2.xml"));
        QCOMPARE(itemCells.at("A1"), QString("Cost Item"));
        QCOMPARE(itemCells.at("F2"), QString("=C2*E2"));
        const int lastRow = 1 + int(estimate.getItemTotals().size());
        QCOMPARE(itemCells.at(QString("F%1").arg(lastRow + 2)), QString("=SUM(F2:F%1)").arg(lastRow));
    }

    // Subtotals of the spaces: a name with a wildcard or an operator is an exact criterion
    PDFMarkupsSummaryItem first = createCount("A1", 1);
    first.space = "Lot *";
    PDFMarkupsSummaryItem second = createCount("A1", 2);
    second.space = "Lot 1";
    PDFMarkupsSummaryItem third = createCount("A1", 3);
    third.space = ">5";
    const PDFEstimate spaceEstimate = PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ first, second, third });
    QCOMPARE(spaceEstimate.spaceSubtotals.size(), size_t(3));
    const std::map<QString, QString> spaceCells = readSheet(readZipArchive(PDFEstimator::createXlsx(spaceEstimate, QString(), false)).at("xl/worksheets/sheet1.xml"));
    QStringList spaceFormulas;
    for (const auto& [reference, text] : spaceCells)
    {
        if (text.startsWith("=SUMIF($J"))
        {
            spaceFormulas << text;
        }
    }
    QCOMPARE(spaceFormulas.size(), 3);
    QVERIFY2(spaceFormulas.contains("=SUMIF($J$4:$J$12,\"=Lot ~*\",$I$4:$I$12)"), qPrintable(spaceFormulas.join(' ')));
    QVERIFY2(spaceFormulas.contains("=SUMIF($J$4:$J$12,\"=Lot 1\",$I$4:$I$12)"), qPrintable(spaceFormulas.join(' ')));
    QVERIFY2(spaceFormulas.contains("=SUMIF($J$4:$J$12,\"=>5\",$I$4:$I$12)"), qPrintable(spaceFormulas.join(' ')));

    // Estimate without lines is still a valid workbook
    const std::map<QString, QByteArray> empty = readZipArchive(PDFEstimator::createXlsx(PDFEstimate(), QString(), false));
    QCOMPARE(readSheet(empty.at("xl/worksheets/sheet1.xml")).at("A1"), QString("Estimate"));

    // File of the workbook
    const QString fileName = QDir(m_temporaryDirectory.path()).filePath("estimate.XLSX");
    QString errorMessage;
    QVERIFY(PDFEstimator::writeFile(fileName, estimate, QString(), &errorMessage));
    QFile file(fileName);
    QVERIFY(file.open(QFile::ReadOnly));
    QCOMPARE(readZipArchive(file.readAll()).size(), size_t(8));
}

void EstimateTest::exportedUnitPrices()
{
    // Prices with fractions of a cent and a tax with three decimals are written as they are
    PDFEstimateLibrary library = createLibrary();
    library.materialTaxPercent = 8.875;
    for (PDFCostItem& item : library.items)
    {
        if (item.name == "PVC conduit, 1 in")
        {
            item.unitCost = 0.1875;
        }
    }
    const PDFMarkupsSummaryItems takeoff{ createLength("Trench", 1000.0, "ft") };
    const PDFEstimate estimate = PDFEstimator::calculate(library, takeoff);
    QStringList rows;
    for (const QStringList& row : PDFEstimator::createTable(estimate))
    {
        rows << row.join('|');
    }
    const QString table = rows.join('\n');
    QVERIFY2(table.contains("|1000|ft|0.1875|187.50"), qPrintable(table));
    QVERIFY2(table.contains("8.875 %"), qPrintable(table));
    QCOMPARE(PDFEstimator::formatPercent(8.875), QString("8.875"));
    QCOMPARE(PDFEstimator::formatPercent(10.0), QString("10"));
    QCOMPARE(PDFEstimator::formatPercent(0.1 + 0.2), QString("0.3"));

    // Every formula of a line in the workbook gives the value of the estimate, when Excel computes it again
    PDFEstimateLibrary sellLibrary = createLibrary();
    sellLibrary.pricing = PDFEstimatePricing::Sell;
    sellLibrary.markupPercent = 20.0;
    sellLibrary.crews = { PDFLaborCrew{ "crew", "Crew", 50.0 } };
    sellLibrary.items[0].sellPrice = 1000.0;
    sellLibrary.items[0].laborHours = 2.0;
    for (const PDFEstimate& current : { estimate, PDFEstimator::calculate(sellLibrary, PDFMarkupsSummaryItems{ createCount("A1", 3), createLength("Trench", 333.0, "ft") }) })
    {
        const std::map<QString, QByteArray> files = readZipArchive(PDFEstimator::createXlsx(current, QString(), false));
        for (const auto& [name, data] : files)
        {
            if (!name.startsWith("xl/worksheets/"))
            {
                continue;
            }
            std::map<QString, QString> cachedValues;
            const std::map<QString, QString> cells = readSheet(data, &cachedValues);
            const QRegularExpression product("^=([A-Z]\\d+)\\*([A-Z]\\d+)$");
            for (const auto& [reference, text] : cells)
            {
                const QRegularExpressionMatch match = product.match(text);
                bool isLine = match.hasMatch();
                if (isLine)
                {
                    cells.at(match.captured(1)).toDouble(&isLine);      // the tax is computed from a formula
                }
                if (isLine)
                {
                    const PDFReal value = cells.at(match.captured(1)).toDouble() * cells.at(match.captured(2)).toDouble();
                    QVERIFY2(qAbs(value - cachedValues.at(reference).toDouble()) < 0.0051, qPrintable(name + " " + reference));
                }
            }
        }
    }
}

void EstimateTest::dialogEditsLibrary()
{
    PDFEstimateLibrary library = createLibrary();
    library.materialTaxPercent = 7.0;
    pdfviewer::PDFEstimateLibraryDialog dialog(library, nullptr);
    QCOMPARE(dialog.getLibrary(), library);
    QCOMPARE(dialog.getTaxSpinBox()->value(), 7.0);

    // Items are listed with their category and cost
    QTableWidget* items = dialog.getItemsTable();
    QCOMPARE(items->rowCount(), int(library.items.size()));
    QCOMPARE(items->item(2, 0)->text(), QString("Electrician"));
    QCOMPARE(qobject_cast<QComboBox*>(items->cellWidget(2, 1))->currentIndex(), int(PDFCostCategory::Labor));

    // Editing of the cells changes the library
    items->item(2, 0)->setText("Foreman");
    items->item(2, 2)->setText("h");
    qobject_cast<QDoubleSpinBox*>(items->cellWidget(2, 3))->setValue(120.0);
    qobject_cast<QComboBox*>(items->cellWidget(1, 1))->setCurrentIndex(int(PDFCostCategory::Subcontract));
    QCOMPARE(dialog.getLibrary().items[2].name, QString("Foreman"));
    QCOMPARE(dialog.getLibrary().items[2].unit, QString("h"));
    QCOMPARE(dialog.getLibrary().items[2].unitCost, 120.0);
    QCOMPARE(dialog.getLibrary().items[1].category, PDFCostCategory::Subcontract);

    // Empty name is not accepted
    items->item(2, 0)->setText(QString());
    QCOMPARE(dialog.getLibrary().items[2].name, QString("Foreman"));

    // The price of the selected assembly (A1) follows the costs
    QCOMPARE(dialog.getSelectedAssembly()->id, QString("a1"));
    QVERIFY(dialog.getUnitPriceLabel()->text().contains("$1,910.00"));
    QVERIFY(dialog.getAssembliesList()->item(0)->text().contains("$1,910.00"));

    // New item
    const QString newItemId = dialog.addItem("Photocell", PDFCostCategory::Material, "ea", 25.0);
    QCOMPARE(items->rowCount(), int(library.items.size()) + 1);
    QCOMPARE(dialog.getLibrary().findItem(newItemId)->unitCost, 25.0);
    const QString defaultItemId = dialog.addItem();
    QCOMPARE(dialog.getLibrary().findItem(defaultItemId)->name, QString("New Item"));
    QCOMPARE(dialog.getLibrary().findItem(defaultItemId)->unit, QString("ea"));

    // Removed item is removed from the assemblies
    dialog.removeItem(2);
    QVERIFY(!dialog.getLibrary().findItem("labor"));
    QCOMPARE(dialog.getLibrary().findAssembly("a1")->components.size(), size_t(2));
    QCOMPARE(dialog.getComponentsTable()->rowCount(), 2);
    dialog.removeItem(-1);
    dialog.removeItem(100);

    // Rates
    dialog.getMarkupSpinBox()->setValue(15.0);
    dialog.getTaxSpinBox()->setValue(6.25);
    QCOMPARE(dialog.getLibrary().markupPercent, 15.0);
    QCOMPARE(dialog.getLibrary().materialTaxPercent, 6.25);

    // Example is added to the library
    const size_t itemCount = dialog.getLibrary().items.size();
    dialog.addExample();
    QCOMPARE(dialog.getLibrary().items.size(), itemCount + PDFEstimateLibrary::createExample().items.size());
}

void EstimateTest::dialogAssemblies()
{
    pdfviewer::PDFEstimateLibraryDialog dialog(PDFEstimateLibrary(), nullptr);
    QVERIFY(!dialog.getSelectedAssembly());
    QVERIFY(dialog.getUnitPriceLabel()->text().isEmpty());

    const QString fixture = dialog.addItem("Fixture", PDFCostCategory::Material, "ea", 500.0);
    const QString labor = dialog.addItem("Electrician", PDFCostCategory::Labor, "hr", 90.0);
    const QString wire = dialog.addItem("Wire", PDFCostCategory::Material, "ft", 0.5);

    // New assembly is selected
    const QString a1 = dialog.addAssembly("A1");
    QCOMPARE(dialog.getSelectedAssembly()->id, a1);
    QCOMPARE(dialog.getAssemblyNameEdit()->text(), QString("A1"));
    QVERIFY(!dialog.getUnitComboBox()->isEnabled());
    QCOMPARE(dialog.getUnitComboBox()->currentText(), QString("ea"));

    dialog.addComponent(fixture);
    dialog.addComponent(labor, 2.5);
    dialog.addComponent("unknown");
    QCOMPARE(dialog.getComponentsTable()->rowCount(), 2);
    QCOMPARE(dialog.getLibrary().getUnitPrice(*dialog.getSelectedAssembly()), 725.0);
    QVERIFY(dialog.getUnitPriceLabel()->text().contains("Price per ea: $725.00"));

    // Quantity and item of a component are edited in the table
    qobject_cast<QDoubleSpinBox*>(dialog.getComponentsTable()->cellWidget(1, 1))->setValue(2.0);
    QCOMPARE(dialog.getSelectedAssembly()->components[1].quantity, 2.0);
    QCOMPARE(dialog.getComponentsTable()->item(1, 4)->text(), QString("$180.00"));
    QComboBox* itemComboBox = qobject_cast<QComboBox*>(dialog.getComponentsTable()->cellWidget(0, 0));
    itemComboBox->setCurrentIndex(itemComboBox->findData(wire));
    QCOMPARE(dialog.getSelectedAssembly()->components[0].itemId, wire);
    QCOMPARE(dialog.getComponentsTable()->item(0, 2)->text(), QString("ft"));
    QVERIFY(dialog.getUnitPriceLabel()->text().contains("$180.50"));
    dialog.removeComponent(0);
    dialog.removeComponent(5);
    QCOMPARE(dialog.getSelectedAssembly()->components.size(), size_t(1));

    // Name, basis and unit
    dialog.getAssemblyNameEdit()->setText("ignored");
    QTest::keyClicks(dialog.getAssemblyNameEdit(), "X");
    QCOMPARE(dialog.getSelectedAssembly()->name, QString("ignoredX"));

    // Other names of the takeoff priced by the assembly (separated by semicolons, the name itself dropped)
    QTest::keyClicks(dialog.getAliasesEdit(), "A; Length Measurement;;ignoredx; A ");
    QCOMPARE(dialog.getSelectedAssembly()->aliases, QStringList({ "A", "Length Measurement" }));
    dialog.getBasisComboBox()->setCurrentIndex(int(PDFAssemblyBasis::Length));
    QCOMPARE(dialog.getSelectedAssembly()->basis, PDFAssemblyBasis::Length);
    QCOMPARE(dialog.getSelectedAssembly()->unit, QString("ft"));
    QVERIFY(dialog.getUnitComboBox()->isEnabled());
    dialog.getUnitComboBox()->setCurrentText("m");
    QCOMPARE(dialog.getSelectedAssembly()->unit, QString("m"));
    QVERIFY(dialog.getAssembliesList()->item(0)->text().endsWith("/ m"));
    dialog.getBasisComboBox()->setCurrentIndex(int(PDFAssemblyBasis::Area));
    QCOMPARE(dialog.getSelectedAssembly()->unit, QString("sq ft"));
    dialog.getBasisComboBox()->setCurrentIndex(int(PDFAssemblyBasis::Count));
    QVERIFY(dialog.getSelectedAssembly()->unit.isEmpty());

    // Second assembly per length, then the selection goes back
    const QString trench = dialog.addAssembly("Trench", PDFAssemblyBasis::Length);
    QCOMPARE(dialog.getLibrary().findAssembly(trench)->unit, QString("ft"));
    QCOMPARE(dialog.getAssembliesList()->count(), 2);
    QCOMPARE(dialog.getComponentsTable()->rowCount(), 0);
    dialog.selectAssembly(a1);
    QCOMPARE(dialog.getSelectedAssembly()->id, a1);
    QCOMPARE(dialog.getComponentsTable()->rowCount(), 1);
    QCOMPARE(dialog.getAliasesEdit()->text(), QString("A; Length Measurement"));
    dialog.selectAssembly("unknown");
    QCOMPARE(dialog.getSelectedAssembly()->id, a1);

    dialog.removeAssembly(0);
    QCOMPARE(dialog.getAssembliesList()->count(), 1);
    QCOMPARE(dialog.getSelectedAssembly()->id, trench);
    dialog.removeAssembly(0);
    QVERIFY(!dialog.getSelectedAssembly());
    dialog.removeAssembly(0);
}

void EstimateTest::repeatedAssemblies()
{
    // The example added twice adds nothing the second time
    pdfviewer::PDFEstimateLibraryDialog dialog(PDFEstimateLibrary(), nullptr);
    dialog.addExample();
    const PDFEstimateLibrary example = dialog.getLibrary();
    QVERIFY(!example.assemblies.empty());
    dialog.addExample();
    QCOMPARE(dialog.getLibrary().assemblies.size(), example.assemblies.size());
    QCOMPARE(dialog.getLibrary().items.size(), example.items.size());

    // A library of another computer with an assembly of the same name and other ids
    PDFEstimateLibrary other;
    other.items.push_back(PDFCostItem{ "other-item", "Other part", PDFCostCategory::Material, "ea", 10.0 });
    PDFAssembly sameName = example.assemblies.front();
    sameName.id = "other-same";
    sameName.name = sameName.name.toUpper();
    PDFAssembly newAssembly = sameName;
    newAssembly.id = "other-new";
    newAssembly.name = "Bollard";
    newAssembly.aliases.clear();
    PDFAssembly updated = example.assemblies.back();
    updated.name += " B";
    other.assemblies = { sameName, newAssembly, updated };
    QCOMPARE(dialog.importLibrary(other), QStringList({ sameName.name }));
    QVERIFY(!dialog.getLibrary().findAssembly("other-same"));
    QVERIFY(dialog.getLibrary().findAssembly("other-new"));
    QCOMPARE(dialog.getLibrary().findAssembly(updated.id)->name, updated.name);
    QVERIFY(dialog.getLibrary().findItem("other-item"));

    // The settings of the file are used only when the user wants them
    other.pricing = PDFEstimatePricing::Sell;
    other.markupPercent = 18.0;
    other.smallJobRules.minimumCharge = 2500.0;
    other.quoteWording.terms = "Net 30.";
    QVERIFY(!pdfviewer::PDFEstimateLibraryDialog::hasSameSettings(other, dialog.getLibrary()));
    dialog.importLibrary(other);
    QCOMPARE(dialog.getLibrary().markupPercent, example.markupPercent);
    QVERIFY(dialog.getLibrary().quoteWording.isEmpty());
    dialog.importLibrary(other, true);
    QVERIFY(pdfviewer::PDFEstimateLibraryDialog::hasSameSettings(other, dialog.getLibrary()));
    QCOMPARE(dialog.getLibrary().pricing, PDFEstimatePricing::Sell);
    QCOMPARE(dialog.getLibrary().smallJobRules.minimumCharge, 2500.0);

    // Libraries with two assemblies of one name are reported
    PDFEstimateLibrary library = createLibrary();
    const PDFMarkupsSummaryItems takeoff{ createCount("A1", 2) };
    QVERIFY(PDFEstimator::calculate(library, takeoff).multiplePricedRows.isEmpty());
    PDFAssembly repeated = library.assemblies.front();
    repeated.id = "repeated";
    library.assemblies.push_back(repeated);
    const PDFEstimate estimate = PDFEstimator::calculate(library, takeoff);
    QCOMPARE(estimate.multiplePricedRows, QStringList({ "A1: A1 + A1" }));
    QVERIFY(PDFQuoteCheck::getText(PDFQuoteCheck::check(PDFEstimateWorksheet().calculate(estimate), PDFWorksheetJob(), PDFQuoteCheckInputs())).contains("probably twice: A1: A1 + A1"));
}

void EstimateTest::laborJson()
{
    PDFEstimateLibrary library = createLibrary();
    library.items[0].laborHours = 1.5;
    library.items[0].crewId = "crew-2";
    library.crews = { { "crew-1", "Electrician", 95.0 }, { "crew-2", "Lineman", 120.0 } };
    library.defaultCrewId = "crew-1";
    library.laborFactors = { { "f1", "Night Work", 25.0, true }, { "f2", "Hand Dig", 50.0, false } };
    library.assemblies[0].components[1].laborHours = 2.0;

    bool ok = false;
    const PDFEstimateLibrary readLibrary = PDFEstimateLibrary::fromJson(library.toJson(), &ok);
    QVERIFY(ok);
    QCOMPARE(readLibrary, library);
    QVERIFY(!readLibrary.assemblies[0].components[0].hasLaborHours());
    QCOMPARE(readLibrary.assemblies[0].components[1].laborHours, 2.0);

    // Crews of the items, factors
    QCOMPARE(library.getItemCrew(library.items[0])->name, QString("Lineman"));
    QCOMPARE(library.getItemCrew(library.items[1])->name, QString("Electrician"));
    library.defaultCrewId.clear();
    QCOMPARE(library.getItemCrew(library.items[1])->name, QString("Electrician"));
    QCOMPARE(library.findLaborFactorByName(" hand  dig ")->percent, 50.0);
    QVERIFY(!library.findLaborFactorByName("Rain"));
    QCOMPARE(library.getWholeJobLaborMultiplier(), 1.25);

    // Removed crew: its items get the default crew
    library.defaultCrewId = "crew-2";
    library.removeCrew("crew-2");
    QVERIFY(library.items[0].crewId.isEmpty());
    QVERIFY(library.defaultCrewId.isEmpty());
    library.removeCrew("crew-1");
    QVERIFY(!library.getItemCrew(library.items[0]));

    // Invalid values are not read
    const QByteArray invalid = R"({ "items": [ { "id": "x", "name": "X", "laborHours": -3 } ], "crews": [ { "id": "c", "name": "C", "rate": -5 }, { "id": "", "name": "No id" } ],
                                  "laborFactors": [ { "id": "f", "name": "F", "percent": 1e9 } ] })";
    const PDFEstimateLibrary invalidLibrary = PDFEstimateLibrary::fromJson(invalid, &ok);
    QVERIFY(ok);
    QCOMPARE(invalidLibrary.items.front().laborHours, 0.0);
    QCOMPARE(invalidLibrary.crews.size(), size_t(1));
    QCOMPARE(invalidLibrary.crews.front().rate, 0.0);
    QCOMPARE(invalidLibrary.laborFactors.front().percent, 0.0);
}

void EstimateTest::placeholderCrews()
{
    // The rate of the crew is a price as any other
    PDFEstimateLibrary library = createLibrary();
    library.items[0].laborHours = 1.5;
    library.crews = { { "crew-1", "Electrician", 95.0, true } };
    library.defaultCrewId = "crew-1";
    bool ok = false;
    QCOMPARE(PDFEstimateLibrary::fromJson(library.toJson(), &ok), library);
    QVERIFY(ok);

    const PDFMarkupsSummaryItems takeoff{ createCount("A1", 2) };
    PDFEstimate estimate = PDFEstimator::calculate(library, takeoff);
    auto isPlaceholderLabor = [](const PDFEstimateLine& line) { return line.placeholder && line.itemId.startsWith(PDFEstimator::LABOR_LINE_PREFIX); };
    QCOMPARE(std::count_if(estimate.lines.cbegin(), estimate.lines.cend(), isPlaceholderLabor), std::ptrdiff_t(1));
    QCOMPARE(estimate.placeholderCount, 1);
    QVERIFY(!PDFEstimateWorksheet().calculate(estimate).isFinalQuoteAllowed());

    library.crews.front().placeholder = false;
    estimate = PDFEstimator::calculate(library, takeoff);
    QCOMPARE(estimate.placeholderCount, 0);
    QVERIFY(PDFEstimateWorksheet().calculate(estimate).isFinalQuoteAllowed());

    // Libraries written before the mark: the starter rates are placeholders, changed rates are not
    const QByteArray older = R"({ "items": [ ], "crews": [ { "id": "starter-crew-electrician", "name": "Electrician", "rate": 95 }, { "id": "starter-crew-laborer", "name": "Laborer", "rate": 61 },
                                             { "id": "mine", "name": "My crew", "rate": 95 } ] })";
    const PDFEstimateLibrary olderLibrary = PDFEstimateLibrary::fromJson(older, &ok);
    QVERIFY(ok);
    QVERIFY(olderLibrary.crews[0].placeholder);
    QVERIFY(!olderLibrary.crews[1].placeholder);
    QVERIFY(!olderLibrary.crews[2].placeholder);
}

void EstimateTest::laborUnits()
{
    PDFEstimateLibrary library = createLibrary();
    library.crews = { { "crew-1", "Electrician", 100.0 }, { "crew-2", "Laborer", 50.0 } };
    library.items[0].laborHours = 1.5;               // fixture
    library.items[1].laborHours = 2.0;               // pole
    library.items[1].crewId = "crew-2";
    library.items[3].laborHours = 0.05;              // conduit per ft
    library.assemblies[1].components[0].wastePercent = 10.0;

    // Unit price and hours: A1 = 650 + 900 + 3 x 100 + 1.5 x 100 + 2 x 50
    const PDFAssembly& a1 = *library.findAssembly("a1");
    QCOMPARE(library.getUnitPrice(a1), 650.0 + 900.0 + 300.0 + 150.0 + 100.0);
    QCOMPARE(library.getLaborHours(a1), 3.0 + 1.5 + 2.0);
    QVERIFY(qAbs(library.getLaborHours(*library.findAssembly("trench")) - 0.05) < 1e-12);

    PDFEstimate estimate = PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ createCount("A1", 2), createLength("Trench", 100.0, "ft") });
    auto findLine = [&estimate](const QString& itemId)
    {
        auto it = std::find_if(estimate.lines.cbegin(), estimate.lines.cend(), [&itemId](const PDFEstimateLine& line) { return line.itemId == itemId; });
        return it != estimate.lines.cend() ? &*it : nullptr;
    };

    // Labor lines follow their items, one per item
    const PDFEstimateLine* fixtureLabor = nullptr;
    for (size_t i = 0; i + 1 < estimate.lines.size(); ++i)
    {
        if (estimate.lines[i].itemId == "fixture")
        {
            fixtureLabor = &estimate.lines[i + 1];
        }
    }
    QVERIFY(fixtureLabor);
    QCOMPARE(fixtureLabor->itemId, QString("crew:crew-1"));
    QCOMPARE(fixtureLabor->itemName, QString("Electrician"));
    QCOMPARE(fixtureLabor->category, PDFCostCategory::Labor);
    QCOMPARE(fixtureLabor->quantity, 3.0);
    QCOMPARE(fixtureLabor->laborHours, 3.0);
    QCOMPARE(fixtureLabor->unit, QString("hr"));
    QCOMPARE(fixtureLabor->total, 300.0);
    QCOMPARE(fixtureLabor->crewId, QString("crew-1"));
    QVERIFY(fixtureLabor->note.contains("1.5 hr"));
    QCOMPARE(PDFEstimator::formatLaborUnit(0.035), QString("0.035"));   // Hours per foot, not 0.04
    QCOMPARE(PDFEstimator::formatLaborUnit(1.0 / 3.0), QString("0.3333"));
    QCOMPARE(findLine("crew:crew-2")->quantity, 4.0);
    QCOMPARE(findLine("crew:crew-2")->total, 200.0);

    // Labor items in hours count as labor; the conduit labor is the installed length without the waste
    QCOMPARE(findLine("labor")->laborHours, 6.0);
    QVERIFY(qAbs(estimate.laborHours - (6.0 + 3.0 + 4.0 + 100.0 * 0.05)) < 1e-9);

    // Crew totals: labor item, electrician (fixtures + conduit), laborer
    const std::vector<PDFEstimate::CrewTotal> crewTotals = estimate.getCrewTotals();
    QCOMPARE(crewTotals.size(), size_t(3));
    auto electrician = std::find_if(crewTotals.cbegin(), crewTotals.cend(), [](const auto& total) { return total.crewId == "crew-1"; });
    QVERIFY(qAbs(electrician->hours - 8.0) < 1e-9);
    QVERIFY(qAbs(electrician->total - 800.0) < 1e-9);
    auto laborItem = std::find_if(crewTotals.cbegin(), crewTotals.cend(), [](const auto& total) { return total.name == "Electrician" && total.crewId.isEmpty(); });
    QVERIFY(laborItem != crewTotals.cend());
    QCOMPARE(laborItem->hours, 6.0);

    const std::vector<QStringList> laborTable = PDFEstimator::createLaborTable(estimate);
    QCOMPARE(laborTable.front().front(), QString("Crew / Labor Item"));
    QCOMPARE(laborTable[4], QStringList({ "Total", "18", "", "1600.00" }));
    QVERIFY(std::any_of(laborTable.cbegin(), laborTable.cend(), [](const QStringList& row) { return row.value(0) == "A1" && row.value(1) == "13"; }));
    QVERIFY(std::any_of(laborTable.cbegin(), laborTable.cend(), [](const QStringList& row) { return row.value(0) == "Trench" && row.value(1) == "5"; }));

    // Labor category total: labor items and crews
    QVERIFY(qAbs(estimate.categoryTotals[size_t(PDFCostCategory::Labor)] - 1600.0) < 1e-9);
    const std::vector<QStringList> table = PDFEstimator::createTable(estimate);
    QVERIFY(std::any_of(table.cbegin(), table.cend(), [](const QStringList& row) { return row.value(7) == "Labor Hours" && row.value(8) == "18"; }));

    // Override of the labor unit in the assembly
    library.assemblies[0].components[0].laborHours = 0.5;
    estimate = PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ createCount("A1", 2) });
    QCOMPARE(findLine("crew:crew-1")->quantity, 1.0);

    // Factor of the whole job multiplies all labor, also the labor items in hours
    library.laborFactors = { { "night", "Night Work", 25.0, true }, { "dig", "Hand Dig", 100.0, false } };
    estimate = PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ createCount("A1", 2) });
    QCOMPARE(estimate.laborMultiplier, 1.25);
    QCOMPARE(findLine("crew:crew-1")->quantity, 1.25);
    QCOMPARE(findLine("labor")->quantity, 7.5);
    QCOMPARE(findLine("labor")->total, 750.0);
    QCOMPARE(findLine("fixture")->quantity, 2.0);
    const std::vector<QStringList> factorTable = PDFEstimator::createLaborTable(estimate);
    QVERIFY(std::any_of(factorTable.cbegin(), factorTable.cend(), [](const QStringList& row) { return row.join(QString()).contains("x 1.25"); }));

    // Labor Factor property of the row: names of the factors or a number
    PDFMarkupsSummaryItem row = createCount("A1", 2);
    row.takeoffProperties = { { "Labor Factor", "Hand Dig, unknown", QString() } };
    estimate = PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ row });
    QCOMPARE(findLine("crew:crew-1")->quantity, 2.5);
    row.takeoffProperties = { { "Labor Factor", "= 1 + 0.2", QString() } };
    estimate = PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ row });
    QCOMPARE(findLine("crew:crew-1")->quantity, 1.5);

    // Without a crew the labor line has no price and says so
    library.crews.clear();
    estimate = PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ createCount("A1", 1) });
    QCOMPARE(findLine("crew:")->itemName, QString("Labor (no crew)"));
    QCOMPARE(findLine("crew:")->total, 0.0);
    QCOMPARE(findLine("crew:")->note, QString("No crew in the price library"));

    // Workbook has the labor sheet
    library = createLibrary();
    library.crews = { { "crew-1", "Electrician", 100.0 } };
    library.items[0].laborHours = 1.5;
    estimate = PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ createCount("A1", 2) });
    const std::map<QString, QByteArray> files = readZipArchive(PDFEstimator::createXlsx(estimate, "Labor", false));
    QVERIFY(files.at("xl/workbook.xml").contains("name=\"Labor\""));
    std::map<QString, QString> cachedValues;
    const std::map<QString, QString> laborCells = readSheet(files.at("xl/worksheets/sheet3.xml"), &cachedValues);
    QCOMPARE(laborCells.at("A1"), QString("Crew / Labor Item"));
    QCOMPARE(laborCells.at("D2"), QString("=B2*C2"));
    QCOMPARE(laborCells.at("A4"), QString("Total"));
    QCOMPARE(laborCells.at("B4"), QString("=SUM(B2:B3)"));
    QCOMPARE(cachedValues.at("B4").toDouble(), 9.0);

    // No labor - no sheet of the labor
    PDFEstimateLibrary noLabor = createLibrary();
    noLabor.assemblies[0].components.pop_back();
    QCOMPARE(readZipArchive(PDFEstimator::createXlsx(PDFEstimator::calculate(noLabor, PDFMarkupsSummaryItems{ createCount("A1", 1) }), QString(), false)).size(), size_t(7));

    // Example library: labor units and crews instead of the labor items, the same prices
    const PDFEstimateLibrary example = PDFEstimateLibrary::createExample();
    QCOMPARE(example.crews.size(), size_t(2));
    QVERIFY(example.findCrew(example.defaultCrewId));
    QCOMPARE(example.laborFactors.size(), size_t(3));
    QCOMPARE(example.getLaborHours(*example.findAssembliesByName("SL1").front()), 5.0);
}

void EstimateTest::laborImport()
{
    PDFEstimateLibrary library = createLibrary();
    library.crews = { { "crew-1", "Electrician", 100.0 }, { "crew-2", "Laborer", 50.0 } };

    // Header in another order, per 100 ft, crews, quoted names, semicolons
    const QByteArray csv = "\xEF\xBB\xBF" "Crew;Unit;Item;Hours;Per\r\n"
                           "Laborer;ea;\"LED area light\";1.25;\r\n"
                           "Electrician;ft;\"PVC conduit, 1 in\";4;100\r\n"
                           ";ea;Photocell;0,5;\r\n"
                           ";ea;;3;\r\n"
                           ";ea;Broken;abc;\r\n";
    int updated = 0;
    int added = 0;
    QString error;
    QVERIFY(library.importLaborUnits(csv, updated, added, &error));
    QCOMPARE(updated, 2);
    QCOMPARE(added, 1);
    QCOMPARE(library.items[0].laborHours, 1.25);
    QCOMPARE(library.items[0].crewId, QString("crew-2"));
    QCOMPARE(library.items[3].laborHours, 0.04);
    QCOMPARE(library.items[3].crewId, QString("crew-1"));
    QCOMPARE(library.items.back().name, QString("Photocell"));
    QCOMPARE(library.items.back().laborHours, 0.5);
    QCOMPARE(library.items.back().unit, QString("ea"));
    QCOMPARE(library.items.back().unitCost, 0.0);

    // Without a header: Item, Unit, Hours, Per
    QVERIFY(library.importLaborUnits("pole, 20 ft,ea,3\n\"Pole, 20 ft\",ea,2.5,\n", updated, added, &error));
    QCOMPARE(library.items[1].laborHours, 2.5);
    QCOMPARE(updated, 1); // the unquoted name is split by its comma, so its hours are not a number
    QCOMPARE(added, 0);

    // Hours per C, a title above the header, inch marks, a unit of the item in another form
    PDFEstimateLibrary units = createLibrary();
    units.items.push_back(PDFCostItem{ "emt", "3/4\" EMT", PDFCostCategory::Material, "ft", 1.0 });
    QStringList skippedItems;
    QVERIFY(units.importLaborUnits("Labor units 2026\n"
                                   "Item,Unit,Hours,Per\n"
                                   "3/4\" EMT,CLF,4,\n"
                                   "THHN #10,LF,7,M\n"
                                   "LED area light,each,1.5,\n"
                                   "\"Pole, 20 ft\",ft,0.2,\n", updated, added, &error, &skippedItems));
    QCOMPARE(updated, 3);
    QCOMPARE(added, 0);
    QCOMPARE(units.findItem("emt")->laborHours, 0.04);
    QCOMPARE(units.findItem("wire")->laborHours, 0.007);
    QCOMPARE(units.findItem("fixture")->laborHours, 1.5);
    QCOMPARE(units.findItem("pole")->laborHours, 0.0);     // hours per foot are not hours per pole
    QCOMPARE(skippedItems.size(), 1);
    QVERIFY(skippedItems.front().contains("Pole, 20 ft"));

    // Nothing to import
    QVERIFY(!library.importLaborUnits("Item,Unit,Hours\n", updated, added, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!library.importLaborUnits(QByteArray(), updated, added, &error));
}

void EstimateTest::laborDialog()
{
    PDFEstimateLibrary library = createLibrary();
    pdfviewer::PDFEstimateLibraryDialog dialog(library, nullptr);
    QCOMPARE(dialog.getTabWidget()->count(), 4);   // Assemblies, Cost Items, Labor, Quote && Small Jobs
    QCOMPARE(dialog.getCrewsTable()->rowCount(), 0);
    QVERIFY(!dialog.getDefaultCrewComboBox()->isEnabled());

    // Crews: the first is the default
    const QString electrician = dialog.addCrew("Electrician", 90.0);
    const QString laborer = dialog.addCrew("Laborer", 50.0);
    QCOMPARE(dialog.getLibrary().defaultCrewId, electrician);
    QCOMPARE(dialog.getCrewsTable()->rowCount(), 2);
    dialog.getCrewsTable()->item(0, 0)->setText("Journeyman");
    QCOMPARE(dialog.getLibrary().crews[0].name, QString("Journeyman"));
    qobject_cast<QDoubleSpinBox*>(dialog.getCrewsTable()->cellWidget(1, 1))->setValue(55.0);
    QCOMPARE(dialog.getLibrary().crews[1].rate, 55.0);
    dialog.getDefaultCrewComboBox()->setCurrentIndex(dialog.getDefaultCrewComboBox()->findData(laborer));
    QCOMPARE(dialog.getLibrary().defaultCrewId, laborer);

    // Labor units and crews of the cost items
    QTableWidget* items = dialog.getItemsTable();
    QCOMPARE(items->columnCount(), 11);
    qobject_cast<QDoubleSpinBox*>(items->cellWidget(0, 4))->setValue(1.5);
    QComboBox* crewComboBox = qobject_cast<QComboBox*>(items->cellWidget(0, 5));
    QCOMPARE(crewComboBox->count(), 3);
    crewComboBox->setCurrentIndex(crewComboBox->findData(electrician));
    QCOMPARE(dialog.getLibrary().items[0].laborHours, 1.5);
    QCOMPARE(dialog.getLibrary().items[0].crewId, electrician);

    // Assembly: labor in the price and the labor hours, own labor unit of the component
    dialog.selectAssembly("a1");
    QVERIFY(dialog.getUnitPriceLabel()->text().contains("Labor: 4.5 hr per ea"));
    QCOMPARE(dialog.getComponentsTable()->item(0, 4)->text(), pdf::PDFEstimator::formatCurrency(650.0 + 1.5 * 90.0));
    QLineEdit* laborEdit = qobject_cast<QLineEdit*>(dialog.getComponentsTable()->cellWidget(0, 7));
    QCOMPARE(laborEdit->placeholderText(), QString("1.5"));
    laborEdit->setText("2");
    Q_EMIT laborEdit->textEdited(laborEdit->text());
    QCOMPARE(dialog.getLibrary().findAssembly("a1")->components[0].laborHours, 2.0);
    laborEdit->setText(QString());
    Q_EMIT laborEdit->textEdited(laborEdit->text());
    QVERIFY(!dialog.getLibrary().findAssembly("a1")->components[0].hasLaborHours());

    // Factors
    dialog.addLaborFactor("Night Work", 25.0);
    QTableWidget* factors = dialog.getLaborFactorsTable();
    QCOMPARE(factors->rowCount(), 1);
    factors->item(0, 2)->setCheckState(Qt::Checked);
    QVERIFY(dialog.getLibrary().laborFactors[0].wholeJob);
    qobject_cast<QDoubleSpinBox*>(factors->cellWidget(0, 1))->setValue(30.0);
    QCOMPARE(dialog.getLibrary().laborFactors[0].percent, 30.0);
    factors->item(0, 0)->setText("Night");
    QCOMPARE(dialog.getLibrary().laborFactors[0].name, QString("Night"));
    dialog.removeLaborFactor(0);
    QVERIFY(dialog.getLibrary().laborFactors.empty());

    // Import of the labor units
    const QString fileName = QDir(m_temporaryDirectory.path()).filePath("labor-units.csv");
    QFile file(fileName);
    QVERIFY(file.open(QFile::WriteOnly));
    file.write("Item,Unit,Hours,Per\nTHHN #10,ft,1,100\n");
    file.close();
    QString message;
    QVERIFY(dialog.importLaborUnits(fileName, &message));
    QVERIFY(message.contains("1 cost items updated"));
    QCOMPARE(dialog.getLibrary().items[4].laborHours, 0.01);
    QCOMPARE(qobject_cast<QDoubleSpinBox*>(items->cellWidget(4, 4))->value(), 0.01);
    QVERIFY(!dialog.importLaborUnits(QDir(m_temporaryDirectory.path()).filePath("missing.csv"), &message));

    // Placeholder rate of a crew: checked by the user, removed by a typed rate
    dialog.getCrewsTable()->item(1, 2)->setCheckState(Qt::Checked);
    QVERIFY(dialog.getLibrary().crews[1].placeholder);
    qobject_cast<QDoubleSpinBox*>(dialog.getCrewsTable()->cellWidget(1, 1))->setValue(58.0);
    QVERIFY(!dialog.getLibrary().crews[1].placeholder);
    QCOMPARE(dialog.getCrewsTable()->item(1, 2)->checkState(), Qt::Unchecked);

    // Removed crew
    dialog.removeCrew(0);
    QCOMPARE(dialog.getLibrary().crews.size(), size_t(1));
    QVERIFY(dialog.getLibrary().items[0].crewId.isEmpty());

    // The example adds its crews (Laborer is already there) and factors
    dialog.addExample();
    QCOMPARE(dialog.getLibrary().crews.size(), size_t(2));
    QCOMPARE(dialog.getLibrary().laborFactors.size(), size_t(3));
    for (const pdf::PDFCostItem& item : dialog.getLibrary().items)
    {
        QVERIFY(item.crewId.isEmpty() || dialog.getLibrary().findCrew(item.crewId));
    }
}

void EstimateTest::sellPricesAndPlaceholders()
{
    // Made-up prices of the test, never real rates
    PDFEstimateLibrary library = createLibrary();
    library.materialTaxPercent = 10.0;
    library.markupPercent = 20.0;
    library.crews = { PDFLaborCrew{ "crew", "Crew", 50.0 } };
    library.items[0].sellPrice = 1000.0;          // fixture: all-in sell price
    library.items[1].laborHours = 2.0;            // pole: 2 hours of the crew
    library.items[1].placeholder = true;          // pole: made-up price

    // JSON keeps the sell prices, the placeholders and the pricing
    library.pricing = PDFEstimatePricing::Sell;
    bool ok = false;
    const PDFEstimateLibrary readLibrary = PDFEstimateLibrary::fromJson(library.toJson(), &ok);
    QVERIFY(ok);
    QCOMPARE(readLibrary, library);
    QCOMPARE(readLibrary.items[0].sellPrice, 1000.0);
    QVERIFY(!readLibrary.items[1].hasSellPrice());
    QVERIFY(readLibrary.items[1].placeholder);
    QCOMPARE(readLibrary.pricing, PDFEstimatePricing::Sell);
    QCOMPARE(readLibrary.getPlaceholderItems().size(), size_t(1));

    // Cost pricing: costs with the tax and the markup
    library.pricing = PDFEstimatePricing::Cost;
    const PDFMarkupsSummaryItems takeoff{ createCount("A1", 2) };
    const PDFEstimate costEstimate = PDFEstimator::calculate(library, takeoff);
    const PDFReal costSubtotal = 2 * (650.0 + 900.0 + 3 * 100.0 + 2 * 50.0);
    QCOMPARE(costEstimate.subtotal, costSubtotal);
    QCOMPARE(costEstimate.cost, costSubtotal);
    QCOMPARE(costEstimate.tax, 2 * (650.0 + 900.0) * 0.1);
    QCOMPARE(costEstimate.total, (costSubtotal + costEstimate.tax) * 1.2);
    QCOMPARE(costEstimate.placeholderCount, 1);
    QCOMPARE(library.getUnitPrice(library.assemblies[0]), 650.0 + 900.0 + 300.0 + 100.0);

    // Sell pricing: the sell price of the fixture, the cost plus the markup of the rest, no tax
    // and no markup on the top of the total; the cost of the lines stays
    library.pricing = PDFEstimatePricing::Sell;
    const PDFEstimate sellEstimate = PDFEstimator::calculate(library, takeoff);
    const PDFReal sellTotal = 2 * (1000.0 + 900.0 * 1.2 + 3 * 100.0 * 1.2 + 2 * 50.0 * 1.2);
    QCOMPARE(sellEstimate.pricing, PDFEstimatePricing::Sell);
    QCOMPARE(sellEstimate.tax, 0.0);
    QCOMPARE(sellEstimate.markup, 0.0);
    QVERIFY(qFuzzyCompare(sellEstimate.total, sellTotal));
    QVERIFY(qFuzzyCompare(sellEstimate.cost, costSubtotal));
    QVERIFY(qFuzzyCompare(library.getUnitPrice(library.assemblies[0]), 1000.0 + 1.2 * (900.0 + 300.0 + 100.0)));
    const auto fixtureLine = std::find_if(sellEstimate.lines.cbegin(), sellEstimate.lines.cend(), [](const PDFEstimateLine& line) { return line.itemId == "fixture"; });
    QVERIFY(fixtureLine != sellEstimate.lines.cend());
    QCOMPARE(fixtureLine->unitCost, 1000.0);
    QCOMPARE(fixtureLine->cost, 2 * 650.0);
    QVERIFY(!fixtureLine->placeholder);
    const auto poleLine = std::find_if(sellEstimate.lines.cbegin(), sellEstimate.lines.cend(), [](const PDFEstimateLine& line) { return line.itemId == "pole"; });
    QVERIFY(poleLine != sellEstimate.lines.cend());
    QVERIFY(poleLine->placeholder);

    // A final quote is refused with a placeholder price, a draft is written
    PDFEstimateWorksheet worksheet;
    worksheet.job.projectName = "Example Lot";
    PDFWorksheetResult result = worksheet.calculate(sellEstimate);
    QVERIFY(result.hasPlaceholders());
    QCOMPARE(result.placeholderItems, QStringList({ "Pole, 20 ft" }));
    QVERIFY(result.getPlaceholderError().contains("Pole, 20 ft"));
    QVERIFY(qFuzzyCompare(result.total, sellTotal));

    QString errorMessage;
    const QString proposal = m_temporaryDirectory.filePath("placeholder-proposal.pdf");
    QVERIFY(!PDFEstimateWorksheet::writeProposal(proposal, result, worksheet.job, QDate(2026, 1, 5), &errorMessage));
    QVERIFY(errorMessage.contains("placeholder"));
    QVERIFY(!QFile::exists(proposal));
    QVERIFY(PDFEstimateWorksheet::createProposalHtml(result, worksheet.job, QDate(2026, 1, 5), true).contains("DRAFT"));
    QVERIFY(!PDFEstimateWorksheet::createProposalHtml(result, worksheet.job, QDate(2026, 1, 5), false).contains("DRAFT"));
    QVERIFY2(PDFEstimateWorksheet::writeProposal(proposal, result, worksheet.job, QDate(2026, 1, 5), &errorMessage, true), qPrintable(errorMessage));
    QVERIFY(QFileInfo(proposal).size() > 0);

    // The estimate isn't exported to an accounting program, the items are
    PDFAccountingExportSettings accountingSettings;
    accountingSettings.format = PDFAccountingFormat::QuickBooksDesktop;
    QVERIFY(!PDFAccountingExport::writeFile(m_temporaryDirectory.filePath("estimate.iif"), result, worksheet.job, accountingSettings, &errorMessage));
    QVERIFY(errorMessage.contains("placeholder"));
    accountingSettings.format = PDFAccountingFormat::QuickBooksOnlineItems;
    QVERIFY2(PDFAccountingExport::writeFile(m_temporaryDirectory.filePath("items.csv"), result, worksheet.job, accountingSettings, &errorMessage), qPrintable(errorMessage));

    // A price of the job replaces the placeholder
    const auto poleRow = std::find_if(result.rows.cbegin(), result.rows.cend(), [](const PDFWorksheetRow& row) { return row.description == "Pole, 20 ft"; });
    QVERIFY(poleRow != result.rows.cend());
    QVERIFY(poleRow->placeholder);
    const QString poleKey = poleRow->key;
    worksheet.getOverride(poleKey).unitCost = 950.0;
    result = worksheet.calculate(sellEstimate);
    QVERIFY(!result.hasPlaceholders());
    QVERIFY2(PDFEstimateWorksheet::writeProposal(proposal, result, worksheet.job, QDate(2026, 1, 5), &errorMessage), qPrintable(errorMessage));

    // A line added from a placeholder item is a placeholder too (JSON round trip)
    PDFWorksheetExtraLine extraLine;
    extraLine.id = "travel";
    extraLine.description = "Travel";
    extraLine.unitCost = 100.0;
    extraLine.placeholder = true;
    QCOMPARE(PDFWorksheetExtraLine::fromJson(extraLine.toJson()), extraLine);
    worksheet.extraLines.push_back(extraLine);
    QCOMPARE(worksheet.calculate(sellEstimate).placeholderItems, QStringList({ "Travel" }));

    // An excluded line doesn't block the quote
    worksheet.extraLines.clear();
    PDFWorksheetOverride& poleOverride = worksheet.getOverride(poleKey);
    poleOverride.unitCost = qQNaN();
    QVERIFY(worksheet.calculate(sellEstimate).hasPlaceholders());
    poleOverride.excluded = true;
    QVERIFY(!worksheet.calculate(sellEstimate).hasPlaceholders());

    // The prices of the example library are placeholders
    for (const PDFCostItem& item : PDFEstimateLibrary::createExample().items)
    {
        QVERIFY(item.placeholder);
    }

    // A rate sheet of sell prices: the sell price is imported, the cost stays, the placeholder is cleared
    library.items[1].catalogNumber = "POLE-20";
    PDFPriceListSheet sheet;
    sheet.rows = { { "Catalog", "Description", "Unit", "Price" }, { "POLE-20", "Pole", "ea", "1500.00" } };
    PDFPriceListImportSettings importSettings = PDFPriceListImport::detectSettings(sheet);
    importSettings.sellPrices = true;
    importSettings.supplier = "Rate sheet 2026";
    const PDFPriceListImportResult importResult = PDFPriceListImport::createChanges(library, sheet, importSettings);
    QCOMPARE(importResult.getCount(PDFPriceListChange::Status::Updated), 1);
    QCOMPARE(PDFPriceListImport::apply(library, importResult, importSettings), 1);
    QCOMPARE(library.items[1].sellPrice, 1500.0);
    QCOMPARE(library.items[1].unitCost, 900.0);
    QCOMPARE(library.items[1].supplier, QString("Rate sheet 2026"));
    QVERIFY(!library.items[1].placeholder);
}

void EstimateTest::rateFileLocation()
{
    QStandardPaths::setTestModeEnabled(true);
    QDir(pdf::PDFSysUtils::getSharedApplicationDataDirectory()).removeRecursively();
    QVERIFY(PDFEstimateLibrary::setLibraryFile(QString()));
    QVERIFY(PDFEstimateLibrary::getChosenLibraryFile().isEmpty());
    QCOMPARE(PDFEstimateLibrary::getDefaultFileName(), PDFEstimateLibrary::getBuiltInFileName());

    // The environment variable chooses a file, the file chosen by the user wins
    const QString environmentFile = m_temporaryDirectory.filePath("environment/rates.json");
    qputenv("PDF4QT_PRICE_LIBRARY", environmentFile.toUtf8());
    QCOMPARE(PDFEstimateLibrary::getDefaultFileName(), environmentFile);

    const QString privateFile = QDir::cleanPath(m_temporaryDirectory.filePath("shared folder/private-rates.json"));
    QVERIFY(PDFEstimateLibrary::setLibraryFile(privateFile));
    QCOMPARE(PDFEstimateLibrary::getChosenLibraryFile(), privateFile);
    QCOMPARE(PDFEstimateLibrary::getDefaultFileName(), privateFile);

    // Load and save without a file name use the chosen file
    const PDFEstimateLibrary library = createLibrary();
    QVERIFY(PDFEstimateLibrary::save(library));
    QVERIFY(QFile::exists(privateFile));
    QVERIFY(!QFile::exists(PDFEstimateLibrary::getBuiltInFileName()));
    QCOMPARE(PDFEstimateLibrary::load(), library);

    qunsetenv("PDF4QT_PRICE_LIBRARY");
    QVERIFY(PDFEstimateLibrary::setLibraryFile(QString()));
    QCOMPARE(PDFEstimateLibrary::getDefaultFileName(), PDFEstimateLibrary::getBuiltInFileName());
    QVERIFY(PDFEstimateLibrary::load().isEmpty());
    QStandardPaths::setTestModeEnabled(false);
}

void EstimateTest::dialogSellPricesAndPlaceholders()
{
    QStandardPaths::setTestModeEnabled(true);
    QDir(pdf::PDFSysUtils::getSharedApplicationDataDirectory()).removeRecursively();

    PDFEstimateLibrary library = createLibrary();
    library.items[1].placeholder = true;
    pdfviewer::PDFEstimateLibraryDialog dialog(library, nullptr);
    QTableWidget* items = dialog.getItemsTable();
    QCOMPARE(items->columnCount(), 11);
    QCOMPARE(items->horizontalHeaderItem(7)->text(), QString("Source"));
    QCOMPARE(items->item(1, 10)->checkState(), Qt::Checked);
    QCOMPARE(items->item(0, 10)->checkState(), Qt::Unchecked);

    // A sell price is typed, the placeholder is cleared by it
    items->item(1, 9)->setText("1,250.50");
    QCOMPARE(dialog.getLibrary().items[1].sellPrice, 1250.5);
    QVERIFY(!dialog.getLibrary().items[1].placeholder);
    QCOMPARE(items->item(1, 10)->checkState(), Qt::Unchecked);
    items->item(1, 9)->setText(QString());
    QVERIFY(!dialog.getLibrary().items[1].hasSellPrice());

    // The mark is set by the check box and cleared by a new cost
    items->item(0, 10)->setCheckState(Qt::Checked);
    QVERIFY(dialog.getLibrary().items[0].placeholder);
    qobject_cast<QDoubleSpinBox*>(items->cellWidget(0, 3))->setValue(700.0);
    QVERIFY(!dialog.getLibrary().items[0].placeholder);
    QCOMPARE(items->item(0, 10)->checkState(), Qt::Unchecked);

    // Pricing by the sell prices: the tax is in them
    QComboBox* pricing = dialog.findChild<QComboBox*>("pricingComboBox");
    QVERIFY(pricing);
    pricing->setCurrentIndex(pricing->findData(int(PDFEstimatePricing::Sell)));
    QCOMPARE(dialog.getLibrary().pricing, PDFEstimatePricing::Sell);
    QVERIFY(!dialog.findChild<QDoubleSpinBox*>("materialTaxSpinBox")->isEnabled());

    // Another library file: a new file gets the library of the dialog, the choice is stored by OK
    const QString privateFile = QDir::cleanPath(m_temporaryDirectory.filePath("dialog rates/rates.json"));
    dialog.setLibraryFile(privateFile);
    QCOMPARE(dialog.getLibraryFile(), privateFile);
    QVERIFY(dialog.findChild<QLabel*>("libraryFileLabel")->text().contains("rates.json"));
    QVERIFY(PDFEstimateLibrary::getChosenLibraryFile().isEmpty());
    dialog.accept();
    QCOMPARE(PDFEstimateLibrary::getChosenLibraryFile(), privateFile);

    // An existing file replaces the library of the dialog
    PDFEstimateLibrary other = createLibrary();
    other.items.resize(1);
    other.items[0].name = "Other fixture";
    const QString otherFile = m_temporaryDirectory.filePath("dialog rates/other.json");
    QVERIFY(PDFEstimateLibrary::save(other, otherFile));
    pdfviewer::PDFEstimateLibraryDialog secondDialog(library, nullptr);
    secondDialog.setLibraryFile(otherFile);
    QCOMPARE(secondDialog.getLibrary().items.size(), size_t(1));
    QCOMPARE(secondDialog.getItemsTable()->item(0, 0)->text(), QString("Other fixture"));
    secondDialog.setLibraryFile(QString());
    secondDialog.accept();
    QVERIFY(PDFEstimateLibrary::getChosenLibraryFile().isEmpty());
    QStandardPaths::setTestModeEnabled(false);
}

void EstimateTest::dialogKeepsTypedPrices()
{
    const PDFEstimateLibrary library = createLibrary();
    pdfviewer::PDFEstimateLibraryDialog dialog(library, nullptr);
    dialog.getTabWidget()->setCurrentIndex(1);
    dialog.show();
    dialog.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&dialog));
    QVERIFY(!dialog.isModified());

    QTableWidget* items = dialog.getItemsTable();
    QDoubleSpinBox* costSpinBox = qobject_cast<QDoubleSpinBox*>(items->cellWidget(1, 3));
    QComboBox* categoryComboBox = qobject_cast<QComboBox*>(items->cellWidget(1, 1));
    QVERIFY(costSpinBox && categoryComboBox);

    auto sendWheel = [](QWidget* widget)
    {
        const QPointF position = widget->rect().center();
        QWheelEvent event(position, widget->mapToGlobal(position), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(widget, &event);
    };

    // The wheel over a price or a category scrolls the table: the cursor is over
    // them all the time, the price library would be changed by looking through it
    items->setFocus();
    QVERIFY(!costSpinBox->hasFocus());
    sendWheel(costSpinBox);
    sendWheel(categoryComboBox);

    // ... and so do the rates and the choices outside of the tables, on every page
    const QList<QDoubleSpinBox*> spinBoxes = dialog.findChildren<QDoubleSpinBox*>();
    const QList<QComboBox*> comboBoxes = dialog.findChildren<QComboBox*>();
    QVERIFY(spinBoxes.contains(dialog.findChild<QDoubleSpinBox*>("materialTaxSpinBox")));
    for (QDoubleSpinBox* spinBox : spinBoxes)
    {
        const PDFReal value = spinBox->value();
        sendWheel(spinBox);
        QCOMPARE(spinBox->value(), value);
    }
    for (QComboBox* comboBox : comboBoxes)
    {
        const int index = comboBox->currentIndex();
        sendWheel(comboBox);
        QCOMPARE(comboBox->currentIndex(), index);
    }

    // Captions of the columns are not cut off
    for (int column = 1; column < items->columnCount(); ++column)
    {
        QVERIFY(items->columnWidth(column) >= items->horizontalHeader()->sectionSizeHint(column));
    }
    QCOMPARE(costSpinBox->value(), 900.0);
    QCOMPARE(categoryComboBox->currentIndex(), int(PDFCostCategory::Material));
    QVERIFY(!costSpinBox->hasFocus());      // the wheel does not take the focus either
    QCOMPARE(dialog.getLibrary(), library);
    QVERIFY(!dialog.isModified());

    // Cancel of an unchanged library closes without a question
    dialog.reject();
    QVERIFY(!dialog.isVisible());
    QCOMPARE(dialog.result(), int(QDialog::Rejected));
    dialog.show();
    dialog.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&dialog));

    // A price with the focus is changed by the wheel as usual
    costSpinBox->setFocus();
    QTRY_VERIFY(costSpinBox->hasFocus());
    sendWheel(costSpinBox);
    QVERIFY(costSpinBox->value() > 900.0);
    costSpinBox->setValue(950.0);
    QVERIFY(dialog.isModified());

    // Enter confirms the typed price, it does not close the dialog
    QTest::keyClick(costSpinBox, Qt::Key_Return);
    QTest::keyClick(dialog.getItemsFilterEdit(), Qt::Key_Return);
    QVERIFY(dialog.isVisible());
    QCOMPARE(dialog.getLibrary().items[1].unitCost, 950.0);

    // Escape / Cancel / the close button ask before the typed prices are dropped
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
    answer(QMessageBox::Cancel);
    QTest::keyClick(&dialog, Qt::Key_Escape);
    QVERIFY(question.contains("price library has been changed"));
    QVERIFY(dialog.isVisible());

    answer(QMessageBox::Cancel);
    dialog.close();
    QVERIFY(question.contains("price library has been changed"));
    QVERIFY(dialog.isVisible());

    answer(QMessageBox::Save);
    dialog.reject();
    QVERIFY(!question.isEmpty());
    QVERIFY(!dialog.isVisible());
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QCOMPARE(dialog.getLibrary().items[1].unitCost, 950.0);

    // Discard closes the dialog as cancelled
    pdfviewer::PDFEstimateLibraryDialog secondDialog(library, nullptr);
    secondDialog.show();
    qobject_cast<QDoubleSpinBox*>(secondDialog.getItemsTable()->cellWidget(0, 3))->setValue(700.0);
    QVERIFY(secondDialog.isModified());
    answer(QMessageBox::Discard);
    secondDialog.reject();
    QVERIFY(!question.isEmpty());
    QVERIFY(!secondDialog.isVisible());
    QCOMPARE(secondDialog.result(), int(QDialog::Rejected));

    // Ctrl + Enter accepts from anywhere
    pdfviewer::PDFEstimateLibraryDialog thirdDialog(library, nullptr);
    thirdDialog.show();
    QTest::keyClick(thirdDialog.getItemsFilterEdit(), Qt::Key_Return, Qt::ControlModifier);
    QVERIFY(!thirdDialog.isVisible());
    QCOMPARE(thirdDialog.result(), int(QDialog::Accepted));
}

void EstimateTest::dialogSearch()
{
    PDFEstimateLibrary library = createLibrary();
    library.items[3].catalogNumber = "PVC-100";
    library.items[4].supplier = "Graybar";
    library.assemblies[1].aliases = QStringList{ "Conduit Run" };
    pdfviewer::PDFEstimateLibraryDialog dialog(library, nullptr);
    dialog.show();

    // Cost items by a part of the name, the catalog number, the supplier or the category
    QTableWidget* items = dialog.getItemsTable();
    auto getVisibleItems = [items]()
    {
        QStringList names;
        for (int row = 0; row < items->rowCount(); ++row)
        {
            if (!items->isRowHidden(row))
            {
                names << items->item(row, 0)->text();
            }
        }
        return names;
    };
    QCOMPARE(getVisibleItems().size(), 6);
    dialog.getItemsFilterEdit()->setText("pole");
    QCOMPARE(getVisibleItems(), QStringList{ "Pole, 20 ft" });
    dialog.getItemsFilterEdit()->setText("pvc-1");
    QCOMPARE(getVisibleItems(), QStringList{ "PVC conduit, 1 in" });
    dialog.getItemsFilterEdit()->setText("GRAYBAR");
    QCOMPARE(getVisibleItems(), QStringList{ "THHN #10" });
    dialog.getItemsFilterEdit()->setText("equipment");
    QCOMPARE(getVisibleItems(), QStringList{ "Trencher" });
    dialog.getItemsFilterEdit()->setText("no such item");
    QVERIFY(getVisibleItems().isEmpty());

    // A new item is shown, the filter does not hide it
    const QString itemId = dialog.addItem("Photocell", PDFCostCategory::Material, "ea", 25.0);
    QVERIFY(!itemId.isEmpty());
    QVERIFY(getVisibleItems().contains("Photocell"));

    // An item is shown with the cursor in its price
    dialog.getItemsFilterEdit()->setText("pole");
    QVERIFY(dialog.selectItem("wire"));
    QCOMPARE(dialog.getTabWidget()->currentIndex(), 1);
    QVERIFY(dialog.getItemsFilterEdit()->text().isEmpty());
    QCOMPARE(items->currentRow(), 4);
    QVERIFY(!items->isRowHidden(4));
    QVERIFY(!dialog.selectItem("no such id"));
    QCOMPARE(dialog.getLibrary().items.size(), size_t(7));

    // Assemblies by the name and by the other names they price
    QListWidget* assemblies = dialog.getAssembliesList();
    auto getVisibleAssemblies = [assemblies]()
    {
        int count = 0;
        for (int row = 0; row < assemblies->count(); ++row)
        {
            count += assemblies->item(row)->isHidden() ? 0 : 1;
        }
        return count;
    };
    QCOMPARE(getVisibleAssemblies(), 2);
    QCOMPARE(dialog.getSelectedAssembly()->id, QString("a1"));
    dialog.getAssembliesFilterEdit()->setText("conduit run");
    QCOMPARE(getVisibleAssemblies(), 1);
    QCOMPARE(dialog.getSelectedAssembly()->id, QString("trench"));    // the first found assembly is shown
    dialog.getAssembliesFilterEdit()->setText("a1");
    QCOMPARE(getVisibleAssemblies(), 1);
    QCOMPARE(dialog.getSelectedAssembly()->id, QString("a1"));
    dialog.getAssembliesFilterEdit()->clear();
    QCOMPARE(getVisibleAssemblies(), 2);

    // The line of an estimate shows its assembly and its item among the components
    PDFEstimateLine line;
    line.assemblyId = "trench";
    line.itemId = "wire";
    line.priced = true;
    dialog.getAssembliesFilterEdit()->setText("a1");
    dialog.showEstimateLine(line);
    QCOMPARE(dialog.getSelectedAssembly()->id, QString("trench"));
    QCOMPARE(dialog.getTabWidget()->currentIndex(), 0);
    QCOMPARE(dialog.getComponentsTable()->currentRow(), 1);
    dialog.showEstimateLine(line, true);
    QCOMPARE(dialog.getTabWidget()->currentIndex(), 1);
    QCOMPARE(items->currentRow(), 4);
}

void EstimateTest::missingChosenLibrary()
{
    QStandardPaths::setTestModeEnabled(true);
    QDir(pdf::PDFSysUtils::getSharedApplicationDataDirectory()).removeRecursively();
    const QString fileName = QDir::cleanPath(m_temporaryDirectory.filePath("drive/rates.json"));

    // A file, which was not created yet, is not missing
    QVERIFY(PDFEstimateLibrary::setLibraryFile(fileName));
    QVERIFY(!PDFEstimateLibrary::isChosenLibraryMissing(QString()));
    QVERIFY(PDFEstimateLibrary::getFileError(QString()).isEmpty());
    const PDFEstimateLibrary library = createLibrary();
    QVERIFY(PDFEstimateLibrary::save(library));
    QCOMPARE(PDFEstimateLibrary::load(), library);

    // The drive is not connected: no empty library is offered, and none is written there
    QVERIFY(QDir(m_temporaryDirectory.path()).rename("drive", "drive-away"));
    QVERIFY(PDFEstimateLibrary::isChosenLibraryMissing(QString()));
    QVERIFY(PDFEstimateLibrary::isChosenLibraryMissing(fileName));
    QVERIFY(!PDFEstimateLibrary::isChosenLibraryMissing(m_temporaryDirectory.filePath("other.json")));
    QVERIFY(PDFEstimateLibrary::getFileError(QString()).contains("rates.json"));
    QVERIFY(!PDFEstimateLibrary::save(PDFEstimateLibrary()));
    QVERIFY(!QFileInfo::exists(m_temporaryDirectory.filePath("drive")));

    // The dialog is not opened, unless another library is used
    auto answer = [](const QString& buttonName)
    {
        QTimer::singleShot(0, [buttonName]()
        {
            if (QMessageBox* messageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
            {
                if (QPushButton* button = messageBox->findChild<QPushButton*>(buttonName))
                {
                    button->click();
                    return;
                }
                messageBox->reject();
            }
        });
    };
    answer(QString("cancel"));
    QVERIFY(!pdfviewer::PDFEstimateLibraryDialog::checkLibraryFile(nullptr, QString()));
    QCOMPARE(PDFEstimateLibrary::getChosenLibraryFile(), fileName);

    // The drive is connected again
    QVERIFY(QDir(m_temporaryDirectory.path()).rename("drive-away", "drive"));
    QVERIFY(pdfviewer::PDFEstimateLibraryDialog::checkLibraryFile(nullptr, QString()));
    QCOMPARE(PDFEstimateLibrary::load(), library);

    QVERIFY(QFile::remove(fileName));
    answer("useDefaultLibraryButton");
    QVERIFY(pdfviewer::PDFEstimateLibraryDialog::checkLibraryFile(nullptr, QString()));
    QVERIFY(PDFEstimateLibrary::getChosenLibraryFile().isEmpty());
    QStandardPaths::setTestModeEnabled(false);
}

void EstimateTest::mergeLibraries()
{
    const PDFEstimateLibrary base = createLibrary();

    // Own changes: price of the pole, wire removed (with its component), a new item, the tax
    PDFEstimateLibrary own = base;
    own.items[1].unitCost = 950.0;
    own.removeItem("wire");
    own.items.push_back(PDFCostItem{ "own", "Own item", PDFCostCategory::Material, "ea", 1.0 });
    own.materialTaxPercent = 7.0;

    // Changes of the other program: prices of the pole and of the fixture, a new item, the
    // conduit removed, another assembly using the wire, the markup
    PDFEstimateLibrary other = base;
    other.items[0].unitCost = 700.0;
    other.items[1].unitCost = 990.0;
    other.removeItem("trencher");
    other.items.push_back(PDFCostItem{ "other", "Other item", PDFCostCategory::Material, "ea", 2.0 });
    other.assemblies.push_back(PDFAssembly{ "handhole", "Handhole", PDFAssemblyBasis::Count, QString(), { { "wire", 20.0 } } });
    other.markupPercent = 15.0;

    const PDFEstimateLibrary merged = PDFEstimateLibrary::merge(base, own, other);
    QCOMPARE(merged.findItem("fixture")->unitCost, 700.0);
    QCOMPARE(merged.findItem("pole")->unitCost, 950.0);        // both changed it, the own price wins
    QVERIFY(merged.findItem("own"));
    QVERIFY(merged.findItem("other"));
    QVERIFY(merged.findItem("wire"));                          // used by the new assembly
    QVERIFY(merged.findAssembly("handhole"));
    QCOMPARE(merged.materialTaxPercent, 7.0);
    QCOMPARE(merged.markupPercent, 15.0);
    for (const PDFAssembly& assembly : merged.assemblies)
    {
        for (const PDFAssemblyComponent& component : assembly.components)
        {
            QVERIFY(merged.findItem(component.itemId));
        }
    }

    // Changes of one side only
    QCOMPARE(PDFEstimateLibrary::merge(base, own, base), own);
    QCOMPARE(PDFEstimateLibrary::merge(base, base, other), other);

    // A dialog opened before the other program saved the file
    const QString fileName = m_temporaryDirectory.filePath("merge/library.json");
    QVERIFY(PDFEstimateLibrary::save(base, fileName));
    pdfviewer::PDFEstimateLibraryDialog dialog(PDFEstimateLibrary::load(fileName), nullptr);
    qobject_cast<QDoubleSpinBox*>(dialog.getItemsTable()->cellWidget(1, 3))->setValue(950.0);
    QVERIFY(PDFEstimateLibrary::save(other, fileName));
    const PDFEstimateLibrary saved = dialog.getLibraryToSave(fileName);
    QCOMPARE(saved.findItem("fixture")->unitCost, 700.0);
    QCOMPARE(saved.findItem("pole")->unitCost, 950.0);
    QVERIFY(saved.findItem("other"));
    QCOMPARE(dialog.getLibraryToSave(m_temporaryDirectory.filePath("merge/new.json")), dialog.getLibrary());
}

void EstimateTest::dialogPricesAsInEstimate()
{
    // The extended prices of the components sum to the unit price of the assembly
    PDFEstimateLibrary library = createLibrary();
    library.crews = { { "crew-1", "Electrician", 100.0 } };
    library.defaultCrewId = "crew-1";
    library.markupPercent = 20.0;
    library.items[3].laborHours = 0.05;
    library.items[3].sellPrice = 9.0;
    library.items[4].laborHours = 0.01;
    library.assemblies[1].components[0].wastePercent = 10.0;
    library.assemblies[1].components[1].wastePercent = 5.0;

    pdfviewer::PDFEstimateLibraryDialog dialog(library, nullptr);
    dialog.selectAssembly("trench");
    QTableWidget* components = dialog.getComponentsTable();
    auto getSum = [&]()
    {
        PDFReal sum = 0.0;
        for (int row = 0; row < components->rowCount(); ++row)
        {
            PDFReal price = 0.0;
            PDFReal quantity = 0.0;
            PDFPriceListImport::parsePrice(components->item(row, 4)->text(), price, quantity);
            sum += price;
        }
        return sum;
    };
    QVERIFY(qAbs(getSum() - dialog.getLibrary().getUnitPrice(*dialog.getSelectedAssembly())) < 0.011 * components->rowCount());

    // Sell prices: the labor is in the sell price, the other items have the markup
    QComboBox* pricing = dialog.findChild<QComboBox*>("pricingComboBox");
    pricing->setCurrentIndex(pricing->findData(int(PDFEstimatePricing::Sell)));
    QVERIFY(qAbs(getSum() - dialog.getLibrary().getUnitPrice(*dialog.getSelectedAssembly())) < 0.011 * components->rowCount());
    QCOMPARE(components->item(0, 3)->text(), QString("$9.00"));
    QCOMPARE(components->item(2, 3)->text(), QString("$2.40"));

    // An assembly without a name keeps its old name, it is not lost by the saving
    dialog.getAssemblyNameEdit()->selectAll();
    QTest::keyClick(dialog.getAssemblyNameEdit(), Qt::Key_Delete);
    QVERIFY(dialog.getSelectedAssembly()->name.isEmpty());
    dialog.accept();
    QCOMPARE(dialog.getLibrary().findAssembly("trench")->name, QString("Trench"));
    QCOMPARE(PDFEstimateLibrary::fromJson(dialog.getLibrary().toJson()).assemblies.size(), size_t(2));
}

void EstimateTest::dialogImportLibraryKeepsPrices()
{
    PDFEstimateLibrary library = createLibrary();
    library.crews = { { "crew-1", "Electrician", 100.0 } };
    library.defaultCrewId = "crew-1";
    library.assemblies[1].aliases = { "Conduit Trench" };

    PDFEstimateLibrary file;
    file.crews = { { "crew-9", "Utility crew", 240.0 } };
    file.defaultCrewId = "crew-9";
    file.items = { PDFCostItem{ "bore", "Directional bore", PDFCostCategory::Subcontract, "ft", 18.0 } };
    file.items[0].laborHours = 0.1;
    file.assemblies = { PDFAssembly{ "bore", "Bore", PDFAssemblyBasis::Length, "ft", { { "bore", 1.0 } } } };
    file.assemblies[0].aliases = { "Conduit Trench", "HDD" };

    pdfviewer::PDFEstimateLibraryDialog dialog(library, nullptr);
    dialog.importLibrary(file, false);
    const PDFEstimateLibrary& result = dialog.getLibrary();

    // The hours of the item are priced by the crew of the file, not by the crew of the user
    QCOMPARE(result.defaultCrewId, QString("crew-1"));
    QCOMPARE(result.getUnitPrice(*result.findAssembly("bore")), 42.0);

    // A label already priced by an assembly of the user is not priced by two of them
    QCOMPARE(result.findAssembly("bore")->aliases, QStringList({ "HDD" }));
    QCOMPARE(result.findAssembly("trench")->aliases, QStringList({ "Conduit Trench" }));

    // Assemblies using an item are named before it is deleted
    int row = -1;
    for (size_t i = 0; i < result.items.size(); ++i)
    {
        row = result.items[i].id == QString("bore") ? int(i) : row;
    }
    QCOMPARE(dialog.getAssembliesOfItem(row), QStringList({ "Bore" }));
    QVERIFY(dialog.getAssembliesOfItem(-1).isEmpty());
}

QTEST_MAIN(EstimateTest)

#include "tst_estimatetest.moc"
