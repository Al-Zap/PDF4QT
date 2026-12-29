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

#include "pdflongoperation.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfcompiler.h"
#include "pdfcms.h"
#include "pdfprogress.h"
#include "pdfdocumentbuilder.h"
#include "pdfwidgettool.h"
#include "pdfredact.h"
#include "pdfvisualcompare.h"
#include "pdfadvancedfindwidget.h"
#include "pdfprintdialog.h"
#include "pdffont.h"
#include "pdfconstants.h"

#include <QtTest>
#include <QAction>
#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QProgressDialog>
#include <QTableWidget>
#include <QMainWindow>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <stdexcept>

using namespace pdf;

class LongOperationTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void runOnWorkerThread();
    void runKeepsEventsFlowing();
    void busyDialogIsShown();
    void runRethrowsException();
    void runCancelled();
    void textLayoutsAreShared();
    void textLayoutRestartedAfterChange();
    void findGoesToFirstResultFromCurrentPage();
    void findEnterGoesToNextResult();
    void findShowAllResults();
    void findDrawingText();
    void advancedFindListsResults();
    void advancedFindClearsHighlights();
    void advancedFindRepeatsSearchAfterEdit();
    void findWholeWordsWithSymbols();
    void findWordDividedBySoftHyphen();
    void selectAllBeforeIndexing();
    void redactCancelled();
    void redactProgress();
    void compareMemoryBudget();
    void printPreviewDrawnInBackground();

private:
    using Entries = std::vector<std::pair<QByteArray, PDFObject>>;

    static PDFObject createDictionary(Entries entries);
    static PDFObjectReference addPage(PDFDocumentBuilder* builder, QRectF mediaBox, QByteArray content, PDFObject encoding = PDFObject::createName("WinAnsiEncoding"));

    /// Six pages, "TYPE A" on the pages 1, 3 and 4 (zero based 0, 2, 3), "TYPE B" on the others,
    /// \p lastPageText replaces the text of the last page, if it is not empty
    static PDFDocument createDocument(QByteArray lastPageText = QByteArray());
};

/// Widget with a document, a tool manager and a window for the find dialog
struct LongOperationFixture
{
    // The window is destroyed first, its threads compile pages of the document until then
    PDFDocument document;
    PDFCMSManager cms{ nullptr };
    PDFProgress progress{ nullptr };
    QMainWindow window;
    PDFWidget* widget = nullptr;
    PDFToolManager* toolManager = nullptr;
    QAction* selectAllAction = nullptr;

    explicit LongOperationFixture(PDFDocument documentToShow) :
        document(std::move(documentToShow))
    {
        widget = new PDFWidget(&cms, RendererEngine::QPainter, &window);
        window.setCentralWidget(widget);
        window.resize(1200, 900);
        widget->getDrawWidgetProxy()->setProgress(&progress);

        PDFToolManager::Actions actions;
        actions.findPrevAction = new QAction(&window);
        actions.findNextAction = new QAction(&window);
        actions.selectTextToolAction = new QAction(&window);
        actions.selectTableToolAction = new QAction(&window);
        actions.selectAllAction = new QAction(&window);
        selectAllAction = actions.selectAllAction;
        actions.deselectAction = new QAction(&window);
        actions.copyTextAction = new QAction(&window);
        actions.magnifierAction = new QAction(&window);
        actions.screenshotToolAction = new QAction(&window);
        actions.extractImageAction = new QAction(&window);
        toolManager = new PDFToolManager(widget->getDrawWidgetProxy(), actions, &window, &window);
        widget->setToolManager(toolManager);

        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        setDocument(PDFModifiedDocument(&document, nullptr));
    }

    void setDocument(PDFModifiedDocument modifiedDocument)
    {
        widget->setDocument(modifiedDocument, {});
        toolManager->setDocument(modifiedDocument);
    }

    PDFDrawWidgetProxy* proxy() const { return widget->getDrawWidgetProxy(); }
    std::vector<PDFInteger> currentPages() const { return widget->getDrawWidget()->getCurrentPages(); }
};

PDFObject LongOperationTest::createDictionary(Entries entries)
{
    PDFDictionaryBuilder dictionary;
    for (auto& entry : entries)
    {
        dictionary.addEntry(PDFInplaceOrMemoryString(entry.first), std::move(entry.second));
    }
    return PDFObject::createDictionary(std::move(dictionary));
}

PDFObjectReference LongOperationTest::addPage(PDFDocumentBuilder* builder, QRectF mediaBox, QByteArray content, PDFObject encoding)
{
    PDFObjectReference font = builder->addObject(createDictionary({ { "Type", PDFObject::createName("Font") },
                                                                    { "Subtype", PDFObject::createName("Type1") },
                                                                    { "BaseFont", PDFObject::createName("Helvetica") },
                                                                    { "Encoding", std::move(encoding) } }));

    PDFDictionaryBuilder streamDictionary;
    streamDictionary.addEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(content.size()));
    PDFObjectReference contentReference = builder->addObject(PDFObject::createStream(PDFStream(std::move(streamDictionary), std::move(content))));

    PDFObjectReference page = builder->appendPage(mediaBox);
    builder->mergeTo(page, createDictionary({ { "Resources", createDictionary({ { "Font", createDictionary({ { "F1", PDFObject::createReference(font) } }) } }) },
                                              { "Contents", PDFObject::createReference(contentReference) } }));
    return page;
}

PDFDocument LongOperationTest::createDocument(QByteArray lastPageText)
{
    PDFDocumentBuilder builder;
    const QRectF sheet(0, 0, 612, 792);
    QList<QByteArray> texts = { "TYPE A", "TYPE B", "TYPE A", "TYPE A", "TYPE B", "TYPE B" };
    if (!lastPageText.isEmpty())
    {
        texts.back() = lastPageText;
    }

    for (const QByteArray& text : texts)
    {
        addPage(&builder, sheet, QByteArray("BT /F1 24 Tf 100 600 Td (") + text + ") Tj ET\n");
    }
    return builder.build();
}

void LongOperationTest::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
}

void LongOperationTest::runOnWorkerThread()
{
    QWidget parent;
    PDFLongOperation operation(&parent, "Title", "Working...");

    Qt::HANDLE workerThread = nullptr;
    operation.setMaximum(10);
    QVERIFY(operation.run([&]()
    {
        workerThread = QThread::currentThreadId();
        for (int i = 0; i < 10; ++i)
        {
            operation.step();
        }
        operation.setLabelText("Still working...");
    }));

    QVERIFY(workerThread != nullptr);
    QVERIFY(workerThread != QThread::currentThreadId());
    QVERIFY(!operation.isOperationCancelled());
}

void LongOperationTest::runKeepsEventsFlowing()
{
    // The window is painted and the timers run, while the operation works
    QWidget parent;
    PDFLongOperation operation(&parent, "Title", "Working...");

    int timerTicks = 0;
    QTimer timer;
    timer.setInterval(20);
    connect(&timer, &QTimer::timeout, &timer, [&timerTicks]() { ++timerTicks; });
    timer.start();

    QVERIFY(operation.run([]() { QThread::msleep(600); }));
    QVERIFY2(timerTicks >= 5, qPrintable(QString::number(timerTicks)));
}

void LongOperationTest::busyDialogIsShown()
{
    QWidget parent;
    parent.show();
    QVERIFY(QTest::qWaitForWindowExposed(&parent));

    // Operation without a progress shows the dialog after the default delay
    PDFLongOperation operation(&parent, "Title", "Working...");
    QVERIFY(!PDFLongOperation::isAnyRunning());

    bool isRunning = false;
    bool isVisible = false;
    std::atomic_bool finish = false;
    QTimer timer;
    timer.setInterval(20);
    connect(&timer, &QTimer::timeout, &timer, [&]()
    {
        isRunning = PDFLongOperation::isAnyRunning();
        const QProgressDialog* dialog = parent.findChild<QProgressDialog*>("PDFLongOperationProgressDialog");
        if (dialog && dialog->isVisible())
        {
            isVisible = true;
            finish = true;
        }
    });
    timer.start();

    QElapsedTimer elapsed;
    elapsed.start();
    QVERIFY(operation.run([&]()
    {
        while (!finish && elapsed.elapsed() < 5000)
        {
            QThread::msleep(10);
        }
    }));
    QVERIFY(isRunning);
    QVERIFY(isVisible);
    QVERIFY(elapsed.elapsed() >= 300);
    QVERIFY(!PDFLongOperation::isAnyRunning());

    // A short operation shows no dialog
    isVisible = false;
    QVERIFY(operation.run([]() { QThread::msleep(100); }));
    QVERIFY(!isVisible);
}

void LongOperationTest::runRethrowsException()
{
    QWidget parent;
    PDFLongOperation operation(&parent, "Title", "Working...");

    bool caught = false;
    try
    {
        operation.run([]() { throw std::runtime_error("failure"); });
    }
    catch (const std::runtime_error& error)
    {
        caught = QString(error.what()) == "failure";
    }
    QVERIFY(caught);
}

void LongOperationTest::runCancelled()
{
    QWidget parent;
    parent.show();
    QVERIFY(QTest::qWaitForWindowExposed(&parent));

    PDFLongOperation operation(&parent, "Title", "Working...");
    operation.setMinimumDuration(0);

    // The Cancel button of the progress dialog is pressed, while the operation runs
    bool dialogFound = false;
    QTimer::singleShot(300, &parent, [&parent, &dialogFound]()
    {
        if (QProgressDialog* dialog = parent.findChild<QProgressDialog*>("PDFLongOperationProgressDialog"))
        {
            dialogFound = dialog->isVisible();
            if (QPushButton* cancelButton = dialog->findChild<QPushButton*>())
            {
                cancelButton->click();
            }
        }
    });

    std::atomic_bool noticed = false;
    QElapsedTimer elapsed;
    elapsed.start();
    const bool completed = operation.run([&]()
    {
        while (!operation.isOperationCancelled() && elapsed.elapsed() < 10000)
        {
            QThread::msleep(10);
        }
        noticed = operation.isOperationCancelled();
    });

    QVERIFY(dialogFound);
    QVERIFY(!completed);
    QVERIFY(noticed);
    QVERIFY(elapsed.elapsed() < 10000);
}

void LongOperationTest::textLayoutsAreShared()
{
    LongOperationFixture fixture(createDocument());

    std::optional<PDFTextLayoutStorage> ownedStorage;
    const PDFTextLayoutStorage* storage = PDFLongOperation::getTextLayouts(fixture.proxy(), &fixture.window, ownedStorage);
    QVERIFY(storage);
    QVERIFY(!ownedStorage.has_value());

    // The same text layouts as the text layouts of Find, created once
    QCOMPARE(storage, fixture.proxy()->getTextLayoutCompiler()->getTextLayoutStorage());
    QCOMPARE(storage->find("TYPE A", Qt::CaseSensitive, PDFTextFlow::SeparateBlocks).size(), size_t(3));
    QCOMPARE(PDFLongOperation::getTextLayouts(fixture.proxy(), &fixture.window, ownedStorage), storage);
}

void LongOperationTest::textLayoutRestartedAfterChange()
{
    // An annotation added while the text is indexed stops the indexing of the old document,
    // the text of the new document is indexed then (Find does not wait forever)
    PDFDocumentPointer changedDocument;
    LongOperationFixture fixture(createDocument());
    PDFAsynchronousTextLayoutCompiler* compiler = fixture.proxy()->getTextLayoutCompiler();

    compiler->makeTextLayout();
    QVERIFY(compiler->isTextLayoutRunning() || compiler->isTextLayoutReady());

    PDFDocumentModifier modifier(&fixture.document);
    modifier.getBuilder()->createAnnotationSquare(fixture.document.getCatalog()->getPage(0)->getPageReference(), QRectF(10, 10, 20, 20), 1.0, Qt::black, Qt::black, "Title", "Subject", "Contents");
    modifier.markAnnotationsChanged();
    QVERIFY(modifier.finalize());
    changedDocument = modifier.getDocument();
    fixture.setDocument(PDFModifiedDocument(changedDocument, nullptr, modifier.getFlags()));

    QTRY_VERIFY_WITH_TIMEOUT(compiler->isTextLayoutReady(), 20000);
    QCOMPARE(compiler->getTextLayoutStorage()->find("TYPE B", Qt::CaseSensitive, PDFTextFlow::SeparateBlocks).size(), size_t(3));
}

void LongOperationTest::findGoesToFirstResultFromCurrentPage()
{
    LongOperationFixture fixture(createDocument());
    fixture.proxy()->goToPage(1);
    QTRY_VERIFY(!fixture.currentPages().empty() && fixture.currentPages().front() == 1);

    PDFFindTextTool* findTool = fixture.toolManager->getFindTextTool();
    fixture.toolManager->setActiveTool(findTool);
    QLineEdit* findTextEdit = fixture.window.findChild<QLineEdit*>("findTextEdit");
    QVERIFY(findTextEdit);

    // Text is searched while it is typed, no Enter is needed
    QTest::keyClicks(findTextEdit, "type a");
    QTRY_COMPARE_WITH_TIMEOUT(findTool->getResultCount(), size_t(3), 20000);

    // First result at or after the current page (page 2) is on the page 3
    QCOMPARE(findTool->getSelectedResultIndex(), size_t(1));
    QTRY_VERIFY(std::find(fixture.currentPages().cbegin(), fixture.currentPages().cend(), PDFInteger(2)) != fixture.currentPages().cend());

    QLabel* statusLabel = fixture.window.findChild<QLabel*>("findStatusLabel");
    QVERIFY(statusLabel);
    QVERIFY2(statusLabel->text().contains("2") && statusLabel->text().contains("3"), qPrintable(statusLabel->text()));

    fixture.toolManager->setActiveTool(nullptr);
}

void LongOperationTest::findEnterGoesToNextResult()
{
    LongOperationFixture fixture(createDocument());

    PDFFindTextTool* findTool = fixture.toolManager->getFindTextTool();
    fixture.toolManager->setActiveTool(findTool);
    QLineEdit* findTextEdit = fixture.window.findChild<QLineEdit*>("findTextEdit");
    QVERIFY(findTextEdit);

    // Enter right after typing searches at once (also before the text is indexed)
    QTest::keyClicks(findTextEdit, "TYPE A");
    QTest::keyClick(findTextEdit, Qt::Key_Return);
    QTRY_COMPARE_WITH_TIMEOUT(findTool->getResultCount(), size_t(3), 20000);
    QCOMPARE(findTool->getSelectedResultIndex(), size_t(0));

    // Enter goes to the next result, the view follows
    QTest::keyClick(findTextEdit, Qt::Key_Return);
    QCOMPARE(findTool->getSelectedResultIndex(), size_t(1));
    QTRY_VERIFY(std::find(fixture.currentPages().cbegin(), fixture.currentPages().cend(), PDFInteger(2)) != fixture.currentPages().cend());

    QTest::keyClick(findTextEdit, Qt::Key_Enter, Qt::KeypadModifier);
    QCOMPARE(findTool->getSelectedResultIndex(), size_t(2));

    // Wraps around to the first result
    QTest::keyClick(findTextEdit, Qt::Key_Return);
    QCOMPARE(findTool->getSelectedResultIndex(), size_t(0));

    // Shift + Enter goes back
    QTest::keyClick(findTextEdit, Qt::Key_Return, Qt::ShiftModifier);
    QCOMPARE(findTool->getSelectedResultIndex(), size_t(2));

    // Changed text is a new search, nothing is found
    findTextEdit->clear();
    QTest::keyClicks(findTextEdit, "TYPE C");
    QTest::keyClick(findTextEdit, Qt::Key_Return);
    QTRY_COMPARE(findTool->getPhrase(), QString("TYPE C"));
    QCOMPARE(findTool->getResultCount(), size_t(0));
    QLabel* statusLabel = fixture.window.findChild<QLabel*>("findStatusLabel");
    QVERIFY(statusLabel);
    QVERIFY(!statusLabel->text().isEmpty());

    fixture.toolManager->setActiveTool(nullptr);
}

void LongOperationTest::findDrawingText()
{
    // AutoCAD draws the text of the SHX fonts by lines and writes the text into invisible
    // annotations - Find and Select Text see it at the place of the annotation
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 792, 612));
    builder.createAnnotationSquare(page, QRectF(100, 100, 110, 12), 0.0, QColor(), QColor(), "AutoCAD SHX Text", QString(), "POLE HEIGHT");
    builder.createAnnotationSquare(page, QRectF(100, 300, 12, 70), 0.0, QColor(), QColor(), "AutoCAD SHX Text", QString(), "SHEET LT-1");

    // Sheet rotated for displaying, the text reads from the left to the right of the displayed sheet
    const PDFObjectReference rotatedPage = builder.appendPage(QRectF(0, 0, 1728, 2592));
    builder.setPageRotation(rotatedPage, PageRotation::Rotate270);
    builder.createAnnotationSquare(rotatedPage, QRectF(285, 175, 17, 175), 0.0, QColor(), QColor(), "AutoCAD SHX Text", QString(), "LANCASTER COUNTY, PA");

    // A note of more lines is one annotation around all lines (multiline text of AutoCAD)
    const QRectF noteRect(1030, 776, 66, 106);
    builder.createAnnotationSquare(rotatedPage, noteRect, 0.0, QColor(), QColor(), "AutoCAD SHX Text", QString(),
                                   "LIGHT POLE BASES THAT ARE WITHIN 3' FROM FACE OF CURB OR EDGE OF PAVING/ GRAVEL SHALL HAVE CONCRETE BASE 30\" ABOVE GRADE");

    LongOperationFixture fixture(builder.build());
    PDFAsynchronousTextLayoutCompiler* compiler = fixture.proxy()->getTextLayoutCompiler();
    compiler->makeTextLayout();
    QTRY_VERIFY_WITH_TIMEOUT(compiler->isTextLayoutReady(), 20000);
    const PDFTextLayoutStorage* storage = compiler->getTextLayoutStorage();

    QCOMPARE(storage->find("pole height", Qt::CaseInsensitive, PDFTextFlow::SeparateBlocks).size(), size_t(1));
    QCOMPARE(storage->find("LT-1", Qt::CaseSensitive, PDFTextFlow::SeparateBlocks).size(), size_t(1));
    QCOMPARE(storage->find("LANCASTER COUNTY", Qt::CaseSensitive, PDFTextFlow::SeparateBlocks).size(), size_t(1));

    // Each annotation is one line of the text inside of its rectangle (words separated)
    auto getLines = [storage](PDFInteger pageIndex)
    {
        std::map<QString, QRectF> lines;
        const PDFTextLayout layout = storage->getTextLayout(pageIndex);
        for (const PDFTextBlock& block : layout.getTextBlocks())
        {
            for (const PDFTextLine& line : block.getLines())
            {
                QString text;
                QRectF boundingRect;
                const TextCharacter* previous = nullptr;
                for (const TextCharacter& character : line.getCharacters())
                {
                    if (previous && QLineF(previous->position, character.position).length() > previous->advance * 1.5)
                    {
                        text += QChar(' ');
                    }
                    text += character.character;
                    for (const QPointF& point : character.boundingBox.getPoints())
                    {
                        boundingRect = boundingRect.united(QRectF(point, QSizeF(0.001, 0.001)));
                    }
                    previous = &character;
                }
                lines[text] = boundingRect;
            }
        }
        return lines;
    };

    const std::map<QString, QRectF> lines = getLines(0);
    QCOMPARE(lines.size(), size_t(2));
    QVERIFY(lines.count("POLE HEIGHT"));
    QVERIFY(QRectF(99, 99, 112, 14).contains(lines.at("POLE HEIGHT")));
    QVERIFY(lines.at("POLE HEIGHT").width() > 100.0);

    // Tall rectangle - the text reads upwards
    QVERIFY(lines.count("SHEET LT-1"));
    QVERIFY(QRectF(99, 299, 14, 72).contains(lines.at("SHEET LT-1")));
    QVERIFY(lines.at("SHEET LT-1").height() > 60.0);

    const std::map<QString, QRectF> rotatedLines = getLines(1);
    QVERIFY2(rotatedLines.count("LANCASTER COUNTY, PA"), qPrintable(rotatedLines.empty() ? QString() : rotatedLines.begin()->first));
    QVERIFY(QRectF(284, 174, 19, 177).contains(rotatedLines.at("LANCASTER COUNTY, PA")));

    // The words of the note are wrapped into lines over the note, read from the left to the
    // right of the displayed sheet (along the y axis of the page rotated by 270 degrees) and
    // from its top (the largest x). As one line, the characters were thin bars next to the note.
    QCOMPARE(storage->find("CONCRETE", Qt::CaseSensitive, PDFTextFlow::SeparateBlocks).size(), size_t(1));
    QCOMPARE(storage->find("light pole", Qt::CaseInsensitive, PDFTextFlow::SeparateBlocks).size(), size_t(1));

    std::vector<std::pair<QString, QRectF>> noteLines;
    for (const auto& line : rotatedLines)
    {
        if (line.first != "LANCASTER COUNTY, PA")
        {
            noteLines.emplace_back(line.first, line.second);
        }
    }
    std::sort(noteLines.begin(), noteLines.end(), [](const auto& l, const auto& r) { return l.second.center().x() > r.second.center().x(); });
    QVERIFY2(noteLines.size() >= 4 && noteLines.size() <= 8, qPrintable(QString::number(noteLines.size())));
    QVERIFY2(noteLines.front().first.startsWith("LIGHT POLE"), qPrintable(noteLines.front().first));
    QVERIFY2(noteLines.back().first.endsWith("GRADE"), qPrintable(noteLines.back().first));

    QStringList noteWords;
    for (const auto& line : noteLines)
    {
        QVERIFY2(noteRect.adjusted(-1, -1, 1, 1).contains(line.second), qPrintable(line.first));
        QVERIFY2(line.second.height() > 2.0 * line.second.width(), qPrintable(line.first));
        QVERIFY2(line.second.width() > 3.0 && line.second.width() < 66.0 / 4.0, qPrintable(QString("%1: %2").arg(line.first).arg(line.second.width())));
        noteWords << line.first;
    }
    QCOMPARE(noteWords.join(QChar(' ')), QString("LIGHT POLE BASES THAT ARE WITHIN 3' FROM FACE OF CURB OR EDGE OF PAVING/ GRAVEL SHALL HAVE CONCRETE BASE 30\" ABOVE GRADE"));

    // The found word lies inside of the note
    const PDFFindResults noteResults = storage->find("CONCRETE", Qt::CaseSensitive, PDFTextFlow::SeparateBlocks);
    QCOMPARE(noteResults.front().textSelectionItems.front().first.pageIndex, PDFInteger(1));
}

void LongOperationTest::findShowAllResults()
{
    LongOperationFixture fixture(createDocument());

    PDFFindTextTool* findTool = fixture.toolManager->getFindTextTool();
    QString requestedPhrase;
    bool requestedCaseSensitive = true;
    connect(findTool, &PDFFindTextTool::showAllResultsRequested, findTool, [&](QString phrase, bool caseSensitive, bool wholeWords)
    {
        Q_UNUSED(wholeWords);
        requestedPhrase = phrase;
        requestedCaseSensitive = caseSensitive;
    });

    fixture.toolManager->setActiveTool(findTool);
    QLineEdit* findTextEdit = fixture.window.findChild<QLineEdit*>("findTextEdit");
    QPushButton* showAllButton = fixture.window.findChild<QPushButton*>("findShowAllButton");
    QVERIFY(findTextEdit);
    QVERIFY(showAllButton);

    QTest::keyClicks(findTextEdit, "TYPE B");
    QTRY_COMPARE_WITH_TIMEOUT(findTool->getResultCount(), size_t(3), 20000);
    showAllButton->click();
    QCOMPARE(requestedPhrase, QString("TYPE B"));
    QVERIFY(!requestedCaseSensitive);

    fixture.toolManager->setActiveTool(nullptr);
}

void LongOperationTest::advancedFindListsResults()
{
    LongOperationFixture fixture(createDocument());

    pdfviewer::PDFAdvancedFindWidget findWidget(fixture.proxy(), nullptr);
    findWidget.setDocument(PDFModifiedDocument(&fixture.document, nullptr));
    findWidget.show();

    findWidget.search("type a", false, false);
    QTRY_COMPARE_WITH_TIMEOUT(findWidget.getResultCount(), size_t(3), 20000);

    QTableWidget* table = findWidget.findChild<QTableWidget*>("resultsTableWidget");
    QVERIFY(table);
    QCOMPARE(table->rowCount(), 3);

    // Results in the order of the pages, the first one is selected and shown
    QCOMPARE(table->item(0, 0)->text(), QString("1"));
    QCOMPARE(table->item(1, 0)->text(), QString("3"));
    QCOMPARE(table->item(2, 0)->text(), QString("4"));
    QCOMPARE(table->currentRow(), 0);

    // Enter with the same phrase goes to the next result and the view follows
    QLineEdit* phraseEdit = findWidget.findChild<QLineEdit*>("searchPhraseEdit");
    QVERIFY(phraseEdit);
    QTest::keyClick(phraseEdit, Qt::Key_Return);
    QCOMPARE(table->currentRow(), 1);
    QTRY_VERIFY(std::find(fixture.currentPages().cbegin(), fixture.currentPages().cend(), PDFInteger(2)) != fixture.currentPages().cend());

    findWidget.selectResult(2);
    QTRY_VERIFY(std::find(fixture.currentPages().cbegin(), fixture.currentPages().cend(), PDFInteger(3)) != fixture.currentPages().cend());
}

void LongOperationTest::advancedFindClearsHighlights()
{
    LongOperationFixture fixture(createDocument());

    pdfviewer::PDFAdvancedFindWidget findWidget(fixture.proxy(), nullptr);
    findWidget.setDocument(PDFModifiedDocument(&fixture.document, nullptr));
    findWidget.show();

    // Color of the found text in the view, the text has a yellow or a blue background
    auto hasHighlight = [&fixture]()
    {
        const QImage image = fixture.widget->getDrawWidget()->getWidget()->grab().toImage();
        for (int y = 0; y < image.height(); ++y)
        {
            for (int x = 0; x < image.width(); ++x)
            {
                const QColor color = image.pixelColor(x, y);
                if (color.hsvSaturation() > 40 && color.value() > 100)
                {
                    return true;
                }
            }
        }
        return false;
    };
    QTest::qWait(300);
    QVERIFY(!hasHighlight());

    findWidget.search("TYPE A", false, false);
    QTRY_COMPARE_WITH_TIMEOUT(findWidget.getResultCount(), size_t(3), 20000);
    QTRY_VERIFY_WITH_TIMEOUT(hasHighlight(), 10000);

    QPushButton* clearButton = findWidget.findChild<QPushButton*>("clearButton");
    QVERIFY(clearButton);
    clearButton->click();
    QCOMPARE(findWidget.getResultCount(), size_t(0));
    QTRY_VERIFY_WITH_TIMEOUT(!hasHighlight(), 5000);
}

void LongOperationTest::advancedFindRepeatsSearchAfterEdit()
{
    LongOperationFixture fixture(createDocument());

    pdfviewer::PDFAdvancedFindWidget findWidget(fixture.proxy(), nullptr);
    findWidget.setDocument(PDFModifiedDocument(&fixture.document, nullptr));
    findWidget.show();

    findWidget.search("TYPE A", false, false);
    QTRY_COMPARE_WITH_TIMEOUT(findWidget.getResultCount(), size_t(3), 20000);
    fixture.proxy()->goToPage(4);
    QTRY_VERIFY(!fixture.currentPages().empty() && fixture.currentPages().front() == 4);

    // The text of the last page is edited, the results are found again and the view stays
    PDFDocument editedDocument = createDocument("TYPE A NEW");
    const PDFModifiedDocument modification(&editedDocument, nullptr, PDFModifiedDocument::PageContents);
    fixture.setDocument(modification);
    findWidget.setDocument(modification);
    QTRY_COMPARE_WITH_TIMEOUT(findWidget.getResultCount(), size_t(4), 20000);
    QCOMPARE(fixture.currentPages().front(), PDFInteger(4));

    // Another document has no results of the old one, and the panel does not say, that nothing was found
    PDFDocument otherDocument = createDocument();
    const PDFModifiedDocument opened(&otherDocument, nullptr);
    fixture.setDocument(opened);
    findWidget.setDocument(opened);
    QCOMPARE(findWidget.getResultCount(), size_t(0));
    QTabWidget* tabWidget = findWidget.findChild<QTabWidget*>("tabWidget");
    QVERIFY(tabWidget);
    for (int i = 0; i < tabWidget->count(); ++i)
    {
        QVERIFY2(!tabWidget->tabText(i).contains("(0)"), qPrintable(tabWidget->tabText(i)));
    }

    // A search started before the edit is finished after it
    findWidget.search("TYPE A", false, false);
    fixture.setDocument(modification);
    findWidget.setDocument(modification);
    QTRY_COMPARE_WITH_TIMEOUT(findWidget.getResultCount(), size_t(4), 20000);

    // Documents of this function are destroyed before the fixture
    fixture.setDocument(PDFModifiedDocument(&fixture.document, nullptr));
    findWidget.setDocument(PDFModifiedDocument(&fixture.document, nullptr));
}

void LongOperationTest::findWholeWordsWithSymbols()
{
    // Wire sizes, existing equipment and heights start or end with a symbol
    LongOperationFixture fixture(createDocument("#10 AWG #100 \\(E\\) POLE 30' A30"));

    pdfviewer::PDFAdvancedFindWidget findWidget(fixture.proxy(), nullptr);
    findWidget.setDocument(PDFModifiedDocument(&fixture.document, nullptr));
    findWidget.show();

    const QList<std::pair<QString, size_t>> phrases = { { "#10", 1 }, { "(E)", 1 }, { "30'", 1 }, { "POLE", 1 }, { "TYP", 0 }, { "TYPE", 5 } };
    for (const auto& phrase : phrases)
    {
        findWidget.search(phrase.first, true, true);
        QTRY_VERIFY_WITH_TIMEOUT(fixture.proxy()->getTextLayoutCompiler()->isTextLayoutReady(), 20000);
        QVERIFY2(findWidget.getResultCount() == phrase.second, qPrintable(QString("%1: %2").arg(phrase.first).arg(findWidget.getResultCount())));
    }

    // Find has the same rule
    PDFFindTextTool* findTool = fixture.toolManager->getFindTextTool();
    fixture.toolManager->setActiveTool(findTool);
    QLineEdit* findTextEdit = fixture.window.findChild<QLineEdit*>("findTextEdit");
    QVERIFY(findTextEdit);
    for (QCheckBox* checkBox : findTextEdit->window()->findChildren<QCheckBox*>())
    {
        checkBox->setChecked(true);
    }
    QTest::keyClicks(findTextEdit, "#10");
    QTRY_COMPARE_WITH_TIMEOUT(findTool->getPhrase(), QString("#10"), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(findTool->getResultCount(), size_t(1), 20000);
    fixture.toolManager->setActiveTool(nullptr);
}

void LongOperationTest::findWordDividedBySoftHyphen()
{
    // Character 1 is the soft hyphen, the word continues on the next line
    PDFObjectFactory encoding;
    encoding.beginDictionary();
    encoding.beginDictionaryItem("Type");
    encoding << WrapName("Encoding");
    encoding.endDictionaryItem();
    encoding.beginDictionaryItem("BaseEncoding");
    encoding << WrapName("WinAnsiEncoding");
    encoding.endDictionaryItem();
    encoding.beginDictionaryItem("Differences");
    encoding.beginArray();
    encoding << PDFInteger(1);
    encoding << WrapName("sfthyphen");
    encoding.endArray();
    encoding.endDictionaryItem();
    encoding.endDictionary();

    PDFDocumentBuilder builder;
    addPage(&builder, QRectF(0, 0, 612, 792), "BT /F1 24 Tf 100 600 Td (CON\\001) Tj 0 -28 Td (CRETE) Tj ET\n", encoding.takeObject());
    LongOperationFixture fixture(builder.build());

    PDFFindTextTool* findTool = fixture.toolManager->getFindTextTool();
    fixture.toolManager->setActiveTool(findTool);
    QLineEdit* findTextEdit = fixture.window.findChild<QLineEdit*>("findTextEdit");
    QVERIFY(findTextEdit);
    QTest::keyClicks(findTextEdit, "concrete");
    QTRY_COMPARE_WITH_TIMEOUT(findTool->getResultCount(), size_t(1), 20000);
    fixture.toolManager->setActiveTool(nullptr);
}

void LongOperationTest::selectAllBeforeIndexing()
{
    LongOperationFixture fixture(createDocument());
    PDFSelectTextTool* selectTool = fixture.toolManager->getSelectTextTool();
    QVERIFY(selectTool);

    fixture.toolManager->setActiveTool(selectTool);
    QVERIFY(!fixture.proxy()->getTextLayoutCompiler()->isTextLayoutReady());

    // The text is not read yet, all text is selected, when it is
    fixture.selectAllAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!selectTool->getSelectedText().isEmpty(), 20000);
    QCOMPARE(selectTool->getSelectedText().count("TYPE"), qsizetype(6));

    fixture.toolManager->setActiveTool(nullptr);
}

void LongOperationTest::redactCancelled()
{
    PDFDocument document = createDocument();
    PDFDocumentModifier modifier(&document);
    modifier.getBuilder()->createAnnotationRedact(document.getCatalog()->getPage(0)->getPageReference(), QRectF(90, 590, 200, 40), Qt::black, Qt::black);
    modifier.markAnnotationsChanged();
    QVERIFY(modifier.finalize());
    PDFDocumentPointer marked = modifier.getDocument();

    class CancelledControl : public PDFOperationControl
    {
    public:
        virtual bool isOperationCancelled() const override { return true; }
    };
    CancelledControl control;

    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    fontCache.setDocument(PDFModifiedDocument(marked.data(), nullptr));
    PDFCMSGeneric cms;
    PDFOptionalContentActivity activity(marked.data(), OCUsage::View, nullptr);
    PDFMeshQualitySettings meshQualitySettings;
    PDFRedact redact(marked.data(), &fontCache, nullptr, &cms, &activity, &meshQualitySettings, Qt::black);
    redact.setOperationControl(&control);
    const PDFDocument redacted = redact.perform(PDFRedact::KeepDocumentData);
    QCOMPARE(redacted.getCatalog()->getPageCount(), size_t(0));
    QCOMPARE(redact.getStatistics().markCount, 0);
}

void LongOperationTest::redactProgress()
{
    PDFDocument document = createDocument();
    PDFDocumentModifier modifier(&document);
    modifier.getBuilder()->createAnnotationRedact(document.getCatalog()->getPage(2)->getPageReference(), QRectF(90, 590, 200, 40), Qt::black, Qt::black);
    modifier.markAnnotationsChanged();
    QVERIFY(modifier.finalize());
    PDFDocumentPointer marked = modifier.getDocument();

    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    fontCache.setDocument(PDFModifiedDocument(marked.data(), nullptr));
    PDFCMSGeneric cms;
    PDFOptionalContentActivity activity(marked.data(), OCUsage::View, nullptr);
    PDFMeshQualitySettings meshQualitySettings;
    PDFRedact redact(marked.data(), &fontCache, nullptr, &cms, &activity, &meshQualitySettings, Qt::black);

    // Redaction on a worker thread of the long operation, with the progress of the pages
    QWidget parent;
    PDFLongOperation operation(&parent, "Apply Redactions", "Applying...");
    std::vector<size_t> progress;
    redact.setOperationControl(&operation);
    redact.setProgressCallback([&progress, &operation](size_t processed, size_t total) { progress.push_back(processed); operation.setProgress(qint64(processed), qint64(total)); });

    PDFDocument redacted;
    QVERIFY(operation.run([&]() { redacted = redact.perform(PDFRedact::KeepDocumentData); }));
    QCOMPARE(redacted.getCatalog()->getPageCount(), size_t(6));
    QCOMPARE(redact.getStatistics().markCount, 1);
    QCOMPARE(progress.size(), size_t(6));
    QCOMPARE(progress.front(), size_t(0));
    QCOMPARE(progress.back(), size_t(5));
}

void LongOperationTest::compareMemoryBudget()
{
    PDFDocument oldDocument = createDocument();
    PDFDocument newDocument = createDocument("TYPE C WAS CHANGED");
    const PDFDocument* changed = &newDocument;

    PDFVisualCompareSettings settings;
    settings.resolution = 72.0;
    settings.alignment = PDFVisualCompareSettings::Alignment::PageOrigin;

    PDFVisualCompare compare(&oldDocument, changed, settings);

    // Images of both pages at 72 ppi (one pixel per point), and the grid of the cells
    // grouping the changes
    const qint64 imageBytes = qint64(612) * 792 * 22;
    const qint64 cellSize = settings.toPixels(settings.mergeDistanceMM);
    QVERIFY(cellSize > 1);
    const qint64 expectedBytes = imageBytes + qint64(612) * 792 / (cellSize * cellSize) * 36;
    QCOMPARE(compare.estimateMemory({ 0, 0 }), expectedBytes);
    QCOMPARE(compare.estimateMemory({ -1, 0 }), expectedBytes);

    const PDFVisualCompareResult result = compare.compare(compare.createPagePairs());

    // Budget for less than one pair: pairs are compared one by one, with the same result
    settings.memoryBudget = 1;
    PDFVisualCompare compareOneByOne(&oldDocument, changed, settings);
    const PDFVisualCompareResult resultOneByOne = compareOneByOne.compare(compareOneByOne.createPagePairs());

    QCOMPARE(resultOneByOne.pages.size(), size_t(6));
    QCOMPARE(resultOneByOne.pages.size(), result.pages.size());
    QCOMPARE(resultOneByOne.getChangeCount(), result.getChangeCount());
    QCOMPARE(resultOneByOne.getChangedPageCount(), size_t(1));
    for (size_t i = 0; i < result.pages.size(); ++i)
    {
        QCOMPARE(resultOneByOne.pages[i].newPageIndex, result.pages[i].newPageIndex);
        QCOMPARE(resultOneByOne.pages[i].changes.size(), result.pages[i].changes.size());
    }
}

void LongOperationTest::printPreviewDrawnInBackground()
{
    LongOperationFixture fixture(createDocument());

    pdfviewer::PDFPrintDialog dialog(&fixture.document, 0, fixture.proxy(), QPrinter::HighResolution, nullptr);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));

    pdfviewer::PDFPrintPreviewWidget* preview = dialog.findChild<pdfviewer::PDFPrintPreviewWidget*>("printPreviewWidget");
    QVERIFY(preview);

    // The preview is drawn in the background and shown, when it is ready
    QTRY_VERIFY_WITH_TIMEOUT(!preview->isRendering(), 20000);
    QImage image = preview->grab().toImage();
    QVERIFY(!image.isNull());

    // Image of the paper (drawn now, if it is not ready) has the text of the page
    const QImage paper = preview->getPaperImage();
    QVERIFY(!paper.isNull());
    bool hasInk = false;
    for (int y = 0; y < paper.height() && !hasInk; ++y)
    {
        for (int x = 0; x < paper.width(); ++x)
        {
            if (qGray(paper.pixel(x, y)) < 128)
            {
                hasInk = true;
                break;
            }
        }
    }
    QVERIFY(hasInk);
}

QTEST_MAIN(LongOperationTest)

#include "tst_longoperationtest.moc"
