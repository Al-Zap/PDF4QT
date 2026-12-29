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
#include "pdfagentconnection.h"
#include "pdfeditormainwindow.h"
#include "pdfprogramcontroller.h"
#include "pdfdocumentcreator.h"
#include "pdfplansetwidget.h"
#include "pdfwidgetutils.h"

#include <QDir>
#include <QTimer>
#include <QPointer>
#include <QAction>
#include <QScreen>
#include <QMimeData>
#include <QMessageBox>
#include <QSettings>
#include <QFileInfo>
#include <QTabWidget>
#include <QTabBar>
#include <QToolButton>
#include <QToolBar>
#include <QHBoxLayout>
#include <QSignalBlocker>
#include <QCloseEvent>
#include <QDockWidget>
#include <QApplication>

#include <algorithm>

#include "pdfdbgheap.h"

namespace pdfviewer
{

PDFEditorTabWindow::PDFEditorTabWindow(QWidget* parent) :
    BaseClass(parent),
    m_tabWidget(new QTabWidget(this)),
    m_planSetDock(new QDockWidget(tr("Plan Set"), this)),
    m_planSetWidget(nullptr),
    m_agentController(nullptr)
{
    setObjectName("PDFEditorTabWindow");
    setAcceptDrops(true);
    setWindowTitle(QApplication::applicationDisplayName());

    m_tabWidget->setObjectName("editorTabWidget");
    m_tabWidget->setDocumentMode(true);
    m_tabWidget->setTabsClosable(true);
    m_tabWidget->setMovable(true);
    m_tabWidget->setElideMode(Qt::ElideMiddle);
    m_tabWidget->tabBar()->setExpanding(false);

    // The tabs of the documents are shown under the ribbon of each editor (see addEditor),
    // the tab bar of the tab widget above the ribbon is not shown.
    m_tabWidget->tabBar()->hide();
    setCentralWidget(m_tabWidget);

    QAction* newTabAction = new QAction(tr("New Tab"), this);
    newTabAction->setObjectName("actionNewTab");
    newTabAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_T));
    connect(newTabAction, &QAction::triggered, this, &PDFEditorTabWindow::onNewTabTriggered);
    addAction(newTabAction);

    QAction* nextTabAction = new QAction(tr("Next Tab"), this);
    nextTabAction->setObjectName("actionNextTab");
    nextTabAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Tab));
    connect(nextTabAction, &QAction::triggered, this, [this]() { selectNextTab(1); });
    addAction(nextTabAction);

    QAction* previousTabAction = new QAction(tr("Previous Tab"), this);
    previousTabAction->setObjectName("actionPreviousTab");
    previousTabAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Tab));
    connect(previousTabAction, &QAction::triggered, this, [this]() { selectNextTab(-1); });
    addAction(previousTabAction);

    connect(m_tabWidget, &QTabWidget::tabCloseRequested, this, &PDFEditorTabWindow::closeEditor);
    connect(m_tabWidget, &QTabWidget::currentChanged, this, [this](int index)
    {
        updateDocumentTabBars();
        updateWindowTitle();
        if (PDFEditorMainWindow* editor = getEditor(index))
        {
            editor->setFocus();
        }
    });

    // Several files handled as one plan set
    m_planSetWidget = new PDFPlanSetWidget(this, m_planSetDock);
    m_planSetWidget->setEstimatingEnabled(false); // the job is priced in PDF4QT Estimator
    m_planSetDock->setObjectName("planSetDock");
    m_planSetDock->setWidget(m_planSetWidget);
    m_planSetDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    addDockWidget(Qt::LeftDockWidgetArea, m_planSetDock);
    m_planSetDock->hide();
    connect(m_planSetDock, &QDockWidget::visibilityChanged, this, &PDFEditorTabWindow::updatePlanSetActions);
    connect(m_planSetWidget, &PDFPlanSetWidget::titleChanged, this, [this]()
    {
        QString title = tr("Plan Set");
        if (!m_planSetWidget->getPlanSet().isEmpty() || !m_planSetWidget->getPlanSet().getFileName().isEmpty())
        {
            title = tr("Plan Set - %1").arg(m_planSetWidget->getPlanSet().getDisplayName());
        }
        m_planSetDock->setWindowTitle(title);
    });

    readGeometry();
    addEditor();

    // AI agents (Grok Bot, Claude Desktop...) use the editor of the current tab
    m_agentController = new PDFAgentController(this);
    m_agentController->setEditorFunctions([this]()
    {
        std::vector<PDFEditorMainWindow*> editors;
        for (int i = 0; i < getEditorCount(); ++i)
        {
            editors.push_back(getEditor(i));
        }
        return editors;
    },
    [this]() { return getCurrentEditor(); },
    [this](const QString& fileName, std::function<void(PDFEditorMainWindow*)> onOpened) { openDocument(fileName, std::move(onOpened)); });
    m_agentController->applySettings(PDFAgentConnectionSettings::load(), nullptr);
}

PDFEditorTabWindow::~PDFEditorTabWindow()
{
    // No agent uses the editors, while they are destroyed
    delete m_agentController;
    m_agentController = nullptr;

    // The editors are destroyed before the window, each of them destroys
    // its program controller and its plugins.
    while (m_tabWidget->count() > 0)
    {
        QWidget* widget = m_tabWidget->widget(0);
        m_tabWidget->removeTab(0);
        delete widget;
    }
}

PDFEditorMainWindow* PDFEditorTabWindow::addEditor()
{
    PDFEditorMainWindow* editor = new PDFEditorMainWindow(m_tabWidget, true);
    editor->setOpenDocumentElsewhereHandler([this, editor](const QString& fileName) { return openDocumentElsewhere(editor, fileName); });
    editor->setFindDocumentElsewhereHandler([this, editor](const QString& fileName) -> PDFProgramController*
    {
        const int editorIndex = findEditor(fileName);
        PDFEditorMainWindow* otherEditor = editorIndex >= 0 ? getEditor(editorIndex) : nullptr;
        return otherEditor && otherEditor != editor ? otherEditor->getProgramController() : nullptr;
    });
    connect(editor->getProgramController(), &PDFProgramController::documentChanged, this, [this, editor]() { Q_EMIT documentChanged(editor); });

    // Plan set panel belongs to the window, the action of each tab shows it
    if (QAction* planSetAction = editor->getPlanSetAction())
    {
        planSetAction->setEnabled(true);
        planSetAction->setChecked(isPlanSetVisible());
        connect(planSetAction, &QAction::triggered, this, &PDFEditorTabWindow::setPlanSetVisible);
    }
    connect(editor, &QWidget::windowTitleChanged, this, [this, editor]() { updateTab(editor); });

    // The Close action closes the tab, the last tab stays without a document
    connect(editor->getProgramController(), &PDFProgramController::documentClosedByUser, this, [this, editor]()
    {
        const int index = m_tabWidget->indexOf(editor);
        if (index >= 0 && getEditorCount() > 1)
        {
            closeEditor(index);
        }
    });

    createDocumentTabBar(editor);

    const int index = m_tabWidget->addTab(editor, QString());
    updateTab(editor);
    m_tabWidget->setCurrentIndex(index);
    updateDocumentTabBars();
    return editor;
}

void PDFEditorTabWindow::createDocumentTabBar(PDFEditorMainWindow* editor)
{
    // The tabs of the documents are a toolbar of the editor on its own line just under
    // the ribbon (as in Kofax Power PDF), above the panels and the page. Each editor has
    // its own copy of the tabs, they are kept equal to the tabs of the tab widget.
    QToolBar* toolBar = new QToolBar(tr("Documents"), editor);
    toolBar->setObjectName("documentTabsToolBar");
    toolBar->setMovable(false);
    toolBar->setFloatable(false);
    toolBar->setContextMenuPolicy(Qt::PreventContextMenu);
    toolBar->toggleViewAction()->setVisible(false);
    toolBar->setContentsMargins(0, 0, 0, 0);
    toolBar->setStyleSheet(QStringLiteral("QToolBar#documentTabsToolBar { border: 0px; padding: 0px; spacing: 0px; }"));

    QWidget* container = new QWidget(toolBar);
    container->setObjectName("documentTabsContainer");
    QHBoxLayout* layout = new QHBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    QTabBar* tabBar = new QTabBar(container);
    tabBar->setObjectName("documentTabBar");
    tabBar->setDocumentMode(true);
    tabBar->setTabsClosable(true);
    tabBar->setMovable(true);
    tabBar->setElideMode(Qt::ElideMiddle);
    tabBar->setExpanding(false);
    tabBar->setUsesScrollButtons(true);
    tabBar->setFocusPolicy(Qt::NoFocus);
    tabBar->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    layout->addWidget(tabBar);

    QToolButton* newTabButton = new QToolButton(container);
    newTabButton->setObjectName("newTabButton");
    newTabButton->setText(QStringLiteral("+"));
    newTabButton->setAutoRaise(true);
    newTabButton->setFocusPolicy(Qt::NoFocus);
    newTabButton->setToolTip(tr("Open a document in a new tab (Ctrl+T)"));
    connect(newTabButton, &QToolButton::clicked, this, &PDFEditorTabWindow::onNewTabTriggered);
    layout->addWidget(newTabButton);
    layout->addStretch(1);

    toolBar->addWidget(container);

    // Own line under the ribbon (classic layout: under the toolbars); toolbars
    // added later (Overlay Revision) go to the next line
    const QList<QToolBar*> toolBars = editor->findChildren<QToolBar*>(QString(), Qt::FindDirectChildrenOnly);
    const bool hasTopToolBar = std::any_of(toolBars.cbegin(), toolBars.cend(), [editor](QToolBar* existingToolBar)
    {
        return !existingToolBar->isHidden() && editor->toolBarArea(existingToolBar) == Qt::TopToolBarArea;
    });
    if (hasTopToolBar)
    {
        editor->addToolBarBreak(Qt::TopToolBarArea);
    }
    editor->addToolBar(Qt::TopToolBarArea, toolBar);
    editor->addToolBarBreak(Qt::TopToolBarArea);

    connect(tabBar, &QTabBar::currentChanged, this, [this](int index)
    {
        if (index >= 0 && index < m_tabWidget->count())
        {
            m_tabWidget->setCurrentIndex(index);
        }
    });
    connect(tabBar, &QTabBar::tabCloseRequested, this, [this](int index)
    {
        // The tab bar can be destroyed together with its editor, so the tab is closed later
        QMetaObject::invokeMethod(this, [this, index]() { closeEditor(index); }, Qt::QueuedConnection);
    });
    connect(tabBar, &QTabBar::tabMoved, this, [this](int from, int to)
    {
        m_tabWidget->tabBar()->moveTab(from, to);
        updateDocumentTabBars();
    });
}

QTabBar* PDFEditorTabWindow::getDocumentTabBar(const PDFEditorMainWindow* editor)
{
    return editor ? editor->findChild<QTabBar*>("documentTabBar") : nullptr;
}

void PDFEditorTabWindow::updateDocumentTabBars()
{
    const int count = m_tabWidget->count();
    const int currentIndex = m_tabWidget->currentIndex();

    for (int i = 0; i < count; ++i)
    {
        QTabBar* tabBar = getDocumentTabBar(getEditor(i));
        if (!tabBar)
        {
            continue;
        }

        QSignalBlocker blocker(tabBar);
        while (tabBar->count() > count)
        {
            tabBar->removeTab(tabBar->count() - 1);
        }
        while (tabBar->count() < count)
        {
            tabBar->addTab(QString());
        }

        for (int j = 0; j < count; ++j)
        {
            if (tabBar->tabText(j) != m_tabWidget->tabText(j))
            {
                tabBar->setTabText(j, m_tabWidget->tabText(j));
            }
            if (tabBar->tabToolTip(j) != m_tabWidget->tabToolTip(j))
            {
                tabBar->setTabToolTip(j, m_tabWidget->tabToolTip(j));
            }
        }

        if (tabBar->currentIndex() != currentIndex)
        {
            tabBar->setCurrentIndex(currentIndex);
        }
    }
}

PDFEditorMainWindow* PDFEditorTabWindow::getCurrentEditor() const
{
    return getEditor(m_tabWidget->currentIndex());
}

PDFEditorMainWindow* PDFEditorTabWindow::getEditor(int index) const
{
    return qobject_cast<PDFEditorMainWindow*>(m_tabWidget->widget(index));
}

int PDFEditorTabWindow::getEditorCount() const
{
    return m_tabWidget->count();
}

void PDFEditorTabWindow::openDocument(const QString& fileName)
{
    openDocumentInTab(fileName);
}

PDFEditorMainWindow* PDFEditorTabWindow::openDocumentInTab(const QString& fileName)
{
    if (QFileInfo(fileName).suffix().compare(pdf::PDFPlanSet::getFileSuffix(), Qt::CaseInsensitive) == 0)
    {
        openPlanSet(fileName);
        return nullptr;
    }

    const int index = findEditor(fileName);
    if (index >= 0)
    {
        m_tabWidget->setCurrentIndex(index);
        reloadChangedFile(getEditor(index));
        return getEditor(index);
    }

    PDFEditorMainWindow* editor = getCurrentEditor();
    if (!editor || editor->getProgramController()->getDocument() || !editor->getProgramController()->canClose())
    {
        editor = addEditor();
    }

    editor->getProgramController()->openDocument(fileName);
    return editor;
}

void PDFEditorTabWindow::openDocument(const QString& fileName, std::function<void(PDFEditorMainWindow*)> onOpened)
{
    PDFEditorMainWindow* openEditor = findEditorOfFile(fileName);
    if (openEditor && !openEditor->getProgramController()->isFileChangedOnDisk())
    {
        PDFEditorMainWindow* editor = openEditor;
        m_tabWidget->setCurrentIndex(m_tabWidget->indexOf(editor));
        if (onOpened)
        {
            onOpened(editor);
        }
        return;
    }

    PDFEditorMainWindow* editor = openDocumentInTab(fileName);
    if (!editor || !onOpened)
    {
        return;
    }

    if (findEditorOfFile(fileName) == editor)
    {
        // Document was opened synchronously
        onOpened(editor);
        return;
    }

    // Document is read in the background, the function is called, when it is set
    std::shared_ptr<QMetaObject::Connection> connection = std::make_shared<QMetaObject::Connection>();
    QPointer<PDFEditorMainWindow> editorPointer(editor);
    *connection = connect(editor->getProgramController(), &PDFProgramController::documentChanged, this, [this, connection, editorPointer, fileName, onOpened]()
    {
        QObject::disconnect(*connection);

        // The function is not called inside of the change of the document
        QTimer::singleShot(0, this, [this, editorPointer, fileName, onOpened]()
        {
            if (editorPointer && findEditorOfFile(fileName) == editorPointer)
            {
                onOpened(editorPointer);
            }
        });
    });
}

PDFEditorMainWindow* PDFEditorTabWindow::findEditorOfFile(const QString& fileName) const
{
    const int index = findEditor(fileName);
    PDFEditorMainWindow* editor = getEditor(index);
    if (editor && editor->getProgramController()->getDocument())
    {
        return editor;
    }

    return nullptr;
}

void PDFEditorTabWindow::setPlanSetVisible(bool visible)
{
    m_planSetDock->setVisible(visible);
    if (visible)
    {
        m_planSetDock->raise();
    }
    updatePlanSetActions();
}

bool PDFEditorTabWindow::isPlanSetVisible() const
{
    return m_planSetDock->isVisible() || (!isVisible() && !m_planSetDock->isHidden());
}

bool PDFEditorTabWindow::openPlanSet(const QString& fileName)
{
    if (!m_planSetWidget->askToSaveChanges())
    {
        return false;
    }

    setPlanSetVisible(true);
    return m_planSetWidget->openPlanSet(fileName);
}

void PDFEditorTabWindow::updatePlanSetActions()
{
    const bool visible = isPlanSetVisible();
    for (int i = 0; i < getEditorCount(); ++i)
    {
        if (QAction* planSetAction = getEditor(i)->getPlanSetAction())
        {
            QSignalBlocker blocker(planSetAction);
            planSetAction->setChecked(visible);
        }
    }
}

bool PDFEditorTabWindow::closeEditor(int index)
{
    PDFEditorMainWindow* editor = getEditor(index);
    if (!editor)
    {
        return true;
    }

    // The closed tab is shown, because it can ask for saving of its document. Then the
    // user returns to the tab, in which he works (when it is not the closed one).
    QPointer<PDFEditorMainWindow> previousEditor = getCurrentEditor();
    auto showPreviousEditor = [this, editor, &previousEditor]()
    {
        const int previousIndex = previousEditor && previousEditor != editor ? m_tabWidget->indexOf(previousEditor) : -1;
        if (previousIndex >= 0)
        {
            m_tabWidget->setCurrentIndex(previousIndex);
        }
    };

    m_tabWidget->setCurrentIndex(index);

    if (getEditorCount() == 1)
    {
        // The window keeps one tab, only the document is closed
        PDFProgramController* programController = editor->getProgramController();
        if (!programController->canClose() || !programController->askForSaveDocumentBeforeClose())
        {
            return false;
        }

        programController->closeDocument();
        return true;
    }

    if (!editor->close())
    {
        showPreviousEditor();
        return false;
    }

    showPreviousEditor();
    m_tabWidget->removeTab(m_tabWidget->indexOf(editor));
    updateDocumentTabBars();

    // The closing can be requested by the editor itself (Close action)
    editor->deleteLater();
    Q_EMIT documentChanged(nullptr);
    return true;
}

QString PDFEditorTabWindow::getTabText(const PDFEditorMainWindow* editor)
{
    PDFProgramController* programController = editor->getProgramController();
    const QString fileName = programController->getOriginalFileName();

    if (fileName.isEmpty() || (!programController->getDocument() && programController->canClose()))
    {
        return tr("New Tab");
    }

    QString text = pdf::PDFWidgetUtils::getMenuText(QFileInfo(fileName).fileName());
    if (programController->isDocumentModified())
    {
        text += QStringLiteral("*");
    }
    return text;
}

void PDFEditorTabWindow::closeEvent(QCloseEvent* event)
{
    if (!m_planSetWidget->askToSaveChanges())
    {
        event->ignore();
        return;
    }

    writeGeometry();

    bool isFactorySettingsBeingRestored = false;

    // Each tab asks for saving of its document, the current tab first
    while (getEditorCount() > 0)
    {
        const int index = m_tabWidget->currentIndex();
        PDFEditorMainWindow* editor = getEditor(index);
        isFactorySettingsBeingRestored = isFactorySettingsBeingRestored || editor->getProgramController()->isFactorySettingsBeingRestored();

        if (!editor->close())
        {
            for (int i = 0; i < getEditorCount(); ++i)
            {
                getEditor(i)->getProgramController()->setWindowStateWritten(true);
            }
            event->ignore();
            return;
        }

        m_tabWidget->removeTab(index);
        delete editor;
        updateDocumentTabBars();

        // The panels are arranged after the next start as in the current tab
        for (int i = 0; i < getEditorCount(); ++i)
        {
            getEditor(i)->getProgramController()->setWindowStateWritten(false);
        }
    }

    if (isFactorySettingsBeingRestored)
    {
        // The other tabs could have written their settings again
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
        settings.clear();
    }

    event->accept();
}

void PDFEditorTabWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls())
    {
        event->setDropAction(Qt::LinkAction);
        event->accept();
    }
}

void PDFEditorTabWindow::dragMoveEvent(QDragMoveEvent* event)
{
    if (event->mimeData()->hasUrls())
    {
        event->setDropAction(Qt::LinkAction);
        event->accept();
    }
}

void PDFEditorTabWindow::dropEvent(QDropEvent* event)
{
    if (event->mimeData()->hasUrls())
    {
        const QList<QUrl> urls = event->mimeData()->urls();
        QStringList convertibleFiles;
        for (const QUrl& url : urls)
        {
            if (!url.isLocalFile())
            {
                continue;
            }

            if (pdf::PDFDocumentCreator::isConvertibleFile(url.toLocalFile()))
            {
                convertibleFiles << url.toLocalFile();
            }
            else
            {
                openDocument(url.toLocalFile());
            }
        }

        // Images and Office files dropped together become one new PDF document. The dialog
        // is shown after the drop, so the source of the drag is not blocked by it.
        if (!convertibleFiles.isEmpty())
        {
            if (PDFEditorMainWindow* editor = getCurrentEditor())
            {
                QPointer<PDFProgramController> programController(editor->getProgramController());
                QTimer::singleShot(0, this, [programController, convertibleFiles]() { if (programController) { programController->createDocumentFromFiles(convertibleFiles); } });
            }
        }
        event->acceptProposedAction();
    }
}

bool PDFEditorTabWindow::openDocumentElsewhere(PDFEditorMainWindow* editor, const QString& fileName)
{
    if (QFileInfo(fileName).suffix().compare(pdf::PDFPlanSet::getFileSuffix(), Qt::CaseInsensitive) == 0)
    {
        openPlanSet(fileName);
        return true;
    }

    const int index = findEditor(fileName);
    if (index >= 0 && getEditor(index) != editor)
    {
        // The document is already opened in another tab
        m_tabWidget->setCurrentIndex(index);
        reloadChangedFile(getEditor(index));
        return true;
    }

    PDFProgramController* programController = editor->getProgramController();
    if (index >= 0 || (!programController->getDocument() && programController->canClose()))
    {
        // The document of the tab is opened again, or the tab is empty
        return false;
    }

    PDFEditorMainWindow* newEditor = addEditor();
    newEditor->getProgramController()->openDocument(fileName);
    return true;
}

void PDFEditorTabWindow::reloadChangedFile(PDFEditorMainWindow* editor)
{
    PDFProgramController* programController = editor->getProgramController();
    if (!programController->canClose() || !programController->isFileChangedOnDisk())
    {
        return;
    }

    const QString fileName = programController->getOriginalFileName();
    if (programController->isDocumentModified())
    {
        const QString message = tr("The file '%1' was changed since it was opened, but its tab has unsaved changes. Do you want to discard the unsaved changes and show the new file?").arg(QFileInfo(fileName).fileName());
        if (QMessageBox::question(this, tr("File Changed"), message, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        {
            return;
        }
        programController->discardChanges();
    }

    programController->openDocument(fileName);
}

int PDFEditorTabWindow::findEditor(const QString& fileName) const
{
    if (fileName.isEmpty())
    {
        return -1;
    }

    for (int i = 0; i < getEditorCount(); ++i)
    {
        PDFProgramController* programController = getEditor(i)->getProgramController();
        const bool hasDocument = programController->getDocument() || !programController->canClose();
        if (hasDocument && PDFProgramController::isSameFile(programController->getOriginalFileName(), fileName))
        {
            return i;
        }
    }

    return -1;
}

void PDFEditorTabWindow::updateTab(PDFEditorMainWindow* editor)
{
    const int index = m_tabWidget->indexOf(editor);
    if (index < 0)
    {
        return;
    }

    m_tabWidget->setTabText(index, getTabText(editor));

    const QString fileName = editor->getProgramController()->getOriginalFileName();
    m_tabWidget->setTabToolTip(index, editor->getProgramController()->getDocument() ? QDir::toNativeSeparators(fileName) : QString());
    updateDocumentTabBars();

    if (index == m_tabWidget->currentIndex())
    {
        updateWindowTitle();
    }
}

void PDFEditorTabWindow::updateWindowTitle()
{
    if (PDFEditorMainWindow* editor = getCurrentEditor())
    {
        setWindowTitle(editor->windowTitle());
    }
    else
    {
        setWindowTitle(QApplication::applicationDisplayName());
    }
}

void PDFEditorTabWindow::onNewTabTriggered()
{
    // The open dialog of the current editor opens the document in a new tab,
    // if the current tab already shows a document
    if (PDFEditorMainWindow* editor = getCurrentEditor())
    {
        if (QAction* openAction = editor->findChild<QAction*>("actionOpen"))
        {
            openAction->trigger();
        }
    }
}

void PDFEditorTabWindow::selectNextTab(int step)
{
    const int count = getEditorCount();
    if (count > 1)
    {
        m_tabWidget->setCurrentIndex((m_tabWidget->currentIndex() + step + count) % count);
    }
}

void PDFEditorTabWindow::readGeometry()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    QByteArray geometry = settings.value("geometry", QByteArray()).toByteArray();
    if (geometry.isEmpty() || !restoreGeometry(geometry))
    {
        // First start: plan sheets and the ribbon get the whole screen. The size of the window,
        // which is not maximized, is a large part of the screen.
        const QRect availableGeometry = QApplication::primaryScreen()->availableGeometry();
        QRect windowRect(0, 0, availableGeometry.width() * 4 / 5, availableGeometry.height() * 4 / 5);
        windowRect = windowRect.translated(availableGeometry.center() - windowRect.center());
        setGeometry(windowRect);
        setWindowState(windowState() | Qt::WindowMaximized);
    }
}

void PDFEditorTabWindow::writeGeometry()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.setValue("geometry", saveGeometry());
}

}   // namespace pdfviewer
