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
#include "pdfdocxexporter.h"
#include "pdfxlsxwriter.h"
#include "pdfdocument.h"
#include "pdfdocumentreader.h"
#include "pdfoperationcontrol.h"

#include <QtTest>
#include <QImage>
#include <QTemporaryDir>
#include <QXmlStreamReader>

#include <filesystem>
#include <map>

using namespace pdf;

/// Cell of a sheet read back by the test
struct OfficeTestCell
{
    bool isNumber = false;
    QString text;
    double value = 0.0;
    int style = 0;
};

/// Text box of a slide read back by the test
struct OfficeTestTextBox
{
    QString text;
    qint64 x = 0;
    qint64 y = 0;
    int size = 0;
    bool bold = false;
    bool invisible = false;
    QString color;
    QString font;
};

class OfficeExporterTest : public QObject
{
    Q_OBJECT

private slots:
    void parseNumber();
    void tableRows();
    void tableClipboard();
    void tableWorkbook();
    void pageTable();
    void documentToExcel();
    void documentToPowerPoint();
    void exportToFiles();
    void invalidInput();
    void realDocument();

private:
    static QByteArray createPdf(const std::vector<QByteArray>& objects);

    /// Page 1: title, schedule with four columns, gray box; page 2: ARCH D sheet
    /// (36 x 24 inches); page 3: scan with an invisible text
    static PDFDocument createDocument();

    static std::map<QString, QByteArray> readPackage(const QByteArray& data);

    /// Cells of a sheet by their reference ("B3")
    static std::map<QString, OfficeTestCell> readSheet(const QByteArray& sheetXml);

    static std::vector<OfficeTestTextBox> readSlide(const QByteArray& slideXml, bool* hasPicture);

    static bool isWellFormed(const QByteArray& xml);
};

QByteArray OfficeExporterTest::createPdf(const std::vector<QByteArray>& objects)
{
    QByteArray data("%PDF-1.7\n");
    std::vector<qsizetype> offsets;

    for (size_t i = 0; i < objects.size(); ++i)
    {
        offsets.push_back(data.size());
        data += QByteArray::number(qulonglong(i + 1)) + " 0 obj\n" + objects[i] + "\nendobj\n";
    }

    const qsizetype xrefOffset = data.size();
    data += "xref\n0 " + QByteArray::number(qulonglong(objects.size() + 1)) + "\n";
    data += "0000000000 65535 f \n";
    for (qsizetype offset : offsets)
    {
        data += QByteArray::number(qlonglong(offset)).rightJustified(10, '0') + " 00000 n \n";
    }
    data += "trailer\n<< /Size " + QByteArray::number(qulonglong(objects.size() + 1)) + " /Root 1 0 R /Info 10 0 R >>\n";
    data += "startxref\n" + QByteArray::number(qlonglong(xrefOffset)) + "\n%%EOF\n";
    return data;
}

PDFDocument OfficeExporterTest::createDocument()
{
    auto stream = [](const QByteArray& content)
    {
        return "<< /Length " + QByteArray::number(qlonglong(content.size())) + " >>\nstream\n" + content + "\nendstream";
    };

    auto text = [](int x, int y, const char* font, int size, const QByteArray& string)
    {
        return QByteArray("BT /") + font + " " + QByteArray::number(size) + " Tf " + QByteArray::number(x) + " " + QByteArray::number(y) + " Td (" + string + ") Tj ET\n";
    };

    QByteArray content1 = "0.8 g 60 300 492 40 re f 0 g\n";
    content1 += text(72, 720, "F2", 18, "Luminaire Schedule");
    const int columns[] = { 72, 160, 240, 340 };
    const char* rows[][4] = {
        { "TYPE", "QTY", "LUMENS", "DESCRIPTION" },
        { "A", "12", "1,250", "Pole light" },
        { "B", "4", "3000", "Wall pack" },
        { "C1", "007", "45%", "Bollard" },
    };
    for (int row = 0; row < 4; ++row)
    {
        for (int column = 0; column < 4; ++column)
        {
            content1 += text(columns[column], 680 - row * 16, row == 0 ? "F2" : "F1", 10, rows[row][column]);
        }
    }
    content1 += "BT 1 0 0 rg /F1 10 Tf 72 500 Td (Red note) Tj ET\n";

    const QByteArray content2 = text(100, 1600, "F1", 24, "Sheet E-1") + "0 0 1 RG 4 w 100 100 m 2400 1500 l S\n";
    const QByteArray content3 = "0.5 g 0 0 612 792 re f\nBT 3 Tr /F1 12 Tf 72 700 Td (Scanned text) Tj ET";

    std::vector<QByteArray> objects = {
        /* 1 */ "<< /Type /Catalog /Pages 2 0 R >>",
        /* 2 */ "<< /Type /Pages /Kids [ 3 0 R 5 0 R 7 0 R ] /Count 3 >>",
        /* 3 */ "<< /Type /Page /Parent 2 0 R /MediaBox [ 0 0 612 792 ] /Resources 9 0 R /Contents 4 0 R >>",
        /* 4 */ stream(content1),
        /* 5 */ "<< /Type /Page /Parent 2 0 R /MediaBox [ 0 0 2592 1728 ] /Resources 9 0 R /Contents 6 0 R >>",
        /* 6 */ stream(content2),
        /* 7 */ "<< /Type /Page /Parent 2 0 R /MediaBox [ 0 0 612 792 ] /Resources 9 0 R /Contents 8 0 R >>",
        /* 8 */ stream(content3),
        /* 9 */ "<< /Font << /F1 << /Type /Font /Subtype /Type1 /BaseFont /Helvetica >> /F2 << /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold >> >> >>",
        /* 10 */ "<< /Title (Site lighting) /Author (Tester) >>",
    };

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    PDFDocument document = reader.readFromBuffer(createPdf(objects));
    return document;
}

std::map<QString, QByteArray> OfficeExporterTest::readPackage(const QByteArray& data)
{
    std::vector<std::pair<QString, QByteArray>> files;
    std::map<QString, QByteArray> result;
    if (PDFDocxExporter::readZipArchive(data, files))
    {
        for (auto& file : files)
        {
            result[file.first] = file.second;
        }
    }
    return result;
}

std::map<QString, OfficeTestCell> OfficeExporterTest::readSheet(const QByteArray& sheetXml)
{
    std::map<QString, OfficeTestCell> cells;
    QXmlStreamReader reader(sheetXml);
    QString reference;
    OfficeTestCell cell;

    while (!reader.atEnd())
    {
        reader.readNext();
        if (reader.isStartElement())
        {
            if (reader.name() == QLatin1String("c"))
            {
                reference = reader.attributes().value("r").toString();
                cell = OfficeTestCell();
                cell.style = reader.attributes().value("s").toInt();
                cell.isNumber = reader.attributes().value("t").isEmpty();
            }
            else if (reader.name() == QLatin1String("v"))
            {
                cell.value = reader.readElementText().toDouble();
            }
            else if (reader.name() == QLatin1String("t"))
            {
                cell.text += reader.readElementText();
            }
        }
        else if (reader.isEndElement() && reader.name() == QLatin1String("c"))
        {
            cells[reference] = cell;
        }
    }

    return cells;
}

std::vector<OfficeTestTextBox> OfficeExporterTest::readSlide(const QByteArray& slideXml, bool* hasPicture)
{
    std::vector<OfficeTestTextBox> boxes;
    QXmlStreamReader reader(slideXml);
    OfficeTestTextBox box;
    bool inShape = false;
    bool inRunProperties = false;
    *hasPicture = false;

    while (!reader.atEnd())
    {
        reader.readNext();
        const QStringView name = reader.qualifiedName();
        if (reader.isStartElement())
        {
            if (name == QLatin1String("p:pic"))
            {
                *hasPicture = true;
            }
            else if (name == QLatin1String("p:sp"))
            {
                inShape = true;
                box = OfficeTestTextBox();
            }
            else if (inShape && name == QLatin1String("a:off"))
            {
                box.x = reader.attributes().value("x").toLongLong();
                box.y = reader.attributes().value("y").toLongLong();
            }
            else if (inShape && name == QLatin1String("a:rPr"))
            {
                inRunProperties = true;
                box.size = reader.attributes().value("sz").toInt();
                box.bold = reader.attributes().value("b") == QLatin1String("1");
            }
            else if (inRunProperties && name == QLatin1String("a:noFill"))
            {
                box.invisible = true;
            }
            else if (inRunProperties && name == QLatin1String("a:srgbClr"))
            {
                box.color = reader.attributes().value("val").toString();
            }
            else if (inRunProperties && name == QLatin1String("a:latin"))
            {
                box.font = reader.attributes().value("typeface").toString();
            }
            else if (inShape && name == QLatin1String("a:t"))
            {
                box.text += reader.readElementText();
            }
        }
        else if (reader.isEndElement())
        {
            if (name == QLatin1String("a:rPr"))
            {
                inRunProperties = false;
            }
            else if (name == QLatin1String("p:sp"))
            {
                inShape = false;
                boxes.push_back(box);
            }
        }
    }

    return boxes;
}

bool OfficeExporterTest::isWellFormed(const QByteArray& xml)
{
    QXmlStreamReader reader(xml);
    while (!reader.atEnd())
    {
        reader.readNext();
    }
    return !reader.hasError();
}

void OfficeExporterTest::parseNumber()
{
    double value = 0.0;
    int style = -1;

    QVERIFY(PDFTableExport::parseNumber("12", &value, &style));
    QCOMPARE(value, 12.0);
    QCOMPARE(style, int(PDFXlsxWorkbook::StyleDefault));

    QVERIFY(PDFTableExport::parseNumber(" 1,250 ", &value, &style));
    QCOMPARE(value, 1250.0);
    QCOMPARE(style, int(PDFXlsxWorkbook::StyleInteger));

    QVERIFY(PDFTableExport::parseNumber("1,234.75", &value, &style));
    QCOMPARE(value, 1234.75);
    QCOMPARE(style, int(PDFXlsxWorkbook::StyleNumber));

    QVERIFY(PDFTableExport::parseNumber("2.50", &value, &style));
    QCOMPARE(value, 2.5);
    QCOMPARE(style, int(PDFXlsxWorkbook::StyleNumber));

    QVERIFY(PDFTableExport::parseNumber("-3.5", &value, &style));
    QCOMPARE(value, -3.5);
    QCOMPARE(style, int(PDFXlsxWorkbook::StyleOneDecimal));

    QVERIFY(PDFTableExport::parseNumber("1.0", &value, &style));
    QCOMPARE(value, 1.0);
    QCOMPARE(style, int(PDFXlsxWorkbook::StyleOneDecimal));

    QVERIFY(PDFTableExport::parseNumber("0.125", &value, &style));
    QCOMPARE(style, int(PDFXlsxWorkbook::StyleDefault));

    QVERIFY(PDFTableExport::parseNumber("0.75", &value, &style));
    QCOMPARE(value, 0.75);

    QVERIFY(PDFTableExport::parseNumber(".5", &value, &style));
    QCOMPARE(value, 0.5);

    QVERIFY(PDFTableExport::parseNumber("$1,200.00", &value, &style));
    QCOMPARE(value, 1200.0);
    QCOMPARE(style, int(PDFXlsxWorkbook::StyleCurrency));

    QVERIFY(PDFTableExport::parseNumber("-$5", &value, &style));
    QCOMPARE(value, -5.0);

    QVERIFY(PDFTableExport::parseNumber("45%", &value, &style));
    QCOMPARE(value, 0.45);
    QCOMPARE(style, int(PDFXlsxWorkbook::StylePercent));

    QVERIFY(PDFTableExport::parseNumber("0", &value, &style));
    QCOMPARE(value, 0.0);

    // Texts, which Excel would change, stay texts
    for (const char* text : { "", " ", "007", "LT-1", "A1", "3000K", "1,25", "12,3456", "1.2.3", "12 34", "-", ".", "$", "%", "1234567890123456", "1e5", "0x10", "12-34" })
    {
        QVERIFY2(!PDFTableExport::parseNumber(QString::fromLatin1(text), &value, &style), text);
    }
}

void OfficeExporterTest::tableRows()
{
    const PDFTextTable table = {
        { "TYPE", "QTY", "LUMENS", "" },
        { "A", "12", "1,250", "" },
        { "B", "", "=SUM(A1)", "" },
    };

    QCOMPARE(PDFTableExport::guessHeaderRows(table), 1);
    QCOMPARE(PDFTableExport::guessHeaderRows({ { "A", "12" }, { "B", "4" } }), 0);
    QCOMPARE(PDFTableExport::guessHeaderRows({ { "TYPE", "QTY" } }), 0);
    QCOMPARE(PDFTableExport::guessHeaderRows({ { "", "" }, { "B", "4" } }), 0);

    const std::vector<PDFXlsxWorkbook::Row> rows = PDFTableExport::createRows(table, 1);
    QCOMPARE(rows.size(), size_t(3));

    // Header is bold text, empty cells at the end are not written
    QCOMPARE(rows[0].size(), size_t(3));
    QCOMPARE(rows[0][0].type, PDFXlsxWorkbook::Cell::Type::Text);
    QCOMPARE(rows[0][0].style, int(PDFXlsxWorkbook::StyleBold));

    QCOMPARE(rows[1][0].type, PDFXlsxWorkbook::Cell::Type::Text);
    QCOMPARE(rows[1][1].type, PDFXlsxWorkbook::Cell::Type::Number);
    QCOMPARE(rows[1][1].value, 12.0);
    QCOMPARE(rows[1][2].value, 1250.0);

    // A text looking like a formula is a text, never a formula
    QCOMPARE(rows[2][1].type, PDFXlsxWorkbook::Cell::Type::Empty);
    QCOMPARE(rows[2][2].type, PDFXlsxWorkbook::Cell::Type::Text);
    QCOMPARE(rows[2][2].text, QString("=SUM(A1)"));

    const std::vector<int> widths = PDFTableExport::getColumnWidths({ { "A", "A very long description of the luminaire, longer than sixty characters in total" } });
    QCOMPARE(widths.size(), size_t(2));
    QCOMPARE(widths[0], 6);
    QCOMPARE(widths[1], 60);
}

void OfficeExporterTest::tableClipboard()
{
    const PDFTextTable table = {
        { "TYPE", "DESCRIPTION" },
        { "A", "Pole\tlight <LED> & arm" },
    };

    QCOMPARE(PDFTableExport::createTsv(table), QString("TYPE\tDESCRIPTION\nA\tPole light <LED> & arm"));

    const QString html = PDFTableExport::createHtml(table);
    QVERIFY(html.contains(">TYPE</td>"));
    QVERIFY(html.contains(">DESCRIPTION</td>"));
    QVERIFY(html.contains("&lt;LED&gt; &amp; arm"));
    QCOMPARE(html.count("<tr>"), 2);

    // Texts, which Excel would change to a number or a date, have the format of a text
    const QString textHtml = PDFTableExport::createHtml({ { "007", "1-2", "1E5", "12", "$1,250.00", "" } });
    const QString textCell = "<td style=\"mso-number-format:'\\@'\">";
    QVERIFY(textHtml.contains(textCell + "007</td>" + textCell + "1-2</td>" + textCell + "1E5</td><td>12</td><td>$1,250.00</td><td></td>"));
}

void OfficeExporterTest::tableWorkbook()
{
    const PDFTextTable table = {
        { "LUMINAIRE SCHEDULE" },
        { "TYPE", "QTY", "LUMENS" },
        { "A", "12", "1,250" },
        { "B", "4", "3000" },
    };

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString fileName = directory.filePath("schedule.xlsx");

    QString errorMessage;
    QVERIFY2(PDFTableExport::writeXlsx(fileName, table, "Fixture Schedule", 2, &errorMessage), qPrintable(errorMessage));

    QFile file(fileName);
    QVERIFY(file.open(QFile::ReadOnly));
    const std::map<QString, QByteArray> package = readPackage(file.readAll());
    QVERIFY(package.count("xl/workbook.xml"));
    QVERIFY(package.at("xl/workbook.xml").contains("name=\"Fixture Schedule\""));

    const QByteArray sheetXml = package.at("xl/worksheets/sheet1.xml");
    QVERIFY(sheetXml.contains("ySplit=\"2\""));

    std::map<QString, OfficeTestCell> cells = readSheet(sheetXml);
    QCOMPARE(cells["A1"].text, QString("LUMINAIRE SCHEDULE"));
    QCOMPARE(cells["B2"].text, QString("QTY"));
    QVERIFY(!cells["B2"].isNumber);
    QVERIFY(cells["B3"].isNumber);
    QCOMPARE(cells["B3"].value, 12.0);
    QVERIFY(cells["C3"].isNumber);
    QCOMPARE(cells["C3"].value, 1250.0);
    QCOMPARE(cells["A4"].text, QString("B"));
    QCOMPARE(cells["C4"].value, 3000.0);

    // Not a writable place
    QVERIFY(!PDFTableExport::writeXlsx(directory.filePath("missing/schedule.xlsx"), table, "Schedule", 1, &errorMessage));
    QVERIFY(!errorMessage.isEmpty());
}

void OfficeExporterTest::pageTable()
{
    // Two columns of a table and a paragraph, which starts in the first column
    PDFOfficePage page;
    auto addLine = [&page](PDFReal baseline, std::vector<std::pair<PDFReal, QString>> segments)
    {
        PDFOfficeTextLine line;
        line.baseline = baseline;
        line.fontSize = 10.0;
        for (const auto& item : segments)
        {
            PDFOfficeTextSegment segment;
            segment.text = item.second;
            segment.baseline = baseline;
            segment.fontSize = 10.0;
            segment.rect = QRectF(item.first, baseline - 10.0, 30.0, 12.5);
            line.segments.push_back(segment);
        }
        page.lines.push_back(line);
    };

    addLine(100.0, { { 72.0, "TYPE" }, { 200.0, "QTY" } });
    addLine(112.0, { { 73.0, "A" }, { 201.5, "12" } });
    addLine(124.0, { { 72.0, "B" }, { 300.0, "note" } });
    addLine(200.0, { { 72.0, "Paragraph after a gap" } });

    std::vector<int> widths;
    const PDFTextTable table = PDFXlsxExporter::createPageTable(page, &widths);
    QCOMPARE(table.size(), size_t(5));
    QCOMPARE(table[0], QStringList({ "TYPE", "QTY" }));
    QCOMPARE(table[1], QStringList({ "A", "12" }));
    QCOMPARE(table[2], QStringList({ "B", "", "note" }));
    QVERIFY(table[3].isEmpty());
    QCOMPARE(table[4], QStringList({ "Paragraph after a gap" }));

    QCOMPARE(widths.size(), size_t(3));
    QCOMPARE(widths[0], qRound(128.0 / 5.25));

    // Drawing with hundreds of separate labels: the columns are limited
    PDFOfficePage drawing;
    drawing.width = 3000.0;
    for (int i = 0; i < 600; ++i)
    {
        PDFOfficeTextLine line;
        line.baseline = 10.0 + i * 3.0;
        line.fontSize = 2.0;
        PDFOfficeTextSegment segment;
        segment.text = QString::number(i);
        segment.fontSize = 2.0;
        segment.rect = QRectF(i * 4.7, line.baseline - 2.0, 3.0, 2.5);
        line.segments.push_back(segment);
        drawing.lines.push_back(line);
    }
    PDFXlsxExporter::createPageTable(drawing, &widths);
    QVERIFY(widths.size() <= size_t(PDFXlsxExporter::MAXIMAL_COLUMN_COUNT));
    QVERIFY(!widths.empty());

    QVERIFY(PDFXlsxExporter::createPageTable(PDFOfficePage(), &widths).empty());
    QVERIFY(widths.empty());
}

void OfficeExporterTest::documentToExcel()
{
    PDFDocument document = createDocument();
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(3));

    PDFOfficeExportSettings settings;
    settings.compress = false;
    PDFXlsxExporter exporter(settings);

    std::vector<size_t> progress;
    exporter.setProgressCallback([&progress](size_t processed, size_t total) { Q_UNUSED(processed); progress.push_back(total); });

    QByteArray data;
    PDFOperationResult result = exporter.exportDocument(&document, { }, data);
    QVERIFY2(result, qPrintable(result.getErrorMessage()));
    QCOMPARE(progress.size(), size_t(3));

    const std::map<QString, QByteArray> package = readPackage(data);
    const QByteArray workbookXml = package.at("xl/workbook.xml");
    QVERIFY(workbookXml.contains("name=\"Page 1\""));
    QVERIFY(workbookXml.contains("name=\"Page 2\""));
    QVERIFY(workbookXml.contains("name=\"Page 3\""));

    // Page 1: title, then the schedule in four columns with numbers
    std::map<QString, OfficeTestCell> cells = readSheet(package.at("xl/worksheets/sheet1.xml"));
    QCOMPARE(cells["A1"].text, QString("Luminaire Schedule"));

    QString typeRow;
    for (const auto& item : cells)
    {
        if (item.second.text == QLatin1String("TYPE"))
        {
            typeRow = item.first.mid(1);
            QCOMPARE(item.first.left(1), QString("A"));
        }
    }
    QVERIFY(!typeRow.isEmpty());

    const int header = typeRow.toInt();
    QCOMPARE(cells[QString("B%1").arg(header)].text, QString("QTY"));
    QCOMPARE(cells[QString("C%1").arg(header)].text, QString("LUMENS"));
    QCOMPARE(cells[QString("D%1").arg(header)].text, QString("DESCRIPTION"));
    QCOMPARE(cells[QString("A%1").arg(header + 1)].text, QString("A"));
    QVERIFY(cells[QString("B%1").arg(header + 1)].isNumber);
    QCOMPARE(cells[QString("B%1").arg(header + 1)].value, 12.0);
    QCOMPARE(cells[QString("C%1").arg(header + 1)].value, 1250.0);
    QCOMPARE(cells[QString("D%1").arg(header + 1)].text, QString("Pole light"));
    QCOMPARE(cells[QString("C%1").arg(header + 2)].value, 3000.0);
    QCOMPARE(cells[QString("B%1").arg(header + 3)].text, QString("007"));
    QCOMPARE(cells[QString("C%1").arg(header + 3)].value, 0.45);

    // Page 3: recognized text of the scan is exported too
    cells = readSheet(package.at("xl/worksheets/sheet3.xml"));
    QCOMPARE(cells["A1"].text, QString("Scanned text"));

    // Only selected pages
    PDFXlsxWorkbook workbook;
    QVERIFY(exporter.exportDocument(&document, { 1 }, workbook));
    QCOMPARE(workbook.getSheets().size(), size_t(1));
    QCOMPARE(workbook.getSheets().front().name, QString("Page 2"));
    QCOMPARE(workbook.getSheets().front().rows.front().front().text, QString("Sheet E-1"));
}

void OfficeExporterTest::documentToPowerPoint()
{
    PDFDocument document = createDocument();

    PDFOfficeExportSettings settings;
    settings.compress = false;
    settings.graphicsResolution = 72;
    PDFPptxExporter exporter(settings);

    QByteArray data;
    PDFOperationResult result = exporter.exportDocument(&document, { }, data);
    QVERIFY2(result, qPrintable(result.getErrorMessage()));

    const std::map<QString, QByteArray> package = readPackage(data);
    for (const char* part : { "[Content_Types].xml", "_rels/.rels", "docProps/core.xml", "docProps/app.xml", "ppt/presentation.xml",
                              "ppt/_rels/presentation.xml.rels", "ppt/presProps.xml", "ppt/viewProps.xml", "ppt/tableStyles.xml",
                              "ppt/theme/theme1.xml", "ppt/slideMasters/slideMaster1.xml", "ppt/slideMasters/_rels/slideMaster1.xml.rels",
                              "ppt/slideLayouts/slideLayout1.xml", "ppt/slideLayouts/_rels/slideLayout1.xml.rels",
                              "ppt/slides/slide1.xml", "ppt/slides/slide2.xml", "ppt/slides/slide3.xml",
                              "ppt/slides/_rels/slide1.xml.rels", "ppt/media/image1.png", "ppt/media/image2.png", "ppt/media/image3.png" })
    {
        QVERIFY2(package.count(part), part);
    }

    // First part of the package must be the content types
    std::vector<std::pair<QString, QByteArray>> files;
    QVERIFY(PDFDocxExporter::readZipArchive(data, files));
    QCOMPARE(files.front().first, QString("[Content_Types].xml"));

    for (const auto& item : package)
    {
        if (item.first.endsWith(".xml") || item.first.endsWith(".rels"))
        {
            QVERIFY2(isWellFormed(item.second), qPrintable(item.first));
        }
    }

    // Every slide is listed in the content types and in the presentation
    const QByteArray contentTypes = package.at("[Content_Types].xml");
    QCOMPARE(contentTypes.count("presentationml.slide+xml"), 3);
    const QByteArray presentation = package.at("ppt/presentation.xml");
    QCOMPARE(presentation.count("<p:sldId "), 3);
    QVERIFY(presentation.contains("cx=\"7772400\" cy=\"10058400\""));     // 8.5 x 11 inches, the first page
    QVERIFY(package.at("docProps/core.xml").contains("Site lighting"));

    // Slide 1: picture of the graphics and text boxes at their places
    bool hasPicture = false;
    std::vector<OfficeTestTextBox> boxes = readSlide(package.at("ppt/slides/slide1.xml"), &hasPicture);
    QVERIFY(hasPicture);
    QVERIFY(package.at("ppt/slides/_rels/slide1.xml.rels").contains("../media/image1.png"));

    auto findBox = [&boxes](const QString& text) -> const OfficeTestTextBox*
    {
        auto it = std::find_if(boxes.cbegin(), boxes.cend(), [&text](const OfficeTestTextBox& box) { return box.text == text; });
        return it != boxes.cend() ? &*it : nullptr;
    };

    const OfficeTestTextBox* title = findBox("Luminaire Schedule");
    QVERIFY(title);
    QCOMPARE(title->x, qint64(72 * 12700));
    QCOMPARE(title->size, 1800);
    QVERIFY(title->bold);
    QVERIFY(!title->invisible);
    QCOMPARE(title->color, QString("000000"));
    QVERIFY(!title->font.isEmpty());

    // Baseline at 72 points from the top, top of the box 0.9 of the font size above it
    QVERIFY(std::abs(title->y - qint64((72.0 - 0.9 * 18.0) * 12700)) < 2 * 12700);

    const OfficeTestTextBox* lumens = findBox("1,250");
    QVERIFY(lumens);
    QCOMPARE(lumens->x, qint64(240 * 12700));
    QCOMPARE(lumens->size, 1000);

    const OfficeTestTextBox* note = findBox("Red note");
    QVERIFY(note);
    QCOMPARE(note->color, QString("FF0000"));

    QImage picture = QImage::fromData(package.at("ppt/media/image1.png"), "PNG");
    QCOMPARE(picture.size(), QSize(612, 792));
    QCOMPARE(QColor(picture.pixel(300, 792 - 320)).red(), 204);   // gray box
    QCOMPARE(QColor(picture.pixel(80, 72)).red(), 255);           // text is not in the picture

    // Slide 2: ARCH D sheet fitted into the slide of the first page
    boxes = readSlide(package.at("ppt/slides/slide2.xml"), &hasPicture);
    QVERIFY(hasPicture);
    const OfficeTestTextBox* sheet = findBox("Sheet E-1");
    QVERIFY(sheet);
    const PDFReal scale = 612.0 / 2592.0;
    QVERIFY(std::abs(sheet->size - qRound(24.0 * scale * 100.0)) <= 1);
    QVERIFY(sheet->x > 0 && sheet->x < qint64(612 * 12700));
    QVERIFY(sheet->y > 0 && sheet->y < qint64(792 * 12700));

    // Slide 3: the scan is the picture, its recognized text is invisible
    boxes = readSlide(package.at("ppt/slides/slide3.xml"), &hasPicture);
    QVERIFY(hasPicture);
    const OfficeTestTextBox* scanned = findBox("Scanned text");
    QVERIFY(scanned);
    QVERIFY(scanned->invisible);
    picture = QImage::fromData(package.at("ppt/media/image3.png"), "PNG");
    QVERIFY(qAbs(QColor(picture.pixel(300, 300)).red() - 128) <= 1);
}

void OfficeExporterTest::exportToFiles()
{
    PDFDocument document = createDocument();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    PDFOfficeExportSettings settings;
    settings.graphicsResolution = 36;

    const QString excelFile = directory.filePath("document.xlsx");
    PDFOperationResult result = PDFXlsxExporter(settings).exportDocument(&document, { 0, 2 }, excelFile);
    QVERIFY2(result, qPrintable(result.getErrorMessage()));
    QFile file(excelFile);
    QVERIFY(file.open(QFile::ReadOnly));
    QCOMPARE(readPackage(file.readAll()).count("xl/worksheets/sheet2.xml"), size_t(1));
    file.close();

    // The old file is replaced at once by the complete new one, it is never truncated
    // (another link of the old file keeps the old data)
    const QString linkName = directory.filePath("link.xlsx");
    std::error_code errorCode;
    std::filesystem::create_hard_link(excelFile.toStdU16String(), linkName.toStdU16String(), errorCode);
    if (!errorCode)
    {
        const qint64 oldSize = QFileInfo(excelFile).size();
        QVERIFY(PDFXlsxExporter(settings).exportDocument(&document, { 1 }, excelFile));
        QCOMPARE(QFileInfo(linkName).size(), oldSize);
        QVERIFY(QFileInfo(excelFile).size() != oldSize);
    }

    const QString powerPointFile = directory.filePath("document.pptx");
    result = PDFPptxExporter(settings).exportDocument(&document, { 1 }, powerPointFile);
    QVERIFY2(result, qPrintable(result.getErrorMessage()));
    file.setFileName(powerPointFile);
    QVERIFY(file.open(QFile::ReadOnly));
    const std::map<QString, QByteArray> package = readPackage(file.readAll());
    file.close();

    // A single ARCH D page: the slide is 36 x 24 inches
    QVERIFY(package.at("ppt/presentation.xml").contains("cx=\"32918400\" cy=\"21945600\""));
    QVERIFY(!package.count("ppt/slides/slide2.xml"));

    QVERIFY(!PDFXlsxExporter(settings).exportDocument(&document, { 0 }, directory.filePath("missing/document.xlsx")));
    QVERIFY(!PDFPptxExporter(settings).exportDocument(&document, { 0 }, directory.filePath("missing/document.pptx")));
}

void OfficeExporterTest::invalidInput()
{
    PDFDocument document = createDocument();
    QByteArray data;

    QVERIFY(!PDFXlsxExporter().exportDocument(nullptr, { }, data));
    QVERIFY(!PDFPptxExporter().exportDocument(nullptr, { }, data));
    QVERIFY(!PDFXlsxExporter().exportDocument(&document, { 5 }, data));
    QVERIFY(!PDFPptxExporter().exportDocument(&document, { -1 }, data));
    QVERIFY(data.isEmpty());

    // Cancelled export
    class CancelledOperation : public PDFOperationControl
    {
    public:
        virtual bool isOperationCancelled() const override { return true; }
    };

    CancelledOperation cancelled;
    PDFPptxExporter exporter;
    exporter.setOperationControl(&cancelled);
    QVERIFY(!exporter.exportDocument(&document, { }, data));
    QVERIFY(data.isEmpty());

    PDFXlsxExporter xlsxExporter;
    xlsxExporter.setOperationControl(&cancelled);
    QVERIFY(!xlsxExporter.exportDocument(&document, { }, data));
}

void OfficeExporterTest::realDocument()
{
    // Exports a real document into Excel and PowerPoint, the files are written
    // into PDF4QT_OFFICE_EXPORT_TEST_OUTPUT (a directory) to be checked by eye
    const QString fileName = qEnvironmentVariable("PDF4QT_OFFICE_EXPORT_TEST_FILE");
    if (fileName.isEmpty())
    {
        QSKIP("PDF4QT_OFFICE_EXPORT_TEST_FILE is not set");
    }

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    PDFDocument document = reader.readFromFile(fileName);
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));

    QString outputDirectory = qEnvironmentVariable("PDF4QT_OFFICE_EXPORT_TEST_OUTPUT");
    QTemporaryDir temporaryDirectory;
    if (outputDirectory.isEmpty())
    {
        outputDirectory = temporaryDirectory.path();
    }

    const QString baseName = QDir(outputDirectory).filePath(QFileInfo(fileName).completeBaseName());

    QElapsedTimer timer;
    timer.start();
    PDFOperationResult result = PDFXlsxExporter().exportDocument(&document, { }, baseName + ".xlsx");
    QVERIFY2(result, qPrintable(result.getErrorMessage()));
    qInfo() << "Excel:" << timer.elapsed() << "ms," << QFileInfo(baseName + ".xlsx").size() << "bytes";

    timer.restart();
    result = PDFPptxExporter().exportDocument(&document, { }, baseName + ".pptx");
    QVERIFY2(result, qPrintable(result.getErrorMessage()));
    qInfo() << "PowerPoint:" << timer.elapsed() << "ms," << QFileInfo(baseName + ".pptx").size() << "bytes";
}

QTEST_MAIN(OfficeExporterTest)

#include "tst_officeexportertest.moc"
