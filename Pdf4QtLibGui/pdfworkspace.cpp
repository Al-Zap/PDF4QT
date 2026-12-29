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

#include "pdfworkspace.h"
#include "pdfribbon.h"
#include "pdfprogramcontroller.h"
#include "pdfwidgetutils.h"

#include <QDir>
#include <QMenu>
#include <QFile>
#include <QLabel>
#include <QAction>
#include <QSaveFile>
#include <QSettings>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QBoxLayout>
#include <QDockWidget>
#include <QFileDialog>
#include <QHeaderView>
#include <QJsonArray>
#include <QListWidget>
#include <QMainWindow>
#include <QMessageBox>
#include <QPushButton>
#include <QInputDialog>
#include <QTableWidget>
#include <QActionGroup>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QKeySequenceEdit>

#include "pdfdbgheap.h"

namespace pdfviewer
{

/// Helper functions of the workspace (profiles, quick access toolbar, shortcuts)
class PDFWorkspaceHelper
{
public:
    PDFWorkspaceHelper() = delete;

    static constexpr int PROFILE_VERSION = 1;

    struct PanelCommand
    {
        const char* command;    ///< Command, which shows the panel
        const char* dock;       ///< Dock widget of the panel, if the command can't hide it
    };

    static std::vector<PanelCommand> getPanelCommands()
    {
        return {
            { "actionMarkupsList", "" },
            { "actionToolChest", "" },
            { "actionPlanSet", "" },
            { "fixturecount_ShowPanelAction", "fixturecount_Panel" },
        };
    }

    static QSettings createSettings()
    {
        return QSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    }

    /// Commands, which work only in a mode (tools of the page content editor), have
    /// a scope. Shortcuts of different scopes don't collide.
    static QString getShortcutScope(const QAction* action)
    {
        return PDFActionManager::getShortcutScope(action);
    }

    static QString getCleanText(const QAction* action)
    {
        return PDFRibbonButton::getCleanText(action->text());
    }

    static bool isSameName(const QString& left, const QString& right)
    {
        return left.trimmed().compare(right.trimmed(), Qt::CaseInsensitive) == 0;
    }

    static QListWidgetItem* createCommandItem(QAction* action, const QString& location)
    {
        QListWidgetItem* item = new QListWidgetItem(action->icon(), getCleanText(action));
        item->setData(Qt::UserRole, QVariant::fromValue(static_cast<QObject*>(action)));
        if (!location.isEmpty())
        {
            item->setToolTip(location);
        }
        return item;
    }

    static QAction* getItemAction(const QListWidgetItem* item)
    {
        return item ? qobject_cast<QAction*>(item->data(Qt::UserRole).value<QObject*>()) : nullptr;
    }
};

QString PDFWorkspaceController::s_libraryFileName;
QList<PDFWorkspaceController*> PDFWorkspaceController::s_controllers;

QJsonObject PDFWorkspaceProfile::toJson() const
{
    QJsonObject object;
    object.insert("version", PDFWorkspaceHelper::PROFILE_VERSION);
    object.insert("name", name);

    if (!description.isEmpty())
    {
        object.insert("description", description);
    }

    object.insert("quickAccess", QJsonArray::fromStringList(quickAccessCommands));
    object.insert("quickAccessInTabRow", quickAccessInTabRow);

    QJsonObject shortcutsObject;
    for (const auto& [command, shortcut] : shortcuts)
    {
        shortcutsObject.insert(command, shortcut);
    }
    object.insert("shortcuts", shortcutsObject);
    object.insert("resetOtherShortcuts", resetOtherShortcuts);

    if (!ribbonPage.isEmpty())
    {
        object.insert("ribbonTab", ribbonPage);
    }
    object.insert("ribbonCollapsed", ribbonCollapsed);

    QJsonObject panelsObject;
    for (const auto& [command, visible] : panels)
    {
        panelsObject.insert(command, visible);
    }
    object.insert("panels", panelsObject);

    if (!windowState.isEmpty())
    {
        object.insert("windowState", QString::fromLatin1(windowState.toBase64()));
    }

    return object;
}

std::optional<PDFWorkspaceProfile> PDFWorkspaceProfile::fromJson(const QJsonObject& object)
{
    const QString name = object.value("name").toString().trimmed();
    if (name.isEmpty() || object.value("version").toInt(0) < 1)
    {
        return std::nullopt;
    }

    PDFWorkspaceProfile profile;
    profile.name = name;
    profile.description = object.value("description").toString();

    for (const QJsonValue& value : object.value("quickAccess").toArray())
    {
        const QString command = value.toString();
        if (!command.isEmpty() && !profile.quickAccessCommands.contains(command))
        {
            profile.quickAccessCommands << command;
        }
    }

    profile.quickAccessInTabRow = object.value("quickAccessInTabRow").toBool(false);

    const QJsonObject shortcutsObject = object.value("shortcuts").toObject();
    for (auto it = shortcutsObject.begin(); it != shortcutsObject.end(); ++it)
    {
        if (!it.key().isEmpty() && it.value().isString())
        {
            profile.shortcuts[it.key()] = it.value().toString();
        }
    }

    profile.resetOtherShortcuts = object.value("resetOtherShortcuts").toBool(true);
    profile.ribbonPage = object.value("ribbonTab").toString();
    profile.ribbonCollapsed = object.value("ribbonCollapsed").toBool(false);

    const QJsonObject panelsObject = object.value("panels").toObject();
    for (auto it = panelsObject.begin(); it != panelsObject.end(); ++it)
    {
        if (!it.key().isEmpty() && it.value().isBool())
        {
            profile.panels[it.key()] = it.value().toBool();
        }
    }

    profile.windowState = QByteArray::fromBase64(object.value("windowState").toString().toLatin1());
    return profile;
}

std::vector<PDFWorkspaceProfile> PDFWorkspaceProfileLibrary::getBuiltInProfiles()
{
    std::vector<PDFWorkspaceProfile> profiles;

    auto createProfile = [](const QString& name, const QString& description, const QString& ribbonPage, const QStringList& commands, const std::map<QString, bool>& panels)
    {
        PDFWorkspaceProfile profile;
        profile.name = name;
        profile.description = description;
        profile.isBuiltIn = true;
        profile.ribbonPage = ribbonPage;
        profile.quickAccessCommands = commands;
        profile.panels = panels;

        // Built-in profiles don't take the shortcuts of the user away
        profile.resetOtherShortcuts = false;
        return profile;
    };

    profiles.push_back(createProfile(QCoreApplication::translate("PDFWorkspaceProfileLibrary", "Default"),
                                     QCoreApplication::translate("PDFWorkspaceProfileLibrary", "Layout of a new installation: Save, Undo and Redo on the quick access toolbar, no panels open."),
                                     QStringLiteral("home"),
                                     PDFWorkspaceController::getDefaultQuickAccessCommands(),
                                     { { "actionMarkupsList", false }, { "actionToolChest", false }, { "actionPlanSet", false }, { "fixturecount_ShowPanelAction", false } }));

    profiles.push_back(createProfile(QCoreApplication::translate("PDFWorkspaceProfileLibrary", "Takeoff"),
                                     QCoreApplication::translate("PDFWorkspaceProfileLibrary", "Measuring and counting of plans: scale, length, polyline, area, count, Find Similar and spaces on the quick access toolbar, Measure tab, markups list and count panel open."),
                                     QStringLiteral("measure"),
                                     { "actionSave", "actionUndo", "actionRedo", "actionHandTool",
                                       "dimensiontool_CalibrateAction", "dimensiontool_LinearAction", "dimensiontool_PolylineAction", "dimensiontool_AreaAction",
                                       "fixturecount_CountAction", "fixturecount_FindSimilarAction", "lighting_SpaceAction", "actionMarkupsList" },
                                     { { "actionMarkupsList", true }, { "fixturecount_ShowPanelAction", true }, { "actionToolChest", false } }));

    profiles.push_back(createProfile(QCoreApplication::translate("PDFWorkspaceProfileLibrary", "Review"),
                                     QCoreApplication::translate("PDFWorkspaceProfileLibrary", "Comments on drawings: clouds, arrows, text boxes, highlights, notes and the comparison of revisions on the quick access toolbar, Markup tab, markups list open."),
                                     QStringLiteral("comment"),
                                     { "actionSave", "actionUndo", "actionRedo", "actionCreateCloudRectangle", "actionCreateArrow",
                                       "actionCreateTypewriter", "actionCreateTextHighlight", "actionStickyNoteComment",
                                       "actionCompareDocuments", "actionMarkupsList" },
                                     { { "actionMarkupsList", true }, { "fixturecount_ShowPanelAction", false } }));

    profiles.push_back(createProfile(QCoreApplication::translate("PDFWorkspaceProfileLibrary", "Office"),
                                     QCoreApplication::translate("PDFWorkspaceProfileLibrary", "Documents and forms: open, print, create PDF, export to Word, headers and footers and passwords on the quick access toolbar, Home tab, no panels open."),
                                     QStringLiteral("home"),
                                     { "actionOpen", "actionSave", "actionPrint", "actionUndo", "actionRedo",
                                       "actionCreateDocument", "actionExport_to_Word", "actionHeaderFooter", "actionEncryption" },
                                     { { "actionMarkupsList", false }, { "fixturecount_ShowPanelAction", false }, { "actionToolChest", false }, { "actionPlanSet", false } }));

    return profiles;
}

QString PDFWorkspaceProfileLibrary::getDefaultFileName()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("workspace-profiles.json"));
}

bool PDFWorkspaceProfileLibrary::load(const QString& fileName, QString* errorMessage)
{
    m_userProfiles.clear();

    QFile file(fileName);
    if (!file.exists())
    {
        return true;
    }

    if (!file.open(QFile::ReadOnly))
    {
        if (errorMessage)
        {
            *errorMessage = QCoreApplication::translate("PDFWorkspaceProfileLibrary", "Cannot read the file '%1'.").arg(fileName);
        }
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
    {
        if (errorMessage)
        {
            *errorMessage = QCoreApplication::translate("PDFWorkspaceProfileLibrary", "The file '%1' is not a file of the profiles.").arg(fileName);
        }
        return false;
    }

    for (const QJsonValue& value : document.object().value("profiles").toArray())
    {
        if (std::optional<PDFWorkspaceProfile> profile = PDFWorkspaceProfile::fromJson(value.toObject()))
        {
            setProfile(std::move(*profile));
        }
    }

    return true;
}

bool PDFWorkspaceProfileLibrary::save(const QString& fileName, QString* errorMessage) const
{
    QJsonArray profilesArray;
    for (const PDFWorkspaceProfile& profile : m_userProfiles)
    {
        profilesArray.append(profile.toJson());
    }

    QJsonObject object;
    object.insert("version", PDFWorkspaceHelper::PROFILE_VERSION);
    object.insert("profiles", profilesArray);

    QDir().mkpath(QFileInfo(fileName).absolutePath());

    // A damaged file was not read, its profiles are kept next to the new file
    if (QFile existingFile(fileName); existingFile.open(QFile::ReadOnly))
    {
        const QByteArray content = existingFile.readAll();
        existingFile.close();
        if (!content.trimmed().isEmpty() && !QJsonDocument::fromJson(content).isObject())
        {
            const QString damagedFileName = fileName + QStringLiteral(".damaged");
            QFile::remove(damagedFileName);
            QFile::copy(fileName, damagedFileName);
        }
    }

    QSaveFile file(fileName);
    if (!file.open(QFile::WriteOnly) || file.write(QJsonDocument(object).toJson(QJsonDocument::Indented)) < 0 || !file.commit())
    {
        if (errorMessage)
        {
            *errorMessage = QCoreApplication::translate("PDFWorkspaceProfileLibrary", "Cannot write the file '%1'.").arg(fileName);
        }
        return false;
    }

    return true;
}

std::vector<PDFWorkspaceProfile> PDFWorkspaceProfileLibrary::getProfiles() const
{
    std::vector<PDFWorkspaceProfile> profiles;

    for (PDFWorkspaceProfile& builtInProfile : getBuiltInProfiles())
    {
        if (std::optional<PDFWorkspaceProfile> userProfile = findProfile(builtInProfile.name); userProfile && !userProfile->isBuiltIn)
        {
            profiles.push_back(std::move(*userProfile));
        }
        else
        {
            profiles.push_back(std::move(builtInProfile));
        }
    }

    for (const PDFWorkspaceProfile& profile : m_userProfiles)
    {
        if (!isBuiltInName(profile.name))
        {
            profiles.push_back(profile);
        }
    }

    return profiles;
}

std::optional<PDFWorkspaceProfile> PDFWorkspaceProfileLibrary::findProfile(const QString& name) const
{
    for (const PDFWorkspaceProfile& profile : m_userProfiles)
    {
        if (PDFWorkspaceHelper::isSameName(profile.name, name))
        {
            return profile;
        }
    }

    for (const PDFWorkspaceProfile& profile : getBuiltInProfiles())
    {
        if (PDFWorkspaceHelper::isSameName(profile.name, name))
        {
            return profile;
        }
    }

    return std::nullopt;
}

bool PDFWorkspaceProfileLibrary::isBuiltInName(const QString& name)
{
    for (const PDFWorkspaceProfile& profile : getBuiltInProfiles())
    {
        if (PDFWorkspaceHelper::isSameName(profile.name, name))
        {
            return true;
        }
    }

    return false;
}

bool PDFWorkspaceProfileLibrary::isBuiltInModified(const QString& name) const
{
    if (!isBuiltInName(name))
    {
        return false;
    }

    return std::any_of(m_userProfiles.cbegin(), m_userProfiles.cend(), [&name](const PDFWorkspaceProfile& profile) { return PDFWorkspaceHelper::isSameName(profile.name, name); });
}

void PDFWorkspaceProfileLibrary::setProfile(PDFWorkspaceProfile profile)
{
    profile.name = profile.name.trimmed();
    profile.isBuiltIn = false;

    if (profile.name.isEmpty())
    {
        return;
    }

    for (PDFWorkspaceProfile& existingProfile : m_userProfiles)
    {
        if (PDFWorkspaceHelper::isSameName(existingProfile.name, profile.name))
        {
            existingProfile = std::move(profile);
            return;
        }
    }

    m_userProfiles.push_back(std::move(profile));
}

bool PDFWorkspaceProfileLibrary::removeProfile(const QString& name)
{
    auto it = std::find_if(m_userProfiles.begin(), m_userProfiles.end(), [&name](const PDFWorkspaceProfile& profile) { return PDFWorkspaceHelper::isSameName(profile.name, name); });
    if (it == m_userProfiles.end())
    {
        return false;
    }

    m_userProfiles.erase(it);
    return true;
}

bool PDFWorkspaceProfileLibrary::renameProfile(const QString& oldName, const QString& newName)
{
    const QString trimmedName = newName.trimmed();
    if (trimmedName.isEmpty() || isBuiltInName(oldName) || isBuiltInName(trimmedName))
    {
        return false;
    }

    auto it = std::find_if(m_userProfiles.begin(), m_userProfiles.end(), [&oldName](const PDFWorkspaceProfile& profile) { return PDFWorkspaceHelper::isSameName(profile.name, oldName); });
    if (it == m_userProfiles.end())
    {
        return false;
    }

    if (!PDFWorkspaceHelper::isSameName(oldName, trimmedName) && findProfile(trimmedName))
    {
        return false;
    }

    it->name = trimmedName;
    return true;
}

bool PDFWorkspaceProfileLibrary::exportProfile(const PDFWorkspaceProfile& profile, const QString& fileName, QString* errorMessage)
{
    QSaveFile file(fileName);
    if (!file.open(QFile::WriteOnly) || file.write(QJsonDocument(profile.toJson()).toJson(QJsonDocument::Indented)) < 0 || !file.commit())
    {
        if (errorMessage)
        {
            *errorMessage = QCoreApplication::translate("PDFWorkspaceProfileLibrary", "Cannot write the file '%1'.").arg(fileName);
        }
        return false;
    }

    return true;
}

std::optional<PDFWorkspaceProfile> PDFWorkspaceProfileLibrary::importProfile(const QString& fileName, QString* errorMessage)
{
    QFile file(fileName);
    if (!file.open(QFile::ReadOnly))
    {
        if (errorMessage)
        {
            *errorMessage = QCoreApplication::translate("PDFWorkspaceProfileLibrary", "Cannot read the file '%1'.").arg(fileName);
        }
        return std::nullopt;
    }

    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    std::optional<PDFWorkspaceProfile> profile = document.isObject() ? PDFWorkspaceProfile::fromJson(document.object()) : std::nullopt;
    if (!profile && errorMessage)
    {
        *errorMessage = QCoreApplication::translate("PDFWorkspaceProfileLibrary", "The file '%1' is not a profile.").arg(fileName);
    }

    return profile;
}

PDFWorkspaceController::PDFWorkspaceController(QMainWindow* window, PDFRibbon* ribbon, PDFActionManager* actionManager) :
    BaseClass(window),
    m_window(window),
    m_ribbon(ribbon),
    m_actionManager(actionManager),
    m_customizeQuickAccessAction(nullptr),
    m_shortcutsAction(nullptr),
    m_manageProfilesAction(nullptr),
    m_saveProfileAction(nullptr),
    m_profilesMenu(nullptr),
    m_isUpdating(false)
{
    s_controllers.push_back(this);
}

PDFWorkspaceController::~PDFWorkspaceController()
{
    s_controllers.removeAll(this);
}

void PDFWorkspaceController::initialize()
{
    m_customizeQuickAccessAction = new QAction(QIcon(":/resources/ribbon-quick-access.svg"), tr("Customize &Quick Access Toolbar..."), this);
    m_customizeQuickAccessAction->setObjectName("actionCustomizeQuickAccess");
    m_customizeQuickAccessAction->setToolTip(tr("Choose the commands of the quick access toolbar above the ribbon"));
    connect(m_customizeQuickAccessAction, &QAction::triggered, this, &PDFWorkspaceController::showCustomizeQuickAccessDialog);

    m_shortcutsAction = new QAction(QIcon(":/resources/ribbon-shortcuts.svg"), tr("&Keyboard Shortcuts..."), this);
    m_shortcutsAction->setObjectName("actionKeyboardShortcuts");
    m_shortcutsAction->setToolTip(tr("Change the keyboard shortcuts of the commands"));
    connect(m_shortcutsAction, &QAction::triggered, this, &PDFWorkspaceController::showShortcutsDialog);

    m_saveProfileAction = new QAction(tr("&Save Current Layout as Profile..."), this);
    m_saveProfileAction->setObjectName("actionSaveWorkspaceProfile");
    connect(m_saveProfileAction, &QAction::triggered, this, &PDFWorkspaceController::saveCurrentLayoutAsProfile);

    m_manageProfilesAction = new QAction(tr("&Manage Profiles..."), this);
    m_manageProfilesAction->setObjectName("actionManageWorkspaceProfiles");
    m_manageProfilesAction->setToolTip(tr("Apply, save, rename, import and export the profiles of the user interface"));
    connect(m_manageProfilesAction, &QAction::triggered, this, &PDFWorkspaceController::showProfilesDialog);

    m_profilesMenu = new QMenu(tr("&Profiles"), m_window);
    m_profilesMenu->setObjectName("workspaceProfilesMenu");
    m_profilesMenu->setIcon(QIcon(":/resources/ribbon-profiles.svg"));
    m_profilesMenu->menuAction()->setObjectName("actionWorkspaceProfiles");
    m_profilesMenu->setToolTipsVisible(true);
    connect(m_profilesMenu, &QMenu::aboutToShow, this, &PDFWorkspaceController::updateProfilesMenu);

    QString errorMessage;
    m_library.load(getLibraryFileName(), &errorMessage);

    if (m_ribbon)
    {
        PDFRibbonQuickAccessBar* bar = m_ribbon->getQuickAccessBar();

        QList<QAction*> suggestedActions;
        for (const char* name : { "actionOpen", "actionSave", "actionSave_As", "actionPrint", "actionUndo", "actionRedo", "actionHandTool", "actionFind", "actionFitPage", "actionMarkupsList" })
        {
            if (QAction* action = findCommand(QString::fromLatin1(name)))
            {
                suggestedActions << action;
            }
        }
        bar->setSuggestedActions(suggestedActions);
        bar->setCustomizeActions({ m_customizeQuickAccessAction, m_shortcutsAction, m_profilesMenu->menuAction(), nullptr, m_ribbon->getQuickAccessPositionAction() });

        readQuickAccessSettings();
        connect(bar, &PDFRibbonQuickAccessBar::actionsChanged, this, &PDFWorkspaceController::onQuickAccessChanged);
        connect(m_ribbon, &PDFRibbon::quickAccessPositionChanged, this, &PDFWorkspaceController::onQuickAccessChanged);
    }

    QSettings settings = PDFWorkspaceHelper::createSettings();
    m_currentProfileName = settings.value("Workspace/CurrentProfile").toString();
}

QStringList PDFWorkspaceController::getDefaultQuickAccessCommands()
{
    return { "actionSave", "actionUndo", "actionRedo" };
}

std::vector<PDFWorkspaceCommand> PDFWorkspaceController::getCommands() const
{
    std::vector<PDFWorkspaceCommand> commands;
    QSet<QAction*> listedActions;

    QSet<QAction*> shortcutActions;
    if (m_actionManager)
    {
        for (QAction* action : m_actionManager->getActions())
        {
            shortcutActions.insert(action);
        }
    }

    auto isValid = [](const QAction* action)
    {
        return action && !action->objectName().isEmpty() && !PDFRibbonButton::getCleanText(action->text()).isEmpty() && !action->isSeparator();
    };

    if (m_ribbon)
    {
        for (const PDFRibbon::Command& ribbonCommand : m_ribbon->getCommands())
        {
            if (!isValid(ribbonCommand.action) || listedActions.contains(ribbonCommand.action))
            {
                continue;
            }

            PDFWorkspaceCommand command;
            command.action = ribbonCommand.action;
            command.pageId = ribbonCommand.pageId;
            command.location = ribbonCommand.groupTitle.isEmpty() ? ribbonCommand.pageTitle : QString("%1 > %2").arg(ribbonCommand.pageTitle, ribbonCommand.groupTitle);
            command.hasShortcut = shortcutActions.contains(ribbonCommand.action);
            listedActions.insert(ribbonCommand.action);
            commands.push_back(std::move(command));
        }
    }

    if (m_actionManager)
    {
        for (QAction* action : m_actionManager->getActions())
        {
            if (!isValid(action) || listedActions.contains(action) || action->menu())
            {
                continue;
            }

            PDFWorkspaceCommand command;
            command.action = action;
            command.location = tr("Other");
            command.hasShortcut = true;
            listedActions.insert(action);
            commands.push_back(std::move(command));
        }
    }

    return commands;
}

QAction* PDFWorkspaceController::findCommand(const QString& objectName) const
{
    if (objectName.isEmpty())
    {
        return nullptr;
    }

    if (m_actionManager)
    {
        for (QAction* action : m_actionManager->getActions())
        {
            if (action && action->objectName() == objectName)
            {
                return action;
            }
        }
    }

    if (m_ribbon)
    {
        for (const PDFRibbon::Command& command : m_ribbon->getCommands())
        {
            if (command.action->objectName() == objectName)
            {
                return command.action;
            }
        }
    }

    return nullptr;
}

QStringList PDFWorkspaceController::getQuickAccessCommands() const
{
    QStringList commands;
    if (m_ribbon)
    {
        for (QAction* action : m_ribbon->getQuickAccessBar()->getActions())
        {
            commands << action->objectName();
        }
    }
    return commands;
}

void PDFWorkspaceController::setQuickAccessCommands(const QStringList& commands)
{
    if (!m_ribbon)
    {
        return;
    }

    QList<QAction*> actions;
    for (const QString& command : commands)
    {
        if (QAction* action = findCommand(command))
        {
            actions << action;
        }
    }

    m_ribbon->getQuickAccessBar()->setActions(actions);
}

PDFWorkspaceProfile PDFWorkspaceController::captureProfile(const QString& name, bool includeWindowState) const
{
    PDFWorkspaceProfile profile;
    profile.name = name.trimmed();
    profile.resetOtherShortcuts = true;

    if (m_ribbon)
    {
        profile.quickAccessCommands = getQuickAccessCommands();
        profile.quickAccessInTabRow = m_ribbon->getQuickAccessPosition() == PDFRibbon::QuickAccessPosition::TabRow;
        profile.ribbonPage = m_ribbon->getCurrentPageId();
        profile.ribbonCollapsed = m_ribbon->isCollapsed();
    }

    // Only the shortcuts different from the defaults are stored, so the profile
    // follows new default shortcuts of the later versions
    if (m_actionManager)
    {
        for (QAction* action : m_actionManager->getActions())
        {
            if (action && !action->objectName().isEmpty() && action->shortcuts() != PDFActionManager::getDefaultShortcuts(action))
            {
                profile.shortcuts[action->objectName()] = QKeySequence::listToString(action->shortcuts(), QKeySequence::PortableText);
            }
        }
    }

    for (const PDFWorkspaceHelper::PanelCommand& panelCommand : PDFWorkspaceHelper::getPanelCommands())
    {
        const QString commandName = QString::fromLatin1(panelCommand.command);
        QAction* action = findCommand(commandName);
        if (!action)
        {
            continue;
        }

        if (action->isCheckable())
        {
            profile.panels[commandName] = action->isChecked();
        }
        else if (*panelCommand.dock)
        {
            QDockWidget* dockWidget = m_window->findChild<QDockWidget*>(QString::fromLatin1(panelCommand.dock));
            profile.panels[commandName] = dockWidget && dockWidget->isVisible();
        }
    }

    if (includeWindowState)
    {
        profile.windowState = m_window->saveState();
    }

    return profile;
}

void PDFWorkspaceController::applyProfile(const PDFWorkspaceProfile& profile)
{
    m_isUpdating = true;

    if (m_ribbon)
    {
        setQuickAccessCommands(profile.quickAccessCommands);
        m_ribbon->setQuickAccessPosition(profile.quickAccessInTabRow ? PDFRibbon::QuickAccessPosition::TabRow : PDFRibbon::QuickAccessPosition::AboveRibbon);
    }

    // Shortcuts: the shortcuts of the profile are set first, a shortcut of the profile
    // is taken from any other command, which would use it (it would be ambiguous)
    if (m_actionManager)
    {
        std::map<QAction*, QList<QKeySequence>> shortcuts;
        const std::vector<QAction*> actions = m_actionManager->getActions();

        for (QAction* action : actions)
        {
            if (!action || action->objectName().isEmpty())
            {
                continue;
            }

            auto it = profile.shortcuts.find(action->objectName());
            if (it != profile.shortcuts.cend())
            {
                shortcuts[action] = PDFActionManager::parseShortcuts(it->second);
            }
            else if (profile.resetOtherShortcuts)
            {
                shortcuts[action] = PDFActionManager::getDefaultShortcuts(action);
            }
            else
            {
                shortcuts[action] = action->shortcuts();
            }
        }

        // Shortcut + scope of the commands of the profile
        QSet<QString> profileSequences;
        for (QAction* action : actions)
        {
            auto it = action ? profile.shortcuts.find(action->objectName()) : profile.shortcuts.cend();
            if (it == profile.shortcuts.cend())
            {
                continue;
            }

            for (const QKeySequence& sequence : PDFActionManager::parseShortcuts(it->second))
            {
                profileSequences.insert(QString("%1|%2").arg(sequence.toString(QKeySequence::PortableText), PDFWorkspaceHelper::getShortcutScope(action)));
            }
        }

        for (auto& [action, sequences] : shortcuts)
        {
            if (profile.shortcuts.count(action->objectName()))
            {
                continue;
            }

            const QString scope = PDFWorkspaceHelper::getShortcutScope(action);
            sequences.removeIf([&profileSequences, &scope](const QKeySequence& sequence) { return profileSequences.contains(QString("%1|%2").arg(sequence.toString(QKeySequence::PortableText), scope)); });
        }

        for (const auto& [action, sequences] : shortcuts)
        {
            if (action->shortcuts() != sequences)
            {
                action->setShortcuts(sequences);
            }
        }

        writeShortcutSettings();
    }

    // Panels are shown before the state of the window is restored, so the
    // restored state finds the dock widgets of the panels created on demand
    for (const PDFWorkspaceHelper::PanelCommand& panelCommand : PDFWorkspaceHelper::getPanelCommands())
    {
        const QString commandName = QString::fromLatin1(panelCommand.command);
        auto it = profile.panels.find(commandName);
        QAction* action = findCommand(commandName);
        if (it == profile.panels.cend() || !action || !action->isEnabled())
        {
            continue;
        }

        const bool visible = it->second;
        if (action->isCheckable())
        {
            if (action->isChecked() != visible)
            {
                action->trigger();
            }
        }
        else
        {
            QDockWidget* dockWidget = *panelCommand.dock ? m_window->findChild<QDockWidget*>(QString::fromLatin1(panelCommand.dock)) : nullptr;
            if (visible && (!dockWidget || !dockWidget->isVisible()))
            {
                action->trigger();
            }
            else if (!visible && dockWidget)
            {
                dockWidget->hide();
            }
        }
    }

    if (!profile.windowState.isEmpty())
    {
        m_window->restoreState(profile.windowState);
    }

    if (m_ribbon)
    {
        if (!profile.ribbonPage.isEmpty() && m_ribbon->getPage(profile.ribbonPage))
        {
            m_ribbon->setCurrentPage(profile.ribbonPage);
        }
        m_ribbon->setCollapsed(profile.ribbonCollapsed);
    }

    m_isUpdating = false;

    writeQuickAccessSettings();
    setCurrentProfileName(profile.name);
    applySharedSettingsToOtherWindows();
}

bool PDFWorkspaceController::applyProfile(const QString& name)
{
    std::optional<PDFWorkspaceProfile> profile = m_library.findProfile(name);
    if (!profile)
    {
        return false;
    }

    applyProfile(*profile);
    return true;
}

bool PDFWorkspaceController::saveLibrary(QString* errorMessage)
{
    const bool result = m_library.save(getLibraryFileName(), errorMessage);

    // Other windows read the library again
    for (PDFWorkspaceController* controller : std::as_const(s_controllers))
    {
        if (controller != this)
        {
            controller->m_library.load(getLibraryFileName());
        }
    }

    return result;
}

void PDFWorkspaceController::setLibraryFileName(const QString& fileName)
{
    s_libraryFileName = fileName;
}

QString PDFWorkspaceController::getLibraryFileName()
{
    return s_libraryFileName.isEmpty() ? PDFWorkspaceProfileLibrary::getDefaultFileName() : s_libraryFileName;
}

void PDFWorkspaceController::setShortcuts(const std::map<QAction*, QList<QKeySequence>>& shortcuts)
{
    for (const auto& [action, sequences] : shortcuts)
    {
        if (action && action->shortcuts() != sequences)
        {
            action->setShortcuts(sequences);
        }
    }

    writeShortcutSettings();
    applySharedSettingsToOtherWindows();
}

QStringList PDFWorkspaceController::getPanelCommandNames()
{
    QStringList names;
    for (const PDFWorkspaceHelper::PanelCommand& panelCommand : PDFWorkspaceHelper::getPanelCommands())
    {
        names << QString::fromLatin1(panelCommand.command);
    }
    return names;
}

void PDFWorkspaceController::showCustomizeQuickAccessDialog()
{
    if (!m_ribbon)
    {
        return;
    }

    PDFQuickAccessDialog dialog(getCommands(), m_ribbon->getQuickAccessBar()->getActions(), m_ribbon->getQuickAccessPosition() == PDFRibbon::QuickAccessPosition::TabRow, m_window);
    if (dialog.exec() == QDialog::Accepted)
    {
        m_isUpdating = true;
        m_ribbon->getQuickAccessBar()->setActions(dialog.getActions());
        m_ribbon->setQuickAccessPosition(dialog.isInTabRow() ? PDFRibbon::QuickAccessPosition::TabRow : PDFRibbon::QuickAccessPosition::AboveRibbon);
        m_isUpdating = false;
        onQuickAccessChanged();
    }
}

void PDFWorkspaceController::showShortcutsDialog()
{
    PDFShortcutsDialog dialog(getCommands(), m_window);
    if (dialog.exec() == QDialog::Accepted)
    {
        setShortcuts(dialog.getShortcuts());
    }
}

void PDFWorkspaceController::showProfilesDialog()
{
    PDFWorkspaceProfilesDialog dialog(this, m_window);
    dialog.exec();
}

void PDFWorkspaceController::saveCurrentLayoutAsProfile()
{
    bool ok = false;
    const QString name = QInputDialog::getText(m_window, tr("Save Profile"), tr("Name of the profile (an existing profile is replaced):"), QLineEdit::Normal, m_currentProfileName, &ok).trimmed();
    if (!ok || name.isEmpty())
    {
        return;
    }

    m_library.setProfile(captureProfile(name, true));

    QString errorMessage;
    if (!saveLibrary(&errorMessage))
    {
        QMessageBox::critical(m_window, tr("Save Profile"), errorMessage);
        return;
    }

    setCurrentProfileName(name);
}

void PDFWorkspaceController::readQuickAccessSettings()
{
    if (!m_ribbon)
    {
        return;
    }

    m_isUpdating = true;

    QSettings settings = PDFWorkspaceHelper::createSettings();
    settings.beginGroup("Workspace");
    const QStringList commands = settings.contains("QuickAccess") ? settings.value("QuickAccess").toStringList() : getDefaultQuickAccessCommands();
    const bool inTabRow = settings.value("QuickAccessInTabRow", false).toBool();
    settings.endGroup();

    setQuickAccessCommands(commands);
    m_ribbon->setQuickAccessPosition(inTabRow ? PDFRibbon::QuickAccessPosition::TabRow : PDFRibbon::QuickAccessPosition::AboveRibbon);

    m_isUpdating = false;
}

void PDFWorkspaceController::writeQuickAccessSettings()
{
    if (!m_ribbon)
    {
        return;
    }

    QSettings settings = PDFWorkspaceHelper::createSettings();
    settings.beginGroup("Workspace");

    // A command of a plugin, which is not loaded now, stays in the list
    QStringList commands = getQuickAccessCommands();
    const QStringList storedCommands = settings.value("QuickAccess").toStringList();
    for (int i = 0; i < storedCommands.size(); ++i)
    {
        const QString& command = storedCommands[i];
        if (!commands.contains(command) && !findCommand(command))
        {
            commands.insert(qMin(i, commands.size()), command);
        }
    }

    settings.setValue("QuickAccess", commands);
    settings.setValue("QuickAccessInTabRow", m_ribbon->getQuickAccessPosition() == PDFRibbon::QuickAccessPosition::TabRow);
    settings.endGroup();
}

void PDFWorkspaceController::writeShortcutSettings()
{
    if (!m_actionManager)
    {
        return;
    }

    QSettings settings = PDFWorkspaceHelper::createSettings();
    PDFActionManager::writeShortcuts(settings, m_actionManager->getActions());
}

void PDFWorkspaceController::reloadSharedSettings()
{
    readQuickAccessSettings();

    if (m_actionManager)
    {
        QSettings settings = PDFWorkspaceHelper::createSettings();
        PDFActionManager::readShortcuts(settings, m_actionManager->getActions());
        m_currentProfileName = settings.value("Workspace/CurrentProfile").toString();
    }
}

void PDFWorkspaceController::onQuickAccessChanged()
{
    if (m_isUpdating)
    {
        return;
    }

    writeQuickAccessSettings();
    applySharedSettingsToOtherWindows();
}

void PDFWorkspaceController::updateProfilesMenu()
{
    m_profilesMenu->clear();

    QActionGroup* group = new QActionGroup(m_profilesMenu);
    group->setExclusive(true);

    for (const PDFWorkspaceProfile& profile : m_library.getProfiles())
    {
        QAction* action = m_profilesMenu->addAction(pdf::PDFWidgetUtils::getMenuText(profile.name));
        action->setObjectName(QString("workspaceProfile_%1").arg(profile.name));
        action->setCheckable(true);
        action->setChecked(PDFWorkspaceHelper::isSameName(profile.name, m_currentProfileName));
        action->setToolTip(profile.description);
        action->setActionGroup(group);

        const QString name = profile.name;
        connect(action, &QAction::triggered, this, [this, name]() { applyProfile(name); });
    }

    m_profilesMenu->addSeparator();
    m_profilesMenu->addAction(m_saveProfileAction);
    m_profilesMenu->addAction(m_manageProfilesAction);
}

void PDFWorkspaceController::applySharedSettingsToOtherWindows()
{
    for (PDFWorkspaceController* controller : std::as_const(s_controllers))
    {
        if (controller != this && !controller->m_isUpdating)
        {
            controller->reloadSharedSettings();
        }
    }
}

void PDFWorkspaceController::setCurrentProfileName(const QString& name)
{
    m_currentProfileName = name;

    QSettings settings = PDFWorkspaceHelper::createSettings();
    settings.setValue("Workspace/CurrentProfile", name);

    for (PDFWorkspaceController* controller : std::as_const(s_controllers))
    {
        controller->m_currentProfileName = name;
    }

    Q_EMIT currentProfileChanged(name);
}

PDFQuickAccessDialog::PDFQuickAccessDialog(const std::vector<PDFWorkspaceCommand>& commands,
                                           const QList<QAction*>& currentActions,
                                           bool isInTabRow,
                                           QWidget* parent) :
    BaseClass(parent),
    m_commands(commands),
    m_currentActions(currentActions),
    m_categoryComboBox(nullptr),
    m_filterEdit(nullptr),
    m_availableList(nullptr),
    m_currentList(nullptr),
    m_addButton(nullptr),
    m_removeButton(nullptr),
    m_upButton(nullptr),
    m_downButton(nullptr),
    m_tabRowCheckBox(nullptr)
{
    setWindowTitle(tr("Customize Quick Access Toolbar"));
    setObjectName("quickAccessDialog");

    QVBoxLayout* layout = new QVBoxLayout(this);

    QHBoxLayout* listsLayout = new QHBoxLayout();
    layout->addLayout(listsLayout, 1);

    // Available commands
    QVBoxLayout* availableLayout = new QVBoxLayout();
    availableLayout->addWidget(new QLabel(tr("Choose commands from:"), this));
    m_categoryComboBox = new QComboBox(this);
    m_categoryComboBox->setObjectName("quickAccessCategoryComboBox");
    m_categoryComboBox->addItem(tr("All Commands"), QString());
    QStringList pageIds;
    for (const PDFWorkspaceCommand& command : m_commands)
    {
        if (!command.pageId.isEmpty() && !pageIds.contains(command.pageId))
        {
            pageIds << command.pageId;
            m_categoryComboBox->addItem(tr("%1 Tab").arg(command.location.section(QStringLiteral(" > "), 0, 0)), command.pageId);
        }
    }
    availableLayout->addWidget(m_categoryComboBox);

    m_filterEdit = new QLineEdit(this);
    m_filterEdit->setObjectName("quickAccessFilterEdit");
    m_filterEdit->setPlaceholderText(tr("Search commands..."));
    m_filterEdit->setClearButtonEnabled(true);
    availableLayout->addWidget(m_filterEdit);

    m_availableList = new QListWidget(this);
    m_availableList->setObjectName("quickAccessAvailableList");
    m_availableList->setIconSize(QSize(pdf::PDFWidgetUtils::scaleDPI_x(this, 16), pdf::PDFWidgetUtils::scaleDPI_y(this, 16)));
    availableLayout->addWidget(m_availableList, 1);
    listsLayout->addLayout(availableLayout, 1);

    // Add / remove
    QVBoxLayout* buttonsLayout = new QVBoxLayout();
    buttonsLayout->addStretch(1);
    m_addButton = new QPushButton(tr("&Add >>"), this);
    m_addButton->setObjectName("quickAccessAddButton");
    m_removeButton = new QPushButton(tr("<< &Remove"), this);
    m_removeButton->setObjectName("quickAccessRemoveButton");
    buttonsLayout->addWidget(m_addButton);
    buttonsLayout->addWidget(m_removeButton);
    buttonsLayout->addStretch(1);
    listsLayout->addLayout(buttonsLayout);

    // Commands of the toolbar
    QVBoxLayout* currentLayout = new QVBoxLayout();
    currentLayout->addWidget(new QLabel(tr("Quick access toolbar:"), this));
    m_currentList = new QListWidget(this);
    m_currentList->setObjectName("quickAccessCurrentList");
    m_currentList->setIconSize(m_availableList->iconSize());
    currentLayout->addWidget(m_currentList, 1);
    listsLayout->addLayout(currentLayout, 1);

    QVBoxLayout* orderLayout = new QVBoxLayout();
    orderLayout->addStretch(1);
    m_upButton = new QPushButton(tr("&Up"), this);
    m_upButton->setObjectName("quickAccessUpButton");
    m_downButton = new QPushButton(tr("&Down"), this);
    m_downButton->setObjectName("quickAccessDownButton");
    QPushButton* resetButton = new QPushButton(tr("R&eset"), this);
    resetButton->setObjectName("quickAccessResetButton");
    resetButton->setToolTip(tr("Save, Undo and Redo, as after the installation"));
    orderLayout->addWidget(m_upButton);
    orderLayout->addWidget(m_downButton);
    orderLayout->addSpacing(pdf::PDFWidgetUtils::scaleDPI_y(this, 12));
    orderLayout->addWidget(resetButton);
    orderLayout->addStretch(1);
    listsLayout->addLayout(orderLayout);

    m_tabRowCheckBox = new QCheckBox(tr("Show the toolbar in the row of the tabs (the ribbon takes less space)"), this);
    m_tabRowCheckBox->setObjectName("quickAccessTabRowCheckBox");
    m_tabRowCheckBox->setChecked(isInTabRow);
    layout->addWidget(m_tabRowCheckBox);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    layout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_categoryComboBox, &QComboBox::currentIndexChanged, this, &PDFQuickAccessDialog::updateAvailableList);
    connect(m_filterEdit, &QLineEdit::textChanged, this, &PDFQuickAccessDialog::updateAvailableList);
    connect(m_availableList, &QListWidget::itemDoubleClicked, this, &PDFQuickAccessDialog::onAddClicked);
    connect(m_currentList, &QListWidget::itemDoubleClicked, this, &PDFQuickAccessDialog::onRemoveClicked);
    connect(m_availableList, &QListWidget::currentRowChanged, this, &PDFQuickAccessDialog::updateButtons);
    connect(m_currentList, &QListWidget::currentRowChanged, this, &PDFQuickAccessDialog::updateButtons);
    connect(m_addButton, &QPushButton::clicked, this, &PDFQuickAccessDialog::onAddClicked);
    connect(m_removeButton, &QPushButton::clicked, this, &PDFQuickAccessDialog::onRemoveClicked);
    connect(m_upButton, &QPushButton::clicked, this, [this]() { onMoveClicked(-1); });
    connect(m_downButton, &QPushButton::clicked, this, [this]() { onMoveClicked(1); });
    connect(resetButton, &QPushButton::clicked, this, [this]()
    {
        QList<QAction*> defaultActions;
        for (const QString& name : PDFWorkspaceController::getDefaultQuickAccessCommands())
        {
            for (const PDFWorkspaceCommand& command : m_commands)
            {
                if (command.action->objectName() == name)
                {
                    defaultActions << command.action;
                    break;
                }
            }
        }
        resetToDefault(defaultActions);
    });

    updateAvailableList();
    updateCurrentList();

    resize(pdf::PDFWidgetUtils::scaleDPI_x(this, 720), pdf::PDFWidgetUtils::scaleDPI_y(this, 480));
}

QList<QAction*> PDFQuickAccessDialog::getActions() const
{
    return m_currentActions;
}

bool PDFQuickAccessDialog::isInTabRow() const
{
    return m_tabRowCheckBox->isChecked();
}

void PDFQuickAccessDialog::setCategory(const QString& pageId)
{
    const int index = m_categoryComboBox->findData(pageId);
    if (index >= 0)
    {
        m_categoryComboBox->setCurrentIndex(index);
    }
}

void PDFQuickAccessDialog::setFilter(const QString& text)
{
    m_filterEdit->setText(text);
}

QList<QAction*> PDFQuickAccessDialog::getVisibleAvailableActions() const
{
    QList<QAction*> actions;
    for (int i = 0; i < m_availableList->count(); ++i)
    {
        actions << PDFWorkspaceHelper::getItemAction(m_availableList->item(i));
    }
    return actions;
}

void PDFQuickAccessDialog::addAvailableAction(QAction* action)
{
    if (action && !m_currentActions.contains(action))
    {
        const int row = m_currentList->currentRow();
        const int index = (row >= 0) ? row + 1 : m_currentActions.size();
        m_currentActions.insert(index, action);
        updateCurrentList(action);
    }
}

void PDFQuickAccessDialog::removeCurrentAction(QAction* action)
{
    const int index = m_currentActions.indexOf(action);
    if (index >= 0)
    {
        m_currentActions.removeAt(index);
        updateCurrentList(m_currentActions.isEmpty() ? nullptr : m_currentActions.value(qMin(index, m_currentActions.size() - 1)));
    }
}

void PDFQuickAccessDialog::moveCurrentAction(QAction* action, int delta)
{
    const int index = m_currentActions.indexOf(action);
    const int newIndex = index + delta;
    if (index >= 0 && newIndex >= 0 && newIndex < m_currentActions.size())
    {
        m_currentActions.move(index, newIndex);
        updateCurrentList(action);
    }
}

void PDFQuickAccessDialog::resetToDefault(const QList<QAction*>& defaultActions)
{
    m_currentActions = defaultActions;
    updateCurrentList();
}

void PDFQuickAccessDialog::updateAvailableList()
{
    const QString pageId = m_categoryComboBox->currentData().toString();
    const QString filter = m_filterEdit->text().trimmed();

    m_availableList->clear();
    for (const PDFWorkspaceCommand& command : m_commands)
    {
        if (!pageId.isEmpty() && command.pageId != pageId)
        {
            continue;
        }

        const QString text = PDFWorkspaceHelper::getCleanText(command.action);
        if (!filter.isEmpty() && !text.contains(filter, Qt::CaseInsensitive) && !command.location.contains(filter, Qt::CaseInsensitive))
        {
            continue;
        }

        m_availableList->addItem(PDFWorkspaceHelper::createCommandItem(command.action, command.location));
    }

    updateButtons();
}

void PDFQuickAccessDialog::updateCurrentList(QAction* selectAction)
{
    m_currentList->clear();
    for (QAction* action : std::as_const(m_currentActions))
    {
        QString location;
        for (const PDFWorkspaceCommand& command : m_commands)
        {
            if (command.action == action)
            {
                location = command.location;
                break;
            }
        }

        QListWidgetItem* item = PDFWorkspaceHelper::createCommandItem(action, location);
        m_currentList->addItem(item);
        if (action == selectAction)
        {
            m_currentList->setCurrentItem(item);
        }
    }

    updateButtons();
}

void PDFQuickAccessDialog::updateButtons()
{
    QAction* availableAction = getSelectedAvailableAction();
    QAction* currentAction = getSelectedCurrentAction();
    const int currentIndex = m_currentActions.indexOf(currentAction);

    m_addButton->setEnabled(availableAction && !m_currentActions.contains(availableAction));
    m_removeButton->setEnabled(currentAction != nullptr);
    m_upButton->setEnabled(currentIndex > 0);
    m_downButton->setEnabled(currentIndex >= 0 && currentIndex + 1 < m_currentActions.size());
}

void PDFQuickAccessDialog::onAddClicked()
{
    addAvailableAction(getSelectedAvailableAction());
}

void PDFQuickAccessDialog::onRemoveClicked()
{
    removeCurrentAction(getSelectedCurrentAction());
}

void PDFQuickAccessDialog::onMoveClicked(int delta)
{
    moveCurrentAction(getSelectedCurrentAction(), delta);
}

QAction* PDFQuickAccessDialog::getSelectedAvailableAction() const
{
    return PDFWorkspaceHelper::getItemAction(m_availableList->currentItem());
}

QAction* PDFQuickAccessDialog::getSelectedCurrentAction() const
{
    return PDFWorkspaceHelper::getItemAction(m_currentList->currentItem());
}

PDFShortcutsDialog::PDFShortcutsDialog(const std::vector<PDFWorkspaceCommand>& commands, QWidget* parent) :
    BaseClass(parent),
    m_filterEdit(nullptr),
    m_table(nullptr),
    m_keyEdit(nullptr),
    m_assignButton(nullptr),
    m_addButton(nullptr),
    m_clearButton(nullptr),
    m_resetButton(nullptr),
    m_conflictLabel(nullptr)
{
    setWindowTitle(tr("Keyboard Shortcuts"));
    setObjectName("shortcutsDialog");

    // Only commands, which belong to the window, can have a shortcut
    for (const PDFWorkspaceCommand& command : commands)
    {
        if (command.hasShortcut)
        {
            m_commands.push_back(command);
            m_shortcuts[command.action] = command.action->shortcuts();
        }
    }

    QVBoxLayout* layout = new QVBoxLayout(this);

    m_filterEdit = new QLineEdit(this);
    m_filterEdit->setObjectName("shortcutsFilterEdit");
    m_filterEdit->setPlaceholderText(tr("Search by the name of the command, its place on the ribbon or the shortcut..."));
    m_filterEdit->setClearButtonEnabled(true);
    layout->addWidget(m_filterEdit);

    m_table = new QTableWidget(this);
    m_table->setObjectName("shortcutsTable");
    m_table->setColumnCount(3);
    m_table->setHorizontalHeaderLabels({ tr("Command"), tr("Place"), tr("Shortcut") });
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setDefaultSectionSize(fontMetrics().height() + pdf::PDFWidgetUtils::scaleDPI_y(this, 6));
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->setIconSize(QSize(pdf::PDFWidgetUtils::scaleDPI_x(this, 16), pdf::PDFWidgetUtils::scaleDPI_y(this, 16)));
    layout->addWidget(m_table, 1);

    QHBoxLayout* editLayout = new QHBoxLayout();
    editLayout->addWidget(new QLabel(tr("Press the new shortcut:"), this));
    m_keyEdit = new QKeySequenceEdit(this);
    m_keyEdit->setObjectName("shortcutsKeyEdit");
    m_keyEdit->setMaximumSequenceLength(1);
    m_keyEdit->setClearButtonEnabled(true);
    editLayout->addWidget(m_keyEdit, 1);
    m_assignButton = new QPushButton(tr("&Assign"), this);
    m_assignButton->setObjectName("shortcutsAssignButton");
    m_assignButton->setToolTip(tr("The shortcut replaces the shortcuts of the command"));
    m_addButton = new QPushButton(tr("Add Alter&native"), this);
    m_addButton->setObjectName("shortcutsAddButton");
    m_addButton->setToolTip(tr("The shortcut is added to the shortcuts of the command"));
    m_clearButton = new QPushButton(tr("&Clear"), this);
    m_clearButton->setObjectName("shortcutsClearButton");
    m_resetButton = new QPushButton(tr("&Default"), this);
    m_resetButton->setObjectName("shortcutsResetButton");
    m_resetButton->setToolTip(tr("Restore the default shortcut of the command"));
    editLayout->addWidget(m_assignButton);
    editLayout->addWidget(m_addButton);
    editLayout->addWidget(m_clearButton);
    editLayout->addWidget(m_resetButton);
    layout->addLayout(editLayout);

    m_conflictLabel = new QLabel(this);
    m_conflictLabel->setObjectName("shortcutsConflictLabel");
    m_conflictLabel->setWordWrap(true);
    layout->addWidget(m_conflictLabel);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    QPushButton* resetAllButton = buttonBox->addButton(tr("Reset &All"), QDialogButtonBox::ResetRole);
    resetAllButton->setObjectName("shortcutsResetAllButton");
    resetAllButton->setToolTip(tr("Restore the default shortcuts of all commands"));
    layout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(resetAllButton, &QPushButton::clicked, this, &PDFShortcutsDialog::resetAllShortcuts);
    connect(m_filterEdit, &QLineEdit::textChanged, this, &PDFShortcutsDialog::setFilter);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &PDFShortcutsDialog::updateEditor);
    connect(m_keyEdit, &QKeySequenceEdit::keySequenceChanged, this, &PDFShortcutsDialog::onKeySequenceChanged);
    connect(m_assignButton, &QPushButton::clicked, this, [this]() { assignShortcut(m_keyEdit->keySequence(), false); });
    connect(m_addButton, &QPushButton::clicked, this, [this]() { assignShortcut(m_keyEdit->keySequence(), true); });
    connect(m_clearButton, &QPushButton::clicked, this, &PDFShortcutsDialog::clearShortcut);
    connect(m_resetButton, &QPushButton::clicked, this, &PDFShortcutsDialog::resetShortcut);

    fillTable();
    updateEditor();

    resize(pdf::PDFWidgetUtils::scaleDPI_x(this, 760), pdf::PDFWidgetUtils::scaleDPI_y(this, 560));
}

QList<QAction*> PDFShortcutsDialog::findCommandsUsing(const QKeySequence& sequence, const QAction* except) const
{
    QList<QAction*> result;
    if (sequence.isEmpty())
    {
        return result;
    }

    const QString scope = PDFWorkspaceHelper::getShortcutScope(except);
    for (const PDFWorkspaceCommand& command : m_commands)
    {
        if (command.action == except || PDFWorkspaceHelper::getShortcutScope(command.action) != scope)
        {
            continue;
        }

        auto it = m_shortcuts.find(command.action);
        if (it != m_shortcuts.cend() && it->second.contains(sequence))
        {
            result << command.action;
        }
    }

    return result;
}

void PDFShortcutsDialog::selectCommand(QAction* action)
{
    const int row = findRow(action);
    if (row >= 0)
    {
        m_table->selectRow(row);
        m_table->scrollToItem(m_table->item(row, 0));
    }
}

QAction* PDFShortcutsDialog::getSelectedCommand() const
{
    const QList<QTableWidgetItem*> items = m_table->selectedItems();
    if (items.isEmpty())
    {
        return nullptr;
    }

    const int row = items.front()->row();
    return (row >= 0 && row < int(m_commands.size())) ? m_commands[row].action : nullptr;
}

QList<QAction*> PDFShortcutsDialog::assignShortcut(const QKeySequence& sequence, bool append)
{
    QAction* action = getSelectedCommand();
    if (!action || sequence.isEmpty())
    {
        return { };
    }

    // An ambiguous shortcut does nothing, so it is taken from the other commands
    const QList<QAction*> conflicts = findCommandsUsing(sequence, action);
    for (QAction* conflict : conflicts)
    {
        m_shortcuts[conflict].removeAll(sequence);
        updateRow(conflict);
    }

    QList<QKeySequence>& shortcuts = m_shortcuts[action];
    if (append)
    {
        if (!shortcuts.contains(sequence))
        {
            shortcuts << sequence;
        }
    }
    else
    {
        shortcuts = { sequence };
    }
    updateRow(action);

    if (conflicts.isEmpty())
    {
        m_conflictLabel->setText(tr("%1 is the shortcut of '%2'.").arg(sequence.toString(QKeySequence::NativeText), PDFWorkspaceHelper::getCleanText(action)));
    }
    else
    {
        QStringList names;
        for (QAction* conflict : conflicts)
        {
            names << QString("'%1'").arg(PDFWorkspaceHelper::getCleanText(conflict));
        }
        m_conflictLabel->setText(tr("%1 is the shortcut of '%2', it was removed from %3.").arg(sequence.toString(QKeySequence::NativeText), PDFWorkspaceHelper::getCleanText(action), names.join(", ")));
    }

    m_keyEdit->clear();
    return conflicts;
}

void PDFShortcutsDialog::clearShortcut()
{
    if (QAction* action = getSelectedCommand())
    {
        m_shortcuts[action].clear();
        updateRow(action);
        updateEditor();
    }
}

void PDFShortcutsDialog::resetShortcut()
{
    QAction* action = getSelectedCommand();
    if (!action)
    {
        return;
    }

    const QList<QKeySequence> defaultShortcuts = PDFActionManager::getDefaultShortcuts(action);
    QStringList names;
    for (const QKeySequence& sequence : defaultShortcuts)
    {
        for (QAction* conflict : findCommandsUsing(sequence, action))
        {
            m_shortcuts[conflict].removeAll(sequence);
            updateRow(conflict);
            names << QString("'%1'").arg(PDFWorkspaceHelper::getCleanText(conflict));
        }
    }

    m_shortcuts[action] = defaultShortcuts;
    updateRow(action);
    updateEditor();

    if (!names.isEmpty())
    {
        m_conflictLabel->setText(tr("The default shortcut was removed from %1.").arg(names.join(", ")));
    }
}

void PDFShortcutsDialog::resetAllShortcuts()
{
    for (const PDFWorkspaceCommand& command : m_commands)
    {
        m_shortcuts[command.action] = PDFActionManager::getDefaultShortcuts(command.action);
        updateRow(command.action);
    }

    updateEditor();
    m_conflictLabel->setText(tr("All commands have their default shortcuts."));
}

void PDFShortcutsDialog::setFilter(const QString& text)
{
    if (m_filterEdit->text() != text)
    {
        m_filterEdit->setText(text);
        return;
    }

    const QString filter = text.trimmed();
    for (int row = 0; row < m_table->rowCount(); ++row)
    {
        bool visible = filter.isEmpty();
        for (int column = 0; column < m_table->columnCount() && !visible; ++column)
        {
            visible = m_table->item(row, column)->text().contains(filter, Qt::CaseInsensitive);
        }
        m_table->setRowHidden(row, !visible);
    }
}

QList<QAction*> PDFShortcutsDialog::getVisibleCommands() const
{
    QList<QAction*> actions;
    for (int row = 0; row < m_table->rowCount(); ++row)
    {
        if (!m_table->isRowHidden(row))
        {
            actions << m_commands[row].action;
        }
    }
    return actions;
}

QString PDFShortcutsDialog::getShortcutText(const QList<QKeySequence>& shortcuts)
{
    return QKeySequence::listToString(shortcuts, QKeySequence::NativeText);
}

void PDFShortcutsDialog::fillTable()
{
    m_table->setRowCount(int(m_commands.size()));

    for (int row = 0; row < int(m_commands.size()); ++row)
    {
        const PDFWorkspaceCommand& command = m_commands[row];

        QTableWidgetItem* nameItem = new QTableWidgetItem(command.action->icon(), PDFWorkspaceHelper::getCleanText(command.action));
        nameItem->setToolTip(command.action->toolTip());
        m_table->setItem(row, 0, nameItem);
        m_table->setItem(row, 1, new QTableWidgetItem(command.location));
        m_table->setItem(row, 2, new QTableWidgetItem());
        updateRow(command.action);
    }
}

void PDFShortcutsDialog::updateRow(QAction* action)
{
    const int row = findRow(action);
    if (row < 0)
    {
        return;
    }

    const QList<QKeySequence>& shortcuts = m_shortcuts[action];
    QTableWidgetItem* shortcutItem = m_table->item(row, 2);
    shortcutItem->setText(getShortcutText(shortcuts));

    // Changed shortcuts are bold
    QFont font = shortcutItem->font();
    font.setBold(shortcuts != PDFActionManager::getDefaultShortcuts(action));
    shortcutItem->setFont(font);
}

void PDFShortcutsDialog::updateEditor()
{
    QAction* action = getSelectedCommand();
    const bool hasCommand = action != nullptr;
    const bool hasSequence = !m_keyEdit->keySequence().isEmpty();

    m_keyEdit->setEnabled(hasCommand);
    m_assignButton->setEnabled(hasCommand && hasSequence);
    m_addButton->setEnabled(hasCommand && hasSequence);
    m_clearButton->setEnabled(hasCommand && !m_shortcuts[action].isEmpty());
    m_resetButton->setEnabled(hasCommand && m_shortcuts[action] != PDFActionManager::getDefaultShortcuts(action));

    if (hasCommand && !hasSequence)
    {
        const QList<QKeySequence> defaultShortcuts = PDFActionManager::getDefaultShortcuts(action);
        m_conflictLabel->setText(tr("Default shortcut of '%1': %2").arg(PDFWorkspaceHelper::getCleanText(action), defaultShortcuts.isEmpty() ? tr("none") : getShortcutText(defaultShortcuts)));
    }
}

void PDFShortcutsDialog::onKeySequenceChanged()
{
    updateEditor();

    const QKeySequence sequence = m_keyEdit->keySequence();
    const QList<QAction*> conflicts = findCommandsUsing(sequence, getSelectedCommand());
    if (sequence.isEmpty())
    {
        return;
    }

    if (conflicts.isEmpty())
    {
        m_conflictLabel->setText(tr("%1 is not used by another command.").arg(sequence.toString(QKeySequence::NativeText)));
    }
    else
    {
        QStringList names;
        for (QAction* conflict : conflicts)
        {
            names << QString("'%1'").arg(PDFWorkspaceHelper::getCleanText(conflict));
        }
        m_conflictLabel->setText(tr("%1 is used by %2, it will be removed there.").arg(sequence.toString(QKeySequence::NativeText), names.join(", ")));
    }
}

int PDFShortcutsDialog::findRow(const QAction* action) const
{
    for (int row = 0; row < int(m_commands.size()); ++row)
    {
        if (m_commands[row].action == action)
        {
            return row;
        }
    }
    return -1;
}

PDFWorkspaceProfilesDialog::PDFWorkspaceProfilesDialog(PDFWorkspaceController* controller, QWidget* parent) :
    BaseClass(parent),
    m_controller(controller),
    m_list(nullptr),
    m_descriptionLabel(nullptr),
    m_applyButton(nullptr),
    m_updateButton(nullptr),
    m_renameButton(nullptr),
    m_removeButton(nullptr),
    m_exportButton(nullptr)
{
    setWindowTitle(tr("Profiles"));
    setObjectName("workspaceProfilesDialog");

    QVBoxLayout* layout = new QVBoxLayout(this);
    QLabel* infoLabel = new QLabel(tr("A profile remembers the quick access toolbar, the keyboard shortcuts, the ribbon tab and the panels."), this);
    infoLabel->setWordWrap(true);
    layout->addWidget(infoLabel);

    QHBoxLayout* contentLayout = new QHBoxLayout();
    layout->addLayout(contentLayout, 1);

    m_list = new QListWidget(this);
    m_list->setObjectName("workspaceProfilesList");
    contentLayout->addWidget(m_list, 1);

    QVBoxLayout* buttonsLayout = new QVBoxLayout();
    auto createButton = [this, buttonsLayout](const QString& text, const QString& name, const QString& toolTip)
    {
        QPushButton* button = new QPushButton(text, this);
        button->setObjectName(name);
        button->setToolTip(toolTip);
        buttonsLayout->addWidget(button);
        return button;
    };
    m_applyButton = createButton(tr("&Apply"), "workspaceProfilesApplyButton", tr("Apply the profile to the window"));
    QPushButton* saveAsButton = createButton(tr("&Save Current As..."), "workspaceProfilesSaveAsButton", tr("Save the current layout as a new profile"));
    m_updateButton = createButton(tr("&Update with Current"), "workspaceProfilesUpdateButton", tr("Replace the selected profile by the current layout"));
    m_renameButton = createButton(tr("Re&name..."), "workspaceProfilesRenameButton", tr("Rename the profile"));
    m_removeButton = createButton(tr("&Remove"), "workspaceProfilesRemoveButton", tr("Remove the profile (a built-in profile is reset)"));
    buttonsLayout->addSpacing(pdf::PDFWidgetUtils::scaleDPI_y(this, 12));
    QPushButton* importButton = createButton(tr("&Import..."), "workspaceProfilesImportButton", tr("Read a profile from a file"));
    m_exportButton = createButton(tr("&Export..."), "workspaceProfilesExportButton", tr("Write the profile into a file, which can be used on another computer"));
    buttonsLayout->addStretch(1);
    contentLayout->addLayout(buttonsLayout);

    m_descriptionLabel = new QLabel(this);
    m_descriptionLabel->setObjectName("workspaceProfilesDescription");
    m_descriptionLabel->setWordWrap(true);
    layout->addWidget(m_descriptionLabel);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    layout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_list, &QListWidget::currentRowChanged, this, &PDFWorkspaceProfilesDialog::updateButtons);
    connect(m_list, &QListWidget::itemDoubleClicked, this, &PDFWorkspaceProfilesDialog::applySelectedProfile);
    connect(m_applyButton, &QPushButton::clicked, this, &PDFWorkspaceProfilesDialog::applySelectedProfile);
    connect(saveAsButton, &QPushButton::clicked, this, &PDFWorkspaceProfilesDialog::onSaveAsClicked);
    connect(m_updateButton, &QPushButton::clicked, this, &PDFWorkspaceProfilesDialog::updateSelectedProfile);
    connect(m_renameButton, &QPushButton::clicked, this, &PDFWorkspaceProfilesDialog::onRenameClicked);
    connect(m_removeButton, &QPushButton::clicked, this, &PDFWorkspaceProfilesDialog::removeSelectedProfile);
    connect(importButton, &QPushButton::clicked, this, &PDFWorkspaceProfilesDialog::onImportClicked);
    connect(m_exportButton, &QPushButton::clicked, this, &PDFWorkspaceProfilesDialog::onExportClicked);

    updateList();
    selectProfile(m_controller->getCurrentProfileName());

    resize(pdf::PDFWidgetUtils::scaleDPI_x(this, 520), pdf::PDFWidgetUtils::scaleDPI_y(this, 380));
}

void PDFWorkspaceProfilesDialog::selectProfile(const QString& name)
{
    for (int i = 0; i < m_list->count(); ++i)
    {
        if (PDFWorkspaceHelper::isSameName(m_list->item(i)->data(Qt::UserRole).toString(), name))
        {
            m_list->setCurrentRow(i);
            return;
        }
    }

    if (m_list->count() > 0 && m_list->currentRow() < 0)
    {
        m_list->setCurrentRow(0);
    }
}

QString PDFWorkspaceProfilesDialog::getSelectedProfileName() const
{
    QListWidgetItem* item = m_list->currentItem();
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void PDFWorkspaceProfilesDialog::applySelectedProfile()
{
    const QString name = getSelectedProfileName();
    if (!name.isEmpty())
    {
        m_controller->applyProfile(name);
        updateList();
        selectProfile(name);
    }
}

void PDFWorkspaceProfilesDialog::updateSelectedProfile()
{
    const QString name = getSelectedProfileName();
    if (name.isEmpty())
    {
        return;
    }

    PDFWorkspaceProfile profile = m_controller->captureProfile(name, true);
    if (std::optional<PDFWorkspaceProfile> existingProfile = m_controller->getLibrary().findProfile(name))
    {
        profile.description = existingProfile->description;
    }
    m_controller->getLibrary().setProfile(std::move(profile));

    QString errorMessage;
    if (!m_controller->saveLibrary(&errorMessage))
    {
        QMessageBox::critical(this, windowTitle(), errorMessage);
    }

    updateList();
    selectProfile(name);
}

void PDFWorkspaceProfilesDialog::removeSelectedProfile()
{
    const QString name = getSelectedProfileName();
    if (name.isEmpty() || !m_controller->getLibrary().removeProfile(name))
    {
        return;
    }

    QString errorMessage;
    if (!m_controller->saveLibrary(&errorMessage))
    {
        QMessageBox::critical(this, windowTitle(), errorMessage);
    }

    updateList();
    selectProfile(name);
}

void PDFWorkspaceProfilesDialog::updateList()
{
    const QString selectedName = getSelectedProfileName();
    const PDFWorkspaceProfileLibrary& library = m_controller->getLibrary();

    m_list->clear();
    for (const PDFWorkspaceProfile& profile : library.getProfiles())
    {
        QString text = profile.name;
        if (PDFWorkspaceProfileLibrary::isBuiltInName(profile.name))
        {
            text = library.isBuiltInModified(profile.name) ? tr("%1 (built-in, changed)").arg(profile.name) : tr("%1 (built-in)").arg(profile.name);
        }
        if (PDFWorkspaceHelper::isSameName(profile.name, m_controller->getCurrentProfileName()))
        {
            text = tr("%1 - current").arg(text);
        }

        QListWidgetItem* item = new QListWidgetItem(text, m_list);
        item->setData(Qt::UserRole, profile.name);
        item->setToolTip(profile.description);
    }

    if (!selectedName.isEmpty())
    {
        selectProfile(selectedName);
    }
    updateButtons();
}

void PDFWorkspaceProfilesDialog::updateButtons()
{
    const QString name = getSelectedProfileName();
    const PDFWorkspaceProfileLibrary& library = m_controller->getLibrary();
    const bool hasProfile = !name.isEmpty();
    const bool isBuiltIn = PDFWorkspaceProfileLibrary::isBuiltInName(name);

    m_applyButton->setEnabled(hasProfile);
    m_updateButton->setEnabled(hasProfile);
    m_renameButton->setEnabled(hasProfile && !isBuiltIn);
    m_removeButton->setEnabled(hasProfile && (!isBuiltIn || library.isBuiltInModified(name)));
    m_removeButton->setText(isBuiltIn ? tr("&Reset") : tr("&Remove"));
    m_exportButton->setEnabled(hasProfile);

    std::optional<PDFWorkspaceProfile> profile = hasProfile ? library.findProfile(name) : std::nullopt;
    m_descriptionLabel->setText(profile ? profile->description : QString());
}

void PDFWorkspaceProfilesDialog::onSaveAsClicked()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Save Profile"), tr("Name of the profile (an existing profile is replaced):"), QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || name.isEmpty())
    {
        return;
    }

    m_controller->getLibrary().setProfile(m_controller->captureProfile(name, true));

    QString errorMessage;
    if (!m_controller->saveLibrary(&errorMessage))
    {
        QMessageBox::critical(this, windowTitle(), errorMessage);
    }

    updateList();
    selectProfile(name);
}

void PDFWorkspaceProfilesDialog::onRenameClicked()
{
    const QString name = getSelectedProfileName();
    bool ok = false;
    const QString newName = QInputDialog::getText(this, tr("Rename Profile"), tr("New name of the profile:"), QLineEdit::Normal, name, &ok).trimmed();
    if (!ok || newName.isEmpty() || newName == name)
    {
        return;
    }

    if (!m_controller->getLibrary().renameProfile(name, newName))
    {
        QMessageBox::warning(this, windowTitle(), tr("The name '%1' is used by another profile.").arg(newName));
        return;
    }

    if (PDFWorkspaceHelper::isSameName(m_controller->getCurrentProfileName(), name))
    {
        m_controller->setCurrentProfileName(newName);
    }

    QString errorMessage;
    if (!m_controller->saveLibrary(&errorMessage))
    {
        QMessageBox::critical(this, windowTitle(), errorMessage);
    }

    updateList();
    selectProfile(newName);
}

void PDFWorkspaceProfilesDialog::onImportClicked()
{
    const QString fileName = QFileDialog::getOpenFileName(this, tr("Import Profile"), QString(), tr("PDF4QT profile (*.pdf4qtprofile);;JSON (*.json)"));
    if (fileName.isEmpty())
    {
        return;
    }

    QString errorMessage;
    std::optional<PDFWorkspaceProfile> profile = PDFWorkspaceProfileLibrary::importProfile(fileName, &errorMessage);
    if (!profile)
    {
        QMessageBox::critical(this, tr("Import Profile"), errorMessage);
        return;
    }

    const QString name = profile->name;
    m_controller->getLibrary().setProfile(std::move(*profile));
    if (!m_controller->saveLibrary(&errorMessage))
    {
        QMessageBox::critical(this, tr("Import Profile"), errorMessage);
    }

    updateList();
    selectProfile(name);
}

void PDFWorkspaceProfilesDialog::onExportClicked()
{
    std::optional<PDFWorkspaceProfile> profile = m_controller->getLibrary().findProfile(getSelectedProfileName());
    if (!profile)
    {
        return;
    }

    const QString fileName = QFileDialog::getSaveFileName(this, tr("Export Profile"), QString("%1.pdf4qtprofile").arg(profile->name), tr("PDF4QT profile (*.pdf4qtprofile)"));
    if (fileName.isEmpty())
    {
        return;
    }

    QString errorMessage;
    if (!PDFWorkspaceProfileLibrary::exportProfile(*profile, fileName, &errorMessage))
    {
        QMessageBox::critical(this, tr("Export Profile"), errorMessage);
    }
}

}   // namespace pdfviewer
