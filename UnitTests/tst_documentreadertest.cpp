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
#include "pdfoptionalcontent.h"
#include "pdfsecurityhandler.h"

#include <QtTest>
#include <QBuffer>

#include <map>
#include <set>

using namespace pdf;

/// Reading of documents written by other programs and of damaged documents. The files
/// are built by the test, so a single place of each of them can be damaged.
class DocumentReaderTest : public QObject
{
    Q_OBJECT

private slots:
    void healthyDocuments();
    void lostCrossReferenceStream_data();
    void lostCrossReferenceStream();
    void newerObjectStreamWins();
    void printPageRange();
    void damagedObjectStream();
    void annotationsNextToOtherItems();
    void directAnnotationsAreSaved();
    void pageTreeWithoutTypes();
    void damagedPageTree();
    void pageTreeWithoutPages();
    void missingEndOfObject();
    void wrongObjectOffsets();
    void layersWithoutUsageState();
    void versionOfDamagedDocument();
    void damagedEncryptedDocument();
    void numberTreeWithCycle();
    void namedDestinationsAsDictionaries();
    void identityCryptFilter();

private:
    using Objects = std::map<int, QByteArray>;

    static constexpr const char* CATALOG = "<< /Type /Catalog /Pages 2 0 R >>";
    static constexpr const char* PAGES = "<< /Type /Pages /Kids [ 3 0 R ] /Count 1 >>";
    static constexpr const char* PAGE = "<< /Type /Page /Parent 2 0 R /MediaBox [ 0 0 300 400 ] >>";

    /// Creates a document with a classic reference table
    /// \param objects Objects by their numbers
    /// \param offsetErrors Values added to the offsets of the objects in the reference table
    /// \param withoutEndMark Numbers of the objects written without the end mark
    static QByteArray createDocument(const Objects& objects, const std::map<int, int>& offsetErrors = {}, const std::set<int>& withoutEndMark = {});

    /// Creates a document with a cross-reference stream
    /// \param objects Objects by their numbers, they are written after the object streams
    /// \param objectStreams Contents of the object streams by the numbers of the streams
    /// \param damagedObjectStream Number of the object stream, which has no number of the objects
    static QByteArray createStreamDocument(const Objects& objects, const std::map<int, Objects>& objectStreams, int damagedObjectStream = 0);

    /// Creates an object stream (body of the object)
    static QByteArray createObjectStream(const Objects& objects, bool isDamaged);

    /// Damages the document, so the reference table is not found
    static QByteArray loseReferenceTable(QByteArray data);

    /// Encrypts the document by the password "user"
    static PDFDocument encrypt(const PDFDocument& document);

    static QByteArray write(const PDFDocument& document);
    static QString getPassword(bool* ok);
    static const PDFDictionary* getDictionary(const PDFDocument& document, PDFObjectReference reference);
};

QByteArray DocumentReaderTest::createDocument(const Objects& objects, const std::map<int, int>& offsetErrors, const std::set<int>& withoutEndMark)
{
    QByteArray data("%PDF-1.4\n");
    std::map<int, qsizetype> offsets;

    for (const auto& item : objects)
    {
        offsets[item.first] = data.size();
        data += QByteArray::number(item.first) + " 0 obj\n" + item.second + "\n";
        if (!withoutEndMark.count(item.first))
        {
            data += "endobj\n";
        }
    }

    for (const auto& item : offsetErrors)
    {
        offsets[item.first] += item.second;
    }

    const int size = objects.rbegin()->first + 1;
    const qsizetype tableOffset = data.size();
    data += "xref\n0 " + QByteArray::number(size) + "\n0000000000 65535 f \n";
    for (int i = 1; i < size; ++i)
    {
        if (offsets.count(i))
        {
            data += QByteArray::number(offsets[i]).rightJustified(10, '0') + " 00000 n \n";
        }
        else
        {
            data += "0000000000 00001 f \n";
        }
    }

    data += "trailer\n<< /Size " + QByteArray::number(size) + " /Root 1 0 R >>\n";
    data += "startxref\n" + QByteArray::number(tableOffset) + "\n%%EOF\n";
    return data;
}

QByteArray DocumentReaderTest::createObjectStream(const Objects& objects, bool isDamaged)
{
    QByteArray header;
    QByteArray body;
    for (const auto& item : objects)
    {
        header += QByteArray::number(item.first) + " " + QByteArray::number(body.size()) + " ";
        body += item.second + "\n";
    }

    const QByteArray count = isDamaged ? QByteArray() : " /N " + QByteArray::number(objects.size());
    return "<< /Type /ObjStm" + count + " /First " + QByteArray::number(header.size()) +
           " /Length " + QByteArray::number(header.size() + body.size()) + " >>\nstream\n" + header + body + "\nendstream";
}

QByteArray DocumentReaderTest::createStreamDocument(const Objects& objects, const std::map<int, Objects>& objectStreams, int damagedObjectStream)
{
    struct Entry
    {
        int type = 0;
        quint32 value = 0;
        int index = 0;
    };

    QByteArray data("%PDF-1.5\n");
    std::map<int, Entry> entries;

    auto addObject = [&](int number, const QByteArray& body)
    {
        entries[number] = Entry{ 1, quint32(data.size()), 0 };
        data += QByteArray::number(number) + " 0 obj\n" + body + "\nendobj\n";
    };

    for (const auto& objectStream : objectStreams)
    {
        addObject(objectStream.first, createObjectStream(objectStream.second, objectStream.first == damagedObjectStream));

        int index = 0;
        for (const auto& item : objectStream.second)
        {
            entries[item.first] = Entry{ 2, quint32(objectStream.first), index++ };
        }
    }

    for (const auto& item : objects)
    {
        addObject(item.first, item.second);
    }

    const int tableNumber = entries.rbegin()->first + 1;
    const qsizetype tableOffset = data.size();
    entries[tableNumber] = Entry{ 1, quint32(tableOffset), 0 };

    QByteArray table;
    for (int i = 0; i <= tableNumber; ++i)
    {
        const Entry entry = entries.count(i) ? entries[i] : Entry();
        table.append(char(entry.type));
        table.append(char((entry.value >> 24) & 0xFF));
        table.append(char((entry.value >> 16) & 0xFF));
        table.append(char((entry.value >> 8) & 0xFF));
        table.append(char(entry.value & 0xFF));
        table.append(char(0));
        table.append(char(entry.index));
    }

    data += QByteArray::number(tableNumber) + " 0 obj\n<< /Type /XRef /Size " + QByteArray::number(tableNumber + 1) +
            " /W [ 1 4 2 ] /Root 1 0 R /Length " + QByteArray::number(table.size()) + " >>\nstream\n";
    data += table;
    data += "\nendstream\nendobj\nstartxref\n" + QByteArray::number(tableOffset) + "\n%%EOF\n";
    return data;
}

QByteArray DocumentReaderTest::loseReferenceTable(QByteArray data)
{
    data.replace("startxref", "lostxrefs");
    return data;
}

PDFDocument DocumentReaderTest::encrypt(const PDFDocument& document)
{
    PDFSecurityHandlerFactory::SecuritySettings security;
    security.algorithm = PDFSecurityHandlerFactory::AES_256;
    security.userPassword = QStringLiteral("user");
    security.ownerPassword = QStringLiteral("owner");
    security.permissions = uint32_t(PDFSecurityHandler::Permission::CopyContent);

    PDFDocumentBuilder builder(&document);
    builder.setSecurityHandler(PDFSecurityHandlerFactory::createSecurityHandler(security));
    return builder.build();
}

QByteArray DocumentReaderTest::write(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QIODevice::ReadWrite);
    PDFDocumentWriter(nullptr).write(&buffer, &document);
    return buffer.data();
}

QString DocumentReaderTest::getPassword(bool* ok)
{
    *ok = true;
    return QStringLiteral("user");
}

const PDFDictionary* DocumentReaderTest::getDictionary(const PDFDocument& document, PDFObjectReference reference)
{
    return document.getDictionaryFromObject(document.getObjectByReference(reference));
}

void DocumentReaderTest::healthyDocuments()
{
    const QByteArray classic = createDocument({ { 1, CATALOG }, { 2, PAGES }, { 3, PAGE }, { 5, "(Text)" } });
    const QByteArray streams = createStreamDocument({ { 3, PAGE } }, { { 4, { { 1, CATALOG }, { 2, PAGES }, { 5, "(Text)" } } } });

    for (const QByteArray& data : { classic, streams })
    {
        // The strict mode does not repair anything
        PDFDocumentReader strictReader(nullptr, nullptr, false, false);
        const PDFDocument strictDocument = strictReader.readFromBuffer(data);
        QVERIFY2(strictReader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(strictReader.getErrorMessage()));

        PDFDocumentReader reader(nullptr, nullptr, true, false);
        const PDFDocument document = reader.readFromBuffer(data);
        QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);
        QVERIFY(!reader.isRepaired());
        QVERIFY(reader.getWarnings().isEmpty());
        QVERIFY(document == strictDocument);
        QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));
        QVERIFY(document.getObjectByReference(PDFObjectReference(5, 0)).isString());
    }
}

void DocumentReaderTest::lostCrossReferenceStream_data()
{
    QTest::addColumn<bool>("isTableRemoved");

    QTest::newRow("offset of the table is lost") << false;
    QTest::newRow("whole table is lost") << true;
}

void DocumentReaderTest::lostCrossReferenceStream()
{
    QFETCH(bool, isTableRemoved);

    QByteArray data = createStreamDocument({ { 3, PAGE } }, { { 4, { { 1, CATALOG }, { 2, PAGES }, { 5, "(Text)" } } } });
    if (isTableRemoved)
    {
        data.truncate(data.indexOf("6 0 obj"));
    }
    else
    {
        data = loseReferenceTable(data);
    }

    PDFDocumentReader reader(nullptr, nullptr, true, false);
    const PDFDocument document = reader.readFromBuffer(data);
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));
    QVERIFY(reader.isRepaired());
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));
    QCOMPARE(document.getCatalog()->getPage(0)->getMediaBox(), QRectF(0, 0, 300, 400));
    QCOMPARE(document.getObjectByReference(PDFObjectReference(5, 0)).getString(), QByteArray("Text"));
}

void DocumentReaderTest::newerObjectStreamWins()
{
    // Pages are changed by an incremental update, which adds a page. Object 5 was written
    // directly in the original file.
    QByteArray data = createStreamDocument({ { 3, PAGE }, { 5, "(Old)" } }, { { 4, { { 1, CATALOG }, { 2, PAGES } } } });
    data += "7 0 obj\n" + QByteArray(PAGE) + "\nendobj\n";
    data += "8 0 obj\n" + createObjectStream({ { 2, "<< /Type /Pages /Kids [ 3 0 R 7 0 R ] /Count 2 >>" }, { 5, "(New)" } }, false) + "\nendobj\n";
    data = loseReferenceTable(data);

    PDFDocumentReader reader(nullptr, nullptr, true, false);
    const PDFDocument document = reader.readFromBuffer(data);
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(2));
    QCOMPARE(document.getObjectByReference(PDFObjectReference(5, 0)).getString(), QByteArray("New"));
}

void DocumentReaderTest::printPageRange()
{
    const QByteArray data = createDocument({ { 1, "<< /Type /Catalog /Pages 2 0 R /ViewerPreferences << /PrintPageRange [ 1 1 ] >> >>" }, { 2, PAGES }, { 3, PAGE } });

    PDFDocumentReader reader(nullptr, nullptr, true, false);
    const PDFDocument document = reader.readFromBuffer(data);
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));
    QVERIFY(!reader.isRepaired());
    QCOMPARE(document.getCatalog()->getViewerPreferences()->getPrintPageRanges().size(), size_t(1));
}

void DocumentReaderTest::damagedObjectStream()
{
    const QByteArray data = createStreamDocument({ { 1, CATALOG }, { 2, PAGES }, { 3, PAGE } },
                                                 { { 4, { { 5, "(Text)" } } }, { 6, { { 7, "(Lost)" } } } }, 6);

    PDFDocumentReader reader(nullptr, nullptr, true, false);
    const PDFDocument document = reader.readFromBuffer(data);
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));
    QVERIFY(reader.isRepaired());
    QVERIFY(!reader.getWarnings().isEmpty());
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));
    QCOMPARE(document.getObjectByReference(PDFObjectReference(5, 0)).getString(), QByteArray("Text"));
    QVERIFY(document.getObjectByReference(PDFObjectReference(7, 0)).isNull());

    PDFDocumentReader strictReader(nullptr, nullptr, false, false);
    strictReader.readFromBuffer(data);
    QCOMPARE(strictReader.getReadingResult(), PDFDocumentReader::Result::Failed);
}

void DocumentReaderTest::annotationsNextToOtherItems()
{
    const QByteArray annotation = "<< /Type /Annot /Subtype /Square /Rect [ 10 10 50 50 ] >>";
    const QByteArray items = "[ null 5 0 R " + annotation + " ]";
    const QByteArray directArray = createDocument({ { 1, CATALOG }, { 2, PAGES }, { 3, "<< /Type /Page /Parent 2 0 R /MediaBox [ 0 0 300 400 ] /Annots " + items + " >>" }, { 5, annotation } });
    const QByteArray indirectArray = createDocument({ { 1, CATALOG }, { 2, PAGES }, { 3, "<< /Type /Page /Parent 2 0 R /MediaBox [ 0 0 300 400 ] /Annots 4 0 R >>" }, { 4, items }, { 5, annotation } });

    for (const QByteArray& data : { directArray, indirectArray })
    {
        PDFDocumentReader reader(nullptr, nullptr, true, false);
        const PDFDocument document = reader.readFromBuffer(data);
        QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));
        QVERIFY(!reader.isRepaired());

        const std::vector<PDFObjectReference>& annotations = document.getCatalog()->getPage(0)->getAnnotations();
        QCOMPARE(annotations.size(), size_t(2));
        QCOMPARE(annotations.front(), PDFObjectReference(5, 0));
        for (const PDFObjectReference& reference : annotations)
        {
            const PDFDictionary* dictionary = getDictionary(document, reference);
            QVERIFY(dictionary);
            QCOMPARE(dictionary->get("Subtype").getString(), QByteArray("Square"));
        }

        // Objects are read as they are in the strict mode
        PDFDocumentReader strictReader(nullptr, nullptr, false, false);
        const PDFDocument strictDocument = strictReader.readFromBuffer(data);
        QCOMPARE(strictReader.getReadingResult(), PDFDocumentReader::Result::OK);
        QCOMPARE(strictDocument.getCatalog()->getPage(0)->getAnnotations().size(), size_t(1));
    }
}

void DocumentReaderTest::directAnnotationsAreSaved()
{
    const QByteArray data = createDocument({ { 1, CATALOG }, { 2, PAGES },
        { 3, "<< /Type /Page /Parent 2 0 R /MediaBox [ 0 0 300 400 ] /Annots [ << /Type /Annot /Subtype /Square /Rect [ 10 10 50 50 ] >> ] >>" } });

    PDFDocumentReader reader(nullptr, nullptr, true, false);
    const PDFDocument document = reader.readFromBuffer(data);
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));

    PDFDocumentBuilder builder(&document);
    builder.setDocumentTitle(QStringLiteral("Changed"));
    const PDFDocument changedDocument = builder.build();

    QBuffer buffer;
    QVERIFY(buffer.open(QIODevice::ReadWrite));
    const PDFOperationResult result = PDFDocumentWriter(nullptr).writeIncrementalUpdate(&buffer, data, &changedDocument);
    QVERIFY2(result, qPrintable(result.getErrorMessage()));

    for (const QByteArray& writtenData : { buffer.data(), write(changedDocument) })
    {
        PDFDocumentReader writtenReader(nullptr, nullptr, false, false);
        const PDFDocument writtenDocument = writtenReader.readFromBuffer(writtenData);
        QVERIFY2(writtenReader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(writtenReader.getErrorMessage()));

        const std::vector<PDFObjectReference>& annotations = writtenDocument.getCatalog()->getPage(0)->getAnnotations();
        QCOMPARE(annotations.size(), size_t(1));
        QVERIFY(getDictionary(writtenDocument, annotations.front()));
    }
}

void DocumentReaderTest::pageTreeWithoutTypes()
{
    const QByteArray data = createDocument({ { 1, CATALOG }, { 2, "<< /Kids [ 3 0 R 4 0 R ] /Count 2 >>" },
                                             { 3, "<< /Parent 2 0 R /MediaBox [ 0 0 300 400 ] /Rotate 45 >>" },
                                             { 4, "<< /Type /Page /Parent 2 0 R /MediaBox [ 0 0 300 400 ] /Rotate 450 >>" } });

    PDFDocumentReader reader(nullptr, nullptr, true, false);
    const PDFDocument document = reader.readFromBuffer(data);
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(2));
    QCOMPARE(document.getCatalog()->getPage(0)->getPageRotation(), PageRotation::None);
    QCOMPARE(document.getCatalog()->getPage(1)->getPageRotation(), PageRotation::Rotate90);
}

void DocumentReaderTest::damagedPageTree()
{
    // Missing pages, a page written directly in the array, a repeated page and a cycle
    const QByteArray data = createDocument({ { 1, CATALOG }, { 2, "<< /Type /Pages /Kids [ 4 0 R null 9 0 R 2 0 R ] /Count 7 >>" },
        { 3, "<< /Type /Page /Parent 4 0 R /MediaBox [ 0 0 300 400 ] /Annots [ 5 0 R ] >>" },
        { 4, "<< /Type /Pages /Parent 2 0 R /Kids [ 3 0 R 3 0 R << /Type /Page /MediaBox [ 0 0 500 600 ] >> ] /Count 3 >>" },
        { 5, "<< /Type /Annot /Subtype /Square /Rect [ 10 10 50 50 ] >>" } });

    PDFDocumentReader reader(nullptr, nullptr, true, false);
    const PDFDocument document = reader.readFromBuffer(data);
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));
    QVERIFY(reader.isRepaired());

    const PDFCatalog* catalog = document.getCatalog();
    QCOMPARE(catalog->getPageCount(), size_t(3));
    QCOMPARE(catalog->getPage(0)->getPageReference(), PDFObjectReference(3, 0));
    QCOMPARE(catalog->getPage(0)->getAnnotations().size(), size_t(1));
    QVERIFY(catalog->getPage(1)->getPageReference() != catalog->getPage(0)->getPageReference());
    QCOMPARE(catalog->getPage(1)->getMediaBox(), QRectF(0, 0, 300, 400));
    QVERIFY(catalog->getPage(1)->getAnnotations().empty());
    QCOMPARE(catalog->getPage(2)->getMediaBox(), QRectF(0, 0, 500, 600));

    const PDFDictionary* pages = getDictionary(document, PDFObjectReference(2, 0));
    QVERIFY(pages);
    QCOMPARE(pages->get("Count").getInteger(), PDFInteger(3));

    // Repaired document can be read by the strict mode, when it is written
    PDFDocumentReader writtenReader(nullptr, nullptr, false, false);
    const PDFDocument writtenDocument = writtenReader.readFromBuffer(write(document));
    QVERIFY2(writtenReader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(writtenReader.getErrorMessage()));
    QCOMPARE(writtenDocument.getCatalog()->getPageCount(), size_t(3));

    PDFDocumentReader strictReader(nullptr, nullptr, false, false);
    strictReader.readFromBuffer(data);
    QCOMPARE(strictReader.getReadingResult(), PDFDocumentReader::Result::Failed);
}

void DocumentReaderTest::pageTreeWithoutPages()
{
    const QByteArray data = createDocument({ { 1, CATALOG }, { 2, "<< /Type /Pages /Kids [ 9 0 R null ] /Count 2 >>" } });

    PDFDocumentReader reader(nullptr, nullptr, true, false);
    reader.readFromBuffer(data);
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::Failed);
    QVERIFY(!reader.getErrorMessage().isEmpty());
}

void DocumentReaderTest::missingEndOfObject()
{
    const QByteArray data = createDocument({ { 1, CATALOG }, { 2, PAGES }, { 3, PAGE }, { 4, "(Text)" } }, { }, { 3 });

    PDFDocumentReader reader(nullptr, nullptr, true, false);
    const PDFDocument document = reader.readFromBuffer(data);
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));
    QVERIFY(reader.isRepaired());
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));
    QCOMPARE(document.getObjectByReference(PDFObjectReference(4, 0)).getString(), QByteArray("Text"));
}

void DocumentReaderTest::wrongObjectOffsets()
{
    // The length of the stream is in an object, which can be read
    const QByteArray data = createDocument({ { 1, CATALOG }, { 2, PAGES }, { 3, PAGE }, { 4, "(Text)" },
                                             { 5, "<< /Length 6 0 R >>\nstream\nabcd\nendstream" }, { 6, "4" }, { 7, "(Other)" } },
                                           { { 3, 4 }, { 4, -15 }, { 5, 2 } });

    PDFDocumentReader reader(nullptr, nullptr, true, false);
    const PDFDocument document = reader.readFromBuffer(data);
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));
    QVERIFY(reader.isRepaired());
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));
    QCOMPARE(document.getObjectByReference(PDFObjectReference(4, 0)).getString(), QByteArray("Text"));
    QCOMPARE(document.getObjectByReference(PDFObjectReference(7, 0)).getString(), QByteArray("Other"));

    const PDFObject& stream = document.getObjectByReference(PDFObjectReference(5, 0));
    QVERIFY(stream.isStream());
    QCOMPARE(*stream.getStream()->getContent(), QByteArray("abcd"));
}

void DocumentReaderTest::layersWithoutUsageState()
{
    // Group 5 is hidden and it has only the state for the print, usage of the group 6 is a separate object
    const QByteArray data = createDocument({ { 1, "<< /Type /Catalog /Pages 2 0 R /OCProperties << /OCGs [ 5 0 R 6 0 R ] /D << /OFF [ 5 0 R ] "
                                                  "/AS [ << /Event /View /Category [ /View ] /OCGs [ 5 0 R 6 0 R ] >> ] >> >> >>" },
                                             { 2, PAGES }, { 3, PAGE },
                                             { 5, "<< /Type /OCG /Name (Hidden) /Usage << /Print << /PrintState /ON >> >> >>" },
                                             { 6, "<< /Type /OCG /Name (Usage) /Usage 7 0 R >>" },
                                             { 7, "<< /View << /ViewState /OFF >> >>" } });

    PDFDocumentReader reader(nullptr, nullptr, true, false);
    const PDFDocument document = reader.readFromBuffer(data);
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));

    const PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    QCOMPARE(activity.getState(PDFObjectReference(5, 0)), OCState::OFF);
    QCOMPARE(activity.getState(PDFObjectReference(6, 0)), OCState::OFF);
}

void DocumentReaderTest::versionOfDamagedDocument()
{
    QByteArray data = loseReferenceTable(createDocument({ { 1, CATALOG }, { 2, PAGES }, { 3, PAGE } }));

    PDFDocumentReader reader(nullptr, nullptr, true, false);
    const PDFDocument document = reader.readFromBuffer(data);
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));
    QCOMPARE(document.getVersion(), QByteArray("1.4"));

    // Header is lost too
    data.replace("%PDF-1.4", "%lost---");
    PDFDocumentReader otherReader(nullptr, nullptr, true, false);
    const PDFDocument documentWithoutHeader = otherReader.readFromBuffer(data);
    QVERIFY2(otherReader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(otherReader.getErrorMessage()));
    QCOMPARE(documentWithoutHeader.getVersion(), QByteArray("1.7"));
}

void DocumentReaderTest::damagedEncryptedDocument()
{
    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 300, 400));
    builder.setDocumentTitle(QStringLiteral("Secret title"));
    const QByteArray data = write(encrypt(builder.build()));
    QVERIFY(!data.contains("Secret title"));

    PDFDocumentReader reader(nullptr, getPassword, true, false);
    const PDFDocument document = reader.readFromBuffer(loseReferenceTable(data));
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));
    QVERIFY(reader.isRepaired());
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));
    QCOMPARE(document.getInfo()->title, QStringLiteral("Secret title"));
}

void DocumentReaderTest::numberTreeWithCycle()
{
    const QByteArray data = createDocument({ { 1, "<< /Type /Catalog /Pages 2 0 R /PageLabels 4 0 R >>" }, { 2, PAGES }, { 3, PAGE },
                                             { 4, "<< /Kids [ 5 0 R ] >>" }, { 5, "<< /Nums [ 0 << /P (E-) /S /D >> ] /Kids [ 4 0 R 5 0 R ] >>" } });

    PDFDocumentReader reader(nullptr, nullptr, true, false);
    const PDFDocument document = reader.readFromBuffer(data);
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));
}

void DocumentReaderTest::namedDestinationsAsDictionaries()
{
    const QByteArray data = createDocument({ { 1, "<< /Type /Catalog /Pages 2 0 R /Dests << /First [ 3 0 R /Fit ] /Second << /D [ 3 0 R /Fit ] >> /Third 4 0 R >> >>" },
                                             { 2, PAGES }, { 3, PAGE }, { 4, "<< /D [ 3 0 R /Fit ] >>" } });

    PDFDocumentReader reader(nullptr, nullptr, true, false);
    const PDFDocument document = reader.readFromBuffer(data);
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));

    for (const char* name : { "First", "Second", "Third" })
    {
        const PDFDestination* destination = document.getCatalog()->getNamedDestination(name);
        QVERIFY2(destination, name);
        QCOMPARE(destination->getPageReference(), PDFObjectReference(3, 0));
    }
}

void DocumentReaderTest::identityCryptFilter()
{
    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 300, 400));

    auto createStream = [](bool isIdentity, const QByteArray& content)
    {
        PDFDictionaryBuilder dictionary;
        if (isIdentity)
        {
            PDFDictionaryBuilder parameters;
            parameters.setEntry(PDFInplaceOrMemoryString("Name"), PDFObject::createName("Identity"));
            dictionary.setEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createName("Crypt"));
            dictionary.setEntry(PDFInplaceOrMemoryString("DecodeParms"), PDFObject::createDictionary(std::move(parameters)));
        }
        dictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(content.size()));
        return PDFObject::createStream(PDFStream(std::move(dictionary), QByteArray(content)));
    };

    const PDFObjectReference plainReference = builder.addObject(createStream(true, "Plain metadata"));
    const PDFObjectReference encryptedReference = builder.addObject(createStream(false, "Encrypted data"));
    const QByteArray data = write(encrypt(builder.build()));
    QVERIFY(data.contains("Plain metadata"));
    QVERIFY(!data.contains("Encrypted data"));

    PDFDocumentReader reader(nullptr, getPassword, true, false);
    const PDFDocument document = reader.readFromBuffer(data);
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));

    const PDFObject& plainStream = document.getObjectByReference(plainReference);
    const PDFObject& encryptedStream = document.getObjectByReference(encryptedReference);
    QVERIFY(plainStream.isStream());
    QVERIFY(encryptedStream.isStream());
    QCOMPARE(*plainStream.getStream()->getContent(), QByteArray("Plain metadata"));
    QCOMPARE(*encryptedStream.getStream()->getContent(), QByteArray("Encrypted data"));
}

QTEST_APPLESS_MAIN(DocumentReaderTest)

#include "tst_documentreadertest.moc"
