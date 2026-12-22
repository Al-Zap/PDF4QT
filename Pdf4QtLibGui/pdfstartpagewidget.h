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

#ifndef PDFSTARTPAGEWIDGET_H
#define PDFSTARTPAGEWIDGET_H

#include "pdfviewerglobal.h"

#include <QWidget>
#include <QStyledItemDelegate>

class QLabel;
class QAction;
class QListWidget;
class QPushButton;
class QHBoxLayout;
class QListWidgetItem;

namespace pdfviewer
{
class PDFRecentFileManager;

/// Draws a file of a list in two lines: the name of the file and its folder
/// below it. The name of the file is the display text of the item, the
/// folder is in the role \p FolderRole.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFFileListDelegate : public QStyledItemDelegate
{
    Q_OBJECT

private:
    using BaseClass = QStyledItemDelegate;

public:
    using BaseClass::BaseClass;

    enum Role
    {
        FileNameRole = Qt::UserRole, ///< Full file name (string)
        FolderRole,                  ///< Text of the second line (string)
        PinnedRole                   ///< File is pinned to the top of the list (bool)
    };

    /// Creates an item of the file and adds it to the list
    /// \param listWidget List
    /// \param fileName Full file name
    /// \param name Name of the file shown in the first line
    static QListWidgetItem* addFile(QListWidget* listWidget, const QString& fileName, const QString& name);

    virtual void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    virtual QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
};

/// Start page of the editor. It covers the empty page view, while no document
/// is opened: buttons of the first commands, recent files opened by one click
/// and the steps of a takeoff for a new user.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFStartPageWidget : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// Creates the start page
    /// \param recentFileManager Recent files
    /// \param parent Covered widget, the start page follows its size
    explicit PDFStartPageWidget(PDFRecentFileManager* recentFileManager, QWidget* parent);

    /// Adds a button of the command. The button is disabled together with the action.
    /// \param action Command
    /// \param text Text of the button
    /// \param isDefault Button of the main command (highlighted)
    void addCommand(QAction* action, const QString& text, bool isDefault = false);

    /// Reads the recent files again
    void updateRecentFiles();

signals:
    void fileOpenRequest(QString fileName);

protected:
    virtual void showEvent(QShowEvent* event) override;
    virtual void resizeEvent(QResizeEvent* event) override;
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void onItemActivated(QListWidgetItem* item);
    void onContextMenuRequested(const QPoint& position);

    PDFRecentFileManager* m_recentFileManager = nullptr;
    QHBoxLayout* m_commandsLayout = nullptr;
    QLabel* m_recentFilesLabel = nullptr;
    QListWidget* m_recentFilesList = nullptr;
    QWidget* m_stepsWidget = nullptr;
    bool m_isOpenRequested = false;
};

}   // namespace pdfviewer

#endif // PDFSTARTPAGEWIDGET_H
