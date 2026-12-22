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

#ifndef PDFRECENTFILEMANAGER_H
#define PDFRECENTFILEMANAGER_H

#include "pdfviewerglobal.h"

#include <QObject>
#include <QAction>

#include <array>

class QMenu;
class QWidget;

namespace pdfviewer
{

/// Recent files of the File menu. The list is stored in the settings as soon
/// as it changes (a file is added when it is opened or saved), so it is not
/// lost when the application is not closed cleanly, and all windows share it
/// (the list is read again before a change and before the menu is shown).
/// Pinned files stay at the top of the list and are never removed by the limit.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFRecentFileManager : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

    static constexpr const int MAXIMUM_RECENT_FILES = 9;
    static constexpr const int MAXIMUM_PINNED_FILES = 9;
    static constexpr const int DEFAULT_RECENT_FILES = MAXIMUM_RECENT_FILES;

public:
    explicit PDFRecentFileManager(QObject* parent);

    static constexpr const int ACTION_COUNT = MAXIMUM_PINNED_FILES + MAXIMUM_RECENT_FILES;

    /// Adds recent file to recent file list and updates the actions.
    /// New recent file is added as first file. The list is saved.
    /// \param fileName New recent file
    void addRecentFile(QString fileName);

    /// Returns a list of recent files (without the pinned files)
    const QStringList& getRecentFiles() const { return m_recentFiles; }

    /// Sets a list of recent files, and udpates manager
    void setRecentFiles(QStringList recentFiles);

    /// Returns a list of pinned files
    const QStringList& getPinnedFiles() const { return m_pinnedFiles; }

    /// Pins the file to the top of the list (or unpins it, it becomes the first
    /// recent file). The list is saved.
    void setPinned(const QString& fileName, bool pinned);
    bool isPinned(const QString& fileName) const;

    /// Removes the file from the list (pinned or recent). The list is saved.
    void removeFile(const QString& fileName);

    /// Returns a limit of recent files count
    int getRecentFilesLimit() const { return m_recentFilesLimit; }

    /// Sets a new limit of recent files count. The list is saved.
    void setRecentFilesLimit(int recentFilesLimit);

    /// Removes all recent files (pinned files are kept). The list is saved.
    void clearRecentFiles();

    /// Reads the list from the settings (changes made by other windows)
    void load();

    /// Writes the list to the settings
    void save() const;

    /// Returns list of recent files actions
    const std::array<QAction*, ACTION_COUNT>& getActions() const;

    /// Installs a context menu (pin, open the folder, remove) on the recent
    /// file actions of the menu, the list is read again, when the menu is shown
    void installMenu(QMenu* menu);

    /// Shows the context menu of a file of the list (open, pin, open the folder, remove).
    /// Everything except of the opening is done by the function.
    /// \param parent Parent widget of the menu
    /// \param fileName File
    /// \param globalPosition Position of the menu
    /// \returns true, if the user wants to open the file
    bool showFileContextMenu(QWidget* parent, const QString& fileName, const QPoint& globalPosition);

    /// Returns text of the action of the file: name of the file, folder in the
    /// second column of the menu
    static QString getActionText(int index, const QString& fileName, bool pinned);

    static constexpr int getMinimumRecentFiles() { return 1; }
    static constexpr int getDefaultRecentFiles() { return DEFAULT_RECENT_FILES; }
    static constexpr int getMaximumRecentFiles() { return MAXIMUM_RECENT_FILES; }

    QAction* getClearRecentFileHistoryAction() const;
    void setClearRecentFileHistoryAction(QAction* newClearRecentFileHistoryAction);

signals:
    void fileOpenRequest(QString fileName);

private:
    /// Updates recent files actions / recent file list
    void update();

    /// Updates clear recent file action
    void updateClearRecentFileAction();

    /// Reaction on recent file action triggered
    void onRecentFileActionTriggered();

    virtual bool eventFilter(QObject* watched, QEvent* event) override;

    int m_recentFilesLimit;
    std::array<QAction*, ACTION_COUNT> m_actions;
    QAction* m_clearRecentFileHistoryAction;
    QStringList m_recentFiles;
    QStringList m_pinnedFiles;
};

}   // namespace pdfviewer

#endif // PDFRECENTFILEMANAGER_H
