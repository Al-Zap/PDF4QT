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

#ifndef PDFPLANSETWIDGET_H
#define PDFPLANSETWIDGET_H

#include "pdfviewerglobal.h"
#include "pdfplanset.h"
#include "pdfquotecheck.h"

#include <QWidget>
#include <QFuture>
#include <QPointer>

#include <atomic>
#include <map>
#include <memory>

class QLabel;
class QTimer;
class QAction;
class QCheckBox;
class QLineEdit;
class QTabWidget;
class QToolButton;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace pdf
{
class PDFBatchCancelToken;
}

namespace pdfviewer
{
class PDFEditorTabWindow;
class PDFEditorMainWindow;
class PDFEstimateWorksheetDialog;

/// Panel of a plan set in the window with the tabs: several PDF files handled as one set.
/// It shows the sheets of all files, the markups, the fixture counts and the takeoff summary
/// of all files, exports the takeoff of the set to Excel, CSV and a PDF report, finds a text
/// in all files and replaces the sheets of the set by the sheets of revisions. Files of the
/// set are opened in the tabs of the window, when the user goes to a sheet or to a markup.
/// Content of the files open in the tabs is taken from the tabs (with the unsaved changes),
/// the other files are read from the disk on a worker thread. The Job tab holds one job
/// of all files (see pdf::PDFPlanSetJob): the takeoff items of the job, job values of their
/// properties, the estimate of all files and the estimate worksheet with the bid, stored
/// in the set file.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFPlanSetWidget : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFPlanSetWidget(PDFEditorTabWindow* tabWindow, QWidget* parent);
    virtual ~PDFPlanSetWidget() override;

    /// Tabs of the panel
    enum Page
    {
        SheetsPage,
        MarkupsPage,
        CountsPage,
        TakeoffPage,
        FindPage,
        JobPage
    };

    const pdf::PDFPlanSet& getPlanSet() const { return m_planSet; }

    /// Replaces the set (the user is not asked to save the old one)
    /// \param planSet Plan set
    /// \param isSaved False for a new set, which would be lost without saving
    void setPlanSet(const pdf::PDFPlanSet& planSet, bool isSaved = true);

    /// Opens the set file. Returns false and shows the error, if it can't be read.
    bool openPlanSet(const QString& fileName);

    /// Shows a recovered set with changes, which were not saved. Changes saved into the set
    /// file in the meantime are merged.
    /// \param planSet Set with the changes
    /// \param savedPlanSet Set without the changes, as it was in its file
    void restorePlanSet(const pdf::PDFPlanSet& planSet, const pdf::PDFPlanSet& savedPlanSet);

    /// Returns the set, as it was in its file, when it was read or written here
    const pdf::PDFPlanSet& getSavedPlanSet() const { return m_savedPlanSet; }

    /// Returns true, if the set or its open job details have changes, which are not saved
    bool hasUnsavedWork() const;

    /// Returns true, if the changes, which are not saved, were made by the user. A new job of
    /// more plans is not saved from the start, but nothing was done in it yet.
    bool hasUnsavedChangesOfUser() const;

    /// Returns the set with the changes typed in the open job details, which are not accepted yet
    pdf::PDFPlanSet getPlanSetWithOpenJobDetails() const;

    /// Saves the set into the file
    bool savePlanSet(const QString& fileName, QString* errorMessage);

    /// Reads the changes, which another program (the editor or the estimator) saved into the
    /// set file, and merges them with the changes made here (PDFPlanSet::merge). Returns
    /// true, if the set has been changed.
    bool mergeSavedChanges();

    /// Returns the plan files, whose takeoff is not in the estimate (names with the reason):
    /// files, which can't be read, and files, which are still being read
    QStringList getUnreadFiles() const;

    /// Returns true, if the set file or a plan file, which was read from the disk, was
    /// changed there since then (also when it was removed or put back). The notification
    /// about the change can be lost on network drives and in synchronized folders.
    bool hasFilesChangedOnDisk() const;

    /// Adds the suffix of the set files to the name typed by the user in a save dialog. The
    /// dialog asked before a file is overwritten only for the typed name, so the user is
    /// asked here, if the file with the suffix exists. Returns an empty name, if the user
    /// does not want to overwrite it.
    static QString completeSetFileName(QWidget* parent, const QString& title, const QString& fileName);

    /// Adds the files to the set (files already in the set are skipped), returns count of the added files
    int addFiles(const QStringList& fileNames);

    /// Adds the PDF files of the folder and its subfolders, returns count of the added files
    int addFolder(const QString& directory);

    /// Asks the user to save the changes of the set. Returns false, if the user cancelled it.
    bool askToSaveChanges();

    /// Returns true, if the set has changes, which are not saved
    bool isModified() const { return m_modified; }

    /// Undo and redo of the changes of the set and of its job (added and removed files, the
    /// name, takeoff items, job values and job details). The PDF files are never changed by
    /// them. Changes read from the set file meanwhile (see mergeSavedChanges) are kept.
    bool canUndo() const { return m_undoIndex > 0; }
    bool canRedo() const { return m_undoIndex < m_undoSteps.size(); }
    QString getUndoText() const { return canUndo() ? m_undoSteps[m_undoIndex - 1].text : QString(); }
    QString getRedoText() const { return canRedo() ? m_undoSteps[m_undoIndex].text : QString(); }
    void undo();
    void redo();

    /// Forgets the changes, which can be undone
    void clearUndo();

    /// Maximal count of the changes, which can be undone
    static constexpr size_t MAX_UNDO_STEPS = 100;

    /// Reads the content of all files again (files open in the tabs from the tabs)
    void refresh();

    /// Returns true, while the files are read
    bool isRefreshing() const { return m_refreshResult != nullptr; }

    /// Returns true, while the sheet numbers of the title blocks are read (the takeoff of
    /// the files is shown already)
    bool isReadingTitleBlocks() const { return !m_titleBlockFileNames.empty(); }

    /// Waits for the end of the reading of the files (with the sheet numbers of the title
    /// blocks) and of the search (used by the tests)
    void waitForBackgroundWork();

    const pdf::PDFPlanSetFileContents& getContents() const { return m_contents; }
    const pdf::PDFPlanSetSheets& getSheets() const { return m_sheets; }
    const pdf::PDFMarkupsListItems& getMarkups() const { return m_markups; }

    /// Returns the markups as they are priced: plain markups priced by an assembly of their
    /// name get the properties of the takeoff item of that assembly (PDFEstimator::applyAssemblyItemProperties)
    pdf::PDFMarkupsListItems getPricedMarkups(const pdf::PDFEstimateLibrary& library) const;
    const pdf::PDFPlanSetFindResults& getFindResults() const { return m_findResults; }

    /// Finds the text in all files of the set (in the background)
    void find(const QString& text, bool caseSensitive, bool wholeWords);

    /// Returns true, while the text is searched
    bool isFinding() const { return m_findFuture.isRunning(); }

    /// Opens the file of the set in a tab and shows the page
    /// \param fileIndex Index of the file in the set
    /// \param pageIndex Page index
    /// \param rectangle Rectangle on the page, which is made visible (can be empty)
    /// \param annotation Annotation, which is selected (can be invalid)
    void goTo(int fileIndex, pdf::PDFInteger pageIndex, QRectF rectangle = QRectF(), pdf::PDFObjectReference annotation = pdf::PDFObjectReference());

    /// Exports the takeoff of the set to Excel
    bool exportTakeoffXlsx(const QString& fileName, QString* errorMessage) const;

    /// Exports the markups of the set to a CSV file
    bool exportMarkupsCsv(const QString& fileName, QString* errorMessage) const;

    /// Replaces the sheets of the set by the sheets of the revision files. The files of
    /// the set with replaced sheets are opened in tabs and changed there (undo is possible,
    /// the user saves them). Returns the plans of the revisions.
    /// \param revisionFileNames Revision files
    /// \param confirm Ask the user before the sheets are replaced
    std::vector<pdf::PDFPlanSetReplacePlan> replaceSheets(const QStringList& revisionFileNames, bool confirm);

    QTabWidget* getTabWidget() const { return m_tabWidget; }

    /// Returns the job of the set (takeoff items, job values, estimate worksheet)
    pdf::PDFPlanSetJob getJob() const { return m_planSet.getJob(); }

    /// Sets the job of the set (the set is modified, the takeoff is computed again)
    void setJob(const pdf::PDFPlanSetJob& job);

    /// Price library and takeoff item library (empty = the default files of the user)
    void setEstimateLibraryFileName(const QString& fileName) { m_estimateLibraryFileName = fileName; }

    /// Returns the price library with the assemblies picked for the takeoff labels in this job
    /// (see pdf::PDFPlanSetJob::applyLabelAssemblies). It gives the prices of the job, but it
    /// must not be saved as the price library.
    pdf::PDFEstimateLibrary getJobPriceLibrary() const;

    /// Returns the takeoff rows priced as on an earlier job and not confirmed for this one
    /// (see pdf::PDFPlanSetJob::getUnconfirmedPrices)
    /// \param estimate Estimate of the job
    std::vector<pdf::PDFEstimateLine> getUnconfirmedPrices(const pdf::PDFEstimate& estimate) const;
    void setTakeoffItemLibraryFileName(const QString& fileName) { m_takeoffItemLibraryFileName = fileName; }

    /// Estimate of all files of the set (by spaces, the same as the estimate worksheet uses)
    pdf::PDFEstimate calculateEstimate() const;

    /// Estimate of all files of the set priced by another price library (not saved yet)
    pdf::PDFEstimate calculateEstimate(const pdf::PDFEstimateLibrary& library) const;

    /// Bid of the estimate worksheet of the job
    pdf::PDFWorksheetResult calculateBid() const;

    /// Adds the takeoff items used by the markups of all files to the job. Returns count of the added items.
    int addSetItemsToJob();

    /// Replaces the items of the job by the items of the library with the same id. Returns count of the changed items.
    int updateJobItemsFromLibrary();

    /// Removes the item from the job (the markups keep it)
    void removeJobItem(const QString& itemId);

    /// Sets the job values of the properties of the item (empty value = value of the item)
    void setJobInputs(const QString& itemId, const pdf::PDFTakeoffPropertyList& inputs);

    /// Merges the estimate worksheets stored in the files into the worksheet of the job.
    /// Returns count of the files with a worksheet.
    int importFileWorksheets();

    /// Creates the dialog of the estimate worksheet of the job (the caller owns it)
    PDFEstimateWorksheetDialog* createWorksheetDialog();

    /// What the check of the quote knows besides the worksheet: pole counts, plan review clouds, past quotes
    pdf::PDFQuoteCheckInputs getQuoteCheckInputs() const;

    /// Writes the bid of the job into an Excel workbook
    bool exportBidXlsx(const QString& fileName, QString* errorMessage) const;

    /// Writes the proposal letter of the job as a PDF file
    bool exportProposal(const QString& fileName, QString* errorMessage, bool draft = false) const;

    /// Enables the estimating of the job (estimate, estimate worksheet, bid and proposal,
    /// on by default). The editor turns it off and offers Open in Estimator instead.
    void setEstimatingEnabled(bool enabled);
    bool isEstimatingEnabled() const { return m_estimatingEnabled; }

    /// Shows the estimate worksheet of the job, the changed worksheet is stored in the set
    void onEditWorksheetTriggered();

    /// Returns the job details of a job, which has none yet: the name of the job and
    /// the own company of the job details accepted last
    pdf::PDFEstimateWorksheet getDefaultWorksheet() const;

    /// Shows the estimate worksheet of the job with a row selected: the line of the estimate,
    /// the line added in the job details (by its id) or a line of the small job rules (by its key)
    void editWorksheet(int estimateLineIndex = -1, const QString& extraLineId = QString(), const QString& rowKey = QString());

    /// Asks for the file and writes the bid of the job into an Excel workbook / the proposal
    void onExportBidXlsxTriggered();
    void onExportProposalTriggered();

    /// Shows the job again (the price library has been changed)
    void updateJobView() { rebuildJob(); }

    /// Saves the set (when it is modified) and opens it in the estimator application
    void openInEstimator();

    QAction* getOpenInEstimatorAction() const { return m_openInEstimatorAction; }

    QTreeWidget* getJobTree() const { return m_jobTree; }
    QLabel* getJobStatusLabel() const { return m_jobStatusLabel; }
    QLabel* getEstimateLabel() const { return m_estimateLabel; }

    /// Role of the id of the takeoff item of a row of the job tree
    static constexpr int JobItemIdRole = Qt::UserRole + 10;

signals:
    /// Content of the set (files, sheets, markups) has been changed
    void contentChanged();

    /// Search in the files has finished
    void findFinished();

    /// The set file name or the modified flag has been changed
    void titleChanged();

    /// Undo or redo is possible or not, or it has another text
    void undoChanged();

    /// A place in a file of the set should be shown, but the panel is not in the
    /// editor (it is in the estimator), so the host opens the file itself
    void openFileRequested(QString fileName, pdf::PDFInteger pageIndex);

private:
    struct RefreshResult;

    /// Change of the set made by the user
    struct UndoStep
    {
        QString text;               ///< What was changed
        pdf::PDFPlanSet before;
        pdf::PDFPlanSet after;
    };

    void onNewSetTriggered();
    void onOpenSetTriggered();
    bool onSaveSetTriggered(bool saveAs);
    void onAddFilesTriggered();
    void onAddFolderTriggered();
    void onRemoveFileTriggered();
    void onReplaceSheetsTriggered();
    void onExportXlsxTriggered();
    void onExportCsvTriggered();
    void onExportReportTriggered();
    void onFindTriggered();
    void onRefreshFinished();
    static bool isFileChangedOnDisk(const QString& fileName, const pdf::PDFPlanSetFileContent& content);
    void alignContents();
    void onFindResultsReady(quint64 generation, pdf::PDFPlanSetFindResults results, int filesDone);
    void onItemActivated(QTreeWidgetItem* item);
    void scheduleRefresh();
    void setModified(bool modified);
    void addUndoStep(const QString& text, const pdf::PDFPlanSet& before);
    void applyUndoStep(const pdf::PDFPlanSet& from, const pdf::PDFPlanSet& to);
    void rebuildViews();
    void rebuildSheets();
    void rebuildMarkups();
    void rebuildCounts();
    void rebuildTakeoff();
    void rebuildFindResults();
    void rebuildJob();
    void updateStatus();
    void onEditJobValuesTriggered();
    QString getSelectedJobItemId() const;
    pdf::PDFTakeoffPropertyList getJobItemProperties(const QString& itemId) const;
    void stopFind();
    QString getDefaultExportFileName(const QString& suffix) const;
    pdf::PDFDocument* getOpenDocument(const QString& fileName) const;

    PDFEditorTabWindow* m_tabWindow;
    bool m_estimatingEnabled = true;
    std::vector<QAction*> m_estimatingActions;
    QAction* m_openInEstimatorAction = nullptr;
    pdf::PDFPlanSet m_planSet;
    pdf::PDFPlanSet m_savedPlanSet;     ///< Set, as it was in its file, when it was read or written here (see mergeSavedChanges)
    QPointer<PDFEstimateWorksheetDialog> m_worksheetDialog;    ///< Open job details
    pdf::PDFEstimateWorksheet m_worksheetDialogBase;           ///< Worksheet of the job, when the job details were opened
    QDateTime m_setFileModified;        ///< Time of the last modification of the set file, when it was read or written here
    bool m_modified = false;
    bool m_isNewJob = false;            ///< New job, which has not been saved yet (not a restored one)
    std::vector<UndoStep> m_undoSteps;
    size_t m_undoIndex = 0;             ///< Count of the steps, which can be undone (the others can be redone)
    QString m_estimateLibraryFileName;
    QString m_takeoffItemLibraryFileName;

    pdf::PDFPlanSetFileContents m_contents;
    std::vector<QString> m_contentFileNames;    ///< File name of each content (parallel to m_contents)
    pdf::PDFPlanSetSheets m_sheets;
    pdf::PDFMarkupsListItems m_markups;
    std::vector<int> m_markupFileIndices;
    std::map<QString, pdf::PDFTakeoffPropertyList> m_labelProperties;   ///< Properties of the labels priced by the item of their assembly (key PDFPlanSetJob::getLabelKey), see rebuildJob

    /// Reads the sheet numbers of the title blocks of the files in the background
    void startReadingTitleBlocks(std::vector<std::pair<QByteArray, QString>> files);
    void onTitleBlockNamesFound(QByteArray key, QByteArray readKey, QStringList titleBlockNames);
    std::shared_ptr<const pdf::PDFPlanSetSheetNameCache> getSheetNameCache();

    QFuture<void> m_refreshFuture;
    std::shared_ptr<RefreshResult> m_refreshResult;
    std::vector<QFuture<void>> m_titleBlockFutures;
    std::map<QByteArray, QString> m_titleBlockFileNames; ///< Drawing keys of the files, whose title blocks are read
    std::shared_ptr<pdf::PDFBatchCancelToken> m_titleBlockCancel;
    std::shared_ptr<const pdf::PDFPlanSetSheetNameCache> m_sheetNameCache;
    bool m_refreshAgain = false;
    QTimer* m_refreshTimer;

    QFuture<void> m_findFuture;
    std::shared_ptr<std::atomic_bool> m_findCancelled;
    quint64 m_findGeneration = 0;
    int m_findFileCount = 0;
    int m_findFilesDone = 0;
    pdf::PDFPlanSetFindResults m_findResults;

    QLabel* m_titleLabel;
    QLabel* m_statusLabel;
    QTabWidget* m_tabWidget;
    QTreeWidget* m_sheetsTree;
    QLineEdit* m_markupsFilter;
    QTreeWidget* m_markupsTree;
    QTreeWidget* m_countsTree;
    QTreeWidget* m_takeoffTree;
    QLineEdit* m_findEdit;
    QCheckBox* m_findCaseSensitive;
    QCheckBox* m_findWholeWords;
    QPushButton* m_findButton;
    QLabel* m_findStatusLabel;
    QTreeWidget* m_findTree;
    QTreeWidget* m_jobTree = nullptr;
    QLabel* m_jobStatusLabel = nullptr;
    QLabel* m_estimateLabel = nullptr;
    QAction* m_saveAction;
    QAction* m_removeAction;
};

}   // namespace pdfviewer

#endif // PDFPLANSETWIDGET_H
