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

#include "pdfsubmittalpackage.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfpagecontentprocessor.h"
#include "pdfannotation.h"
#include "pdfoutline.h"
#include "pdfaction.h"
#include "pdffont.h"
#include "pdfcms.h"
#include "pdfoptionalcontent.h"
#include "pdfcolorspaces.h"
#include "pdfconstants.h"

#include "submittalpackagedialog.h"

#include <QtTest>
#include <QPainter>
#include <QTemporaryDir>
#include <QTableWidget>
#include <QPushButton>
#include <QLineEdit>
#include <QCheckBox>
#include <QComboBox>
#include <QPlainTextEdit>

using namespace pdf;

class SubmittalPackageTextCollector : public PDFPageContentProcessor
{
public:
    using PDFPageContentProcessor::PDFPageContentProcessor;

    std::vector<std::pair<QString, QRectF>> items;

protected:
    virtual void performOutputCharacter(const PDFTextCharacterInfo& info) override
    {
        const QPointF origin = info.matrix.map(QPointF(0.0, 0.0));
        const QPolygonF polygon = info.matrix.map(QPolygonF(QRectF(0.0, 0.0, info.advance, info.fontSize * 0.7)));
        const QRectF boundingRect = polygon.boundingRect();

        const bool isContinuation = !items.empty() && QLineF(origin, m_lastEnd).length() < 1.0;
        if (isContinuation)
        {
            items.back().first.append(info.character);
            items.back().second = items.back().second.united(boundingRect);
        }
        else
        {
            items.emplace_back(QString(info.character), boundingRect);
        }

        m_lastEnd = info.matrix.map(QPointF(info.advance, 0.0));
    }

private:
    QPointF m_lastEnd;
};

class SubmittalPackageTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void test_file_match_score();
    void test_find_files();
    void test_find_files_of_longer_types();
    void test_package();
    void test_cover_pages();
    void test_long_notes();
    void test_options_off();
    void test_project_with_type();
    void test_page_number_with_type();
    void test_files_from_disk();
    void test_no_pages();
    void test_dialog();

private:
    /// Creates a cut sheet with the pages, each page shows the text "<name> page N"
    static PDFDocument createCutSheet(const QString& name, int pageCount, QSizeF pageSize = QSizeF(612.0, 792.0), PageRotation rotation = PageRotation::None);
    static void writeDocument(const PDFDocument& document, const QString& fileName);
    static std::vector<std::pair<QString, QRectF>> getTextItems(const PDFDocument& document, PDFInteger pageIndex);
    static QString getPageText(const PDFDocument& document, PDFInteger pageIndex);
    static std::vector<const PDFAnnotation*> getLinks(const PDFDocument& document, PDFInteger pageIndex, std::vector<PDFAnnotationPtr>& storage);
    static PDFInteger getTargetPageIndex(const PDFDocument& document, const PDFAction* action);

    QTemporaryDir m_settingsDirectory;
};

void SubmittalPackageTest::initTestCase()
{
    // Settings of the dialog must not go into the profile of the user
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("PDF4QT-Test");
    QCoreApplication::setApplicationName("UnitTestsSubmittalPackage");
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDirectory.path());
}

PDFDocument SubmittalPackageTest::createCutSheet(const QString& name, int pageCount, QSizeF pageSize, PageRotation rotation)
{
    PDFDocumentBuilder builder;
    for (int i = 0; i < pageCount; ++i)
    {
        const PDFObjectReference page = builder.appendPage(QRectF(QPointF(0.0, 0.0), pageSize));

        // Text in a standard font, so it can be read without the fonts of the system
        const QByteArray content = "BT /F1 20 Tf 72 500 Td (" + QStringLiteral("%1 page %2").arg(name).arg(i + 1).toLatin1() + ") Tj ET\n";
        PDFDictionaryBuilder contentDictionary;
        contentDictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(content.size()));
        const PDFObjectReference contentReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(contentDictionary), QByteArray(content))));

        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Type");
        factory << WrapName("Font");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Subtype");
        factory << WrapName("Type1");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("BaseFont");
        factory << WrapName("Helvetica");
        factory.endDictionaryItem();
        factory.endDictionary();
        const PDFObjectReference font = builder.addObject(factory.takeObject());

        factory.beginDictionary();
        factory.beginDictionaryItem("Contents");
        factory << contentReference;
        factory.endDictionaryItem();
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
        factory.endDictionary();
        builder.mergeTo(page, factory.takeObject());
        if (rotation != PageRotation::None)
        {
            builder.setPageRotation(page, rotation);
        }
    }
    builder.setDocumentTitle(name);
    return builder.build();
}

void SubmittalPackageTest::writeDocument(const PDFDocument& document, const QString& fileName)
{
    PDFDocumentWriter writer(nullptr);
    QVERIFY(writer.write(fileName, &document, false));
}

std::vector<std::pair<QString, QRectF>> SubmittalPackageTest::getTextItems(const PDFDocument& document, PDFInteger pageIndex)
{
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    PDFOptionalContentActivity optionalContentActivity(&document, OCUsage::View, nullptr);
    fontCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &optionalContentActivity));
    iccProfileCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &optionalContentActivity));
    PDFCMSGeneric cms;

    SubmittalPackageTextCollector collector(document.getCatalog()->getPage(pageIndex), &document, &fontCache, &iccProfileCache, &cms, &optionalContentActivity, QTransform(), PDFMeshQualitySettings());
    collector.processContents();
    return collector.items;
}

QString SubmittalPackageTest::getPageText(const PDFDocument& document, PDFInteger pageIndex)
{
    QStringList texts;
    for (const auto& item : getTextItems(document, pageIndex))
    {
        texts << item.first;
    }
    return texts.join(QChar('\n'));
}

std::vector<const PDFAnnotation*> SubmittalPackageTest::getLinks(const PDFDocument& document, PDFInteger pageIndex, std::vector<PDFAnnotationPtr>& storage)
{
    std::vector<const PDFAnnotation*> links;
    const PDFPage* page = document.getCatalog()->getPage(pageIndex);
    for (const PDFObjectReference& reference : page->getAnnotations())
    {
        PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), reference);
        if (annotation && annotation->getType() == AnnotationType::Link)
        {
            links.push_back(annotation.get());
            storage.push_back(annotation);
        }
    }
    return links;
}

PDFInteger SubmittalPackageTest::getTargetPageIndex(const PDFDocument& document, const PDFAction* action)
{
    const PDFActionGoTo* goTo = dynamic_cast<const PDFActionGoTo*>(action);
    if (!goTo)
    {
        return -1;
    }
    const PDFObjectReference reference = goTo->getDestination().getPageReference();
    return document.getCatalog()->getPageIndexFromPageReference(reference);
}

void SubmittalPackageTest::test_file_match_score()
{
    QCOMPARE(PDFSubmittalPackage::getFileMatchScore("A1", "C:/Cut sheets/A1 Lithonia DSX.pdf"), 2);
    QCOMPARE(PDFSubmittalPackage::getFileMatchScore("A1", "Type_A1.pdf"), 3);
    QCOMPARE(PDFSubmittalPackage::getFileMatchScore("A1", "TYPE-A1 pole.pdf"), 3);
    QCOMPARE(PDFSubmittalPackage::getFileMatchScore("A1", "TypeA1.pdf"), 3);
    QCOMPARE(PDFSubmittalPackage::getFileMatchScore("a1", "Lithonia DSX a1.PDF"), 1);
    QCOMPARE(PDFSubmittalPackage::getFileMatchScore("A1", "A10 Lithonia.pdf"), 0);
    QCOMPARE(PDFSubmittalPackage::getFileMatchScore("A1", "SA1.pdf"), 0);
    QCOMPARE(PDFSubmittalPackage::getFileMatchScore("A1", "DSXA1.pdf"), 0);
    QCOMPARE(PDFSubmittalPackage::getFileMatchScore("S2-E", "S2 E emergency.pdf"), 2);
    QCOMPARE(PDFSubmittalPackage::getFileMatchScore("S2-E", "S2E.pdf"), 2);
    QCOMPARE(PDFSubmittalPackage::getFileMatchScore("S2-E", "S2.pdf"), 0);
    QCOMPARE(PDFSubmittalPackage::getFileMatchScore("", "A1.pdf"), 0);
    QCOMPARE(PDFSubmittalPackage::getFileMatchScore("--", "A1.pdf"), 0);

    // The extension is not a part of the name
    QCOMPARE(PDFSubmittalPackage::getFileMatchScore("PDF", "A1.pdf"), 0);
}

void SubmittalPackageTest::test_find_files()
{
    const QStringList files = { "/cut/Lithonia A1 pole.pdf", "/cut/A1 - DSX1 page 10.pdf", "/cut/A1 - DSX1 page 2.pdf", "/cut/A10.pdf", "/cut/B.pdf" };

    // Files starting with the type win over a type in the middle of the name, natural order
    QCOMPARE(PDFSubmittalPackage::findFiles("A1", files), QStringList({ "/cut/A1 - DSX1 page 2.pdf", "/cut/A1 - DSX1 page 10.pdf" }));
    QCOMPARE(PDFSubmittalPackage::findFiles("A10", files), QStringList({ "/cut/A10.pdf" }));
    QCOMPARE(PDFSubmittalPackage::findFiles("B", files), QStringList({ "/cut/B.pdf" }));
    QCOMPARE(PDFSubmittalPackage::findFiles("C", files), QStringList());

    // Only a match in the middle of the name
    QCOMPARE(PDFSubmittalPackage::findFiles("POLE", files), QStringList({ "/cut/Lithonia A1 pole.pdf" }));
}

void SubmittalPackageTest::test_find_files_of_longer_types()
{
    // "Type A-1.pdf" contains the word A too, but it is the cut sheet of the type A-1
    const QStringList files = { "/cut/Type A.pdf", "/cut/Type A-1.pdf", "/cut/Type A-EM.pdf", "/cut/A, A-1 brochure.pdf" };
    const QStringList types = { "A", "A-1", "A-EM" };
    QCOMPARE(PDFSubmittalPackage::findFiles("A", files, types), QStringList({ "/cut/A, A-1 brochure.pdf", "/cut/Type A.pdf" }));
    QCOMPARE(PDFSubmittalPackage::findFiles("A-1", files, types), QStringList({ "/cut/Type A-1.pdf" }));
    QCOMPARE(PDFSubmittalPackage::findFiles("A-EM", files, types), QStringList({ "/cut/Type A-EM.pdf" }));

    // The dialog knows all types of the schedule
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    writeDocument(createCutSheet("A", 1), directory.filePath("Type A.pdf"));
    writeDocument(createCutSheet("A-1", 1), directory.filePath("Type A-1.pdf"));
    pdfplugin::FixtureTypes fixtureTypes(2);
    fixtureTypes[0].name = "A";
    fixtureTypes[1].name = "A-1";
    pdfplugin::SubmittalPackageDialog dialog(pdfplugin::SubmittalPackageDialog::createItems(fixtureTypes), directory.path(), nullptr);
    QCOMPARE(dialog.findCutSheets(directory.path()), 2);
    const PDFSubmittalItems items = dialog.getItems();
    QCOMPARE(items[0].files, QStringList({ directory.filePath("Type A.pdf") }));
    QCOMPARE(items[1].files, QStringList({ directory.filePath("Type A-1.pdf") }));
}

void SubmittalPackageTest::test_package()
{
    const PDFDocument a1Fixture = createCutSheet("A1 fixture", 1);
    const PDFDocument a1Pole = createCutSheet("A1 pole", 2);
    const PDFDocument b = createCutSheet("B wallpack", 1, QSizeF(792.0, 612.0), PageRotation::Rotate90);
    const std::map<QString, const PDFDocument*> documents = { { "/cut/A1 fixture.pdf", &a1Fixture }, { "/cut/A1 pole.pdf", &a1Pole }, { "/cut/B.pdf", &b } };

    PDFSubmittalItems items(3);
    items[0].type = "A1";
    items[0].description = "LED area light, type 3, on 20 ft pole";
    items[0].files = QStringList({ "/cut/A1 fixture.pdf", "/cut/A1 pole.pdf" });
    items[1].type = "B";
    items[1].description = "Wall pack";
    items[1].files = QStringList({ "/cut/B.pdf" });
    items[2].type = "C";
    items[2].description = "Bollard";

    PDFSubmittalSettings settings;
    settings.projectName = "Millersville Apartments";
    settings.projectNumber = "24-117";
    settings.submittedTo = "Engineer";
    settings.notes = "Fixtures as scheduled.";

    const PDFSubmittalPackage::Result result = PDFSubmittalPackage::build(settings, items, documents);
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    const PDFDocument& document = *result.document;

    QCOMPARE(result.coverPageCount, 1);
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(5));
    QCOMPARE(result.entries.size(), size_t(3));
    QCOMPARE(result.entries[0].firstPageIndex, 1);
    QCOMPARE(result.entries[0].pageCount, 3);
    QCOMPARE(result.entries[0].fileFirstPageIndices, std::vector<PDFInteger>({ 1, 2 }));
    QCOMPARE(result.entries[1].firstPageIndex, 4);
    QCOMPARE(result.entries[1].pageCount, 1);
    QCOMPARE(result.entries[2].pageCount, 0);
    QCOMPARE(result.entries[2].firstPageIndex, -1);
    QCOMPARE(PDFSubmittalPackage::getPageRangeText(result.entries[0]), QString("2-4"));
    QCOMPARE(PDFSubmittalPackage::getPageRangeText(result.entries[1]), QString("5"));
    QVERIFY(result.warnings.contains("Type C has no cut sheet."));

    // Pages of the cut sheets in the order of the items
    QVERIFY(getPageText(document, 1).contains("A1 fixture page 1"));
    QVERIFY(getPageText(document, 2).contains("A1 pole page 1"));
    QVERIFY(getPageText(document, 3).contains("A1 pole page 2"));
    QVERIFY(getPageText(document, 4).contains("B wallpack page 1"));
    QCOMPARE(document.getCatalog()->getPage(4)->getPageRotation(), PageRotation::Rotate90);

    // Stamps of the types, of the project and the page numbers
    for (PDFInteger i = 1; i <= 3; ++i)
    {
        const QString text = getPageText(document, i);
        QVERIFY2(text.contains("TYPE A1"), qPrintable(text));
        QVERIFY2(text.contains("Millersville Apartments (24-117)"), qPrintable(text));
        QVERIFY2(text.contains(QString("Page %1 of 5").arg(i + 1)), qPrintable(text));
        QVERIFY(!text.contains("TYPE B"));
    }
    QVERIFY(getPageText(document, 4).contains("TYPE B"));
    QVERIFY(getPageText(document, 4).contains("Page 5 of 5"));
    QCOMPARE(PDFPageStamper::getStampKinds(&document, 0), PDFPageStamper::StampKinds(PDFPageStamper::None));
    QCOMPARE(PDFPageStamper::getStampKinds(&document, 4), PDFPageStamper::StampKinds(PDFPageStamper::HeaderFooter));

    // The type stamp is at the top right corner of the displayed page, also of the rotated page
    for (PDFInteger pageIndex : { PDFInteger(1), PDFInteger(4) })
    {
        const PDFPage* page = document.getCatalog()->getPage(pageIndex);
        const QTransform pageToStamp = PDFPageStamper::getStampSpaceToPageMatrix(page).inverted();
        const QSizeF stampSpace = PDFPageStamper::getStampSpaceSize(page);
        QRectF typeRect;
        for (const auto& item : getTextItems(document, pageIndex))
        {
            if (item.first.startsWith("TYPE"))
            {
                typeRect = pageToStamp.mapRect(item.second);
            }
        }
        QVERIFY(typeRect.isValid());
        QVERIFY2(typeRect.right() > stampSpace.width() - 40.0 && typeRect.top() > stampSpace.height() - 50.0, qPrintable(QString("%1 %2 %3 %4").arg(typeRect.left()).arg(typeRect.top()).arg(typeRect.right()).arg(typeRect.bottom())));
    }

    // Cover page: project and contents
    const QString coverText = getPageText(document, 0);
    QVERIFY2(coverText.contains("Lighting Fixture Submittal"), qPrintable(coverText));
    QVERIFY2(coverText.contains("Millersville Apartments"), qPrintable(coverText));
    QVERIFY2(coverText.contains("Contents"), qPrintable(coverText));
    QVERIFY2(coverText.contains("Not attached"), qPrintable(coverText));
    QVERIFY2(coverText.contains("2-4"), qPrintable(coverText));
    QVERIFY2(coverText.contains("Page 1 of 5"), qPrintable(coverText));
    QVERIFY2(coverText.contains("Fixtures as scheduled."), qPrintable(coverText));

    // Links of the contents go to the first pages of the types
    std::vector<PDFAnnotationPtr> storage;
    const std::vector<const PDFAnnotation*> links = getLinks(document, 0, storage);
    QCOMPARE(links.size(), size_t(2));
    std::vector<PDFInteger> targets;
    for (const PDFAnnotation* link : links)
    {
        targets.push_back(getTargetPageIndex(document, dynamic_cast<const PDFLinkAnnotation*>(link)->getAction()));
        QVERIFY(link->getRectangle().width() > 400.0);
    }
    std::sort(targets.begin(), targets.end());
    QCOMPARE(targets, std::vector<PDFInteger>({ 1, 4 }));

    // Bookmarks
    QSharedPointer<PDFOutlineItem> outline = document.getCatalog()->getOutlineRootPtr();
    QVERIFY(outline);
    QCOMPARE(outline->getChildCount(), size_t(3));
    QCOMPARE(outline->getChild(0)->getTitle(), QString("Cover"));
    QCOMPARE(outline->getChild(1)->getTitle(), QString("Type A1 - LED area light, type 3, on 20 ft pole"));
    QCOMPARE(outline->getChild(1)->getChildCount(), size_t(2));
    QCOMPARE(outline->getChild(1)->getChild(1)->getTitle(), QString("A1 pole"));
    QCOMPARE(getTargetPageIndex(document, outline->getChild(1)->getChild(1)->getAction()), 2);
    QCOMPARE(outline->getChild(2)->getTitle(), QString("Type B - Wall pack"));
    QCOMPARE(getTargetPageIndex(document, outline->getChild(2)->getAction()), 4);

    QCOMPARE(document.getInfo()->title, QString("Millersville Apartments - Lighting Fixture Submittal"));

    // The source documents are not changed
    QCOMPARE(a1Pole.getCatalog()->getPageCount(), size_t(2));
    QCOMPARE(PDFPageStamper::getStampKinds(&a1Pole, 0), PDFPageStamper::StampKinds(PDFPageStamper::None));
}

void SubmittalPackageTest::test_cover_pages()
{
    const PDFDocument cutSheet = createCutSheet("Sheet", 1);
    const std::map<QString, const PDFDocument*> documents = { { "/cut/sheet.pdf", &cutSheet } };

    PDFSubmittalItems items;
    for (int i = 0; i < 90; ++i)
    {
        PDFSubmittalItem item;
        item.type = QString("T%1").arg(i + 1);
        item.description = QString("Fixture %1").arg(i + 1);
        item.files = QStringList({ "/cut/sheet.pdf" });
        items.push_back(item);
    }

    PDFSubmittalSettings settings;
    settings.projectName = "Large project";
    const PDFSubmittalPackage::Result result = PDFSubmittalPackage::build(settings, items, documents);
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    QVERIFY(result.coverPageCount >= 3);

    // The same file is used by each type, each type has its own pages
    const PDFDocument& document = *result.document;
    QCOMPARE(PDFInteger(document.getCatalog()->getPageCount()), result.coverPageCount + 90);
    for (int i = 0; i < 90; ++i)
    {
        QCOMPARE(result.entries[i].firstPageIndex, result.coverPageCount + i);
    }
    const QString lastPageText = getPageText(document, result.coverPageCount + 89);
    QVERIFY2(lastPageText.contains("TYPE T90"), qPrintable(lastPageText));

    // Every row has its link, the rows of the last types are on the last cover page
    size_t linkCount = 0;
    for (PDFInteger i = 0; i < result.coverPageCount; ++i)
    {
        std::vector<PDFAnnotationPtr> storage;
        linkCount += getLinks(document, i, storage).size();
        QVERIFY(getPageText(document, i).contains(QString("Page %1 of %2").arg(i + 1).arg(result.coverPageCount + 90)));
    }
    QCOMPARE(linkCount, size_t(90));
    QVERIFY(getPageText(document, result.coverPageCount - 1).contains("T90"));
    QVERIFY(!getPageText(document, 0).contains("T90"));
}

void SubmittalPackageTest::test_options_off()
{
    const PDFDocument cutSheet = createCutSheet("Sheet", 2);
    const std::map<QString, const PDFDocument*> documents = { { "/cut/sheet.pdf", &cutSheet } };

    PDFSubmittalItems items(2);
    items[0].type = "A";
    items[0].files = QStringList({ "/cut/sheet.pdf" });
    items[1].type = "B";

    PDFSubmittalSettings settings;
    settings.projectName = "Project";
    settings.coverPage = false;
    settings.stampType = false;
    settings.stampProject = false;
    settings.pageNumbers = false;
    settings.bookmarks = false;
    settings.listMissingItems = false;

    const PDFSubmittalPackage::Result result = PDFSubmittalPackage::build(settings, items, documents);
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    QCOMPARE(result.coverPageCount, 0);
    QCOMPARE(result.entries.size(), size_t(1));
    QCOMPARE(result.entries[0].firstPageIndex, 0);
    QCOMPARE(result.document->getCatalog()->getPageCount(), size_t(2));
    QCOMPARE(PDFPageStamper::getStampedPageCount(result.document.data(), PDFPageStamper::AllKinds), 0);
    QVERIFY(!result.document->getCatalog()->getOutlineRootPtr() || result.document->getCatalog()->getOutlineRootPtr()->getChildCount() == 0);

    // Only page numbers, they start at one without a cover
    settings.pageNumbers = true;
    const PDFSubmittalPackage::Result numbered = PDFSubmittalPackage::build(settings, items, documents);
    QVERIFY(numbered.isSuccess());
    QVERIFY(getPageText(*numbered.document, 0).contains("Page 1 of 2"));
    QVERIFY(getPageText(*numbered.document, 1).contains("Page 2 of 2"));
    QVERIFY(!getPageText(*numbered.document, 1).contains("TYPE"));
}

void SubmittalPackageTest::test_long_notes()
{
    const PDFDocument cutSheet = createCutSheet("Sheet", 1);
    const std::map<QString, const PDFDocument*> documents = { { "/cut/sheet.pdf", &cutSheet } };

    PDFSubmittalItems items(30);
    for (size_t i = 0; i < items.size(); ++i)
    {
        items[i].type = QString("T%1").arg(i + 1);
        items[i].files = QStringList({ "/cut/sheet.pdf" });
    }

    auto createNotes = [](int count)
    {
        QStringList notes;
        for (int i = 0; i < count; ++i)
        {
            notes << QString("Note number %1.").arg(i + 1);
        }
        return notes.join(QChar('\n'));
    };

    // All notes are on the cover page, the contents continue on the next page
    PDFSubmittalSettings settings;
    settings.notes = createNotes(25);
    const PDFSubmittalPackage::Result result = PDFSubmittalPackage::build(settings, items, documents);
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    QVERIFY(result.warnings.isEmpty());
    QCOMPARE(result.coverPageCount, PDFInteger(2));
    const QString coverText = getPageText(*result.document, 0);
    QVERIFY2(coverText.contains("Note number 25."), qPrintable(coverText));
    QVERIFY(coverText.contains("T1"));
    QVERIFY(getPageText(*result.document, 1).contains("T30"));

    // Notes longer than the page are reported
    settings.notes = createNotes(100);
    const PDFSubmittalPackage::Result longResult = PDFSubmittalPackage::build(settings, items, documents);
    QVERIFY2(longResult.isSuccess(), qPrintable(longResult.errorMessage));
    QCOMPARE(longResult.warnings.size(), qsizetype(1));
    QVERIFY(longResult.warnings.front().contains("notes"));
    QVERIFY(getPageText(*longResult.document, 0).contains("T1"));
}

void SubmittalPackageTest::test_page_number_with_type()
{
    const PDFDocument cutSheet = createCutSheet("Sheet", 2);
    const std::map<QString, const PDFDocument*> documents = { { "/cut/sheet.pdf", &cutSheet } };
    PDFSubmittalItems items(1);
    items[0].type = "A";
    items[0].files = QStringList({ "/cut/sheet.pdf" });

    PDFSubmittalSettings settings;
    settings.projectName = "Yeatman";
    for (const PDFHeaderFooterSettings::Position position : { PDFHeaderFooterSettings::HeaderRight, PDFHeaderFooterSettings::FooterCenter })
    {
        settings.typeStampPosition = position;
        settings.pageNumberPosition = position;
        for (const bool projectWithType : { false, true })
        {
            settings.projectStampPosition = projectWithType ? position : PDFHeaderFooterSettings::HeaderLeft;
            const PDFSubmittalPackage::Result result = PDFSubmittalPackage::build(settings, items, documents);
            QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));

            // Page number is next to the type, not over it, and it is the number of the page of the package
            QRectF numberRect;
            std::vector<QRectF> otherRects;
            for (const auto& item : getTextItems(*result.document, 1))
            {
                if (item.first.contains("Page 2 of 3"))
                {
                    numberRect = item.second;
                }
                else
                {
                    otherRects.push_back(item.second);
                }
            }
            QVERIFY2(!numberRect.isEmpty(), qPrintable(getPageText(*result.document, 1)));
            QVERIFY(QRectF(0.0, 0.0, 612.0, 792.0).contains(numberRect));
            QVERIFY(otherRects.size() >= 3);
            for (const QRectF& rect : otherRects)
            {
                QVERIFY2(!rect.intersects(numberRect), qPrintable(getPageText(*result.document, 1)));
            }
        }
    }
}

void SubmittalPackageTest::test_project_with_type()
{
    const PDFDocument cutSheet = createCutSheet("Sheet", 1);
    const std::map<QString, const PDFDocument*> documents = { { "/cut/sheet.pdf", &cutSheet } };

    PDFSubmittalItems items(1);
    items[0].type = "D{2}";
    items[0].description = "Downlight";
    items[0].files = QStringList({ "/cut/sheet.pdf" });

    PDFSubmittalSettings settings;
    settings.projectName = "Rohers Quarry";
    settings.typeStampText = "{type}: {description}";
    settings.projectStampPosition = settings.typeStampPosition;
    settings.pageNumberPosition = PDFHeaderFooterSettings::FooterRight;
    settings.coverPage = false;

    const PDFSubmittalPackage::Result result = PDFSubmittalPackage::build(settings, items, documents);
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    const QString text = getPageText(*result.document, 0);

    // Braces of the type are not variables of the stamps
    QVERIFY2(text.contains("D{2}: Downlight"), qPrintable(text));
    QVERIFY2(text.contains("Rohers Quarry"), qPrintable(text));
    QVERIFY2(text.contains("Page 1 of 1"), qPrintable(text));
}

void SubmittalPackageTest::test_files_from_disk()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString a1File = directory.filePath("A1 Lithonia DSX.pdf");
    const QString bFile = directory.filePath("Type B wallpack.pdf");
    const QString damagedFile = directory.filePath("B damaged.pdf");
    const QString missingFile = directory.filePath("missing.pdf");
    writeDocument(createCutSheet("A1", 2), a1File);
    writeDocument(createCutSheet("B", 1), bFile);
    {
        QFile file(damagedFile);
        QVERIFY(file.open(QFile::WriteOnly));
        file.write("%PDF-1.7\nthis is not a pdf\n");
    }

    QFile original(a1File);
    QVERIFY(original.open(QFile::ReadOnly));
    const QByteArray originalData = original.readAll();
    original.close();

    PDFSubmittalItems items(2);
    items[0].type = "A1";
    items[0].files = QStringList({ a1File, missingFile });
    items[1].type = "B";
    items[1].files = QStringList({ bFile, damagedFile });

    int progressCalls = 0;
    PDFSubmittalSettings settings;
    settings.projectName = "Devon Park";
    const PDFSubmittalPackage::Result result = PDFSubmittalPackage::build(settings, items, [&progressCalls](int, int count, const QString&) { ++progressCalls; return count == 4; });
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    QCOMPARE(progressCalls, 5);
    QCOMPARE(result.document->getCatalog()->getPageCount(), size_t(4));
    QCOMPARE(result.entries[0].files, QStringList({ a1File }));
    QCOMPARE(result.entries[1].files, QStringList({ bFile }));
    QVERIFY2(result.warnings.size() == 2, qPrintable(result.warnings.join("\n")));
    QVERIFY(result.warnings.join("\n").contains("missing.pdf"));
    QVERIFY(result.warnings.join("\n").contains("B damaged.pdf"));

    // Written and read again
    const QString packageFile = directory.filePath("package.pdf");
    writeDocument(*result.document, packageFile);
    PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, false, false);
    const PDFDocument readDocument = reader.readFromFile(packageFile);
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);
    QCOMPARE(readDocument.getCatalog()->getPageCount(), size_t(4));
    QVERIFY(getPageText(readDocument, 2).contains("TYPE A1"));
    QVERIFY(getPageText(readDocument, 3).contains("TYPE B"));
    QSharedPointer<PDFOutlineItem> outline = readDocument.getCatalog()->getOutlineRootPtr();
    QVERIFY(outline && outline->getChildCount() == 3);

    // The cut sheet is not changed
    QVERIFY(original.open(QFile::ReadOnly));
    QCOMPARE(original.readAll(), originalData);

    // Cancelled
    const PDFSubmittalPackage::Result cancelled = PDFSubmittalPackage::build(settings, items, [](int index, int, const QString&) { return index < 1; });
    QVERIFY(!cancelled.isSuccess());
    QVERIFY(!cancelled.errorMessage.isEmpty());
}

void SubmittalPackageTest::test_no_pages()
{
    PDFSubmittalItems items(2);
    items[0].type = "A";
    items[1].type = "B";
    items[1].files = QStringList({ "/cut/unknown.pdf" });

    const PDFSubmittalPackage::Result result = PDFSubmittalPackage::build(PDFSubmittalSettings(), items, std::map<QString, const PDFDocument*>());
    QVERIFY(!result.isSuccess());
    QVERIFY(!result.errorMessage.isEmpty());

    const PDFSubmittalPackage::Result empty = PDFSubmittalPackage::build(PDFSubmittalSettings(), PDFSubmittalItems(), std::map<QString, const PDFDocument*>());
    QVERIFY(!empty.isSuccess());
}

void SubmittalPackageTest::test_dialog()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QDir(directory.path()).mkpath("cut sheets/poles");
    const QString a1File = directory.filePath("cut sheets/A1 - DSX1.pdf");
    const QString a1Pole = directory.filePath("cut sheets/poles/Type A1 pole.pdf");
    const QString bFile = directory.filePath("cut sheets/B wallpack.pdf");
    const QString otherFile = directory.filePath("cut sheets/A10.pdf");
    writeDocument(createCutSheet("A1", 1), a1File);
    writeDocument(createCutSheet("A1 pole", 1), a1Pole);
    writeDocument(createCutSheet("B", 2), bFile);
    writeDocument(createCutSheet("A10", 1), otherFile);

    pdfplugin::FixtureTypes types(3);
    types[0].name = "A1";
    types[0].description = "Area light";
    types[1].name = "B";
    types[1].description = "Wall pack";
    types[2].name = "C";
    types[2].description = "Bollard";

    pdfplugin::SubmittalPackageDialog dialog(pdfplugin::SubmittalPackageDialog::createItems(types), directory.path(), nullptr);
    QTableWidget* table = dialog.findChild<QTableWidget*>("itemsTable");
    QPushButton* buildButton = dialog.findChild<QPushButton*>("buildButton");
    QPushButton* openButton = dialog.findChild<QPushButton*>("openButton");
    QVERIFY(table && buildButton && openButton);
    QCOMPARE(table->rowCount(), 3);
    QVERIFY(!buildButton->isEnabled());

    dialog.setProjectName("Yeatman");
    dialog.findChild<QLineEdit*>("projectNumberEdit")->setText("P-7");
    dialog.setProjectName("Not used");
    QCOMPARE(dialog.getSettings().projectName, QString("Yeatman"));
    QCOMPARE(dialog.getSettings().projectNumber, QString("P-7"));

    // Cut sheets found in the folder and in its subfolders
    QCOMPARE(dialog.findCutSheets(directory.filePath("cut sheets")), 2);
    pdf::PDFSubmittalItems items = dialog.getItems();
    QCOMPARE(items.size(), size_t(3));
    QCOMPARE(items[0].files, QStringList({ a1File, a1Pole }));
    QCOMPARE(items[1].files, QStringList({ bFile }));
    QVERIFY(items[2].files.isEmpty());
    QVERIFY(buildButton->isEnabled());

    // Types with files are not searched again, files are attached by hand
    QCOMPARE(dialog.findCutSheets(directory.filePath("cut sheets")), 0);
    dialog.attachFiles(2, { otherFile });
    dialog.attachFiles(2, { otherFile });
    QCOMPARE(dialog.getItems()[2].files, QStringList({ otherFile }));

    // Options of the widgets
    dialog.findChild<QCheckBox*>("bookmarksCheckBox")->setChecked(false);
    QComboBox* typePosition = dialog.findChild<QComboBox*>("typeStampPositionComboBox");
    typePosition->setCurrentIndex(typePosition->findData(int(PDFHeaderFooterSettings::FooterRight)));
    const PDFSubmittalSettings settings = dialog.getSettings();
    QVERIFY(!settings.bookmarks);
    QCOMPARE(settings.typeStampPosition, PDFHeaderFooterSettings::FooterRight);

    // The package can't be written over its cut sheet
    QVERIFY(!dialog.buildPackage(bFile));
    QVERIFY(!openButton->isEnabled());

    QString openedFile;
    dialog.setOpenFunction([&openedFile](const QString& fileName) { openedFile = fileName; });
    const QString packageFile = directory.filePath("Yeatman - Submittal.pdf");
    QVERIFY(dialog.buildPackage(packageFile));
    QVERIFY(QFile::exists(packageFile));
    QVERIFY(openButton->isEnabled());
    QCOMPARE(dialog.getLastResult().document->getCatalog()->getPageCount(), size_t(6));
    QVERIFY(dialog.findChild<QPlainTextEdit*>("resultEdit")->toPlainText().contains("6 pages"));
    openButton->click();
    QCOMPARE(openedFile, packageFile);
    QCOMPARE(dialog.result(), int(QDialog::Accepted));

    // Rows can be removed
    table->selectRow(2);
    dialog.findChild<QPushButton*>("removeButton")->click();
    QCOMPARE(dialog.getItems().size(), size_t(2));
    table->selectRow(1);
    dialog.findChild<QPushButton*>("upButton")->click();
    QCOMPARE(dialog.getItems()[0].type, QString("B"));
}

QTEST_MAIN(SubmittalPackageTest)

#include "tst_submittalpackagetest.moc"
