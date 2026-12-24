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

#ifndef PDFSHEETREPLACEDIALOG_H
#define PDFSHEETREPLACEDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfsheetreplace.h"
#include "pdfoperationcontrol.h"

#include <QDialog>

#include <atomic>
#include <optional>

class QLabel;
class QLineEdit;
class QComboBox;
class QCheckBox;
class QPushButton;
class QProgressBar;
class QThread;
class QTableWidget;
class QDialogButtonBox;

namespace pdf
{
class PDFProgress;
}

namespace pdfviewer
{

/// Dialog of the replacement of the sheets by a new revision (Replace Sheets in the
/// ribbon). The user chooses the file of the new revision and the sheet of the revision
/// for each sheet of the open document. The sheets are aligned and replaced in a worker
/// thread, the markups, counts, measurements and scales stay on the sheets.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFSheetReplaceDialog : public QDialog, public pdf::PDFOperationControl
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    /// \param document Document open in the window
    /// \param currentPageIndex Displayed page (it is selected in the table)
    /// \param parent Parent widget
    explicit PDFSheetReplaceDialog(const pdf::PDFDocument* document, pdf::PDFInteger currentPageIndex, QWidget* parent);
    virtual ~PDFSheetReplaceDialog() override;

    virtual bool isOperationCancelled() const override;

    /// Opens the revision. Returns false and shows an error, if it can't be opened.
    bool setRevisionFileName(const QString& fileName);

    /// Sets the file of the document, the revision is searched in its folder first
    void setDocumentFileName(const QString& fileName) { m_documentFileName = fileName; }

    /// Settings read from the widgets
    pdf::PDFSheetReplaceSettings getSettings() const;

    /// Pairs of the sheets selected in the table
    pdf::PDFSheetReplacePairs getPairs() const;

    /// Selects the sheet of the revision (-1 = the sheet is kept) for the sheet of the document
    void setRevisionPage(pdf::PDFInteger pageIndex, pdf::PDFInteger revisionPageIndex);

    /// Pairs the sheets by their names, or in their order
    void pairByNames();
    void pairByOrder();

    /// Starts the replacement (the same as the button Replace)
    void startReplace();

    /// Returns true, while the replacement is running
    bool isRunning() const { return m_thread != nullptr; }

    /// Result of the last finished replacement
    const pdf::PDFSheetReplaceResult& getResult() const { return m_result; }

    /// Returns translated summary of the result
    QString getResultSummary() const;

    /// Returns the last error shown in the dialog
    QString getErrorMessage() const { return m_errorMessage; }

    /// Closes the dialog. A running replacement is cancelled first.
    virtual void reject() override;

signals:
    /// Emitted, when the replacement finished, failed or was cancelled
    void replaceFinished();

private:
    void browse();
    void fillTable();
    void updateUi();
    void onThreadFinished();
    void showError(const QString& errorMessage);
    void loadSettings();
    void saveSettings();
    QComboBox* getRevisionComboBox(int row) const;

    const pdf::PDFDocument* m_document;
    pdf::PDFInteger m_currentPageIndex;
    std::optional<pdf::PDFDocument> m_revision;
    QString m_revisionFileName;
    QString m_documentFileName;

    QLineEdit* m_fileEdit = nullptr;
    QPushButton* m_browseButton = nullptr;
    QComboBox* m_alignmentComboBox = nullptr;
    QCheckBox* m_moveMarkupsCheckBox = nullptr;
    QCheckBox* m_keepScaleRegionsCheckBox = nullptr;
    QCheckBox* m_recordBaselineCheckBox = nullptr;
    QTableWidget* m_table = nullptr;
    QPushButton* m_pairByNamesButton = nullptr;
    QPushButton* m_pairByOrderButton = nullptr;
    QPushButton* m_keepAllButton = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QLabel* m_statusLabel = nullptr;
    QDialogButtonBox* m_buttonBox = nullptr;
    QPushButton* m_replaceButton = nullptr;

    QString m_errorMessage;

    // Data of the running replacement
    QThread* m_thread = nullptr;
    pdf::PDFProgress* m_progress = nullptr;
    std::atomic_bool m_cancelled = false;
    pdf::PDFSheetReplaceResult m_result;
    bool m_closeAfterCancel = false;
};

}   // namespace pdfviewer

#endif // PDFSHEETREPLACEDIALOG_H
