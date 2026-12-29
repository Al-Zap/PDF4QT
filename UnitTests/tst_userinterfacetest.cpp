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

#include "pdfactioncombobox.h"
#include "pdfagentconnection.h"
#include "pdfapplicationtranslator.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentwriter.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfeditormainwindow.h"
#include "pdfeditortabwindow.h"
#include "pdfmarkupslist.h"
#include "pdfmeasure.h"
#include "pdfprogramcontroller.h"
#include "pdfrecentfilemanager.h"
#include "pdfoutline.h"
#include "pdfribbon.h"
#include "pdfviewersettings.h"
#include "pdfstartpagewidget.h"
#include "pdfundoredomanager.h"
#include "pdfwidgettool.h"

#include <QtTest>
#include <QAction>
#include <QDir>
#include <QJsonArray>
#include <QJsonObject>
#include <QDockWidget>
#include <QFontMetrics>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>

#include <algorithm>

/// Tests of the parts of the editor, which guide a new user: plural forms of the texts
/// (PDFEnglishPluralTranslator), search of the commands (PDFActionComboBox), start page
/// of an empty tab (PDFStartPageWidget), question about unsaved changes, message about
/// a document, which can't be opened, one status bar in the window with the tabs, named
/// buttons of the measuring tools, more files opened at once and measurements, which are
/// measured again, when the scale of the sheet is set after them, tooltips, which say
/// more than the name of the command, help of the drawing tools in the status bar, panels
/// on the right side as tabs and the text of an empty markups list.
class UserInterfaceTest : public QObject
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

    void pluralForms_data();
    void pluralForms();
    void pluralTranslatorIsFallback();
    void searchFindsCommands();
    void searchStartsBestMatch();
    void searchInEditor();
    void startPageOfEmptyTab();
    void saveQuestionNamesDocument();
    void openErrorExplainsReason();
    void oneStatusBarWithTabs();
    void measuringToolsHaveNames();
    void moreFilesOpenedAtOnce();
    void measurementsFollowLateScale();
    void scaleOfAnotherSheetIsNotUsed();
    void temporaryMeasurementsFollowCalibration();
    void buttonsExplainThemselves();
    void toolsTellHowToFinish_data();
    void toolsTellHowToFinish();
    void panelsAreTabs();
    void emptyMarkupsListExplainsItself();
    void colorSettingsAreRead();
    void undoDepth();
    void bookmarkKeysWinInBookmarks();

private:
    /// Message box answered by the test
    struct Answer
    {
        bool shown = false;
        QString text;
        QString informativeText;
        QString defaultButton;
        QStringList buttons;
    };

    void createWindow();
    void openAndWait(const QString& fileName);
    pdfviewer::PDFEditorMainWindow* editor() const { return m_window->getCurrentEditor(); }
    void answerMessageBox(Answer& answer, const QString& buttonText);
    void useTool(const QString& name, const QJsonObject& input);
    void setSheetScale(double feetPerInch);
    pdf::PDFMarkupsListItems getMarkups() const;
    static bool hasDocument(pdfviewer::PDFEditorMainWindow* editor);
    static bool isPluginLoaded(const pdfviewer::PDFEditorMainWindow* editor);
    static QString writeDocument(const QString& fileName);

    /// Writes a document of two sheets, the first one has a viewport of the drawing in the scale 1 in = 10 ft
    static QString writeDocumentWithViewport(const QString& fileName);

    QTemporaryDir m_directory;
    QString m_fileA;
    QString m_fileB;
    QString m_fileC;
    std::unique_ptr<pdfviewer::PDFEditorTabWindow> m_window;
};

void UserInterfaceTest::initTestCase()
{
    QVERIFY(m_directory.isValid());

    // Settings of the application are not touched by the test
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("PDF4QT-UnitTests");
    QCoreApplication::setApplicationName("PDF4QT User Interface Test");
    QSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName()).clear();
    QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).removeRecursively();

    m_fileA = writeDocument(m_directory.filePath("a.pdf"));
    m_fileB = writeDocument(m_directory.filePath("b.pdf"));
    m_fileC = writeDocument(m_directory.filePath("c.pdf"));
    QVERIFY(!m_fileA.isEmpty() && !m_fileB.isEmpty() && !m_fileC.isEmpty());
}

void UserInterfaceTest::cleanup()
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

QString UserInterfaceTest::writeDocument(const QString& fileName)
{
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 842, 595));
    pdf::PDFDocument document = builder.build();

    pdf::PDFDocumentWriter writer(nullptr);
    return writer.write(fileName, &document, false) ? fileName : QString();
}

QString UserInterfaceTest::writeDocumentWithViewport(const QString& fileName)
{
    pdf::PDFDocumentBuilder builder;
    const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 842, 595));
    builder.appendPage(QRectF(0, 0, 842, 595));

    pdf::PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Subtype");
    factory << pdf::WrapName("RL");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("R");
    factory << QString("1 in = 10 ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("X");
    factory.beginArray();
    factory.beginDictionary();
    factory.beginDictionaryItem("U");
    factory << QString("ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("C");
    factory << pdf::PDFReal(10.0 / 72.0);
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();
    pdf::PDFViewport::addViewport(&builder, page, pdf::PDFViewport::createViewport(QRectF(0, 0, 842, 595), "Plan", factory.takeObject(), false));

    pdf::PDFDocument document = builder.build();
    pdf::PDFDocumentWriter writer(nullptr);
    return writer.write(fileName, &document, false) ? fileName : QString();
}

void UserInterfaceTest::createWindow()
{
    m_window = std::make_unique<pdfviewer::PDFEditorTabWindow>();

    // The first start of the application is maximized
    m_window->setWindowState(Qt::WindowNoState);
    m_window->resize(1600, 900);
    m_window->show();
    QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
}

void UserInterfaceTest::openAndWait(const QString& fileName)
{
    m_window->openDocument(fileName);
    QTRY_VERIFY_WITH_TIMEOUT(hasDocument(editor()), 10000);
}

bool UserInterfaceTest::hasDocument(pdfviewer::PDFEditorMainWindow* editor)
{
    return editor && editor->getProgramController()->getDocument() != nullptr;
}

bool UserInterfaceTest::isPluginLoaded(const pdfviewer::PDFEditorMainWindow* editor)
{
    // The actions of the plugins are not children of the window
    const QList<pdfviewer::PDFRibbonButton*> buttons = editor->getRibbon()->findChildren<pdfviewer::PDFRibbonButton*>();
    return std::any_of(buttons.cbegin(), buttons.cend(), [](const pdfviewer::PDFRibbonButton* button)
    {
        return button->getAction() && button->getAction()->objectName() == QLatin1String("dimensiontool_AutoScaleAction");
    });
}

void UserInterfaceTest::answerMessageBox(Answer& answer, const QString& buttonText)
{
    QTimer* timer = new QTimer(this);
    timer->setInterval(20);
    connect(timer, &QTimer::timeout, this, [timer, &answer, buttonText]()
    {
        QMessageBox* messageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (!messageBox)
        {
            return;
        }

        timer->stop();
        timer->deleteLater();
        answer.shown = true;
        answer.text = messageBox->text();
        answer.informativeText = messageBox->informativeText();
        if (QPushButton* defaultButton = messageBox->defaultButton())
        {
            answer.defaultButton = defaultButton->text().remove('&');
        }

        QAbstractButton* clickedButton = nullptr;
        for (QAbstractButton* button : messageBox->buttons())
        {
            const QString text = button->text().remove('&');
            answer.buttons << text;
            if (text == buttonText)
            {
                clickedButton = button;
            }
        }
        clickedButton ? clickedButton->click() : messageBox->reject();
    });
    timer->start();
}

void UserInterfaceTest::pluralForms_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<int>("count");
    QTest::addColumn<QString>("expected");

    QTest::newRow("one") << "%n page(s)" << 1 << "%n page";
    QTest::newRow("more") << "%n page(s)" << 3 << "%n pages";
    QTest::newRow("none") << "%n sheet(s)" << 0 << "%n sheets";
    QTest::newRow("verb one") << "%n page(s) were removed" << 1 << "%n page was removed";
    QTest::newRow("verb more") << "%n page(s) were removed" << 2 << "%n pages were removed";
    QTest::newRow("have") << "%n takeoff row(s) have no price" << 1 << "%n takeoff row has no price";
    QTest::newRow("without plural") << "%n %" << 2 << "";
}

void UserInterfaceTest::pluralForms()
{
    QFETCH(QString, text);
    QFETCH(int, count);
    QFETCH(QString, expected);
    QCOMPARE(pdf::PDFEnglishPluralTranslator::getPluralForm(text, count), expected);
}

void UserInterfaceTest::pluralTranslatorIsFallback()
{
    pdf::PDFEnglishPluralTranslator translator;
    QVERIFY(QCoreApplication::installTranslator(&translator));
    QCOMPARE(QCoreApplication::translate("Test", "%n page(s) selected", nullptr, 1), QString("1 page selected"));
    QCOMPARE(QCoreApplication::translate("Test", "%n page(s) selected", nullptr, 12), QString("12 pages selected"));

    // Texts without a count are not changed
    QCOMPARE(QCoreApplication::translate("Test", "Selected page(s)"), QString("Selected page(s)"));
    QCoreApplication::removeTranslator(&translator);
}

void UserInterfaceTest::searchFindsCommands()
{
    QWidget window;
    pdfviewer::PDFActionComboBox searchBox(&window);

    QAction area("&Area", &window);
    QAction workingArea("Hide Outside of Working Area...", &window);
    QAction print("&Print...", &window);
    print.setObjectName("actionPrint");
    QAction disabledArea("Area with Cutouts", &window);
    disabledArea.setEnabled(false);
    for (QAction* action : { &workingArea, &disabledArea, &print, &area })
    {
        searchBox.addQuickFindAction(action);
    }
    searchBox.setActionPlace(&area, "Measure > Measure", "Area");

    // The command of the name is before the commands, which only contain the word
    std::vector<pdfviewer::PDFActionComboBox::Match> matches = searchBox.findActions("area");
    QCOMPARE(matches.size(), size_t(3));
    QCOMPARE(matches.front().action, &area);
    QCOMPARE(searchBox.findActions("AREA mea").front().action, &area);

    QVERIFY(searchBox.findActions("").empty());
    QVERIFY(searchBox.findActions("area xyz").empty());
    QCOMPARE(pdfviewer::PDFActionComboBox::getActionName(&workingArea), QString("Hide Outside of Working Area"));

    workingArea.setVisible(false);
    QCOMPARE(searchBox.findActions("area").size(), size_t(2));
}

void UserInterfaceTest::searchStartsBestMatch()
{
    QWidget window;
    window.resize(800, 600);
    pdfviewer::PDFActionComboBox searchBox(&window);
    searchBox.setGeometry(400, 10, 220, 30);
    searchBox.setUnavailableHint("open a document first");

    int areaCount = 0;
    int workingAreaCount = 0;
    QAction area("Area", &window);
    QAction workingArea("Hide Outside of Working Area", &window);
    connect(&area, &QAction::triggered, this, [&areaCount]() { ++areaCount; });
    connect(&workingArea, &QAction::triggered, this, [&workingAreaCount]() { ++workingAreaCount; });
    searchBox.addQuickFindAction(&workingArea);
    searchBox.addQuickFindAction(&area);

    window.show();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    searchBox.setFocus();

    QTest::keyClicks(&searchBox, "area");
    QListWidget* list = window.findChild<QListWidget*>("commandSearchResultsList");
    QVERIFY(list);
    QVERIFY(list->isVisible());
    QCOMPARE(list->count(), 2);
    QTest::keyClick(&searchBox, Qt::Key_Return);
    QTRY_COMPARE(areaCount, 1);
    QVERIFY(!list->isVisible());
    QVERIFY(searchBox.text().isEmpty());

    // The best match can't be used: Enter doesn't start another command, the text stays
    area.setEnabled(false);
    searchBox.setFocus();
    QTest::keyClicks(&searchBox, "area");
    QCOMPARE(list->count(), 2);
    QVERIFY(!list->item(0)->flags().testFlag(Qt::ItemIsEnabled));
    QCOMPARE(list->currentRow(), -1);
    QTest::keyClick(&searchBox, Qt::Key_Return);
    QCoreApplication::processEvents();
    QCOMPARE(areaCount, 1);
    QCOMPARE(workingAreaCount, 0);
    QCOMPARE(searchBox.text(), QString("area"));

    // The other command is chosen by the arrow
    QTest::keyClick(&searchBox, Qt::Key_Down);
    QTest::keyClick(&searchBox, Qt::Key_Return);
    QTRY_COMPARE(workingAreaCount, 1);
    QCOMPARE(areaCount, 1);

    searchBox.setFocus();
    QTest::keyClicks(&searchBox, "nothing like this");
    QCOMPARE(list->count(), 1);
    QTest::keyClick(&searchBox, Qt::Key_Escape);
    QVERIFY(!list->isVisible());
}

void UserInterfaceTest::searchInEditor()
{
    createWindow();
    openAndWait(m_fileA);

    pdfviewer::PDFActionComboBox* searchBox = editor()->findChild<pdfviewer::PDFActionComboBox*>("ribbonSearchBox");
    QVERIFY(searchBox);

    // Words of a user, who doesn't know the names of the commands
    const std::vector<std::pair<QString, QString>> searches =
    {
        { "print", "actionPrint" },
        { "save as", "actionSave_As" },
        { "auto scale", "dimensiontool_AutoScaleAction" },
        { "count fixtures", "fixturecount_CountAction" }
    };
    for (const auto& [text, objectName] : searches)
    {
        if (!isPluginLoaded(editor()))
        {
            QSKIP("Plugins are not built");
        }

        const std::vector<pdfviewer::PDFActionComboBox::Match> matches = searchBox->findActions(text);
        QVERIFY2(!matches.empty(), qPrintable(text));
        QCOMPARE(matches.front().action->objectName(), objectName);
    }
}

void UserInterfaceTest::startPageOfEmptyTab()
{
    createWindow();
    pdfviewer::PDFStartPageWidget* startPage = editor()->findChild<pdfviewer::PDFStartPageWidget*>("startPageWidget");
    QVERIFY(startPage);
    QVERIFY(startPage->isVisible());
    QListWidget* recentFiles = startPage->findChild<QListWidget*>("startPageRecentFilesList");
    QVERIFY(recentFiles);
    QVERIFY(startPage->findChild<QPushButton*>("startPage_actionOpen"));

    openAndWait(m_fileA);
    QVERIFY(!startPage->isVisible());

    // The start page is back with the closed document in the list, a click opens it
    editor()->findChild<QAction*>("actionClose")->trigger();
    QVERIFY(!hasDocument(editor()));
    QTRY_VERIFY(startPage->isVisible());
    QListWidgetItem* item = recentFiles->item(0);
    QVERIFY(item);
    QCOMPARE(QFileInfo(item->data(pdfviewer::PDFFileListDelegate::FileNameRole).toString()).fileName(), QString("a.pdf"));
    QTest::mouseClick(recentFiles->viewport(), Qt::LeftButton, Qt::NoModifier, recentFiles->visualItemRect(item).center());
    QTRY_VERIFY_WITH_TIMEOUT(hasDocument(editor()), 10000);
    QCOMPARE(m_window->getEditorCount(), 1);
}

void UserInterfaceTest::saveQuestionNamesDocument()
{
    createWindow();
    openAndWait(m_fileB);

    pdfviewer::PDFProgramController* controller = editor()->getProgramController();
    pdf::PDFDocument* document = controller->getDocument();
    pdf::PDFDocumentModifier modifier(document);
    modifier.getBuilder()->createAnnotationSquare(document->getCatalog()->getPage(0)->getPageReference(), QRectF(50, 50, 100, 100), 1.0, Qt::yellow, Qt::black, "Title", "Subject", "Contents");
    modifier.markAnnotationsChanged();
    QVERIFY(modifier.finalize());
    controller->onDocumentModified(pdf::PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));

    Answer cancelled;
    answerMessageBox(cancelled, "Cancel");
    QVERIFY(!controller->askForSaveDocumentBeforeClose());
    QVERIFY(cancelled.shown);
    QVERIFY2(cancelled.text.contains("\"b.pdf\""), qPrintable(cancelled.text));
    QCOMPARE(cancelled.defaultButton, QString("Save"));
    QCOMPARE(cancelled.buttons.size(), 3);

    Answer discarded;
    answerMessageBox(discarded, "Don't Save");
    QVERIFY(controller->askForSaveDocumentBeforeClose());
    QVERIFY(discarded.shown);
}

void UserInterfaceTest::openErrorExplainsReason()
{
    createWindow();

    // Missing file, which is offered to be removed from the recent files
    const QString missingFile = m_directory.filePath("missing.pdf");
    editor()->getProgramController()->getRecentFileManager()->addRecentFile(missingFile);
    Answer missing;
    answerMessageBox(missing, "Remove from Recent Files");
    m_window->openDocument(missingFile);
    QTRY_VERIFY_WITH_TIMEOUT(missing.shown, 10000);
    QCOMPARE(missing.text, QString("\"missing.pdf\" could not be opened."));
    QVERIFY(missing.informativeText.contains("moved, renamed or deleted"));
    QTRY_VERIFY(!editor()->getProgramController()->getRecentFileManager()->getRecentFiles().contains(missingFile));

    // Web page saved with the extension of a document
    const QString webPage = m_directory.filePath("page.pdf");
    QFile file(webPage);
    QVERIFY(file.open(QFile::WriteOnly));
    file.write("<!DOCTYPE html><html><body>Sign in</body></html>");
    file.close();
    Answer notDocument;
    answerMessageBox(notDocument, "OK");
    m_window->openDocument(webPage);
    QTRY_VERIFY_WITH_TIMEOUT(notDocument.shown, 10000);
    QVERIFY(notDocument.informativeText.contains("not a PDF document"));
    QCOMPARE(m_window->getEditorCount(), 1);
}

void UserInterfaceTest::oneStatusBarWithTabs()
{
    createWindow();
    openAndWait(m_fileA);
    openAndWait(m_fileB);
    QCOMPARE(m_window->getEditorCount(), 2);

    // The plugins of each tab use the status bar of their tab, not of the window with the tabs
    QVERIFY(!m_window->findChild<QStatusBar*>(QString(), Qt::FindDirectChildrenOnly));
    for (int i = 0; i < m_window->getEditorCount(); ++i)
    {
        pdfviewer::PDFEditorMainWindow* tabEditor = m_window->getEditor(i);
        const QList<QToolButton*> scaleButtons = tabEditor->findChildren<QToolButton*>("dimensiontool_StatusBarScaleButton");
        if (!isPluginLoaded(tabEditor))
        {
            QSKIP("Dimensions plugin is not built");
        }
        QCOMPARE(scaleButtons.size(), 1);
        QVERIFY(tabEditor->statusBar()->isAncestorOf(scaleButtons.front()));
        QVERIFY2(scaleButtons.front()->text().contains("not set"), qPrintable(scaleButtons.front()->text()));
        QVERIFY2(!scaleButtons.front()->text().contains("1 mm"), qPrintable(scaleButtons.front()->text()));
    }
}

void UserInterfaceTest::measuringToolsHaveNames()
{
    createWindow();
    openAndWait(m_fileA);
    if (!isPluginLoaded(editor()))
    {
        QSKIP("Dimensions plugin is not built");
    }

    // The names are shown in a window of a common laptop. The width is given for a font
    // 14 pixels high with characters 6 pixels wide, platforms with a larger font (the
    // offscreen platform of Windows has no real fonts) get a wider window.
    pdfviewer::PDFRibbonPage* page = editor()->getRibbon()->getPage("measure");
    QVERIFY(page);
    const QFontMetrics ribbonFontMetrics(editor()->getRibbon()->font());
    const double fontScale = qMax(1.0, qMax(ribbonFontMetrics.height() / 14.0, ribbonFontMetrics.averageCharWidth() / 6.0));
    m_window->resize(qRound(1600 * fontScale), 900);
    editor()->getRibbon()->setCurrentPage("measure");
    QCoreApplication::processEvents();
    QStringList names;
    for (const pdfviewer::PDFRibbonButton* button : page->findChildren<pdfviewer::PDFRibbonButton*>())
    {
        if (button->isVisible() && button->toolButtonStyle() != Qt::ToolButtonIconOnly)
        {
            names << button->getLabel();
        }
    }
    for (const char* name : { "Length", "Polyline", "Area", "Perimeter", "Circle", "Angle" })
    {
        QVERIFY2(names.contains(QString(name)), qPrintable(QString("%1 is not in %2").arg(name, names.join(", "))));
    }
}

void UserInterfaceTest::buttonsExplainThemselves()
{
    createWindow();
    openAndWait(m_fileA);

    // Commands, whose name says everything
    const QStringList knownCommands = {
        "actionOpen", "actionSave", "actionSave_As", "actionPrint", "actionClose", "actionUndo", "actionRedo",
        "actionCopyText", "actionSelectTextAll", "actionDeselectText", "actionFind", "actionFindNext", "actionFindPrevious"
    };

    // Tabs used by an estimator, the developer tools and the settings are left out
    const QStringList pages = { "home", "edit", "comment", "measure", "lighting", "pages", "convert", "protect" };

    QStringList unexplained;
    for (const pdfviewer::PDFRibbon::Command& command : editor()->getRibbon()->getCommands())
    {
        const QString name = command.action->objectName();
        if (!pages.contains(command.pageId) || name.isEmpty() || knownCommands.contains(name) || name.startsWith("actionCreateStamp_"))
        {
            continue;
        }

        QString text = command.action->text().remove('&');
        text.remove("...");
        const QString toolTip = command.action->toolTip().trimmed();
        if (toolTip.isEmpty() || toolTip == text || toolTip == command.label || (toolTip.startsWith(text + " (") && toolTip.endsWith(")")))
        {
            unexplained << QString("%1 > %2 (%3)").arg(command.pageTitle, command.label, name);
        }
    }
    QVERIFY2(unexplained.isEmpty(), qPrintable(unexplained.join("\n")));
}

void UserInterfaceTest::toolsTellHowToFinish_data()
{
    QTest::addColumn<QString>("actionName");
    QTest::addColumn<QStringList>("words");

    QTest::newRow("line") << "actionCreateStraightLine" << QStringList{ "start", "end", "Esc" };
    QTest::newRow("polyline") << "actionCreatePolyline" << QStringList{ "Click", "Enter", "Esc" };
    QTest::newRow("polygon") << "actionCreatePolygon" << QStringList{ "corners", "Enter", "Esc" };
    QTest::newRow("rectangle") << "actionCreateRectangle" << QStringList{ "Drag", "Esc" };
    QTest::newRow("ellipse") << "actionCreateEllipse" << QStringList{ "Drag", "Esc" };
    QTest::newRow("freehand") << "actionCreateFreehandCurve" << QStringList{ "draw", "Esc" };
    QTest::newRow("highlight") << "actionCreateTextHighlight" << QStringList{ "text", "Esc" };
    QTest::newRow("length") << "dimensiontool_LinearAction" << QStringList{ "start", "end", "Esc" };
    QTest::newRow("measured polyline") << "dimensiontool_PolylineAction" << QStringList{ "double click", "Enter", "Backspace", "Esc" };
    QTest::newRow("area") << "dimensiontool_AreaAction" << QStringList{ "corners", "Enter", "Esc" };
    QTest::newRow("angle") << "dimensiontool_AngleAction" << QStringList{ "three points", "Esc" };
}

void UserInterfaceTest::toolsTellHowToFinish()
{
    QFETCH(QString, actionName);
    QFETCH(QStringList, words);

    createWindow();
    openAndWait(m_fileA);

    const std::vector<pdfviewer::PDFRibbon::Command> commands = editor()->getRibbon()->getCommands();
    const auto it = std::find_if(commands.cbegin(), commands.cend(), [&actionName](const pdfviewer::PDFRibbon::Command& command) { return command.action->objectName() == actionName; });
    if (it == commands.cend() && actionName.startsWith("dimensiontool_"))
    {
        QSKIP("Dimensions plugin is not built");
    }
    QVERIFY(it != commands.cend());

    // The user worked in the panel with the thumbnails before
    pdf::PDFWidget* widget = editor()->getProgramController()->getPdfWidget();
    QListView* thumbnails = editor()->findChild<QListView*>("thumbnailsListView");
    QVERIFY(thumbnails);
    thumbnails->setFocus();

    // The last message is the one, which stays in the status bar
    pdf::PDFToolManager* toolManager = widget->getToolManager();
    QSignalSpy spy(toolManager, &pdf::PDFToolManager::messageDisplayRequest);
    it->action->trigger();
    QVERIFY(toolManager->getActiveTool());
    QVERIFY(!spy.isEmpty());
    const QString message = spy.last().front().toString();
    for (const QString& word : words)
    {
        QVERIFY2(message.contains(word), qPrintable(message));
    }
    QCOMPARE(editor()->statusBar()->currentMessage(), message);

    // The keys of the tool work without a click on the page, the help disappears with it
    QCOMPARE(editor()->focusWidget(), widget->getDrawWidget()->getWidget());
    QTest::keyClick(widget->getDrawWidget()->getWidget(), Qt::Key_Escape);
    QVERIFY(!toolManager->getActiveTool());
    QVERIFY(editor()->statusBar()->currentMessage().isEmpty());
}

void UserInterfaceTest::panelsAreTabs()
{
    createWindow();
    openAndWait(m_fileA);

    QDockWidget* toolChest = editor()->findChild<QDockWidget*>("ToolChestDockWidget");
    QDockWidget* takeoffItems = editor()->findChild<QDockWidget*>("TakeoffItemsDockWidget");
    QVERIFY(toolChest && takeoffItems);

    // The panel opened later is a tab in front of the other one and has the full height
    toolChest->toggleViewAction()->trigger();
    QCoreApplication::processEvents();
    const int height = toolChest->height();
    takeoffItems->toggleViewAction()->trigger();
    QCoreApplication::processEvents();
    QVERIFY(editor()->tabifiedDockWidgets(takeoffItems).contains(toolChest));
    QVERIFY(!takeoffItems->visibleRegion().isEmpty());
    QVERIFY(toolChest->visibleRegion().isEmpty());
    QVERIFY2(takeoffItems->height() > height * 3 / 4, qPrintable(QString("%1 of %2").arg(takeoffItems->height()).arg(height)));

    // Panels stacked by the user stay stacked
    editor()->addDockWidget(Qt::RightDockWidgetArea, takeoffItems, Qt::Vertical);
    takeoffItems->toggleViewAction()->trigger();
    takeoffItems->toggleViewAction()->trigger();
    QCoreApplication::processEvents();
    QVERIFY(!editor()->tabifiedDockWidgets(takeoffItems).contains(toolChest));
    const QByteArray stackedState = editor()->saveState();
    cleanup();

    // The layout stacked by an older version becomes tabs once, then the layout of the user is kept
    for (const bool isTabbed : { true, false })
    {
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
        settings.setValue("windowState", stackedState);
        settings.setValue("UserInterface/panelsAsTabs", !isTabbed);
        settings.sync();

        createWindow();
        toolChest = editor()->findChild<QDockWidget*>("ToolChestDockWidget");
        takeoffItems = editor()->findChild<QDockWidget*>("TakeoffItemsDockWidget");
        QVERIFY(!toolChest->isHidden() && !takeoffItems->isHidden());
        QCOMPARE(editor()->tabifiedDockWidgets(takeoffItems).contains(toolChest), isTabbed);
        toolChest->hide();
        takeoffItems->hide();
        cleanup();
        settings.remove("windowState");
    }
}

void UserInterfaceTest::emptyMarkupsListExplainsItself()
{
    createWindow();
    openAndWait(m_fileA);
    QLabel* label = editor()->findChild<QLabel*>("markupsEmptyLabel");
    QLineEdit* searchEdit = editor()->findChild<QLineEdit*>("markupsSearchEdit");
    QVERIFY(label && searchEdit);
    editor()->findChild<QDockWidget*>("MarkupsListDockWidget")->show();
    QTRY_VERIFY(!label->isHidden());
    QVERIFY2(label->text().contains("listed here"), qPrintable(label->text()));

    useTool("add_measurement", QJsonObject({ { "page", 1 }, { "kind", "length" }, { "points", QJsonArray({ QJsonArray({ 0.1, 0.1 }), QJsonArray({ 0.5, 0.1 }) }) } }));
    QTRY_VERIFY(label->isHidden());

    // A search without a result is not an empty document
    searchEdit->setText("nothing has this name");
    QTRY_VERIFY(!label->isHidden());
    QVERIFY2(label->text().contains("search"), qPrintable(label->text()));
    searchEdit->clear();
    QTRY_VERIFY(label->isHidden());
}

void UserInterfaceTest::colorSettingsAreRead()
{
    // All values of the color management are read as they were written
    QSettings file(m_directory.filePath("colors.ini"), QSettings::IniFormat);
    pdf::PDFCMSSettings colorSettings;
    colorSettings.colorAdaptationXYZ = pdf::PDFCMSSettings::ColorAdaptationXYZ::CAT02;
    colorSettings.accuracy = pdf::PDFCMSSettings::Accuracy::High;
    colorSettings.isWhitePaperColorTransformed = !colorSettings.isWhitePaperColorTransformed;
    QVERIFY(!(colorSettings == pdf::PDFCMSSettings()));

    pdfviewer::PDFViewerSettings writtenSettings(nullptr);
    writtenSettings.setColorManagementSystemSettings(colorSettings);
    writtenSettings.writeSettings(file);

    pdfviewer::PDFViewerSettings readSettings(nullptr);
    readSettings.readSettings(file, pdf::PDFCMSSettings());
    QVERIFY(readSettings.getColorManagementSystemSettings().colorAdaptationXYZ == pdf::PDFCMSSettings::ColorAdaptationXYZ::CAT02);
    QVERIFY(readSettings.getColorManagementSystemSettings() == colorSettings);
}

void UserInterfaceTest::undoDepth()
{
    // The default of 5 steps stored by an older version becomes the new default, 5 steps chosen later stay
    const int defaultSteps = pdfviewer::PDFViewerSettings::Settings().m_maximumUndoSteps;
    QCOMPARE(defaultSteps, 50);
    QSettings file(m_directory.filePath("undo.ini"), QSettings::IniFormat);
    pdfviewer::PDFViewerSettings viewerSettings(nullptr);
    pdfviewer::PDFViewerSettings::Settings settings = viewerSettings.getSettings();
    settings.m_maximumUndoSteps = 5;
    settings.m_maximumRedoSteps = 7;
    viewerSettings.setSettings(settings);
    viewerSettings.writeSettings(file);
    viewerSettings.readSettings(file, pdf::PDFCMSSettings());
    QCOMPARE(viewerSettings.getSettings().m_maximumUndoSteps, 5);
    file.remove("ViewerSettings/undoStepsExtended");
    viewerSettings.readSettings(file, pdf::PDFCMSSettings());
    QCOMPARE(viewerSettings.getSettings().m_maximumUndoSteps, defaultSteps);
    QCOMPARE(viewerSettings.getSettings().m_maximumRedoSteps, 7);

    // Each step replaces a stream of 1 MB
    std::vector<pdf::PDFDocumentPointer> documents;
    pdf::PDFDocumentBuilder firstBuilder;
    firstBuilder.appendPage(QRectF(0, 0, 100, 100));
    auto createStream = [](char character)
    {
        return pdf::PDFObject::createStream(pdf::PDFStream(pdf::PDFDictionaryBuilder(), QByteArray(1024 * 1024, character)));
    };
    const pdf::PDFObjectReference reference = firstBuilder.addObject(createStream('a'));
    documents.push_back(pdf::PDFDocumentPointer(new pdf::PDFDocument(firstBuilder.build())));
    for (int i = 1; i <= 20; ++i)
    {
        pdf::PDFDocumentBuilder builder(documents.back().data());
        builder.setObject(reference, createStream(char('a' + i)));
        documents.push_back(pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build())));
    }

    pdfviewer::PDFUndoRedoManager manager(nullptr);
    manager.setMaximumSteps(50, 50);
    auto createSteps = [&]()
    {
        manager.clear();
        for (size_t i = 1; i < documents.size(); ++i)
        {
            manager.createUndo(pdf::PDFModifiedDocument(documents[i], nullptr, pdf::PDFModifiedDocument::Reset), documents[i - 1]);
        }
    };
    createSteps();
    QCOMPARE(manager.getUndoStepCount(), size_t(20));
    manager.setMemoryLimit(10 * 1024 * 1024 + 512 * 1024);
    QCOMPARE(manager.getUndoStepCount(), size_t(10));
    manager.setMemoryLimit(1024);
    QCOMPARE(manager.getUndoStepCount(), pdfviewer::PDFUndoRedoManager::MINIMUM_KEPT_STEPS);

    // The newest steps are kept
    pdf::PDFDocumentPointer undoneDocument;
    connect(&manager, &pdfviewer::PDFUndoRedoManager::documentChangeRequest, this, [&](pdf::PDFModifiedDocument document) { undoneDocument = document; });
    manager.doUndo();
    QVERIFY(undoneDocument == documents[documents.size() - 2]);
}

void UserInterfaceTest::bookmarkKeysWinInBookmarks()
{
    // Alt + Right makes a bookmark the child of the preceding one, and it is Next View too
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 842, 595));
    pdf::PDFOutlineItem root;
    for (const char* title : { "First", "Second" })
    {
        QSharedPointer<pdf::PDFOutlineItem> item(new pdf::PDFOutlineItem());
        item->setTitle(QString::fromLatin1(title));
        root.addChild(item);
    }
    builder.setOutline(&root);
    pdf::PDFDocument document = builder.build();
    const QString fileName = m_directory.filePath("bookmarks.pdf");
    pdf::PDFDocumentWriter writer(nullptr);
    QVERIFY(writer.write(fileName, &document, false));

    createWindow();
    openAndWait(fileName);

    QTreeView* tree = editor()->findChild<QTreeView*>("outlineTreeView");
    QVERIFY(tree);
    for (QWidget* widget = tree; widget && widget != editor(); widget = widget->parentWidget())
    {
        if (QStackedWidget* stack = qobject_cast<QStackedWidget*>(widget->parentWidget()))
        {
            stack->setCurrentWidget(widget);
        }
        widget->show();
    }
    m_window->activateWindow();
    QCOMPARE(tree->model()->rowCount(), 2);
    tree->setCurrentIndex(tree->model()->index(1, 0));
    tree->setFocus();
    QTRY_VERIFY(tree->hasFocus());

    QAction* moveRight = editor()->findChild<QAction*>("actionOutlineMoveRight");
    QAction* nextView = editor()->findChild<QAction*>("actionNextView");
    QVERIFY(moveRight && nextView);
    QVERIFY(moveRight->isEnabled());
    QCOMPARE(moveRight->shortcut(), nextView->shortcut());
    nextView->setEnabled(true);

    QSignalSpy nextViewSpy(nextView, &QAction::triggered);
    QTest::keyClick(tree, Qt::Key_Right, Qt::AltModifier);
    QTRY_COMPARE(tree->model()->rowCount(), 1);
    QCOMPARE(tree->model()->rowCount(tree->model()->index(0, 0)), 1);
    QCOMPARE(nextViewSpy.count(), 0);
}

void UserInterfaceTest::moreFilesOpenedAtOnce()
{
    // Files given on the command line or dropped together: the second one is opened
    // when the first one is still being read (the application crashed)
    createWindow();
    m_window->openDocument(m_fileA);
    QVERIFY(!hasDocument(editor()));
    m_window->openDocument(m_fileB);
    m_window->openDocument(m_fileC);
    m_window->openDocument(m_fileA);
    QCOMPARE(m_window->getEditorCount(), 3);
    for (int i = 0; i < 3; ++i)
    {
        QTRY_VERIFY_WITH_TIMEOUT(hasDocument(m_window->getEditor(i)), 10000);
    }
    QCOMPARE(m_window->getTabWidget()->tabText(0), QString("a.pdf"));
    QCOMPARE(m_window->getTabWidget()->tabText(1), QString("b.pdf"));
    QCOMPARE(m_window->getTabWidget()->tabText(2), QString("c.pdf"));
}

void UserInterfaceTest::useTool(const QString& name, const QJsonObject& input)
{
    pdfviewer::PDFAgentController* controller = m_window->getAgentController();
    const pdf::PDFAssistantTools tools = controller->createEditorTools(editor());
    const auto it = std::find_if(tools.cbegin(), tools.cend(), [&name](const pdf::PDFAssistantTool& tool) { return tool.name == name; });
    QVERIFY2(it != tools.cend(), qPrintable(name));

    const std::shared_ptr<pdf::PDFAssistantToolContext> context = controller->getAgentContext();
    const pdf::PDFAssistantToolResult result = it->handler(*context, input);
    QVERIFY2(!result.error, qPrintable(result.text));
}

void UserInterfaceTest::setSheetScale(double feetPerInch)
{
    useTool("set_sheet_scale", QJsonObject({ { "page", 1 }, { "paper_value", 1 }, { "paper_unit", "in" }, { "real_value", feetPerInch }, { "real_unit", "ft" } }));
}

pdf::PDFMarkupsListItems UserInterfaceTest::getMarkups() const
{
    return pdf::PDFMarkupsList::collect(editor()->getProgramController()->getDocument());
}

void UserInterfaceTest::measurementsFollowLateScale()
{
    createWindow();
    openAndWait(writeDocument(m_directory.filePath("late-scale.pdf")));
    if (!isPluginLoaded(editor()))
    {
        QSKIP("The Dimensions plugin is not available.");
    }

    // Two lines (421 pt long) and an area drawn before the scale is set, the text of the second line is edited
    const QJsonArray firstPoint({ 0.1, 0.5 });
    const QJsonArray secondPoint({ 0.6, 0.5 });
    const QJsonArray thirdPoint({ 0.6, 0.7 });
    useTool("add_measurement", QJsonObject({ { "page", 1 }, { "kind", "length" }, { "points", QJsonArray({ firstPoint, secondPoint }) } }));
    const pdf::PDFObjectReference plainLine = getMarkups().front().annotation;
    useTool("add_measurement", QJsonObject({ { "page", 1 }, { "kind", "length" }, { "points", QJsonArray({ firstPoint, secondPoint }) } }));
    useTool("add_measurement", QJsonObject({ { "page", 1 }, { "kind", "area" }, { "points", QJsonArray({ firstPoint, secondPoint, thirdPoint }) } }));

    pdf::PDFMarkupsListItems markups = getMarkups();
    QCOMPARE(markups.size(), size_t(3));
    const auto secondLine = std::find_if(markups.cbegin(), markups.cend(), [plainLine](const pdf::PDFMarkupsListItem& item)
    {
        return item.kind == pdf::PDFMarkupKind::Length && item.annotation != plainLine;
    });
    QVERIFY(secondLine != markups.cend());
    const pdf::PDFObjectReference editedLine = secondLine->annotation;
    const double paperLength = secondLine->length;
    const QString editedText = "Trench 7: " + secondLine->contents;
    {
        pdf::PDFDocumentModifier modifier(editor()->getProgramController()->getDocument());
        modifier.getBuilder()->setAnnotationContents(editedLine, editedText);
        modifier.markAnnotationsChanged();
        QVERIFY(modifier.finalize());
        editor()->getProgramController()->onDocumentModified(pdf::PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    }

    auto getItem = [this](pdf::PDFObjectReference annotation)
    {
        const pdf::PDFMarkupsListItems items = getMarkups();
        const auto it = std::find_if(items.cbegin(), items.cend(), [annotation](const pdf::PDFMarkupsListItem& item) { return item.annotation == annotation; });
        return it != items.cend() ? *it : pdf::PDFMarkupsListItem();
    };
    auto isScaled = [&](double ratio)
    {
        const pdf::PDFMarkupsListItems items = getMarkups();
        return qAbs(getItem(plainLine).length / (paperLength * ratio) - 1.0) < 1e-4 &&
               qAbs(getItem(editedLine).length / (paperLength * ratio) - 1.0) < 1e-4 &&
               std::none_of(items.cbegin(), items.cend(), [](const pdf::PDFMarkupsListItem& item) { return item.scale.contains("1 mm = 1 mm"); });
    };

    // The question is answered by No, the values are kept
    Answer answer;
    answerMessageBox(answer, "Keep Old Values");
    setSheetScale(20);
    QVERIFY(answer.shown);
    QVERIFY2(answer.text.contains("3 measurement(s) were drawn before the scale was set"), qPrintable(answer.text));
    QCOMPARE(answer.defaultButton, QString("Measure Again"));
    QVERIFY(qFuzzyCompare(getItem(plainLine).length, paperLength));

    // The scale menu offers it again
    QMenu* scaleMenu = nullptr;
    for (pdfviewer::PDFRibbonButton* button : editor()->getRibbon()->findChildren<pdfviewer::PDFRibbonButton*>())
    {
        if (button->getAction() && button->getAction()->objectName() == QLatin1String("dimensiontool_ScaleAction"))
        {
            scaleMenu = button->getAction()->menu();
        }
    }
    QVERIFY(scaleMenu);
    auto findMeasureAgain = [scaleMenu]() -> QAction*
    {
        Q_EMIT scaleMenu->aboutToShow();
        const QList<QAction*> actions = scaleMenu->actions();
        const auto it = std::find_if(actions.cbegin(), actions.cend(), [](const QAction* action) { return action->objectName() == QLatin1String("dimensiontool_MeasureAgainAction"); });
        return it != actions.cend() ? *it : nullptr;
    };
    QAction* measureAgainAction = findMeasureAgain();
    QVERIFY(measureAgainAction);
    QVERIFY(measureAgainAction->text().contains("(3)"));
    measureAgainAction->trigger();
    QVERIFY(isScaled(240));
    QVERIFY(!findMeasureAgain());

    // The words of the user stay in the text, the value is new
    QVERIFY2(getItem(editedLine).contents.startsWith("Trench 7: "), qPrintable(getItem(editedLine).contents));
    QVERIFY(getItem(editedLine).contents != editedText);

    // A single step of the undo history, then the question is shown again with the next scale
    QAction* undoAction = editor()->findChild<QAction*>("actionUndo");
    QVERIFY(undoAction);
    undoAction->trigger();
    QVERIFY(qFuzzyCompare(getItem(editedLine).length, paperLength));
    QCOMPARE(getItem(editedLine).contents, editedText);

    Answer secondAnswer;
    answerMessageBox(secondAnswer, "Measure Again");
    setSheetScale(30);
    QVERIFY(secondAnswer.shown);
    QVERIFY(isScaled(360));

    // A corrected scale changes also the edited text
    Answer thirdAnswer;
    answerMessageBox(thirdAnswer, "Measure Again");
    setSheetScale(40);
    QVERIFY(thirdAnswer.shown);
    QVERIFY2(thirdAnswer.text.contains("another scale"), qPrintable(thirdAnswer.text));
    QVERIFY(isScaled(480));
}

void UserInterfaceTest::scaleOfAnotherSheetIsNotUsed()
{
    createWindow();
    openAndWait(writeDocumentWithViewport(m_directory.filePath("one-scaled-sheet.pdf")));
    if (!isPluginLoaded(editor()))
    {
        QSKIP("The Dimensions plugin is not available.");
    }

    const QJsonArray points({ QJsonArray({ 0.1, 0.5 }), QJsonArray({ 0.6, 0.5 }) });
    useTool("add_measurement", QJsonObject({ { "page", 1 }, { "kind", "length" }, { "points", points } }));
    useTool("add_measurement", QJsonObject({ { "page", 2 }, { "kind", "length" }, { "points", points } }));

    pdf::PDFMarkupsListItems markups = getMarkups();
    QCOMPARE(markups.size(), size_t(2));
    QCOMPARE(markups[0].pageIndex, pdf::PDFInteger(0));
    QVERIFY2(markups[0].scale.contains("10"), qPrintable(markups[0].scale));

    // The second sheet does not define any scale, so it is not measured in the scale of
    // the first one (it is a measurement without a scale, the editor warns about it)
    QVERIFY2(markups[1].scale.contains("1 mm = 1 mm"), qPrintable(markups[1].scale));

    // The scale of the first sheet is not offered as another scale of the measurement
    pdfviewer::PDFAgentController* controller = m_window->getAgentController();
    const pdf::PDFAssistantTools tools = controller->createEditorTools(editor());
    const auto it = std::find_if(tools.cbegin(), tools.cend(), [](const pdf::PDFAssistantTool& tool) { return tool.name == "get_sheet_scale"; });
    QVERIFY(it != tools.cend());
    const std::shared_ptr<pdf::PDFAssistantToolContext> context = controller->getAgentContext();
    QVERIFY(it->handler(*context, QJsonObject({ { "page", 1 } })).text.contains("viewport of the drawing"));
    const QString secondSheet = it->handler(*context, QJsonObject({ { "page", 2 } })).text;
    QVERIFY2(secondSheet.contains("not calibrated"), qPrintable(secondSheet));
}

void UserInterfaceTest::temporaryMeasurementsFollowCalibration()
{
    const QString settingsKey = "DimensionsPlugin/storeAsAnnotations";
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.setValue(settingsKey, false);
    settings.sync();
    const auto restoreSettings = qScopeGuard([&]() { settings.remove(settingsKey); settings.sync(); });

    createWindow();
    openAndWait(writeDocumentWithViewport(m_directory.filePath("temporary.pdf")));
    if (!isPluginLoaded(editor()))
    {
        QSKIP("The Dimensions plugin is not available.");
    }

    auto findPluginAction = [this](const QString& name) -> QAction*
    {
        for (pdfviewer::PDFRibbonButton* button : editor()->getRibbon()->findChildren<pdfviewer::PDFRibbonButton*>())
        {
            if (button->getAction() && button->getAction()->objectName() == QLatin1String("dimensiontool_ScaleAction"))
            {
                return button->getAction()->parent()->findChild<QAction*>(name);
            }
        }
        return nullptr;
    };

    QAction* lineAction = findPluginAction("dimensiontool_LinearAction");
    QAction* convertAction = findPluginAction("dimensiontool_ConvertToAnnotationsAction");
    QVERIFY(lineAction);
    QVERIFY(convertAction);
    lineAction->trigger();
    QVERIFY(lineAction->isChecked());

    pdf::PDFWidget* widget = editor()->findChild<pdf::PDFWidget*>();
    QWidget* target = widget->getDrawWidget()->getWidget();
    QTRY_VERIFY_WITH_TIMEOUT(widget->getDrawWidgetProxy()->getSnapshot().getPageSnapshot(0) != nullptr, 10000);
    const QTransform matrix = widget->getDrawWidgetProxy()->getSnapshot().getPageSnapshot(0)->pageToDeviceMatrix;
    for (const QPointF& point : { QPointF(200, 300), QPointF(344, 300) })
    {
        const QPoint position = matrix.map(point).toPoint();
        QMouseEvent move(QEvent::MouseMove, position, target->mapToGlobal(position), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(target, &move);
        QMouseEvent press(QEvent::MouseButtonPress, position, target->mapToGlobal(position), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(target, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, position, target->mapToGlobal(position), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(target, &release);
    }
    QVERIFY(getMarkups().empty());
    QVERIFY(convertAction->isEnabled());

    // The sheet was printed at the half size: 2 in of the paper are 40 ft, not 20 ft
    setSheetScale(20);
    convertAction->trigger();
    const pdf::PDFMarkupsListItems markups = getMarkups();
    QCOMPARE(markups.size(), size_t(1));
    QVERIFY2(markups.front().scale.contains("20"), qPrintable(markups.front().scale));
    QVERIFY2(qAbs(markups.front().length - 40.0) < 0.5, qPrintable(QString::number(markups.front().length)));
}

QTEST_MAIN(UserInterfaceTest)

#include "tst_userinterfacetest.moc"
