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

#ifndef PDFANNOTATIONFLATTENER_H
#define PDFANNOTATIONFLATTENER_H

#include "pdfglobal.h"
#include "pdfdocument.h"
#include "pdfmarkupslist.h"

#include <QFlags>
#include <QString>

#include <array>
#include <vector>

namespace pdf
{

/// Flattening of the markups (comments, drawings, stamps, clouds, measurements and
/// fixture count markers). The normal appearance stream of each flattened markup
/// is drawn into the page content (as a form XObject placed by the algorithm of
/// the appearance streams, PDF 2.0, 12.5.5), and the annotation is removed from
/// the page together with its popup window and its replies. The result is meant
/// to be sent out: the markups can't be moved, changed or deleted anymore.
/// Links, form fields, redaction marks and the markups of other kinds are kept.
/// Form fields are flattened by PDFFormManager::createFlattenedDocument.
class PDF4QTLIBCORESHARED_EXPORT PDFAnnotationFlattener
{
public:
    PDFAnnotationFlattener() = delete;

    /// Kinds of the markups, which can be flattened
    enum Kind
    {
        None = 0x0000,
        Comments = 0x0001,      ///< Notes, text boxes, callouts, typewriter text, highlights and other text markups
        Drawings = 0x0002,      ///< Lines, arrows, rectangles, ellipses, polygons, polylines, freehand drawings
        Stamps = 0x0004,        ///< Stamps (also the tables and legends of the lighting tools)
        Clouds = 0x0008,        ///< Revision clouds
        Measurements = 0x0010,  ///< Measured lengths, areas and angles
        Counts = 0x0020,        ///< Markers of the fixture count
        AllKinds = 0x003F
    };
    Q_DECLARE_FLAGS(Kinds, Kind)

    static constexpr size_t KIND_COUNT = 6;

    /// Count of the markups of each kind (in the order of getKinds)
    using KindCounts = std::array<int, KIND_COUNT>;

    struct Result
    {
        PDFDocument document;       ///< Flattened document (a copy of the original, when nothing was flattened)
        int flattenedCount = 0;     ///< Markups drawn into the pages
        int removedCount = 0;       ///< Removed annotations, which were not drawn (popups, replies, hidden markups)
        KindCounts flattenedKinds = { };

        bool isChanged() const { return flattenedCount > 0 || removedCount > 0; }
    };

    /// Returns all kinds in the order, in which they are offered to the user
    static std::array<Kind, KIND_COUNT> getKinds();

    /// Returns the index of the kind in getKinds()
    static size_t getKindIndex(Kind kind);

    /// Returns the translated name of the kind ("Comments and text", ...)
    static QString getKindName(Kind kind);

    /// Returns the translated description of the kind (the markups it contains)
    static QString getKindDescription(Kind kind);

    /// Returns the identifier of the kind used in JSON ("comments", "counts", ...)
    static QString getKindId(Kind kind);

    /// Returns the kind of flattening of the markup kind. Markups of the kind
    /// Other (file attachments, carets, sounds, ...) are comments.
    static Kind getKind(PDFMarkupKind kind);

    /// Counts the markups of each kind on the selected pages (all pages, when
    /// \p pageIndices is empty). Redaction marks are not counted.
    static KindCounts countMarkups(const PDFDocument* document, const std::vector<PDFInteger>& pageIndices = std::vector<PDFInteger>());

    /// Flattens the markups of the selected kinds on the selected pages (zero based,
    /// all pages, when \p pageIndices is empty). The original document is not changed.
    static Result flatten(const PDFDocument* document, Kinds kinds, const std::vector<PDFInteger>& pageIndices = std::vector<PDFInteger>());

    /// Returns a short translated summary of the kinds ("Clouds, measurements")
    static QString getKindsSummary(Kinds kinds);

    /// Serializes the kinds as a list of the identifiers
    static QStringList toIds(Kinds kinds);

    /// Reads the kinds from a list of the identifiers (unknown identifiers are ignored)
    static Kinds fromIds(const QStringList& ids);
};

}   // namespace pdf

Q_DECLARE_OPERATORS_FOR_FLAGS(pdf::PDFAnnotationFlattener::Kinds)

#endif // PDFANNOTATIONFLATTENER_H
