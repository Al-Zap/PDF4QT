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


#ifndef PDFREVISIONCHANGESDIALOG_H
#define PDFREVISIONCHANGESDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfrevisionchanges.h"
#include "pdfdocument.h"
#include "pdfoperationcontrol.h"
#include "pdfestimate.h"
#include "pdfoutputfilecheck.h"

#include <QDialog>

#include <atomic>
#include <functional>
#include <optional>

class QLabel;
class QComboBox;
class QCheckBox;
class QTabWidget;
class QPushButton;
class QToolButton;
class QProgressBar;
class QTableWidget;
class QThread;

namespace pdf
{
class PDFDrawWidgetProxy;
class PDFProgress;
}

namespace pdfviewer
{

/// Revision Changes (ribbon Markup > Revisions): quantities of the takeoff compared
/// with a baseline recorded in the document (before Replace Sheets, or by the user),
/// or with the takeoff of another file. Shows the old and the new quantity of each
/// item, the changes of each sheet, the cost of the change by the price library and
/// the markups lying in the changed areas of the drawings (double-click shows the
/// markup). Exports the change order report (PDF, Excel, CSV) and adds revision
/// clouds around the changed areas. The dialog is not modal, the document of the
/// window is set by \ref setDocument after each change.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFRevisionChangesDialog : public QDialog, public pdf::PDFOperationControl
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    /// \param proxy Proxy of the draw widget (markups are shown in it, can be nullptr)
    /// \param title Title of the reports (name of the document)
    /// \param parent Parent widget
    explicit PDFRevisionChangesDialog(pdf::PDFDrawWidgetProxy* proxy, const QString& title, QWidget* parent);
    virtual ~PDFRevisionChangesDialog() override;

    virtual bool isOperationCancelled() const override;

    /// Sets the document of the window (the comparison is updated)
    void setDocument(const pdf::PDFDocument* document);

    /// Sets the price library (by default the library of the user is loaded)
    void setEstimateLibrary(const pdf::PDFEstimateLibrary& library);

    /// Baselines stored in the document
    const pdf::PDFTakeoffBaselines& getBaselines() const { return m_baselines; }

    /// Sets the check of the file of the report (the open documents are not overwritten)
    void setOutputFileCheck(PDFOutputFileCheck check) { m_outputFileCheck = std::move(check); }

    /// Selects the baseline with the identifier (stored, or of a compared file)
    bool selectBaseline(const QString& id);

    /// Returns the selected baseline (nullptr = none)
    const pdf::PDFTakeoffBaseline* getSelectedBaseline() const;

    /// Records the current takeoff as a new baseline (the document is modified)
    void recordBaseline(const QString& name);

    /// Removes the selected baseline from the document
    void removeSelectedBaseline();

    /// Compares the takeoff with the takeoff of another file (in a worker thread,
    /// \ref comparisonFinished is emitted at the end). Returns false, if the file
    /// can't be opened.
    bool compareWithFile(const QString& fileName);

    /// Returns true, while the file is compared
    bool isRunning() const { return m_thread != nullptr; }

    /// Adds the revision clouds around the changed areas of the selected baseline
    /// (the document is modified). Returns the count of the clouds.
    int addChangeClouds();

    /// Current comparison
    const pdf::PDFRevisionComparison& getComparison() const { return m_comparison; }

    /// Writes the comparison into the file (PDF report, Excel workbook or CSV by the suffix)
    bool exportFile(const QString& fileName, QString* errorMessage) const;

    /// Shows the markup to review of the row in the view and selects it
    void showReviewMarkup(int row);

    /// Last error shown in the dialog
    QString getErrorMessage() const { return m_errorMessage; }

    virtual void reject() override;

signals:
    /// The document was modified (baseline recorded or removed, clouds added)
    void documentModified(pdf::PDFModifiedDocument document);

    /// The comparison with a file finished
    void comparisonFinished();

private:
    void updateBaselines();
    void updateComparison();
    void updateUi();
    void fillTables();
    void showError(const QString& errorMessage);
    void onRecordClicked();
    void onOtherFileClicked();
    void onExportClicked();
    void onThreadFinished();
    void modify(const std::function<void(pdf::PDFDocumentBuilder*)>& function);

    pdf::PDFDrawWidgetProxy* m_proxy;
    QString m_title;
    PDFOutputFileCheck m_outputFileCheck;
    const pdf::PDFDocument* m_document = nullptr;
    std::optional<pdf::PDFEstimateLibrary> m_estimateLibrary;
    pdf::PDFTakeoffBaselines m_baselines;
    std::optional<pdf::PDFTakeoffBaseline> m_fileBaseline;
    QString m_selectedId;
    pdf::PDFRevisionComparison m_comparison;
    QString m_errorMessage;

    QComboBox* m_baselineComboBox = nullptr;
    QPushButton* m_recordButton = nullptr;
    QPushButton* m_removeButton = nullptr;
    QPushButton* m_otherFileButton = nullptr;
    QCheckBox* m_changedOnlyCheckBox = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QLabel* m_statusLabel = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QTabWidget* m_tabWidget = nullptr;
    QTableWidget* m_totalsTable = nullptr;
    QTableWidget* m_sheetsTable = nullptr;
    QTableWidget* m_reviewTable = nullptr;
    QPushButton* m_cloudsButton = nullptr;
    QPushButton* m_exportButton = nullptr;

    // Comparison with another file
    QThread* m_thread = nullptr;
    pdf::PDFProgress* m_progress = nullptr;
    std::atomic_bool m_cancelled = false;
    std::optional<pdf::PDFDocument> m_otherDocument;
    QString m_otherFileName;
    pdf::PDFTakeoffBaseline m_threadBaseline;
    QString m_threadError;
    bool m_closeAfterCancel = false;
};

}   // namespace pdfviewer

#endif // PDFREVISIONCHANGESDIALOG_H
