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

#include "pdfofficeexporter.h"
#include "pdfdocument.h"
#include "pdfexception.h"

#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QXmlStreamWriter>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>

#include "pdfdbgheap.h"

namespace pdf
{

/// Helper functions of the export into the office formats
class PDFOfficeExporterHelper
{
public:
    PDFOfficeExporterHelper() = delete;

    /// Writes the data into the file
    static PDFOperationResult writeFile(const QString& fileName, const QByteArray& data);

    /// Returns all pages of the document, if the indices are empty
    static std::vector<PDFInteger> getPageIndices(const PDFDocument* document, const std::vector<PDFInteger>& pageIndices);

    /// Removes the characters, which can't be written into the XML
    static QString getXmlText(const QString& text);

    static qint64 toEmu(PDFReal points) { return qRound64(points * 12700.0); }

    static QByteArray createPptxContentTypes(size_t slideCount);
    static QByteArray createPptxRootRelationships();
    static QByteArray createPptxPresentation(size_t slideCount, qint64 width, qint64 height);
    static QByteArray createPptxPresentationRelationships(size_t slideCount);
    static QByteArray createPptxSlideMaster();
    static QByteArray createPptxSlideMasterRelationships();
    static QByteArray createPptxSlideLayout();
    static QByteArray createPptxSlideLayoutRelationships();
    static QByteArray createPptxTheme();
    static QByteArray createPptxPresProps();
    static QByteArray createPptxViewProps();
    static QByteArray createPptxTableStyles();
    static QByteArray createPptxAppProperties(size_t slideCount);
    static QByteArray createPptxCoreProperties(const PDFDocument* document);
    static QByteArray createPptxSlide(const PDFOfficePage& page, PDFReal slideWidth, PDFReal slideHeight, bool hasPicture);
    static QByteArray createPptxSlideRelationships(bool hasPicture, size_t pictureIndex);

    static constexpr const char* NS_A = "http://schemas.openxmlformats.org/drawingml/2006/main";
    static constexpr const char* NS_R = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
    static constexpr const char* NS_P = "http://schemas.openxmlformats.org/presentationml/2006/main";
    static constexpr const char* NS_RELATIONSHIPS = "http://schemas.openxmlformats.org/package/2006/relationships";
    static constexpr const char* REL_OFFICE = "http://schemas.openxmlformats.org/officeDocument/2006/relationships/";
};

bool PDFTableExport::parseNumber(const QString& text, double* value, int* style)
{
    QString number = text.trimmed();
    if (number.isEmpty())
    {
        return false;
    }

    int cellStyle = PDFXlsxWorkbook::StyleDefault;
    bool isPercent = false;
    bool isNegative = false;

    if (number.startsWith(QChar('$')))
    {
        number = number.mid(1).trimmed();
        cellStyle = PDFXlsxWorkbook::StyleCurrency;
    }
    else if (number.startsWith(QLatin1String("-$")))
    {
        number = number.mid(2).trimmed();
        isNegative = true;
        cellStyle = PDFXlsxWorkbook::StyleCurrency;
    }
    else if (number.endsWith(QChar('%')))
    {
        number.chop(1);
        number = number.trimmed();
        isPercent = true;
        cellStyle = PDFXlsxWorkbook::StylePercent;
    }

    static const QRegularExpression expression(QStringLiteral("^([-+]?)(\\d{1,3}(?:,\\d{3})+|\\d+)?(?:\\.(\\d+))?$"));
    const QRegularExpressionMatch match = expression.match(number);
    if (!match.hasMatch())
    {
        return false;
    }

    const QString sign = match.captured(1);
    const QString integerPart = match.captured(2);
    const QString fractionPart = match.captured(3);

    if (integerPart.isEmpty() && fractionPart.isEmpty())
    {
        return false;
    }

    QString digits = integerPart;
    digits.remove(QChar(','));

    // Codes with leading zeros ("007") and long numbers (phone numbers, ids)
    // would be changed by Excel, so they stay texts
    if (digits.size() > 1 && digits.startsWith(QChar('0')))
    {
        return false;
    }

    if (digits.size() + fractionPart.size() > 15)
    {
        return false;
    }

    bool ok = false;
    double result = (digits.isEmpty() ? QStringLiteral("0") : digits).toDouble(&ok);
    if (!ok)
    {
        return false;
    }

    if (!fractionPart.isEmpty())
    {
        result += QString(QStringLiteral("0.") + fractionPart).toDouble();
    }

    if (sign == QLatin1String("-") || isNegative)
    {
        result = -result;
    }

    if (isPercent)
    {
        result /= 100.0;
    }
    else if (cellStyle == PDFXlsxWorkbook::StyleDefault)
    {
        if (integerPart.contains(QChar(',')))
        {
            cellStyle = fractionPart.isEmpty() ? PDFXlsxWorkbook::StyleInteger : PDFXlsxWorkbook::StyleNumber;
        }
        else if (fractionPart.size() == 2)
        {
            // 2.50 stays 2.50, not 2.5
            cellStyle = PDFXlsxWorkbook::StyleNumber;
        }
        else if (fractionPart.size() == 1)
        {
            // Footcandles 1.0 stay 1.0, not 1
            cellStyle = PDFXlsxWorkbook::StyleOneDecimal;
        }
    }

    if (value)
    {
        *value = result;
    }

    if (style)
    {
        *style = cellStyle;
    }

    return true;
}

PDFXlsxWorkbook::Cell PDFTableExport::createCell(const QString& text, bool bold)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
    {
        return PDFXlsxWorkbook::Cell();
    }

    double value = 0.0;
    int style = PDFXlsxWorkbook::StyleDefault;
    if (!bold && parseNumber(trimmed, &value, &style))
    {
        return PDFXlsxWorkbook::Cell::createNumber(value, style);
    }

    return PDFXlsxWorkbook::Cell::createText(trimmed, bold ? PDFXlsxWorkbook::StyleBold : PDFXlsxWorkbook::StyleDefault);
}

std::vector<PDFXlsxWorkbook::Row> PDFTableExport::createRows(const PDFTextTable& table, int headerRows)
{
    std::vector<PDFXlsxWorkbook::Row> rows;
    rows.reserve(table.size());

    for (size_t i = 0; i < table.size(); ++i)
    {
        const bool bold = int(i) < headerRows;

        PDFXlsxWorkbook::Row row;
        row.reserve(table[i].size());
        for (const QString& text : table[i])
        {
            row.push_back(createCell(text, bold));
        }

        // Empty cells at the end of the row are not written
        while (!row.empty() && row.back().type == PDFXlsxWorkbook::Cell::Type::Empty)
        {
            row.pop_back();
        }

        rows.emplace_back(std::move(row));
    }

    return rows;
}

int PDFTableExport::guessHeaderRows(const PDFTextTable& table)
{
    if (table.size() < 2)
    {
        return 0;
    }

    bool hasText = false;
    for (const QString& text : table.front())
    {
        if (parseNumber(text, nullptr, nullptr))
        {
            return 0;
        }
        hasText = hasText || !text.trimmed().isEmpty();
    }

    return hasText ? 1 : 0;
}

std::vector<int> PDFTableExport::getColumnWidths(const PDFTextTable& table)
{
    std::vector<int> widths;
    for (const QStringList& row : table)
    {
        if (widths.size() < size_t(row.size()))
        {
            widths.resize(row.size(), 6);
        }

        for (qsizetype i = 0; i < row.size(); ++i)
        {
            widths[size_t(i)] = qBound(widths[size_t(i)], int(row[i].trimmed().size()) + 2, 60);
        }
    }
    return widths;
}

PDFXlsxWorkbook PDFTableExport::createWorkbook(const PDFTextTable& table, const QString& sheetName, int headerRows)
{
    PDFXlsxWorkbook workbook;
    workbook.addSheet(sheetName, createRows(table, headerRows), getColumnWidths(table), qMax(headerRows, 0));
    return workbook;
}

bool PDFTableExport::writeXlsx(const QString& fileName, const PDFTextTable& table, const QString& sheetName, int headerRows, QString* errorMessage)
{
    return createWorkbook(table, sheetName, headerRows).writeFile(fileName, false, errorMessage);
}

QString PDFTableExport::createTsv(const PDFTextTable& table)
{
    QStringList lines;
    for (const QStringList& row : table)
    {
        QStringList cells;
        for (const QString& text : row)
        {
            QString cell = text.trimmed();
            cell.replace(QChar('\t'), QChar(' '));
            cell.replace(QChar('\n'), QChar(' '));
            cell.remove(QChar('\r'));
            cells << cell;
        }
        lines << cells.join(QChar('\t'));
    }
    return lines.join(QChar('\n'));
}

QString PDFTableExport::createHtml(const PDFTextTable& table)
{
    QString html = QStringLiteral("<html><body><table border=\"1\" cellspacing=\"0\">");
    for (const QStringList& row : table)
    {
        html += QStringLiteral("<tr>");
        for (const QString& text : row)
        {
            // Excel takes the HTML table and would change the texts, which look like a number
            // or a date (007, 1-2, 1E5), so they get the text format of the cell
            const QString cell = text.trimmed();
            const bool isText = !cell.isEmpty() && !parseNumber(cell, nullptr, nullptr);
            html += isText ? QStringLiteral("<td style=\"mso-number-format:'\\@'\">") : QStringLiteral("<td>");
            html += cell.toHtmlEscaped() + QStringLiteral("</td>");
        }
        html += QStringLiteral("</tr>");
    }
    html += QStringLiteral("</table></body></html>");
    return html;
}

PDFOperationResult PDFOfficeExporterHelper::writeFile(const QString& fileName, const QByteArray& data)
{
    // The old file stays, if the new one can't be written completely
    QSaveFile file(fileName);
    if (!file.open(QFile::WriteOnly))
    {
        return PDFTranslationContext::tr("Can't open file '%1' for writing: %2").arg(fileName, file.errorString());
    }

    if (file.write(data) != data.size() || !file.commit())
    {
        return PDFTranslationContext::tr("Can't write file '%1': %2").arg(fileName, file.errorString());
    }

    return true;
}

std::vector<PDFInteger> PDFOfficeExporterHelper::getPageIndices(const PDFDocument* document, const std::vector<PDFInteger>& pageIndices)
{
    if (!pageIndices.empty() || !document)
    {
        return pageIndices;
    }

    std::vector<PDFInteger> result(document->getCatalog()->getPageCount(), 0);
    std::iota(result.begin(), result.end(), PDFInteger(0));
    return result;
}

QString PDFOfficeExporterHelper::getXmlText(const QString& text)
{
    QString result;
    result.reserve(text.size());
    for (const QChar character : text)
    {
        const char16_t code = character.unicode();
        if (code == 0x09 || code == 0x0A || code == 0x0D || (code >= 0x20 && code != 0xFFFE && code != 0xFFFF))
        {
            result.append(character);
        }
    }
    return result;
}

PDFXlsxExporter::PDFXlsxExporter(PDFOfficeExportSettings settings) :
    m_settings(settings)
{

}

PDFTextTable PDFXlsxExporter::createPageTable(const PDFOfficePage& page, std::vector<int>* columnWidths)
{
    PDFTextTable table;
    if (columnWidths)
    {
        columnWidths->clear();
    }

    if (page.lines.empty())
    {
        return table;
    }

    // Typical font size of the page
    std::vector<PDFReal> fontSizes;
    std::vector<PDFReal> lefts;
    for (const PDFOfficeTextLine& line : page.lines)
    {
        fontSizes.push_back(line.fontSize);
        for (const PDFOfficeTextSegment& segment : line.segments)
        {
            lefts.push_back(segment.rect.left());
        }
    }
    std::sort(fontSizes.begin(), fontSizes.end());
    std::sort(lefts.begin(), lefts.end());
    const PDFReal fontSize = qMax(fontSizes[fontSizes.size() / 2], 1.0);

    // Columns: left edges of the segments closer than the tolerance are one column.
    // Pages with too many columns (drawings) get a larger tolerance.
    std::vector<PDFReal> anchors;
    for (PDFReal tolerance = qMax(0.8 * fontSize, 2.0);; tolerance *= 2.0)
    {
        anchors.clear();
        for (const PDFReal left : lefts)
        {
            if (anchors.empty() || left - anchors.back() > tolerance)
            {
                anchors.push_back(left);
            }
        }

        if (anchors.size() <= size_t(MAXIMAL_COLUMN_COUNT) || tolerance > page.width)
        {
            break;
        }
    }

    auto getColumn = [&anchors](PDFReal left)
    {
        auto it = std::upper_bound(anchors.cbegin(), anchors.cend(), left + 0.001);
        return it == anchors.cbegin() ? 0 : int(std::distance(anchors.cbegin(), it)) - 1;
    };

    PDFReal lastBaseline = page.lines.front().baseline;
    PDFReal lastFontSize = page.lines.front().fontSize;
    for (const PDFOfficeTextLine& line : page.lines)
    {
        // Blocks of the text separated by a larger space are separated by an empty row
        if (!table.empty() && line.baseline - lastBaseline > 2.0 * qMax(lastFontSize, line.fontSize))
        {
            table.emplace_back();
        }
        lastBaseline = line.baseline;
        lastFontSize = line.fontSize;

        QStringList row;
        for (const PDFOfficeTextSegment& segment : line.segments)
        {
            const int column = getColumn(segment.rect.left());
            while (row.size() <= column)
            {
                row << QString();
            }

            if (row[column].isEmpty())
            {
                row[column] = segment.text;
            }
            else
            {
                row[column] += QChar(' ') + segment.text;
            }
        }
        table.emplace_back(std::move(row));
    }

    if (columnWidths)
    {
        // Width of a column is its width on the page (a character of the default
        // font of Excel is about 5.25 points wide), the last column by its text
        const std::vector<int> textWidths = PDFTableExport::getColumnWidths(table);
        for (size_t i = 0; i < anchors.size(); ++i)
        {
            int width = 0;
            if (i + 1 < anchors.size())
            {
                width = qBound(2, qRound((anchors[i + 1] - anchors[i]) / 5.25), 80);
            }
            else
            {
                width = i < textWidths.size() ? textWidths[i] : 10;
            }
            columnWidths->push_back(width);
        }
    }

    return table;
}

PDFOperationResult PDFXlsxExporter::exportDocument(const PDFDocument* document, const std::vector<PDFInteger>& pageIndices, PDFXlsxWorkbook& workbook) const
{
    workbook = PDFXlsxWorkbook();

    PDFDocxExportSettings settings;
    settings.includeGraphics = false;
    settings.includeAnnotations = m_settings.includeAnnotations;

    PDFDocxExporter exporter(settings);
    exporter.setOperationControl(m_operationControl);
    exporter.setProgressCallback(m_progressCallback);

    const std::vector<PDFInteger> indices = PDFOfficeExporterHelper::getPageIndices(document, pageIndices);
    std::vector<PDFOfficePage> pages;

    // Excel has no page size, the text is not scaled. Values of the grids of the
    // calculation points are closer than the columns of the tables, so a smaller
    // gap separates the cells (word spaces are about 0.3 of the font size).
    PDFOperationResult result = exporter.extractPages(document, indices, std::numeric_limits<PDFReal>::max(), COLUMN_GAP, pages);
    if (!result)
    {
        return result;
    }

    for (size_t i = 0; i < pages.size(); ++i)
    {
        std::vector<int> columnWidths;
        PDFTextTable table = createPageTable(pages[i], &columnWidths);
        if (table.empty())
        {
            table.push_back(QStringList() << (pages[i].isScanned ? QString() : PDFTranslationContext::tr("(no text on this page)")));
        }

        workbook.addSheet(PDFTranslationContext::tr("Page %1").arg(indices[i] + 1), PDFTableExport::createRows(table, 0), std::move(columnWidths), 0);
    }

    return true;
}

PDFOperationResult PDFXlsxExporter::exportDocument(const PDFDocument* document, const std::vector<PDFInteger>& pageIndices, QByteArray& data) const
{
    data.clear();

    PDFXlsxWorkbook workbook;
    PDFOperationResult result = exportDocument(document, pageIndices, workbook);
    if (!result)
    {
        return result;
    }

    data = workbook.create(m_settings.compress);
    return true;
}

PDFOperationResult PDFXlsxExporter::exportDocument(const PDFDocument* document, const std::vector<PDFInteger>& pageIndices, const QString& fileName) const
{
    QByteArray data;
    PDFOperationResult result = exportDocument(document, pageIndices, data);
    if (!result)
    {
        return result;
    }

    return PDFOfficeExporterHelper::writeFile(fileName, data);
}

PDFPptxExporter::PDFPptxExporter(PDFOfficeExportSettings settings) :
    m_settings(settings)
{

}

PDFOperationResult PDFPptxExporter::exportDocument(const PDFDocument* document, const std::vector<PDFInteger>& pageIndices, QByteArray& data) const
{
    data.clear();

    if (!document)
    {
        return PDFTranslationContext::tr("No document to export.");
    }

    const std::vector<PDFInteger> indices = PDFOfficeExporterHelper::getPageIndices(document, pageIndices);
    const PDFCatalog* catalog = document->getCatalog();

    // Resolution of the pictures: the largest page has at most the maximal size of the picture
    PDFReal largestSize = 72.0;
    for (const PDFInteger pageIndex : indices)
    {
        if (pageIndex >= 0 && size_t(pageIndex) < catalog->getPageCount())
        {
            if (const PDFPage* page = catalog->getPage(size_t(pageIndex)))
            {
                const QRectF box = page->getCropBox().isValid() ? page->getCropBox() : page->getMediaBox();
                largestSize = qMax(largestSize, qMin(qMax(box.width(), box.height()), MAXIMAL_SLIDE_SIZE));
            }
        }
    }

    PDFDocxExportSettings settings;
    settings.includeGraphics = true;
    settings.includeAnnotations = m_settings.includeAnnotations;
    settings.pictureOfScannedPages = true;
    settings.graphicsResolution = qBound(36, qMin(m_settings.graphicsResolution, int(m_settings.maximalPictureSize * 72.0 / largestSize)), 600);

    PDFDocxExporter exporter(settings);
    exporter.setOperationControl(m_operationControl);
    exporter.setProgressCallback(m_progressCallback);

    std::vector<PDFOfficePage> pages;
    PDFOperationResult result = exporter.extractPages(document, indices, MAXIMAL_SLIDE_SIZE, TEXT_BOX_GAP, pages);
    if (!result)
    {
        return result;
    }

    // Size of the slides is the size of the first page (PowerPoint has a single slide size, 1 - 56 inches)
    const PDFReal slideWidth = qBound(72.0, pages.front().width, MAXIMAL_SLIDE_SIZE);
    const PDFReal slideHeight = qBound(72.0, pages.front().height, MAXIMAL_SLIDE_SIZE);

    std::vector<std::pair<QString, QByteArray>> files;
    files.emplace_back(QStringLiteral("[Content_Types].xml"), PDFOfficeExporterHelper::createPptxContentTypes(pages.size()));
    files.emplace_back(QStringLiteral("_rels/.rels"), PDFOfficeExporterHelper::createPptxRootRelationships());
    files.emplace_back(QStringLiteral("docProps/core.xml"), PDFOfficeExporterHelper::createPptxCoreProperties(document));
    files.emplace_back(QStringLiteral("docProps/app.xml"), PDFOfficeExporterHelper::createPptxAppProperties(pages.size()));
    files.emplace_back(QStringLiteral("ppt/presentation.xml"), PDFOfficeExporterHelper::createPptxPresentation(pages.size(), PDFOfficeExporterHelper::toEmu(slideWidth), PDFOfficeExporterHelper::toEmu(slideHeight)));
    files.emplace_back(QStringLiteral("ppt/_rels/presentation.xml.rels"), PDFOfficeExporterHelper::createPptxPresentationRelationships(pages.size()));
    files.emplace_back(QStringLiteral("ppt/presProps.xml"), PDFOfficeExporterHelper::createPptxPresProps());
    files.emplace_back(QStringLiteral("ppt/viewProps.xml"), PDFOfficeExporterHelper::createPptxViewProps());
    files.emplace_back(QStringLiteral("ppt/tableStyles.xml"), PDFOfficeExporterHelper::createPptxTableStyles());
    files.emplace_back(QStringLiteral("ppt/theme/theme1.xml"), PDFOfficeExporterHelper::createPptxTheme());
    files.emplace_back(QStringLiteral("ppt/slideMasters/slideMaster1.xml"), PDFOfficeExporterHelper::createPptxSlideMaster());
    files.emplace_back(QStringLiteral("ppt/slideMasters/_rels/slideMaster1.xml.rels"), PDFOfficeExporterHelper::createPptxSlideMasterRelationships());
    files.emplace_back(QStringLiteral("ppt/slideLayouts/slideLayout1.xml"), PDFOfficeExporterHelper::createPptxSlideLayout());
    files.emplace_back(QStringLiteral("ppt/slideLayouts/_rels/slideLayout1.xml.rels"), PDFOfficeExporterHelper::createPptxSlideLayoutRelationships());

    for (size_t i = 0; i < pages.size(); ++i)
    {
        const bool hasPicture = !pages[i].backgroundPng.isEmpty();
        files.emplace_back(QStringLiteral("ppt/slides/slide%1.xml").arg(i + 1), PDFOfficeExporterHelper::createPptxSlide(pages[i], slideWidth, slideHeight, hasPicture));
        files.emplace_back(QStringLiteral("ppt/slides/_rels/slide%1.xml.rels").arg(i + 1), PDFOfficeExporterHelper::createPptxSlideRelationships(hasPicture, i + 1));
    }

    for (size_t i = 0; i < pages.size(); ++i)
    {
        if (!pages[i].backgroundPng.isEmpty())
        {
            files.emplace_back(QStringLiteral("ppt/media/image%1.png").arg(i + 1), pages[i].backgroundPng);
        }
    }

    data = PDFDocxExporter::createZipArchive(files, m_settings.compress);
    return true;
}

PDFOperationResult PDFPptxExporter::exportDocument(const PDFDocument* document, const std::vector<PDFInteger>& pageIndices, const QString& fileName) const
{
    QByteArray data;
    PDFOperationResult result = exportDocument(document, pageIndices, data);
    if (!result)
    {
        return result;
    }

    return PDFOfficeExporterHelper::writeFile(fileName, data);
}

QByteArray PDFOfficeExporterHelper::createPptxContentTypes(size_t slideCount)
{
    QByteArray data;
    QXmlStreamWriter writer(&data);
    writer.writeStartDocument(QStringLiteral("1.0"), true);
    writer.writeStartElement(QStringLiteral("Types"));
    writer.writeDefaultNamespace(QStringLiteral("http://schemas.openxmlformats.org/package/2006/content-types"));

    auto writeDefault = [&writer](const char* extension, const char* contentType)
    {
        writer.writeEmptyElement(QStringLiteral("Default"));
        writer.writeAttribute(QStringLiteral("Extension"), QString::fromLatin1(extension));
        writer.writeAttribute(QStringLiteral("ContentType"), QString::fromLatin1(contentType));
    };
    auto writeOverride = [&writer](const QString& partName, const char* contentType)
    {
        writer.writeEmptyElement(QStringLiteral("Override"));
        writer.writeAttribute(QStringLiteral("PartName"), partName);
        writer.writeAttribute(QStringLiteral("ContentType"), QString::fromLatin1(contentType));
    };

    writeDefault("rels", "application/vnd.openxmlformats-package.relationships+xml");
    writeDefault("xml", "application/xml");
    writeDefault("png", "image/png");
    writeOverride(QStringLiteral("/ppt/presentation.xml"), "application/vnd.openxmlformats-officedocument.presentationml.presentation.main+xml");
    writeOverride(QStringLiteral("/ppt/presProps.xml"), "application/vnd.openxmlformats-officedocument.presentationml.presProps+xml");
    writeOverride(QStringLiteral("/ppt/viewProps.xml"), "application/vnd.openxmlformats-officedocument.presentationml.viewProps+xml");
    writeOverride(QStringLiteral("/ppt/tableStyles.xml"), "application/vnd.openxmlformats-officedocument.presentationml.tableStyles+xml");
    writeOverride(QStringLiteral("/ppt/theme/theme1.xml"), "application/vnd.openxmlformats-officedocument.theme+xml");
    writeOverride(QStringLiteral("/ppt/slideMasters/slideMaster1.xml"), "application/vnd.openxmlformats-officedocument.presentationml.slideMaster+xml");
    writeOverride(QStringLiteral("/ppt/slideLayouts/slideLayout1.xml"), "application/vnd.openxmlformats-officedocument.presentationml.slideLayout+xml");
    for (size_t i = 0; i < slideCount; ++i)
    {
        writeOverride(QStringLiteral("/ppt/slides/slide%1.xml").arg(i + 1), "application/vnd.openxmlformats-officedocument.presentationml.slide+xml");
    }
    writeOverride(QStringLiteral("/docProps/core.xml"), "application/vnd.openxmlformats-package.core-properties+xml");
    writeOverride(QStringLiteral("/docProps/app.xml"), "application/vnd.openxmlformats-officedocument.extended-properties+xml");

    writer.writeEndElement();
    writer.writeEndDocument();
    return data;
}

QByteArray PDFOfficeExporterHelper::createPptxRootRelationships()
{
    return QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                             "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                             "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"ppt/presentation.xml\"/>"
                             "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties\" Target=\"docProps/core.xml\"/>"
                             "<Relationship Id=\"rId3\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/extended-properties\" Target=\"docProps/app.xml\"/>"
                             "</Relationships>");
}

QByteArray PDFOfficeExporterHelper::createPptxPresentation(size_t slideCount, qint64 width, qint64 height)
{
    QByteArray data;
    QXmlStreamWriter writer(&data);
    writer.writeStartDocument(QStringLiteral("1.0"), true);
    writer.writeStartElement(QStringLiteral("p:presentation"));
    writer.writeNamespace(QString::fromLatin1(NS_A), QStringLiteral("a"));
    writer.writeNamespace(QString::fromLatin1(NS_R), QStringLiteral("r"));
    writer.writeNamespace(QString::fromLatin1(NS_P), QStringLiteral("p"));
    writer.writeAttribute(QStringLiteral("saveSubsetFonts"), QStringLiteral("1"));

    writer.writeStartElement(QStringLiteral("p:sldMasterIdLst"));
    writer.writeEmptyElement(QStringLiteral("p:sldMasterId"));
    writer.writeAttribute(QStringLiteral("id"), QStringLiteral("2147483648"));
    writer.writeAttribute(QStringLiteral("r:id"), QStringLiteral("rId1"));
    writer.writeEndElement();

    writer.writeStartElement(QStringLiteral("p:sldIdLst"));
    for (size_t i = 0; i < slideCount; ++i)
    {
        writer.writeEmptyElement(QStringLiteral("p:sldId"));
        writer.writeAttribute(QStringLiteral("id"), QString::number(256 + i));
        writer.writeAttribute(QStringLiteral("r:id"), QStringLiteral("rId%1").arg(i + 10));
    }
    writer.writeEndElement();

    writer.writeEmptyElement(QStringLiteral("p:sldSz"));
    writer.writeAttribute(QStringLiteral("cx"), QString::number(width));
    writer.writeAttribute(QStringLiteral("cy"), QString::number(height));

    writer.writeEmptyElement(QStringLiteral("p:notesSz"));
    writer.writeAttribute(QStringLiteral("cx"), QStringLiteral("6858000"));
    writer.writeAttribute(QStringLiteral("cy"), QStringLiteral("9144000"));

    writer.writeEndElement();
    writer.writeEndDocument();
    return data;
}

QByteArray PDFOfficeExporterHelper::createPptxPresentationRelationships(size_t slideCount)
{
    QByteArray data;
    QXmlStreamWriter writer(&data);
    writer.writeStartDocument(QStringLiteral("1.0"), true);
    writer.writeStartElement(QStringLiteral("Relationships"));
    writer.writeDefaultNamespace(QString::fromLatin1(NS_RELATIONSHIPS));

    auto writeRelationship = [&writer](const QString& id, const char* type, const QString& target)
    {
        writer.writeEmptyElement(QStringLiteral("Relationship"));
        writer.writeAttribute(QStringLiteral("Id"), id);
        writer.writeAttribute(QStringLiteral("Type"), QString::fromLatin1(REL_OFFICE) + QString::fromLatin1(type));
        writer.writeAttribute(QStringLiteral("Target"), target);
    };

    writeRelationship(QStringLiteral("rId1"), "slideMaster", QStringLiteral("slideMasters/slideMaster1.xml"));
    writeRelationship(QStringLiteral("rId2"), "theme", QStringLiteral("theme/theme1.xml"));
    writeRelationship(QStringLiteral("rId3"), "presProps", QStringLiteral("presProps.xml"));
    writeRelationship(QStringLiteral("rId4"), "viewProps", QStringLiteral("viewProps.xml"));
    writeRelationship(QStringLiteral("rId5"), "tableStyles", QStringLiteral("tableStyles.xml"));
    for (size_t i = 0; i < slideCount; ++i)
    {
        writeRelationship(QStringLiteral("rId%1").arg(i + 10), "slide", QStringLiteral("slides/slide%1.xml").arg(i + 1));
    }

    writer.writeEndElement();
    writer.writeEndDocument();
    return data;
}

QByteArray PDFOfficeExporterHelper::createPptxSlideMaster()
{
    return QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                             "<p:sldMaster xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" xmlns:p=\"http://schemas.openxmlformats.org/presentationml/2006/main\">"
                             "<p:cSld><p:bg><p:bgRef idx=\"1001\"><a:schemeClr val=\"bg1\"/></p:bgRef></p:bg>"
                             "<p:spTree><p:nvGrpSpPr><p:cNvPr id=\"1\" name=\"\"/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr>"
                             "<p:grpSpPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"0\" cy=\"0\"/><a:chOff x=\"0\" y=\"0\"/><a:chExt cx=\"0\" cy=\"0\"/></a:xfrm></p:grpSpPr></p:spTree></p:cSld>"
                             "<p:clrMap bg1=\"lt1\" tx1=\"dk1\" bg2=\"lt2\" tx2=\"dk2\" accent1=\"accent1\" accent2=\"accent2\" accent3=\"accent3\" accent4=\"accent4\" accent5=\"accent5\" accent6=\"accent6\" hlink=\"hlink\" folHlink=\"folHlink\"/>"
                             "<p:sldLayoutIdLst><p:sldLayoutId id=\"2147483649\" r:id=\"rId1\"/></p:sldLayoutIdLst>"
                             "<p:txStyles><p:titleStyle><a:lvl1pPr><a:defRPr sz=\"4400\"><a:solidFill><a:schemeClr val=\"tx1\"/></a:solidFill><a:latin typeface=\"+mj-lt\"/></a:defRPr></a:lvl1pPr></p:titleStyle>"
                             "<p:bodyStyle><a:lvl1pPr><a:defRPr sz=\"1800\"><a:solidFill><a:schemeClr val=\"tx1\"/></a:solidFill><a:latin typeface=\"+mn-lt\"/></a:defRPr></a:lvl1pPr></p:bodyStyle>"
                             "<p:otherStyle><a:lvl1pPr><a:defRPr sz=\"1800\"><a:solidFill><a:schemeClr val=\"tx1\"/></a:solidFill><a:latin typeface=\"+mn-lt\"/></a:defRPr></a:lvl1pPr></p:otherStyle></p:txStyles>"
                             "</p:sldMaster>");
}

QByteArray PDFOfficeExporterHelper::createPptxSlideMasterRelationships()
{
    return QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                             "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                             "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/slideLayout\" Target=\"../slideLayouts/slideLayout1.xml\"/>"
                             "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/theme\" Target=\"../theme/theme1.xml\"/>"
                             "</Relationships>");
}

QByteArray PDFOfficeExporterHelper::createPptxSlideLayout()
{
    return QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                             "<p:sldLayout xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" xmlns:p=\"http://schemas.openxmlformats.org/presentationml/2006/main\" type=\"blank\" preserve=\"1\">"
                             "<p:cSld name=\"Blank\"><p:spTree><p:nvGrpSpPr><p:cNvPr id=\"1\" name=\"\"/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr>"
                             "<p:grpSpPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"0\" cy=\"0\"/><a:chOff x=\"0\" y=\"0\"/><a:chExt cx=\"0\" cy=\"0\"/></a:xfrm></p:grpSpPr></p:spTree></p:cSld>"
                             "<p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr>"
                             "</p:sldLayout>");
}

QByteArray PDFOfficeExporterHelper::createPptxSlideLayoutRelationships()
{
    return QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                             "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                             "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/slideMaster\" Target=\"../slideMasters/slideMaster1.xml\"/>"
                             "</Relationships>");
}

QByteArray PDFOfficeExporterHelper::createPptxTheme()
{
    return QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                             "<a:theme xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" name=\"Office Theme\"><a:themeElements>"
                             "<a:clrScheme name=\"Office\">"
                             "<a:dk1><a:sysClr val=\"windowText\" lastClr=\"000000\"/></a:dk1><a:lt1><a:sysClr val=\"window\" lastClr=\"FFFFFF\"/></a:lt1>"
                             "<a:dk2><a:srgbClr val=\"44546A\"/></a:dk2><a:lt2><a:srgbClr val=\"E7E6E6\"/></a:lt2>"
                             "<a:accent1><a:srgbClr val=\"4472C4\"/></a:accent1><a:accent2><a:srgbClr val=\"ED7D31\"/></a:accent2>"
                             "<a:accent3><a:srgbClr val=\"A5A5A5\"/></a:accent3><a:accent4><a:srgbClr val=\"FFC000\"/></a:accent4>"
                             "<a:accent5><a:srgbClr val=\"5B9BD5\"/></a:accent5><a:accent6><a:srgbClr val=\"70AD47\"/></a:accent6>"
                             "<a:hlink><a:srgbClr val=\"0563C1\"/></a:hlink><a:folHlink><a:srgbClr val=\"954F72\"/></a:folHlink></a:clrScheme>"
                             "<a:fontScheme name=\"Office\"><a:majorFont><a:latin typeface=\"Calibri Light\"/><a:ea typeface=\"\"/><a:cs typeface=\"\"/></a:majorFont>"
                             "<a:minorFont><a:latin typeface=\"Calibri\"/><a:ea typeface=\"\"/><a:cs typeface=\"\"/></a:minorFont></a:fontScheme>"
                             "<a:fmtScheme name=\"Office\">"
                             "<a:fillStyleLst><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill></a:fillStyleLst>"
                             "<a:lnStyleLst><a:ln w=\"6350\"><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill></a:ln><a:ln w=\"12700\"><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill></a:ln><a:ln w=\"19050\"><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill></a:ln></a:lnStyleLst>"
                             "<a:effectStyleLst><a:effectStyle><a:effectLst/></a:effectStyle><a:effectStyle><a:effectLst/></a:effectStyle><a:effectStyle><a:effectLst/></a:effectStyle></a:effectStyleLst>"
                             "<a:bgFillStyleLst><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill></a:bgFillStyleLst>"
                             "</a:fmtScheme></a:themeElements><a:objectDefaults/><a:extraClrSchemeLst/></a:theme>");
}

QByteArray PDFOfficeExporterHelper::createPptxPresProps()
{
    return QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                             "<p:presentationPr xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" xmlns:p=\"http://schemas.openxmlformats.org/presentationml/2006/main\"/>");
}

QByteArray PDFOfficeExporterHelper::createPptxViewProps()
{
    return QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                             "<p:viewPr xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" xmlns:p=\"http://schemas.openxmlformats.org/presentationml/2006/main\">"
                             "<p:normalViewPr><p:restoredLeft sz=\"15620\"/><p:restoredTop sz=\"94660\"/></p:normalViewPr><p:gridSpacing cx=\"76200\" cy=\"76200\"/></p:viewPr>");
}

QByteArray PDFOfficeExporterHelper::createPptxTableStyles()
{
    return QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                             "<a:tblStyleLst xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" def=\"{5C22544A-7EE6-4342-B048-85BDC9FD1C3A}\"/>");
}

QByteArray PDFOfficeExporterHelper::createPptxAppProperties(size_t slideCount)
{
    QByteArray data;
    QXmlStreamWriter writer(&data);
    writer.writeStartDocument(QStringLiteral("1.0"), true);
    writer.writeStartElement(QStringLiteral("Properties"));
    writer.writeDefaultNamespace(QStringLiteral("http://schemas.openxmlformats.org/officeDocument/2006/extended-properties"));
    writer.writeTextElement(QStringLiteral("Application"), QStringLiteral("PDF4QT"));
    writer.writeTextElement(QStringLiteral("Slides"), QString::number(slideCount));
    writer.writeEndElement();
    writer.writeEndDocument();
    return data;
}

QByteArray PDFOfficeExporterHelper::createPptxCoreProperties(const PDFDocument* document)
{
    QByteArray data;
    QXmlStreamWriter writer(&data);
    writer.writeStartDocument(QStringLiteral("1.0"), true);
    writer.writeStartElement(QStringLiteral("cp:coreProperties"));
    writer.writeNamespace(QStringLiteral("http://schemas.openxmlformats.org/package/2006/metadata/core-properties"), QStringLiteral("cp"));
    writer.writeNamespace(QStringLiteral("http://purl.org/dc/elements/1.1/"), QStringLiteral("dc"));

    const PDFDocumentInfo* info = document->getInfo();
    if (info && !info->title.isEmpty())
    {
        writer.writeTextElement(QStringLiteral("dc:title"), getXmlText(info->title));
    }
    if (info && !info->author.isEmpty())
    {
        writer.writeTextElement(QStringLiteral("dc:creator"), getXmlText(info->author));
    }

    writer.writeEndElement();
    writer.writeEndDocument();
    return data;
}

QByteArray PDFOfficeExporterHelper::createPptxSlide(const PDFOfficePage& page, PDFReal slideWidth, PDFReal slideHeight, bool hasPicture)
{
    // Page is fitted into the slide and centered
    const PDFReal scale = qMin(slideWidth / qMax(page.width, 1.0), slideHeight / qMax(page.height, 1.0));
    const PDFReal offsetX = (slideWidth - page.width * scale) * 0.5;
    const PDFReal offsetY = (slideHeight - page.height * scale) * 0.5;

    QByteArray data;
    QXmlStreamWriter writer(&data);
    writer.writeStartDocument(QStringLiteral("1.0"), true);
    writer.writeStartElement(QStringLiteral("p:sld"));
    writer.writeNamespace(QString::fromLatin1(NS_A), QStringLiteral("a"));
    writer.writeNamespace(QString::fromLatin1(NS_R), QStringLiteral("r"));
    writer.writeNamespace(QString::fromLatin1(NS_P), QStringLiteral("p"));

    writer.writeStartElement(QStringLiteral("p:cSld"));
    writer.writeStartElement(QStringLiteral("p:spTree"));

    writer.writeStartElement(QStringLiteral("p:nvGrpSpPr"));
    writer.writeEmptyElement(QStringLiteral("p:cNvPr"));
    writer.writeAttribute(QStringLiteral("id"), QStringLiteral("1"));
    writer.writeAttribute(QStringLiteral("name"), QString());
    writer.writeEmptyElement(QStringLiteral("p:cNvGrpSpPr"));
    writer.writeEmptyElement(QStringLiteral("p:nvPr"));
    writer.writeEndElement();

    writer.writeStartElement(QStringLiteral("p:grpSpPr"));
    writer.writeStartElement(QStringLiteral("a:xfrm"));
    for (const char* element : { "a:off", "a:ext", "a:chOff", "a:chExt" })
    {
        writer.writeEmptyElement(QString::fromLatin1(element));
        const bool isOffset = QByteArray(element).contains("Off") || QByteArray(element).contains("off");
        writer.writeAttribute(isOffset ? QStringLiteral("x") : QStringLiteral("cx"), QStringLiteral("0"));
        writer.writeAttribute(isOffset ? QStringLiteral("y") : QStringLiteral("cy"), QStringLiteral("0"));
    }
    writer.writeEndElement();
    writer.writeEndElement();

    auto writeTransform = [&](const QRectF& rect)
    {
        writer.writeStartElement(QStringLiteral("a:xfrm"));
        writer.writeEmptyElement(QStringLiteral("a:off"));
        writer.writeAttribute(QStringLiteral("x"), QString::number(toEmu(offsetX + rect.left() * scale)));
        writer.writeAttribute(QStringLiteral("y"), QString::number(toEmu(offsetY + rect.top() * scale)));
        writer.writeEmptyElement(QStringLiteral("a:ext"));
        writer.writeAttribute(QStringLiteral("cx"), QString::number(qMax<qint64>(1, toEmu(rect.width() * scale))));
        writer.writeAttribute(QStringLiteral("cy"), QString::number(qMax<qint64>(1, toEmu(rect.height() * scale))));
        writer.writeEndElement();
        writer.writeStartElement(QStringLiteral("a:prstGeom"));
        writer.writeAttribute(QStringLiteral("prst"), QStringLiteral("rect"));
        writer.writeEmptyElement(QStringLiteral("a:avLst"));
        writer.writeEndElement();
    };

    int shapeId = 2;

    if (hasPicture)
    {
        writer.writeStartElement(QStringLiteral("p:pic"));
        writer.writeStartElement(QStringLiteral("p:nvPicPr"));
        writer.writeEmptyElement(QStringLiteral("p:cNvPr"));
        writer.writeAttribute(QStringLiteral("id"), QString::number(shapeId++));
        writer.writeAttribute(QStringLiteral("name"), QStringLiteral("Page"));
        writer.writeStartElement(QStringLiteral("p:cNvPicPr"));
        writer.writeEmptyElement(QStringLiteral("a:picLocks"));
        writer.writeAttribute(QStringLiteral("noChangeAspect"), QStringLiteral("1"));
        writer.writeEndElement();
        writer.writeEmptyElement(QStringLiteral("p:nvPr"));
        writer.writeEndElement();

        writer.writeStartElement(QStringLiteral("p:blipFill"));
        writer.writeEmptyElement(QStringLiteral("a:blip"));
        writer.writeAttribute(QStringLiteral("r:embed"), QStringLiteral("rId2"));
        writer.writeStartElement(QStringLiteral("a:stretch"));
        writer.writeEmptyElement(QStringLiteral("a:fillRect"));
        writer.writeEndElement();
        writer.writeEndElement();

        writer.writeStartElement(QStringLiteral("p:spPr"));
        writeTransform(QRectF(0.0, 0.0, page.width, page.height));
        writer.writeEndElement();
        writer.writeEndElement();
    }

    for (const PDFOfficeTextLine& line : page.lines)
    {
        for (const PDFOfficeTextSegment& segment : line.segments)
        {
            const QString text = getXmlText(segment.text);
            if (text.isEmpty())
            {
                continue;
            }

            const PDFReal fontSize = segment.fontSize * scale;

            // Top of the first line of a text box without the insets is at about 0.9
            // of the font size above the baseline
            QRectF rect = segment.rect;
            rect.moveTop(segment.baseline - 0.9 * segment.fontSize);
            rect.setHeight(1.2 * segment.fontSize);

            writer.writeStartElement(QStringLiteral("p:sp"));
            writer.writeStartElement(QStringLiteral("p:nvSpPr"));
            writer.writeEmptyElement(QStringLiteral("p:cNvPr"));
            writer.writeAttribute(QStringLiteral("id"), QString::number(shapeId++));
            writer.writeAttribute(QStringLiteral("name"), QStringLiteral("Text %1").arg(shapeId - 2));
            writer.writeEmptyElement(QStringLiteral("p:cNvSpPr"));
            writer.writeAttribute(QStringLiteral("txBox"), QStringLiteral("1"));
            writer.writeEmptyElement(QStringLiteral("p:nvPr"));
            writer.writeEndElement();

            writer.writeStartElement(QStringLiteral("p:spPr"));
            writeTransform(rect);
            writer.writeEmptyElement(QStringLiteral("a:noFill"));
            writer.writeEndElement();

            writer.writeStartElement(QStringLiteral("p:txBody"));
            writer.writeStartElement(QStringLiteral("a:bodyPr"));
            writer.writeAttribute(QStringLiteral("wrap"), QStringLiteral("none"));
            writer.writeAttribute(QStringLiteral("lIns"), QStringLiteral("0"));
            writer.writeAttribute(QStringLiteral("tIns"), QStringLiteral("0"));
            writer.writeAttribute(QStringLiteral("rIns"), QStringLiteral("0"));
            writer.writeAttribute(QStringLiteral("bIns"), QStringLiteral("0"));
            writer.writeAttribute(QStringLiteral("anchor"), QStringLiteral("t"));
            writer.writeEmptyElement(QStringLiteral("a:noAutofit"));
            writer.writeEndElement();
            writer.writeEmptyElement(QStringLiteral("a:lstStyle"));

            writer.writeStartElement(QStringLiteral("a:p"));
            writer.writeStartElement(QStringLiteral("a:r"));
            writer.writeStartElement(QStringLiteral("a:rPr"));
            writer.writeAttribute(QStringLiteral("lang"), QStringLiteral("en-US"));
            writer.writeAttribute(QStringLiteral("sz"), QString::number(qBound(100, qRound(fontSize * 100.0), 400000)));
            writer.writeAttribute(QStringLiteral("b"), segment.bold ? QStringLiteral("1") : QStringLiteral("0"));
            writer.writeAttribute(QStringLiteral("i"), segment.italic ? QStringLiteral("1") : QStringLiteral("0"));
            writer.writeAttribute(QStringLiteral("dirty"), QStringLiteral("0"));

            if (page.isScanned)
            {
                // Recognized text of a scan is invisible, the scan is the picture
                writer.writeEmptyElement(QStringLiteral("a:noFill"));
            }
            else
            {
                writer.writeStartElement(QStringLiteral("a:solidFill"));
                writer.writeEmptyElement(QStringLiteral("a:srgbClr"));
                writer.writeAttribute(QStringLiteral("val"), QStringLiteral("%1%2%3").arg(qRed(segment.color), 2, 16, QChar('0')).arg(qGreen(segment.color), 2, 16, QChar('0')).arg(qBlue(segment.color), 2, 16, QChar('0')).toUpper());
                writer.writeEndElement();
            }

            if (!segment.fontFamily.isEmpty())
            {
                writer.writeEmptyElement(QStringLiteral("a:latin"));
                writer.writeAttribute(QStringLiteral("typeface"), getXmlText(segment.fontFamily));
            }
            writer.writeEndElement(); // a:rPr

            writer.writeTextElement(QStringLiteral("a:t"), text);
            writer.writeEndElement(); // a:r
            writer.writeEndElement(); // a:p
            writer.writeEndElement(); // p:txBody
            writer.writeEndElement(); // p:sp
        }
    }

    writer.writeEndElement(); // p:spTree
    writer.writeEndElement(); // p:cSld

    writer.writeStartElement(QStringLiteral("p:clrMapOvr"));
    writer.writeEmptyElement(QStringLiteral("a:masterClrMapping"));
    writer.writeEndElement();

    writer.writeEndElement();
    writer.writeEndDocument();
    return data;
}

QByteArray PDFOfficeExporterHelper::createPptxSlideRelationships(bool hasPicture, size_t pictureIndex)
{
    QByteArray data;
    QXmlStreamWriter writer(&data);
    writer.writeStartDocument(QStringLiteral("1.0"), true);
    writer.writeStartElement(QStringLiteral("Relationships"));
    writer.writeDefaultNamespace(QString::fromLatin1(NS_RELATIONSHIPS));

    writer.writeEmptyElement(QStringLiteral("Relationship"));
    writer.writeAttribute(QStringLiteral("Id"), QStringLiteral("rId1"));
    writer.writeAttribute(QStringLiteral("Type"), QString::fromLatin1(REL_OFFICE) + QStringLiteral("slideLayout"));
    writer.writeAttribute(QStringLiteral("Target"), QStringLiteral("../slideLayouts/slideLayout1.xml"));

    if (hasPicture)
    {
        writer.writeEmptyElement(QStringLiteral("Relationship"));
        writer.writeAttribute(QStringLiteral("Id"), QStringLiteral("rId2"));
        writer.writeAttribute(QStringLiteral("Type"), QString::fromLatin1(REL_OFFICE) + QStringLiteral("image"));
        writer.writeAttribute(QStringLiteral("Target"), QStringLiteral("../media/image%1.png").arg(pictureIndex));
    }

    writer.writeEndElement();
    writer.writeEndDocument();
    return data;
}

}   // namespace pdf
