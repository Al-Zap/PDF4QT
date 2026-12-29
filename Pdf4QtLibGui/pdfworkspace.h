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

#ifndef PDFWORKSPACE_H
#define PDFWORKSPACE_H

#include "pdfviewerglobal.h"

#include <QDialog>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QKeySequence>
#include <QStringList>

#include <map>
#include <optional>
#include <vector>

class QMenu;
class QLabel;
class QAction;
class QLineEdit;
class QCheckBox;
class QComboBox;
class QMainWindow;
class QListWidget;
class QPushButton;
class QTableWidget;
class QKeySequenceEdit;

namespace pdfviewer
{
class PDFRibbon;
class PDFActionManager;

/// Layout of the user interface saved under a name (Bluebeam calls it a profile):
/// commands of the quick access toolbar, keyboard shortcuts, the ribbon tab and
/// the panels. Entries, which are not set, keep the current state.
struct PDF4QTLIBGUILIBSHARED_EXPORT PDFWorkspaceProfile
{
    QString name;
    QString description;
    bool isBuiltIn = false;

    /// Object names of the commands of the quick access toolbar
    QStringList quickAccessCommands;
    bool quickAccessInTabRow = false;

    /// Shortcuts different from the default shortcuts, object name of the command ->
    /// shortcuts in the portable text ("Ctrl+M; M"), an empty text removes the shortcut
    std::map<QString, QString> shortcuts;

    /// When true, shortcuts of the commands not listed in shortcuts are reset to their defaults
    bool resetOtherShortcuts = true;

    /// Ribbon tab shown by the profile, empty keeps the current tab
    QString ribbonPage;
    bool ribbonCollapsed = false;

    /// Panels shown (true) or hidden (false), object name of the checkable command -> state
    std::map<QString, bool> panels;

    /// State of the main window (QMainWindow::saveState: positions of the panels), empty keeps it
    QByteArray windowState;

    QJsonObject toJson() const;

    /// Reads the profile, returns std::nullopt, if the object is not a profile
    static std::optional<PDFWorkspaceProfile> fromJson(const QJsonObject& object);
};

/// Profiles of the user (stored in a JSON file of the application data) and
/// the built-in profiles. A profile of the user with the name of a built-in
/// profile replaces the built-in profile (Reset removes it again).
class PDF4QTLIBGUILIBSHARED_EXPORT PDFWorkspaceProfileLibrary
{
public:
    PDFWorkspaceProfileLibrary() = default;

    /// Returns the built-in profiles: Default, Takeoff, Review, Office
    static std::vector<PDFWorkspaceProfile> getBuiltInProfiles();

    /// Returns the file of the profiles of the user (workspace-profiles.json in the application data)
    static QString getDefaultFileName();

    /// Loads the profiles of the user, invalid entries are skipped.
    /// A missing file means no profiles of the user.
    bool load(const QString& fileName, QString* errorMessage = nullptr);
    bool save(const QString& fileName, QString* errorMessage = nullptr) const;

    /// Profiles of the user only
    const std::vector<PDFWorkspaceProfile>& getUserProfiles() const { return m_userProfiles; }

    /// Built-in profiles (replaced by the profiles of the user with the same name) and then the profiles of the user
    std::vector<PDFWorkspaceProfile> getProfiles() const;

    /// Returns the profile of a given name (case is ignored), or std::nullopt
    std::optional<PDFWorkspaceProfile> findProfile(const QString& name) const;

    /// Returns true, if the name is the name of a built-in profile
    static bool isBuiltInName(const QString& name);

    /// Returns true, if a built-in profile is replaced by a profile of the user
    bool isBuiltInModified(const QString& name) const;

    /// Adds the profile of the user, or replaces the profile with the same name
    void setProfile(PDFWorkspaceProfile profile);

    /// Removes the profile of the user (a built-in profile gets back its original
    /// content). Returns false, if there is no such profile of the user.
    bool removeProfile(const QString& name);

    /// Renames the profile of the user, returns false, if the profile doesn't exist,
    /// the new name is empty, or it is used by another profile
    bool renameProfile(const QString& oldName, const QString& newName);

    /// Writes a single profile into a file (*.pdf4qtprofile, JSON)
    static bool exportProfile(const PDFWorkspaceProfile& profile, const QString& fileName, QString* errorMessage = nullptr);

    /// Reads a single profile from a file
    static std::optional<PDFWorkspaceProfile> importProfile(const QString& fileName, QString* errorMessage = nullptr);

private:
    std::vector<PDFWorkspaceProfile> m_userProfiles;
};

/// Command, which can be placed on the quick access toolbar or get a shortcut
struct PDF4QTLIBGUILIBSHARED_EXPORT PDFWorkspaceCommand
{
    QAction* action = nullptr;
    QString location;       ///< Tab and group of the ribbon ("Measure > Measure"), or "Other"
    QString pageId;         ///< Tab of the ribbon, empty for commands not on the ribbon
    bool hasShortcut = false;   ///< The command can have a shortcut (it belongs to the window)
};

/// Quick access toolbar, keyboard shortcuts and profiles of a main window of the editor.
/// The settings are shared by all windows (and tabs) of the editor: a change made in
/// one window is applied to the others.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFWorkspaceController : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFWorkspaceController(QMainWindow* window, PDFRibbon* ribbon, PDFActionManager* actionManager);
    virtual ~PDFWorkspaceController() override;

    /// Reads the settings, fills the quick access toolbar and creates the commands
    /// of the workspace (dialogs and the menu of the profiles)
    void initialize();

    /// Default commands of the quick access toolbar
    static QStringList getDefaultQuickAccessCommands();

    /// Returns the commands of the ribbon and the commands with shortcuts, each once.
    /// Commands without an object name or without a text are not listed.
    std::vector<PDFWorkspaceCommand> getCommands() const;

    /// Returns the command with the object name, or nullptr
    QAction* findCommand(const QString& objectName) const;

    /// Commands of the quick access toolbar (object names)
    QStringList getQuickAccessCommands() const;
    void setQuickAccessCommands(const QStringList& commands);

    /// Returns the current layout as a profile
    /// \param name Name of the profile
    /// \param includeWindowState Positions of the panels are stored too
    PDFWorkspaceProfile captureProfile(const QString& name, bool includeWindowState) const;

    /// Applies the profile to this window (and the shared settings to the other windows)
    void applyProfile(const PDFWorkspaceProfile& profile);

    /// Applies the profile of the library with a given name, returns false, if there is none
    bool applyProfile(const QString& name);

    /// Name of the profile applied last (empty, if none)
    QString getCurrentProfileName() const { return m_currentProfileName; }

    PDFWorkspaceProfileLibrary& getLibrary() { return m_library; }
    const PDFWorkspaceProfileLibrary& getLibrary() const { return m_library; }

    /// Writes the profiles of the user into the file of the library
    bool saveLibrary(QString* errorMessage = nullptr);

    /// File of the library, the default file is used, if it is not set (tests use their own file)
    static void setLibraryFileName(const QString& fileName);
    static QString getLibraryFileName();

    /// Sets the shortcuts of the commands (the other windows get them too) and writes them
    void setShortcuts(const std::map<QAction*, QList<QKeySequence>>& shortcuts);

    /// Object names of the checkable commands, which show the panels, as stored in the profiles
    static QStringList getPanelCommandNames();

    QAction* getCustomizeQuickAccessAction() const { return m_customizeQuickAccessAction; }
    QAction* getShortcutsAction() const { return m_shortcutsAction; }
    QAction* getManageProfilesAction() const { return m_manageProfilesAction; }
    QAction* getSaveProfileAction() const { return m_saveProfileAction; }
    QMenu* getProfilesMenu() const { return m_profilesMenu; }

    void showCustomizeQuickAccessDialog();
    void showShortcutsDialog();
    void showProfilesDialog();
    void saveCurrentLayoutAsProfile();

    /// Sets the name of the profile shown as the current one (nothing is applied)
    void setCurrentProfileName(const QString& name);

signals:
    void currentProfileChanged(const QString& name);

private:
    void readQuickAccessSettings();
    void writeQuickAccessSettings();
    void writeShortcutSettings();
    void reloadSharedSettings();
    void onQuickAccessChanged();
    void updateProfilesMenu();
    void applySharedSettingsToOtherWindows();

    QMainWindow* m_window;
    PDFRibbon* m_ribbon;
    PDFActionManager* m_actionManager;
    PDFWorkspaceProfileLibrary m_library;
    QString m_currentProfileName;
    QAction* m_customizeQuickAccessAction;
    QAction* m_shortcutsAction;
    QAction* m_manageProfilesAction;
    QAction* m_saveProfileAction;
    QMenu* m_profilesMenu;
    bool m_isUpdating;

    static QString s_libraryFileName;
    static QList<PDFWorkspaceController*> s_controllers;
};

/// Dialog, which edits the commands of the quick access toolbar
class PDF4QTLIBGUILIBSHARED_EXPORT PDFQuickAccessDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    explicit PDFQuickAccessDialog(const std::vector<PDFWorkspaceCommand>& commands,
                                  const QList<QAction*>& currentActions,
                                  bool isInTabRow,
                                  QWidget* parent);

    QList<QAction*> getActions() const;
    bool isInTabRow() const;

    /// Commands for the toolbar of the dialog (tests use them as the buttons)
    void setCategory(const QString& pageId);
    void setFilter(const QString& text);
    QList<QAction*> getVisibleAvailableActions() const;
    void addAvailableAction(QAction* action);
    void removeCurrentAction(QAction* action);
    void moveCurrentAction(QAction* action, int delta);
    void resetToDefault(const QList<QAction*>& defaultActions);

private:
    void updateAvailableList();
    void updateCurrentList(QAction* selectAction = nullptr);
    void updateButtons();
    void onAddClicked();
    void onRemoveClicked();
    void onMoveClicked(int delta);
    QAction* getSelectedAvailableAction() const;
    QAction* getSelectedCurrentAction() const;

    std::vector<PDFWorkspaceCommand> m_commands;
    QList<QAction*> m_currentActions;
    QComboBox* m_categoryComboBox;
    QLineEdit* m_filterEdit;
    QListWidget* m_availableList;
    QListWidget* m_currentList;
    QPushButton* m_addButton;
    QPushButton* m_removeButton;
    QPushButton* m_upButton;
    QPushButton* m_downButton;
    QCheckBox* m_tabRowCheckBox;
};

/// Keyboard shortcut editor: the shortcut is recorded by pressing the keys, a shortcut
/// used by another command is reported and taken from it, defaults can be restored.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFShortcutsDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    explicit PDFShortcutsDialog(const std::vector<PDFWorkspaceCommand>& commands, QWidget* parent);

    /// Shortcuts of the commands as edited in the dialog
    const std::map<QAction*, QList<QKeySequence>>& getShortcuts() const { return m_shortcuts; }

    /// Returns the commands, which use the shortcut (except a given command). Only the commands
    /// of the same scope as the given command are returned (tools of the page content editor
    /// have their own scope, property pdf4qtShortcutScope).
    QList<QAction*> findCommandsUsing(const QKeySequence& sequence, const QAction* except = nullptr) const;

    /// Selects the row of the command
    void selectCommand(QAction* action);
    QAction* getSelectedCommand() const;

    /// Sets the shortcut of the selected command, the shortcut is removed from other commands
    /// \param sequence Shortcut
    /// \param append The shortcut is added as an alternative to the existing shortcuts
    /// \returns Commands, which have lost the shortcut
    QList<QAction*> assignShortcut(const QKeySequence& sequence, bool append);

    void clearShortcut();
    void resetShortcut();
    void resetAllShortcuts();
    void setFilter(const QString& text);

    /// Returns the visible commands (filter)
    QList<QAction*> getVisibleCommands() const;

    /// Text of the shortcuts as displayed
    static QString getShortcutText(const QList<QKeySequence>& shortcuts);

private:
    void fillTable();
    void updateRow(QAction* action);
    void updateEditor();
    void onKeySequenceChanged();
    int findRow(const QAction* action) const;

    std::vector<PDFWorkspaceCommand> m_commands;
    std::map<QAction*, QList<QKeySequence>> m_shortcuts;
    QLineEdit* m_filterEdit;
    QTableWidget* m_table;
    QKeySequenceEdit* m_keyEdit;
    QPushButton* m_assignButton;
    QPushButton* m_addButton;
    QPushButton* m_clearButton;
    QPushButton* m_resetButton;
    QLabel* m_conflictLabel;
};

/// Dialog of the profiles: apply, save the current layout, rename, remove, import, export
class PDF4QTLIBGUILIBSHARED_EXPORT PDFWorkspaceProfilesDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    explicit PDFWorkspaceProfilesDialog(PDFWorkspaceController* controller, QWidget* parent);

    /// Selects the profile in the list
    void selectProfile(const QString& name);
    QString getSelectedProfileName() const;

    /// Applies the selected profile
    void applySelectedProfile();

    /// Saves the current layout under the selected name (the profile is replaced)
    void updateSelectedProfile();

    /// Removes the selected profile of the user / resets the selected built-in profile
    void removeSelectedProfile();

    void updateList();

private:
    void updateButtons();
    void onSaveAsClicked();
    void onRenameClicked();
    void onImportClicked();
    void onExportClicked();

    PDFWorkspaceController* m_controller;
    QListWidget* m_list;
    QLabel* m_descriptionLabel;
    QPushButton* m_applyButton;
    QPushButton* m_updateButton;
    QPushButton* m_renameButton;
    QPushButton* m_removeButton;
    QPushButton* m_exportButton;
};

}   // namespace pdfviewer

#endif // PDFWORKSPACE_H
