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

#include "pdfaction.h"
#include "pdfannotation.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentsanitizer.h"
#include "pdfdocumentwriter.h"
#include "pdfeditormainwindow.h"
#include "pdfestimateworksheet.h"
#include "pdfform.h"
#include "pdflinkedworkbook.h"
#include "pdfocrtextlayerwriter.h"
#include "pdfprogramcontroller.h"
#include "pdfsafemarkdown.h"
#include "pdftakeoffitems.h"
#include "pdfutils.h"

#include <QtTest>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextDocument>

using namespace pdf;

/// Safety of the files and of the texts of foreign documents: warnings before a file is
/// replaced, addresses which can be opened, texts which must not load anything and the
/// private data removed from a document before it is sent.
class FileSafetyTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void safeUrls();
    void networkPaths();
    void safeMarkdown();
    void takeoffDataSanitized();
    void damagedAnnotationArraySanitized();
    void associatedFilesSanitized();
    void damagedCatalogSanitized();
    void recognizedTextDataSanitized();
    void damagedFormFields();
    void damagedAnnotations();
    void saveWarnings();

private:
    static QByteArray writeDocument(const PDFDocument& document);
    static bool writeFile(const QString& fileName, const QByteArray& data);
    static PDFObject createDictionary(std::initializer_list<std::pair<const char*, PDFObject>> entries);
    static void setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, const PDFObject& value);
    static PDFDocument sanitize(const PDFDocument& document, PDFDocumentSanitizer::SanitizationFlag flag);

    QTemporaryDir m_temporaryDirectory;
};

void FileSafetyTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    QCoreApplication::setOrganizationName("PDF4QT-Tests");
    QCoreApplication::setApplicationName("FileSafety");
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_temporaryDirectory.path());
    QStandardPaths::setTestModeEnabled(true);
}

QByteArray FileSafetyTest::writeDocument(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QBuffer::ReadWrite);
    PDFDocumentWriter writer(nullptr);
    return writer.write(&buffer, &document) ? buffer.data() : QByteArray();
}

bool FileSafetyTest::writeFile(const QString& fileName, const QByteArray& data)
{
    QFile file(fileName);
    return file.open(QFile::WriteOnly | QFile::Truncate) && file.write(data) == data.size();
}

PDFObject FileSafetyTest::createDictionary(std::initializer_list<std::pair<const char*, PDFObject>> entries)
{
    PDFDictionaryBuilder result;
    for (const auto& entry : entries)
    {
        result.setEntry(PDFInplaceOrMemoryString(entry.first), PDFObject(entry.second));
    }
    return PDFObject::createDictionary(std::move(result));
}

void FileSafetyTest::setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, const PDFObject& value)
{
    const PDFObject object = builder.getObjectByReference(reference);
    PDFDictionaryBuilder dictionaryBuilder(*builder.getDictionaryFromObject(object));
    dictionaryBuilder.setEntry(PDFInplaceOrMemoryString(key), PDFObject(value));
    builder.setObject(reference, PDFObject::createDictionary(std::move(dictionaryBuilder)));
}

PDFDocument FileSafetyTest::sanitize(const PDFDocument& document, PDFDocumentSanitizer::SanitizationFlag flag)
{
    PDFDocumentSanitizer sanitizer(flag, nullptr);
    sanitizer.setDocument(&document);
    sanitizer.sanitize();
    return sanitizer.takeSanitizedDocument();
}

void FileSafetyTest::safeUrls()
{
    using Controller = pdfviewer::PDFProgramController;

    QCOMPARE(Controller::getSafeUrl("https://example.com/a?b=c"), QUrl("https://example.com/a?b=c"));
    QCOMPARE(Controller::getSafeUrl(" http://example.com "), QUrl("http://example.com"));
    QCOMPARE(Controller::getSafeUrl("www.example.com"), QUrl("https://www.example.com"));
    QCOMPARE(Controller::getSafeUrl("mailto:me@example.com"), QUrl("mailto:me@example.com"));

    for (const QString address : { "", "plan.pdf", "file:///C:/plan.pdf", "file://server/share", "//server/share", "\\\\server\\share",
                                    "C:\\Windows", "javascript:alert(1)", "data:text/html,a", "search-ms:query=a", "ftp://example.com", "https://" })
    {
        QVERIFY2(!Controller::getSafeUrl(address).isValid(), qPrintable(address));
    }
}

void FileSafetyTest::networkPaths()
{
    QVERIFY(PDFSysUtils::isNetworkPath("//Server/share/a.pdf"));
    QVERIFY(PDFSysUtils::isNetworkPath("\\\\server\\share\\a.pdf"));
    QVERIFY(PDFSysUtils::isNetworkPath("/\\server\\share"));
    QVERIFY(!PDFSysUtils::isNetworkPath("/home/me/a.pdf"));
    QVERIFY(!PDFSysUtils::isNetworkPath("C:\\jobs\\a.pdf"));
    QVERIFY(!PDFSysUtils::isNetworkPath("a.pdf"));
    QVERIFY(!PDFSysUtils::isNetworkPath(QString()));
    QCOMPARE(PDFSysUtils::getNetworkPathServer("\\\\Server\\share\\a.pdf"), QString("server"));
    QCOMPARE(PDFSysUtils::getNetworkPathServer("//Server/share/a.pdf"), QString("server"));
    QCOMPARE(PDFSysUtils::getNetworkPathServer("/home/me/a.pdf"), QString());
}

void FileSafetyTest::safeMarkdown()
{
    using pdfviewer::PDFSafeMarkdown;

    // Texts of a document are shown as they are
    const QString label = "E-1 *A* _B_ ![x](y.png) <i>c</i> [d](e) `f` \\ #1";
    QTextDocument document;
    PDFSafeMarkdown::setMarkdown(&document, QString("*%1*").arg(PDFSafeMarkdown::escape(label)));
    QCOMPARE(document.toPlainText(), label);
    QCOMPARE(PDFSafeMarkdown::escape(" a\n\nb\tc "), QString("a  b c"));

    // Pictures are never loaded, HTML does not hide the rest of the text
    PDFSafeMarkdown::setMarkdown(&document, "**Bold** ![one](picture.png) ![two][ref]\n\n<!-- hidden\n\nLast\n\n<img src=\"b.png\">\n\n[ref]: c.png");
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next())
    {
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it)
        {
            QVERIFY(!it.fragment().charFormat().isImageFormat());
        }
    }
    QVERIFY(document.toPlainText().startsWith("Bold"));
    QVERIFY(document.toPlainText().contains("one"));
    QVERIFY(document.toPlainText().contains("Last"));
}

void FileSafetyTest::takeoffDataSanitized()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 600, 400));
    const PDFObjectReference square = builder.createAnnotationSquare(page, QRectF(100, 100, 50, 50), 1.0, QColor(), Qt::red, "Me", "Pole", "Markup text");

    auto setEntry = [&builder](PDFObjectReference reference, const char* key, const char* value)
    {
        const PDFDictionary* dictionary = builder.getDictionaryFromObject(builder.getObjectByReference(reference));
        PDFDictionaryBuilder dictionaryBuilder(*dictionary);
        dictionaryBuilder.setEntry(PDFInplaceOrMemoryString(key), PDFObject::createString(value));
        builder.setObject(reference, PDFObject::createDictionary(std::move(dictionaryBuilder)));
    };
    setEntry(square, PDFTakeoffItems::TAKEOFF_ITEM_KEY, "PrivateTakeoffItem");
    setEntry(builder.getCatalogReference(), PDFEstimateWorksheet::WORKSHEET_KEY, "PrivateWorksheet");
    setEntry(builder.getCatalogReference(), PDFLinkedWorkbook::LINK_KEY, "PrivateWorkbook");
    const PDFDocument document = builder.build();
    QCOMPARE(writeDocument(document).count("Private"), 3);

    PDFDocumentSanitizer sanitizer(PDFDocumentSanitizer::TakeoffData, nullptr);
    sanitizer.setDocument(&document);
    sanitizer.sanitize();
    const PDFDocument sanitized = sanitizer.takeSanitizedDocument();
    const QByteArray data = writeDocument(sanitized);
    QVERIFY(!data.isEmpty());
    QCOMPARE(data.count("Private"), 0);

    // The markup itself stays
    QCOMPARE(sanitized.getCatalog()->getPage(0)->getAnnotations().size(), size_t(1));
    QVERIFY(data.contains("Markup text"));
}

void FileSafetyTest::damagedAnnotationArraySanitized()
{
    // References to missing objects, an annotation written directly in the array and an item,
    // which is not an annotation. The remaining annotations must be removed too.
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 600, 400));
    const PDFObjectReference square = builder.createAnnotationSquare(page, QRectF(100, 100, 50, 50), 1.0, QColor(), Qt::red, "Me", "Pole", "Private square");
    const PDFObjectReference missing = builder.addObject(PDFObject());

    PDFObjectFactory rectangleFactory;
    rectangleFactory << QRectF(10, 10, 20, 20);
    const PDFObject rectangle = rectangleFactory.takeObject();
    const PDFObject note = createDictionary({ { "Type", PDFObject::createName("Annot") }, { "Subtype", PDFObject::createName("Text") },
                                              { "Rect", rectangle }, { "Contents", PDFObject::createString("Private note") } });
    const PDFObject link = createDictionary({ { "Type", PDFObject::createName("Annot") }, { "Subtype", PDFObject::createName("Link") },
                                              { "Rect", rectangle }, { "Contents", PDFObject::createString("Kept link") } });
    std::vector<PDFObject> annotations = { PDFObject::createReference(missing), note, PDFObject::createInteger(5), link, PDFObject::createReference(square) };
    setEntry(builder, page, "Annots", PDFObject::createArray(PDFArrayBuilder(std::move(annotations))));
    const PDFDocument document = builder.build();
    QCOMPARE(writeDocument(document).count("Private"), 2);

    const PDFDocument sanitized = sanitize(document, PDFDocumentSanitizer::MarkupAnnotations);
    const QByteArray data = writeDocument(sanitized);
    QVERIFY(!data.isEmpty());
    QCOMPARE(data.count("Private"), 0);
    QVERIFY(data.contains("Kept link"));
    QCOMPARE(sanitized.getCatalog()->getPage(0)->getAnnotations().size(), size_t(1));
}

void FileSafetyTest::associatedFilesSanitized()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 600, 400));

    auto createFile = [&builder](const char* name)
    {
        QByteArray content = QByteArray("Private data of ") + name;
        PDFDictionaryBuilder streamDictionary;
        streamDictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(content.size()));
        const PDFObjectReference stream = builder.addObject(PDFObject::createStream(PDFStream(std::move(streamDictionary), std::move(content))));
        return builder.addObject(createDictionary({ { "Type", PDFObject::createName("Filespec") }, { "F", PDFObject::createString(name) },
                                                    { "EF", createDictionary({ { "F", PDFObject::createReference(stream) } }) } }));
    };
    const PDFObjectReference documentFile = createFile("document.xlsx");
    const PDFObjectReference pageFile = createFile("page.xlsx");
    setEntry(builder, builder.getCatalogReference(), "AF", PDFObject::createArray(PDFArrayBuilder(std::vector<PDFObject>{ PDFObject::createReference(documentFile) })));
    setEntry(builder, builder.getCatalogReference(), "Collection", createDictionary({ { "D", PDFObject::createString("PrivatePortfolio") } }));
    setEntry(builder, page, "AF", PDFObject::createArray(PDFArrayBuilder(std::vector<PDFObject>{ PDFObject::createReference(pageFile) })));

    // A font can have the same name as the entry of the associated files
    const PDFObject font = createDictionary({ { "Type", PDFObject::createName("Font") }, { "Subtype", PDFObject::createName("Type1") }, { "BaseFont", PDFObject::createName("Helvetica") } });
    setEntry(builder, page, "Resources", createDictionary({ { "Font", createDictionary({ { "AF", font } }) } }));
    const PDFDocument document = builder.build();
    QCOMPARE(writeDocument(document).count("Private"), 3);

    const PDFDocument sanitized = sanitize(document, PDFDocumentSanitizer::FileAttachments);
    const QByteArray data = writeDocument(sanitized);
    QVERIFY(!data.isEmpty());
    QCOMPARE(data.count("Private"), 0);
    QVERIFY(!data.contains(".xlsx"));
    QVERIFY(!data.contains("/Collection"));
    QVERIFY(data.contains("Helvetica"));
}

void FileSafetyTest::damagedCatalogSanitized()
{
    // Entries of the catalog, which are not dictionaries
    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 600, 400));
    setEntry(builder, builder.getCatalogReference(), "Names", PDFObject::createInteger(1));
    setEntry(builder, builder.getCatalogReference(), "PieceInfo", PDFObject::createInteger(1));
    const PDFDocument document = builder.build();

    QCOMPARE(sanitize(document, PDFDocumentSanitizer::FileAttachments).getCatalog()->getPageCount(), size_t(1));
    QCOMPARE(sanitize(document, PDFDocumentSanitizer::EmbeddedSearchIndex).getCatalog()->getPageCount(), size_t(1));
}

void FileSafetyTest::recognizedTextDataSanitized()
{
    // Data of the text recognition contain the recognized text, although no invisible
    // text is in the content of the page. Data of other programs are kept.
    PDFDocumentBuilder builder;
    const PDFObjectReference firstPage = builder.appendPage(QRectF(0, 0, 600, 400));
    const PDFObjectReference secondPage = builder.appendPage(QRectF(0, 0, 600, 400));
    const PDFObject recognizedText = createDictionary({ { "Private", createDictionary({ { "Data", PDFObject::createString("RecognizedSecret") } }) } });
    const PDFObject otherData = createDictionary({ { "Private", PDFObject::createString("OtherProgram") } });
    setEntry(builder, firstPage, "PieceInfo", createDictionary({ { PDFOCRTextLayerWriter::PIECE_INFO_KEY, recognizedText } }));
    setEntry(builder, secondPage, "PieceInfo", createDictionary({ { PDFOCRTextLayerWriter::PIECE_INFO_KEY, recognizedText }, { "Other", otherData } }));
    const PDFDocument document = builder.build();
    QCOMPARE(writeDocument(document).count("RecognizedSecret"), 2);

    const QByteArray data = writeDocument(sanitize(document, PDFDocumentSanitizer::InvisibleText));
    QVERIFY(!data.isEmpty());
    QCOMPARE(data.count("RecognizedSecret"), 0);
    QCOMPARE(data.count("/PieceInfo"), 1);
    QVERIFY(data.contains("OtherProgram"));
}

void FileSafetyTest::damagedFormFields()
{
    // A field, which is a kid of itself, is parsed only once
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 400, 400));

    const pdf::PDFObjectReference field = builder.addObject(pdf::PDFObject());

    pdf::PDFObjectFactory fieldFactory;
    fieldFactory.beginDictionary();
    fieldFactory.beginDictionaryItem("FT");
    fieldFactory << pdf::WrapName("Tx");
    fieldFactory.endDictionaryItem();
    fieldFactory.beginDictionaryItem("Parent");
    fieldFactory << field;
    fieldFactory.endDictionaryItem();
    fieldFactory.beginDictionaryItem("Kids");
    fieldFactory << std::vector<pdf::PDFObjectReference>{ field };
    fieldFactory.endDictionaryItem();
    fieldFactory.endDictionary();
    builder.setObject(field, fieldFactory.takeObject());

    const pdf::PDFDocument document = builder.build();
    const pdf::PDFFormFieldPointer parsedField = pdf::PDFFormField::parse(&document.getStorage(), field, nullptr);
    QVERIFY(parsedField);
    QVERIFY(parsedField->getChildFields().empty());
}

void FileSafetyTest::damagedAnnotations()
{
    // A damaged action does nothing
    const pdf::PDFDocumentBuilder builder;
    QVERIFY(!pdf::PDFAction::parse(builder.getStorage(), pdf::PDFObject::createInteger(5)));

    // The part of the appearance string before the damaged place is used
    const pdf::PDFAnnotationDefaultAppearance appearance = pdf::PDFAnnotationDefaultAppearance::parse("/Helv 12 Tf 1 0 0 rg (");
    QCOMPARE(appearance.getFontName(), QByteArray("Helv"));
    QCOMPARE(appearance.getFontSize(), 12.0);
    QCOMPARE(appearance.getFontColor(), QColor(Qt::red));

    // Count of the arcs of a huge cloud is limited, an ordinary cloud is not changed
    auto createSquare = [](qreal size) { return QPolygonF({ QPointF(0, 0), QPointF(size, 0), QPointF(size, size), QPointF(0, size) }); };
    const QPainterPath path = pdf::PDFAnnotationBorderEffect::createCloudyPath(createSquare(800.0), 0.0);
    QCOMPARE(path.elementCount(), 4 * 100 * 6 + 1);
    const QPainterPath hugePath = pdf::PDFAnnotationBorderEffect::createCloudyPath(createSquare(1e12), 0.0);
    QVERIFY(hugePath.elementCount() > 1000);
    QVERIFY(hugePath.elementCount() < 400000);
}

void FileSafetyTest::saveWarnings()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 600, 400));
    const PDFDocument plain = builder.build();
    const QByteArray data = writeDocument(plain);
    QVERIFY(!data.isEmpty());

    const QString plainFileName = m_temporaryDirectory.filePath("plain.pdf");
    const QString damagedFileName = m_temporaryDirectory.filePath("damaged.pdf");
    const QString signedFileName = m_temporaryDirectory.filePath("signed.pdf");
    const QString otherFileName = m_temporaryDirectory.filePath("other.pdf");
    QVERIFY(writeFile(plainFileName, data));

    // The end of the file is missing, so the table of the objects is created again
    const qsizetype tablePosition = data.lastIndexOf("startxref");
    QVERIFY(tablePosition > 0);
    QVERIFY(writeFile(damagedFileName, data.left(tablePosition)));

    const PDFObjectReference signature = builder.createSignatureDictionary("Adobe.PPKLite", "adbe.pkcs7.detached", "test", QDateTime::currentDateTime(), 0);
    builder.createSignatureField("Signature", signature, page);
    QVERIFY(writeFile(signedFileName, writeDocument(builder.build())));

    pdfviewer::PDFEditorMainWindow window;
    pdfviewer::PDFProgramController* controller = window.getProgramController();
    auto open = [&](const QString& fileName)
    {
        controller->openDocument(fileName);
        return QTest::qWaitFor([&]() { return controller->getDocument() && controller->getOriginalFileName() == fileName; }, 10000);
    };

    // An ordinary file
    QVERIFY(open(plainFileName));
    QVERIFY(controller->getSaveWarnings(plainFileName).isEmpty());
    QVERIFY(controller->getSaveWarnings(otherFileName).isEmpty());

    // The time of the file is changed, but not its content
    {
        QFile file(plainFileName);
        QVERIFY(file.open(QFile::ReadWrite));
        QVERIFY(file.setFileTime(QDateTime::currentDateTime().addSecs(3600), QFileDevice::FileModificationTime));
    }
    QVERIFY(controller->getSaveWarnings(plainFileName).isEmpty());

    // Changed by another program: only the replacement of the file is a loss
    QVERIFY(writeFile(plainFileName, data + "\n% changed\n"));
    QCOMPARE(controller->getSaveWarnings(plainFileName).size(), 1);
    QVERIFY(controller->getSaveWarnings(plainFileName).front().contains("changed by another"));
    QVERIFY(controller->getSaveWarnings(otherFileName).isEmpty());

    // The saved file is the file of this program
    QVERIFY(controller->saveDocumentTo(otherFileName));
    QVERIFY(controller->getSaveWarnings(otherFileName).isEmpty());
    controller->closeDocument();

    // Repaired file
    QVERIFY(open(damagedFileName));
    QCOMPARE(controller->getSaveWarnings(damagedFileName).size(), 1);
    QVERIFY(controller->getSaveWarnings(damagedFileName).front().contains("damaged"));
    QVERIFY(controller->getSaveWarnings(otherFileName).isEmpty());
    controller->closeDocument();

    // Signed file: the signatures are lost in each file
    QVERIFY(open(signedFileName));
    QCOMPARE(controller->getSaveWarnings(signedFileName).size(), 1);
    QVERIFY(controller->getSaveWarnings(signedFileName).front().contains("signed"));
    QCOMPARE(controller->getSaveWarnings(otherFileName).size(), 1);
    controller->closeDocument();
}

QTEST_MAIN(FileSafetyTest)

#include "tst_filesafetytest.moc"
