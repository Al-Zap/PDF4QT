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
#include "pdfagentconnection.h"
#include "ui_pdfeditormainwindow.h"

#include "pdfaboutdialog.h"
#include "pdfupdatechecker.h"
#include "pdfdocumentcreator.h"
#include "pdfsidebarwidget.h"
#include "pdfpageorganizerui.h"

#include <QTimer>
#include <QPointer>
#include "pdfmarkupslistwidget.h"
#include "pdfmarkuplayerscontroller.h"
#include "pdfmarkuplegendcontroller.h"
#include "pdflinkedworkbookdialog.h"
#include "pdftoolchestwidget.h"
#include "pdftakeoffitemswidget.h"
#include "pdftypicalmultipliersdialog.h"
#include "pdfassistantwidget.h"
#include "pdfplacemarkuptool.h"
#include "pdfwidgetannotation.h"
#include "pdfadvancedfindwidget.h"
#include "pdfviewersettingsdialog.h"
#include "pdfdocumentpropertiesdialog.h"
#include "pdfrendertoimagesdialog.h"

#include "pdfdocumentreader.h"
#include "pdfvisitor.h"
#include "pdfstreamfilters.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfrenderingerrorswidget.h"
#include "pdffont.h"
#include "pdfitemmodels.h"
#include "pdfutils.h"
#include "pdfsendmail.h"
#include "pdfexecutionpolicy.h"
#include "pdfwidgetutils.h"
#include "pdfdocumentwriter.h"
#include "pdfsignaturehandler.h"
#include "pdfadvancedtools.h"
#include "pdfwidgetutils.h"
#include "pdfactioncombobox.h"
#include "pdfcadinterface.h"
#include "pdfsplitviewwidget.h"
#include "pdfstartpagewidget.h"
#include "pdfrevisionoverlaywidget.h"
#include "pdfestimatorwindow.h"

#include <QPainter>
#include <QFileDialog>
#include <QMessageBox>
#include <QCloseEvent>
#include <QApplication>
#include <QStandardPaths>
#include <QDockWidget>
#include <QMenu>
#include <QMenuBar>
#include <QTreeView>
#include <QLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QSpinBox>
#include <QLabel>
#include <QDoubleSpinBox>
#include <QDesktopServices>
#include <QFileDialog>
#include <QLockFile>
#include <QtPrintSupport/QPrinter>
#include <QtPrintSupport/QPrintDialog>
#include <QtConcurrent/QtConcurrent>
#include <QToolButton>
#include <QActionGroup>
#include <QSettings>
#include <QMenuBar>

#include <QSlider>
#include <QStatusBar>
#include <QSplitter>
#include <QShortcut>
#include <QToolBar>

#include <algorithm>
#include <cmath>

#include "pdfdbgheap.h"

#ifdef Q_OS_WIN
#include "Windows.h"
#endif

namespace pdfviewer
{

/// Helper functions of the ribbon layout of the main window
class PDFEditorMainWindowHelper
{
public:
    PDFEditorMainWindowHelper() = delete;

    static constexpr int ZOOM_SLIDER_STEPS = 1000;

    static QIcon getIcon(const QString& name)
    {
        return QIcon(QString(":/resources/%1.svg").arg(name));
    }

    /// Returns the icon converted for the dark theme, if it is active. It is used
    /// for the buttons without actions (icons of the actions are converted with the actions).
    static QIcon getThemedIcon(const QString& name)
    {
        QIcon icon = getIcon(name);
        if (pdf::PDFWidgetUtils::isDarkTheme())
        {
            icon = pdf::PDFWidgetUtils::convertIconForDarkTheme(icon, QSize(32, 32), qGuiApp->devicePixelRatio());
        }
        return icon;
    }

    /// Connects a checkable action of the ribbon with its panel. The action follows
    /// a panel closed by its close button, but not a panel hidden together with its
    /// window: the editor of a tab, which is not the current one, is hidden, and its
    /// panels must be there again, when the user returns to the tab.
    static void connectPanelAction(QAction* action, QDockWidget* panel)
    {
        QObject::connect(action, &QAction::toggled, panel, &QDockWidget::setVisible);
        QObject::connect(panel->toggleViewAction(), &QAction::toggled, action, [action, panel](bool checked)
        {
            if (checked || panel->isHidden())
            {
                action->setChecked(checked);
            }
        });
    }

    /// Sets the icon of the action, if the action has no icon
    static void setActionIcon(QAction* action, const QString& name)
    {
        if (action && action->icon().isNull())
        {
            action->setIcon(getIcon(name));
        }
    }

    static void replaceActionIcon(QAction* action, const QString& name)
    {
        if (action)
        {
            action->setIcon(getIcon(name));
        }
    }

    static QAction* findAction(const std::vector<QAction*>& actions, const char* objectName)
    {
        for (QAction* action : actions)
        {
            if (action && action->objectName() == QLatin1String(objectName))
            {
                return action;
            }
        }

        return nullptr;
    }

    /// Places the actions with given names into the group as large and small buttons,
    /// placed actions are removed from the list of the actions.
    static void placeActions(PDFRibbonGroup* group,
                             std::vector<QAction*>& actions,
                             const QStringList& largeNames,
                             const QStringList& smallNames,
                             const QHash<QString, QString>& texts = QHash<QString, QString>())
    {
        auto takeAction = [&actions](const QString& name) -> QAction*
        {
            auto it = std::find_if(actions.begin(), actions.end(), [&name](QAction* action) { return action && action->objectName() == name; });
            if (it == actions.end())
            {
                return nullptr;
            }

            QAction* action = *it;
            actions.erase(it);
            return action;
        };

        for (const QString& name : largeNames)
        {
            group->addLargeAction(takeAction(name), texts.value(name));
        }

        group->breakColumn();
        for (const QString& name : smallNames)
        {
            QAction* action = takeAction(name);
            setActionIcon(action, QStringLiteral("placeholder"));
            group->addSmallAction(action, texts.value(name));
        }
    }

    /// Places all actions, which were not placed yet (except the actions with the names
    /// in \p keptNames): a few actions as large buttons, more actions as a drop down list.
    static void placeRemainingActions(PDFRibbonGroup* group,
                                      std::vector<QAction*>& actions,
                                      const QString& menuText,
                                      const QIcon& menuIcon,
                                      const QStringList& keptNames = QStringList())
    {
        QList<QAction*> remainingActions;
        std::vector<QAction*> keptActions;

        for (QAction* action : actions)
        {
            if (action && keptNames.contains(action->objectName()))
            {
                keptActions.push_back(action);
            }
            else if (action || (!remainingActions.isEmpty() && remainingActions.back()))
            {
                // Separators are kept, but not the leading and doubled ones
                remainingActions.push_back(action);
            }
        }

        while (!remainingActions.isEmpty() && !remainingActions.back())
        {
            remainingActions.pop_back();
        }

        actions = std::move(keptActions);

        const auto actionCount = std::count_if(remainingActions.cbegin(), remainingActions.cend(), [](QAction* action) { return action != nullptr; });
        if (actionCount == 0)
        {
            return;
        }

        if (actionCount <= 3)
        {
            for (QAction* action : remainingActions)
            {
                group->addLargeAction(action);
            }
        }
        else if (actionCount <= 6)
        {
            group->breakColumn();
            for (QAction* action : remainingActions)
            {
                setActionIcon(action, QStringLiteral("placeholder"));
                group->addSmallAction(action);
            }
        }
        else
        {
            group->addMenu(PDFRibbonButton::Size::Large, menuText, menuIcon, remainingActions);
        }
    }

    static QToolButton* createStatusBarButton(QAction* action, QWidget* parent)
    {
        QToolButton* button = new QToolButton(parent);
        const int iconSize = pdf::PDFWidgetUtils::scaleDPI_x(parent, 18);
        button->setDefaultAction(action);
        button->setAutoRaise(true);
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        button->setIconSize(QSize(iconSize, iconSize));
        button->setFocusPolicy(Qt::NoFocus);
        return button;
    }

    static QFrame* createStatusBarSeparator(QWidget* parent)
    {
        QFrame* separator = new QFrame(parent);
        separator->setProperty("statusBarSeparator", true);
        separator->setFrameShape(QFrame::NoFrame);
        separator->setFixedWidth(pdf::PDFWidgetUtils::scaleDPI_x(parent, 9));
        return separator;
    }

    /// The slider of the zoom is logarithmic, so each step is the same change of the zoom
    static int getSliderFromZoom(pdf::PDFReal zoom)
    {
        const pdf::PDFReal minZoom = pdf::PDFDrawWidgetProxy::getMinZoom();
        const pdf::PDFReal maxZoom = pdf::PDFDrawWidgetProxy::getMaxZoom();
        const pdf::PDFReal position = std::log(qBound(minZoom, zoom, maxZoom) / minZoom) / std::log(maxZoom / minZoom);
        return qRound(position * ZOOM_SLIDER_STEPS);
    }

    static pdf::PDFReal getZoomFromSlider(int value)
    {
        const pdf::PDFReal minZoom = pdf::PDFDrawWidgetProxy::getMinZoom();
        const pdf::PDFReal maxZoom = pdf::PDFDrawWidgetProxy::getMaxZoom();
        const pdf::PDFReal position = pdf::PDFReal(qBound(0, value, ZOOM_SLIDER_STEPS)) / pdf::PDFReal(ZOOM_SLIDER_STEPS);
        return minZoom * std::pow(maxZoom / minZoom, position);
    }
};

PDFEditorMainWindow::PDFEditorMainWindow(QWidget* parent, bool isEmbedded) :
    QMainWindow(parent),
    ui(new Ui::PDFEditorMainWindow),
    m_actionManager(new PDFActionManager(this)),
    m_programController(new PDFProgramController(this)),
    m_sidebarWidget(nullptr),
    m_sidebarDockWidget(nullptr),
    m_advancedFindWidget(nullptr),
    m_advancedFindDockWidget(nullptr),
    m_pageNumberSpinBox(nullptr),
    m_pageNumberLabel(nullptr),
    m_pageZoomSpinBox(nullptr),
    m_isLoadingUI(false),
    m_progress(new pdf::PDFProgress(this)),
    m_progressTaskbarIndicator(new PDFWinTaskBarProgress(this)),
    m_progressBarOnStatusBar(nullptr),
    m_progressBarLeftLabelOnStatusBar(nullptr),
    m_isChangingProgressStep(false),
    m_isClassicLayout(isClassicLayoutEnabled()),
    m_ribbon(nullptr),
    m_developerGroup(nullptr),
    m_zoomSlider(nullptr),
    m_measureShortcutAction(nullptr),
    m_navigationPaneAction(nullptr),
    m_collapseRibbonAction(nullptr),
    m_sidebarWidth(0)
{
    if (isEmbedded)
    {
        // A page of the window with the tabs, the geometry is not restored
        // from the settings (see PDFProgramController::readSettings).
        setWindowFlags(Qt::Widget);
    }

    ui->setupUi(this);

    setAcceptDrops(true);

    if (!m_isClassicLayout)
    {
        // The ribbon replaces the menu bar and the toolbar. The menus are kept (the File
        // menu and the drop down lists of the ribbon), so they must not be deleted
        // together with the menu bar.
        const QList<QMenu*> menus = menuBar()->findChildren<QMenu*>(QString(), Qt::FindDirectChildrenOnly);
        for (QMenu* menu : menus)
        {
            menu->setParent(this, menu->windowFlags());
        }

        removeToolBar(ui->mainToolBar);
        ui->mainToolBar->setObjectName("classicToolBar");
        ui->mainToolBar->hide();
    }

    // Initialize toolbar icon size
    adjustToolbar(ui->mainToolBar);
    ui->mainToolBar->setWindowTitle(tr("Standard"));

    // Initialize status bar
    m_progressBarOnStatusBar = new QProgressBar(this);
    m_progressBarOnStatusBar->setHidden(true);
    m_progressBarLeftLabelOnStatusBar = new QLabel(this);
    m_progressBarLeftLabelOnStatusBar->setHidden(true);
    statusBar()->addPermanentWidget(m_progressBarLeftLabelOnStatusBar);
    statusBar()->addPermanentWidget(m_progressBarOnStatusBar);

    // Initialize actions
    m_actionManager->setAction(PDFActionManager::Open, ui->actionOpen);
    m_actionManager->setAction(PDFActionManager::Close, ui->actionClose);
    m_actionManager->setAction(PDFActionManager::AutomaticDocumentRefresh, ui->actionAutomaticDocumentRefresh);
    m_actionManager->setAction(PDFActionManager::Quit, ui->actionQuit);
    m_actionManager->setAction(PDFActionManager::ZoomIn, ui->actionZoom_In);
    m_actionManager->setAction(PDFActionManager::ZoomOut, ui->actionZoom_Out);
    m_actionManager->setAction(PDFActionManager::Find, ui->actionFind);
    m_actionManager->setAction(PDFActionManager::FindPrevious, ui->actionFindPrevious);
    m_actionManager->setAction(PDFActionManager::FindNext, ui->actionFindNext);
    m_actionManager->setAction(PDFActionManager::SelectTextAll, ui->actionSelectTextAll);
    m_actionManager->setAction(PDFActionManager::DeselectText, ui->actionDeselectText);
    m_actionManager->setAction(PDFActionManager::CopyText, ui->actionCopyText);
    m_actionManager->setAction(PDFActionManager::RotateRight, ui->actionRotateRight);
    m_actionManager->setAction(PDFActionManager::RotateLeft, ui->actionRotateLeft);
    m_actionManager->setAction(PDFActionManager::Print, ui->actionPrint);
    m_actionManager->setAction(PDFActionManager::Undo, ui->actionUndo);
    m_actionManager->setAction(PDFActionManager::Redo, ui->actionRedo);
    m_actionManager->setAction(PDFActionManager::Save, ui->actionSave);
    m_actionManager->setAction(PDFActionManager::SaveAs, ui->actionSave_As);
    m_actionManager->setAction(PDFActionManager::SaveFlattenedCopy, ui->actionSaveFlattenedCopy);
    m_actionManager->setAction(PDFActionManager::GoToDocumentStart, ui->actionGoToDocumentStart);
    m_actionManager->setAction(PDFActionManager::GoToDocumentEnd, ui->actionGoToDocumentEnd);
    m_actionManager->setAction(PDFActionManager::GoToNextPage, ui->actionGoToNextPage);
    m_actionManager->setAction(PDFActionManager::GoToPreviousPage, ui->actionGoToPreviousPage);
    m_actionManager->setAction(PDFActionManager::GoToNextLine, ui->actionGoToNextLine);
    m_actionManager->setAction(PDFActionManager::GoToPreviousLine, ui->actionGoToPreviousLine);
    m_actionManager->setAction(PDFActionManager::CreateStickyNoteComment, ui->actionStickyNoteComment);
    m_actionManager->setAction(PDFActionManager::CreateStickyNoteHelp, ui->actionStickyNoteHelp);
    m_actionManager->setAction(PDFActionManager::CreateStickyNoteInsert, ui->actionStickyNoteInsert);
    m_actionManager->setAction(PDFActionManager::CreateStickyNoteKey, ui->actionStickyNoteKey);
    m_actionManager->setAction(PDFActionManager::CreateStickyNoteNewParagraph, ui->actionStickyNoteNewParagraph);
    m_actionManager->setAction(PDFActionManager::CreateStickyNoteNote, ui->actionStickyNoteNote);
    m_actionManager->setAction(PDFActionManager::CreateStickyNoteParagraph, ui->actionStickyNoteParagraph);
    m_actionManager->setAction(PDFActionManager::CreateTextHighlight, ui->actionCreateTextHighlight);
    m_actionManager->setAction(PDFActionManager::CreateTextUnderline, ui->actionCreateTextUnderline);
    m_actionManager->setAction(PDFActionManager::CreateTextStrikeout, ui->actionCreateTextStrikeout);
    m_actionManager->setAction(PDFActionManager::CreateTextSquiggly, ui->actionCreateTextSquiggly);
    m_actionManager->setAction(PDFActionManager::CreateHyperlink, ui->actionCreateHyperlink);
    m_actionManager->setAction(PDFActionManager::CreateHyperlinkToThisPDFFit, ui->actionCreateHyperlinkToThisPDFFit);
    m_actionManager->setAction(PDFActionManager::CreateHyperlinkToThisPDFFitH, ui->actionCreateHyperlinkToThisPDFFitH);
    m_actionManager->setAction(PDFActionManager::CreateHyperlinkToThisPDFFitV, ui->actionCreateHyperlinkToThisPDFFitV);
    m_actionManager->setAction(PDFActionManager::CreateHyperlinkToThisPDFFitR, ui->actionCreateHyperlinkToThisPDFFitR);
    m_actionManager->setAction(PDFActionManager::CreateHyperlinkToThisPDFFitB, ui->actionCreateHyperlinkToThisPDFFitB);
    m_actionManager->setAction(PDFActionManager::CreateHyperlinkToThisPDFFitBH, ui->actionCreateHyperlinkToThisPDFFitBH);
    m_actionManager->setAction(PDFActionManager::CreateHyperlinkToThisPDFFitBV, ui->actionCreateHyperlinkToThisPDFFitBV);
    m_actionManager->setAction(PDFActionManager::CreateHyperlinkToThisPDFXYZ, ui->actionCreateHyperlinkToThisPDFXYZ);
    m_actionManager->setAction(PDFActionManager::CreateHyperlinkToThisPDFXYZInheritZoom, ui->actionCreateHyperlinkToThisPDFXYZInheritZoom);
    m_actionManager->setAction(PDFActionManager::InsertPageNumbers, ui->actionInsertPageNumbers);
    m_actionManager->setAction(PDFActionManager::CreateInlineText, ui->actionInlineText);
    m_actionManager->setAction(PDFActionManager::CreateTypewriter, ui->actionCreateTypewriter);
    m_actionManager->setAction(PDFActionManager::CreateStraightLine, ui->actionCreateStraightLine);
    m_actionManager->setAction(PDFActionManager::CreatePolyline, ui->actionCreatePolyline);
    m_actionManager->setAction(PDFActionManager::CreateRectangle, ui->actionCreateRectangle);
    m_actionManager->setAction(PDFActionManager::CreatePolygon, ui->actionCreatePolygon);
    m_actionManager->setAction(PDFActionManager::CreateEllipse, ui->actionCreateEllipse);
    m_actionManager->setAction(PDFActionManager::CreateArrow, ui->actionCreateArrow);
    m_actionManager->setAction(PDFActionManager::CreateCloudRectangle, ui->actionCreateCloudRectangle);
    m_actionManager->setAction(PDFActionManager::CreateCloudPolygon, ui->actionCreateCloudPolygon);
    m_actionManager->setAction(PDFActionManager::CreateFreehandCurve, ui->actionCreateFreehandCurve);
    m_actionManager->setAction(PDFActionManager::DeleteAnnotation, ui->actionDeleteAnnotation);
    m_actionManager->setAction(PDFActionManager::RenderOptionAntialiasing, ui->actionRenderOptionAntialiasing);
    m_actionManager->setAction(PDFActionManager::RenderOptionTextAntialiasing, ui->actionRenderOptionTextAntialiasing);
    m_actionManager->setAction(PDFActionManager::RenderOptionSmoothPictures, ui->actionRenderOptionSmoothPictures);
    m_actionManager->setAction(PDFActionManager::RenderOptionIgnoreOptionalContentSettings, ui->actionRenderOptionIgnoreOptionalContentSettings);
    m_actionManager->setAction(PDFActionManager::RenderOptionDisplayRenderTimes, ui->actionRenderOptionDisplayRenderTimes);
    m_actionManager->setAction(PDFActionManager::RenderOptionDisplayAnnotations, ui->actionRenderOptionDisplayAnnotations);
    m_actionManager->setAction(PDFActionManager::RenderOptionInvertColors, ui->actionColorInvert);
    m_actionManager->setAction(PDFActionManager::RenderOptionGrayscale, ui->actionColorGrayscale);
    m_actionManager->setAction(PDFActionManager::RenderOptionHighContrast, ui->actionColorHighContrast);
    m_actionManager->setAction(PDFActionManager::RenderOptionBitonal, ui->actionColorBitonal);
    m_actionManager->setAction(PDFActionManager::RenderOptionCustomColors, ui->actionColorCustom);
    m_actionManager->setAction(PDFActionManager::RenderOptionShowTextBlocks, ui->actionShow_Text_Blocks);
    m_actionManager->setAction(PDFActionManager::RenderOptionShowTextLines, ui->actionShow_Text_Lines);
    m_actionManager->setAction(PDFActionManager::Properties, ui->actionProperties);
    m_actionManager->setAction(PDFActionManager::Options, ui->actionOptions);
    m_actionManager->setAction(PDFActionManager::ResetToFactorySettings, ui->actionResetToFactorySettings);
    m_actionManager->setAction(PDFActionManager::ClearRecentFileHistory, ui->actionClearRecentFileHistory);
    m_actionManager->setAction(PDFActionManager::CertificateManager, ui->actionCertificateManager);
    m_actionManager->setAction(PDFActionManager::GetSource, ui->actionGetSource);
    m_actionManager->setAction(PDFActionManager::BecomeSponsor, ui->actionBecomeASponsor);
    m_actionManager->setAction(PDFActionManager::About, ui->actionAbout);
    m_actionManager->setAction(PDFActionManager::SendByMail, ui->actionSend_by_E_Mail);
    m_actionManager->setAction(PDFActionManager::RenderToImages, ui->actionRender_to_Images);
    m_actionManager->setAction(PDFActionManager::ExportToWord, ui->actionExport_to_Word);

    // Export of the whole document into Excel (a sheet per page) and PowerPoint (a slide per page)
    m_exportToExcelAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-export-excel")), tr("Export to &Excel..."), this);
    m_exportToExcelAction->setObjectName("actionExportToExcel");
    m_exportToExcelAction->setToolTip(tr("Export the text of the document into an Excel workbook (.xlsx), a sheet for each page, columns of the tables as cells"));
    ui->menuFile->insertAction(ui->actionExport_to_Word, m_exportToExcelAction);
    m_actionManager->setAction(PDFActionManager::ExportToExcel, m_exportToExcelAction);

    m_exportToPowerPointAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-export-powerpoint")), tr("Export to &PowerPoint..."), this);
    m_exportToPowerPointAction->setObjectName("actionExportToPowerPoint");
    m_exportToPowerPointAction->setToolTip(tr("Export the document into a PowerPoint presentation (.pptx), a slide for each page with the graphics as a picture and editable text boxes"));
    ui->menuFile->insertAction(ui->actionExport_to_Word, m_exportToPowerPointAction);
    m_actionManager->setAction(PDFActionManager::ExportToPowerPoint, m_exportToPowerPointAction);
    ui->menuFile->removeAction(ui->actionExport_to_Word);
    ui->menuFile->insertAction(m_exportToExcelAction, ui->actionExport_to_Word);

    // Visual comparison of two revisions (it is also available without an open document)
    m_compareDocumentsAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-compare")), tr("Compare &Documents..."), this);
    m_compareDocumentsAction->setObjectName("actionCompareDocuments");
    m_compareDocumentsAction->setToolTip(tr("Overlay two revisions of a document and mark the changes by revision clouds"));
    ui->menuTools->addAction(m_compareDocumentsAction);
    m_actionManager->setAction(PDFActionManager::CompareDocuments, m_compareDocumentsAction);

    // New PDF document from images, photos and Office files (also without an open document)
    m_createDocumentAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-create-pdf")), tr("Create PDF from &Files..."), this);
    m_createDocumentAction->setObjectName("actionCreateDocument");
    m_createDocumentAction->setToolTip(tr("Create a PDF document from photos, images (JPEG, PNG, TIFF), Word, Excel and PowerPoint files"));
    ui->menuFile->insertAction(ui->actionClose, m_createDocumentAction);
    m_actionManager->setAction(PDFActionManager::CreateDocument, m_createDocumentAction);

    // New PDF document from the vector snapshot of the clipboard
    QAction* createDocumentFromSnapshotAction = new QAction(QIcon(":/resources/screenshot-tool.svg"), tr("New PDF from &Snapshot..."), this);
    createDocumentFromSnapshotAction->setObjectName("actionCreateDocumentFromSnapshot");
    createDocumentFromSnapshotAction->setToolTip(tr("Save the region copied by Snapshot as a new PDF document (vectors, scalable) and open it"));
    ui->menuFile->insertAction(ui->actionClose, createDocumentFromSnapshotAction);
    m_actionManager->setAction(PDFActionManager::CreateDocumentFromSnapshot, createDocumentFromSnapshotAction);

    // Sheets replaced by a new revision, the markups stay on them
    m_replaceSheetsAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-replace-sheets")), tr("&Replace Sheets..."), this);
    m_replaceSheetsAction->setObjectName("actionReplaceSheets");
    m_replaceSheetsAction->setToolTip(tr("Replace sheets by a new revision and keep the markups, counts, measurements and scales"));
    ui->menuTools->addAction(m_replaceSheetsAction);
    m_actionManager->setAction(PDFActionManager::ReplaceSheets, m_replaceSheetsAction);

    // Quantities of the takeoff compared with the takeoff before the revision
    m_revisionChangesAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-revision-changes")), tr("Re&vision Changes..."), this);
    m_revisionChangesAction->setObjectName("actionRevisionChanges");
    m_revisionChangesAction->setToolTip(tr("Quantities, which changed since the takeoff before the revision (counts, lengths, areas, cost), markups in the changed areas of the drawings and a change order report"));
    ui->menuTools->addAction(m_revisionChangesAction);
    m_actionManager->setAction(PDFActionManager::RevisionChanges, m_revisionChangesAction);

    // Second pane next to the document (another place of the document, or another file)
    m_splitViewAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-split-view")), tr("S&plit View"), this);
    m_splitViewAction->setObjectName("actionSplitView");
    m_splitViewAction->setCheckable(true);
    m_splitViewAction->setToolTip(tr("Show a second pane next to the document: another page of the document, or another file (for example the previous revision of a sheet)"));
    connect(m_splitViewAction, &QAction::toggled, this, &PDFEditorMainWindow::setSplitViewVisible);
    ui->menuView->addAction(m_splitViewAction);

    // Live overlay of another revision in the view (it needs an open document)
    m_revisionOverlayAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-overlay-revision")), tr("&Overlay Revision"), this);
    m_revisionOverlayAction->setObjectName("actionOverlayRevision");
    m_revisionOverlayAction->setCheckable(true);
    m_revisionOverlayAction->setEnabled(false);
    m_revisionOverlayAction->setToolTip(tr("Show an older revision of the sheet over the page in the view: drawing only in the old revision is red, only in the current revision green, aligned automatically"));
    connect(m_revisionOverlayAction, &QAction::toggled, this, &PDFEditorMainWindow::setRevisionOverlayVisible);
    ui->menuView->addAction(m_revisionOverlayAction);

    // Several files as one plan set (the panel belongs to the window with the tabs)
    m_planSetAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-plan-set")), tr("Plan &Set"), this);
    m_planSetAction->setObjectName("actionPlanSet");
    m_planSetAction->setCheckable(true);
    m_planSetAction->setEnabled(false);
    m_planSetAction->setToolTip(tr("Open several PDF files as one plan set: one sheet list, one markups list, one count, one takeoff and Find in all files"));
    ui->menuView->addAction(m_planSetAction);
    m_actionManager->setAction(PDFActionManager::Optimize, ui->actionOptimize);
    m_actionManager->setAction(PDFActionManager::OptimizeImages, ui->actionOptimizeImages);
    m_actionManager->setAction(PDFActionManager::Sanitize, ui->actionSanitize);
    m_actionManager->setAction(PDFActionManager::RemoveExternalLinks, ui->actionRemoveExternalLinks);

    // Links of the sheet references of a plan set ("SEE SHEET E-102") to the sheets
    m_sheetLinksAction = new QAction(PDFEditorMainWindowHelper::getThemedIcon(QStringLiteral("hyperlink")), tr("S&heet Links..."), this);
    m_sheetLinksAction->setObjectName("actionSheetLinks");
    m_sheetLinksAction->setToolTip(tr("Link the references to other sheets (sheet numbers like E-102) to those sheets"));
    m_removeSheetLinksAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-link-remove")), tr("Remove Sheet Links"), this);
    m_removeSheetLinksAction->setObjectName("actionRemoveSheetLinks");
    m_removeSheetLinksAction->setToolTip(tr("Remove the sheet links created by Sheet Links, other links are kept"));
    ui->menuInsert->addSeparator();
    ui->menuInsert->addAction(m_sheetLinksAction);
    ui->menuInsert->addAction(m_removeSheetLinksAction);
    m_actionManager->setAction(PDFActionManager::SheetLinks, m_sheetLinksAction);

    // Newer build published on GitHub by the daily build, see PDFUpdateNotifier
    m_checkForUpdatesAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-update")), tr("Check for &Updates..."), this);
    m_checkForUpdatesAction->setObjectName("actionCheckForUpdates");
    m_checkForUpdatesAction->setToolTip(tr("Look for a newer build of the editor and install it"));
    connect(m_checkForUpdatesAction, &QAction::triggered, this, [this]()
    {
        if (!m_updateNotifier)
        {
            m_updateNotifier = new PDFUpdateNotifier(this);
        }
        m_updateNotifier->checkNow();
    });
    m_actionManager->setAction(PDFActionManager::RemoveSheetLinks, m_removeSheetLinksAction);
    m_nameSheetsAction = new QAction(PDFEditorMainWindowHelper::getThemedIcon(QStringLiteral("outline")), tr("&Name Sheets..."), this);
    m_nameSheetsAction->setObjectName("actionNameSheets");
    m_nameSheetsAction->setToolTip(tr("Read the sheet numbers and titles from the title blocks and write them as page labels and bookmarks"));
    ui->menuInsert->addAction(m_nameSheetsAction);
    m_actionManager->setAction(PDFActionManager::NameSheets, m_nameSheetsAction);
    m_stitchSheetsAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-stitch-sheets")), tr("S&titch Sheets..."), this);
    m_stitchSheetsAction->setObjectName("actionStitchSheets");
    m_stitchSheetsAction->setToolTip(tr("Place the sheets of a site split by matchlines side by side into one page for counting and measuring"));
    ui->menuInsert->addAction(m_stitchSheetsAction);
    m_actionManager->setAction(PDFActionManager::StitchSheets, m_stitchSheetsAction);
    m_writeBackToSheetsAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-write-back-sheets")), tr("&Write Back to Sheets"), this);
    m_writeBackToSheetsAction->setObjectName("actionWriteBackToSheets");
    m_writeBackToSheetsAction->setToolTip(tr("Write the counts and measurements of the stitched page back to the source sheets (markups crossing a matchline are split)"));
    ui->menuInsert->addAction(m_writeBackToSheetsAction);
    m_actionManager->setAction(PDFActionManager::WriteBackToSheets, m_writeBackToSheetsAction);
    QAction* levelPageAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-page-level")), tr("&Level Page"), this);
    levelPageAction->setObjectName("actionLevelPage");
    levelPageAction->setCheckable(true);
    levelPageAction->setToolTip(tr("Level: click two points of a line of the drawing, which should be horizontal or vertical - the drawing and its markups are turned to straighten it"));
    ui->menuInsert->addAction(levelPageAction);
    m_actionManager->setAction(PDFActionManager::LevelPage, levelPageAction);
    QAction* cropAsNewPageAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-page-crop")), tr("&Crop as New Page"), this);
    cropAsNewPageAction->setObjectName("actionCropAsNewPage");
    cropAsNewPageAction->setCheckable(true);
    cropAsNewPageAction->setToolTip(tr("Crop as New Page: drag a rectangle over an area of the sheet - a new page after the sheet shows only the area, as vectors at the same scale"));
    ui->menuInsert->addAction(cropAsNewPageAction);
    m_actionManager->setAction(PDFActionManager::CropAsNewPage, cropAsNewPageAction);
    QAction* workingAreaAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-working-area")), tr("&Working Area"), this);
    workingAreaAction->setObjectName("actionWorkingArea");
    workingAreaAction->setCheckable(true);
    workingAreaAction->setToolTip(tr("Working Area: drag a rectangle over the part of the sheet you are working on - the view zooms to it and the rest of the sheet is dimmed (the document is not changed)"));
    ui->menuInsert->addAction(workingAreaAction);
    m_actionManager->setAction(PDFActionManager::WorkingArea, workingAreaAction);
    QAction* workingAreaAllPagesAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-working-area-all")), tr("Use Working Area on &All Pages"), this);
    workingAreaAllPagesAction->setObjectName("actionWorkingAreaAllPages");
    workingAreaAllPagesAction->setToolTip(tr("Use the working area of the current sheet on all sheets (sheets of a set share the title block and the drawing area)"));
    ui->menuInsert->addAction(workingAreaAllPagesAction);
    m_actionManager->setAction(PDFActionManager::WorkingAreaAllPages, workingAreaAllPagesAction);
    QAction* clearWorkingAreaAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-working-area-clear")), tr("Clear Working Area"), this);
    clearWorkingAreaAction->setObjectName("actionClearWorkingArea");
    clearWorkingAreaAction->setToolTip(tr("Show the whole sheets again"));
    ui->menuInsert->addAction(clearWorkingAreaAction);
    m_actionManager->setAction(PDFActionManager::ClearWorkingArea, clearWorkingAreaAction);
    QAction* hideOutsideWorkingAreaAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-working-area-hide")), tr("Hide Outside of Working Area"), this);
    hideOutsideWorkingAreaAction->setObjectName("actionHideOutsideWorkingArea");
    hideOutsideWorkingAreaAction->setCheckable(true);
    hideOutsideWorkingAreaAction->setToolTip(tr("Hide the sheet outside of the working area completely instead of dimming it"));
    ui->menuInsert->addAction(hideOutsideWorkingAreaAction);
    m_actionManager->setAction(PDFActionManager::HideOutsideWorkingArea, hideOutsideWorkingAreaAction);
    QAction* flipPageHorizontallyAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-page-flip-horizontal")), tr("Flip Page &Horizontally"), this);
    flipPageHorizontallyAction->setObjectName("actionFlipPageHorizontally");
    flipPageHorizontallyAction->setToolTip(tr("Mirror the drawing of the current page and its markups left to right"));
    ui->menuInsert->addAction(flipPageHorizontallyAction);
    m_actionManager->setAction(PDFActionManager::FlipPageHorizontally, flipPageHorizontallyAction);
    QAction* flipPageVerticallyAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-page-flip-vertical")), tr("Flip Page &Vertically"), this);
    flipPageVerticallyAction->setObjectName("actionFlipPageVertically");
    flipPageVerticallyAction->setToolTip(tr("Mirror the drawing of the current page and its markups top to bottom"));
    ui->menuInsert->addAction(flipPageVerticallyAction);
    m_actionManager->setAction(PDFActionManager::FlipPageVertically, flipPageVerticallyAction);
    m_actionManager->setAction(PDFActionManager::HeaderFooter, ui->actionHeaderFooter);
    m_actionManager->setAction(PDFActionManager::BatesNumbering, ui->actionBatesNumbering);
    m_actionManager->setAction(PDFActionManager::Watermark, ui->actionWatermark);
    m_actionManager->setAction(PDFActionManager::RemoveStamps, ui->actionRemoveStamps);
    m_actionManager->setAction(PDFActionManager::PageGeometry, ui->actionPageGeometry);
    m_actionManager->setAction(PDFActionManager::CreateBitonalDocument, ui->actionCreateBitonalDocument);
    m_actionManager->setAction(PDFActionManager::RecognizeText, ui->actionRecognizeText);
    m_actionManager->setAction(PDFActionManager::ManageOCRLanguages, ui->actionManageOCRLanguages);
    m_actionManager->setAction(PDFActionManager::PrepareScannedPages, ui->actionPrepareScannedPages);
    m_actionManager->setAction(PDFActionManager::BatchRecognizeText, ui->actionBatchRecognizeText);
    m_actionManager->setAction(PDFActionManager::BatchProcessing, ui->actionBatchProcessing);
    m_actionManager->setAction(PDFActionManager::MakeSearchable, ui->actionMakeSearchable);
    m_actionManager->setAction(PDFActionManager::Encryption, ui->actionEncryption);
    m_actionManager->setAction(PDFActionManager::FitPage, ui->actionFitPage);
    m_actionManager->setAction(PDFActionManager::FitWidth, ui->actionFitWidth);
    m_actionManager->setAction(PDFActionManager::FitHeight, ui->actionFitHeight);
    m_actionManager->setAction(PDFActionManager::ShowRenderingErrors, ui->actionRendering_Errors);
    m_actionManager->setAction(PDFActionManager::PageLayoutSinglePage, ui->actionPageLayoutSinglePage);
    m_actionManager->setAction(PDFActionManager::PageLayoutContinuous, ui->actionPageLayoutContinuous);
    m_actionManager->setAction(PDFActionManager::PageLayoutTwoPages, ui->actionPageLayoutTwoPages);
    m_actionManager->setAction(PDFActionManager::PageLayoutTwoColumns, ui->actionPageLayoutTwoColumns);
    m_actionManager->setAction(PDFActionManager::PageLayoutFirstPageOnRightSide, ui->actionFirstPageOnRightSide);
    m_actionManager->setAction(PDFActionManager::FullscreenMode, ui->actionFullscreenMode);
    m_actionManager->setAction(PDFActionManager::ToolSelectText, ui->actionSelectText);
    m_actionManager->setAction(PDFActionManager::ToolSelectTable, ui->actionSelectTable);
    m_actionManager->setAction(PDFActionManager::ToolMagnifier, ui->actionMagnifier);
    QAction* zoomBoxAction = new QAction(QIcon(":/resources/zoom-box.svg"), tr("Zoom &Box"), this);
    zoomBoxAction->setObjectName("actionZoomBox");
    zoomBoxAction->setCheckable(true);
    zoomBoxAction->setToolTip(tr("Zoom Box (Z): drag a rectangle around a detail to zoom into it"));
    addAction(zoomBoxAction);
    m_actionManager->setAction(PDFActionManager::ToolZoomBox, zoomBoxAction);
    // The name of the Pan action is stored in the shortcuts, toolbars and profiles of the users
    m_panToolAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("hand-tool")), tr("&Pan"), this);
    m_panToolAction->setObjectName("actionHandTool");
    m_panToolAction->setCheckable(true);
    m_panToolAction->setToolTip(tr("Pan (H): drag the sheet to move around. Markups, form fields and links do not react to the mouse, "
                                   "so nothing can be selected or moved by accident. Esc or Select ends it."));
    addAction(m_panToolAction);
    m_actionManager->setAction(PDFActionManager::ToolPan, m_panToolAction);
    m_selectToolAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-select")), tr("&Select"), this);
    m_selectToolAction->setObjectName("actionSelectTool");
    m_selectToolAction->setCheckable(true);
    m_selectToolAction->setChecked(true);
    m_selectToolAction->setToolTip(tr("Select (Esc): click a markup to select it, then drag it to move it (the first click only selects), hold Shift and drag a box to select several. "
                                      "A click also fills form fields and follows links. Use Pan to look around without moving anything."));
    connect(m_selectToolAction, &QAction::triggered, this, &PDFEditorMainWindow::onSelectToolTriggered);
    m_actionManager->addAdditionalAction(m_selectToolAction);
    QAction* previousViewAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-view-previous")), tr("&Previous View"), this);
    previousViewAction->setObjectName("actionPreviousView");
    previousViewAction->setToolTip(tr("Previous View (Alt+Left): go back to the place shown before you followed a link, a bookmark or a search result, picked another sheet or zoomed into a detail"));
    ui->menuGoTo->addAction(previousViewAction);
    m_actionManager->setAction(PDFActionManager::PreviousView, previousViewAction);
    QAction* nextViewAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-view-next")), tr("&Next View"), this);
    nextViewAction->setObjectName("actionNextView");
    nextViewAction->setToolTip(tr("Next View (Alt+Right): return to the place, from which Previous View went back"));
    ui->menuGoTo->addAction(nextViewAction);
    m_actionManager->setAction(PDFActionManager::NextView, nextViewAction);
    QAction* goToSheetAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-go-to-sheet")), tr("&Go to Sheet..."), this);
    goToSheetAction->setObjectName("actionGoToSheet");
    goToSheetAction->setToolTip(tr("Go to Sheet (Ctrl+G): type a sheet number, a part of the sheet name or a page number and press Enter"));
    ui->menuGoTo->addAction(goToSheetAction);
    m_actionManager->setAction(PDFActionManager::GoToSheet, goToSheetAction);
    QAction* dimDrawingAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-dim-drawing")), tr("&Dim Drawing"), this);
    dimDrawingAction->setObjectName("actionDimDrawing");
    dimDrawingAction->setCheckable(true);
    dimDrawingAction->setToolTip(tr("Dim Drawing: fade the drawing, so the counts, measurements and other markups stand out (only the view changes, not the document or the print)"));
    ui->menuView->addAction(dimDrawingAction);
    m_actionManager->setAction(PDFActionManager::DimDrawing, dimDrawingAction);
    m_actionManager->setAction(PDFActionManager::ToolScreenshot, ui->actionScreenshot);
    ui->actionScreenshot->setToolTip(tr("Snapshot: drag a rectangle to copy the region as vectors - Ctrl+V pastes it onto any page as a stamp, which can be moved and resized - and as an image for other applications"));
    m_actionManager->setAction(PDFActionManager::ToolExtractImage, ui->actionExtractImage);
    m_actionManager->setAction(PDFActionManager::BookmarkPage, ui->actionBookmarkPage);
    m_actionManager->setAction(PDFActionManager::BookmarkGoToNext, ui->actionGotoNextBookmark);
    m_actionManager->setAction(PDFActionManager::BookmarkGoToPrevious, ui->actionGotoPreviousBookmark);
    m_actionManager->setAction(PDFActionManager::BookmarkExport, ui->actionBookmarkExport);
    m_actionManager->setAction(PDFActionManager::BookmarkImport, ui->actionBookmarkImport);
    m_actionManager->setAction(PDFActionManager::BookmarkGenerateAutomatically, ui->actionBookmarkAutoGenerate);
    m_actionManager->initActions(pdf::PDFWidgetUtils::scaleDPI(this, QSize(24, 24)), true);

    for (QAction* action : m_programController->getRecentFileManager()->getActions())
    {
        ui->menuFile->insertAction(ui->actionClearRecentFileHistory, action);
    }
    m_programController->getRecentFileManager()->setClearRecentFileHistoryAction(ui->actionClearRecentFileHistory);
    m_programController->getRecentFileManager()->installMenu(ui->menuFile);
    ui->menuFile->insertSeparator(ui->actionQuit);

    connect(ui->actionQuit, &QAction::triggered, this, &PDFEditorMainWindow::onActionQuitTriggered);

    m_pageNumberSpinBox = new QSpinBox(this);
    m_pageNumberSpinBox->setObjectName("pageNumberSpinBox");
    m_pageNumberLabel = new QLabel(this);
    m_pageNumberLabel->setObjectName("pageNumberLabel");
    m_pageNumberSpinBox->setFixedWidth(pdf::PDFWidgetUtils::scaleDPI_x(m_pageNumberSpinBox, 80));
    m_pageNumberSpinBox->setAlignment(Qt::AlignCenter);
    connect(m_pageNumberSpinBox, &QSpinBox::editingFinished, this, &PDFEditorMainWindow::onPageNumberSpinboxEditingFinished);

    m_pageZoomSpinBox = new QDoubleSpinBox(this);
    m_pageZoomSpinBox->setObjectName("pageZoomSpinBox");
    m_pageZoomSpinBox->setMinimum(pdf::PDFDrawWidgetProxy::getMinZoom() * 100);
    m_pageZoomSpinBox->setMaximum(pdf::PDFDrawWidgetProxy::getMaxZoom() * 100);
    m_pageZoomSpinBox->setDecimals(2);
    m_pageZoomSpinBox->setSuffix(tr("%"));
    m_pageZoomSpinBox->setFixedWidth(pdf::PDFWidgetUtils::scaleDPI_x(m_pageNumberSpinBox, 80));
    m_pageZoomSpinBox->setAlignment(Qt::AlignVCenter | Qt::AlignRight);
    connect(m_pageZoomSpinBox, &QDoubleSpinBox::editingFinished, this, &PDFEditorMainWindow::onPageZoomSpinboxEditingFinished);

    for (QAction* action : m_actionManager->getActionGroup(PDFActionManager::CreateStampGroup)->actions())
    {
        ui->menuStamp->addAction(action);
    }

    if (m_isClassicLayout)
    {
        QToolButton* insertStickyNoteButton = m_actionManager->createToolButtonForActionGroup(PDFActionManager::CreateStickyNoteGroup, ui->mainToolBar);
        createClassicToolbar(insertStickyNoteButton);
    }
    else
    {
        createRibbon();
    }

    // Switch between the simplified and the classic layout
    QAction* classicLayoutAction = new QAction(tr("C&lassic Toolbars and Menus"), this);
    classicLayoutAction->setObjectName("actionClassicLayout");
    classicLayoutAction->setCheckable(true);
    classicLayoutAction->setChecked(m_isClassicLayout);
    classicLayoutAction->setToolTip(tr("Show all toolbars and menus of PDF4QT instead of the simplified toolbar (takes effect after restart)"));
    connect(classicLayoutAction, &QAction::toggled, this, &PDFEditorMainWindow::onClassicLayoutToggled);
    ui->menuView->addSeparator();
    ui->menuView->addAction(classicLayoutAction);
    if (m_ribbon)
    {
        // A preference of the window, it is next to the options
        m_ribbon->getGroup("help", "settings", tr("Settings"))->addSmallAction(classicLayoutAction, tr("Classic Menus"));
    }

    m_programController->initialize(PDFProgramController::AllFeatures, this, this, m_actionManager, m_progress);

    // The document is in a splitter, the second pane of the split view is added on demand
    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setObjectName("splitViewSplitter");
    m_splitter->setChildrenCollapsible(false);
    m_splitter->addWidget(m_programController->getPdfWidget());
    setCentralWidget(m_splitter);
    createStartPage();

    if (pdf::PDFToolManager* toolManager = m_programController->getToolManager())
    {
        connect(toolManager, &pdf::PDFToolManager::activeToolChanged, this, &PDFEditorMainWindow::updateSelectToolAction);
        updateSelectToolAction();
    }
    setFocusProxy(m_programController->getPdfWidget());

    m_sidebarWidget = new PDFSidebarWidget(m_programController->getPdfWidget()->getDrawWidgetProxy(), m_programController->getTextToSpeech(), m_programController->getCertificateStore(), m_programController->getBookmarkManager(), m_programController->getSettings(), true, this);
    connect(m_sidebarWidget, &PDFSidebarWidget::trustedCertificatesChanged, m_programController, &PDFProgramController::shareTrustedCertificates);
    if (PDFPageOrganizerUI* pageOrganizer = m_sidebarWidget->getPageOrganizer())
    {
        // Insert and split start in the folder of the document
        pageOrganizer->setFileNameProvider([this]() { return m_programController->getOriginalFileName(); });
        pageOrganizer->setOutputFileCheck([this](const QString& fileName, bool isReplaceConfirmed, QWidget* parent) { return m_programController->checkOutputFile(fileName, isReplaceConfirmed, parent); });
    }
    m_sidebarDockWidget = new QDockWidget(tr("&Sidebar"), this);
    m_sidebarDockWidget->setObjectName("SidebarDockWidget");
    m_sidebarDockWidget->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    m_sidebarDockWidget->setWidget(m_sidebarWidget);
    addDockWidget(Qt::LeftDockWidgetArea, m_sidebarDockWidget);
    m_sidebarDockWidget->hide();
    if (m_ribbon)
    {
        // Navigation pane: a strip of icons, which is always visible, the pages are opened by the icons
        m_sidebarWidget->setCompactNavigation(true);
        m_sidebarWidget->setNavigationCollapsed(true);
        m_sidebarDockWidget->setFeatures(QDockWidget::NoDockWidgetFeatures);
        m_sidebarDockWidget->setTitleBarWidget(new QWidget(m_sidebarDockWidget));
        m_sidebarDockWidget->setAllowedAreas(Qt::LeftDockWidgetArea);
        connect(m_sidebarWidget, &PDFSidebarWidget::navigationCollapsedChanged, this, &PDFEditorMainWindow::onNavigationCollapsedChanged);
        connect(m_navigationPaneAction, &QAction::triggered, this, [this](bool checked) { m_sidebarWidget->setNavigationCollapsed(!checked); });
        connect(m_commentsListAction, &QAction::triggered, this, &PDFEditorMainWindow::onCommentsListTriggered);
        connect(m_drawingLayersAction, &QAction::triggered, this, &PDFEditorMainWindow::onDrawingLayersTriggered);
        onNavigationCollapsedChanged(true);
        m_sidebarDockWidget->show();
    }
    connect(m_sidebarWidget, &PDFSidebarWidget::actionTriggered, m_programController, &PDFProgramController::onActionTriggered);
    connect(m_sidebarWidget, &PDFSidebarWidget::documentModified, m_programController, &PDFProgramController::onDocumentModified);
    connect(m_sidebarWidget, &PDFSidebarWidget::sidebarVisibilityRequested, this, &PDFEditorMainWindow::onSidebarVisibilityRequested);
    for (QAction* action : m_sidebarWidget->getOutlineActions())
    {
        m_actionManager->addAdditionalAction(action);
    }

    // Outline items are created directly from the document being read, so the action
    // must be reachable from the menu (and by its shortcut) without opening the sidebar
    if (QAction* outlineNewItemAction = m_sidebarWidget->getOutlineNewItemAction())
    {
        ui->menuInsert->addSeparator();
        ui->menuInsert->addAction(outlineNewItemAction);

        if (m_ribbon)
        {
            PDFEditorMainWindowHelper::setActionIcon(outlineNewItemAction, QStringLiteral("bookmark"));
            m_ribbon->getGroup("view", "bookmarks", tr("Bookmarks"))->addSmallAction(outlineNewItemAction);
        }
    }

    // Organizing of the pages (rotate, delete, insert, extract, split) works on the selected
    // thumbnails or on the current page, so it is reachable also from the menu.
    const std::vector<QAction*> pageActions = m_sidebarWidget->getPageActions();
    if (!pageActions.empty())
    {
        QMenu* pagesMenu = new QMenu(tr("&Pages"), this);
        pagesMenu->setObjectName("menuPages");
        for (size_t i = 0; i < pageActions.size(); ++i)
        {
            QAction* action = pageActions[i];
            const QString name = action->objectName();
            if (name == "actionPagesInsertFromFile" || name == "actionPagesExtract" || name == "actionPagesDelete")
            {
                pagesMenu->addSeparator();
            }
            pagesMenu->addAction(action);
            m_actionManager->addAdditionalAction(action);
        }
        if (m_ribbon)
        {
            PDFRibbonGroup* organizeGroup = m_ribbon->getGroup("pages", "organize", tr("Organize"));
            PDFRibbonGroup* rotateGroup = m_ribbon->getGroup("pages", "rotate", tr("Rotate"));

            auto findPageAction = [&pageActions](const char* name) -> QAction*
            {
                auto it = std::find_if(pageActions.cbegin(), pageActions.cend(), [name](QAction* action) { return action && action->objectName() == QLatin1String(name); });
                return it != pageActions.cend() ? *it : nullptr;
            };

            PDFEditorMainWindowHelper::replaceActionIcon(findPageAction("actionPagesInsertFromFile"), QStringLiteral("ribbon-page-insert-file"));
            PDFEditorMainWindowHelper::replaceActionIcon(findPageAction("actionPagesInsertBlankPage"), QStringLiteral("ribbon-page-blank"));
            PDFEditorMainWindowHelper::replaceActionIcon(findPageAction("actionPagesExtract"), QStringLiteral("ribbon-page-extract"));

            organizeGroup->addLargeAction(findPageAction("actionPagesInsertFromFile"), tr("Insert from File"));
            organizeGroup->addLargeAction(findPageAction("actionPagesInsertBlankPage"), tr("Blank Page"));
            organizeGroup->addLargeAction(findPageAction("actionPagesDelete"), tr("Delete"));
            organizeGroup->addLargeAction(findPageAction("actionPagesExtract"), tr("Extract"));
            organizeGroup->addLargeAction(findPageAction("actionPagesSplit"), tr("Split"));
            rotateGroup->addLargeAction(findPageAction("actionPagesRotateLeft"), tr("Rotate Left"));
            rotateGroup->addLargeAction(findPageAction("actionPagesRotateRight"), tr("Rotate Right"));
        }
        else
        {
            menuBar()->insertMenu(ui->menuInsert->menuAction(), pagesMenu);
        }
    }

    m_advancedFindWidget = new PDFAdvancedFindWidget(m_programController->getPdfWidget()->getDrawWidgetProxy(), this);
    m_advancedFindDockWidget = new QDockWidget(tr("Advanced find"), this);
    m_advancedFindDockWidget->setObjectName("AdvancedFind");
    m_advancedFindDockWidget->setAllowedAreas(Qt::TopDockWidgetArea | Qt::BottomDockWidgetArea);
    m_advancedFindDockWidget->setWidget(m_advancedFindWidget);
    addDockWidget(Qt::BottomDockWidgetArea, m_advancedFindDockWidget);
    m_advancedFindDockWidget->hide();
    QAction* toggleAdvancedFindAction = m_advancedFindDockWidget->toggleViewAction();
    toggleAdvancedFindAction->setObjectName("actionAdvancedFind");
    toggleAdvancedFindAction->setText(tr("Ad&vanced Find..."));
    toggleAdvancedFindAction->setToolTip(tr("Find with whole words, regular expressions and other options, all results in a list"));
    toggleAdvancedFindAction->setShortcut(QKeySequence("Ctrl+Shift+F"));
    toggleAdvancedFindAction->setIcon(QIcon(":/resources/find-advanced.svg"));
    ui->menuEdit->insertAction(nullptr, toggleAdvancedFindAction);
    m_actionManager->addAdditionalAction(m_advancedFindDockWidget->toggleViewAction());
    // List All Results of the Find box shows the results in the Advanced Find panel
    if (pdf::PDFToolManager* toolManager = m_programController->getToolManager())
    {
        if (pdf::PDFFindTextTool* findTextTool = toolManager->getFindTextTool())
        {
            connect(findTextTool, &pdf::PDFFindTextTool::showAllResultsRequested, this, [this, findTextTool](QString phrase, bool caseSensitive, bool wholeWords)
            {
                findTextTool->setActive(false);
                m_advancedFindDockWidget->show();
                m_advancedFindDockWidget->raise();
                m_advancedFindWidget->search(phrase, caseSensitive, wholeWords);
            });
        }
    }

    // Markups list: table of all markups below the pages
    m_markupsListWidget = new PDFMarkupsListWidget(m_programController->getPdfWidget()->getDrawWidgetProxy(), this);
    m_markupsListWidget->setEstimatingEnabled(false); // estimating is done by PDF4QT Estimator
    m_markupsListDockWidget = new QDockWidget(tr("Markups List"), this);
    m_markupsListDockWidget->setObjectName("MarkupsListDockWidget");
    m_markupsListDockWidget->setAllowedAreas(Qt::TopDockWidgetArea | Qt::BottomDockWidgetArea | Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    m_markupsListDockWidget->setWidget(m_markupsListWidget);
    addDockWidget(Qt::BottomDockWidgetArea, m_markupsListDockWidget);
    m_markupsListDockWidget->hide();
    connect(m_markupsListWidget, &PDFMarkupsListWidget::documentModified, m_programController, &PDFProgramController::onDocumentModified);
    if (!m_markupsListAction)
    {
        // Classic layout: the action of the dock widget is used
        m_markupsListAction = m_markupsListDockWidget->toggleViewAction();
        m_markupsListAction->setObjectName("actionMarkupsList");
        m_markupsListAction->setText(tr("&Markups List"));
        m_actionManager->addAdditionalAction(m_markupsListAction);
    }
    else
    {
        PDFEditorMainWindowHelper::connectPanelAction(m_markupsListAction, m_markupsListDockWidget);
    }
    ui->menuView->addSeparator();
    ui->menuView->addAction(m_markupsListAction);

    // AI assistant: questions about the document answered by Claude
    m_assistantWidget = new PDFAssistantWidget(m_programController->getPdfWidget()->getDrawWidgetProxy(), this);
    m_assistantWidget->setToolsProvider([this]()
    {
        pdf::PDFAssistantTools tools;
        for (pdf::PDFPlugin* plugin : m_programController->getPlugins())
        {
            pdf::PDFAssistantTools pluginTools = plugin->getAssistantTools();
            std::move(pluginTools.begin(), pluginTools.end(), std::back_inserter(tools));
        }
        return tools;
    });
    m_assistantDockWidget = new QDockWidget(tr("AI Assistant"), this);
    m_assistantDockWidget->setObjectName("AssistantDockWidget");
    m_assistantDockWidget->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea | Qt::BottomDockWidgetArea);
    m_assistantDockWidget->setWidget(m_assistantWidget);
    pdf::PDFWidgetUtils::addPanel(this, Qt::RightDockWidgetArea, m_assistantDockWidget);
    m_assistantDockWidget->hide();
    if (!m_assistantAction)
    {
        m_assistantAction = m_assistantDockWidget->toggleViewAction();
        m_assistantAction->setObjectName("actionAssistant");
        m_assistantAction->setText(tr("AI &Assistant"));
        m_actionManager->addAdditionalAction(m_assistantAction);
    }
    else
    {
        PDFEditorMainWindowHelper::connectPanelAction(m_assistantAction, m_assistantDockWidget);
    }
    ui->menuView->addAction(m_assistantAction);

    // Takeoff items, markup layers and custom captions
    createTakeoffItems();
    m_markupLayersController = new PDFMarkupLayersController(m_programController, this, this);
    m_markupLegendController = new PDFMarkupLegendController(m_programController, this, this);
    m_linkedWorkbookController = new PDFLinkedWorkbookController(m_programController, this, this);
    connect(m_linkedWorkbookController, &PDFLinkedWorkbookController::statusMessageRequested, this, &PDFEditorMainWindow::setStatusBarMessage);
    m_actionManager->addAdditionalAction(m_linkedWorkbookController->getLinkAction());
    m_actionManager->addAdditionalAction(m_linkedWorkbookController->getUpdateAction());
    auto extendContextMenu = [this](QMenu* menu, const std::vector<pdf::PDFObjectReference>& annotations)
    {
        m_markupLayersController->fillContextMenu(menu, annotations);
        m_markupLegendController->fillContextMenu(menu, annotations);
        m_takeoffItemsWidget->fillContextMenu(menu, annotations);
    };
    m_markupsListWidget->setContextMenuExtender(extendContextMenu);
    m_programController->getAnnotationManager()->setContextMenuExtender(extendContextMenu);
    m_programController->setDocumentModifiedFilter([this](const pdf::PDFDocument* oldDocument, pdf::PDFModifiedDocument document)
    {
        // New markups get the takeoff item being drawn first, so the layers, the captions
        // and the legends see the item
        document = m_takeoffItemsWidget->filterModifiedDocument(oldDocument, std::move(document));
        return m_markupLayersController->filterModifiedDocument(oldDocument, std::move(document));
    });
    if (m_ribbon)
    {
        m_ribbon->getGroup("comment", "manage", tr("Manage"))->addMenu(PDFRibbonButton::Size::Large, tr("Markup Layers"), PDFEditorMainWindowHelper::getThemedIcon(QStringLiteral("ribbon-markup-layers")), m_markupLayersController->getLayersMenu());
        m_ribbon->getGroup("measure", "results", tr("Measurements"))->addLargeAction(m_markupLayersController->getCaptionAction(), tr("Caption"));
        m_ribbon->getGroup("measure", "results", tr("Measurements"))->addLargeAction(m_markupLegendController->getPlaceAction(), tr("Legend"));

        PDFRibbonGroup* takeoffGroup = m_ribbon->getGroup("measure", "takeoff", tr("Takeoff"));
        takeoffGroup->addSmallAction(m_linkedWorkbookController->getLinkAction(), tr("Linked Workbook"));
        takeoffGroup->addSmallAction(m_linkedWorkbookController->getUpdateAction(), tr("Update Workbook"));
    }
    else
    {
        ui->menuView->addAction(m_linkedWorkbookController->getLinkAction());
    }

    createToolChest();

    ui->menuView->addSeparator();
    ui->menuView->addAction(m_sidebarDockWidget->toggleViewAction());
    m_sidebarDockWidget->toggleViewAction()->setObjectName("actionSidebar");
    m_actionManager->addAdditionalAction(m_sidebarDockWidget->toggleViewAction());

    connect(m_progress, &pdf::PDFProgress::progressStarted, this, &PDFEditorMainWindow::onProgressStarted);
    connect(m_progress, &pdf::PDFProgress::progressStep, this, &PDFEditorMainWindow::onProgressStep);
    connect(m_progress, &pdf::PDFProgress::progressFinished, this, &PDFEditorMainWindow::onProgressFinished);

    PDFActionComboBox* actionComboBox = new PDFActionComboBox(this);
    if (m_ribbon)
    {
        actionComboBox->setObjectName("ribbonSearchBox");
        actionComboBox->setPlaceholderText(tr("Tell me what you want to do..."));
        actionComboBox->setToolTip(tr("<p><b>Find a command</b> (Alt+Q)<br>Type what you want to do, for example \"count lights\", \"merge\" or \"square feet\", "
                                      "and press Enter. The list also shows where the command is in the ribbon.</p>"));
        QShortcut* searchShortcut = new QShortcut(QKeySequence(Qt::ALT | Qt::Key_Q), this);
        connect(searchShortcut, &QShortcut::activated, actionComboBox, [actionComboBox]()
        {
            actionComboBox->setFocus(Qt::ShortcutFocusReason);
            actionComboBox->selectAll();
        });
        m_ribbon->addCornerWidget(actionComboBox, pdf::PDFWidgetUtils::scaleDPI_x(actionComboBox, 120));
        m_ribbon->addCornerAction(m_collapseRibbonAction);
    }
    else
    {
        menuBar()->setCornerWidget(actionComboBox);
    }

    // On the first start (no saved window geometry), plan sheets get the whole screen
    const bool isFirstStart = !QSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName()).contains("geometry");

    m_programController->finishInitialization();
    m_programController->setPlanNavigation(!m_isClassicLayout);
    makeTabsOfStackedPanels();

    if (!m_isClassicLayout && isFirstStart)
    {
        setWindowState(windowState() | Qt::WindowMaximized);
    }

    if (m_ribbon)
    {
        // Commands of the plugins and of the panels exist now. The commands of a CAD program
        // (Circle, Move, Copy, Rotate, Mirror, Scale, Erase) are created first, the Home tab shows them.
        // Plugins have placed their widgets on the status bar: the command line and the drafting
        // switches (object snap, ortho, polar) follow them, page and zoom controls are the last ones.
        m_cadInterface = new PDFCadInterface(this, m_programController, m_actionManager, m_ribbon, actionComboBox);
        m_cadInterface->initialize();
        createHomeTab();
        createRibbonStatusBar();
        createWorkspace();
        m_ribbon->updateGroups();
        finishRibbon();
    }
    updateDeveloperMenu();

    if (pdf::PDFToolManager* toolManager = m_programController->getToolManager())
    {
        connect(toolManager, &pdf::PDFToolManager::messageDisplayRequest, statusBar(), &QStatusBar::showMessage);
        connect(toolManager, &pdf::PDFToolManager::activeToolChanged, this, &PDFEditorMainWindow::onActiveToolChanged);
    }

    m_actionManager->styleActions();
    m_programController->initActionComboBox(actionComboBox);
    if (m_ribbon)
    {
        for (const PDFRibbon::Command& command : m_ribbon->getCommands())
        {
            const QString place = command.groupTitle.isEmpty() ? command.pageTitle : QStringLiteral("%1 > %2").arg(command.pageTitle, command.groupTitle);
            actionComboBox->setActionPlace(command.action, place, command.label);
        }
    }

#ifndef NDEBUG
    pdf::PDFWidgetUtils::checkMenuAccessibility(this);
#endif
}

PDFEditorMainWindow::~PDFEditorMainWindow()
{
    // The sidebar uses objects of the program controller (bookmark manager, draw widget proxy,
    // settings, ...), so it is destroyed first. Otherwise the QWidget destructor deletes it
    // later, and the reparenting of the dock widget lays out the bookmarks of the deleted
    // bookmark manager.
    QDockWidget* sidebarDockWidget = m_sidebarDockWidget;
    m_sidebarDockWidget = nullptr;
    m_sidebarWidget = nullptr;
    delete sidebarDockWidget;

    // The split view uses the draw widget of the program controller
    PDFSplitViewWidget* splitViewWidget = m_splitViewWidget;
    m_splitViewWidget = nullptr;
    delete splitViewWidget;

    // The revision overlay is a draw interface of the draw widget
    QToolBar* revisionOverlayToolBar = m_revisionOverlayToolBar;
    m_revisionOverlayToolBar = nullptr;
    m_revisionOverlayWidget = nullptr;
    delete revisionOverlayToolBar;

    // The CAD commands remove their command line from the draw widget of the program
    // controller, so they are destroyed before it (the QWidget destructor deleted them
    // after the program controller)
    PDFCadInterface* cadInterface = m_cadInterface;
    m_cadInterface = nullptr;
    delete cadInterface;

    delete m_programController;
    m_programController = nullptr;

    delete m_actionManager;
    m_actionManager = nullptr;

    delete ui;
}

void PDFEditorMainWindow::createClassicToolbar(QToolButton* insertStickyNoteButton)
{
    // Page control
    ui->mainToolBar->addSeparator();
    ui->mainToolBar->addAction(ui->actionGoToDocumentStart);
    ui->mainToolBar->addAction(ui->actionGoToPreviousPage);
    ui->mainToolBar->addWidget(m_pageNumberSpinBox);
    ui->mainToolBar->addWidget(m_pageNumberLabel);
    ui->mainToolBar->addAction(ui->actionGoToNextPage);
    ui->mainToolBar->addAction(ui->actionGoToDocumentEnd);

    // Zoom
    ui->mainToolBar->addSeparator();
    ui->mainToolBar->addAction(ui->actionZoom_In);
    ui->mainToolBar->addAction(ui->actionZoom_Out);

    ui->mainToolBar->addWidget(m_pageZoomSpinBox);

    // Fit page, width, height
    ui->mainToolBar->addAction(ui->actionFitPage);
    ui->mainToolBar->addAction(ui->actionFitWidth);
    ui->mainToolBar->addAction(ui->actionFitHeight);
    ui->mainToolBar->addSeparator();

    // Tools
    ui->mainToolBar->addAction(m_selectToolAction);
    ui->mainToolBar->addAction(m_panToolAction);
    ui->mainToolBar->addAction(ui->actionSelectText);
    ui->mainToolBar->addAction(ui->actionSelectTable);
    ui->mainToolBar->addAction(ui->actionCreateTextHighlight);
    ui->mainToolBar->addAction(ui->actionCreateTextUnderline);
    ui->mainToolBar->addAction(ui->actionCreateTextStrikeout);
    ui->mainToolBar->addAction(ui->actionCreateTextSquiggly);
    ui->mainToolBar->addAction(ui->actionMagnifier);
    ui->mainToolBar->addAction(ui->actionScreenshot);
    ui->mainToolBar->addAction(ui->actionExtractImage);
    ui->mainToolBar->addSeparator();

    // Special tools
    ui->mainToolBar->addWidget(insertStickyNoteButton);
    ui->mainToolBar->addSeparator();
}

void PDFEditorMainWindow::createStartPage()
{
    m_startPageWidget = new PDFStartPageWidget(m_programController->getRecentFileManager(), m_programController->getPdfWidget());
    m_startPageWidget->addCommand(ui->actionOpen, tr("Open PDF..."), true);
    m_startPageWidget->addCommand(m_createDocumentAction, tr("Create PDF from Files..."));
    m_startPageWidget->addCommand(m_planSetAction, tr("Plan Set (Several Files)"));
    connect(m_startPageWidget, &PDFStartPageWidget::fileOpenRequest, m_programController, &PDFProgramController::requestOpenDocument);
}

void PDFEditorMainWindow::createRibbon()
{
    using Size = PDFRibbonButton::Size;
    using Helper = PDFEditorMainWindowHelper;

    // Icons of the actions, which had no icon in the menus
    Helper::setActionIcon(ui->actionPageLayoutSinglePage, QStringLiteral("ribbon-layout-single-page"));
    Helper::setActionIcon(ui->actionPageLayoutContinuous, QStringLiteral("ribbon-layout-continuous"));
    Helper::setActionIcon(ui->actionPageLayoutTwoPages, QStringLiteral("ribbon-layout-two-pages"));
    Helper::setActionIcon(ui->actionPageLayoutTwoColumns, QStringLiteral("ribbon-layout-two-columns"));
    Helper::setActionIcon(ui->actionFirstPageOnRightSide, QStringLiteral("ribbon-layout-first-page-right"));
    Helper::setActionIcon(ui->actionFullscreenMode, QStringLiteral("ribbon-fullscreen"));
    Helper::setActionIcon(ui->actionExport_to_Word, QStringLiteral("ribbon-export-word"));
    Helper::setActionIcon(ui->actionRender_to_Images, QStringLiteral("ribbon-export-images"));
    Helper::setActionIcon(ui->actionBatchRecognizeText, QStringLiteral("ribbon-ocr-batch"));
    Helper::setActionIcon(ui->actionBatchProcessing, QStringLiteral("ribbon-batch"));
    Helper::setActionIcon(ui->actionManageOCRLanguages, QStringLiteral("ribbon-ocr-languages"));
    Helper::setActionIcon(ui->actionPrepareScannedPages, QStringLiteral("ribbon-scan-prepare"));
    Helper::setActionIcon(ui->actionDeleteAnnotation, QStringLiteral("ribbon-erase"));
    Helper::setActionIcon(ui->actionRemoveExternalLinks, QStringLiteral("ribbon-link-remove"));
    Helper::setActionIcon(ui->actionAutomaticDocumentRefresh, QStringLiteral("ribbon-auto-refresh"));
    Helper::setActionIcon(ui->actionResetToFactorySettings, QStringLiteral("ribbon-reset-settings"));
    Helper::setActionIcon(ui->actionShow_Text_Blocks, QStringLiteral("ribbon-text-blocks"));
    Helper::setActionIcon(ui->actionShow_Text_Lines, QStringLiteral("ribbon-text-blocks"));
    Helper::replaceActionIcon(ui->actionCreateTypewriter, QStringLiteral("ribbon-typewriter"));
    Helper::replaceActionIcon(ui->actionGoToDocumentStart, QStringLiteral("ribbon-first-page"));
    Helper::replaceActionIcon(ui->actionGoToPreviousPage, QStringLiteral("ribbon-prev-page"));
    Helper::replaceActionIcon(ui->actionGoToNextPage, QStringLiteral("ribbon-next-page-arrow"));
    Helper::replaceActionIcon(ui->actionGoToDocumentEnd, QStringLiteral("ribbon-last-page"));

    // Icons of the sticky notes are drawn from the characters of the font, which
    // are not available everywhere. The kinds of the notes are told apart by their names.
    if (QActionGroup* stickyNoteGroup = m_actionManager->getActionGroup(PDFActionManager::CreateStickyNoteGroup))
    {
        for (QAction* action : stickyNoteGroup->actions())
        {
            Helper::replaceActionIcon(action, QStringLiteral("annot-sticky-note"));
        }
    }

    m_ribbon = new PDFRibbon(this);

    // The menu bar is deleted, when it is replaced by the ribbon (the menus were moved to the window)
    setMenuWidget(m_ribbon);

    // File menu: the options and the settings are a part of it, as there is no Tools menu
    ui->menuFile->insertAction(ui->actionQuit, ui->actionOptions);
    ui->menuFile->insertSeparator(ui->actionQuit);
    m_ribbon->setFileMenu(tr("&File"), ui->menuFile);

    // Tabs in the order of the work on a plan set: the everyday commands, markups,
    // measuring and counting, then the tools changing the file itself. The identifiers
    // of the tabs are stored in the workspace profiles, only their titles can change.
    m_ribbon->addPage("home", tr("Home"));
    m_ribbon->addPage("comment", tr("Markup"));
    m_ribbon->addPage("measure", tr("Measure"));
    m_ribbon->addPage("lighting", tr("Lighting"));
    m_ribbon->addPage("pages", tr("Pages"));
    m_ribbon->addPage("edit", tr("Edit PDF"));
    m_ribbon->addPage("forms", tr("Forms"));
    m_ribbon->addPage("convert", tr("Convert"));
    m_ribbon->addPage("protect", tr("Protect"));
    m_ribbon->addPage("view", tr("View"));
    m_ribbon->addPage("advanced", tr("Advanced"));
    m_ribbon->addPage("help", tr("Help"));

    m_navigationPaneAction = new QAction(Helper::getIcon(QStringLiteral("ribbon-navigation-pane")), tr("&Navigation Pane"), this);
    m_navigationPaneAction->setObjectName("actionNavigationPane");
    m_navigationPaneAction->setCheckable(true);
    m_navigationPaneAction->setShortcut(QKeySequence(Qt::Key_F4));
    m_navigationPaneAction->setToolTip(tr("Show or hide the pane with the page thumbnails, bookmarks and comments"));
    m_actionManager->addAdditionalAction(m_navigationPaneAction);

    m_commentsListAction = new QAction(Helper::getIcon(QStringLiteral("ribbon-comments-list")), tr("Comments &List"), this);
    m_commentsListAction->setObjectName("actionCommentsList");
    m_commentsListAction->setToolTip(tr("Show the list of all comments and markups in the navigation pane"));
    m_actionManager->addAdditionalAction(m_commentsListAction);

    m_drawingLayersAction = new QAction(Helper::getIcon(QStringLiteral("ribbon-drawing-layers")), tr("&Drawing Layers"), this);
    m_drawingLayersAction->setObjectName("actionDrawingLayers");
    m_drawingLayersAction->setToolTip(tr("Turn the layers of the drawing on and off (the layers kept by AutoCAD and other CAD programs when the sheet was plotted)"));
    m_actionManager->addAdditionalAction(m_drawingLayersAction);

    m_markupsListAction = new QAction(Helper::getIcon(QStringLiteral("ribbon-markups-list")), tr("&Markups List"), this);
    m_markupsListAction->setObjectName("actionMarkupsList");
    m_markupsListAction->setCheckable(true);
    m_markupsListAction->setShortcut(QKeySequence(Qt::ALT | Qt::Key_L));
    m_markupsListAction->setToolTip(tr("Show the table of all markups, counts and measurements of all sheets with their status, the takeoff summary and the export to CSV or PDF"));
    m_actionManager->addAdditionalAction(m_markupsListAction);

    m_assistantAction = new QAction(Helper::getIcon(QStringLiteral("ribbon-assistant")), tr("AI &Assistant"), this);
    m_assistantAction->setObjectName("actionAssistant");
    m_assistantAction->setCheckable(true);
    m_assistantAction->setToolTip(tr("Ask Claude (AI) about the open document: summaries, fixture types, notes, photometric values and code checks. "
                                     "Needs your own API key of the Claude API; the parts of the document it reads are sent to Anthropic."));
    m_actionManager->addAdditionalAction(m_assistantAction);

    m_agentConnectionAction = new QAction(Helper::getIcon(QStringLiteral("ribbon-agent-connection")), tr("A&gent Connection..."), this);
    m_agentConnectionAction->setObjectName("actionAgentConnection");
    m_agentConnectionAction->setToolTip(tr("Let AI agents (Grok Bot, Claude Desktop, Claude Code...) use the editor: count fixtures, measure, add markups and export the takeoff"));
    connect(m_agentConnectionAction, &QAction::triggered, this, [this]()
    {
        if (PDFAgentController* controller = PDFAgentController::getInstance(this))
        {
            controller->showDialog(this);
        }
        else
        {
            QMessageBox::information(this, tr("Agent Connection"), tr("The agent connection is available in the editor window with tabs."));
        }
    });
    m_actionManager->addAdditionalAction(m_agentConnectionAction);

    m_collapseRibbonAction = new QAction(Helper::getIcon(QStringLiteral("ribbon-ribbon-collapse")), tr("&Collapse the Ribbon"), this);
    m_collapseRibbonAction->setObjectName("actionCollapseRibbon");
    m_collapseRibbonAction->setCheckable(true);
    m_collapseRibbonAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_F1));
    m_collapseRibbonAction->setToolTip(tr("Show only the names of the tabs (double click on a tab does the same)"));
    connect(m_collapseRibbonAction, &QAction::triggered, m_ribbon, &PDFRibbon::setCollapsed);
    connect(m_ribbon, &PDFRibbon::collapsedChanged, m_collapseRibbonAction, &QAction::setChecked);
    m_actionManager->addAdditionalAction(m_collapseRibbonAction);

    // Shortcut for the measure tool used last
    m_measureShortcutAction = new QAction(tr("Measure (Last Used Tool)"), this);
    m_measureShortcutAction->setObjectName("actionMeasureLastUsed");
    connect(m_measureShortcutAction, &QAction::triggered, this, [this]()
    {
        if (m_lastMeasureAction)
        {
            m_lastMeasureAction->trigger();
        }
    });
    m_actionManager->addAdditionalAction(m_measureShortcutAction);

    QList<QAction*> stickyNoteActions;
    if (QActionGroup* stickyNoteGroup = m_actionManager->getActionGroup(PDFActionManager::CreateStickyNoteGroup))
    {
        stickyNoteActions = stickyNoteGroup->actions();
    }
    QList<QAction*> stampActions;
    if (QActionGroup* stampGroup = m_actionManager->getActionGroup(PDFActionManager::CreateStampGroup))
    {
        stampActions = stampGroup->actions();
    }

    // Home: the commands of a takeoff used most, grouped as the panels of a CAD program
    // and ordered as the work goes (scale, measure and count, draw, annotate, modify).
    // The groups are created here, so they keep their order, and they are filled by
    // createHomeTab, when the commands of the plugins and of the panels exist. Groups on
    // the right are reduced first in a narrow window.
    m_ribbon->getGroup("home", "file", tr("File"));
    m_ribbon->getGroup("home", "select", tr("Select"));
    m_ribbon->getGroup("home", "scale", tr("Scale"));
    m_ribbon->getGroup("home", "measure", tr("Measure"));
    m_ribbon->getGroup("home", "draw", tr("Draw"));
    m_ribbon->getGroup("home", "annotate", tr("Annotate"));
    m_ribbon->getGroup("home", "modify", tr("Modify"));
    m_ribbon->getGroup("home", "layers", tr("Layers"));
    m_ribbon->getGroup("home", "takeoff", tr("Takeoff"));
    m_ribbon->getGroup("home", "find", tr("Find"));

    // Markup: shapes first (clouds, lines, arrows), then the texts, as on a drawing
    PDFRibbonGroup* group = m_ribbon->getGroup("comment", "drawing", tr("Draw"));
    group->addActionList(Size::Large, { ui->actionCreateCloudRectangle, ui->actionCreateCloudPolygon }, true, tr("Cloud"));
    group->addLargeAction(ui->actionCreateStraightLine, tr("Line"));
    group->addLargeAction(ui->actionCreateArrow);
    group->addSmallAction(ui->actionCreatePolyline);
    group->addSmallAction(ui->actionCreateRectangle);
    group->addSmallAction(ui->actionCreateEllipse);
    group->addSmallAction(ui->actionCreatePolygon);
    group->addSmallAction(ui->actionCreateFreehandCurve, tr("Freehand"));

    group = m_ribbon->getGroup("comment", "notes", tr("Text"));
    group->addLargeAction(ui->actionInlineText, tr("Text Box"));
    group->addLargeAction(ui->actionCreateTypewriter, tr("Text"));
    group->addActionList(Size::Large, stickyNoteActions, true, tr("Sticky Note"));

    group = m_ribbon->getGroup("comment", "markup", tr("Highlight"));
    group->addLargeAction(ui->actionCreateTextHighlight);
    group->addSmallAction(ui->actionCreateTextUnderline);
    group->addSmallAction(ui->actionCreateTextStrikeout);
    group->addSmallAction(ui->actionCreateTextSquiggly, tr("Wavy Underline"));

    group = m_ribbon->getGroup("comment", "stamps", tr("Stamps"));
    m_stampMenu = new QMenu(this);
    m_stampMenu->setObjectName("ribbonStampMenu");
    m_stampMenu->addActions(stampActions);
    group->addMenu(Size::Large, tr("Stamp"), Helper::getThemedIcon(QStringLiteral("ribbon-stamp")), m_stampMenu);

    // Filled, when the tool chest is created (custom stamps manager, tool chest)
    m_ribbon->getGroup("comment", "toolchest", tr("Tool Chest"));

    group = m_ribbon->getGroup("comment", "manage", tr("Manage"));
    group->addLargeAction(m_markupsListAction);
    group->addLargeAction(m_commentsListAction);
    group->addLargeAction(ui->actionDeleteAnnotation, tr("Erase"));
    group->addLargeAction(ui->actionSaveFlattenedCopy, tr("Flatten"));

    group = m_ribbon->getGroup("comment", "compare", tr("Revisions"));
    group->addLargeAction(m_compareDocumentsAction, tr("Compare Documents"));
    group->addLargeAction(m_revisionOverlayAction, tr("Overlay Revision"));
    group->addLargeAction(m_replaceSheetsAction, tr("Replace Sheets"));
    group->addLargeAction(m_revisionChangesAction, tr("Revision Changes"));

    // Edit PDF: changes of the content of the file
    group = m_ribbon->getGroup("edit", "undo", tr("Undo"));
    group->addLargeAction(ui->actionUndo);
    group->addLargeAction(ui->actionRedo);

    group = m_ribbon->getGroup("edit", "text", tr("Copy Text"));
    group->addLargeAction(ui->actionSelectText, tr("Select Text"));
    group->addLargeAction(ui->actionSelectTable, tr("Select Table"));
    group->addSmallAction(ui->actionCopyText, tr("Copy"));
    group->addSmallAction(ui->actionSelectTextAll);
    group->addSmallAction(ui->actionDeselectText);

    group = m_ribbon->getGroup("edit", "find", tr("Find"));
    group->addSmallAction(ui->actionFindNext);
    group->addSmallAction(ui->actionFindPrevious);

    // Group of the page content editor (plugin) is in front of the links
    m_ribbon->getGroup("edit", "content", tr("Page Content"));

    group = m_ribbon->getGroup("edit", "insert", tr("Links"));
    group->addLargeAction(ui->actionCreateHyperlink, tr("Web Link"));
    group->addMenu(Size::Large, tr("Link to Page"), Helper::getThemedIcon(QStringLiteral("hyperlink")), ui->menuHyperlinkToThisPDF);
    group->addSmallAction(m_removeSheetLinksAction, tr("Remove Sheet Links"));
    group->addSmallAction(ui->actionRemoveExternalLinks, tr("Remove Web Links"));

    // Measure: filled by the measuring plugin (scale, lengths, areas, angles). The takeoff
    // items are picked first (as in PlanSwift), so their group is next to the scale and
    // keeps its labels in narrower windows (groups on the right are reduced first)
    m_ribbon->getGroup("measure", "scale", tr("Scale"));
    m_ribbon->getGroup("measure", "takeoff", tr("Takeoff"));
    m_ribbon->getGroup("measure", "measure", tr("Measure"));
    m_ribbon->getGroup("measure", "multiply", tr("Modify"));
    m_ribbon->getGroup("measure", "results", tr("Measurements"));

    // Lighting: tools made for the lighting plans (fixture count plugin)
    m_ribbon->getGroup("lighting", "count", tr("Fixture Count"));
    m_ribbon->getGroup("lighting", "spaces", tr("Spaces"));
    m_ribbon->getGroup("lighting", "legend", tr("Legend"));
    m_ribbon->getGroup("lighting", "footcandles", tr("Footcandles"));
    m_ribbon->getGroup("lighting", "schedule", tr("Schedule"));
    m_ribbon->getGroup("lighting", "wire", tr("Wire Takeoff"));

    // Pages: organizing actions are added, when the navigation pane is created
    m_ribbon->getGroup("pages", "organize", tr("Organize"));
    m_ribbon->getGroup("pages", "rotate", tr("Rotate"));

    group = m_ribbon->getGroup("pages", "drawing", tr("Drawing"));
    group->addLargeAction(m_actionManager->getAction(PDFActionManager::LevelPage), tr("Level"));
    group->addLargeAction(m_actionManager->getAction(PDFActionManager::CropAsNewPage), tr("Crop as New Page"));
    group->addSmallAction(m_actionManager->getAction(PDFActionManager::FlipPageHorizontally), tr("Flip Horizontal"));
    group->addSmallAction(m_actionManager->getAction(PDFActionManager::FlipPageVertically), tr("Flip Vertical"));

    group = m_ribbon->getGroup("pages", "workingArea", tr("Working Area"));
    group->addLargeAction(m_actionManager->getAction(PDFActionManager::WorkingArea), tr("Working Area"));
    group->addSmallAction(m_actionManager->getAction(PDFActionManager::WorkingAreaAllPages), tr("All Pages"));
    group->addSmallAction(m_actionManager->getAction(PDFActionManager::HideOutsideWorkingArea), tr("Hide Outside"));
    group->addSmallAction(m_actionManager->getAction(PDFActionManager::ClearWorkingArea), tr("Clear Area"));

    group = m_ribbon->getGroup("pages", "setup", tr("Page Setup"));
    group->addLargeAction(ui->actionPageGeometry);
    group->addLargeAction(ui->actionPrepareScannedPages, tr("Crop, Split and Deskew"));
    group->addLargeAction(m_nameSheetsAction, tr("Name Sheets"));
    group->addLargeAction(m_stitchSheetsAction, tr("Stitch Sheets"));
    group->addLargeAction(m_writeBackToSheetsAction, tr("Write Back"));

    group = m_ribbon->getGroup("pages", "design", tr("Page Design"));
    group->addLargeAction(ui->actionHeaderFooter, tr("Header/Footer"));
    group->addLargeAction(ui->actionWatermark, tr("Watermark"));
    group->addLargeAction(ui->actionBatesNumbering, tr("Bates Numbering"));
    group->addSmallAction(ui->actionInsertPageNumbers, tr("Page Numbers"));
    group->addSmallAction(ui->actionRemoveStamps, tr("Remove"));

    // Forms - groups of the form designer (plugin) are in front of the filling
    m_ribbon->getGroup("forms", "create", tr("Prepare Form"));
    m_ribbon->getGroup("forms", "field", tr("Field"));

    group = m_ribbon->getGroup("forms", "fill", tr("Fill In"));
    group->addLargeAction(m_selectToolAction, tr("Fill Form"));
    group->addLargeAction(ui->actionCreateTypewriter, tr("Text"));

    group = m_ribbon->getGroup("forms", "finish", tr("Finish"));
    group->addLargeAction(ui->actionSave);
    group->addLargeAction(ui->actionSaveFlattenedCopy, tr("Save Flattened Copy"));
    group->addLargeAction(ui->actionPrint);

    // Convert
    group = m_ribbon->getGroup("convert", "ocr", tr("Text Recognition (OCR)"));
    group->addLargeAction(ui->actionMakeSearchable, tr("Make Searchable"));
    group->addLargeAction(ui->actionRecognizeText, tr("Recognize and Review"));
    group->addSmallAction(ui->actionBatchRecognizeText, tr("Batch of Files"));
    group->addSmallAction(ui->actionManageOCRLanguages, tr("Languages"));

    group = m_ribbon->getGroup("convert", "export", tr("Export"));
    group->addLargeAction(ui->actionExport_to_Word, tr("To Word"));
    group->addLargeAction(m_exportToExcelAction, tr("To Excel"));
    group->addLargeAction(m_exportToPowerPointAction, tr("To PowerPoint"));
    group->addLargeAction(ui->actionRender_to_Images, tr("To Images"));
    group->addLargeAction(ui->actionSend_by_E_Mail, tr("E-Mail"));

    // Scanner (plugin) is in front of the optimization
    group = m_ribbon->getGroup("convert", "create", tr("Create"));
    group->addLargeAction(m_createDocumentAction, tr("From Files"));
    group->addLargeAction(m_actionManager->getAction(PDFActionManager::CreateDocumentFromSnapshot), tr("From Snapshot"));

    group = m_ribbon->getGroup("convert", "batch", tr("Batch"));
    group->addLargeAction(ui->actionBatchProcessing, tr("Batch Process"));

    group = m_ribbon->getGroup("convert", "optimize", tr("Reduce Size"));
    group->addLargeAction(ui->actionOptimize, tr("Compress File"));
    group->addLargeAction(ui->actionOptimizeImages, tr("Compress Images"));
    group->addLargeAction(ui->actionCreateBitonalDocument, tr("Black and White"));

    // Protect
    group = m_ribbon->getGroup("protect", "security", tr("Security"));
    group->addLargeAction(ui->actionEncryption, tr("Password"));
    group->addLargeAction(ui->actionSanitize, tr("Remove Hidden Data"));
    group->addLargeAction(ui->actionCertificateManager);

    // View
    group = m_ribbon->getGroup("view", "panes", tr("Show"));
    group->addLargeAction(m_navigationPaneAction);
    group->addLargeAction(ui->actionFullscreenMode, tr("Full Screen"));
    group->addLargeAction(m_splitViewAction, tr("Split View"));
    group->addLargeAction(m_planSetAction, tr("Plan Set"));

    group = m_ribbon->getGroup("view", "layout", tr("Page Layout"));
    group->addSmallAction(ui->actionPageLayoutSinglePage);
    group->addSmallAction(ui->actionPageLayoutContinuous);
    group->addSmallAction(ui->actionPageLayoutTwoPages);
    group->addSmallAction(ui->actionPageLayoutTwoColumns, tr("Two Columns"));
    group->addSmallAction(ui->actionFirstPageOnRightSide, tr("First Page on Right"));

    group = m_ribbon->getGroup("view", "zoom", tr("Zoom"));
    group->addSmallAction(ui->actionZoom_In);
    group->addSmallAction(ui->actionZoom_Out);
    group->addSmallAction(m_actionManager->getAction(PDFActionManager::ToolZoomBox));
    group->addSmallAction(ui->actionFitPage);
    group->addSmallAction(ui->actionFitWidth);
    group->addSmallAction(ui->actionFitHeight);
    group->addSmallAction(ui->actionMagnifier);
    group->addSmallAction(ui->actionRotateLeft, tr("Rotate View Left"));
    group->addSmallAction(ui->actionRotateRight, tr("Rotate View Right"));

    group = m_ribbon->getGroup("view", "navigate", tr("Go To"));
    // Small buttons in one column: the View tab has to fit a window of 1920 px without a reduced group
    group->addSmallAction(m_actionManager->getAction(PDFActionManager::GoToSheet), tr("Go to Sheet"));
    group->addSmallAction(m_actionManager->getAction(PDFActionManager::PreviousView), tr("Previous View"));
    group->addSmallAction(m_actionManager->getAction(PDFActionManager::NextView), tr("Next View"));

    group = m_ribbon->getGroup("view", "bookmarks", tr("Bookmarks"));
    group->addLargeAction(ui->actionBookmarkPage);
    group->addSmallAction(ui->actionGotoNextBookmark, tr("Next"));
    group->addSmallAction(ui->actionGotoPreviousBookmark, tr("Previous"));
    group->addMenu(Size::Small, tr("Settings"), Helper::getThemedIcon(QStringLiteral("settings")), ui->menuBookmarkSettings);

    group = m_ribbon->getGroup("view", "display", tr("Display"));
    group->addSmallAction(ui->actionColorInvert, tr("Inverted Colors"));
    group->addSmallAction(ui->actionColorGrayscale, tr("Grayscale"));
    group->addSmallAction(ui->actionColorHighContrast, tr("High Contrast"));
    group->addSmallAction(ui->actionColorBitonal, tr("Monochromatic"));
    group->addSmallAction(ui->actionColorCustom, tr("Custom Colors"));
    group->addSmallAction(m_actionManager->getAction(PDFActionManager::DimDrawing), tr("Dim Drawing"));
    group->addMenu(Size::Small, tr("Rendering"), Helper::getThemedIcon(QStringLiteral("rendering")), ui->menuRendering_Options);


    // Advanced
    group = m_ribbon->getGroup("advanced", "tools", tr("Tools"));
    group->addLargeAction(ui->actionExtractImage);

    group = m_ribbon->getGroup("advanced", "document", tr("Document"));
    group->addLargeAction(ui->actionProperties);
    group->addLargeAction(ui->actionRendering_Errors);
    group->addLargeAction(ui->actionAutomaticDocumentRefresh, tr("Automatic Refresh"));

    m_developerGroup = m_ribbon->getGroup("advanced", "developer", tr("Developer"));
    m_developerGroup->addSmallAction(ui->actionShow_Text_Blocks);
    m_developerGroup->addSmallAction(ui->actionShow_Text_Lines);

    // Help
    group = m_ribbon->getGroup("help", "settings", tr("Settings"));
    group->addLargeAction(ui->actionOptions);
    group->addLargeAction(ui->actionResetToFactorySettings, tr("Factory Settings"));
    group->addLargeAction(m_agentConnectionAction, tr("Agent Connection"));

    group = m_ribbon->getGroup("help", "about", tr("About"));
    group->addLargeAction(ui->actionAbout);
    group->addLargeAction(m_checkForUpdatesAction, tr("Updates"));
    group->addLargeAction(ui->actionGetSource);
    group->addLargeAction(ui->actionBecomeASponsor, tr("Sponsor"));

    setRibbonShortcuts();
}

void PDFEditorMainWindow::createHomeTab()
{
    using Size = PDFRibbonButton::Size;
    using Helper = PDFEditorMainWindowHelper;

    // Commands of the plugins, which are not loaded, are left out
    auto pluginAction = [this](const char* name) -> QAction*
    {
        return m_pluginActions.value(QLatin1String(name), nullptr);
    };

    // A button for the tools of one kind: it starts the tool used last and lists the others
    auto addTools = [&pluginAction](PDFRibbonGroup* group, Size size, const QString& text, std::initializer_list<const char*> names)
    {
        QList<QAction*> actions;
        for (const char* name : names)
        {
            if (QAction* action = pluginAction(name))
            {
                actions << action;
            }
        }

        if (actions.size() > 1)
        {
            group->addActionList(size, actions, true, text);
        }
        else if (!actions.isEmpty() && size == Size::Large)
        {
            group->addLargeAction(actions.front(), text);
        }
        else if (!actions.isEmpty())
        {
            group->addSmallAction(actions.front(), text);
        }
    };

    QList<QAction*> stickyNoteActions;
    if (QActionGroup* stickyNoteGroup = m_actionManager->getActionGroup(PDFActionManager::CreateStickyNoteGroup))
    {
        stickyNoteActions = stickyNoteGroup->actions();
    }

    // The file commands are small, Save is also above the ribbon and all of them in the File menu
    PDFRibbonGroup* group = m_ribbon->getGroup("home", "file", tr("File"));
    group->addSmallAction(ui->actionOpen);
    group->addActionList(Size::Small, { ui->actionSave, ui->actionSave_As, ui->actionSaveFlattenedCopy }, false);
    group->addSmallAction(ui->actionPrint);

    // Select is the state without a tool, as the pick cursor of a CAD program. Pan
    // only moves the sheet, nothing on it can be picked.
    group = m_ribbon->getGroup("home", "select", tr("Select"));
    group->addLargeAction(m_selectToolAction, tr("Select"));
    group->addSmallAction(m_panToolAction, tr("Pan"));
    group->addActionList(Size::Small, { ui->actionSelectText, ui->actionScreenshot });
    group->addSmallAction(m_actionManager->getAction(PDFActionManager::ToolZoomBox));

    // The scale comes before the measuring: a sheet without a scale measures nothing
    group = m_ribbon->getGroup("home", "scale", tr("Scale"));
    group->addSmallAction(pluginAction("dimensiontool_ScaleAction"), tr("Drawing Scale"));
    group->addSmallAction(pluginAction("dimensiontool_CalibrateAction"), tr("Calibrate"));
    group->addSmallAction(pluginAction("dimensiontool_AutoScaleAction"), tr("Auto Scale"));

    group = m_ribbon->getGroup("home", "measure", tr("Measure"));
    addTools(group, Size::Large, tr("Length"), { "dimensiontool_LinearAction", "dimensiontool_LinearHorizontalAction", "dimensiontool_LinearVerticalAction" });
    addTools(group, Size::Large, tr("Polyline"), { "dimensiontool_PolylineAction" });
    addTools(group, Size::Large, tr("Area"), { "dimensiontool_AreaAction", "dimensiontool_RectangleAreaAction", "dimensiontool_AreaWithCutoutsAction" });
    group->addLargeAction(pluginAction("fixturecount_CountAction"), tr("Count"));
    group->addSmallAction(pluginAction("fixturecount_FindSimilarAction"), tr("Find Similar"));
    addTools(group, Size::Small, tr("Dynamic Fill"), { "dimensiontool_DynamicFillAction" });
    addTools(group, Size::Small, tr("Perimeter"), { "dimensiontool_PerimeterAction", "dimensiontool_RectanglePerimeterAction" });

    group = m_ribbon->getGroup("home", "draw", tr("Draw"));
    group->addActionList(Size::Large, { ui->actionCreateCloudRectangle, ui->actionCreateCloudPolygon }, true, tr("Cloud"));
    group->addLargeAction(ui->actionCreateStraightLine, tr("Line"));
    group->addSmallAction(ui->actionCreateArrow);
    group->addSmallAction(ui->actionCreatePolyline);
    QList<QAction*> shapeActions = { ui->actionCreateRectangle, ui->actionCreateEllipse, ui->actionCreatePolygon, ui->actionCreateFreehandCurve };
    if (QAction* circleAction = m_cadInterface ? m_cadInterface->getAction(QStringLiteral("actionCreateCircle")) : nullptr)
    {
        shapeActions.insert(1, circleAction);
    }
    group->addActionList(Size::Small, shapeActions);

    group = m_ribbon->getGroup("home", "annotate", tr("Annotate"));
    group->addLargeAction(ui->actionInlineText, tr("Text Box"));
    group->addSmallAction(ui->actionCreateTypewriter, tr("Text"));
    group->addActionList(Size::Small, stickyNoteActions, true, tr("Sticky Note"));
    group->addActionList(Size::Small, { ui->actionCreateTextHighlight, ui->actionCreateTextUnderline, ui->actionCreateTextStrikeout, ui->actionCreateTextSquiggly });

    // Commands changing the markups, which are on the sheet, as the Modify panel of
    // a CAD program: small buttons in rows of three. Copy and Multiply (more copies in
    // a row or a grid) share a button, and so do Rotate, Mirror and Scale, it starts the
    // one used last. Round Corners is on Measure > Modify.
    auto cadAction = [this](const char* name) -> QAction*
    {
        return m_cadInterface ? m_cadInterface->getAction(QLatin1String(name)) : nullptr;
    };

    group = m_ribbon->getGroup("home", "modify", tr("Modify"));
    group->addSmallAction(cadAction("actionCadMove"));
    QAction* copyAction = cadAction("actionCadCopy");
    QAction* multiplyAction = pluginAction("dimensiontool_MultiplyAction");
    if (copyAction && multiplyAction)
    {
        group->addActionList(Size::Small, { copyAction, multiplyAction });
    }
    else
    {
        group->addSmallAction(copyAction ? copyAction : multiplyAction);
    }
    QList<QAction*> turnActions;
    for (const char* name : { "actionCadRotate", "actionCadMirror", "actionCadScale" })
    {
        if (QAction* action = cadAction(name))
        {
            turnActions << action;
        }
    }
    if (!turnActions.isEmpty())
    {
        group->addActionList(Size::Small, turnActions);
    }
    if (QAction* eraseAction = cadAction("actionCadErase"))
    {
        group->addSmallAction(eraseAction);
    }
    else
    {
        group->addSmallAction(ui->actionDeleteAnnotation, tr("Erase"));
    }
    if (cadAction("actionCadTrim"))
    {
        group->addActionList(Size::Small, { cadAction("actionCadTrim"), cadAction("actionCadTrimEdges") }, false);
    }
    group->addSmallAction(pluginAction("dimensiontool_OffsetAction"), tr("Offset"));

    group = m_ribbon->getGroup("home", "layers", tr("Layers"));
    if (m_markupLayersController)
    {
        group->addMenu(Size::Small, tr("Markup Layers"), Helper::getThemedIcon(QStringLiteral("ribbon-markup-layers")), m_markupLayersController->getLayersMenu());
    }
    group->addSmallAction(m_drawingLayersAction, tr("Drawing Layers"));

    // Panels of the takeoff. The last two groups only show panels, they are the first
    // to lose the names of their buttons in a narrow window.
    group = m_ribbon->getGroup("home", "takeoff", tr("Takeoff"));
    group->addSmallAction(m_takeoffItemsAction, tr("Takeoff Items"));
    group->addSmallAction(m_markupsListAction);
    group->addSmallAction(pluginAction("fixturecount_ShowPanelAction"), tr("Count Panel"));

    // Find in the text of the sheets, and the assistant answering questions about them
    group = m_ribbon->getGroup("home", "find", tr("Find"));
    group->addSmallAction(ui->actionFind);
    if (m_advancedFindDockWidget)
    {
        group->addSmallAction(m_advancedFindDockWidget->toggleViewAction(), tr("Advanced Find"));
    }
    group->addSmallAction(m_assistantAction, tr("AI Assistant"));
}

void PDFEditorMainWindow::setRibbonShortcuts()
{
    // Shortcuts follow the common conventions of PDF applications, so habits carry
    // over. Single letter shortcuts do not interfere with typing into form fields,
    // the form editor overrides them. Shortcuts changed by the user (Options) are
    // restored after this.
    ui->actionZoom_In->setShortcuts({ QKeySequence::ZoomIn, QKeySequence(Qt::CTRL | Qt::Key_Equal) });
    ui->actionZoom_Out->setShortcuts({ QKeySequence::ZoomOut });
    ui->actionFitPage->setShortcuts({ QKeySequence(Qt::CTRL | Qt::Key_0) });
    ui->actionFitWidth->setShortcuts({ QKeySequence(Qt::CTRL | Qt::Key_2), QKeySequence(Qt::Key_W) });
    ui->actionFitHeight->setShortcuts({ QKeySequence(Qt::CTRL | Qt::Key_3) });

    // Ctrl+1..5 are used by the zoom commands above, the page layout is
    // changed by the buttons of the status bar.
    ui->actionPageLayoutSinglePage->setShortcut(QKeySequence());
    ui->actionPageLayoutContinuous->setShortcut(QKeySequence());
    ui->actionPageLayoutTwoPages->setShortcut(QKeySequence());
    ui->actionPageLayoutTwoColumns->setShortcut(QKeySequence());
    ui->actionFirstPageOnRightSide->setShortcut(QKeySequence());

    m_panToolAction->setShortcut(QKeySequence(Qt::Key_H));
    ui->actionSelectText->setShortcut(QKeySequence(Qt::Key_V));
    m_measureShortcutAction->setShortcut(QKeySequence(Qt::Key_D));

    // Single keys are the names of the commands in AutoCAD, which a key typed in the page
    // starts through the command line (PDFCommandLine): L line, C circle, T text, M move,
    // E erase. The commands, which had the keys of other AutoCAD commands, are typed by
    // their names (PL polyline, RC cloud, SK sketch), D measures by the last used tool, see PDFCadInterface.
    ui->actionInlineText->setShortcut(QKeySequence(Qt::Key_T));
    ui->actionStickyNoteComment->setShortcut(QKeySequence(Qt::Key_N));
    ui->actionCreateStraightLine->setShortcut(QKeySequence(Qt::Key_L));
    ui->actionCreateRectangle->setShortcut(QKeySequence(Qt::Key_R));
}

void PDFEditorMainWindow::createRibbonStatusBar()
{
    using Helper = PDFEditorMainWindowHelper;

    QStatusBar* bar = statusBar();
    bar->setObjectName("ribbonStatusBar");

    // Widgets of the status bar, which are hidden, when a message would be cut off by them
    QList<QWidget*> navigationWidgets;
    QList<QWidget*> pageLayoutWidgets;
    QList<QWidget*> zoomButtonWidgets;
    QList<QWidget*> zoomSliderWidgets;

    auto addStatusBarWidget = [bar](QWidget* widget, QList<QWidget*>* hiddenWidgets = nullptr)
    {
        bar->addPermanentWidget(widget);
        if (hiddenWidgets)
        {
            hiddenWidgets->append(widget);
        }
    };

    // Page navigation
    addStatusBarWidget(Helper::createStatusBarSeparator(bar));
    addStatusBarWidget(Helper::createStatusBarButton(m_actionManager->getAction(PDFActionManager::PreviousView), bar), &navigationWidgets);
    addStatusBarWidget(Helper::createStatusBarButton(m_actionManager->getAction(PDFActionManager::NextView), bar), &navigationWidgets);
    addStatusBarWidget(Helper::createStatusBarButton(ui->actionGoToDocumentStart, bar), &navigationWidgets);
    addStatusBarWidget(Helper::createStatusBarButton(ui->actionGoToPreviousPage, bar));
    addStatusBarWidget(m_pageNumberSpinBox);
    addStatusBarWidget(m_pageNumberLabel);
    addStatusBarWidget(Helper::createStatusBarButton(ui->actionGoToNextPage, bar));
    addStatusBarWidget(Helper::createStatusBarButton(ui->actionGoToDocumentEnd, bar), &navigationWidgets);
    m_pageNumberSpinBox->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_pageNumberSpinBox->setFixedWidth(pdf::PDFWidgetUtils::scaleDPI_x(m_pageNumberSpinBox, 52));
    m_pageNumberSpinBox->setToolTip(tr("Current page"));

    // Page layout
    addStatusBarWidget(Helper::createStatusBarSeparator(bar), &pageLayoutWidgets);
    addStatusBarWidget(Helper::createStatusBarButton(ui->actionPageLayoutSinglePage, bar), &pageLayoutWidgets);
    addStatusBarWidget(Helper::createStatusBarButton(ui->actionPageLayoutContinuous, bar), &pageLayoutWidgets);
    addStatusBarWidget(Helper::createStatusBarButton(ui->actionPageLayoutTwoPages, bar), &pageLayoutWidgets);

    // Zoom
    addStatusBarWidget(Helper::createStatusBarSeparator(bar));
    addStatusBarWidget(Helper::createStatusBarButton(ui->actionFitPage, bar), &zoomButtonWidgets);
    addStatusBarWidget(Helper::createStatusBarButton(ui->actionFitWidth, bar), &zoomButtonWidgets);
    addStatusBarWidget(Helper::createStatusBarButton(ui->actionZoom_Out, bar), &zoomSliderWidgets);

    m_zoomSlider = new QSlider(Qt::Horizontal, bar);
    m_zoomSlider->setObjectName("zoomSlider");
    m_zoomSlider->setRange(0, Helper::ZOOM_SLIDER_STEPS);
    m_zoomSlider->setFixedWidth(pdf::PDFWidgetUtils::scaleDPI_x(m_zoomSlider, 110));
    m_zoomSlider->setFocusPolicy(Qt::NoFocus);
    m_zoomSlider->setToolTip(tr("Zoom"));
    connect(m_zoomSlider, &QSlider::valueChanged, this, &PDFEditorMainWindow::onZoomSliderValueChanged);
    addStatusBarWidget(m_zoomSlider, &zoomSliderWidgets);

    addStatusBarWidget(Helper::createStatusBarButton(ui->actionZoom_In, bar), &zoomSliderWidgets);
    addStatusBarWidget(m_pageZoomSpinBox);
    m_pageZoomSpinBox->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_pageZoomSpinBox->setDecimals(0);
    m_pageZoomSpinBox->setFixedWidth(pdf::PDFWidgetUtils::scaleDPI_x(m_pageZoomSpinBox, 58));
    m_pageZoomSpinBox->setToolTip(tr("Zoom"));

    // A long message (hint of a tool) is not cut off in a narrow window: the page layout
    // buttons are hidden first, then the zoom slider, the fit buttons and the buttons
    // of the first and last page. Page number and zoom value stay visible.
    PDFStatusBarMessageFitter* messageFitter = new PDFStatusBarMessageFitter(bar);
    messageFitter->setObjectName("statusBarMessageFitter");
    messageFitter->addWidgets(pageLayoutWidgets);
    messageFitter->addWidgets(zoomSliderWidgets);
    messageFitter->addWidgets(zoomButtonWidgets);
    messageFitter->addWidgets(navigationWidgets);

    updateZoomSlider();
}

void PDFEditorMainWindow::createWorkspace()
{
    // Quick access toolbar (Save, Undo and Redo by default), keyboard shortcuts and profiles.
    // All buttons of the ribbon exist now (plugins have placed their buttons).
    m_workspaceController = new PDFWorkspaceController(this, m_ribbon, m_actionManager);
    m_workspaceController->initialize();

    const std::vector<QAction*> workspaceActions = { m_workspaceController->getCustomizeQuickAccessAction(),
                                                     m_workspaceController->getShortcutsAction(),
                                                     m_workspaceController->getSaveProfileAction(),
                                                     m_workspaceController->getManageProfilesAction() };
    for (QAction* action : workspaceActions)
    {
        m_actionManager->addAdditionalAction(action);
    }
    m_actionManager->recordDefaultShortcuts();
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    PDFActionManager::readShortcuts(settings, workspaceActions);

    PDFRibbonGroup* group = m_ribbon->getGroup("help", "settings", tr("Settings"));
    group->addSmallAction(m_workspaceController->getCustomizeQuickAccessAction(), tr("Quick Access"));
    group->addSmallAction(m_workspaceController->getShortcutsAction(), tr("Shortcuts"));
    group->addMenu(PDFRibbonButton::Size::Small, tr("Profiles"), PDFEditorMainWindowHelper::getThemedIcon(QStringLiteral("ribbon-profiles")), m_workspaceController->getProfilesMenu());
}

void PDFEditorMainWindow::finishRibbon()
{
    // The toolbar of the classic layout can be shown by the restored state of the window
    ui->mainToolBar->hide();

    // There is no menu bar, so the shortcuts of the actions work only, if the actions
    // belong to the window. Shortcuts limited to a widget stay with their widgets.
    for (QAction* action : m_actionManager->getActions())
    {
        if (action && action->shortcutContext() == Qt::WindowShortcut && !actions().contains(action))
        {
            addAction(action);
        }
    }

    m_navigationPaneAction->setEnabled(false);
    m_sidebarDockWidget->show();
    onNavigationCollapsedChanged(m_sidebarWidget->isNavigationCollapsed());

    setStyleSheet(PDFRibbon::createStyleSheet(pdf::PDFWidgetUtils::isDarkTheme()));
}

void PDFEditorMainWindow::onNavigationCollapsedChanged(bool collapsed)
{
    if (!m_sidebarDockWidget || !m_sidebarWidget)
    {
        return;
    }

    const int stripWidth = m_sidebarWidget->getNavigationStripWidth();

    if (collapsed)
    {
        if (m_sidebarDockWidget->width() > stripWidth)
        {
            m_sidebarWidth = m_sidebarDockWidget->width();
        }

        m_sidebarDockWidget->setFixedWidth(stripWidth);
    }
    else
    {
        m_sidebarDockWidget->setMinimumWidth(stripWidth + pdf::PDFWidgetUtils::scaleDPI_x(this, 120));
        m_sidebarDockWidget->setMaximumWidth(QWIDGETSIZE_MAX);

        const int defaultWidth = stripWidth + pdf::PDFWidgetUtils::scaleDPI_x(this, 220);
        resizeDocks({ m_sidebarDockWidget }, { qMax(m_sidebarWidth, defaultWidth) }, Qt::Horizontal);
    }

    if (m_navigationPaneAction)
    {
        m_navigationPaneAction->setChecked(!collapsed);
    }
}

void PDFEditorMainWindow::onCommentsListTriggered()
{
    if (m_sidebarWidget->isEmpty(PDFSidebarWidget::Notes))
    {
        statusBar()->showMessage(tr("The document has no comments."), 5000);
        return;
    }

    m_sidebarWidget->setNavigationCollapsed(false);
    m_sidebarWidget->selectPage(PDFSidebarWidget::Notes);
}

void PDFEditorMainWindow::onDrawingLayersTriggered()
{
    if (m_sidebarWidget->isEmpty(PDFSidebarWidget::OptionalContent))
    {
        statusBar()->showMessage(tr("This drawing has no layers. A sheet has layers only when the CAD program kept them in the PDF."), 8000);
        return;
    }

    m_sidebarWidget->setNavigationCollapsed(false);
    m_sidebarWidget->selectPage(PDFSidebarWidget::OptionalContent);
}

void PDFEditorMainWindow::onZoomSliderValueChanged(int value)
{
    if (m_isLoadingUI)
    {
        return;
    }

    m_programController->getPdfWidget()->getDrawWidgetProxy()->zoom(PDFEditorMainWindowHelper::getZoomFromSlider(value));
}

void PDFEditorMainWindow::updateZoomSlider()
{
    if (m_zoomSlider && m_programController->getPdfWidget())
    {
        QSignalBlocker blocker(m_zoomSlider);
        m_zoomSlider->setValue(PDFEditorMainWindowHelper::getSliderFromZoom(m_programController->getPdfWidget()->getDrawWidgetProxy()->getZoom()));
    }
}

void PDFEditorMainWindow::updateSelectToolAction()
{
    if (!m_selectToolAction)
    {
        return;
    }

    pdf::PDFToolManager* toolManager = m_programController->getToolManager();
    m_selectToolAction->setChecked(!toolManager || !toolManager->getActiveTool());
}

void PDFEditorMainWindow::makeTabsOfStackedPanels()
{
    // Older versions stacked the panels on the right side, their layout was restored from
    // the settings. It is changed once, a layout arranged by the user later is kept.
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("UserInterface");
    if (!settings.value("panelsAsTabs", false).toBool())
    {
        pdf::PDFWidgetUtils::tabifyPanels(this, Qt::RightDockWidgetArea);
        settings.setValue("panelsAsTabs", true);
    }
}

void PDFEditorMainWindow::onActiveToolChanged()
{
    pdf::PDFToolManager* toolManager = m_programController->getToolManager();
    const pdf::PDFWidgetTool* activeTool = toolManager ? toolManager->getActiveTool() : nullptr;

    if (!activeTool)
    {
        // Help of a stopped tool would tell the user to do something, which has no effect
        if (!m_toolHelpMessage.isEmpty() && statusBar()->currentMessage() == m_toolHelpMessage)
        {
            statusBar()->clearMessage();
        }
        m_toolHelpMessage.clear();
        return;
    }

    m_toolHelpMessage = statusBar()->currentMessage();

    // The buttons of the ribbon do not take the focus, so it stays in a panel (thumbnails,
    // for example) and the keys of the tool (Esc, Enter, a typed length) would not
    // reach the page until it is clicked. Find has its own dialog.
    if (activeTool != toolManager->getFindTextTool())
    {
        m_programController->getPdfWidget()->getDrawWidget()->getWidget()->setFocus(Qt::OtherFocusReason);
    }
}

void PDFEditorMainWindow::onSelectToolTriggered()
{
    if (pdf::PDFToolManager* toolManager = m_programController->getToolManager())
    {
        toolManager->setActiveTool(nullptr);
    }

    // Select is the state without an active tool, it cannot be unchecked by clicking
    updateSelectToolAction();
}

bool PDFEditorMainWindow::isClassicLayoutEnabled()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("UserInterface");
    return settings.value("classicLayout", false).toBool();
}

void PDFEditorMainWindow::setClassicLayoutEnabled(bool enabled)
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("UserInterface");
    settings.setValue("classicLayout", enabled);
}

void PDFEditorMainWindow::onClassicLayoutToggled(bool checked)
{
    setClassicLayoutEnabled(checked);
    QMessageBox::information(this, tr("Toolbars and Menus"), tr("The change takes effect after the application is restarted."));
}

QMenu* PDFEditorMainWindow::addPluginUserInterface(pdf::PDFPlugin* plugin,
                                                   const QString& pluginName,
                                                   const std::vector<QAction*>& toolbarActions,
                                                   bool& toolbarActionsPlaced)
{
    if (m_isClassicLayout || !m_ribbon)
    {
        return IMainWindow::addPluginUserInterface(plugin, pluginName, toolbarActions, toolbarActionsPlaced);
    }

    using Helper = PDFEditorMainWindowHelper;
    using Size = PDFRibbonButton::Size;

    // Plugins have no toolbars and no menus of their own, their actions are on the ribbon
    toolbarActionsPlaced = true;

    const std::vector<QAction*> actions = plugin->getActions();
    const QString pluginTitle = PDFRibbonButton::getCleanText(plugin->getPluginMenuName());

    // The Home tab is filled with the commands used most, when all plugins are loaded
    for (QAction* action : actions)
    {
        if (action && !action->objectName().isEmpty())
        {
            m_pluginActions.insert(action->objectName(), action);
        }
    }
    const QIcon moreIcon = Helper::getThemedIcon(QStringLiteral("ribbon-comments-list"));

    if (pluginName == QLatin1String("Dimensions"))
    {
        Helper::setActionIcon(Helper::findAction(actions, "dimensiontool_ScalePerSheetAction"), QStringLiteral("ribbon-scale-sheet"));
        Helper::setActionIcon(Helper::findAction(actions, "dimensiontool_SnapToDrawingAction"), QStringLiteral("ribbon-snap"));

        // Tools of one kind share a button with a list (the button starts the tool used last), so the
        // buttons keep their names on usual screens. All tools side by side were only a set of icons.
        struct MeasureButton
        {
            Size size = Size::Small;
            QString text;
            QStringList names;
        };
        const std::vector<MeasureButton> measureButtons = {
            { Size::Large, tr("Length"), { "dimensiontool_LinearAction", "dimensiontool_LinearHorizontalAction", "dimensiontool_LinearVerticalAction" } },
            { Size::Large, tr("Polyline"), { "dimensiontool_PolylineAction" } },
            { Size::Large, tr("Area"), { "dimensiontool_AreaAction", "dimensiontool_RectangleAreaAction", "dimensiontool_AreaWithCutoutsAction" } },
            { Size::Large, tr("Dynamic Fill"), { "dimensiontool_DynamicFillAction" } },
            { Size::Small, tr("Perimeter"), { "dimensiontool_PerimeterAction", "dimensiontool_RectanglePerimeterAction" } },
            { Size::Small, tr("Circle"), { "dimensiontool_CircleRadiusAction", "dimensiontool_CircleDiameterAction", "dimensiontool_ArcAction" } },
            { Size::Small, tr("Angle"), { "dimensiontool_AngleAction" } } };

        QStringList measureTools;
        for (const MeasureButton& measureButton : measureButtons)
        {
            measureTools << measureButton.names;
        }

        std::vector<QAction*> remainingActions = actions;
        const QHash<QString, QString> texts = { { "dimensiontool_CalibrateAction", tr("Calibrate") },
                                                { "dimensiontool_ScaleRegionAction", tr("Scale Region") },
                                                { "dimensiontool_ShowScaleRegionsAction", tr("Show Regions") },
                                                { "dimensiontool_ScaleAction", tr("Drawing Scale") },
                                                { "dimensiontool_AutoScaleAction", tr("Auto Scale") },
                                                { "dimensiontool_ScalePerSheetAction", tr("This Sheet Only") },
                                                { "dimensiontool_ShowDimensionsAction", tr("Show") },
                                                { "dimensiontool_ExportAction", tr("Export") },
                                                { "dimensiontool_ConvertToAnnotationsAction", tr("Save as Markups") },
                                                { "dimensiontool_ClearDimensionsAction", tr("Clear") } };

        Helper::placeActions(m_ribbon->getGroup("measure", "scale", tr("Scale")), remainingActions,
                             { "dimensiontool_CalibrateAction", "dimensiontool_ScaleAction", "dimensiontool_ScaleRegionAction" },
                             { "dimensiontool_AutoScaleAction", "dimensiontool_ScalePerSheetAction", "dimensiontool_SnapToDrawingAction", "dimensiontool_ShowScaleRegionsAction" }, texts);
        PDFRibbonGroup* measureGroup = m_ribbon->getGroup("measure", "measure", tr("Measure"));
        for (const MeasureButton& measureButton : measureButtons)
        {
            QList<QAction*> buttonActions;
            for (const QString& name : measureButton.names)
            {
                if (QAction* action = Helper::findAction(actions, name.toLatin1().constData()))
                {
                    buttonActions << action;
                    std::erase(remainingActions, action);
                }
            }

            if (buttonActions.size() > 1)
            {
                measureGroup->addActionList(measureButton.size, buttonActions, true, measureButton.text);
            }
            else if (!buttonActions.isEmpty() && measureButton.size == Size::Large)
            {
                measureGroup->addLargeAction(buttonActions.front(), measureButton.text);
            }
            else if (!buttonActions.isEmpty())
            {
                measureGroup->addSmallAction(buttonActions.front(), measureButton.text);
            }
        }
        Helper::placeActions(m_ribbon->getGroup("measure", "multiply", tr("Modify")), remainingActions,
                             { "dimensiontool_MultiplyAction", "dimensiontool_DrawingLineAction" },
                             { "dimensiontool_OffsetAction", "dimensiontool_RoundCornersAction", "dimensiontool_ConvertMarkupAction",
                               "dimensiontool_JoistsAction", "dimensiontool_GridAction" },
                             { { "dimensiontool_MultiplyAction", tr("Multiply") },
                               { "dimensiontool_DrawingLineAction", tr("Pick Line") },
                               { "dimensiontool_JoistsAction", tr("Joists") },
                               { "dimensiontool_GridAction", tr("Grid") },
                               { "dimensiontool_OffsetAction", tr("Offset") },
                               { "dimensiontool_RoundCornersAction", tr("Round Corners") },
                               { "dimensiontool_ConvertMarkupAction", tr("Convert To") } });
        Helper::placeActions(m_ribbon->getGroup("measure", "takeoff", tr("Takeoff")), remainingActions,
                             { "dimensiontool_AutoTakeoffAction", "dimensiontool_EarthworkAction" }, { },
                             { { "dimensiontool_AutoTakeoffAction", tr("Auto Takeoff") }, { "dimensiontool_EarthworkAction", tr("Earthwork") } });
        Helper::placeActions(m_ribbon->getGroup("measure", "results", tr("Measurements")), remainingActions,
                             { "dimensiontool_ShowDimensionsAction", "dimensiontool_ExportAction" },
                             { "dimensiontool_ConvertToAnnotationsAction", "dimensiontool_ClearDimensionsAction", "dimensiontool_SettingsAction" }, texts);
        Helper::placeRemainingActions(m_ribbon->getGroup("measure", "results", tr("Measurements")), remainingActions, tr("More"), moreIcon);

        // Ways to draw a takeoff item of a kind, the measurements of these tools get the item
        m_takeoffLengthActions.clear();
        m_takeoffAreaActions.clear();
        for (const char* name : { "dimensiontool_PolylineAction", "dimensiontool_LinearAction", "dimensiontool_ArcAction",
                                  "dimensiontool_LinearHorizontalAction", "dimensiontool_LinearVerticalAction" })
        {
            m_takeoffLengthActions.emplace_back(Helper::findAction(actions, name));
        }
        for (const char* name : { "dimensiontool_AreaAction", "dimensiontool_RectangleAreaAction", "dimensiontool_AreaWithCutoutsAction",
                                  "dimensiontool_DynamicFillAction", "dimensiontool_CircleRadiusAction", "dimensiontool_CircleDiameterAction" })
        {
            m_takeoffAreaActions.emplace_back(Helper::findAction(actions, name));
        }
        updateTakeoffMeasureActions();

        // Measure tool used last is activated by the shortcut
        for (const QString& name : measureTools)
        {
            if (QAction* action = Helper::findAction(actions, name.toLatin1().constData()))
            {
                if (!m_lastMeasureAction)
                {
                    m_lastMeasureAction = action;
                }

                connect(action, &QAction::triggered, this, [this, action]() { m_lastMeasureAction = action; });
            }
        }
    }
    else if (pluginName == QLatin1String("FixtureCount"))
    {
        std::vector<QAction*> remainingActions = actions;
        PDFRibbonGroup* group = m_ribbon->getGroup("lighting", "count", tr("Fixture Count"));
        Helper::placeActions(group, remainingActions,
                             { "fixturecount_CountAction", "fixturecount_FindSimilarAction", "fixturecount_ShowPanelAction", "fixturecount_ExportAction" }, { "fixturecount_FindAllSheetsAction", "fixturecount_SameTagAction" },
                             { { "fixturecount_CountAction", tr("Count") }, { "fixturecount_ShowPanelAction", tr("Count Panel") }, { "fixturecount_ExportAction", tr("Export") },
                               { "fixturecount_FindAllSheetsAction", tr("All Sheets") }, { "fixturecount_SameTagAction", tr("Same Tag") } });

        // Lighting tools of the same plugin have their own groups on the Lighting tab
        Helper::placeActions(m_ribbon->getGroup("lighting", "spaces", tr("Spaces")), remainingActions,
                             { "lighting_SpaceAction" }, { "lighting_RenameSpaceAction" },
                             { { "lighting_SpaceAction", tr("Space") }, { "lighting_RenameSpaceAction", tr("Rename") } });
        Helper::placeActions(m_ribbon->getGroup("lighting", "legend", tr("Legend")), remainingActions,
                             { "lighting_PlaceSheetLegendAction", "lighting_PlaceSetLegendAction" }, { "lighting_UpdateTablesAction" },
                             { { "lighting_PlaceSheetLegendAction", tr("Sheet Legend") }, { "lighting_PlaceSetLegendAction", tr("Set Legend") },
                               { "lighting_UpdateTablesAction", tr("Update Tables") } });
        Helper::placeActions(m_ribbon->getGroup("lighting", "footcandles", tr("Footcandles")), remainingActions,
                             { "lighting_FootcandleStatsAction", "lighting_CodeCheckAction" }, { },
                             { { "lighting_FootcandleStatsAction", tr("Grid Stats") }, { "lighting_CodeCheckAction", tr("Code Check") } });
        Helper::placeActions(m_ribbon->getGroup("lighting", "schedule", tr("Schedule")), remainingActions,
                             { "lighting_ReadScheduleAction", "lighting_ScheduleCheckAction", "lighting_PlanReviewAction", "lighting_SubmittalPackageAction" }, { },
                             { { "lighting_ReadScheduleAction", tr("Read Schedule") }, { "lighting_ScheduleCheckAction", tr("Check Plan") }, { "lighting_SubmittalPackageAction", tr("Submittal") },
                               { "lighting_PlanReviewAction", tr("Review Checks") } });
        Helper::placeActions(m_ribbon->getGroup("lighting", "wire", tr("Wire Takeoff")), remainingActions,
                             { "lighting_WireRunAction", "lighting_WireTakeoffAction" }, { },
                             { { "lighting_WireRunAction", tr("Wire Run") }, { "lighting_WireTakeoffAction", tr("Takeoff") } });
        Helper::placeRemainingActions(group, remainingActions, tr("More"), moreIcon);
    }
    else if (pluginName == QLatin1String("Editor"))
    {
        std::vector<QAction*> remainingActions = actions;
        PDFRibbonGroup* group = m_ribbon->getGroup("edit", "content", tr("Page Content"));
        Helper::placeActions(group, remainingActions, { "editortool_editPageTextAction", "editortool_activateAction", "editortool_createTextAction" }, { "editortool_addPageTextAction", "editortool_replacePageTextAction" },
                             { { "editortool_editPageTextAction", tr("Edit Text") }, { "editortool_addPageTextAction", tr("Add Text") }, { "editortool_replacePageTextAction", tr("Replace Text") } });
        Helper::placeRemainingActions(group, remainingActions, tr("Insert"), Helper::getThemedIcon(QStringLiteral("annot-polygon")), { "editortool_undoAction", "editortool_redoAction", "editortool_clearAction" });
        Helper::placeActions(group, remainingActions, { }, { "editortool_undoAction", "editortool_redoAction", "editortool_clearAction" });
    }
    else if (pluginName == QLatin1String("FormDesigner"))
    {
        std::vector<QAction*> remainingActions = actions;
        Helper::placeActions(m_ribbon->getGroup("forms", "create", tr("Prepare Form")), remainingActions,
                             { "formdesigner_SelectFieldsAction", "formdesigner_TextFieldAction", "formdesigner_CheckBoxAction", "formdesigner_DetectFieldsAction" },
                             { "formdesigner_RadioButtonAction", "formdesigner_DropdownAction", "formdesigner_ListBoxAction",
                               "formdesigner_SignatureAction", "formdesigner_ButtonAction" },
                             { { "formdesigner_SelectFieldsAction", tr("Select Fields") }, { "formdesigner_SignatureAction", tr("Signature") },
                               { "formdesigner_DetectFieldsAction", tr("Detect Fields") } });
        PDFRibbonGroup* group = m_ribbon->getGroup("forms", "field", tr("Field"));
        Helper::placeActions(group, remainingActions, { "formdesigner_PropertiesAction" }, { "formdesigner_DuplicateAction", "formdesigner_DeleteAction" },
                             { { "formdesigner_PropertiesAction", tr("Properties") }, { "formdesigner_DuplicateAction", tr("Duplicate") }, { "formdesigner_DeleteAction", tr("Delete") } });
        Helper::placeRemainingActions(group, remainingActions, tr("Arrange"), Helper::getThemedIcon(QStringLiteral("ribbon-comments-list")));
    }
    else if (pluginName == QLatin1String("Signature"))
    {
        std::vector<QAction*> remainingActions = actions;
        PDFRibbonGroup* group = m_ribbon->getGroup("protect", "sign", tr("Sign"));
        Helper::placeActions(group, remainingActions,
                             { "signaturetool_signDigitallyAction", "signaturetool_signElectronicallyAction", "signaturetool_activateAction" },
                             { }, { { "signaturetool_activateAction", tr("Signature Tools") } });
        Helper::placeRemainingActions(group, remainingActions, tr("Draw Signature"), Helper::getThemedIcon(QStringLiteral("signature")), { "signaturetool_certificatesAction" });
        Helper::placeActions(group, remainingActions, { }, { "signaturetool_certificatesAction" });
    }
    else if (pluginName == QLatin1String("Redact"))
    {
        std::vector<QAction*> remainingActions = actions;
        PDFRibbonGroup* group = m_ribbon->getGroup("protect", "redact", tr("Redact"));
        Helper::placeActions(group, remainingActions,
                             { "redactplugin_RedactRectangle", "redactplugin_RedactText", "redactplugin_SearchRedact" },
                             { "redactplugin_RedactTextSelection", "redactplugin_RedactPage" });
        Helper::placeActions(group, remainingActions, { "redactplugin_ApplyRedactions" }, { "redactplugin_CreateRedactedDocument" });
        Helper::placeRemainingActions(group, remainingActions, tr("More"), moreIcon);
    }
    else if (pluginName == QLatin1String("Scanner"))
    {
        std::vector<QAction*> remainingActions = actions;
        Helper::placeRemainingActions(m_ribbon->getGroup("convert", "create", tr("Create")), remainingActions, tr("More"), moreIcon);
    }
    else if (pluginName == QLatin1String("AudioBook"))
    {
        std::vector<QAction*> remainingActions = actions;
        PDFRibbonGroup* group = m_ribbon->getGroup("advanced", "plugin_" + pluginName, pluginTitle);
        Helper::placeActions(group, remainingActions, { "actionAudioBook_CreateTextStream", "actionAudioBook_CreateAudioBook" },
                             { "actionAudioBook_SynchronizeFromTableToGraphics", "actionAudioBook_SynchronizeFromGraphicsToTable", "actionAudioBook_Clear" },
                             { { "actionAudioBook_CreateTextStream", tr("Create Text Stream") },
                               { "actionAudioBook_SynchronizeFromTableToGraphics", tr("Sync Table to Page") },
                               { "actionAudioBook_SynchronizeFromGraphicsToTable", tr("Sync Page to Table") },
                               { "actionAudioBook_Clear", tr("Clear Text Stream") } });
        Helper::placeRemainingActions(group, remainingActions, tr("Text Stream"), moreIcon);
    }
    else
    {
        // Other plugins have their own groups on the Advanced tab
        std::vector<QAction*> remainingActions = actions;
        Helper::placeRemainingActions(m_ribbon->getGroup("advanced", "plugin_" + pluginName, pluginTitle), remainingActions, tr("More"), moreIcon);
    }

    // The program controller fills a menu of the plugin, which is not displayed
    QMenu* pluginMenu = new QMenu(plugin->getPluginMenuName(), this);
    pluginMenu->setObjectName(QString("menuPlugin_%1").arg(pluginName));
    return pluginMenu;
}

void PDFEditorMainWindow::onSidebarVisibilityRequested()
{
    if (!m_sidebarDockWidget->isVisible())
    {
        m_sidebarDockWidget->show();
    }

    m_sidebarWidget->setNavigationCollapsed(false);
    m_sidebarDockWidget->raise();
}

void PDFEditorMainWindow::onActionQuitTriggered()
{
    // A tab of the window with several documents closes the whole window
    window()->close();
}

void PDFEditorMainWindow::onPageNumberSpinboxEditingFinished()
{
    if (m_isLoadingUI)
    {
        return;
    }

    if (m_pageNumberSpinBox->hasFocus())
    {
        m_programController->getPdfWidget()->setFocus();
    }

    m_programController->getPdfWidget()->getDrawWidgetProxy()->goToPage(m_pageNumberSpinBox->value() - 1);
}

void PDFEditorMainWindow::onPageZoomSpinboxEditingFinished()
{
    if (m_isLoadingUI)
    {
        return;
    }

    if (m_pageZoomSpinBox->hasFocus())
    {
        m_programController->getPdfWidget()->setFocus();
    }

    m_programController->getPdfWidget()->getDrawWidgetProxy()->zoom(m_pageZoomSpinBox->value() / 100.0);
}

void PDFEditorMainWindow::onProgressStarted(pdf::ProgressStartupInfo info)
{
    m_progressBarLeftLabelOnStatusBar->setText(info.text);
    m_progressBarLeftLabelOnStatusBar->setVisible(!info.text.isEmpty());

    m_progressBarOnStatusBar->setRange(0, 100);
    m_progressBarOnStatusBar->reset();
    m_progressBarOnStatusBar->show();

    m_progressTaskbarIndicator->setRange(0, 100);
    m_progressTaskbarIndicator->reset();
    m_progressTaskbarIndicator->show();

    // Background tasks (indexing of the text for Find) do not disable the window
    m_isBackgroundProgress = info.backgroundTask;
    if (!info.backgroundTask)
    {
        m_programController->setIsBusy(true);
        m_programController->updateActionsAvailability();
    }
}

void PDFEditorMainWindow::onProgressStep(int percentage)
{
    if (m_isChangingProgressStep)
    {
        return;
    }

    pdf::PDFTemporaryValueChange guard(&m_isChangingProgressStep, true);
    m_progressBarOnStatusBar->setValue(percentage);
    m_progressTaskbarIndicator->setValue(percentage);
}

void PDFEditorMainWindow::onProgressFinished()
{
    m_progressBarLeftLabelOnStatusBar->hide();
    m_progressBarOnStatusBar->hide();
    m_progressTaskbarIndicator->hide();

    // A background task can be started, while another operation is running (both report
    // by the same progress), so the window is never left busy.
    if (!m_isBackgroundProgress || m_programController->getIsBusy())
    {
        m_programController->setIsBusy(false);
        m_programController->updateActionsAvailability();
    }
    m_isBackgroundProgress = false;
}

void PDFEditorMainWindow::updateDeveloperMenu()
{
    bool isDeveloperMode = m_programController->getSettings()->getSettings().m_allowDeveloperMode;
    ui->menuDeveloper->menuAction()->setVisible(isDeveloperMode);

    if (m_developerGroup)
    {
        m_developerGroup->setVisible(isDeveloperMode);
    }
}

void PDFEditorMainWindow::updateUI(bool fullUpdate)
{
    pdf::PDFTemporaryValueChange guard(&m_isLoadingUI, true);

    if (fullUpdate)
    {
        if (pdf::PDFDocument* document = m_programController->getDocument())
        {
            size_t pageCount = document->getCatalog()->getPageCount();
            m_pageNumberSpinBox->setMinimum(1);
            m_pageNumberSpinBox->setMaximum(static_cast<int>(pageCount));
            m_pageNumberSpinBox->setEnabled(true);
            m_pageNumberLabel->setText(tr(" / %1").arg(pageCount));
        }
        else
        {
            m_pageNumberSpinBox->setEnabled(false);
            m_pageNumberLabel->setText(QString());
        }
    }
    else
    {
        std::vector<pdf::PDFInteger> currentPages = m_programController->getPdfWidget()->getDrawWidget()->getCurrentPages();
        if (!currentPages.empty())
        {
            m_pageNumberSpinBox->setValue(currentPages.front() + 1);

            // Prefetch pages, if it is enabled
            if (m_programController->getSettings()->isPagePrefetchingEnabled())
            {
                m_programController->getPdfWidget()->getDrawWidgetProxy()->prefetchPages(currentPages.back());
            }
        }

        if (m_sidebarWidget)
        {
            m_sidebarWidget->setCurrentPages(currentPages);
        }
    }

    m_pageZoomSpinBox->setValue(m_programController->getPdfWidget()->getDrawWidgetProxy()->getZoom() * 100);
    updateZoomSlider();
}

QMenu* PDFEditorMainWindow::addToolMenu(QString name, pdf::PDFPlugin::PluginMenuLocation location)
{
    QMenu* parentMenu = (location == pdf::PDFPlugin::PluginMenuLocation::Edit) ? ui->menuEdit : ui->menuTools;
    return parentMenu->addMenu(name);
}

void PDFEditorMainWindow::createToolChest()
{
    pdf::PDFToolManager* toolManager = m_programController->getToolManager();
    m_toolChestWidget = new PDFToolChestWidget(m_programController->getPdfWidget()->getDrawWidgetProxy(), toolManager, this);
    m_toolChestWidget->setEstimatingEnabled(false); // the prices are kept by PDF4QT Estimator
    auto measureProvider = [this](pdf::PDFInteger pageIndex, QPointF point) -> pdf::PDFObject
    {
        for (pdf::PDFPlugin* plugin : m_programController->getPlugins())
        {
            pdf::PDFObject measure = plugin->getMeasureAt(pageIndex, point);
            if (!measure.isNull())
            {
                return measure;
            }
        }
        return pdf::PDFObject();
    };
    m_toolChestWidget->setMeasureProvider(measureProvider);
    m_programController->getAnnotationManager()->setMeasureProvider(measureProvider);
    connect(m_toolChestWidget, &PDFToolChestWidget::statusMessageRequested, this, &PDFEditorMainWindow::setStatusBarMessage, Qt::QueuedConnection);
    if (m_markupsListWidget)
    {
        // The price library is kept in the tool chest, the estimate of the markups list uses it
        connect(m_toolChestWidget, &PDFToolChestWidget::estimateLibraryChanged, m_markupsListWidget, &PDFMarkupsListWidget::updateEstimate);
    }
    m_toolChestDockWidget = new QDockWidget(tr("Tool Chest"), this);
    m_toolChestDockWidget->setObjectName("ToolChestDockWidget");
    m_toolChestDockWidget->setWidget(m_toolChestWidget);
    pdf::PDFWidgetUtils::addPanel(this, Qt::RightDockWidgetArea, m_toolChestDockWidget);
    m_toolChestDockWidget->hide();

    m_toolChestAction = m_toolChestDockWidget->toggleViewAction();
    m_toolChestAction->setObjectName("actionToolChest");
    m_toolChestAction->setText(tr("&Tool Chest"));
    m_toolChestAction->setIcon(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-tool-chest")));
    m_toolChestAction->setShortcut(QKeySequence(Qt::ALT | Qt::Key_T));
    m_toolChestAction->setToolTip(tr("Show the custom stamps and the markups saved for reuse (styled clouds, callouts with standard texts, ...)"));
    m_actionManager->addAdditionalAction(m_toolChestAction);

    m_addToToolChestAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-tool-chest-add")), tr("&Add to Tool Chest"), this);
    m_addToToolChestAction->setObjectName("actionAddToToolChest");
    m_addToToolChestAction->setToolTip(tr("Save the selected markups (with their style, text and appearance) to the tool chest to place them again later"));
    connect(m_addToToolChestAction, &QAction::triggered, this, [this]()
    {
        if (m_toolChestWidget->addSelectedMarkups())
        {
            m_toolChestDockWidget->show();
            m_toolChestDockWidget->raise();
        }
    });
    m_actionManager->addAdditionalAction(m_addToToolChestAction);

    m_customStampsAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-stamp-custom")), tr("&Custom Stamps..."), this);
    m_customStampsAction->setObjectName("actionManageCustomStamps");
    m_customStampsAction->setToolTip(tr("Create and edit the custom stamps (for example REVIEWED with the company, the author, the date and a logo)"));
    connect(m_customStampsAction, &QAction::triggered, m_toolChestWidget, &PDFToolChestWidget::editStamps);
    m_actionManager->addAdditionalAction(m_customStampsAction);

    if (pdf::PDFWidgetAnnotationManager* annotationManager = m_programController->getPdfWidget()->getDrawWidgetProxy()->getAnnotationManager())
    {
        connect(annotationManager, &pdf::PDFWidgetAnnotationManager::selectionChanged, this, &PDFEditorMainWindow::updateToolChestActions);
    }

    // Custom stamps are listed in the menus of the stamps, they are created again
    // each time the menu is shown (the stamps can be edited)
    QMenu* stampMenu = m_stampMenu ? m_stampMenu : ui->menuStamp;
    QAction* customStampsSeparator = stampMenu->addSeparator();
    stampMenu->addAction(m_customStampsAction);
    connect(stampMenu, &QMenu::aboutToShow, this, [this, stampMenu, customStampsSeparator]()
    {
        qDeleteAll(m_customStampActions);
        m_customStampActions = m_toolChestWidget->createStampActions(stampMenu);
        stampMenu->insertActions(customStampsSeparator, m_customStampActions);
        if (!m_customStampActions.isEmpty())
        {
            stampMenu->insertSeparator(m_customStampActions.front());
        }
    });

    if (m_ribbon)
    {
        m_ribbon->getGroup("comment", "stamps", tr("Stamps"))->addSmallAction(m_customStampsAction, tr("Custom Stamps"));

        PDFRibbonGroup* group = m_ribbon->getGroup("comment", "toolchest", tr("Tool Chest"));
        group->addLargeAction(m_toolChestAction);
        group->addSmallAction(m_addToToolChestAction, tr("Add Selected"));
    }
    else
    {
        ui->menuStamp->addAction(m_addToToolChestAction);
        ui->menuView->addAction(m_toolChestAction);
    }

    updateToolChestActions();
}

void PDFEditorMainWindow::createTakeoffItems()
{
    m_takeoffItemsWidget = new PDFTakeoffItemsWidget(m_programController, this);
    connect(m_takeoffItemsWidget, &PDFTakeoffItemsWidget::statusMessageRequested, this, &PDFEditorMainWindow::setStatusBarMessage);

    m_takeoffItemsDockWidget = new QDockWidget(tr("Takeoff Items"), this);
    m_takeoffItemsDockWidget->setObjectName("TakeoffItemsDockWidget");
    m_takeoffItemsDockWidget->setWidget(m_takeoffItemsWidget);
    pdf::PDFWidgetUtils::addPanel(this, Qt::RightDockWidgetArea, m_takeoffItemsDockWidget);
    m_takeoffItemsDockWidget->hide();

    m_takeoffItemsAction = m_takeoffItemsDockWidget->toggleViewAction();
    m_takeoffItemsAction->setObjectName("actionTakeoffItems");
    m_takeoffItemsAction->setText(tr("Takeoff &Items"));
    m_takeoffItemsAction->setIcon(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-takeoff-items")));
    m_takeoffItemsAction->setToolTip(tr("Show the library of the takeoff items (poles, fixtures, trench, paving...) - pick an item and draw it, its markups get its name, color and price"));
    m_actionManager->addAdditionalAction(m_takeoffItemsAction);

    QAction* assignAction = m_takeoffItemsWidget->getAssignAction();
    m_actionManager->addAdditionalAction(assignAction);

    // Typical multipliers of the sheets, spaces and takeoff items
    m_typicalMultipliersAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-typical-multipliers")), tr("Typical &Multipliers..."), this);
    m_typicalMultipliersAction->setObjectName("actionTypicalMultipliers");
    m_typicalMultipliersAction->setToolTip(tr("Count a typical sheet, space or takeoff item several times (Building A x4) in the takeoff summary, the estimate and the exports"));
    m_typicalMultipliersAction->setEnabled(false);
    connect(m_typicalMultipliersAction, &QAction::triggered, this, &PDFEditorMainWindow::onTypicalMultipliersTriggered);
    m_actionManager->addAdditionalAction(m_typicalMultipliersAction);

    // Estimating is a separate program, the takeoff of the saved document is priced there
    m_openInEstimatorAction = new QAction(PDFEditorMainWindowHelper::getIcon(QStringLiteral("ribbon-estimate-worksheet")), tr("Open in &Estimator"), this);
    m_openInEstimatorAction->setObjectName("actionOpenInEstimator");
    m_openInEstimatorAction->setToolTip(tr("Price the takeoff of this document in PDF4QT Estimator: price library, estimate, estimate worksheet, bid, proposal and reports"));
    m_openInEstimatorAction->setEnabled(false);
    connect(m_openInEstimatorAction, &QAction::triggered, this, &PDFEditorMainWindow::onOpenInEstimatorTriggered);
    m_actionManager->addAdditionalAction(m_openInEstimatorAction);

    if (m_ribbon)
    {
        PDFRibbonGroup* group = m_ribbon->getGroup("measure", "takeoff", tr("Takeoff"));
        group->addLargeAction(m_takeoffItemsAction, tr("Takeoff Items"));
        group->addSmallAction(assignAction, tr("Change Item"));
        group->addSmallAction(m_typicalMultipliersAction, tr("Multipliers"));
        group->addLargeAction(m_openInEstimatorAction, tr("Open in Estimator"));
    }
    else
    {
        ui->menuView->addAction(m_takeoffItemsAction);
    }

    updateTakeoffMeasureActions();
}

void PDFEditorMainWindow::onOpenInEstimatorTriggered()
{
    if (!m_programController->getDocument())
    {
        return;
    }

    // The estimator reads the takeoff from the file. The changes are saved without a question
    // (the click asks for the takeoff as it is now), only a new document asks for its file name.
    if (m_programController->hasUnsavedChanges() || m_programController->getOriginalFileName().isEmpty())
    {
        if (m_programController->getOriginalFileName().isEmpty())
        {
            m_programController->performSaveAs();
            if (m_programController->getOriginalFileName().isEmpty())
            {
                return;
            }
        }
        else if (!m_programController->saveDocumentTo(m_programController->getOriginalFileName()))
        {
            return;
        }
    }

    QString errorMessage;
    if (!PDFEstimatorLauncher::startEstimator({ m_programController->getOriginalFileName() }, &errorMessage))
    {
        QMessageBox::critical(this, tr("Open in Estimator"), errorMessage);
    }
}

void PDFEditorMainWindow::onTypicalMultipliersTriggered()
{
    const pdf::PDFDocument* document = m_programController->getDocument();
    if (!document)
    {
        return;
    }

    PDFTypicalMultipliersDialog dialog(document, this);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    pdf::PDFDocumentPointer modifiedDocument = PDFTypicalMultipliersDialog::apply(document, dialog.getMultipliers());
    if (modifiedDocument)
    {
        m_programController->onDocumentModified(pdf::PDFModifiedDocument(std::move(modifiedDocument), m_programController->getOptionalContentActivity(), pdf::PDFModifiedDocument::Annotation));
        setStatusBarMessage(tr("Typical multipliers changed - the takeoff summary, the estimate and the exports use them."), 5000);
    }
}

void PDFEditorMainWindow::updateTakeoffMeasureActions()
{
    if (m_takeoffItemsWidget)
    {
        auto toActions = [](const std::vector<QPointer<QAction>>& pointers)
        {
            std::vector<QAction*> result;
            for (const QPointer<QAction>& pointer : pointers)
            {
                if (pointer)
                {
                    result.push_back(pointer.data());
                }
            }
            return result;
        };
        m_takeoffItemsWidget->setMeasureActions(toActions(m_takeoffLengthActions), toActions(m_takeoffAreaActions));
    }
}

void PDFEditorMainWindow::updateToolChestActions()
{
    if (!m_toolChestWidget)
    {
        return;
    }

    pdf::PDFWidgetAnnotationManager* annotationManager = m_programController->getPdfWidget()->getDrawWidgetProxy()->getAnnotationManager();
    const bool hasSelection = annotationManager && !annotationManager->getSelectedAnnotations().empty();
    m_addToToolChestAction->setEnabled(m_programController->getDocument() && hasSelection);
}

void PDFEditorMainWindow::setStatusBarMessage(QString message, int time)
{
    statusBar()->showMessage(message, time);
}

void PDFEditorMainWindow::setDocument(const pdf::PDFModifiedDocument& document)
{
    if (m_startPageWidget)
    {
        m_startPageWidget->setVisible(!document);
    }

    if (m_sidebarWidget)
    {
        m_sidebarWidget->setDocument(document, *m_programController->getSignatures());
    }

    if (m_advancedFindWidget)
    {
        m_advancedFindWidget->setDocument(document);
    }

    if (m_splitViewWidget)
    {
        m_splitViewWidget->setMainDocument(document, m_programController->getOriginalFileName());
    }

    if (m_revisionOverlayWidget)
    {
        m_revisionOverlayWidget->setDocumentFileName(m_programController->getOriginalFileName());
        m_revisionOverlayWidget->setDocument(document);
        if (!document.getDocument())
        {
            setRevisionOverlayVisible(false);
        }
    }

    if (m_revisionOverlayAction)
    {
        m_revisionOverlayAction->setEnabled(document.getDocument() != nullptr);
    }

    if (m_markupsListWidget)
    {
        m_markupsListWidget->setDocument(document);
    }

    if (m_assistantWidget)
    {
        m_assistantWidget->setDocument(document, m_programController->getOriginalFileName());
    }

    if (m_toolChestWidget)
    {
        m_toolChestWidget->setDocument(document);
        updateToolChestActions();
    }

    if (m_takeoffItemsWidget)
    {
        m_takeoffItemsWidget->setDocument(document);
    }

    if (m_typicalMultipliersAction)
    {
        m_typicalMultipliersAction->setEnabled(document.getDocument() != nullptr);
    }
    if (m_openInEstimatorAction)
    {
        m_openInEstimatorAction->setEnabled(document.getDocument() != nullptr);
    }

    if (m_sidebarWidget && m_ribbon)
    {
        // The strip of the navigation pane is always visible, the pane is opened with a new document
        if (!document || m_sidebarWidget->isEmpty())
        {
            m_sidebarWidget->setNavigationCollapsed(true);
        }
        else if (document.hasReset() && !document.hasPreserveUndoRedo())
        {
            const bool showSidebar = m_programController->getSettings()->getSettings().m_showSidebarOnDocumentOpen;
            m_sidebarWidget->setNavigationCollapsed(!showSidebar);
        }

        m_navigationPaneAction->setEnabled(document && !m_sidebarWidget->isEmpty());
        m_sidebarDockWidget->show();
    }
    else if (m_sidebarWidget)
    {
        if (!document || m_sidebarWidget->isEmpty())
        {
            m_sidebarDockWidget->hide();
        }
        else if (document.hasReset() && !document.hasPreserveUndoRedo())
        {
            const bool showSidebar = m_programController->getSettings()->getSettings().m_showSidebarOnDocumentOpen;
            m_sidebarDockWidget->setVisible(showSidebar);
        }
    }

    if (!document && m_advancedFindDockWidget)
    {
        m_advancedFindDockWidget->hide();
    }
}

void PDFEditorMainWindow::adjustToolbar(QToolBar* toolbar)
{
    QSize iconSize = pdf::PDFWidgetUtils::scaleDPI(this, QSize(24, 24));
    toolbar->setIconSize(iconSize);
}

pdf::PDFTextSelection PDFEditorMainWindow::getSelectedText() const
{
    if (!m_advancedFindWidget)
    {
        return pdf::PDFTextSelection();
    }

    return m_advancedFindWidget->getSelectedText();
}

void PDFEditorMainWindow::closeEvent(QCloseEvent* event)
{
    if (!m_programController->canClose())
    {
        // Jakub Melka: Do not allow to close the application, if document
        // reading is running.
        setStatusBarMessage(tr("The document is being processed. Close it, when the operation is finished."), 5000);
        event->ignore();
    }
    else
    {
        if (!m_programController->askForSaveDocumentBeforeClose())
        {
            // User cancelled close operation
            event->ignore();
            return;
        }

        if (!m_programController->isFactorySettingsBeingRestored())
        {
            m_programController->writeSettings();
        }

        m_programController->closeDocument();
        event->accept();
    }
}

void PDFEditorMainWindow::showEvent(QShowEvent* event)
{
    QMainWindow::showEvent(event);
    m_progressTaskbarIndicator->setWindow(window()->windowHandle());
}

void PDFEditorMainWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls())
    {
        event->setDropAction(Qt::LinkAction);
        event->accept();
    }
}

void PDFEditorMainWindow::dragMoveEvent(QDragMoveEvent* event)
{
    if (event->mimeData()->hasUrls())
    {
        event->setDropAction(Qt::LinkAction);
        event->accept();
    }
}

void PDFEditorMainWindow::dropEvent(QDropEvent* event)
{
    if (event->mimeData()->hasUrls())
    {
        // Links from a web browser etc. are not files, they would open an empty failed document
        QList<QUrl> urls = event->mimeData()->urls();
        urls.removeIf([](const QUrl& url) { return !url.isLocalFile(); });

        // Images and Office files dropped together become one new PDF document
        QStringList convertibleFiles;
        for (const QUrl& url : urls)
        {
            if (pdf::PDFDocumentCreator::isConvertibleFile(url.toLocalFile()))
            {
                convertibleFiles << url.toLocalFile();
            }
        }
        urls.removeIf([](const QUrl& url) { return pdf::PDFDocumentCreator::isConvertibleFile(url.toLocalFile()); });

        if (!convertibleFiles.isEmpty())
        {
            // The dialog is shown after the drop, so the source of the drag is not blocked by it
            QPointer<PDFProgramController> programController(m_programController);
            QTimer::singleShot(0, this, [programController, convertibleFiles]() { if (programController) { programController->createDocumentFromFiles(convertibleFiles); } });
            event->acceptProposedAction();
        }

        if (urls.size() == 1)
        {
            m_programController->requestOpenDocument(urls.front().toLocalFile());
            event->acceptProposedAction();
        }
        else if (urls.size() > 1 && m_openDocumentElsewhereHandler)
        {
            // Several files are opened in the tabs
            for (const QUrl& url : urls)
            {
                m_programController->requestOpenDocument(url.toLocalFile());
            }
            event->acceptProposedAction();
        }
    }
}

bool PDFEditorMainWindow::openDocumentElsewhere(const QString& fileName)
{
    return m_openDocumentElsewhereHandler && m_openDocumentElsewhereHandler(fileName);
}

PDFProgramController* PDFEditorMainWindow::findDocumentElsewhere(const QString& fileName) const
{
    return m_findDocumentElsewhereHandler ? m_findDocumentElsewhereHandler(fileName) : nullptr;
}

void PDFEditorMainWindow::setSplitViewVisible(bool visible)
{
    if (visible == (m_splitViewWidget != nullptr))
    {
        return;
    }

    if (visible)
    {
        pdf::PDFWidget* pdfWidget = m_programController->getPdfWidget();
        m_splitViewWidget = new PDFSplitViewWidget(pdfWidget, m_splitter);
        connect(m_splitViewWidget, &PDFSplitViewWidget::closeRequested, this, [this]() { setSplitViewVisible(false); });
        m_splitter->addWidget(m_splitViewWidget);

        if (pdf::PDFDocument* document = m_programController->getDocument())
        {
            m_splitViewWidget->setMainDocument(pdf::PDFModifiedDocument(document, m_programController->getOptionalContentActivity()), m_programController->getOriginalFileName());
        }

        const int width = qMax(m_splitter->width(), 2);
        m_splitter->setSizes({ width / 2, width - width / 2 });
    }
    else
    {
        PDFSplitViewWidget* splitViewWidget = m_splitViewWidget;
        m_splitViewWidget = nullptr;
        delete splitViewWidget;
        m_programController->getPdfWidget()->setFocus();
    }

    QSignalBlocker blocker(m_splitViewAction);
    m_splitViewAction->setChecked(visible);
}


void PDFEditorMainWindow::setRevisionOverlayVisible(bool visible)
{
    pdf::PDFDocument* document = m_programController->getDocument();
    if (visible && !document)
    {
        visible = false;
    }

    if (visible && !m_revisionOverlayWidget)
    {
        m_revisionOverlayToolBar = new QToolBar(tr("Overlay Revision"), this);
        m_revisionOverlayToolBar->setObjectName("revisionOverlayToolBar");
        m_revisionOverlayToolBar->setMovable(false);
        m_revisionOverlayToolBar->setFloatable(false);
        m_revisionOverlayWidget = new PDFRevisionOverlayWidget(m_programController->getPdfWidget(), m_revisionOverlayToolBar);
        m_revisionOverlayToolBar->addWidget(m_revisionOverlayWidget);
        addToolBar(Qt::TopToolBarArea, m_revisionOverlayToolBar);
        connect(m_revisionOverlayWidget, &PDFRevisionOverlayWidget::closeRequested, this, [this]() { setRevisionOverlayVisible(false); });

        m_revisionOverlayWidget->setDocumentFileName(m_programController->getOriginalFileName());
        m_revisionOverlayWidget->setDocument(pdf::PDFModifiedDocument(document, m_programController->getOptionalContentActivity()));
    }

    if (visible && !m_revisionOverlayWidget->hasOldDocument() && !m_revisionOverlayWidget->chooseFile())
    {
        visible = false;
    }

    if (m_revisionOverlayWidget)
    {
        m_revisionOverlayWidget->setOverlayActive(visible);
        m_revisionOverlayToolBar->setVisible(visible);
    }

    QSignalBlocker blocker(m_revisionOverlayAction);
    m_revisionOverlayAction->setChecked(visible);
}

}   // namespace pdfviewer
