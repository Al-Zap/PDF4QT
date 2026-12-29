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

#ifndef PDFESTIMATEWORKSHEETDIALOG_H
#define PDFESTIMATEWORKSHEETDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfestimateworksheet.h"

#include <QDialog>

#include "pdfquotecheck.h"

#include <array>
#include <optional>
#include <set>

class QLabel;
class QLineEdit;
class QComboBox;
class QSpinBox;
class QCheckBox;
class QTreeView;
class QTabWidget;
class QTextEdit;
class QPushButton;
class QTableWidget;
class QDoubleSpinBox;
class QStandardItem;
class QStandardItemModel;

namespace pdfviewer
{

/// Editable estimate worksheet of a job: the lines of the estimate of the takeoff
/// in a tree grouped by the takeoff item, space, phase, category or alternate, with
/// quantities and unit costs of the job, excluded lines, lines not on the plan,
/// alternates, markups, the bid summary, the proposal letter and the workbook.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFEstimateWorksheetDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    enum Column
    {
        DescriptionColumn,
        CategoryColumn,
        QuantityColumn,
        UnitColumn,
        UnitCostColumn,
        TotalColumn,
        PhaseColumn,
        AlternateColumn,
        NoteColumn,
        ColumnCount
    };

    /// Role of the index of the row of the worksheet result (-1 for a group)
    static constexpr int RowIndexRole = Qt::UserRole + 1;

    explicit PDFEstimateWorksheetDialog(pdf::PDFEstimate estimate,
                                        pdf::PDFEstimateWorksheet worksheet,
                                        pdf::PDFEstimateLibrary library,
                                        QWidget* parent);
    virtual ~PDFEstimateWorksheetDialog() override;

    /// Worksheet with the changes of the user
    pdf::PDFEstimateWorksheet getWorksheet() const;

    /// Returns true, if the job details were changed in the dialog
    bool isModified() const;

    /// Asks to keep the changes, when there are any (Escape, Cancel, close button)
    virtual void reject() override;

    /// Remembers the size of the window
    virtual void done(int result) override;

    /// Undo and redo of the changes of the lines, rates and alternates. The texts of the job
    /// have the undo of their edits.
    bool canUndo() const { return m_undoIndex > 0; }
    bool canRedo() const { return m_undoIndex + 1 < m_undoStates.size(); }
    void undo();
    void redo();

    /// Maximal count of the changes, which can be undone
    static constexpr size_t MAX_UNDO_STEPS = 200;

    QLabel* getMessageLabel() const { return m_messageLabel; }

    const pdf::PDFWorksheetResult& getResult() const { return m_result; }

    /// Sets the estimate of the takeoff, which was changed, while the dialog is open. The
    /// changes made in the dialog stay. A cell being edited is not interrupted, the new
    /// estimate is shown, when the editing ends.
    void setEstimate(pdf::PDFEstimate estimate);

    QTreeView* getView() const { return m_view; }
    QStandardItemModel* getModel() const { return m_model; }

    void setGrouping(pdf::PDFWorksheetGrouping grouping);

    /// Adds a line, which is not on the plan, and returns its id
    QString addExtraLine(pdf::PDFWorksheetExtraLine line);

    /// Adds a line of a cost item of the price library
    QString addLibraryItem(const QString& itemId);

    /// Removes the line, which is not on the plan
    void removeExtraLine(const QString& id);

    /// Sets the quantity of the row of the result (NaN = quantity of the takeoff)
    void setQuantity(int rowIndex, pdf::PDFReal quantity);

    /// Sets the unit cost of the row of the result (NaN = unit cost of the library)
    void setUnitCost(int rowIndex, pdf::PDFReal unitCost);

    void setExcluded(int rowIndex, bool excluded);
    void setPhase(int rowIndex, const QString& phase);
    void setAlternate(int rowIndex, const QString& alternateId);

    /// Removes the changes of the row of the takeoff (quantity, unit cost, exclusion, phase, alternate, note)
    void resetRow(int rowIndex);

    /// Sets the not-to-exceed quantity of the takeoff label in the quote (NaN or 0 removes it)
    void setNotToExceed(const QString& label, pdf::PDFReal quantity);

    /// Adds an alternate and returns its id
    QString addAlternate(const QString& name, bool deduct, bool option = false);

    /// Returns the row of the model of the row of the result
    QModelIndex findIndex(int rowIndex, int column) const;

    /// Selects and shows the row of the worksheet of the line of the estimate, of the line not
    /// on the plan (by its id) or of a small job rule (by its key). Returns false, if there is none.
    bool selectRow(int estimateLineIndex, const QString& extraLineId = QString(), const QString& rowKey = QString());

    bool exportXlsx(const QString& fileName, QString* errorMessage) const;
    bool exportProposal(const QString& fileName, QString* errorMessage, bool draft = false) const;

    /// Job of the quote: the job with the standard wording of the price library in its empty texts
    pdf::PDFWorksheetJob getQuoteJob() const;

    /// Text of the quote to paste into QuickBooks
    QString getQuoteText() const;

    /// Copies the standard wording of the price library into the empty texts of the job
    void insertStandardWording();

    /// Sets what the check of the quote before sending knows besides the worksheet
    /// (pole counts, plan review, past quotes)
    void setQuoteCheckInputs(pdf::PDFQuoteCheckInputs inputs) { m_checkInputs = std::move(inputs); }

    /// Sets the directory of the job, where the exported files are offered to be saved
    /// (otherwise the documents of the user)
    void setExportDirectory(const QString& directory) { m_exportDirectory = directory; }

    /// Returns the file name offered for an export: name of the project and the suffix (" Bid.xlsx")
    /// in the export directory
    QString getDefaultExportFileName(const QString& suffix) const;

    /// Checks the quote before it is sent
    pdf::PDFQuoteCheckIssues checkQuote() const;

    /// Records the quote in the history of the sent quotes
    void recordSentQuote(const QDate& date);

protected:
    virtual void keyPressEvent(QKeyEvent* event) override;

private:
    void createWorksheetPage(QTabWidget* tabWidget);
    void createMarkupsPage(QTabWidget* tabWidget);
    void createJobPage(QTabWidget* tabWidget);
    void createSummaryPage(QTabWidget* tabWidget);

    void recalculate();
    void applyPendingEstimate();
    void addUndoState();
    void restoreUndoState(size_t index);
    void updateUndoButtons();
    void showInvalidNumber(const QString& text);
    void updateView();
    void updateAlternates();
    void updateSummary();
    void loadRates();
    void saveRates();
    void saveJob();

    void onItemChanged(QStandardItem* item);
    void onAddLine();
    void onAddFromLibrary();
    void onRemoveLine();
    void onResetRows();
    void onExportXlsx();
    void onExportProposal();
    void onContextMenu(const QPoint& point);

    std::vector<int> getSelectedRows() const;
    const pdf::PDFWorksheetRow* getRow(int rowIndex) const;
    QString getAlternateName(const QString& id) const;
    QString getAlternateId(const QString& name) const;
    QString getNewAlternateName(const QString& pattern) const;
    QString getOriginalNote(const pdf::PDFWorksheetRow& row) const;

    static bool parseNumber(const QString& text, pdf::PDFReal& value);

    pdf::PDFEstimate m_estimate;
    std::optional<pdf::PDFEstimate> m_pendingEstimate;  ///< Changed estimate, which waits for the end of the editing of a cell
    pdf::PDFEstimateWorksheet m_worksheet;
    pdf::PDFEstimateWorksheet m_originalWorksheet;  ///< Worksheet as the dialog was opened
    std::vector<pdf::PDFEstimateWorksheet> m_undoStates;    ///< Worksheets without the texts of the job, the first one is the opened one
    size_t m_undoIndex = 0;                         ///< Index of the shown state
    const QObject* m_undoSource = nullptr;          ///< Rate, which is being changed (nullptr for the other changes)
    const QObject* m_lastUndoSource = nullptr;      ///< Rate changed by the last state, its next steps are the same change
    pdf::PDFEstimateLibrary m_library;
    pdf::PDFWorksheetResult m_result;
    pdf::PDFWorksheetGrouping m_grouping = pdf::PDFWorksheetGrouping::Item;
    std::set<QString> m_collapsedGroups;
    bool m_updating = false;

    QComboBox* m_groupingComboBox = nullptr;
    QTreeView* m_view = nullptr;
    QStandardItemModel* m_model = nullptr;
    QLabel* m_totalLabel = nullptr;
    QLabel* m_messageLabel = nullptr;
    QPushButton* m_undoButton = nullptr;
    QPushButton* m_redoButton = nullptr;

    std::array<QDoubleSpinBox*, size_t(pdf::PDFCostCategory::LastCategory)> m_categoryMarkupSpinBoxes = { };
    QDoubleSpinBox* m_taxSpinBox = nullptr;
    QDoubleSpinBox* m_overheadSpinBox = nullptr;
    QDoubleSpinBox* m_contingencySpinBox = nullptr;
    QDoubleSpinBox* m_bondSpinBox = nullptr;
    QTableWidget* m_alternatesTable = nullptr;

    QLineEdit* m_projectNameEdit = nullptr;
    QLineEdit* m_projectAddressEdit = nullptr;
    QLineEdit* m_clientEdit = nullptr;
    QTextEdit* m_clientAddressEdit = nullptr;
    QLineEdit* m_attentionEdit = nullptr;
    QLineEdit* m_companyEdit = nullptr;
    QTextEdit* m_companyAddressEdit = nullptr;
    QLineEdit* m_estimatorEdit = nullptr;
    QLineEdit* m_bidDateEdit = nullptr;
    QTextEdit* m_scopeEdit = nullptr;
    QTextEdit* m_inclusionsEdit = nullptr;
    QTextEdit* m_exclusionsEdit = nullptr;
    QSpinBox* m_validitySpinBox = nullptr;
    QCheckBox* m_itemizedCheckBox = nullptr;
    QCheckBox* m_lumpSumCheckBox = nullptr;
    QLineEdit* m_drawingsEdit = nullptr;
    QLineEdit* m_revisionEdit = nullptr;
    QTextEdit* m_introEdit = nullptr;
    QTextEdit* m_assumptionsEdit = nullptr;
    QTextEdit* m_termsEdit = nullptr;
    QSpinBox* m_mobilizationsSpinBox = nullptr;
    QTextEdit* m_addendaEdit = nullptr;
    QCheckBox* m_addendaReviewedCheckBox = nullptr;
    QTextEdit* m_openQuestionsEdit = nullptr;
    pdf::PDFQuoteCheckInputs m_checkInputs;
    QString m_exportDirectory;

    QTableWidget* m_summaryTable = nullptr;
};

}   // namespace pdfviewer

#endif // PDFESTIMATEWORKSHEETDIALOG_H
