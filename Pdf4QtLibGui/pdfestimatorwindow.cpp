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


#include "pdfestimatorwindow.h"
#include "pdfpolecountsdialog.h"
#include "pdfplansetwidget.h"
#include "pdfmarkupslistwidget.h"
#include "pdfestimatelibrarydialog.h"
#include "pdfestimateworksheetdialog.h"
#include "pdfreportdialog.h"
#include "pdfpricetakeoffdialog.h"
#include "pdftakeofftemplate.h"
#include "pdftakeoffitems.h"
#include "pdfsettings.h"
#include "pdfwidgetutils.h"

#include <QDir>
#include <QMenu>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QAction>
#include <QMenuBar>
#include <QToolBar>
#include <QProcess>
#include <QSettings>
#include <QFileInfo>
#include <QStatusBar>
#include <QTableView>
#include <QTabWidget>
#include <QHeaderView>
#include <QToolButton>
#include <QBoxLayout>
#include <QCloseEvent>
#include <QFileDialog>
#include <QMessageBox>
#include <QApplication>
#include <QStandardPaths>
#include <QStandardItemModel>
#include <QFileSystemWatcher>
#include <QListWidget>
#include <QMimeData>
#include <QPushButton>
#include <QDropEvent>
#include <QDragEnterEvent>
#include <QUrl>

#include <algorithm>

namespace pdfviewer
{

class PDFEstimatorLauncherHelper
{
public:
    PDFEstimatorLauncherHelper() = delete;

    static PDFEstimatorLauncher::StartFunction& getStartFunction()
    {
        static PDFEstimatorLauncher::StartFunction function;
        return function;
    }
};

QString PDFEstimatorLauncher::getProgramPath(const QString& program)
{
    return QDir(QCoreApplication::applicationDirPath()).filePath(program);
}

bool PDFEstimatorLauncher::startProgram(const QString& program, const QStringList& fileNames, QString* errorMessage)
{
    QStringList arguments;
    const QString settingsPath = pdf::PDFSettings::getSettingsPath();
    if (!settingsPath.isEmpty())
    {
        arguments << QString("--config=%1").arg(settingsPath);
    }
    for (const QString& fileName : fileNames)
    {
        arguments << QDir::toNativeSeparators(QFileInfo(fileName).absoluteFilePath());
    }

    const QString programPath = getProgramPath(program);
    if (const StartFunction& function = PDFEstimatorLauncherHelper::getStartFunction())
    {
        return function(programPath, arguments);
    }

#if defined(Q_OS_WIN)
    const QString executablePath = programPath + QStringLiteral(".exe");
#else
    const QString executablePath = programPath;
#endif

    if (!QFileInfo::exists(executablePath))
    {
        if (errorMessage)
        {
            *errorMessage = QApplication::translate("PDFEstimatorLauncher", "The program '%1' is not installed next to this program.").arg(QDir::toNativeSeparators(executablePath));
        }
        return false;
    }

    if (!QProcess::startDetached(executablePath, arguments, QFileInfo(executablePath).absolutePath()))
    {
        if (errorMessage)
        {
            *errorMessage = QApplication::translate("PDFEstimatorLauncher", "The program '%1' can't be started.").arg(QDir::toNativeSeparators(executablePath));
        }
        return false;
    }

    return true;
}

bool PDFEstimatorLauncher::startEstimator(const QStringList& fileNames, QString* errorMessage)
{
    return startProgram(QString::fromLatin1(ESTIMATOR_PROGRAM), fileNames, errorMessage);
}

bool PDFEstimatorLauncher::startEditor(const QStringList& fileNames, QString* errorMessage)
{
    return startProgram(QString::fromLatin1(EDITOR_PROGRAM), fileNames, errorMessage);
}

void PDFEstimatorLauncher::setStartFunction(StartFunction function)
{
    PDFEstimatorLauncherHelper::getStartFunction() = std::move(function);
}

PDFEstimatorMainWindow::PDFEstimatorMainWindow(QWidget* parent) :
    BaseClass(parent),
    m_planSetWidget(new PDFPlanSetWidget(nullptr, this)),
    m_tabWidget(new QTabWidget(this)),
    m_estimateView(new QTableView(this)),
    m_estimateModel(new QStandardItemModel(this)),
    m_totalLabel(new QLabel(this)),
    m_guideFrame(new QFrame(this)),
    m_guideLabel(new QLabel(m_guideFrame)),
    m_loadStarterButton(new QPushButton(tr("Load Starter Library"), m_guideFrame)),
    m_importPriceListButton(new QPushButton(tr("Import Price List..."), m_guideFrame)),
    m_priceRowsButton(new QPushButton(tr("Price Takeoff Rows..."), m_guideFrame)),
    m_guidePriceLibraryButton(new QPushButton(tr("Price Library..."), m_guideFrame)),
    m_fileSystemWatcher(new QFileSystemWatcher(this)),
    m_reloadTimer(new QTimer(this))
{
    setObjectName("PDFEstimatorMainWindow");
    setAttribute(Qt::WA_DeleteOnClose, false);
    setAcceptDrops(true);

    m_planSetWidget->setObjectName("estimatorPlanSetWidget");
    m_tabWidget->setObjectName("estimatorTabWidget");

    m_estimateView->setObjectName("estimatorEstimateView");
    m_estimateView->setModel(m_estimateModel);
    m_estimateView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_estimateView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_estimateView->setSelectionMode(QAbstractItemView::SingleSelection);
    m_estimateView->setWordWrap(false);
    m_estimateView->verticalHeader()->hide();
    m_estimateView->verticalHeader()->setDefaultSectionSize(pdf::PDFWidgetUtils::scaleDPI_y(this, 22));

    m_totalLabel->setObjectName("estimatorTotalLabel");
    m_totalLabel->setWordWrap(true);
    m_totalLabel->setMinimumWidth(1);

    // Start page shown instead of the empty estimate: open a job, recent jobs
    m_startWidget = new QWidget(this);
    m_startWidget->setObjectName("estimatorStartWidget");
    {
        QVBoxLayout* startLayout = new QVBoxLayout(m_startWidget);
        QLabel* startLabel = new QLabel(tr("<h3>Start an estimate</h3>"
                                           "<p>Open the PDF plan with the takeoff (counted and measured in PDF4QT Editor) or a job of several plans. "
                                           "You can also drop PDF files onto this window - several files become one job.</p>"), m_startWidget);
        startLabel->setWordWrap(true);
        QPushButton* openButton = new QPushButton(tr("Open Job or PDF..."), m_startWidget);
        openButton->setObjectName("estimatorStartOpenButton");
        connect(openButton, &QPushButton::clicked, this, &PDFEstimatorMainWindow::onOpenTriggered);

        m_recentJobsList = new QListWidget(m_startWidget);
        m_recentJobsList->setObjectName("estimatorRecentJobsList");
        m_recentJobsList->setToolTip(tr("Double-click a job to open it"));
        connect(m_recentJobsList, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) { openRecentFile(item->data(Qt::UserRole).toString()); });

        QHBoxLayout* openLayout = new QHBoxLayout();
        openLayout->addWidget(openButton);
        openLayout->addStretch(1);
        startLayout->addWidget(startLabel);
        startLayout->addLayout(openLayout);
        startLayout->addSpacing(pdf::PDFWidgetUtils::scaleDPI_y(this, 8));
        startLayout->addWidget(new QLabel(tr("<b>Recent jobs</b>"), m_startWidget));
        startLayout->addWidget(m_recentJobsList, 1);
    }


    // Guide of a new user: an empty price library or takeoff rows without a price give a $0 estimate
    m_guideFrame->setObjectName("estimatorGuideFrame");
    m_guideFrame->setFrameShape(QFrame::StyledPanel);
    m_guideFrame->setAutoFillBackground(true);
    QPalette guidePalette = m_guideFrame->palette();
    guidePalette.setColor(QPalette::Window, guidePalette.color(QPalette::ToolTipBase));
    guidePalette.setColor(QPalette::WindowText, guidePalette.color(QPalette::ToolTipText));
    m_guideFrame->setPalette(guidePalette);
    m_guideLabel->setObjectName("estimatorGuideLabel");
    m_guideLabel->setWordWrap(true);
    m_guideLabel->setTextFormat(Qt::RichText);
    m_guideLabel->setMinimumWidth(1);
    m_loadStarterButton->setObjectName("estimatorLoadStarterButton");
    m_loadStarterButton->setToolTip(tr("Poles, fixtures, conduit and wire, trenching, bores, handholes, panels and restoration "
                                       "with typical material prices and labor hours - adjust them to your prices later"));
    m_importPriceListButton->setObjectName("estimatorImportPriceListButton");
    m_priceRowsButton->setObjectName("estimatorPriceRowsButton");
    m_guidePriceLibraryButton->setObjectName("estimatorGuidePriceLibraryButton");
    QHBoxLayout* guideButtonsLayout = new QHBoxLayout();
    guideButtonsLayout->addWidget(m_loadStarterButton);
    guideButtonsLayout->addWidget(m_priceRowsButton);
    guideButtonsLayout->addWidget(m_importPriceListButton);
    guideButtonsLayout->addWidget(m_guidePriceLibraryButton);
    guideButtonsLayout->addStretch();
    QVBoxLayout* guideLayout = new QVBoxLayout(m_guideFrame);
    guideLayout->addWidget(m_guideLabel);
    guideLayout->addLayout(guideButtonsLayout);
    m_guideFrame->hide();
    connect(m_loadStarterButton, &QPushButton::clicked, this, &PDFEstimatorMainWindow::loadStarterLibrary);
    connect(m_importPriceListButton, &QPushButton::clicked, this, &PDFEstimatorMainWindow::importPriceList);
    connect(m_priceRowsButton, &QPushButton::clicked, this, &PDFEstimatorMainWindow::priceTakeoffRows);
    connect(m_guidePriceLibraryButton, &QPushButton::clicked, this, [this]() { editPriceLibrary(); });

    QWidget* estimatePage = new QWidget(m_tabWidget);
    QVBoxLayout* estimateLayout = new QVBoxLayout(estimatePage);
    estimateLayout->addWidget(m_guideFrame);
    estimateLayout->addWidget(m_startWidget, 1);
    estimateLayout->addWidget(m_estimateView, 1);
    estimateLayout->addWidget(m_totalLabel);
    m_tabWidget->addTab(estimatePage, tr("Estimate"));
    m_tabWidget->addTab(m_planSetWidget, tr("Job and Takeoff"));
    setCentralWidget(m_tabWidget);

    m_reloadTimer->setSingleShot(true);
    m_reloadTimer->setInterval(1000);

    createActions();

    connect(m_planSetWidget, &PDFPlanSetWidget::contentChanged, this, &PDFEstimatorMainWindow::onContentChanged);
    connect(m_planSetWidget, &PDFPlanSetWidget::titleChanged, this, &PDFEstimatorMainWindow::updateTitle);
    connect(m_planSetWidget, &PDFPlanSetWidget::openFileRequested, this, [this](QString fileName, pdf::PDFInteger)
    {
        QString errorMessage;
        if (!PDFEstimatorLauncher::startEditor({ fileName }, &errorMessage))
        {
            QMessageBox::critical(this, tr("Open in Editor"), errorMessage);
        }
    });
    connect(m_estimateView, &QTableView::doubleClicked, this, [this](const QModelIndex& index)
    {
        const int lineIndex = index.data(PDFMarkupsListWidget::EstimateLineIndexRole).toInt();
        if (lineIndex >= 0 && size_t(lineIndex) < m_estimate.lines.size())
        {
            // The estimate is computed again by the edit, so the line is copied
            const pdf::PDFEstimateLine line = m_estimate.lines[lineIndex];
            editPriceLibrary(&line);
        }
    });
    connect(m_fileSystemWatcher, &QFileSystemWatcher::fileChanged, this, &PDFEstimatorMainWindow::onFileChanged);
    connect(m_reloadTimer, &QTimer::timeout, this, [this]()
    {
        updateWatchedFiles();
        m_planSetWidget->refresh();
    });

    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    restoreGeometry(settings.value("Estimator/Geometry").toByteArray());
    if (!settings.contains("Estimator/Geometry"))
    {
        resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(1200, 800)));
    }

    updateEstimate();
    updateTitle();
}

PDFEstimatorMainWindow::~PDFEstimatorMainWindow()
{

}

void PDFEstimatorMainWindow::createActions()
{
    QMenu* fileMenu = menuBar()->addMenu(tr("&File"));
    QAction* openAction = fileMenu->addAction(tr("&Open..."), this, &PDFEstimatorMainWindow::onOpenTriggered);
    openAction->setObjectName("actionEstimatorOpen");
    openAction->setShortcut(QKeySequence::Open);
    openAction->setToolTip(tr("Open a job (plan set) or a PDF file with the takeoff"));
    QAction* saveAction = fileMenu->addAction(tr("&Save Job"), this, [this]() { saveJob(false); });
    saveAction->setObjectName("actionEstimatorSave");
    saveAction->setShortcut(QKeySequence::Save);
    saveAction->setToolTip(tr("Save the job (files, takeoff items, job values and the estimate worksheet) into the set file"));
    fileMenu->addAction(tr("Save Job &As..."), this, [this]() { saveJob(true); })->setObjectName("actionEstimatorSaveAs");
    m_recentFilesMenu = fileMenu->addMenu(tr("Open &Recent"));
    m_recentFilesMenu->setObjectName("menuEstimatorRecentFiles");
    connect(m_recentFilesMenu, &QMenu::aboutToShow, this, &PDFEstimatorMainWindow::updateRecentFilesMenu);
    fileMenu->addSeparator();
    QAction* reloadAction = fileMenu->addAction(tr("&Reload Takeoff"), m_planSetWidget, &PDFPlanSetWidget::refresh);
    reloadAction->setObjectName("actionEstimatorReload");
    reloadAction->setShortcut(QKeySequence::Refresh);
    reloadAction->setToolTip(tr("Read the takeoff of the PDF files again (files saved by the editor are read again automatically)"));
    QAction* editorAction = fileMenu->addAction(tr("Open in &Editor"), this, &PDFEstimatorMainWindow::openInEditor);
    editorAction->setObjectName("actionEstimatorOpenInEditor");
    editorAction->setToolTip(tr("Open the PDF files of the job in PDF4QT Editor to draw and measure the takeoff"));
    fileMenu->addSeparator();
    fileMenu->addAction(tr("E&xit"), this, &QWidget::close)->setShortcut(QKeySequence::Quit);

    QMenu* estimateMenu = menuBar()->addMenu(tr("&Estimate"));
    QAction* priceLibraryAction = estimateMenu->addAction(tr("&Price Library..."), this, [this]() { editPriceLibrary(); });
    priceLibraryAction->setObjectName("actionEstimatorPriceLibrary");
    priceLibraryAction->setToolTip(tr("Cost items (material, labor, equipment), assemblies, crews and labor factors; import of the price lists of the suppliers"));
    QAction* starterAction = estimateMenu->addAction(tr("Load &Starter Library"), this, &PDFEstimatorMainWindow::loadStarterLibrary);
    starterAction->setObjectName("actionEstimatorLoadStarter");
    starterAction->setToolTip(m_loadStarterButton->toolTip());
    QAction* priceRowsAction = estimateMenu->addAction(tr("Price &Takeoff Rows..."), this, &PDFEstimatorMainWindow::priceTakeoffRows);
    priceRowsAction->setObjectName("actionEstimatorPriceRows");
    priceRowsAction->setToolTip(tr("Pick the assemblies pricing the takeoff rows, which have no price"));
    estimateMenu->addAction(tr("P&oles, Bases and Heads..."), this, &PDFEstimatorMainWindow::showPoleCounts)->setObjectName("actionEstimatorPoleCounts");
    estimateMenu->addAction(tr("&Circuits and Wire Sizes..."), this, &PDFEstimatorMainWindow::showCircuitSizes)->setObjectName("actionEstimatorCircuitSizes");
    QAction* worksheetAction = estimateMenu->addAction(tr("Estimate &Worksheet..."), m_planSetWidget, &PDFPlanSetWidget::onEditWorksheetTriggered);
    worksheetAction->setObjectName("actionEstimatorWorksheet");
    worksheetAction->setToolTip(tr("Estimate worksheet of the job: lines not on the plan, quantities and prices of this job, alternates, markups, bond, contingency and the bid"));
    QAction* reportsAction = estimateMenu->addAction(tr("&Reports..."), this, &PDFEstimatorMainWindow::showReports);
    reportsAction->setObjectName("actionEstimatorReports");
    reportsAction->setToolTip(tr("Reports from templates - material list, labor summary, quantities by sheet, space or phase, estimate - as PDF or Excel"));
    estimateMenu->addSeparator();
    estimateMenu->addAction(tr("Estimate to E&xcel..."), this, [this]() { onExportEstimateTriggered(true); })->setObjectName("actionEstimatorExportXlsx");
    estimateMenu->addAction(tr("Estimate to &CSV..."), this, [this]() { onExportEstimateTriggered(false); })->setObjectName("actionEstimatorExportCsv");
    estimateMenu->addSeparator();
    estimateMenu->addAction(tr("&Bid to Excel..."), m_planSetWidget, &PDFPlanSetWidget::onExportBidXlsxTriggered)->setObjectName("actionEstimatorBidXlsx");
    estimateMenu->addAction(tr("Pr&oposal (PDF)..."), m_planSetWidget, &PDFPlanSetWidget::onExportProposalTriggered)->setObjectName("actionEstimatorProposal");

    QToolBar* toolBar = addToolBar(tr("Estimate"));
    toolBar->setObjectName("estimatorToolBar");
    toolBar->setToolButtonStyle(Qt::ToolButtonTextOnly);
    toolBar->setMovable(false);
    toolBar->addAction(openAction);
    toolBar->addAction(saveAction);
    toolBar->addAction(reloadAction);
    toolBar->addSeparator();
    toolBar->addAction(priceLibraryAction);
    toolBar->addAction(worksheetAction);
    toolBar->addAction(reportsAction);

    QToolButton* exportButton = new QToolButton(toolBar);
    exportButton->setText(tr("Export"));
    exportButton->setPopupMode(QToolButton::InstantPopup);
    QMenu* exportMenu = new QMenu(exportButton);
    for (QAction* action : estimateMenu->actions())
    {
        if (action->objectName().startsWith(QLatin1String("actionEstimatorExport")) ||
            action->objectName() == QLatin1String("actionEstimatorBidXlsx") ||
            action->objectName() == QLatin1String("actionEstimatorProposal"))
        {
            exportMenu->addAction(action);
        }
    }
    exportButton->setMenu(exportMenu);
    toolBar->addWidget(exportButton);
    toolBar->addSeparator();
    toolBar->addAction(editorAction);
}

bool PDFEstimatorMainWindow::openFile(const QString& fileName)
{
    const QFileInfo fileInfo(fileName);
    if (!fileInfo.exists())
    {
        QMessageBox::critical(this, tr("Open"), tr("The file '%1' does not exist.").arg(QDir::toNativeSeparators(fileName)));
        return false;
    }

    if (!askToSaveChanges())
    {
        return false;
    }

    m_importWorksheetsPending = false;
    if (fileInfo.suffix().compare(pdf::PDFPlanSet::getFileSuffix(), Qt::CaseInsensitive) == 0)
    {
        const bool isOpened = m_planSetWidget->openPlanSet(fileInfo.absoluteFilePath());
        if (isOpened)
        {
            addRecentFile(fileInfo.absoluteFilePath());
        }
        return isOpened;
    }

    const QString jobFileName = findJobFile(fileInfo.absoluteFilePath());
    if (!jobFileName.isEmpty())
    {
        const bool isOpened = m_planSetWidget->openPlanSet(jobFileName);
        if (isOpened)
        {
            addRecentFile(jobFileName);
        }
        return isOpened;
    }

    // A new job of the file, the estimate worksheet stored in the file is taken
    pdf::PDFPlanSet planSet;
    planSet.addFile(fileInfo.absoluteFilePath());
    m_importWorksheetsPending = true;
    m_planSetWidget->setPlanSet(planSet);
    addRecentFile(fileInfo.absoluteFilePath());
    return true;
}

bool PDFEstimatorMainWindow::openFiles(const QStringList& fileNames)
{
    if (fileNames.isEmpty())
    {
        return false;
    }

    if (fileNames.size() == 1)
    {
        return openFile(fileNames.front());
    }

    // A job among the files is opened, the PDF files become a new job
    for (const QString& fileName : fileNames)
    {
        if (QFileInfo(fileName).suffix().compare(pdf::PDFPlanSet::getFileSuffix(), Qt::CaseInsensitive) == 0)
        {
            return openFile(fileName);
        }
    }

    if (!askToSaveChanges())
    {
        return false;
    }

    pdf::PDFPlanSet planSet;
    for (const QString& fileName : fileNames)
    {
        const QFileInfo fileInfo(fileName);
        if (fileInfo.exists() && fileInfo.suffix().compare(QLatin1String("pdf"), Qt::CaseInsensitive) == 0)
        {
            planSet.addFile(fileInfo.absoluteFilePath());
        }
    }

    if (planSet.isEmpty())
    {
        return false;
    }

    m_importWorksheetsPending = true;
    m_planSetWidget->setPlanSet(planSet);
    return true;
}

QStringList PDFEstimatorMainWindow::getRecentFiles() const
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    return settings.value("Estimator/RecentFiles").toStringList();
}

void PDFEstimatorMainWindow::addRecentFile(const QString& fileName)
{
    const QString absoluteFileName = QFileInfo(fileName).absoluteFilePath();
    QStringList files = getRecentFiles();
    files.erase(std::remove_if(files.begin(), files.end(), [&absoluteFileName](const QString& file) { return pdf::PDFPlanSet::isSameFile(file, absoluteFileName); }), files.end());
    files.prepend(absoluteFileName);
    while (files.size() > MAX_RECENT_FILES)
    {
        files.removeLast();
    }

    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.setValue("Estimator/RecentFiles", files);
    updateStartPage();
}

void PDFEstimatorMainWindow::openRecentFile(const QString& fileName)
{
    if (!QFileInfo::exists(fileName))
    {
        QMessageBox::warning(this, tr("Open Recent"), tr("The file '%1' no longer exists, it is removed from the recent jobs.").arg(QDir::toNativeSeparators(fileName)));
        QStringList files = getRecentFiles();
        files.removeAll(fileName);
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
        settings.setValue("Estimator/RecentFiles", files);
        updateStartPage();
        return;
    }

    openFile(fileName);
}

void PDFEstimatorMainWindow::updateRecentFilesMenu()
{
    m_recentFilesMenu->clear();
    const QStringList files = getRecentFiles();
    int index = 1;
    for (const QString& fileName : files)
    {
        const QString text = index < 10 ? QString("&%1 %2").arg(index).arg(QFileInfo(fileName).fileName()) : QFileInfo(fileName).fileName();
        QAction* action = m_recentFilesMenu->addAction(text, this, [this, fileName]() { openRecentFile(fileName); });
        action->setToolTip(QDir::toNativeSeparators(fileName));
        action->setStatusTip(QDir::toNativeSeparators(fileName));
        ++index;
    }

    if (files.isEmpty())
    {
        m_recentFilesMenu->addAction(tr("(No recent jobs)"))->setEnabled(false);
    }
}

void PDFEstimatorMainWindow::updateStartPage()
{
    const bool isEmpty = m_planSetWidget->getPlanSet().isEmpty();
    m_startWidget->setVisible(isEmpty);
    m_estimateView->setVisible(!isEmpty);

    m_recentJobsList->clear();
    for (const QString& fileName : getRecentFiles())
    {
        const QFileInfo fileInfo(fileName);
        const bool isJob = fileInfo.suffix().compare(pdf::PDFPlanSet::getFileSuffix(), Qt::CaseInsensitive) == 0;
        QListWidgetItem* item = new QListWidgetItem(QString("%1    %2").arg(fileInfo.completeBaseName(), QDir::toNativeSeparators(fileInfo.absolutePath())), m_recentJobsList);
        item->setData(Qt::UserRole, fileName);
        item->setToolTip(isJob ? tr("Job: %1").arg(QDir::toNativeSeparators(fileName)) : tr("PDF plan: %1").arg(QDir::toNativeSeparators(fileName)));
        if (!fileInfo.exists())
        {
            item->setForeground(m_recentJobsList->palette().brush(QPalette::Disabled, QPalette::Text));
        }
    }
}

QStringList PDFEstimatorMainWindow::getDroppedFiles(const QMimeData* mimeData)
{
    QStringList files;
    if (!mimeData || !mimeData->hasUrls())
    {
        return files;
    }

    for (const QUrl& url : mimeData->urls())
    {
        const QString fileName = url.toLocalFile();
        const QString suffix = QFileInfo(fileName).suffix();
        if (!fileName.isEmpty() &&
            (suffix.compare(QLatin1String("pdf"), Qt::CaseInsensitive) == 0 || suffix.compare(pdf::PDFPlanSet::getFileSuffix(), Qt::CaseInsensitive) == 0))
        {
            files << fileName;
        }
    }

    return files;
}

void PDFEstimatorMainWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (!getDroppedFiles(event->mimeData()).isEmpty())
    {
        event->acceptProposedAction();
    }
}

void PDFEstimatorMainWindow::dropEvent(QDropEvent* event)
{
    const QStringList files = getDroppedFiles(event->mimeData());
    if (!files.isEmpty())
    {
        event->acceptProposedAction();

        // The drop is finished first, the opening may ask questions
        QTimer::singleShot(0, this, [this, files]() { openFiles(files); });
    }
}

QString PDFEstimatorMainWindow::findJobFile(const QString& pdfFileName)
{
    const QFileInfo fileInfo(pdfFileName);
    const QDir directory = fileInfo.absoluteDir();
    const QString suffix = pdf::PDFPlanSet::getFileSuffix();

    QStringList candidates;
    const QString sameName = directory.filePath(fileInfo.completeBaseName() + QStringLiteral(".") + suffix);
    if (QFileInfo::exists(sameName))
    {
        candidates << sameName;
    }
    for (const QString& entry : directory.entryList({ QStringLiteral("*.") + suffix }, QDir::Files, QDir::Name))
    {
        const QString candidate = directory.filePath(entry);
        if (!pdf::PDFPlanSet::isSameFile(candidate, sameName))
        {
            candidates << candidate;
        }
    }

    for (const QString& candidate : candidates)
    {
        std::optional<pdf::PDFPlanSet> planSet = pdf::PDFPlanSet::load(candidate, nullptr);
        if (planSet && planSet->indexOf(fileInfo.absoluteFilePath()) >= 0)
        {
            return candidate;
        }
    }

    return QString();
}

bool PDFEstimatorMainWindow::saveJob(bool saveAs)
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    if (planSet.isEmpty())
    {
        QMessageBox::information(this, tr("Save Job"), tr("Open a PDF file with the takeoff or a plan set first."));
        return false;
    }

    QString fileName = planSet.getFileName();
    if (saveAs || fileName.isEmpty())
    {
        QString defaultFileName = fileName;
        if (defaultFileName.isEmpty())
        {
            const QFileInfo firstFile(planSet.getFiles().front().fileName);
            defaultFileName = firstFile.dir().filePath(firstFile.completeBaseName() + QStringLiteral(".") + pdf::PDFPlanSet::getFileSuffix());
        }

        fileName = QFileDialog::getSaveFileName(this, tr("Save Job"), defaultFileName, tr("Jobs (plan sets) (*.%1)").arg(pdf::PDFPlanSet::getFileSuffix()));
        if (fileName.isEmpty())
        {
            return false;
        }

        if (QFileInfo(fileName).suffix().isEmpty())
        {
            fileName += QStringLiteral(".") + pdf::PDFPlanSet::getFileSuffix();
        }
    }

    QString errorMessage;
    if (!m_planSetWidget->savePlanSet(fileName, &errorMessage))
    {
        QMessageBox::critical(this, tr("Save Job"), errorMessage);
        return false;
    }

    addRecentFile(fileName);

    return true;
}

bool PDFEstimatorMainWindow::askToSaveChanges()
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    if (!m_planSetWidget->isModified() || planSet.isEmpty())
    {
        return true;
    }

    const QMessageBox::StandardButton button = QMessageBox::question(this, tr("Save Job"),
                                                                     tr("The job '%1' has been changed. Do you want to save it?").arg(planSet.getDisplayName()),
                                                                     QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    switch (button)
    {
        case QMessageBox::Save:
            return saveJob(false);

        case QMessageBox::Discard:
            return true;

        default:
            return false;
    }
}

void PDFEstimatorMainWindow::updateEstimate()
{
    m_estimate = m_planSetWidget->calculateEstimate();
    PDFMarkupsListWidget::fillEstimateModel(m_estimateModel, m_estimate);
    m_estimateView->resizeColumnsToContents();
    updateTotal();
    updateStartPage();
}

void PDFEstimatorMainWindow::updateTotal()
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    QString text;
    if (planSet.isEmpty())
    {
        text = tr("Open a PDF file with the takeoff (drawn and measured in PDF4QT Editor) or a job, which lists the PDF files of the plan set.");
    }
    else if (pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName).isEmpty())
    {
        text = tr("The price library is empty, the estimate can't be priced.");
    }
    else
    {
        text = tr("Total: %1").arg(pdf::PDFEstimator::formatCurrency(m_estimate.total));
        if (m_estimate.laborHours > 0.0)
        {
            text += QStringLiteral("    ") + tr("Labor: %1 hr").arg(pdf::PDFMarkupsList::formatValue(m_estimate.laborHours));
        }
        if (m_estimate.unpricedCount > 0)
        {
            text += QStringLiteral("    ") + tr("%n takeoff item(s) without a price - double-click to add an assembly", nullptr, m_estimate.unpricedCount);
        }
        if (m_estimate.formulaErrorCount > 0)
        {
            text += QStringLiteral("    ") + tr("%n formula error(s) - see the lines marked with the error", nullptr, m_estimate.formulaErrorCount);
        }
        if (m_estimate.placeholderCount > 0)
        {
            text += QStringLiteral("    ") + tr("%n line(s) priced by placeholder prices - no final quote until they are replaced", nullptr, m_estimate.placeholderCount);
        }

        const pdf::PDFEstimateWorksheet worksheet = planSet.getJob().worksheet;
        if (!worksheet.isEmpty())
        {
            text += QStringLiteral("    ") + tr("Bid: %1").arg(pdf::PDFEstimator::formatCurrency(worksheet.calculate(m_estimate).total));
        }
    }
    m_totalLabel->setText(text);
    updateGuide();
}

void PDFEstimatorMainWindow::updateGuide()
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    const bool libraryEmpty = pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName).isEmpty();
    const std::vector<PDFPriceTakeoffDialog::Row> unpricedRows = PDFPriceTakeoffDialog::getUnpricedRows(m_estimate);

    if (planSet.isEmpty() || (!libraryEmpty && unpricedRows.empty()))
    {
        m_guideFrame->hide();
        return;
    }

    QString text;
    if (libraryEmpty)
    {
        text = tr("<b>The estimate is $0, because your price library is empty.</b> The takeoff is read, but nothing has a price yet. "
                  "Load the site lighting and electrical starter library (poles, fixtures, conduit and wire, trenching, bores, handholes, "
                  "panels and restoration with typical material prices and labor hours) and change the prices to yours later, "
                  "or import the price list of your supplier.");
    }
    else
    {
        QStringList labels;
        for (const PDFPriceTakeoffDialog::Row& row : unpricedRows)
        {
            if (labels.size() == 3)
            {
                labels << QStringLiteral("...");
                break;
            }
            labels << row.label.toHtmlEscaped();
        }
        text = tr("<b>%n takeoff row(s) have no price:</b> %1. Their names don't match an assembly of the price library. "
                  "Pick the assembly that prices each of them - the price library remembers it for the next jobs.", nullptr, int(unpricedRows.size()))
               .arg(labels.join(QStringLiteral(", ")));
    }

    m_guideLabel->setText(text);
    m_loadStarterButton->setVisible(libraryEmpty);
    m_importPriceListButton->setVisible(libraryEmpty);
    m_priceRowsButton->setVisible(!libraryEmpty);
    m_loadStarterButton->setDefault(libraryEmpty);
    m_priceRowsButton->setDefault(!libraryEmpty);
    m_guideFrame->show();
}

void PDFEstimatorMainWindow::setPriceLibrary(const pdf::PDFEstimateLibrary& library)
{
    if (!pdf::PDFEstimateLibrary::save(library, m_estimateLibraryFileName))
    {
        QMessageBox::critical(this, tr("Price Library"), tr("Can't write the file '%1'.").arg(QDir::toNativeSeparators(getEstimateLibraryFileName())));
    }

    updateEstimate();
    m_planSetWidget->updateJobView();
}

bool PDFEstimatorMainWindow::loadStarterLibrary()
{
    const pdf::PDFTakeoffTemplates templates = pdf::PDFTakeoffTemplateManager::getBuiltInTemplates();
    if (templates.empty())
    {
        return false;
    }

    const pdf::PDFTakeoffTemplate& starter = templates.front();
    pdf::PDFEstimateLibrary library = pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName);
    pdf::PDFTakeoffItemLibrary takeoffItems = pdf::PDFTakeoffItemLibrary::load(m_takeoffItemLibraryFileName);
    const pdf::PDFTakeoffTemplateApplyResult result = pdf::PDFTakeoffTemplateManager::apply(starter, takeoffItems, library, false);

    // The takeoff items are written first, so a failure leaves the price library as it was
    if (!pdf::PDFTakeoffItemLibrary::save(takeoffItems, m_takeoffItemLibraryFileName) ||
        !pdf::PDFEstimateLibrary::save(library, m_estimateLibraryFileName))
    {
        QMessageBox::critical(this, tr("Load Starter Library"), tr("The libraries can't be written, the starter library has not been loaded."));
        return false;
    }

    updateEstimate();
    m_planSetWidget->updateJobView();
    statusBar()->showMessage(tr("%1 loaded: %2").arg(starter.name, result.getSummary()), 15000);
    return true;
}

void PDFEstimatorMainWindow::priceTakeoffRows()
{
    const std::vector<PDFPriceTakeoffDialog::Row> rows = PDFPriceTakeoffDialog::getUnpricedRows(m_estimate);
    if (rows.empty())
    {
        QMessageBox::information(this, tr("Price Takeoff Rows"), tr("Every takeoff row of the estimate has an assembly."));
        return;
    }

    PDFPriceTakeoffDialog dialog(pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName), rows, this);
    if (dialog.exec() == QDialog::Accepted && dialog.getPricedRowCount() > 0)
    {
        setPriceLibrary(dialog.getLibrary());
    }
}

void PDFEstimatorMainWindow::importPriceList()
{
    PDFEstimateLibraryDialog dialog(pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName), this);
    QMetaObject::invokeMethod(&dialog, &PDFEstimateLibraryDialog::startPriceListImport, Qt::QueuedConnection);
    if (dialog.exec() == QDialog::Accepted)
    {
        setPriceLibrary(dialog.getLibrary());
    }
}

void PDFEstimatorMainWindow::editPriceLibrary(const pdf::PDFEstimateLine* line)
{
    PDFEstimateLibraryDialog dialog(pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName), this);
    if (line)
    {
        dialog.showEstimateLine(*line);
    }

    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    setPriceLibrary(dialog.getLibrary());
}

void PDFEstimatorMainWindow::showPoleCounts()
{
    const pdf::PDFEstimateLibrary library = pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName);
    PDFPoleCountsDialog dialog(pdf::PDFPoleCounts::calculate(m_planSetWidget->getPricedMarkups(library)), this);
    dialog.exec();
}

void PDFEstimatorMainWindow::showCircuitSizes()
{
    const pdf::PDFEstimateLibrary library = pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName);
    PDFCircuitSizingDialog dialog(pdf::PDFVoltageDrop::sizeCircuits(m_planSetWidget->getPricedMarkups(library), library.wireSizing), library.wireSizing, this);
    dialog.exec();
}

void PDFEstimatorMainWindow::showReports()
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    const pdf::PDFEstimateLibrary library = pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName);
    PDFReportDialog dialog(m_planSetWidget->getPricedMarkups(library), library, planSet.isEmpty() ? QString() : planSet.getDisplayName(), m_reportLibraryFileName, this);
    dialog.exec();
}

bool PDFEstimatorMainWindow::exportEstimate(const QString& fileName, QString* errorMessage) const
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    return pdf::PDFEstimator::writeFile(fileName, m_estimate, planSet.isEmpty() ? QString() : planSet.getDisplayName(), errorMessage);
}

void PDFEstimatorMainWindow::openInEditor()
{
    QStringList fileNames;
    for (const pdf::PDFPlanSetFile& file : m_planSetWidget->getPlanSet().getFiles())
    {
        fileNames << file.fileName;
    }

    if (fileNames.isEmpty())
    {
        QMessageBox::information(this, tr("Open in Editor"), tr("The job has no PDF files."));
        return;
    }

    QString errorMessage;
    if (!PDFEstimatorLauncher::startEditor(fileNames, &errorMessage))
    {
        QMessageBox::critical(this, tr("Open in Editor"), errorMessage);
    }
}

void PDFEstimatorMainWindow::setEstimateLibraryFileName(const QString& fileName)
{
    m_estimateLibraryFileName = fileName;
    m_planSetWidget->setEstimateLibraryFileName(fileName);
    updateEstimate();
}

void PDFEstimatorMainWindow::setTakeoffItemLibraryFileName(const QString& fileName)
{
    m_takeoffItemLibraryFileName = fileName;
    m_planSetWidget->setTakeoffItemLibraryFileName(fileName);
}

QString PDFEstimatorMainWindow::getEstimateLibraryFileName() const
{
    return m_estimateLibraryFileName.isEmpty() ? pdf::PDFEstimateLibrary::getDefaultFileName() : m_estimateLibraryFileName;
}

void PDFEstimatorMainWindow::closeEvent(QCloseEvent* event)
{
    if (!askToSaveChanges())
    {
        event->ignore();
        return;
    }

    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.setValue("Estimator/Geometry", saveGeometry());
    BaseClass::closeEvent(event);
}

void PDFEstimatorMainWindow::onOpenTriggered()
{
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString filter = tr("Jobs and PDF files (*.%1 *.pdf);;Jobs (plan sets) (*.%1);;PDF files (*.pdf)").arg(pdf::PDFPlanSet::getFileSuffix());
    const QString fileName = QFileDialog::getOpenFileName(this, tr("Open"), directory, filter);
    if (!fileName.isEmpty())
    {
        openFile(fileName);
    }
}

void PDFEstimatorMainWindow::onExportEstimateTriggered(bool excel)
{
    const QString suffix = excel ? QStringLiteral(".xlsx") : QStringLiteral(".csv");
    const QString filter = excel ? tr("Excel workbooks (*.xlsx)") : tr("CSV files (*.csv)");
    QString fileName = QFileDialog::getSaveFileName(this, tr("Export Estimate"), getDefaultExportFileName(tr(" Estimate") + suffix), filter);
    if (fileName.isEmpty())
    {
        return;
    }

    if (!fileName.endsWith(suffix, Qt::CaseInsensitive))
    {
        fileName += suffix;
    }

    QString errorMessage;
    if (!exportEstimate(fileName, &errorMessage))
    {
        QMessageBox::critical(this, tr("Export Estimate"), errorMessage);
    }
}

void PDFEstimatorMainWindow::onContentChanged()
{
    const pdf::PDFPlanSetFileContents& contents = m_planSetWidget->getContents();
    const bool isRead = !m_planSetWidget->isRefreshing() && std::all_of(contents.cbegin(), contents.cend(), [](const pdf::PDFPlanSetFileContent& content) { return content.isValid(); });
    if (m_importWorksheetsPending && isRead)
    {
        // The worksheet of a single file (stored in the file by older versions) becomes the worksheet of the new job
        m_importWorksheetsPending = false;
        if (m_planSetWidget->getJob().worksheet.isEmpty())
        {
            m_planSetWidget->importFileWorksheets();
        }
    }

    updateEstimate();
    updateWatchedFiles();
    updateTitle();
}

void PDFEstimatorMainWindow::onFileChanged(const QString& fileName)
{
    Q_UNUSED(fileName);

    // The editor saves the file (often by writing a new file and renaming it),
    // the file is read again, when the saving is over
    m_reloadTimer->start();
}

void PDFEstimatorMainWindow::updateWatchedFiles()
{
    const QStringList oldFiles = m_fileSystemWatcher->files();
    if (!oldFiles.isEmpty())
    {
        m_fileSystemWatcher->removePaths(oldFiles);
    }

    QStringList files;
    for (const pdf::PDFPlanSetFile& file : m_planSetWidget->getPlanSet().getFiles())
    {
        if (QFileInfo::exists(file.fileName))
        {
            files << file.fileName;
        }
    }

    if (!files.isEmpty())
    {
        m_fileSystemWatcher->addPaths(files);
    }
}

void PDFEstimatorMainWindow::updateTitle()
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    QString title = planSet.isEmpty() ? tr("No Job") : planSet.getDisplayName();
    if (m_planSetWidget->isModified())
    {
        title += QStringLiteral("*");
    }
    setWindowTitle(title);
}

QString PDFEstimatorMainWindow::getDefaultExportFileName(const QString& suffix) const
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    if (planSet.isEmpty())
    {
        return QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(tr("Job") + suffix);
    }

    const QFileInfo firstFile(planSet.getFileName().isEmpty() ? planSet.getFiles().front().fileName : planSet.getFileName());
    return firstFile.dir().filePath(planSet.getDisplayName() + suffix);
}

}   // namespace pdfviewer
