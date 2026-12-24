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

#include "pdftakeofftemplate.h"
#include "pdftakeofftemplatedialog.h"
#include "pdftakeoffitemswidget.h"
#include "pdftakeoffitems.h"
#include "pdfestimate.h"
#include "pdfmarkupslist.h"
#include "pdfpolecounts.h"
#include "pdfdocumentbuilder.h"

#include <QtTest>
#include <QCheckBox>
#include <QListWidget>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTreeWidget>

#include <array>
#include <numbers>

using namespace pdf;

/// Tests of the takeoff templates (PDFTakeoffTemplate, PDFTakeoffTemplateManager,
/// the site lighting and electrical starter library, PDFTakeoffTemplatesDialog)
class TakeoffTemplateTest : public QObject
{
    Q_OBJECT

public:
    static void initMain()
    {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        {
            qputenv("QT_QPA_PLATFORM", "offscreen");
        }
        QStandardPaths::setTestModeEnabled(true);
    }

private slots:
    void initTestCase();
    void starterLibrary();
    void starterEstimate();
    void poleLightAndCounts();
    void applyKeepsUserLibrary();
    void applyUpdatesUserLibrary();
    void userTemplates();
    void templateFiles();
    void dialogs();
    void widgetLoadsTemplate();

private:
    static PDFTakeoffTemplate getStarter();
    static PDFObject createMeasure();
    static void setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value);
    static const PDFEstimateLine* findLine(const PDFEstimate& estimate, const QString& label, const QString& itemName);

    QTemporaryDir m_temporaryDirectory;
};

void TakeoffTemplateTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    QCoreApplication::setOrganizationName("PDF4QT-Tests");
    QCoreApplication::setApplicationName("TakeoffTemplate");
}

PDFTakeoffTemplate TakeoffTemplateTest::getStarter()
{
    for (const PDFTakeoffTemplate& takeoffTemplate : PDFTakeoffTemplateManager::getBuiltInTemplates())
    {
        if (takeoffTemplate.name == "Site Lighting and Electrical Starter")
        {
            return takeoffTemplate;
        }
    }
    return PDFTakeoffTemplate();
}

void TakeoffTemplateTest::setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value)
{
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem(key);
    factory << value;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(reference, factory.takeObject());
}

PDFObject TakeoffTemplateTest::createMeasure()
{
    // 1 pt = 1 ft
    auto createFormat = [](PDFObjectFactory& factory, const char* unit)
    {
        factory.beginArray();
        factory.beginDictionary();
        factory.beginDictionaryItem("Type");
        factory << WrapName("NumberFormat");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("U");
        factory << QString::fromLatin1(unit);
        factory.endDictionaryItem();
        factory.beginDictionaryItem("C");
        factory << 1.0;
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endArray();
    };

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << WrapName("Measure");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subtype");
    factory << WrapName("RL");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("R");
    factory << QString("1 pt = 1 ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("X");
    createFormat(factory, "ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("D");
    createFormat(factory, "ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("A");
    createFormat(factory, "sq ft");
    factory.endDictionaryItem();
    factory.endDictionary();
    return factory.takeObject();
}

const PDFEstimateLine* TakeoffTemplateTest::findLine(const PDFEstimate& estimate, const QString& label, const QString& itemName)
{
    auto it = std::find_if(estimate.lines.cbegin(), estimate.lines.cend(), [&](const PDFEstimateLine& line) { return line.takeoffLabel == label && line.itemName == itemName; });
    return it != estimate.lines.cend() ? &*it : nullptr;
}

void TakeoffTemplateTest::starterLibrary()
{
    const PDFTakeoffTemplate starter = getStarter();
    QVERIFY(!starter.isEmpty());
    QVERIFY(starter.builtIn);
    QVERIFY(!starter.description.isEmpty());

    // Links and formulas of the shipped library are valid
    const QStringList problems = PDFTakeoffTemplateManager::validate(starter);
    QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));

    // Every item is linked to an assembly, every cost item is used by an assembly
    std::set<QString> usedCostItems;
    for (const PDFAssembly& assembly : starter.priceLibrary.assemblies)
    {
        for (const PDFAssemblyComponent& component : assembly.components)
        {
            usedCostItems.insert(component.itemId);
        }
    }
    for (const PDFCostItem& item : starter.priceLibrary.items)
    {
        QVERIFY2(usedCostItems.count(item.id), qPrintable(item.name));
        QVERIFY2(item.unitCost > 0.0 || item.laborHours > 0.0, qPrintable(item.name));
    }
    for (const PDFTakeoffItem& item : starter.takeoffItems.items)
    {
        QVERIFY2(!item.assemblyId.isEmpty(), qPrintable(item.name));
    }

    // What the plan asks for: poles and bases, heads by type, trench, bores, conduit, handholes, homeruns, panels, contactors, photocells
    const QStringList folders = starter.takeoffItems.getAllFolders();
    for (const char* folder : { "Site Lighting/Poles and Bases", "Site Lighting/Fixture Heads", "Site Work/Trenching", "Site Work/Bores",
                                   "Site Work/Restoration", "Electrical/Conduit and Wire", "Electrical/Handholes", "Electrical/Power and Controls" })
    {
        QVERIFY2(folders.contains(QString::fromLatin1(folder)), folder);
    }
    for (const char* name : { "Pole 20 ft with Base", "Area Light Type III", "Trench 12 in x 24 in", "Bore 2 in", "Conduit 1 in PVC, #10",
                                 "Homerun", "Handhole 13 x 24", "Lighting Panel", "Lighting Contactor", "Photocell", "Asphalt Patch" })
    {
        QVERIFY2(starter.takeoffItems.findItemByName(QString::fromLatin1(name)), name);
    }
    QVERIFY(starter.priceLibrary.crews.size() >= 2);
    QVERIFY(starter.priceLibrary.findCrew(starter.priceLibrary.defaultCrewId));
    QVERIFY(starter.priceLibrary.findLaborFactorByName("Hand Dig"));

    // The pole base has the concrete by the diameter and the depth
    const PDFTakeoffItem* pole = starter.takeoffItems.findItemByName("Pole 20 ft with Base");
    QVERIFY(pole->findProperty("Base Diameter"));
    QVERIFY(pole->findProperty("Base Depth"));
    QVERIFY(pole->findProperty("Concrete")->isFormula());
}

void TakeoffTemplateTest::starterEstimate()
{
    PDFTakeoffItemLibrary takeoffItems;
    PDFEstimateLibrary priceLibrary;
    const PDFTakeoffTemplate starter = getStarter();
    const PDFTakeoffTemplateApplyResult result = PDFTakeoffTemplateManager::apply(starter, takeoffItems, priceLibrary);
    QCOMPARE(result.addedItems, int(starter.takeoffItems.items.size()));
    QCOMPARE(result.addedAssemblies, int(starter.priceLibrary.assemblies.size()));
    QCOMPARE(result.addedCostItems, int(starter.priceLibrary.items.size()));
    QCOMPARE(result.keptItems, 0);
    QCOMPARE(priceLibrary.defaultCrewId, starter.priceLibrary.defaultCrewId);

    // One markup of every item: a marker, 100 ft, 10 x 10 ft
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 1224, 792));
    PDFDocument document = builder.build();
    int index = 0;
    for (const PDFTakeoffItem& item : takeoffItems.items)
    {
        PDFDocumentBuilder itemBuilder(&document);
        const QPointF origin(20.0 + (index % 8) * 140.0, 20.0 + (index / 8) * 150.0);
        ++index;

        switch (item.kind)
        {
            case PDFTakeoffItemKind::Count:
                QVERIFY(PDFTakeoffItems::createCountMarker(&itemBuilder, page, origin, item, 0, "Alice").isValid());
                break;

            case PDFTakeoffItemKind::Length:
            {
                // 50 + 25 + 25 = 100 ft
                const QPolygonF polyline({ origin, origin + QPointF(50, 0), origin + QPointF(50, 25), origin + QPointF(75, 25) });
                const PDFObjectReference annotation = itemBuilder.createAnnotationPolygon(page, polyline, 1.0, QColor(), Qt::blue, "Alice", item.name, QString());
                setEntry(itemBuilder, annotation, "Subtype", PDFObject::createName("PolyLine"));
                setEntry(itemBuilder, annotation, "IT", PDFObject::createName("PolyLineDimension"));
                setEntry(itemBuilder, annotation, "Measure", createMeasure());
                document = itemBuilder.build();
                PDFDocumentBuilder assignBuilder(&document);
                QCOMPARE(PDFTakeoffItems::assignItem(&assignBuilder, &document, { annotation }, item).size(), size_t(1));
                document = assignBuilder.build();
                continue;
            }

            case PDFTakeoffItemKind::Area:
            {
                const QPolygonF polygon({ origin, origin + QPointF(10, 0), origin + QPointF(10, 10), origin + QPointF(0, 10) });
                const PDFObjectReference annotation = itemBuilder.createAnnotationPolygon(page, polygon, 1.0, QColor(), Qt::green, "Alice", item.name, QString());
                setEntry(itemBuilder, annotation, "IT", PDFObject::createName("PolygonDimension"));
                setEntry(itemBuilder, annotation, "Measure", createMeasure());
                document = itemBuilder.build();
                PDFDocumentBuilder assignBuilder(&document);
                QCOMPARE(PDFTakeoffItems::assignItem(&assignBuilder, &document, { annotation }, item).size(), size_t(1));
                document = assignBuilder.build();
                continue;
            }

            default:
                QFAIL("Unknown kind");
        }
        document = itemBuilder.build();
    }

    const PDFMarkupsListItems markups = PDFMarkupsList::collect(&document);
    QCOMPARE(markups.size(), takeoffItems.items.size());

    // Every item of the starter library is priced without an error
    const PDFEstimate estimate = PDFEstimator::calculate(priceLibrary, markups);
    QStringList errors;
    for (const PDFEstimateLine& line : estimate.lines)
    {
        if (!line.priced || line.formulaErrorCount > 0)
        {
            errors << QString("%1 / %2: %3").arg(line.takeoffLabel, line.itemName, line.note);
        }
    }
    QVERIFY2(errors.isEmpty(), qPrintable(errors.join('\n')));
    QCOMPARE(estimate.unpricedCount, 0);
    QCOMPARE(estimate.formulaErrorCount, 0);
    QVERIFY(estimate.total > 0.0);
    QVERIFY(estimate.laborHours > 0.0);
    for (const PDFTakeoffItem& item : takeoffItems.items)
    {
        QVERIFY2(std::any_of(estimate.lines.cbegin(), estimate.lines.cend(), [&item](const PDFEstimateLine& line) { return line.takeoffLabel == item.name; }), qPrintable(item.name));
    }

    // Concrete of the base 24 in x 6 ft with 2 ft above grade: Pi x 1 x 1 x 8 / 27 CY with 5 % of the waste
    const PDFEstimateLine* concrete = findLine(estimate, "Pole 20 ft with Base", "Concrete, 3000 psi ready mix");
    QVERIFY(concrete);
    QVERIFY(qAbs(concrete->quantity - std::numbers::pi * 8.0 / 27.0 * 1.05) < 1e-6);

    // Trench 12 x 24, 100 ft: spoil 100 x 1 x 2 / 27, bedding 100 x 1 x 0.5 / 27 + 10 %,
    // backfill = spoil - bedding, spoils left on site (no haul-off), tape 100 ft + 5 %
    const QString trench = "Trench 12 in x 24 in";
    QVERIFY(qAbs(findLine(estimate, trench, "Trench excavation, machine")->quantity - 200.0 / 27.0) < 1e-6);
    QVERIFY(qAbs(findLine(estimate, trench, "Sand bedding")->quantity - 50.0 / 27.0 * 1.1) < 1e-6);
    QVERIFY(qAbs(findLine(estimate, trench, "Backfill and compaction")->quantity - 150.0 / 27.0) < 1e-6);
    QCOMPARE(findLine(estimate, trench, "Spoil haul-off")->quantity, 0.0);
    QVERIFY(qAbs(findLine(estimate, trench, "Warning tape, detectable")->quantity - 105.0) < 1e-6);
    QCOMPARE(findLine(estimate, trench, "Topsoil, seed and mulch")->quantity, 0.0);    // in soil: no restoration
    QCOMPARE(findLine(estimate, trench, "Asphalt, hot mix")->quantity, 0.0);

    // The same trench in paving with the spoils hauled: removal and patch 2 ft wide, sawcut on both sides
    {
        PDFMarkupsListItems pavedMarkups = markups;
        auto paved = std::find_if(pavedMarkups.begin(), pavedMarkups.end(), [&trench](const PDFMarkupsListItem& item) { return item.subject == trench; });
        QVERIFY(paved != pavedMarkups.end());
        paved->takeoffInputs.push_back(PDFTakeoffProperty{ "Surface", "Paved", QString(), QStringList() });
        paved->takeoffInputs.push_back(PDFTakeoffProperty{ "Haul Spoils", "Yes", QString(), QStringList() });
        const PDFEstimate pavedEstimate = PDFEstimator::calculate(priceLibrary, pavedMarkups);
        QVERIFY(qAbs(findLine(pavedEstimate, trench, "Spoil haul-off")->quantity - 50.0 / 27.0 * 1.25) < 1e-6);    // with the swell
        QVERIFY(qAbs(findLine(pavedEstimate, trench, "Remove pavement over the trench")->quantity - 200.0) < 1e-6);
        QVERIFY(qAbs(findLine(pavedEstimate, trench, "Sawcut asphalt or concrete")->quantity - 200.0) < 1e-6);
        QVERIFY(qAbs(findLine(pavedEstimate, trench, "Asphalt, hot mix")->quantity - 200.0 * 3.0 / 12.0 * 145.0 / 2000.0 * 1.05) < 1e-6);
        QCOMPARE(findLine(pavedEstimate, trench, "Topsoil, seed and mulch")->quantity, 0.0);

        paved->takeoffInputs = { PDFTakeoffProperty{ "Surface", "Grass", QString(), QStringList() } };
        const PDFEstimate grassEstimate = PDFEstimator::calculate(priceLibrary, pavedMarkups);
        QVERIFY(qAbs(findLine(grassEstimate, trench, "Topsoil, seed and mulch")->quantity - 300.0 * 1.1) < 1e-6);
        QCOMPARE(findLine(grassEstimate, trench, "Asphalt, hot mix")->quantity, 0.0);
    }

    // Ductbank 4 way 18 x 18 in with 24 in cover, 100 ft: 4 conduits, spacers every 5 ft for each pair
    const QString ductbank = "Ductbank 4-Way 2 in";
    QVERIFY(qAbs(findLine(estimate, ductbank, "Concrete, 3000 psi ready mix")->quantity - 100.0 * 1.5 * 1.5 / 27.0 * 1.05) < 1e-6);
    QVERIFY(qAbs(findLine(estimate, ductbank, "Trench excavation, machine")->quantity - 100.0 * 1.5 * 3.5 / 27.0) < 1e-6);
    QVERIFY(qAbs(findLine(estimate, ductbank, "PVC conduit, 2 in, Sch 40")->quantity - 420.0) < 1e-6);
    QCOMPARE(findLine(estimate, ductbank, "Ductbank spacer, 2 in")->quantity, 40.0);

    // Trench and conduit at all-in prices, one item for each surface
    QCOMPARE(findLine(estimate, "Trench and Conduit in Paving", "Trench and conduit in paving with patch, all-in")->quantity, 100.0);
    QCOMPARE(findLine(estimate, "Trench and Conduit in Grass", "Trench and conduit in grass with restoration, all-in")->quantity, 100.0);

    // Deeper trench of the same assembly: 18 x 36 in
    QVERIFY(qAbs(findLine(estimate, "Trench 18 in x 36 in", "Trench excavation, machine")->quantity - 100.0 * 1.5 * 3.0 / 27.0) < 1e-6);

    // Conduit 1 in, 100 ft: couplings every 10 ft, 2 conductors and a ground with 6 ft of the slack and 5 % of the waste
    const QString conduit = "Conduit 1 in PVC, #10";
    QCOMPARE(findLine(estimate, conduit, "PVC coupling, 1 in")->quantity, 10.0);
    QVERIFY(qAbs(findLine(estimate, conduit, "THHN wire, #10")->quantity - 106.0 * 2.0 * 1.05) < 1e-6);
    QVERIFY(qAbs(findLine(estimate, conduit, "Bare copper ground, #10")->quantity - 106.0 * 1.05) < 1e-6);
    QVERIFY(qAbs(findLine(estimate, conduit, "PVC conduit, 1 in, Sch 40")->quantity - 105.0) < 1e-6);

    // Homerun: (100 + 10) x 1 circuit x 2 conductors, two elbows
    QVERIFY(qAbs(findLine(estimate, "Homerun", "THHN wire, #8")->quantity - 220.0 * 1.05) < 1e-6);
    QCOMPARE(findLine(estimate, "Homerun", "PVC elbow 90, 1-1/4 in")->quantity, 2.0);

    // Bore: two pits; panel: six breakers
    QCOMPARE(findLine(estimate, "Bore 2 in", "Bore pit, excavate and backfill")->quantity, 2.0);
    QCOMPARE(findLine(estimate, "Lighting Panel", "Circuit breaker, 1 pole, 20 A")->quantity, 6.0);

    // Asphalt patch 10 x 10 ft, 3 in: 100 x 0.25 x 145 / 2000 tons + 5 %, sawcut of the perimeter 40 ft
    QVERIFY(qAbs(findLine(estimate, "Asphalt Patch", "Asphalt, hot mix")->quantity - 100.0 * 0.25 * 145.0 / 2000.0 * 1.05) < 1e-6);
    QVERIFY(qAbs(findLine(estimate, "Asphalt Patch", "Sawcut asphalt or concrete")->quantity - 40.0) < 1e-6);

    // Labor of the crews: concrete by the laborer, poles by the electrician
    const std::vector<PDFEstimate::CrewTotal> crews = estimate.getCrewTotals();
    QVERIFY(std::any_of(crews.cbegin(), crews.cend(), [](const PDFEstimate::CrewTotal& crew) { return crew.name == "Electrician" && crew.hours > 0.0; }));
    QVERIFY(std::any_of(crews.cbegin(), crews.cend(), [](const PDFEstimate::CrewTotal& crew) { return crew.name == "Laborer" && crew.hours > 0.0; }));
}

void TakeoffTemplateTest::poleLightAndCounts()
{
    PDFTakeoffItemLibrary takeoffItems;
    PDFEstimateLibrary priceLibrary;
    PDFTakeoffTemplateManager::apply(getStarter(), takeoffItems, priceLibrary);
    const PDFTakeoffItem* poleLight = takeoffItems.findItemByName("Pole Light");
    const PDFTakeoffItem* pole20 = takeoffItems.findItemByName("Pole 20 ft with Base");
    const PDFTakeoffItem* typeThree = takeoffItems.findItemByName("Area Light Type III");
    const PDFTakeoffItem* wallPack = takeoffItems.findItemByName("Wall Pack");
    QVERIFY(poleLight && pole20 && typeThree && wallPack);
    QCOMPARE(poleLight->folder, QString("Site Lighting/Pole Lights"));

    // Pole Light of 25 ft with one head; a twin-arm Pole Light of 30 ft with the fixtures
    // supplied by others; a pole of 20 ft of one head with two heads marked at it; a wall pack
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 1224, 792));
    PDFDocument document = builder.build();
    auto addMarker = [&document, page](const PDFTakeoffItem& item, QPointF center)
    {
        PDFDocumentBuilder markerBuilder(&document);
        const PDFObjectReference reference = PDFTakeoffItems::createCountMarker(&markerBuilder, page, center, item, 0, "Alice");
        document = markerBuilder.build();
        return reference;
    };
    addMarker(*poleLight, QPointF(100, 100));
    const PDFObjectReference twinArm = addMarker(*poleLight, QPointF(300, 100));
    addMarker(*pole20, QPointF(500, 100));
    addMarker(*typeThree, QPointF(504, 100));
    addMarker(*typeThree, QPointF(496, 100));
    addMarker(*wallPack, QPointF(800, 400));

    PDFTakeoffPropertyList inputs;
    inputs.push_back(PDFTakeoffProperty{ "Heads", "2" });
    inputs.push_back(PDFTakeoffProperty{ "Pole Height", "30" });
    inputs.push_back(PDFTakeoffProperty{ "By Others", "Yes" });
    {
        PDFDocumentBuilder inputsBuilder(&document);
        QCOMPARE(PDFTakeoffItems::setInputs(&inputsBuilder, &document, { twinArm }, inputs), 1);
        document = inputsBuilder.build();
    }

    const PDFMarkupsListItems markups = PDFMarkupsList::collect(&document);
    const PDFEstimate estimate = PDFEstimator::calculate(priceLibrary, markups);
    QCOMPARE(estimate.formulaErrorCount, 0);

    // The pole by the height, the embed depth from the height (25 ft: 7 ft, 30 ft: 8 ft) with 2 ft above grade
    QCOMPARE(findLine(estimate, "Pole Light", "Square steel pole, 25 ft")->quantity, 1.0);
    QCOMPARE(findLine(estimate, "Pole Light", "Square steel pole, 30 ft")->quantity, 1.0);
    QCOMPARE(findLine(estimate, "Pole Light", "Square steel pole, 20 ft")->quantity, 0.0);
    const PDFReal concrete = std::numbers::pi * (9.0 + 10.0) / 27.0 * 1.05;
    QVERIFY(qAbs(findLine(estimate, "Pole Light", "Concrete, 3000 psi ready mix")->quantity - concrete) < 1e-6);

    // A pole of 35 ft is not priced as a pole of 30 ft
    {
        PDFMarkupsListItems tallMarkups = markups;
        for (PDFMarkupsListItem& markup : tallMarkups)
        {
            for (PDFTakeoffProperty& input : markup.takeoffInputs)
            {
                if (input.name == "Pole Height")
                {
                    input.value = "35";
                }
            }
        }
        const PDFEstimate tallEstimate = PDFEstimator::calculate(priceLibrary, tallMarkups);
        QCOMPARE(tallEstimate.formulaErrorCount, 1);
        QVERIFY(std::any_of(tallEstimate.lines.cbegin(), tallEstimate.lines.cend(), [](const PDFEstimateLine& line) { return line.formulaErrorCount == 1 && line.note.contains("No price for a pole over 30 ft"); }));
    }

    // Short poles are priced by their own size (a pedestrian pole of 10 ft or 16 ft is not
    // priced as a pole of 20 ft), heights between the sizes by the next size up
    auto estimateOfHeight = [&markups, &priceLibrary](const QString& height)
    {
        PDFMarkupsListItems heightMarkups = markups;
        for (PDFMarkupsListItem& markup : heightMarkups)
        {
            if (markup.takeoffItemId == "starter-takeoff-polelight")
            {
                std::erase_if(markup.takeoffInputs, [](const PDFTakeoffProperty& input) { return input.name == "Pole Height"; });
                markup.takeoffInputs.push_back(PDFTakeoffProperty{ "Pole Height", height });
            }
        }
        return PDFEstimator::calculate(priceLibrary, heightMarkups);
    };
    const std::array<std::pair<const char*, const char*>, 4> shortPoles = { std::make_pair("10", "Square steel pole, 10 ft"), std::make_pair("16", "Square steel pole, 16 ft"), std::make_pair("17", "Square steel pole, 18 ft"), std::make_pair("20", "Square steel pole, 20 ft") };
    for (const auto& [height, poleName] : shortPoles)
    {
        const PDFEstimate shortEstimate = estimateOfHeight(height);
        QCOMPARE(shortEstimate.formulaErrorCount, 0);
        QCOMPARE(findLine(shortEstimate, "Pole Light", poleName)->quantity, 2.0); // Both pole lights of the page
        QCOMPARE(findLine(shortEstimate, "Pole Light", "Square steel pole, 25 ft")->quantity, 0.0);
        QCOMPARE(std::count_if(shortEstimate.lines.cbegin(), shortEstimate.lines.cend(), [](const PDFEstimateLine& line) { return line.takeoffLabel == "Pole Light" && line.itemName.startsWith("Square steel pole") && line.quantity > 0.0; }), 1);
    }
    const PDFEstimate lowEstimate = estimateOfHeight("8");
    QCOMPARE(lowEstimate.formulaErrorCount, 1);
    QVERIFY(std::any_of(lowEstimate.lines.cbegin(), lowEstimate.lines.cend(), [](const PDFEstimateLine& line) { return line.formulaErrorCount > 0 && line.note.contains("No price for a pole under 10 ft"); }));

    // The rates of the starter crews are not the rates of the user
    QVERIFY(std::all_of(priceLibrary.crews.cbegin(), priceLibrary.crews.cend(), [](const PDFLaborCrew& crew) { return crew.placeholder; }));

    // Heads: one Type III of the first pole, the twin-arm fixtures are supplied by others
    QCOMPARE(findLine(estimate, "Pole Light", "LED area light, Type III, 150 W")->quantity, 1.0);
    QCOMPARE(findLine(estimate, "Pole Light", "Pole arm / bracket")->quantity, 1.0);
    QCOMPARE(findLine(estimate, "Pole Light", "Install fixture supplied by others")->quantity, 2.0);
    QCOMPARE(findLine(estimate, "Pole Light", "Assemble and mount an extra head on the pole")->quantity, 1.0);
    QCOMPARE(findLine(estimate, "Pole Light", "In-line fuse kit")->quantity, 3.0);
    QCOMPARE(findLine(estimate, "Pole Light", "Ground rod, 5/8 in x 8 ft, with clamp")->quantity, 2.0);

    // The installation of the fixtures supplied by others is labor of the crew
    QVERIFY(std::any_of(estimate.lines.cbegin(), estimate.lines.cend(), [](const PDFEstimateLine& line)
    {
        return line.takeoffLabel == "Pole Light" && line.itemId.startsWith(PDFEstimator::LABOR_LINE_PREFIX) && line.note.contains("Install fixture supplied by others") && qAbs(line.laborHours - 2.0) < 1e-6;
    }));

    // Poles, bases and heads
    const PDFPoleCounts counts = PDFPoleCounts::calculate(markups);
    QCOMPARE(counts.poles, 3.0);
    QCOMPARE(counts.bases, 3.0);
    QCOMPARE(counts.poleHeads, 4.0);
    QCOMPARE(counts.fixtureHeads, 3.0);
    QCOMPARE(counts.headsAtPoles, 2.0);
    QCOMPARE(counts.polesWithMarkedHeads, 1);
    QCOMPARE(counts.findRow("Pole Light")->poles, 2.0);
    QCOMPARE(counts.findRow("Pole Light")->heads, 3.0);
    QCOMPARE(counts.findRow("Area Light Type III")->heads, 2.0);
    QCOMPARE(counts.findRow("Wall Pack")->heads, 1.0);
    QVERIFY(!counts.findRow("Lighting Panel"));
    QCOMPARE(counts.rows.front().label, QString("Pole 20 ft with Base"));     // poles first, natural order

    // The pole of one head with two heads marked at it - a twin-arm pole
    QCOMPARE(counts.issues.size(), size_t(1));
    QCOMPARE(counts.issues.front().label, QString("Pole 20 ft with Base"));
    QCOMPARE(counts.issues.front().pageIndex, PDFInteger(0));
    QVERIFY(counts.issues.front().message.contains("twin-arm"));

    // The poles and heads are the priced ones: hidden markers are counted, rejected are not
    PDFMarkupsListItems changedMarkups = markups;
    for (PDFMarkupsListItem& markup : changedMarkups)
    {
        markup.hidden = markup.annotation == twinArm;
        if (markup.getLabel() == "Wall Pack")
        {
            markup.status = PDFMarkupStatus::Rejected;
        }
    }
    const PDFPoleCounts changedCounts = PDFPoleCounts::calculate(changedMarkups);
    QCOMPARE(changedCounts.poles, 3.0);
    QCOMPARE(changedCounts.poleHeads, 4.0);
    QVERIFY(!changedCounts.findRow("Wall Pack"));

    const std::vector<QStringList> table = counts.createTable();
    QCOMPARE(table.back(), QStringList({ "Total", "", "3", "3", "5" }));

    // Schedule of 4 heads of Type III, 2 are counted: twin-arm poles counted as one
    PDFPoleCounts scheduleCounts = counts;
    scheduleCounts.compareWithSchedule({ { "area light type-III", 4.0 }, { "Wall Pack", 1.0 }, { "X9", 3.0 } });
    QCOMPARE(scheduleCounts.issues.size(), size_t(2));
    QVERIFY(scheduleCounts.issues.back().message.contains("2 times"));

    // Heads of the poles of the schedule descriptions
    QCOMPARE(PDFPoleCounts::getHeadsFromDescription("LED area light, TWIN arm"), 2);
    QCOMPARE(PDFPoleCounts::getHeadsFromDescription("Type V, 2 @ 180 on 25' pole"), 2);
    QCOMPARE(PDFPoleCounts::getHeadsFromDescription("(2)@90"), 2);
    QCOMPARE(PDFPoleCounts::getHeadsFromDescription("mounting D180"), 2);
    QCOMPARE(PDFPoleCounts::getHeadsFromDescription("back-to-back"), 2);
    QCOMPARE(PDFPoleCounts::getHeadsFromDescription("3@120"), 3);
    QCOMPARE(PDFPoleCounts::getHeadsFromDescription("QUAD head"), 4);
    QCOMPARE(PDFPoleCounts::getHeadsFromDescription("4 @ 90"), 4);
    QCOMPARE(PDFPoleCounts::getHeadsFromDescription("Single head, 25' pole"), 0);
    QCOMPARE(PDFPoleCounts::getHeadsFromDescription("2x4 troffer"), 0);
}

void TakeoffTemplateTest::applyKeepsUserLibrary()
{
    // The user has their own price of the wire, their own electrician and their own trench item
    PDFEstimateLibrary priceLibrary;
    priceLibrary.crews = { { "my-electrician", "electrician", 110.0 } };
    priceLibrary.items = { { "my-wire", "THHN Wire, #10", PDFCostCategory::Material, "FT", 0.5 } };
    PDFAssembly myPanel;
    myPanel.id = "my-panel";
    myPanel.name = "Lighting Panel";
    myPanel.components = { { "my-wire", 2.0 } };
    priceLibrary.assemblies = { myPanel };

    PDFTakeoffItemLibrary takeoffItems;
    PDFTakeoffItem myItem;
    myItem.id = "my-homerun";
    myItem.name = "homerun";
    myItem.folder = "Electrical / Conduit and Wire";
    myItem.kind = PDFTakeoffItemKind::Length;
    myItem.color = Qt::black;
    takeoffItems.setItem(myItem);

    const PDFTakeoffTemplate starter = getStarter();
    const PDFTakeoffTemplateApplyResult result = PDFTakeoffTemplateManager::apply(starter, takeoffItems, priceLibrary);
    QCOMPARE(result.keptCostItems, 1);
    QCOMPARE(result.keptAssemblies, 1);
    QCOMPARE(result.keptItems, 1);
    QCOMPARE(result.addedItems, int(starter.takeoffItems.items.size()) - 1);
    QCOMPARE(result.addedCrews, int(starter.priceLibrary.crews.size()) - 1);
    QVERIFY(result.hasChanges());
    QVERIFY(result.getSummary().contains("already in your library"));

    // Things of the user stay as they are
    QCOMPARE(priceLibrary.findItem("my-wire")->unitCost, 0.5);
    QCOMPARE(priceLibrary.findCrew("my-electrician")->rate, 110.0);
    QCOMPARE(priceLibrary.findAssembly("my-panel")->components.size(), size_t(1));
    QCOMPARE(takeoffItems.findItem("my-homerun")->color, QColor(Qt::black));
    QVERIFY(!priceLibrary.findItem("starter-item-w10"));
    QVERIFY(!takeoffItems.findItem("starter-takeoff-homerun"));
    QCOMPARE(priceLibrary.defaultCrewId, QString());

    // Links of the template go to the things of the user
    const PDFAssembly* conduit = priceLibrary.findAssembly("starter-assembly-c1");
    QVERIFY(conduit);
    QVERIFY(std::any_of(conduit->components.cbegin(), conduit->components.cend(), [](const PDFAssemblyComponent& component) { return component.itemId == "my-wire"; }));
    QCOMPARE(takeoffItems.findItem("starter-takeoff-panel")->assemblyId, QString("my-panel"));
    QCOMPARE(priceLibrary.findItem("starter-item-pole20")->crewId, QString());
    QCOMPARE(priceLibrary.findItem("starter-item-concrete")->crewId, QString("starter-crew-laborer"));
    for (const PDFCostItem& item : priceLibrary.items)
    {
        QVERIFY(item.crewId.isEmpty() || priceLibrary.findCrew(item.crewId));
    }
    for (const PDFAssembly& assembly : priceLibrary.assemblies)
    {
        for (const PDFAssemblyComponent& component : assembly.components)
        {
            QVERIFY(priceLibrary.findItem(component.itemId));
        }
    }

    // Loaded again: nothing is added twice
    const PDFTakeoffItemLibrary itemsBefore = takeoffItems;
    const PDFEstimateLibrary pricesBefore = priceLibrary;
    const PDFTakeoffTemplateApplyResult again = PDFTakeoffTemplateManager::apply(starter, takeoffItems, priceLibrary);
    QVERIFY(!again.hasChanges());
    QCOMPARE(again.keptItems, int(starter.takeoffItems.items.size()));
    QVERIFY(takeoffItems == itemsBefore);
    QVERIFY(priceLibrary == pricesBefore);
}

void TakeoffTemplateTest::applyUpdatesUserLibrary()
{
    const PDFTakeoffTemplate starter = getStarter();
    PDFTakeoffItemLibrary takeoffItems;
    PDFEstimateLibrary priceLibrary;
    PDFTakeoffTemplateManager::apply(starter, takeoffItems, priceLibrary);

    // The user changes a price and the depth of a trench, then loads the starter with the update
    PDFCostItem wire = *priceLibrary.findItem("starter-item-w10");
    wire.unitCost = 9.0;
    std::replace_if(priceLibrary.items.begin(), priceLibrary.items.end(), [](const PDFCostItem& item) { return item.id == "starter-item-w10"; }, wire);
    PDFTakeoffItem trench = *takeoffItems.findItem("starter-takeoff-trench1224");
    trench.properties[1].value = "30";
    takeoffItems.setItem(trench);
    priceLibrary.crews.front().rate = 1.0;

    const PDFTakeoffTemplateApplyResult update = PDFTakeoffTemplateManager::apply(starter, takeoffItems, priceLibrary, true);
    QCOMPARE(update.updatedCostItems, 1);
    QCOMPARE(update.updatedItems, 1);
    QCOMPARE(update.addedItems, 0);
    QCOMPARE(priceLibrary.findItem("starter-item-w10")->unitCost, 0.35);
    QCOMPARE(takeoffItems.findItem("starter-takeoff-trench1224")->properties[1].value, QString("24"));
    QCOMPARE(priceLibrary.crews.front().rate, starter.priceLibrary.crews.front().rate);

    // Update keeps the ids of the user for the things matched by their name
    PDFEstimateLibrary userPrices;
    userPrices.items = { { "my-wire", "THHN wire, #10", PDFCostCategory::Material, "ft", 0.5 } };
    PDFTakeoffItemLibrary userItems;
    PDFTakeoffTemplateManager::apply(starter, userItems, userPrices, true);
    QCOMPARE(userPrices.findItem("my-wire")->unitCost, 0.35);
    QVERIFY(!userPrices.findItem("starter-item-w10"));
}

void TakeoffTemplateTest::userTemplates()
{
    PDFTakeoffItemLibrary takeoffItems;
    PDFEstimateLibrary priceLibrary;
    PDFTakeoffTemplateManager::apply(getStarter(), takeoffItems, priceLibrary);
    priceLibrary.materialTaxPercent = 6.0;

    // An item without a link is priced by the assembly of its name
    PDFTakeoffItem photocell = *takeoffItems.findItem("starter-takeoff-photocell");
    photocell.assemblyId.clear();
    takeoffItems.setItem(photocell);
    takeoffItems.folders << "Electrical/Power and Controls/Spare";

    // Job template of the controls only
    const PDFTakeoffTemplate controls = PDFTakeoffTemplateManager::createTemplate(" Parking  lot controls ", "Panel and controls", takeoffItems, priceLibrary, { "Electrical/Power and Controls/" });
    QCOMPARE(controls.name, QString("Parking lot controls"));
    QCOMPARE(controls.takeoffItems.items.size(), size_t(4));
    QCOMPARE(controls.takeoffItems.folders, QStringList({ "Electrical/Power and Controls", "Electrical/Power and Controls/Spare" }));
    QCOMPARE(controls.priceLibrary.assemblies.size(), size_t(4));
    QVERIFY(controls.priceLibrary.findAssembly("starter-assembly-photocell"));
    QCOMPARE(controls.priceLibrary.items.size(), size_t(5));     // panel, breaker, contactor, photocell, time clock
    QCOMPARE(controls.priceLibrary.crews.size(), size_t(1));     // the electrician (the default crew)
    QCOMPARE(controls.priceLibrary.defaultCrewId, priceLibrary.defaultCrewId);
    QCOMPARE(controls.priceLibrary.laborFactors.size(), priceLibrary.laborFactors.size());
    QCOMPARE(controls.priceLibrary.materialTaxPercent, 6.0);
    QVERIFY(PDFTakeoffTemplateManager::validate(controls).isEmpty());

    // Whole library
    const PDFTakeoffTemplate whole = PDFTakeoffTemplateManager::createTemplate("All", QString(), takeoffItems, priceLibrary);
    QVERIFY(whole.takeoffItems == takeoffItems);
    QVERIFY(whole.priceLibrary == priceLibrary);

    // Saved into the directory of the user and listed
    const QString directory = m_temporaryDirectory.filePath("templates");
    const QString fileName = PDFTakeoffTemplateManager::getUserTemplateFileName(controls.name, directory);
    QCOMPARE(QFileInfo(fileName).fileName(), QString("Parking lot controls.pdf4qttemplate"));
    QCOMPARE(QFileInfo(PDFTakeoffTemplateManager::getUserTemplateFileName("Job: A/B? ", directory)).fileName(), QString("Job_ A_B_.pdf4qttemplate"));
    QCOMPARE(QFileInfo(PDFTakeoffTemplateManager::getUserTemplateFileName(" ... ", directory)).fileName(), QString("Template.pdf4qttemplate"));
    QVERIFY(PDFTakeoffTemplate::save(controls, fileName));
    QVERIFY(PDFTakeoffTemplate::save(whole, PDFTakeoffTemplateManager::getUserTemplateFileName("All", directory)));
    QFile junk(QDir(directory).filePath("junk.pdf4qttemplate"));
    QVERIFY(junk.open(QFile::WriteOnly));
    junk.write("{ \"name\": \"no format\" }");
    junk.close();

    const PDFTakeoffTemplates userTemplates = PDFTakeoffTemplateManager::getUserTemplates(directory);
    QCOMPARE(userTemplates.size(), size_t(2));
    QCOMPARE(userTemplates[0].name, QString("All"));
    QCOMPARE(userTemplates[1].name, QString("Parking lot controls"));
    QVERIFY(!userTemplates[1].builtIn);
    QCOMPARE(userTemplates[1].fileName, fileName);
    QVERIFY(userTemplates[1].takeoffItems == controls.takeoffItems);
    QVERIFY(userTemplates[1].priceLibrary == controls.priceLibrary);
    QCOMPARE(userTemplates[1].description, controls.description);

    // Loaded into empty libraries: the controls are priced as before
    PDFTakeoffItemLibrary newItems;
    PDFEstimateLibrary newPrices;
    const PDFTakeoffTemplateApplyResult result = PDFTakeoffTemplateManager::apply(userTemplates[1], newItems, newPrices);
    QCOMPARE(result.addedItems, 4);
    QCOMPARE(result.addedCrews, 1);
    QCOMPARE(newPrices.defaultCrewId, priceLibrary.defaultCrewId);
    QCOMPARE(newPrices.materialTaxPercent, 0.0);     // rates of the template only by the update
    QVERIFY(newItems.folders.contains("Electrical/Power and Controls/Spare"));
}

void TakeoffTemplateTest::templateFiles()
{
    bool ok = true;
    PDFTakeoffTemplate::fromJson("not json", &ok);
    QVERIFY(!ok);
    PDFTakeoffTemplate::fromJson("{ \"takeoffItems\": { \"items\": [] } }", &ok);
    QVERIFY(!ok);
    PDFTakeoffTemplate::load(m_temporaryDirectory.filePath("missing.pdf4qttemplate"), &ok);
    QVERIFY(!ok);

    // A template without prices
    const PDFTakeoffTemplate itemsOnly = PDFTakeoffTemplate::fromJson(R"({ "format": "pdf4qt-takeoff-template", "name": "Items",
        "takeoffItems": { "items": [ { "id": "x", "name": "Pole", "kind": "count" } ] } })", &ok);
    QVERIFY(ok);
    QCOMPARE(itemsOnly.takeoffItems.items.size(), size_t(1));
    QVERIFY(itemsOnly.priceLibrary.isEmpty());

    // Round trip; the name of the file is used, when the template has none
    PDFTakeoffTemplate starter = getStarter();
    starter.name.clear();
    const QString fileName = m_temporaryDirectory.filePath("Copy of Starter.pdf4qttemplate");
    QVERIFY(PDFTakeoffTemplate::save(starter, fileName));
    const PDFTakeoffTemplate loaded = PDFTakeoffTemplate::load(fileName, &ok);
    QVERIFY(ok);
    QCOMPARE(loaded.name, QString("Copy of Starter"));
    QVERIFY(loaded.takeoffItems == starter.takeoffItems);
    QVERIFY(loaded.priceLibrary == starter.priceLibrary);

    // Validation finds broken links
    PDFTakeoffTemplate broken = getStarter();
    std::erase_if(broken.priceLibrary.items, [](const PDFCostItem& item) { return item.id == "starter-item-pole20"; });
    broken.takeoffItems.items.front().assemblyId = "missing";
    broken.takeoffItems.items.back().assemblyId = "starter-assembly-trench";
    broken.priceLibrary.assemblies.back().components.push_back({ "starter-item-w10", 1.0, "Ceil(" });
    const QStringList problems = PDFTakeoffTemplateManager::validate(broken);
    QVERIFY(problems.size() >= 4);
}

void TakeoffTemplateTest::dialogs()
{
    const QString directory = m_temporaryDirectory.filePath("dialog-templates");
    PDFTakeoffItemLibrary takeoffItems;
    PDFEstimateLibrary priceLibrary;
    PDFTakeoffTemplateManager::apply(getStarter(), takeoffItems, priceLibrary);

    // Folders of a new template: a checked folder takes its subfolders
    pdfviewer::PDFSaveTakeoffTemplateDialog saveDialog(takeoffItems, nullptr);
    QTreeWidget* foldersTree = saveDialog.getFoldersTree();
    QCOMPARE(foldersTree->topLevelItemCount(), takeoffItems.getAllFolders().size());
    QVERIFY(saveDialog.getFolders().isEmpty());
    saveDialog.setFolders({ "Site Work" });
    QCOMPARE(saveDialog.getFolders(), QStringList({ "Site Work" }));
    for (int i = 0; i < foldersTree->topLevelItemCount(); ++i)
    {
        QTreeWidgetItem* item = foldersTree->topLevelItem(i);
        if (item->text(0) == "Electrical")
        {
            item->setCheckState(0, Qt::Checked);
        }
    }
    QCOMPARE(saveDialog.getFolders(), QStringList({ "Electrical", "Site Work" }));
    for (int i = 0; i < foldersTree->topLevelItemCount(); ++i)
    {
        QTreeWidgetItem* item = foldersTree->topLevelItem(i);
        if (item->text(0) == "Electrical/Handholes")
        {
            item->setCheckState(0, Qt::Unchecked);
        }
    }
    QCOMPARE(saveDialog.getFolders(), QStringList({ "Electrical/Conduit and Wire", "Electrical/Power and Controls", "Site Work" }));

    // Built-in templates first, then the templates of the user
    PDFTakeoffTemplate controls = PDFTakeoffTemplateManager::createTemplate("Controls", QString(), takeoffItems, priceLibrary, { "Electrical/Power and Controls" });
    QVERIFY(PDFTakeoffTemplate::save(controls, PDFTakeoffTemplateManager::getUserTemplateFileName("Controls", directory)));

    pdfviewer::PDFTakeoffTemplatesDialog dialog(takeoffItems, priceLibrary, directory, nullptr);
    QListWidget* list = dialog.findChild<QListWidget*>("takeoffTemplatesList");
    QTreeWidget* contents = dialog.findChild<QTreeWidget*>("takeoffTemplateContents");
    QPushButton* removeButton = dialog.findChild<QPushButton*>("takeoffTemplateRemoveButton");
    QVERIFY(list && contents && removeButton);
    QCOMPARE(list->count(), 2);
    QVERIFY(dialog.getTemplates()[0].builtIn);
    QVERIFY(list->item(0)->text().contains("built-in"));
    QCOMPARE(list->currentRow(), 0);
    QVERIFY(!removeButton->isEnabled());
    QCOMPARE(contents->topLevelItemCount(), 3);  // Electrical, Site Lighting, Site Work
    QVERIFY(!dialog.removeTemplate(0));

    dialog.setCurrentTemplate(1);
    QVERIFY(removeButton->isEnabled());
    QCOMPARE(contents->topLevelItemCount(), 1);
    dialog.findChild<QCheckBox*>("takeoffTemplateUpdateCheckBox")->setChecked(true);
    dialog.accept();
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QCOMPARE(dialog.getSelectedTemplate().name, QString("Controls"));
    QVERIFY(dialog.isUpdate());

    // Template from another file
    const QString otherFileName = m_temporaryDirectory.filePath("other.pdf4qttemplate");
    QVERIFY(PDFTakeoffTemplate::save(PDFTakeoffTemplateManager::createTemplate("Other", QString(), takeoffItems, priceLibrary, { "Site Work/Bores" }), otherFileName));
    QVERIFY(!dialog.openTemplateFile(m_temporaryDirectory.filePath("missing.pdf4qttemplate")));
    QVERIFY(dialog.openTemplateFile(otherFileName));
    QVERIFY(dialog.openTemplateFile(otherFileName));
    QCOMPARE(list->count(), 3);
    QCOMPARE(list->currentRow(), 2);

    // Removal: an opened file is only taken off the list, a template of the user is deleted
    QVERIFY(dialog.removeTemplate(2));
    QVERIFY(QFile::exists(otherFileName));
    QVERIFY(dialog.removeTemplate(1));
    QVERIFY(PDFTakeoffTemplateManager::getUserTemplates(directory).empty());
    QCOMPARE(list->count(), 1);
}

void TakeoffTemplateTest::widgetLoadsTemplate()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString itemsFileName = directory.filePath("takeoff-items.json");
    const QString pricesFileName = directory.filePath("estimate-library.json");

    pdfviewer::PDFTakeoffItemsWidget widget(nullptr, nullptr, itemsFileName, pricesFileName);
    QCOMPARE(widget.getTemplateDirectory(), directory.filePath("takeoff-templates"));
    QVERIFY(widget.findChild<QAction*>("takeoffTemplatesAction"));
    QVERIFY(widget.findChild<QAction*>("takeoffSaveTemplateAction"));

    const PDFTakeoffTemplate starter = getStarter();
    const PDFTakeoffTemplateApplyResult result = widget.loadTemplate(starter, false);
    QCOMPARE(result.addedItems, int(starter.takeoffItems.items.size()));
    QCOMPARE(widget.getLibrary().items.size(), starter.takeoffItems.items.size());

    // Both libraries are saved
    bool ok = false;
    QCOMPARE(PDFTakeoffItemLibrary::load(itemsFileName, &ok).items.size(), starter.takeoffItems.items.size());
    QVERIFY(ok);
    const PDFEstimateLibrary prices = PDFEstimateLibrary::load(pricesFileName);
    QCOMPARE(prices.assemblies.size(), starter.priceLibrary.assemblies.size());
    QCOMPARE(prices.items.size(), starter.priceLibrary.items.size());

    // The tree shows the folders of the starter library
    QTreeWidget* tree = widget.getTreeWidget();
    QStringList topFolders;
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
    {
        topFolders << tree->topLevelItem(i)->text(0);
    }
    QVERIFY2(topFolders.contains("Site Lighting") && topFolders.contains("Electrical"), qPrintable(topFolders.join(", ")));

    // Loaded again, nothing changes
    QVERIFY(!widget.loadTemplate(starter, false).hasChanges());
    QCOMPARE(widget.getLibrary().items.size(), starter.takeoffItems.items.size());
}

QTEST_MAIN(TakeoffTemplateTest)

#include "tst_takeofftemplatetest.moc"
