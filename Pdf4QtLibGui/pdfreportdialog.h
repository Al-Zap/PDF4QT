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

#ifndef PDFREPORTDIALOG_H
#define PDFREPORTDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfreporttemplate.h"

#include <QDialog>

class QLabel;
class QCheckBox;
class QLineEdit;
class QComboBox;
class QTabWidget;
class QListWidget;
class QPushButton;
class QTableWidget;
class QPlainTextEdit;

namespace pdfviewer
{

/// Reports of the takeoff from templates: material list by category, labor
/// summary, quantities by sheet, space or phase, estimate. The user picks the
/// columns and the grouping of each template, the company (with the logo) and
/// the job of the header, sees the preview and writes the report as PDF,
/// Excel or CSV. The templates are kept in report-templates.json.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFReportDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    /// \param markups Markups of the report (filtered markups list)
    /// \param estimateLibrary Price library
    /// \param documentTitle Name of the drawing set
    /// \param libraryFileName File of the templates (empty = default file)
    explicit PDFReportDialog(pdf::PDFMarkupsListItems markups,
                             pdf::PDFEstimateLibrary estimateLibrary,
                             QString documentTitle,
                             QString libraryFileName,
                             QWidget* parent);
    virtual ~PDFReportDialog() override;

    const pdf::PDFReportTemplateLibrary& getLibrary() const { return m_library; }

    /// Returns the selected template, or nullptr
    const pdf::PDFReportTemplate* getCurrentTemplate() const;

    /// Selects the template with the id
    void selectTemplate(const QString& id);

    /// Adds a new template (quantities by sheet), selects it and returns its id
    QString addTemplate();

    /// Duplicates the selected template, selects the copy and returns its id
    QString duplicateTemplate();

    /// Removes the selected template
    void removeTemplate();

    /// Adds the built-in templates, which are missing
    void restoreBuiltInTemplates();

    /// Creates the report of the selected template
    pdf::PDFReport createReport() const;

    /// Writes the report of the selected template (PDF, XLSX or CSV by the extension)
    /// and saves the templates
    bool exportReport(const QString& fileName, QString* errorMessage);

    /// Sets the logo of the company (image data), empty data removes it
    void setLogo(const QByteArray& data);

    /// Sets the notice shown above the preview and written as a note into the reports
    /// (what the reports leave out), empty text removes it
    /// \param notice Text of the notice
    /// \param estimateOnly Notice of the priced reports only
    void setNotice(const QString& notice, bool estimateOnly);

    /// Saves the templates, the company and the job
    bool saveLibrary();

private:
    void updateTemplateList();
    void loadTemplate();
    void updateColumnsList();
    void updateGroupings();
    void updatePreview();
    void updateLogo();
    void onTemplateEdited();
    void onColumnsEdited();
    void onKindChanged();
    void onHeaderEdited();
    void onMoveColumn(int delta);
    void onChooseLogo();
    void onExport(const QString& suffix, const QString& filter);
    pdf::PDFReportTemplate* getCurrentTemplateForEdit();

    pdf::PDFMarkupsListItems m_markups;
    pdf::PDFEstimateLibrary m_estimateLibrary;
    QString m_documentTitle;
    QString m_libraryFileName;
    pdf::PDFReportTemplateLibrary m_library;
    bool m_updating = false;

    QListWidget* m_templateList;
    QTabWidget* m_tabWidget;
    QLineEdit* m_nameEdit;
    QLineEdit* m_titleEdit;
    QComboBox* m_kindCombo;
    QComboBox* m_groupingCombo;
    QComboBox* m_propertyCombo;
    QCheckBox* m_subtotalsCheckBox;
    QCheckBox* m_landscapeCheckBox;
    QListWidget* m_columnsList;
    QLineEdit* m_companyNameEdit;
    QPlainTextEdit* m_companyAddressEdit;
    QLabel* m_logoLabel;
    QPushButton* m_removeLogoButton;
    QLineEdit* m_jobNameEdit;
    QLineEdit* m_jobNumberEdit;
    QLineEdit* m_clientEdit;
    QLineEdit* m_locationEdit;
    QLineEdit* m_preparedByEdit;
    QPlainTextEdit* m_notesEdit;
    QTableWidget* m_previewTable;
    QLabel* m_previewLabel;
    QLabel* m_noticeLabel;
    QString m_notice;
    bool m_noticeEstimateOnly = false;
};

}   // namespace pdfviewer

#endif // PDFREPORTDIALOG_H
