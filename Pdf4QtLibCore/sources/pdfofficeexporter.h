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

#ifndef PDFOFFICEEXPORTER_H
#define PDFOFFICEEXPORTER_H

#include "pdfglobal.h"
#include "pdfutils.h"
#include "pdfxlsxwriter.h"
#include "pdfdocxexporter.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <functional>
#include <vector>

namespace pdf
{
class PDFDocument;
class PDFOperationControl;

/// Table of texts, rows from the top, cells from the left
using PDFTextTable = std::vector<QStringList>;

/// Writes tables read from the pages (Select Table tool, luminaire schedule)
/// into the spreadsheet formats. Numbers are written as numbers, so they can
/// be summed in Excel, texts like "LT-1", "007" or "3000K" stay texts.
class PDF4QTLIBCORESHARED_EXPORT PDFTableExport
{
public:
    PDFTableExport() = delete;

    /// Returns true, if the text is a number written by the table ("1,250",
    /// "-3.5", "$12.00", "45%"). Leading zeros ("007"), more than 15 digits
    /// and other characters make the text a text.
    /// \param text Text of the cell
    /// \param[out] value Value of the number (percents are divided by 100)
    /// \param[out] style Style of the cell (\ref PDFXlsxWorkbook::Style)
    static bool parseNumber(const QString& text, double* value, int* style);

    /// Creates the cell of the text (number or text)
    static PDFXlsxWorkbook::Cell createCell(const QString& text, bool bold);

    /// Creates the rows of a sheet from the table
    /// \param table Table
    /// \param headerRows Count of the rows at the top written in bold
    static std::vector<PDFXlsxWorkbook::Row> createRows(const PDFTextTable& table, int headerRows);

    /// Returns 1, if the first row of the table is a header (it has a text and no numbers,
    /// and more rows follow), otherwise 0
    static int guessHeaderRows(const PDFTextTable& table);

    /// Returns the widths of the columns in characters (by the longest text, 6 - 60)
    static std::vector<int> getColumnWidths(const PDFTextTable& table);

    /// Creates the workbook with a single sheet of the table
    /// \param table Table
    /// \param sheetName Name of the sheet
    /// \param headerRows Count of the header rows (bold and frozen)
    static PDFXlsxWorkbook createWorkbook(const PDFTextTable& table, const QString& sheetName, int headerRows);

    /// Writes the table into a new XLSX file
    static bool writeXlsx(const QString& fileName, const PDFTextTable& table, const QString& sheetName, int headerRows, QString* errorMessage);

    /// Text of the table separated by tabs, which Excel and Word paste into cells
    static QString createTsv(const PDFTextTable& table);

    /// HTML table, which the office applications paste with the cells
    static QString createHtml(const PDFTextTable& table);
};

/// Settings of the export of a document into Excel or PowerPoint
struct PDFOfficeExportSettings
{
    /// Text and graphics of the form fields and of the annotations
    bool includeAnnotations = true;

    /// Resolution of the picture of the graphics of a slide (dots per inch).
    /// Large pages (plans) get a lower resolution, so the picture has at most
    /// \ref maximalPictureSize pixels in each direction.
    int graphicsResolution = 150;

    /// Maximal width and height of the picture of a slide in pixels
    int maximalPictureSize = 6000;

    /// Parts of the package are compressed (turned off only by the tests)
    bool compress = true;
};

/// Exports pages of a PDF document into Excel (XLSX). Each page is a sheet,
/// each text line a row, the columns are the left edges of the parts of the
/// lines (columns of the tables), which are shared by the lines of the page.
/// Numbers are written as numbers. Graphics, images and rotated text are not
/// exported, scanned pages need a recognized text (OCR).
class PDF4QTLIBCORESHARED_EXPORT PDFXlsxExporter
{
public:
    using ProgressCallback = std::function<void(size_t, size_t)>;

    explicit PDFXlsxExporter(PDFOfficeExportSettings settings = PDFOfficeExportSettings());

    void setOperationControl(const PDFOperationControl* operationControl) { m_operationControl = operationControl; }
    void setProgressCallback(ProgressCallback progressCallback) { m_progressCallback = std::move(progressCallback); }

    /// Exports the pages into a workbook
    PDFOperationResult exportDocument(const PDFDocument* document, const std::vector<PDFInteger>& pageIndices, PDFXlsxWorkbook& workbook) const;

    /// Exports the pages into XLSX data
    PDFOperationResult exportDocument(const PDFDocument* document, const std::vector<PDFInteger>& pageIndices, QByteArray& data) const;

    /// Exports the pages into a XLSX file
    PDFOperationResult exportDocument(const PDFDocument* document, const std::vector<PDFInteger>& pageIndices, const QString& fileName) const;

    /// Creates the table of the page: rows are the lines, columns the shared
    /// left edges of the segments. An empty row separates blocks of the text.
    /// \param page Page
    /// \param[out] columnWidths Widths of the columns in characters
    static PDFTextTable createPageTable(const PDFOfficePage& page, std::vector<int>* columnWidths);

    /// Maximal count of the columns of a page
    static constexpr int MAXIMAL_COLUMN_COUNT = 200;

    /// Gap between the cells of a line in the font sizes
    static constexpr PDFReal COLUMN_GAP = 0.75;

private:
    PDFOfficeExportSettings m_settings;
    const PDFOperationControl* m_operationControl = nullptr;
    ProgressCallback m_progressCallback;
};

/// Exports pages of a PDF document into PowerPoint (PPTX). Each page is
/// a slide: graphics of the page (lines, fills, images) are a picture filling
/// the slide, text lines are text boxes at their places with the font family,
/// size, bold, italic and color of the PDF, so the text can be edited. The
/// slide size is the size of the first page (at most 56 inches, larger pages are
/// scaled down), other pages are fitted into it. Recognized text of scanned
/// pages is an invisible text over the scan (searchable). Fonts are replaced
/// by the fonts installed in Windows, so the width of the text can differ a little.
class PDF4QTLIBCORESHARED_EXPORT PDFPptxExporter
{
public:
    using ProgressCallback = std::function<void(size_t, size_t)>;

    explicit PDFPptxExporter(PDFOfficeExportSettings settings = PDFOfficeExportSettings());

    void setOperationControl(const PDFOperationControl* operationControl) { m_operationControl = operationControl; }
    void setProgressCallback(ProgressCallback progressCallback) { m_progressCallback = std::move(progressCallback); }

    /// Exports the pages into PPTX data
    PDFOperationResult exportDocument(const PDFDocument* document, const std::vector<PDFInteger>& pageIndices, QByteArray& data) const;

    /// Exports the pages into a PPTX file
    PDFOperationResult exportDocument(const PDFDocument* document, const std::vector<PDFInteger>& pageIndices, const QString& fileName) const;

    /// Maximal size of a slide in points (56 inches)
    static constexpr PDFReal MAXIMAL_SLIDE_SIZE = 56.0 * 72.0;

    /// Gap between the text boxes of a line in the font sizes (fonts of PowerPoint
    /// have other widths, separate boxes keep the columns at their places)
    static constexpr PDFReal TEXT_BOX_GAP = 1.0;

private:
    PDFOfficeExportSettings m_settings;
    const PDFOperationControl* m_operationControl = nullptr;
    ProgressCallback m_progressCallback;
};

}   // namespace pdf

#endif // PDFOFFICEEXPORTER_H
