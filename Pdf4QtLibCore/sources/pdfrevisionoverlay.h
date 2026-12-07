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

#ifndef PDFREVISIONOVERLAY_H
#define PDFREVISIONOVERLAY_H

#include "pdfglobal.h"
#include "pdfdocument.h"
#include "pdfvisualcompare.h"

#include <QColor>
#include <QImage>
#include <QTransform>

#include <atomic>
#include <memory>
#include <vector>

namespace pdf
{

/// Settings of the live overlay of another revision of a sheet in the page view
struct PDF4QTLIBCORESHARED_EXPORT PDFRevisionOverlaySettings
{
    /// Alignment of the old page to the new page (the same as in the visual comparison)
    PDFVisualCompareSettings::Alignment alignment = PDFVisualCompareSettings::Alignment::Automatic;

    /// Resolution, at which the shift of the old page is searched, in pixels per inch
    PDFReal alignmentResolution = 100.0;

    /// Largest shift of the old page searched by the automatic alignment, in millimeters
    PDFReal maximumShiftMM = 25.0;

    /// Color of the old revision (ink only in the old revision has this color)
    QColor oldColor = QColor(230, 20, 20);

    /// Color of the new revision (ink only in the new revision has this color)
    QColor newColor = QColor(0, 150, 30);

    bool operator==(const PDFRevisionOverlaySettings&) const = default;
};

/// Overlay of an old revision of a document over the new revision, which is shown
/// in the page view (Bluebeam calls it Overlay Pages). The pages are paired by their
/// page labels (sheet numbers), the old page is aligned to the new page by the shift
/// search of the visual comparison (\sa PDFVisualCompare::findOffset) and it is
/// rendered into an image, whose ink is tinted by the color of the old revision.
/// The view multiplies this image with the page, so the ink, which is in both
/// revisions, is dark, and the ink of a single revision keeps its color.
///
/// The functions are thread safe, the alignment and rendering run in worker threads.
/// Documents must exist, while this object exists.
class PDF4QTLIBCORESHARED_EXPORT PDFRevisionOverlay
{
public:
    explicit PDFRevisionOverlay(const PDFDocument* oldDocument,
                                const PDFDocument* newDocument,
                                const PDFRevisionOverlaySettings& settings);
    ~PDFRevisionOverlay();

    /// Alignment of a pair of pages
    struct Alignment
    {
        PDFInteger oldPageIndex = -1;
        PDFInteger newPageIndex = -1;

        /// Maps the default user space of the old page to the default user space of the new page
        QTransform oldPageToNewPage;

        /// Shift of the old drawing on the visible page in millimeters (x to the right, y down)
        QPointF shiftMM;

        /// Old page rendered at the alignment resolution (white paper), it is the first
        /// image of the overlay, before an image of the resolution of the view is rendered
        QImage oldImage;

        /// Maps the pixels of \p oldImage to the default user space of the old page
        QTransform oldImageToOldPage;

        /// Error message, empty, if the pages have been aligned
        QString errorMessage;

        bool isValid() const { return errorMessage.isEmpty() && oldPageIndex >= 0 && newPageIndex >= 0; }
    };

    /// Aligns the old page to the new page
    /// \param oldPageIndex Page index of the old document
    /// \param newPageIndex Page index of the new document
    Alignment align(PDFInteger oldPageIndex, PDFInteger newPageIndex) const;

    /// Renders the visible area of the old page at the given resolution (white paper)
    /// \param oldPageIndex Page index of the old document
    /// \param resolution Resolution in pixels per inch
    /// \param[out] imageToPage Maps the pixels of the image to the default user space of the page
    /// \param[out] errorMessage Error message
    QImage renderOldPage(PDFInteger oldPageIndex, PDFReal resolution, QTransform* imageToPage, QString* errorMessage) const;

    /// Stops the running alignments and renderings (they return an error),
    /// all further calls fail. Can be called from any thread.
    void cancel();

    /// Returns true, if the overlay has been cancelled
    bool isCancelled() const;

    const PDFRevisionOverlaySettings& getSettings() const { return m_settings; }

    /// Returns the labels of all pages of the document, empty strings, if the document
    /// has no page labels (the pages are then paired by their order)
    static std::vector<QString> getPageLabels(const PDFDocument* document);

    /// Finds the old page, which is the previous revision of the new page: the single
    /// old page with the same label (ignoring case and spaces), otherwise the page with
    /// the same index. Returns -1, if there is no such page.
    /// \param oldLabels Labels of the old pages (\sa getPageLabels)
    /// \param newLabels Labels of the new pages
    /// \param newPageIndex Index of the new page
    static PDFInteger findOldPage(const std::vector<QString>& oldLabels, const std::vector<QString>& newLabels, PDFInteger newPageIndex);

    /// Converts the rendered page (white paper) to the gray image of its ink darkness
    /// (0 = paper, 255 = black ink)
    static QImage createInkImage(const QImage& image);

    /// Tints the ink image (\sa createInkImage) by the color. On the light paper the paper
    /// is white and the ink has the color (the image is multiplied with the page), on the
    /// dark paper the paper is black and the ink has the color (the image is added to the
    /// page by the screen composition).
    /// \param inkImage Ink image
    /// \param color Color of the ink
    /// \param darkPaper Paper is dark (inverted colors of the view)
    static QImage createTintedImage(const QImage& inkImage, QColor color, bool darkPaper);

    /// Returns the matrix, which maps the default user space of the page to the pixels
    /// of the image of its visible area (rotated crop box) of the given size
    static QTransform getPageToImageMatrix(const PDFDocument* document, PDFInteger pageIndex, QSize imageSize);

    /// Returns the resolution of the overlay image for the view, which shows the page at
    /// \p viewResolution pixels per inch: the resolution is rounded up to the levels
    /// 25, 50, 75, 100, 150, 200, 300, 400 and 600 ppi, so the image is not rendered again
    /// for small changes of the zoom, and limited by \p maximalPixelCount for the page of
    /// size \p pageSizePoints. The image is drawn at a scale close to one, a much larger
    /// image drawn into a small view loses the thin lines of the drawing.
    static PDFReal getImageResolution(PDFReal viewResolution, QSizeF pageSizePoints, qint64 maximalPixelCount);

private:
    class OperationControl;

    const PDFDocument* m_oldDocument;
    const PDFDocument* m_newDocument;
    PDFRevisionOverlaySettings m_settings;
    std::unique_ptr<OperationControl> m_operationControl;
    std::unique_ptr<PDFVisualCompare> m_compare;
};

}   // namespace pdf

#endif // PDFREVISIONOVERLAY_H
