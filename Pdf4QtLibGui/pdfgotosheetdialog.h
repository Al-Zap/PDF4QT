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

#ifndef PDFGOTOSHEETDIALOG_H
#define PDFGOTOSHEETDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfglobal.h"

#include <QDialog>
#include <QStringList>

#include <vector>

class QLineEdit;
class QTreeWidget;
class QLabel;

namespace pdfviewer
{

/// Go to Sheet: the sheet is picked by typing a part of its number or name
/// (E-101, lighting, 12 for the page number), the list of the sheets is filtered
/// while typing and Enter goes to the best match.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFGoToSheetDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    /// \param sheetNames Name of each page (see PDFMarkupsList::getSheetNames)
    /// \param currentPage Index of the displayed page
    /// \param parent Parent widget
    explicit PDFGoToSheetDialog(const QStringList& sheetNames, pdf::PDFInteger currentPage, QWidget* parent);

    /// Returns the index of the picked page, or -1
    pdf::PDFInteger getSelectedPage() const;

    /// Returns the indices of the pages matching the typed text, the best match first.
    /// An empty text returns all pages in their order. A sheet number is found
    /// without its dashes, dots and spaces (e101 finds E-101), a number alone finds
    /// also the page of the number, more words must all be found in the name.
    static std::vector<pdf::PDFInteger> findSheets(const QStringList& sheetNames, const QString& text);

    /// Returns true, if some page has a name of its own (a page label with letters
    /// or a bookmark), false when all sheets are only numbered pages
    static bool hasSheetNames(const QStringList& sheetNames);

    /// Sets a hint shown below the list (for example how to name the sheets);
    /// an empty text hides it
    void setHint(const QString& hint);

    virtual bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void updateList();
    void onItemActivated();

    QStringList m_sheetNames;
    pdf::PDFInteger m_currentPage;
    QLineEdit* m_edit;
    QTreeWidget* m_list;
    QLabel* m_statusLabel;
    QLabel* m_hintLabel;
};

}   // namespace pdfviewer

#endif // PDFGOTOSHEETDIALOG_H
