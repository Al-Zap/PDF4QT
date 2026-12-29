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

#include "pdfplansetwidget.h"
#include "pdfbatchprocessor.h"
#include "pdfeditortabwindow.h"
#include "pdfeditormainwindow.h"
#include "pdfprogramcontroller.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfwidgetannotation.h"
#include "pdflongoperation.h"
#include "pdfredact.h"
#include "pdfutils.h"
#include "pdfexecutionpolicy.h"
#include "pdfestimateworksheetdialog.h"
#include "pdftakeoffitemswidget.h"
#include "pdfestimatorwindow.h"
#include "pdfwidgetutils.h"

#include <QDir>
#include <QFile>
#include <QLabel>
#include <QTimer>
#include <QMenu>
#include <QToolBar>
#include <QCheckBox>
#include <QLineEdit>
#include <QFileInfo>
#include <QSettings>
#include <QTabWidget>
#include <QTreeWidget>
#include <QHeaderView>
#include <QPushButton>
#include <QToolButton>
#include <QMessageBox>
#include <QFileDialog>
#include <QInputDialog>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QApplication>
#include <QElapsedTimer>
#include <QScrollBar>
#include <QItemSelectionModel>
#include <QPixmap>
#include <QIcon>
#include <QtConcurrent/QtConcurrent>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>

#include "pdfdbgheap.h"

namespace pdfviewer
{

/// Roles of the data of the items of the trees
class PDFPlanSetWidgetHelper
{
public:
    PDFPlanSetWidgetHelper() = delete;

    static constexpr int FileIndexRole = Qt::UserRole;
    static constexpr int PageIndexRole = Qt::UserRole + 1;
    static constexpr int RectangleRole = Qt::UserRole + 2;
    static constexpr int AnnotationObjectRole = Qt::UserRole + 3;
    static constexpr int AnnotationGenerationRole = Qt::UserRole + 4;

    static void setTarget(QTreeWidgetItem* item, int fileIndex, pdf::PDFInteger pageIndex, QRectF rectangle = QRectF(), pdf::PDFObjectReference annotation = pdf::PDFObjectReference())
    {
        item->setData(0, FileIndexRole, fileIndex);
        item->setData(0, PageIndexRole, qint64(pageIndex));
        item->setData(0, RectangleRole, rectangle);
        item->setData(0, AnnotationObjectRole, qint64(annotation.objectNumber));
        item->setData(0, AnnotationGenerationRole, qint64(annotation.generation));
    }

    static QTreeWidget* createTree(QWidget* parent, const QString& objectName, const QStringList& headers)
    {
        QTreeWidget* tree = new QTreeWidget(parent);
        tree->setObjectName(objectName);
        tree->setHeaderLabels(headers);
        tree->setUniformRowHeights(true);
        tree->setAlternatingRowColors(true);
        tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
        tree->header()->setStretchLastSection(true);
        return tree;
    }

    /// What the user sees in a tree. The trees are filled again after each change of the job
    /// and after each saving in the editor, the user stays at the same place in them.
    struct TreeState
    {
        QString currentKey;
        std::set<QString> selectedKeys;
        std::set<QString> collapsedKeys;
        std::set<QString> expandedKeys;
        int verticalPosition = 0;
        int horizontalPosition = 0;
    };

    static TreeState getTreeState(const QTreeWidget* tree)
    {
        TreeState state;
        state.verticalPosition = tree->verticalScrollBar()->value();
        state.horizontalPosition = tree->horizontalScrollBar()->value();
        forEachItem(tree, [&](QTreeWidgetItem* item, const QString& key)
        {
            if (item == tree->currentItem())
            {
                state.currentKey = key;
            }
            if (item->isSelected())
            {
                state.selectedKeys.insert(key);
            }
            if (item->childCount() > 0)
            {
                (item->isExpanded() ? state.expandedKeys : state.collapsedKeys).insert(key);
            }
        });
        return state;
    }

    static void setTreeState(QTreeWidget* tree, const TreeState& state)
    {
        QTreeWidgetItem* currentItem = nullptr;
        std::vector<QTreeWidgetItem*> selectedItems;
        forEachItem(tree, [&](QTreeWidgetItem* item, const QString& key)
        {
            if (!state.currentKey.isEmpty() && key == state.currentKey)
            {
                currentItem = item;
            }
            if (state.selectedKeys.count(key))
            {
                selectedItems.push_back(item);
            }
            if (state.expandedKeys.count(key))
            {
                item->setExpanded(true);
            }
            else if (state.collapsedKeys.count(key))
            {
                item->setExpanded(false);
            }
        });

        if (currentItem)
        {
            tree->setCurrentItem(currentItem, 0, QItemSelectionModel::NoUpdate);
        }
        for (QTreeWidgetItem* item : selectedItems)
        {
            item->setSelected(true);
        }

        // The rows are laid out before the scroll bars get their positions
        tree->doItemsLayout();
        tree->verticalScrollBar()->setValue(state.verticalPosition);
        tree->horizontalScrollBar()->setValue(state.horizontalPosition);
    }

private:
    /// Calls the function for each item of the tree with a key of the item, which stays the
    /// same, when the tree is filled again
    static void forEachItem(const QTreeWidget* tree, const std::function<void(QTreeWidgetItem*, const QString&)>& function)
    {
        std::map<QString, int> counts;
        std::function<void(QTreeWidgetItem*, const QString&)> visit = [&](QTreeWidgetItem* item, const QString& parentKey)
        {
            QString key = QStringLiteral("%1/%2|%3|%4").arg(parentKey, item->text(0), item->data(0, PageIndexRole).toString(), item->data(0, AnnotationObjectRole).toString());
            if (const int count = counts[key]++)
            {
                key += QStringLiteral("#%1").arg(count);
            }
            function(item, key);
            for (int i = 0; i < item->childCount(); ++i)
            {
                visit(item->child(i), key);
            }
        };

        for (int i = 0; i < tree->topLevelItemCount(); ++i)
        {
            visit(tree->topLevelItem(i), QString());
        }
    }
};

struct PDFPlanSetWidget::RefreshResult
{
    std::vector<std::pair<QString, pdf::PDFPlanSetFileContent>> contents;
};

PDFPlanSetWidget::PDFPlanSetWidget(PDFEditorTabWindow* tabWindow, QWidget* parent) :
    BaseClass(parent),
    m_tabWindow(tabWindow),
    m_titleBlockCancel(std::make_shared<pdf::PDFBatchCancelToken>()),
    m_refreshTimer(new QTimer(this)),
    m_findCancelled(std::make_shared<std::atomic_bool>(false)),
    m_titleLabel(new QLabel(this)),
    m_statusLabel(new QLabel(this)),
    m_tabWidget(new QTabWidget(this)),
    m_sheetsTree(nullptr),
    m_markupsFilter(nullptr),
    m_markupsTree(nullptr),
    m_countsTree(nullptr),
    m_takeoffTree(nullptr),
    m_findEdit(nullptr),
    m_findCaseSensitive(nullptr),
    m_findWholeWords(nullptr),
    m_findButton(nullptr),
    m_findStatusLabel(nullptr),
    m_findTree(nullptr),
    m_saveAction(nullptr),
    m_removeAction(nullptr)
{
    setObjectName("PDFPlanSetWidget");

    m_refreshTimer->setSingleShot(true);
    m_refreshTimer->setInterval(700);
    connect(m_refreshTimer, &QTimer::timeout, this, &PDFPlanSetWidget::refresh);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(2, 2, 2, 2);

    QToolBar* toolBar = new QToolBar(this);
    toolBar->setObjectName("planSetToolBar");
    toolBar->setToolButtonStyle(Qt::ToolButtonTextOnly);

    QMenu* setMenu = new QMenu(this);
    setMenu->addAction(tr("New Set"), this, &PDFPlanSetWidget::onNewSetTriggered)->setObjectName("actionPlanSetNew");
    setMenu->addAction(tr("Open Set..."), this, &PDFPlanSetWidget::onOpenSetTriggered)->setObjectName("actionPlanSetOpen");
    m_saveAction = setMenu->addAction(tr("Save Set"), this, [this]() { onSaveSetTriggered(false); });
    m_saveAction->setObjectName("actionPlanSetSave");
    setMenu->addAction(tr("Save Set As..."), this, [this]() { onSaveSetTriggered(true); })->setObjectName("actionPlanSetSaveAs");
    setMenu->addSeparator();
    QAction* renameAction = setMenu->addAction(m_tabWindow ? tr("Rename Set...") : tr("Rename Job"), this, [this]()
    {
        bool ok = false;
        const QString title = m_tabWindow ? tr("Rename Set") : tr("Rename Job");
        const QString label = m_tabWindow ? tr("Name of the plan set:") : tr("Name of the job:");
        const QString name = QInputDialog::getText(this, title, label, QLineEdit::Normal, m_planSet.getDisplayName(), &ok);
        if (ok && name != m_planSet.getDisplayName())
        {
            const pdf::PDFPlanSet before = m_planSet;
            m_planSet.setName(name);
            addUndoStep(tr("Rename"), before);
            setModified(true);
            Q_EMIT titleChanged();
            updateStatus();
        }
    });
    renameAction->setObjectName("actionPlanSetRename");
    if (m_tabWindow)
    {
        QToolButton* setButton = new QToolButton(toolBar);
        setButton->setText(tr("Set"));
        setButton->setPopupMode(QToolButton::InstantPopup);
        setButton->setMenu(setMenu);
        toolBar->addWidget(setButton);
    }
    else
    {
        // Outside of the editor (estimator), the jobs are opened and saved by the menu of the window
        renameAction->setToolTip(tr("Change the name of the job shown in the title and in the reports"));
        toolBar->addAction(renameAction);
    }

    QAction* addFilesAction = toolBar->addAction(tr("Add Files"), this, &PDFPlanSetWidget::onAddFilesTriggered);
    addFilesAction->setObjectName("actionPlanSetAddFiles");
    addFilesAction->setToolTip(m_tabWindow ? tr("Add PDF files to the plan set") : tr("Add PDF plans to the job"));
    QAction* addFolderAction = toolBar->addAction(tr("Add Folder"), this, &PDFPlanSetWidget::onAddFolderTriggered);
    addFolderAction->setObjectName("actionPlanSetAddFolder");
    addFolderAction->setToolTip(m_tabWindow ? tr("Add all PDF files of a folder and of its subfolders to the plan set") : tr("Add all PDF plans of a folder and of its subfolders to the job"));
    m_removeAction = toolBar->addAction(tr("Remove"), this, &PDFPlanSetWidget::onRemoveFileTriggered);
    m_removeAction->setObjectName("actionPlanSetRemove");
    m_removeAction->setToolTip(m_tabWindow ? tr("Remove the selected files from the plan set (the files are not deleted)") : tr("Remove the selected plans from the job (the PDF files are not deleted)"));
    QAction* refreshAction = toolBar->addAction(tr("Refresh"), this, &PDFPlanSetWidget::refresh);
    refreshAction->setObjectName("actionPlanSetRefresh");
    refreshAction->setToolTip(tr("Read the sheets and the markups of all files again"));

    QToolButton* moreButton = new QToolButton(toolBar);
    moreButton->setText(tr("More"));
    moreButton->setPopupMode(QToolButton::InstantPopup);
    QMenu* moreMenu = new QMenu(moreButton);
    QAction* replaceAction = moreMenu->addAction(tr("Replace Sheets from Revisions..."), this, &PDFPlanSetWidget::onReplaceSheetsTriggered);
    replaceAction->setObjectName("actionPlanSetReplaceSheets");
    replaceAction->setToolTip(tr("Replace the sheets of the set by the sheets of new revisions with the same sheet numbers, the markups stay on them"));
    replaceAction->setVisible(m_tabWindow != nullptr);  // the sheets are replaced in the tabs of the editor
    moreMenu->setToolTipsVisible(true);
    moreMenu->addSeparator();
    moreMenu->addAction(tr("Takeoff to Excel..."), this, &PDFPlanSetWidget::onExportXlsxTriggered)->setObjectName("actionPlanSetExportXlsx");
    moreMenu->addAction(tr("Markups to CSV..."), this, &PDFPlanSetWidget::onExportCsvTriggered)->setObjectName("actionPlanSetExportCsv");
    moreMenu->addAction(tr("Markups Report (PDF)..."), this, &PDFPlanSetWidget::onExportReportTriggered)->setObjectName("actionPlanSetExportReport");
    moreButton->setMenu(moreMenu);
    toolBar->addWidget(moreButton);

    layout->addWidget(toolBar);

    QFont titleFont = m_titleLabel->font();
    titleFont.setBold(true);
    m_titleLabel->setFont(titleFont);
    m_titleLabel->setObjectName("planSetTitleLabel");
    m_titleLabel->setWordWrap(true);
    layout->addWidget(m_titleLabel);

    m_statusLabel->setObjectName("planSetStatusLabel");
    m_statusLabel->setWordWrap(true);
    layout->addWidget(m_statusLabel);

    m_tabWidget->setObjectName("planSetTabWidget");
    m_tabWidget->setDocumentMode(true);
    layout->addWidget(m_tabWidget, 1);

    // Sheets
    m_sheetsTree = PDFPlanSetWidgetHelper::createTree(m_tabWidget, "planSetSheetsTree", { tr("Sheet"), tr("Markups") });
    m_sheetsTree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_sheetsTree->setExpandsOnDoubleClick(false);   // a double-click opens the plan
    m_tabWidget->addTab(m_sheetsTree, tr("Sheets"));

    // Markups
    QWidget* markupsPage = new QWidget(m_tabWidget);
    QVBoxLayout* markupsLayout = new QVBoxLayout(markupsPage);
    markupsLayout->setContentsMargins(0, 2, 0, 0);
    m_markupsFilter = new QLineEdit(markupsPage);
    m_markupsFilter->setObjectName("planSetMarkupsFilter");
    m_markupsFilter->setPlaceholderText(tr("Filter the markups of all files"));
    m_markupsFilter->setClearButtonEnabled(true);
    markupsLayout->addWidget(m_markupsFilter);
    m_markupsTree = PDFPlanSetWidgetHelper::createTree(markupsPage, "planSetMarkupsTree",
                                                       { pdf::PDFMarkupsList::getColumnTitle(pdf::PDFMarkupsList::ColumnSheet),
                                                         pdf::PDFMarkupsList::getColumnTitle(pdf::PDFMarkupsList::ColumnKind),
                                                         pdf::PDFMarkupsList::getColumnTitle(pdf::PDFMarkupsList::ColumnSubject),
                                                         pdf::PDFMarkupsList::getColumnTitle(pdf::PDFMarkupsList::ColumnMeasurement),
                                                         pdf::PDFMarkupsList::getColumnTitle(pdf::PDFMarkupsList::ColumnStatus),
                                                         pdf::PDFMarkupsList::getColumnTitle(pdf::PDFMarkupsList::ColumnAuthor),
                                                         pdf::PDFMarkupsList::getColumnTitle(pdf::PDFMarkupsList::ColumnContents) });
    m_markupsTree->setRootIsDecorated(false);
    m_markupsTree->setSortingEnabled(true);
    m_markupsTree->sortByColumn(-1, Qt::AscendingOrder);
    markupsLayout->addWidget(m_markupsTree);
    m_tabWidget->addTab(markupsPage, tr("Markups"));
    connect(m_markupsFilter, &QLineEdit::textChanged, this, &PDFPlanSetWidget::rebuildMarkups);

    // Counts
    m_countsTree = PDFPlanSetWidgetHelper::createTree(m_tabWidget, "planSetCountsTree", { tr("Fixture Type / Sheet"), tr("Count") });
    m_tabWidget->addTab(m_countsTree, tr("Counts"));

    // Takeoff summary
    m_takeoffTree = PDFPlanSetWidgetHelper::createTree(m_tabWidget, "planSetTakeoffTree", { });
    m_takeoffTree->setRootIsDecorated(false);
    m_tabWidget->addTab(m_takeoffTree, tr("Takeoff"));

    // Find
    QWidget* findPage = new QWidget(m_tabWidget);
    QVBoxLayout* findLayout = new QVBoxLayout(findPage);
    findLayout->setContentsMargins(0, 2, 0, 0);
    QHBoxLayout* findEditLayout = new QHBoxLayout();
    m_findEdit = new QLineEdit(findPage);
    m_findEdit->setObjectName("planSetFindEdit");
    m_findEdit->setPlaceholderText(m_tabWindow ? tr("Find in all files of the set") : tr("Find in all plans of the job"));
    m_findEdit->setClearButtonEnabled(true);
    m_findButton = new QPushButton(tr("Find"), findPage);
    m_findButton->setObjectName("planSetFindButton");
    findEditLayout->addWidget(m_findEdit, 1);
    findEditLayout->addWidget(m_findButton);
    findLayout->addLayout(findEditLayout);
    QHBoxLayout* findOptionsLayout = new QHBoxLayout();
    m_findCaseSensitive = new QCheckBox(tr("Match case"), findPage);
    m_findCaseSensitive->setObjectName("planSetFindCaseSensitive");
    m_findWholeWords = new QCheckBox(tr("Whole words"), findPage);
    m_findWholeWords->setObjectName("planSetFindWholeWords");
    findOptionsLayout->addWidget(m_findCaseSensitive);
    findOptionsLayout->addWidget(m_findWholeWords);
    findOptionsLayout->addStretch(1);
    findLayout->addLayout(findOptionsLayout);
    m_findStatusLabel = new QLabel(findPage);
    m_findStatusLabel->setObjectName("planSetFindStatusLabel");
    m_findStatusLabel->setWordWrap(true);
    findLayout->addWidget(m_findStatusLabel);
    m_findTree = PDFPlanSetWidgetHelper::createTree(findPage, "planSetFindTree", { tr("Sheet"), tr("Text") });
    m_findTree->setRootIsDecorated(false);
    findLayout->addWidget(m_findTree, 1);
    m_tabWidget->addTab(findPage, tr("Find"));
    connect(m_findButton, &QPushButton::clicked, this, &PDFPlanSetWidget::onFindTriggered);
    connect(m_findEdit, &QLineEdit::returnPressed, this, &PDFPlanSetWidget::onFindTriggered);

    // Job - one takeoff and one estimate of all files
    QWidget* jobPage = new QWidget(m_tabWidget);
    QVBoxLayout* jobLayout = new QVBoxLayout(jobPage);
    jobLayout->setContentsMargins(0, 2, 0, 0);
    QToolBar* jobToolBar = new QToolBar(jobPage);
    jobToolBar->setObjectName("planSetJobToolBar");
    jobToolBar->setToolButtonStyle(Qt::ToolButtonTextOnly);

    QToolButton* itemsButton = new QToolButton(jobToolBar);
    itemsButton->setText(tr("Items"));
    itemsButton->setPopupMode(QToolButton::InstantPopup);
    QMenu* itemsMenu = new QMenu(itemsButton);
    QAction* addItemsAction = itemsMenu->addAction(tr("Add Items of All Files"), this, [this]()
    {
        const int count = addSetItemsToJob();
        m_jobStatusLabel->setText(count > 0 ? tr("%n takeoff item(s) added to the job.", nullptr, count) : tr("All takeoff items of the files are in the job already."));
    });
    addItemsAction->setObjectName("actionPlanSetJobAddItems");
    addItemsAction->setToolTip(tr("The takeoff items used by the markups of all files become the items of the job, so all files are measured and priced by the same items"));
    QAction* updateItemsAction = itemsMenu->addAction(tr("Update Items from Library"), this, [this]()
    {
        const int count = updateJobItemsFromLibrary();
        m_jobStatusLabel->setText(count > 0 ? tr("%n item(s) of the job updated from the library.", nullptr, count) : tr("The items of the job are the same as in the library."));
    });
    updateItemsAction->setObjectName("actionPlanSetJobUpdateItems");
    QAction* removeItemAction = itemsMenu->addAction(tr("Remove from Job"), this, [this]()
    {
        const QString itemId = getSelectedJobItemId();
        if (itemId.isEmpty())
        {
            QMessageBox::information(this, tr("Remove from Job"), tr("Select a takeoff item of the job."));
            return;
        }

        const QString itemName = m_jobTree->currentItem()->text(0);
        const pdf::PDFPlanSetJob oldJob = getJob();
        removeJobItem(itemId);
        m_jobStatusLabel->setText(getJob() == oldJob ? tr("'%1' comes from the markups of the plans, the job has nothing to remove.").arg(itemName)
                                                     : tr("'%1' and its job values were removed from the job.").arg(itemName));
    });
    removeItemAction->setObjectName("actionPlanSetJobRemoveItem");
    removeItemAction->setToolTip(tr("The item of the job is removed, the markups of the files keep their own copy of the item"));
    itemsMenu->setToolTipsVisible(true);
    itemsButton->setMenu(itemsMenu);
    jobToolBar->addWidget(itemsButton);

    QAction* jobValuesAction = jobToolBar->addAction(tr("Job Values"), this, &PDFPlanSetWidget::onEditJobValuesTriggered);
    jobValuesAction->setObjectName("actionPlanSetJobValues");
    jobValuesAction->setToolTip(tr("Values of the properties of the selected item for the whole job (depth, labor factor...); own values of a markup still win"));
    QAction* worksheetAction = jobToolBar->addAction(tr("Job Details"), this, &PDFPlanSetWidget::onEditWorksheetTriggered);
    worksheetAction->setObjectName("actionPlanSetJobWorksheet");
    worksheetAction->setToolTip(tr("Everything special about this job, for all files of the set: extra lines, quantities and costs of the job, alternates, markups and the bid"));
    m_estimatingActions.push_back(worksheetAction);

    QToolButton* bidButton = new QToolButton(jobToolBar);
    bidButton->setText(tr("Bid"));
    bidButton->setPopupMode(QToolButton::InstantPopup);
    QMenu* bidMenu = new QMenu(bidButton);
    QAction* importAction = bidMenu->addAction(tr("Import Job Details of the Files"), this, [this]()
    {
        const int count = importFileWorksheets();
        m_jobStatusLabel->setText(count > 0 ? tr("Job details of %n file(s) merged into the job.", nullptr, count) : tr("No file of the set has job details."));
    });
    importAction->setObjectName("actionPlanSetJobImportWorksheets");
    importAction->setToolTip(tr("Extra lines, changes and alternates of the worksheets stored in the files are added to the worksheet of the job"));
    bidMenu->addSeparator();
    bidMenu->addAction(tr("Bid to Excel..."), this, &PDFPlanSetWidget::onExportBidXlsxTriggered)->setObjectName("actionPlanSetJobExportBid");
    bidMenu->addAction(tr("Proposal (PDF)..."), this, &PDFPlanSetWidget::onExportProposalTriggered)->setObjectName("actionPlanSetJobExportProposal");
    bidMenu->setToolTipsVisible(true);
    bidButton->setMenu(bidMenu);
    m_estimatingActions.push_back(jobToolBar->addWidget(bidButton));

    // The editor leaves the estimate to the estimator application
    m_openInEstimatorAction = jobToolBar->addAction(tr("Open in Estimator"), this, &PDFPlanSetWidget::openInEstimator);
    m_openInEstimatorAction->setObjectName("actionPlanSetOpenInEstimator");
    m_openInEstimatorAction->setToolTip(tr("Price the job of the set in PDF4QT Estimator: price library, estimate, estimate worksheet, bid, proposal and reports"));
    m_openInEstimatorAction->setVisible(false);
    jobLayout->addWidget(jobToolBar);

    m_jobStatusLabel = new QLabel(jobPage);
    m_jobStatusLabel->setObjectName("planSetJobStatusLabel");
    m_jobStatusLabel->setWordWrap(true);
    jobLayout->addWidget(m_jobStatusLabel);

    m_jobTree = PDFPlanSetWidgetHelper::createTree(jobPage, "planSetJobTree", { tr("Takeoff Item"), tr("Kind"), tr("Quantity"), tr("Files"), tr("Job Values") });
    m_jobTree->setRootIsDecorated(false);
    m_jobTree->setSelectionMode(QAbstractItemView::SingleSelection);
    jobLayout->addWidget(m_jobTree, 1);
    connect(m_jobTree, &QTreeWidget::itemActivated, this, &PDFPlanSetWidget::onEditJobValuesTriggered);

    m_estimateLabel = new QLabel(jobPage);
    m_estimateLabel->setObjectName("planSetEstimateLabel");
    m_estimateLabel->setWordWrap(true);
    jobLayout->addWidget(m_estimateLabel);
    m_tabWidget->addTab(jobPage, tr("Job"));

    for (QTreeWidget* tree : { m_sheetsTree, m_markupsTree, m_countsTree, m_findTree })
    {
        connect(tree, &QTreeWidget::itemActivated, this, &PDFPlanSetWidget::onItemActivated);
    }

    if (m_tabWindow)
    {
        connect(m_tabWindow, &PDFEditorTabWindow::documentChanged, this, &PDFPlanSetWidget::scheduleRefresh);
    }

    rebuildViews();
}

PDFPlanSetWidget::~PDFPlanSetWidget()
{
    // Workers post their results to this object, so they must end first
    m_findCancelled->store(true);
    m_titleBlockCancel->cancel();
    m_findFuture.waitForFinished();
    m_refreshFuture.waitForFinished();
    for (QFuture<void>& future : m_titleBlockFutures)
    {
        future.waitForFinished();
    }
}

void PDFPlanSetWidget::setPlanSet(const pdf::PDFPlanSet& planSet, bool isSaved)
{
    stopFind();
    m_planSet = planSet;
    m_savedPlanSet = isSaved ? planSet : pdf::PDFPlanSet();
    m_setFileModified = planSet.getFileName().isEmpty() ? QDateTime() : QFileInfo(planSet.getFileName()).lastModified();
    m_findResults.clear();
    m_findStatusLabel->clear();
    m_isNewJob = !isSaved;
    clearUndo();
    setModified(!isSaved);
    Q_EMIT titleChanged();
    refresh();
}

void PDFPlanSetWidget::restorePlanSet(const pdf::PDFPlanSet& planSet, const pdf::PDFPlanSet& savedPlanSet)
{
    stopFind();
    m_planSet = planSet;
    m_savedPlanSet = savedPlanSet;
    m_setFileModified = QDateTime();
    m_findResults.clear();
    m_findStatusLabel->clear();
    m_isNewJob = false;
    clearUndo();
    setModified(true);
    if (!mergeSavedChanges())
    {
        Q_EMIT titleChanged();
        refresh();
    }
}

bool PDFPlanSetWidget::hasUnsavedWork() const
{
    const bool hasContent = !m_planSet.isEmpty() || m_planSet.getJob() != pdf::PDFPlanSetJob();
    return hasContent && (m_modified || (m_worksheetDialog && m_worksheetDialog->isModified()));
}

bool PDFPlanSetWidget::hasUnsavedChangesOfUser() const
{
    const bool isUntouched = m_isNewJob && m_undoSteps.empty() && !(m_worksheetDialog && m_worksheetDialog->isModified());
    return hasUnsavedWork() && !isUntouched;
}

pdf::PDFPlanSet PDFPlanSetWidget::getPlanSetWithOpenJobDetails() const
{
    pdf::PDFPlanSet planSet = m_planSet;
    if (m_worksheetDialog && m_worksheetDialog->isModified())
    {
        pdf::PDFPlanSetJob job = planSet.getJob();
        job.worksheet = pdf::PDFEstimateWorksheet::merge(m_worksheetDialogBase, m_worksheetDialog->getWorksheet(), job.worksheet);
        planSet.setJob(job);
    }
    return planSet;
}

bool PDFPlanSetWidget::openPlanSet(const QString& fileName)
{
    QString errorMessage;
    std::optional<pdf::PDFPlanSet> planSet = pdf::PDFPlanSet::load(fileName, &errorMessage);
    if (!planSet)
    {
        QMessageBox::critical(this, tr("Open Plan Set"), errorMessage);
        return false;
    }

    setPlanSet(*planSet);
    return true;
}

bool PDFPlanSetWidget::savePlanSet(const QString& fileName, QString* errorMessage)
{
    // The other program (the editor or the estimator) could have saved the set after it was
    // read here - its changes are kept. Another job, which is overwritten, is not merged.
    const bool isSameSet = !m_planSet.getFileName().isEmpty() && pdf::PDFPlanSet::isSameFile(m_planSet.getFileName(), fileName);
    if (isSameSet && QFileInfo::exists(fileName))
    {
        // The file could have been written by a newer version or damaged by a synchronization. It is
        // not overwritten, because the changes saved in it can't be merged.
        QString loadErrorMessage;
        if (!pdf::PDFPlanSet::load(fileName, &loadErrorMessage))
        {
            if (errorMessage)
            {
                *errorMessage = tr("The file was changed since it was opened and it can't be read now, so it is not overwritten. Save under another name to keep your changes.\n\n%1").arg(loadErrorMessage);
            }
            return false;
        }
    }
    const bool isMerged = isSameSet && mergeSavedChanges();
    if (!isSameSet && !m_estimatingEnabled && QFileInfo::exists(fileName))
    {
        // A set of the same plans is replaced by a new one made in the editor, the estimate
        // worksheet of the job stays
        const std::optional<pdf::PDFPlanSet> replacedPlanSet = pdf::PDFPlanSet::load(fileName, nullptr);
        pdf::PDFPlanSetJob job = m_planSet.getJob();
        if (replacedPlanSet && job.worksheet.isEmpty() &&
            std::any_of(m_planSet.getFiles().cbegin(), m_planSet.getFiles().cend(), [&replacedPlanSet](const pdf::PDFPlanSetFile& file) { return replacedPlanSet->indexOf(file.fileName) >= 0; }))
        {
            job.worksheet = replacedPlanSet->getJob().worksheet;
            m_planSet.setJob(job);
        }
    }

    if (!m_planSet.save(fileName, errorMessage))
    {
        return false;
    }

    m_savedPlanSet = m_planSet;
    m_setFileModified = QFileInfo(m_planSet.getFileName()).lastModified();
    setModified(false);
    Q_EMIT titleChanged();
    if (!isMerged)
    {
        updateStatus();
    }

    return true;
}

bool PDFPlanSetWidget::mergeSavedChanges()
{
    if (m_planSet.getFileName().isEmpty() || !QFileInfo::exists(m_planSet.getFileName()))
    {
        return false;
    }

    m_setFileModified = QFileInfo(m_planSet.getFileName()).lastModified();
    const std::optional<pdf::PDFPlanSet> otherPlanSet = pdf::PDFPlanSet::load(m_planSet.getFileName(), nullptr);
    if (!otherPlanSet)
    {
        return false;
    }

    pdf::PDFPlanSet planSet = pdf::PDFPlanSet::merge(m_savedPlanSet, m_planSet, *otherPlanSet);
    m_savedPlanSet = *otherPlanSet;
    if (planSet == m_planSet)
    {
        return false;
    }

    m_planSet = std::move(planSet);
    Q_EMIT titleChanged();
    refresh();
    return true;
}

QStringList PDFPlanSetWidget::getUnreadFiles() const
{
    QStringList files;
    for (size_t i = 0; i < m_planSet.getFileCount(); ++i)
    {
        const QString name = pdf::PDFPlanSet::getFileDisplayName(m_planSet.getFiles()[i]);
        const pdf::PDFPlanSetFileContent* content = i < m_contents.size() ? &m_contents[i] : nullptr;
        if (!content || !content->isValid())
        {
            const QString reason = content ? content->errorMessage : tr("Reading the file...");
            files << tr("%1 (%2)").arg(name, reason);
        }
        else if (m_refreshResult && !content->fromOpenDocument && !content->lastModified.isValid())
        {
            // The file was saved by the editor, the old takeoff is shown meanwhile
            files << tr("%1 (%2)").arg(name, tr("Reading the file..."));
        }
        else if (isFileChangedOnDisk(m_planSet.getFiles()[i].fileName, *content))
        {
            // Saved a moment ago, the old takeoff must not get into a quote
            files << tr("%1 (%2)").arg(name, tr("changed on the disk, it is not read again yet"));
        }
    }
    return files;
}

bool PDFPlanSetWidget::isFileChangedOnDisk(const QString& fileName, const pdf::PDFPlanSetFileContent& content)
{
    // Content of a tab is newer than the file. A valid content without the time belongs to
    // a file, which is being read.
    if (content.fromOpenDocument || (content.isValid() && !content.lastModified.isValid()))
    {
        return false;
    }
    return QFileInfo(fileName).lastModified() != content.lastModified;
}

bool PDFPlanSetWidget::hasFilesChangedOnDisk() const
{
    if (!m_planSet.getFileName().isEmpty() && QFileInfo::exists(m_planSet.getFileName()) &&
        QFileInfo(m_planSet.getFileName()).lastModified() != m_setFileModified)
    {
        return true;
    }

    if (isRefreshing())
    {
        // The files are checked, when they are read
        return false;
    }

    for (size_t i = 0; i < m_contents.size() && i < m_contentFileNames.size(); ++i)
    {
        if (isFileChangedOnDisk(m_contentFileNames[i], m_contents[i]))
        {
            return true;
        }
    }
    return false;
}

QString PDFPlanSetWidget::completeSetFileName(QWidget* parent, const QString& title, const QString& fileName)
{
    const QString completeFileName = pdf::PDFPlanSet::getFileNameWithSuffix(fileName);
    if (completeFileName != fileName && QFileInfo::exists(completeFileName) &&
        QMessageBox::question(parent, title, tr("The file '%1' already exists. Do you want to replace it?").arg(QFileInfo(completeFileName).fileName()),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
    {
        return QString();
    }
    return completeFileName;
}

int PDFPlanSetWidget::addFiles(const QStringList& fileNames)
{
    const pdf::PDFPlanSet before = m_planSet;
    int count = 0;
    for (const QString& fileName : fileNames)
    {
        if (m_planSet.addFile(fileName))
        {
            ++count;
        }
    }

    if (count > 0)
    {
        addUndoStep(tr("Add Files"), before);
        setModified(true);
        refresh();
    }
    return count;
}

int PDFPlanSetWidget::addFolder(const QString& directory)
{
    const pdf::PDFPlanSet before = m_planSet;
    const int count = m_planSet.addFolder(directory, true);
    if (count > 0)
    {
        addUndoStep(tr("Add Folder"), before);
        setModified(true);
        refresh();
    }
    return count;
}

bool PDFPlanSetWidget::askToSaveChanges()
{
    if (!m_modified || m_planSet.isEmpty())
    {
        return true;
    }

    const QMessageBox::StandardButton button = QMessageBox::question(this, tr("Plan Set"),
                                                                     tr("The plan set '%1' has been changed. Do you want to save it?").arg(m_planSet.getDisplayName()),
                                                                     QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    switch (button)
    {
        case QMessageBox::Save:
            return onSaveSetTriggered(false);

        case QMessageBox::Discard:
            return true;

        default:
            return false;
    }
}

void PDFPlanSetWidget::refresh()
{
    m_refreshTimer->stop();

    if (m_refreshResult)
    {
        // Files are being read, they are read once more, when it is done. Contents of an
        // earlier job never belong to the current one.
        m_refreshAgain = true;
        alignContents();
        return;
    }

    // Old contents by the file name, unchanged files are not read again
    std::map<QString, pdf::PDFPlanSetFileContent> oldContents;
    for (size_t i = 0; i < m_contents.size() && i < m_contentFileNames.size(); ++i)
    {
        oldContents[m_contentFileNames[i]] = std::move(m_contents[i]);
    }

    const pdf::PDFPlanSetFiles& files = m_planSet.getFiles();
    pdf::PDFPlanSetFileContents contents(files.size());
    std::vector<QString> fileNames;
    std::vector<QString> filesToRead;

    for (size_t i = 0; i < files.size(); ++i)
    {
        const QString& fileName = files[i].fileName;
        fileNames.push_back(fileName);

        if (pdf::PDFDocument* document = getOpenDocument(fileName))
        {
            // Text of the pages is not read on each change of the document, sheet names
            // found in the title blocks, when the file was read, are kept
            contents[i] = pdf::PDFPlanSetIndex::readContent(document, false);
            contents[i].fromOpenDocument = true;

            auto it = oldContents.find(fileName);
            if (it != oldContents.cend() && it->second.isValid() && it->second.pageCount == contents[i].pageCount)
            {
                // Title blocks of the file are still read, their names come later
                contents[i].drawingKey = it->second.drawingKey;
                contents[i].titleBlockNamesPending = it->second.titleBlockNamesPending;

                QStringList& sheetNames = contents[i].sheetNames;
                for (int pageIndex = 0; pageIndex < sheetNames.size() && pageIndex < it->second.sheetNames.size(); ++pageIndex)
                {
                    if (pdf::PDFPlanSetIndex::getSheetKey(sheetNames[pageIndex]).isEmpty())
                    {
                        sheetNames[pageIndex] = it->second.sheetNames[pageIndex];
                    }
                }
            }
            continue;
        }

        auto it = oldContents.find(fileName);
        const QFileInfo fileInfo(fileName);
        if (it != oldContents.cend() && !it->second.fromOpenDocument && it->second.isValid() &&
            it->second.lastModified.isValid() && it->second.lastModified == fileInfo.lastModified())
        {
            contents[i] = std::move(it->second);
            continue;
        }

        if (it != oldContents.cend() && it->second.isValid())
        {
            // Old content is shown, until the file is read
            contents[i] = std::move(it->second);
            contents[i].fromOpenDocument = false;
            contents[i].lastModified = QDateTime();
        }
        else
        {
            contents[i].errorMessage = tr("Reading the file...");
        }
        filesToRead.push_back(fileName);
    }

    m_contents = std::move(contents);
    m_contentFileNames = std::move(fileNames);
    if (filesToRead.empty())
    {
        rebuildViews();
        return;
    }

    // The views know, that the files are being read
    std::shared_ptr<RefreshResult> result = std::make_shared<RefreshResult>();
    m_refreshResult = result;
    rebuildViews();
    updateStatus();

    // The takeoff of the files is shown as soon as they are read. Sheet numbers of the title
    // blocks (text of all pages, slow for large plans) are taken from the cache or read later.
    std::shared_ptr<const pdf::PDFPlanSetSheetNameCache> sheetNameCache = getSheetNameCache();
    m_refreshFuture = QtConcurrent::run([this, result, filesToRead, sheetNameCache]()
    {
        std::vector<std::pair<QString, pdf::PDFPlanSetFileContent>> contents(filesToRead.size());
        auto readFile = [&](size_t index)
        {
            contents[index] = std::make_pair(filesToRead[index], pdf::PDFPlanSetIndex::readFileQuickly(filesToRead[index], sheetNameCache.get(), nullptr));
        };

        // Files are read in parallel, pages of each file are processed one by one
        pdf::PDFIntegerRange<size_t> range(0, filesToRead.size());
        pdf::PDFExecutionPolicy::execute(pdf::PDFExecutionPolicy::Scope::Unknown, range.begin(), range.end(), readFile);

        result->contents = std::move(contents);
        QMetaObject::invokeMethod(this, &PDFPlanSetWidget::onRefreshFinished, Qt::QueuedConnection);
    });
}

void PDFPlanSetWidget::alignContents()
{
    std::vector<QString> fileNames;
    for (const pdf::PDFPlanSetFile& file : m_planSet.getFiles())
    {
        fileNames.push_back(file.fileName);
    }
    if (fileNames == m_contentFileNames)
    {
        return;
    }

    std::map<QString, pdf::PDFPlanSetFileContent> oldContents;
    for (size_t i = 0; i < m_contents.size() && i < m_contentFileNames.size(); ++i)
    {
        oldContents[m_contentFileNames[i]] = std::move(m_contents[i]);
    }

    m_contents = pdf::PDFPlanSetFileContents(fileNames.size());
    for (size_t i = 0; i < fileNames.size(); ++i)
    {
        auto it = oldContents.find(fileNames[i]);
        if (it != oldContents.cend())
        {
            m_contents[i] = std::move(it->second);
        }
        else
        {
            m_contents[i].errorMessage = tr("Reading the file...");
        }
    }
    m_contentFileNames = std::move(fileNames);
    rebuildViews();
}

void PDFPlanSetWidget::onRefreshFinished()
{
    std::shared_ptr<RefreshResult> result = std::move(m_refreshResult);
    m_refreshResult.reset();

    std::vector<std::pair<QByteArray, QString>> titleBlockFiles;
    if (result)
    {
        for (auto& [fileName, content] : result->contents)
        {
            for (size_t i = 0; i < m_contentFileNames.size() && i < m_contents.size(); ++i)
            {
                // Content of an open tab is newer than the file
                if (m_contentFileNames[i] == fileName && !m_contents[i].fromOpenDocument)
                {
                    m_contents[i] = content;
                }
            }

            if (content.titleBlockNamesPending && !m_titleBlockFileNames.count(content.drawingKey))
            {
                m_titleBlockFileNames[content.drawingKey] = fileName;
                titleBlockFiles.emplace_back(content.drawingKey, fileName);
            }
        }
    }

    if (!titleBlockFiles.empty())
    {
        startReadingTitleBlocks(std::move(titleBlockFiles));
    }

    if (m_refreshAgain)
    {
        // Views are rebuilt by the next reading
        m_refreshAgain = false;
        refresh();
        return;
    }

    rebuildViews();
}

std::shared_ptr<const pdf::PDFPlanSetSheetNameCache> PDFPlanSetWidget::getSheetNameCache()
{
    if (!m_sheetNameCache)
    {
        std::shared_ptr<pdf::PDFPlanSetSheetNameCache> cache = std::make_shared<pdf::PDFPlanSetSheetNameCache>();
        cache->load(pdf::PDFPlanSetSheetNameCache::getDefaultFileName());
        m_sheetNameCache = std::move(cache);
    }
    return m_sheetNameCache;
}

void PDFPlanSetWidget::startReadingTitleBlocks(std::vector<std::pair<QByteArray, QString>> files)
{
    // Finished workers are removed
    m_titleBlockFutures.erase(std::remove_if(m_titleBlockFutures.begin(), m_titleBlockFutures.end(), [](const QFuture<void>& future) { return future.isFinished(); }), m_titleBlockFutures.end());

    // Files are read once more, one by one, so only one large document is held in the memory
    std::shared_ptr<pdf::PDFBatchCancelToken> cancel = m_titleBlockCancel;
    m_titleBlockFutures.push_back(QtConcurrent::run([this, cancel, files]()
    {
        for (const auto& [key, fileName] : files)
        {
            QByteArray readKey;
            QStringList titleBlockNames;

            if (!cancel->isOperationCancelled())
            {
                if (pdf::PDFDocumentPointer document = pdf::PDFPlanSetIndex::readDocument(fileName, nullptr))
                {
                    readKey = pdf::PDFPlanSetIndex::getDrawingKey(document.data(), pdf::PDFMarkupsList::getSheetNames(document.data()));
                    titleBlockNames = pdf::PDFPlanSetIndex::findTitleBlockNames(document.data(), cancel.get());
                }
            }

            if (cancel->isOperationCancelled())
            {
                return;
            }

            QMetaObject::invokeMethod(this, [this, key, readKey, titleBlockNames]() { onTitleBlockNamesFound(key, readKey, titleBlockNames); }, Qt::QueuedConnection);
        }
    }));
}

void PDFPlanSetWidget::onTitleBlockNamesFound(QByteArray key, QByteArray readKey, QStringList titleBlockNames)
{
    m_titleBlockFileNames.erase(key);

    if (!readKey.isEmpty())
    {
        // Names are remembered for the next reading of the file, also by the other
        // programs (the cache file is read again, the other program may have written it)
        std::shared_ptr<pdf::PDFPlanSetSheetNameCache> cache = std::make_shared<pdf::PDFPlanSetSheetNameCache>();
        const QString cacheFileName = pdf::PDFPlanSetSheetNameCache::getDefaultFileName();
        cache->load(cacheFileName);
        cache->insert(readKey, titleBlockNames);
        cache->save(cacheFileName);
        m_sheetNameCache = std::move(cache);
    }

    for (pdf::PDFPlanSetFileContent& content : m_contents)
    {
        if (content.titleBlockNamesPending && (content.drawingKey == key || content.drawingKey == readKey))
        {
            // The file may have been changed meanwhile (then it is read again, when the change is noticed)
            if (content.drawingKey == readKey)
            {
                pdf::PDFPlanSetIndex::applyTitleBlockNames(content, titleBlockNames);
            }
            content.titleBlockNamesPending = false;
        }
    }

    rebuildViews();
}

void PDFPlanSetWidget::waitForBackgroundWork()
{
    QElapsedTimer timer;
    timer.start();
    while ((m_refreshResult || m_refreshAgain || m_refreshTimer->isActive() || isReadingTitleBlocks() || isFinding() || m_findFilesDone < m_findFileCount) && timer.elapsed() < 600000)
    {
        if (m_refreshTimer->isActive() && !m_refreshResult)
        {
            refresh();
        }
        QApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    QApplication::processEvents();
}

void PDFPlanSetWidget::scheduleRefresh()
{
    if (!m_planSet.isEmpty())
    {
        m_refreshTimer->start();
    }
}

void PDFPlanSetWidget::setModified(bool modified)
{
    if (m_modified != modified)
    {
        m_modified = modified;
        Q_EMIT titleChanged();
    }
}

void PDFPlanSetWidget::addUndoStep(const QString& text, const pdf::PDFPlanSet& before)
{
    m_undoSteps.resize(m_undoIndex);
    m_undoSteps.push_back(UndoStep{ text, before, m_planSet });
    if (m_undoSteps.size() > MAX_UNDO_STEPS)
    {
        m_undoSteps.erase(m_undoSteps.begin());
    }
    m_undoIndex = m_undoSteps.size();
    Q_EMIT undoChanged();
}

void PDFPlanSetWidget::clearUndo()
{
    m_undoSteps.clear();
    m_undoIndex = 0;
    Q_EMIT undoChanged();
}

void PDFPlanSetWidget::undo()
{
    if (canUndo())
    {
        const UndoStep step = m_undoSteps[--m_undoIndex];
        applyUndoStep(step.after, step.before);
    }
}

void PDFPlanSetWidget::redo()
{
    if (canRedo())
    {
        const UndoStep step = m_undoSteps[m_undoIndex++];
        applyUndoStep(step.before, step.after);
    }
}

void PDFPlanSetWidget::applyUndoStep(const pdf::PDFPlanSet& from, const pdf::PDFPlanSet& to)
{
    // The set could have been changed by the other program or saved under another name after
    // the step, so only the difference of the step is taken back
    const pdf::PDFPlanSetFiles oldFiles = m_planSet.getFiles();
    m_planSet = m_planSet == from ? to : pdf::PDFPlanSet::merge(from, m_planSet, to);

    setModified(!(m_planSet == m_savedPlanSet));
    Q_EMIT titleChanged();
    Q_EMIT undoChanged();

    if (m_planSet.getFiles() == oldFiles)
    {
        rebuildViews();
    }
    else
    {
        refresh();
    }
}

pdf::PDFDocument* PDFPlanSetWidget::getOpenDocument(const QString& fileName) const
{
    if (PDFEditorMainWindow* editor = m_tabWindow ? m_tabWindow->findEditorOfFile(fileName) : nullptr)
    {
        return editor->getProgramController()->getDocument();
    }

    return nullptr;
}

void PDFPlanSetWidget::rebuildViews()
{
    m_sheets = pdf::PDFPlanSetIndex::createSheets(m_planSet, m_contents);
    m_markups = pdf::PDFPlanSetIndex::collectMarkups(m_sheets, m_contents, &m_markupFileIndices);

    // Items and job values of the job win over the copies of the items in the markups
    m_planSet.getJob().apply(m_markups);

    rebuildSheets();
    rebuildMarkups();
    rebuildCounts();
    rebuildTakeoff();
    rebuildFindResults();
    rebuildJob();
    updateStatus();

    Q_EMIT contentChanged();
}

void PDFPlanSetWidget::rebuildSheets()
{
    // Expanded state of the files is kept
    std::map<QString, bool> expanded;
    for (int i = 0; i < m_sheetsTree->topLevelItemCount(); ++i)
    {
        QTreeWidgetItem* item = m_sheetsTree->topLevelItem(i);
        expanded[item->toolTip(0)] = item->isExpanded();
    }
    const PDFPlanSetWidgetHelper::TreeState treeState = PDFPlanSetWidgetHelper::getTreeState(m_sheetsTree);

    std::map<std::pair<int, pdf::PDFInteger>, int> markupCounts;
    for (size_t i = 0; i < m_markups.size() && i < m_markupFileIndices.size(); ++i)
    {
        ++markupCounts[std::make_pair(m_markupFileIndices[i], m_markups[i].pageIndex)];
    }

    m_sheetsTree->clear();

    const pdf::PDFPlanSetFiles& files = m_planSet.getFiles();
    std::vector<QTreeWidgetItem*> fileItems;
    for (size_t fileIndex = 0; fileIndex < files.size(); ++fileIndex)
    {
        const pdf::PDFPlanSetFile& file = files[fileIndex];
        QTreeWidgetItem* fileItem = new QTreeWidgetItem(m_sheetsTree);
        fileItem->setText(0, pdf::PDFPlanSet::getFileDisplayName(file));
        fileItem->setToolTip(0, QDir::toNativeSeparators(file.fileName));
        QFont font = fileItem->font(0);
        font.setBold(true);
        fileItem->setFont(0, font);
        PDFPlanSetWidgetHelper::setTarget(fileItem, int(fileIndex), 0);

        if (fileIndex < m_contents.size())
        {
            const pdf::PDFPlanSetFileContent& content = m_contents[fileIndex];
            if (!content.isValid())
            {
                fileItem->setText(1, content.errorMessage);
                fileItem->setToolTip(1, content.errorMessage);
            }
            else if (content.fromOpenDocument)
            {
                fileItem->setText(1, tr("open in a tab"));
            }
        }

        auto it = expanded.find(fileItem->toolTip(0));
        fileItem->setExpanded(it != expanded.cend() ? it->second : true);
        fileItems.push_back(fileItem);
    }

    for (const pdf::PDFPlanSetSheet& sheet : m_sheets)
    {
        if (sheet.fileIndex < 0 || sheet.fileIndex >= int(fileItems.size()))
        {
            continue;
        }

        QTreeWidgetItem* sheetItem = new QTreeWidgetItem(fileItems[sheet.fileIndex]);
        sheetItem->setText(0, sheet.sheetName);
        auto it = markupCounts.find(std::make_pair(sheet.fileIndex, sheet.pageIndex));
        if (it != markupCounts.cend())
        {
            sheetItem->setText(1, QString::number(it->second));
        }

        QString toolTip = tr("Page %1 of %2").arg(sheet.pageIndex + 1).arg(fileItems[sheet.fileIndex]->text(0));
        if (sheet.duplicateKey)
        {
            toolTip += QChar('\n') + tr("The sheet number is used by more sheets of the set.");
            sheetItem->setForeground(0, QColor(Qt::darkRed));
        }
        sheetItem->setToolTip(0, toolTip);
        PDFPlanSetWidgetHelper::setTarget(sheetItem, sheet.fileIndex, sheet.pageIndex);
    }

    m_sheetsTree->resizeColumnToContents(0);
    PDFPlanSetWidgetHelper::setTreeState(m_sheetsTree, treeState);
}

void PDFPlanSetWidget::rebuildMarkups()
{
    const QString filter = m_markupsFilter->text().trimmed();
    const std::array<pdf::PDFMarkupsList::Column, 7> columns = { pdf::PDFMarkupsList::ColumnSheet,
                                                                 pdf::PDFMarkupsList::ColumnKind,
                                                                 pdf::PDFMarkupsList::ColumnSubject,
                                                                 pdf::PDFMarkupsList::ColumnMeasurement,
                                                                 pdf::PDFMarkupsList::ColumnStatus,
                                                                 pdf::PDFMarkupsList::ColumnAuthor,
                                                                 pdf::PDFMarkupsList::ColumnContents };

    const PDFPlanSetWidgetHelper::TreeState treeState = PDFPlanSetWidgetHelper::getTreeState(m_markupsTree);
    m_markupsTree->setSortingEnabled(false);
    m_markupsTree->clear();

    QList<QTreeWidgetItem*> items;
    for (size_t i = 0; i < m_markups.size(); ++i)
    {
        const pdf::PDFMarkupsListItem& markup = m_markups[i];
        QStringList texts;
        for (pdf::PDFMarkupsList::Column column : columns)
        {
            texts << pdf::PDFMarkupsList::getCellText(markup, column).simplified();
        }

        if (!filter.isEmpty() && !texts.join(QChar('\t')).contains(filter, Qt::CaseInsensitive))
        {
            continue;
        }

        QTreeWidgetItem* item = new QTreeWidgetItem(texts);
        const int fileIndex = i < m_markupFileIndices.size() ? m_markupFileIndices[i] : -1;
        PDFPlanSetWidgetHelper::setTarget(item, fileIndex, markup.pageIndex, markup.rectangle, markup.annotation);
        items << item;
    }

    m_markupsTree->addTopLevelItems(items);
    m_markupsTree->setSortingEnabled(true);
    PDFPlanSetWidgetHelper::setTreeState(m_markupsTree, treeState);
}

void PDFPlanSetWidget::rebuildCounts()
{
    struct TypeCount
    {
        int total = 0;
        std::map<int, int> sheetCounts;     ///< Index of the sheet -> count
    };

    std::map<QString, TypeCount> counts;
    for (size_t i = 0; i < m_markups.size(); ++i)
    {
        const pdf::PDFMarkupsListItem& markup = m_markups[i];
        if (markup.kind != pdf::PDFMarkupKind::Count)
        {
            continue;
        }

        TypeCount& typeCount = counts[markup.getLabel()];
        ++typeCount.total;

        const int fileIndex = i < m_markupFileIndices.size() ? m_markupFileIndices[i] : -1;
        ++typeCount.sheetCounts[pdf::PDFPlanSetIndex::findSheet(m_sheets, fileIndex, markup.pageIndex)];
    }

    std::vector<QString> types;
    for (const auto& item : counts)
    {
        types.push_back(item.first);
    }
    std::sort(types.begin(), types.end(), &pdf::PDFStringUtils::isNaturallyLess);

    const PDFPlanSetWidgetHelper::TreeState treeState = PDFPlanSetWidgetHelper::getTreeState(m_countsTree);
    m_countsTree->clear();
    int total = 0;
    for (const QString& type : types)
    {
        const TypeCount& typeCount = counts[type];
        total += typeCount.total;

        QTreeWidgetItem* typeItem = new QTreeWidgetItem(m_countsTree, { type, QString::number(typeCount.total) });
        QFont font = typeItem->font(0);
        font.setBold(true);
        typeItem->setFont(0, font);
        typeItem->setFont(1, font);

        for (const auto& [sheetIndex, count] : typeCount.sheetCounts)
        {
            const bool validSheet = sheetIndex >= 0 && sheetIndex < int(m_sheets.size());
            QTreeWidgetItem* sheetItem = new QTreeWidgetItem(typeItem, { validSheet ? m_sheets[sheetIndex].name : tr("Unknown sheet"), QString::number(count) });
            if (validSheet)
            {
                PDFPlanSetWidgetHelper::setTarget(sheetItem, m_sheets[sheetIndex].fileIndex, m_sheets[sheetIndex].pageIndex);
            }
        }
    }

    if (!types.empty())
    {
        QTreeWidgetItem* totalItem = new QTreeWidgetItem(m_countsTree, { m_tabWindow ? tr("Total of the set") : tr("Total of the job"), QString::number(total) });
        QFont font = totalItem->font(0);
        font.setBold(true);
        totalItem->setFont(0, font);
        totalItem->setFont(1, font);
    }

    m_countsTree->resizeColumnToContents(0);
    PDFPlanSetWidgetHelper::setTreeState(m_countsTree, treeState);
}

void PDFPlanSetWidget::rebuildTakeoff()
{
    const std::vector<QStringList> table = pdf::PDFMarkupsList::createSummaryTable(pdf::PDFMarkupsList::summarize(m_markups, false));

    m_takeoffTree->clear();
    if (table.empty())
    {
        return;
    }

    m_takeoffTree->setColumnCount(int(table.front().size()));
    m_takeoffTree->setHeaderLabels(table.front());
    for (size_t i = 1; i < table.size(); ++i)
    {
        new QTreeWidgetItem(m_takeoffTree, table[i]);
    }

    for (int i = 0; i < m_takeoffTree->columnCount(); ++i)
    {
        m_takeoffTree->resizeColumnToContents(i);
    }
}

void PDFPlanSetWidget::rebuildFindResults()
{
    const PDFPlanSetWidgetHelper::TreeState treeState = PDFPlanSetWidgetHelper::getTreeState(m_findTree);
    m_findTree->clear();

    QList<QTreeWidgetItem*> items;
    for (const pdf::PDFPlanSetFindResult& result : m_findResults)
    {
        const int sheetIndex = pdf::PDFPlanSetIndex::findSheet(m_sheets, result.fileIndex, result.pageIndex);
        QString sheetName;
        if (sheetIndex >= 0)
        {
            sheetName = m_sheets[sheetIndex].name;
        }
        else if (const pdf::PDFPlanSetFile* file = m_planSet.getFile(result.fileIndex))
        {
            sheetName = tr("%1, page %2").arg(pdf::PDFPlanSet::getFileDisplayName(*file)).arg(result.pageIndex + 1);
        }

        QTreeWidgetItem* item = new QTreeWidgetItem({ sheetName, result.context.simplified() });
        item->setToolTip(1, result.context);
        PDFPlanSetWidgetHelper::setTarget(item, result.fileIndex, result.pageIndex, result.rectangle);
        items << item;
    }

    m_findTree->addTopLevelItems(items);
    PDFPlanSetWidgetHelper::setTreeState(m_findTree, treeState);
}

void PDFPlanSetWidget::updateStatus()
{
    QString title = m_planSet.getDisplayName();
    if (m_modified)
    {
        title += QStringLiteral(" *");
    }
    m_titleLabel->setText(title);
    m_titleLabel->setToolTip(QDir::toNativeSeparators(m_planSet.getFileName()));

    int countCount = 0;
    for (const pdf::PDFMarkupsListItem& item : m_markups)
    {
        if (item.kind == pdf::PDFMarkupKind::Count)
        {
            ++countCount;
        }
    }

    QString status;
    if (m_planSet.isEmpty())
    {
        status = m_tabWindow ? tr("Add PDF files or a folder of PDF files. All files of the set have one sheet list, one markups list, one count and one takeoff.")
                             : tr("Add the PDF plans of the job or a folder of them. All plans of the job have one sheet list, one markups list, one count and one takeoff.");
    }
    else
    {
        status = tr("%1, %2, %3, %4.").arg(tr("%n file(s)", nullptr, int(m_planSet.getFileCount())),
                                           tr("%n sheet(s)", nullptr, int(m_sheets.size())),
                                           tr("%n markup(s)", nullptr, int(m_markups.size())),
                                           tr("%n counted fixture(s)", nullptr, countCount));
        if (m_refreshResult)
        {
            status += QChar(' ') + tr("Reading the files...");
        }
        else if (isReadingTitleBlocks())
        {
            status += QChar(' ') + tr("Reading the sheet numbers of the title blocks...");
        }
    }
    m_statusLabel->setText(status);

    m_saveAction->setEnabled(!m_planSet.isEmpty() || !m_planSet.getFileName().isEmpty());
    m_removeAction->setEnabled(!m_planSet.isEmpty());
    for (QAction* action : m_estimatingActions)
    {
        action->setEnabled(!m_planSet.isEmpty());
    }
}

void PDFPlanSetWidget::onNewSetTriggered()
{
    if (!askToSaveChanges())
    {
        return;
    }

    setPlanSet(pdf::PDFPlanSet());
}

void PDFPlanSetWidget::onOpenSetTriggered()
{
    if (!askToSaveChanges())
    {
        return;
    }

    const QString fileName = QFileDialog::getOpenFileName(this, tr("Open Plan Set"), QFileInfo(m_planSet.getFileName()).absolutePath(),
                                                          tr("Plan sets (*.%1)").arg(pdf::PDFPlanSet::getFileSuffix()));
    if (!fileName.isEmpty())
    {
        openPlanSet(fileName);
    }
}

bool PDFPlanSetWidget::onSaveSetTriggered(bool saveAs)
{
    QString fileName = m_planSet.getFileName();
    if (saveAs || fileName.isEmpty())
    {
        QString defaultFileName = fileName;
        if (defaultFileName.isEmpty() && !m_planSet.isEmpty())
        {
            const QFileInfo firstFile(m_planSet.getFiles().front().fileName);
            defaultFileName = firstFile.dir().filePath(m_planSet.getDisplayName() + QStringLiteral(".") + pdf::PDFPlanSet::getFileSuffix());
        }

        fileName = QFileDialog::getSaveFileName(this, tr("Save Plan Set"), defaultFileName, tr("Plan sets (*.%1)").arg(pdf::PDFPlanSet::getFileSuffix()));
        fileName = completeSetFileName(this, tr("Save Plan Set"), fileName);
        if (fileName.isEmpty())
        {
            return false;
        }
    }

    QString errorMessage;
    if (!savePlanSet(fileName, &errorMessage))
    {
        QMessageBox::critical(this, tr("Save Plan Set"), errorMessage);
        return false;
    }

    return true;
}

void PDFPlanSetWidget::onAddFilesTriggered()
{
    QString directory;
    if (!m_planSet.isEmpty())
    {
        directory = QFileInfo(m_planSet.getFiles().back().fileName).absolutePath();
    }

    const QStringList fileNames = QFileDialog::getOpenFileNames(this, m_tabWindow ? tr("Add Files to the Plan Set") : tr("Add Plans to the Job"), directory, tr("PDF files (*.pdf)"));
    addFiles(fileNames);
}

void PDFPlanSetWidget::onAddFolderTriggered()
{
    QString directory;
    if (!m_planSet.isEmpty())
    {
        directory = QFileInfo(m_planSet.getFiles().back().fileName).absolutePath();
    }

    const QString title = m_tabWindow ? tr("Add Folder to the Plan Set") : tr("Add Folder to the Job");
    directory = QFileDialog::getExistingDirectory(this, title, directory);
    if (!directory.isEmpty() && addFolder(directory) == 0)
    {
        QMessageBox::information(this, title, tr("No new PDF files were found in the folder."));
    }
}

void PDFPlanSetWidget::onRemoveFileTriggered()
{
    const QString removeTitle = m_tabWindow ? tr("Remove from the Plan Set") : tr("Remove from the Job");
    std::vector<int> fileIndices;
    for (QTreeWidgetItem* item : m_sheetsTree->selectedItems())
    {
        // A file is selected, or a sheet of the file
        QTreeWidgetItem* fileItem = item->parent() ? item->parent() : item;
        const int fileIndex = fileItem->data(0, PDFPlanSetWidgetHelper::FileIndexRole).toInt();
        if (std::find(fileIndices.cbegin(), fileIndices.cend(), fileIndex) == fileIndices.cend())
        {
            fileIndices.push_back(fileIndex);
        }
    }

    if (fileIndices.empty())
    {
        QMessageBox::information(this, removeTitle, m_tabWindow ? tr("Select a file of the set on the tab Sheets.") : tr("Select a plan of the job on the tab Sheets."));
        return;
    }

    // The whole file is removed, also when only one of its sheets is selected (maybe on a tab,
    // which is not shown now), so the user sees what goes away
    QStringList names;
    for (int fileIndex : fileIndices)
    {
        if (const pdf::PDFPlanSetFile* file = m_planSet.getFile(fileIndex))
        {
            names << pdf::PDFPlanSet::getFileDisplayName(*file);
        }
    }
    QMessageBox messageBox(QMessageBox::Question, removeTitle,
                           m_tabWindow ? tr("Remove '%1' with all its sheets from the plan set?").arg(names.join(QStringLiteral("', '")))
                                       : tr("Remove '%1' with all its sheets and its takeoff from the job?").arg(names.join(QStringLiteral("', '"))),
                           QMessageBox::Cancel, this);
    messageBox.setObjectName("planSetRemoveMessageBox");
    messageBox.setInformativeText(tr("The PDF file itself is not deleted."));
    QPushButton* removeButton = messageBox.addButton(tr("Remove"), QMessageBox::AcceptRole);
    messageBox.setDefaultButton(QMessageBox::Cancel);
    messageBox.exec();
    if (messageBox.clickedButton() != removeButton)
    {
        return;
    }

    const pdf::PDFPlanSet before = m_planSet;
    std::sort(fileIndices.rbegin(), fileIndices.rend());
    for (int fileIndex : fileIndices)
    {
        m_planSet.removeFile(fileIndex);
    }
    addUndoStep(tr("Remove Files"), before);

    setModified(true);
    refresh();
}

void PDFPlanSetWidget::setJob(const pdf::PDFPlanSetJob& job)
{
    if (job == m_planSet.getJob())
    {
        return;
    }

    const pdf::PDFPlanSet before = m_planSet;
    const pdf::PDFPlanSetJob oldJob = m_planSet.getJob();
    m_planSet.setJob(job);

    QString undoText = tr("Job Values");
    if (!(job.worksheet == oldJob.worksheet))
    {
        undoText = tr("Job Details");
    }
    else if (!(job.items == oldJob.items))
    {
        undoText = tr("Takeoff Items");
    }
    else if (job.labelAssemblies != oldJob.labelAssemblies)
    {
        undoText = tr("Prices of the Takeoff");
    }
    addUndoStep(undoText, before);
    setModified(true);
    rebuildViews();
}

pdf::PDFMarkupsListItems PDFPlanSetWidget::getPricedMarkups(const pdf::PDFEstimateLibrary& library) const
{
    pdf::PDFMarkupsListItems markups = pdf::PDFEstimator::getPricedMarkups(m_markups);
    pdf::PDFEstimator::applyAssemblyItemProperties(library, pdf::PDFTakeoffItemLibrary::load(m_takeoffItemLibraryFileName), markups);
    m_planSet.getJob().applyLabelValues(markups);
    return markups;
}

pdf::PDFEstimate PDFPlanSetWidget::calculateEstimate() const
{
    return calculateEstimate(getJobPriceLibrary());
}

pdf::PDFEstimateLibrary PDFPlanSetWidget::getJobPriceLibrary() const
{
    pdf::PDFEstimateLibrary library = pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName);
    m_planSet.getJob().applyLabelAssemblies(library);
    return library;
}

std::vector<pdf::PDFEstimateLine> PDFPlanSetWidget::getUnconfirmedPrices(const pdf::PDFEstimate& estimate) const
{
    return m_planSet.getJob().getUnconfirmedPrices(estimate, getJobPriceLibrary(), m_markups);
}

pdf::PDFEstimate PDFPlanSetWidget::calculateEstimate(const pdf::PDFEstimateLibrary& library) const
{
    pdf::PDFEstimate estimate = pdf::PDFEstimator::calculate(library, getPricedMarkups(library), true);
    estimate.rejectedCount = pdf::PDFEstimator::getRejectedCount(m_markups);
    estimate.unreadFiles = getUnreadFiles();
    return estimate;
}

pdf::PDFWorksheetResult PDFPlanSetWidget::calculateBid() const
{
    return m_planSet.getJob().worksheet.calculate(calculateEstimate());
}

int PDFPlanSetWidget::addSetItemsToJob()
{
    const pdf::PDFTakeoffItemLibrary library = pdf::PDFTakeoffItemLibrary::load(m_takeoffItemLibraryFileName);
    pdf::PDFPlanSetJob job = m_planSet.getJob();
    const int count = job.addItems(pdf::PDFPlanSetJob::getMarkupItems(m_markups, &library));
    setJob(job);
    return count;
}

int PDFPlanSetWidget::updateJobItemsFromLibrary()
{
    const pdf::PDFTakeoffItemLibrary library = pdf::PDFTakeoffItemLibrary::load(m_takeoffItemLibraryFileName);
    pdf::PDFPlanSetJob job = m_planSet.getJob();
    const int count = job.updateItemsFromLibrary(library);
    setJob(job);
    return count;
}

void PDFPlanSetWidget::removeJobItem(const QString& itemId)
{
    pdf::PDFPlanSetJob job = m_planSet.getJob();
    job.removeItem(itemId);
    setJob(job);
}

void PDFPlanSetWidget::setJobInputs(const QString& itemId, const pdf::PDFTakeoffPropertyList& inputs)
{
    pdf::PDFPlanSetJob job = m_planSet.getJob();
    job.setInputs(itemId, inputs);
    setJob(job);
}

int PDFPlanSetWidget::importFileWorksheets()
{
    std::vector<pdf::PDFEstimateWorksheet> worksheets;
    pdf::PDFPlanSetJob job = m_planSet.getJob();
    worksheets.push_back(job.worksheet);

    int count = 0;
    for (const pdf::PDFPlanSetFileContent& content : m_contents)
    {
        if (content.isValid() && !content.worksheet.isEmpty())
        {
            worksheets.push_back(content.worksheet);
            ++count;
        }
    }

    job.worksheet = pdf::PDFPlanSetJob::mergeWorksheets(worksheets);
    setJob(job);
    return count;
}

PDFEstimateWorksheetDialog* PDFPlanSetWidget::createWorksheetDialog()
{
    pdf::PDFEstimateLibrary library = getJobPriceLibrary();
    pdf::PDFEstimate estimate = calculateEstimate(library);
    pdf::PDFEstimateWorksheet worksheet = m_planSet.getJob().worksheet;
    const pdf::PDFEstimateWorksheet defaultWorksheet = getDefaultWorksheet();
    if (worksheet.isEmpty())
    {
        worksheet = defaultWorksheet;
    }
    else if (worksheet.job.company.trimmed().isEmpty() && worksheet.job.companyAddress.trimmed().isEmpty() && worksheet.job.estimator.trimmed().isEmpty())
    {
        // The own company is the same in every job, it is typed once
        worksheet.job.company = defaultWorksheet.job.company;
        worksheet.job.companyAddress = defaultWorksheet.job.companyAddress;
        worksheet.job.estimator = defaultWorksheet.job.estimator;
    }

    PDFEstimateWorksheetDialog* dialog = new PDFEstimateWorksheetDialog(std::move(estimate), std::move(worksheet), std::move(library), this);
    dialog->setQuoteCheckInputs(getQuoteCheckInputs());
    dialog->setExportDirectory(QFileInfo(getDefaultExportFileName(QString())).absolutePath());
    dialog->setWindowTitle(tr("Job Details - %1").arg(m_planSet.getDisplayName()));
    return dialog;
}

pdf::PDFEstimateWorksheet PDFPlanSetWidget::getDefaultWorksheet() const
{
    pdf::PDFEstimateWorksheet worksheet;
    worksheet.job.projectName = m_planSet.getDisplayName();

    // Own company of the job details accepted last
    QSettings settings;
    settings.beginGroup("JobDetails");
    worksheet.job.company = settings.value("company").toString();
    worksheet.job.companyAddress = settings.value("companyAddress").toString();
    worksheet.job.estimator = settings.value("estimator").toString();
    settings.endGroup();

    return worksheet;
}

void PDFPlanSetWidget::onEditWorksheetTriggered()
{
    editWorksheet();
}

void PDFPlanSetWidget::editWorksheet(int estimateLineIndex, const QString& extraLineId, const QString& rowKey)
{
    if (m_planSet.isEmpty())
    {
        QMessageBox::information(this, tr("Job Details"), tr("Add the PDF plans of the job first."));
        return;
    }

    const pdf::PDFEstimateWorksheet openedWorksheet = m_planSet.getJob().worksheet;
    std::unique_ptr<PDFEstimateWorksheetDialog> dialog(createWorksheetDialog());
    dialog->selectRow(estimateLineIndex, extraLineId, rowKey);
    m_worksheetDialog = dialog.get();
    m_worksheetDialogBase = openedWorksheet;

    // A plan saved by the editor, while the dialog is open, is read in the background - the
    // dialog and the quotes written from it have the new quantities
    connect(this, &PDFPlanSetWidget::contentChanged, dialog.get(), [this, dialog = dialog.get()]()
    {
        dialog->setEstimate(calculateEstimate());
        dialog->setQuoteCheckInputs(getQuoteCheckInputs());
    });

    if (dialog->exec() == QDialog::Accepted)
    {
        pdf::PDFEstimateWorksheet worksheet = dialog->getWorksheet();
        pdf::PDFPlanSetJob job = m_planSet.getJob();

        // Only the default project name and company - the job has no worksheet yet
        if (worksheet == getDefaultWorksheet())
        {
            worksheet = pdf::PDFEstimateWorksheet();
        }
        else if (!worksheet.job.company.trimmed().isEmpty() || !worksheet.job.companyAddress.trimmed().isEmpty() || !worksheet.job.estimator.trimmed().isEmpty())
        {
            // The company is offered in the next job
            QSettings settings;
            settings.beginGroup("JobDetails");
            settings.setValue("company", worksheet.job.company);
            settings.setValue("companyAddress", worksheet.job.companyAddress);
            settings.setValue("estimator", worksheet.job.estimator);
            settings.endGroup();
        }

        // The job file could have been changed by another program, while the dialog was open
        job.worksheet = pdf::PDFEstimateWorksheet::merge(openedWorksheet, worksheet, job.worksheet);
        setJob(job);
    }
}

QString PDFPlanSetWidget::getSelectedJobItemId() const
{
    QTreeWidgetItem* item = m_jobTree->currentItem();
    return item ? item->data(0, JobItemIdRole).toString() : QString();
}

pdf::PDFTakeoffPropertyList PDFPlanSetWidget::getJobItemProperties(const QString& itemId) const
{
    // Label priced by the takeoff item of its assembly
    auto labelIt = m_labelProperties.find(itemId);
    if (labelIt != m_labelProperties.cend())
    {
        return labelIt->second;
    }

    const pdf::PDFPlanSetJob job = m_planSet.getJob();
    if (const pdf::PDFTakeoffItem* item = job.findItem(itemId))
    {
        return item->properties;
    }

    // Item, which is not in the job yet - properties written in the markups
    const pdf::PDFTakeoffItemList items = pdf::PDFPlanSetJob::getMarkupItems(m_markups, nullptr);
    auto it = std::find_if(items.cbegin(), items.cend(), [&itemId](const pdf::PDFTakeoffItem& item) { return item.id == itemId; });
    if (it == items.cend())
    {
        return pdf::PDFTakeoffPropertyList();
    }

    // Markups have the job values applied, the value of the item is wanted here
    pdf::PDFTakeoffPropertyList properties = it->properties;
    const pdf::PDFTakeoffItemLibrary library = pdf::PDFTakeoffItemLibrary::load(m_takeoffItemLibraryFileName);
    if (const pdf::PDFTakeoffItem* libraryItem = library.findItem(itemId))
    {
        properties = libraryItem->properties;
    }
    return properties;
}

void PDFPlanSetWidget::onEditJobValuesTriggered()
{
    const QString itemId = getSelectedJobItemId();
    if (itemId.isEmpty())
    {
        QMessageBox::information(this, tr("Job Values"), tr("Select a takeoff item of the job."));
        return;
    }

    const pdf::PDFTakeoffPropertyList properties = getJobItemProperties(itemId);
    if (properties.empty())
    {
        QMessageBox::information(this, tr("Job Values"), m_tabWindow ? tr("The takeoff item has no properties. Add them in the item (Takeoff Items panel, Edit Item).")
                                                                                : tr("The takeoff item has no properties. Add them in PDF4QT Editor (Takeoff Items panel, Edit Item)."));
        return;
    }

    const QString itemName = m_jobTree->currentItem()->text(0);
    PDFTakeoffInputsDialog dialog(itemName, properties, m_planSet.getJob().getInputs(itemId), QStringList(), 0, this);
    dialog.setWindowTitle(tr("Job Values"));
    dialog.setDescription(tr("Values of the properties of the item %1 for all files of the job. An empty value means the value of the item; own values of a markup (Takeoff Inputs) win over them.").arg(itemName));
    if (dialog.exec() == QDialog::Accepted)
    {
        // Changed values are merged with the unchanged job values
        pdf::PDFTakeoffPropertyList inputs = m_planSet.getJob().getInputs(itemId);
        for (const pdf::PDFTakeoffProperty& changed : dialog.getChangedInputs())
        {
            auto it = std::find_if(inputs.begin(), inputs.end(), [&changed](const pdf::PDFTakeoffProperty& input) { return input.name.compare(changed.name, Qt::CaseInsensitive) == 0; });
            if (it != inputs.end())
            {
                it->value = changed.value;
            }
            else
            {
                inputs.push_back(changed);
            }
        }
        setJobInputs(itemId, inputs);
    }
}

bool PDFPlanSetWidget::exportBidXlsx(const QString& fileName, QString* errorMessage) const
{
    return pdf::PDFEstimateWorksheet::writeXlsx(fileName, calculateBid(), m_planSet.getJob().worksheet.job, errorMessage);
}

bool PDFPlanSetWidget::exportProposal(const QString& fileName, QString* errorMessage, bool draft) const
{
    const pdf::PDFQuoteWording wording = pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName).quoteWording;
    return pdf::PDFEstimateWorksheet::writeProposal(fileName, calculateBid(), m_planSet.getJob().worksheet.job.withWording(wording), QDate::currentDate(), errorMessage, draft);
}

void PDFPlanSetWidget::onExportBidXlsxTriggered()
{
    const QString fileName = pdf::PDFWidgetUtils::getSaveFileName(this, tr("Bid to Excel"), getDefaultExportFileName(tr(" Bid") + QStringLiteral(".xlsx")), tr("Excel workbooks (*.xlsx)"), { QStringLiteral("xlsx") });
    if (fileName.isEmpty())
    {
        return;
    }

    QString errorMessage;
    if (!exportBidXlsx(fileName, &errorMessage))
    {
        QMessageBox::critical(this, tr("Bid to Excel"), errorMessage);
        return;
    }

    pdf::PDFWidgetUtils::showWrittenFile(this, tr("Bid to Excel"), fileName);
}

pdf::PDFQuoteCheckInputs PDFPlanSetWidget::getQuoteCheckInputs() const
{
    pdf::PDFQuoteCheckInputs inputs;
    const pdf::PDFEstimateLibrary library = getJobPriceLibrary();
    const pdf::PDFMarkupsListItems pricedMarkups = getPricedMarkups(library);
    inputs.poleCounts = pdf::PDFPoleCounts::calculate(pricedMarkups);
    inputs.circuitWarnings = pdf::PDFVoltageDrop::getWarnings(pdf::PDFVoltageDrop::sizeCircuits(pricedMarkups, library.wireSizing));
    pdf::PDFQuoteCheck::countPlanReviewClouds(m_markups, &inputs.missingSheets, &inputs.reviewProblems);
    inputs.unscaledMeasurements = pdf::PDFQuoteCheck::countUnscaledMeasurements(m_markups);
    inputs.history = pdf::PDFQuoteHistory::load();
    for (const pdf::PDFEstimateLine& line : getUnconfirmedPrices(calculateEstimate(library)))
    {
        inputs.unconfirmedPrices << line.takeoffLabel.trimmed();
    }
    inputs.unconfirmedPrices.removeDuplicates();
    return inputs;
}

void PDFPlanSetWidget::onExportProposalTriggered()
{
    bool draft = false;
    const pdf::PDFWorksheetResult bid = calculateBid();
    const pdf::PDFQuoteCheckInputs inputs = getQuoteCheckInputs();
    const pdf::PDFWorksheetJob job = m_planSet.getJob().worksheet.job.withWording(pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName).quoteWording);
    if (!bid.isFinalQuoteAllowed())
    {
        if (QMessageBox::question(this, tr("Proposal"), tr("%1\n\nWrite a draft marked as not for sending?").arg(bid.getFinalQuoteError())) != QMessageBox::Yes)
        {
            return;
        }
        draft = true;
    }
    else
    {
        // Check of the quote before it is sent
        const pdf::PDFQuoteCheckIssues issues = pdf::PDFQuoteCheck::check(bid, job, inputs);
        if (!issues.empty() &&
            QMessageBox::question(this, tr("Proposal"), tr("%1\n\nWrite the proposal anyway?").arg(pdf::PDFQuoteCheck::getText(issues))) != QMessageBox::Yes)
        {
            return;
        }
    }

    const QString fileName = pdf::PDFWidgetUtils::getSaveFileName(this, tr("Proposal"), getDefaultExportFileName(tr(" Proposal") + QStringLiteral(".pdf")), tr("PDF files (*.pdf)"), { QStringLiteral("pdf") });
    if (fileName.isEmpty())
    {
        return;
    }

    for (const pdf::PDFPlanSetFile& file : m_planSet.getFiles())
    {
        if (pdf::PDFPlanSet::isSameFile(file.fileName, fileName))
        {
            // The default name lies next to the plans
            QMessageBox::critical(this, tr("Proposal"), tr("The proposal can't be written over a plan of the job."));
            return;
        }
    }

    QString errorMessage;
    if (!exportProposal(fileName, &errorMessage, draft))
    {
        QMessageBox::critical(this, tr("Proposal"), errorMessage);
        return;
    }

    if (!draft)
    {
        pdf::PDFQuoteHistory history = inputs.history;
        history.add(pdf::PDFQuoteCheck::createHistoryEntry(bid, job, inputs.poleCounts, QDate::currentDate()));
        pdf::PDFQuoteHistory::save(history);
    }

    pdf::PDFWidgetUtils::showWrittenFile(this, draft ? tr("Draft of the Proposal") : tr("Proposal"), fileName);
}

void PDFPlanSetWidget::rebuildJob()
{
    const QString selectedId = getSelectedJobItemId();
    const pdf::PDFPlanSetJob job = m_planSet.getJob();

    // Quantities and files of each item over all files of the set
    struct ItemTotals
    {
        int count = 0;
        std::map<QString, pdf::PDFReal> lengths;
        std::map<QString, pdf::PDFReal> areas;
        std::set<int> files;
    };
    std::map<QString, ItemTotals> totals;
    for (size_t i = 0; i < m_markups.size(); ++i)
    {
        const pdf::PDFMarkupsListItem& markup = m_markups[i];
        if (markup.takeoffItemId.isEmpty() || !pdf::PDFEstimator::isPriced(markup))
        {
            continue;
        }

        // The same quantities as in the estimate

        ItemTotals& itemTotals = totals[markup.takeoffItemId];
        itemTotals.count += markup.multiplier;
        if (markup.hasLength() && markup.kind != pdf::PDFMarkupKind::Area)
        {
            itemTotals.lengths[markup.lengthUnit] += markup.length * markup.multiplier;
        }
        if (markup.hasArea())
        {
            itemTotals.areas[markup.areaUnit] += markup.area * markup.multiplier;
        }
        if (i < m_markupFileIndices.size())
        {
            itemTotals.files.insert(m_markupFileIndices[i]);
        }
    }

    // Items of the job first, then items of the markups, which the job does not have
    pdf::PDFTakeoffItemList items = job.items;
    std::stable_sort(items.begin(), items.end(), [](const pdf::PDFTakeoffItem& left, const pdf::PDFTakeoffItem& right)
    {
        return QString::compare(left.getPath(), right.getPath(), Qt::CaseInsensitive) < 0;
    });
    const size_t jobItemCount = items.size();
    for (const pdf::PDFTakeoffItem& item : pdf::PDFPlanSetJob::getMarkupItems(m_markups, nullptr))
    {
        if (!job.findItem(item.id))
        {
            items.push_back(item);
        }
    }

    m_jobTree->clear();
    QTreeWidgetItem* selectedItem = nullptr;
    for (size_t i = 0; i < items.size(); ++i)
    {
        const pdf::PDFTakeoffItem& item = items[i];
        const bool inJob = i < jobItemCount;
        const ItemTotals& itemTotals = totals[item.id];

        QStringList quantities;
        if (item.kind == pdf::PDFTakeoffItemKind::Count || (itemTotals.lengths.empty() && itemTotals.areas.empty()))
        {
            quantities << tr("%n ea", nullptr, itemTotals.count);
        }
        if (item.kind == pdf::PDFTakeoffItemKind::Length)
        {
            for (const auto& [unit, value] : itemTotals.lengths)
            {
                quantities << QStringLiteral("%1 %2").arg(pdf::PDFMarkupsList::formatValue(value), unit).trimmed();
            }
        }
        if (item.kind == pdf::PDFTakeoffItemKind::Area)
        {
            for (const auto& [unit, value] : itemTotals.areas)
            {
                quantities << QStringLiteral("%1 %2").arg(pdf::PDFMarkupsList::formatValue(value), unit).trimmed();
            }
        }

        QStringList jobValues;
        for (const pdf::PDFTakeoffProperty& input : job.getInputs(item.id))
        {
            jobValues << QStringLiteral("%1 = %2").arg(input.name, input.value);
        }

        QTreeWidgetItem* treeItem = new QTreeWidgetItem(m_jobTree, { item.getPath(),
                                                                     pdf::PDFTakeoffItems::getKindName(item.kind),
                                                                     quantities.join(QStringLiteral(", ")),
                                                                     QString::number(itemTotals.files.size()),
                                                                     jobValues.join(QStringLiteral("; ")) });
        treeItem->setData(0, JobItemIdRole, item.id);
        treeItem->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
        treeItem->setTextAlignment(3, Qt::AlignRight | Qt::AlignVCenter);
        if (item.color.isValid())
        {
            QPixmap pixmap(12, 12);
            pixmap.fill(item.color);
            treeItem->setIcon(0, QIcon(pixmap));
        }
        if (!inJob)
        {
            QFont font = treeItem->font(0);
            font.setItalic(true);
            for (int column = 0; column < m_jobTree->columnCount(); ++column)
            {
                treeItem->setFont(column, font);
                treeItem->setToolTip(column, tr("The item is used by the markups, but it is not an item of the job yet (Items > Add Items of All Files)."));
            }
        }
        if (item.id == selectedId)
        {
            selectedItem = treeItem;
        }
    }
    // Labels without a takeoff item, priced by an assembly with the properties of its
    // item (fixture types counted by Find Similar and priced as Pole Light): the job
    // values give each label its own values (pole height, fixture), so the types are
    // not all priced with the values of the item
    m_labelProperties.clear();
    if (m_estimatingEnabled)
    {
        pdf::PDFMarkupsListItems labelMarkups = m_markups;
        pdf::PDFEstimator::applyAssemblyItemProperties(getJobPriceLibrary(), pdf::PDFTakeoffItemLibrary::load(m_takeoffItemLibraryFileName), labelMarkups);

        struct LabelTotals
        {
            QString label;
            int count = 0;
            std::set<int> files;
        };
        std::map<QString, LabelTotals> labelTotals;
        for (size_t i = 0; i < labelMarkups.size(); ++i)
        {
            const pdf::PDFMarkupsListItem& markup = labelMarkups[i];
            if (!markup.takeoffItemId.isEmpty() || markup.takeoffProperties.empty() || markup.kind != pdf::PDFMarkupKind::Count || !pdf::PDFEstimator::isPriced(markup))
            {
                continue;
            }

            const QString key = pdf::PDFPlanSetJob::getLabelKey(markup.getLabel());
            LabelTotals& totalsOfLabel = labelTotals[key];
            totalsOfLabel.label = markup.getLabel().trimmed();
            totalsOfLabel.count += markup.multiplier;
            if (i < m_markupFileIndices.size())
            {
                totalsOfLabel.files.insert(m_markupFileIndices[i]);
            }
            m_labelProperties.emplace(key, markup.takeoffProperties);
        }

        for (const auto& [key, totalsOfLabel] : labelTotals)
        {
            QStringList jobValues;
            for (const pdf::PDFTakeoffProperty& input : job.getInputs(key))
            {
                jobValues << QStringLiteral("%1 = %2").arg(input.name, input.value);
            }

            QTreeWidgetItem* treeItem = new QTreeWidgetItem(m_jobTree, { totalsOfLabel.label,
                                                                         pdf::PDFTakeoffItems::getKindName(pdf::PDFTakeoffItemKind::Count),
                                                                         tr("%n ea", nullptr, totalsOfLabel.count),
                                                                         QString::number(totalsOfLabel.files.size()),
                                                                         jobValues.join(QStringLiteral("; ")) });
            treeItem->setData(0, JobItemIdRole, key);
            treeItem->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
            treeItem->setTextAlignment(3, Qt::AlignRight | Qt::AlignVCenter);
            for (int column = 0; column < m_jobTree->columnCount(); ++column)
            {
                treeItem->setToolTip(column, tr("The markups have no takeoff item, they are priced by the assembly of the label with the values of its takeoff item. Job Values set the values of this label (pole height, fixture...)."));
            }
            if (key == selectedId)
            {
                selectedItem = treeItem;
            }
        }
    }

    if (selectedItem)
    {
        m_jobTree->setCurrentItem(selectedItem);
    }
    for (int column = 0; column < m_jobTree->columnCount(); ++column)
    {
        m_jobTree->resizeColumnToContents(column);
    }

    // Estimate and bid of all files
    if (!m_estimatingEnabled)
    {
        m_estimateLabel->setText(m_planSet.isEmpty() ? tr("Add the PDF files of the job to the set. The takeoff items and the job values are stored in the set file, the markups stay in the PDF files.")
                                                     : tr("The job is priced in PDF4QT Estimator - save the set and click Open in Estimator."));
        return;
    }

    const pdf::PDFEstimateLibrary library = getJobPriceLibrary();
    QString text;
    if (m_planSet.isEmpty())
    {
        text = tr("Add the PDF plans of the job. The takeoff items, the job values and the job details are stored in the job file, the markups stay in the PDF files.");
    }
    else if (library.isEmpty())
    {
        text = tr("The price library is empty - load the starter library or add cost items and assemblies in the Price Library to price the job.");
    }
    else
    {
        const pdf::PDFEstimate estimate = calculateEstimate(library);
        text = tr("Estimate of %n file(s): %1", nullptr, int(m_planSet.getFileCount())).arg(pdf::PDFEstimator::formatCurrency(estimate.total));
        if (!estimate.unreadFiles.isEmpty())
        {
            text += QStringLiteral("    ") + tr("Without the takeoff of: %1").arg(estimate.unreadFiles.join(QStringLiteral(", ")));
        }

        if (estimate.laborHours > 0.0)
        {
            text += QStringLiteral("    ") + tr("Labor: %1 hr").arg(pdf::PDFMarkupsList::formatValue(estimate.laborHours));
        }
        if (estimate.unpricedCount > 0)
        {
            text += QStringLiteral("    ") + tr("%n takeoff item(s) without a price", nullptr, estimate.unpricedCount);
        }

        // The small job rules of the price library change the bid also without any job details
        const pdf::PDFWorksheetResult bid = job.worksheet.calculate(estimate);
        if (!job.worksheet.isEmpty() || std::abs(bid.total - estimate.total) > 0.0051)
        {
            text += QStringLiteral("    ") + tr("Bid: %1").arg(pdf::PDFEstimator::formatCurrency(bid.total));
            if (!bid.staleOverrides.isEmpty())
            {
                text += QStringLiteral("    ") + tr("%n change(s) of lines no longer in the takeoff", nullptr, int(bid.staleOverrides.size()));
            }
        }
    }
    m_estimateLabel->setText(text);
}

void PDFPlanSetWidget::setEstimatingEnabled(bool enabled)
{
    m_estimatingEnabled = enabled;
    for (QAction* action : m_estimatingActions)
    {
        action->setVisible(enabled);
    }
    m_openInEstimatorAction->setVisible(!enabled);
    rebuildJob();
}

void PDFPlanSetWidget::openInEstimator()
{
    if (m_planSet.isEmpty())
    {
        QMessageBox::information(this, tr("Open in Estimator"), tr("Add the PDF files of the job to the plan set first."));
        return;
    }

    // The estimator reads the set from its file
    if ((m_modified || m_planSet.getFileName().isEmpty()) && !onSaveSetTriggered(false))
    {
        return;
    }

    QString errorMessage;
    if (!PDFEstimatorLauncher::startEstimator({ m_planSet.getFileName() }, &errorMessage))
    {
        QMessageBox::critical(this, tr("Open in Estimator"), errorMessage);
    }
}

QString PDFPlanSetWidget::getDefaultExportFileName(const QString& suffix) const
{
    QString directory;
    if (!m_planSet.getFileName().isEmpty())
    {
        directory = QFileInfo(m_planSet.getFileName()).absolutePath();
    }
    else if (!m_planSet.isEmpty())
    {
        directory = QFileInfo(m_planSet.getFiles().front().fileName).absolutePath();
    }

    return QDir(directory).filePath(m_planSet.getDisplayName() + suffix);
}

bool PDFPlanSetWidget::exportTakeoffXlsx(const QString& fileName, QString* errorMessage) const
{
    const pdf::PDFXlsxWorkbook workbook = pdf::PDFMarkupsList::createTakeoffWorkbook(m_markups, m_planSet.getDisplayName());
    return workbook.writeFile(fileName, false, errorMessage);
}

bool PDFPlanSetWidget::exportMarkupsCsv(const QString& fileName, QString* errorMessage) const
{
    QFile file(fileName);
    if (!file.open(QFile::WriteOnly | QFile::Truncate))
    {
        if (errorMessage)
        {
            *errorMessage = tr("The file '%1' can't be written. %2").arg(QDir::toNativeSeparators(fileName), file.errorString());
        }
        return false;
    }

    // UTF-8 with the byte order mark, so Excel reads the characters correctly
    file.write("\xEF\xBB\xBF");
    file.write(pdf::PDFMarkupsList::createCsv(pdf::PDFMarkupsList::createTable(m_markups)).toUtf8());
    return true;
}

void PDFPlanSetWidget::onExportXlsxTriggered()
{
    const QString fileName = pdf::PDFWidgetUtils::getSaveFileName(this, tr("Export Takeoff of the Set to Excel"), getDefaultExportFileName(tr(" Takeoff") + QStringLiteral(".xlsx")), tr("Excel workbooks (*.xlsx)"), { QStringLiteral("xlsx") });
    if (fileName.isEmpty())
    {
        return;
    }

    QString errorMessage;
    if (!exportTakeoffXlsx(fileName, &errorMessage))
    {
        QMessageBox::critical(this, tr("Export Takeoff of the Set to Excel"), errorMessage);
        return;
    }

    pdf::PDFWidgetUtils::showWrittenFile(this, tr("Export Takeoff of the Set to Excel"), fileName);
}

void PDFPlanSetWidget::onExportCsvTriggered()
{
    const QString fileName = pdf::PDFWidgetUtils::getSaveFileName(this, tr("Export Markups of the Set"), getDefaultExportFileName(tr(" Markups") + QStringLiteral(".csv")), tr("CSV files (*.csv)"), { QStringLiteral("csv") });
    if (fileName.isEmpty())
    {
        return;
    }

    QString errorMessage;
    if (!exportMarkupsCsv(fileName, &errorMessage))
    {
        QMessageBox::critical(this, tr("Export Markups of the Set"), errorMessage);
        return;
    }

    pdf::PDFWidgetUtils::showWrittenFile(this, tr("Export Markups of the Set"), fileName);
}

void PDFPlanSetWidget::onExportReportTriggered()
{
    const QString fileName = pdf::PDFWidgetUtils::getSaveFileName(this, tr("Markups Report of the Set"), getDefaultExportFileName(tr(" Markups Report") + QStringLiteral(".pdf")), tr("PDF files (*.pdf)"), { QStringLiteral("pdf") });
    if (fileName.isEmpty())
    {
        return;
    }

    for (const pdf::PDFPlanSetFile& file : m_planSet.getFiles())
    {
        if (pdf::PDFPlanSet::isSameFile(file.fileName, fileName))
        {
            QMessageBox::critical(this, tr("Markups Report of the Set"), tr("The report can't be written over a file of the set."));
            return;
        }
    }

    QString errorMessage;
    if (!pdf::PDFMarkupsList::writePdfReport(fileName, m_planSet.getDisplayName(), m_markups, &errorMessage))
    {
        QMessageBox::critical(this, tr("Markups Report of the Set"), errorMessage);
    }
}

void PDFPlanSetWidget::onFindTriggered()
{
    if (isFinding())
    {
        stopFind();
        return;
    }

    find(m_findEdit->text(), m_findCaseSensitive->isChecked(), m_findWholeWords->isChecked());
}

void PDFPlanSetWidget::stopFind()
{
    if (m_findFuture.isRunning())
    {
        m_findCancelled->store(true);
        m_findFuture.waitForFinished();
    }

    if (m_findFilesDone < m_findFileCount)
    {
        m_findFileCount = m_findFilesDone;
        ++m_findGeneration;
        m_findStatusLabel->setText(tr("Search stopped, %1 results.").arg(m_findResults.size()));
        Q_EMIT findFinished();
    }

    if (m_findButton)
    {
        m_findButton->setText(tr("Find"));
    }
}

void PDFPlanSetWidget::find(const QString& text, bool caseSensitive, bool wholeWords)
{
    stopFind();

    if (m_findEdit->text() != text)
    {
        m_findEdit->setText(text);
    }
    m_findCaseSensitive->setChecked(caseSensitive);
    m_findWholeWords->setChecked(wholeWords);

    m_findResults.clear();
    rebuildFindResults();

    pdf::PDFRedactSearch::Settings settings;
    settings.text = text;
    settings.caseSensitive = caseSensitive;
    settings.wholeWords = wholeWords;

    QString errorMessage;
    const QRegularExpression expression = pdf::PDFRedactSearch::createExpression(settings, &errorMessage);
    if (text.trimmed().isEmpty() || !pdf::PDFRedactSearch::isValidExpression(expression))
    {
        m_findStatusLabel->setText(errorMessage.isEmpty() ? tr("Enter the text to find.") : errorMessage);
        Q_EMIT findFinished();
        return;
    }

    // Documents of the open tabs are searched with their changes (copies, the tab
    // can change its document meanwhile), the other files are read from the disk
    std::vector<std::pair<int, pdf::PDFDocumentPointer>> openDocuments;
    std::vector<std::pair<int, QString>> files;
    const pdf::PDFPlanSetFiles& setFiles = m_planSet.getFiles();
    for (size_t i = 0; i < setFiles.size(); ++i)
    {
        if (pdf::PDFDocument* document = getOpenDocument(setFiles[i].fileName))
        {
            openDocuments.emplace_back(int(i), pdf::PDFDocumentPointer(new pdf::PDFDocument(*document)));
        }
        else
        {
            files.emplace_back(int(i), setFiles[i].fileName);
        }
    }

    const quint64 generation = ++m_findGeneration;
    m_findFileCount = int(setFiles.size());
    m_findFilesDone = 0;
    m_findCancelled = std::make_shared<std::atomic_bool>(false);
    m_findButton->setText(tr("Stop"));
    m_findStatusLabel->setText(tr("Searching %1 files...").arg(m_findFileCount));
    m_tabWidget->setCurrentIndex(FindPage);

    if (m_findFileCount == 0)
    {
        stopFind();
        return;
    }

    std::shared_ptr<std::atomic_bool> cancelled = m_findCancelled;
    m_findFuture = QtConcurrent::run([this, generation, cancelled, openDocuments, files, expression]()
    {
        for (const auto& [fileIndex, document] : openDocuments)
        {
            if (cancelled->load())
            {
                return;
            }

            pdf::PDFPlanSetFindResults results = pdf::PDFPlanSetIndex::find(document.data(), fileIndex, expression);
            QMetaObject::invokeMethod(this, [this, generation, results]() { onFindResultsReady(generation, results, 1); }, Qt::QueuedConnection);
        }

        for (const auto& [fileIndex, fileName] : files)
        {
            if (cancelled->load())
            {
                return;
            }

            QString errorMessage;
            pdf::PDFPlanSetFindResults results;
            if (pdf::PDFDocumentPointer document = pdf::PDFPlanSetIndex::readDocument(fileName, &errorMessage))
            {
                results = pdf::PDFPlanSetIndex::find(document.data(), fileIndex, expression);
            }
            QMetaObject::invokeMethod(this, [this, generation, results]() { onFindResultsReady(generation, results, 1); }, Qt::QueuedConnection);
        }
    });
}

void PDFPlanSetWidget::onFindResultsReady(quint64 generation, pdf::PDFPlanSetFindResults results, int filesDone)
{
    if (generation != m_findGeneration)
    {
        return;
    }

    m_findResults.insert(m_findResults.end(), results.begin(), results.end());
    std::stable_sort(m_findResults.begin(), m_findResults.end(), [](const pdf::PDFPlanSetFindResult& l, const pdf::PDFPlanSetFindResult& r)
    {
        return std::make_pair(l.fileIndex, l.pageIndex) < std::make_pair(r.fileIndex, r.pageIndex);
    });
    m_findFilesDone += filesDone;
    rebuildFindResults();

    if (m_findFilesDone >= m_findFileCount)
    {
        m_findStatusLabel->setText(tr("%1 results in %2 files.").arg(m_findResults.size()).arg(m_findFileCount));
        m_findButton->setText(tr("Find"));
        Q_EMIT findFinished();
    }
    else
    {
        m_findStatusLabel->setText(tr("Searching... %1 results, %2 of %3 files searched.").arg(m_findResults.size()).arg(m_findFilesDone).arg(m_findFileCount));
    }
}

void PDFPlanSetWidget::onItemActivated(QTreeWidgetItem* item)
{
    if (!item || !item->data(0, PDFPlanSetWidgetHelper::FileIndexRole).isValid())
    {
        return;
    }

    const int fileIndex = item->data(0, PDFPlanSetWidgetHelper::FileIndexRole).toInt();
    const pdf::PDFInteger pageIndex = item->data(0, PDFPlanSetWidgetHelper::PageIndexRole).toLongLong();
    const QRectF rectangle = item->data(0, PDFPlanSetWidgetHelper::RectangleRole).toRectF();
    const pdf::PDFObjectReference annotation(item->data(0, PDFPlanSetWidgetHelper::AnnotationObjectRole).toLongLong(),
                                             item->data(0, PDFPlanSetWidgetHelper::AnnotationGenerationRole).toLongLong());
    goTo(fileIndex, pageIndex, rectangle, annotation);
}

void PDFPlanSetWidget::goTo(int fileIndex, pdf::PDFInteger pageIndex, QRectF rectangle, pdf::PDFObjectReference annotation)
{
    const pdf::PDFPlanSetFile* file = m_planSet.getFile(fileIndex);
    if (!file)
    {
        return;
    }

    if (!m_tabWindow)
    {
        // Outside of the editor (estimator), the host opens the file
        Q_EMIT openFileRequested(file->fileName, pageIndex);
        return;
    }

    m_tabWindow->openDocument(file->fileName, [pageIndex, rectangle, annotation](PDFEditorMainWindow* editor)
    {
        QPointer<PDFEditorMainWindow> editorPointer(editor);

        // The document opened just now is fitted to the window after it is set
        QTimer::singleShot(0, editor, [editorPointer, pageIndex, rectangle, annotation]()
        {
            if (!editorPointer)
            {
                return;
            }

            PDFProgramController* programController = editorPointer->getProgramController();
            pdf::PDFDocument* document = programController->getDocument();
            if (!document || pageIndex < 0 || pageIndex >= pdf::PDFInteger(document->getCatalog()->getPageCount()))
            {
                return;
            }

            pdf::PDFDrawWidgetProxy* proxy = programController->getPdfWidget()->getDrawWidgetProxy();
            if (rectangle.isValid() && !rectangle.isEmpty())
            {
                proxy->goToPageAndEnsureVisible(pageIndex, rectangle);
            }
            else
            {
                proxy->goToPage(pageIndex);
            }

            if (annotation.isValid())
            {
                if (pdf::PDFWidgetAnnotationManager* annotationManager = programController->getAnnotationManager())
                {
                    annotationManager->selectAnnotation(annotation, true);
                }
            }
        });
    });
}

void PDFPlanSetWidget::onReplaceSheetsTriggered()
{
    if (m_planSet.isEmpty())
    {
        QMessageBox::information(this, tr("Replace Sheets"), tr("Add the files of the plan set first."));
        return;
    }

    QString directory = QFileInfo(m_planSet.getFiles().front().fileName).absolutePath();
    const QStringList fileNames = QFileDialog::getOpenFileNames(this, tr("Select the Revisions"), directory, tr("PDF files (*.pdf)"));
    if (!fileNames.isEmpty())
    {
        replaceSheets(fileNames, true);
    }
}

std::vector<pdf::PDFPlanSetReplacePlan> PDFPlanSetWidget::replaceSheets(const QStringList& revisionFileNames, bool confirm)
{
    std::vector<pdf::PDFPlanSetReplacePlan> plans;
    std::vector<pdf::PDFDocumentPointer> revisions;
    QStringList errors;
    QStringList pairTexts;
    QStringList unmatchedTexts;

    // Files are read now (the set may be refreshed in the background)
    waitForBackgroundWork();

    for (const QString& revisionFileName : revisionFileNames)
    {
        if (m_planSet.indexOf(revisionFileName) >= 0)
        {
            errors << tr("%1: the file is a part of the set.").arg(QFileInfo(revisionFileName).fileName());
            plans.emplace_back();
            revisions.emplace_back();
            continue;
        }

        QString errorMessage;
        pdf::PDFDocumentPointer revision = pdf::PDFPlanSetIndex::readDocument(revisionFileName, &errorMessage);
        if (!revision)
        {
            errors << tr("%1: %2").arg(QFileInfo(revisionFileName).fileName(), errorMessage);
            plans.emplace_back();
            revisions.emplace_back();
            continue;
        }

        const QStringList revisionSheetNames = pdf::PDFMarkupsList::getSheetNames(revision.data());
        pdf::PDFPlanSetReplacePlan plan = pdf::PDFPlanSetIndex::createReplacePlan(m_planSet, m_contents, revisionFileName, revisionSheetNames);

        for (const pdf::PDFPlanSetReplaceFile& file : plan.files)
        {
            for (const pdf::PDFSheetReplacePair& pair : file.pairs)
            {
                const int sheetIndex = pdf::PDFPlanSetIndex::findSheet(m_sheets, file.fileIndex, pair.pageIndex);
                const QString sheetName = sheetIndex >= 0 ? m_sheets[sheetIndex].name : tr("Page %1").arg(pair.pageIndex + 1);
                pairTexts << tr("%1  <-  %2, page %3").arg(sheetName, QFileInfo(revisionFileName).fileName()).arg(pair.revisionPageIndex + 1);
            }
        }

        for (int i = 0; i < plan.unmatchedNames.size(); ++i)
        {
            unmatchedTexts << tr("%1, page %2 (%3)").arg(QFileInfo(revisionFileName).fileName()).arg(plan.unmatchedPages[i] + 1).arg(plan.unmatchedNames[i]);
        }

        plans.push_back(std::move(plan));
        revisions.push_back(std::move(revision));
    }

    int pairCount = 0;
    for (const pdf::PDFPlanSetReplacePlan& plan : plans)
    {
        pairCount += plan.getPairCount();
    }

    if (confirm)
    {
        QString details;
        if (!pairTexts.isEmpty())
        {
            details += tr("Replaced sheets:") + QChar('\n') + pairTexts.join(QChar('\n'));
        }
        if (!unmatchedTexts.isEmpty())
        {
            details += QStringLiteral("\n\n") + tr("Sheets of the revisions without a sheet in the set:") + QChar('\n') + unmatchedTexts.join(QChar('\n'));
        }
        if (!errors.isEmpty())
        {
            details += QStringLiteral("\n\n") + tr("Errors:") + QChar('\n') + errors.join(QChar('\n'));
        }

        if (pairCount == 0)
        {
            QMessageBox messageBox(QMessageBox::Information, tr("Replace Sheets"), tr("No sheet of the revisions has the sheet number of a sheet of the set."), QMessageBox::Ok, this);
            messageBox.setDetailedText(details);
            messageBox.exec();
            return plans;
        }

        QMessageBox messageBox(QMessageBox::Question, tr("Replace Sheets"),
                               tr("%1 sheets of the set will be replaced by the revisions. The markups, counts and measurements stay on the sheets. "
                                  "The changed files are opened in tabs, check them and save them.").arg(pairCount),
                               QMessageBox::Ok | QMessageBox::Cancel, this);
        messageBox.setDetailedText(details);
        if (messageBox.exec() != QMessageBox::Ok)
        {
            return plans;
        }
    }

    for (size_t i = 0; i < plans.size(); ++i)
    {
        const pdf::PDFDocumentPointer revision = revisions[i];
        if (!revision)
        {
            continue;
        }

        for (const pdf::PDFPlanSetReplaceFile& file : plans[i].files)
        {
            const pdf::PDFPlanSetFile* setFile = m_planSet.getFile(file.fileIndex);
            if (!setFile || !m_tabWindow)
            {
                continue;
            }

            const pdf::PDFSheetReplacePairs pairs = file.pairs;
            QPointer<PDFPlanSetWidget> self(this);
            m_tabWindow->openDocument(setFile->fileName, [self, revision, pairs](PDFEditorMainWindow* editor)
            {
                PDFProgramController* programController = editor->getProgramController();
                pdf::PDFDocument* document = programController->getDocument();
                if (!document)
                {
                    return;
                }

                pdf::PDFSheetReplaceSettings settings;
                pdf::PDFSheetReplace sheetReplace(document, revision.data(), settings);
                pdf::PDFSheetReplaceResult result;

                pdf::PDFLongOperation operation(editor, tr("Replace Sheets"), tr("Replacing the sheets..."));
                sheetReplace.setOperationControl(&operation);
                if (!operation.run([&]() { result = sheetReplace.replace(pairs); }))
                {
                    return;
                }

                if (result.document)
                {
                    programController->onDocumentModified(pdf::PDFModifiedDocument(result.document, programController->getOptionalContentActivity(), result.flags));
                }

                if (self)
                {
                    self->m_statusLabel->setText(tr("%1 sheets of %2 replaced, %3 markups kept.")
                                                 .arg(result.getReplacedCount())
                                                 .arg(QFileInfo(programController->getOriginalFileName()).fileName())
                                                 .arg(result.getKeptMarkupCount()));
                }
            });
        }
    }

    return plans;
}

}   // namespace pdfviewer
