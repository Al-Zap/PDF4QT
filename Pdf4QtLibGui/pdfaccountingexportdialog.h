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

#ifndef PDFACCOUNTINGEXPORTDIALOG_H
#define PDFACCOUNTINGEXPORTDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfaccountingexport.h"

#include <QDialog>

class QLabel;
class QLineEdit;
class QComboBox;
class QCheckBox;
class QDateEdit;
class QTableWidget;

namespace pdfviewer
{

/// Export of the bid of the estimate worksheet into QuickBooks (Desktop IIF, Online CSV)
/// and Buildertrend, with a preview of the exported lines
class PDF4QTLIBGUILIBSHARED_EXPORT PDFAccountingExportDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    explicit PDFAccountingExportDialog(const pdf::PDFWorksheetResult& result, const pdf::PDFWorksheetJob& job, QWidget* parent);
    virtual ~PDFAccountingExportDialog() override;

    pdf::PDFAccountingExportSettings getSettings() const;
    void setSettings(const pdf::PDFAccountingExportSettings& settings);

    /// Sets the file name offered for the export, without the suffix
    void setDefaultFileName(const QString& fileName) { m_defaultFileName = fileName; }

    /// Writes the file of the chosen format (the settings are remembered)
    bool exportFile(const QString& fileName, QString* errorMessage);

private:
    void updateUi();
    void onExport();

    pdf::PDFWorksheetResult m_result;
    pdf::PDFWorksheetJob m_job;
    QString m_defaultFileName;

    QComboBox* m_formatComboBox = nullptr;
    QLabel* m_descriptionLabel = nullptr;
    QLineEdit* m_customerEdit = nullptr;
    QLineEdit* m_numberEdit = nullptr;
    QDateEdit* m_dateEdit = nullptr;
    QLineEdit* m_incomeAccountEdit = nullptr;
    QLineEdit* m_expenseAccountEdit = nullptr;
    QLineEdit* m_costCodeEdit = nullptr;
    QCheckBox* m_markupsAsLinesCheckBox = nullptr;
    QTableWidget* m_previewTable = nullptr;
    QLabel* m_totalLabel = nullptr;
};

}   // namespace pdfviewer

#endif // PDFACCOUNTINGEXPORTDIALOG_H
