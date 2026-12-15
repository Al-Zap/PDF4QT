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

#ifndef PDFSHEETNAMES_H
#define PDFSHEETNAMES_H

#include "pdfdocument.h"
#include "pdftextlayout.h"

#include <QRectF>
#include <QStringList>

namespace pdf
{
class PDFDocumentBuilder;

/// Names of the sheets of a plan set: the sheet number (E-101) and the sheet title
/// (SITE LIGHTING PLAN) of each page, read from the title blocks and from the page
/// labels (AutoCAD writes the names of the layouts into them). The names can be
/// written into the document as page labels (the sheet numbers) and bookmarks
/// (number and title), so the counts, the markups list, the exports and the legends
/// show the sheet names instead of the page numbers.
class PDF4QTLIBCORESHARED_EXPORT PDFSheetNames
{
public:
    PDFSheetNames() = delete;

    /// Where a part of the name was found
    enum class Source
    {
        None,
        PageLabel,
        TitleBlock,
        User,
        References,     ///< Number deduced from the references of the sheets to each other (matchlines)
        Heading         ///< Heading of the drawing added to a title shared by more sheets
    };

    /// Name of one sheet
    struct SheetName
    {
        QString number;                         ///< Sheet number, empty, if not known
        QString title;                          ///< Sheet title, empty, if not known
        Source numberSource = Source::None;
        Source titleSource = Source::None;

        /// Returns the number and the title joined by a space ("E-101 SITE LIGHTING PLAN")
        QString getName() const { return QStringList({ number.trimmed(), title.trimmed() }).join(QChar(' ')).trimmed(); }
    };
    using SheetNames = std::vector<SheetName>;

    /// What happens to the bookmarks of the document
    enum class BookmarkMode
    {
        Keep,       ///< Bookmarks are not changed
        InFront,    ///< Sheet bookmarks are put in front of the existing bookmarks
        Replace     ///< Bookmarks are replaced by the sheet bookmarks
    };

    struct Settings
    {
        bool setPageLabels = true;              ///< Page labels are the sheet numbers
        BookmarkMode bookmarkMode = BookmarkMode::InFront;
    };

    /// Finds the names of the sheets
    /// \param document Document
    /// \param storage Text layouts of all pages of the document
    static SheetNames findSheetNames(const PDFDocument* document, const PDFTextLayoutStorage& storage);

    /// Finds the sheet title in the title block of a page (the text of the largest
    /// size with a word of a sheet title, like PLAN or DETAILS, or the text below
    /// a SHEET TITLE label, in the right strip or in the bottom right corner of the
    /// page as it is displayed; lines of the same title are joined)
    /// \param page Page
    /// \param layout Text layout of the page
    /// \param number Sheet number of the page (it is not a title)
    static QString findTitle(const PDFPage* page, const PDFTextLayout& layout, const QString& number);

    /// Finds the headings of the drawings outside of the title block (short lines ending
    /// by a word like SCHEDULE, DETAIL or SUMMARY: Luminaire Schedule, Light Base Detail),
    /// the largest first, then from the top of the displayed page
    static QStringList findHeadings(const PDFPage* page, const PDFTextLayout& layout);

    /// Finds the sheet number written after a label in the title block ("SHEET 2"),
    /// used for title blocks, whose sheet numbers are plain numbers
    /// \param fontSize Font size of the found number (optional)
    static QString findLabeledNumber(const PDFPage* page, const PDFTextLayout& layout, qreal* fontSize = nullptr);

    /// Splits a page label into the sheet number and the title. AutoCAD writes
    /// the index of the layout and its name ("[1] Light LT-1", "[3] 5 DEMOLITION PLAN").
    /// Plain page numbers and default layout names (Layout1, Model) give nothing.
    static void parsePageLabel(const QString& label, QString& number, QString& title);

    /// Returns true, if the title contains a word typical of sheet titles (PLAN, DETAILS, ...)
    static bool hasTitleWord(const QString& text);

    /// Returns the bookmark mode, which fits the document: the bookmarks are replaced,
    /// if the document has none or only the default bookmarks of CAD applications
    /// (Sheets and Views, Layout1), otherwise the sheet bookmarks are put in front.
    static BookmarkMode getDefaultBookmarkMode(const PDFDocument* document);

    /// Writes the page labels and the bookmarks into the document
    /// \param builder Builder of the modified document
    /// \param document Original document
    /// \param names Names of the sheets (one item for each page)
    /// \param settings Settings
    static void apply(PDFDocumentBuilder* builder, const PDFDocument* document, const SheetNames& names, const Settings& settings);

    /// Returns index of the page, which the bookmark goes to, or -1 (bookmarks with
    /// other actions, named destinations not found, invalid pages)
    static PDFInteger getDestinationPageIndex(const PDFDocument* document, const PDFOutlineItem* item);

    /// Returns true, if the title is a default bookmark of a CAD application (Sheets and Views, Layout1, Model)
    static bool isGenericBookmark(const QString& title);

private:
    struct TitleBlockLine;

    /// Returns the lines of the title block area (or the lines left of the right strip of the title block, if \p isTitleBlock is false)
    static std::vector<TitleBlockLine> getTitleBlockLines(const PDFPage* page, const PDFTextLayout& layout, bool isTitleBlock = true);
    static void makeTitlesDistinct(const PDFDocument* document, const PDFTextLayoutStorage& storage, SheetNames& names);
    static bool isExcludedLine(const QString& text);
    static bool isTitleLabel(const QString& text);
    static bool isTitleStart(const QString& text);
    static bool isGenericOutline(const PDFOutlineItem* item);
    static void writePageLabels(PDFDocumentBuilder* builder, const SheetNames& names);
    static void writeBookmarks(PDFDocumentBuilder* builder, const PDFDocument* document, const SheetNames& names, BookmarkMode mode);
};

}   // namespace pdf

#endif // PDFSHEETNAMES_H
