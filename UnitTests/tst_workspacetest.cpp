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

#include "pdfeditormainwindow.h"
#include "pdfprogramcontroller.h"
#include "pdfworkspace.h"
#include "pdfribbon.h"
#include "pdfviewersettings.h"
#include "pdfviewersettingsdialog.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentwriter.h"

#include <QtTest>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QAction>
#include <QTabBar>
#include <QSettings>
#include <QDockWidget>
#include <QListWidget>
#include <QPushButton>
#include <QLabel>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTimer>
#include <QJsonDocument>

#include <memory>

/// Tests of the quick access toolbar of the ribbon, of the keyboard shortcut editor and of
/// the profiles of the user interface (PDFWorkspaceController, pdfworkspace.cpp)
class WorkspaceTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanupTestCase();

    void profileJsonRoundTrip();
    void libraryStoresUserProfiles();
    void libraryExportImport();
    void standaloneQuickAccessBar();
    void quickAccessPositionMovesBar();
    void defaultQuickAccessOfWindow();
    void pinFromRibbonContextMenu();
    void quickAccessButtonTriggersCommand();
    void quickAccessInTabRowIsPersisted();
    void customizeDialog();
    void shortcutEditorTakesShortcutFromOtherCommand();
    void shortcutEditorResets();
    void shortcutEditorFilter();
    void allShortcutsOfCommandArePersisted();
    void newCommandDoesNotTakeUsedShortcut();
    void shortcutsOfOlderVersionAreCompleted();
    void optionsRefuseUsedShortcut();
    void builtInProfilesUseExistingCommands();
    void applyBuiltInProfiles();
    void builtInProfileKeepsShortcutsOfUser();
    void userProfileRestoresLayout();
    void profileShortcutIsNotAmbiguous();
    void profilesDialog();
    void renamedProfileStaysCurrent();
    void damagedLibraryIsKept();
    void screenshot();

private:
    pdfviewer::PDFWorkspaceController* workspace() const { return m_window->getWorkspaceController(); }
    pdfviewer::PDFRibbon* ribbon() const { return m_window->getRibbon(); }
    QAction* command(const QString& name) const { return workspace()->findCommand(name); }
    pdfviewer::PDFRibbonButton* findRibbonButton(const QString& actionName) const;
    QAction* findMenuAction(QMenu* menu, const QString& name) const;
    QSettings settings() const;
    void checkNoAmbiguousShortcuts();

    QTemporaryDir m_directory;
    QString m_documentFileName;
    std::unique_ptr<pdfviewer::PDFEditorMainWindow> m_window;
};

void WorkspaceTest::initTestCase()
{
    QVERIFY(m_directory.isValid());

    // Settings of the application are not touched by the test
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("PDF4QT-UnitTests");
    QCoreApplication::setApplicationName("PDF4QT Workspace Test");
    settings().clear();
    pdfviewer::PDFWorkspaceController::setLibraryFileName(m_directory.filePath("profiles.json"));

    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < 3; ++i)
    {
        builder.appendPage(QRectF(0, 0, 595, 842));
    }
    pdf::PDFDocument document = builder.build();
    m_documentFileName = m_directory.filePath("pages.pdf");
    pdf::PDFDocumentWriter writer(nullptr);
    QVERIFY(writer.write(m_documentFileName, &document, false));

    // One window for all tests, the plugins are loaded as single instances
    QVERIFY(!pdfviewer::PDFEditorMainWindow::isClassicLayoutEnabled());
    m_window = std::make_unique<pdfviewer::PDFEditorMainWindow>();
    m_window->resize(1400, 900);
    m_window->show();
    QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
    QVERIFY(m_window->getRibbon());
    QVERIFY(m_window->getWorkspaceController());

    m_window->getProgramController()->openDocument(m_documentFileName);
    QTRY_VERIFY_WITH_TIMEOUT(m_window->getProgramController()->getDocument() != nullptr, 10000);
}

void WorkspaceTest::init()
{
    m_window->resize(1400, 900);
    QCoreApplication::processEvents();
}

void WorkspaceTest::cleanupTestCase()
{
    m_window.reset();
    settings().clear();
}

pdfviewer::PDFRibbonButton* WorkspaceTest::findRibbonButton(const QString& actionName) const
{
    for (pdfviewer::PDFRibbonButton* button : ribbon()->findChildren<pdfviewer::PDFRibbonButton*>())
    {
        if (button->getAction() && button->getAction()->objectName() == actionName && !button->property("ribbonQuickAccess").toBool())
        {
            return button;
        }
    }
    return nullptr;
}

QAction* WorkspaceTest::findMenuAction(QMenu* menu, const QString& name) const
{
    for (QAction* action : menu->actions())
    {
        if (action->objectName() == name)
        {
            return action;
        }
    }
    return nullptr;
}

QSettings WorkspaceTest::settings() const
{
    return QSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
}

void WorkspaceTest::checkNoAmbiguousShortcuts()
{
    QHash<QString, QString> usedShortcuts;
    for (QAction* action : m_window->findChildren<QAction*>())
    {
        if (!action || !action->isEnabled() || action->shortcutContext() != Qt::WindowShortcut)
        {
            continue;
        }

        for (const QKeySequence& sequence : action->shortcuts())
        {
            const QString shortcut = sequence.toString();
            QVERIFY2(!usedShortcuts.contains(shortcut), qPrintable(QString("Shortcut %1 is used by '%2' and '%3'").arg(shortcut, usedShortcuts.value(shortcut), action->objectName())));
            usedShortcuts.insert(shortcut, action->objectName());
        }
    }
}

void WorkspaceTest::profileJsonRoundTrip()
{
    pdfviewer::PDFWorkspaceProfile profile;
    profile.name = "Lighting takeoff";
    profile.description = "Counts and wire runs";
    profile.quickAccessCommands = { "actionSave", "fixturecount_CountAction", "actionSave" };
    profile.quickAccessInTabRow = true;
    profile.shortcuts["actionSelectText"] = "Ctrl+Shift+V; V";
    profile.shortcuts["actionHandTool"] = QString();
    profile.resetOtherShortcuts = false;
    profile.ribbonPage = "lighting";
    profile.ribbonCollapsed = true;
    profile.panels["actionMarkupsList"] = true;
    profile.panels["fixturecount_ShowPanelAction"] = false;
    profile.windowState = QByteArray("\x00\x01state\xff", 9);

    const QByteArray json = QJsonDocument(profile.toJson()).toJson();
    std::optional<pdfviewer::PDFWorkspaceProfile> readProfile = pdfviewer::PDFWorkspaceProfile::fromJson(QJsonDocument::fromJson(json).object());
    QVERIFY(readProfile);
    QCOMPARE(readProfile->name, profile.name);
    QCOMPARE(readProfile->description, profile.description);
    QCOMPARE(readProfile->quickAccessCommands, QStringList({ "actionSave", "fixturecount_CountAction" }));
    QCOMPARE(readProfile->quickAccessInTabRow, true);
    QCOMPARE(readProfile->shortcuts, profile.shortcuts);
    QCOMPARE(readProfile->resetOtherShortcuts, false);
    QCOMPARE(readProfile->ribbonPage, QString("lighting"));
    QCOMPARE(readProfile->ribbonCollapsed, true);
    QCOMPARE(readProfile->panels, profile.panels);
    QCOMPARE(readProfile->windowState, profile.windowState);
    QVERIFY(!readProfile->isBuiltIn);

    // Objects, which are not profiles
    QVERIFY(!pdfviewer::PDFWorkspaceProfile::fromJson(QJsonObject()));
    QVERIFY(!pdfviewer::PDFWorkspaceProfile::fromJson(QJsonObject({ { "version", 1 }, { "name", "   " } })));
    QVERIFY(!pdfviewer::PDFWorkspaceProfile::fromJson(QJsonObject({ { "name", "No version" } })));

    // Wrong types of the entries are skipped
    std::optional<pdfviewer::PDFWorkspaceProfile> partialProfile = pdfviewer::PDFWorkspaceProfile::fromJson(QJsonObject({
        { "version", 1 }, { "name", "Partial" },
        { "shortcuts", QJsonObject({ { "actionSave", 5 }, { "actionPrint", "Ctrl+P" } }) },
        { "panels", QJsonObject({ { "actionMarkupsList", "yes" } }) } }));
    QVERIFY(partialProfile);
    QCOMPARE(partialProfile->shortcuts.size(), size_t(1));
    QVERIFY(partialProfile->panels.empty());
    QVERIFY(partialProfile->resetOtherShortcuts);
}

void WorkspaceTest::libraryStoresUserProfiles()
{
    const std::vector<pdfviewer::PDFWorkspaceProfile> builtInProfiles = pdfviewer::PDFWorkspaceProfileLibrary::getBuiltInProfiles();
    QStringList names;
    for (const pdfviewer::PDFWorkspaceProfile& profile : builtInProfiles)
    {
        names << profile.name;
        QVERIFY(profile.isBuiltIn);
        QVERIFY(!profile.description.isEmpty());
        QVERIFY(!profile.quickAccessCommands.isEmpty());
        QVERIFY(!profile.resetOtherShortcuts);
    }
    QCOMPARE(names, QStringList({ "Default", "Takeoff", "Review", "Office" }));

    pdfviewer::PDFWorkspaceProfileLibrary library;
    QCOMPARE(int(library.getProfiles().size()), 4);

    pdfviewer::PDFWorkspaceProfile profile;
    profile.name = "Mine";
    profile.quickAccessCommands = { "actionSave" };
    library.setProfile(profile);
    profile.quickAccessCommands = { "actionPrint" };
    profile.name = " mine ";
    library.setProfile(profile);
    QCOMPARE(int(library.getUserProfiles().size()), 1);
    QCOMPARE(library.findProfile("MINE")->quickAccessCommands, QStringList({ "actionPrint" }));
    QCOMPARE(int(library.getProfiles().size()), 5);

    // A built-in profile changed by the user, then reset
    QVERIFY(!library.isBuiltInModified("Takeoff"));
    pdfviewer::PDFWorkspaceProfile takeoff = *library.findProfile("Takeoff");
    takeoff.quickAccessCommands = { "actionSave" };
    library.setProfile(takeoff);
    QVERIFY(library.isBuiltInModified("takeoff"));
    QCOMPARE(int(library.getProfiles().size()), 5);
    QCOMPARE(library.getProfiles()[1].quickAccessCommands, QStringList({ "actionSave" }));
    QVERIFY(library.removeProfile("Takeoff"));
    QVERIFY(!library.isBuiltInModified("Takeoff"));
    QVERIFY(library.findProfile("Takeoff")->quickAccessCommands.size() > 5);
    QVERIFY(!library.removeProfile("Takeoff"));

    // Rename: not to a used name, not a built-in profile
    pdfviewer::PDFWorkspaceProfile other;
    other.name = "Other";
    library.setProfile(other);
    QVERIFY(!library.renameProfile("Mine", "other"));
    QVERIFY(!library.renameProfile("Mine", "Review"));
    QVERIFY(!library.renameProfile("Review", "My Review"));
    QVERIFY(!library.renameProfile("Mine", "  "));
    QVERIFY(library.renameProfile("Mine", "Estimating"));
    QVERIFY(library.findProfile("Estimating"));
    QVERIFY(!library.findProfile("Mine"));

    // Saved and read again, invalid entries are skipped
    const QString fileName = m_directory.filePath("library.json");
    QVERIFY(library.save(fileName));
    pdfviewer::PDFWorkspaceProfileLibrary readLibrary;
    QVERIFY(readLibrary.load(fileName));
    QCOMPARE(int(readLibrary.getUserProfiles().size()), 2);
    QCOMPARE(readLibrary.findProfile("Estimating")->quickAccessCommands, QStringList({ "actionPrint" }));

    QFile file(fileName);
    QVERIFY(file.open(QFile::WriteOnly));
    file.write(R"({ "version": 1, "profiles": [ { "name": "Valid", "version": 1 }, { "version": 1 }, 5, "text" ] })");
    file.close();
    QVERIFY(readLibrary.load(fileName));
    QCOMPARE(int(readLibrary.getUserProfiles().size()), 1);
    QCOMPARE(readLibrary.getUserProfiles().front().name, QString("Valid"));

    QVERIFY(file.open(QFile::WriteOnly));
    file.write("not json");
    file.close();
    QString errorMessage;
    QVERIFY(!readLibrary.load(fileName, &errorMessage));
    QVERIFY(!errorMessage.isEmpty());
    QVERIFY(readLibrary.getUserProfiles().empty());

    // A missing file means no profiles of the user
    QVERIFY(readLibrary.load(m_directory.filePath("missing.json")));
    QVERIFY(readLibrary.getUserProfiles().empty());
}

void WorkspaceTest::libraryExportImport()
{
    pdfviewer::PDFWorkspaceProfile profile = *pdfviewer::PDFWorkspaceProfileLibrary().findProfile("Review");
    const QString fileName = m_directory.filePath("review.pdf4qtprofile");
    QVERIFY(pdfviewer::PDFWorkspaceProfileLibrary::exportProfile(profile, fileName));

    std::optional<pdfviewer::PDFWorkspaceProfile> importedProfile = pdfviewer::PDFWorkspaceProfileLibrary::importProfile(fileName);
    QVERIFY(importedProfile);
    QCOMPARE(importedProfile->name, QString("Review"));
    QCOMPARE(importedProfile->quickAccessCommands, profile.quickAccessCommands);
    QCOMPARE(importedProfile->panels, profile.panels);

    QString errorMessage;
    QVERIFY(!pdfviewer::PDFWorkspaceProfileLibrary::importProfile(m_directory.filePath("missing.pdf4qtprofile"), &errorMessage));
    QVERIFY(!errorMessage.isEmpty());
}

void WorkspaceTest::standaloneQuickAccessBar()
{
    QWidget host;
    pdfviewer::PDFRibbon* standaloneRibbon = new pdfviewer::PDFRibbon(&host);
    standaloneRibbon->addPage("home", "Home");
    pdfviewer::PDFRibbonGroup* group = standaloneRibbon->getGroup("home", "file", "File");

    QAction* first = new QAction("First", &host);
    first->setObjectName("first");
    QAction* second = new QAction("Second", &host);
    second->setObjectName("second");
    QAction* unnamed = new QAction("Unnamed", &host);
    QAction* listed = new QAction("Listed", &host);
    listed->setObjectName("listed");
    group->addLargeAction(first);
    group->addSmallAction(second);
    group->addSmallAction(unnamed);
    group->addMenu(pdfviewer::PDFRibbonButton::Size::Large, "Menu", QIcon(), QList<QAction*>({ listed }));
    host.resize(900, 200);
    host.show();
    QCoreApplication::processEvents();

    // Commands of the ribbon with their places
    std::vector<pdfviewer::PDFRibbon::Command> commands = standaloneRibbon->getCommands();
    QCOMPARE(int(commands.size()), 4);
    QCOMPARE(commands[0].action, first);
    QCOMPARE(commands[0].pageTitle, QString("Home"));
    QCOMPARE(commands[0].groupTitle, QString("File"));
    QCOMPARE(commands[3].action, listed);

    // The first page is a selection of the most used commands: a command, which is also
    // on another page, has its place there (in the customize dialog and in the search)
    standaloneRibbon->addPage("tools", "Tools");
    QAction* tool = new QAction("Tool", &host);
    tool->setObjectName("tool");
    standaloneRibbon->getGroup("tools", "draw", "Draw")->addLargeAction(tool);
    standaloneRibbon->getGroup("tools", "draw", "Draw")->addMenu(pdfviewer::PDFRibbonButton::Size::Large, "Menu", QIcon(), QList<QAction*>({ listed }));
    group->addSmallAction(tool);
    QCoreApplication::processEvents();
    commands = standaloneRibbon->getCommands();
    QCOMPARE(int(commands.size()), 5);
    QCOMPARE(commands[0].action, first);
    QCOMPARE(commands[2].action, unnamed);
    QCOMPARE(commands[3].action, tool);
    QCOMPARE(commands[3].pageTitle, QString("Tools"));
    QCOMPARE(commands[3].groupTitle, QString("Draw"));
    QCOMPARE(commands[4].action, listed);
    QCOMPARE(commands[4].pageId, QString("tools"));

    pdfviewer::PDFRibbonQuickAccessBar* bar = standaloneRibbon->getQuickAccessBar();
    QSignalSpy changedSpy(bar, &pdfviewer::PDFRibbonQuickAccessBar::actionsChanged);
    QVERIFY(bar->pinAction(first));
    QVERIFY(!bar->pinAction(first));
    QVERIFY(bar->pinAction(second));
    QCOMPARE(bar->getActions(), QList<QAction*>({ first, second }));
    QCOMPARE(bar->getButtons().size(), 2);
    QCOMPARE(changedSpy.count(), 2);
    QVERIFY(bar->unpinAction(first));
    QVERIFY(!bar->unpinAction(first));
    bar->setActions({ second, nullptr, first, second });
    QCOMPARE(bar->getActions(), QList<QAction*>({ second, first }));

    // A deleted command disappears from the toolbar
    QAction* temporary = new QAction("Temporary", &host);
    bar->pinAction(temporary);
    QCOMPARE(bar->getActions().size(), 3);
    delete temporary;
    QCOMPARE(bar->getActions(), QList<QAction*>({ second, first }));

    // Customize menu: check boxes of the suggested and pinned commands, then the commands of the host
    QAction* customize = new QAction("Customize...", &host);
    customize->setObjectName("customize");
    bar->setSuggestedActions({ listed, first });
    bar->setCustomizeActions({ customize, nullptr, standaloneRibbon->getQuickAccessPositionAction() });
    bar->updateCustomizeMenu();
    QMenu* menu = bar->getCustomizeMenu();
    QAction* listedToggle = findMenuAction(menu, "quickAccessToggle_listed");
    QAction* firstToggle = findMenuAction(menu, "quickAccessToggle_first");
    QAction* secondToggle = findMenuAction(menu, "quickAccessToggle_second");
    QVERIFY(listedToggle && firstToggle && secondToggle);
    QVERIFY(!listedToggle->isChecked());
    QVERIFY(firstToggle->isChecked());
    QVERIFY(menu->actions().contains(customize));
    listedToggle->trigger();
    QVERIFY(bar->containsAction(listed));
    firstToggle->trigger();
    QVERIFY(!bar->containsAction(first));

    // Context menu of a button of the ribbon pins the command, of a button of the toolbar removes it
    pdfviewer::PDFRibbonButton* firstButton = nullptr;
    pdfviewer::PDFRibbonButton* unnamedButton = nullptr;
    for (pdfviewer::PDFRibbonButton* button : group->findChildren<pdfviewer::PDFRibbonButton*>())
    {
        if (button->getAction() == first)
        {
            firstButton = button;
        }
        if (button->getAction() == unnamed)
        {
            unnamedButton = button;
        }
    }
    QVERIFY(firstButton && unnamedButton);

    std::unique_ptr<QMenu> contextMenu(standaloneRibbon->createButtonContextMenu(firstButton, &host));
    QAction* addAction = findMenuAction(contextMenu.get(), "actionAddToQuickAccess");
    QVERIFY(addAction && addAction->isEnabled());
    QVERIFY(contextMenu->actions().contains(customize));
    QVERIFY(contextMenu->actions().contains(standaloneRibbon->getQuickAccessPositionAction()));
    addAction->trigger();
    QCOMPARE(bar->getActions().last(), first);

    // A command without a name can't be remembered
    contextMenu.reset(standaloneRibbon->createButtonContextMenu(unnamedButton, &host));
    QVERIFY(!findMenuAction(contextMenu.get(), "actionAddToQuickAccess")->isEnabled());

    pdfviewer::PDFRibbonButton* quickAccessButton = bar->getButtons().last();
    QCOMPARE(quickAccessButton->getAction(), first);
    contextMenu.reset(standaloneRibbon->createButtonContextMenu(quickAccessButton, &host));
    QAction* removeAction = findMenuAction(contextMenu.get(), "actionRemoveFromQuickAccess");
    QVERIFY(removeAction);
    removeAction->trigger();
    QVERIFY(!bar->containsAction(first));

    // Collapse of the ribbon from the context menu
    findMenuAction(contextMenu.get(), "actionContextCollapseRibbon")->trigger();
    QVERIFY(standaloneRibbon->isCollapsed());
    standaloneRibbon->setCollapsed(false);
}

void WorkspaceTest::quickAccessPositionMovesBar()
{
    QWidget host;
    pdfviewer::PDFRibbon* standaloneRibbon = new pdfviewer::PDFRibbon(&host);
    standaloneRibbon->addPage("home", "Home");
    QAction* action = new QAction("Command", &host);
    action->setObjectName("command");
    standaloneRibbon->getGroup("home", "group", "Group")->addLargeAction(action);
    standaloneRibbon->getQuickAccessBar()->pinAction(action);
    host.resize(900, 200);
    standaloneRibbon->resize(900, 160);
    host.show();
    QCoreApplication::processEvents();

    pdfviewer::PDFRibbonQuickAccessBar* bar = standaloneRibbon->getQuickAccessBar();
    QWidget* quickAccessRow = standaloneRibbon->findChild<QWidget*>("ribbonQuickAccessRow");
    QTabBar* tabBar = standaloneRibbon->findChild<QTabBar*>("ribbonTabBar");
    QVERIFY(quickAccessRow && tabBar);

    // Above the ribbon: own row above the tabs
    QCOMPARE(standaloneRibbon->getQuickAccessPosition(), pdfviewer::PDFRibbon::QuickAccessPosition::AboveRibbon);
    QCOMPARE(bar->parentWidget(), quickAccessRow);
    QVERIFY(quickAccessRow->isVisible());
    QVERIFY(quickAccessRow->geometry().bottom() < tabBar->parentWidget()->geometry().top() + 1);

    // In the row of the tabs: right of the tabs, the row above is hidden
    QSignalSpy positionSpy(standaloneRibbon, &pdfviewer::PDFRibbon::quickAccessPositionChanged);
    standaloneRibbon->getQuickAccessPositionAction()->trigger();
    QCoreApplication::processEvents();
    QCOMPARE(positionSpy.count(), 1);
    QCOMPARE(standaloneRibbon->getQuickAccessPosition(), pdfviewer::PDFRibbon::QuickAccessPosition::TabRow);
    QCOMPARE(bar->parentWidget(), tabBar->parentWidget());
    QVERIFY(!quickAccessRow->isVisible());
    QVERIFY(bar->isVisible());
    QVERIFY(bar->geometry().left() > tabBar->geometry().right());
    QVERIFY(bar->getButtons().front()->isVisible());

    standaloneRibbon->setQuickAccessPosition(pdfviewer::PDFRibbon::QuickAccessPosition::AboveRibbon);
    QCoreApplication::processEvents();
    QVERIFY(!standaloneRibbon->getQuickAccessPositionAction()->isChecked());
    QCOMPARE(bar->parentWidget(), quickAccessRow);
    QVERIFY(quickAccessRow->isVisible());
}

void WorkspaceTest::defaultQuickAccessOfWindow()
{
    // Save, Undo and Redo, as they were in the corner of the ribbon before
    QCOMPARE(workspace()->getQuickAccessCommands(), pdfviewer::PDFWorkspaceController::getDefaultQuickAccessCommands());
    QCOMPARE(ribbon()->getQuickAccessPosition(), pdfviewer::PDFRibbon::QuickAccessPosition::AboveRibbon);

    pdfviewer::PDFRibbonQuickAccessBar* bar = ribbon()->getQuickAccessBar();
    QVERIFY(bar->isVisible());
    for (pdfviewer::PDFRibbonButton* button : bar->getButtons())
    {
        QVERIFY(button->isVisible());
        QVERIFY(!button->icon().isNull());
    }

    // The corner of the tabs has no copies of them
    QTabBar* tabBar = m_window->findChild<QTabBar*>("ribbonTabBar");
    for (pdfviewer::PDFRibbonButton* button : tabBar->parentWidget()->findChildren<pdfviewer::PDFRibbonButton*>(QString(), Qt::FindDirectChildrenOnly))
    {
        QVERIFY(button->getAction() != command("actionSave"));
    }

    // Workspace commands are on the Help tab and in the menu of the toolbar
    QVERIFY(findRibbonButton("actionKeyboardShortcuts"));
    QVERIFY(findRibbonButton("actionCustomizeQuickAccess"));
    bar->updateCustomizeMenu();
    QVERIFY(bar->getCustomizeMenu()->actions().contains(workspace()->getProfilesMenu()->menuAction()));
    QVERIFY(bar->getCustomizeMenu()->actions().contains(workspace()->getShortcutsAction()));
}

void WorkspaceTest::pinFromRibbonContextMenu()
{
    pdfviewer::PDFRibbonButton* button = findRibbonButton("actionCompareDocuments");
    QVERIFY(button);

    std::unique_ptr<QMenu> menu(ribbon()->createButtonContextMenu(button, m_window.get()));
    QAction* addAction = findMenuAction(menu.get(), "actionAddToQuickAccess");
    QVERIFY(addAction);
    addAction->trigger();

    QVERIFY(workspace()->getQuickAccessCommands().contains("actionCompareDocuments"));
    QVERIFY(settings().value("Workspace/QuickAccess").toStringList().contains("actionCompareDocuments"));

    // Removed from the button of the toolbar
    pdfviewer::PDFRibbonButton* quickAccessButton = m_window->findChild<pdfviewer::PDFRibbonButton*>("quickAccess_actionCompareDocuments");
    QVERIFY(quickAccessButton);
    menu.reset(ribbon()->createButtonContextMenu(quickAccessButton, m_window.get()));
    findMenuAction(menu.get(), "actionRemoveFromQuickAccess")->trigger();
    QVERIFY(!workspace()->getQuickAccessCommands().contains("actionCompareDocuments"));
    QVERIFY(!settings().value("Workspace/QuickAccess").toStringList().contains("actionCompareDocuments"));
}

void WorkspaceTest::quickAccessButtonTriggersCommand()
{
    QAction* fitPage = command("actionFitPage");
    QVERIFY(fitPage);
    workspace()->setQuickAccessCommands({ "actionSave", "actionFitPage", "unknownCommand" });
    QCOMPARE(workspace()->getQuickAccessCommands(), QStringList({ "actionSave", "actionFitPage" }));
    QCoreApplication::processEvents();

    pdfviewer::PDFRibbonButton* button = m_window->findChild<pdfviewer::PDFRibbonButton*>("quickAccess_actionFitPage");
    QVERIFY(button && button->isVisible());
    QSignalSpy triggeredSpy(fitPage, &QAction::triggered);
    QTest::mouseClick(button, Qt::LeftButton);
    QCOMPARE(triggeredSpy.count(), 1);

    // The tooltip of the button shows the shortcut
    QVERIFY(button->toolTip().contains(fitPage->shortcut().toString(QKeySequence::NativeText)));

    workspace()->setQuickAccessCommands(pdfviewer::PDFWorkspaceController::getDefaultQuickAccessCommands());
}

void WorkspaceTest::quickAccessInTabRowIsPersisted()
{
    ribbon()->setQuickAccessPosition(pdfviewer::PDFRibbon::QuickAccessPosition::TabRow);
    QCoreApplication::processEvents();
    QVERIFY(settings().value("Workspace/QuickAccessInTabRow").toBool());

    // Narrow window: the toolbar in the row of the tabs never overlaps the tabs
    QTabBar* tabBar = m_window->findChild<QTabBar*>("ribbonTabBar");
    pdfviewer::PDFRibbonQuickAccessBar* bar = ribbon()->getQuickAccessBar();
    for (const int width : { 1400, 1000, 800 })
    {
        m_window->resize(width, 800);
        QCoreApplication::processEvents();
        QTest::qWait(20);
        QVERIFY2(bar->geometry().left() > tabBar->geometry().right(), qPrintable(QString("Width %1").arg(width)));
        QVERIFY2(bar->geometry().right() <= tabBar->parentWidget()->width(), qPrintable(QString("Width %1").arg(width)));
    }

    ribbon()->setQuickAccessPosition(pdfviewer::PDFRibbon::QuickAccessPosition::AboveRibbon);
    QVERIFY(!settings().value("Workspace/QuickAccessInTabRow").toBool());
}

void WorkspaceTest::customizeDialog()
{
    const std::vector<pdfviewer::PDFWorkspaceCommand> commands = workspace()->getCommands();
    QVERIFY(commands.size() > 50);

    // Every command once, with a name and a place
    QSet<QAction*> actions;
    for (const pdfviewer::PDFWorkspaceCommand& workspaceCommand : commands)
    {
        QVERIFY(!actions.contains(workspaceCommand.action));
        actions.insert(workspaceCommand.action);
        QVERIFY(!workspaceCommand.action->objectName().isEmpty());
        QVERIFY(!workspaceCommand.location.isEmpty());
    }
    QVERIFY(actions.contains(command("dimensiontool_LinearAction")));
    QVERIFY(actions.contains(command("fixturecount_CountAction")));

    QAction* save = command("actionSave");
    QAction* undo = command("actionUndo");
    QAction* linear = command("dimensiontool_LinearAction");
    pdfviewer::PDFQuickAccessDialog dialog(commands, { save, undo }, false, m_window.get());

    // Commands of one tab
    dialog.setCategory("measure");
    const QList<QAction*> measureActions = dialog.getVisibleAvailableActions();
    QVERIFY(measureActions.contains(linear));
    QVERIFY(!measureActions.contains(save));

    dialog.setCategory(QString());
    dialog.setFilter("polyline");
    const QList<QAction*> filteredActions = dialog.getVisibleAvailableActions();
    QVERIFY(!filteredActions.isEmpty());
    QVERIFY(filteredActions.contains(command("dimensiontool_PolylineAction")));
    QVERIFY(!filteredActions.contains(save));

    dialog.addAvailableAction(linear);
    dialog.addAvailableAction(linear);
    QCOMPARE(dialog.getActions(), QList<QAction*>({ save, undo, linear }));
    dialog.moveCurrentAction(linear, -1);
    QCOMPARE(dialog.getActions(), QList<QAction*>({ save, linear, undo }));
    dialog.moveCurrentAction(save, -1);
    QCOMPARE(dialog.getActions(), QList<QAction*>({ save, linear, undo }));
    dialog.removeCurrentAction(save);
    QCOMPARE(dialog.getActions(), QList<QAction*>({ linear, undo }));
    dialog.resetToDefault({ save });
    QCOMPARE(dialog.getActions(), QList<QAction*>({ save }));
    QVERIFY(!dialog.isInTabRow());

    QListWidget* currentList = dialog.findChild<QListWidget*>("quickAccessCurrentList");
    QVERIFY(currentList);
    QCOMPARE(currentList->count(), 1);
}

void WorkspaceTest::shortcutEditorTakesShortcutFromOtherCommand()
{
    QAction* handTool = command("actionHandTool");
    QAction* selectText = command("actionSelectText");
    QVERIFY(handTool && selectText);
    QCOMPARE(handTool->shortcut(), QKeySequence(Qt::Key_H));

    pdfviewer::PDFShortcutsDialog dialog(workspace()->getCommands(), m_window.get());
    QCOMPARE(dialog.findCommandsUsing(QKeySequence(Qt::Key_H)), QList<QAction*>({ handTool }));

    dialog.selectCommand(selectText);
    QCOMPARE(dialog.getSelectedCommand(), selectText);
    const QList<QAction*> conflicts = dialog.assignShortcut(QKeySequence(Qt::Key_H), false);
    QCOMPARE(conflicts, QList<QAction*>({ handTool }));
    QCOMPARE(dialog.getShortcuts().at(selectText), QList<QKeySequence>({ QKeySequence(Qt::Key_H) }));
    QVERIFY(dialog.getShortcuts().at(handTool).isEmpty());
    QVERIFY(dialog.findChild<QLabel*>("shortcutsConflictLabel")->text().contains("removed"));

    // An alternative shortcut is added to the existing one
    dialog.assignShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_V), true);
    QCOMPARE(dialog.getShortcuts().at(selectText).size(), 2);

    // Nothing is changed before the dialog is accepted
    QCOMPARE(handTool->shortcut(), QKeySequence(Qt::Key_H));

    workspace()->setShortcuts(dialog.getShortcuts());
    QCOMPARE(selectText->shortcuts(), QList<QKeySequence>({ QKeySequence(Qt::Key_H), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_V) }));
    QVERIFY(handTool->shortcuts().isEmpty());
    QCOMPARE(settings().value("Actions/actionSelectText").toString(), QString("H; Ctrl+Alt+V"));
    QCOMPARE(settings().value("Actions/actionHandTool").toString(), QString());
    checkNoAmbiguousShortcuts();

    // Defaults are kept
    QCOMPARE(pdfviewer::PDFActionManager::getDefaultShortcuts(handTool), QList<QKeySequence>({ QKeySequence(Qt::Key_H) }));
    QCOMPARE(pdfviewer::PDFActionManager::getDefaultShortcuts(selectText), QList<QKeySequence>({ QKeySequence(Qt::Key_V) }));
}

void WorkspaceTest::shortcutEditorResets()
{
    QAction* handTool = command("actionHandTool");
    QAction* selectText = command("actionSelectText");

    pdfviewer::PDFShortcutsDialog dialog(workspace()->getCommands(), m_window.get());

    // Default of the hand tool (H) is taken back from the text selection
    dialog.selectCommand(handTool);
    dialog.resetShortcut();
    QCOMPARE(dialog.getShortcuts().at(handTool), QList<QKeySequence>({ QKeySequence(Qt::Key_H) }));
    QCOMPARE(dialog.getShortcuts().at(selectText), QList<QKeySequence>({ QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_V) }));

    dialog.selectCommand(selectText);
    dialog.clearShortcut();
    QVERIFY(dialog.getShortcuts().at(selectText).isEmpty());

    dialog.resetAllShortcuts();
    for (const auto& [action, shortcuts] : dialog.getShortcuts())
    {
        QCOMPARE(shortcuts, pdfviewer::PDFActionManager::getDefaultShortcuts(action));
    }

    workspace()->setShortcuts(dialog.getShortcuts());
    QCOMPARE(handTool->shortcut(), QKeySequence(Qt::Key_H));
    QCOMPARE(selectText->shortcut(), QKeySequence(Qt::Key_V));
    checkNoAmbiguousShortcuts();
}

void WorkspaceTest::shortcutEditorFilter()
{
    pdfviewer::PDFShortcutsDialog dialog(workspace()->getCommands(), m_window.get());
    const int allCommands = dialog.getVisibleCommands().size();
    QVERIFY(allCommands > 50);

    // Commands without a shortcut of the window are not listed (they would not work)
    for (QAction* action : dialog.getVisibleCommands())
    {
        QVERIFY(!action->objectName().isEmpty());
    }

    dialog.setFilter("Hand");
    QVERIFY(dialog.getVisibleCommands().contains(command("actionHandTool")));
    QVERIFY(dialog.getVisibleCommands().size() < allCommands);

    // By the text of the shortcut
    dialog.setFilter(QKeySequence(Qt::CTRL | Qt::Key_0).toString(QKeySequence::NativeText));
    QVERIFY(dialog.getVisibleCommands().contains(command("actionFitPage")));

    dialog.setFilter(QString());
    QCOMPARE(dialog.getVisibleCommands().size(), allCommands);
}

void WorkspaceTest::allShortcutsOfCommandArePersisted()
{
    // Fit Width has two shortcuts (Ctrl+2 and W), both are written and read
    QAction* fitWidth = command("actionFitWidth");
    QVERIFY(fitWidth);
    QCOMPARE(fitWidth->shortcuts().size(), 2);
    QCOMPARE(pdfviewer::PDFActionManager::getDefaultShortcuts(fitWidth).size(), 2);

    QSettings writtenSettings = settings();
    pdfviewer::PDFActionManager::writeShortcuts(writtenSettings, { fitWidth });
    writtenSettings.sync();
    QCOMPARE(writtenSettings.value("Actions/actionFitWidth").toString(), QString("Ctrl+2; W"));

    const QList<QKeySequence> shortcuts = fitWidth->shortcuts();
    fitWidth->setShortcuts({ });
    pdfviewer::PDFActionManager::readShortcuts(writtenSettings, { fitWidth });
    QCOMPARE(fitWidth->shortcuts(), shortcuts);

    // A single shortcut of an older version is read too
    writtenSettings.setValue("Actions/actionFitWidth", "Ctrl+2");
    pdfviewer::PDFActionManager::readShortcuts(writtenSettings, { fitWidth });
    QCOMPARE(fitWidth->shortcuts(), QList<QKeySequence>({ QKeySequence(Qt::CTRL | Qt::Key_2) }));
    fitWidth->setShortcuts(shortcuts);
    pdfviewer::PDFActionManager::writeShortcuts(writtenSettings, { fitWidth });
}

void WorkspaceTest::newCommandDoesNotTakeUsedShortcut()
{
    // The user gave the key N to a command of an older version, a command added
    // by this version has the key N as its default
    QSettings userSettings(m_directory.filePath("new-command.ini"), QSettings::IniFormat);
    userSettings.setValue("Actions/oldCommand", "N; Ctrl+Alt+N");

    QAction oldCommand;
    oldCommand.setObjectName("oldCommand");
    QAction newCommand;
    newCommand.setObjectName("newCommand");
    newCommand.setShortcuts({ QKeySequence(Qt::Key_N), QKeySequence(Qt::CTRL | Qt::Key_F12) });
    QAction newPanelCommand;
    newPanelCommand.setObjectName("newPanelCommand");
    newPanelCommand.setProperty("pdf4qtShortcutScope", "panel");
    newPanelCommand.setShortcut(QKeySequence(Qt::Key_N));

    pdfviewer::PDFActionManager::readShortcuts(userSettings, { &newCommand, &oldCommand, &newPanelCommand });
    QCOMPARE(oldCommand.shortcuts().size(), 2);
    QCOMPARE(newCommand.shortcuts(), QList<QKeySequence>({ QKeySequence(Qt::CTRL | Qt::Key_F12) }));
    QCOMPARE(newPanelCommand.shortcut(), QKeySequence(Qt::Key_N));
}

void WorkspaceTest::shortcutsOfOlderVersionAreCompleted()
{
    // Older versions stored only the first shortcut, Ctrl+= of Zoom In was lost
    QSettings userSettings(m_directory.filePath("older-shortcuts.ini"), QSettings::IniFormat);
    userSettings.setValue("Actions/zoomIn", "Ctrl++");
    userSettings.setValue("Actions/fitWidth", "Ctrl+2");
    userSettings.setValue("Actions/fitPage", "Ctrl+9");
    userSettings.setValue("Actions/other", "W");

    const QKeySequence plus("Ctrl++");
    const QKeySequence equal("Ctrl+=");
    QAction zoomIn;
    zoomIn.setObjectName("zoomIn");
    zoomIn.setShortcuts({ plus, equal });
    QAction fitWidth;
    fitWidth.setObjectName("fitWidth");
    fitWidth.setShortcuts({ QKeySequence("Ctrl+2"), QKeySequence("W") });
    QAction fitPage;
    fitPage.setObjectName("fitPage");
    fitPage.setShortcuts({ QKeySequence("Ctrl+0"), QKeySequence("Ctrl+8") });
    QAction other;
    other.setObjectName("other");
    const std::vector<QAction*> actions = { &zoomIn, &fitWidth, &fitPage, &other };

    pdfviewer::PDFActionManager::readShortcuts(userSettings, actions);
    QCOMPARE(zoomIn.shortcuts(), QList<QKeySequence>({ plus, equal }));
    QCOMPARE(fitWidth.shortcuts(), QList<QKeySequence>({ QKeySequence("Ctrl+2") }));
    QCOMPARE(fitPage.shortcuts(), QList<QKeySequence>({ QKeySequence("Ctrl+9") }));

    // A shortcut removed by the user in this version stays removed
    zoomIn.setShortcuts({ plus });
    pdfviewer::PDFActionManager::writeShortcuts(userSettings, actions);
    zoomIn.setShortcuts({ plus, equal });
    pdfviewer::PDFActionManager::readShortcuts(userSettings, actions);
    QCOMPARE(zoomIn.shortcuts(), QList<QKeySequence>({ plus }));
}

void WorkspaceTest::optionsRefuseUsedShortcut()
{
    QAction first("First");
    first.setObjectName("first");
    first.setShortcut(QKeySequence(Qt::CTRL | Qt::Key_1));
    QAction second("Second");
    second.setObjectName("second");
    second.setShortcut(QKeySequence(Qt::CTRL | Qt::Key_2));

    pdf::PDFCMSManager cmsManager(nullptr);
    pdfviewer::PDFViewerSettings viewerSettings(nullptr);
    pdfviewer::PDFViewerSettingsDialog dialog(viewerSettings.getSettings(), pdf::PDFCMSSettings(), pdfviewer::PDFViewerSettingsDialog::OtherSettings(), pdf::PDFCertificateStore(),
                                              { &first, &second }, &cmsManager, QStringList(), pdf::PDFPluginInfos(), m_window.get());
    QTableWidget* table = dialog.findChild<QTableWidget*>("shortcutsTableWidget");
    QVERIFY(table);
    QCOMPARE(table->rowCount(), 2);

    QString message;
    QTimer timer;
    timer.setInterval(20);
    connect(&timer, &QTimer::timeout, this, [&message]()
    {
        if (QMessageBox* messageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
        {
            message = messageBox->text();
            messageBox->accept();
        }
    });
    timer.start();

    // Two commands with one shortcut would do nothing, the dialog stays open
    table->item(1, 1)->setText("Ctrl+1");
    dialog.accept();
    QVERIFY2(message.contains("Ctrl+1") && message.contains("First") && message.contains("Second"), qPrintable(message));
    QVERIFY(dialog.result() != QDialog::Accepted);
    QCOMPARE(second.shortcut(), QKeySequence(Qt::CTRL | Qt::Key_2));

    // The shortcuts are swapped
    message.clear();
    table->item(0, 1)->setText("Ctrl+2");
    dialog.accept();
    QVERIFY2(message.isEmpty(), qPrintable(message));
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QCOMPARE(first.shortcut(), QKeySequence(Qt::CTRL | Qt::Key_2));
    QCOMPARE(second.shortcut(), QKeySequence(Qt::CTRL | Qt::Key_1));
}

void WorkspaceTest::builtInProfilesUseExistingCommands()
{
    for (const pdfviewer::PDFWorkspaceProfile& profile : pdfviewer::PDFWorkspaceProfileLibrary::getBuiltInProfiles())
    {
        for (const QString& name : profile.quickAccessCommands)
        {
            QAction* action = command(name);
            QVERIFY2(action, qPrintable(QString("Command '%1' of the profile '%2' does not exist").arg(name, profile.name)));
            QVERIFY2(!action->icon().isNull(), qPrintable(QString("Command '%1' of the profile '%2' has no icon").arg(name, profile.name)));
        }

        for (const auto& [name, visible] : profile.panels)
        {
            Q_UNUSED(visible);
            QVERIFY2(command(name), qPrintable(QString("Panel '%1' of the profile '%2' does not exist").arg(name, profile.name)));
            QVERIFY(pdfviewer::PDFWorkspaceController::getPanelCommandNames().contains(name));
        }

        QVERIFY2(ribbon()->getPage(profile.ribbonPage), qPrintable(profile.ribbonPage));
    }
}

void WorkspaceTest::applyBuiltInProfiles()
{
    QSignalSpy profileSpy(workspace(), &pdfviewer::PDFWorkspaceController::currentProfileChanged);
    QVERIFY(workspace()->applyProfile("Takeoff"));
    QCoreApplication::processEvents();
    QCOMPARE(profileSpy.count(), 1);
    QCOMPARE(workspace()->getCurrentProfileName(), QString("Takeoff"));
    QCOMPARE(settings().value("Workspace/CurrentProfile").toString(), QString("Takeoff"));

    const pdfviewer::PDFWorkspaceProfile takeoff = *workspace()->getLibrary().findProfile("Takeoff");
    QCOMPARE(workspace()->getQuickAccessCommands(), takeoff.quickAccessCommands);
    QCOMPARE(settings().value("Workspace/QuickAccess").toStringList(), takeoff.quickAccessCommands);
    QCOMPARE(ribbon()->getCurrentPageId(), QString("measure"));
    QVERIFY(command("actionMarkupsList")->isChecked());
    QDockWidget* countPanel = m_window->findChild<QDockWidget*>("fixturecount_Panel");
    QVERIFY(countPanel);
    QTRY_VERIFY(countPanel->isVisible());
    checkNoAmbiguousShortcuts();

    // Captured profile of the window shows the panels
    const pdfviewer::PDFWorkspaceProfile captured = workspace()->captureProfile("Captured", false);
    QCOMPARE(captured.panels.at("actionMarkupsList"), true);
    QCOMPARE(captured.panels.at("fixturecount_ShowPanelAction"), true);
    QCOMPARE(captured.ribbonPage, QString("measure"));
    QVERIFY(captured.windowState.isEmpty());

    QVERIFY(workspace()->applyProfile("office"));
    QCoreApplication::processEvents();
    QCOMPARE(ribbon()->getCurrentPageId(), QString("home"));
    QVERIFY(!command("actionMarkupsList")->isChecked());
    QTRY_VERIFY(!countPanel->isVisible());
    QVERIFY(workspace()->getQuickAccessCommands().contains("actionExport_to_Word"));

    QVERIFY(workspace()->applyProfile("Review"));
    QCOMPARE(ribbon()->getCurrentPageId(), QString("comment"));
    QVERIFY(workspace()->getQuickAccessCommands().contains("actionCreateCloudRectangle"));

    QVERIFY(!workspace()->applyProfile("No such profile"));
    QVERIFY(workspace()->applyProfile("Default"));
    QCOMPARE(workspace()->getQuickAccessCommands(), pdfviewer::PDFWorkspaceController::getDefaultQuickAccessCommands());
    QVERIFY(!command("actionMarkupsList")->isChecked());
}

void WorkspaceTest::builtInProfileKeepsShortcutsOfUser()
{
    QAction* polyline = command("actionCreatePolyline");
    QVERIFY(polyline);
    std::map<QAction*, QList<QKeySequence>> shortcuts;
    shortcuts[polyline] = { QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_P) };
    workspace()->setShortcuts(shortcuts);

    QVERIFY(workspace()->applyProfile("Takeoff"));
    QCOMPARE(polyline->shortcut(), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_P));

    shortcuts[polyline] = pdfviewer::PDFActionManager::getDefaultShortcuts(polyline);
    workspace()->setShortcuts(shortcuts);
    QVERIFY(workspace()->applyProfile("Default"));
}

void WorkspaceTest::userProfileRestoresLayout()
{
    QAction* polyline = command("actionCreatePolyline");
    std::map<QAction*, QList<QKeySequence>> shortcuts;
    shortcuts[polyline] = { QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Y) };
    workspace()->setShortcuts(shortcuts);
    workspace()->setQuickAccessCommands({ "actionPrint", "fixturecount_CountAction" });
    ribbon()->setQuickAccessPosition(pdfviewer::PDFRibbon::QuickAccessPosition::TabRow);
    ribbon()->setCurrentPage("lighting");
    QCoreApplication::processEvents();

    pdfviewer::PDFWorkspaceProfile profile = workspace()->captureProfile("Estimating", true);
    QVERIFY(!profile.windowState.isEmpty());
    QCOMPARE(profile.shortcuts.size(), size_t(1));
    QCOMPARE(profile.shortcuts.at("actionCreatePolyline"), QString("Ctrl+Alt+Y"));
    QVERIFY(profile.resetOtherShortcuts);
    workspace()->getLibrary().setProfile(profile);
    QVERIFY(workspace()->saveLibrary());
    QVERIFY(QFile::exists(pdfviewer::PDFWorkspaceController::getLibraryFileName()));

    // A built-in profile changes the layout, the shortcut of the user stays
    QVERIFY(workspace()->applyProfile("Default"));
    QCOMPARE(ribbon()->getQuickAccessPosition(), pdfviewer::PDFRibbon::QuickAccessPosition::AboveRibbon);
    QCOMPARE(polyline->shortcut(), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Y));

    // Reset the shortcut, then the profile of the user brings everything back
    shortcuts[polyline] = pdfviewer::PDFActionManager::getDefaultShortcuts(polyline);
    workspace()->setShortcuts(shortcuts);

    pdfviewer::PDFWorkspaceProfileLibrary readLibrary;
    QVERIFY(readLibrary.load(pdfviewer::PDFWorkspaceController::getLibraryFileName()));
    QVERIFY(readLibrary.findProfile("Estimating"));

    QVERIFY(workspace()->applyProfile("estimating"));
    QCoreApplication::processEvents();
    QCOMPARE(workspace()->getQuickAccessCommands(), QStringList({ "actionPrint", "fixturecount_CountAction" }));
    QCOMPARE(ribbon()->getQuickAccessPosition(), pdfviewer::PDFRibbon::QuickAccessPosition::TabRow);
    QCOMPARE(ribbon()->getCurrentPageId(), QString("lighting"));
    QCOMPARE(polyline->shortcut(), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Y));
    QCOMPARE(settings().value("Actions/actionCreatePolyline").toString(), QString("Ctrl+Alt+Y"));

    // The profile of the user resets the other shortcuts
    QAction* rectangle = command("actionCreateRectangle");
    shortcuts.clear();
    shortcuts[rectangle] = { QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_R) };
    workspace()->setShortcuts(shortcuts);
    QVERIFY(workspace()->applyProfile("Estimating"));
    QCOMPARE(rectangle->shortcuts(), pdfviewer::PDFActionManager::getDefaultShortcuts(rectangle));

    QVERIFY(workspace()->applyProfile("Default"));
    shortcuts.clear();
    shortcuts[polyline] = pdfviewer::PDFActionManager::getDefaultShortcuts(polyline);
    workspace()->setShortcuts(shortcuts);
    checkNoAmbiguousShortcuts();
}

void WorkspaceTest::profileShortcutIsNotAmbiguous()
{
    QAction* handTool = command("actionHandTool");
    QAction* selectText = command("actionSelectText");

    pdfviewer::PDFWorkspaceProfile profile;
    profile.name = "Swapped";
    profile.quickAccessCommands = pdfviewer::PDFWorkspaceController::getDefaultQuickAccessCommands();
    profile.shortcuts["actionSelectText"] = "H";
    profile.resetOtherShortcuts = false;
    workspace()->applyProfile(profile);

    QCOMPARE(selectText->shortcut(), QKeySequence(Qt::Key_H));
    QVERIFY(handTool->shortcuts().isEmpty());
    checkNoAmbiguousShortcuts();

    profile.shortcuts.clear();
    profile.resetOtherShortcuts = true;
    workspace()->applyProfile(profile);
    QCOMPARE(selectText->shortcut(), QKeySequence(Qt::Key_V));
    QCOMPARE(handTool->shortcut(), QKeySequence(Qt::Key_H));
    QVERIFY(workspace()->applyProfile("Default"));
}

void WorkspaceTest::profilesDialog()
{
    pdfviewer::PDFWorkspaceProfilesDialog dialog(workspace(), m_window.get());
    QListWidget* list = dialog.findChild<QListWidget*>("workspaceProfilesList");
    QVERIFY(list);
    QVERIFY(list->count() >= 4);
    QCOMPARE(dialog.getSelectedProfileName(), QString("Default"));
    QVERIFY(list->currentItem()->text().contains("current"));

    QPushButton* removeButton = dialog.findChild<QPushButton*>("workspaceProfilesRemoveButton");
    QPushButton* renameButton = dialog.findChild<QPushButton*>("workspaceProfilesRenameButton");
    QVERIFY(removeButton && renameButton);
    QVERIFY(!removeButton->isEnabled());
    QVERIFY(!renameButton->isEnabled());

    dialog.selectProfile("Review");
    dialog.applySelectedProfile();
    QCOMPARE(workspace()->getCurrentProfileName(), QString("Review"));
    QCOMPARE(ribbon()->getCurrentPageId(), QString("comment"));

    // The built-in profile is changed by the current layout, then reset
    workspace()->setQuickAccessCommands({ "actionSave", "actionCreateArrow" });
    dialog.updateSelectedProfile();
    QVERIFY(workspace()->getLibrary().isBuiltInModified("Review"));
    QCOMPARE(workspace()->getLibrary().findProfile("Review")->quickAccessCommands, QStringList({ "actionSave", "actionCreateArrow" }));
    QVERIFY(!workspace()->getLibrary().findProfile("Review")->description.isEmpty());
    QVERIFY(removeButton->isEnabled());
    QVERIFY(!renameButton->isEnabled());

    // Saved in the file, read by a new library
    pdfviewer::PDFWorkspaceProfileLibrary readLibrary;
    QVERIFY(readLibrary.load(pdfviewer::PDFWorkspaceController::getLibraryFileName()));
    QVERIFY(readLibrary.isBuiltInModified("Review"));

    dialog.removeSelectedProfile();
    QVERIFY(!workspace()->getLibrary().isBuiltInModified("Review"));
    QVERIFY(workspace()->getLibrary().findProfile("Review")->quickAccessCommands.contains("actionCompareDocuments"));

    // A profile of the user can be renamed and removed
    dialog.selectProfile("Estimating");
    QCOMPARE(dialog.getSelectedProfileName(), QString("Estimating"));
    QVERIFY(renameButton->isEnabled());
    dialog.removeSelectedProfile();
    QVERIFY(!workspace()->getLibrary().findProfile("Estimating"));

    // The menu of the profiles lists them and applies them
    QMenu* profilesMenu = workspace()->getProfilesMenu();
    Q_EMIT profilesMenu->aboutToShow();
    QAction* takeoffAction = findMenuAction(profilesMenu, "workspaceProfile_Takeoff");
    QVERIFY(takeoffAction);
    QVERIFY(profilesMenu->actions().contains(workspace()->getSaveProfileAction()));
    QVERIFY(profilesMenu->actions().contains(workspace()->getManageProfilesAction()));
    takeoffAction->trigger();
    QCOMPARE(workspace()->getCurrentProfileName(), QString("Takeoff"));
    Q_EMIT profilesMenu->aboutToShow();
    QVERIFY(findMenuAction(profilesMenu, "workspaceProfile_Takeoff")->isChecked());

    QVERIFY(workspace()->applyProfile("Default"));
}

void WorkspaceTest::renamedProfileStaysCurrent()
{
    workspace()->getLibrary().setProfile(workspace()->captureProfile("Site Work", false));
    QVERIFY(workspace()->saveLibrary());
    QVERIFY(workspace()->applyProfile("Site Work"));

    pdfviewer::PDFWorkspaceProfilesDialog dialog(workspace(), m_window.get());
    dialog.selectProfile("Site Work");
    QTimer::singleShot(0, this, []()
    {
        QInputDialog* inputDialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        QVERIFY(inputDialog);
        inputDialog->setTextValue("Site Lighting");
        inputDialog->accept();
    });
    dialog.findChild<QPushButton*>("workspaceProfilesRenameButton")->click();
    QCOMPARE(dialog.getSelectedProfileName(), QString("Site Lighting"));
    QCOMPARE(workspace()->getCurrentProfileName(), QString("Site Lighting"));
    QCOMPARE(settings().value("Workspace/CurrentProfile").toString(), QString("Site Lighting"));

    dialog.removeSelectedProfile();
    QVERIFY(workspace()->applyProfile("Default"));
}

void WorkspaceTest::damagedLibraryIsKept()
{
    const QString fileName = m_directory.filePath("damaged-profiles.json");
    const QByteArray content = "{ \"version\": 1, \"profiles\": [ { \"name\": \"Esti";
    {
        QFile file(fileName);
        QVERIFY(file.open(QFile::WriteOnly));
        file.write(content);
    }

    // The profiles of the user are not lost by the next save
    pdfviewer::PDFWorkspaceProfileLibrary library;
    QVERIFY(!library.load(fileName));
    library.setProfile(workspace()->captureProfile("New", false));
    QVERIFY(library.save(fileName));

    QFile damagedFile(fileName + ".damaged");
    QVERIFY(damagedFile.open(QFile::ReadOnly));
    QCOMPARE(damagedFile.readAll(), content);
    damagedFile.close();

    pdfviewer::PDFWorkspaceProfileLibrary readLibrary;
    QVERIFY(readLibrary.load(fileName));
    QVERIFY(readLibrary.findProfile("New"));

    // A valid file is replaced without a copy
    QVERIFY(QFile::remove(fileName + ".damaged"));
    QVERIFY(library.save(fileName));
    QVERIFY(!QFile::exists(fileName + ".damaged"));
}

void WorkspaceTest::screenshot()
{
    // Pictures of the window for the documentation: PDF4QT_WORKSPACE_SCREENSHOT=<file with %1>
    const QString fileName = qEnvironmentVariable("PDF4QT_WORKSPACE_SCREENSHOT");
    if (fileName.isEmpty())
    {
        QSKIP("PDF4QT_WORKSPACE_SCREENSHOT is not set");
    }

    m_window->resize(1500, 900);
    QVERIFY(workspace()->applyProfile("Takeoff"));
    QTest::qWait(500);
    QVERIFY(m_window->grab().save(fileName.arg("takeoff")));

    ribbon()->setQuickAccessPosition(pdfviewer::PDFRibbon::QuickAccessPosition::TabRow);
    QTest::qWait(200);
    QVERIFY(m_window->grab().save(fileName.arg("tab-row")));
    ribbon()->setQuickAccessPosition(pdfviewer::PDFRibbon::QuickAccessPosition::AboveRibbon);

    pdfviewer::PDFShortcutsDialog shortcutsDialog(workspace()->getCommands(), m_window.get());
    shortcutsDialog.show();
    shortcutsDialog.selectCommand(command("actionSelectText"));
    QTest::qWait(200);
    QVERIFY(shortcutsDialog.grab().save(fileName.arg("shortcuts")));

    pdfviewer::PDFQuickAccessDialog quickAccessDialog(workspace()->getCommands(), ribbon()->getQuickAccessBar()->getActions(), false, m_window.get());
    quickAccessDialog.setCategory("measure");
    quickAccessDialog.show();
    QTest::qWait(200);
    QVERIFY(quickAccessDialog.grab().save(fileName.arg("customize")));

    pdfviewer::PDFWorkspaceProfilesDialog profilesDialog(workspace(), m_window.get());
    profilesDialog.show();
    QTest::qWait(200);
    QVERIFY(profilesDialog.grab().save(fileName.arg("profiles")));

    QVERIFY(workspace()->applyProfile("Default"));
}

QTEST_MAIN(WorkspaceTest)

#include "tst_workspacetest.moc"
