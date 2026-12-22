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

#include "pdfrecentfilemanager.h"

#include <QDir>
#include <QMenu>
#include <QEvent>
#include <QAction>
#include <QPainter>
#include <QProcess>
#include <QSettings>
#include <QFileInfo>
#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QCoreApplication>
#include <QFontMetrics>
#include <QPainterPath>
#include <QUrl>

#include "pdfdbgheap.h"

namespace pdfviewer
{

class PDFRecentFileManagerHelper
{
public:
    PDFRecentFileManagerHelper() = delete;

    static QSettings createSettings()
    {
        return QSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    }

    /// Icon of a pinned file (a small pin drawn in the color of the text)
    static QIcon createPinIcon()
    {
        QPixmap pixmap(32, 32);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(16, 16);
        painter.rotate(45);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(200, 40, 40));
        painter.drawEllipse(QPointF(0, -7), 6.5, 6.5);
        painter.setBrush(QColor(90, 90, 90));
        painter.drawRect(QRectF(-1.25, -2, 2.5, 14));
        painter.end();
        return QIcon(pixmap);
    }
};

PDFRecentFileManager::PDFRecentFileManager(QObject* parent) :
    BaseClass(parent),
    m_recentFilesLimit(DEFAULT_RECENT_FILES),
    m_actions(),
    m_clearRecentFileHistoryAction(nullptr)
{
    // Initialize actions
    int index = 0;

    for (auto it = m_actions.begin(); it != m_actions.end(); ++it)
    {
        QAction* recentFileAction = new QAction(this);
        recentFileAction->setObjectName(QString("actionRecentFile%1").arg(++index));
        recentFileAction->setVisible(false);
        connect(recentFileAction, &QAction::triggered, this, &PDFRecentFileManager::onRecentFileActionTriggered);
        *it = recentFileAction;
    }
}

void PDFRecentFileManager::addRecentFile(QString fileName)
{
    if (fileName.isEmpty())
    {
        return;
    }

    // Other windows could have changed the list
    load();

    if (!m_pinnedFiles.contains(fileName))
    {
        m_recentFiles.removeAll(fileName);
        m_recentFiles.push_front(fileName);
    }
    update();
    save();
}

void PDFRecentFileManager::setRecentFiles(QStringList recentFiles)
{
    if (m_recentFiles != recentFiles)
    {
        m_recentFiles = qMove(recentFiles);
        update();
    }
}

void PDFRecentFileManager::setPinned(const QString& fileName, bool pinned)
{
    load();

    if (pinned)
    {
        if (!m_pinnedFiles.contains(fileName))
        {
            m_recentFiles.removeAll(fileName);
            m_pinnedFiles.push_back(fileName);
            while (m_pinnedFiles.size() > MAXIMUM_PINNED_FILES)
            {
                m_pinnedFiles.pop_front();
            }
        }
    }
    else if (m_pinnedFiles.removeAll(fileName) > 0)
    {
        m_recentFiles.removeAll(fileName);
        m_recentFiles.push_front(fileName);
    }

    update();
    save();
}

bool PDFRecentFileManager::isPinned(const QString& fileName) const
{
    return m_pinnedFiles.contains(fileName);
}

void PDFRecentFileManager::removeFile(const QString& fileName)
{
    load();
    m_recentFiles.removeAll(fileName);
    m_pinnedFiles.removeAll(fileName);
    update();
    save();
}

void PDFRecentFileManager::setRecentFilesLimit(int recentFilesLimit)
{
    recentFilesLimit = qBound(getMinimumRecentFiles(), recentFilesLimit, getMaximumRecentFiles());

    if (m_recentFilesLimit != recentFilesLimit)
    {
        m_recentFilesLimit = recentFilesLimit;
        update();
        save();
    }
}

void PDFRecentFileManager::clearRecentFiles()
{
    m_recentFiles.clear();
    update();
    save();
}

void PDFRecentFileManager::load()
{
    QSettings settings = PDFRecentFileManagerHelper::createSettings();
    settings.beginGroup("RecentFiles");
    m_recentFilesLimit = qBound(getMinimumRecentFiles(), settings.value("MaximumRecentFilesCount", m_recentFilesLimit).toInt(), getMaximumRecentFiles());
    QStringList pinnedFiles = settings.value("PinnedFileList", QStringList()).toStringList();
    QStringList recentFiles = settings.value("RecentFileList", QStringList()).toStringList();
    settings.endGroup();

    pinnedFiles.removeDuplicates();
    pinnedFiles.removeAll(QString());
    recentFiles.removeDuplicates();
    recentFiles.removeAll(QString());
    for (const QString& fileName : std::as_const(pinnedFiles))
    {
        recentFiles.removeAll(fileName);
    }

    m_pinnedFiles = std::move(pinnedFiles);
    m_recentFiles = std::move(recentFiles);
    update();
}

void PDFRecentFileManager::save() const
{
    QSettings settings = PDFRecentFileManagerHelper::createSettings();
    settings.beginGroup("RecentFiles");
    settings.setValue("MaximumRecentFilesCount", m_recentFilesLimit);
    settings.setValue("RecentFileList", m_recentFiles);
    settings.setValue("PinnedFileList", m_pinnedFiles);
    settings.endGroup();
    settings.sync();
}

const std::array<QAction*, PDFRecentFileManager::ACTION_COUNT>& PDFRecentFileManager::getActions() const
{
    return m_actions;
}

QString PDFRecentFileManager::getActionText(int index, const QString& fileName, bool pinned)
{
    Q_UNUSED(pinned);

    const QFileInfo fileInfo(fileName);
    QString name = fileInfo.fileName();
    if (name.isEmpty())
    {
        name = fileName;
    }
    name.replace(QChar('&'), QStringLiteral("&&"));

    // Folder is shown in the second column of the menu (text after the tab),
    // shortened in the middle, the full path is in the tool tip
    QString folder = QDir::toNativeSeparators(fileInfo.absolutePath());
    constexpr int MAXIMUM_FOLDER_LENGTH = 48;
    if (folder.size() > MAXIMUM_FOLDER_LENGTH)
    {
        const int half = MAXIMUM_FOLDER_LENGTH / 2 - 1;
        folder = folder.left(half) + QStringLiteral("...") + folder.right(half);
    }
    folder.replace(QChar('&'), QStringLiteral("&&"));

    const QString mnemonic = index < 9 ? QString("&%1  ").arg(index + 1) : QString("    ");
    return mnemonic + name + QChar('\t') + folder;
}

void PDFRecentFileManager::update()
{
    while (m_recentFiles.size() > m_recentFilesLimit)
    {
        m_recentFiles.pop_back();
    }

    QStringList files = m_pinnedFiles;
    files << m_recentFiles;

    static const QIcon pinIcon = PDFRecentFileManagerHelper::createPinIcon();

    for (int i = 0; i < static_cast<int>(m_actions.size()); ++i)
    {
        QAction* recentFileAction = m_actions[i];
        if (i < files.size())
        {
            const bool pinned = i < m_pinnedFiles.size();
            recentFileAction->setData(files[i]);
            recentFileAction->setText(getActionText(i, files[i], pinned));
            recentFileAction->setToolTip(QDir::toNativeSeparators(files[i]));
            recentFileAction->setStatusTip(pinned ? tr("Pinned: %1 (right click to unpin)").arg(QDir::toNativeSeparators(files[i]))
                                                  : tr("%1 (right click to pin, open the folder or remove)").arg(QDir::toNativeSeparators(files[i])));
            recentFileAction->setIcon(pinned ? pinIcon : QIcon());
            recentFileAction->setVisible(true);
        }
        else
        {
            recentFileAction->setData(QVariant());
            recentFileAction->setText(tr("Recent file dummy &%1").arg(i + 1));
            recentFileAction->setIcon(QIcon());
            recentFileAction->setVisible(false);
        }
    }

    updateClearRecentFileAction();
}

void PDFRecentFileManager::updateClearRecentFileAction()
{
    if (m_clearRecentFileHistoryAction)
    {
        m_clearRecentFileHistoryAction->setEnabled(!m_recentFiles.isEmpty());
    }
}

void PDFRecentFileManager::onRecentFileActionTriggered()
{
    QAction* action = qobject_cast<QAction*>(sender());
    Q_ASSERT(action);

    QVariant data = action->data();
    if (data.typeId() == QMetaType::QString)
    {
        Q_EMIT fileOpenRequest(data.toString());
    }
}

void PDFRecentFileManager::installMenu(QMenu* menu)
{
    if (!menu)
    {
        return;
    }

    menu->setToolTipsVisible(true);
    menu->installEventFilter(this);
    connect(menu, &QMenu::aboutToShow, this, &PDFRecentFileManager::load);
}

bool PDFRecentFileManager::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::ContextMenu)
    {
        QMenu* menu = qobject_cast<QMenu*>(watched);
        QContextMenuEvent* contextMenuEvent = static_cast<QContextMenuEvent*>(event);
        QAction* action = menu ? menu->actionAt(contextMenuEvent->pos()) : nullptr;
        if (action && std::find(m_actions.cbegin(), m_actions.cend(), action) != m_actions.cend() && action->data().typeId() == QMetaType::QString)
        {
            const QString fileName = action->data().toString();
            if (showFileContextMenu(menu, fileName, contextMenuEvent->globalPos()))
            {
                menu->close();
                Q_EMIT fileOpenRequest(fileName);
            }
            return true;
        }
    }

    return BaseClass::eventFilter(watched, event);
}

bool PDFRecentFileManager::showFileContextMenu(QWidget* parent, const QString& fileName, const QPoint& globalPosition)
{
    const bool pinned = isPinned(fileName);

    QMenu contextMenu(parent);
    QAction* openAction = contextMenu.addAction(tr("Open"));
    QAction* pinAction = contextMenu.addAction(pinned ? tr("Unpin from the List") : tr("Pin to the List"));
    QAction* folderAction = contextMenu.addAction(tr("Open Containing Folder"));
    contextMenu.addSeparator();
    QAction* removeAction = contextMenu.addAction(tr("Remove from the List"));
    folderAction->setEnabled(QFileInfo(fileName).absoluteDir().exists());

    QAction* selectedAction = contextMenu.exec(globalPosition);
    if (selectedAction == pinAction)
    {
        setPinned(fileName, !pinned);
    }
    else if (selectedAction == folderAction)
    {
        const QString nativeFileName = QDir::toNativeSeparators(QFileInfo(fileName).absoluteFilePath());
#ifdef Q_OS_WIN
        if (!QFileInfo::exists(fileName) || !QProcess::startDetached(QStringLiteral("explorer.exe"), { QStringLiteral("/select,"), nativeFileName }))
#endif
        {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(fileName).absolutePath()));
        }
        Q_UNUSED(nativeFileName);
    }
    else if (selectedAction == removeAction)
    {
        removeFile(fileName);
    }

    return selectedAction && selectedAction == openAction;
}

QAction* PDFRecentFileManager::getClearRecentFileHistoryAction() const
{
    return m_clearRecentFileHistoryAction;
}

void PDFRecentFileManager::setClearRecentFileHistoryAction(QAction* newClearRecentFileHistoryAction)
{
    m_clearRecentFileHistoryAction = newClearRecentFileHistoryAction;
    updateClearRecentFileAction();
}

}   // namespace pdfviewer
