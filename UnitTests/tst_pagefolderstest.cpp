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

#include "pdfpagefolders.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfoutline.h"
#include "pdfsheetnames.h"
#include "pdfredact.h"
#include "pdffont.h"
#include "pdfcms.h"
#include "pdfconstants.h"
#include "pdfoptionalcontent.h"
#include "pdftextlayout.h"
#include "pdfeditormainwindow.h"
#include "pdfprogramcontroller.h"
#include "pdfsidebarwidget.h"
#include "pdfpageorganizerui.h"
#include "pdfthumbnailslistview.h"

#include <QtTest>
#include <QAction>
#include <QComboBox>
#include <QListView>
#include <QMenu>
#include <QPainter>
#include <QTemporaryDir>
#include <QElapsedTimer>

#include <memory>

/// Tests of the page folders (PDFPageFolders): folders as bookmarks of the sheets,
/// moving pages between folders, folders by discipline, and the folder filter of
/// the thumbnails in a real PDFEditorMainWindow
class PageFoldersTest : public QObject
{
    Q_OBJECT

public:
    static void initMain()
    {
        QStandardPaths::setTestModeEnabled(true);
    }

private slots:
    void noFolders();
    void moveToFolder();
    void sheetBookmarksMoved();
    void removeFromFolders();
    void renameAndRemoveFolder();
    void disciplines();
    void disciplineFolders();
    void writeAndRead();
    void thumbnailsFilter();
    void realDocument();

private:
    static pdf::PDFDocument createDocument(const QStringList& labels);
    static pdf::PDFDocument addSheetBookmarks(const pdf::PDFDocument& document);
    static std::vector<QString> getTitles(const pdf::PDFOutlineItem* item);
    static std::vector<pdf::PDFInteger> getPages(const pdf::PDFPageFolders::Folders& folders, const QString& name);

    QTemporaryDir m_directory;
};

pdf::PDFDocument PageFoldersTest::createDocument(const QStringList& labels)
{
    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < labels.size(); ++i)
    {
        pdf::PDFPageContentStreamBuilder contentBuilder(&builder);
        QPainter* painter = contentBuilder.beginNewPage(QRectF(0, 0, 612, 396));
        painter->drawRect(QRectF(50, 50, 100 + 20 * i, 100));
        contentBuilder.end(painter);
    }

    pdf::PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("PageLabels");
    factory.beginDictionary();
    factory.beginDictionaryItem("Nums");
    factory.beginArray();
    for (int i = 0; i < labels.size(); ++i)
    {
        factory << pdf::PDFInteger(i);
        factory.beginDictionary();
        factory.beginDictionaryItem("P");
        factory << labels[i];
        factory.endDictionaryItem();
        factory.endDictionary();
    }
    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(builder.getCatalogReference(), factory.takeObject());
    return builder.build();
}

pdf::PDFDocument PageFoldersTest::addSheetBookmarks(const pdf::PDFDocument& document)
{
    // Bookmarks of the sheets at the top level (as Name Sheets writes them)
    QSharedPointer<pdf::PDFOutlineItem> root(new pdf::PDFOutlineItem());
    for (size_t i = 0; i < document.getCatalog()->getPageCount(); ++i)
    {
        QSharedPointer<pdf::PDFOutlineItem> item(new pdf::PDFOutlineItem());
        item->setTitle(QString("Sheet %1").arg(i + 1));
        item->setAction(pdf::PDFActionPtr(new pdf::PDFActionGoTo(pdf::PDFDestination::createFit(document.getCatalog()->getPage(i)->getPageReference()), pdf::PDFDestination())));
        root->addChild(item);
    }

    pdf::PDFDocumentBuilder builder(&document);
    builder.setOutline(root.data());
    return builder.build();
}

std::vector<QString> PageFoldersTest::getTitles(const pdf::PDFOutlineItem* item)
{
    std::vector<QString> titles;
    for (size_t i = 0; item && i < item->getChildCount(); ++i)
    {
        titles.push_back(item->getChild(i)->getTitle());
    }
    return titles;
}

std::vector<pdf::PDFInteger> PageFoldersTest::getPages(const pdf::PDFPageFolders::Folders& folders, const QString& name)
{
    for (const pdf::PDFPageFolders::Folder& folder : folders)
    {
        if (folder.name == name)
        {
            return folder.pages;
        }
    }
    return { -1 };
}

void PageFoldersTest::noFolders()
{
    const pdf::PDFDocument document = createDocument({ "E-101", "E-102", "C-1" });
    QVERIFY(pdf::PDFPageFolders::getFolders(&document).empty());
    QCOMPARE(pdf::PDFPageFolders::getUnfiledPages(&document, {}), std::vector<pdf::PDFInteger>({ 0, 1, 2 }));

    // Flat sheet bookmarks are no folders
    const pdf::PDFDocument bookmarked = addSheetBookmarks(document);
    QVERIFY(pdf::PDFPageFolders::getFolders(&bookmarked).empty());

    // Nothing to do
    QVERIFY(pdf::PDFPageFolders::moveToFolder(document, { 0 }, QString("  ")) == document);
    QVERIFY(pdf::PDFPageFolders::moveToFolder(document, { 7 }, QString("Electrical")) == document);
    QVERIFY(pdf::PDFPageFolders::removeFromFolders(document, { 0 }) == document);
    QVERIFY(pdf::PDFPageFolders::getFolders(nullptr).empty());
}

void PageFoldersTest::moveToFolder()
{
    const pdf::PDFDocument document = createDocument({ "E-101", "E-102", "C-1", "C-2" });

    // New folder at the end of the outline, bookmarks named by the page labels in the order of the pages
    pdf::PDFDocument changed = pdf::PDFPageFolders::moveToFolder(document, { 1, 0 }, QString("Electrical"));
    pdf::PDFPageFolders::Folders folders = pdf::PDFPageFolders::getFolders(&changed);
    QCOMPARE(folders.size(), size_t(1));
    QCOMPARE(folders.front().name, QString("Electrical"));
    QCOMPARE(folders.front().pages, std::vector<pdf::PDFInteger>({ 0, 1 }));
    const pdf::PDFOutlineItem* root = changed.getCatalog()->getOutlineRootPtr().get();
    QVERIFY(root);
    QCOMPARE(root->getChildCount(), size_t(1));
    QVERIFY(root->getChild(0)->isFontBold());
    QVERIFY(!root->getChild(0)->getAction());
    QCOMPARE(getTitles(root->getChild(0)), std::vector<QString>({ "E-101", "E-102" }));
    QCOMPARE(pdf::PDFPageFolders::getUnfiledPages(&changed, folders), std::vector<pdf::PDFInteger>({ 2, 3 }));

    // A page added to the folder goes among the bookmarks by its page (case of the name ignored)
    changed = pdf::PDFPageFolders::moveToFolder(changed, { 3, 2 }, QString("civil"));
    changed = pdf::PDFPageFolders::moveToFolder(changed, { 3 }, QString("ELECTRICAL"));
    folders = pdf::PDFPageFolders::getFolders(&changed);
    QCOMPARE(folders.size(), size_t(2));
    QCOMPARE(getPages(folders, "Electrical"), std::vector<pdf::PDFInteger>({ 0, 1, 3 }));
    QCOMPARE(getPages(folders, "civil"), std::vector<pdf::PDFInteger>({ 2 }));
    QCOMPARE(getTitles(changed.getCatalog()->getOutlineRootPtr()->getChild(0)), std::vector<QString>({ "E-101", "E-102", "C-2" }));

    // A page is in one folder only, a folder emptied by the move disappears
    changed = pdf::PDFPageFolders::moveToFolder(changed, { 2 }, QString("Electrical"));
    folders = pdf::PDFPageFolders::getFolders(&changed);
    QCOMPARE(folders.size(), size_t(1));
    QCOMPARE(getPages(folders, "Electrical"), std::vector<pdf::PDFInteger>({ 0, 1, 2, 3 }));
    QVERIFY(pdf::PDFPageFolders::getUnfiledPages(&changed, folders).empty());

    // Moving pages, which are already in the folder, changes nothing
    QVERIFY(pdf::PDFPageFolders::moveToFolder(changed, { 0, 1 }, QString("Electrical")) == changed);
}

void PageFoldersTest::sheetBookmarksMoved()
{
    const pdf::PDFDocument document = addSheetBookmarks(createDocument({ "1", "2", "3" }));
    const pdf::PDFDocument changed = pdf::PDFPageFolders::moveToFolder(document, { 0, 2 }, QString("Phase 1"));

    // The bookmarks of the sheets are moved, not duplicated
    const pdf::PDFOutlineItem* root = changed.getCatalog()->getOutlineRootPtr().get();
    QCOMPARE(getTitles(root), std::vector<QString>({ "Sheet 2", "Phase 1" }));
    QCOMPARE(getTitles(root->getChild(1)), std::vector<QString>({ "Sheet 1", "Sheet 3" }));
    QCOMPARE(root->getTotalCount(), size_t(4));
}

void PageFoldersTest::removeFromFolders()
{
    pdf::PDFDocument document = createDocument({ "E-101", "E-102", "C-1" });
    document = pdf::PDFPageFolders::moveToFolder(document, { 0, 1 }, QString("Electrical"));
    document = pdf::PDFPageFolders::moveToFolder(document, { 2 }, QString("Civil"));

    // Bookmarks go to the top level after the folders, the emptied folder is removed
    const pdf::PDFDocument changed = pdf::PDFPageFolders::removeFromFolders(document, { 1, 2 });
    const pdf::PDFPageFolders::Folders folders = pdf::PDFPageFolders::getFolders(&changed);
    QCOMPARE(folders.size(), size_t(1));
    QCOMPARE(getPages(folders, "Electrical"), std::vector<pdf::PDFInteger>({ 0 }));
    QCOMPARE(getTitles(changed.getCatalog()->getOutlineRootPtr().get()), std::vector<QString>({ "Electrical", "E-102", "C-1" }));
    QCOMPARE(pdf::PDFPageFolders::getUnfiledPages(&changed, folders), std::vector<pdf::PDFInteger>({ 1, 2 }));

    // Pages, which are in no folder, change nothing
    QVERIFY(pdf::PDFPageFolders::removeFromFolders(changed, { 1, 2 }) == changed);
}

void PageFoldersTest::renameAndRemoveFolder()
{
    pdf::PDFDocument document = createDocument({ "E-101", "E-102", "C-1" });
    document = pdf::PDFPageFolders::moveToFolder(document, { 0, 1 }, QString("Electrical"));
    document = pdf::PDFPageFolders::moveToFolder(document, { 2 }, QString("Civil"));

    pdf::PDFDocument renamed = pdf::PDFPageFolders::renameFolder(document, QString("electrical"), QString("Site Electrical"));
    QCOMPARE(getTitles(renamed.getCatalog()->getOutlineRootPtr().get()), std::vector<QString>({ "Site Electrical", "Civil" }));

    // Name of another folder, empty name and unknown folder are refused
    QVERIFY(pdf::PDFPageFolders::renameFolder(renamed, QString("Civil"), QString("site electrical")) == renamed);
    QVERIFY(pdf::PDFPageFolders::renameFolder(renamed, QString("Civil"), QString(" ")) == renamed);
    QVERIFY(pdf::PDFPageFolders::renameFolder(renamed, QString("Landscape"), QString("Other")) == renamed);

    // Bookmarks of a removed folder stay in its place
    const pdf::PDFDocument removed = pdf::PDFPageFolders::removeFolder(renamed, QString("Site Electrical"));
    QCOMPARE(getTitles(removed.getCatalog()->getOutlineRootPtr().get()), std::vector<QString>({ "E-101", "E-102", "Civil" }));
    QCOMPARE(pdf::PDFPageFolders::getFolders(&removed).size(), size_t(1));
    QVERIFY(pdf::PDFPageFolders::removeFolder(removed, QString("Site Electrical")) == removed);
}

void PageFoldersTest::disciplines()
{
    QCOMPARE(pdf::PDFPageFolders::getDiscipline("E-101"), QString("Electrical"));
    QCOMPARE(pdf::PDFPageFolders::getDiscipline("E1.01"), QString("Electrical"));
    QCOMPARE(pdf::PDFPageFolders::getDiscipline("EL-2"), QString("Electrical"));
    QCOMPARE(pdf::PDFPageFolders::getDiscipline("C09.2"), QString("Civil"));
    QCOMPARE(pdf::PDFPageFolders::getDiscipline("CS101"), QString("Civil"));
    QCOMPARE(pdf::PDFPageFolders::getDiscipline("L-100"), QString("Landscape"));
    QCOMPARE(pdf::PDFPageFolders::getDiscipline("LT-1"), QString("Lighting"));
    QCOMPARE(pdf::PDFPageFolders::getDiscipline("SL 2"), QString("Site Lighting"));
    QCOMPARE(pdf::PDFPageFolders::getDiscipline("PH-1"), QString("Photometrics"));
    QCOMPARE(pdf::PDFPageFolders::getDiscipline("A-201"), QString("Architectural"));
    QCOMPARE(pdf::PDFPageFolders::getDiscipline("s-1"), QString("Structural"));
    QCOMPARE(pdf::PDFPageFolders::getDiscipline("164"), QString());
    QCOMPARE(pdf::PDFPageFolders::getDiscipline("COVER"), QString());
    QCOMPARE(pdf::PDFPageFolders::getDiscipline("PAGE 1"), QString());
    QCOMPARE(pdf::PDFPageFolders::getDiscipline("K-1"), QString());

    // Sheet numbers of the page labels: AutoCAD labels, numbers written by Name Sheets, numbers with titles
    const pdf::PDFDocument document = createDocument({ "[1] Light LT-1", "E-101", "C2.1 GRADING PLAN", "Cover", "7" });
    QCOMPARE(pdf::PDFPageFolders::getSheetNumbers(&document), std::vector<QString>({ "LT-1", "E-101", "C2.1", QString(), QString() }));
}

void PageFoldersTest::disciplineFolders()
{
    const pdf::PDFDocument document = createDocument({ "Cover", "E-101", "C-1", "E-102", "LT-1" });
    const pdf::PDFDocument changed = pdf::PDFPageFolders::createDisciplineFolders(document, pdf::PDFPageFolders::getSheetNumbers(&document));
    const pdf::PDFPageFolders::Folders folders = pdf::PDFPageFolders::getFolders(&changed);

    // Folders in the order of their first sheets, the cover stays unfiled
    QCOMPARE(folders.size(), size_t(3));
    QCOMPARE(folders[0].name, QString("Electrical"));
    QCOMPARE(folders[0].pages, std::vector<pdf::PDFInteger>({ 1, 3 }));
    QCOMPARE(folders[1].name, QString("Civil"));
    QCOMPARE(folders[1].pages, std::vector<pdf::PDFInteger>({ 2 }));
    QCOMPARE(folders[2].name, QString("Lighting"));
    QCOMPARE(folders[2].pages, std::vector<pdf::PDFInteger>({ 4 }));
    QCOMPARE(pdf::PDFPageFolders::getUnfiledPages(&changed, folders), std::vector<pdf::PDFInteger>({ 0 }));

    // A second run changes nothing, a document without sheet numbers gets no folders
    QVERIFY(pdf::PDFPageFolders::createDisciplineFolders(changed, pdf::PDFPageFolders::getSheetNumbers(&changed)) == changed);
    const pdf::PDFDocument plain = createDocument({ "1", "2" });
    QVERIFY(pdf::PDFPageFolders::createDisciplineFolders(plain, pdf::PDFPageFolders::getSheetNumbers(&plain)) == plain);
}

void PageFoldersTest::writeAndRead()
{
    pdf::PDFDocument document = createDocument({ "E-101", "E-102", "C-1" });
    document = pdf::PDFPageFolders::moveToFolder(document, { 0, 1 }, QString("Electrical"));
    document = pdf::PDFPageFolders::moveToFolder(document, { 2 }, QString("Civil"));

    const QString fileName = m_directory.filePath("folders.pdf");
    pdf::PDFDocumentWriter writer(nullptr);
    QVERIFY(writer.write(fileName, &document, false));
    pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    const pdf::PDFDocument read = reader.readFromFile(fileName);
    QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);

    const pdf::PDFPageFolders::Folders folders = pdf::PDFPageFolders::getFolders(&read);
    QCOMPARE(folders.size(), size_t(2));
    QCOMPARE(getPages(folders, "Electrical"), std::vector<pdf::PDFInteger>({ 0, 1 }));
    QCOMPARE(getPages(folders, "Civil"), std::vector<pdf::PDFInteger>({ 2 }));
    QVERIFY(read.getCatalog()->getOutlineRootPtr()->getChild(0)->isFontBold());
}

void PageFoldersTest::thumbnailsFilter()
{
    pdf::PDFDocument document = createDocument({ "E-101", "C-1", "E-102", "Cover" });
    const QString fileName = m_directory.filePath("thumbnails.pdf");
    pdf::PDFDocumentWriter writer(nullptr);
    QVERIFY(writer.write(fileName, &document, false));

    auto window = std::make_unique<pdfviewer::PDFEditorMainWindow>();
    window->resize(1400, 900);
    window->show();
    QVERIFY(QTest::qWaitForWindowExposed(window.get()));

    pdfviewer::PDFProgramController* controller = window->getProgramController();
    controller->openDocument(fileName);
    QTRY_VERIFY_WITH_TIMEOUT(controller->getDocument() != nullptr, 10000);

    pdfviewer::PDFSidebarWidget* sidebar = window->findChild<pdfviewer::PDFSidebarWidget*>();
    QVERIFY(sidebar);
    pdfviewer::PDFPageOrganizerUI* organizer = sidebar->getPageOrganizer();
    QComboBox* comboBox = sidebar->findChild<QComboBox*>("thumbnailsFolderComboBox");
    QListView* thumbnails = sidebar->findChild<QListView*>("thumbnailsListView");
    QToolButton* folderButton = sidebar->findChild<QToolButton*>("thumbnailsFolderButton");
    QVERIFY(organizer && comboBox && thumbnails && folderButton);

    // Without folders the filter has only All Pages
    QTRY_COMPARE_WITH_TIMEOUT(thumbnails->model()->rowCount(), 4, 10000);
    QCOMPARE(comboBox->count(), 1);
    QVERIFY(!comboBox->isEnabled());

    // Folders by Discipline of the menu of the button
    QMenu* menu = folderButton->menu();
    QVERIFY(menu);
    QMetaObject::invokeMethod(menu, "aboutToShow");
    QAction* disciplineAction = menu->findChild<QAction*>("actionPagesFoldersByDiscipline");
    QVERIFY(disciplineAction && disciplineAction->isEnabled());
    QVERIFY(menu->findChild<QMenu*>("menuPagesMoveToFolder"));
    disciplineAction->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(pdf::PDFPageFolders::getFolders(controller->getDocument()).size(), size_t(2), 10000);

    // Filter: All Pages, Electrical (2), Civil (1), Not in a Folder (1)
    QTRY_COMPARE_WITH_TIMEOUT(comboBox->count(), 4, 10000);
    QVERIFY(comboBox->isEnabled());
    QCOMPARE(comboBox->itemText(1), QString("Electrical (2)"));
    QCOMPARE(comboBox->itemText(3), QString("Not in a Folder (1)"));
    comboBox->setCurrentIndex(1);
    QVERIFY(!thumbnails->isRowHidden(0) && thumbnails->isRowHidden(1) && !thumbnails->isRowHidden(2) && thumbnails->isRowHidden(3));
    comboBox->setCurrentIndex(3);
    QVERIFY(thumbnails->isRowHidden(0) && thumbnails->isRowHidden(1) && thumbnails->isRowHidden(2) && !thumbnails->isRowHidden(3));

    // The cover is moved into a new folder; the chosen filter stays and shows no pages now
    thumbnails->setFocus();
    thumbnails->selectionModel()->select(thumbnails->model()->index(3, 0), QItemSelectionModel::ClearAndSelect);
    QTRY_VERIFY_WITH_TIMEOUT(organizer->getSelectedPages() == std::vector<pdf::PDFInteger>({ 3 }), 5000);
    organizer->moveSelectedPagesToFolder("General");
    QTRY_COMPARE_WITH_TIMEOUT(pdf::PDFPageFolders::getFolders(controller->getDocument()).size(), size_t(3), 10000);
    QTRY_COMPARE_WITH_TIMEOUT(comboBox->count(), 5, 10000);
    QCOMPARE(comboBox->currentText(), QString("Not in a Folder (0)"));
    QTRY_VERIFY_WITH_TIMEOUT(thumbnails->isRowHidden(3), 5000);

    // Rename and remove the folder chosen in the filter
    comboBox->setCurrentIndex(comboBox->findData(QString("Civil")));
    QMetaObject::invokeMethod(menu, "aboutToShow");
    QVERIFY(menu->findChild<QAction*>("actionPagesRenameFolder"));
    QAction* removeAction = menu->findChild<QAction*>("actionPagesRemoveFolder");
    QVERIFY(removeAction);
    removeAction->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(pdf::PDFPageFolders::getFolders(controller->getDocument()).size(), size_t(2), 10000);
    QTRY_COMPARE_WITH_TIMEOUT(comboBox->currentIndex(), 0, 10000);
    QVERIFY(!thumbnails->isRowHidden(1));

    // Undo returns the folder
    QAction* undoAction = window->findChild<QAction*>("actionUndo");
    QVERIFY(undoAction);
    QTRY_VERIFY_WITH_TIMEOUT(undoAction->isEnabled(), 10000);
    undoAction->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(pdf::PDFPageFolders::getFolders(controller->getDocument()).size(), size_t(3), 10000);

    controller->closeDocument();
    window.reset();
}

void PageFoldersTest::realDocument()
{
    const QString fileName = qEnvironmentVariable("PDF4QT_PAGE_FOLDERS_TEST_FILE");
    if (fileName.isEmpty())
    {
        QSKIP("Set PDF4QT_PAGE_FOLDERS_TEST_FILE to a PDF file");
    }

    pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    const pdf::PDFDocument document = reader.readFromFile(fileName);
    QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);

    QElapsedTimer timer;
    timer.start();
    // Sheet numbers of the title blocks, where the page labels have none
    pdf::PDFCMSGeneric cms;
    pdf::PDFFontCache fontCache(pdf::DEFAULT_FONT_CACHE_LIMIT, pdf::DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    pdf::PDFICCProfileCache iccProfileCache;
    pdf::PDFOptionalContentActivity activity(&document, pdf::OCUsage::View, nullptr);
    pdf::PDFModifiedDocument modifiedDocument(const_cast<pdf::PDFDocument*>(&document), &activity);
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);
    fontCache.setCacheShrinkEnabled(nullptr, false);
    const pdf::PDFTextLayoutStorage storage = pdf::PDFRedactSearch::createTextLayouts(&document, &fontCache, &iccProfileCache, &cms, &activity, pdf::PDFMeshQualitySettings());
    const qint64 textElapsed = timer.restart();

    const std::vector<QString> numbers = pdf::PDFPageFolders::getSheetNumbers(&document, &storage);
    const pdf::PDFDocument changed = pdf::PDFPageFolders::createDisciplineFolders(document, numbers);
    const qint64 elapsed = timer.elapsed();
    qInfo().noquote() << QString("Text of the pages: %1 ms").arg(textElapsed);

    for (size_t i = 0; i < numbers.size(); ++i)
    {
        qInfo().noquote() << QString("Page %1: \"%2\" -> %3").arg(i + 1).arg(numbers[i], pdf::PDFPageFolders::getDiscipline(numbers[i]));
    }
    const pdf::PDFPageFolders::Folders folders = pdf::PDFPageFolders::getFolders(&changed);
    for (const pdf::PDFPageFolders::Folder& folder : folders)
    {
        qInfo().noquote() << QString("Folder %1: %2 pages").arg(folder.name).arg(folder.pages.size());
    }
    qInfo().noquote() << QString("Not in a folder: %1 pages, %2 ms").arg(pdf::PDFPageFolders::getUnfiledPages(&changed, folders).size()).arg(elapsed);
}

QTEST_MAIN(PageFoldersTest)

#include "tst_pagefolderstest.moc"
