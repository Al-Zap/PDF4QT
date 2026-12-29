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

#include "pdfeditortabwindow.h"
#include "pdfrecentfilemanager.h"
#include "pdfrecoverymanager.h"
#include "pdflastviewkeeper.h"
#include "pdfeditormainwindow.h"
#include "pdfprogramcontroller.h"
#include "pdfviewersettings.h"
#include "pdfsplitviewwidget.h"
#include "pdfribbon.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentwriter.h"
#include "pdfdocumentreader.h"
#include "pdfadvancedtools.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfplugin.h"

#include <QDockWidget>
#include <QStatusBar>
#include <QtTest>
#include <QAction>
#include <QCheckBox>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QLabel>
#include <QTimer>
#include <QPainter>
#include <QPdfWriter>
#include <QMessageBox>
#include <QAbstractButton>
#include <QPlainTextEdit>
#include <QSplitter>
#include <QScrollBar>
#include <QTabWidget>
#include <QTabBar>
#include <QToolBar>
#include <QToolButton>

#include <cmath>
#include <set>

/// Tests of the window of the editor with several documents in tabs (PDFEditorTabWindow)
/// and of the split view of the editor (PDFSplitViewWidget): documents opened in tabs
/// (an opened document is shown, empty tab reused), documents requested from an editor
/// (open dialog, recent files, results of the dialogs) go to new tabs, own instances
/// of the plugins for each tab, closing of the tabs, split view with the same document
/// (follows the edits) and with another file (synchronized zoom and scrolling), options
/// changed in one tab used in all tabs and kept, when the window is closed, documents
/// opened at the place where they were left (PDFLastViewKeeper).
class EditorTabsTest : public QObject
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

    void documentsOpenInTabs();
    void tabsAreUnderTheRibbon();
    void titleShowsFileName();
    void ampersandInFileName();
    void requestedDocumentsOpenInNewTabs();
    void documentsOpenedAtOnce();
    void windowClosedDuringReading();
    void changedFileIsReadAgain();
    void replacedFileIsRefreshed();
    void outputFileIsChecked();
    void typedTextIsSaved();
    void editedPageContentIsNotLost();
    void eachTabHasOwnPlugins();
    void closeActionClosesTab();
    void closingBackgroundTabKeepsCurrentTab();
    void closedBackgroundTabKeepsCurrentTab();
    void nextAndPreviousTab();
    void panelsStayOpenInOtherTabs();
    void windowClosesAllTabs();
    void optionsAreSharedByTabs();
    void splitViewShowsSameDocument();
    void splitViewFollowsEdits();
    void splitViewSynchronizesOtherFile();
    void splitViewIsClosed();
    void recentFilesAreSavedAtOnce();
    void recentFilesArePinned();
    void recoveryOfMovedDocumentIsNotForgotten();
    void failedRecoveryCopyIsWrittenAgain();
    void documentOpensWhereItWasLeft_data();
    void documentOpensWhereItWasLeft();
    void placeOfBackgroundTabIsKept();
    void placeIsKeptUntilTheViewIsMoved();
    void requestedPlaceWinsOverTheLastOne();
    void placeOfChangedFile();
    void lastViewsInSettings();

private:
    using ViewState = pdf::PDFDrawWidgetProxy::ViewState;

    static pdf::PDFDrawWidgetProxy* getProxy(pdfviewer::PDFEditorMainWindow* editor) { return editor->getProgramController()->getPdfWidget()->getDrawWidgetProxy(); }

    /// Same sheet, zoom and point in the center of the view (within a few pixels)
    static bool isSamePlace(const ViewState& left, const ViewState& right);
    static QByteArray getText(const ViewState& state);

    /// Opens the document and waits until the view has its final size (the thumbnails
    /// panel appears after the document is set and makes the view narrower)
    void openAndSettle(const QString& fileName);

    /// Returns the displayed place, when the scroll bars are laid out
    ViewState getSettledView();

    void createWindow();
    void openAndWait(const QString& fileName);
    static bool hasDocument(pdfviewer::PDFEditorMainWindow* editor);
    static void addAnnotation(pdfviewer::PDFEditorMainWindow* editor);
    static std::set<QAction*> getPluginActionsInRibbon(pdfviewer::PDFEditorMainWindow* editor);
    static QString writeDocument(const QString& fileName, int pageCount, QSizeF pageSize, QString title = QString(), bool displayTitle = false);

    /// Writes a document with a text on its page
    static void writeTextDocument(const QString& fileName);

    /// Answers the next message box by the button, returns its text, when it was shown
    static std::shared_ptr<QString> answerMessageBox(QMessageBox::StandardButton button);

    QTemporaryDir m_directory;
    QString m_fileA;
    QString m_fileB;
    QString m_fileC;
    std::unique_ptr<pdfviewer::PDFEditorTabWindow> m_window;
};

void EditorTabsTest::initTestCase()
{
    QVERIFY(m_directory.isValid());

    // Settings of the application are not touched by the test
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("PDF4QT-UnitTests");
    QCoreApplication::setApplicationName("PDF4QT Editor Tabs Test");
    QSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName()).clear();

    // Recovery copies of an interrupted run would be offered by a message box
    QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).removeRecursively();

    m_fileA = writeDocument(m_directory.filePath("a.pdf"), 12, QSizeF(595, 842));
    m_fileB = writeDocument(m_directory.filePath("b.pdf"), 12, QSizeF(595, 842));
    m_fileC = writeDocument(m_directory.filePath("c.pdf"), 3, QSizeF(842, 595));
    QVERIFY(!m_fileA.isEmpty() && !m_fileB.isEmpty() && !m_fileC.isEmpty());
}

void EditorTabsTest::cleanup()
{
    if (m_window)
    {
        // Edited documents are closed without the question about saving
        for (int i = 0; i < m_window->getEditorCount(); ++i)
        {
            m_window->getEditor(i)->getProgramController()->closeDocument();
        }
        m_window->close();
        m_window.reset();
    }
}

QString EditorTabsTest::writeDocument(const QString& fileName, int pageCount, QSizeF pageSize, QString title, bool displayTitle)
{
    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < pageCount; ++i)
    {
        builder.appendPage(QRectF(QPointF(0, 0), pageSize));
    }

    if (!title.isEmpty())
    {
        builder.setDocumentTitle(title);
    }

    if (displayTitle)
    {
        pdf::PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("ViewerPreferences");
        factory.beginDictionary();
        factory.beginDictionaryItem("DisplayDocTitle");
        factory << true;
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(builder.getCatalogReference(), factory.takeObject());
    }
    pdf::PDFDocument document = builder.build();

    pdf::PDFDocumentWriter writer(nullptr);
    if (!writer.write(fileName, &document, false))
    {
        return QString();
    }
    return fileName;
}

std::shared_ptr<QString> EditorTabsTest::answerMessageBox(QMessageBox::StandardButton button)
{
    std::shared_ptr<QString> text = std::make_shared<QString>();
    QTimer* timer = new QTimer(qApp);
    connect(timer, &QTimer::timeout, timer, [timer, text, button]()
    {
        if (QMessageBox* messageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
        {
            *text = messageBox->text();
            timer->stop();
            timer->deleteLater();
            if (QAbstractButton* messageButton = messageBox->button(button))
            {
                messageButton->click();
            }
            else
            {
                messageBox->reject();
            }
        }
    });
    timer->start(10);
    return text;
}

void EditorTabsTest::createWindow()
{
    m_window = std::make_unique<pdfviewer::PDFEditorTabWindow>();

    // The first start of the application is maximized
    m_window->setWindowState(Qt::WindowNoState);
    m_window->resize(1400, 900);
    m_window->show();
    QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
    QCOMPARE(m_window->getEditorCount(), 1);
    QVERIFY(!m_window->getCurrentEditor()->isWindow());
}

void EditorTabsTest::openAndWait(const QString& fileName)
{
    m_window->openDocument(fileName);
    QTRY_VERIFY_WITH_TIMEOUT(hasDocument(m_window->getCurrentEditor()), 10000);
}

bool EditorTabsTest::hasDocument(pdfviewer::PDFEditorMainWindow* editor)
{
    return editor && editor->getProgramController()->getDocument() != nullptr;
}

void EditorTabsTest::addAnnotation(pdfviewer::PDFEditorMainWindow* editor)
{
    pdf::PDFDocument* document = editor->getProgramController()->getDocument();
    pdf::PDFDocumentModifier modifier(document);
    modifier.getBuilder()->createAnnotationSquare(document->getCatalog()->getPage(0)->getPageReference(), QRectF(50, 50, 100, 100), 1.0, Qt::yellow, Qt::black, "Title", "Subject", "Contents");
    modifier.markAnnotationsChanged();
    QVERIFY(modifier.finalize());
    editor->getProgramController()->onDocumentModified(pdf::PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
}

std::set<QAction*> EditorTabsTest::getPluginActionsInRibbon(pdfviewer::PDFEditorMainWindow* editor)
{
    std::set<QAction*> actions;
    for (pdfviewer::PDFRibbonButton* button : editor->getRibbon()->findChildren<pdfviewer::PDFRibbonButton*>())
    {
        QAction* action = button->getAction();
        if (action && qobject_cast<pdf::PDFPlugin*>(action->parent()))
        {
            actions.insert(action);
        }
    }
    return actions;
}

void EditorTabsTest::documentsOpenInTabs()
{
    createWindow();
    QTabWidget* tabWidget = m_window->getTabWidget();
    QCOMPARE(tabWidget->tabText(0), tr("New Tab"));

    // The empty tab is used for the first document
    openAndWait(m_fileA);
    QCOMPARE(m_window->getEditorCount(), 1);
    QCOMPARE(tabWidget->tabText(0), QString("a.pdf"));
    QVERIFY(m_window->windowTitle().startsWith("a.pdf"));

    // Next document goes to a new tab
    openAndWait(m_fileB);
    QCOMPARE(m_window->getEditorCount(), 2);
    QCOMPARE(tabWidget->currentIndex(), 1);
    QCOMPARE(tabWidget->tabText(1), QString("b.pdf"));
    QVERIFY(m_window->windowTitle().startsWith("b.pdf"));

    // A document, which is already opened, is shown (also by another path to the file)
    m_window->openDocument(QDir(m_directory.path()).filePath("./a.pdf"));
    QCOMPARE(m_window->getEditorCount(), 2);
    QCOMPARE(tabWidget->currentIndex(), 0);
    QVERIFY(m_window->windowTitle().startsWith("a.pdf"));

    // Each tab has its own document and its own draw widget
    QVERIFY(m_window->getEditor(0)->getProgramController()->getDocument() != m_window->getEditor(1)->getProgramController()->getDocument());
    QVERIFY(m_window->getEditor(0)->getProgramController()->getPdfWidget() != m_window->getEditor(1)->getProgramController()->getPdfWidget());
}

void EditorTabsTest::tabsAreUnderTheRibbon()
{
    createWindow();
    QTabWidget* tabWidget = m_window->getTabWidget();
    openAndWait(m_fileA);
    openAndWait(m_fileB);
    QCOMPARE(m_window->getEditorCount(), 2);

    // The tab bar of the tab widget (above the ribbon) is not shown
    QVERIFY(!tabWidget->tabBar()->isVisible());

    // Each editor shows the tabs of all documents just under its ribbon, above the page
    pdfviewer::PDFEditorMainWindow* editor = m_window->getCurrentEditor();
    QTabBar* tabBar = pdfviewer::PDFEditorTabWindow::getDocumentTabBar(editor);
    QVERIFY(tabBar);
    QTRY_VERIFY(tabBar->isVisible());
    QCOMPARE(tabBar->count(), 2);
    QCOMPARE(tabBar->tabText(0), QString("a.pdf"));
    QCOMPARE(tabBar->tabText(1), QString("b.pdf"));
    QCOMPARE(tabBar->currentIndex(), 1);

    QWidget* ribbon = editor->getRibbon();
    QVERIFY(ribbon);
    const int ribbonBottom = ribbon->mapTo(editor, QPoint(0, ribbon->height())).y();
    const int tabBarTop = tabBar->mapTo(editor, QPoint(0, 0)).y();
    const int tabBarBottom = tabBar->mapTo(editor, QPoint(0, tabBar->height())).y();
    QVERIFY2(tabBarTop >= ribbonBottom && tabBarTop <= ribbonBottom + 8, qPrintable(QString("Ribbon ends at %1, tabs start at %2").arg(ribbonBottom).arg(tabBarTop)));
    QWidget* pdfWidget = editor->getProgramController()->getPdfWidget();
    QVERIFY(pdfWidget->mapTo(editor, QPoint(0, 0)).y() >= tabBarBottom);

    // A click on a tab shows its document
    QTest::mouseClick(tabBar, Qt::LeftButton, Qt::NoModifier, tabBar->tabRect(0).center());
    QCOMPARE(tabWidget->currentIndex(), 0);
    pdfviewer::PDFEditorMainWindow* firstEditor = m_window->getCurrentEditor();
    QTabBar* firstTabBar = pdfviewer::PDFEditorTabWindow::getDocumentTabBar(firstEditor);
    QTRY_VERIFY(firstTabBar->isVisible());
    QCOMPARE(firstTabBar->currentIndex(), 0);
    QCOMPARE(tabBar->currentIndex(), 0);

    // Moved tab moves the documents
    firstTabBar->moveTab(0, 1);
    QCOMPARE(tabWidget->tabText(0), QString("b.pdf"));
    QCOMPARE(tabWidget->tabText(1), QString("a.pdf"));
    QCOMPARE(m_window->getEditor(1), firstEditor);
    QCOMPARE(tabBar->tabText(0), QString("b.pdf"));
    QCOMPARE(tabBar->tabText(1), QString("a.pdf"));

    // The close button closes the document of its tab
    Q_EMIT firstTabBar->tabCloseRequested(0);
    QTRY_COMPARE(m_window->getEditorCount(), 1);
    QCOMPARE(m_window->getCurrentEditor(), firstEditor);
    QCOMPARE(firstTabBar->count(), 1);
    QCOMPARE(firstTabBar->tabText(0), QString("a.pdf"));
}

void EditorTabsTest::titleShowsFileName()
{
    // Title of the document is often meaningless ("untitled", name of a CAD layout),
    // so the window shows the name of the file, unless the document asks for its title
    const QString untitledFile = writeDocument(m_directory.filePath("site plan.pdf"), 1, QSizeF(595, 842), "untitled");
    const QString titledFile = writeDocument(m_directory.filePath("titled.pdf"), 1, QSizeF(595, 842), "Spec Sheet", true);
    QVERIFY(!untitledFile.isEmpty() && !titledFile.isEmpty());

    createWindow();
    openAndWait(untitledFile);
    QVERIFY2(m_window->windowTitle().startsWith("site plan.pdf"), qPrintable(m_window->windowTitle()));
    QVERIFY(!m_window->windowTitle().contains("untitled"));

    openAndWait(titledFile);
    QVERIFY2(m_window->windowTitle().startsWith("Spec Sheet"), qPrintable(m_window->windowTitle()));
}

void EditorTabsTest::ampersandInFileName()
{
    // "E&S.pdf" was shown as "ES.pdf" with an underlined letter
    const QString fileName = m_directory.filePath("E&S.pdf");
    QFile::remove(fileName);
    QVERIFY(QFile::copy(m_fileA, fileName));

    createWindow();
    openAndWait(fileName);
    QCOMPARE(m_window->getTabWidget()->tabText(0), QString("E&&S.pdf"));
    QVERIFY(m_window->windowTitle().contains("E&S.pdf"));
}

void EditorTabsTest::requestedDocumentsOpenInNewTabs()
{
    createWindow();

    // The empty tab opens the requested document itself
    pdfviewer::PDFEditorMainWindow* first = m_window->getCurrentEditor();
    first->getProgramController()->requestOpenDocument(m_fileA);
    QTRY_VERIFY_WITH_TIMEOUT(hasDocument(first), 10000);
    QCOMPARE(m_window->getEditorCount(), 1);

    // A tab with a document opens the requested document in a new tab
    first->getProgramController()->requestOpenDocument(m_fileC);
    QCOMPARE(m_window->getEditorCount(), 2);
    pdfviewer::PDFEditorMainWindow* second = m_window->getEditor(1);
    QCOMPARE(m_window->getCurrentEditor(), second);
    QTRY_VERIFY_WITH_TIMEOUT(hasDocument(second), 10000);
    QCOMPARE(second->getProgramController()->getDocument()->getCatalog()->getPageCount(), size_t(3));
    QCOMPARE(first->getProgramController()->getDocument()->getCatalog()->getPageCount(), size_t(12));

    // A document opened in another tab is shown
    second->getProgramController()->requestOpenDocument(m_fileA);
    QCOMPARE(m_window->getEditorCount(), 2);
    QCOMPARE(m_window->getCurrentEditor(), first);
}

void EditorTabsTest::documentsOpenedAtOnce()
{
    // More files of the command line (or dropped files) are opened without waiting for the first one
    createWindow();
    m_window->openDocument(m_fileA);
    QVERIFY(!m_window->getEditor(0)->getProgramController()->canClose());
    m_window->openDocument(m_fileB);
    m_window->openDocument(m_fileC);
    QCOMPARE(m_window->getEditorCount(), 3);

    for (int i = 0; i < 3; ++i)
    {
        QTRY_VERIFY_WITH_TIMEOUT(hasDocument(m_window->getEditor(i)), 10000);
    }
    const QStringList fileNames = { m_fileA, m_fileB, m_fileC };
    for (int i = 0; i < 3; ++i)
    {
        pdfviewer::PDFProgramController* programController = m_window->getEditor(i)->getProgramController();
        QVERIFY(pdfviewer::PDFProgramController::isSameFile(programController->getOriginalFileName(), fileNames[i]));
        QCOMPARE(programController->getDocument()->getCatalog()->getPageCount(), size_t(i == 2 ? 3 : 12));
        QTRY_VERIFY_WITH_TIMEOUT(programController->canClose(), 10000);
    }

    // The same tab doesn't read two documents at once
    pdfviewer::PDFProgramController* programController = m_window->getEditor(2)->getProgramController();
    programController->openDocument(m_fileA);
    programController->openDocument(m_fileB);
    QTRY_COMPARE_WITH_TIMEOUT(programController->getDocument() ? programController->getDocument()->getCatalog()->getPageCount() : size_t(0), size_t(12), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(programController->canClose(), 10000);
    QVERIFY(pdfviewer::PDFProgramController::isSameFile(programController->getOriginalFileName(), m_fileA));
}

void EditorTabsTest::windowClosedDuringReading()
{
    createWindow();
    m_window->openDocument(m_fileA);
    QVERIFY(!m_window->close());

    // The window is destroyed (end of the session)
    m_window.reset();
    QTest::qWait(50);
}

void EditorTabsTest::changedFileIsReadAgain()
{
    const QString fileName = writeDocument(m_directory.filePath("changed.pdf"), 2, QSizeF(595, 842));
    createWindow();
    openAndWait(fileName);
    openAndWait(m_fileB);
    pdfviewer::PDFProgramController* programController = m_window->getEditor(0)->getProgramController();
    auto getPageCount = [programController]() { return programController->getDocument() ? programController->getDocument()->getCatalog()->getPageCount() : size_t(0); };
    QCOMPARE(getPageCount(), size_t(2));
    QVERIFY(!programController->isFileChangedOnDisk());

    // Unchanged file is just shown
    m_window->openDocument(fileName);
    QCOMPARE(m_window->getCurrentEditor(), m_window->getEditor(0));
    QVERIFY(programController->canClose());

    // A command has written a new document into the file, its tab shows the new document
    m_window->getTabWidget()->setCurrentIndex(1);
    QVERIFY(!writeDocument(fileName, 5, QSizeF(595, 842)).isEmpty());
    QVERIFY(programController->isFileChangedOnDisk());
    m_window->getEditor(1)->getProgramController()->requestOpenDocument(fileName);
    QCOMPARE(m_window->getEditorCount(), 2);
    QCOMPARE(m_window->getCurrentEditor(), m_window->getEditor(0));
    QTRY_COMPARE_WITH_TIMEOUT(getPageCount(), size_t(5), 10000);
    QVERIFY(!programController->isFileChangedOnDisk());

    // Unsaved changes are kept, unless the user agrees with the new file
    QTRY_VERIFY(programController->canClose());
    addAnnotation(m_window->getEditor(0));
    QVERIFY(programController->isDocumentModified());
    QVERIFY(!writeDocument(fileName, 7, QSizeF(595, 842)).isEmpty());
    std::shared_ptr<QString> question = answerMessageBox(QMessageBox::No);
    m_window->openDocument(fileName);
    QVERIFY(question->contains("unsaved changes"));
    QCOMPARE(getPageCount(), size_t(5));
    QVERIFY(programController->isDocumentModified());

    question = answerMessageBox(QMessageBox::Yes);
    m_window->openDocument(fileName);
    QVERIFY(question->contains("unsaved changes"));
    QTRY_COMPARE_WITH_TIMEOUT(getPageCount(), size_t(7), 10000);
    QVERIFY(!programController->isDocumentModified());
}

void EditorTabsTest::replacedFileIsRefreshed()
{
    // The document is opened by a path, which differs from the path reported by the watcher
    const QString fileName = writeDocument(m_directory.filePath("refreshed.pdf"), 2, QSizeF(595, 842));
    createWindow();
    openAndWait(m_directory.path() + "/./refreshed.pdf");
    pdfviewer::PDFEditorMainWindow* editor = m_window->getCurrentEditor();
    pdfviewer::PDFProgramController* programController = editor->getProgramController();
    QTRY_VERIFY(programController->canClose());
    auto getPageCount = [programController]() { return programController->getDocument()->getCatalog()->getPageCount(); };
    QCOMPARE(getPageCount(), size_t(2));

    QAction* refreshAction = editor->findChild<QAction*>("actionAutomaticDocumentRefresh");
    QVERIFY(refreshAction);
    if (!refreshAction->isChecked())
    {
        refreshAction->trigger();
    }
    QVERIFY(refreshAction->isChecked());

    // A CAD program deletes the file and writes the new one later, each time the sheet is plotted
    for (int pageCount : { 4, 6 })
    {
        QVERIFY(QFile::remove(fileName));
        QTest::qWait(200);
        QCOMPARE(getPageCount(), size_t(pageCount - 2));
        QVERIFY(!writeDocument(fileName, pageCount, QSizeF(595, 842)).isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(getPageCount(), size_t(pageCount), 10000);
        QVERIFY(!programController->isDocumentModified());
    }

    // The new file is renamed over the old one
    for (int pageCount : { 7, 8 })
    {
        const QString temporaryFileName = writeDocument(m_directory.filePath("temporary.pdf"), pageCount, QSizeF(595, 842));
        QVERIFY(QFile::remove(fileName));
        QVERIFY(QFile::rename(temporaryFileName, fileName));
        QTRY_COMPARE_WITH_TIMEOUT(getPageCount(), size_t(pageCount), 10000);
    }

    refreshAction->trigger();
    QVERIFY(!refreshAction->isChecked());
}

void EditorTabsTest::outputFileIsChecked()
{
    createWindow();
    openAndWait(m_fileA);
    openAndWait(m_fileB);
    pdfviewer::PDFProgramController* programController = m_window->getEditor(0)->getProgramController();
    QTRY_VERIFY(programController->canClose() && m_window->getEditor(1)->getProgramController()->canClose());

    // Own document
    std::shared_ptr<QString> message = answerMessageBox(QMessageBox::Ok);
    QVERIFY(!programController->checkOutputFile(m_fileA, true, m_window.get()));
    QVERIFY(message->contains("open document"));

    // A new file, a file confirmed in the file dialog and a document open in another tab without changes
    QVERIFY(programController->checkOutputFile(m_directory.filePath("new.pdf"), false, m_window.get()));
    QVERIFY(programController->checkOutputFile(m_fileC, true, m_window.get()));
    QVERIFY(programController->checkOutputFile(m_fileB, true, m_window.get()));

    // An existing file typed by the user
    message = answerMessageBox(QMessageBox::No);
    QVERIFY(!programController->checkOutputFile(m_fileC, false, m_window.get()));
    QVERIFY(message->contains("already exists"));
    message = answerMessageBox(QMessageBox::Yes);
    QVERIFY(programController->checkOutputFile(m_fileC, false, m_window.get()));

    // Unsaved changes in another tab
    addAnnotation(m_window->getEditor(1));
    message = answerMessageBox(QMessageBox::Ok);
    QVERIFY(!programController->checkOutputFile(m_fileB, true, m_window.get()));
    QVERIFY(message->contains("another tab"));
}

void EditorTabsTest::writeTextDocument(const QString& fileName)
{
    QPdfWriter writer(fileName);
    writer.setResolution(72);
    QPainter painter(&writer);
    painter.setFont(QFont("Helvetica", 20));
    painter.drawText(QPointF(72, 100), "Hello");
}

void EditorTabsTest::editedPageContentIsNotLost()
{
    const QString fileName = m_directory.filePath("content.pdf");
    writeTextDocument(fileName);

    createWindow();
    openAndWait(m_fileA);
    openAndWait(fileName);
    pdfviewer::PDFEditorMainWindow* editor = m_window->getCurrentEditor();
    pdfviewer::PDFProgramController* programController = editor->getProgramController();
    QTRY_VERIFY(programController->canClose());

    QAction* activateAction = nullptr;
    QAction* clearAction = nullptr;
    for (pdf::PDFPlugin* plugin : programController->getPlugins())
    {
        if (QAction* action = plugin->findChild<QAction*>("editortool_activateAction"))
        {
            activateAction = action;
            clearAction = plugin->findChild<QAction*>("editortool_clearAction");
        }
    }

    if (!activateAction)
    {
        QSKIP("The editor plugin is not built");
    }
    QVERIFY(clearAction);

    // The editing itself changes nothing, no question appears when it ends
    std::shared_ptr<QString> question = answerMessageBox(QMessageBox::Cancel);
    QTRY_VERIFY(!programController->getPdfWidget()->getDrawWidget()->getCurrentPages().empty());
    activateAction->trigger();
    QVERIFY(activateAction->isChecked());
    QTRY_VERIFY(clearAction->isEnabled());
    QVERIFY(!programController->isDocumentModified());
    activateAction->trigger();
    QVERIFY(!activateAction->isChecked());
    QVERIFY2(question->isEmpty(), qPrintable(*question));

    // Edited content is an unsaved change, although it is not written into the document yet
    activateAction->trigger();
    QTRY_VERIFY(clearAction->isEnabled());
    clearAction->trigger();
    QVERIFY(programController->isDocumentModified());
    QVERIFY(programController->hasUnsavedChanges());

    // The tab is not closed without a question (the timer started above answers Cancel)
    QVERIFY(!m_window->closeEditor(1));
    QVERIFY2(question->contains("content.pdf"), qPrintable(*question));
    QCOMPARE(m_window->getEditorCount(), 2);
    QVERIFY(activateAction->isChecked());

    // Save writes the edited content into the file, only one question is asked
    question = answerMessageBox(QMessageBox::Save);
    QVERIFY(m_window->closeEditor(1));
    QVERIFY(question->contains("content.pdf"));
    QCOMPARE(m_window->getEditorCount(), 1);

    pdf::PDFDocumentReader reader(nullptr, nullptr, false, false);
    const pdf::PDFDocument document = reader.readFromFile(fileName);
    QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);
    const pdf::PDFObject contents = document.getObject(document.getCatalog()->getPage(0)->getContents());
    QVERIFY(contents.isStream());
    const QByteArray content = document.getDecodedStream(contents.getStream());
    QVERIFY2(!content.contains("Tj") && !content.contains("TJ"), content.constData());
}

void EditorTabsTest::typedTextIsSaved()
{
    // Page with a text, which is edited, and a typewriter text
    const QString fileName = m_directory.filePath("text.pdf");
    writeTextDocument(fileName);

    createWindow();
    openAndWait(fileName);
    pdfviewer::PDFEditorMainWindow* editor = m_window->getCurrentEditor();
    pdfviewer::PDFProgramController* programController = editor->getProgramController();
    QTRY_VERIFY(programController->canClose());
    addAnnotation(editor);

    pdf::PDFCreateTypewriterTool* tool = m_window->findChild<pdf::PDFCreateTypewriterTool*>();
    QVERIFY(tool);
    tool->setActive(true);
    QWidget* drawWidget = programController->getPdfWidget()->getDrawWidget()->getWidget();
    QVERIFY(tool->beginText(drawWidget->rect().center()));
    tool->getEditor()->setPlainText("Typed text");

    QAction* saveAction = editor->findChild<QAction*>("actionSave");
    QVERIFY(saveAction);
    QVERIFY(saveAction->isEnabled());
    saveAction->trigger();

    pdf::PDFDocumentReader reader(nullptr, nullptr, false, false);
    const pdf::PDFDocument document = reader.readFromFile(fileName);
    QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);
    pdf::PDFDocumentDataLoaderDecorator loader(&document);
    QStringList texts;
    for (const pdf::PDFObjectReference& reference : document.getCatalog()->getPage(0)->getAnnotations())
    {
        texts << loader.readTextString(document.getDictionaryFromObject(document.getObjectByReference(reference))->get("Contents"), QString());
    }
    QVERIFY2(texts.contains("Typed text"), qPrintable(texts.join(QChar(','))));
    QVERIFY(!programController->isDocumentModified());

    // The status bar says that the document was written
    QVERIFY2(editor->statusBar()->currentMessage().contains("text.pdf"), qPrintable(editor->statusBar()->currentMessage()));

    // The file written by the tab itself is not a changed file
    QVERIFY(!programController->isFileChangedOnDisk());
}

void EditorTabsTest::eachTabHasOwnPlugins()
{
    createWindow();
    openAndWait(m_fileA);
    openAndWait(m_fileB);
    QCOMPARE(m_window->getEditorCount(), 2);

    // A plugin is bound to a single widget, so each tab has its own instances (the instance
    // of the library is used by the first window only)
    const std::set<QAction*> firstActions = getPluginActionsInRibbon(m_window->getEditor(0));
    const std::set<QAction*> secondActions = getPluginActionsInRibbon(m_window->getEditor(1));
    if (firstActions.empty())
    {
        QSKIP("Plugins are not built");
    }

    QCOMPARE(secondActions.size(), firstActions.size());
    for (QAction* action : secondActions)
    {
        QVERIFY2(!firstActions.count(action), qPrintable(action->objectName()));
    }

    // The plugins of the second tab work with the second document: their actions are enabled
    // independently of the first tab
    size_t enabledActions = 0;
    for (QAction* action : secondActions)
    {
        enabledActions += action->isEnabled() ? 1 : 0;
    }
    QVERIFY(enabledActions > 0);

    // A closed tab destroys its own plugins, the remaining tab still works
    QVERIFY(m_window->closeEditor(1));
    QCOMPARE(m_window->getEditorCount(), 1);
    QTest::qWait(0);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    openAndWait(m_fileC);
    QCOMPARE(m_window->getEditorCount(), 2);
    QCOMPARE(getPluginActionsInRibbon(m_window->getEditor(1)).size(), firstActions.size());
}

void EditorTabsTest::closeActionClosesTab()
{
    createWindow();
    openAndWait(m_fileA);
    openAndWait(m_fileB);
    QCOMPARE(m_window->getEditorCount(), 2);

    // Close action of a tab closes the tab
    QAction* closeAction = m_window->getCurrentEditor()->findChild<QAction*>("actionClose");
    QVERIFY(closeAction);
    QVERIFY(closeAction->isEnabled());
    closeAction->trigger();
    QCOMPARE(m_window->getEditorCount(), 1);
    QCOMPARE(m_window->getTabWidget()->tabText(0), QString("a.pdf"));

    // The last tab is kept, only its document is closed
    m_window->getCurrentEditor()->findChild<QAction*>("actionClose")->trigger();
    QCOMPARE(m_window->getEditorCount(), 1);
    QVERIFY(!hasDocument(m_window->getCurrentEditor()));
    QCOMPARE(m_window->getTabWidget()->tabText(0), tr("New Tab"));

    // The close button of the last tab closes the document
    openAndWait(m_fileC);
    QCOMPARE(m_window->getEditorCount(), 1);
    QVERIFY(m_window->closeEditor(0));
    QCOMPARE(m_window->getEditorCount(), 1);
    QVERIFY(!hasDocument(m_window->getCurrentEditor()));
}

void EditorTabsTest::closingBackgroundTabKeepsCurrentTab()
{
    createWindow();
    openAndWait(m_fileA);
    openAndWait(m_fileB);
    openAndWait(m_fileC);
    QCOMPARE(m_window->getEditorCount(), 3);
    pdfviewer::PDFEditorMainWindow* editorA = m_window->getEditor(0);
    pdfviewer::PDFEditorMainWindow* editorC = m_window->getEditor(2);
    for (int i = 0; i < 3; ++i)
    {
        QTRY_VERIFY(m_window->getEditor(i)->getProgramController()->canClose());
    }

    // Cancelled closing of a tab in the background
    m_window->getTabWidget()->setCurrentIndex(0);
    addAnnotation(m_window->getEditor(1));
    std::shared_ptr<QString> question = answerMessageBox(QMessageBox::Cancel);
    QVERIFY(!m_window->closeEditor(1));
    QVERIFY(question->contains("b.pdf"));
    QCOMPARE(m_window->getEditorCount(), 3);
    QCOMPARE(m_window->getCurrentEditor(), editorA);

    // Closed tab in the background
    question = answerMessageBox(QMessageBox::Discard);
    QVERIFY(m_window->closeEditor(1));
    QVERIFY(question->contains("b.pdf"));
    QCOMPARE(m_window->getEditorCount(), 2);
    QCOMPARE(m_window->getCurrentEditor(), editorA);

    // The tab before the current one is closed
    m_window->getTabWidget()->setCurrentIndex(1);
    QVERIFY(m_window->closeEditor(0));
    QCOMPARE(m_window->getEditorCount(), 1);
    QCOMPARE(m_window->getCurrentEditor(), editorC);
    QVERIFY(m_window->windowTitle().startsWith("c.pdf"));
}

void EditorTabsTest::closedBackgroundTabKeepsCurrentTab()
{
    createWindow();
    openAndWait(m_fileA);
    openAndWait(m_fileB);
    openAndWait(m_fileC);
    QCOMPARE(m_window->getEditorCount(), 3);

    // The user works in the first document and closes the last one, then the middle one
    m_window->getTabWidget()->setCurrentIndex(0);
    pdfviewer::PDFEditorMainWindow* editor = m_window->getCurrentEditor();
    QVERIFY(m_window->closeEditor(2));
    QCOMPARE(m_window->getCurrentEditor(), editor);
    QVERIFY(m_window->closeEditor(1));
    QCOMPARE(m_window->getCurrentEditor(), editor);

    // A tab before the current one
    openAndWait(m_fileB);
    openAndWait(m_fileC);
    editor = m_window->getCurrentEditor();
    QVERIFY(m_window->closeEditor(0));
    QCOMPARE(m_window->getCurrentEditor(), editor);
    QCOMPARE(m_window->getEditorCount(), 2);
}

void EditorTabsTest::nextAndPreviousTab()
{
    createWindow();
    openAndWait(m_fileA);
    openAndWait(m_fileB);
    openAndWait(m_fileC);
    QCOMPARE(m_window->getEditorCount(), 3);
    QCOMPARE(m_window->getTabWidget()->currentIndex(), 2);

    QAction* nextTab = m_window->findChild<QAction*>("actionNextTab");
    QAction* previousTab = m_window->findChild<QAction*>("actionPreviousTab");
    QVERIFY(nextTab && previousTab);
    QCOMPARE(nextTab->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_Tab));

    nextTab->trigger();
    QCOMPARE(m_window->getTabWidget()->currentIndex(), 0);
    previousTab->trigger();
    QCOMPARE(m_window->getTabWidget()->currentIndex(), 2);
    previousTab->trigger();
    QCOMPARE(m_window->getTabWidget()->currentIndex(), 1);

    // The shortcuts of the window do not collide with the shortcuts of the editor
    QAction* newTab = m_window->findChild<QAction*>("actionNewTab");
    QVERIFY(newTab);
    for (QAction* action : m_window->getCurrentEditor()->findChildren<QAction*>())
    {
        for (const QKeySequence& sequence : action->shortcuts())
        {
            QVERIFY2(sequence != newTab->shortcut() && sequence != nextTab->shortcut() && sequence != previousTab->shortcut(), qPrintable(action->objectName()));
        }
    }
}

void EditorTabsTest::panelsStayOpenInOtherTabs()
{
    // The editor of a tab, which is not the current one, is hidden with its panels. The
    // panels opened by a button of the ribbon (Markups List, AI Assistant) were closed
    // by that, so the markups list was gone after a look at another sheet set.
    createWindow();
    openAndWait(m_fileA);
    openAndWait(m_fileB);
    QCOMPARE(m_window->getEditorCount(), 2);

    m_window->getTabWidget()->setCurrentIndex(0);
    pdfviewer::PDFEditorMainWindow* editor = m_window->getEditor(0);
    for (const char* name : { "MarkupsListDockWidget", "AssistantDockWidget" })
    {
        QDockWidget* panel = editor->findChild<QDockWidget*>(name);
        QAction* action = editor->findChild<QAction*>(QString(name) == "MarkupsListDockWidget" ? "actionMarkupsList" : "actionAssistant");
        QVERIFY2(panel && action, name);
        QVERIFY(!panel->isVisible());
        QVERIFY(!action->isChecked());

        action->trigger();
        QTRY_VERIFY(panel->isVisible());
        QVERIFY(action->isChecked());

        m_window->getTabWidget()->setCurrentIndex(1);
        QTRY_VERIFY(!panel->isVisible());
        QVERIFY2(action->isChecked(), name);
        m_window->getTabWidget()->setCurrentIndex(0);
        QTRY_VERIFY2(panel->isVisible(), name);
        QVERIFY(action->isChecked());

        // Closed by the user (close button of the panel), the button of the ribbon follows
        panel->close();
        QTRY_VERIFY(!action->isChecked());
        QVERIFY(!panel->isVisible());
        m_window->getTabWidget()->setCurrentIndex(1);
        m_window->getTabWidget()->setCurrentIndex(0);
        QVERIFY(!panel->isVisible());

        // And opened again by the button
        action->trigger();
        QTRY_VERIFY(panel->isVisible());
        action->trigger();
        QTRY_VERIFY(!panel->isVisible());
        QVERIFY(!action->isChecked());
    }
}

void EditorTabsTest::windowClosesAllTabs()
{
    createWindow();
    openAndWait(m_fileA);
    openAndWait(m_fileB);
    QCOMPARE(m_window->getEditorCount(), 2);

    QVERIFY(m_window->close());
    QCOMPARE(m_window->getEditorCount(), 0);

    // The geometry is kept by the window with the tabs
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    QVERIFY(!settings.value("geometry").toByteArray().isEmpty());
    m_window.reset();
}

void EditorTabsTest::optionsAreSharedByTabs()
{
    using ViewerSettings = pdfviewer::PDFViewerSettings;

    auto readWrittenSettings = []()
    {
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
        ViewerSettings viewerSettings(nullptr);
        viewerSettings.readSettings(settings, pdf::PDFCMSSettings());
        return std::make_pair(viewerSettings.getSettings(), viewerSettings.getColorManagementSystemSettings());
    };

    createWindow();
    openAndWait(m_fileA);
    openAndWait(m_fileB);
    QCOMPARE(m_window->getEditorCount(), 2);

    pdfviewer::PDFProgramController* first = m_window->getEditor(0)->getProgramController();
    pdfviewer::PDFProgramController* second = m_window->getEditor(1)->getProgramController();
    QCOMPARE(m_window->getCurrentEditor()->getProgramController(), second);

    const ViewerSettings::Settings originalSettings = second->getSettings()->getSettings();
    const pdf::PDFCMSSettings originalColorSettings = second->getSettings()->getColorManagementSystemSettings();

    // Colors of the first tab are inverted, the other tab is not changed by it
    pdf::PDFRenderer::Features features = first->getSettings()->getFeatures();
    features.setFlag(pdf::PDFRenderer::ColorAdjust_Invert, true);
    ViewerSettings::Settings firstSettings = first->getSettings()->getSettings();
    firstSettings.m_features = features;
    first->getSettings()->setSettings(firstSettings);

    ViewerSettings::Settings newSettings = originalSettings;
    newSettings.m_authorNameMode = pdf::PDFAuthorSettings::AuthorNameMode::CustomName;
    newSettings.m_customAuthorName = "Estimator";
    newSettings.m_mouseWheelMode = ViewerSettings::MouseWheelZooms;
    newSettings.m_maximumUndoSteps = originalSettings.m_maximumUndoSteps + 7;
    pdf::PDFCMSSettings newColorSettings = originalColorSettings;
    newColorSettings.isBlackPointCompensationActive = !originalColorSettings.isBlackPointCompensationActive;
    second->changeSettings(newSettings, newColorSettings);

    // Used in both tabs, and written at once
    for (pdfviewer::PDFProgramController* controller : { first, second })
    {
        QCOMPARE(controller->getSettings()->getSettings().m_customAuthorName, QString("Estimator"));
        QCOMPARE(controller->getSettings()->getSettings().m_mouseWheelMode, ViewerSettings::MouseWheelZooms);
        QCOMPARE(controller->getSettings()->getSettings().m_maximumUndoSteps, newSettings.m_maximumUndoSteps);
        QVERIFY(controller->getSettings()->getColorManagementSystemSettings() == newColorSettings);
    }
    QVERIFY(first->getSettings()->getFeatures().testFlag(pdf::PDFRenderer::ColorAdjust_Invert));
    QVERIFY(!second->getSettings()->getFeatures().testFlag(pdf::PDFRenderer::ColorAdjust_Invert));
    QCOMPARE(readWrittenSettings().first.m_customAuthorName, QString("Estimator"));
    QVERIFY(readWrittenSettings().second == newColorSettings);

    // A document opened in a new tab does not bring the old author back
    openAndWait(m_fileC);
    QCOMPARE(m_window->getEditorCount(), 3);
    QCOMPARE(m_window->getCurrentEditor()->getProgramController()->getSettings()->getSettings().m_customAuthorName, QString("Estimator"));
    QCOMPARE(pdf::PDFAuthorSettings::getCustomAuthorName(), QString("Estimator"));

    // Closed tabs do not write their copies over the options changed by another window
    {
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
        QVERIFY(settings.contains("Plugins/EnabledPlugins"));
        settings.setValue("ViewerSettings/magnifierSize", originalSettings.m_magnifierSize + 11);
        settings.setValue("Plugins/EnabledPlugins", QStringList({ "Redact" }));
    }
    QVERIFY(m_window->close());
    m_window.reset();

    const ViewerSettings::Settings writtenSettings = readWrittenSettings().first;
    QCOMPARE(writtenSettings.m_customAuthorName, QString("Estimator"));
    QCOMPARE(writtenSettings.m_mouseWheelMode, ViewerSettings::MouseWheelZooms);
    QCOMPARE(writtenSettings.m_maximumUndoSteps, newSettings.m_maximumUndoSteps);
    QCOMPARE(writtenSettings.m_magnifierSize, originalSettings.m_magnifierSize + 11);

    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    QCOMPARE(settings.value("Plugins/EnabledPlugins").toStringList(), QStringList({ "Redact" }));

    // The other tests use the default settings
    settings.clear();
    pdf::PDFAuthorSettings::setAuthorName(originalSettings.m_authorNameMode, originalSettings.m_customAuthorName);
}

void EditorTabsTest::splitViewShowsSameDocument()
{
    createWindow();
    openAndWait(m_fileA);
    pdfviewer::PDFEditorMainWindow* editor = m_window->getCurrentEditor();
    pdf::PDFWidget* mainWidget = editor->getProgramController()->getPdfWidget();

    QAction* splitViewAction = editor->getSplitViewAction();
    QVERIFY(splitViewAction);
    QVERIFY(splitViewAction->isCheckable());
    QVERIFY(!editor->getSplitViewWidget());

    // Split View is on the View tab of the ribbon
    pdfviewer::PDFRibbonPage* viewPage = editor->getRibbon()->getPage("view");
    QVERIFY(viewPage);
    bool isOnViewPage = false;
    for (pdfviewer::PDFRibbonButton* button : viewPage->findChildren<pdfviewer::PDFRibbonButton*>())
    {
        isOnViewPage = isOnViewPage || button->getAction() == splitViewAction;
    }
    QVERIFY(isOnViewPage);

    splitViewAction->trigger();
    pdfviewer::PDFSplitViewWidget* splitView = editor->getSplitViewWidget();
    QVERIFY(splitView);
    QVERIFY(splitView->isShowingMainDocument());
    QVERIFY(!splitView->isScrollingSynchronized());
    QCOMPARE(splitView->getPdfWidget()->getDrawWidgetProxy()->getDocument(), editor->getProgramController()->getDocument());

    // Both panes are side by side
    QSplitter* splitter = editor->findChild<QSplitter*>("splitViewSplitter");
    QVERIFY(splitter);
    QCOMPARE(splitter->count(), 2);
    QTRY_VERIFY(splitView->isVisible());
    QVERIFY(qAbs(splitter->sizes().at(0) - splitter->sizes().at(1)) <= 2);

    // The panes are scrolled independently
    mainWidget->getDrawWidgetProxy()->goToPage(8);
    QCoreApplication::processEvents();
    QVERIFY(mainWidget->getVerticalScrollbar()->value() != splitView->getPdfWidget()->getVerticalScrollbar()->value());
}

void EditorTabsTest::splitViewFollowsEdits()
{
    createWindow();
    openAndWait(m_fileA);
    pdfviewer::PDFEditorMainWindow* editor = m_window->getCurrentEditor();
    editor->setSplitViewVisible(true);
    pdfviewer::PDFSplitViewWidget* splitView = editor->getSplitViewWidget();
    QVERIFY(splitView);

    // A new version of the document (an annotation added) is shown in both panes
    pdf::PDFDocument* document = editor->getProgramController()->getDocument();
    addAnnotation(editor);

    pdf::PDFDocument* modifiedDocument = editor->getProgramController()->getDocument();
    QVERIFY(modifiedDocument != document);
    QCOMPARE(splitView->getPdfWidget()->getDrawWidgetProxy()->getDocument(), modifiedDocument);
    QCOMPARE(m_window->getTabWidget()->tabText(0), QString("a.pdf*"));

    // A closed document is removed from the split view
    editor->getProgramController()->closeDocument();
    QVERIFY(!splitView->getPdfWidget()->getDrawWidgetProxy()->getDocument());
}

void EditorTabsTest::splitViewSynchronizesOtherFile()
{
    createWindow();
    openAndWait(m_fileA);
    pdfviewer::PDFEditorMainWindow* editor = m_window->getCurrentEditor();
    pdf::PDFWidget* mainWidget = editor->getProgramController()->getPdfWidget();
    editor->setSplitViewVisible(true);
    pdfviewer::PDFSplitViewWidget* splitView = editor->getSplitViewWidget();
    QTRY_VERIFY(splitView->isVisible());

    QString errorMessage;
    QVERIFY(!splitView->openFile(m_directory.filePath("missing.pdf"), &errorMessage));
    QVERIFY(!errorMessage.isEmpty());
    QVERIFY(splitView->isShowingMainDocument());

    // Another file is shown and scrolled together with the document
    QVERIFY2(splitView->openFile(m_fileB, &errorMessage), qPrintable(errorMessage));
    QVERIFY(!splitView->isShowingMainDocument());
    QCOMPARE(splitView->getFileName(), m_fileB);
    QVERIFY(splitView->isScrollingSynchronized());
    pdf::PDFDrawWidgetProxy* paneProxy = splitView->getPdfWidget()->getDrawWidgetProxy();
    QVERIFY(paneProxy->getDocument() && paneProxy->getDocument() != editor->getProgramController()->getDocument());
    QCOMPARE(splitView->findChild<QLabel*>("splitViewTitleLabel")->text(), QString("b.pdf"));

    mainWidget->getDrawWidgetProxy()->zoom(1.7);
    QCoreApplication::processEvents();
    QCOMPARE(paneProxy->getZoom(), mainWidget->getDrawWidgetProxy()->getZoom());

    mainWidget->getVerticalScrollbar()->setValue(mainWidget->getVerticalScrollbar()->maximum() / 2);
    mainWidget->getHorizontalScrollbar()->setValue(mainWidget->getHorizontalScrollbar()->maximum() / 3);
    QCoreApplication::processEvents();
    QVERIFY(mainWidget->getVerticalScrollbar()->value() > 0);
    QCOMPARE(splitView->getPdfWidget()->getVerticalScrollbar()->value(), mainWidget->getVerticalScrollbar()->value());
    QCOMPARE(splitView->getPdfWidget()->getHorizontalScrollbar()->value(), mainWidget->getHorizontalScrollbar()->value());

    // Both directions
    splitView->getPdfWidget()->getVerticalScrollbar()->setValue(splitView->getPdfWidget()->getVerticalScrollbar()->value() / 2);
    QCoreApplication::processEvents();
    QCOMPARE(mainWidget->getVerticalScrollbar()->value(), splitView->getPdfWidget()->getVerticalScrollbar()->value());

    // Without the synchronization, the panes are scrolled independently
    splitView->setScrollingSynchronized(false);
    const int paneValue = splitView->getPdfWidget()->getVerticalScrollbar()->value();
    mainWidget->getVerticalScrollbar()->setValue(mainWidget->getVerticalScrollbar()->maximum());
    QCoreApplication::processEvents();
    QCOMPARE(splitView->getPdfWidget()->getVerticalScrollbar()->value(), paneValue);

    // Edits of the document do not replace the other file
    addAnnotation(editor);
    QCOMPARE(splitView->getFileName(), m_fileB);

    // Back to the same document
    splitView->findChild<QToolButton*>("splitViewSameDocumentButton")->click();
    QVERIFY(splitView->isShowingMainDocument());
    QVERIFY(!splitView->isScrollingSynchronized());
    QCOMPARE(paneProxy->getDocument(), editor->getProgramController()->getDocument());
}

void EditorTabsTest::splitViewIsClosed()
{
    createWindow();
    openAndWait(m_fileA);
    pdfviewer::PDFEditorMainWindow* editor = m_window->getCurrentEditor();
    QAction* splitViewAction = editor->getSplitViewAction();

    splitViewAction->setChecked(true);
    QVERIFY(editor->getSplitViewWidget());

    // The close button of the pane closes the split view
    editor->getSplitViewWidget()->findChild<QToolButton*>("splitViewCloseButton")->click();
    QVERIFY(!editor->getSplitViewWidget());
    QVERIFY(!splitViewAction->isChecked());
    QCOMPARE(editor->findChild<QSplitter*>("splitViewSplitter")->count(), 1);

    // The action toggles it again, also in the second tab of the window
    splitViewAction->setChecked(true);
    QVERIFY(editor->getSplitViewWidget());
    splitViewAction->setChecked(false);
    QVERIFY(!editor->getSplitViewWidget());

    openAndWait(m_fileB);
    pdfviewer::PDFEditorMainWindow* second = m_window->getCurrentEditor();
    QVERIFY(second != editor);
    second->getSplitViewAction()->setChecked(true);
    QVERIFY(second->getSplitViewWidget());
    QVERIFY(!editor->getSplitViewWidget());
    QCOMPARE(second->getSplitViewWidget()->getPdfWidget()->getDrawWidgetProxy()->getDocument(), second->getProgramController()->getDocument());
}

void EditorTabsTest::recentFilesAreSavedAtOnce()
{
    QSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName()).remove("RecentFiles");

    createWindow();
    openAndWait(m_fileA);
    openAndWait(m_fileC);

    // The list is in the settings when the document is opened, not when the application quits
    auto readSettings = []()
    {
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
        return settings.value("RecentFiles/RecentFileList").toStringList();
    };
    QStringList saved = readSettings();
    QVERIFY(saved.size() >= 2);
    QCOMPARE(QFileInfo(saved.at(0)).fileName(), QString("c.pdf"));
    QCOMPARE(QFileInfo(saved.at(1)).fileName(), QString("a.pdf"));

    // The tabs share the list: the first tab shows the file opened in the second one
    pdfviewer::PDFRecentFileManager* first = m_window->getEditor(0)->getProgramController()->getRecentFileManager();
    first->load();
    QCOMPARE(QFileInfo(first->getRecentFiles().value(0)).fileName(), QString("c.pdf"));

    // Actions show the file name, the folder is in the second column and in the tool tip
    QAction* action = first->getActions().front();
    QVERIFY(action->isVisible());
    QVERIFY(action->text().startsWith("&1  c.pdf\t"));
    QVERIFY(action->text().contains(QDir::toNativeSeparators(QFileInfo(m_fileC).absolutePath()).right(10)));
    QCOMPARE(action->toolTip(), QDir::toNativeSeparators(saved.at(0)));

    // Closing of the window does not write an old copy of the list
    pdfviewer::PDFRecentFileManager other(nullptr);
    other.load();
    other.addRecentFile(m_fileB);
    cleanup();
    saved = readSettings();
    QCOMPARE(QFileInfo(saved.value(0)).fileName(), QString("b.pdf"));
}

void EditorTabsTest::recentFilesArePinned()
{
    QSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName()).remove("RecentFiles");

    pdfviewer::PDFRecentFileManager manager(nullptr);
    manager.load();
    manager.setRecentFilesLimit(2);
    manager.addRecentFile(m_fileA);
    manager.addRecentFile(m_fileB);
    manager.setPinned(m_fileA, true);
    QCOMPARE(manager.getPinnedFiles(), QStringList({ m_fileA }));
    QCOMPARE(manager.getRecentFiles(), QStringList({ m_fileB }));

    // Pinned files are not removed by the limit and they stay at the top
    manager.addRecentFile(m_fileC);
    manager.addRecentFile("/somewhere/else.pdf");
    manager.addRecentFile(m_fileA);
    QCOMPARE(manager.getPinnedFiles(), QStringList({ m_fileA }));
    QCOMPARE(manager.getRecentFiles(), QStringList({ "/somewhere/else.pdf", m_fileC }));
    QCOMPARE(manager.getActions()[0]->data().toString(), m_fileA);
    QVERIFY(!manager.getActions()[0]->icon().isNull());
    QCOMPARE(manager.getActions()[1]->data().toString(), QString("/somewhere/else.pdf"));
    QVERIFY(manager.getActions()[1]->icon().isNull());
    QVERIFY(!manager.getActions()[3]->isVisible());

    // Clearing the history keeps the pinned files
    manager.clearRecentFiles();
    QCOMPARE(manager.getPinnedFiles(), QStringList({ m_fileA }));
    QVERIFY(manager.getRecentFiles().isEmpty());

    // Another manager (window) reads the same list
    pdfviewer::PDFRecentFileManager other(nullptr);
    other.load();
    QCOMPARE(other.getPinnedFiles(), QStringList({ m_fileA }));
    QCOMPARE(other.getRecentFilesLimit(), 2);

    // Unpinned file becomes the first recent file, a removed file is gone
    other.addRecentFile(m_fileB);
    other.setPinned(m_fileA, false);
    QVERIFY(other.getPinnedFiles().isEmpty());
    QCOMPARE(other.getRecentFiles(), QStringList({ m_fileA, m_fileB }));
    other.removeFile(m_fileA);
    QCOMPARE(other.getRecentFiles(), QStringList({ m_fileB }));
    manager.load();
    QCOMPARE(manager.getRecentFiles(), QStringList({ m_fileB }));

    // Text of an action: mnemonic, name with escaped ampersands, folder
    QCOMPARE(pdfviewer::PDFRecentFileManager::getActionText(0, "/plans/A&B.pdf", false), QString("&1  A&&B.pdf\t") + QDir::toNativeSeparators(QFileInfo("/plans/A&B.pdf").absolutePath()));
    QVERIFY(pdfviewer::PDFRecentFileManager::getActionText(10, "/x.pdf", true).startsWith("    x.pdf"));
    const QString longFolder = "/" + QString(80, 'f');
    QVERIFY(pdfviewer::PDFRecentFileManager::getActionText(0, longFolder + "/y.pdf", false).contains("..."));
}

void EditorTabsTest::recoveryOfMovedDocumentIsNotForgotten()
{
    pdfviewer::PDFRecoveryManager recoveryManager;
    const QString movedFile = m_directory.filePath("moved.pdf");
    auto removeCopies = qScopeGuard([&]()
    {
        recoveryManager.removeRecoveryCopy(movedFile);
        recoveryManager.removeRecoveryCopy(m_fileA);
        recoveryManager.removeRecoveryCopy(m_fileB);
    });

    // The application crashed with three edited documents, one of them was moved since
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 595, 842));
    const pdf::PDFDocument document = builder.build();
    QVERIFY(recoveryManager.writeRecoveryCopy(movedFile, QDateTime::currentDateTime(), &document));
    QTest::qWait(20);
    QVERIFY(recoveryManager.writeRecoveryCopy(m_fileB, QFileInfo(m_fileB).lastModified(), &document));
    QTest::qWait(20);
    QVERIFY(recoveryManager.writeRecoveryCopy(m_fileA, QFileInfo(m_fileA).lastModified(), &document));

    // The newest copy is offered, the other existing document will be offered when it is opened
    std::shared_ptr<QString> question = answerMessageBox(QMessageBox::Cancel);
    createWindow();
    QTRY_VERIFY(question->contains("a.pdf"));
    QVERIFY2(question->contains("Recovered copies of 1 other"), qPrintable(*question));
    QTRY_VERIFY(!QApplication::activeModalWidget());
    QVERIFY(recoveryManager.findRecoveryItem(m_fileA)->offered);
    QVERIFY(recoveryManager.findRecoveryItem(m_fileB)->offered);
    QVERIFY(!recoveryManager.findRecoveryItem(movedFile)->offered);
    m_window->close();
    m_window.reset();

    // The moved document can't be opened, its copy is offered by the next start
    question = answerMessageBox(QMessageBox::Cancel);
    createWindow();
    QTRY_VERIFY(question->contains("moved.pdf"));
    QVERIFY2(!question->contains("Recovered copies of"), qPrintable(*question));
}

void EditorTabsTest::failedRecoveryCopyIsWrittenAgain()
{
    createWindow();
    openAndWait(m_fileB);
    pdfviewer::PDFProgramController* programController = m_window->getCurrentEditor()->getProgramController();
    QTRY_VERIFY(programController->canClose());

    // The copy can't be written, a directory is in its place
    QString normalizedFileName = QDir::cleanPath(QFileInfo(m_fileB).absoluteFilePath());
#ifdef Q_OS_WIN
    normalizedFileName = normalizedFileName.toLower();
#endif
    const QString baseName = QString::fromLatin1(QCryptographicHash::hash(normalizedFileName.toUtf8(), QCryptographicHash::Sha1).toHex().left(16));
    QDir directory(pdfviewer::PDFRecoveryManager::getDefaultRecoveryDirectory());
    QVERIFY(directory.mkpath(baseName + ".pdf"));

    QTimer* recoveryTimer = nullptr;
    for (QTimer* timer : programController->findChildren<QTimer*>())
    {
        if (timer->interval() == 30000)
        {
            recoveryTimer = timer;
        }
    }
    QVERIFY(recoveryTimer);

    addAnnotation(m_window->getCurrentEditor());
    recoveryTimer->setInterval(50);
    QTRY_VERIFY(directory.exists(baseName + ".lock"));
    QTest::qWait(300);
    QVERIFY(!directory.exists(baseName + ".ini"));

    // The unchanged document is written again as soon as it is possible
    QVERIFY(directory.rmdir(baseName + ".pdf"));
    QTRY_VERIFY_WITH_TIMEOUT(directory.exists(baseName + ".ini"), 10000);
    QVERIFY(QFileInfo(directory.filePath(baseName + ".pdf")).isFile());

    // The written copy is not written again and again
    QTest::qWait(300);
    const QDateTime time = QFileInfo(directory.filePath(baseName + ".pdf")).lastModified();
    QTest::qWait(300);
    QCOMPARE(QFileInfo(directory.filePath(baseName + ".pdf")).lastModified(), time);
}

bool EditorTabsTest::isSamePlace(const ViewState& left, const ViewState& right)
{
    const QPointF delta = left.pagePoint - right.pagePoint;
    return left.isValid() && left.pageIndex == right.pageIndex && left.zoomMode == right.zoomMode &&
           std::abs(left.zoom - right.zoom) < 0.001 * right.zoom && std::hypot(delta.x(), delta.y()) * right.zoom < 3.0;
}

QByteArray EditorTabsTest::getText(const ViewState& state)
{
    return QString("page %1, point %2 x %3, zoom %4, mode %5").arg(state.pageIndex).arg(state.pagePoint.x()).arg(state.pagePoint.y()).arg(state.zoom).arg(state.zoomMode).toLatin1();
}

void EditorTabsTest::openAndSettle(const QString& fileName)
{
    openAndWait(fileName);
    QTest::qWait(100);
}

EditorTabsTest::ViewState EditorTabsTest::getSettledView()
{
    QTest::qWait(100);
    return getProxy(m_window->getCurrentEditor())->getViewState();
}

void EditorTabsTest::documentOpensWhereItWasLeft_data()
{
    QTest::addColumn<int>("layout");
    QTest::addColumn<bool>("fitPage");

    QTest::newRow("continuous, zoomed") << int(pdf::PageLayout::OneColumn) << false;
    QTest::newRow("continuous, whole sheet") << int(pdf::PageLayout::OneColumn) << true;
    QTest::newRow("single page, zoomed") << int(pdf::PageLayout::SinglePage) << false;
    QTest::newRow("single page, whole sheet") << int(pdf::PageLayout::SinglePage) << true;
}

void EditorTabsTest::documentOpensWhereItWasLeft()
{
    QFETCH(int, layout);
    QFETCH(bool, fitPage);

    const QString fileName = writeDocument(m_directory.filePath("left.pdf"), 12, QSizeF(2592, 1728));
    createWindow();
    openAndSettle(fileName);

    pdfviewer::PDFEditorMainWindow* editor = m_window->getCurrentEditor();
    pdf::PDFDrawWidgetProxy* proxy = getProxy(editor);
    proxy->setPageLayout(pdf::PageLayout(layout));

    if (fitPage)
    {
        proxy->performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
        proxy->goToPage(6);
    }
    else
    {
        proxy->zoomToPageRectangle(6, QRectF(1500, 300, 400, 250));
    }
    const ViewState state = getSettledView();
    QCOMPARE(state.pageIndex, pdf::PDFInteger(6));

    // The document closed and opened again in the same window
    editor->getProgramController()->closeDocument();
    QVERIFY(!hasDocument(editor));
    openAndSettle(fileName);
    QTest::qWait(50);
    QVERIFY2(isSamePlace(getProxy(m_window->getCurrentEditor())->getViewState(), state), getText(getProxy(m_window->getCurrentEditor())->getViewState()) + " / " + getText(state));

    // Previous View does not go to the first sheet
    QVERIFY(!m_window->getCurrentEditor()->findChild<QAction*>("actionPreviousView")->isEnabled());

    // The window closed and started again, repeatedly: the place does not creep away
    for (int i = 0; i < 3; ++i)
    {
        QVERIFY(m_window->close());
        m_window.reset();
        createWindow();
        openAndSettle(fileName);
        QTest::qWait(50);
        const ViewState reopenedState = getProxy(m_window->getCurrentEditor())->getViewState();
        QVERIFY2(isSamePlace(reopenedState, state), getText(reopenedState) + " / " + getText(state));
    }

    // Home and End go to the first and to the last sheet, Previous View returns. The page
    // has the focus without a click.
    proxy = getProxy(m_window->getCurrentEditor());
    QWidget* page = m_window->getCurrentEditor()->getProgramController()->getPdfWidget()->getDrawWidget()->getWidget();
    m_window->activateWindow();
    QTRY_COMPARE(QApplication::focusWidget(), page);
    QTest::keyClick(page, Qt::Key_End);
    QCOMPARE(proxy->getViewState().pageIndex, pdf::PDFInteger(11));
    m_window->getCurrentEditor()->findChild<QAction*>("actionPreviousView")->trigger();
    QVERIFY2(isSamePlace(proxy->getViewState(), state), getText(proxy->getViewState()) + " / " + getText(state));
    QTest::keyClick(page, Qt::Key_Home);
    QCOMPARE(proxy->getViewState().pageIndex, pdf::PDFInteger(0));
}

void EditorTabsTest::placeOfBackgroundTabIsKept()
{
    createWindow();
    openAndSettle(m_fileA);
    getProxy(m_window->getCurrentEditor())->zoomToPageRectangle(7, QRectF(300, 500, 100, 60));
    const ViewState stateA = getSettledView();
    openAndSettle(m_fileB);
    getProxy(m_window->getCurrentEditor())->performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
    getProxy(m_window->getCurrentEditor())->goToPage(4);
    const ViewState stateB = getSettledView();
    openAndSettle(m_fileC);
    QVERIFY(m_window->close());
    m_window.reset();

    // More documents opened at once: only the last tab is displayed
    for (int i = 0; i < 2; ++i)
    {
        createWindow();
        m_window->openDocument(m_fileA);
        m_window->openDocument(m_fileB);
        m_window->openDocument(m_fileC);
        QCOMPARE(m_window->getEditorCount(), 3);
        for (int j = 0; j < 3; ++j)
        {
            QTRY_VERIFY_WITH_TIMEOUT(hasDocument(m_window->getEditor(j)), 10000);
        }

        if (i == 0)
        {
            // Closed without a look at the tabs in the background
            QVERIFY(m_window->close());
            m_window.reset();
        }
    }

    // The keys go to the displayed page, not to a tab in the background, which was read later
    auto getPage = [this](int index) { return m_window->getEditor(index)->getProgramController()->getPdfWidget()->getDrawWidget()->getWidget(); };
    m_window->activateWindow();
    QTRY_COMPARE(QApplication::focusWidget(), getPage(2));

    QTabWidget* tabs = m_window->findChild<QTabWidget*>();
    tabs->setCurrentIndex(0);
    QTest::qWait(50);
    QCOMPARE(QApplication::focusWidget(), getPage(0));
    QVERIFY2(isSamePlace(getProxy(m_window->getEditor(0))->getViewState(), stateA), getText(getProxy(m_window->getEditor(0))->getViewState()) + " / " + getText(stateA));
    tabs->setCurrentIndex(1);
    QTest::qWait(50);
    QVERIFY2(isSamePlace(getProxy(m_window->getEditor(1))->getViewState(), stateB), getText(getProxy(m_window->getEditor(1))->getViewState()) + " / " + getText(stateB));
}

void EditorTabsTest::placeIsKeptUntilTheViewIsMoved()
{
    createWindow();
    openAndSettle(m_fileA);
    getProxy(m_window->getCurrentEditor())->zoomToPageRectangle(7, QRectF(300, 500, 100, 60));
    const ViewState state = getSettledView();
    m_window->getCurrentEditor()->getProgramController()->closeDocument();
    openAndSettle(m_fileA);

    // The place stays in the middle of a view, which gets another size
    pdf::PDFDrawWidgetProxy* proxy = getProxy(m_window->getCurrentEditor());
    m_window->resize(1100, 700);
    QTest::qWait(50);
    QVERIFY2(isSamePlace(proxy->getViewState(), state), getText(proxy->getViewState()) + " / " + getText(state));

    // The user goes elsewhere, a resized window does not return to the old place
    proxy->goToPage(2);
    m_window->resize(1400, 900);
    QTest::qWait(50);
    QCOMPARE(proxy->getViewState().pageIndex, pdf::PDFInteger(2));

    // Pages of the same size in the single page layout have the same offset of the view
    proxy->setPageLayout(pdf::PageLayout::SinglePage);
    proxy->performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
    proxy->goToPage(5);
    m_window->getCurrentEditor()->getProgramController()->closeDocument();
    openAndSettle(m_fileA);
    proxy = getProxy(m_window->getCurrentEditor());
    QCOMPARE(proxy->getViewState().pageIndex, pdf::PDFInteger(5));
    proxy->goToPage(6);
    m_window->resize(1100, 700);
    QTest::qWait(50);
    QCOMPARE(proxy->getViewState().pageIndex, pdf::PDFInteger(6));
    m_window->getCurrentEditor()->getProgramController()->closeDocument();
    QCOMPARE(pdfviewer::PDFLastViewKeeper::readView(m_fileA)->pageIndex, pdf::PDFInteger(6));
}

void EditorTabsTest::requestedPlaceWinsOverTheLastOne()
{
    createWindow();
    openAndSettle(m_fileB);
    getProxy(m_window->getCurrentEditor())->goToPage(9);
    m_window->getCurrentEditor()->getProgramController()->closeDocument();

    // A sheet of the plan set, a markup or a search result is opened
    bool isOpened = false;
    m_window->openDocument(m_fileB, [&isOpened](pdfviewer::PDFEditorMainWindow* editor)
    {
        getProxy(editor)->goToPage(3);
        isOpened = true;
    });
    QTRY_VERIFY_WITH_TIMEOUT(isOpened, 10000);
    QTest::qWait(50);
    m_window->resize(1200, 800);
    QTest::qWait(50);
    QCOMPARE(getProxy(m_window->getCurrentEditor())->getViewState().pageIndex, pdf::PDFInteger(3));
}

void EditorTabsTest::placeOfChangedFile()
{
    const QString fileName = writeDocument(m_directory.filePath("changed.pdf"), 12, QSizeF(595, 842));
    createWindow();
    openAndSettle(fileName);
    getProxy(m_window->getCurrentEditor())->goToPage(8);
    m_window->getCurrentEditor()->getProgramController()->closeDocument();

    // The new revision has fewer sheets
    QVERIFY(!writeDocument(fileName, 3, QSizeF(842, 595)).isEmpty());
    openAndSettle(fileName);
    QCOMPARE(getProxy(m_window->getCurrentEditor())->getViewState().pageIndex, pdf::PDFInteger(0));
}

void EditorTabsTest::lastViewsInSettings()
{
    auto createSettings = []() { return QSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName()); };

    // The page stored by an older version
    const QString fileName = writeDocument(m_directory.filePath("older version.pdf"), 12, QSizeF(595, 842));
    createSettings().setValue("LastOpenedDocumentPages/" + QFileInfo(fileName).absoluteFilePath(), 5);
    createWindow();
    openAndSettle(fileName);
    QCOMPARE(getProxy(m_window->getCurrentEditor())->getViewState().pageIndex, pdf::PDFInteger(5));
    m_window->getCurrentEditor()->getProgramController()->closeDocument();
    QVERIFY(!createSettings().contains("LastOpenedDocumentPages/" + QFileInfo(fileName).absoluteFilePath()));

    std::optional<ViewState> state = pdfviewer::PDFLastViewKeeper::readView(fileName);
    QVERIFY(state.has_value());
    QCOMPARE(state->pageIndex, pdf::PDFInteger(5));

    // Nothing is stored for a document, which was not opened
    QVERIFY(!pdfviewer::PDFLastViewKeeper::readView(m_directory.filePath("unknown.pdf")).has_value());

    // Damaged values are ignored
    QSettings settings = createSettings();
    settings.beginGroup("LastOpenedDocumentViews");
    const QString key = [&]()
    {
        const QStringList keys = settings.childKeys();
        for (const QString& currentKey : keys)
        {
            if (settings.value(currentKey).toStringList().value(1) == "5")
            {
                return currentKey;
            }
        }
        return QString();
    }();
    QVERIFY(!key.isEmpty());
    settings.setValue(key, QStringList{ "1", "5", "nan", "0", "1", "0" });
    settings.sync();
    QVERIFY(!pdfviewer::PDFLastViewKeeper::readView(fileName).has_value());
    settings.setValue(key, QStringList{ "1", "5", "10", "10", "0", "0" });
    settings.sync();
    QVERIFY(!pdfviewer::PDFLastViewKeeper::readView(fileName).has_value());

    // The oldest documents are forgotten
    for (int i = 0; i < pdfviewer::PDFLastViewKeeper::MAXIMUM_DOCUMENTS; ++i)
    {
        settings.setValue(QString("document%1").arg(i), QStringList{ QString::number(1000 + i), "1", "10", "10", "1", "0" });
    }
    settings.sync();
    state->pageIndex = 2;
    pdfviewer::PDFLastViewKeeper::writeView(fileName, *state);
    settings.sync();
    QCOMPARE(int(settings.childKeys().size()), pdfviewer::PDFLastViewKeeper::MAXIMUM_DOCUMENTS);
    QVERIFY(!settings.contains("document0"));
    QVERIFY(settings.contains(QString("document%1").arg(pdfviewer::PDFLastViewKeeper::MAXIMUM_DOCUMENTS - 1)));
    QCOMPARE(pdfviewer::PDFLastViewKeeper::readView(fileName)->pageIndex, pdf::PDFInteger(2));
}

QTEST_MAIN(EditorTabsTest)

#include "tst_editortabstest.moc"
