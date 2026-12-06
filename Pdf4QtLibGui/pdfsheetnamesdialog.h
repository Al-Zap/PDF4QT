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

#ifndef PDFSHEETNAMESDIALOG_H
#define PDFSHEETNAMESDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfsheetnames.h"

#include <QDialog>

class QLabel;
class QCheckBox;
class QComboBox;
class QTableWidget;
class QDialogButtonBox;

namespace pdfviewer
{

/// Shows the sheet numbers and titles found on the pages, they can be corrected
/// (an empty name leaves the sheet out), and the names are written as page labels
/// and bookmarks. Selecting a row shows its page.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFSheetNamesDialog : public QDialog
{
    Q_OBJECT

public:
    /// \param names Names found on the pages
    /// \param pageLabels Current labels of the pages (shown in the table)
    /// \param bookmarkMode Default mode of the bookmarks
    explicit PDFSheetNamesDialog(const pdf::PDFSheetNames::SheetNames& names,
                                 const QStringList& pageLabels,
                                 pdf::PDFSheetNames::BookmarkMode bookmarkMode,
                                 QWidget* parent);

    /// Returns the names as they are in the table
    pdf::PDFSheetNames::SheetNames getSheetNames() const;

    /// Returns the settings chosen by the user
    pdf::PDFSheetNames::Settings getSettings() const;

signals:
    /// The user selected a row, the page should be shown
    void pageSelected(pdf::PDFInteger pageIndex);

private:
    enum Column
    {
        PageColumn,
        NumberColumn,
        TitleColumn,
        SourceColumn,
        ColumnCount
    };

    void updateSummary();
    static QString getSourceText(const pdf::PDFSheetNames::SheetName& name);

    pdf::PDFSheetNames::SheetNames m_names;
    QTableWidget* m_table;
    QCheckBox* m_pageLabelsCheckBox;
    QComboBox* m_bookmarksComboBox;
    QLabel* m_summaryLabel;
    QDialogButtonBox* m_buttonBox;
};

}   // namespace pdfviewer

#endif // PDFSHEETNAMESDIALOG_H
