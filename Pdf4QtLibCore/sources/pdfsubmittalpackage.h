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

#ifndef PDFSUBMITTALPACKAGE_H
#define PDFSUBMITTALPACKAGE_H

#include "pdfdocument.h"
#include "pdfpagestamper.h"

#include <QDate>
#include <QColor>
#include <QStringList>
#include <QCoreApplication>

#include <array>
#include <functional>
#include <numeric>

namespace pdf
{

/// Item of a submittal package: a fixture type of the schedule and the cut
/// sheets (product data sheets) of it
struct PDF4QTLIBCORESHARED_EXPORT PDFSubmittalItem
{
    /// Type of the fixture (A1, B, S2-E), it is stamped on the pages of the cut sheets
    QString type;

    /// Description of the fixture (from the schedule)
    QString description;

    /// Files of the cut sheets (PDF), in the order, in which they are put into the package
    QStringList files;

    bool operator==(const PDFSubmittalItem&) const = default;
};

using PDFSubmittalItems = std::vector<PDFSubmittalItem>;

/// Settings of a submittal package
struct PDF4QTLIBCORESHARED_EXPORT PDFSubmittalSettings
{
    PDFSubmittalSettings();

    /// Title of the cover page
    QString title;

    QString projectName;
    QString projectNumber;
    QString submittedTo;
    QString submittedBy;
    QDate date;

    /// Notes written on the cover page (more lines are separated by '\n')
    QString notes;

    /// Cover page with the project and the contents (list of the types with their pages)
    bool coverPage = true;

    /// The type is stamped on each page of its cut sheets
    bool stampType = true;

    /// Text of the type stamp, {type} is replaced by the type, {description} by the description
    QString typeStampText;

    PDFHeaderFooterSettings::Position typeStampPosition = PDFHeaderFooterSettings::HeaderRight;

    /// Font size of the type stamp in points
    PDFReal typeStampFontSize = 14.0;

    QColor typeStampColor = Qt::black;

    /// The project name (and the number) is stamped on each page of the cut sheets
    bool stampProject = true;

    PDFHeaderFooterSettings::Position projectStampPosition = PDFHeaderFooterSettings::HeaderLeft;

    /// Page numbers on all pages
    bool pageNumbers = true;

    /// Text of the page numbers, {page} and {pages} are replaced
    QString pageNumberText;

    PDFHeaderFooterSettings::Position pageNumberPosition = PDFHeaderFooterSettings::FooterCenter;

    /// Font size of the project and of the page numbers in points
    PDFReal smallFontSize = 9.0;

    /// Distance of the stamps from the edges of the pages in points
    PDFReal stampMargin = 18.0;

    /// Bookmarks of the cover page, of the types and of their files
    bool bookmarks = true;

    /// Items without cut sheets are listed on the cover page (as not attached)
    bool listMissingItems = true;
};

/// Builds a submittal package of the fixtures of a schedule: an optional cover page
/// with the project and the contents (each type with its pages, links to the pages),
/// then the cut sheets of each type, stamped with the type and the project, page
/// numbers on all pages, bookmarks of the types, saved as one document.
class PDF4QTLIBCORESHARED_EXPORT PDFSubmittalPackage
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFSubmittalPackage)

public:
    PDFSubmittalPackage() = delete;

    /// Part of the package: pages of one item
    struct Entry
    {
        QString type;
        QString description;
        QStringList files;

        /// Index of the first page of the item (zero based), -1, if the item has no pages
        PDFInteger firstPageIndex = -1;

        /// Number of the pages of the item
        PDFInteger pageCount = 0;

        /// Index of the first page of each file (-1 for a file, which was not read)
        std::vector<PDFInteger> fileFirstPageIndices;
    };
    using Entries = std::vector<Entry>;

    struct Result
    {
        /// The package, valid when \p isSuccess returns true
        PDFDocumentPointer document;

        /// Number of the pages of the cover
        PDFInteger coverPageCount = 0;

        /// Entries of the items, in the order of the package
        Entries entries;

        /// Problems, which did not stop the package (files, which could not be read, items without files)
        QStringList warnings;

        /// Error message, empty when the package was built
        QString errorMessage;

        bool isSuccess() const { return errorMessage.isEmpty() && document; }
    };

    /// Progress callback: index of the file being read, count of the files, and the file.
    /// Returns false to cancel the build.
    using ProgressCallback = std::function<bool(int, int, const QString&)>;

    /// Builds the package. Files are read from the disk, a file which can't be read
    /// (missing, damaged, protected by a password) is reported as a warning and left out.
    /// \param settings Settings
    /// \param items Items (types) in the order of the package
    /// \param progress Progress callback (may be empty)
    static Result build(const PDFSubmittalSettings& settings, const PDFSubmittalItems& items, const ProgressCallback& progress = ProgressCallback());

    /// Builds the package from documents, which are already read. Each file of the
    /// items is looked up in the map, a file missing in the map is reported as a warning.
    /// \param settings Settings
    /// \param items Items (types) in the order of the package
    /// \param documents Documents of the files
    static Result build(const PDFSubmittalSettings& settings, const PDFSubmittalItems& items, const std::map<QString, const PDFDocument*>& documents);

    /// Returns the files of the type: files, whose name contains the type as a whole
    /// word ("A1 Lithonia DSX.pdf", "Type_A1.pdf", "TYPE-A1 pole.pdf", not "A10.pdf").
    /// When some files name the type with the word "TYPE" or start with it, only those
    /// are returned. The files are sorted in the natural order.
    /// \param type Fixture type
    /// \param files Paths of the files
    /// \param otherTypes Other types of the schedule. A file naming a longer type, which
    ///        contains this type ("A-1" for the type "A"), belongs to the longer type.
    static QStringList findFiles(const QString& type, const QStringList& files, const QStringList& otherTypes = QStringList());

    /// Returns the score of the match of the type in the file name (0 = no match,
    /// 1 = whole word, 2 = at the beginning of the name, 3 = after the word "TYPE")
    /// \param type Fixture type
    /// \param fileName Name of the file (the path and the extension are ignored)
    static int getFileMatchScore(const QString& type, const QString& fileName);

    /// Returns the text of the type stamp of the item
    static QString getTypeStampText(const PDFSubmittalSettings& settings, const PDFSubmittalItem& item);

    /// Returns the text of the project stamp (project name and number), may be empty
    static QString getProjectStampText(const PDFSubmittalSettings& settings);

    /// Returns the text of the page range of the entry ("3", "3-5"), empty without pages
    static QString getPageRangeText(const Entry& entry);
};

}   // namespace pdf

#endif // PDFSUBMITTALPACKAGE_H
