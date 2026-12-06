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

#include <QWidget>
#include <QFuture>

#include <atomic>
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

namespace pdfviewer
{
class PDFEditorTabWindow;
class PDFEditorMainWindow;

/// Panel of a plan set in the window with the tabs: several PDF files handled as one set.
/// It shows the sheets of all files, the markups, the fixture counts and the takeoff summary
/// of all files, exports the takeoff of the set to Excel, CSV and a PDF report, finds a text
/// in all files and replaces the sheets of the set by the sheets of revisions. Files of the
/// set are opened in the tabs of the window, when the user goes to a sheet or to a markup.
/// Content of the files open in the tabs is taken from the tabs (with the unsaved changes),
/// the other files are read from the disk on a worker thread.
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
        FindPage
    };

    const pdf::PDFPlanSet& getPlanSet() const { return m_planSet; }

    /// Replaces the set (the user is not asked to save the old one)
    void setPlanSet(const pdf::PDFPlanSet& planSet);

    /// Opens the set file. Returns false and shows the error, if it can't be read.
    bool openPlanSet(const QString& fileName);

    /// Saves the set into the file
    bool savePlanSet(const QString& fileName, QString* errorMessage);

    /// Adds the files to the set (files already in the set are skipped), returns count of the added files
    int addFiles(const QStringList& fileNames);

    /// Adds the PDF files of the folder and its subfolders, returns count of the added files
    int addFolder(const QString& directory);

    /// Asks the user to save the changes of the set. Returns false, if the user cancelled it.
    bool askToSaveChanges();

    /// Returns true, if the set has changes, which are not saved
    bool isModified() const { return m_modified; }

    /// Reads the content of all files again (files open in the tabs from the tabs)
    void refresh();

    /// Returns true, while the files are read
    bool isRefreshing() const { return m_refreshResult != nullptr; }

    /// Waits for the end of the reading of the files and of the search (used by the tests)
    void waitForBackgroundWork();

    const pdf::PDFPlanSetFileContents& getContents() const { return m_contents; }
    const pdf::PDFPlanSetSheets& getSheets() const { return m_sheets; }
    const pdf::PDFMarkupsListItems& getMarkups() const { return m_markups; }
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

signals:
    /// Content of the set (files, sheets, markups) has been changed
    void contentChanged();

    /// Search in the files has finished
    void findFinished();

    /// The set file name or the modified flag has been changed
    void titleChanged();

private:
    struct RefreshResult;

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
    void onFindResultsReady(quint64 generation, pdf::PDFPlanSetFindResults results, int filesDone);
    void onItemActivated(QTreeWidgetItem* item);
    void scheduleRefresh();
    void setModified(bool modified);
    void rebuildViews();
    void rebuildSheets();
    void rebuildMarkups();
    void rebuildCounts();
    void rebuildTakeoff();
    void rebuildFindResults();
    void updateStatus();
    void stopFind();
    QString getDefaultExportFileName(const QString& suffix) const;
    pdf::PDFDocument* getOpenDocument(const QString& fileName) const;

    PDFEditorTabWindow* m_tabWindow;
    pdf::PDFPlanSet m_planSet;
    bool m_modified = false;

    pdf::PDFPlanSetFileContents m_contents;
    std::vector<QString> m_contentFileNames;    ///< File name of each content (parallel to m_contents)
    pdf::PDFPlanSetSheets m_sheets;
    pdf::PDFMarkupsListItems m_markups;
    std::vector<int> m_markupFileIndices;

    QFuture<void> m_refreshFuture;
    std::shared_ptr<RefreshResult> m_refreshResult;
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
    QAction* m_saveAction;
    QAction* m_removeAction;
};

}   // namespace pdfviewer

#endif // PDFPLANSETWIDGET_H
