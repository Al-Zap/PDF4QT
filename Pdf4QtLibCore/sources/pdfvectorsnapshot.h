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

#ifndef PDFVECTORSNAPSHOT_H
#define PDFVECTORSNAPSHOT_H

#include "pdfglobal.h"
#include "pdfdocument.h"

#include <QCoreApplication>
#include <QRectF>
#include <QSizeF>

namespace pdf
{
class PDFDocumentBuilder;
class PDFOptionalContentActivity;

/// Vector snapshot of a region of a page (the Snapshot of the drawing tools). The
/// region is copied as vectors - paths, text and images of the page content and
/// the appearances of the markups - into a small self-contained PDF document with
/// a single page of the size of the region, drawn upright as the region is seen on
/// the screen. The snapshot can be pasted onto a page of any document as a stamp
/// annotation, whose appearance stream draws the copied content: it can be moved,
/// resized (it stays sharp at any size), deleted and flattened like other markups.
/// The snapshot document itself is a valid PDF file, so it can also be saved and
/// opened as a new document.
///
/// The content of the whole page is referenced by the snapshot and the region is
/// a clip of it, only images, which are not drawn in the region, are left out (so
/// a detail of a sheet with aerial photographs does not carry the photographs).
/// Layers hidden on the screen stay hidden in the snapshot and in the pasted stamp.
class PDF4QTLIBCORESHARED_EXPORT PDFVectorSnapshot
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFVectorSnapshot)

public:
    PDFVectorSnapshot() = delete;

    /// Creates the snapshot document of the region of the page.
    /// \param document Document
    /// \param pageIndex Index of the page (zero based)
    /// \param pageRectangle Region in the page coordinates (it is clipped to the crop box)
    /// \param optionalContentActivity States of the layers (layers hidden in it are
    ///        hidden in the snapshot); when nullptr, the default states of the document are used
    /// \param includeMarkups Draw the markups (comments, drawings, stamps, measurements, counts)
    ///        into the snapshot
    /// \param errorMessage Error message, when the snapshot can't be created
    /// \returns Snapshot document, or a document without pages on error
    static PDFDocument createSnapshot(const PDFDocument* document,
                                      PDFInteger pageIndex,
                                      const QRectF& pageRectangle,
                                      const PDFOptionalContentActivity* optionalContentActivity,
                                      bool includeMarkups,
                                      QString* errorMessage = nullptr);

    /// Writes the snapshot document into a byte array (a PDF file)
    static QByteArray serialize(const PDFDocument& snapshot);

    /// Reads the snapshot from a byte array (any PDF file with a single page is accepted).
    /// Returns a document without pages, when the data are not a valid PDF file.
    static PDFDocument deserialize(const QByteArray& data);

    /// Returns true, if the document can be inserted as a snapshot (it has a single page
    /// with a valid crop box)
    static bool isValid(const PDFDocument& snapshot);

    /// Returns true, if the document was created by \ref createSnapshot
    static bool isSnapshot(const PDFDocument& snapshot);

    /// Returns the size of the snapshot (as the page is displayed) in points
    static QSizeF getSize(const PDFDocument& snapshot);

    /// Inserts the snapshot onto the page as a stamp annotation, whose appearance
    /// stream draws the page of the snapshot. The stamp is upright on the screen
    /// also on a rotated page. Hidden layers of the snapshot are registered in the
    /// optional content properties of the document as hidden (not listed in the
    /// order of the layers, so they do not appear in the layers panel).
    /// \param builder Builder of the target document
    /// \param page Target page
    /// \param snapshot Snapshot document (see \ref isValid)
    /// \param center Center of the stamp in the page coordinates
    /// \param pageRotation Rotation of the target page in degrees (clockwise)
    /// \param scale Scale of the stamp (1 = size of the snapshot)
    /// \param author Author of the stamp
    /// \returns Reference of the stamp annotation (invalid on error)
    static PDFObjectReference insertSnapshot(PDFDocumentBuilder* builder,
                                             PDFObjectReference page,
                                             const PDFDocument& snapshot,
                                             const QPointF& center,
                                             int pageRotation,
                                             PDFReal scale,
                                             const QString& author);

    /// Returns the scale, which fits the snapshot of the given size into the available
    /// size (with a margin of 5 %). Snapshots smaller than the available size are not enlarged.
    static PDFReal getFitScale(const QSizeF& size, const QSizeF& availableSize);

    /// Returns the rotation of the page in degrees (clockwise)
    static int getRotationDegrees(PageRotation rotation);

    /// Returns the transformation of the page coordinates into the displayed
    /// coordinates of the region (upright as on the screen, PDF orientation of
    /// the axes, the lower left corner of the displayed region at the origin)
    static QTransform getDisplayTransform(const QRectF& region, int rotation);

    /// Mime type of the snapshot in the clipboard
    static const char* getMimeType() { return "application/x-pdf4qt-vector-snapshot"; }

    /// Name of the stamp annotations of the pasted snapshots and of the marker
    /// entry of the page of the snapshot document
    static constexpr const char* ANNOTATION_NAME = "PDF4QT_Snapshot";
};

}   // namespace pdf

#endif // PDFVECTORSNAPSHOT_H
