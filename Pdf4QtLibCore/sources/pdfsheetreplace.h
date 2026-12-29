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

#ifndef PDFSHEETREPLACE_H
#define PDFSHEETREPLACE_H

#include "pdfglobal.h"
#include "pdfdocument.h"
#include "pdfvisualcompare.h"

#include <QRectF>
#include <QTransform>
#include <QCoreApplication>

#include <vector>

namespace pdf
{
class PDFAnnotation;
class PDFOperationControl;
class PDFProgress;

/// Settings of the replacement of sheets by a new revision
struct PDF4QTLIBCORESHARED_EXPORT PDFSheetReplaceSettings
{
    /// Alignment of the old sheet to the new sheet. The automatic alignment finds
    /// the shift of the drawing in the same way as Compare Documents.
    PDFVisualCompareSettings::Alignment alignment = PDFVisualCompareSettings::Alignment::Automatic;

    /// Resolution of the rasters used by the automatic alignment, in pixels per inch
    PDFReal resolution = 100.0;

    /// Largest shift searched by the automatic alignment, in millimeters
    PDFReal maximumShiftMM = 25.0;

    /// Markups (annotations) of the old sheet are moved by the alignment, otherwise
    /// they keep their page coordinates
    bool moveMarkups = true;

    /// Scale regions drawn by the user are kept (moved by the alignment)
    bool keepScaleRegions = true;

    /// The takeoff before the replacement and the changed areas of the drawings
    /// are recorded in the document as a baseline (see \ref PDFRevisionChanges),
    /// so the quantity changes of the revision can be reported
    bool recordBaseline = true;

    /// Name of the revision (file name), stored in the baseline
    QString revisionName;

    bool operator==(const PDFSheetReplaceSettings&) const = default;
};

/// Sheet of the document and the sheet of the revision, which replaces it
struct PDF4QTLIBCORESHARED_EXPORT PDFSheetReplacePair
{
    PDFInteger pageIndex = -1;          ///< Page index in the document
    PDFInteger revisionPageIndex = -1;  ///< Page index in the revision

    bool operator==(const PDFSheetReplacePair&) const = default;
};

using PDFSheetReplacePairs = std::vector<PDFSheetReplacePair>;

/// Result of the replacement of a single sheet
struct PDF4QTLIBCORESHARED_EXPORT PDFSheetReplacePageResult
{
    PDFInteger pageIndex = -1;
    PDFInteger revisionPageIndex = -1;

    /// Transformation of the page coordinates of the old sheet to the page
    /// coordinates of the new sheet (markups are transformed by it)
    QTransform transform;

    /// Shift of the drawing found by the alignment in millimeters (right and
    /// down are positive, measured on the displayed page)
    QPointF shiftMM;

    int movedMarkupCount = 0;           ///< Markups moved by the transformation
    int keptMarkupCount = 0;            ///< Markups kept on the sheet in total
    int scaleRegionCount = 0;           ///< Scale regions of the user kept on the sheet
    int drawingAnnotationCount = 0;     ///< Annotations of the new drawing copied with it (see \ref PDFSheetReplace::isDrawingAnnotation)
    bool hasRevisionViewports = false;  ///< The new sheet has measurement viewports of its own

    /// Areas of the drawing changed by the revision, in the page coordinates of the
    /// new sheet (found, when the baseline is recorded)
    std::vector<QRectF> changedAreas;

    /// Error of the automatic alignment, the sheet was replaced without a shift
    QString alignmentError;

    /// Error, the sheet was not replaced (empty = success)
    QString errorMessage;

    bool isSuccess() const { return errorMessage.isEmpty(); }
};

/// Result of the replacement of the sheets
struct PDF4QTLIBCORESHARED_EXPORT PDFSheetReplaceResult
{
    /// Modified document, nullptr, when nothing was replaced
    PDFDocumentPointer document;

    /// Modification flags of the modified document
    PDFModifiedDocument::ModificationFlags flags;

    std::vector<PDFSheetReplacePageResult> pages;

    /// Error, which stopped the replacement
    QString errorMessage;
    bool cancelled = false;

    /// Identifier of the baseline of the takeoff recorded before the replacement (empty = none)
    QString baselineId;

    bool isSuccess() const { return errorMessage.isEmpty() && !cancelled; }

    /// Returns count of the changed areas of the replaced sheets
    int getChangedAreaCount() const;

    /// Returns count of the replaced sheets
    int getReplacedCount() const;

    /// Returns count of the markups kept on the replaced sheets
    int getKeptMarkupCount() const;
};

/// Replaces sheets of a plan set by the sheets of a new revision and keeps everything,
/// what the user has added to the old sheets (known as "slip sheeting"). The page
/// object of the old sheet stays in the document - only its content (content streams,
/// resources, page boxes and rotation) is replaced by the content of the new sheet.
/// So the markups, counts, measurements, links pointing to the sheet, bookmarks, page
/// labels and the scales remembered for the sheet stay with it. The old drawing is
/// aligned to the new drawing (see \ref PDFVisualCompare::findOffset) and the markups
/// and the scale regions drawn by the user are moved by the found shift, so they stay
/// on the same places of the drawing, when the new revision is shifted on the paper.
/// Annotations, which are a part of the drawing (\ref isDrawingAnnotation), are taken
/// from the new sheet.
/// Measurement viewports of the new drawing replace the viewports of the old drawing.
class PDF4QTLIBCORESHARED_EXPORT PDFSheetReplace
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFSheetReplace)

public:
    /// Documents must exist, while this object exists
    explicit PDFSheetReplace(const PDFDocument* document, const PDFDocument* revision, const PDFSheetReplaceSettings& settings);
    ~PDFSheetReplace();

    void setOperationControl(const PDFOperationControl* operationControl) { m_operationControl = operationControl; }
    void setProgress(PDFProgress* progress) { m_progress = progress; }

    /// Pairs the sheets of the documents. Sheets with the same sheet name (page label
    /// or bookmark, see \ref PDFMarkupsList::getSheetNames) are paired first, the other
    /// sheets are paired in their order. Sheets of the revision, which are not paired,
    /// are not in the result. A revision without sheet names is paired in the order with
    /// a named set only when both have the same number of sheets.
    static PDFSheetReplacePairs createPairs(const PDFDocument* document, const PDFDocument* revision);

    /// Pairs the sheets with the same sheet name, and the sheets without a name in their
    /// order (if both documents have the same number of them). The result is empty, when the names do not pair most of the sheets of the
    /// shorter document (the names can't be used to pair the documents).
    static PDFSheetReplacePairs createNamedPairs(const PDFDocument* document, const PDFDocument* revision);

    /// Pairs the pages in the order of the lists (the shorter list determines the count)
    static PDFSheetReplacePairs createPairs(const std::vector<PDFInteger>& pages, const std::vector<PDFInteger>& revisionPages);

    /// Returns transformation of the page coordinates of the page of the first document
    /// to the page coordinates of the page of the second document, where the displayed
    /// pages (rotated crop boxes) are placed on each other with the given shift.
    /// \param page Old page
    /// \param revisionPage New page
    /// \param shift Shift of the old displayed page in points (right and down are positive)
    static QTransform createTransform(const PDFPage* page, const PDFPage* revisionPage, const QPointF& shift);

    /// Aligns the sheet to the sheet of the revision according to the settings
    /// and returns the shift of the old displayed page in points.
    /// \param pair Pair of sheets
    /// \param[out] errorMessage Error message
    /// \param[out] changedAreas Changed areas of the drawing in the page coordinates of
    ///        the new sheet (nullptr = not needed, the drawings are not compared)
    QPointF findShift(const PDFSheetReplacePair& pair, QString* errorMessage, std::vector<QRectF>* changedAreas = nullptr) const;

    /// Returns true, if the annotation is a part of the drawing, not a markup of the user.
    /// AutoCAD writes the text drawn by SHX fonts as invisible annotations, so it can be
    /// searched. These annotations are replaced together with the content of the sheet.
    static bool isDrawingAnnotation(const PDFObjectStorage* storage, const PDFDictionary* annotationDictionary);

    /// Returns true, if the annotation is a part of the drawing, not a markup of the user
    static bool isDrawingAnnotation(const PDFAnnotation* annotation);

    /// Replaces the sheets. The sheets are aligned in parallel first.
    PDFSheetReplaceResult replace(const PDFSheetReplacePairs& pairs) const;

    /// Replaces the sheets with the given shifts (in points, see \ref findShift),
    /// no alignment is performed. Vectors must have the same size.
    PDFSheetReplaceResult replace(const PDFSheetReplacePairs& pairs, const std::vector<QPointF>& shifts) const;

private:
    PDFSheetReplaceResult replaceImpl(const PDFSheetReplacePairs& pairs, const std::vector<QPointF>& shifts, const std::vector<std::vector<QRectF>>& changedAreas) const;

    const PDFDocument* m_document;
    const PDFDocument* m_revision;
    PDFSheetReplaceSettings m_settings;
    const PDFOperationControl* m_operationControl = nullptr;
    PDFProgress* m_progress = nullptr;
};

}   // namespace pdf

#endif // PDFSHEETREPLACE_H
