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

#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfparser.h"

#include <QtTest>
#include <QBuffer>

using namespace pdf;

class DocumentWriterTest : public QObject
{
    Q_OBJECT

private slots:
    void objectStreamValidation();
    void incrementalUpdateOfClassicTable();
    void incrementalUpdateOfCrossReferenceStream();
    void incrementalUpdateRejectsUnreadableOriginal();
    void streamLengthIsWritten();
    void modifierWithoutChange();
    void smallNumbersKeepPrecision_data();
    void smallNumbersKeepPrecision();
    void specialCharactersAreEscaped();
    void stringsWithEndOfLine_data();
    void stringsWithEndOfLine();

private:
    static QByteArray write(const PDFDocument& document);
    static QByteArray writeIncrementalUpdate(const QByteArray& original, const PDFDocument& document);
    static PDFDocument read(const QByteArray& data);

    /// Builds a small document whose only cross-reference section is a stream,
    /// which the writer of the library never produces itself
    static QByteArray createCrossReferenceStreamDocument();
};

QByteArray DocumentWriterTest::write(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QIODevice::ReadWrite);
    PDFDocumentWriter(nullptr).write(&buffer, &document);
    return buffer.data();
}

QByteArray DocumentWriterTest::writeIncrementalUpdate(const QByteArray& original, const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QIODevice::ReadWrite);
    if (!PDFDocumentWriter(nullptr).writeIncrementalUpdate(&buffer, original, &document))
    {
        return QByteArray();
    }
    return buffer.data();
}

PDFDocument DocumentWriterTest::read(const QByteArray& data)
{
    PDFDocumentReader reader(nullptr, nullptr, false, false);
    return reader.readFromBuffer(data);
}

QByteArray DocumentWriterTest::createCrossReferenceStreamDocument()
{
    QByteArray data("%PDF-1.5\n");
    std::vector<qsizetype> offsets = { 0 };

    auto addObject = [&](const QByteArray& object)
    {
        offsets.push_back(data.size());
        data.append(object);
    };

    addObject("1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");
    addObject("2 0 obj\n<< /Type /Pages /Kids [ 3 0 R ] /Count 1 >>\nendobj\n");
    addObject("3 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [ 0 0 300 400 ] >>\nendobj\n");

    // The cross-reference stream refers to itself, so its offset is the current size
    const qsizetype xrefOffset = data.size();
    offsets.push_back(xrefOffset);

    QByteArray entries;
    for (size_t i = 0; i < offsets.size(); ++i)
    {
        const quint32 offset = quint32(offsets[i]);
        entries.append(char(i == 0 ? 0 : 1));
        entries.append(char((offset >> 24) & 0xFF));
        entries.append(char((offset >> 16) & 0xFF));
        entries.append(char((offset >> 8) & 0xFF));
        entries.append(char(offset & 0xFF));
        entries.append(char(i == 0 ? 0xFF : 0));
        entries.append(char(i == 0 ? 0xFF : 0));
    }

    data.append("4 0 obj\n<< /Type /XRef /Size 5 /W [ 1 4 2 ] /Root 1 0 R /Length " + QByteArray::number(entries.size()) + " >>\nstream\n");
    data.append(entries);
    data.append("\nendstream\nendobj\n");
    data.append("startxref\n" + QByteArray::number(xrefOffset) + "\n%%EOF\n");
    return data;
}


void DocumentWriterTest::objectStreamValidation()
{
    auto makeDocument = [](PDFInteger count, PDFInteger first, PDFInteger relativeOffset)
    {
        QByteArray data("%PDF-1.5\n");
        std::array<qsizetype, 7> offsets{};
        auto addObject = [&](int number, const QByteArray& body)
        {
            offsets[number] = data.size();
            data += QByteArray::number(number) + " 0 obj\n" + body + "\nendobj\n";
        };
        addObject(1, "<< /Type /Catalog /Pages 2 0 R >>");
        addObject(2, "<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
        addObject(3, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 400] >>");
        const QByteArray content = "4 " + QByteArray::number(relativeOffset) + " /VeryLongCompressedObjectName";
        addObject(5, "<< /Type /ObjStm /N " + QByteArray::number(count) + " /First " + QByteArray::number(first) +
                     " /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "\nendstream");
        offsets[6] = data.size();
        QByteArray entries;
        for (int i = 0; i < int(offsets.size()); ++i)
        {
            const quint32 offset = i == 4 ? 5 : quint32(offsets[i]);
            entries.append(char(i == 0 ? 0 : i == 4 ? 2 : 1));
            for (int shift : { 24, 16, 8, 0 })
            {
                entries.append(char((offset >> shift) & 0xFF));
            }
            entries.append(char(i == 0 ? 0xFF : 0));
            entries.append(char(i == 0 ? 0xFF : 0));
        }
        addObject(6, "<< /Type /XRef /Size 7 /W [1 4 2] /Root 1 0 R /Length " + QByteArray::number(entries.size()) +
                     " >>\nstream\n" + entries + "\nendstream");
        data += "startxref\n" + QByteArray::number(offsets[6]) + "\n%%EOF\n";
        return data;
    };

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    const PDFDocument valid = reader.readFromBuffer(makeDocument(1, 4, 0));
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);
    QCOMPARE(valid.getObjectByReference(PDFObjectReference(4, 0)).getString(), QByteArray("VeryLongCompressedObjectName"));

    const std::array<std::array<PDFInteger, 3>, 7> invalidHeaders = {{
        { -1, 4, 0 }, { PDF_INTEGER_MAX, 4, 0 }, { 1, -1, 0 },
        { 1, PDF_INTEGER_MAX, 0 }, { 1, 4, -1 }, { 1, 4, PDF_INTEGER_MAX }, { 2, 4, 0 }
    }};
    for (const auto& header : invalidHeaders)
    {
        PDFDocumentReader invalidReader(nullptr, nullptr, false, false);
        invalidReader.readFromBuffer(makeDocument(header[0], header[1], header[2]));
        QCOMPARE(invalidReader.getReadingResult(), PDFDocumentReader::Result::Failed);
        QVERIFY(!invalidReader.getErrorMessage().isEmpty());
    }
}

void DocumentWriterTest::incrementalUpdateOfClassicTable()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 400));
    const PDFObjectReference removed = builder.addObject(PDFObject::createInteger(42));
    const PDFObjectReference kept = builder.addObject(PDFObject::createInteger(43));
    const QByteArray original = write(builder.build());
    QVERIFY(original.contains("xref"));

    const PDFDocument originalDocument = read(original);
    PDFDocumentBuilder update(&originalDocument);
    update.setObject(removed, PDFObject());
    const PDFObjectReference added = update.addObject(PDFObject::createInteger(44));
    update.setPageRotation(page, PageRotation::Rotate90);
    const PDFDocument updatedDocument = update.build();

    const QByteArray updated = writeIncrementalUpdate(original, updatedDocument);
    QVERIFY(!updated.isEmpty());

    // The original bytes are untouched and the update is a classic table with a link to the previous section
    QVERIFY(updated.startsWith(original));
    const QByteArray appended = updated.mid(original.size());
    QVERIFY(appended.startsWith("\r\n") || original.endsWith('\n'));
    QVERIFY(appended.contains("xref"));
    QVERIFY(appended.contains("/Prev"));
    QVERIFY(!appended.contains("/Type /XRef"));

    // Only the changed objects are written: the removed one as null, the kept one not at all
    QVERIFY(appended.contains(QByteArray::number(removed.objectNumber) + " 0 obj\r\nnull"));
    QVERIFY(!appended.contains(QByteArray::number(kept.objectNumber) + " 0 obj"));
    QVERIFY(appended.contains(QByteArray::number(added.objectNumber) + " 0 obj"));

    const PDFDocument document = read(updated);
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));
    QCOMPARE(document.getCatalog()->getPage(0)->getPageRotation(), PageRotation::Rotate90);
    QVERIFY(document.getObjectByReference(removed).isNull());
    QCOMPARE(document.getObjectByReference(kept).getInteger(), PDFInteger(43));
    QCOMPARE(document.getObjectByReference(added).getInteger(), PDFInteger(44));
    QCOMPARE(document.getStorage().getObjects().size(), updatedDocument.getStorage().getObjects().size());
}

void DocumentWriterTest::incrementalUpdateOfCrossReferenceStream()
{
    const QByteArray original = createCrossReferenceStreamDocument();
    const PDFDocument originalDocument = read(original);
    QCOMPARE(originalDocument.getCatalog()->getPageCount(), size_t(1));

    PDFDocumentBuilder update(&originalDocument);
    update.appendPage(QRectF(0, 0, 300, 400));
    const QByteArray updated = writeIncrementalUpdate(original, update.build());
    QVERIFY(!updated.isEmpty());

    // A document using cross-reference streams must be updated by a cross-reference stream
    QVERIFY(updated.startsWith(original));
    const QByteArray appended = updated.mid(original.size());
    QVERIFY(!appended.contains("\r\nxref"));
    QVERIFY(!appended.contains("trailer"));
    QVERIFY(appended.contains("/Type /XRef"));
    QVERIFY(appended.contains("/Prev"));

    const PDFDocument document = read(updated);
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(2));
}

void DocumentWriterTest::incrementalUpdateRejectsUnreadableOriginal()
{
    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 300, 400));
    const PDFDocument document = builder.build();

    QVERIFY(writeIncrementalUpdate(QByteArray("this is not a document"), document).isEmpty());
    QVERIFY(writeIncrementalUpdate(QByteArray(), document).isEmpty());
}

void DocumentWriterTest::streamLengthIsWritten()
{
    // Streams of the original without /Length, with a wrong /Length and with /Length
    // referencing another object - each written stream has the right direct /Length
    const QByteArray contents[] = { "BT ET", "0 0 m 10 10 l S", "q Q" };
    const QByteArray dictionaries[] = { "<< /Type /Metadata >>", "<< /Length 999 >>", "<< /Length 8 0 R >>" };

    QByteArray data("%PDF-1.7\n");
    std::vector<qsizetype> offsets;
    auto addObject = [&](const QByteArray& body)
    {
        offsets.push_back(data.size());
        data += QByteArray::number(qsizetype(offsets.size())) + " 0 obj\n" + body + "\nendobj\n";
    };

    addObject("<< /Type /Catalog /Pages 2 0 R /Metadata 4 0 R >>");
    addObject("<< /Type /Pages /Count 1 /Kids [3 0 R] >>");
    addObject("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Contents [5 0 R 6 0 R] >>");
    addObject(dictionaries[0] + "\nstream\n" + contents[0] + "\nendstream");
    addObject(dictionaries[1] + "\nstream\n" + contents[1] + "\nendstream");
    addObject(dictionaries[2] + "\nstream\n" + contents[2] + "\nendstream");
    addObject("<< >>");
    addObject(QByteArray::number(contents[2].size()));

    const qsizetype xrefOffset = data.size();
    data += "xref\n0 " + QByteArray::number(qsizetype(offsets.size() + 1)) + "\n0000000000 65535 f \n";
    for (qsizetype offset : offsets)
    {
        data += QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
    }
    data += "trailer\n<< /Size " + QByteArray::number(qsizetype(offsets.size() + 1)) + " /Root 1 0 R >>\nstartxref\n" + QByteArray::number(xrefOffset) + "\n%%EOF\n";

    const PDFDocument document = read(data);
    const QByteArray written = write(document);

    for (const QByteArray& content : contents)
    {
        const QByteArray expected = "/Length " + QByteArray::number(content.size()) + " >> stream\r\n" + content + "\r\nendstream";
        QVERIFY2(written.contains(expected), content.constData());
    }
    QVERIFY(!written.contains("/Length 999"));

    // Written document is read again with the same streams
    const PDFDocument reread = read(written);
    for (int i = 0; i < 3; ++i)
    {
        const PDFObject& object = reread.getObjectByReference(PDFObjectReference(4 + i, 0));
        QVERIFY(object.isStream());
        QCOMPARE(*object.getStream()->getContent(), contents[i]);
        QCOMPARE(object.getStream()->getDictionary()->get("Length").getInteger(), PDFInteger(contents[i].size()));
    }
}

void DocumentWriterTest::modifierWithoutChange()
{
    // A document of this library and a document of another program, which has no document information
    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 200, 100));
    const PDFDocument own = builder.build();
    const PDFDocument foreign = read(createCrossReferenceStreamDocument());
    QCOMPARE(foreign.getCatalog()->getPageCount(), size_t(1));

    // The date of the modification is written in seconds
    QTest::qSleep(1100);

    for (const PDFDocument* document : { &own, &foreign })
    {
        // Nothing is changed: no new version of the document (and no undo step)
        PDFDocumentModifier unchanged(document);
        QVERIFY(!unchanged.finalize());
        QVERIFY(!unchanged.getDocument());

        // The same rotation is written again
        const PDFObjectReference page = document->getCatalog()->getPage(0)->getPageReference();
        PDFDocumentModifier rotated(document);
        rotated.getBuilder()->setPageRotation(page, PageRotation::Rotate90);
        QVERIFY(rotated.finalize());
        const PDFDocumentPointer rotatedDocument = rotated.getDocument();
        QTest::qSleep(1100);
        PDFDocumentModifier rotatedAgain(rotatedDocument.data());
        rotatedAgain.getBuilder()->setPageRotation(page, PageRotation::Rotate90);
        QVERIFY(!rotatedAgain.finalize());

        // Changes of an object, of the document information and an added object are changes
        PDFDocumentModifier title(document);
        title.getBuilder()->setDocumentTitle("Title");
        QVERIFY(title.finalize());
        QCOMPARE(title.getDocument()->getInfo()->title, QString("Title"));
        PDFDocumentModifier added(document);
        added.getBuilder()->addObject(PDFObject::createInteger(1));
        QVERIFY(added.finalize());
    }
}

void DocumentWriterTest::specialCharactersAreEscaped()
{
    // Other applications read a carriage return in a literal string as a line feed
    const QByteArray text("\xFE\xFF\x01\x0D", 4);
    const QByteArray writtenText = pdf::PDFDocumentWriter::getSerializedObject(pdf::PDFObject::createString(text));
    QVERIFY(!writtenText.contains('\r'));
    QCOMPARE(writtenText, QByteArray("<feff010d> "));
    QCOMPARE(pdf::PDFDocumentWriter::getSerializedObject(pdf::PDFObject::createString("one\ntwo")), QByteArray("(one\ntwo) "));

    // Number sign of a name would start a hexadecimal code
    const QByteArray writtenName = pdf::PDFDocumentWriter::getSerializedObject(pdf::PDFObject::createName("Layer #41"));
    QCOMPARE(writtenName, QByteArray("/Layer#20#2341 "));

    pdf::PDFParser parser(writtenName, nullptr, pdf::PDFParser::None);
    QCOMPARE(parser.getObject().getString(), QByteArray("Layer #41"));
}

void DocumentWriterTest::smallNumbersKeepPrecision_data()
{
    QTest::addColumn<double>("value");
    QTest::addColumn<QByteArray>("text");

    QTest::newRow("zero") << 0.0 << QByteArray("0.00000");
    QTest::newRow("half") << 0.5 << QByteArray("0.50000");
    QTest::newRow("coordinate") << 1234.56789012 << QByteArray("1234.56789");
    QTest::newRow("1 in = 20 ft") << 20.0 / 72.0 << QByteArray("0.277777778");
    QTest::newRow("1 in = 100 ft") << 100.0 / 72.0 << QByteArray("1.38888889");
    QTest::newRow("point to meter") << 0.0254 / 72.0 << QByteArray("0.000352777778");
    QTest::newRow("square feet to acres") << 1.0 / 43560.0 << QByteArray("0.0000229568411");
    QTest::newRow("negative") << -1.0 / 43560.0 << QByteArray("-0.0000229568411");
    QTest::newRow("rounding error") << 6.123e-17 << QByteArray("0.00000");
}

void DocumentWriterTest::smallNumbersKeepPrecision()
{
    QFETCH(double, value);
    QFETCH(QByteArray, text);

    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 100, 100));
    const PDFObjectReference reference = builder.addObject(PDFObject::createReal(value));
    const PDFDocument document = builder.build();

    // The conversion factors of the measures must not be rounded to zero, or to a single digit
    const QByteArray data = write(document);
    QVERIFY2(data.contains(" obj\n" + text + " ") || data.contains(" obj\r\n" + text + " ") || data.contains(" obj" + text + " ") || data.contains(" " + text + " "), text.constData());

    const PDFDocument readDocument = read(data);
    const PDFObject object = readDocument.getObjectByReference(reference);
    QVERIFY(object.isReal());
    QVERIFY(qAbs(object.getReal() - value) <= qMax(qAbs(value) * 1e-8, 1e-10));
}

void DocumentWriterTest::stringsWithEndOfLine_data()
{
    QTest::addColumn<QByteArray>("value");

    // An encrypted string contains any bytes, a reader reads an end of line as LF
    QTest::newRow("CR") << QByteArray("a\rb");
    QTest::newRow("CRLF") << QByteArray("a\r\nb");
    QTest::newRow("CR at the end") << QByteArray("ab\r");
}

void DocumentWriterTest::stringsWithEndOfLine()
{
    QFETCH(QByteArray, value);

    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 100, 100));
    const PDFObjectReference reference = builder.addObject(PDFObject::createString(value));
    const QByteArray data = write(builder.build());

    QVERIFY(!data.contains("(" + value + ")"));
    QVERIFY(data.contains("<" + value.toHex() + ">"));
    QCOMPARE(read(data).getObjectByReference(reference).getString(), value);
}

QTEST_APPLESS_MAIN(DocumentWriterTest)

#include "tst_documentwritertest.moc"
