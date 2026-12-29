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

#include "pdfplanset.h"
#include "pdfmarkupcolumns.h"
#include "pdftypicalmultipliers.h"
#include "pdfbatchprocessor.h"
#include "pdfplansetwidget.h"
#include "pdfeditortabwindow.h"
#include "pdfeditormainwindow.h"
#include "pdfprogramcontroller.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentwriter.h"
#include "pdfdocumentreader.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfredact.h"
#include "pdfexecutionpolicy.h"
#include "pdfestimateworksheetdialog.h"

#include <QtTest>
#include <QAction>
#include <QDockWidget>
#include <QJsonDocument>
#include <QTreeWidget>
#include <QTabWidget>
#include <QLineEdit>

#include <numbers>

/// Tests of the plan sets (PDFPlanSet, PDFPlanSetIndex, PDFPlanSetWidget): several PDF files
/// handled as one set - the set file (relative paths, unknown entries kept), sheets of all
/// files with unique names, sheet number keys, markups and counts of all files, takeoff
/// workbook, search in all files, pairing of the sheets of revisions with the sheets of the
/// set, and the panel of the window with the tabs (files read in the background, content of
/// the open tabs, going to a sheet, Find, Replace Sheets across files, exports).
class PlanSetTest : public QObject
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
    void cleanup();

    void setFileRoundTrip();
    void setFileErrors();
    void mergeChanges();
    void labelAssembliesOfJob();
    void addFolderAndEditing();
    void sheetKeys();
    void sheetsOfTheSet();
    void markupsAndTakeoffOfTheSet();
    void findInFiles();
    void replacePlan();
    void titleBlocksAndShxText();
    void titleBlockNamesCache();
    void panelReadsFiles();
    void panelReadsTitleBlocksLater();
    void panelUsesOpenTabs();
    void panelGoesToSheet();
    void panelKeepsPlace();
    void panelFindsInAllFiles();
    void panelReplacesSheetsAcrossFiles();
    void panelExportsAndSaves();
    void jobOfTheSet();
    void panelJob();
    void panelJobRejectedMarkups();
    void realDocuments();

private:
    struct Page
    {
        QString label;              ///< Page label (sheet number), empty = no label
        QByteArray text;            ///< Text on the page
        QStringList counts;         ///< Fixture types of the count markers on the page
        QByteArray titleBlock;      ///< Sheet number written large in the bottom right corner
        QString shxText;            ///< Text of an invisible AutoCAD SHX annotation
    };

    static pdf::PDFDocument createDocument(const std::vector<Page>& pages);
    static QString writeDocument(const QString& fileName, const std::vector<Page>& pages);
    static void setEntry(pdf::PDFDocumentBuilder& builder, pdf::PDFObjectReference reference, const char* key, pdf::PDFObject value);
    static pdf::PDFPlanSetFileContents readContents(const pdf::PDFPlanSet& set);
    static pdf::PDFObjectReference addCount(pdf::PDFDocumentBuilder& builder, pdf::PDFObjectReference page, QRectF rect, const QString& type);
    static QString writeJobDocument(const QString& fileName, const QString& label, int count, const pdf::PDFTakeoffItem& item,
                                    const pdf::PDFTakeoffPropertyList& firstMarkupInputs, const pdf::PDFEstimateWorksheet& worksheet);
    void createJobFiles();
    void createWindow();

    QTemporaryDir m_directory;
    QString m_electrical;   ///< E-101, E-102
    QString m_civil;        ///< C-101
    QString m_landscape;    ///< L-1.pdf, one page without a label
    QString m_notes;        ///< notes.pdf, one page without a label
    QString m_extra;        ///< extra.pdf, one page without a label
    QString m_job1;         ///< job/E-201, two SL1 poles of the library item, worksheet with a permit
    QString m_job2;         ///< job/E-202, three SL1 poles of an older SL1 (base depth 6 ft, one pole with own depth 10 ft), worksheet with a permit, a lift and an alternate
    pdf::PDFEstimateLibrary m_estimateLibrary;
    pdf::PDFTakeoffItemLibrary m_itemLibrary;
    std::unique_ptr<pdfviewer::PDFEditorTabWindow> m_window;
};

void PlanSetTest::initTestCase()
{
    QVERIFY(m_directory.isValid());

    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("PDF4QT-UnitTests");
    QCoreApplication::setApplicationName("PDF4QT Plan Set Test");
    QSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName()).clear();
    QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).removeRecursively();

    QDir(m_directory.path()).mkpath("set/sub");
    QDir(m_directory.path()).mkpath("revisions");

    m_electrical = writeDocument(m_directory.filePath("set/electrical.pdf"), { { "E-101", "SITE LIGHTING PLAN POLE TYPE A", { "A1", "A1", "B2" } },
                                                                              { "E-102", "PANEL SCHEDULE", { "B2" } } });
    m_civil = writeDocument(m_directory.filePath("set/sub/civil.pdf"), { { "C-101", "GRADING PLAN POLE BASE", { "A1" } } });
    m_landscape = writeDocument(m_directory.filePath("set/L-1.pdf"), { { QString(), "LANDSCAPE PLAN", { } } });
    m_notes = writeDocument(m_directory.filePath("set/notes.pdf"), { { QString(), "GENERAL NOTES", { } } });
    m_extra = writeDocument(m_directory.filePath("set/extra.pdf"), { { QString(), "EXTRA POLE DETAIL", { } } });
    QVERIFY(!m_electrical.isEmpty() && !m_civil.isEmpty() && !m_landscape.isEmpty() && !m_notes.isEmpty() && !m_extra.isEmpty());
}

void PlanSetTest::cleanup()
{
    if (m_window)
    {
        for (int i = 0; i < m_window->getEditorCount(); ++i)
        {
            m_window->getEditor(i)->getProgramController()->closeDocument();
        }
        m_window->getPlanSetWidget()->setPlanSet(pdf::PDFPlanSet());
        m_window->getPlanSetWidget()->waitForBackgroundWork();
        m_window->close();
        m_window.reset();
    }
}

void PlanSetTest::setEntry(pdf::PDFDocumentBuilder& builder, pdf::PDFObjectReference reference, const char* key, pdf::PDFObject value)
{
    pdf::PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem(key);
    factory << value;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(reference, factory.takeObject());
}

pdf::PDFObjectReference PlanSetTest::addCount(pdf::PDFDocumentBuilder& builder, pdf::PDFObjectReference page, QRectF rect, const QString& type)
{
    const pdf::PDFObjectReference marker = builder.createAnnotationCircle(page, rect, 1.0, Qt::yellow, Qt::black, "Alice", QString("Fixture %1").arg(type), type);
    pdf::PDFObjectFactory typeFactory;
    typeFactory << type;
    setEntry(builder, marker, "PDF4QT_FixtureType", typeFactory.takeObject());
    return marker;
}

pdf::PDFDocument PlanSetTest::createDocument(const std::vector<Page>& pages)
{
    pdf::PDFDocumentBuilder builder;

    pdf::PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << pdf::WrapName("Font");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subtype");
    factory << pdf::WrapName("Type1");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("BaseFont");
    factory << pdf::WrapName("Helvetica");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Encoding");
    factory << pdf::WrapName("WinAnsiEncoding");
    factory.endDictionaryItem();
    factory.endDictionary();
    const pdf::PDFObjectReference font = builder.addObject(factory.takeObject());

    bool hasLabels = false;
    for (const Page& page : pages)
    {
        const pdf::PDFObjectReference pageReference = builder.appendPage(QRectF(0, 0, 1224, 792));

        QByteArray content = "BT /F1 24 Tf 100 600 Td (" + page.text + ") Tj ET\n0 0 1 RG 100 100 m 900 500 l S\n";
        if (!page.titleBlock.isEmpty())
        {
            content += "BT /F1 10 Tf 1100 90 Td (SHEET) Tj ET\nBT /F1 36 Tf 1100 40 Td (" + page.titleBlock + ") Tj ET\n";
        }
        pdf::PDFDictionaryBuilder streamDictionary;
        streamDictionary.addEntry(pdf::PDFInplaceOrMemoryString("Length"), pdf::PDFObject::createInteger(content.size()));
        const pdf::PDFObjectReference contentReference = builder.addObject(pdf::PDFObject::createStream(pdf::PDFStream(std::move(streamDictionary), QByteArray(content))));

        factory.beginDictionary();
        factory.beginDictionaryItem("Resources");
        factory.beginDictionary();
        factory.beginDictionaryItem("Font");
        factory.beginDictionary();
        factory.beginDictionaryItem("F1");
        factory << font;
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Contents");
        factory << contentReference;
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(pageReference, factory.takeObject());

        for (int i = 0; i < page.counts.size(); ++i)
        {
            addCount(builder, pageReference, QRectF(300 + 30 * i, 300, 10, 10), page.counts[i]);
        }

        if (!page.shxText.isEmpty())
        {
            builder.createAnnotationSquare(pageReference, QRectF(600, 200, 200, 20), 0.0, QColor(), QColor(), "AutoCAD SHX Text", QString(), page.shxText);
        }

        hasLabels = hasLabels || !page.label.isEmpty();
    }

    if (hasLabels)
    {
        factory.beginDictionary();
        factory.beginDictionaryItem("PageLabels");
        factory.beginDictionary();
        factory.beginDictionaryItem("Nums");
        factory.beginArray();
        for (size_t i = 0; i < pages.size(); ++i)
        {
            factory << pdf::PDFInteger(i);
            factory.beginDictionary();
            factory.beginDictionaryItem("P");
            factory << pages[i].label;
            factory.endDictionaryItem();
            factory.endDictionary();
        }
        factory.endArray();
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(builder.getCatalogReference(), factory.takeObject());
    }

    return builder.build();
}

QString PlanSetTest::writeDocument(const QString& fileName, const std::vector<Page>& pages)
{
    pdf::PDFDocument document = createDocument(pages);
    pdf::PDFDocumentWriter writer(nullptr);
    if (!writer.write(fileName, &document, false))
    {
        return QString();
    }
    return QFileInfo(fileName).canonicalFilePath();
}

pdf::PDFPlanSetFileContents PlanSetTest::readContents(const pdf::PDFPlanSet& set)
{
    pdf::PDFPlanSetFileContents contents;
    for (const pdf::PDFPlanSetFile& file : set.getFiles())
    {
        contents.push_back(pdf::PDFPlanSetIndex::readFile(file.fileName));
    }
    return contents;
}

QString PlanSetTest::writeJobDocument(const QString& fileName, const QString& label, int count, const pdf::PDFTakeoffItem& item,
                                      const pdf::PDFTakeoffPropertyList& firstMarkupInputs, const pdf::PDFEstimateWorksheet& worksheet)
{
    QStringList counts;
    for (int i = 0; i < count; ++i)
    {
        counts << item.name;
    }

    pdf::PDFDocument document = createDocument({ { label, "LIGHTING PLAN", counts } });
    const std::vector<pdf::PDFObjectReference> annotations = document.getCatalog()->getPage(0)->getAnnotations();

    pdf::PDFDocumentBuilder builder(&document);
    if (pdf::PDFTakeoffItems::assignItem(&builder, &document, annotations, item).size() != annotations.size())
    {
        return QString();
    }
    pdf::PDFEstimateWorksheet::store(&builder, worksheet);
    document = builder.build();

    if (!firstMarkupInputs.empty())
    {
        pdf::PDFDocumentBuilder inputBuilder(&document);
        pdf::PDFTakeoffItems::setInputs(&inputBuilder, &document, { annotations.front() }, firstMarkupInputs);
        document = inputBuilder.build();
    }

    pdf::PDFDocumentWriter writer(nullptr);
    if (!writer.write(fileName, &document, false))
    {
        return QString();
    }
    return QFileInfo(fileName).canonicalFilePath();
}

void PlanSetTest::createJobFiles()
{
    if (!m_job1.isEmpty())
    {
        return;
    }

    m_estimateLibrary = pdf::PDFEstimateLibrary::createExample();
    m_itemLibrary = pdf::PDFTakeoffItemLibrary::createExample(&m_estimateLibrary);
    const pdf::PDFTakeoffItem* sl1 = m_itemLibrary.findItemByName("SL1");
    QVERIFY(sl1);

    // The second file was marked up with an older version of the item
    pdf::PDFTakeoffItem oldSl1 = *sl1;
    oldSl1.properties = { { "Base Diameter", "24", "in" }, { "Base Depth", "6", "ft" }, { "Concrete", "= Pi * ([Base Diameter] / 24) ^ 2 * [Base Depth] / 27", "CY" } };

    pdf::PDFEstimateWorksheet worksheet1;
    worksheet1.job.projectName = "Devon Park";
    worksheet1.extraLines.push_back({ "permit", "Electrical permit", pdf::PDFCostCategory::Other, 1.0, "ls", 500.0, QString(), QString(), QString(), QString() });

    pdf::PDFEstimateWorksheet worksheet2;
    worksheet2.job.projectName = "Devon Park Phase 2";
    worksheet2.job.client = "Devon Builders";
    worksheet2.extraLines.push_back({ "permit", "Permit again", pdf::PDFCostCategory::Other, 1.0, "ls", 999.0, QString(), QString(), QString(), QString() });
    worksheet2.extraLines.push_back({ "lift", "Lift rental", pdf::PDFCostCategory::Equipment, 2.0, "day", 300.0, QString(), QString(), QString(), QString() });
    worksheet2.alternates.push_back({ "led", "LED upgrade", false, false });

    QDir(m_directory.path()).mkpath("job");
    m_job1 = writeJobDocument(m_directory.filePath("job/lighting-1.pdf"), "E-201", 2, *sl1, { }, worksheet1);
    m_job2 = writeJobDocument(m_directory.filePath("job/lighting-2.pdf"), "E-202", 3, oldSl1, { { "Base Depth", "10", QString() } }, worksheet2);
    QVERIFY(!m_job1.isEmpty() && !m_job2.isEmpty());
}

void PlanSetTest::jobOfTheSet()
{
    createJobFiles();
    const pdf::PDFTakeoffItem sl1 = *m_itemLibrary.findItemByName("SL1");

    pdf::PDFPlanSet set;
    set.setName("Devon Park");
    set.addFile(m_job1);
    set.addFile(m_job2);
    QVERIFY(set.getJob().isEmpty());

    const pdf::PDFPlanSetFileContents contents = readContents(set);
    QVERIFY(!contents[0].worksheet.isEmpty());
    QVERIFY(!contents[1].worksheet.isEmpty());
    const pdf::PDFPlanSetSheets sheets = pdf::PDFPlanSetIndex::createSheets(set, contents);
    std::vector<int> fileIndices;
    const pdf::PDFMarkupsListItems markups = pdf::PDFPlanSetIndex::collectMarkups(sheets, contents, &fileIndices);
    QCOMPARE(markups.size(), size_t(5));

    auto concreteOf = [](const pdf::PDFMarkupsListItems& items)
    {
        for (const pdf::PDFMarkupsSummaryItem& row : pdf::PDFMarkupsList::summarize(items))
        {
            for (const auto& total : row.propertyTotals)
            {
                if (total.name == "Concrete")
                {
                    return total.total;
                }
            }
        }
        return -1.0;
    };
    const double pole = std::numbers::pi / 27.0; // concrete of a pole base 24 in wide and 1 ft deep (CY)

    // Without a job each file uses its own copy of the item: 2 x 8 ft, 2 x 6 ft, 10 ft
    QVERIFY(qAbs(concreteOf(markups) - pole * (16.0 + 12.0 + 10.0)) < 1e-9);

    // Items of the markups: the library item, if the library has it
    const pdf::PDFTakeoffItemList markupItems = pdf::PDFPlanSetJob::getMarkupItems(markups, &m_itemLibrary);
    QCOMPARE(markupItems.size(), size_t(1));
    QCOMPARE(markupItems.front(), sl1);
    const pdf::PDFTakeoffItemList rawItems = pdf::PDFPlanSetJob::getMarkupItems(markups, nullptr);
    QCOMPARE(rawItems.size(), size_t(1));
    QCOMPARE(rawItems.front().id, sl1.id);
    QCOMPARE(rawItems.front().kind, pdf::PDFTakeoffItemKind::Count);
    QCOMPARE(rawItems.front().getPath(), sl1.getPath());

    // The item of the job wins over the old copy in the second file, own values of a markup stay
    pdf::PDFPlanSetJob job;
    QCOMPARE(job.addItems(markupItems), 1);
    QCOMPARE(job.addItems(markupItems), 0);
    pdf::PDFMarkupsListItems jobMarkups = markups;
    job.apply(jobMarkups);
    for (const pdf::PDFMarkupsListItem& markup : jobMarkups)
    {
        QCOMPARE(markup.takeoffProperties, sl1.properties);
        QCOMPARE(markup.takeoffAssemblyId, sl1.assemblyId);
        QCOMPARE(markup.takeoffItemPath, sl1.getPath());
    }
    QVERIFY(qAbs(concreteOf(jobMarkups) - pole * (4 * 8.0 + 10.0)) < 1e-9);

    // Job value of the base depth for all files of the job
    job.setInputs(sl1.id, { { "base depth", "9", QString() }, { "Base Diameter", "", QString() } });
    QCOMPARE(job.getInputs(sl1.id).size(), size_t(1));
    jobMarkups = markups;
    job.apply(jobMarkups);
    QVERIFY(qAbs(concreteOf(jobMarkups) - pole * (4 * 9.0 + 10.0)) < 1e-9);
    QCOMPARE(job.getJobProperties(sl1.id, sl1.properties)[1].value, QString("9"));

    // One estimate of all files, every line priced by the assembly of the job item
    const pdf::PDFEstimate estimate = pdf::PDFEstimator::calculate(m_estimateLibrary, jobMarkups, true);
    QVERIFY(estimate.total > 0.0);
    QCOMPARE(estimate.unpricedCount, 0);

    // A slope of the job changes the length, the formula column computed from the length follows it
    {
        pdf::PDFMarkupColumn quantity;
        quantity.id = "spools";
        quantity.name = "Spools";
        quantity.type = pdf::PDFMarkupColumnType::Number;
        pdf::PDFMarkupColumn formula;
        formula.id = "price";
        formula.name = "Price";
        formula.type = pdf::PDFMarkupColumnType::Formula;
        formula.formula = "[Length] * [Spools]";

        pdf::PDFMarkupsListItem pipe;
        pipe.kind = pdf::PDFMarkupKind::Length;
        pipe.length = 100.0;
        pipe.planLength = 100.0;
        pipe.lengthUnit = "ft";
        pipe.takeoffItemId = "pipe";
        pipe.takeoffProperties = { { "Slope", "", "%" } };
        pdf::PDFMarkupColumnSet::evaluate(std::make_shared<const pdf::PDFMarkupColumns>(pdf::PDFMarkupColumns{ quantity, formula }), pipe, { { "spools", "2" } });
        QCOMPARE(pipe.columnValues[1].number, 200.0);

        pdf::PDFPlanSetJob slopeJob;
        slopeJob.setInputs("pipe", { { "Slope", "75", QString() } });
        pdf::PDFMarkupsListItems pipes = { pipe };
        slopeJob.apply(pipes);
        QCOMPARE(pipes.front().length, 125.0);
        QCOMPARE(pipes.front().columnValues[0].number, 2.0);
        QCOMPARE(pipes.front().columnValues[1].number, 250.0);
    }

    // Worksheets of the files merged into the worksheet of the job
    job.worksheet = pdf::PDFPlanSetJob::mergeWorksheets({ pdf::PDFEstimateWorksheet(), contents[0].worksheet, contents[1].worksheet });
    QCOMPARE(job.worksheet.extraLines.size(), size_t(2));
    QCOMPARE(job.worksheet.extraLines[0].unitCost, 500.0);
    QCOMPARE(job.worksheet.alternates.size(), size_t(1));
    QCOMPARE(job.worksheet.job.projectName, QString("Devon Park"));
    QCOMPARE(job.worksheet.job.client, QString("Devon Builders"));
    const pdf::PDFWorksheetResult bid = job.worksheet.calculate(estimate);
    QVERIFY(bid.base.cost > estimate.subtotal + 500.0 + 600.0 - 0.01);

    // Nothing the user wrote in one of the files is lost
    {
        pdf::PDFEstimateWorksheet firstWorksheet;
        firstWorksheet.job.projectName = "Devon Park";
        firstWorksheet.job.addenda = "Addendum 1";
        firstWorksheet.job.addendaReviewed = true;
        firstWorksheet.job.exclusions = "Permits\nRock excavation";
        firstWorksheet.materialTaxPercent = 6.0;
        firstWorksheet.notToExceed["Trench"] = 500.0;
        pdf::PDFEstimateWorksheet secondWorksheet;
        secondWorksheet.job.addenda = "Addendum 1\nAddendum 2";
        secondWorksheet.job.openQuestions = "Who supplies the poles?";
        secondWorksheet.job.exclusions = "permits\nBonds";
        secondWorksheet.job.terms = "Net 30.";
        secondWorksheet.job.drawings = "E-201";
        secondWorksheet.materialTaxPercent = 8.0;
        secondWorksheet.overheadProfitPercent = 15.0;
        secondWorksheet.bondPercent = 1.5;
        secondWorksheet.extraMobilizations = 2;
        secondWorksheet.notToExceed["Trench"] = 900.0;
        secondWorksheet.notToExceed["Conduit"] = 700.0;
        const pdf::PDFEstimateWorksheet merged = pdf::PDFPlanSetJob::mergeWorksheets({ firstWorksheet, secondWorksheet });
        QCOMPARE(merged.job.addenda, QString("Addendum 1\nAddendum 2"));
        QVERIFY(!merged.job.addendaReviewed);
        QCOMPARE(merged.job.openQuestions, QString("Who supplies the poles?"));
        QCOMPARE(merged.job.exclusions, QString("Permits\nRock excavation\nBonds"));
        QCOMPARE(merged.job.terms, QString("Net 30."));
        QCOMPARE(merged.job.drawings, QString("E-201"));
        QCOMPARE(merged.materialTaxPercent, 6.0);
        QCOMPARE(merged.overheadProfitPercent, 15.0);
        QCOMPARE(merged.bondPercent, 1.5);
        QCOMPARE(merged.extraMobilizations, 2);
        QCOMPARE(merged.notToExceed.at("Trench"), 500.0);
        QCOMPARE(merged.notToExceed.at("Conduit"), 700.0);
    }

    // Stored in the set file, unknown entries of the job kept
    job.extraData.insert("phases", QJsonArray({ "Rough-in", "Trim" }));
    set.setJob(job);
    QCOMPARE(set.getJob(), job);
    const QString setFileName = m_directory.filePath("job/job." + pdf::PDFPlanSet::getFileSuffix());
    QString errorMessage;
    QVERIFY2(set.save(setFileName, &errorMessage), qPrintable(errorMessage));
    std::optional<pdf::PDFPlanSet> loaded = pdf::PDFPlanSet::load(setFileName, &errorMessage);
    QVERIFY2(loaded, qPrintable(errorMessage));
    QCOMPARE(loaded->getJob(), job);
    QCOMPARE(loaded->getJob().extraData.value("phases").toArray().size(), 2);

    // Removed item takes its job values with it, an empty job removes the entry
    job.removeItem(sl1.id);
    QVERIFY(job.getInputs(sl1.id).empty());
    set.setJob(pdf::PDFPlanSetJob());
    QVERIFY(!set.getExtraData().contains("job"));

    // Library update of the items of the job
    pdf::PDFPlanSetJob oldJob;
    pdf::PDFTakeoffItem oldItem = sl1;
    oldItem.properties.pop_back();
    oldJob.setItem(oldItem);
    QCOMPARE(oldJob.updateItemsFromLibrary(m_itemLibrary), 1);
    QCOMPARE(*oldJob.findItem(sl1.id), sl1);
    QCOMPARE(oldJob.updateItemsFromLibrary(m_itemLibrary), 0);
}

void PlanSetTest::panelJobRejectedMarkups()
{
    createJobFiles();
    const QString estimateLibraryFileName = m_directory.filePath("job/estimate-library.json");
    QVERIFY(pdf::PDFEstimateLibrary::save(m_estimateLibrary, estimateLibraryFileName));

    // Copy of the second file: one of its three markers is rejected, another one is hidden,
    // and the sheet counts twice
    const QString fileName = m_directory.filePath("job/lighting-3.pdf");
    {
        pdf::PDFDocumentReader reader(nullptr, nullptr, true, false);
        const pdf::PDFDocument document = reader.readFromFile(m_job2);
        QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);
        const pdf::PDFMarkupsListItems items = pdf::PDFMarkupsList::collect(&document);
        QCOMPARE(items.size(), size_t(3));
        pdf::PDFDocumentBuilder builder(&document);
        QVERIFY(pdf::PDFMarkupsList::setStatus(&builder, items[1].annotation, pdf::PDFMarkupStatus::Rejected, "Alice").isValid());
        pdf::PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("F");
        factory << pdf::PDFInteger(pdf::PDFAnnotation::Print | pdf::PDFAnnotation::Hidden);
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(items[2].annotation, factory.takeObject());
        pdf::PDFTypicalMultipliers::setSheetMultiplier(&builder, document.getCatalog()->getPage(0)->getPageReference(), 2);
        const pdf::PDFDocument changed = builder.build();
        pdf::PDFDocumentWriter writer(nullptr);
        QVERIFY(writer.write(fileName, &changed, false));
    }

    createWindow();
    pdfviewer::PDFPlanSetWidget* widget = m_window->getPlanSetWidget();
    widget->setEstimatingEnabled(true);
    widget->setEstimateLibraryFileName(estimateLibraryFileName);
    widget->addFiles({ fileName });
    widget->waitForBackgroundWork();
    widget->getTabWidget()->setCurrentIndex(pdfviewer::PDFPlanSetWidget::JobPage);
    QCOMPARE(widget->getMarkups().size(), size_t(3));

    // The quantity of the item is the quantity, which is priced
    QTreeWidget* tree = widget->getJobTree();
    QCOMPARE(tree->topLevelItemCount(), 1);
    QCOMPARE(tree->topLevelItem(0)->text(2), QString("4 ea"));
    const pdf::PDFEstimate estimate = widget->calculateEstimate();
    QCOMPARE(estimate.rejectedCount, 1);
    QVERIFY(!estimate.lines.empty());
    QCOMPARE(estimate.lines.front().takeoffQuantity, 4.0);
}

void PlanSetTest::panelJob()
{
    createJobFiles();
    const pdf::PDFTakeoffItem sl1 = *m_itemLibrary.findItemByName("SL1");
    const QString estimateLibraryFileName = m_directory.filePath("job/estimate-library.json");
    const QString itemLibraryFileName = m_directory.filePath("job/takeoff-items.json");
    QVERIFY(pdf::PDFEstimateLibrary::save(m_estimateLibrary, estimateLibraryFileName));
    QVERIFY(pdf::PDFTakeoffItemLibrary::save(m_itemLibrary, itemLibraryFileName));

    createWindow();
    pdfviewer::PDFPlanSetWidget* widget = m_window->getPlanSetWidget();

    // The panel of the editor leaves the estimate to the estimator, which uses the same panel with the estimating on
    QVERIFY(!widget->isEstimatingEnabled());
    widget->setEstimatingEnabled(true);
    widget->setEstimateLibraryFileName(estimateLibraryFileName);
    widget->setTakeoffItemLibraryFileName(itemLibraryFileName);
    widget->addFiles({ m_job1, m_job2 });
    widget->waitForBackgroundWork();
    widget->getTabWidget()->setCurrentIndex(pdfviewer::PDFPlanSetWidget::JobPage);
    QCOMPARE(widget->getTabWidget()->tabText(pdfviewer::PDFPlanSetWidget::JobPage), QString("Job"));

    // The item of the markups is listed, but it is not in the job yet
    QTreeWidget* tree = widget->getJobTree();
    QCOMPARE(tree->topLevelItemCount(), 1);
    QVERIFY(tree->topLevelItem(0)->font(0).italic());
    QCOMPARE(tree->topLevelItem(0)->text(2), QString("5 ea"));
    QCOMPARE(tree->topLevelItem(0)->text(3), QString("2"));
    QVERIFY(widget->getEstimateLabel()->text().contains("Estimate of 2 file(s)"));
    QVERIFY(!widget->getEstimateLabel()->text().contains("Bid:"));

    QCOMPARE(widget->addSetItemsToJob(), 1);
    QVERIFY(widget->isModified());
    QCOMPARE(tree->topLevelItemCount(), 1);
    QVERIFY(!tree->topLevelItem(0)->font(0).italic());
    QCOMPARE(tree->topLevelItem(0)->data(0, pdfviewer::PDFPlanSetWidget::JobItemIdRole).toString(), sl1.id);

    // Job value shown in the tree and used by the takeoff of the set
    widget->setJobInputs(sl1.id, { { "Base Depth", "9", QString() } });
    QCOMPARE(tree->topLevelItem(0)->text(4), QString("Base Depth = 9"));
    const pdf::PDFMarkupsListItems& markups = widget->getMarkups();
    QVERIFY(std::all_of(markups.cbegin(), markups.cend(), [](const pdf::PDFMarkupsListItem& markup) { return markup.takeoffProperties[1].value == "9"; }));

    // Worksheets of the files become the worksheet of the job, the bid is shown
    QCOMPARE(widget->importFileWorksheets(), 2);
    QVERIFY(widget->getEstimateLabel()->text().contains("Bid:"));
    const pdf::PDFWorksheetResult bid = widget->calculateBid();
    QVERIFY(bid.total > widget->calculateEstimate().subtotal);

    // Worksheet dialog of the job: a line added there is stored in the set
    {
        std::unique_ptr<pdfviewer::PDFEstimateWorksheetDialog> dialog(widget->createWorksheetDialog());

        // The exports are offered next to the job, not in the directory of the program
        QCOMPARE(QFileInfo(dialog->getDefaultExportFileName(" Bid.xlsx")).absolutePath(), QFileInfo(widget->getPlanSet().getFiles().front().fileName).absolutePath());
        QVERIFY(dialog->getDefaultExportFileName(" Bid.xlsx").endsWith(" Bid.xlsx"));
        QCOMPARE(dialog->getWorksheet(), widget->getJob().worksheet);
        pdf::PDFWorksheetExtraLine line;
        line.description = "Mobilization";
        line.quantity = 1.0;
        line.unit = "ls";
        line.unitCost = 1200.0;
        dialog->addExtraLine(line);
        pdf::PDFPlanSetJob job = widget->getJob();
        job.worksheet = dialog->getWorksheet();
        widget->setJob(job);
    }
    QCOMPARE(widget->getJob().worksheet.extraLines.size(), size_t(3));
    QVERIFY(qAbs(widget->calculateBid().base.cost - bid.base.cost - 1200.0) < 0.01);

    // Bid workbook and proposal of the job
    QString errorMessage;
    const QString xlsx = m_directory.filePath("job/bid.xlsx");
    const QString proposal = m_directory.filePath("job/proposal.pdf");
    QVERIFY2(widget->exportBidXlsx(xlsx, &errorMessage), qPrintable(errorMessage));
    QVERIFY(!widget->exportProposal(proposal, &errorMessage));    // example prices are placeholders
    QVERIFY(errorMessage.contains("placeholder"));
    QVERIFY2(widget->exportProposal(proposal, &errorMessage, true), qPrintable(errorMessage));
    QVERIFY(QFileInfo(xlsx).size() > 0);
    QVERIFY(QFileInfo(proposal).size() > 0);

    // Saved and opened again
    const pdf::PDFPlanSetJob job = widget->getJob();
    const QString setFileName = m_directory.filePath("job/panel-job." + pdf::PDFPlanSet::getFileSuffix());
    QVERIFY2(widget->savePlanSet(setFileName, &errorMessage), qPrintable(errorMessage));
    widget->setPlanSet(pdf::PDFPlanSet());
    widget->waitForBackgroundWork();
    QCOMPARE(tree->topLevelItemCount(), 0);
    QVERIFY(widget->openPlanSet(setFileName));
    widget->waitForBackgroundWork();
    QCOMPARE(widget->getJob(), job);
    QCOMPARE(tree->topLevelItem(0)->text(4), QString("Base Depth = 9"));

    // Removed from the job - the markups keep their own copies
    tree->setCurrentItem(tree->topLevelItem(0));
    widget->removeJobItem(sl1.id);
    QVERIFY(tree->topLevelItem(0)->font(0).italic());
    QVERIFY(widget->getJob().items.empty());
    widget->setEstimatingEnabled(false);
}

void PlanSetTest::createWindow()
{
    m_window = std::make_unique<pdfviewer::PDFEditorTabWindow>();
    m_window->resize(1400, 900);
    m_window->show();
    QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
}

void PlanSetTest::setFileRoundTrip()
{
    pdf::PDFPlanSet set;
    set.setName("Millersville");
    QVERIFY(set.addFile(m_electrical, "Electrical", "plans"));
    QVERIFY(set.addFile(m_civil));
    QVERIFY(!set.addFile(m_electrical));
    QVERIFY(!set.addFile(QDir(m_directory.path()).filePath("set/./electrical.pdf")));

    // Entries of a later job (estimate, items) are kept
    QJsonObject extra;
    extra.insert("job", QJsonObject({ { "estimate", QJsonArray({ 1, 2, 3 }) } }));
    set.setExtraData(extra);

    const QString setFileName = m_directory.filePath("set/job." + pdf::PDFPlanSet::getFileSuffix());
    QString errorMessage;
    QVERIFY2(set.save(setFileName, &errorMessage), qPrintable(errorMessage));

    // Paths are relative to the set file
    QFile file(setFileName);
    QVERIFY(file.open(QFile::ReadOnly));
    const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
    file.close();
    QCOMPARE(object.value("format").toString(), pdf::PDFPlanSet::getFormatName());
    const QJsonArray files = object.value("files").toArray();
    QCOMPARE(files.size(), 2);
    QCOMPARE(files[0].toObject().value("path").toString(), QString("electrical.pdf"));
    QCOMPARE(files[1].toObject().value("path").toString(), QString("sub/civil.pdf"));
    QCOMPARE(files[0].toObject().value("label").toString(), QString("Electrical"));
    QVERIFY(object.contains("job"));

    std::optional<pdf::PDFPlanSet> loaded = pdf::PDFPlanSet::load(setFileName, &errorMessage);
    QVERIFY2(loaded, qPrintable(errorMessage));
    QCOMPARE(loaded->getName(), QString("Millersville"));
    QCOMPARE(loaded->getFiles(), set.getFiles());
    QCOMPARE(loaded->getExtraData(), extra);
    QCOMPARE(loaded->getDisplayName(), QString("Millersville"));
    QCOMPARE(pdf::PDFPlanSet::getFileDisplayName(loaded->getFiles()[0]), QString("Electrical"));
    QCOMPARE(pdf::PDFPlanSet::getFileDisplayName(loaded->getFiles()[1]), QString("civil.pdf"));

    // The folder of the set is copied: relative paths win
    QTemporaryDir copy;
    QVERIFY(copy.isValid());
    QDir(copy.path()).mkpath("sub");
    QVERIFY(QFile::copy(setFileName, copy.filePath("job.pdf4qtset")));
    QVERIFY(QFile::copy(m_electrical, copy.filePath("electrical.pdf")));
    QVERIFY(QFile::copy(m_civil, copy.filePath("sub/civil.pdf")));
    loaded = pdf::PDFPlanSet::load(copy.filePath("job.pdf4qtset"), &errorMessage);
    QVERIFY(loaded);
    QVERIFY(pdf::PDFPlanSet::isSameFile(loaded->getFiles()[0].fileName, copy.filePath("electrical.pdf")));
    QVERIFY(pdf::PDFPlanSet::isSameFile(loaded->getFiles()[1].fileName, copy.filePath("sub/civil.pdf")));

    // The set file is moved alone: absolute paths are used
    QTemporaryDir other;
    QVERIFY(other.isValid());
    QVERIFY(QFile::copy(setFileName, other.filePath("moved.pdf4qtset")));
    loaded = pdf::PDFPlanSet::load(other.filePath("moved.pdf4qtset"), &errorMessage);
    QVERIFY(loaded);
    QCOMPARE(loaded->getFileCount(), size_t(2));
    QVERIFY(pdf::PDFPlanSet::isSameFile(loaded->getFiles()[0].fileName, m_electrical));
    QCOMPARE(loaded->getDisplayName(), QString("Millersville"));

    pdf::PDFPlanSet unnamed;
    QCOMPARE(unnamed.getDisplayName(), QString("Plan Set"));

    // A job is named by its first PDF until it is saved, also in its proposal
    pdf::PDFPlanSet single;
    single.addFile(m_electrical);
    QCOMPARE(single.getDisplayName(), QFileInfo(m_electrical).completeBaseName());
    single.addFile(m_civil);
    QCOMPARE(single.getDisplayName(), QFileInfo(m_electrical).completeBaseName());

    unnamed.setFileName(other.filePath("Lot B.pdf4qtset"));
    QCOMPARE(unnamed.getDisplayName(), QString("Lot B"));
}

void PlanSetTest::setFileErrors()
{
    QString errorMessage;
    QVERIFY(!pdf::PDFPlanSet::load(m_directory.filePath("missing.pdf4qtset"), &errorMessage));
    QVERIFY(!errorMessage.isEmpty());

    const QString damaged = m_directory.filePath("damaged.pdf4qtset");
    QFile file(damaged);
    QVERIFY(file.open(QFile::WriteOnly));
    file.write("{ not json");
    file.close();
    errorMessage.clear();
    QVERIFY(!pdf::PDFPlanSet::load(damaged, &errorMessage));
    QVERIFY(!errorMessage.isEmpty());

    errorMessage.clear();
    QVERIFY(!pdf::PDFPlanSet::fromJson(QJsonObject({ { "format", "Something else" } }), m_directory.path(), &errorMessage));
    QVERIFY(!errorMessage.isEmpty());

    errorMessage.clear();
    QVERIFY(!pdf::PDFPlanSet::fromJson(QJsonObject({ { "format", pdf::PDFPlanSet::getFormatName() }, { "version", 99 } }), m_directory.path(), &errorMessage));
    QVERIFY(!errorMessage.isEmpty());

    // Missing files are kept in the set (they can come back), the content reports them
    std::optional<pdf::PDFPlanSet> set = pdf::PDFPlanSet::fromJson(QJsonObject({ { "format", pdf::PDFPlanSet::getFormatName() },
                                                                                 { "files", QJsonArray({ QJsonObject({ { "path", "gone.pdf" } }) }) } }),
                                                                   m_directory.path(), &errorMessage);
    QVERIFY(set);
    QCOMPARE(set->getFileCount(), size_t(1));
    const pdf::PDFPlanSetFileContent content = pdf::PDFPlanSetIndex::readFile(set->getFiles()[0].fileName);
    QVERIFY(!content.isValid());

    // Not a PDF file
    const pdf::PDFPlanSetFileContent damagedContent = pdf::PDFPlanSetIndex::readFile(damaged);
    QVERIFY(!damagedContent.isValid());
}

void PlanSetTest::mergeChanges()
{
    auto createItem = [](const QString& id, const QString& name)
    {
        pdf::PDFTakeoffItem item;
        item.id = id;
        item.name = name;
        return item;
    };

    pdf::PDFPlanSet base;
    base.setName("Job");
    base.addFile("/plans/a.pdf");
    base.addFile("/plans/b.pdf");
    pdf::PDFPlanSetJob job;
    job.items = { createItem("1", "Pole"), createItem("2", "Trench") };
    base.setJob(job);

    // Nothing changed, one side changed
    QVERIFY(pdf::PDFPlanSet::merge(base, base, base) == base);
    pdf::PDFPlanSet editor = base;
    editor.addFile("/plans/addendum.pdf");
    QVERIFY(pdf::PDFPlanSet::merge(base, base, editor) == editor);
    QVERIFY(pdf::PDFPlanSet::merge(base, editor, base) == editor);

    // The editor added a file and removed another one, renamed an item and added one
    editor.removeFile(editor.indexOf("/plans/b.pdf"));
    job.items = { createItem("1", "Pole 20"), createItem("2", "Trench"), createItem("3", "Conduit") };
    job.inputs["1"] = { };
    editor.setJob(job);

    // ... the estimator wrote the worksheet, removed an item and added another file
    pdf::PDFPlanSet estimator = base;
    estimator.addFile("/plans/photometric.pdf");
    pdf::PDFPlanSetJob estimatorJob;
    estimatorJob.items = { createItem("1", "Pole") };
    estimatorJob.worksheet.job.projectName = "Devon Park";
    estimator.setJob(estimatorJob);

    for (const bool isEstimatorOwn : { false, true })
    {
        const pdf::PDFPlanSet merged = pdf::PDFPlanSet::merge(base, isEstimatorOwn ? estimator : editor, isEstimatorOwn ? editor : estimator);
        QCOMPARE(merged.getFileCount(), size_t(3));
        QVERIFY(merged.indexOf("/plans/a.pdf") >= 0);
        QVERIFY(merged.indexOf("/plans/addendum.pdf") >= 0);
        QVERIFY(merged.indexOf("/plans/photometric.pdf") >= 0);
        const pdf::PDFPlanSetJob mergedJob = merged.getJob();
        QCOMPARE(mergedJob.worksheet.job.projectName, QString("Devon Park"));
        QCOMPARE(mergedJob.items.size(), size_t(2));
        QVERIFY(mergedJob.findItem("1") && mergedJob.findItem("1")->name == "Pole 20");
        QVERIFY(!mergedJob.findItem("2"));
        QVERIFY(mergedJob.findItem("3"));
    }

    // Both changed the same item, this program wins
    pdf::PDFPlanSet other = base;
    pdf::PDFPlanSetJob otherJob = base.getJob();
    otherJob.items[0].name = "Pole 30";
    other.setJob(otherJob);
    QCOMPARE(pdf::PDFPlanSet::merge(base, editor, other).getJob().findItem("1")->name, QString("Pole 20"));
}

void PlanSetTest::labelAssembliesOfJob()
{
    using Basis = pdf::PDFAssemblyBasis;
    auto createAssembly = [](const QString& id, const QString& name, Basis basis, const QStringList& aliases)
    {
        pdf::PDFAssembly assembly;
        assembly.id = id;
        assembly.name = name;
        assembly.basis = basis;
        assembly.aliases = aliases;
        return assembly;
    };
    pdf::PDFEstimateLibrary library;
    library.assemblies = { createAssembly("pole", "Pole Light", Basis::Count, { "SL1", "A" }),
                           createAssembly("wall", "Wall Pack", Basis::Count, { }),
                           createAssembly("wire", "Wire", Basis::Length, { "sl1" }),
                           createAssembly("named", "B", Basis::Count, { }) };

    // The label of the job goes to another assembly of the basis, other bases and labels are kept
    pdf::PDFPlanSetJob job;
    QVERIFY(job.isEmpty());
    job.setLabelAssembly(" SL1 ", Basis::Count, "wall");
    job.setLabelAssembly("", Basis::Count, "wall");
    job.setLabelAssembly("SL1", Basis::Column, "wall");
    QCOMPARE(job.labelAssemblies.size(), size_t(1));
    QVERIFY(!job.isEmpty());
    pdf::PDFEstimateLibrary jobLibrary = library;
    job.applyLabelAssemblies(jobLibrary);
    QCOMPARE(jobLibrary.findAssembly("pole")->aliases, QStringList({ "A" }));
    QVERIFY(jobLibrary.findAssembly("wall")->hasAlias("SL1"));
    QVERIFY(jobLibrary.findAssembly("wire")->hasAlias("SL1"));

    // No price, a removed assembly, an assembly of another basis, a label which is the name of an assembly
    job = pdf::PDFPlanSetJob();
    job.setLabelAssembly("SL1", Basis::Count, QString());
    job.setLabelAssembly("A", Basis::Count, "removed");
    job.setLabelAssembly("SL1", Basis::Length, "wall");
    job.setLabelAssembly("B", Basis::Count, "wall");
    jobLibrary = library;
    job.applyLabelAssemblies(jobLibrary);
    QCOMPARE(jobLibrary.findAssembly("pole")->aliases, QStringList({ "A" }));
    QVERIFY(jobLibrary.findAssembly("wall")->aliases.isEmpty());
    QVERIFY(jobLibrary.findAssembly("wire")->hasAlias("SL1"));
    QCOMPARE(jobLibrary.findAssembliesByName("B").size(), size_t(1));

    // Written and read back
    pdf::PDFPlanSet base;
    base.addFile("/plans/a.pdf");
    base.setJob(job);
    QVERIFY(base.getJob() == job);
    QVERIFY(base.getJob().extraData.isEmpty());

    // Answers of two programs are merged by the label
    pdf::PDFPlanSet own = base;
    pdf::PDFPlanSetJob ownJob = job;
    ownJob.setLabelAssembly("A", Basis::Count, "wall");
    own.setJob(ownJob);
    pdf::PDFPlanSet other = base;
    pdf::PDFPlanSetJob otherJob = job;
    otherJob.setLabelAssembly("C", Basis::Count, "pole");
    otherJob.labelAssemblies.erase(std::make_pair(QString("b"), Basis::Count));
    other.setJob(otherJob);
    const pdf::PDFPlanSetJob merged = pdf::PDFPlanSet::merge(base, own, other).getJob();
    QCOMPARE(merged.labelAssemblies.size(), size_t(4));
    QCOMPARE(merged.labelAssemblies.at(std::make_pair(QString("a"), Basis::Count)), QString("wall"));
    QCOMPARE(merged.labelAssemblies.at(std::make_pair(QString("c"), Basis::Count)), QString("pole"));
    QVERIFY(!merged.labelAssemblies.count(std::make_pair(QString("b"), Basis::Count)));

    // A row of a takeoff item linked to its assembly is not asked, also when the label is an alias
    pdf::PDFMarkupsListItem markup;
    markup.kind = pdf::PDFMarkupKind::Count;
    markup.subject = "A";
    pdf::PDFEstimateLine line;
    line.takeoffLabel = "A";
    line.kind = pdf::PDFMarkupKind::Count;
    line.assemblyId = "pole";
    line.itemId = "item";
    line.priced = true;
    pdf::PDFEstimate estimate;
    estimate.lines = { line, line };
    estimate.lines.back().itemId = "other";
    const pdf::PDFPlanSetJob newJob;
    QCOMPARE(newJob.getUnconfirmedPrices(estimate, library, { markup }).size(), size_t(1));
    markup.takeoffAssemblyId = "pole";
    QVERIFY(newJob.getUnconfirmedPrices(estimate, library, { markup }).empty());
    markup.takeoffAssemblyId.clear();
    markup.status = pdf::PDFMarkupStatus::Rejected;
    QVERIFY(newJob.getUnconfirmedPrices(estimate, library, { markup }).empty());
}

void PlanSetTest::addFolderAndEditing()
{
    pdf::PDFPlanSet set;
    QCOMPARE(set.addFolder(m_directory.filePath("set"), true), 5);
    QCOMPARE(set.addFolder(m_directory.filePath("set"), true), 0);

    // Natural order of the paths
    QStringList names;
    for (const pdf::PDFPlanSetFile& file : set.getFiles())
    {
        names << QFileInfo(file.fileName).fileName();
    }
    QVERIFY(names.contains("civil.pdf"));
    QCOMPARE(names.size(), 5);
    QVERIFY(names.indexOf("electrical.pdf") < names.indexOf("notes.pdf"));
    QVERIFY(names.indexOf("L-1.pdf") < names.indexOf("notes.pdf"));

    const int civilIndex = set.indexOf(m_civil);
    QVERIFY(civilIndex >= 0);
    set.moveFile(civilIndex, 0);
    QCOMPARE(set.indexOf(m_civil), 0);
    set.setFileLabel(0, "  Civil  ");
    QCOMPARE(set.getFiles()[0].label, QString("Civil"));
    set.removeFile(0);
    QCOMPARE(set.indexOf(m_civil), -1);
    QCOMPARE(set.getFileCount(), size_t(4));
    set.removeFile(100);
    set.moveFile(0, 100);
    QCOMPARE(set.getFileCount(), size_t(4));
    QVERIFY(set.getFile(100) == nullptr);
}

void PlanSetTest::sheetKeys()
{
    QCOMPARE(pdf::PDFPlanSetIndex::getSheetKey("E-101 SITE LIGHTING PLAN"), QString("E101"));
    QCOMPARE(pdf::PDFPlanSetIndex::getSheetKey("e-101"), QString("E101"));
    QCOMPARE(pdf::PDFPlanSetIndex::getSheetKey("E1.01"), pdf::PDFPlanSetIndex::getSheetKey("E-1.01"));
    QCOMPARE(pdf::PDFPlanSetIndex::getSheetKey("LT-1"), QString("LT1"));
    QCOMPARE(pdf::PDFPlanSetIndex::getSheetKey("E-01"), pdf::PDFPlanSetIndex::getSheetKey("E-1"));
    QCOMPARE(pdf::PDFPlanSetIndex::getSheetKey("[1] Light LT-1"), QString("LT1"));
    QVERIFY(pdf::PDFPlanSetIndex::getSheetKey("Page 3").isEmpty());
    QVERIFY(pdf::PDFPlanSetIndex::getSheetKey("Layout1").isEmpty());
    QVERIFY(pdf::PDFPlanSetIndex::getSheetKey("GENERAL NOTES").isEmpty());
    QVERIFY(pdf::PDFPlanSetIndex::getSheetKey(QString()).isEmpty());
    QVERIFY(pdf::PDFPlanSetIndex::getSheetKey("E-101") != pdf::PDFPlanSetIndex::getSheetKey("E-102"));
}

void PlanSetTest::sheetsOfTheSet()
{
    pdf::PDFPlanSet set;
    set.addFile(m_electrical);
    set.addFile(m_civil);
    set.addFile(m_landscape);
    set.addFile(m_notes);
    set.addFile(m_extra);

    const pdf::PDFPlanSetFileContents contents = readContents(set);
    for (const pdf::PDFPlanSetFileContent& content : contents)
    {
        QVERIFY2(content.isValid(), qPrintable(content.errorMessage));
        QVERIFY(content.lastModified.isValid());
    }

    const pdf::PDFPlanSetSheets sheets = pdf::PDFPlanSetIndex::createSheets(set, contents);
    QCOMPARE(sheets.size(), size_t(6));

    QCOMPARE(sheets[0].name, QString("E-101"));
    QCOMPARE(sheets[0].key, QString("E101"));
    QCOMPARE(sheets[1].name, QString("E-102"));
    QCOMPARE(sheets[1].pageIndex, pdf::PDFInteger(1));
    QCOMPARE(sheets[2].name, QString("C-101"));
    QCOMPARE(sheets[2].fileIndex, 1);

    // One PDF for each sheet: the file name is the sheet number
    QCOMPARE(sheets[3].name, QString("L-1"));
    QCOMPARE(sheets[3].key, QString("L1"));

    // A file with one page without a sheet number is named by the file
    QCOMPARE(sheets[4].name, QString("notes"));
    QCOMPARE(sheets[5].name, QString("extra"));
    QVERIFY(sheets[4].key.isEmpty());

    for (const pdf::PDFPlanSetSheet& sheet : sheets)
    {
        QVERIFY(!sheet.duplicateKey);
    }
    QCOMPARE(pdf::PDFPlanSetIndex::findSheet(sheets, 1, 0), 2);
    QCOMPARE(pdf::PDFPlanSetIndex::findSheet(sheets, 1, 5), -1);

    // The same sheet number in two files
    pdf::PDFPlanSet duplicateSet = set;
    const QString copy = m_directory.filePath("electrical copy.pdf");
    QFile::remove(copy);
    QVERIFY(QFile::copy(m_electrical, copy));
    duplicateSet.addFile(copy, "Old electrical");
    const pdf::PDFPlanSetSheets duplicateSheets = pdf::PDFPlanSetIndex::createSheets(duplicateSet, readContents(duplicateSet));
    QCOMPARE(duplicateSheets.size(), size_t(8));
    QVERIFY(duplicateSheets[0].duplicateKey);
    QCOMPARE(duplicateSheets[0].name, QString("electrical / E-101"));
    QCOMPARE(duplicateSheets[6].name, QString("Old electrical / E-101"));
    QVERIFY(!duplicateSheets[2].duplicateKey);

    // A file, which can't be read, has no sheets
    pdf::PDFPlanSetFileContents brokenContents = contents;
    brokenContents[0].errorMessage = "Broken";
    QCOMPARE(pdf::PDFPlanSetIndex::createSheets(set, brokenContents).size(), size_t(4));
}

void PlanSetTest::markupsAndTakeoffOfTheSet()
{
    pdf::PDFPlanSet set;
    set.setName("Test Set");
    set.addFile(m_electrical);
    set.addFile(m_civil);
    set.addFile(m_notes);
    set.addFile(m_extra);

    const pdf::PDFPlanSetFileContents contents = readContents(set);
    const pdf::PDFPlanSetSheets sheets = pdf::PDFPlanSetIndex::createSheets(set, contents);
    std::vector<int> fileIndices;
    const pdf::PDFMarkupsListItems items = pdf::PDFPlanSetIndex::collectMarkups(sheets, contents, &fileIndices);

    QCOMPARE(items.size(), size_t(5));
    QCOMPARE(fileIndices.size(), items.size());
    QCOMPARE(fileIndices[4], 1);
    QCOMPARE(items[0].sheet, QString("E-101"));
    QCOMPARE(items[3].sheet, QString("E-102"));
    QCOMPARE(items[4].sheet, QString("C-101"));
    QCOMPARE(items[4].kind, pdf::PDFMarkupKind::Count);

    // Counts of the whole set
    const pdf::PDFMarkupsSummaryItems summary = pdf::PDFMarkupsList::summarize(items);
    QCOMPARE(summary.size(), size_t(2));
    QCOMPARE(summary[0].label, QString("A1"));
    QCOMPARE(summary[0].count, 3);
    QCOMPARE(summary[1].label, QString("B2"));
    QCOMPARE(summary[1].count, 2);

    // Workbook: one column / tab for each sheet of the set
    const pdf::PDFXlsxWorkbook workbook = pdf::PDFMarkupsList::createTakeoffWorkbook(items, set.getDisplayName());
    const QString fileName = m_directory.filePath("takeoff.xlsx");
    QString errorMessage;
    QVERIFY2(workbook.writeFile(fileName, false, &errorMessage), qPrintable(errorMessage));
    QVERIFY(QFileInfo(fileName).size() > 0);

    // E-101 and C-101 are the first pages of their files. They are two sheets
    // of the workbook, the markups of C-101 are not counted on E-101.
    {
        const std::vector<pdf::PDFXlsxWorkbook::Sheet>& workbookSheets = workbook.getSheets();
        QStringList workbookSheetNames;
        for (const pdf::PDFXlsxWorkbook::Sheet& sheet : workbookSheets)
        {
            workbookSheetNames << sheet.name;
        }
        QCOMPARE(workbookSheetNames, QStringList({ "Takeoff Summary", "All Markups", "E-101", "E-102", "C-101" }));

        const std::vector<pdf::PDFXlsxWorkbook::Row>& summaryRows = workbookSheets.front().rows;
        QCOMPARE(summaryRows.size(), size_t(5));
        const pdf::PDFXlsxWorkbook::Row& header = summaryRows[2];
        QCOMPARE(header.size(), size_t(9));
        QCOMPARE(header[4].text, QString("E-101"));
        QCOMPARE(header[5].text, QString("E-102"));
        QCOMPARE(header[6].text, QString("C-101"));
        QCOMPARE(header[7].text, QString("Total"));

        double total = 0.0;
        for (int column = 4; column <= 6; ++column)
        {
            double columnTotal = 0.0;
            for (size_t row = 3; row < summaryRows.size(); ++row)
            {
                const pdf::PDFXlsxWorkbook::Cell& cell = summaryRows[row][size_t(column)];
                if (cell.type == pdf::PDFXlsxWorkbook::Cell::Type::Formula)
                {
                    // The formula counts the markups of the sheet of that name
                    QVERIFY2(cell.text.startsWith("COUNTIFS(") && cell.text.contains(QString("\"=%1\"").arg(header[size_t(column)].text)), qPrintable(cell.text));
                    columnTotal += cell.value;
                }
            }

            const QString sheetName = header[size_t(column)].text;
            QCOMPARE(columnTotal, double(std::count_if(items.cbegin(), items.cend(), [&sheetName](const pdf::PDFMarkupsListItem& item) { return item.sheet == sheetName; })));
            total += columnTotal;
        }
        QCOMPARE(total, 5.0);
        QCOMPARE(summaryRows[3][7].value + summaryRows[4][7].value, 5.0);

        // The tab of C-101 lists its one markup
        QCOMPARE(workbookSheets[4].rows.back()[0].text, QString("C-101"));
    }

    const std::vector<QStringList> table = pdf::PDFMarkupsList::createTable(items);
    QCOMPARE(table.size(), items.size() + 1);
    QCOMPARE(table[5][0], QString("C-101"));
}

void PlanSetTest::findInFiles()
{
    pdf::PDFRedactSearch::Settings settings;
    settings.text = "POLE";
    settings.wholeWords = true;
    QString errorMessage;
    const QRegularExpression expression = pdf::PDFRedactSearch::createExpression(settings, &errorMessage);
    QVERIFY(pdf::PDFRedactSearch::isValidExpression(expression));

    pdf::PDFDocumentPointer electrical = pdf::PDFPlanSetIndex::readDocument(m_electrical, &errorMessage);
    QVERIFY(electrical);
    const pdf::PDFPlanSetFindResults results = pdf::PDFPlanSetIndex::find(electrical.data(), 3, expression);
    QCOMPARE(results.size(), size_t(1));
    QCOMPARE(results[0].fileIndex, 3);
    QCOMPARE(results[0].pageIndex, pdf::PDFInteger(0));
    QVERIFY(results[0].context.contains("POLE"));
    QVERIFY(results[0].rectangle.isValid());
    QVERIFY(results[0].rectangle.top() > 550 && results[0].rectangle.bottom() < 650);

    pdf::PDFDocumentPointer notes = pdf::PDFPlanSetIndex::readDocument(m_notes, &errorMessage);
    QVERIFY(notes);
    QVERIFY(pdf::PDFPlanSetIndex::find(notes.data(), 0, expression).empty());
    QVERIFY(pdf::PDFPlanSetIndex::find(nullptr, 0, expression).empty());
    QVERIFY(pdf::PDFPlanSetIndex::find(notes.data(), 0, QRegularExpression()).empty());
}

void PlanSetTest::replacePlan()
{
    pdf::PDFPlanSet set;
    set.addFile(m_electrical);
    set.addFile(m_civil);
    set.addFile(m_landscape);
    set.addFile(m_notes);
    const pdf::PDFPlanSetFileContents contents = readContents(set);

    // Revision with the same file name: page by page
    pdf::PDFPlanSetReplacePlan plan = pdf::PDFPlanSetIndex::createReplacePlan(set, contents, m_directory.filePath("revisions/electrical.pdf"), { "E-102", "E-101", "E-103" });
    QCOMPARE(plan.files.size(), size_t(1));
    QCOMPARE(plan.files[0].fileIndex, 0);
    QCOMPARE(plan.files[0].pairs.size(), size_t(2));
    QCOMPARE(plan.files[0].pairs[0].pageIndex, pdf::PDFInteger(0));
    QCOMPARE(plan.files[0].pairs[0].revisionPageIndex, pdf::PDFInteger(1));
    QCOMPARE(plan.files[0].pairs[1].revisionPageIndex, pdf::PDFInteger(0));
    QCOMPARE(plan.unmatchedPages, std::vector<pdf::PDFInteger>({ 2 }));
    QCOMPARE(plan.unmatchedNames, QStringList({ "E-103" }));

    // Revision of several disciplines: sheet numbers across the files
    plan = pdf::PDFPlanSetIndex::createReplacePlan(set, contents, m_directory.filePath("revisions/addendum 2.pdf"), { "C-101", "X-9", "e-102", "L-1", "Page 5" });
    QCOMPARE(plan.getPairCount(), 3);
    QCOMPARE(plan.files.size(), size_t(3));
    QCOMPARE(plan.files[0].fileIndex, 0);
    QCOMPARE(plan.files[0].pairs[0].pageIndex, pdf::PDFInteger(1));
    QCOMPARE(plan.files[0].pairs[0].revisionPageIndex, pdf::PDFInteger(2));
    QCOMPARE(plan.files[1].fileIndex, 1);
    QCOMPARE(plan.files[1].pairs[0].revisionPageIndex, pdf::PDFInteger(0));
    QCOMPARE(plan.files[2].fileIndex, 2);
    QCOMPARE(plan.files[2].pairs[0].revisionPageIndex, pdf::PDFInteger(3));
    QCOMPARE(plan.unmatchedPages, std::vector<pdf::PDFInteger>({ 1, 4 }));

    // One PDF for each sheet: the sheet number of the file name
    plan = pdf::PDFPlanSetIndex::createReplacePlan(set, contents, m_directory.filePath("revisions/E-102 rev 2.pdf"), { "Page 1" });
    QCOMPARE(plan.getPairCount(), 1);
    QCOMPARE(plan.files[0].fileIndex, 0);
    QCOMPARE(plan.files[0].pairs[0].pageIndex, pdf::PDFInteger(1));

    // A sheet number found twice in the set is not paired
    pdf::PDFPlanSet duplicateSet = set;
    const QString copy = m_directory.filePath("electrical second.pdf");
    QFile::remove(copy);
    QVERIFY(QFile::copy(m_electrical, copy));
    duplicateSet.addFile(copy);
    plan = pdf::PDFPlanSetIndex::createReplacePlan(duplicateSet, readContents(duplicateSet), m_directory.filePath("revisions/sheet.pdf"), { "E-101", "C-101" });
    QCOMPARE(plan.getPairCount(), 1);
    QCOMPARE(plan.files[0].fileIndex, 1);
    QCOMPARE(plan.unmatchedNames, QStringList({ "E-101" }));

    // A file of the set is not its own revision
    plan = pdf::PDFPlanSetIndex::createReplacePlan(set, contents, m_electrical, { "E-101", "E-102" });
    QCOMPARE(plan.getPairCount(), 0);
}

void PlanSetTest::titleBlocksAndShxText()
{
    const QString fileName = writeDocument(m_directory.filePath("unlabeled.pdf"), { { QString(), "SITE LIGHTING PLAN", { "A1" }, "E-201", "POLE BASE DETAIL" },
                                                                                  { QString(), "DETAILS", { }, "E-202", QString() } });
    QVERIFY(!fileName.isEmpty());

    // Sheet numbers of the title blocks, when the pages have no labels
    const pdf::PDFPlanSetFileContent content = pdf::PDFPlanSetIndex::readFile(fileName);
    QVERIFY(content.isValid());
    QCOMPARE(content.sheetNames.size(), 2);
    QVERIFY2(content.sheetNames[0].startsWith("E-201"), qPrintable(content.sheetNames[0]));
    QVERIFY2(content.sheetNames[1].startsWith("E-202"), qPrintable(content.sheetNames[1]));

    // The open document is read quickly, without the title blocks
    pdf::PDFDocumentPointer document = pdf::PDFPlanSetIndex::readDocument(fileName, nullptr);
    QVERIFY(document);
    const pdf::PDFPlanSetFileContent quickContent = pdf::PDFPlanSetIndex::readContent(document.data(), false);
    QCOMPARE(quickContent.sheetNames[0], QString("Page 1"));

    // AutoCAD SHX text is not a markup, but it is found
    QCOMPARE(content.markups.size(), size_t(1));
    QCOMPARE(content.markups[0].kind, pdf::PDFMarkupKind::Count);

    pdf::PDFRedactSearch::Settings settings;
    settings.text = "base detail";
    QString errorMessage;
    const QRegularExpression expression = pdf::PDFRedactSearch::createExpression(settings, &errorMessage);
    const pdf::PDFPlanSetFindResults results = pdf::PDFPlanSetIndex::find(document.data(), 0, expression);
    QCOMPARE(results.size(), size_t(1));
    QCOMPARE(results[0].pageIndex, pdf::PDFInteger(0));
    QCOMPARE(results[0].context, QString("POLE BASE DETAIL"));
    QCOMPARE(results[0].rectangle, QRectF(600, 200, 200, 20));

    // Revisions pair with the sheet numbers of the title blocks
    pdf::PDFPlanSet set;
    set.addFile(fileName);
    const pdf::PDFPlanSetReplacePlan plan = pdf::PDFPlanSetIndex::createReplacePlan(set, { content }, m_directory.filePath("revisions/new.pdf"), { "E-202" });
    QCOMPARE(plan.getPairCount(), 1);
    QCOMPARE(plan.files[0].pairs[0].pageIndex, pdf::PDFInteger(1));
}

void PlanSetTest::titleBlockNamesCache()
{
    const QString fileName = writeDocument(m_directory.filePath("unlabeled-cache.pdf"), { { QString(), "SITE LIGHTING PLAN", { "A1" }, "E-301", "POLE BASE DETAIL" },
                                                                                        { QString(), "DETAILS", { }, "E-302", QString() } });
    QVERIFY(!fileName.isEmpty());

    // Quick reading: the takeoff is complete, the title blocks are pending
    pdf::PDFPlanSetSheetNameCache cache;
    pdf::PDFDocumentPointer document;
    const pdf::PDFPlanSetFileContent quickContent = pdf::PDFPlanSetIndex::readFileQuickly(fileName, &cache, &document);
    QVERIFY(quickContent.isValid());
    QVERIFY(quickContent.titleBlockNamesPending);
    QVERIFY(!quickContent.drawingKey.isEmpty());
    QVERIFY(quickContent.lastModified.isValid());
    QCOMPARE(quickContent.markups.size(), size_t(1));
    QCOMPARE(quickContent.sheetNames[0], QString("Page 1"));
    QVERIFY(document);

    // Cancelled reading of the title blocks gives no names
    pdf::PDFBatchCancelToken cancel;
    cancel.cancel();
    QVERIFY(pdf::PDFPlanSetIndex::findTitleBlockNames(document.data(), &cancel).isEmpty());

    const QStringList titleBlockNames = pdf::PDFPlanSetIndex::findTitleBlockNames(document.data());
    QCOMPARE(titleBlockNames.size(), 2);
    QVERIFY2(titleBlockNames[0].startsWith("E-301"), qPrintable(titleBlockNames[0]));
    QVERIFY2(titleBlockNames[1].startsWith("E-302"), qPrintable(titleBlockNames[1]));

    // The key of the drawings: the same for the same file and for new markups, another one for other drawings or labels
    const QStringList labels = pdf::PDFMarkupsList::getSheetNames(document.data());
    const QByteArray key = pdf::PDFPlanSetIndex::getDrawingKey(document.data(), labels);
    QCOMPARE(key, quickContent.drawingKey);
    QVERIFY(key != pdf::PDFPlanSetIndex::getDrawingKey(document.data(), { "E-1", "E-2" }));

    pdf::PDFDocumentBuilder builder(document.data());
    const pdf::PDFObjectReference page = document->getCatalog()->getPage(0)->getPageReference();
    builder.createAnnotationSquare(page, QRectF(50, 50, 60, 40), 1.0, Qt::yellow, Qt::black, "Title", "Subject", "Contents");
    const pdf::PDFDocument annotated = builder.build();
    QCOMPARE(pdf::PDFPlanSetIndex::getDrawingKey(&annotated, labels), key);

    const QString otherFileName = writeDocument(m_directory.filePath("unlabeled-other.pdf"), { { QString(), "SITE LIGHTING PLAN", { "A1" }, "E-301", "POLE BASE DETAIL" },
                                                                                             { QString(), "DETAILS", { }, "E-303", QString() } });
    pdf::PDFDocumentPointer otherDocument = pdf::PDFPlanSetIndex::readDocument(otherFileName, nullptr);
    QVERIFY(otherDocument);
    QVERIFY(pdf::PDFPlanSetIndex::getDrawingKey(otherDocument.data(), labels) != key);

    // Names of the cache are used by the quick reading
    cache.insert(key, titleBlockNames);
    QVERIFY(cache.find(key).has_value());
    QVERIFY(!cache.find(QByteArray("unknown")).has_value());

    const QString cacheFileName = m_directory.filePath("cache/sheet-names.json");
    QVERIFY(cache.save(cacheFileName));
    pdf::PDFPlanSetSheetNameCache loadedCache;
    loadedCache.load(cacheFileName);
    QCOMPARE(loadedCache.getCount(), 1);
    QCOMPARE(*loadedCache.find(key), titleBlockNames);

    pdf::PDFDocumentPointer noDocument;
    const pdf::PDFPlanSetFileContent cachedContent = pdf::PDFPlanSetIndex::readFileQuickly(fileName, &loadedCache, &noDocument);
    QVERIFY(!cachedContent.titleBlockNamesPending);
    QVERIFY(!noDocument);
    QCOMPARE(cachedContent.sheetNames, pdf::PDFPlanSetIndex::readFile(fileName).sheetNames);

    // A damaged file is an empty cache, the oldest entries are removed
    QFile damaged(m_directory.filePath("cache/damaged.json"));
    QVERIFY(damaged.open(QFile::WriteOnly));
    damaged.write("{ not json");
    damaged.close();
    loadedCache.load(damaged.fileName());
    QCOMPARE(loadedCache.getCount(), 0);

    for (int i = 0; i < pdf::PDFPlanSetSheetNameCache::MAXIMUM_ENTRIES + 5; ++i)
    {
        loadedCache.insert(QByteArray::number(i), { QString::number(i) });
    }
    QCOMPARE(loadedCache.getCount(), pdf::PDFPlanSetSheetNameCache::MAXIMUM_ENTRIES);
    QVERIFY(!loadedCache.find(QByteArray::number(0)).has_value());
    QVERIFY(loadedCache.find(QByteArray::number(pdf::PDFPlanSetSheetNameCache::MAXIMUM_ENTRIES + 4)).has_value());
}

void PlanSetTest::panelReadsFiles()
{
    createWindow();
    pdfviewer::PDFPlanSetWidget* widget = m_window->getPlanSetWidget();
    QVERIFY(widget);
    QVERIFY(!m_window->isPlanSetVisible());

    // The ribbon action of the tab shows the panel
    QAction* action = m_window->getCurrentEditor()->getPlanSetAction();
    QVERIFY(action);
    QVERIFY(action->isEnabled());
    action->trigger();
    QVERIFY(m_window->isPlanSetVisible());
    QVERIFY(action->isChecked());

    QCOMPARE(widget->addFiles({ m_electrical, m_civil, m_landscape }), 3);
    QCOMPARE(widget->addFiles({ m_electrical }), 0);
    QVERIFY(widget->isModified());
    widget->waitForBackgroundWork();

    QCOMPARE(widget->getSheets().size(), size_t(4));
    QCOMPARE(widget->getMarkups().size(), size_t(5));

    QTreeWidget* sheetsTree = widget->findChild<QTreeWidget*>("planSetSheetsTree");
    QVERIFY(sheetsTree);
    QCOMPARE(sheetsTree->topLevelItemCount(), 3);
    QCOMPARE(sheetsTree->topLevelItem(0)->childCount(), 2);
    QCOMPARE(sheetsTree->topLevelItem(0)->child(0)->text(0), QString("E-101"));
    QCOMPARE(sheetsTree->topLevelItem(0)->child(0)->text(1), QString("3"));

    // Counts of the set: A1 (3), B2 (2) and the total
    QTreeWidget* countsTree = widget->findChild<QTreeWidget*>("planSetCountsTree");
    QVERIFY(countsTree);
    QCOMPARE(countsTree->topLevelItemCount(), 3);
    QCOMPARE(countsTree->topLevelItem(0)->text(0), QString("A1"));
    QCOMPARE(countsTree->topLevelItem(0)->text(1), QString("3"));
    QCOMPARE(countsTree->topLevelItem(0)->childCount(), 2);
    QCOMPARE(countsTree->topLevelItem(2)->text(1), QString("5"));

    QTreeWidget* takeoffTree = widget->findChild<QTreeWidget*>("planSetTakeoffTree");
    QVERIFY(takeoffTree);
    QCOMPARE(takeoffTree->topLevelItemCount(), 2);

    QTreeWidget* markupsTree = widget->findChild<QTreeWidget*>("planSetMarkupsTree");
    QVERIFY(markupsTree);
    QCOMPARE(markupsTree->topLevelItemCount(), 5);
    QLineEdit* filter = widget->findChild<QLineEdit*>("planSetMarkupsFilter");
    QVERIFY(filter);
    filter->setText("C-101");
    QCOMPARE(markupsTree->topLevelItemCount(), 1);
    filter->clear();

    // An unchanged file is not read again, a changed file is
    const QDateTime electricalRead = widget->getContents()[0].lastModified;
    widget->refresh();
    QVERIFY(!widget->isRefreshing());
    QCOMPARE(widget->getContents()[0].lastModified, electricalRead);

    // The hidden panel is shown again by the action
    action->trigger();
    QVERIFY(!m_window->isPlanSetVisible());
    QVERIFY(!action->isChecked());
}

void PlanSetTest::panelReadsTitleBlocksLater()
{
    const QString fileName = writeDocument(m_directory.filePath("unlabeled-panel.pdf"), { { QString(), "SITE LIGHTING PLAN", { "A1", "A1" }, "E-401", "POLE BASE DETAIL" },
                                                                                        { QString(), "DETAILS", { }, "E-402", QString() } });
    QVERIFY(!fileName.isEmpty());
    QFile::remove(pdf::PDFPlanSetSheetNameCache::getDefaultFileName());

    createWindow();
    pdfviewer::PDFPlanSetWidget* widget = m_window->getPlanSetWidget();
    QCOMPARE(widget->addFiles({ fileName }), 1);

    // The takeoff is shown, the sheet numbers of the title blocks follow
    QTRY_COMPARE_WITH_TIMEOUT(widget->getMarkups().size(), size_t(2), 20000);
    widget->waitForBackgroundWork();
    QVERIFY(!widget->isReadingTitleBlocks());
    QCOMPARE(widget->getContents().size(), size_t(1));
    QVERIFY(!widget->getContents()[0].titleBlockNamesPending);
    QVERIFY2(widget->getSheets()[0].name.startsWith("E-401"), qPrintable(widget->getSheets()[0].name));
    QVERIFY2(widget->getSheets()[1].name.startsWith("E-402"), qPrintable(widget->getSheets()[1].name));

    // The names are remembered in the cache shared by the programs
    pdf::PDFPlanSetSheetNameCache cache;
    cache.load(pdf::PDFPlanSetSheetNameCache::getDefaultFileName());
    QVERIFY(cache.find(widget->getContents()[0].drawingKey).has_value());

    // The file saved again (by the editor) is read without reading the title blocks again
    QFile file(fileName);
    QVERIFY(file.open(QFile::ReadWrite));
    QVERIFY(file.setFileTime(QDateTime::currentDateTime().addSecs(10), QFileDevice::FileModificationTime));
    file.close();
    widget->refresh();
    QTRY_VERIFY_WITH_TIMEOUT(!widget->isRefreshing(), 20000);
    QVERIFY(!widget->isReadingTitleBlocks());
    QVERIFY(!widget->getContents()[0].titleBlockNamesPending);
    QVERIFY2(widget->getSheets()[0].name.startsWith("E-401"), qPrintable(widget->getSheets()[0].name));
}

void PlanSetTest::panelUsesOpenTabs()
{
    createWindow();
    pdfviewer::PDFPlanSetWidget* widget = m_window->getPlanSetWidget();
    widget->addFiles({ m_electrical, m_civil });
    widget->waitForBackgroundWork();
    QCOMPARE(widget->getMarkups().size(), size_t(5));

    // A count added in the tab is in the set at once (without saving)
    m_window->openDocument(m_civil);
    QTRY_VERIFY_WITH_TIMEOUT(m_window->findEditorOfFile(m_civil) != nullptr, 10000);
    pdfviewer::PDFEditorMainWindow* editor = m_window->findEditorOfFile(m_civil);
    widget->waitForBackgroundWork();
    QVERIFY(widget->getContents()[1].fromOpenDocument);

    pdf::PDFDocument* document = editor->getProgramController()->getDocument();
    pdf::PDFDocumentModifier modifier(document);
    addCount(*modifier.getBuilder(), document->getCatalog()->getPage(0)->getPageReference(), QRectF(500, 500, 10, 10), "C3");
    modifier.markAnnotationsChanged();
    QVERIFY(modifier.finalize());
    editor->getProgramController()->onDocumentModified(pdf::PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));

    QTRY_COMPARE_WITH_TIMEOUT(widget->getMarkups().size(), size_t(6), 10000);
    widget->waitForBackgroundWork();
    QCOMPARE(widget->getMarkups().back().getLabel(), QString("C3"));

    // The tab is closed without saving: the file is read again
    editor->getProgramController()->closeDocument();
    widget->refresh();
    widget->waitForBackgroundWork();
    QCOMPARE(widget->getMarkups().size(), size_t(5));
    QVERIFY(!widget->getContents()[1].fromOpenDocument);
}

void PlanSetTest::panelKeepsPlace()
{
    createWindow();
    pdfviewer::PDFPlanSetWidget* widget = m_window->getPlanSetWidget();
    widget->addFiles({ m_civil, m_electrical });
    widget->waitForBackgroundWork();
    QTreeWidget* tree = widget->findChild<QTreeWidget*>("planSetSheetsTree");
    QVERIFY(tree);
    QCOMPARE(tree->topLevelItemCount(), 2);

    // The selection and the closed files stay after the set is read again
    tree->topLevelItem(0)->setExpanded(false);
    tree->topLevelItem(1)->setExpanded(true);
    tree->setCurrentItem(tree->topLevelItem(1)->child(0));
    const QString sheet = tree->currentItem()->text(0);
    widget->refresh();
    widget->waitForBackgroundWork();
    QVERIFY(tree->currentItem());
    QCOMPARE(tree->currentItem()->text(0), sheet);
    QCOMPARE(tree->selectedItems().size(), 1);
    QVERIFY(!tree->topLevelItem(0)->isExpanded());
    QVERIFY(tree->topLevelItem(1)->isExpanded());

    // Added files can be undone in the editor too
    QVERIFY(widget->canUndo());
    widget->undo();
    widget->waitForBackgroundWork();
    QVERIFY(widget->getPlanSet().isEmpty());
    widget->redo();
    widget->waitForBackgroundWork();
    QCOMPARE(widget->getPlanSet().getFileCount(), size_t(2));
}

void PlanSetTest::panelGoesToSheet()
{
    createWindow();
    pdfviewer::PDFPlanSetWidget* widget = m_window->getPlanSetWidget();
    widget->addFiles({ m_civil, m_electrical });
    widget->waitForBackgroundWork();

    // The sheet E-102 is the second page of the second file
    widget->goTo(1, 1);
    QTRY_VERIFY_WITH_TIMEOUT(m_window->findEditorOfFile(m_electrical) != nullptr, 10000);
    pdfviewer::PDFEditorMainWindow* editor = m_window->findEditorOfFile(m_electrical);
    QCOMPARE(m_window->getCurrentEditor(), editor);
    QTRY_VERIFY_WITH_TIMEOUT(!editor->getProgramController()->getPdfWidget()->getDrawWidget()->getCurrentPages().empty() &&
                             editor->getProgramController()->getPdfWidget()->getDrawWidget()->getCurrentPages().front() == 1, 10000);

    // A second file opens in another tab, the first tab is kept
    widget->goTo(0, 0);
    QTRY_VERIFY_WITH_TIMEOUT(m_window->findEditorOfFile(m_civil) != nullptr, 10000);
    QCOMPARE(m_window->getEditorCount(), 2);
    QCOMPARE(m_window->getCurrentEditor(), m_window->findEditorOfFile(m_civil));

    // Going to an open file only switches the tab
    widget->goTo(1, 0);
    QCOMPARE(m_window->getCurrentEditor(), editor);
    QTRY_VERIFY_WITH_TIMEOUT(editor->getProgramController()->getPdfWidget()->getDrawWidget()->getCurrentPages().front() == 0, 10000);
    QCOMPARE(m_window->getEditorCount(), 2);

    // A sheet of the tree is activated by the user
    QTreeWidget* sheetsTree = widget->findChild<QTreeWidget*>("planSetSheetsTree");
    QTreeWidgetItem* sheet = sheetsTree->topLevelItem(1)->child(1);
    QCOMPARE(sheet->text(0), QString("E-102"));
    Q_EMIT sheetsTree->itemActivated(sheet, 0);
    QTRY_VERIFY_WITH_TIMEOUT(editor->getProgramController()->getPdfWidget()->getDrawWidget()->getCurrentPages().front() == 1, 10000);

    // Invalid indices do nothing
    widget->goTo(10, 0);
    QCOMPARE(m_window->getEditorCount(), 2);
}

void PlanSetTest::panelFindsInAllFiles()
{
    createWindow();
    pdfviewer::PDFPlanSetWidget* widget = m_window->getPlanSetWidget();
    widget->addFiles({ m_electrical, m_civil, m_notes, m_extra });
    widget->waitForBackgroundWork();

    // One of the files is open in a tab
    m_window->openDocument(m_extra);
    QTRY_VERIFY_WITH_TIMEOUT(m_window->findEditorOfFile(m_extra) != nullptr, 10000);

    QSignalSpy spy(widget, &pdfviewer::PDFPlanSetWidget::findFinished);
    widget->find("pole", false, true);
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 30000);
    widget->waitForBackgroundWork();

    const pdf::PDFPlanSetFindResults& results = widget->getFindResults();
    QCOMPARE(results.size(), size_t(3));
    QCOMPARE(results[0].fileIndex, 0);
    QCOMPARE(results[1].fileIndex, 1);
    QCOMPARE(results[2].fileIndex, 3);

    QTreeWidget* findTree = widget->findChild<QTreeWidget*>("planSetFindTree");
    QCOMPARE(findTree->topLevelItemCount(), 3);
    QCOMPARE(findTree->topLevelItem(0)->text(0), QString("E-101"));
    QCOMPARE(findTree->topLevelItem(1)->text(0), QString("C-101"));
    QCOMPARE(findTree->topLevelItem(2)->text(0), QString("extra"));
    QCOMPARE(widget->getTabWidget()->currentIndex(), int(pdfviewer::PDFPlanSetWidget::FindPage));

    // Case sensitive search finds nothing
    widget->find("pole", true, true);
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 2, 30000);
    widget->waitForBackgroundWork();
    QVERIFY(widget->getFindResults().empty());

    // Empty text
    widget->find(QString(), false, false);
    QCOMPARE(spy.count(), 3);
    QVERIFY(!widget->isFinding());

    // The result is shown in its file
    widget->find("GRADING", false, false);
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 4, 30000);
    widget->waitForBackgroundWork();
    QCOMPARE(widget->getFindResults().size(), size_t(1));
    Q_EMIT findTree->itemActivated(findTree->topLevelItem(0), 0);
    QTRY_VERIFY_WITH_TIMEOUT(m_window->findEditorOfFile(m_civil) != nullptr, 10000);
}

void PlanSetTest::panelReplacesSheetsAcrossFiles()
{
    // Work on copies, the files of the other tests are not changed
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString electrical = writeDocument(directory.filePath("electrical.pdf"), { { "E-101", "SITE LIGHTING PLAN", { "A1" } },
                                                                                   { "E-102", "PANEL SCHEDULE", { "B2", "B2" } } });
    const QString civil = writeDocument(directory.filePath("civil.pdf"), { { "C-101", "GRADING PLAN", { } } });
    QDir(directory.path()).mkpath("rev");
    const QString revision = writeDocument(directory.filePath("rev/addendum.pdf"), { { "E-102", "PANEL SCHEDULE REVISED", { } },
                                                                                   { "X-1", "UNRELATED", { } } });
    QVERIFY(!electrical.isEmpty() && !civil.isEmpty() && !revision.isEmpty());

    createWindow();
    pdfviewer::PDFPlanSetWidget* widget = m_window->getPlanSetWidget();
    widget->addFiles({ electrical, civil });
    widget->waitForBackgroundWork();

    const std::vector<pdf::PDFPlanSetReplacePlan> plans = widget->replaceSheets({ revision, electrical }, false);
    QCOMPARE(plans.size(), size_t(2));
    QCOMPARE(plans[0].getPairCount(), 1);
    QCOMPARE(plans[0].unmatchedNames, QStringList({ "X-1" }));
    QCOMPARE(plans[1].getPairCount(), 0);

    // The file is opened in a tab and changed there, the user saves it
    QTRY_VERIFY_WITH_TIMEOUT(m_window->findEditorOfFile(electrical) != nullptr, 10000);
    pdfviewer::PDFEditorMainWindow* editor = m_window->findEditorOfFile(electrical);
    QTRY_VERIFY_WITH_TIMEOUT(editor->getProgramController()->isDocumentModified(), 30000);

    // The new drawing is on the sheet, the counts stay
    pdf::PDFRedactSearch::Settings settings;
    settings.text = "REVISED";
    QString errorMessage;
    const QRegularExpression expression = pdf::PDFRedactSearch::createExpression(settings, &errorMessage);
    const pdf::PDFPlanSetFindResults results = pdf::PDFPlanSetIndex::find(editor->getProgramController()->getDocument(), 0, expression);
    QCOMPARE(results.size(), size_t(1));
    QCOMPARE(results[0].pageIndex, pdf::PDFInteger(1));

    widget->refresh();
    widget->waitForBackgroundWork();
    QCOMPARE(widget->getMarkups().size(), size_t(3));
    QCOMPARE(widget->getMarkups()[1].sheet, QString("E-102"));

    // The file on the disk is not changed
    const pdf::PDFPlanSetFileContent content = pdf::PDFPlanSetIndex::readFile(electrical);
    QVERIFY(content.isValid());
    pdf::PDFDocumentPointer original = pdf::PDFPlanSetIndex::readDocument(electrical, &errorMessage);
    QVERIFY(pdf::PDFPlanSetIndex::find(original.data(), 0, expression).empty());
    QVERIFY(m_window->findEditorOfFile(civil) == nullptr);
}

void PlanSetTest::panelExportsAndSaves()
{
    createWindow();
    pdfviewer::PDFPlanSetWidget* widget = m_window->getPlanSetWidget();
    widget->addFiles({ m_electrical, m_civil });
    widget->waitForBackgroundWork();

    QString errorMessage;
    const QString xlsx = m_directory.filePath("set takeoff.xlsx");
    QVERIFY2(widget->exportTakeoffXlsx(xlsx, &errorMessage), qPrintable(errorMessage));
    QVERIFY(QFileInfo(xlsx).size() > 0);

    const QString csv = m_directory.filePath("set markups.csv");
    QVERIFY2(widget->exportMarkupsCsv(csv, &errorMessage), qPrintable(errorMessage));
    QFile csvFile(csv);
    QVERIFY(csvFile.open(QFile::ReadOnly));
    const QString csvText = QString::fromUtf8(csvFile.readAll());
    QVERIFY(csvText.contains("C-101"));
    QVERIFY(csvText.contains("E-102"));
    csvFile.close();

    // Saved and opened again by the window (as a dropped or opened file)
    const QString setFileName = m_directory.filePath("panel." + pdf::PDFPlanSet::getFileSuffix());
    QVERIFY2(widget->savePlanSet(setFileName, &errorMessage), qPrintable(errorMessage));
    QVERIFY(!widget->isModified());
    QVERIFY(widget->askToSaveChanges());

    widget->setPlanSet(pdf::PDFPlanSet());
    widget->waitForBackgroundWork();
    QVERIFY(widget->getSheets().empty());

    m_window->openDocument(setFileName);
    QVERIFY(m_window->isPlanSetVisible());
    widget->waitForBackgroundWork();
    QCOMPARE(widget->getPlanSet().getFileCount(), size_t(2));
    QCOMPARE(widget->getSheets().size(), size_t(3));
    QCOMPARE(m_window->getEditorCount(), 1);
    QVERIFY(m_window->getCurrentEditor()->getProgramController()->getDocument() == nullptr);

    QDockWidget* dock = m_window->findChild<QDockWidget*>("planSetDock");
    QVERIFY(dock);
    QVERIFY(dock->windowTitle().contains("panel"));
}

void PlanSetTest::realDocuments()
{
    const QString folder = qEnvironmentVariable("PDF4QT_PLAN_SET_TEST_FOLDER");
    if (folder.isEmpty())
    {
        QSKIP("PDF4QT_PLAN_SET_TEST_FOLDER is not set");
    }

    pdf::PDFExecutionPolicy::setStrategy(pdf::PDFExecutionPolicy::Strategy::PageMultithreaded);

    createWindow();
    m_window->resize(1700, 1000);
    m_window->setPlanSetVisible(true);
    pdfviewer::PDFPlanSetWidget* widget = m_window->getPlanSetWidget();

    QElapsedTimer timer;
    timer.start();
    widget->addFolder(folder);
    widget->waitForBackgroundWork();
    qInfo().noquote() << QString("%1 files, %2 sheets, %3 markups read in %4 ms").arg(widget->getPlanSet().getFileCount()).arg(widget->getSheets().size()).arg(widget->getMarkups().size()).arg(timer.elapsed());

    for (size_t i = 0; i < widget->getContents().size(); ++i)
    {
        if (!widget->getContents()[i].isValid())
        {
            qInfo().noquote() << QFileInfo(widget->getPlanSet().getFiles()[i].fileName).fileName() << widget->getContents()[i].errorMessage;
        }
    }
    for (const pdf::PDFPlanSetSheet& sheet : widget->getSheets())
    {
        qInfo().noquote() << sheet.fileIndex << sheet.pageIndex << sheet.name << sheet.key << (sheet.duplicateKey ? "duplicate" : "");
    }

    const QString findText = qEnvironmentVariable("PDF4QT_PLAN_SET_TEST_FIND", "POLE");
    timer.restart();
    widget->find(findText, false, true);
    widget->waitForBackgroundWork();
    qInfo().noquote() << QString("'%1' found %2 times in %3 ms").arg(findText).arg(widget->getFindResults().size()).arg(timer.elapsed());

    // The first sheet of the second file is shown
    if (widget->getPlanSet().getFileCount() > 1)
    {
        widget->goTo(1, 0);
        QTRY_VERIFY_WITH_TIMEOUT(m_window->findEditorOfFile(widget->getPlanSet().getFiles()[1].fileName) != nullptr, 60000);
        QTest::qWait(3000);
    }

    const QString screenshot = qEnvironmentVariable("PDF4QT_PLAN_SET_TEST_SCREENSHOT");
    if (!screenshot.isEmpty())
    {
        const QStringList pages = { "sheets", "markups", "counts", "takeoff", "find" };
        for (int i = 0; i < pages.size(); ++i)
        {
            widget->getTabWidget()->setCurrentIndex(i);
            QTest::qWait(500);
            m_window->grab().save(QString(screenshot).arg(pages[i]));
        }
    }
}

QTEST_MAIN(PlanSetTest)

#include "tst_plansettest.moc"
