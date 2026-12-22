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

#ifndef PDFMARKUPSLISTWIDGET_H
#define PDFMARKUPSLISTWIDGET_H

#include "pdfviewerglobal.h"
#include "pdfmarkupslist.h"
#include "pdfmarkupcolumns.h"
#include "pdfestimateworksheet.h"
#include "pdfdocument.h"

#include <QWidget>

#include <functional>

class QMenu;
class QLabel;
class QComboBox;
class QLineEdit;
class QTableView;
class QToolButton;
class QStackedWidget;
class QStandardItem;
class QStandardItemModel;
class QSortFilterProxyModel;

namespace pdf
{
class PDFDrawWidgetProxy;
}

namespace pdfviewer
{
class PDFEstimateLibraryDialog;
class PDFReportDialog;
class PDFEstimateWorksheetDialog;
class PDFMarkupColumnsDialog;

/// Markups list - a table of all comments, markups, counts and measurements
/// of the document (one row for each markup, all sheets), with the review status
/// of each of them, filters, a takeoff summary and exports to CSV and PDF.
/// Rows are synchronized with the selection of the annotations on the pages.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFMarkupsListWidget : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFMarkupsListWidget(pdf::PDFDrawWidgetProxy* proxy, QWidget* parent);
    virtual ~PDFMarkupsListWidget() override;

    /// Sets the document. The list is rebuilt, when the annotations have changed.
    void setDocument(const pdf::PDFModifiedDocument& document);

    /// Returns the markups of the document (all of them, not only the filtered ones)
    const pdf::PDFMarkupsListItems& getItems() const { return m_items; }

    /// Returns the markups passing the filters, in the displayed order
    pdf::PDFMarkupsListItems getFilteredItems() const;

    /// Returns the markups of the selected rows
    pdf::PDFMarkupsListItems getSelectedItems() const;

    /// Sets the status of the markups (one modification of the document)
    void setStatus(const std::vector<pdf::PDFObjectReference>& annotations, pdf::PDFMarkupStatus status);

    /// Sets the status of the selected markups
    void setSelectedStatus(pdf::PDFMarkupStatus status);

    /// Returns the custom columns of the document (nullptr, if there are none)
    const pdf::PDFMarkupColumnsPtr& getColumns() const { return m_columns; }

    /// Replaces the custom columns of the document (one modification of the document)
    void setColumns(const pdf::PDFMarkupColumns& columns);

    /// Adds the columns of the preset to the document
    void addColumnPreset(pdf::PDFMarkupColumnSet::Preset preset);

    /// Sets the value of an input column of the markups (one modification of the
    /// document). The value is normalized (see PDFMarkupColumnSet::normalizeValue),
    /// returns false, if it is not valid for the column. Markups, which don't use
    /// the column, are skipped.
    bool setColumnValue(const std::vector<pdf::PDFObjectReference>& annotations, const QString& columnId, const QString& value);

    /// Creates the editor of the columns of the document (owned by the caller)
    PDFMarkupColumnsDialog* createColumnsDialog();

    /// Shows the editor of the columns and applies the result
    void editColumns();

    /// Index of the first custom column in the table of the list
    static constexpr int FIRST_CUSTOM_COLUMN = pdf::PDFMarkupsList::ColumnCount;

    /// Shows the takeoff summary instead of the list (or the list)
    void setSummaryVisible(bool visible);
    bool isSummaryVisible() const;

    /// Writes the filtered markups (or their summary) to a CSV file
    bool exportCsv(const QString& fileName, bool summary, QString* errorMessage) const;

    /// Writes the PDF report of the filtered markups
    bool exportPdf(const QString& fileName, QString* errorMessage) const;

    /// Writes the takeoff workbook of the filtered markups (summary per sheet,
    /// all markups, one sheet for each sheet of the plan set) to an Excel file.
    /// If \p updateExisting is true and the file exists, the takeoff sheets of
    /// the workbook are refreshed in place and other sheets are kept.
    bool exportTakeoffXlsx(const QString& fileName, bool updateExisting, QString* errorMessage);

    /// Enables the estimating of the takeoff (the Estimate view, the exports of the
    /// estimate and the reports). The editor leaves the estimating to the estimator
    /// application and turns it off, the estimator keeps it on (default).
    void setEstimatingEnabled(bool enabled);
    bool isEstimatingEnabled() const { return m_estimatingEnabled; }

    /// Shows the priced estimate of the takeoff instead of the list (or the list)
    void setEstimateVisible(bool visible);
    bool isEstimateVisible() const;

    /// Returns the estimate of the filtered markups (priced by the price library)
    const pdf::PDFEstimate& getEstimate() const { return m_estimate; }

    /// Writes the estimate of the filtered markups to an Excel (.xlsx) or a CSV file
    bool exportEstimate(const QString& fileName, QString* errorMessage) const;

    /// Sets the file of the price library (empty means the default file of the user)
    void setEstimateLibraryFileName(const QString& fileName);
    QString getEstimateLibraryFileName() const;

    /// Creates the editor of the price library. If a line of the estimate without
    /// a price is given, a new assembly for its takeoff item is added and selected.
    /// The dialog is owned by the caller.
    PDFEstimateLibraryDialog* createPriceLibraryDialog(const pdf::PDFEstimateLine* unpricedLine = nullptr);

    /// Saves the price library and updates the estimate
    bool applyPriceLibrary(const pdf::PDFEstimateLibrary& library);

    /// Shows the editor of the price library (for the line of the estimate, see createPriceLibraryDialog)
    void editPriceLibrary(const pdf::PDFEstimateLine* unpricedLine = nullptr);

    /// Fills the model by the lines and the totals of the estimate (priced lines with
    /// their currency, lines without a price highlighted, the index of the line
    /// in the role \ref EstimateLineIndexRole, -1 for the totals)
    static void fillEstimateModel(QStandardItemModel* model, const pdf::PDFEstimate& estimate);

    /// Role of the index of the estimate line in the model of \ref fillEstimateModel
    static constexpr int EstimateLineIndexRole = Qt::UserRole;

    /// Updates the estimate (the price library has been changed)
    void updateEstimate();

    /// Sets the file of the report templates (empty means the default file of the user)
    void setReportLibraryFileName(const QString& fileName) { m_reportLibraryFileName = fileName; }

    /// Creates the dialog of the reports of the filtered markups (templates of the
    /// material list, labor summary, quantities by sheet / space / phase, estimate).
    /// The dialog is owned by the caller.
    PDFReportDialog* createReportDialog();

    /// Shows the dialog of the reports
    void showReportDialog();
    /// Creates the estimate worksheet of the document (all markups, grouped by the spaces).
    /// The dialog is owned by the caller, nullptr without a document.
    PDFEstimateWorksheetDialog* createEstimateWorksheetDialog();

    /// Writes the worksheet into the document (one undo step), nothing if it is unchanged
    void applyEstimateWorksheet(const pdf::PDFEstimateWorksheet& worksheet);

    /// Shows the estimate worksheet of the document
    void editEstimateWorksheet();

    QTableView* getTableView() const { return m_tableView; }
    QTableView* getSummaryView() const { return m_summaryView; }
    QLineEdit* getSearchEdit() const { return m_searchEdit; }
    QComboBox* getKindFilter() const { return m_kindComboBox; }
    QComboBox* getStatusFilter() const { return m_statusComboBox; }
    QComboBox* getSheetFilter() const { return m_sheetComboBox; }
    QComboBox* getSpaceFilter() const { return m_spaceComboBox; }
    QToolButton* getBySpaceButton() const { return m_bySpaceButton; }
    QToolButton* getColumnsButton() const { return m_columnsButton; }
    QStandardItemModel* getModel() const { return m_model; }

    /// Returns true, if the takeoff summary and the estimate are grouped by the spaces
    /// (the markups lie in spaces and the By Space button is checked)
    bool isGroupedBySpace() const;
    QTableView* getEstimateView() const { return m_estimateView; }
    QToolButton* getEstimateButton() const { return m_estimateButton; }
    QLabel* getEstimateTotalLabel() const { return m_estimateTotalLabel; }

    /// Function called before the context menu of the list is shown, so the
    /// application can add its commands for the selected markups
    using ContextMenuExtender = std::function<void(QMenu*, const std::vector<pdf::PDFObjectReference>&)>;
    void setContextMenuExtender(ContextMenuExtender extender) { m_contextMenuExtender = std::move(extender); }

signals:
    void documentModified(pdf::PDFModifiedDocument document);

protected:
    virtual void showEvent(QShowEvent* event) override;

private:
    void rebuild();
    void updateFilterItems();
    void updateSummary();
    void updateCountLabel();
    void applyFilter();
    void onTableSelectionChanged();
    void onAnnotationSelectionChanged();
    void onTableDoubleClicked(const QModelIndex& index);
    void onTableContextMenuRequested(const QPoint& pos);
    void onExportCsvTriggered();
    void onExportSummaryCsvTriggered();
    void onExportPdfTriggered();
    void onExportTakeoffXlsxTriggered();
    void onExportEstimateTriggered(bool excel);
    void onEstimateDoubleClicked(const QModelIndex& index);
    void showPage(QWidget* page);
    void showItem(const pdf::PDFMarkupsListItem& item);
    QString getDefaultExportFileName(const QString& suffix) const;
    bool isAccepted(const pdf::PDFMarkupsListItem& item) const;
    std::vector<int> getSelectedItemIndices() const;
    QMenu* createStatusMenu(QWidget* parent);
    void onModelItemChanged(QStandardItem* cell);
    void editSelectedColumnValue(size_t columnIndex);
    void saveDefaultColumns();
    void addDefaultColumns();

    pdf::PDFDrawWidgetProxy* m_proxy;
    const pdf::PDFDocument* m_document = nullptr;
    pdf::PDFMarkupsListItems m_items;
    pdf::PDFMarkupColumnsPtr m_columns;

    QLineEdit* m_searchEdit;
    QComboBox* m_sheetComboBox;
    QComboBox* m_spaceComboBox;
    QComboBox* m_kindComboBox;
    QComboBox* m_statusComboBox;
    QToolButton* m_statusButton;
    QToolButton* m_summaryButton;
    QToolButton* m_bySpaceButton;
    QToolButton* m_exportButton;
    QToolButton* m_columnsButton;
    QLabel* m_countLabel;
    QLabel* m_emptyLabel;
    QStackedWidget* m_stackedWidget;
    QTableView* m_tableView;
    QTableView* m_summaryView;
    QStandardItemModel* m_model;
    QSortFilterProxyModel* m_proxyModel;
    QStandardItemModel* m_summaryModel;
    QToolButton* m_estimateButton;
    std::vector<QAction*> m_estimatingActions;
    bool m_estimatingEnabled = true;
    QWidget* m_estimatePage;
    QTableView* m_estimateView;
    QStandardItemModel* m_estimateModel;
    QLabel* m_estimateTotalLabel;
    QString m_estimateLibraryFileName;
    QString m_reportLibraryFileName;
    QString m_lastTakeoffWorkbookFileName;
    pdf::PDFEstimate m_estimate;
    bool m_selectionChangeInProgress = false;
    bool m_rebuildPending = false;
    bool m_rebuilding = false;
    ContextMenuExtender m_contextMenuExtender;
};

}   // namespace pdfviewer

#endif // PDFMARKUPSLISTWIDGET_H
