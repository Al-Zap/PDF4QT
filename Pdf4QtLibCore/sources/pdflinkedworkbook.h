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


#ifndef PDFLINKEDWORKBOOK_H
#define PDFLINKEDWORKBOOK_H

#include "pdfglobal.h"
#include "pdfxlsxwriter.h"

#include <QString>

namespace pdf
{
class PDFDocument;
class PDFDocumentBuilder;

/// Excel workbook linked to the document. The link is stored in the catalog
/// entry PDF4QT_LinkedWorkbook (F = path relative to the document, FA = absolute
/// path, Auto = update when the document is saved), so it travels with the
/// document. The workbook gets the takeoff sheets of all markups of the
/// document (\ref PDFMarkupsList::createTakeoffWorkbook) with a named cell for
/// each item; the existing workbook is updated in place, so the user's own
/// sheets (bid, pricing) with formulas over the named cells are kept and
/// recalculated, when the workbook is opened.
struct PDF4QTLIBCORESHARED_EXPORT PDFLinkedWorkbookSettings
{
    QString fileName;           ///< Absolute file name of the workbook
    bool updateOnSave = true;   ///< Update the workbook, when the document is saved

    bool isValid() const { return !fileName.isEmpty(); }
    bool operator==(const PDFLinkedWorkbookSettings&) const = default;
};

class PDF4QTLIBCORESHARED_EXPORT PDFLinkedWorkbook
{
public:
    PDFLinkedWorkbook() = delete;

    static constexpr const char* LINK_KEY = "PDF4QT_LinkedWorkbook";

    /// Returns the workbook linked to the document (invalid settings, when there is none).
    /// The relative path is resolved against the folder of the document; when the
    /// workbook is not found there, the absolute path is used, if that file exists.
    /// \param document Document
    /// \param documentFileName File name of the document (can be empty)
    static PDFLinkedWorkbookSettings getLink(const PDFDocument* document, const QString& documentFileName);

    /// Sets the link of the document. Invalid settings remove the link.
    /// \param builder Builder of the modified document
    /// \param settings Linked workbook
    /// \param documentFileName File name of the document (can be empty, then only the absolute path is stored)
    static void setLink(PDFDocumentBuilder* builder, const PDFLinkedWorkbookSettings& settings, const QString& documentFileName);

    /// Creates the takeoff sheets of all markups of the document
    /// \param document Document
    /// \param documentFileName File name of the document (title, when the document has none)
    static PDFXlsxWorkbook createWorkbook(const PDFDocument* document, const QString& documentFileName);

    /// Writes the takeoff into the workbook: an existing workbook is updated in
    /// place, otherwise a new workbook is created.
    /// \param document Document
    /// \param documentFileName File name of the document
    /// \param workbookFileName File name of the workbook
    /// \param errorMessage Error message
    /// \param[out] created Set to true, when a new workbook was created
    /// \returns true, if the workbook was written
    static bool write(const PDFDocument* document,
                      const QString& documentFileName,
                      const QString& workbookFileName,
                      QString* errorMessage,
                      bool* created = nullptr);
};

}   // namespace pdf

#endif // PDFLINKEDWORKBOOK_H
