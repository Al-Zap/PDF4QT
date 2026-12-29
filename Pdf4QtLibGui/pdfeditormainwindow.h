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

#ifndef PDFEDITORMAINWINDOW_H
#define PDFEDITORMAINWINDOW_H

#include "pdfglobal.h"
#include "pdfviewerglobal.h"
#include "pdfcatalog.h"
#include "pdfrenderer.h"
#include "pdfprogress.h"
#include "pdfdocument.h"
#include "pdfviewersettings.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentpropertiesdialog.h"
#include "pdfwidgettool.h"
#include "pdfrecentfilemanager.h"
#include "pdftexttospeech.h"
#include "pdfannotation.h"
#include "pdfform.h"
#include "pdfundoredomanager.h"
#include "pdfplugin.h"
#include "pdfprogramcontroller.h"
#include "pdfwintaskbarprogress.h"
#include "pdfribbon.h"
#include "pdfworkspace.h"

#include <QFuture>
#include <QHash>
#include <QTreeView>
#include <QMainWindow>
#include <QFutureWatcher>
#include <QLabel>
#include <QProgressBar>
#include <QPointer>

#include <map>
#include <functional>

class QLabel;
class QSplitter;
class QSpinBox;
class QSettings;
class QDoubleSpinBox;
class QToolButton;
class QSlider;

namespace Ui
{
class PDFEditorMainWindow;
}

namespace pdf
{
class PDFAction;
class PDFWidget;
class PDFDocument;
class PDFOptionalContentTreeItemModel;
}

namespace pdfviewer
{
class PDFSidebarWidget;
class PDFAdvancedFindWidget;
class PDFSplitViewWidget;
class PDFRevisionOverlayWidget;
class PDFStartPageWidget;
class PDFMarkupsListWidget;
class PDFCadInterface;
class PDFMarkupLayersController;
class PDFMarkupLegendController;
class PDFLinkedWorkbookController;
class PDFToolChestWidget;
class PDFTakeoffItemsWidget;
class PDFAssistantWidget;
class PDFUpdateNotifier;

class PDF4QTLIBGUILIBSHARED_EXPORT PDFEditorMainWindow : public QMainWindow, public IMainWindow
{
    Q_OBJECT

public:
    /// Creates the main window of the editor. An embedded main window is
    /// a page of a window with several documents in tabs (PDFEditorTabWindow),
    /// it is not a top level window and it does not keep the window geometry.
    /// \param parent Parent widget
    /// \param isEmbedded Is the main window a tab of another window?
    explicit PDFEditorMainWindow(QWidget* parent = nullptr, bool isEmbedded = false);
    virtual ~PDFEditorMainWindow() override;

    virtual void closeEvent(QCloseEvent* event) override;
    virtual void showEvent(QShowEvent* event) override;

    PDFProgramController* getProgramController() const { return m_programController; }
    PDFAssistantWidget* getAssistantWidget() const { return m_assistantWidget; }

    virtual void updateUI(bool fullUpdate) override;
    virtual QMenu* addToolMenu(QString name, pdf::PDFPlugin::PluginMenuLocation location) override;
    virtual void setStatusBarMessage(QString message, int time) override;
    virtual void setDocument(const pdf::PDFModifiedDocument& document) override;
    virtual void adjustToolbar(QToolBar* toolbar) override final;
    virtual pdf::PDFTextSelection getSelectedText() const override;
    virtual QMenu* addPluginUserInterface(pdf::PDFPlugin* plugin,
                                          const QString& pluginName,
                                          const std::vector<QAction*>& toolbarActions,
                                          bool& toolbarActionsPlaced) override;
    virtual bool openDocumentElsewhere(const QString& fileName) override;
    virtual PDFProgramController* findDocumentElsewhere(const QString& fileName) const override;

    /// Sets the handler of the documents opened by the user (see IMainWindow::openDocumentElsewhere),
    /// the window with the tabs opens them in other tabs.
    void setOpenDocumentElsewhereHandler(std::function<bool(const QString&)> handler) { m_openDocumentElsewhereHandler = std::move(handler); }

    /// Sets the search of the documents opened in the other tabs (see IMainWindow::findDocumentElsewhere)
    void setFindDocumentElsewhereHandler(std::function<PDFProgramController*(const QString&)> handler) { m_findDocumentElsewhereHandler = std::move(handler); }

    /// Shows or hides the second pane of the split view
    void setSplitViewVisible(bool visible);

    /// Returns the second pane of the split view, or nullptr, if the split view is not shown
    PDFSplitViewWidget* getSplitViewWidget() const { return m_splitViewWidget; }

    QAction* getSplitViewAction() const { return m_splitViewAction; }

    /// Turns the live overlay of another revision on or off. When it is turned on
    /// for the first time, the user chooses the file of the old revision.
    void setRevisionOverlayVisible(bool visible);

    /// Returns the bar of the revision overlay, or nullptr, if it has not been created yet
    PDFRevisionOverlayWidget* getRevisionOverlayWidget() const { return m_revisionOverlayWidget; }

    QAction* getRevisionOverlayAction() const { return m_revisionOverlayAction; }
    /// Action, which shows the panel of the plan set (several files as one set). It is
    /// enabled by the window with the tabs, which owns the panel.
    QAction* getPlanSetAction() const { return m_planSetAction; }

    /// Returns the ribbon, on which the features place their actions (see
    /// PDFRibbon::getGroup). Returns nullptr, if the classic layout is used.
    PDFRibbon* getRibbon() const { return m_ribbon; }

    /// Returns the quick access toolbar, shortcuts and profiles of the window,
    /// or nullptr, if the classic layout is used
    PDFWorkspaceController* getWorkspaceController() const { return m_workspaceController; }
    PDFCadInterface* getCadInterface() const { return m_cadInterface; }
    PDFActionManager* getActionManager() const { return m_actionManager; }

    /// Returns true, if the classic layout (all toolbars and menus of PDF4QT)
    /// is used instead of the ribbon. The setting takes effect after
    /// the application is restarted.
    static bool isClassicLayoutEnabled();

    /// Enables or disables the classic layout (takes effect after restart)
    static void setClassicLayoutEnabled(bool enabled);

protected:
    virtual void dragEnterEvent(QDragEnterEvent* event) override;
    virtual void dragMoveEvent(QDragMoveEvent* event) override;
    virtual void dropEvent(QDropEvent* event) override;

private:
    void onSidebarVisibilityRequested();
    void onActionQuitTriggered();

    void onPageNumberSpinboxEditingFinished();
    void onPageZoomSpinboxEditingFinished();

    void onProgressStarted(pdf::ProgressStartupInfo info);
    void onProgressStep(int percentage);
    void onProgressFinished();

    void updateDeveloperMenu();

    void createClassicToolbar(QToolButton* insertStickyNoteButton);
    void createStartPage();
    void createRibbon();
    void createHomeTab();
    void createRibbonStatusBar();
    void createToolChest();
    void updateToolChestActions();
    void createTakeoffItems();
    void updateTakeoffMeasureActions();
    void onTypicalMultipliersTriggered();
    void onOpenInEstimatorTriggered();
    void finishRibbon();
    void createWorkspace();
    void setRibbonShortcuts();
    void onNavigationCollapsedChanged(bool collapsed);
    void onCommentsListTriggered();
    void onDrawingLayersTriggered();
    void onZoomSliderValueChanged(int value);
    void updateZoomSlider();
    void updateSelectToolAction();
    void onSelectToolTriggered();
    void onActiveToolChanged();
    void makeTabsOfStackedPanels();
    void onClassicLayoutToggled(bool checked);

    QIcon createStickyNoteIcon(QString key) const;

    Ui::PDFEditorMainWindow* ui;
    PDFActionManager* m_actionManager;
    PDFProgramController* m_programController;

    PDFSidebarWidget* m_sidebarWidget;
    QDockWidget* m_sidebarDockWidget;
    PDFAdvancedFindWidget* m_advancedFindWidget;
    QDockWidget* m_advancedFindDockWidget;
    PDFMarkupsListWidget* m_markupsListWidget = nullptr;
    PDFMarkupLayersController* m_markupLayersController = nullptr;
    PDFWorkspaceController* m_workspaceController = nullptr;
    PDFCadInterface* m_cadInterface = nullptr;
    PDFMarkupLegendController* m_markupLegendController = nullptr;
    PDFLinkedWorkbookController* m_linkedWorkbookController = nullptr;
    QDockWidget* m_markupsListDockWidget = nullptr;
    QAction* m_markupsListAction = nullptr;
    PDFAssistantWidget* m_assistantWidget = nullptr;
    QDockWidget* m_assistantDockWidget = nullptr;
    QAction* m_assistantAction = nullptr;
    QAction* m_agentConnectionAction = nullptr;
    PDFToolChestWidget* m_toolChestWidget = nullptr;
    QDockWidget* m_toolChestDockWidget = nullptr;
    QAction* m_toolChestAction = nullptr;
    QAction* m_addToToolChestAction = nullptr;
    PDFTakeoffItemsWidget* m_takeoffItemsWidget = nullptr;
    QDockWidget* m_takeoffItemsDockWidget = nullptr;
    QAction* m_takeoffItemsAction = nullptr;
    QAction* m_typicalMultipliersAction = nullptr;
    QAction* m_openInEstimatorAction = nullptr;
    std::vector<QPointer<QAction>> m_takeoffLengthActions;    ///< Tools drawing the length items, the first one is the default
    std::vector<QPointer<QAction>> m_takeoffAreaActions;      ///< Tools drawing the area items, the first one is the default
    QAction* m_customStampsAction = nullptr;
    QMenu* m_stampMenu = nullptr;
    QList<QAction*> m_customStampActions;
    QSpinBox* m_pageNumberSpinBox;
    QLabel* m_pageNumberLabel;
    QDoubleSpinBox* m_pageZoomSpinBox;
    bool m_isLoadingUI;
    pdf::PDFProgress* m_progress;
    PDFWinTaskBarProgress* m_progressTaskbarIndicator;

    QProgressBar* m_progressBarOnStatusBar;
    QLabel* m_progressBarLeftLabelOnStatusBar;
    bool m_isChangingProgressStep;
    bool m_isBackgroundProgress = false;

    bool m_isClassicLayout;
    PDFRibbon* m_ribbon;
    PDFRibbonGroup* m_developerGroup;
    QSlider* m_zoomSlider;
    QAction* m_panToolAction = nullptr; ///< Pan: the mouse moves only the sheet (pdf::PDFPanTool)
    QAction* m_selectToolAction = nullptr; ///< Select: the state without a tool
    QString m_toolHelpMessage; ///< Help of the active tool displayed in the status bar
    QAction* m_measureShortcutAction;
    QAction* m_navigationPaneAction;
    QAction* m_commentsListAction = nullptr;
    QAction* m_drawingLayersAction = nullptr;
    QHash<QString, QAction*> m_pluginActions; ///< Commands of the plugins by their names, for the Home tab
    QAction* m_compareDocumentsAction = nullptr;
    QAction* m_exportToExcelAction = nullptr;
    QAction* m_exportToPowerPointAction = nullptr;
    QAction* m_replaceSheetsAction = nullptr;
    QAction* m_revisionChangesAction = nullptr;
    QAction* m_sheetLinksAction = nullptr;
    QAction* m_removeSheetLinksAction = nullptr;
    QAction* m_checkForUpdatesAction = nullptr;
    PDFUpdateNotifier* m_updateNotifier = nullptr;
    QAction* m_nameSheetsAction = nullptr;
    QAction* m_stitchSheetsAction = nullptr;
    QAction* m_writeBackToSheetsAction = nullptr;
    QAction* m_collapseRibbonAction;
    QAction* m_splitViewAction = nullptr;
    QAction* m_planSetAction = nullptr;
    QAction* m_createDocumentAction = nullptr;
    QSplitter* m_splitter = nullptr;
    PDFSplitViewWidget* m_splitViewWidget = nullptr;
    QAction* m_revisionOverlayAction = nullptr;
    QToolBar* m_revisionOverlayToolBar = nullptr;
    PDFRevisionOverlayWidget* m_revisionOverlayWidget = nullptr;
    PDFStartPageWidget* m_startPageWidget = nullptr;
    std::function<bool(const QString&)> m_openDocumentElsewhereHandler;
    std::function<PDFProgramController*(const QString&)> m_findDocumentElsewhereHandler;

    QPointer<QAction> m_lastMeasureAction;
    int m_sidebarWidth;
};

}   // namespace pdfviewer

#endif // PDFEDITORMAINWINDOW_H
