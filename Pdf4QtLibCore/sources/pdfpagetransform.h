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

#ifndef PDFPAGETRANSFORM_H
#define PDFPAGETRANSFORM_H

#include "pdfdocument.h"

#include <QTransform>
#include <QCoreApplication>

namespace pdf
{

/// Page tools of the takeoff (Page tab of a takeoff program): leveling of a drawing
/// by two points, mirroring of a page and cropping of an area of a sheet into a
/// new page of the same document.
///
/// Level and Flip transform the drawing on its page: the content is drawn by
/// a "cm" operator of a wrapper (the original content is enclosed in q / Q, also
/// when it is not balanced), and the markups, their popup windows and the
/// viewports of the page follow the drawing, so the takeoff stays on the drawing
/// and the measured values stay (rotations and mirrors keep the distances).
///
/// Crop as New Page adds a page after the sheet, which shows only the area: the
/// new page shares the content and the resources of the sheet and its media box is
/// the area, so the drawing stays a vector drawing at the same scale. Viewports of
/// the sheet over the area are kept (the scale of the drawing stays), drawing
/// annotations (AutoCAD SHX text) over the area are copied, markups are not.
class PDF4QTLIBCORESHARED_EXPORT PDFPageTransform
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFPageTransform)

public:
    PDFPageTransform() = delete;

    enum class Flip
    {
        Horizontal, ///< Left and right are swapped (on the displayed page)
        Vertical    ///< Top and bottom are swapped (on the displayed page)
    };

    struct PDF4QTLIBCORESHARED_EXPORT Result
    {
        PDFDocumentPointer document;
        PDFModifiedDocument::ModificationFlags flags = PDFModifiedDocument::None;
        QString errorMessage;
        PDFInteger pageIndex = -1;      ///< Changed page, or the new page of the crop
        PDFReal angle = 0.0;            ///< Rotation of the drawing by Level (degrees, counterclockwise in the page space)
        int movedMarkupCount = 0;       ///< Markups transformed with the drawing
        int viewportCount = 0;          ///< Viewports transformed (Level, Flip) or kept (Crop)

        bool isSuccess() const { return errorMessage.isEmpty() && document; }
    };

    /// Returns the rotation (degrees, counterclockwise in the page space), which
    /// makes the line from the first point to the second point horizontal or
    /// vertical (the nearer one). The result is in the range (-45, 45].
    /// \param first First point (page space)
    /// \param second Second point (page space)
    static PDFReal getLevelAngle(const QPointF& first, const QPointF& second);

    /// Returns the matrix of the leveling: rotation by the angle around the center
    /// of the crop box of the page (page space)
    static QTransform getLevelMatrix(const PDFPage* page, PDFReal angle);

    /// Returns the matrix of the flip of the displayed page (page space)
    static QTransform getFlipMatrix(const PDFPage* page, Flip flip);

    /// Levels the drawing of the page, so the line from the first point to the
    /// second point is horizontal or vertical.
    /// \param document Document
    /// \param pageIndex Index of the page
    /// \param first First point of the line (page space)
    /// \param second Second point of the line (page space)
    static Result level(const PDFDocument* document, PDFInteger pageIndex, const QPointF& first, const QPointF& second);

    /// Mirrors the drawing of the page and its markups
    static Result flip(const PDFDocument* document, PDFInteger pageIndex, Flip flip);

    /// Transforms the drawing of the page, its markups and viewports by the matrix
    /// (page space). The page boxes are not changed.
    static Result transformPage(const PDFDocument* document, PDFInteger pageIndex, const QTransform& matrix);

    /// Adds a new page after the page, which shows the area of the page.
    /// \param document Document
    /// \param pageIndex Index of the page
    /// \param area Area of the page (page space), it is limited by the crop box
    /// \param name Page label of the new page (empty = the page label of the sheet with " - Detail")
    static Result cropAsNewPage(const PDFDocument* document, PDFInteger pageIndex, const QRectF& area, const QString& name);

    /// Returns the default name of a page cropped from the page
    static QString getDefaultCropName(const PDFDocument* document, PDFInteger pageIndex);
};

}   // namespace pdf

#endif // PDFPAGETRANSFORM_H
