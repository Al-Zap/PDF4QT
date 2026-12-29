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


#ifndef PDFESTIMATORWINDOW_H
#define PDFESTIMATORWINDOW_H

#include "pdfviewerglobal.h"
#include "pdfjobrecovery.h"
#include "pdfestimate.h"
#include "pdfrequestforquote.h"
#include "pdfquotecheck.h"

#include <QMainWindow>

#include <array>
#include <functional>
#include <memory>
#include <set>

class QFrame;
class QLabel;
class QListWidget;
class QDropEvent;
class QDragEnterEvent;
class QPushButton;
class QTimer;
class QMenu;
class QMimeData;
class QAction;
class QTreeView;
class QLineEdit;
class QCheckBox;
class QToolButton;
class QSortFilterProxyModel;
class QTabWidget;
class QStandardItemModel;
class QFileSystemWatcher;

namespace pdfviewer
{
class PDFPlanSetWidget;

/// Starts the applications of PDF4QT from another application: the editor starts
/// the estimator with the document or the plan set, the estimator starts the editor
/// with the files of the job. The programs are looked up in the directory of the
/// running program (installed side by side, also in the AppImage and the Flatpak).
class PDF4QTLIBGUILIBSHARED_EXPORT PDFEstimatorLauncher
{
public:
    PDFEstimatorLauncher() = delete;

    /// Function starting the program (the tests replace it, so no process is started)
    using StartFunction = std::function<bool(const QString& program, const QStringList& arguments)>;

    /// Returns the path of the program of PDF4QT (without the suffix of the executables)
    static QString getProgramPath(const QString& program);

    /// Starts the program of PDF4QT with the files. The settings path given on the command
    /// line of this program is passed to the started program.
    static bool startProgram(const QString& program, const QStringList& fileNames, QString* errorMessage);

    /// Starts PDF4QT Estimator with the PDF files or the plan set file
    static bool startEstimator(const QStringList& fileNames, QString* errorMessage);

    /// Starts PDF4QT Editor with the PDF files (each in its tab)
    static bool startEditor(const QStringList& fileNames, QString* errorMessage);

    /// Replaces the function starting the programs (empty = start the process)
    static void setStartFunction(StartFunction function);

    static constexpr const char* ESTIMATOR_PROGRAM = "Pdf4QtEstimator";
    static constexpr const char* EDITOR_PROGRAM = "Pdf4QtEditor";
};

/// Main window of PDF4QT Estimator, the estimating program separated from the editor.
/// The takeoff is drawn and measured in the editor, the estimator reads it from the PDF
/// files of the job and prices it: price library (cost items, assemblies, crews, price
/// lists of the suppliers), estimate of the whole job, estimate worksheet with the bid
/// and the proposal letter, report templates and exports. A job is a plan set (set file
/// *.pdf4qtset) - the worksheet of the job is stored in the set file, so the estimator
/// never writes into the PDF files, which are edited in the editor at the same time.
/// A single PDF file opened in the estimator uses the set file next to it, which lists
/// the file, or a new job of this file is created (with the worksheet stored in the file
/// by older versions). PDF files saved by the editor are read again automatically.
///
/// The window leads the user from the takeoff to the quote by the steps above the
/// estimate (Plans, Prices, Job Details, Check, Quote): each step tells its state and
/// opens its place, the step to do next is emphasized. The estimate is a tree of the
/// takeoff rows (quantity, price of one unit, total) with their cost lines below them,
/// the totals and the bid are in the summary next to it.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFEstimatorMainWindow : public QMainWindow
{
    Q_OBJECT

private:
    using BaseClass = QMainWindow;

public:
    explicit PDFEstimatorMainWindow(QWidget* parent = nullptr);
    virtual ~PDFEstimatorMainWindow() override;

    /// Opens a plan set file or a PDF file (with its job, see the class description).
    /// Returns false and shows the error, if the file can't be opened.
    bool openFile(const QString& fileName);

    /// Opens dropped files: a single file as openFile, several PDF files as a new job
    /// of these files. Returns false, if nothing has been opened.
    bool openFiles(const QStringList& fileNames);

    /// Starts a new job of the PDF files, also when they are in another job already. The user
    /// is asked to save the current job. Returns false, if the user cancelled it.
    bool createJob(const QStringList& pdfFileNames);

    /// Closes the job and shows the start page. The user is asked to save the job. Returns
    /// false, if the user cancelled it.
    bool closeJob();

    /// Files dropped onto the window: PDF files dropped onto an open job are added to it or
    /// opened as another job, the user is asked. Other files are opened (see openFiles).
    void dropFiles(const QStringList& fileNames);

    /// Undo and redo of the changes of the job (see PDFPlanSetWidget::undo)
    void undo();
    void redo();

    /// Jobs and PDF files opened or saved recently, the newest first
    QStringList getRecentFiles() const;

    /// Returns the directory offered by Open: the directory of the job opened last,
    /// otherwise the documents of the user
    QString getOpenDirectory() const;

    /// Adds the file at the top of the recent jobs
    void addRecentFile(const QString& fileName);

    /// Maximal count of the recent jobs
    static constexpr int MAX_RECENT_FILES = 12;

    /// Returns the set file listing the PDF file in the directory of the file
    /// (the set file of the same name first), or an empty string
    static QString findJobFile(const QString& pdfFileName);

    /// Returns all set files in the directory of the first PDF file, which list all of
    /// the PDF files (the set file of the name of the first PDF file first)
    static QStringList findJobFiles(const QStringList& pdfFileNames);

    /// Saves the job (asks for the set file name, when the job has none). Returns false, if it was not saved.
    bool saveJob(bool saveAs);

    /// Starts writing of the recovery copy of the job with unsaved changes (see PDFJobRecovery).
    /// The copies left by a crash are offered, when their job is opened, or by \p offerJobRecovery.
    /// \param directory Directory of the copies, if empty, then the default directory is used
    void startJobRecovery(const QString& directory = QString());

    /// Writes the recovery copy, if the job has unsaved changes, otherwise removes it
    void updateJobRecovery();

    /// Offers the recovery copies left by a crash: of the opened job, or all of them without a job
    void offerJobRecovery();

    /// Shows the recovered job with its unsaved changes, the changes saved into the job file
    /// in the meantime are merged. The copy is replaced by the copy of this window.
    void restoreJob(const PDFJobRecovery::Item& item);

    /// Asks the user to save the changes of the job. Returns false, if the user cancelled it.
    bool askToSaveChanges();

    /// Estimate of the whole job, as it is shown
    const pdf::PDFEstimate& getEstimate() const { return m_estimate; }

    /// Computes the estimate again (the price library or the takeoff has been changed)
    void updateEstimate();

    /// Shows the price library (at the assembly of the line of the estimate, if given)
    /// \param line Line of the estimate, or nullptr
    /// \param showPrice Show the cost item of the line with the focus in its price
    void editPriceLibrary(const pdf::PDFEstimateLine* line = nullptr, bool showPrice = false);

    /// Loads the built-in site lighting and electrical starter library into the price
    /// library and the takeoff items of the user (things the user has are kept, see
    /// PDFTakeoffTemplateManager::apply). Returns false, if the libraries can't be written.
    bool loadStarterLibrary();

    /// Shows the dialog pricing the takeoff rows without an assembly (PDFPriceTakeoffDialog)
    void priceTakeoffRows();

    /// Opens the price library at the first line of the bid, which needs a better price (its
    /// quantity can't be calculated, or its price is a placeholder)
    void fixPrices();

    /// Asks the user to confirm the prices, which the price library remembers from an earlier
    /// job for the names of the takeoff (fixture types such as SL1 are other fixtures on other
    /// jobs), or to pick other ones. The answer is stored in the job.
    void confirmPrices();

    /// Takeoff rows of the bid priced as on an earlier job and not confirmed for this one
    const std::vector<pdf::PDFEstimateLine>& getUnconfirmedPrices() const { return m_unconfirmedPrices; }

    /// Returns true, if the takeoff row is priced by an assembly picked for its label in the
    /// dialog of the takeoff rows (an alias of the assembly), so another one can be picked
    bool canPickOtherAssembly(const pdf::PDFEstimateLine& line) const;

    /// Picks another assembly for a takeoff row priced by a picked assembly. This job uses
    /// it, the price library remembers it for the next jobs.
    void pickOtherAssembly(const pdf::PDFEstimateLine& line);

    /// Shows the price library with the import of a price list of a supplier
    void importPriceList();

    /// Material of the bid of the job to ask the suppliers for prices (see PDFRequestForQuote)
    pdf::PDFRequestForQuoteLines getRequestForQuoteLines() const;

    /// Returns the warning, that material is missing in the request for quote (plans, which can't
    /// be read, takeoff rows without a price, formula errors); empty, if nothing is missing
    QString getMissingMaterialNotice() const;

    /// Shows the request for quote to the suppliers (PDFRequestForQuoteDialog) with the
    /// material of the bid and the project of the job details
    void requestQuotes();

    /// Shows the dialog of the reports of the takeoff of the job
    void showPoleCounts();
    void showCircuitSizes();
    void showReports();

    /// Writes the estimate of the job into an Excel (.xlsx) or a CSV file
    bool exportEstimate(const QString& fileName, QString* errorMessage) const;

    /// Steps from the takeoff to the quote
    enum class Step
    {
        Plans,          ///< PDF files of the job with the takeoff
        Prices,         ///< Every takeoff row has a real price
        JobDetails,     ///< Estimate worksheet: lines, markups, job and proposal texts
        Check,          ///< Check of the quote before sending
        Quote,          ///< Proposal and the exports
        Count
    };

    enum class StepState
    {
        Done,           ///< Nothing to do
        Attention,      ///< Something must be solved
        ToDo,           ///< Not done yet
        Disabled        ///< Can't be done yet (no job)
    };

    struct StepInfo
    {
        StepState state = StepState::ToDo;
        QString text;       ///< State in words, shown below the name of the step
    };

    /// Returns the state of the step
    StepInfo getStepInfo(Step step) const { return m_stepInfos[size_t(step)]; }

    /// Returns the step to do next (the first step, which is not done)
    Step getNextStep() const;

    /// Does the step: opens the place, where the step is done
    void activateStep(Step step);

    /// Problems of the quote found by the check before sending (empty without a job)
    const pdf::PDFQuoteCheckIssues& getQuoteCheckIssues() const { return m_checkIssues; }

    /// Shows the problems of the quote with the ways to solve them
    void showQuoteCheck();

    /// Copies the text of the quote for QuickBooks into the clipboard. Returns false
    /// (and shows the reason), if the bid has placeholder prices. The user is asked,
    /// if the check of the quote found something.
    bool copyQuoteText();

    /// Shows the export of the bid to the accounting programs (PDFAccountingExportDialog:
    /// QuickBooks Desktop, QuickBooks Online, Buildertrend). It is refused, when a plan
    /// of the job can't be read.
    void exportToAccounting();

    /// Shows the bid log (PDFBidLogDialog): jobs with their due dates, amounts and outcomes.
    /// A job picked by Open Job is opened.
    void showBidLog();

    /// Writes the job into the bid log: project, client and bid date of the job details and
    /// the bid total. Called when the job is saved. Returns false, if the log can't be
    /// read or written (the saved job is not affected).
    bool recordJobInBidLog();

    /// File of the bid log (empty = the bid log of the user)
    void setBidLogFileName(const QString& fileName);

    /// Shows the cost lines below the takeoff rows of the estimate (or only the rows)
    void setDetailsVisible(bool visible);

    /// Opens the files of the job in the editor
    void openInEditor();

    /// Price library file (empty = the price library of the user, shared with the editor)
    void setEstimateLibraryFileName(const QString& fileName);
    QString getEstimateLibraryFileName() const;

    /// Takeoff items file (empty = the takeoff items of the user, shared with the editor)
    void setTakeoffItemLibraryFileName(const QString& fileName);

    /// Report templates file (empty = the templates of the user)
    void setReportLibraryFileName(const QString& fileName) { m_reportLibraryFileName = fileName; }

    PDFPlanSetWidget* getPlanSetWidget() const { return m_planSetWidget; }
    QTabWidget* getTabWidget() const { return m_tabWidget; }
    QTreeView* getEstimateView() const { return m_estimateView; }
    QLineEdit* getFilterEdit() const { return m_filterEdit; }
    QCheckBox* getDetailsCheckBox() const { return m_detailsCheckBox; }
    QLabel* getSummaryLabel() const { return m_summaryLabel; }
    QToolButton* getStepButton(Step step) const { return m_stepButtons[size_t(step)]; }
    QStandardItemModel* getEstimateModel() const { return m_estimateModel; }
    QLabel* getTotalLabel() const { return m_totalLabel; }
    QWidget* getStartWidget() const { return m_startWidget; }
    QListWidget* getRecentJobsList() const { return m_recentJobsList; }
    QLabel* getBidsDueLabel() const { return m_bidsDueLabel; }
    QFrame* getGuideFrame() const { return m_guideFrame; }
    QLabel* getGuideLabel() const { return m_guideLabel; }
    QPushButton* getLoadStarterButton() const { return m_loadStarterButton; }
    QPushButton* getImportPriceListButton() const { return m_importPriceListButton; }
    QPushButton* getPriceRowsButton() const { return m_priceRowsButton; }
    QPushButton* getConfirmPricesButton() const { return m_confirmPricesButton; }
    QPushButton* getGuideEditorButton() const { return m_guideEditorButton; }

protected:
    virtual void closeEvent(QCloseEvent* event) override;
    virtual void changeEvent(QEvent* event) override;
    virtual bool eventFilter(QObject* watched, QEvent* event) override;
    virtual void dragEnterEvent(QDragEnterEvent* event) override;
    virtual void dropEvent(QDropEvent* event) override;

private:
    void createActions();
    void onOpenTriggered();
    void onNewJobTriggered();
    void updateActions();
    void updateUndoActions();
    void startReadingMessage();
    void onExportEstimateTriggered(bool excel);
    void onContentChanged();
    void onFileChanged(const QString& fileName);
    void checkFilesOnDisk();
    void updateWatchedFiles();
    void updateTitle();
    void updateTotal();
    void updateStartPage();
    void updateBidsDue();
    void updateRecentFilesMenu();
    void openRecentFile(const QString& fileName);
    static QStringList getDroppedFiles(const QMimeData* mimeData);
    void updateGuide();
    QString chooseJobFile(const QStringList& pdfFileNames, bool& isCancelled);

    /// Returns the estimate without the lines excluded in the worksheet of the job and
    /// with the counts of what is still to be solved in the lines of the bid
    static pdf::PDFEstimate createBidEstimate(const pdf::PDFEstimate& estimate, const pdf::PDFEstimateWorksheet& worksheet);
    void updateSteps();
    void updateSummary();
    void fillEstimateTree();
    void onEstimateContextMenu(const QPoint& point);
    void onEstimateActivated(const QModelIndex& index);
    QWidget* createStepBar();

    /// Assembly picked by the user for a takeoff label
    struct PickedAssembly
    {
        QString label;
        pdf::PDFAssemblyBasis basis = pdf::PDFAssemblyBasis::Count;
        QString assemblyId;     ///< Empty id = no price
    };

    /// Stores the picked assemblies in the job and remembers them in the price library
    void setPickedAssemblies(const std::vector<PickedAssembly>& pickedAssemblies);

    /// Shows the dialog with the rows and the assemblies, which price them now, and stores
    /// the picked ones. Returns false, if the user cancelled it.
    bool pickAssemblies(const std::vector<pdf::PDFEstimateLine>& lines, const QString& title, const QString& hint, const QString& buttonText);

    void setPriceLibrary(const pdf::PDFEstimateLibrary& library);
    bool checkPriceLibraryFile();
    void restorePriceLibrary();
    void reloadJob();
    QString getDefaultExportFileName(const QString& suffix) const;

    PDFPlanSetWidget* m_planSetWidget = nullptr;
    QTabWidget* m_tabWidget = nullptr;
    QTreeView* m_estimateView = nullptr;
    QSortFilterProxyModel* m_estimateProxyModel = nullptr;
    QLineEdit* m_filterEdit = nullptr;
    QCheckBox* m_detailsCheckBox = nullptr;
    QWidget* m_estimateWidget = nullptr;
    QFrame* m_summaryFrame = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QWidget* m_stepBar = nullptr;
    std::array<QToolButton*, size_t(Step::Count)> m_stepButtons = { };
    std::array<StepInfo, size_t(Step::Count)> m_stepInfos = { };
    QMenu* m_quoteMenu = nullptr;
    pdf::PDFQuoteCheckIssues m_checkIssues;
    QStandardItemModel* m_estimateModel = nullptr;
    QLabel* m_totalLabel = nullptr;
    QWidget* m_startWidget = nullptr;
    QListWidget* m_recentJobsList = nullptr;
    QLabel* m_bidsDueLabel = nullptr;
    QString m_bidLogFileName;
    QMenu* m_recentFilesMenu = nullptr;
    QFrame* m_guideFrame = nullptr;
    QLabel* m_guideLabel = nullptr;
    QPushButton* m_loadStarterButton = nullptr;
    QPushButton* m_importPriceListButton = nullptr;
    QPushButton* m_priceRowsButton = nullptr;
    QPushButton* m_confirmPricesButton = nullptr;
    QPushButton* m_guidePriceLibraryButton = nullptr;
    QPushButton* m_restoreLibraryButton = nullptr;
    QPushButton* m_guideEditorButton = nullptr;
    QAction* m_undoAction = nullptr;
    QAction* m_redoAction = nullptr;
    QFileSystemWatcher* m_fileSystemWatcher = nullptr;
    QTimer* m_reloadTimer = nullptr;
    QTimer* m_priceLibraryTimer = nullptr;
    std::set<QString> m_changedFiles;   ///< Files, whose watching starts again (a file replaced by a new one is another file)
    QString m_estimateLibraryFileName;
    QString m_reportLibraryFileName;
    QString m_takeoffItemLibraryFileName;
    pdf::PDFEstimate m_estimate;
    std::vector<pdf::PDFEstimateLine> m_unconfirmedPrices;
    pdf::PDFEstimate m_bidEstimate;     ///< Estimate without the lines excluded in the job details (what is left to be priced)
    pdf::PDFWorksheetResult m_bidResult; ///< Bid: the estimate with the changes of the job details
    std::unique_ptr<PDFJobRecovery> m_jobRecovery;
    QTimer* m_jobRecoveryTimer = nullptr;
    QString m_recoveryOfferedJob;       ///< Job, whose recovery copies were offered last (see updateTitle)
    bool m_isOfferingRecovery = false;
    bool m_importWorksheetsPending = false;
    bool m_bidLogPending = false;       ///< Job was saved, before its plans were read - its total is written into the bid log later
    bool m_plansChanged = false;            ///< A plan was changed on the disk and will be read again
    bool m_readingMessagePending = false;   ///< The plans are read again, the user is told, when it is done
    pdf::PDFReal m_totalBeforeReading = 0.0;
};

}   // namespace pdfviewer

#endif // PDFESTIMATORWINDOW_H
