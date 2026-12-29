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

#ifndef PDFBIDLOGDIALOG_H
#define PDFBIDLOGDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfbidlog.h"

#include <QDialog>

class QLabel;
class QComboBox;
class QPushButton;
class QTableWidget;

namespace pdfviewer
{

/// Bid log (File > Bid Log of PDF4QT Estimator): the jobs of the estimator and the bids
/// typed by the user with their due dates, amounts and outcomes. Bids being prepared are
/// first, by their due date (overdue bids red, bids due within a week bold); the status of
/// a bid is picked in its row, the other cells are changed by typing. Open Job closes
/// the dialog and tells the window, which job to open.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFBidLogDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    /// What bids are listed
    enum class Filter
    {
        Open,       ///< Bids being prepared and bids with the customer
        All,
        Won,
        Lost
    };

    enum Column
    {
        ColumnProject,
        ColumnClient,
        ColumnDue,
        ColumnAmount,
        ColumnStatus,
        ColumnSent,
        ColumnDecided,
        ColumnNotes,
        ColumnCount
    };

    /// \param log Bid log
    /// \param parent Parent widget
    /// \param today Today (the tests give another day)
    explicit PDFBidLogDialog(const pdf::PDFBidLog& log, QWidget* parent, const QDate& today = QDate::currentDate());
    virtual ~PDFBidLogDialog() override;

    /// Returns the log, which the dialog was opened with
    const pdf::PDFBidLog& getOriginalLog() const { return m_originalLog; }

    /// Returns the log as it was changed
    const pdf::PDFBidLog& getLog() const { return m_log; }

    /// Returns true, if the log has been changed
    bool isModified() const { return m_isModified; }

    /// Returns the job picked by Open Job (empty, if the dialog was closed)
    QString getJobFileToOpen() const { return m_jobFileToOpen; }

    void setFilter(Filter filter);
    Filter getFilter() const;

    /// Returns the id of the bid of the row
    QString getEntryId(int row) const;

    /// Adds a bid typed by the user and starts editing its project
    void addBid();

    /// Removes the bid of the selected row (the job file is not touched)
    void removeSelectedBid();

    /// Writes the log into a CSV file
    bool exportCsv(const QString& fileName, QString* errorMessage) const;

private:
    void fillTable();
    void updateYears();
    void updateSummary();
    void updateButtons();
    void onItemChanged(int row, int column);
    void onStatusChanged(const QString& id, int statusIndex);
    void onOpenJobClicked();
    void onExportClicked();
    QString formatDate(const QDate& date) const;

    pdf::PDFBidLog m_originalLog;
    pdf::PDFBidLog m_log;
    QDate m_today;
    bool m_isModified = false;
    bool m_isUpdating = false;
    QString m_jobFileToOpen;

    QComboBox* m_filterComboBox;
    QComboBox* m_yearComboBox;
    QTableWidget* m_table;
    QLabel* m_summaryLabel;
    QPushButton* m_addButton;
    QPushButton* m_removeButton;
    QPushButton* m_openJobButton;
    QPushButton* m_exportButton;
};

}   // namespace pdfviewer

#endif // PDFBIDLOGDIALOG_H
