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

#ifndef PDFDOCXEXPORTER_H
#define PDFDOCXEXPORTER_H

#include "pdfglobal.h"
#include "pdfutils.h"

#include <QByteArray>
#include <QColor>
#include <QRectF>
#include <QString>

#include <functional>
#include <utility>
#include <vector>

namespace pdf
{
class PDFDocument;
class PDFOperationControl;

/// Settings of the export of a document into the Word format (DOCX)
struct PDFDocxExportSettings
{
    /// Graphics of the page (images, lines, fills, form field frames), without
    /// the text, are rendered into a picture placed behind the text of the page,
    /// so the Word document looks like the original page. Pages, where most
    /// of the text is invisible (scanned pages with a recognized text layer),
    /// are exported as the text only, because the picture already contains the text.
    bool includeGraphics = true;

    /// Resolution of the background picture (dots per inch)
    int graphicsResolution = 150;

    /// Text and graphics of the form fields and of the annotations
    /// (filled spec sheets have their values in the form fields)
    bool includeAnnotations = true;

    /// Lines of a body text are joined into paragraphs, which reflow in Word
    /// when the text is edited. When turned off, each line is a paragraph.
    bool reflowParagraphs = true;

    /// Parts of the package are compressed (turned off only by the tests)
    bool compress = true;

    /// Pages, where most of the text is invisible (scanned pages), get the
    /// picture too (used by the export into PowerPoint, where the recognized
    /// text is kept as an invisible text over the picture)
    bool pictureOfScannedPages = false;
};

/// Part of a line of the text separated from the other parts by a large gap
/// (a column of a table). Coordinates are in points of the exported page,
/// the origin is the top left corner of the visible page, y axis goes down.
struct PDFOfficeTextSegment
{
    QString text;
    QRectF rect;                ///< Bounding box of the text (top is the baseline minus the font size)
    PDFReal baseline = 0.0;
    PDFReal fontSize = 0.0;
    QString fontFamily;
    bool bold = false;
    bool italic = false;
    QRgb color = 0xFF000000;
};

/// Line of the text, segments are sorted from the left
struct PDFOfficeTextLine
{
    PDFReal baseline = 0.0;
    PDFReal fontSize = 0.0;
    std::vector<PDFOfficeTextSegment> segments;
};

/// Text and graphics of a page for the export into the office formats
struct PDFOfficePage
{
    PDFReal width = 612.0;      ///< Width of the exported page in points
    PDFReal height = 792.0;     ///< Height of the exported page in points
    bool isScanned = false;     ///< Most of the text is invisible (recognized text of a scanned page)
    std::vector<PDFOfficeTextLine> lines;   ///< Lines from the top
    QByteArray backgroundPng;   ///< Graphics without the text (empty, if the page has no graphics)
};

/// Exports pages of a PDF document into the Word format (Office Open XML, DOCX).
/// The conversion is aimed at text documents (spec sheets, letters, forms):
///  - each PDF page is a section of the Word document with the same page size,
///  - text lines are paragraphs positioned at the same place as in the PDF,
///    columns of a line are aligned by tab stops, lines of a body text are
///    joined into a paragraph, which reflows when it is edited,
///  - font family, size, bold, italic and color of the text are kept,
///  - graphics are kept as a picture behind the text (optional).
/// The DOCX package is a ZIP archive of XML files. It is written directly
/// by Qt XML writer and zlib (both are already a part of the build), no other
/// library or office suite is needed.
class PDF4QTLIBCORESHARED_EXPORT PDFDocxExporter
{
public:
    /// Progress callback, arguments are the count of processed pages and the
    /// total count of pages. It can be called from the worker threads.
    using ProgressCallback = std::function<void(size_t, size_t)>;

    explicit PDFDocxExporter(PDFDocxExportSettings settings = PDFDocxExportSettings());

    void setOperationControl(const PDFOperationControl* operationControl) { m_operationControl = operationControl; }
    void setProgressCallback(ProgressCallback progressCallback) { m_progressCallback = std::move(progressCallback); }

    /// Exports the pages into DOCX data
    /// \param document Document
    /// \param pageIndices Indices of the exported pages (zero based)
    /// \param[out] data DOCX data
    PDFOperationResult exportDocument(const PDFDocument* document, const std::vector<PDFInteger>& pageIndices, QByteArray& data) const;

    /// Exports the pages into a DOCX file
    /// \param document Document
    /// \param pageIndices Indices of the exported pages (zero based)
    /// \param fileName Name of the DOCX file
    PDFOperationResult exportDocument(const PDFDocument* document, const std::vector<PDFInteger>& pageIndices, const QString& fileName) const;

    /// Reads the text lines and renders the graphics of the pages for the
    /// export into the other office formats (Excel, PowerPoint). Pages larger
    /// than the maximal size are scaled down uniformly.
    /// \param document Document
    /// \param pageIndices Indices of the pages (zero based)
    /// \param maximalSize Maximal width and height of an exported page in points
    /// \param columnGap Gap between the segments of a line in the font sizes
    ///        (word spaces are about 0.3 of the font size)
    /// \param[out] pages Pages, in the order of the indices
    PDFOperationResult extractPages(const PDFDocument* document, const std::vector<PDFInteger>& pageIndices, PDFReal maximalSize, PDFReal columnGap, std::vector<PDFOfficePage>& pages) const;

    /// Creates a ZIP archive (DOCX package) from the files. Files are stored
    /// in the given order (the first file of a DOCX package must be [Content_Types].xml).
    /// \param files Pairs of the name of the file in the archive and of its data
    /// \param compress Compress the files (deflate), or store them
    static QByteArray createZipArchive(const std::vector<std::pair<QString, QByteArray>>& files, bool compress);

    /// Reads a ZIP archive (DOCX, XLSX package). Stored and deflated files are
    /// supported (not ZIP64 and not encrypted archives), the checksums of the
    /// files are verified.
    /// \param archive Data of the archive
    /// \param[out] files Pairs of the name of the file in the archive and of its data, in the order of the central directory
    /// \returns true, if the archive has been read
    static bool readZipArchive(const QByteArray& archive, std::vector<std::pair<QString, QByteArray>>& files);

private:
    PDFDocxExportSettings m_settings;
    const PDFOperationControl* m_operationControl = nullptr;
    ProgressCallback m_progressCallback;
};

}   // namespace pdf

#endif // PDFDOCXEXPORTER_H
