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

#ifndef PDFPROGRAMCONTROLLER_H
#define PDFPROGRAMCONTROLLER_H

#include "pdfviewerglobal.h"
#include "pdfdocument.h"
#include "pdfsignaturehandler.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentpropertiesdialog.h"
#include "pdfplugin.h"
#include "pdfbookmarkmanager.h"
#include "pdfrecoverymanager.h"
#include "pdfpagetransform.h"
#include "pdfcms.h"
#include "pdfviewersettings.h"

#include <QObject>
#include <QAction>
#include <QToolButton>
#include <QActionGroup>
#include <QFileSystemWatcher>
#include <QFuture>
#include <QTimer>
#include <QPointer>
#include <QUrl>

#include <functional>
#include <future>

#include <array>

class QMainWindow;
class QComboBox;
class QToolBar;
class QSettings;

namespace pdf
{
class PDFAction;
class PDFActionLaunch;
class PDFWidget;
class PDFCMSManager;
class PDFToolManager;
class PDFWorkingArea;
class PDFViewHistory;
class PDFDrawingDimmer;
class PDFWidgetFormManager;
class PDFWidgetAnnotationManager;
class PDFDrawWidgetProxy;
}

namespace pdfviewer
{
class PDFUndoRedoManager;
class PDFRecentFileManager;
class PDFLastViewKeeper;
class PDFTextToSpeech;
class PDFRevisionChangesDialog;
class PDFActionComboBox;
class PDFFullscreenWidget;
class PDFOCRMakeSearchable;

class PDFProgramController;

class IMainWindow
{
public:
    explicit IMainWindow() = default;
    virtual ~IMainWindow() = default;

    virtual void updateUI(bool fullUpdate) = 0;
    virtual QMenu* addToolMenu(QString name, pdf::PDFPlugin::PluginMenuLocation location) = 0;
    virtual void setStatusBarMessage(QString message, int time) = 0;
    virtual void setDocument(const pdf::PDFModifiedDocument& document) = 0;
    virtual void adjustToolbar(QToolBar* toolbar) = 0;
    virtual pdf::PDFTextSelection getSelectedText() const = 0;

    /// Places the user interface of a plugin into the main window. The main window
    /// can place the toolbar actions of the plugin into its own toolbar, or hide
    /// them. In that case, \p toolbarActionsPlaced is set to true and no toolbar
    /// is created for the plugin. Otherwise the plugin gets its own toolbar.
    /// The default implementation keeps the classic behaviour.
    /// \param plugin Plugin
    /// \param pluginName Name of the plugin (from its metadata)
    /// \param toolbarActions Toolbar actions of the plugin (nullptr is a separator)
    /// \param toolbarActionsPlaced Set to true, if no plugin toolbar is needed
    /// \returns Menu, into which all actions of the plugin are inserted
    virtual QMenu* addPluginUserInterface(pdf::PDFPlugin* plugin,
                                          const QString& pluginName,
                                          const std::vector<QAction*>& toolbarActions,
                                          bool& toolbarActionsPlaced)
    {
        Q_UNUSED(pluginName);
        Q_UNUSED(toolbarActions);
        toolbarActionsPlaced = false;
        return addToolMenu(plugin->getPluginMenuName(), plugin->getPluginMenuLocation());
    }

    /// Called, when the user wants to open a document (open dialog, recent files,
    /// dropped files, results of the dialogs). A main window hosted in a tab
    /// of a window with several documents opens the document in another tab.
    /// \param fileName File name of the document
    /// \returns true, if the document has been opened (or is being opened) elsewhere
    virtual bool openDocumentElsewhere(const QString& fileName)
    {
        Q_UNUSED(fileName);
        return false;
    }

    /// Returns the program controller of another tab of the window, in which the document
    /// of the file is opened, or nullptr, if the file is not opened in another tab.
    /// \param fileName File name of the document
    virtual PDFProgramController* findDocumentElsewhere(const QString& fileName) const
    {
        Q_UNUSED(fileName);
        return nullptr;
    }
};

class PDF4QTLIBGUILIBSHARED_EXPORT PDFActionManager : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFActionManager(QObject* parent);

    enum Action
    {
        Open,
        Close,
        Quit,
        AutomaticDocumentRefresh,
        ZoomIn,
        ZoomOut,
        Find,
        FindPrevious,
        FindNext,
        SelectTextAll,
        DeselectText,
        CopyText,
        RotateRight,
        RotateLeft,
        Print,
        Undo,
        Redo,
        Save,
        SaveAs,
        Properties,
        Options,
        ResetToFactorySettings,
        ClearRecentFileHistory,
        CertificateManager,
        GetSource,
        BecomeSponsor,
        About,
        SendByMail,
        RenderToImages,
        ExportToWord,
        ExportToExcel,
        ExportToPowerPoint,
        CompareDocuments,
        ReplaceSheets,
        RevisionChanges,
        Optimize,
        OptimizeImages,
        Sanitize,
        RemoveExternalLinks,
        SheetLinks,
        RemoveSheetLinks,
        NameSheets,
        StitchSheets,
        WriteBackToSheets,
        LevelPage,
        CropAsNewPage,
        WorkingArea,
        WorkingAreaAllPages,
        ClearWorkingArea,
        HideOutsideWorkingArea,
        FlipPageHorizontally,
        FlipPageVertically,
        HeaderFooter,
        BatesNumbering,
        Watermark,
        RemoveStamps,
        PageGeometry,
        CreateBitonalDocument,
        RecognizeText,
        ManageOCRLanguages,
        PrepareScannedPages,
        BatchRecognizeText,
        BatchProcessing,
        CreateDocument,
        CreateDocumentFromSnapshot,
        MakeSearchable,
        Encryption,
        FitPage,
        FitWidth,
        FitHeight,
        ShowRenderingErrors,
        GoToDocumentStart,
        GoToDocumentEnd,
        GoToNextPage,
        GoToPreviousPage,
        GoToNextLine,
        GoToPreviousLine,
        PreviousView,
        NextView,
        GoToSheet,
        DimDrawing,
        CreateStickyNoteComment,
        CreateStickyNoteHelp,
        CreateStickyNoteInsert,
        CreateStickyNoteKey,
        CreateStickyNoteNewParagraph,
        CreateStickyNoteNote,
        CreateStickyNoteParagraph,
        CreateTextHighlight,
        CreateTextUnderline,
        CreateTextStrikeout,
        CreateTextSquiggly,
        CreateHyperlink,
        CreateHyperlinkToThisPDFFit,
        CreateHyperlinkToThisPDFFitH,
        CreateHyperlinkToThisPDFFitV,
        CreateHyperlinkToThisPDFFitR,
        CreateHyperlinkToThisPDFFitB,
        CreateHyperlinkToThisPDFFitBH,
        CreateHyperlinkToThisPDFFitBV,
        CreateHyperlinkToThisPDFXYZ,
        CreateHyperlinkToThisPDFXYZInheritZoom,
        InsertPageNumbers,
        CreateInlineText,
        CreateStraightLine,
        CreatePolyline,
        CreateRectangle,
        CreatePolygon,
        CreateEllipse,
        CreateArrow,
        CreateCloudRectangle,
        CreateCloudPolygon,
        CreateFreehandCurve,
        DeleteAnnotation,
        CreateStampApproved,
        CreateStampAsIs,
        CreateStampConfidential,
        CreateStampDepartmental,
        CreateStampDraft,
        CreateStampExperimental,
        CreateStampExpired,
        CreateStampFinal,
        CreateStampForComment,
        CreateStampForPublicRelease,
        CreateStampNotApproved,
        CreateStampNotForPublicRelease,
        CreateStampSold,
        CreateStampTopSecret,
        RenderOptionAntialiasing,
        RenderOptionTextAntialiasing,
        RenderOptionSmoothPictures,
        RenderOptionIgnoreOptionalContentSettings,
        RenderOptionDisplayRenderTimes,
        RenderOptionDisplayAnnotations,
        RenderOptionInvertColors,
        RenderOptionGrayscale,
        RenderOptionBitonal,
        RenderOptionHighContrast,
        RenderOptionCustomColors,
        RenderOptionShowTextBlocks,
        RenderOptionShowTextLines,
        PageLayoutSinglePage,
        PageLayoutContinuous,
        PageLayoutTwoPages,
        PageLayoutTwoColumns,
        PageLayoutFirstPageOnRightSide,
        FullscreenMode,
        ToolSelectText,
        ToolSelectTable,
        ToolMagnifier,
        ToolScreenshot,
        ToolExtractImage,
        ToolZoomBox,
        ToolPan,
        BookmarkPage,
        BookmarkGoToNext,
        BookmarkGoToPrevious,
        BookmarkExport,
        BookmarkImport,
        BookmarkGenerateAutomatically,
        SaveFlattenedCopy,
        CreateTypewriter,
        LastAction
    };

    enum ActionGroup
    {
        CreateStickyNoteGroup,
        CreateTextHighlightGroup,
        CreateInDocumentHyperlinkGroup,
        CreateStampGroup,
        LastActionGroup
    };

    inline void setAction(Action type, QAction* action) { m_actions[type] = action; }
    inline QAction* getAction(Action type) const { return m_actions[type]; }

    inline QActionGroup* getActionGroup(ActionGroup group) const { return m_actionGroups[group]; }

    /// Creates a tool button with menu for action group. If action group
    /// doesn't exist, then nullptr is returned.
    /// \param group Action group
    /// \param parent Tool button's parent
    QToolButton* createToolButtonForActionGroup(ActionGroup group, QWidget* parent) const;

    /// Sets shortcut for given action. If action is nullptr,
    /// then nothing happens.
    /// \param type Action type
    /// \param sequence Key sequence
    void setShortcut(Action type, QKeySequence sequence);

    /// Sets action data. If action is nullptr, then nothing happens.
    /// \param type Action type
    /// \param userData User data
    void setUserData(Action type, QVariant userData);

    /// Sets enabled state of the action. If action is nullptr, the nothing happens.
    /// \param type Action type
    /// \param enabled Enabled
    void setEnabled(Action type, bool enabled);

    /// Sets check state of the action. If action is nullptr, the nothing happens.
    /// \param type Action type
    /// \param enabled Enabled
    void setChecked(Action type, bool checked);

    /// Returns a list of rendering option actions
    std::vector<QAction*> getRenderingOptionActions() const;

    /// Returns a list of all actions
    std::vector<QAction*> getActions() const;

    /// Adds additional action to action manager
    void addAdditionalAction(QAction* action);

    void initActions(QSize iconSize, bool initializeStampActions);
    void styleActions();

    /// Remembers the current shortcuts of all actions as their default shortcuts
    /// (call it before the shortcuts of the user are read from the settings)
    void recordDefaultShortcuts();

    /// Returns the default shortcuts of the action (see recordDefaultShortcuts)
    static QList<QKeySequence> getDefaultShortcuts(const QAction* action);

    /// Returns the scope of the shortcuts of the action. Commands, which work only in
    /// a mode or in a panel (tools of the page content editor, bookmarks), have a scope.
    /// Shortcuts of different scopes don't collide.
    static QString getShortcutScope(const QAction* action);

    /// Parses shortcuts in the portable text ("Ctrl+2; W"), empty shortcuts are skipped
    static QList<QKeySequence> parseShortcuts(const QString& text);

    /// Reads the shortcuts of the user from the settings (group "Actions"). A command, which
    /// is not in the settings (a new command of this version), loses a default shortcut,
    /// which the user has given to another command - two commands with one key do nothing.
    /// Older versions stored one shortcut of each command: when it is the first default one,
    /// the other default shortcuts are kept, until the shortcuts are written by this version.
    static void readShortcuts(QSettings& settings, const std::vector<QAction*>& actions);

    /// Writes the shortcuts into the settings (group "Actions"), all shortcuts of an action
    /// are written ("Ctrl+2; W")
    static void writeShortcuts(QSettings& settings, const std::vector<QAction*>& actions);

    /// Settings key set, when the settings contain all shortcuts of each command
    static constexpr const char* ALL_SHORTCUTS_STORED_KEY = "Shortcuts/allStored";

private:
    bool hasActions(const std::initializer_list<Action>& actionTypes) const;
    std::vector<QAction*> getActionList(const std::initializer_list<Action>& actionTypes) const;

    std::array<QAction*, LastAction> m_actions;
    std::array<QActionGroup*, LastActionGroup> m_actionGroups;
    std::vector<QAction*> m_additionalActions;
    QSize m_iconSize;
};

class PDF4QTLIBGUILIBSHARED_EXPORT PDFProgramController : public QObject, public pdf::IPluginDataExchange
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFProgramController(QObject* parent);
    virtual ~PDFProgramController() override;

    enum Feature
    {
        None            = 0x0000,   ///< No feature
        Tools           = 0x0001,   ///< Tools
        Forms           = 0x0002,   ///< Forms
        UndoRedo        = 0x0004,   ///< Undo/redo
        Plugins         = 0x0008,   ///< Plugins
        TextToSpeech    = 0x0010,   ///< Text to speech
        AllFeatures     = 0xFFFF,   ///< All features enabled
    };
    Q_DECLARE_FLAGS(Features, Feature)

    void openDocument(const QString& fileName);

    /// Opens the document requested by the user. The main window can open it
    /// elsewhere (in another tab), otherwise it replaces the current document.
    void requestOpenDocument(const QString& fileName);

    /// Returns true, if the file of the document was changed (by another program, or by
    /// a command writing a new document), since it was read or saved.
    /// A file with the same content and another time is not changed.
    bool isFileChangedOnDisk() const;

    /// The changes of the document will not be saved, the next opening of a document
    /// or closing doesn't ask for them.
    void discardChanges();

    /// Checks, if a command can write a new document into the file. The file of the document
    /// of this tab and of a document with unsaved changes in another tab is refused,
    /// an existing file is replaced only, when the user agrees with it.
    /// \param fileName File to be written
    /// \param isReplaceConfirmed The user has already confirmed the replacement of the file
    /// \param parent Parent of the message boxes
    bool checkOutputFile(const QString& fileName, bool isReplaceConfirmed, QWidget* parent) const;

    /// Returns true, if both file names refer to the same file
    static bool isSameFile(const QString& left, const QString& right);

    /// Shows the dialog, which creates a PDF document from images, Office files and PDF
    /// files, the created document is opened (the files are added to the list of the dialog)
    void createDocumentFromFiles(const QStringList& files);

    /// Writes the vector snapshot of the clipboard (Snapshot tool) into a new PDF file
    /// and opens it. Returns false (and tells the user), when the clipboard holds no
    /// snapshot or the file can't be written.
    bool createDocumentFromSnapshot(const QString& fileName);

    void setDocument(pdf::PDFModifiedDocument document, std::vector<pdf::PDFSignatureVerificationResult> signatureVerificationResult, bool isCurrentSaved);
    void closeDocument();

    pdf::PDFWidget* getPdfWidget() const { return m_pdfWidget; }
    pdf::PDFToolManager* getToolManager() const { return  m_toolManager; }
    pdf::PDFWorkingArea* getWorkingArea() const { return m_workingArea; }
    pdf::PDFViewHistory* getViewHistory() const { return m_viewHistory; }
    pdf::PDFDrawingDimmer* getDrawingDimmer() const { return m_drawingDimmer; }
    PDFRecentFileManager* getRecentFileManager() const { return m_recentFileManager; }
    PDFViewerSettings* getSettings() const { return m_settings; }
    pdf::PDFDocument* getDocument() const { return m_pdfDocument.data(); }
    pdf::PDFDocumentPointer getDocumentPointer() const { return m_pdfDocument; }
    pdf::PDFOptionalContentActivity* getOptionalContentActivity() const { return m_optionalContentActivity; }
    pdf::PDFWidgetAnnotationManager* getAnnotationManager() const { return m_annotationManager; }

    /// Filter of the modifications of the document. It gets the document before
    /// the modification and the modified document, and returns the document, which
    /// is used instead (for example new markups placed on the current markup layer).
    /// The result is one step of undo/redo.
    using DocumentModifiedFilter = std::function<pdf::PDFModifiedDocument(const pdf::PDFDocument*, pdf::PDFModifiedDocument)>;
    void setDocumentModifiedFilter(DocumentModifiedFilter filter) { m_documentModifiedFilter = std::move(filter); }

    /// Returns the plugins loaded for this window
    std::vector<pdf::PDFPlugin*> getPlugins() const
    {
        std::vector<pdf::PDFPlugin*> plugins;
        for (const auto& plugin : m_loadedPlugins)
        {
            plugins.push_back(plugin.second);
        }
        return plugins;
    }

    pdf::PDFCertificateStore* getCertificateStore() const { return const_cast<pdf::PDFCertificateStore*>(&m_certificateStore); }
    PDFBookmarkManager* getBookmarkManager() const { return m_bookmarkManager; }
    PDFTextToSpeech* getTextToSpeech() const { return m_textToSpeech; }
    const std::vector<pdf::PDFSignatureVerificationResult>* getSignatures() const { return &m_signatures; }

    void initialize(Features features,
                    QMainWindow* mainWindow,
                    IMainWindow* mainWindowInterface,
                    PDFActionManager* actionManager,
                    pdf::PDFProgress* progress);
    void initActionComboBox(PDFActionComboBox* comboBox);
    void finishInitialization();

    /// Enables/disables the behaviour for the plan sheets: navigation of the CAD viewers
    /// (wheel zooms, middle button drags), a document is opened fitted to the window
    /// and the title of the window shows the name of the file.
    void setPlanNavigation(bool enabled);

    /// Writes the geometry of the window and the state of its panels. Other settings are
    /// written, when they are changed - the settings are shared by all windows (tabs), so a
    /// closed window must not write its own copy over the changes made in the other windows.
    void writeSettings();

    /// Sets, if the state of the panels is written by \p writeSettings
    void setWindowStateWritten(bool written) { m_isWindowStateWritten = written; }

    /// Changes the settings in all windows (tabs) of the application and writes them.
    /// Settings, which each window has on its own (rendering options, last directory,
    /// automatic bookmarks), are changed in the other windows only when they differ
    /// from the settings of this window.
    /// \param newSettings Settings
    /// \param newColorManagementSettings Settings of the color management system
    void changeSettings(const PDFViewerSettings::Settings& newSettings, const pdf::PDFCMSSettings& newColorManagementSettings);

    /// Writes the trusted certificates of this window and uses them in all windows (tabs)
    void shareTrustedCertificates();

    void resetSettings();
    void clearRecentFileHistory();

    void performPrint();

    /// Draws the page as it is printed: scaled to fit the paper and centered, in the colors
    /// of the document (color adjustments of the screen are not applied), with the annotations
    /// marked as printed (comments, measurements, stamps, form fields).
    /// \param painter Painter of the printer
    /// \param paperRect Rectangle of the paper in the device coordinates of the painter
    /// \param document Document
    /// \param pageIndex Index of the page
    /// \param proxy Proxy of the draw widget (caches, color management, settings of the rendering)
    static void drawPageForPrinting(QPainter* painter,
                                    const QRectF& paperRect,
                                    pdf::PDFDocument* document,
                                    pdf::PDFInteger pageIndex,
                                    const pdf::PDFDrawWidgetProxy* proxy);
    void performSave();

    /// Saves the document into the file (save as, when the file is another one).
    /// The user is asked about the changes of the plugins not written yet.
    /// \returns true, if the document has been saved
    bool saveDocumentTo(const QString& fileName);

    /// Reasons, for which the user should confirm, that the document is saved to the
    /// file: the opened file was damaged and only a part of it could be read, the file was
    /// changed by another program since it was opened, or the document is signed and the
    /// signatures will not be valid in the saved file. The list is empty, if the document
    /// can be saved without a question.
    /// \param fileName File name, to which will be the document saved
    QStringList getSaveWarnings(const QString& fileName) const;

    /// Returns true, if the document has changes, which are not saved. Changes held
    /// by a plugin (edited page content), which are not written into the document yet,
    /// are unsaved changes too.
    bool hasUnsavedChanges() const;
    void performSaveAs();
    void performSaveFlattenedCopy();

    void onActionTriggered(const pdf::PDFAction* action);

    /// Returns address from a document, which can be opened by the web browser, or by
    /// the mail client. Only addresses http, https and mailto are opened, because other
    /// addresses can start programs. Invalid url is returned for other addresses.
    /// \param address Address from the document
    static QUrl getSafeUrl(const QString& address);
    void onDocumentModified(pdf::PDFModifiedDocument document);
    void updateActionsAvailability();

    bool getIsBusy() const;
    void setIsBusy(bool isBusy);

    bool canClose() const;
    bool askForSaveDocumentBeforeClose();

    virtual QString getOriginalFileName() const override;
    virtual pdf::PDFTextSelection getSelectedText() const override;
    virtual QMainWindow* getMainWindow() const override;
    virtual VoiceSettings getVoiceSettings() const override;
    virtual bool openDocumentFromPlugin(const QString& fileName) override;
    virtual bool checkOutputFileOfPlugin(const QString& fileName, bool isReplaceConfirmed, QWidget* parent) override { return checkOutputFile(fileName, isReplaceConfirmed, parent); }

    bool isFactorySettingsBeingRestored() const;

    /// Returns true, if the document has changes, which are not saved
    bool isDocumentModified() const;

signals:
    void queryPasswordRequest(QString* password, bool* ok);

    /// The user has closed the document by the Close action
    void documentClosedByUser();

    /// Document has been changed (opened, modified, closed)
    void documentChanged();

    /// Document has been written into the file (Save, Save As)
    void documentSaved(QString fileName);


private:

    struct AsyncReadingResult
    {
        pdf::PDFDocumentPointer document;
        QString errorMessage;
        pdf::PDFDocumentReader::Result result = pdf::PDFDocumentReader::Result::Cancelled;
        std::vector<pdf::PDFSignatureVerificationResult> signatures;
        bool isRepaired = false;
    };

    void initializeToolManager();
    void initializeAnnotationManager();
    void initializeFormManager();
    void initializeBookmarkManager();

    void onActionGoToDocumentStartTriggered();
    void onActionGoToDocumentEndTriggered();
    void onActionGoToNextPageTriggered();
    void onActionGoToPreviousPageTriggered();
    void onActionGoToNextLineTriggered();
    void onActionGoToPreviousLineTriggered();
    void onActionGoToSheetTriggered();
    void updateViewHistoryActions();
    void onActionZoomIn();
    void onActionZoomOut();
    void onActionRotateRightTriggered();
    void onActionRotateLeftTriggered();
    void onActionRenderingOptionTriggered(bool checked);
    void onActionPropertiesTriggered();
    void onActionAboutTriggered();
    void onActionSendByEMailTriggered();
    void onActionRenderToImagesTriggered();
    void onActionExportToWordTriggered();
    void onActionExportToExcelTriggered();
    void onActionExportToPowerPointTriggered();

    /// Kind of the export into an office format
    enum class OfficeExportFormat
    {
        Word,
        Excel,
        PowerPoint
    };

    /// Exports the document into Word, Excel or PowerPoint with a progress dialog
    void exportToOfficeFormat(OfficeExportFormat format);
    void onActionCompareDocumentsTriggered();
    void onActionReplaceSheetsTriggered();
    void onActionRevisionChangesTriggered();
    void onActionOptimizeTriggered();
    void onActionOptimizeImagesTriggered();
    void onActionSanitizeTriggered();
    void onActionRemoveExternalLinksTriggered();
    void onActionSheetLinksTriggered();
    void onActionRemoveSheetLinksTriggered();
    void onActionNameSheetsTriggered();
    void onActionStitchSheetsTriggered();
    void onActionWriteBackToSheetsTriggered();
    bool canModifyPages() const;
    void onLevelPageRequested(pdf::PDFInteger pageIndex, QPointF first, QPointF second);
    void onCropAsNewPageRequested(pdf::PDFInteger pageIndex, QRectF pageRectangle);
    void onActionFlipPageTriggered(bool horizontal);
    void onWorkingAreaPicked(pdf::PDFInteger pageIndex, QRectF pageRectangle);
    void onActionWorkingAreaAllPagesTriggered();
    void updateWorkingAreaActions();
    void applyPageTransform(const pdf::PDFPageTransform::Result& result, const QString& message);
    void onActionHeaderFooterTriggered();
    void onActionBatesNumberingTriggered();
    void onActionWatermarkTriggered();
    void onActionRemoveStampsTriggered();
    void addPageStamp(int mode);
    void onActionPageGeometryTriggered();
    void onActionCreateBitonalDocumentTriggered();
    void onActionRecognizeTextTriggered();
    void onActionPrepareScannedPagesTriggered();
    void onActionBatchRecognizeTextTriggered();
    void onActionBatchProcessingTriggered();
    void onActionCreateDocumentTriggered();
    void onActionCreateDocumentFromSnapshotTriggered();
    void onActionManageOCRLanguagesTriggered();
    void onActionMakeSearchableTriggered();
    void onActionEncryptionTriggered();
    void onActionFitPageTriggered();
    void onActionFitWidthTriggered();
    void onActionFitHeightTriggered();
    void onActionRenderingErrorsTriggered();
    void onActionPageLayoutSinglePageTriggered();
    void onActionPageLayoutContinuousTriggered();
    void onActionPageLayoutTwoPagesTriggered();
    void onActionPageLayoutTwoColumnsTriggered();
    void onActionFullscreenModeTriggered(bool checked);
    void onActionFirstPageOnRightSideTriggered();
    void onActionFindTriggered();
    void onActionOptionsTriggered();
    void onActionCertificateManagerTriggered();
    void onActionOpenTriggered();
    void onActionCloseTriggered();
    void onActionGetSource();
    void onActionBecomeSponsor();
    void onActionAutomaticDocumentRefresh();
    void onActionBookmarkPage();
    void onActionBookmarkGoToNext();
    void onActionBookmarkGoToPrevious();
    void onActionBookmarkExport();
    void onActionBookmarkImport();
    void onActionBookmarkGenerateAutomatically(bool checked);

    void onDrawSpaceChanged();
    void onPageLayoutChanged();
    void onDocumentReadingFinished();

    /// Tells the user, why the document can't be opened. A file, which doesn't exist
    /// any more, can be removed from the recent files.
    /// \param fileName File
    /// \param errorMessage Error of the reader
    void showDocumentReadError(const QString& fileName, const QString& errorMessage);

    /// Updates the reason shown at the unavailable commands of the search box
    void updateActionComboBoxHint();
    void onDocumentUndoRedo(pdf::PDFModifiedDocument document);
    void onQueryPasswordRequest(QString* password, bool* ok);
    void onPageRenderingErrorsChanged(pdf::PDFInteger pageIndex, int errorsCount);
    void onViewerSettingsChanged();
    void onColorManagementSystemChanged();
    void onFileChanged(const QString& fileName);
    void onBookmarkActivated(int index, PDFBookmarkManager::Bookmark bookmark);

    void updateMagnifierToolSettings();
    void updateUndoRedoSettings();
    void updateUndoRedoActions();
    void updateTitle();
    void updatePageLayoutActions();
    void updateRenderingOptionActions();
    void updateBookmarkSettings();
    void enterFullscreenMode();
    void leaveFullscreenMode();

    void setPageLayout(pdf::PageLayout pageLayout);
    void updateFileInfo(const QString& fileName);
    void updateFileWatcher(bool forceDisable = false);

    /// Checks the file of the document again after a while (it is just being replaced
    /// by another program), but not forever
    void scheduleFileCheck();

    enum SettingFlag
    {
        NoSettings          = 0x0000,   ///< No feature
        WindowSettings      = 0x0001,   ///< Window settings
        GeneralSettings     = 0x0002,   ///< General settings
        PluginsSettings     = 0x0004,   ///< Enabled plugin settings
        ActionSettings      = 0x0008,   ///< Action settings
        RecentFileSettings  = 0x0010,   ///< Recent files settings
        CertificateSettings = 0x0020,   ///< Certificate settings
    };
    Q_DECLARE_FLAGS(Settings, SettingFlag)

    void loadPlugins();
    void readSettings(Settings settings);

    /// Uses the settings in this window, nothing is written
    void applySettings(const PDFViewerSettings::Settings& newSettings, const pdf::PDFCMSSettings& newColorManagementSettings);

    /// Changes the written settings only, settings written by the other windows are kept
    /// \param change Function changing the settings
    void changeWrittenSettings(const std::function<void(PDFViewerSettings&)>& change) const;

    /// Writes the lists of the enabled and the known plugins
    void writePluginSettings() const;

    /// Controllers of all windows (tabs) of the application
    static QList<PDFProgramController*> s_controllers;

    bool saveDocument(const QString& fileName);

    /// Asks the user, if the document should be saved, when there is a reason not
    /// to do it (see \ref getSaveWarnings).
    /// \param fileName File name, to which will be the document saved. It is changed,
    ///        if the user has chosen another file.
    /// \returns False, if the document should not be saved
    bool confirmSaveWarnings(QString& fileName);

    /// Performs the actions of a document
    /// \param action First action
    /// \param isUserAction The user has clicked on something. Other files and addresses
    ///        are not opened by the document itself, for example when it is opened.
    void performActions(const pdf::PDFAction* action, bool isUserAction);

    /// Opens the file, to which the document refers, if the user agrees
    /// \param action Launch action
    void performLaunchAction(const pdf::PDFActionLaunch* action);

    /// Opens the address, to which the document refers, if the user agrees
    /// \param address Address
    void performURIAction(const QString& address);

    /// Asks the user about something, what the document wants to do. The text from the
    /// document is displayed as a plain text, and the default answer is no.
    /// \param title Title
    /// \param question Question
    /// \param documentText Text from the document (address, file name)
    bool askForDocumentRequest(const QString& title, const QString& question, const QString& documentText);

    /// Returns true, if the opened document contains a digital signature
    bool isDocumentSigned() const;

    /// Verifies signatures of the document according to the settings
    /// \param document Document
    /// \param source Source data of the document
    std::vector<pdf::PDFSignatureVerificationResult> verifySignatures(const pdf::PDFDocument& document, const QByteArray& source) const;
    void savePageLayoutPerDocument();

    /// Asks the user, if the changes, which are held by the plugins and are not
    /// written into the document yet (for example the edited page content), should
    /// be written into the document before it is saved. Confirmed changes are
    /// written into the document.
    /// \returns False, if the saving of the document should be cancelled
    bool askForWriteUnwrittenChanges();

    /// Returns true, if a plugin holds changes, which are not written into the document
    bool hasUnwrittenPluginChanges() const;

    /// Writes recovery copy of the document, if it has unsaved changes,
    /// which are not yet in the recovery copy
    void onRecoveryTimerTimeout();

    /// Removes recovery copy of the document (document was saved or closed normally)
    /// \param fileName File name of the document
    void removeRecoveryCopy(const QString& fileName);

    /// Writes the value being typed into the focused form field into the document
    void commitPendingFormChanges();

    /// Commits the changes of the form fields and also the text being typed
    /// into an editor of a tool (page text, typewriter)
    void commitPendingChanges();

    /// Asks the user, where the recovered copy should be saved
    /// \param originalFileName File name of the original document
    QString getSaveRecoveredCopyFileName(const QString& originalFileName);

    /// Saves recovered copy as a new document (chosen by the user) and removes
    /// the recovery copy. Returns true, if copy was saved.
    /// \param item Recovery copy
    /// \param openCopy Open the saved copy
    bool saveRecoveredCopy(const PDFRecoveryManager::RecoveryItem& item, bool openCopy);

    /// Offers the recovery copy of just opened document, if it exists
    void offerRecoveryOfOpenedDocument();

    /// Offers recovery copies of documents left by a crashed session
    void offerRecoveryOfPreviousSession();

    PDFActionManager* m_actionManager;
    QMainWindow* m_mainWindow;
    IMainWindow* m_mainWindowInterface;
    pdf::PDFWidget* m_pdfWidget;
    PDFViewerSettings* m_settings;
    PDFUndoRedoManager* m_undoRedoManager;
    PDFRecentFileManager* m_recentFileManager;
    pdf::PDFOptionalContentActivity* m_optionalContentActivity;
    pdf::PDFDocumentPointer m_pdfDocument;
    PDFTextToSpeech* m_textToSpeech;
    QPointer<PDFRevisionChangesDialog> m_revisionChangesDialog;
    bool m_isDocumentSetInProgress;

    QFuture<AsyncReadingResult> m_future;
    QFutureWatcher<AsyncReadingResult>* m_futureWatcher;

    pdf::PDFCMSManager* m_CMSManager;
    pdf::PDFToolManager* m_toolManager;
    pdf::PDFWorkingArea* m_workingArea = nullptr;
    pdf::PDFViewHistory* m_viewHistory = nullptr;
    PDFLastViewKeeper* m_lastViewKeeper = nullptr;
    pdf::PDFDrawingDimmer* m_drawingDimmer = nullptr;
    pdf::PDFWidgetAnnotationManager* m_annotationManager;
    DocumentModifiedFilter m_documentModifiedFilter;
    pdf::PDFWidgetFormManager* m_formManager;
    PDFBookmarkManager* m_bookmarkManager;
    PDFActionComboBox* m_actionComboBox;

    PDFFileInfo m_fileInfo;
    QFileSystemWatcher m_fileWatcher;

    /// Repeated check of a file, which is being replaced by another program [ms]
    static constexpr int FILE_CHECK_INTERVAL = 1000;

    /// The replaced file is waited for at most 5 minutes
    static constexpr int MAX_FILE_CHECK_COUNT = 300;

    QTimer m_fileCheckTimer;
    int m_fileCheckCount = 0;
    pdf::PDFCertificateStore m_certificateStore;
    std::vector<pdf::PDFSignatureVerificationResult> m_signatures;

    /// Hash of the opened (or saved) file, it is computed in the background
    std::shared_future<QByteArray> m_openedFileHash;

    /// Opened file was damaged, some of its content can be missing in the document
    bool m_isOpenedFileRepaired = false;

    /// The user doesn't want to keep the changes held by the plugins, the document will be replaced
    bool m_isPluginChangesDiscarded = false;

    /// User has confirmed, that the signatures will not be valid in the saved file
    bool m_isSignatureLossConfirmed = false;

    bool m_isBusy;
    bool m_isFactorySettingsBeingRestored;
    pdf::PDFProgress* m_progress;

    QStringList m_enabledPlugins;
    QStringList m_knownPlugins;
    bool m_loadAllPlugins;
    bool m_isWindowStateWritten = true;
    bool m_planNavigation = false;
    pdf::PDFPluginInfos m_plugins;
    std::vector<std::pair<pdf::PDFPluginInfo, pdf::PDFPlugin*>> m_loadedPlugins;
    std::vector<pdf::PDFPlugin*> m_ownPlugins;

    bool m_isFullscreenMode;
    PDFFullscreenWidget* m_fullscreenWidget;
    PDFOCRMakeSearchable* m_makeSearchable = nullptr;

    PDFRecoveryManager m_recoveryManager;
    QTimer* m_recoveryTimer = nullptr;
    QFuture<bool> m_recoveryFuture;
    quint64 m_documentRevision = 0;
    quint64 m_recoveryRevision = 0;
    QString m_autoRecoverFileName;
};

}   // namespace pdfviewer

#endif // PDFPROGRAMCONTROLLER_H
