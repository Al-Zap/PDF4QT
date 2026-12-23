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

#include "pdflinkedworkbook.h"
#include "pdfxlsxwriter.h"
#include "pdfdocxexporter.h"
#include "pdfmarkupslist.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdflinkedworkbookdialog.h"
#include "pdfeditormainwindow.h"
#include "pdfprogramcontroller.h"
#include "pdfribbon.h"

#include <QtTest>
#include <QClipboard>
#include <QDomDocument>
#include <QCheckBox>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>

using namespace pdf;

class LinkedWorkbookTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void sanitizeDefinedName();
    void takeoffNames();
    void definedNamesUpdated();
    void linkRoundTrip();
    void writeKeepsUserSheets();
    void dialog();
    void editorUpdatesOnSave();

private:
    struct TestDocument
    {
        PDFDocument document;
        PDFObjectReference page;
        PDFObjectReference page2;
        PDFObjectReference trench;
    };

    static TestDocument createTestDocument();
    static PDFObjectReference addFixture(PDFDocumentBuilder& builder, PDFObjectReference page, QRectF rect, const QString& type);
    static void setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value);
    static PDFObject createMeasure(PDFReal factor);
    static PDFDocument writeAndRead(const PDFDocument& document);
    static std::map<QString, QByteArray> readFiles(const QByteArray& data);
    static QByteArray readFile(const QString& fileName);

    /// Returns the defined names of the workbook part (name -> text)
    static std::map<QString, QString> getDefinedNames(const QByteArray& workbookXml, std::map<QString, QString>* comments = nullptr);

    QTemporaryDir m_temporaryDirectory;
};

void LinkedWorkbookTest::initTestCase()
{
    QCoreApplication::setOrganizationName("PDF4QT-Tests");
    QCoreApplication::setApplicationName("LinkedWorkbook");
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_temporaryDirectory.path());
    QStandardPaths::setTestModeEnabled(true);
    QSettings().clear();
}

void LinkedWorkbookTest::setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value)
{
    const PDFDictionary* dictionary = builder.getStorage()->getDictionaryFromObject(builder.getObjectByReference(reference));
    PDFDictionaryBuilder dictionaryBuilder(*dictionary);
    dictionaryBuilder.setEntry(PDFInplaceOrMemoryString(key), std::move(value));
    builder.setObject(reference, PDFObject::createDictionary(std::move(dictionaryBuilder)));
}

PDFObject LinkedWorkbookTest::createMeasure(PDFReal factor)
{
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << WrapName("Measure");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subtype");
    factory << WrapName("RL");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("R");
    factory << QString("1 in = 10 ft");
    factory.endDictionaryItem();
    for (const char* key : { "X", "D", "A" })
    {
        factory.beginDictionaryItem(key);
        factory.beginArray();
        factory.beginDictionary();
        factory.beginDictionaryItem("Type");
        factory << WrapName("NumberFormat");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("U");
        factory << QString(qstrcmp(key, "A") == 0 ? "sq ft" : "ft");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("C");
        factory << (qstrcmp(key, "A") == 0 ? factor * factor : factor);
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endArray();
        factory.endDictionaryItem();
    }
    factory.endDictionary();
    return factory.takeObject();
}

PDFObjectReference LinkedWorkbookTest::addFixture(PDFDocumentBuilder& builder, PDFObjectReference page, QRectF rect, const QString& type)
{
    const PDFObjectReference marker = builder.createAnnotationCircle(page, rect, 1.0, Qt::yellow, Qt::black, "Alice", QString("Fixture %1").arg(type), type);
    PDFObjectFactory typeFactory;
    typeFactory << type;
    setEntry(builder, marker, "PDF4QT_FixtureType", typeFactory.takeObject());
    builder.updateAnnotationAppearanceStreams(marker);
    return marker;
}

LinkedWorkbookTest::TestDocument LinkedWorkbookTest::createTestDocument()
{
    TestDocument result;

    PDFDocumentBuilder builder;
    result.page = builder.appendPage(QRectF(0, 0, 1224, 792));
    result.page2 = builder.appendPage(QRectF(0, 0, 1224, 792));

    // Trench: 720 pt = 100 ft
    const PDFReal factor = 1.0 / 7.2;
    result.trench = builder.createAnnotationPolygon(result.page, QPolygonF({ QPointF(100, 100), QPointF(400, 100), QPointF(400, 400), QPointF(520, 400) }), 2.0, QColor(), Qt::blue, "Alice", "Trench", "100 ft");
    setEntry(builder, result.trench, "Subtype", PDFObject::createName("PolyLine"));
    setEntry(builder, result.trench, "IT", PDFObject::createName("PolyLineDimension"));
    setEntry(builder, result.trench, "Measure", createMeasure(factor));

    addFixture(builder, result.page, QRectF(400, 600, 10, 10), "LT-1");
    addFixture(builder, result.page, QRectF(450, 600, 10, 10), "LT-1");
    addFixture(builder, result.page2, QRectF(450, 600, 10, 10), "LT-1");

    result.document = builder.build();
    return result;
}

PDFDocument LinkedWorkbookTest::writeAndRead(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QBuffer::ReadWrite);
    PDFDocumentWriter writer(nullptr);
    writer.write(&buffer, &document);
    buffer.close();

    PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    return reader.readFromBuffer(buffer.data());
}

std::map<QString, QByteArray> LinkedWorkbookTest::readFiles(const QByteArray& data)
{
    std::vector<std::pair<QString, QByteArray>> files;
    PDFDocxExporter::readZipArchive(data, files);
    return std::map<QString, QByteArray>(files.cbegin(), files.cend());
}

QByteArray LinkedWorkbookTest::readFile(const QString& fileName)
{
    QFile file(fileName);
    return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
}

std::map<QString, QString> LinkedWorkbookTest::getDefinedNames(const QByteArray& workbookXml, std::map<QString, QString>* comments)
{
    std::map<QString, QString> names;
    QDomDocument document;
    document.setContent(workbookXml);
    const QDomNodeList elements = document.elementsByTagName("definedName");
    for (int i = 0; i < elements.count(); ++i)
    {
        const QDomElement element = elements.at(i).toElement();
        names[element.attribute("name")] = element.text();
        if (comments)
        {
            (*comments)[element.attribute("name")] = element.attribute("comment");
        }
    }
    return names;
}

void LinkedWorkbookTest::sanitizeDefinedName()
{
    QCOMPARE(PDFXlsxWorkbook::sanitizeDefinedName("LT-1 Count"), QString("LT_1_Count"));
    QCOMPARE(PDFXlsxWorkbook::sanitizeDefinedName("  Trench -- 24\" deep  "), QString("Trench_24_deep"));
    QCOMPARE(PDFXlsxWorkbook::sanitizeDefinedName("1A_Count"), QString("_1A_Count"));
    QCOMPARE(PDFXlsxWorkbook::sanitizeDefinedName("A1"), QString("_A1"));
    QCOMPARE(PDFXlsxWorkbook::sanitizeDefinedName("xfd100"), QString("_xfd100"));
    QCOMPARE(PDFXlsxWorkbook::sanitizeDefinedName("R1C1"), QString("_R1C1"));
    QCOMPARE(PDFXlsxWorkbook::sanitizeDefinedName("R"), QString("_R"));
    QCOMPARE(PDFXlsxWorkbook::sanitizeDefinedName("c"), QString("_c"));
    QCOMPARE(PDFXlsxWorkbook::sanitizeDefinedName("true"), QString("_true"));
    QCOMPARE(PDFXlsxWorkbook::sanitizeDefinedName("Pole.Base"), QString("Pole.Base"));
    QCOMPARE(PDFXlsxWorkbook::sanitizeDefinedName(QString::fromUtf8("Svítidlo A")), QString::fromUtf8("Svítidlo_A"));
    QCOMPARE(PDFXlsxWorkbook::sanitizeDefinedName(""), QString("_"));
    QCOMPARE(PDFXlsxWorkbook::sanitizeDefinedName("---"), QString("_"));
    QCOMPARE(PDFXlsxWorkbook::sanitizeDefinedName(QString(300, 'x')).size(), 255);
    QCOMPARE(PDFXlsxWorkbook::sanitizeDefinedName("LT1_Count"), QString("LT1_Count"));
}

void LinkedWorkbookTest::takeoffNames()
{
    const TestDocument test = createTestDocument();
    const PDFXlsxWorkbook workbook = PDFLinkedWorkbook::createWorkbook(&test.document, "/jobs/Plan.pdf");

    // Two sheets: columns E and F, Total G, Named Cell H
    std::map<QString, PDFXlsxWorkbook::DefinedName> names;
    for (const PDFXlsxWorkbook::DefinedName& name : workbook.getDefinedNames())
    {
        names[name.name] = name;
    }
    QCOMPARE(names.size(), size_t(2));
    QVERIFY(names.count("LT_1_Count"));
    QVERIFY(names.count("Trench_Length"));
    QCOMPARE(names.at("LT_1_Count").sheet, QString("Takeoff Summary"));
    QCOMPARE(names.at("LT_1_Count").column, 6);

    const PDFXlsxWorkbook::Sheet& summary = workbook.getSheets().front();
    QCOMPARE(summary.rows[0][0].text, QString("Takeoff Summary - Plan"));
    QCOMPARE(summary.rows[2][7].text, QString("Named Cell"));
    const PDFXlsxWorkbook::Row& countRow = summary.rows[size_t(names.at("LT_1_Count").row)];
    QCOMPARE(countRow[0].text, QString("LT-1"));
    QCOMPARE(countRow[6].type, PDFXlsxWorkbook::Cell::Type::Formula);
    QCOMPARE(countRow[6].value, 3.0);
    QCOMPARE(countRow[7].text, QString("LT_1_Count"));
    const PDFXlsxWorkbook::Row& trenchRow = summary.rows[size_t(names.at("Trench_Length").row)];
    QCOMPARE(trenchRow[0].text, QString("Trench"));
    PDFReal trenchLength = 0.0;
    for (const PDFMarkupsListItem& item : PDFMarkupsList::collect(&test.document))
    {
        trenchLength += item.hasLength() ? item.length : 0.0;
    }
    QVERIFY(trenchLength > 0.0);
    QCOMPARE(trenchRow[6].value, trenchLength);

    // The names are written into the new workbook
    const std::map<QString, QByteArray> files = readFiles(workbook.create());
    std::map<QString, QString> comments;
    const std::map<QString, QString> definedNames = getDefinedNames(files.at("xl/workbook.xml"), &comments);
    QCOMPARE(definedNames.at("LT_1_Count"), QString("'Takeoff Summary'!$G$%1").arg(names.at("LT_1_Count").row + 1));
    QCOMPARE(comments.at("LT_1_Count"), QString(PDFXlsxWorkbook::DEFINED_NAME_COMMENT));

    // The same item with two units, or the same label of another kind, gets a unique name
    PDFMarkupsListItems items = PDFMarkupsList::collect(&test.document);
    PDFMarkupsListItems moreItems = items;
    for (const PDFMarkupsListItem& item : items)
    {
        if (item.hasLength())
        {
            PDFMarkupsListItem metric = item;
            metric.lengthUnit = "m";
            moreItems.push_back(metric);
        }
    }
    const PDFXlsxWorkbook moreWorkbook = PDFMarkupsList::createTakeoffWorkbook(moreItems, QString());
    QStringList moreNames;
    for (const PDFXlsxWorkbook::DefinedName& name : moreWorkbook.getDefinedNames())
    {
        moreNames << name.name;
    }
    QVERIFY(moreNames.contains("Trench_Length"));
    QVERIFY(moreNames.contains("Trench_Length_m") || moreNames.contains("Trench_Length_ft"));
    QCOMPARE(moreNames.removeDuplicates(), 0);

    // Empty takeoff has no names
    QVERIFY(PDFMarkupsList::createTakeoffWorkbook({ }, QString()).getDefinedNames().empty());
    QVERIFY(!readFiles(PDFMarkupsList::createTakeoffWorkbook({ }, QString()).create()).at("xl/workbook.xml").contains("definedNames"));
}

void LinkedWorkbookTest::definedNamesUpdated()
{
    PDFXlsxWorkbook first;
    first.addSheet("Takeoff Summary", { { PDFXlsxWorkbook::Cell::createNumber(1.0) } });
    first.addDefinedName("Old_Item", "Takeoff Summary", 0, 0);
    first.addDefinedName("Kept_Item", "Takeoff Summary", 0, 0);
    first.addDefinedName("kept_item", "Takeoff Summary", 4, 2);   // Replaces the name above
    QCOMPARE(first.getDefinedNames().size(), size_t(2));
    QCOMPARE(first.getDefinedNames().back().row, 4);
    const QByteArray created = first.create();

    // The user's sheet, a name of the user and a name local to a sheet
    PDFXlsxWorkbook user;
    user.addSheet("Bid", { { PDFXlsxWorkbook::Cell::createFormula("Kept_Item*450", 0.0) } });
    QByteArray withUser;
    QString errorMessage;
    QVERIFY2(user.update(created, withUser, &errorMessage), qPrintable(errorMessage));
    std::map<QString, QByteArray> files = readFiles(withUser);
    QByteArray workbookXml = files.at("xl/workbook.xml");
    workbookXml.replace("</definedNames>", "<definedName name=\"Markup\">Bid!$C$1</definedName><definedName name=\"Old_Item\" localSheetId=\"0\">Bid!$A$1</definedName></definedNames>");
    files["xl/workbook.xml"] = workbookXml;
    std::vector<std::pair<QString, QByteArray>> fileList(files.cbegin(), files.cend());
    std::stable_partition(fileList.begin(), fileList.end(), [](const auto& file) { return file.first == "[Content_Types].xml"; });
    const QByteArray existing = PDFDocxExporter::createZipArchive(fileList, true);

    // Second update: Old_Item is no longer written - it becomes 0, the user's names stay
    PDFXlsxWorkbook second;
    second.addSheet("Takeoff Summary", { { PDFXlsxWorkbook::Cell::createNumber(2.0) } });
    second.addDefinedName("Kept_Item", "Takeoff Summary", 7, 3);
    second.addDefinedName("New_Item", "Takeoff Summary", 8, 3);
    QByteArray updated;
    QVERIFY2(second.update(existing, updated, &errorMessage), qPrintable(errorMessage));
    const QByteArray updatedXml = readFiles(updated).at("xl/workbook.xml");
    std::map<QString, QString> comments;
    const std::map<QString, QString> names = getDefinedNames(updatedXml, &comments);
    QCOMPARE(names.at("Kept_Item"), QString("'Takeoff Summary'!$D$8"));
    QCOMPARE(names.at("New_Item"), QString("'Takeoff Summary'!$D$9"));
    QCOMPARE(names.at("Markup"), QString("Bid!$C$1"));
    QVERIFY(comments.at("Markup").isEmpty());
    QCOMPARE(updatedXml.count("name=\"Kept_Item\""), 1);
    QCOMPARE(updatedXml.count("name=\"Old_Item\""), 2);
    QStringList oldItems;
    {
        QDomDocument document;
        document.setContent(updatedXml);
        const QDomNodeList elements = document.elementsByTagName("definedName");
        for (int i = 0; i < elements.count(); ++i)
        {
            const QDomElement element = elements.at(i).toElement();
            if (element.attribute("name") == "Old_Item")
            {
                oldItems << QString("%1|%2|%3").arg(element.attribute("localSheetId"), element.attribute("comment"), element.text());
            }
        }
    }
    QVERIFY(oldItems.contains("0||Bid!$A$1"));
    QVERIFY(oldItems.contains(QString("|%1|0").arg(PDFXlsxWorkbook::DEFINED_NAME_COMMENT)));

    // Element order of the workbook: sheets, definedNames, calcPr
    QVERIFY(updatedXml.indexOf("<sheets>") < updatedXml.indexOf("<definedNames>"));
    QVERIFY(updatedXml.indexOf("<definedNames>") < updatedXml.indexOf("<calcPr"));

    // A workbook without names gets the element after the sheets
    PDFXlsxWorkbook plain;
    plain.addSheet("Bid", { });
    QByteArray plainUpdated;
    QVERIFY(second.update(plain.create(), plainUpdated, &errorMessage));
    const QByteArray plainXml = readFiles(plainUpdated).at("xl/workbook.xml");
    QVERIFY(plainXml.indexOf("</sheets><definedNames>") > 0);
    QVERIFY(plainXml.indexOf("</definedNames><calcPr") > 0);
}

void LinkedWorkbookTest::linkRoundTrip()
{
    const TestDocument test = createTestDocument();
    QVERIFY(!PDFLinkedWorkbook::getLink(&test.document, QString()).isValid());
    QVERIFY(!PDFLinkedWorkbook::getLink(nullptr, QString()).isValid());

    QDir root(m_temporaryDirectory.path());
    QVERIFY(root.mkpath("job/estimate"));
    QVERIFY(root.mkpath("copy/estimate"));
    const QString documentFileName = root.filePath("job/Plan.pdf");
    const QString workbookFileName = root.filePath("job/estimate/Takeoff.xlsx");

    PDFLinkedWorkbookSettings settings;
    settings.fileName = workbookFileName;
    settings.updateOnSave = false;

    PDFDocumentBuilder builder(&test.document);
    PDFLinkedWorkbook::setLink(&builder, settings, documentFileName);
    const PDFDocument linked = writeAndRead(builder.build());

    // Stored relative to the document and as an absolute path
    {
        const PDFObjectStorage& storage = linked.getStorage();
        const PDFDictionary* catalog = storage.getDictionaryFromObject(storage.getDictionaryFromObject(storage.getTrailerDictionary())->get("Root"));
        const PDFDictionary* link = storage.getDictionaryFromObject(catalog->get(PDFLinkedWorkbook::LINK_KEY));
        QVERIFY(link);
        PDFDocumentDataLoaderDecorator loader(&storage);
        QCOMPARE(loader.readTextStringFromDictionary(link, "F", QString()), QString("estimate/Takeoff.xlsx"));
        QCOMPARE(loader.readTextStringFromDictionary(link, "FA", QString()), workbookFileName);
    }

    QCOMPARE(PDFLinkedWorkbook::getLink(&linked, documentFileName), settings);

    // The workbook doesn't exist yet: the document copied to another folder
    // links the workbook next to it (it is created there)
    const QString copiedDocumentFileName = root.filePath("copy/Plan.pdf");
    QCOMPARE(PDFLinkedWorkbook::getLink(&linked, copiedDocumentFileName).fileName, root.filePath("copy/estimate/Takeoff.xlsx"));

    // The workbook exists only at the original place: the absolute path is used
    QVERIFY(PDFLinkedWorkbook::write(&linked, documentFileName, workbookFileName, nullptr));
    QCOMPARE(PDFLinkedWorkbook::getLink(&linked, copiedDocumentFileName).fileName, workbookFileName);

    // Both exist: the one next to the document wins (the job folder was copied)
    QVERIFY(QFile::copy(workbookFileName, root.filePath("copy/estimate/Takeoff.xlsx")));
    QCOMPARE(PDFLinkedWorkbook::getLink(&linked, copiedDocumentFileName).fileName, root.filePath("copy/estimate/Takeoff.xlsx"));

    // Without the file name of the document only the absolute path is known
    QCOMPARE(PDFLinkedWorkbook::getLink(&linked, QString()).fileName, workbookFileName);
    PDFDocumentBuilder unsavedBuilder(&test.document);
    PDFLinkedWorkbook::setLink(&unsavedBuilder, settings, QString());
    const PDFDocument unsaved = unsavedBuilder.build();
    QCOMPARE(PDFLinkedWorkbook::getLink(&unsaved, documentFileName).fileName, workbookFileName);

    // Update on save is the default
    settings.updateOnSave = true;
    PDFDocumentBuilder autoBuilder(&linked);
    PDFLinkedWorkbook::setLink(&autoBuilder, settings, documentFileName);
    const PDFDocument autoLinked = autoBuilder.build();
    QVERIFY(PDFLinkedWorkbook::getLink(&autoLinked, documentFileName).updateOnSave);

    // Removal of the link
    PDFDocumentBuilder removeBuilder(&autoLinked);
    PDFLinkedWorkbook::setLink(&removeBuilder, PDFLinkedWorkbookSettings(), documentFileName);
    const PDFDocument unlinked = removeBuilder.build();
    QVERIFY(!PDFLinkedWorkbook::getLink(&unlinked, documentFileName).isValid());
}

void LinkedWorkbookTest::writeKeepsUserSheets()
{
    TestDocument test = createTestDocument();
    const QString documentFileName = m_temporaryDirectory.filePath("write/Plan.pdf");
    QVERIFY(QDir(m_temporaryDirectory.path()).mkpath("write"));
    const QString workbookFileName = m_temporaryDirectory.filePath("write/Takeoff.xlsx");

    QString errorMessage;
    QVERIFY(!PDFLinkedWorkbook::write(&test.document, documentFileName, QString(), &errorMessage));
    QVERIFY(!errorMessage.isEmpty());

    bool created = false;
    QVERIFY2(PDFLinkedWorkbook::write(&test.document, documentFileName, workbookFileName, &errorMessage, &created), qPrintable(errorMessage));
    QVERIFY(created);

    // The user adds a bid sheet using the named cells
    PDFXlsxWorkbook bid;
    bid.addSheet("Bid", { { PDFXlsxWorkbook::Cell::createText("Poles"), PDFXlsxWorkbook::Cell::createFormula("LT_1_Count*450", 1350.0) },
                          { PDFXlsxWorkbook::Cell::createText("Trench"), PDFXlsxWorkbook::Cell::createFormula("Trench_Length*12", 1200.0) } });
    QVERIFY(bid.writeFile(workbookFileName, true, &errorMessage));
    const QByteArray bidSheetBefore = [&]()
    {
        for (const auto& [name, data] : readFiles(readFile(workbookFileName)))
        {
            if (name.startsWith("xl/worksheets/") && data.contains("LT_1_Count*450"))
            {
                return data;
            }
        }
        return QByteArray();
    }();
    QVERIFY(!bidSheetBefore.isEmpty());

    // One more pole, the trench removed: the workbook is updated in place
    {
        PDFDocumentBuilder builder(&test.document);
        addFixture(builder, test.page2, QRectF(500, 600, 10, 10), "LT-1");
        builder.removeAnnotation(test.page, test.trench);
        test.document = builder.build();
    }
    QVERIFY2(PDFLinkedWorkbook::write(&test.document, documentFileName, workbookFileName, &errorMessage, &created), qPrintable(errorMessage));
    QVERIFY(!created);

    const std::map<QString, QByteArray> files = readFiles(readFile(workbookFileName));
    bool bidKept = false;
    for (const auto& [name, data] : files)
    {
        bidKept = bidKept || data == bidSheetBefore;
    }
    QVERIFY(bidKept);

    const QByteArray workbookXml = files.at("xl/workbook.xml");
    QVERIFY(workbookXml.indexOf("name=\"Bid\"") >= 0);
    QVERIFY(workbookXml.indexOf("name=\"Takeoff Summary\"") >= 0);
    const std::map<QString, QString> names = getDefinedNames(workbookXml);
    QVERIFY(names.at("LT_1_Count").startsWith("'Takeoff Summary'!$"));
    QCOMPARE(names.at("Trench_Length"), QString("0"));
    QVERIFY(workbookXml.contains("fullCalcOnLoad=\"1\""));

    // The total of the named cell is 4
    PDFXlsxWorkbook expected = PDFLinkedWorkbook::createWorkbook(&test.document, documentFileName);
    const PDFXlsxWorkbook::DefinedName& countName = expected.getDefinedNames().front();
    QCOMPARE(countName.name, QString("LT_1_Count"));
    QCOMPARE(expected.getSheets().front().rows[size_t(countName.row)][size_t(countName.column)].value, 4.0);

    // A file, which is not a workbook, is not overwritten
    const QString textFileName = m_temporaryDirectory.filePath("write/Notes.xlsx");
    {
        QFile file(textFileName);
        QVERIFY(file.open(QFile::WriteOnly));
        file.write("not a workbook");
    }
    QVERIFY(!PDFLinkedWorkbook::write(&test.document, documentFileName, textFileName, &errorMessage));
    QVERIFY(!errorMessage.isEmpty());
    QCOMPARE(readFile(textFileName), QByteArray("not a workbook"));
}

void LinkedWorkbookTest::dialog()
{
    const TestDocument test = createTestDocument();
    const PDFXlsxWorkbook workbook = PDFLinkedWorkbook::createWorkbook(&test.document, QString());

    {
        pdfviewer::PDFLinkedWorkbookDialog dialog(PDFLinkedWorkbookSettings(), "/jobs/Plan Takeoff.xlsx", workbook, nullptr);
        QLineEdit* fileNameEdit = dialog.findChild<QLineEdit*>("fileNameEdit");
        QCheckBox* updateOnSaveCheckBox = dialog.findChild<QCheckBox*>("updateOnSaveCheckBox");
        QTableWidget* namesTable = dialog.findChild<QTableWidget*>("namesTable");
        QPushButton* unlinkButton = dialog.findChild<QPushButton*>("unlinkButton");
        QPushButton* copyNameButton = dialog.findChild<QPushButton*>("copyNameButton");
        QVERIFY(fileNameEdit && updateOnSaveCheckBox && namesTable && unlinkButton && copyNameButton);

        QCOMPARE(QDir::fromNativeSeparators(fileNameEdit->text()), QString("/jobs/Plan Takeoff.xlsx"));
        QVERIFY(updateOnSaveCheckBox->isChecked());
        QVERIFY(!unlinkButton->isEnabled());
        QCOMPARE(namesTable->rowCount(), 2);
        QCOMPARE(dialog.getNames(), QStringList({ "LT_1_Count", "Trench_Length" }));
        QCOMPARE(namesTable->item(0, 1)->text(), QString("LT-1"));
        QCOMPARE(namesTable->item(0, 3)->text(), QString("3"));
        QCOMPARE(namesTable->item(1, 4)->text(), QString("ft"));

        QVERIFY(!copyNameButton->isEnabled());
        namesTable->selectRow(1);
        QVERIFY(copyNameButton->isEnabled());
        copyNameButton->click();
        QCOMPARE(QGuiApplication::clipboard()->text(), QString("Trench_Length"));

        fileNameEdit->setText("/jobs/Bid");
        updateOnSaveCheckBox->setChecked(false);
        const PDFLinkedWorkbookSettings settings = dialog.getSettings();
        QCOMPARE(settings.fileName, QString("/jobs/Bid.xlsx"));
        QVERIFY(!settings.updateOnSave);
    }

    {
        PDFLinkedWorkbookSettings settings;
        settings.fileName = "/jobs/Takeoff.xlsx";
        settings.updateOnSave = false;
        pdfviewer::PDFLinkedWorkbookDialog dialog(settings, QString(), PDFXlsxWorkbook(), nullptr);
        QCOMPARE(dialog.getSettings(), settings);
        QVERIFY(dialog.getNames().isEmpty());
        QPushButton* unlinkButton = dialog.findChild<QPushButton*>("unlinkButton");
        QVERIFY(unlinkButton->isEnabled());
        QTimer::singleShot(0, unlinkButton, &QPushButton::click);
        QCOMPARE(dialog.exec(), pdfviewer::PDFLinkedWorkbookDialog::Unlinked);
    }
}

void LinkedWorkbookTest::editorUpdatesOnSave()
{
    const TestDocument test = createTestDocument();
    QVERIFY(QDir(m_temporaryDirectory.path()).mkpath("editor"));
    const QString fileName = m_temporaryDirectory.filePath("editor/Plan.pdf");
    const QString workbookFileName = m_temporaryDirectory.filePath("editor/Plan Takeoff.xlsx");
    {
        PDFDocumentWriter writer(nullptr);
        QVERIFY(writer.write(fileName, &test.document, false));
    }

    pdfviewer::PDFEditorMainWindow window;
    window.resize(1400, 900);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    // Ribbon: Measure > Takeoff
    QAction* linkAction = window.findChild<QAction*>("actionLinkedWorkbook");
    QAction* updateAction = window.findChild<QAction*>("actionUpdateLinkedWorkbook");
    QVERIFY(linkAction && updateAction);
    QVERIFY(!linkAction->isEnabled());
    if (window.getRibbon())
    {
        pdfviewer::PDFRibbonGroup* group = window.getRibbon()->getPage("measure")->findGroup("takeoff");
        QVERIFY(group);
        int found = 0;
        for (pdfviewer::PDFRibbonButton* button : group->findChildren<pdfviewer::PDFRibbonButton*>())
        {
            found += (button->getAction() == linkAction || button->getAction() == updateAction) ? 1 : 0;
        }
        QCOMPARE(found, 2);
    }

    pdfviewer::PDFProgramController* controller = window.getProgramController();
    controller->openDocument(fileName);
    QTRY_VERIFY_WITH_TIMEOUT(controller->getDocument() != nullptr, 10000);
    QVERIFY(linkAction->isEnabled());

    pdfviewer::PDFLinkedWorkbookController* workbookController = window.findChild<pdfviewer::PDFLinkedWorkbookController*>();
    QVERIFY(workbookController);
    workbookController->setShowErrors(false);
    QSignalSpy statusSpy(workbookController, &pdfviewer::PDFLinkedWorkbookController::statusMessageRequested);

    // Saving without a link writes no workbook
    QVERIFY(controller->saveDocumentTo(fileName));
    QVERIFY(!QFile::exists(workbookFileName));

    // Link, then save: the workbook is created
    PDFLinkedWorkbookSettings settings;
    settings.fileName = workbookFileName;
    workbookController->setLink(settings);
    QCOMPARE(workbookController->getLink(), settings);
    QVERIFY(controller->isDocumentModified());
    QVERIFY(controller->saveDocumentTo(fileName));
    QVERIFY(QFile::exists(workbookFileName));
    QVERIFY(statusSpy.last().at(0).toString().contains("updated"));

    auto getCount = [&]()
    {
        const PDFXlsxWorkbook workbook = PDFLinkedWorkbook::createWorkbook(controller->getDocument(), fileName);
        const PDFXlsxWorkbook::DefinedName& name = workbook.getDefinedNames().front();
        return workbook.getSheets().front().rows[size_t(name.row)][size_t(name.column)].value;
    };
    QCOMPARE(getCount(), 3.0);

    // The link is stored in the saved file
    {
        PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
        const PDFDocument saved = reader.readFromFile(fileName);
        QCOMPARE(PDFLinkedWorkbook::getLink(&saved, fileName), settings);
    }

    // A pole added and saved: the workbook follows
    auto addPole = [&]()
    {
        PDFDocumentBuilder builder(controller->getDocument());
        addFixture(builder, test.page2, QRectF(300 + 20 * getCount(), 300, 10, 10), "LT-1");
        PDFDocumentPointer pointer(new PDFDocument(builder.build()));
        controller->onDocumentModified(PDFModifiedDocument(std::move(pointer), controller->getOptionalContentActivity(), PDFModifiedDocument::Annotation));
    };
    addPole();
    QVERIFY(controller->saveDocumentTo(fileName));
    QCOMPARE(getCount(), 4.0);
    QVERIFY(readFiles(readFile(workbookFileName)).at("xl/worksheets/sheet1.xml").contains("<v>4</v>"));

    // Update on save switched off: the workbook stays until Update Workbook
    settings.updateOnSave = false;
    workbookController->setLink(settings);
    addPole();
    const QByteArray before = readFile(workbookFileName);
    QVERIFY(controller->saveDocumentTo(fileName));
    QCOMPARE(readFile(workbookFileName), before);
    updateAction->trigger();
    QVERIFY(readFiles(readFile(workbookFileName)).at("xl/worksheets/sheet1.xml").contains("<v>5</v>"));

    // Undo returns the previous link
    QAction* undoAction = window.findChild<QAction*>("actionUndo");
    QVERIFY(undoAction);
    undoAction->trigger();
    undoAction->trigger();
    QVERIFY(workbookController->getLink().updateOnSave);

    // A workbook, which can't be written, is reported, the document is saved anyway
    settings.fileName = m_temporaryDirectory.filePath("editor/missing folder/Takeoff.xlsx");
    settings.updateOnSave = true;
    workbookController->setLink(settings);
    QVERIFY(controller->saveDocumentTo(fileName));
    QVERIFY(statusSpy.last().at(0).toString().contains("was not updated"));
    QVERIFY(!controller->isDocumentModified());

    // A copy of the document writes into the workbook only when the user agrees, a refused
    // workbook is not asked again until Update Workbook
    settings.fileName = workbookFileName;
    workbookController->setLink(settings);
    QVERIFY(controller->saveDocumentTo(fileName));
    QStringList questions;
    bool answer = false;
    workbookController->setConfirmationHandler([&](const QString& name) { questions << name; return answer; });
    const QString copyFileName = m_temporaryDirectory.filePath("editor/Plan Copy.pdf");
    addPole();
    const QByteArray workbookBefore = readFile(workbookFileName);
    QVERIFY(controller->saveDocumentTo(copyFileName));
    QCOMPARE(questions, QStringList({ workbookFileName }));
    QCOMPARE(readFile(workbookFileName), workbookBefore);
    QVERIFY(controller->saveDocumentTo(copyFileName));
    QCOMPARE(questions.size(), 1);
    answer = true;
    updateAction->trigger();
    QCOMPARE(questions.size(), 2);
    QVERIFY(readFile(workbookFileName) != workbookBefore);
    QVERIFY(pdfviewer::PDFLinkedWorkbookController::isWorkbookConfirmed(copyFileName, workbookFileName));
    QVERIFY(controller->saveDocumentTo(copyFileName));
    QVERIFY(controller->saveDocumentTo(fileName));
    QCOMPARE(questions.size(), 2);

    // Unlinked
    workbookController->setLink(PDFLinkedWorkbookSettings());
    QVERIFY(!workbookController->getLink().isValid());

    controller->closeDocument();
}

QTEST_MAIN(LinkedWorkbookTest)

#include "tst_linkedworkbooktest.moc"
