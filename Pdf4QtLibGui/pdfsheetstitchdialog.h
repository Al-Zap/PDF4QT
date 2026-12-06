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

#ifndef PDFSHEETSTITCHDIALOG_H
#define PDFSHEETSTITCHDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfglobal.h"

#include <QDialog>

class QLabel;
class QLineEdit;
class QComboBox;
class QTableWidget;
class QDialogButtonBox;

namespace pdfviewer
{

/// Selection of the sheets stitched across their matchlines (Pages > Stitch Sheets):
/// the sheets with matchline notes are checked, the sheet numbers can be corrected (the
/// notes refer to them), one sheet is the base sheet (shown as it is displayed, the other
/// sheets are turned to it) and the stitched page is written into a new file.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFSheetStitchDialog : public QDialog
{
    Q_OBJECT

public:
    /// \param sheetNumbers Sheet numbers of the pages (one for each page)
    /// \param sheetNames Names of the pages shown to the user (one for each page)
    /// \param notes Sheets referred to by the matchline notes of each page (one item for each page)
    /// \param currentPageIndex Current page, it is the base sheet, if it has matchline notes
    /// \param fileName Default file name of the stitched document
    /// \param sourceFileName File name of the plan set, it is never written over
    explicit PDFSheetStitchDialog(const QStringList& sheetNumbers,
                                  const QStringList& sheetNames,
                                  const std::vector<QStringList>& notes,
                                  pdf::PDFInteger currentPageIndex,
                                  const QString& fileName,
                                  const QString& sourceFileName,
                                  QWidget* parent);

    /// Returns the checked pages, the base sheet is the first one
    std::vector<pdf::PDFInteger> getPages() const;

    /// Returns the sheet numbers of the pages returned by \p getPages
    QStringList getSheetNumbers() const;

    /// Returns the file name of the stitched document
    QString getFileName() const;

    virtual void accept() override;

private:
    enum Column
    {
        SheetColumn,
        NumberColumn,
        NotesColumn,
        ColumnCount
    };

    void updateBaseSheets();
    void updateSummary();
    std::vector<pdf::PDFInteger> getCheckedPages() const;

    QString m_sourceFileName;
    QTableWidget* m_table;
    QComboBox* m_baseSheetComboBox;
    QLineEdit* m_fileNameEdit;
    QLabel* m_summaryLabel;
    QDialogButtonBox* m_buttonBox;
    pdf::PDFInteger m_preferredBasePage;
};

}   // namespace pdfviewer

#endif // PDFSHEETSTITCHDIALOG_H
