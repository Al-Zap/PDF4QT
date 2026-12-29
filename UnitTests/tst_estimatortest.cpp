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
#include "pdfjobrecovery.h"
#include "pdfpricetakeoffdialog.h"
#include "pdfrequestforquotedialog.h"
#include "pdfrequestforquote.h"
#include "pdfbidlogdialog.h"
#include "pdfbidlog.h"
#include "pdfplansetwidget.h"
#include "pdfmarkupslistwidget.h"
#include "pdftoolchestwidget.h"
#include "pdfeditormainwindow.h"
#include "pdfeditortabwindow.h"
#include "pdfprogramcontroller.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentwriter.h"
#include "pdfestimate.h"
#include "pdfestimateworksheet.h"
#include "pdftakeoffitems.h"
#include "pdfplanset.h"
#include "pdfutils.h"
#include "pdfribbon.h"
#include "pdfwidgetutils.h"
#include "pdfestimatelibrarydialog.h"
#include "pdfestimateworksheetdialog.h"

#include <QtTest>
#include <QFrame>
#include <QLabel>
#include <QComboBox>
#include <QStatusBar>
#include <QPushButton>
#include <QTableWidget>
#include <QAction>
#include <QTableView>
#include <QTreeView>
#include <QTreeWidget>
#include <QLineEdit>
#include <QCheckBox>
#include <QClipboard>
#include <QDialog>
#include <QListWidget>
#include <QToolButton>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QMimeData>
#include <QDropEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMenuBar>
#include <QStandardItemModel>
#include <QFileSystemWatcher>

/// Estimating split from the editor into PDF4QT Estimator (Pdf4QtEstimator):
/// the estimator opens a PDF file or a job, prices the takeoff, keeps the worksheet in
/// the set file and reads the files again when the editor saves them, the editor has
/// no estimating commands, only Open in Estimator.
class EstimatorTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanup();
    void sharedDataDirectory();
    void launcher();
    void openPdfCreatesJob();
    void openPdfUsesJobFile();
    void openPlanSet();
    void recentJobsAndDroppedFiles();
    void reloadWhenFileSaved();
    void missingPlanBlocksQuote();
    void jobChangedByEditor();
    void unreadableJobFileNotOverwritten();
    void jobRecoveredAfterCrash();
    void jobDetailsRecoveredAfterCrash();
    void jobRecoveryCopyRemoved();
    void newJobRecoveredAfterCrash();
    void planSavedWithoutNotification();
    void jobDetailsOpenDuringChanges();
    void jobFileNames();
    void damagedPriceLibrary();
    void priceLibraryChangedByEditor();
    void jobOpenedDuringReading();
    void priceLibraryAndExports();
    void guideOfNewUser();
    void stepsAndEstimateTree();
    void jobDetailsInEstimate();
    void openInEditorFromEstimator();
    void editorHasNoEstimating();
    void editorPlanSetKeepsWorksheet();
    void requestForQuote();
    void bidLog();
    void bidLogKeepsAmountOfUnreadPlans();
    void largeJobBenchmark();
    void undoOfJobChanges();
    void newAndClosedJob();
    void plansDroppedOnOpenJob();
    void plansWithoutTakeoff();
    void otherAssemblyPicked();
    void pricesConfirmedOnNewJob();
    void screenshot();

private:
    QString writeJobDocument(const QString& fileName, int count, const pdf::PDFEstimateWorksheet& worksheet);
    void installStartFunction();
    /// Clicks the button of the next message box with the text, returns the object name of the box in the parameter
    void answerMessageBox(const QString& buttonText, QString& shownText);
    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> createEstimator();

    QTemporaryDir m_directory;
    pdf::PDFEstimateLibrary m_estimateLibrary;
    pdf::PDFTakeoffItemLibrary m_itemLibrary;
    QString m_estimateLibraryFileName;
    QString m_reportLibraryFileName;
    std::vector<std::pair<QString, QStringList>> m_started;
};

void EstimatorTest::initTestCase()
{
    QVERIFY(m_directory.isValid());

    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("PDF4QT-UnitTests");
    QCoreApplication::setApplicationName("PDF4QT Estimator Test");
    QSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName()).clear();

    m_estimateLibrary = pdf::PDFEstimateLibrary::createExample();
    m_itemLibrary = pdf::PDFTakeoffItemLibrary::createExample(&m_estimateLibrary);
    QVERIFY(m_itemLibrary.findItemByName("SL1"));

    m_estimateLibraryFileName = m_directory.filePath("estimate-library.json");
    m_reportLibraryFileName = m_directory.filePath("report-templates.json");
    QVERIFY(pdf::PDFEstimateLibrary::save(m_estimateLibrary, m_estimateLibraryFileName));

    installStartFunction();
}

void EstimatorTest::installStartFunction()
{
    // No program is started by the tests
    pdfviewer::PDFEstimatorLauncher::setStartFunction([this](const QString& program, const QStringList& arguments)
    {
        m_started.emplace_back(program, arguments);
        return true;
    });
}

void EstimatorTest::cleanup()
{
    m_started.clear();
}

QString EstimatorTest::writeJobDocument(const QString& fileName, int count, const pdf::PDFEstimateWorksheet& worksheet)
{
    const pdf::PDFTakeoffItem* item = m_itemLibrary.findItemByName("SL1");
    if (!item)
    {
        return QString();
    }

    pdf::PDFDocumentBuilder builder;
    const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 1224, 792));
    for (int i = 0; i < count; ++i)
    {
        const pdf::PDFObjectReference marker = builder.createAnnotationCircle(page, QRectF(300 + 30 * i, 300, 10, 10), 1.0, Qt::yellow, Qt::black, "Alice", "SL1", "SL1");
        pdf::PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("PDF4QT_FixtureType");
        factory << QString("SL1");
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(marker, factory.takeObject());
    }
    pdf::PDFDocument document = builder.build();

    const std::vector<pdf::PDFObjectReference> annotations = document.getCatalog()->getPage(0)->getAnnotations();
    pdf::PDFDocumentBuilder itemBuilder(&document);
    if (pdf::PDFTakeoffItems::assignItem(&itemBuilder, &document, annotations, *item).size() != annotations.size())
    {
        return QString();
    }
    if (!worksheet.isEmpty())
    {
        pdf::PDFEstimateWorksheet::store(&itemBuilder, worksheet);
    }
    document = itemBuilder.build();

    pdf::PDFDocumentWriter writer(nullptr);
    if (!writer.write(fileName, &document, false))
    {
        return QString();
    }
    return QFileInfo(fileName).canonicalFilePath();
}

std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> EstimatorTest::createEstimator()
{
    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = std::make_unique<pdfviewer::PDFEstimatorMainWindow>();
    window->setEstimateLibraryFileName(m_estimateLibraryFileName);
    window->setReportLibraryFileName(m_reportLibraryFileName);
    window->setTakeoffItemLibraryFileName(m_directory.filePath("takeoff-items.json"));
    window->setBidLogFileName(m_directory.filePath("bid-log.json"));
    window->resize(1200, 800);
    window->show();
    return window;
}

void EstimatorTest::answerMessageBox(const QString& buttonText, QString& shownText)
{
    shownText.clear();
    QTimer::singleShot(0, this, [buttonText, &shownText]()
    {
        QMessageBox* messageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (!messageBox)
        {
            return;
        }

        shownText = messageBox->text();
        const QList<QAbstractButton*> buttons = messageBox->buttons();
        auto it = std::find_if(buttons.cbegin(), buttons.cend(), [&buttonText](const QAbstractButton* button) { return button->text().remove(QLatin1Char('&')) == buttonText; });
        if (it != buttons.cend())
        {
            (*it)->click();
        }
        else
        {
            shownText = QStringLiteral("button not found");
            messageBox->reject();
        }
    });
}

void EstimatorTest::sharedDataDirectory()
{
    // Unit tests keep their own directory
    const QString own = pdf::PDFSysUtils::getSharedApplicationDataDirectory();
    QVERIFY(own.endsWith(QCoreApplication::applicationName()));

    // The estimator (and other programs of PDF4QT) use the directory of the editor,
    // so the price library, the takeoff items and the report templates are shared
    const QString organization = QCoreApplication::organizationName();
    const QString application = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName("MelkaJ");
    QCoreApplication::setApplicationName("PDF4QT Estimator");
    const QString estimator = pdf::PDFSysUtils::getSharedApplicationDataDirectory();
    const QString library = pdf::PDFEstimateLibrary::getDefaultFileName();
    const QString items = pdf::PDFTakeoffItemLibrary::getDefaultFileName();
    QCoreApplication::setApplicationName("PDF4QT Editor");
    const QString editor = pdf::PDFSysUtils::getSharedApplicationDataDirectory();
    const QString editorLibrary = pdf::PDFEstimateLibrary::getDefaultFileName();
    QCoreApplication::setOrganizationName(organization);
    QCoreApplication::setApplicationName(application);

    QVERIFY(estimator.endsWith("/MelkaJ/PDF4QT Editor"));
    QCOMPARE(estimator, editor);
    QCOMPARE(library, editorLibrary);
    QVERIFY(library.endsWith("PDF4QT Editor/estimate-library.json"));
    QVERIFY(items.endsWith("PDF4QT Editor/takeoff-items.json"));
}

void EstimatorTest::launcher()
{
    const QString fileName = m_directory.filePath("launch.pdf");
    QVERIFY(pdfviewer::PDFEstimatorLauncher::startEstimator({ fileName }, nullptr));
    QCOMPARE(m_started.size(), size_t(1));
    QCOMPARE(m_started[0].first, QDir(QCoreApplication::applicationDirPath()).filePath("Pdf4QtEstimator"));
    QVERIFY(m_started[0].second.contains(QDir::toNativeSeparators(QFileInfo(fileName).absoluteFilePath())));

    QVERIFY(pdfviewer::PDFEstimatorLauncher::startEditor({ fileName }, nullptr));
    QCOMPARE(m_started[1].first, QDir(QCoreApplication::applicationDirPath()).filePath("Pdf4QtEditor"));

    // Without the replaced function, a missing program is reported
    pdfviewer::PDFEstimatorLauncher::setStartFunction(nullptr);
    QString errorMessage;
    QVERIFY(!pdfviewer::PDFEstimatorLauncher::startProgram("Pdf4QtNoSuchProgram", { fileName }, &errorMessage));
    QVERIFY(errorMessage.contains("Pdf4QtNoSuchProgram"));
    installStartFunction();
}

void EstimatorTest::openPdfCreatesJob()
{
    QDir(m_directory.path()).mkpath("single");
    pdf::PDFEstimateWorksheet worksheet;
    worksheet.job.projectName = "Devon Park";
    worksheet.extraLines.push_back({ "permit", "Electrical permit", pdf::PDFCostCategory::Other, 1.0, "ls", 500.0, QString(), QString(), QString(), QString() });
    const QString fileName = writeJobDocument(m_directory.filePath("single/lighting.pdf"), 3, worksheet);
    QVERIFY(!fileName.isEmpty());
    QVERIFY(pdfviewer::PDFEstimatorMainWindow::findJobFile(fileName).isEmpty());

    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    QVERIFY(window->getTotalLabel()->text().contains("Open a PDF file"));
    QVERIFY(window->openFile(fileName));
    pdfviewer::PDFPlanSetWidget* planSetWidget = window->getPlanSetWidget();
    planSetWidget->waitForBackgroundWork();

    // A new job of the file, not saved yet
    QCOMPARE(planSetWidget->getPlanSet().getFileCount(), size_t(1));
    QVERIFY(planSetWidget->getPlanSet().getFileName().isEmpty());
    QCOMPARE(planSetWidget->getMarkups().size(), size_t(3));

    // The takeoff is priced, the worksheet stored in the file is the worksheet of the job
    const pdf::PDFEstimate& estimate = window->getEstimate();
    QVERIFY(estimate.total > 0.0);
    QCOMPARE(estimate.unpricedCount, 0);
    // One row of the takeoff item with its cost lines below it, and the group of the lines
    // of the job, which are not on the plan (the worksheet of the file has one)
    QCOMPARE(window->getEstimateModel()->rowCount(), 2);
    QCOMPARE(window->getEstimateModel()->rowCount(window->getEstimateModel()->index(1, 0)), 1);
    QCOMPARE(window->getEstimateModel()->rowCount(window->getEstimateModel()->index(0, 0)), int(estimate.lines.size()));
    QCOMPARE(window->getEstimateModel()->index(0, 0).data().toString(), QString("SL1"));
    QCOMPARE(window->getEstimateModel()->index(0, 0).data(pdfviewer::PDFMarkupsListWidget::EstimateLineIndexRole).toInt(), 0);
    QCOMPARE(planSetWidget->getJob().worksheet.job.projectName, QString("Devon Park"));
    QCOMPARE(planSetWidget->getJob().worksheet.extraLines.size(), size_t(1));
    QVERIFY(window->getTotalLabel()->text().contains("Total:"));
    QVERIFY(window->getTotalLabel()->text().contains("Bid:"));
    QVERIFY(window->windowTitle().endsWith("*"));
    QCOMPARE(window->getTabWidget()->tabText(0), QString("Estimate"));

    // Saved next to the file, the job is found again by the file
    QVERIFY(planSetWidget->savePlanSet(m_directory.filePath("single/lighting.pdf4qtset"), nullptr));
    QVERIFY(!window->windowTitle().endsWith("*"));
    QCOMPARE(QFileInfo(pdfviewer::PDFEstimatorMainWindow::findJobFile(fileName)).fileName(), QString("lighting.pdf4qtset"));

    // The PDF file is never written by the estimator
    const QDateTime modified = QFileInfo(fileName).lastModified();
    QVERIFY(window->askToSaveChanges());
    QCOMPARE(QFileInfo(fileName).lastModified(), modified);
}

void EstimatorTest::openPdfUsesJobFile()
{
    QDir(m_directory.path()).mkpath("jobs");
    const QString first = writeJobDocument(m_directory.filePath("jobs/sheet-1.pdf"), 2, pdf::PDFEstimateWorksheet());
    const QString second = writeJobDocument(m_directory.filePath("jobs/sheet-2.pdf"), 4, pdf::PDFEstimateWorksheet());
    QVERIFY(!first.isEmpty() && !second.isEmpty());

    // A set file of another name, which lists both files
    pdf::PDFPlanSet set;
    set.setName("Warehouse");
    set.addFile(first);
    set.addFile(second);
    pdf::PDFPlanSetJob job = set.getJob();
    job.worksheet.job.projectName = "Warehouse";
    set.setJob(job);
    const QString setFileName = m_directory.filePath("jobs/warehouse.pdf4qtset");
    QVERIFY(set.save(setFileName, nullptr));

    // A set file of the same name, which doesn't list the file, is skipped
    pdf::PDFPlanSet other;
    other.addFile(first);
    QVERIFY(other.save(m_directory.filePath("jobs/sheet-2.pdf4qtset"), nullptr));

    QVERIFY(pdf::PDFPlanSet::isSameFile(pdfviewer::PDFEstimatorMainWindow::findJobFile(second), setFileName));
    QVERIFY(pdf::PDFPlanSet::isSameFile(pdfviewer::PDFEstimatorMainWindow::findJobFile(first), m_directory.filePath("jobs/sheet-2.pdf4qtset")) ||
            pdf::PDFPlanSet::isSameFile(pdfviewer::PDFEstimatorMainWindow::findJobFile(first), setFileName));

    QCOMPARE(pdfviewer::PDFEstimatorMainWindow::findJobFiles({ first }).size(), 2);
    QCOMPARE(pdfviewer::PDFEstimatorMainWindow::findJobFiles({ first, second }).size(), 1);

    // The first sheet is in two jobs, the user picks one of them, a new job or nothing
    auto chooseJob = [](int row)
    {
        QTimer::singleShot(0, [row]()
        {
            QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (dialog && dialog->objectName() == "estimatorChooseJobDialog")
            {
                QListWidget* list = dialog->findChild<QListWidget*>("estimatorChooseJobList");
                if (row >= 0 && list->count() == 3)
                {
                    list->setCurrentRow(row);
                    dialog->accept();
                    return;
                }
                dialog->reject();
            }
        });
    };
    for (int row = -1; row < 3; ++row)
    {
        std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> chooseWindow = createEstimator();
        chooseJob(row);
        QCOMPARE(chooseWindow->openFile(first), row >= 0);
        chooseWindow->getPlanSetWidget()->waitForBackgroundWork();
        const pdf::PDFPlanSet& openedSet = chooseWindow->getPlanSetWidget()->getPlanSet();
        QCOMPARE(openedSet.isEmpty(), row < 0);
        if (row >= 0)
        {
            const QStringList jobFiles = pdfviewer::PDFEstimatorMainWindow::findJobFiles({ first });
            QVERIFY(row == 2 ? openedSet.getFileName().isEmpty() : pdf::PDFPlanSet::isSameFile(openedSet.getFileName(), jobFiles[row]));
        }
    }

    // Both sheets opened at once open their job, not a new one
    {
        std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> filesWindow = createEstimator();
        QVERIFY(filesWindow->openFiles({ first, second }));
        filesWindow->getPlanSetWidget()->waitForBackgroundWork();
        QVERIFY(pdf::PDFPlanSet::isSameFile(filesWindow->getPlanSetWidget()->getPlanSet().getFileName(), setFileName));
        QCOMPARE(filesWindow->getPlanSetWidget()->getJob().worksheet.job.projectName, QString("Warehouse"));
    }

    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    QVERIFY(window->openFile(second));
    window->getPlanSetWidget()->waitForBackgroundWork();
    QVERIFY(pdf::PDFPlanSet::isSameFile(window->getPlanSetWidget()->getPlanSet().getFileName(), setFileName));
    QCOMPARE(window->getPlanSetWidget()->getMarkups().size(), size_t(6));
    QCOMPARE(window->getPlanSetWidget()->getJob().worksheet.job.projectName, QString("Warehouse"));
    QVERIFY(!window->getPlanSetWidget()->isModified());
}

void EstimatorTest::openPlanSet()
{
    QDir(m_directory.path()).mkpath("set");
    const QString file = writeJobDocument(m_directory.filePath("set/plan.pdf"), 5, pdf::PDFEstimateWorksheet());
    pdf::PDFPlanSet set;
    set.addFile(file);
    const QString setFileName = m_directory.filePath("set/job.pdf4qtset");
    QVERIFY(set.save(setFileName, nullptr));

    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    QVERIFY(window->openFile(setFileName));
    window->getPlanSetWidget()->waitForBackgroundWork();
    QCOMPARE(window->getPlanSetWidget()->getMarkups().size(), size_t(5));
    QCOMPARE(window->windowTitle(), QString("job"));
}

void EstimatorTest::recentJobsAndDroppedFiles()
{
    QDir(m_directory.path()).mkpath("recent");
    const QString first = writeJobDocument(m_directory.filePath("recent/site.pdf"), 2, pdf::PDFEstimateWorksheet());
    const QString second = writeJobDocument(m_directory.filePath("recent/building.pdf"), 3, pdf::PDFEstimateWorksheet());
    QVERIFY(!first.isEmpty() && !second.isEmpty());
    QSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName()).remove("Estimator/RecentFiles");

    // Without a job the start page is shown instead of the empty estimate
    {
        std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
        QVERIFY(window->getStartWidget()->isVisibleTo(window.get()));
        QVERIFY(!window->getEstimateView()->isVisibleTo(window.get()));
        QCOMPARE(window->getRecentJobsList()->count(), 0);

        QVERIFY(window->openFile(first));
        window->getPlanSetWidget()->waitForBackgroundWork();
        QVERIFY(!window->getStartWidget()->isVisibleTo(window.get()));
        QVERIFY(window->getEstimateView()->isVisibleTo(window.get()));
        QCOMPARE(window->getRecentFiles().size(), 1);
        QVERIFY(pdf::PDFPlanSet::isSameFile(window->getRecentFiles().front(), first));

        // The saved job is the newest, the file is listed once
        const QString setFileName = m_directory.filePath("recent/site.pdf4qtset");
        QVERIFY(window->getPlanSetWidget()->savePlanSet(setFileName, nullptr));
        window->addRecentFile(setFileName);
        window->addRecentFile(first);
        QCOMPARE(window->getRecentFiles().size(), 2);
        QVERIFY(pdf::PDFPlanSet::isSameFile(window->getRecentFiles().front(), first));
        QVERIFY(window->askToSaveChanges());
    }

    // A new window lists the recent jobs and opens them, the menu has them too
    {
        std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
        QCOMPARE(window->getRecentJobsList()->count(), 2);
        QMenu* recentMenu = window->findChild<QMenu*>("menuEstimatorRecentFiles");
        QVERIFY(recentMenu);
        Q_EMIT recentMenu->aboutToShow();
        QCOMPARE(recentMenu->actions().size(), 2);
        QVERIFY(recentMenu->actions().front()->text().contains("site.pdf"));

        Q_EMIT window->getRecentJobsList()->itemActivated(window->getRecentJobsList()->item(1));
        window->getPlanSetWidget()->waitForBackgroundWork();
        QVERIFY(pdf::PDFPlanSet::isSameFile(window->getPlanSetWidget()->getPlanSet().getFileName(), m_directory.filePath("recent/site.pdf4qtset")));
        QVERIFY(window->askToSaveChanges());
    }

    // Two dropped PDF files become one job
    {
        std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
        QMimeData mimeData;
        mimeData.setUrls({ QUrl::fromLocalFile(first), QUrl::fromLocalFile(second), QUrl::fromLocalFile(m_directory.filePath("recent/notes.txt")) });
        QDropEvent dropEvent(QPointF(10, 10), Qt::CopyAction, &mimeData, Qt::LeftButton, Qt::NoModifier);
        dropEvent.ignore();
        static_cast<QObject*>(window.get())->event(&dropEvent);
        QTRY_COMPARE(window->getPlanSetWidget()->getPlanSet().getFileCount(), size_t(2));
        window->getPlanSetWidget()->waitForBackgroundWork();
        QTRY_COMPARE(window->getPlanSetWidget()->getMarkups().size(), size_t(5));

        QVERIFY(dropEvent.isAccepted());

        // Other files are not accepted
        QMimeData textData;
        textData.setUrls({ QUrl::fromLocalFile(m_directory.filePath("recent/notes.txt")) });
        QDropEvent textEvent(QPointF(10, 10), Qt::CopyAction, &textData, Qt::LeftButton, Qt::NoModifier);
        textEvent.ignore();
        static_cast<QObject*>(window.get())->event(&textEvent);
        QVERIFY(!textEvent.isAccepted());
    }
}

void EstimatorTest::reloadWhenFileSaved()
{
    QDir(m_directory.path()).mkpath("reload");
    const QString fileName = writeJobDocument(m_directory.filePath("reload/plan.pdf"), 2, pdf::PDFEstimateWorksheet());
    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    QVERIFY(window->openFile(fileName));
    window->getPlanSetWidget()->waitForBackgroundWork();
    QCOMPARE(window->getPlanSetWidget()->getMarkups().size(), size_t(2));
    const pdf::PDFReal total = window->getEstimate().total;

    // The editor saves the file with more markers, the estimate follows
    QTest::qWait(1100); // the modification time must differ
    QVERIFY(!writeJobDocument(m_directory.filePath("reload/plan.pdf"), 4, pdf::PDFEstimateWorksheet()).isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(window->getPlanSetWidget()->getMarkups().size(), size_t(4), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(window->getEstimate().total > total, 5000);
}

void EstimatorTest::missingPlanBlocksQuote()
{
    QDir(m_directory.path()).mkpath("missing");
    const QString first = writeJobDocument(m_directory.filePath("missing/e-101.pdf"), 2, pdf::PDFEstimateWorksheet());
    const QString second = writeJobDocument(m_directory.filePath("missing/e-102.pdf"), 4, pdf::PDFEstimateWorksheet());
    pdf::PDFPlanSet set;
    set.addFile(first);
    set.addFile(second);
    const QString setFileName = m_directory.filePath("missing/job.pdf4qtset");
    QVERIFY(set.save(setFileName, nullptr));

    // One plan is moved away
    const QString hidden = m_directory.filePath("e-102-moved.pdf");
    QVERIFY(QFile::rename(second, hidden));
    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    QVERIFY(window->openFile(setFileName));
    pdfviewer::PDFPlanSetWidget* planSetWidget = window->getPlanSetWidget();
    planSetWidget->waitForBackgroundWork();
    window->updateEstimate();

    QCOMPARE(window->getEstimate().unreadFiles.size(), 1);
    QVERIFY(window->getEstimate().unreadFiles.front().contains("e-102"));
    QCOMPARE(window->getStepInfo(pdfviewer::PDFEstimatorMainWindow::Step::Plans).state, pdfviewer::PDFEstimatorMainWindow::StepState::Attention);
    QVERIFY(window->getStepInfo(pdfviewer::PDFEstimatorMainWindow::Step::Plans).text.contains("1 of 2"));
    QCOMPARE(window->getStepInfo(pdfviewer::PDFEstimatorMainWindow::Step::Check).state, pdfviewer::PDFEstimatorMainWindow::StepState::Attention);
    QVERIFY(window->getTotalLabel()->text().contains("Without the takeoff of 1 plan file"));
    QVERIFY(pdf::PDFQuoteCheck::hasErrors(window->getQuoteCheckIssues()));
    const pdf::PDFWorksheetResult bid = planSetWidget->calculateBid();
    QVERIFY(!bid.isFinalQuoteAllowed());

    // The plan is put back, it is read without Reload Takeoff
    QVERIFY(QFile::rename(hidden, second));
    QTRY_VERIFY_WITH_TIMEOUT(window->getEstimate().unreadFiles.isEmpty(), 15000);
    QCOMPARE(planSetWidget->getMarkups().size(), size_t(6));
    QCOMPARE(window->getStepInfo(pdfviewer::PDFEstimatorMainWindow::Step::Plans).state, pdfviewer::PDFEstimatorMainWindow::StepState::Done);
}

void EstimatorTest::unreadableJobFileNotOverwritten()
{
    QDir(m_directory.path()).mkpath("unreadable");
    pdf::PDFPlanSet set;
    set.addFile(writeJobDocument(m_directory.filePath("unreadable/plan.pdf"), 2, pdf::PDFEstimateWorksheet()));
    const QString setFileName = m_directory.filePath("unreadable/job.pdf4qtset");
    QVERIFY(set.save(setFileName, nullptr));

    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    QVERIFY(window->openFile(setFileName));
    pdfviewer::PDFPlanSetWidget* planSetWidget = window->getPlanSetWidget();
    planSetWidget->waitForBackgroundWork();
    pdf::PDFPlanSetJob job = planSetWidget->getJob();
    job.worksheet.job.projectName = "Devon Park";
    planSetWidget->setJob(job);

    // The file is damaged by another program, it is not overwritten and the job stays unsaved
    const QByteArray damaged = "{ \"files\": [";
    QFile file(setFileName);
    QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
    file.write(damaged);
    file.close();
    QString errorMessage;
    QVERIFY(!planSetWidget->savePlanSet(setFileName, &errorMessage));
    QVERIFY(errorMessage.contains("another name"));
    QVERIFY(planSetWidget->isModified());
    QVERIFY(file.open(QFile::ReadOnly));
    QCOMPARE(file.readAll(), damaged);
    file.close();

    // Another name keeps the work
    const QString otherFileName = m_directory.filePath("unreadable/job 2.pdf4qtset");
    QVERIFY(planSetWidget->savePlanSet(otherFileName, &errorMessage));
    QVERIFY(!planSetWidget->isModified());
    const std::optional<pdf::PDFPlanSet> saved = pdf::PDFPlanSet::load(otherFileName, nullptr);
    QVERIFY(saved);
    QCOMPARE(saved->getJob().worksheet.job.projectName, QString("Devon Park"));
}

void EstimatorTest::jobRecoveredAfterCrash()
{
    QDir(m_directory.path()).mkpath("crash");
    pdf::PDFPlanSet set;
    set.addFile(writeJobDocument(m_directory.filePath("crash/plan.pdf"), 2, pdf::PDFEstimateWorksheet()));
    const QString setFileName = m_directory.filePath("crash/job.pdf4qtset");
    QVERIFY(set.save(setFileName, nullptr));
    const QString recoveryDirectory = m_directory.filePath("crash/recovery");
    const pdfviewer::PDFJobRecovery recovery(recoveryDirectory);

    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    window->startJobRecovery(recoveryDirectory);
    QVERIFY(window->openFile(setFileName));
    window->getPlanSetWidget()->waitForBackgroundWork();
    window->updateJobRecovery();
    QVERIFY(QDir(recoveryDirectory).entryList(QDir::Files).isEmpty());

    pdf::PDFPlanSetJob job = window->getPlanSetWidget()->getJob();
    job.worksheet.job.projectName = "Devon Park";
    window->getPlanSetWidget()->setJob(job);
    window->updateJobRecovery();
    QCOMPARE(QDir(recoveryDirectory).entryList({ "*.json" }, QDir::Files).size(), 1);

    // The copy of a running window is not offered
    QVERIFY(recovery.getItems().empty());

    // The window is gone without a question, as after a crash
    window.reset();
    const std::vector<pdfviewer::PDFJobRecovery::Item> items = recovery.getItems();
    QCOMPARE(items.size(), size_t(1));
    QCOMPARE(items.front().planSet.getJob().worksheet.job.projectName, QString("Devon Park"));
    QCOMPARE(items.front().planSet.getFileName(), pdf::PDFPlanSet::load(setFileName, nullptr)->getFileName());

    // Meanwhile another computer saves the client into the job
    pdf::PDFPlanSetJob otherJob = set.getJob();
    otherJob.worksheet.job.client = "Turner";
    set.setJob(otherJob);
    QVERIFY(set.save(setFileName, nullptr));

    // The copy is offered, when the job is opened
    window = createEstimator();
    window->startJobRecovery(recoveryDirectory);
    QVERIFY(window->openFile(setFileName));
    QString message;
    QTimer timer;
    connect(&timer, &QTimer::timeout, this, [&message]()
    {
        if (QMessageBox* messageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
        {
            message = messageBox->text();
            messageBox->defaultButton()->click();
        }
    });
    timer.start(20);
    QTRY_VERIFY_WITH_TIMEOUT(window->getPlanSetWidget()->isModified(), 5000);
    timer.stop();
    QVERIFY(message.contains("job"));

    // Both changes are there, nothing is written before the user saves
    pdfviewer::PDFPlanSetWidget* planSetWidget = window->getPlanSetWidget();
    planSetWidget->waitForBackgroundWork();
    QCOMPARE(planSetWidget->getMarkups().size(), size_t(2));
    QCOMPARE(planSetWidget->getJob().worksheet.job.projectName, QString("Devon Park"));
    QCOMPARE(planSetWidget->getJob().worksheet.job.client, QString("Turner"));
    QVERIFY(pdf::PDFPlanSet::load(setFileName, nullptr)->getJob().worksheet.job.projectName.isEmpty());

    // A second crash loses nothing, saving removes the copy
    QCOMPARE(QDir(recoveryDirectory).entryList({ "*.json" }, QDir::Files).size(), 1);
    QVERIFY(QDir(recoveryDirectory).entryInfoList({ "*.json" }, QDir::Files).front().absoluteFilePath() != items.front().copyFileName);
    QVERIFY(window->saveJob(false));
    QVERIFY(QDir(recoveryDirectory).entryList(QDir::Files).isEmpty());
    const std::optional<pdf::PDFPlanSet> saved = pdf::PDFPlanSet::load(setFileName, nullptr);
    QVERIFY(saved);
    QCOMPARE(saved->getJob().worksheet.job.projectName, QString("Devon Park"));
    QCOMPARE(saved->getJob().worksheet.job.client, QString("Turner"));
}

void EstimatorTest::jobDetailsRecoveredAfterCrash()
{
    QDir(m_directory.path()).mkpath("crash-details/copy");
    const QString fileName = writeJobDocument(m_directory.filePath("crash-details/plan.pdf"), 3, pdf::PDFEstimateWorksheet());
    const QString recoveryDirectory = m_directory.filePath("crash-details/recovery");
    const QString copyDirectory = m_directory.filePath("crash-details/copy");

    // A new job, which was never saved, with the job details open
    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    window->startJobRecovery(recoveryDirectory);
    QVERIFY(window->openFile(fileName));
    window->getPlanSetWidget()->waitForBackgroundWork();

    bool isCopied = false;
    QTimer::singleShot(0, this, [&]()
    {
        pdfviewer::PDFEstimateWorksheetDialog* dialog = qobject_cast<pdfviewer::PDFEstimateWorksheetDialog*>(QApplication::activeModalWidget());
        QVERIFY(dialog);
        pdf::PDFWorksheetExtraLine line;
        line.description = "Lift rental";
        line.unitCost = 275.0;
        dialog->addExtraLine(line);
        window->updateJobRecovery();

        // What a crash would leave at this moment
        for (const QFileInfo& fileInfo : QDir(recoveryDirectory).entryInfoList({ "*.json" }, QDir::Files))
        {
            isCopied = QFile::copy(fileInfo.absoluteFilePath(), QDir(copyDirectory).filePath(fileInfo.fileName()));
        }
        dialog->done(QDialog::Rejected);
    });
    window->getPlanSetWidget()->editWorksheet();
    QVERIFY(isCopied);
    QVERIFY(window->getPlanSetWidget()->getJob().worksheet.extraLines.empty());

    // The changes were cancelled, so the copy is removed
    window->updateJobRecovery();
    QVERIFY(QDir(recoveryDirectory).entryList(QDir::Files).isEmpty());
    window.reset();

    const std::vector<pdfviewer::PDFJobRecovery::Item> items = pdfviewer::PDFJobRecovery(copyDirectory).getItems();
    QCOMPARE(items.size(), size_t(1));
    QVERIFY(items.front().planSet.getFileName().isEmpty());
    window = createEstimator();
    window->startJobRecovery(copyDirectory);
    window->restoreJob(items.front());
    window->getPlanSetWidget()->waitForBackgroundWork();
    QCOMPARE(window->getPlanSetWidget()->getMarkups().size(), size_t(3));
    QCOMPARE(window->getPlanSetWidget()->getJob().worksheet.extraLines.size(), size_t(1));
    QVERIFY(window->getPlanSetWidget()->isModified());
    QVERIFY(!QFile::exists(items.front().copyFileName));
}

void EstimatorTest::jobRecoveryCopyRemoved()
{
    QDir(m_directory.path()).mkpath("crash-remove");
    const QString recoveryDirectory = m_directory.filePath("crash-remove/recovery");
    pdf::PDFPlanSet set;
    set.addFile(writeJobDocument(m_directory.filePath("crash-remove/plan.pdf"), 1, pdf::PDFEstimateWorksheet()));
    pdf::PDFPlanSet otherSet;
    otherSet.addFile(writeJobDocument(m_directory.filePath("crash-remove/other.pdf"), 1, pdf::PDFEstimateWorksheet()));

    // Two crashed windows, their copies are independent
    {
        pdfviewer::PDFJobRecovery first(recoveryDirectory);
        pdfviewer::PDFJobRecovery second(recoveryDirectory);
        QVERIFY(first.write(set, set));
        QVERIFY(second.write(otherSet, otherSet));
        QVERIFY(first.getItems().empty());
    }
    const pdfviewer::PDFJobRecovery recovery(recoveryDirectory);
    std::vector<pdfviewer::PDFJobRecovery::Item> items = recovery.getItems();
    QCOMPARE(items.size(), size_t(2));
    QCOMPARE(std::count_if(items.cbegin(), items.cend(), [&set](const auto& item) { return item.isCopyOf(set); }), 1);

    // A damaged copy is skipped
    QFile damaged(QDir(recoveryDirectory).filePath("damaged.json"));
    QVERIFY(damaged.open(QFile::WriteOnly));
    damaged.write("{ \"job\"");
    damaged.close();
    QCOMPARE(recovery.getItems().size(), size_t(2));

    // The user closes the window and discards the changes
    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    window->startJobRecovery(recoveryDirectory);
    window->restoreJob(items.front());
    window->getPlanSetWidget()->waitForBackgroundWork();
    QTimer::singleShot(0, this, []()
    {
        QMessageBox* messageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        QVERIFY(messageBox);
        messageBox->button(QMessageBox::Discard)->click();
    });
    QVERIFY(window->close());
    QCOMPARE(recovery.getItems().size(), size_t(1));

    // Old copies are removed
    QFile old(recovery.getItems().front().copyFileName);
    QVERIFY(old.open(QFile::ReadWrite));
    QVERIFY(old.setFileTime(QDateTime::currentDateTime().addDays(-pdfviewer::PDFJobRecovery::MAX_AGE_DAYS - 1), QFileDevice::FileModificationTime));
    old.close();
    recovery.removeOldCopies();
    QVERIFY(recovery.getItems().empty());
}

void EstimatorTest::newJobRecoveredAfterCrash()
{
    // A job of two plans, which was never saved
    QDir(m_directory.path()).mkpath("crash-new");
    const QString recoveryDirectory = m_directory.filePath("crash-new/recovery");
    const QString first = writeJobDocument(m_directory.filePath("crash-new/e-101.pdf"), 1, pdf::PDFEstimateWorksheet());
    const QString second = writeJobDocument(m_directory.filePath("crash-new/e-102.pdf"), 2, pdf::PDFEstimateWorksheet());
    pdf::PDFPlanSet savedSet;
    pdf::PDFPlanSet set;
    set.addFile(first);
    set.addFile(second);
    pdf::PDFPlanSetJob job;
    job.worksheet.job.client = "Keystone Builders";
    set.setJob(job);
    {
        pdfviewer::PDFJobRecovery crashed(recoveryDirectory);
        QVERIFY(crashed.write(set, savedSet));
    }

    // The plans are opened again. The new job is not saved from the start, the copy is offered.
    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    pdfviewer::PDFPlanSetWidget* planSetWidget = window->getPlanSetWidget();
    window->startJobRecovery(recoveryDirectory);
    QVERIFY(window->createJob({ first, second }));
    QString question;
    answerMessageBox("Restore Changes", question);
    QVERIFY(planSetWidget->isModified());
    QVERIFY(!planSetWidget->hasUnsavedChangesOfUser());
    QTRY_VERIFY2(question.contains("closed unexpectedly"), qPrintable(question));
    planSetWidget->waitForBackgroundWork();
    QCOMPARE(planSetWidget->getJob().worksheet.job.client, QString("Keystone Builders"));
    QCOMPARE(planSetWidget->getPlanSet().getFileCount(), size_t(2));
    QVERIFY(planSetWidget->hasUnsavedChangesOfUser());

    // The undo does not go back to the job, which was replaced
    QVERIFY(!planSetWidget->canUndo());

    // The restored job is kept in the copy of this window only
    window->updateJobRecovery();
    QVERIFY(pdfviewer::PDFJobRecovery(recoveryDirectory).getItems().empty());
    QCOMPARE(QDir(recoveryDirectory).entryList({ "*.json" }).size(), 1);
}

void EstimatorTest::jobChangedByEditor()
{
    QDir(m_directory.path()).mkpath("both");
    const QString first = writeJobDocument(m_directory.filePath("both/plan.pdf"), 2, pdf::PDFEstimateWorksheet());
    const QString addendum = writeJobDocument(m_directory.filePath("both/addendum.pdf"), 3, pdf::PDFEstimateWorksheet());
    const QString late = writeJobDocument(m_directory.filePath("both/late.pdf"), 1, pdf::PDFEstimateWorksheet());
    pdf::PDFPlanSet set;
    set.addFile(first);
    const QString setFileName = m_directory.filePath("both/job.pdf4qtset");
    QVERIFY(set.save(setFileName, nullptr));

    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    QVERIFY(window->openFile(setFileName));
    pdfviewer::PDFPlanSetWidget* planSetWidget = window->getPlanSetWidget();
    planSetWidget->waitForBackgroundWork();
    QCOMPARE(planSetWidget->getMarkups().size(), size_t(2));

    // The worksheet is being edited here, while the editor adds a plan to the job
    pdf::PDFPlanSetJob job = planSetWidget->getJob();
    job.worksheet.job.projectName = "Devon Park";
    planSetWidget->setJob(job);
    set.addFile(addendum);
    QVERIFY(set.save(setFileName, nullptr));

    // The new plan is priced, the worksheet stays (not saved yet)
    QTRY_COMPARE_WITH_TIMEOUT(planSetWidget->getMarkups().size(), size_t(5), 15000);
    QCOMPARE(planSetWidget->getJob().worksheet.job.projectName, QString("Devon Park"));
    QVERIFY(planSetWidget->isModified());

    // A plan added just before the save is not lost, neither is the client typed on another computer
    set.addFile(late);
    pdf::PDFPlanSetJob otherJob = set.getJob();
    otherJob.worksheet.job.client = "Turner";
    set.setJob(otherJob);
    QVERIFY(set.save(setFileName, nullptr));
    QVERIFY(window->saveJob(false));
    const std::optional<pdf::PDFPlanSet> saved = pdf::PDFPlanSet::load(setFileName, nullptr);
    QVERIFY(saved);
    QCOMPARE(saved->getFileCount(), size_t(3));
    QCOMPARE(saved->getJob().worksheet.job.projectName, QString("Devon Park"));
    QCOMPARE(saved->getJob().worksheet.job.client, QString("Turner"));
    QVERIFY(!planSetWidget->isModified());
    planSetWidget->waitForBackgroundWork();
    QTRY_COMPARE_WITH_TIMEOUT(planSetWidget->getMarkups().size(), size_t(6), 15000);
    QVERIFY(!planSetWidget->isModified());
}

void EstimatorTest::planSavedWithoutNotification()
{
    QDir(m_directory.path()).mkpath("silent");
    const QString fileName = writeJobDocument(m_directory.filePath("silent/plan.pdf"), 2, pdf::PDFEstimateWorksheet());
    pdf::PDFPlanSet set;
    set.addFile(fileName);
    const QString setFileName = m_directory.filePath("silent/job.pdf4qtset");
    QVERIFY(set.save(setFileName, nullptr));

    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    QVERIFY(window->openFile(setFileName));
    pdfviewer::PDFPlanSetWidget* planSetWidget = window->getPlanSetWidget();
    planSetWidget->waitForBackgroundWork();
    QCOMPARE(planSetWidget->getMarkups().size(), size_t(2));
    QVERIFY(!planSetWidget->hasFilesChangedOnDisk());
    QVERIFY(planSetWidget->calculateBid().unreadFiles.isEmpty());

    // A network drive or a synchronized folder does not tell about the saved plan
    QFileSystemWatcher* watcher = window->findChild<QFileSystemWatcher*>();
    QVERIFY(watcher);
    watcher->blockSignals(true);
    QTest::qWait(1100); // the modification time must differ
    QVERIFY(!writeJobDocument(m_directory.filePath("silent/plan.pdf"), 4, pdf::PDFEstimateWorksheet()).isEmpty());

    // The old quantities are not in a final quote
    QVERIFY(planSetWidget->hasFilesChangedOnDisk());
    const pdf::PDFWorksheetResult bid = planSetWidget->calculateBid();
    QCOMPARE(bid.unreadFiles.size(), 1);
    QVERIFY(!bid.isFinalQuoteAllowed());

    // The user returns to the window, the plan is read again
    window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(window.get()));
    QEvent event(QEvent::ActivationChange);
    QCoreApplication::sendEvent(window.get(), &event);
    QTRY_COMPARE_WITH_TIMEOUT(planSetWidget->getMarkups().size(), size_t(4), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!planSetWidget->hasFilesChangedOnDisk(), 5000);
    QVERIFY(planSetWidget->calculateBid().unreadFiles.isEmpty());

    // Files watched already stay watched, when the job is changed
    // (the job file, the plan and the price library)
    const QStringList watchedFiles = watcher->files();
    QCOMPARE(watchedFiles.size(), 3);
    QVERIFY(watchedFiles.contains(setFileName));
    QVERIFY(watchedFiles.contains(m_directory.filePath("silent/plan.pdf")));
    pdf::PDFPlanSetJob job = planSetWidget->getJob();
    job.worksheet.job.client = "Turner";
    planSetWidget->setJob(job);
    const QStringList watchedFilesAfterChange = watcher->files();
    QCOMPARE(QSet<QString>(watchedFilesAfterChange.cbegin(), watchedFilesAfterChange.cend()), QSet<QString>(watchedFiles.cbegin(), watchedFiles.cend()));

    // The same for the job file
    set.setName("Renamed by the editor");
    QVERIFY(set.save(setFileName, nullptr));
    QVERIFY(planSetWidget->hasFilesChangedOnDisk());
    QCoreApplication::sendEvent(window.get(), &event);
    QTRY_COMPARE_WITH_TIMEOUT(planSetWidget->getPlanSet().getDisplayName(), QString("Renamed by the editor"), 15000);
    QCOMPARE(planSetWidget->getJob().worksheet.job.client, QString("Turner"));
    QVERIFY(!planSetWidget->hasFilesChangedOnDisk());
}

void EstimatorTest::jobDetailsOpenDuringChanges()
{
    QDir(m_directory.path()).mkpath("details");
    const QString fileName = writeJobDocument(m_directory.filePath("details/plan.pdf"), 2, pdf::PDFEstimateWorksheet());
    pdf::PDFPlanSet set;
    set.addFile(fileName);
    pdf::PDFPlanSetJob job;
    job.worksheet.job.projectName = "Devon Park";
    set.setJob(job);
    const QString setFileName = m_directory.filePath("details/job.pdf4qtset");
    QVERIFY(set.save(setFileName, nullptr));

    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    QVERIFY(window->openFile(setFileName));
    pdfviewer::PDFPlanSetWidget* planSetWidget = window->getPlanSetWidget();
    planSetWidget->waitForBackgroundWork();

    bool isChecked = false;
    QTimer::singleShot(0, this, [&]()
    {
        pdfviewer::PDFEstimateWorksheetDialog* dialog = qobject_cast<pdfviewer::PDFEstimateWorksheetDialog*>(QApplication::activeModalWidget());
        QVERIFY(dialog);

        pdf::PDFWorksheetExtraLine line;
        line.description = "Lift rental";
        line.unitCost = 275.0;
        dialog->addExtraLine(line);

        // Meanwhile another computer saves the client into the job and the editor saves the plan
        const pdf::PDFReal total = dialog->getResult().total;
        job.worksheet.job.client = "Turner";
        set.setJob(job);
        QTest::qWait(1100); // the modification time must differ
        const bool isSaved = set.save(setFileName, nullptr) && !writeJobDocument(m_directory.filePath("details/plan.pdf"), 4, pdf::PDFEstimateWorksheet()).isEmpty();
        const bool isRead = QTest::qWaitFor([&]() { return planSetWidget->getMarkups().size() == 4 && planSetWidget->getJob().worksheet.job.client == "Turner"; }, 15000);

        // The dialog shows the new quantities and keeps the change
        const bool isShown = QTest::qWaitFor([&]() { return dialog->getResult().total > total + 1.0; }, 5000);
        isChecked = isSaved && isRead && isShown && dialog->getWorksheet().extraLines.size() == 1;
        dialog->accept();
    });
    planSetWidget->editWorksheet();
    QVERIFY(isChecked);

    // Neither of the changes is lost
    QCOMPARE(planSetWidget->getJob().worksheet.job.client, QString("Turner"));
    QCOMPARE(planSetWidget->getJob().worksheet.job.projectName, QString("Devon Park"));
    QCOMPARE(planSetWidget->getJob().worksheet.extraLines.size(), size_t(1));
}

void EstimatorTest::jobFileNames()
{
    // A name with a point is not a name with a suffix
    QCOMPARE(pdf::PDFPlanSet::getFileNameWithSuffix("C:/Jobs/Devon Park"), QString("C:/Jobs/Devon Park.pdf4qtset"));
    QCOMPARE(pdf::PDFPlanSet::getFileNameWithSuffix("C:/Jobs/Phase 1.2"), QString("C:/Jobs/Phase 1.2.pdf4qtset"));
    QCOMPARE(pdf::PDFPlanSet::getFileNameWithSuffix("C:/Jobs/Smith St. Lighting"), QString("C:/Jobs/Smith St. Lighting.pdf4qtset"));
    QCOMPARE(pdf::PDFPlanSet::getFileNameWithSuffix("C:/Jobs/Hurst Inc."), QString("C:/Jobs/Hurst Inc.pdf4qtset"));
    QCOMPARE(pdf::PDFPlanSet::getFileNameWithSuffix("C:/Jobs/Job.PDF4QTSET"), QString("C:/Jobs/Job.PDF4QTSET"));
    QCOMPARE(pdf::PDFPlanSet::getFileNameWithSuffix("C:/Jobs/plan.pdf"), QString("C:/Jobs/plan.pdf.pdf4qtset"));
    QVERIFY(pdf::PDFPlanSet::getFileNameWithSuffix(QString()).isEmpty());

    // The save dialog asked about "Phase 1.2" only, not about the existing job
    QDir(m_directory.path()).mkpath("names");
    const QString name = m_directory.filePath("names/Phase 1.2");
    int questionCount = 0;
    auto answer = [&](QMessageBox::StandardButton button)
    {
        QTimer::singleShot(0, this, [&questionCount, button]()
        {
            if (QMessageBox* messageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
            {
                ++questionCount;
                messageBox->button(button)->click();
            }
        });
        return pdfviewer::PDFPlanSetWidget::completeSetFileName(nullptr, "Save Job", name);
    };
    QCOMPARE(answer(QMessageBox::Yes), name + ".pdf4qtset");
    QCoreApplication::processEvents();
    QCOMPARE(questionCount, 0);

    QFile file(name + ".pdf4qtset");
    QVERIFY(file.open(QFile::WriteOnly));
    file.close();
    QVERIFY(answer(QMessageBox::No).isEmpty());
    QCOMPARE(answer(QMessageBox::Yes), name + ".pdf4qtset");
    QCOMPARE(questionCount, 2);
}

void EstimatorTest::damagedPriceLibrary()
{
    QDir(m_directory.path()).mkpath("damaged");
    const QString fileName = writeJobDocument(m_directory.filePath("damaged/plan.pdf"), 2, pdf::PDFEstimateWorksheet());
    const QString libraryFileName = m_directory.filePath("damaged/estimate-library.json");
    pdf::PDFEstimateLibrary library = m_estimateLibrary;
    QVERIFY(pdf::PDFEstimateLibrary::save(library, libraryFileName));
    library.items.front().unitCost += 1.0;
    QVERIFY(pdf::PDFEstimateLibrary::save(library, libraryFileName));

    QFile file(libraryFileName);
    QVERIFY(file.open(QFile::ReadWrite));
    QVERIFY(file.resize(file.size() / 2));
    const QByteArray damagedData = file.readAll();
    file.close();

    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    window->setEstimateLibraryFileName(libraryFileName);
    QVERIFY(window->openFile(fileName));
    window->getPlanSetWidget()->waitForBackgroundWork();
    window->updateEstimate();

    // The starter library is not offered as for a new user
    QPushButton* restoreButton = window->findChild<QPushButton*>("estimatorRestoreLibraryButton");
    QVERIFY(restoreButton);
    QVERIFY(restoreButton->isVisible());
    QVERIFY(!window->getLoadStarterButton()->isVisible());
    QVERIFY(!window->getImportPriceListButton()->isVisible());
    QVERIFY(window->getGuideLabel()->text().contains("damaged"));
    QCOMPARE(window->getStepInfo(pdfviewer::PDFEstimatorMainWindow::Step::Prices).state, pdfviewer::PDFEstimatorMainWindow::StepState::Attention);

    // ... and refused from the menu
    QString message;
    QTimer::singleShot(0, [&message]()
    {
        if (QMessageBox* messageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
        {
            message = messageBox->text();
            messageBox->accept();
        }
    });
    QVERIFY(!window->loadStarterLibrary());
    QVERIFY(message.contains("damaged"));
    QVERIFY(file.open(QFile::ReadOnly));
    QCOMPARE(file.readAll(), damagedData);
    file.close();

    restoreButton->click();
    QCOMPARE(pdf::PDFEstimateLibrary::load(libraryFileName), m_estimateLibrary);
    QVERIFY(!restoreButton->isVisible());
    QVERIFY(window->getEstimate().total > 0.0);
}

void EstimatorTest::priceLibraryChangedByEditor()
{
    QDir(m_directory.path()).mkpath("shared-prices");
    const QString fileName = writeJobDocument(m_directory.filePath("shared-prices/plan.pdf"), 2, pdf::PDFEstimateWorksheet());
    const QString libraryFileName = m_directory.filePath("shared-prices/estimate-library.json");
    pdf::PDFEstimateLibrary library = m_estimateLibrary;
    QVERIFY(pdf::PDFEstimateLibrary::save(library, libraryFileName));

    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    window->setEstimateLibraryFileName(libraryFileName);
    QVERIFY(window->openFile(fileName));
    window->getPlanSetWidget()->waitForBackgroundWork();
    window->updateEstimate();
    const pdf::PDFReal oldTotal = window->getEstimate().total;
    QVERIFY(oldTotal > 0.0);

    // New prices saved by the editor (or by another user) are in the open estimate, each time
    for (int i = 1; i <= 2; ++i)
    {
        for (pdf::PDFCostItem& item : library.items)
        {
            item.unitCost *= 2.0;
        }
        QVERIFY(pdf::PDFEstimateLibrary::save(library, libraryFileName));
        const pdf::PDFReal lastTotal = window->getEstimate().total;
        QTRY_VERIFY_WITH_TIMEOUT(window->getEstimate().total > lastTotal, 10000);
    }
}

void EstimatorTest::jobOpenedDuringReading()
{
    QDir(m_directory.path()).mkpath("first");
    QDir(m_directory.path()).mkpath("second");
    pdf::PDFEstimateWorksheet firstWorksheet;
    firstWorksheet.job.projectName = "First Job";
    pdf::PDFEstimateWorksheet secondWorksheet;
    secondWorksheet.job.projectName = "Second Job";
    const QString first = writeJobDocument(m_directory.filePath("first/plan.pdf"), 5, firstWorksheet);
    const QString second = writeJobDocument(m_directory.filePath("second/plan.pdf"), 2, secondWorksheet);

    // The second job is opened, while the first one is still being read
    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    pdf::PDFPlanSet firstSet;
    firstSet.addFile(first);
    pdfviewer::PDFPlanSetWidget* planSetWidget = window->getPlanSetWidget();
    planSetWidget->setPlanSet(firstSet);
    QVERIFY(planSetWidget->isRefreshing());
    QVERIFY(window->openFile(second));
    QVERIFY(planSetWidget->isRefreshing());
    QCOMPARE(planSetWidget->getContents().size(), size_t(1));
    QVERIFY(!planSetWidget->getContents().front().isValid());
    planSetWidget->waitForBackgroundWork();

    QCOMPARE(planSetWidget->getMarkups().size(), size_t(2));
    QCOMPARE(planSetWidget->getJob().worksheet.job.projectName, QString("Second Job"));
    QVERIFY(window->getEstimate().unreadFiles.isEmpty());
}

void EstimatorTest::priceLibraryAndExports()
{
    QDir(m_directory.path()).mkpath("exports");
    const QString fileName = writeJobDocument(m_directory.filePath("exports/plan.pdf"), 2, pdf::PDFEstimateWorksheet());
    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    QVERIFY(window->openFile(fileName));
    window->getPlanSetWidget()->waitForBackgroundWork();
    const pdf::PDFReal total = window->getEstimate().total;
    QVERIFY(total > 0.0);

    // Cheaper library - the estimate is computed again
    pdf::PDFEstimateLibrary library = m_estimateLibrary;
    for (pdf::PDFCostItem& item : library.items)
    {
        item.unitCost *= 0.5;
    }
    QVERIFY(pdf::PDFEstimateLibrary::save(library, m_estimateLibraryFileName));
    window->updateEstimate();
    QVERIFY(window->getEstimate().total < total);
    QVERIFY(pdf::PDFEstimateLibrary::save(m_estimateLibrary, m_estimateLibraryFileName));
    window->updateEstimate();
    QCOMPARE(window->getEstimate().total, total);

    // Empty library
    const QString emptyLibrary = m_directory.filePath("exports/empty-library.json");
    window->setEstimateLibraryFileName(emptyLibrary);
    QVERIFY(window->getTotalLabel()->text().contains("price library is empty"));
    QVERIFY(!window->getGuideFrame()->isHidden());
    window->setEstimateLibraryFileName(m_estimateLibraryFileName);

    // Exports of the estimate, the bid and the proposal
    QString errorMessage;
    QVERIFY2(window->exportEstimate(m_directory.filePath("exports/estimate.xlsx"), &errorMessage), qPrintable(errorMessage));
    QVERIFY2(window->exportEstimate(m_directory.filePath("exports/estimate.csv"), &errorMessage), qPrintable(errorMessage));
    QVERIFY(QFileInfo(m_directory.filePath("exports/estimate.xlsx")).size() > 0);
    QFile csv(m_directory.filePath("exports/estimate.csv"));
    QVERIFY(csv.open(QFile::ReadOnly));
    QVERIFY(csv.readAll().contains("SL1"));
    QVERIFY2(window->getPlanSetWidget()->exportBidXlsx(m_directory.filePath("exports/bid.xlsx"), &errorMessage), qPrintable(errorMessage));
    QVERIFY(!window->getPlanSetWidget()->exportProposal(m_directory.filePath("exports/proposal.pdf"), &errorMessage));   // example prices are placeholders
    QVERIFY(errorMessage.contains("placeholder"));
    QVERIFY2(window->getPlanSetWidget()->exportProposal(m_directory.filePath("exports/proposal.pdf"), &errorMessage, true), qPrintable(errorMessage));

    // Menu commands of the estimator
    for (const char* name : { "actionEstimatorOpen", "actionEstimatorSave", "actionEstimatorReload", "actionEstimatorPriceLibrary", "actionEstimatorWorksheet",
                              "actionEstimatorReports", "actionEstimatorExportXlsx", "actionEstimatorExportCsv", "actionEstimatorBidXlsx", "actionEstimatorProposal",
                              "actionEstimatorOpenInEditor" })
    {
        QVERIFY2(window->findChild<QAction*>(name), name);
    }

    // The plan set panel of the estimator keeps all of the estimating
    QVERIFY(window->getPlanSetWidget()->isEstimatingEnabled());
    QVERIFY(window->getPlanSetWidget()->getEstimateLabel()->text().contains("Estimate of 1 file(s)"));
}

void EstimatorTest::guideOfNewUser()
{
    // Plain count markers of a plan (fixture type "Poles"), no takeoff items
    QDir(m_directory.path()).mkpath("guide");
    pdf::PDFDocumentBuilder builder;
    const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 1224, 792));
    for (int i = 0; i < 3; ++i)
    {
        const pdf::PDFObjectReference marker = builder.createAnnotationCircle(page, QRectF(300 + 30 * i, 300, 10, 10), 1.0, Qt::yellow, Qt::black, "Alice", "Poles", "Poles");
        pdf::PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("PDF4QT_FixtureType");
        factory << QString("Poles");
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(marker, factory.takeObject());
    }
    pdf::PDFDocument document = builder.build();
    const QString fileName = m_directory.filePath("guide/plan.pdf");
    pdf::PDFDocumentWriter writer(nullptr);
    QVERIFY(writer.write(fileName, &document, false));

    // A new user: empty price library and takeoff items
    const QString libraryFileName = m_directory.filePath("guide/estimate-library.json");
    const QString itemsFileName = m_directory.filePath("guide/takeoff-items.json");
    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    window->setEstimateLibraryFileName(libraryFileName);
    window->setTakeoffItemLibraryFileName(itemsFileName);
    QVERIFY(window->getGuideFrame()->isHidden());
    QVERIFY(window->openFile(fileName));
    window->getPlanSetWidget()->waitForBackgroundWork();
    window->updateEstimate();

    QCOMPARE(window->getEstimate().total, 0.0);
    QVERIFY(!window->getGuideFrame()->isHidden());
    QVERIFY(window->getGuideLabel()->text().contains("price library is empty"));
    QVERIFY(window->getLoadStarterButton()->isVisible());
    QVERIFY(window->getImportPriceListButton()->isVisible());
    QVERIFY(!window->getPriceRowsButton()->isVisible());
    QVERIFY(window->findChild<QAction*>("actionEstimatorLoadStarter"));
    QVERIFY(window->findChild<QAction*>("actionEstimatorPriceRows"));

    // Screenshots of the guide (file name with %1 for the state)
    const QString screenshotFileName = qEnvironmentVariable("PDF4QT_ESTIMATOR_GUIDE_SCREENSHOT");
    if (!screenshotFileName.isEmpty())
    {
        QTest::qWait(200);
        QVERIFY(window->grab().save(screenshotFileName.arg("empty-library")));
    }

    // Starter library loaded into both libraries; the plain markers still have no assembly
    QVERIFY(window->loadStarterLibrary());
    const pdf::PDFEstimateLibrary starter = pdf::PDFEstimateLibrary::load(libraryFileName);
    QVERIFY(starter.assemblies.size() > 20);
    QVERIFY(pdf::PDFTakeoffItemLibrary::load(itemsFileName).items.size() > 20);
    QVERIFY(window->statusBar()->currentMessage().contains("added"));
    QCOMPARE(window->getEstimate().total, 0.0);
    QVERIFY(!window->getGuideFrame()->isHidden());
    QVERIFY(window->getGuideLabel()->text().contains("Poles"));
    QVERIFY(!window->getLoadStarterButton()->isVisible());
    QVERIFY(window->getPriceRowsButton()->isVisible());
    if (!screenshotFileName.isEmpty())
    {
        QTest::qWait(200);
        QVERIFY(window->grab().save(screenshotFileName.arg("unpriced-rows")));
        pdfviewer::PDFPriceTakeoffDialog dialog(pdf::PDFEstimateLibrary::load(libraryFileName), pdfviewer::PDFPriceTakeoffDialog::getUnpricedRows(window->getEstimate()), window.get());
        dialog.show();
        QTest::qWait(200);
        QVERIFY(dialog.grab().save(screenshotFileName.arg("price-rows-dialog")));
    }

    // Loaded again adds nothing
    QVERIFY(window->loadStarterLibrary());
    QCOMPARE(pdf::PDFEstimateLibrary::load(libraryFileName), starter);

    // The dialog offers the poles first and preselects the first one
    const std::vector<pdfviewer::PDFPriceTakeoffDialog::Row> rows = pdfviewer::PDFPriceTakeoffDialog::getUnpricedRows(window->getEstimate());
    QCOMPARE(rows.size(), size_t(1));
    QCOMPARE(rows.front().label, QString("Poles"));
    QCOMPARE(rows.front().quantity, 3.0);
    {
        pdfviewer::PDFPriceTakeoffDialog dialog(starter, rows, nullptr);
        const pdf::PDFAssembly* pole = starter.findAssembly(dialog.getAssembly(0));
        QVERIFY(pole);
        QCOMPARE(pole->name, QString("Pole 20 ft with Base"));
        QVERIFY(dialog.getComboBox(0)->itemText(2).startsWith("Pole 25"));
        QVERIFY(dialog.getTable()->item(0, 3)->text().startsWith("from $"));     // Quantities by formulas, no markups
        dialog.setAssembly(0, QString());
        QCOMPARE(dialog.getPricedRowCount(), 0);
        QCOMPARE(dialog.getLibrary(), starter);
    }

    // Price Takeoff Rows of the window, the preselected assembly accepted
    QString shownUnitPrice;
    QTimer::singleShot(0, [&shownUnitPrice]()
    {
        if (pdfviewer::PDFPriceTakeoffDialog* dialog = qobject_cast<pdfviewer::PDFPriceTakeoffDialog*>(QApplication::activeModalWidget()))
        {
            shownUnitPrice = dialog->getTable()->item(0, 3)->text();
            dialog->accept();
        }
    });
    window->priceTakeoffRows();
    const pdf::PDFEstimateLibrary priced = pdf::PDFEstimateLibrary::load(libraryFileName);
    QCOMPARE(priced.findAssembliesByName("poles").size(), size_t(1));
    QCOMPARE(priced.findAssembliesByName("poles").front()->name, QString("Pole 20 ft with Base"));
    QVERIFY(window->getEstimate().total > 0.0);
    QCOMPARE(shownUnitPrice, pdf::PDFEstimator::formatCurrency(window->getEstimate().subtotal / 3.0) + " / ea");   // The price of the estimate, formulas included
    QCOMPARE(window->getEstimate().unpricedCount, 0);
    QCOMPARE(window->getEstimate().formulaErrorCount, 0);   // Heads, Concrete... of the starter pole item
    QVERIFY(window->getGuideFrame()->isHidden());
    QVERIFY(window->getTotalLabel()->text().startsWith("Total: $"));
    if (!screenshotFileName.isEmpty())
    {
        QTest::qWait(200);
        QVERIFY(window->grab().save(screenshotFileName.arg("priced")));
    }

    // The label priced by the item of its assembly is a row of the job, its job values
    // give the poles their own height (the depth of the base), not the height of the item
    pdfviewer::PDFPlanSetWidget* planSetWidget = window->getPlanSetWidget();
    const QString labelKey = pdf::PDFPlanSetJob::getLabelKey("Poles");
    QCOMPARE(labelKey, QString("label:poles"));
    QList<QTreeWidgetItem*> labelRows = planSetWidget->getJobTree()->findItems("Poles", Qt::MatchExactly);
    QCOMPARE(labelRows.size(), 1);
    QCOMPARE(labelRows.front()->data(0, pdfviewer::PDFPlanSetWidget::JobItemIdRole).toString(), labelKey);
    QCOMPARE(labelRows.front()->text(2), QString("3 ea"));
    const pdf::PDFReal defaultTotal = window->getEstimate().total;
    pdf::PDFPlanSetJob job = planSetWidget->getJob();
    job.setInputs(labelKey, { pdf::PDFTakeoffProperty{ "Pole Height", "30" } });
    planSetWidget->setJob(job);
    window->updateEstimate();
    QVERIFY(window->getEstimate().total > defaultTotal);
    QCOMPARE(window->getEstimate().formulaErrorCount, 0);
    labelRows = planSetWidget->getJobTree()->findItems("Poles", Qt::MatchExactly);
    QCOMPARE(labelRows.size(), 1);
    QCOMPARE(labelRows.front()->text(4), QString("Pole Height = 30"));

    // Stored in the set file of the job
    const pdf::PDFPlanSetJob readJob = pdf::PDFPlanSetJob::fromJson(job.toJson());
    QCOMPARE(readJob.getInputs(labelKey).size(), size_t(1));

    // Without the job values the poles are priced with the values of the item again
    job.setInputs(labelKey, {});
    planSetWidget->setJob(job);
    window->updateEstimate();
    QVERIFY(qAbs(window->getEstimate().total - defaultTotal) < 0.005);
}

void EstimatorTest::stepsAndEstimateTree()
{
    using Window = pdfviewer::PDFEstimatorMainWindow;

    QDir(m_directory.path()).mkpath("steps");
    const QString fileName = writeJobDocument(m_directory.filePath("steps/plan.pdf"), 4, pdf::PDFEstimateWorksheet());
    QVERIFY(!fileName.isEmpty());

    // Real prices, the prices of the example are placeholders
    pdf::PDFEstimateLibrary library = m_estimateLibrary;
    for (pdf::PDFCostItem& item : library.items)
    {
        item.placeholder = false;
    }
    for (pdf::PDFLaborCrew& crew : library.crews)
    {
        crew.placeholder = false;
    }
    const QString libraryFileName = m_directory.filePath("steps/estimate-library.json");
    QVERIFY(pdf::PDFEstimateLibrary::save(library, libraryFileName));
    qputenv("PDF4QT_QUOTE_HISTORY", m_directory.filePath("steps/quote-history.json").toUtf8());

    std::unique_ptr<Window> window = createEstimator();
    window->setEstimateLibraryFileName(libraryFileName);

    // No job: the first step is next, the steps of a job are disabled
    QCOMPARE(window->getNextStep(), Window::Step::Plans);
    QCOMPARE(window->getStepInfo(Window::Step::Plans).state, Window::StepState::ToDo);
    QCOMPARE(window->getStepInfo(Window::Step::Check).state, Window::StepState::Disabled);
    QVERIFY(!window->getStepButton(Window::Step::Quote)->isEnabled());
    QVERIFY(window->getStepButton(Window::Step::Plans)->text().trimmed().startsWith("Plans"));
    QVERIFY(window->getStepButton(Window::Step::Plans)->font().bold());
    QVERIFY(window->getQuoteCheckIssues().empty());

    QVERIFY(window->openFile(fileName));
    window->getPlanSetWidget()->waitForBackgroundWork();
    window->updateEstimate();

    // Plans read and priced, the job details are next
    QCOMPARE(window->getStepInfo(Window::Step::Plans).state, Window::StepState::Done);
    QVERIFY(window->getStepInfo(Window::Step::Plans).text.contains("4 markup(s)"));
    QCOMPARE(window->getStepInfo(Window::Step::Prices).state, Window::StepState::Done);
    QCOMPARE(window->getStepInfo(Window::Step::JobDetails).state, Window::StepState::ToDo);
    QCOMPARE(window->getNextStep(), Window::Step::JobDetails);
    QVERIFY(window->getStepButton(Window::Step::JobDetails)->font().bold());
    QVERIFY(!window->getStepButton(Window::Step::Plans)->font().bold());
    QVERIFY(window->getStepButton(Window::Step::Quote)->isEnabled());
    QCOMPARE(window->getStepInfo(Window::Step::Check).state, Window::StepState::Done);

    // The first step goes to the plans of the job
    window->activateStep(Window::Step::Plans);
    QCOMPARE(window->getTabWidget()->currentWidget(), window->getPlanSetWidget());
    window->getTabWidget()->setCurrentIndex(0);

    // Tree of the estimate: the takeoff row with the price of one unit, the cost lines closed
    QStandardItemModel* model = window->getEstimateModel();
    QTreeView* view = window->getEstimateView();
    const pdf::PDFEstimate estimate = window->getEstimate();
    QCOMPARE(model->rowCount(), 1);
    QCOMPARE(model->index(0, 0).data().toString(), QString("SL1"));
    QCOMPARE(model->index(0, 1).data().toString(), QString("4"));
    QCOMPARE(model->index(0, 3).data().toString(), pdf::PDFEstimator::formatCurrency(estimate.subtotal / 4.0));
    QCOMPARE(model->index(0, 4).data().toString(), pdf::PDFEstimator::formatCurrency(estimate.subtotal));
    QCOMPARE(model->rowCount(model->index(0, 0)), int(estimate.lines.size()));
    QCOMPARE(model->index(1, 0, model->index(0, 0)).data(pdfviewer::PDFMarkupsListWidget::EstimateLineIndexRole).toInt(), 1);
    QVERIFY(!view->isExpanded(view->model()->index(0, 0)));
    QVERIFY(!window->getTotalLabel()->isVisibleTo(window.get()));

    // Cost lines shown by the check box, the choice is kept when the estimate is computed again
    window->getDetailsCheckBox()->setChecked(true);
    QVERIFY(view->isExpanded(view->model()->index(0, 0)));
    window->updateEstimate();
    QVERIFY(view->isExpanded(view->model()->index(0, 0)));
    view->collapse(view->model()->index(0, 0));
    window->updateEstimate();
    QVERIFY(!view->isExpanded(view->model()->index(0, 0)));     // closed by the user
    window->getDetailsCheckBox()->setChecked(false);

    // Filter: rows with the text, a found cost line shows its takeoff row opened
    window->getFilterEdit()->setText("auger");
    QCOMPARE(view->model()->rowCount(), 1);
    QCOMPARE(view->model()->rowCount(view->model()->index(0, 0)), 1);
    QVERIFY(view->isExpanded(view->model()->index(0, 0)));
    window->getFilterEdit()->setText("no such text");
    QCOMPARE(view->model()->rowCount(), 0);
    window->getFilterEdit()->clear();
    QCOMPARE(view->model()->rowCount(), 1);
    QVERIFY(!view->isExpanded(view->model()->index(0, 0)));

    // Summary next to the estimate
    QVERIFY(window->getSummaryLabel()->text().contains(pdf::PDFEstimator::formatCurrency(estimate.total)));
    QVERIFY(window->getSummaryLabel()->text().contains("Material"));
    QVERIFY(!window->getSummaryLabel()->text().contains("Needs attention"));

    // The worksheet of the job makes the third step done and gives the bid
    pdf::PDFPlanSetJob job = window->getPlanSetWidget()->getJob();
    job.worksheet.job.projectName = "Sample Job";
    job.worksheet.extraLines.push_back({ "permit", "Electrical permit", pdf::PDFCostCategory::Other, 1.0, "ls", 500.0, QString(), QString(), QString(), QString() });
    job.worksheet.job.openQuestions = "Who supplies the fixtures?";
    window->getPlanSetWidget()->setJob(job);
    window->updateEstimate();
    QCOMPARE(window->getStepInfo(Window::Step::JobDetails).state, Window::StepState::ToDo);
    QVERIFY(window->getStepInfo(Window::Step::JobDetails).text.contains("no client yet"));
    job.worksheet.job.client = "Sample Builders";
    window->getPlanSetWidget()->setJob(job);
    window->updateEstimate();
    QCOMPARE(window->getStepInfo(Window::Step::JobDetails).state, Window::StepState::Done);
    QVERIFY(window->getStepInfo(Window::Step::JobDetails).text.startsWith("Bid $"));
    QVERIFY(window->getSummaryLabel()->text().contains("Bid of this job"));

    // The open question is found by the check
    QCOMPARE(window->getQuoteCheckIssues().size(), size_t(1));
    QCOMPARE(window->getStepInfo(Window::Step::Check).state, Window::StepState::Attention);
    QVERIFY(window->getStepInfo(Window::Step::Check).text.contains("1 thing(s) to look at"));
    QCOMPARE(window->getNextStep(), Window::Step::Check);
    QVERIFY(window->getSummaryLabel()->text().contains("Needs attention"));

    // Dialog of the check lists it and leads to the job details
    bool dialogSeen = false;
    QTimer::singleShot(0, [&dialogSeen]()
    {
        QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (dialog && dialog->objectName() == "estimatorQuoteCheckDialog")
        {
            QListWidget* list = dialog->findChild<QListWidget*>("estimatorQuoteCheckList");
            dialogSeen = list && list->count() == 1 && list->item(0)->text().contains("Who supplies the fixtures?") &&
                         dialog->findChild<QPushButton*>("estimatorQuoteCheckWorksheetButton") &&
                         !dialog->findChild<QPushButton*>("estimatorQuoteCheckPricesButton");
            dialog->reject();
        }
    });
    window->activateStep(Window::Step::Check);
    QVERIFY(dialogSeen);

    // Quote text for QuickBooks: the open question is shown before the text is copied
    QGuiApplication::clipboard()->clear();
    QString question;
    auto answer = [&question](QMessageBox::StandardButton button)
    {
        QTimer::singleShot(0, [&question, button]()
        {
            if (QMessageBox* messageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
            {
                question = messageBox->text();
                messageBox->button(button)->click();
            }
        });
    };
    answer(QMessageBox::No);
    QVERIFY(!window->copyQuoteText());
    QVERIFY2(question.contains("Who supplies the fixtures?"), qPrintable(question));
    QVERIFY(QGuiApplication::clipboard()->text().isEmpty());
    answer(QMessageBox::Yes);
    QVERIFY(window->copyQuoteText());
    QVERIFY(!QGuiApplication::clipboard()->text().isEmpty());
    QMenu* quoteMenu = window->findChild<QMenu*>("menuEstimatorQuote");
    QVERIFY(quoteMenu);
    QVERIFY(quoteMenu->actions().contains(window->findChild<QAction*>("actionEstimatorProposal")));
    QVERIFY(quoteMenu->actions().contains(window->findChild<QAction*>("actionEstimatorCopyQuoteText")));
    QVERIFY(window->findChild<QAction*>("actionEstimatorCheckQuote"));

    // Export to the accounting programs is in the menu of the last step too, with the bid of the job
    QAction* accountingAction = window->findChild<QAction*>("actionEstimatorAccounting");
    QVERIFY(accountingAction);
    QVERIFY(quoteMenu->actions().contains(accountingAction));
    bool accountingDialogSeen = false;
    QTimer::singleShot(0, [&accountingDialogSeen]()
    {
        if (QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
        {
            accountingDialogSeen = dialog->inherits("pdfviewer::PDFAccountingExportDialog");
            dialog->reject();
        }
    });
    accountingAction->trigger();
    QVERIFY(accountingDialogSeen);

    // A takeoff row without an assembly: orange row without cost lines, the prices need attention
    {
        pdf::PDFEstimateLibrary unpricedLibrary = library;
        unpricedLibrary.assemblies.clear();
        pdf::PDFAssembly other;
        other.id = "other";
        other.name = "Other";
        unpricedLibrary.assemblies.push_back(other);
        QVERIFY(pdf::PDFEstimateLibrary::save(unpricedLibrary, libraryFileName));
        window->updateEstimate();
        QCOMPARE(window->getEstimate().unpricedCount, 1);
        QCOMPARE(window->getStepInfo(Window::Step::Prices).state, Window::StepState::Attention);
        QVERIFY(window->getStepInfo(Window::Step::Prices).text.contains("1 item(s) without a price"));
        QCOMPARE(window->getNextStep(), Window::Step::Prices);
        QCOMPARE(model->index(0, 4).data().toString(), QString("No price"));
        QCOMPARE(model->rowCount(model->index(0, 0)), 0);
        QVERIFY(window->getSummaryLabel()->text().contains("without a price"));
        QVERIFY(std::any_of(window->getQuoteCheckIssues().cbegin(), window->getQuoteCheckIssues().cend(), [](const pdf::PDFQuoteCheckIssue& issue) { return issue.severity == pdf::PDFQuoteCheckIssue::Severity::Error; }));

        // The step opens the dialog picking the assemblies
        bool priceDialogSeen = false;
        QTimer::singleShot(0, [&priceDialogSeen]()
        {
            if (QDialog* dialog = qobject_cast<pdfviewer::PDFPriceTakeoffDialog*>(QApplication::activeModalWidget()))
            {
                priceDialogSeen = true;
                dialog->reject();
            }
        });
        window->activateStep(Window::Step::Prices);
        QVERIFY(priceDialogSeen);

        // A row excluded in the job details needs no price
        const pdf::PDFPlanSetJob originalJob = window->getPlanSetWidget()->getJob();
        pdf::PDFPlanSetJob excludedJob = originalJob;
        for (const pdf::PDFWorksheetRow& row : excludedJob.worksheet.calculate(window->getEstimate()).rows)
        {
            if (row.estimateLineIndex >= 0)
            {
                excludedJob.worksheet.getOverride(row.key).excluded = true;
            }
        }
        window->getPlanSetWidget()->setJob(excludedJob);
        window->updateEstimate();
        QCOMPARE(window->getEstimate().unpricedCount, 1);
        QCOMPARE(window->getStepInfo(Window::Step::Prices).state, Window::StepState::Done);
        QVERIFY(!window->getSummaryLabel()->text().contains("without a price"));
        QVERIFY(!window->getGuideFrame()->isVisibleTo(window.get()));
        window->getPlanSetWidget()->setJob(originalJob);
    }

    // Placeholder prices of the example library
    QVERIFY(pdf::PDFEstimateLibrary::save(m_estimateLibrary, libraryFileName));
    window->updateEstimate();
    QCOMPARE(window->getStepInfo(Window::Step::Prices).state, Window::StepState::Attention);
    QVERIFY(window->getStepInfo(Window::Step::Prices).text.contains("placeholder"));
    QVERIFY(model->index(0, 6).data().toString().contains("placeholder"));

    qunsetenv("PDF4QT_QUOTE_HISTORY");
}

void EstimatorTest::jobDetailsInEstimate()
{
    using Window = pdfviewer::PDFEstimatorMainWindow;
    using WorksheetDialog = pdfviewer::PDFEstimateWorksheetDialog;

    QDir(m_directory.path()).mkpath("jobdetails");
    const QString fileName = writeJobDocument(m_directory.filePath("jobdetails/plan.pdf"), 4, pdf::PDFEstimateWorksheet());
    QVERIFY(!fileName.isEmpty());

    // Real prices, the prices of the example are placeholders
    pdf::PDFEstimateLibrary library = m_estimateLibrary;
    for (pdf::PDFCostItem& item : library.items)
    {
        item.placeholder = false;
    }
    for (pdf::PDFLaborCrew& crew : library.crews)
    {
        crew.placeholder = false;
    }
    const QString libraryFileName = m_directory.filePath("jobdetails/estimate-library.json");
    QVERIFY(pdf::PDFEstimateLibrary::save(library, libraryFileName));
    qputenv("PDF4QT_QUOTE_HISTORY", m_directory.filePath("jobdetails/quote-history.json").toUtf8());
    QSettings().remove("JobDetails");

    std::unique_ptr<Window> window = createEstimator();
    window->setEstimateLibraryFileName(libraryFileName);
    QVERIFY(window->openFile(fileName));
    window->getPlanSetWidget()->waitForBackgroundWork();
    window->updateEstimate();

    QStandardItemModel* model = window->getEstimateModel();
    QTreeView* view = window->getEstimateView();
    const pdf::PDFEstimate estimate = window->getEstimate();
    QCOMPARE(model->rowCount(), 1);
    QVERIFY(estimate.lines.size() >= 3);
    QVERIFY(!window->getSummaryLabel()->text().contains("Bid of this job"));

    // The selected row stays selected and the opened rows stay open, when the estimate is computed again
    view->expand(view->model()->index(0, 0));
    const int lastLine = int(estimate.lines.size()) - 1;
    view->setCurrentIndex(view->model()->index(lastLine, 0, view->model()->index(0, 0)));
    const QString lastLineName = view->currentIndex().data().toString();
    window->updateEstimate();
    QVERIFY(view->currentIndex().isValid());
    QVERIFY(view->currentIndex().parent().isValid());
    QCOMPARE(view->currentIndex().row(), lastLine);
    QCOMPARE(view->currentIndex().data().toString(), lastLineName);
    QVERIFY(view->selectionModel()->isSelected(view->currentIndex()));

    // Lines of the estimate, which are no labor lines following their item
    std::vector<int> itemLines;
    for (size_t i = 0; i < estimate.lines.size(); ++i)
    {
        if (!estimate.lines[i].itemId.startsWith(pdf::PDFEstimator::LABOR_LINE_PREFIX))
        {
            itemLines.push_back(int(i));
        }
    }
    QVERIFY(itemLines.size() >= 2);
    const int excludedLine = itemLines.front();
    const int changedLine = itemLines.back();

    // Job details: a line left out, a quantity of the job and a line not on the plan
    const pdf::PDFPlanSetJob emptyJob = window->getPlanSetWidget()->getJob();
    pdf::PDFPlanSetJob job = emptyJob;
    {
        const pdf::PDFWorksheetResult result = job.worksheet.calculate(estimate);
        for (const pdf::PDFWorksheetRow& row : result.rows)
        {
            if (row.estimateLineIndex == excludedLine)
            {
                job.worksheet.getOverride(row.key).excluded = true;
            }
            if (row.estimateLineIndex == changedLine)
            {
                job.worksheet.getOverride(row.key).quantity = 123.0;
            }
        }
    }
    job.worksheet.extraLines.push_back({ "permit", "Electrical permit", pdf::PDFCostCategory::Other, 1.0, "ls", 500.0, QString(), QString(), QString(), QString() });
    window->getPlanSetWidget()->setJob(job);
    window->updateEstimate();

    // The estimate shows, what the job details do with its lines
    const QModelIndex takeoffIndex = model->index(0, 0);
    QCOMPARE(model->index(0, 0).data().toString(), QString("SL1"));
    QVERIFY2(model->index(0, 6).data().toString().contains("changed in the job details"), qPrintable(model->index(0, 6).data().toString()));
    QVERIFY(model->index(excludedLine, 6, takeoffIndex).data().toString().contains("Not in the bid"));
    QVERIFY2(model->index(changedLine, 6, takeoffIndex).data().toString().contains("In the bid: 123 "), qPrintable(model->index(changedLine, 6, takeoffIndex).data().toString()));
    QCOMPARE(model->index(changedLine, 1, takeoffIndex).data().toString(), pdf::PDFMarkupsList::formatValue(estimate.lines[changedLine].quantity));

    // Lines not on the plan are listed below the takeoff
    QCOMPARE(model->rowCount(), 2);
    const QModelIndex jobIndex = model->index(1, 0);
    QVERIFY(jobIndex.data().toString().startsWith("Lines of this job"));
    QCOMPARE(model->rowCount(jobIndex), 1);
    QCOMPARE(model->index(0, 0, jobIndex).data().toString(), QString("Electrical permit"));
    QCOMPARE(model->index(0, 4, jobIndex).data().toString(), QString("$500.00"));
    QCOMPARE(model->index(1, 4).data().toString(), QString("$500.00"));
    QVERIFY(view->isExpanded(view->model()->index(1, 0)));
    QVERIFY(window->getSummaryLabel()->text().contains("Bid of this job"));

    // A line of an accepted alternate is in the bid, so it is in the total of the group. A line of an option is not.
    pdf::PDFPlanSetJob alternateJob = job;
    alternateJob.worksheet.alternates = { pdf::PDFWorksheetAlternate{ "alternate", "Permit by us", false, true } };
    alternateJob.worksheet.extraLines.back().alternateId = "alternate";
    window->getPlanSetWidget()->setJob(alternateJob);
    window->updateEstimate();
    QCOMPARE(model->index(1, 4).data().toString(), QString("$500.00"));
    alternateJob.worksheet.alternates.front().option = true;
    window->getPlanSetWidget()->setJob(alternateJob);
    window->updateEstimate();
    QCOMPARE(model->index(1, 4).data().toString(), QString("$0.00"));
    window->getPlanSetWidget()->setJob(job);
    window->updateEstimate();

    // Enter on the line opens the job details at it
    QString shownLine;
    int shownColumn = -1;
    auto closeWorksheetDialog = [&shownLine, &shownColumn]()
    {
        QTimer::singleShot(0, [&shownLine, &shownColumn]()
        {
            if (WorksheetDialog* dialog = qobject_cast<WorksheetDialog*>(QApplication::activeModalWidget()))
            {
                const QModelIndex index = dialog->getView()->currentIndex();
                const int rowIndex = index.data(WorksheetDialog::RowIndexRole).toInt();
                if (index.isValid() && rowIndex >= 0 && rowIndex < int(dialog->getResult().rows.size()))
                {
                    shownLine = dialog->getResult().rows[rowIndex].description;
                    shownColumn = index.column();
                }
                dialog->reject();
            }
        });
    };
    view->setFocus();
    view->setCurrentIndex(view->model()->index(0, 0, view->model()->index(1, 0)));
    closeWorksheetDialog();
    QTest::keyClick(view, Qt::Key_Return);
    QCOMPARE(shownLine, QString("Electrical permit"));
    QCOMPARE(shownColumn, int(WorksheetDialog::QuantityColumn));

    // A line of the takeoff is opened in the job details too
    shownLine.clear();
    closeWorksheetDialog();
    window->getPlanSetWidget()->editWorksheet(changedLine);
    QCOMPARE(shownLine, estimate.lines[changedLine].itemName);

    // The whole takeoff row left out of the bid
    pdf::PDFPlanSetJob excludedJob = emptyJob;
    for (const pdf::PDFWorksheetRow& row : excludedJob.worksheet.calculate(estimate).rows)
    {
        excludedJob.worksheet.getOverride(row.key).excluded = true;
    }
    window->getPlanSetWidget()->setJob(excludedJob);
    window->updateEstimate();
    QCOMPARE(model->rowCount(), 1);
    QVERIFY(model->index(0, 6).data().toString().startsWith("Not in the bid"));

    // Small job rules of the price library change the bid of a job without any job details:
    // the bid is shown next to the estimate with the lines of the rules
    window->getPlanSetWidget()->setJob(emptyJob);
    library.smallJobRules.minimumCharge = 1000000.0;
    QVERIFY(pdf::PDFEstimateLibrary::save(library, libraryFileName));
    window->updateEstimate();
    QVERIFY(window->getPlanSetWidget()->getJob().worksheet.isEmpty());
    QCOMPARE(model->rowCount(), 2);
    QCOMPARE(model->index(0, 0, model->index(1, 0)).data().toString(), QString("Minimum charge"));
    QVERIFY(window->getSummaryLabel()->text().contains("Bid of this job"));
    QVERIFY(window->getSummaryLabel()->text().contains("$1,000,000.00"));
    QVERIFY(window->getSummaryLabel()->text().contains("small job rules"));

    // The Job tab of the plan set shows the same bid, not only the estimate
    window->getPlanSetWidget()->refresh();
    window->getPlanSetWidget()->waitForBackgroundWork();
    QLabel* planSetEstimateLabel = window->getPlanSetWidget()->findChild<QLabel*>("planSetEstimateLabel");
    QVERIFY(planSetEstimateLabel);
    QVERIFY2(planSetEstimateLabel->text().contains("Bid: $1,000,000.00"), qPrintable(planSetEstimateLabel->text()));
    library.smallJobRules = pdf::PDFSmallJobRules();
    QVERIFY(pdf::PDFEstimateLibrary::save(library, libraryFileName));
    window->updateEstimate();
    QCOMPARE(model->rowCount(), 1);
    QVERIFY(!window->getSummaryLabel()->text().contains("Bid of this job"));

    // A cost line with a placeholder price is opened in the price library with the cursor in its price
    QVERIFY(pdf::PDFEstimateLibrary::save(m_estimateLibrary, libraryFileName));
    window->updateEstimate();
    const pdf::PDFEstimate placeholderEstimate = window->getEstimate();
    int placeholderLine = -1;
    for (size_t i = 0; i < placeholderEstimate.lines.size(); ++i)
    {
        const pdf::PDFEstimateLine& line = placeholderEstimate.lines[i];
        if (line.priced && line.placeholder && !line.itemId.startsWith(pdf::PDFEstimator::LABOR_LINE_PREFIX))
        {
            placeholderLine = int(i);
            break;
        }
    }
    QVERIFY(placeholderLine >= 0);
    QString shownItem;
    int shownTab = -1;
    QTimer::singleShot(0, [&shownItem, &shownTab]()
    {
        if (pdfviewer::PDFEstimateLibraryDialog* dialog = qobject_cast<pdfviewer::PDFEstimateLibraryDialog*>(QApplication::activeModalWidget()))
        {
            shownTab = dialog->getTabWidget()->currentIndex();
            const int row = dialog->getItemsTable()->currentRow();
            if (row >= 0 && size_t(row) < dialog->getLibrary().items.size())
            {
                shownItem = dialog->getLibrary().items[row].id;
            }
            dialog->reject();
        }
    });
    view->expand(view->model()->index(0, 0));
    view->setCurrentIndex(view->model()->index(placeholderLine, 0, view->model()->index(0, 0)));
    QTest::keyClick(view, Qt::Key_Enter);
    QCOMPARE(shownTab, 1);
    QCOMPARE(shownItem, placeholderEstimate.lines[placeholderLine].itemId);

    // The own company typed in the job details of one job is offered in the next one
    window->getPlanSetWidget()->setJob(emptyJob);
    QTimer::singleShot(0, []()
    {
        if (WorksheetDialog* dialog = qobject_cast<WorksheetDialog*>(QApplication::activeModalWidget()))
        {
            dialog->findChild<QLineEdit*>("worksheetCompanyEdit")->setText("Sample Lighting, LLC");
            dialog->findChild<QLineEdit*>("worksheetEstimatorEdit")->setText("Pat Sample");
            dialog->accept();
        }
    });
    window->getPlanSetWidget()->editWorksheet();
    QCOMPARE(window->getPlanSetWidget()->getJob().worksheet.job.company, QString("Sample Lighting, LLC"));
    window->getPlanSetWidget()->setJob(emptyJob);
    QString offeredCompany;
    QString offeredEstimator;
    bool offeredIsModified = true;
    QTimer::singleShot(0, [&offeredCompany, &offeredEstimator, &offeredIsModified]()
    {
        if (WorksheetDialog* dialog = qobject_cast<WorksheetDialog*>(QApplication::activeModalWidget()))
        {
            offeredCompany = dialog->getWorksheet().job.company;
            offeredEstimator = dialog->getWorksheet().job.estimator;
            offeredIsModified = dialog->isModified();
            dialog->accept();
        }
    });
    window->getPlanSetWidget()->editWorksheet();
    QCOMPARE(offeredCompany, QString("Sample Lighting, LLC"));
    QCOMPARE(offeredEstimator, QString("Pat Sample"));
    QVERIFY(!offeredIsModified);
    QVERIFY(window->getPlanSetWidget()->getJob().worksheet.isEmpty());   // nothing but the defaults: the job has no details yet
    QSettings().remove("JobDetails");

    // An export answers with the written file and offers to open it
    const QString exportFileName = m_directory.filePath("jobdetails/estimate.csv");
    QString errorMessage;
    QVERIFY2(window->exportEstimate(exportFileName, &errorMessage), qPrintable(errorMessage));
    QString messageText;
    QStringList buttonNames;
    QTimer::singleShot(0, [&messageText, &buttonNames]()
    {
        QMessageBox* messageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (messageBox && messageBox->objectName() == "writtenFileMessageBox")
        {
            messageText = messageBox->text() + QLatin1Char('|') + messageBox->informativeText();
            for (const QAbstractButton* button : messageBox->buttons())
            {
                buttonNames << button->objectName();
            }
            messageBox->button(QMessageBox::Close)->click();
        }
    });
    pdf::PDFWidgetUtils::showWrittenFile(window.get(), "Export Estimate", exportFileName);
    QVERIFY2(messageText.contains("estimate.csv"), qPrintable(messageText));
    QVERIFY(messageText.contains("jobdetails"));
    QVERIFY(buttonNames.contains("openWrittenFileButton"));
    QVERIFY(buttonNames.contains("showWrittenFileFolderButton"));

    // Open offers the folder of the job opened last
    QCOMPARE(QDir(window->getOpenDirectory()), QFileInfo(fileName).absoluteDir());

    qunsetenv("PDF4QT_QUOTE_HISTORY");
}

void EstimatorTest::openInEditorFromEstimator()
{
    QDir(m_directory.path()).mkpath("editor");
    const QString first = writeJobDocument(m_directory.filePath("editor/a.pdf"), 1, pdf::PDFEstimateWorksheet());
    const QString second = writeJobDocument(m_directory.filePath("editor/b.pdf"), 1, pdf::PDFEstimateWorksheet());
    pdf::PDFPlanSet set;
    set.addFile(first);
    set.addFile(second);
    QVERIFY(set.save(m_directory.filePath("editor/job.pdf4qtset"), nullptr));

    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    QVERIFY(window->openFile(m_directory.filePath("editor/job.pdf4qtset")));
    window->getPlanSetWidget()->waitForBackgroundWork();

    m_started.clear();
    window->findChild<QAction*>("actionEstimatorOpenInEditor")->trigger();
    QCOMPARE(m_started.size(), size_t(1));
    QVERIFY(m_started[0].first.endsWith("Pdf4QtEditor"));
    QCOMPARE(m_started[0].second.size(), 2);

    // A markup of the plan set panel goes to the editor (there are no tabs in the estimator)
    m_started.clear();
    window->getPlanSetWidget()->goTo(1, 0);
    QCOMPARE(m_started.size(), size_t(1));
    QCOMPARE(m_started[0].second.back(), QDir::toNativeSeparators(second));
}

void EstimatorTest::editorHasNoEstimating()
{
    QDir(m_directory.path()).mkpath("editor-doc");
    const QString fileName = writeJobDocument(m_directory.filePath("editor-doc/plan.pdf"), 2, pdf::PDFEstimateWorksheet());

    pdfviewer::PDFEditorMainWindow window;
    window.resize(1400, 900);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    // The estimating commands are in the estimator only
    QVERIFY(!window.findChild<QAction*>("actionEstimateWorksheet"));
    QVERIFY(!window.findChild<QAction*>("actionTakeoffReports"));
    pdfviewer::PDFMarkupsListWidget* markupsList = window.findChild<pdfviewer::PDFMarkupsListWidget*>();
    QVERIFY(markupsList);
    QVERIFY(!markupsList->isEstimatingEnabled());
    QVERIFY(markupsList->getEstimateButton()->isHidden());
    QVERIFY(!markupsList->findChild<QAction*>("actionMarkupsExportEstimateXlsx")->isVisible());
    QVERIFY(!markupsList->findChild<QAction*>("actionMarkupsReports")->isVisible());
    QVERIFY(markupsList->findChild<QAction*>("actionMarkupsExportTakeoffXlsx")->isVisible());
    pdfviewer::PDFToolChestWidget* toolChest = window.findChild<pdfviewer::PDFToolChestWidget*>();
    QVERIFY(toolChest);
    QVERIFY(!toolChest->isEstimatingEnabled());
    QVERIFY(toolChest->getAssembliesListWidget()->isHidden());

    // Open in Estimator - enabled with a document, starts the estimator with the file
    QAction* action = window.findChild<QAction*>("actionOpenInEstimator");
    QVERIFY(action);
    QVERIFY(!action->isEnabled());
    QVERIFY(!action->icon().isNull());
    if (window.getRibbon())
    {
        pdfviewer::PDFRibbonPage* measurePage = window.getRibbon()->getPage("measure");
        QVERIFY(measurePage);
        pdfviewer::PDFRibbonGroup* group = measurePage->findGroup("takeoff");
        QVERIFY(group);
        const QList<pdfviewer::PDFRibbonButton*> buttons = group->findChildren<pdfviewer::PDFRibbonButton*>();
        QVERIFY(std::any_of(buttons.cbegin(), buttons.cend(), [action](pdfviewer::PDFRibbonButton* button) { return button->getAction() == action; }));
    }

    pdfviewer::PDFProgramController* controller = window.getProgramController();
    controller->openDocument(fileName);
    QTRY_VERIFY_WITH_TIMEOUT(controller->getDocument() != nullptr, 10000);
    QVERIFY(action->isEnabled());

    m_started.clear();
    action->trigger();
    QCOMPARE(m_started.size(), size_t(1));
    QVERIFY(m_started[0].first.endsWith("Pdf4QtEstimator"));
    QCOMPARE(m_started[0].second.back(), QDir::toNativeSeparators(fileName));

    // Unsaved changes are saved without a question (a message box would block the test), then the estimator starts
    {
        pdf::PDFDocumentBuilder builder(controller->getDocument());
        const pdf::PDFObjectReference page = controller->getDocument()->getCatalog()->getPage(0)->getPageReference();
        builder.createAnnotationSquare(page, QRectF(50, 50, 60, 40), 1.0, Qt::yellow, Qt::black, "Title", "Subject", "Contents");
        pdf::PDFDocumentPointer pointer(new pdf::PDFDocument(builder.build()));
        controller->onDocumentModified(pdf::PDFModifiedDocument(std::move(pointer), controller->getOptionalContentActivity(), pdf::PDFModifiedDocument::Annotation));
    }
    QVERIFY(controller->hasUnsavedChanges());
    const qint64 sizeBefore = QFileInfo(fileName).size();
    m_started.clear();
    action->trigger();
    QVERIFY(!controller->hasUnsavedChanges());
    QVERIFY(QFileInfo(fileName).size() != sizeBefore);
    QCOMPARE(m_started.size(), size_t(1));
    QCOMPARE(m_started[0].second.back(), QDir::toNativeSeparators(fileName));

    // The markups list of the editor does not price the takeoff
    markupsList->updateEstimate();
    QVERIFY(markupsList->getEstimate().lines.empty());
    controller->closeDocument();
}

void EstimatorTest::editorPlanSetKeepsWorksheet()
{
    QDir(m_directory.path()).mkpath("shared");
    const QString file = writeJobDocument(m_directory.filePath("shared/plan.pdf"), 2, pdf::PDFEstimateWorksheet());
    pdf::PDFPlanSet set;
    set.addFile(file);
    const QString setFileName = m_directory.filePath("shared/job.pdf4qtset");
    QVERIFY(set.save(setFileName, nullptr));

    // The editor has the set open in its plan set panel
    pdfviewer::PDFEditorTabWindow tabWindow;
    pdfviewer::PDFPlanSetWidget* editorPanel = tabWindow.getPlanSetWidget();
    QVERIFY(!editorPanel->isEstimatingEnabled());
    QVERIFY(editorPanel->openPlanSet(setFileName));
    editorPanel->waitForBackgroundWork();
    QVERIFY(editorPanel->getOpenInEstimatorAction()->isVisible());
    QVERIFY(editorPanel->findChild<QAction*>("actionPlanSetJobWorksheet") && !editorPanel->findChild<QAction*>("actionPlanSetJobWorksheet")->isVisible());
    QVERIFY(editorPanel->getEstimateLabel()->text().contains("Estimator"));

    // ... while the estimator writes the worksheet of the job into the set file
    {
        std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
        QVERIFY(window->openFile(setFileName));
        window->getPlanSetWidget()->waitForBackgroundWork();
        pdf::PDFPlanSetJob job = window->getPlanSetWidget()->getJob();
        job.worksheet.job.projectName = "From the Estimator";
        window->getPlanSetWidget()->setJob(job);
        QVERIFY(window->saveJob(false));
    }

    // The editor saves the set later (a file was added) - the worksheet of the estimator stays
    const QString another = writeJobDocument(m_directory.filePath("shared/another.pdf"), 1, pdf::PDFEstimateWorksheet());
    QCOMPARE(editorPanel->addFiles({ another }), 1);
    QVERIFY(editorPanel->savePlanSet(setFileName, nullptr));
    std::optional<pdf::PDFPlanSet> saved = pdf::PDFPlanSet::load(setFileName, nullptr);
    QVERIFY(saved);
    QCOMPARE(saved->getFileCount(), size_t(2));
    QCOMPARE(saved->getJob().worksheet.job.projectName, QString("From the Estimator"));

    // Open in Estimator of the panel starts the estimator with the set file
    m_started.clear();
    editorPanel->openInEstimator();
    QCOMPARE(m_started.size(), size_t(1));
    QVERIFY(m_started[0].first.endsWith("Pdf4QtEstimator"));
    QCOMPARE(m_started[0].second.back(), QDir::toNativeSeparators(QFileInfo(setFileName).absoluteFilePath()));

    editorPanel->setPlanSet(pdf::PDFPlanSet());
    editorPanel->waitForBackgroundWork();
}

void EstimatorTest::requestForQuote()
{
    QDir(m_directory.path()).mkpath("rfq");
    const QString fileName = writeJobDocument(m_directory.filePath("rfq/plan.pdf"), 3, pdf::PDFEstimateWorksheet());
    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();

    QAction* action = window->findChild<QAction*>("actionEstimatorRequestForQuote");
    QVERIFY(action);
    QVERIFY(action->toolTip().size() > action->text().size());

    // Without a job there is no material
    QVERIFY(window->getRequestForQuoteLines().empty());

    QVERIFY(window->openFile(fileName));
    window->getPlanSetWidget()->waitForBackgroundWork();

    // Material of the three SL1 fixtures: the material cost items of the estimate, each once
    const pdf::PDFEstimateLibrary library = pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName);
    const pdf::PDFEstimate& estimate = window->getEstimate();
    const pdf::PDFRequestForQuoteLines lines = window->getRequestForQuoteLines();
    QVERIFY(!lines.empty());
    std::map<QString, pdf::PDFReal> quantities;
    for (const pdf::PDFEstimateLine& line : estimate.lines)
    {
        if (line.priced && line.category == pdf::PDFCostCategory::Material && line.quantity > 0.0)
        {
            quantities[line.itemId] += line.quantity;
        }
    }
    QCOMPARE(lines.size(), quantities.size());
    for (const pdf::PDFRequestForQuoteLine& line : lines)
    {
        QVERIFY2(quantities.count(line.itemId), qPrintable(line.description));
        QCOMPARE(line.quantity, quantities[line.itemId]);
        QCOMPARE(line.description, library.findItem(line.itemId)->name);
        QVERIFY(line.included);
    }

    // A line excluded from the bid is not asked for, a material line typed for the job is
    pdf::PDFPlanSetJob job = window->getPlanSetWidget()->getJob();
    job.worksheet.job.projectName = "Devon Park Lighting";
    job.worksheet.job.company = "Site Lighting LLC";
    job.worksheet.job.estimator = "Pat Estimator";
    job.worksheet.job.bidDate = QDate::currentDate().addDays(10).toString("dddd, MMMM d, yyyy") + " at 2:00 PM";
    job.worksheet.extraLines.push_back(pdf::PDFWorksheetExtraLine{ "x1", "Anchor bolt kit", pdf::PDFCostCategory::Material, 3.0, "ea", 85.0 });
    const pdf::PDFWorksheetResult bid = window->getPlanSetWidget()->calculateBid();
    QString excludedItemId;
    for (const pdf::PDFWorksheetRow& row : bid.rows)
    {
        if (row.category == pdf::PDFCostCategory::Material && row.estimateLineIndex >= 0)
        {
            excludedItemId = estimate.lines[row.estimateLineIndex].itemId;
            job.worksheet.getOverride(row.key).excluded = true;
            break;
        }
    }
    QVERIFY(!excludedItemId.isEmpty());
    window->getPlanSetWidget()->setJob(job);

    const pdf::PDFRequestForQuoteLines jobLines = window->getRequestForQuoteLines();
    QCOMPARE(jobLines.size(), lines.size());
    QVERIFY(std::none_of(jobLines.cbegin(), jobLines.cend(), [&](const auto& line) { return line.itemId == excludedItemId; }));
    auto kit = std::find_if(jobLines.cbegin(), jobLines.cend(), [](const auto& line) { return line.description == "Anchor bolt kit"; });
    QVERIFY(kit != jobLines.cend());
    QCOMPARE(kit->quantity, 3.0);

    // Nothing is missing in the request of a priced takeoff
    QVERIFY2(window->getMissingMaterialNotice().isEmpty(), qPrintable(window->getMissingMaterialNotice()));

    // The command opens the dialog with the header of the job details
    bool dialogChecked = false;
    QTimer::singleShot(0, this, [&]()
    {
        pdfviewer::PDFRequestForQuoteDialog* dialog = qobject_cast<pdfviewer::PDFRequestForQuoteDialog*>(QApplication::activeModalWidget());
        if (!dialog)
        {
            if (QWidget* widget = QApplication::activeModalWidget())
            {
                widget->close();
            }
            return;
        }

        const pdf::PDFRequestForQuoteSettings settings = dialog->getSettings();
        dialogChecked = settings.projectName == "Devon Park Lighting" &&
                        settings.company == "Site Lighting LLC" &&
                        settings.contact == "Pat Estimator" &&
                        settings.dueDate == QDate::currentDate().addDays(9) &&
                        settings.requestDate == QDate::currentDate() &&
                        dialog->getLines().size() == jobLines.size();
        dialog->reject();
    });
    action->trigger();
    QVERIFY(dialogChecked);

    // The material of a takeoff without a price is not known, the dialog says so
    pdf::PDFEstimateLibrary emptyLibrary;
    emptyLibrary.items = library.items;
    QVERIFY(pdf::PDFEstimateLibrary::save(emptyLibrary, m_estimateLibraryFileName));
    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> unpricedWindow = createEstimator();
    const bool isOpened = unpricedWindow->openFile(fileName);
    unpricedWindow->getPlanSetWidget()->waitForBackgroundWork();
    const QString notice = unpricedWindow->getMissingMaterialNotice();
    QVERIFY(pdf::PDFEstimateLibrary::save(m_estimateLibrary, m_estimateLibraryFileName));
    QVERIFY(isOpened);
    QVERIFY2(notice.contains("1 takeoff row(s) have no price yet"), qPrintable(notice));
}

void EstimatorTest::bidLog()
{
    QDir(m_directory.path()).mkpath("bidlog");
    const QString bidLogFileName = m_directory.filePath("bidlog/bid-log.json");
    const QString fileName = writeJobDocument(m_directory.filePath("bidlog/plan.pdf"), 2, pdf::PDFEstimateWorksheet());
    pdf::PDFPlanSet set;
    set.addFile(fileName);
    const QString setFileName = m_directory.filePath("bidlog/Devon Park.pdf4qtset");
    QVERIFY(set.save(setFileName, nullptr));

    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    window->setBidLogFileName(bidLogFileName);

    QAction* action = window->findChild<QAction*>("actionEstimatorBidLog");
    QVERIFY(action);
    QVERIFY(action->toolTip().size() > action->text().size());

    // An empty log shows nothing on the start page
    QVERIFY(window->getBidsDueLabel()->isHidden());
    QVERIFY(!window->recordJobInBidLog());      // no job

    QVERIFY(window->openFile(setFileName));
    window->getPlanSetWidget()->waitForBackgroundWork();
    QVERIFY(!QFileInfo::exists(bidLogFileName));    // a job only looked at is not logged

    // The saved job is in the log with the job details and the bid
    pdf::PDFPlanSetJob job = window->getPlanSetWidget()->getJob();
    job.worksheet.job.projectName = "Devon Park Lighting";
    job.worksheet.job.client = "Turner";
    job.worksheet.job.bidDate = QDate::currentDate().addDays(2).toString("M/d/yyyy");
    window->getPlanSetWidget()->setJob(job);
    QVERIFY(window->saveJob(false));

    const pdf::PDFReal bidTotal = window->getPlanSetWidget()->calculateBid().total;
    QVERIFY(bidTotal > 0.0);
    pdf::PDFBidLog log = pdf::PDFBidLog::load(bidLogFileName);
    QCOMPARE(log.entries.size(), size_t(1));
    QCOMPARE(log.entries[0].project, QString("Devon Park Lighting"));
    QCOMPARE(log.entries[0].client, QString("Turner"));
    QCOMPARE(log.entries[0].dueDate, QDate::currentDate().addDays(2));
    QCOMPARE(log.entries[0].amount, bidTotal);
    QCOMPARE(log.entries[0].status, pdf::PDFBidStatus::Estimating);
    QVERIFY(pdf::PDFPlanSet::isSameFile(log.entries[0].jobFile, setFileName));

    // Saved again with another bid: the same entry follows
    job.worksheet.contingencyPercent = 10.0;
    window->getPlanSetWidget()->setJob(job);
    QVERIFY(window->saveJob(false));
    log = pdf::PDFBidLog::load(bidLogFileName);
    QCOMPARE(log.entries.size(), size_t(1));
    QVERIFY(log.entries[0].amount > bidTotal);
    QCOMPARE(log.entries[0].amount, window->getPlanSetWidget()->calculateBid().total);

    // The dialog of the command: the status set there is saved
    bool dialogChecked = false;
    QTimer::singleShot(0, this, [&]()
    {
        pdfviewer::PDFBidLogDialog* dialog = qobject_cast<pdfviewer::PDFBidLogDialog*>(QApplication::activeModalWidget());
        if (!dialog)
        {
            if (QWidget* widget = QApplication::activeModalWidget())
            {
                widget->close();
            }
            return;
        }

        QTableWidget* table = dialog->findChild<QTableWidget*>("bidLogTable");
        dialogChecked = table->rowCount() == 1 && table->item(0, pdfviewer::PDFBidLogDialog::ColumnProject)->text() == "Devon Park Lighting";
        QComboBox* statusComboBox = qobject_cast<QComboBox*>(table->cellWidget(0, pdfviewer::PDFBidLogDialog::ColumnStatus));
        statusComboBox->setCurrentIndex(int(pdf::PDFBidStatus::Sent));
        Q_EMIT statusComboBox->activated(int(pdf::PDFBidStatus::Sent));
        dialog->reject();
    });
    action->trigger();
    QVERIFY(dialogChecked);
    log = pdf::PDFBidLog::load(bidLogFileName);
    QCOMPARE(log.entries[0].status, pdf::PDFBidStatus::Sent);
    QCOMPARE(log.entries[0].sentDate, QDate::currentDate());

    // A won bid keeps its amount, when the estimate is changed later
    const pdf::PDFReal sentAmount = log.entries[0].amount;
    QVERIFY(log.setStatus(log.entries[0].id, pdf::PDFBidStatus::Won, QDate::currentDate()));
    QVERIFY(pdf::PDFBidLog::save(log, bidLogFileName));
    job.worksheet.contingencyPercent = 25.0;
    window->getPlanSetWidget()->setJob(job);
    QVERIFY(window->saveJob(false));
    log = pdf::PDFBidLog::load(bidLogFileName);
    QCOMPARE(log.entries[0].amount, sentAmount);
    QCOMPARE(log.entries[0].status, pdf::PDFBidStatus::Won);

    // A bid being prepared and due soon is on the start page of a new window; its link opens the log
    pdf::PDFBidLogEntry entry;
    entry.project = "Mall <Phase 2>";
    entry.dueDate = QDate::currentDate().addDays(-1);
    log.addEntry(entry);
    entry.project = "School";
    entry.dueDate = QDate::currentDate().addDays(3);
    log.addEntry(entry);
    entry.project = "Far away";
    entry.dueDate = QDate::currentDate().addDays(60);
    log.addEntry(entry);
    QVERIFY(pdf::PDFBidLog::save(log, bidLogFileName));

    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> startWindow = createEstimator();
    startWindow->setBidLogFileName(bidLogFileName);
    QVERIFY(startWindow->getBidsDueLabel()->isVisibleTo(startWindow.get()));
    const QString dueText = startWindow->getBidsDueLabel()->text();
    QVERIFY2(dueText.contains("Mall &lt;Phase 2&gt; - 1 day overdue"), qPrintable(dueText));
    QVERIFY(dueText.contains("School - due in 3 days"));
    QVERIFY(!dueText.contains("Far away"));
    QVERIFY(!dueText.contains("Devon"));
    QVERIFY(dueText.indexOf("Mall") < dueText.indexOf("School"));

    // Open Job of the log opens the job in the window
    bool jobPicked = false;
    QTimer::singleShot(0, this, [&]()
    {
        pdfviewer::PDFBidLogDialog* dialog = qobject_cast<pdfviewer::PDFBidLogDialog*>(QApplication::activeModalWidget());
        if (!dialog)
        {
            return;
        }

        dialog->setFilter(pdfviewer::PDFBidLogDialog::Filter::Won);
        QTableWidget* table = dialog->findChild<QTableWidget*>("bidLogTable");
        table->setCurrentCell(0, 0);
        QPushButton* openJobButton = dialog->findChild<QPushButton*>("openJobButton");
        jobPicked = openJobButton->isEnabled();
        openJobButton->click();
        if (dialog->isVisible())
        {
            dialog->reject();
        }
    });
    Q_EMIT startWindow->getBidsDueLabel()->linkActivated("bidlog");
    QVERIFY(jobPicked);
    startWindow->getPlanSetWidget()->waitForBackgroundWork();
    QVERIFY(pdf::PDFPlanSet::isSameFile(startWindow->getPlanSetWidget()->getPlanSet().getFileName(), setFileName));

    // A damaged log is not replaced by the saved job
    QFile file(bidLogFileName);
    QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
    file.write("{ damaged");
    file.close();
    QVERIFY(!window->recordJobInBidLog());
    QVERIFY(file.open(QFile::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("{ damaged"));
}

void EstimatorTest::bidLogKeepsAmountOfUnreadPlans()
{
    QDir(m_directory.path()).mkpath("bidlogmissing");
    const QString bidLogFileName = m_directory.filePath("bidlogmissing/bid-log.json");
    const QString first = writeJobDocument(m_directory.filePath("bidlogmissing/e-101.pdf"), 2, pdf::PDFEstimateWorksheet());
    const QString second = writeJobDocument(m_directory.filePath("bidlogmissing/e-102.pdf"), 4, pdf::PDFEstimateWorksheet());
    pdf::PDFPlanSet set;
    set.addFile(first);
    set.addFile(second);
    const QString setFileName = m_directory.filePath("bidlogmissing/job.pdf4qtset");
    QVERIFY(set.save(setFileName, nullptr));

    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    window->setBidLogFileName(bidLogFileName);
    QVERIFY(window->openFile(setFileName));

    // Saved, before the plans are read: the total comes, when they are
    QVERIFY(window->saveJob(false));
    window->getPlanSetWidget()->waitForBackgroundWork();
    const pdf::PDFReal total = window->getPlanSetWidget()->calculateBid().total;
    QVERIFY(total > 0.0);
    pdf::PDFBidLog log = pdf::PDFBidLog::load(bidLogFileName);
    QCOMPARE(log.entries.size(), size_t(1));
    QCOMPARE(log.entries[0].amount, total);

    // A plan is missing: the total without it does not replace the amount
    const QString hidden = m_directory.filePath("bidlogmissing/moved.bin");
    QVERIFY(QFile::rename(second, hidden));
    window->getPlanSetWidget()->refresh();
    window->getPlanSetWidget()->waitForBackgroundWork();
    QVERIFY(window->getPlanSetWidget()->calculateBid().total < total);
    QVERIFY(window->saveJob(false));
    log = pdf::PDFBidLog::load(bidLogFileName);
    QCOMPARE(log.entries[0].amount, total);
}

void EstimatorTest::largeJobBenchmark()
{
    // PDF4QT_ESTIMATOR_BENCHMARK=<count of the markers in each of the 10 plans>
    const int markerCount = qEnvironmentVariableIntValue("PDF4QT_ESTIMATOR_BENCHMARK");
    if (markerCount <= 0)
    {
        QSKIP("PDF4QT_ESTIMATOR_BENCHMARK is not set.");
    }

    QDir(m_directory.path()).mkpath("large");
    pdf::PDFPlanSet set;
    for (int i = 0; i < 10; ++i)
    {
        set.addFile(writeJobDocument(m_directory.filePath(QString("large/e-%1.pdf").arg(101 + i)), markerCount, pdf::PDFEstimateWorksheet()));
    }
    pdf::PDFPlanSetJob job;
    for (int i = 0; i < 300; ++i)
    {
        pdf::PDFWorksheetExtraLine line;
        line.id = QString("line%1").arg(i);
        line.description = QString("Line %1").arg(i);
        line.unitCost = i;
        job.worksheet.extraLines.push_back(line);
        job.worksheet.getOverride(QString("gone%1").arg(i)).quantity = i;
    }
    set.setJob(job);
    const QString setFileName = m_directory.filePath("large/job.pdf4qtset");
    QVERIFY(set.save(setFileName, nullptr));

    // Price library of a supplier with thousands of items
    pdf::PDFEstimateLibrary library = m_estimateLibrary;
    for (int i = 0; i < 5000; ++i)
    {
        pdf::PDFCostItem item;
        item.id = QString("item%1").arg(i);
        item.name = QString("Supplier Item %1").arg(i);
        item.unit = "ea";
        item.unitCost = i;
        library.items.push_back(item);
    }
    const QString libraryFileName = m_directory.filePath("large/estimate-library.json");
    QVERIFY(pdf::PDFEstimateLibrary::save(library, libraryFileName));

    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    window->setEstimateLibraryFileName(libraryFileName);
    pdfviewer::PDFPlanSetWidget* planSetWidget = window->getPlanSetWidget();
    auto measure = [](const char* name, auto&& function)
    {
        QElapsedTimer timer;
        timer.start();
        function();
        qInfo("%s: %lld ms", name, timer.elapsed());
    };
    measure("Open the job", [&]() { window->openFile(setFileName); planSetWidget->waitForBackgroundWork(); });
    QCOMPARE(planSetWidget->getMarkups().size(), size_t(10 * markerCount));
    measure("Read the unchanged files again", [&]() { planSetWidget->refresh(); planSetWidget->waitForBackgroundWork(); });
    job = planSetWidget->getJob();
    job.worksheet.job.client = "Turner";
    measure("Change the job details", [&]() { planSetWidget->setJob(job); });
    measure("Update the estimate", [&]() { window->updateEstimate(); });
    measure("Calculate the estimate", [&]() { planSetWidget->calculateEstimate(); });
    measure("Inputs of the check", [&]() { planSetWidget->getQuoteCheckInputs(); });
    measure("Load the price library", [&]() { pdf::PDFEstimateLibrary::load(libraryFileName); });
    measure("Save the job", [&]() { window->saveJob(false); });
}

void EstimatorTest::undoOfJobChanges()
{
    QDir(m_directory.path()).mkpath("undo");
    const QString first = writeJobDocument(m_directory.filePath("undo/e-101.pdf"), 2, pdf::PDFEstimateWorksheet());
    const QString second = writeJobDocument(m_directory.filePath("undo/e-102.pdf"), 4, pdf::PDFEstimateWorksheet());
    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    QVERIFY(window->createJob({ first, second }));
    pdfviewer::PDFPlanSetWidget* planSetWidget = window->getPlanSetWidget();
    planSetWidget->waitForBackgroundWork();
    window->updateEstimate();
    const pdf::PDFReal total = window->getEstimate().total;
    QVERIFY(total > 0.0);

    QAction* undoAction = window->findChild<QAction*>("actionEstimatorUndo");
    QAction* redoAction = window->findChild<QAction*>("actionEstimatorRedo");
    QVERIFY(undoAction && redoAction);
    QVERIFY(!undoAction->isEnabled());
    QVERIFY(!redoAction->isEnabled());

    // Job details
    pdf::PDFPlanSetJob job = planSetWidget->getJob();
    job.worksheet.job.client = "Keystone Builders";
    planSetWidget->setJob(job);
    QVERIFY(undoAction->isEnabled());
    QVERIFY(undoAction->text().contains("Job Details"));

    // A plan removed only after the question, Cancel is the default button
    QTreeWidget* sheetsTree = planSetWidget->findChild<QTreeWidget*>("planSetSheetsTree");
    QAction* removeAction = planSetWidget->findChild<QAction*>("actionPlanSetRemove");
    QVERIFY(sheetsTree && removeAction);
    QCOMPARE(sheetsTree->topLevelItemCount(), 2);
    sheetsTree->clearSelection();
    sheetsTree->setCurrentItem(sheetsTree->topLevelItem(1));
    QString question;
    answerMessageBox("Cancel", question);
    removeAction->trigger();
    QVERIFY2(question.contains("e-102"), qPrintable(question));
    QCOMPARE(planSetWidget->getPlanSet().getFileCount(), size_t(2));
    answerMessageBox("Remove", question);
    removeAction->trigger();
    planSetWidget->waitForBackgroundWork();
    window->updateEstimate();
    QCOMPARE(planSetWidget->getPlanSet().getFileCount(), size_t(1));
    QVERIFY(window->getEstimate().total < total);

    // Saved with the plan missing, then the plan is taken back into the saved job
    const QString setFileName = m_directory.filePath("undo/job.pdf4qtset");
    QVERIFY(planSetWidget->savePlanSet(setFileName, nullptr));
    QVERIFY(!planSetWidget->isModified());
    undoAction->trigger();
    planSetWidget->waitForBackgroundWork();
    window->updateEstimate();
    QCOMPARE(planSetWidget->getPlanSet().getFileCount(), size_t(2));
    QCOMPARE(window->getEstimate().total, total);
    QCOMPARE(planSetWidget->getJob().worksheet.job.client, QString("Keystone Builders"));
    QVERIFY(pdf::PDFPlanSet::isSameFile(planSetWidget->getPlanSet().getFileName(), setFileName));
    QVERIFY(planSetWidget->isModified());

    // Redo gives the saved job, so it is not modified
    redoAction->trigger();
    planSetWidget->waitForBackgroundWork();
    QCOMPARE(planSetWidget->getPlanSet().getFileCount(), size_t(1));
    QVERIFY(!planSetWidget->isModified());
    QVERIFY(!redoAction->isEnabled());

    // Back to the start, the job details too
    undoAction->trigger();
    undoAction->trigger();
    planSetWidget->waitForBackgroundWork();
    QVERIFY(!undoAction->isEnabled());
    QVERIFY(planSetWidget->getJob().worksheet.job.client.isEmpty());
    QCOMPARE(planSetWidget->getPlanSet().getFileCount(), size_t(2));

    // A new change drops the undone ones
    job = planSetWidget->getJob();
    job.worksheet.job.client = "Benchmark";
    planSetWidget->setJob(job);
    QVERIFY(!redoAction->isEnabled());

    // All plans removed: the job details are not dropped without a question
    sheetsTree->topLevelItem(0)->setSelected(true);
    sheetsTree->topLevelItem(1)->setSelected(true);
    answerMessageBox("Remove", question);
    removeAction->trigger();
    planSetWidget->waitForBackgroundWork();
    QCOMPARE(planSetWidget->getPlanSet().getFileCount(), size_t(0));
    answerMessageBox("Cancel", question);
    QVERIFY(!window->closeJob());
    QVERIFY2(question.contains("All plans were removed"), qPrintable(question));
    undoAction->trigger();
    planSetWidget->waitForBackgroundWork();
    QCOMPARE(planSetWidget->getPlanSet().getFileCount(), size_t(2));
}

void EstimatorTest::newAndClosedJob()
{
    QDir(m_directory.path()).mkpath("new-job");
    const QString first = writeJobDocument(m_directory.filePath("new-job/e-101.pdf"), 2, pdf::PDFEstimateWorksheet());
    const QString second = writeJobDocument(m_directory.filePath("new-job/e-102.pdf"), 4, pdf::PDFEstimateWorksheet());
    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    pdfviewer::PDFPlanSetWidget* planSetWidget = window->getPlanSetWidget();

    // Without a job there is nothing to save, price or send
    const QStringList jobActions = { "actionEstimatorSave", "actionEstimatorSaveAs", "actionEstimatorReload", "actionEstimatorWorksheet", "actionEstimatorProposal",
                                     "actionEstimatorCheckQuote", "actionEstimatorReports", "actionEstimatorExportXlsx", "actionEstimatorClose" };
    for (const QString& name : jobActions)
    {
        QAction* action = window->findChild<QAction*>(name);
        QVERIFY2(action, qPrintable(name));
        QVERIFY2(!action->isEnabled(), qPrintable(name));
    }
    QVERIFY(window->findChild<QAction*>("actionEstimatorNew")->isEnabled());
    QVERIFY(window->findChild<QAction*>("actionEstimatorPriceLibrary")->isEnabled());

    // The menu of the plan sets of the editor would save and open jobs around the window
    QVERIFY(!planSetWidget->findChild<QAction*>("actionPlanSetReplaceSheets")->isVisible());

    QVERIFY(!window->createJob({ m_directory.filePath("new-job/missing.pdf") }));
    QVERIFY(window->createJob({ first, second }));
    planSetWidget->waitForBackgroundWork();
    QCOMPARE(planSetWidget->getPlanSet().getFileCount(), size_t(2));
    for (const QString& name : jobActions)
    {
        QVERIFY2(window->findChild<QAction*>(name)->isEnabled(), qPrintable(name));
    }

    // A new job is named by its first plan, and it is not lost without a question
    QVERIFY2(window->windowTitle().startsWith("e-101"), qPrintable(window->windowTitle()));
    QVERIFY(planSetWidget->isModified());
    QString question;
    answerMessageBox("Cancel", question);
    QVERIFY(!window->closeJob());
    QVERIFY2(question.contains("has not been saved yet"), qPrintable(question));
    QCOMPARE(planSetWidget->getPlanSet().getFileCount(), size_t(2));

    // Closed job: the start page
    QVERIFY(planSetWidget->savePlanSet(m_directory.filePath("new-job/job.pdf4qtset"), nullptr));
    QVERIFY(window->closeJob());
    QVERIFY(planSetWidget->getPlanSet().isEmpty());
    QVERIFY(planSetWidget->getPlanSet().getFileName().isEmpty());
    QVERIFY(window->windowTitle().startsWith("No Job"));
    QVERIFY(window->getRecentJobsList()->isVisibleTo(window.get()));
    QVERIFY(!window->findChild<QAction*>("actionEstimatorClose")->isEnabled());
}

void EstimatorTest::plansDroppedOnOpenJob()
{
    QDir(m_directory.path()).mkpath("drop");
    const QString first = writeJobDocument(m_directory.filePath("drop/e-101.pdf"), 2, pdf::PDFEstimateWorksheet());
    const QString second = writeJobDocument(m_directory.filePath("drop/e-102.pdf"), 4, pdf::PDFEstimateWorksheet());
    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    pdfviewer::PDFPlanSetWidget* planSetWidget = window->getPlanSetWidget();
    window->dropFiles({ first });
    planSetWidget->waitForBackgroundWork();
    QCOMPARE(planSetWidget->getPlanSet().getFileCount(), size_t(1));

    // An addendum dropped on the open job does not replace the job
    QString question;
    answerMessageBox("Cancel", question);
    window->dropFiles({ second });
    QVERIFY2(question.contains("e-102.pdf"), qPrintable(question));
    QCOMPARE(planSetWidget->getPlanSet().getFileCount(), size_t(1));

    answerMessageBox("Add to This Job", question);
    window->dropFiles({ second });
    planSetWidget->waitForBackgroundWork();
    QCOMPARE(planSetWidget->getPlanSet().getFileCount(), size_t(2));
    QCOMPARE(planSetWidget->getMarkups().size(), size_t(6));
    window->undo();
    planSetWidget->waitForBackgroundWork();
    QCOMPARE(planSetWidget->getPlanSet().getFileCount(), size_t(1));

    answerMessageBox("Open as Another Job", question);
    window->dropFiles({ second });
    planSetWidget->waitForBackgroundWork();
    QCOMPARE(planSetWidget->getPlanSet().getFileCount(), size_t(1));
    QVERIFY(pdf::PDFPlanSet::isSameFile(planSetWidget->getPlanSet().getFiles().front().fileName, second));
}

void EstimatorTest::plansWithoutTakeoff()
{
    QDir(m_directory.path()).mkpath("no-takeoff");
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 1224, 792));
    pdf::PDFDocument document = builder.build();
    const QString fileName = m_directory.filePath("no-takeoff/details.pdf");
    pdf::PDFDocumentWriter writer(nullptr);
    QVERIFY(writer.write(fileName, &document, false));

    // Nothing is counted, the guide leads to the editor
    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    QVERIFY(window->openFile(fileName));
    window->getPlanSetWidget()->waitForBackgroundWork();
    window->updateEstimate();
    QPushButton* editorButton = window->getGuideEditorButton();
    QVERIFY(editorButton->isVisibleTo(window.get()));
    editorButton->click();
    QCOMPARE(m_started.size(), size_t(1));
    QVERIFY(m_started.front().first.contains("Pdf4QtEditor"));

    // ... and disappears with the takeoff
    QTest::qWait(1100); // the modification time must differ
    QVERIFY(!writeJobDocument(fileName, 2, pdf::PDFEstimateWorksheet()).isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(window->getPlanSetWidget()->getMarkups().size(), size_t(2), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!editorButton->isVisibleTo(window.get()), 5000);

    // The change of the amount is told
    QTRY_VERIFY2_WITH_TIMEOUT(window->statusBar()->currentMessage().contains("it was $0.00"), qPrintable(window->statusBar()->currentMessage()), 5000);
}

void EstimatorTest::otherAssemblyPicked()
{
    // The label of the takeoff was given to a wrong assembly by mistake
    QDir(m_directory.path()).mkpath("other-assembly");
    pdf::PDFDocumentBuilder builder;
    const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 1224, 792));
    for (int i = 0; i < 3; ++i)
    {
        const pdf::PDFObjectReference marker = builder.createAnnotationCircle(page, QRectF(300 + 30 * i, 300, 10, 10), 1.0, Qt::yellow, Qt::black, "Alice", "Type A", "Type A");
        pdf::PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("PDF4QT_FixtureType");
        factory << QString("Type A");
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(marker, factory.takeObject());
    }
    pdf::PDFDocument document = builder.build();
    const QString fileName = m_directory.filePath("other-assembly/plan.pdf");
    pdf::PDFDocumentWriter writer(nullptr);
    QVERIFY(writer.write(fileName, &document, false));

    pdf::PDFEstimateLibrary library = m_estimateLibrary;
    const pdf::PDFAssembly* wrongAssembly = library.findAssembliesByName("WP1").front();
    const pdf::PDFAssembly* rightAssembly = library.findAssembliesByName("SL1").front();
    const QString wrongId = wrongAssembly->id;
    const QString rightId = rightAssembly->id;
    QVERIFY(library.addAlias(wrongId, "Type A"));
    const QString libraryFileName = m_directory.filePath("other-assembly/estimate-library.json");
    QVERIFY(pdf::PDFEstimateLibrary::save(library, libraryFileName));

    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    window->setEstimateLibraryFileName(libraryFileName);
    QVERIFY(window->openFile(fileName));
    window->getPlanSetWidget()->waitForBackgroundWork();
    window->updateEstimate();
    QVERIFY(!window->getEstimate().lines.empty());
    pdf::PDFEstimateLine line = window->getEstimate().lines.front();
    QCOMPARE(line.assemblyId, wrongId);
    QVERIFY(window->canPickOtherAssembly(line));

    QString quantity;
    QString preselected;
    auto pick = [&](const QString& assemblyId, bool accept)
    {
        QTimer::singleShot(0, this, [&quantity, &preselected, assemblyId, accept]()
        {
            if (pdfviewer::PDFPriceTakeoffDialog* dialog = qobject_cast<pdfviewer::PDFPriceTakeoffDialog*>(QApplication::activeModalWidget()))
            {
                quantity = dialog->getTable()->item(0, 1)->text();
                preselected = dialog->getAssembly(0);
                dialog->setAssembly(0, assemblyId);
                accept ? dialog->accept() : dialog->reject();
            }
        });
        window->pickOtherAssembly(line);
    };

    // Cancelled: nothing is changed
    pick(rightId, false);
    QCOMPARE(preselected, wrongId);
    QVERIFY2(quantity.startsWith("3"), qPrintable(quantity));
    QCOMPARE(window->getEstimate().lines.front().assemblyId, wrongId);

    pick(rightId, true);
    QCOMPARE(window->getEstimate().lines.front().assemblyId, rightId);
    const pdf::PDFEstimateLibrary changed = pdf::PDFEstimateLibrary::load(libraryFileName);
    QCOMPARE(changed.findAssembliesByName("Type A").size(), size_t(1));
    QVERIFY(!changed.findAssembly(wrongId)->matchesLabel("Type A"));

    // The pick is an answer for this job too
    QVERIFY(window->getUnconfirmedPrices().empty());

    // No price: the row of this job waits for its price again, the next jobs are still offered the last one
    line = window->getEstimate().lines.front();
    pick(QString(), true);
    QCOMPARE(window->getEstimate().unpricedCount, 1);
    QCOMPARE(pdf::PDFEstimateLibrary::load(libraryFileName).findAssembliesByName("Type A").size(), size_t(1));

    // A row priced by the name of the assembly has nothing to change
    pdf::PDFEstimateLine namedLine = line;
    namedLine.takeoffLabel = "SL1";
    QVERIFY(!window->canPickOtherAssembly(namedLine));
}

void EstimatorTest::pricesConfirmedOnNewJob()
{
    using Window = pdfviewer::PDFEstimatorMainWindow;
    QDir(m_directory.path()).mkpath("confirm-prices");
    auto writePlan = [this](const QString& name, const std::vector<std::pair<QString, int>>& types)
    {
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 1224, 792));
        for (size_t t = 0; t < types.size(); ++t)
        {
            for (int i = 0; i < types[t].second; ++i)
            {
                const pdf::PDFObjectReference marker = builder.createAnnotationCircle(page, QRectF(100 + 30 * i, 100 + 50 * int(t), 10, 10), 1.0, Qt::yellow, Qt::black, "Alice", types[t].first, types[t].first);
                pdf::PDFObjectFactory factory;
                factory.beginDictionary();
                factory.beginDictionaryItem("PDF4QT_FixtureType");
                factory << types[t].first;
                factory.endDictionaryItem();
                factory.endDictionary();
                builder.mergeTo(marker, factory.takeObject());
            }
        }
        pdf::PDFDocument document = builder.build();
        pdf::PDFDocumentWriter writer(nullptr);
        const QString fileName = m_directory.filePath(QStringLiteral("confirm-prices/%1.pdf").arg(name));
        return writer.write(fileName, &document, false) ? fileName : QString();
    };
    const QString firstPlan = writePlan("first", { { "Type S", 3 }, { "Type W", 2 }, { "SL1", 1 } });
    const QString secondPlan = writePlan("second", { { "Type S", 4 } });
    QVERIFY(!firstPlan.isEmpty() && !secondPlan.isEmpty());

    // The price library remembers the names from an earlier job
    pdf::PDFEstimateLibrary library = m_estimateLibrary;
    const QString poleId = library.findAssembliesByName("SL1").front()->id;
    const QString wallId = library.findAssembliesByName("WP1").front()->id;
    QVERIFY(library.addAlias(poleId, "Type S"));
    QVERIFY(library.addAlias(wallId, "Type W"));
    const QString libraryFileName = m_directory.filePath("confirm-prices/estimate-library.json");
    QVERIFY(pdf::PDFEstimateLibrary::save(library, libraryFileName));

    auto open = [this, &libraryFileName](const QString& fileName)
    {
        std::unique_ptr<Window> window = createEstimator();
        window->setEstimateLibraryFileName(libraryFileName);
        const bool isOpened = window->openFile(fileName);
        window->getPlanSetWidget()->waitForBackgroundWork();
        window->updateEstimate();
        return isOpened ? std::move(window) : nullptr;
    };
    auto getAssembly = [](const Window* window, const QString& label)
    {
        const std::vector<pdf::PDFEstimateLine>& lines = window->getEstimate().lines;
        auto it = std::find_if(lines.cbegin(), lines.cend(), [&label](const pdf::PDFEstimateLine& line) { return line.takeoffLabel == label; });
        return it != lines.cend() ? it->assemblyId : QString();
    };

    // The estimate has the prices, but the user is asked; a row priced by the name of the assembly is not asked
    std::unique_ptr<Window> window = open(firstPlan);
    QVERIFY(window);
    QCOMPARE(getAssembly(window.get(), "Type S"), poleId);
    QCOMPARE(window->getUnconfirmedPrices().size(), size_t(2));
    QVERIFY(window->getGuideFrame()->isVisibleTo(window.get()));
    QVERIFY2(window->getGuideLabel()->text().contains("Type S, Type W"), qPrintable(window->getGuideLabel()->text()));
    QVERIFY(window->getConfirmPricesButton()->isVisibleTo(window.get()));
    QVERIFY(!window->getPriceRowsButton()->isVisibleTo(window.get()));
    QCOMPARE(window->getStepInfo(Window::Step::Prices).state, Window::StepState::Attention);
    QVERIFY(window->getStepInfo(Window::Step::Prices).text.contains("2 price(s) to confirm"));
    QVERIFY(window->getSummaryLabel()->text().contains("href=\"confirm\""));
    auto hasIssue = [](const Window* checkedWindow)
    {
        const pdf::PDFQuoteCheckIssues& issues = checkedWindow->getQuoteCheckIssues();
        return std::any_of(issues.cbegin(), issues.cend(), [](const pdf::PDFQuoteCheckIssue& issue) { return issue.message.contains("not confirmed for this one: Type S, Type W"); });
    };
    QVERIFY(hasIssue(window.get()));

    QStringList shownRows;
    auto answer = [this, &shownRows](const std::map<int, QString>& changes, bool accept)
    {
        shownRows.clear();
        QTimer::singleShot(0, this, [&shownRows, changes, accept]()
        {
            if (pdfviewer::PDFPriceTakeoffDialog* dialog = qobject_cast<pdfviewer::PDFPriceTakeoffDialog*>(QApplication::activeModalWidget()))
            {
                for (int row = 0; row < dialog->getTable()->rowCount(); ++row)
                {
                    shownRows << QStringLiteral("%1|%2|%3").arg(dialog->getTable()->item(row, 0)->text(), dialog->getTable()->item(row, 1)->text(), dialog->getAssembly(row));
                }
                for (const auto& [row, assemblyId] : changes)
                {
                    dialog->setAssembly(row, assemblyId);
                }
                accept ? dialog->accept() : dialog->reject();
            }
        });
    };

    // Cancelled: asked again
    answer({ }, false);
    window->activateStep(Window::Step::Prices);
    QCOMPARE(shownRows, QStringList({ "Type S|3 ea|" + poleId, "Type W|2 ea|" + wallId }));
    QCOMPARE(window->getUnconfirmedPrices().size(), size_t(2));
    QVERIFY(!window->getPlanSetWidget()->isModified());

    // Confirmed as they are: the library is not changed, the job keeps the answer
    answer({ }, true);
    window->confirmPrices();
    QVERIFY(window->getUnconfirmedPrices().empty());
    QVERIFY(!window->getConfirmPricesButton()->isVisibleTo(window.get()));
    QVERIFY(!hasIssue(window.get()));
    QVERIFY(pdf::PDFEstimateLibrary::load(libraryFileName) == library);
    QVERIFY(window->getPlanSetWidget()->isModified());

    // Undo asks again
    window->undo();
    QCOMPARE(window->getUnconfirmedPrices().size(), size_t(2));
    window->redo();
    QVERIFY(window->getUnconfirmedPrices().empty());

    const QString firstJob = m_directory.filePath("confirm-prices/first.pdf4qtset");
    QVERIFY(window->getPlanSetWidget()->savePlanSet(firstJob, nullptr));
    window.reset();

    // The next job: the same name is another fixture
    window = open(secondPlan);
    QVERIFY(window);
    QCOMPARE(window->getUnconfirmedPrices().size(), size_t(1));
    answer({ { 0, wallId } }, true);
    window->confirmPrices();
    QCOMPARE(shownRows, QStringList({ "Type S|4 ea|" + poleId }));
    QCOMPARE(getAssembly(window.get(), "Type S"), wallId);
    QVERIFY(window->getUnconfirmedPrices().empty());
    const pdf::PDFEstimateLibrary changedLibrary = pdf::PDFEstimateLibrary::load(libraryFileName);
    QCOMPARE(changedLibrary.findAssembliesByName("Type S").size(), size_t(1));
    QCOMPARE(changedLibrary.findAssembliesByName("Type S").front()->id, wallId);
    QVERIFY(window->getPlanSetWidget()->savePlanSet(m_directory.filePath("confirm-prices/second.pdf4qtset"), nullptr));
    window.reset();

    // The first job keeps its price and does not ask
    window = open(firstJob);
    QVERIFY(window);
    QCOMPARE(getAssembly(window.get(), "Type S"), poleId);
    QCOMPARE(getAssembly(window.get(), "Type W"), wallId);
    QVERIFY(window->getUnconfirmedPrices().empty());
    QVERIFY(!window->getPlanSetWidget()->isModified());
}

void EstimatorTest::screenshot()
{
    const QString screenshotFileName = qEnvironmentVariable("PDF4QT_ESTIMATOR_SCREENSHOT");
    if (screenshotFileName.isEmpty())
    {
        QSKIP("PDF4QT_ESTIMATOR_SCREENSHOT is not set");
    }

    // Count markers of several fixture types, the last one has no assembly
    QDir(m_directory.path()).mkpath("screenshot");
    pdf::PDFDocumentBuilder builder;
    const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 1224, 792));
    const std::vector<std::pair<QString, int>> types = { { "SL1", 12 }, { "WP1", 6 }, { "Pull Box", 4 }, { "Bollard Light", 5 } };
    for (size_t t = 0; t < types.size(); ++t)
    {
        for (int i = 0; i < types[t].second; ++i)
        {
            const pdf::PDFObjectReference marker = builder.createAnnotationCircle(page, QRectF(100 + 30 * i, 100 + 40 * t, 10, 10), 1.0, Qt::yellow, Qt::black, "Alice", types[t].first, types[t].first);
            pdf::PDFObjectFactory factory;
            factory.beginDictionary();
            factory.beginDictionaryItem("PDF4QT_FixtureType");
            factory << types[t].first;
            factory.endDictionaryItem();
            factory.endDictionary();
            builder.mergeTo(marker, factory.takeObject());
        }
    }
    pdf::PDFDocument document = builder.build();
    const QString fileName = m_directory.filePath("screenshot/Sample Parking Lot Lighting.pdf");
    pdf::PDFDocumentWriter writer(nullptr);
    QVERIFY(writer.write(fileName, &document, false));

    pdf::PDFEstimateLibrary library = m_estimateLibrary;
    for (pdf::PDFCostItem& item : library.items)
    {
        item.placeholder = false;
    }
    const QString libraryFileName = m_directory.filePath("screenshot/estimate-library.json");
    QVERIFY(pdf::PDFEstimateLibrary::save(library, libraryFileName));
    qputenv("PDF4QT_QUOTE_HISTORY", m_directory.filePath("screenshot/quote-history.json").toUtf8());

    // File name with %1 for the state, or a single file of the estimate
    auto save = [&screenshotFileName](QWidget* widget, const QString& state)
    {
        QTest::qWait(200);
        if (screenshotFileName.contains("%1"))
        {
            return widget->grab().save(screenshotFileName.arg(state));
        }
        return state != "estimate" || widget->grab().save(screenshotFileName);
    };

    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> window = createEstimator();
    window->setEstimateLibraryFileName(libraryFileName);
    window->resize(1300, 700);
    QVERIFY(save(window.get(), "start"));

    QVERIFY(window->openFile(fileName));
    window->getPlanSetWidget()->waitForBackgroundWork();
    window->updateEstimate();
    QVERIFY(save(window.get(), "unpriced"));

    // The row without a price is left out of the job, an open question stays
    pdf::PDFAssembly bollard = *library.findAssembliesByName("WP1").front();
    bollard.id = "bollard";
    bollard.name = "Bollard Light";
    library.assemblies.push_back(bollard);
    QVERIFY(pdf::PDFEstimateLibrary::save(library, libraryFileName));
    pdf::PDFPlanSetJob job = window->getPlanSetWidget()->getJob();
    job.worksheet.job.projectName = "Sample Parking Lot";
    job.worksheet.extraLines.push_back({ "permit", "Electrical permit", pdf::PDFCostCategory::Other, 1.0, "ls", 500.0, QString(), QString(), QString(), QString() });
    job.worksheet.job.openQuestions = "Who supplies the fixtures?";
    window->getPlanSetWidget()->setJob(job);
    window->updateEstimate();
    QVERIFY(save(window.get(), "estimate"));

    window->getDetailsCheckBox()->setChecked(true);
    QVERIFY(save(window.get(), "cost-lines"));
    window->getDetailsCheckBox()->setChecked(false);

    bool isSaved = false;
    QTimer::singleShot(0, [&]()
    {
        if (QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
        {
            isSaved = save(dialog, "check");
            dialog->reject();
        }
    });
    window->showQuoteCheck();
    QVERIFY(isSaved);

    // The dialogs of the job details and of the price library
    auto saveDialog = [&](const QString& state)
    {
        isSaved = false;
        QTimer::singleShot(0, [&, state]()
        {
            if (QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
            {
                isSaved = save(dialog, state);
                dialog->done(QDialog::Rejected);
            }
        });
    };
    saveDialog("job-details");
    window->getPlanSetWidget()->editWorksheet(-1, "permit");
    QVERIFY(isSaved);
    saveDialog("price-library");
    window->editPriceLibrary();
    QVERIFY(isSaved);

    // Request for quote of the material of the bid
    job = window->getPlanSetWidget()->getJob();
    job.worksheet.job.client = "Keystone Builders";
    job.worksheet.job.company = "Sample Site Lighting, LLC";
    job.worksheet.job.estimator = "Alice";
    job.worksheet.job.bidDate = QDate::currentDate().addDays(6).toString("M/d/yyyy");
    window->getPlanSetWidget()->setJob(job);
    window->updateEstimate();
    isSaved = false;
    QTimer::singleShot(0, [&]()
    {
        if (QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
        {
            dialog->resize(1100, 640);
            isSaved = save(dialog, "request-for-quote");
            dialog->reject();
        }
    });
    window->requestQuotes();
    QVERIFY(isSaved);

    // Bid log: this job being estimated, and bids sent, won and lost
    const QString bidLogFileName = m_directory.filePath("screenshot/bid-log.json");
    window->setBidLogFileName(bidLogFileName);
    pdf::PDFBidLog log;
    const QDate today = QDate::currentDate();
    const auto addBid = [&log, &today](const QString& project, const QString& client, int dueDays, pdf::PDFReal amount, pdf::PDFBidStatus status)
    {
        pdf::PDFBidLogEntry entry;
        entry.project = project;
        entry.client = client;
        entry.dueDate = today.addDays(dueDays);
        entry.amount = amount;
        const QString id = log.addEntry(entry);
        if (status != pdf::PDFBidStatus::Estimating)
        {
            log.setStatus(id, status, today.addDays(qMin(dueDays + 5, 0)));
        }
    };
    addBid("Sample Parking Lot", "Keystone Builders", 6, window->getPlanSetWidget()->calculateBid().total, pdf::PDFBidStatus::Estimating);
    addBid("Maple Street Retail", "Hartman Construction", -2, 18250.0, pdf::PDFBidStatus::Estimating);
    addBid("Riverside Apartments", "Keystone Builders", 3, 64800.0, pdf::PDFBidStatus::Estimating);
    addBid("County Park Trail Lighting", "Lancaster County", -6, 41300.0, pdf::PDFBidStatus::Sent);
    addBid("Oak Hill Elementary", "Wohlsen", -30, 87500.0, pdf::PDFBidStatus::Won);
    addBid("Route 30 Car Wash", "D&S Contractors", -44, 12900.0, pdf::PDFBidStatus::Won);
    addBid("Warehouse Addition", "Benchmark", -52, 55200.0, pdf::PDFBidStatus::Lost);
    QVERIFY(pdf::PDFBidLog::save(log, bidLogFileName));

    isSaved = false;
    QTimer::singleShot(0, [&]()
    {
        if (pdfviewer::PDFBidLogDialog* dialog = qobject_cast<pdfviewer::PDFBidLogDialog*>(QApplication::activeModalWidget()))
        {
            dialog->setFilter(pdfviewer::PDFBidLogDialog::Filter::All);
            dialog->resize(1100, 520);
            QTest::qWait(100);
            isSaved = save(dialog, "bid-log");
            dialog->reject();
        }
    });
    window->showBidLog();
    QVERIFY(isSaved);

    // The bids due on the start page
    std::unique_ptr<pdfviewer::PDFEstimatorMainWindow> startWindow = createEstimator();
    startWindow->setBidLogFileName(bidLogFileName);
    startWindow->resize(1300, 700);
    QVERIFY(save(startWindow.get(), "bids-due"));
    qunsetenv("PDF4QT_QUOTE_HISTORY");
}

QTEST_MAIN(EstimatorTest)

#include "tst_estimatortest.moc"
