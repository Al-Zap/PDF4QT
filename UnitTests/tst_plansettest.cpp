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

#include <QtTest>
#include <QAction>
#include <QDockWidget>
#include <QJsonDocument>
#include <QTreeWidget>
#include <QTabWidget>
#include <QLineEdit>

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
    void addFolderAndEditing();
    void sheetKeys();
    void sheetsOfTheSet();
    void markupsAndTakeoffOfTheSet();
    void findInFiles();
    void replacePlan();
    void titleBlocksAndShxText();
    void panelReadsFiles();
    void panelUsesOpenTabs();
    void panelGoesToSheet();
    void panelFindsInAllFiles();
    void panelReplacesSheetsAcrossFiles();
    void panelExportsAndSaves();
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
    void createWindow();

    QTemporaryDir m_directory;
    QString m_electrical;   ///< E-101, E-102
    QString m_civil;        ///< C-101
    QString m_landscape;    ///< L-1.pdf, one page without a label
    QString m_notes;        ///< notes.pdf, one page without a label
    QString m_extra;        ///< extra.pdf, one page without a label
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
