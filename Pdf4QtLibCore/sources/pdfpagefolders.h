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

#ifndef PDFPAGEFOLDERS_H
#define PDFPAGEFOLDERS_H

#include "pdfdocument.h"

#include <QCoreApplication>

namespace pdf
{
class PDFOutlineItem;
class PDFTextLayoutStorage;

/// Page folders (the Pages tab of a takeoff program): sheets of a plan set grouped
/// in named folders, such as Electrical, Civil or Phase 1. The folders are the
/// bookmarks of the document, so other PDF applications show them too: a folder
/// is a bookmark at the top level of the outline holding the bookmarks of its
/// sheets. A sheet is in a folder, when a bookmark of the folder goes to it.
///
/// Moving a page into a folder moves its bookmark (the sheet bookmark written by
/// Name Sheets, or a bookmark found in another folder), otherwise a new bookmark
/// named by the page label is created. Bookmarks of a folder are kept in the
/// order of their pages. Folders written here have no destination of their own
/// and are bold.
class PDF4QTLIBCORESHARED_EXPORT PDFPageFolders
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFPageFolders)

public:
    PDFPageFolders() = delete;

    struct Folder
    {
        QString name;
        std::vector<PDFInteger> pages; ///< Pages of the folder (sorted, unique)
    };

    using Folders = std::vector<Folder>;

    /// Returns the folders of the document (in the order of the outline)
    static Folders getFolders(const PDFDocument* document);

    /// Returns pages, which are not in any folder
    static std::vector<PDFInteger> getUnfiledPages(const PDFDocument* document, const Folders& folders);

    /// Moves the pages into the folder (created at the end of the outline, if it does
    /// not exist; names are compared without case). Bookmarks of the pages in other
    /// folders are moved, so a page is in one folder only.
    /// \returns Modified document, or the same document, if nothing changed
    static PDFDocument moveToFolder(const PDFDocument& document, std::vector<PDFInteger> pages, const QString& folderName);

    /// Takes the pages out of their folders: their bookmarks go to the top level
    /// after the folders. Folders left without bookmarks are removed.
    static PDFDocument removeFromFolders(const PDFDocument& document, std::vector<PDFInteger> pages);

    /// Renames the folder (no change, when the new name is empty or used by another folder)
    static PDFDocument renameFolder(const PDFDocument& document, const QString& folderName, const QString& newName);

    /// Removes the folder, its bookmarks go to the top level in its place
    static PDFDocument removeFolder(const PDFDocument& document, const QString& folderName);

    /// Returns discipline of a sheet number by the prefix of the US National CAD
    /// Standard (E-101 Electrical, C2.1 Civil, L-100 Landscape, ...) and common
    /// prefixes of site lighting plans (LT-1 Lighting, SL-1 Site Lighting).
    /// Returns empty string, if the number has no known prefix.
    static QString getDiscipline(const QString& sheetNumber);

    /// Returns sheet numbers of the pages from the page labels (AutoCAD page labels
    /// are split into the number and the title, labels without letters give nothing).
    /// When the text of the pages is given, the numbers of the pages without such
    /// a label are read from the title blocks (PDFSheetNames).
    static std::vector<QString> getSheetNumbers(const PDFDocument* document, const PDFTextLayoutStorage* storage = nullptr);

    /// Moves the pages into folders by the disciplines of their sheet numbers.
    /// Pages without a known discipline stay where they are.
    /// \param sheetNumbers Sheet numbers of the pages (one for each page)
    static PDFDocument createDisciplineFolders(const PDFDocument& document, const std::vector<QString>& sheetNumbers);

    /// Returns true, if the item of the outline is a folder (top level item with
    /// bookmarks of pages under it). The default bookmarks of CAD applications
    /// (Sheets and Views with the layouts) are no folder.
    static bool isFolder(const PDFDocument* document, const PDFOutlineItem* item);
};

}   // namespace pdf

#endif // PDFPAGEFOLDERS_H
