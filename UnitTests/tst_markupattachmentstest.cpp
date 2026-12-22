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

#include "pdfmarkupattachments.h"
#include "pdfmarkupattachmentui.h"
#include "pdfmarkupslist.h"
#include "pdfmarkupslistwidget.h"
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfcms.h"
#include "pdfprogress.h"
#include "pdffile.h"

#include <QtTest>
#include <QBuffer>
#include <QImage>
#include <QTableView>
#include <QTemporaryDir>
#include <QStandardItemModel>

using namespace pdf;

/// Tests of the files attached to the markups (PDFMarkupAttachmentsManager,
/// PDFMarkupAttachmentUI, attachments in the markups list)
class MarkupAttachmentsTest : public QObject
{
    Q_OBJECT

public:
    static void initMain()
    {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        {
            qputenv("QT_QPA_PLATFORM", "offscreen");
        }
    }

private slots:
    void attachFileCreatesFileAttachmentReply();
    void contentIsStoredAndRead();
    void moreFilesAreSideBySide();
    void invalidAttachments();
    void writtenAndReadBack();
    void markupsListShowsAttachments();
    void removeAttachment();
    void removedAndCopiedWithMarkup();
    void fileNames();
    void thumbnailOfPhoto();
    void uiAttachesFiles();
    void markupsListWidgetColumn();

private:
    struct TestDocument
    {
        PDFDocument document;
        PDFObjectReference page1;
        PDFObjectReference page2;
        PDFObjectReference square;
        PDFObjectReference link;
    };

    static TestDocument createTestDocument();
    static PDFDocument writeAndRead(const PDFDocument& document);
    static QByteArray createPng(int width, int height);
    static const PDFDictionary* getDictionary(const PDFDocument& document, PDFObjectReference reference);
};

MarkupAttachmentsTest::TestDocument MarkupAttachmentsTest::createTestDocument()
{
    TestDocument result;
    PDFDocumentBuilder builder;
    result.page1 = builder.appendPage(QRectF(0, 0, 792, 612));
    result.page2 = builder.appendPage(QRectF(0, 0, 792, 612));
    result.square = builder.createAnnotationSquare(result.page1, QRectF(100, 100, 60, 40), 1.0, Qt::yellow, Qt::black, "Estimator", "Pole P-3", "Base is cracked");
    result.link = builder.createAnnotationLink(result.page1, QRectF(300, 300, 50, 20), "https://example.com", LinkHighlightMode::Invert);
    result.document = builder.build();
    return result;
}

PDFDocument MarkupAttachmentsTest::writeAndRead(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QBuffer::ReadWrite);
    PDFDocumentWriter writer(nullptr);
    if (!writer.write(&buffer, &document))
    {
        return PDFDocument();
    }
    buffer.close();

    PDFDocumentReader reader(nullptr, [](bool*) { return QString(); }, true, false);
    return reader.readFromBuffer(buffer.data());
}

QByteArray MarkupAttachmentsTest::createPng(int width, int height)
{
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(QColor(30, 120, 200));
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QBuffer::WriteOnly);
    image.save(&buffer, "PNG");
    return data;
}

const PDFDictionary* MarkupAttachmentsTest::getDictionary(const PDFDocument& document, PDFObjectReference reference)
{
    return document.getDictionaryFromObject(document.getObjectByReference(reference));
}

void MarkupAttachmentsTest::attachFileCreatesFileAttachmentReply()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    const QByteArray photo = createPng(64, 48);
    const PDFObjectReference attachment = PDFMarkupAttachmentsManager::attachFile(&builder, test.square, "C:\\Photos\\IMG_0012.png", photo, "Field Crew", "Pole base");
    QVERIFY(attachment.isValid());
    const PDFDocument document = builder.build();

    const PDFDictionary* dictionary = getDictionary(document, attachment);
    QVERIFY(dictionary);
    PDFDocumentDataLoaderDecorator loader(&document);
    QCOMPARE(loader.readNameFromDictionary(dictionary, "Subtype"), QByteArray("FileAttachment"));
    QCOMPARE(loader.readNameFromDictionary(dictionary, "RT"), QByteArray("R"));
    QCOMPARE(loader.readNameFromDictionary(dictionary, "Name"), QByteArray("Paperclip"));
    QCOMPARE(loader.readReferenceFromDictionary(dictionary, "IRT"), test.square);
    QCOMPARE(loader.readReferenceFromDictionary(dictionary, "P"), test.page1);
    QCOMPARE(loader.readTextStringFromDictionary(dictionary, "T", QString()), QString("Field Crew"));
    QCOMPARE(loader.readTextStringFromDictionary(dictionary, "Contents", QString()), QString("Pole base"));

    // The paperclip is at the upper right corner of the markup
    const QRectF rectangle = loader.readRectangle(dictionary->get("Rect"), QRectF()).normalized();
    QCOMPARE(rectangle.left(), 160.0);
    QCOMPARE(rectangle.bottom(), 140.0);

    // It is on the page and it is a reply - it is not drawn as a separate annotation
    const std::vector<PDFObjectReference> annots = document.getCatalog()->getPage(0)->getAnnotations();
    QVERIFY(std::find(annots.cbegin(), annots.cend(), attachment) != annots.cend());
    const PDFAnnotationPtr parsed = PDFAnnotation::parse(&document.getStorage(), attachment);
    QVERIFY(parsed);
    QVERIFY(parsed->isReplyTo());
    QCOMPARE(parsed->getType(), AnnotationType::FileAttachment);

    // File specification with the embedded file
    const PDFFileAttachmentAnnotation* fileAnnotation = dynamic_cast<const PDFFileAttachmentAnnotation*>(parsed.data());
    QVERIFY(fileAnnotation);
    QCOMPARE(fileAnnotation->getFileSpecification().getPlatformFileName(), QString("IMG_0012.png"));
    const PDFEmbeddedFile* embeddedFile = fileAnnotation->getFileSpecification().getPlatformFile();
    QVERIFY(embeddedFile && embeddedFile->isValid());
    QCOMPARE(embeddedFile->getSubtype(), QByteArray("image/png"));
    QCOMPARE(embeddedFile->getSize(), PDFInteger(photo.size()));
    QCOMPARE(embeddedFile->getChecksum(), QCryptographicHash::hash(photo, QCryptographicHash::Md5));
    QVERIFY(!embeddedFile->getStream()->getDictionary()->hasKey("Filter"));

    PDFMarkupAttachment info;
    QVERIFY(PDFMarkupAttachmentsManager::getAttachment(&document.getStorage(), attachment, &info));
    QCOMPARE(info.markup, test.square);
    QCOMPARE(info.page, test.page1);
    QCOMPARE(info.fileName, QString("IMG_0012.png"));
    QCOMPARE(info.author, QString("Field Crew"));
    QCOMPARE(info.description, QString("Pole base"));
    QCOMPARE(info.size, PDFInteger(photo.size()));
    QVERIFY(info.isImage());
    QVERIFY(info.date.isValid());
}

void MarkupAttachmentsTest::contentIsStoredAndRead()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);

    // Text is compressed, the photo is stored as it is
    QByteArray text;
    for (int i = 0; i < 200; ++i)
    {
        text += "Fixture A1, 4000K, 120-277V, pole mount\r\n";
    }
    const QByteArray photo = createPng(32, 32);
    const PDFObjectReference textAttachment = PDFMarkupAttachmentsManager::attachFile(&builder, test.square, "cut sheet.txt", text, "Me");
    const PDFObjectReference photoAttachment = PDFMarkupAttachmentsManager::attachFile(&builder, test.square, "photo.png", photo, "Me");
    const PDFObjectReference emptyAttachment = PDFMarkupAttachmentsManager::attachFile(&builder, test.square, "empty.txt", QByteArray(), "Me");
    QVERIFY(textAttachment.isValid() && photoAttachment.isValid() && emptyAttachment.isValid());
    const PDFDocument document = builder.build();

    QCOMPARE(PDFMarkupAttachmentsManager::getData(&document.getStorage(), textAttachment), text);
    QCOMPARE(PDFMarkupAttachmentsManager::getData(&document.getStorage(), photoAttachment), photo);
    QCOMPARE(PDFMarkupAttachmentsManager::getData(&document.getStorage(), emptyAttachment), QByteArray());

    PDFMarkupAttachment info;
    QVERIFY(PDFMarkupAttachmentsManager::getAttachment(&document.getStorage(), textAttachment, &info));
    QCOMPARE(info.size, PDFInteger(text.size()));
    QCOMPARE(info.description, QString("cut sheet.txt"));
    QVERIFY(!info.isImage());
    const PDFFileAttachmentAnnotation* fileAnnotation = dynamic_cast<const PDFFileAttachmentAnnotation*>(PDFAnnotation::parse(&document.getStorage(), textAttachment).data());
    QVERIFY(fileAnnotation);
    QVERIFY(fileAnnotation->getFileSpecification().getPlatformFile()->getStream()->getDictionary()->hasKey("Filter"));
}

void MarkupAttachmentsTest::moreFilesAreSideBySide()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference first = PDFMarkupAttachmentsManager::attachFile(&builder, test.square, "a.pdf", "%PDF-1.4", "Me");
    const PDFObjectReference second = PDFMarkupAttachmentsManager::attachFile(&builder, test.square, "b.pdf", "%PDF-1.4", "Me");
    const PDFDocument document = builder.build();

    PDFDocumentDataLoaderDecorator loader(&document);
    const QRectF firstRectangle = loader.readRectangle(getDictionary(document, first)->get("Rect"), QRectF()).normalized();
    const QRectF secondRectangle = loader.readRectangle(getDictionary(document, second)->get("Rect"), QRectF()).normalized();
    QVERIFY(!firstRectangle.intersects(secondRectangle));
    QCOMPARE(firstRectangle.top(), secondRectangle.top());

    const PDFMarkupAttachments attachments = PDFMarkupAttachmentsManager::getAttachments(&document.getStorage(), test.square);
    QCOMPARE(attachments.size(), size_t(2));
    QCOMPARE(attachments[0].annotation, first);
    QCOMPARE(attachments[1].annotation, second);
    QCOMPARE(attachments[1].mimeType, QByteArray("application/pdf"));
}

void MarkupAttachmentsTest::invalidAttachments()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);

    // Only markups get the files, a name is needed
    QVERIFY(!PDFMarkupAttachmentsManager::attachFile(&builder, test.link, "a.txt", "data", "Me").isValid());
    QVERIFY(!PDFMarkupAttachmentsManager::attachFile(&builder, PDFObjectReference(), "a.txt", "data", "Me").isValid());
    QVERIFY(!PDFMarkupAttachmentsManager::attachFile(&builder, test.square, "  ", "data", "Me").isValid());
    QVERIFY(!PDFMarkupAttachmentsManager::attachFile(nullptr, test.square, "a.txt", "data", "Me").isValid());

    // A file attachment, which is not a reply, is not a file of a markup
    const PDFObjectReference fileSpecification = builder.createFileSpecification("loose.txt");
    const PDFObjectReference loose = builder.createAnnotationFileAttachment(test.page1, QPointF(400, 400), fileSpecification, FileAttachmentIcon::Paperclip, "Title", "Description");
    QVERIFY(!PDFMarkupAttachmentsManager::getAttachment(builder.getStorage(), loose, nullptr));
    QVERIFY(!PDFMarkupAttachmentsManager::removeAttachment(&builder, loose));
    QVERIFY(!PDFMarkupAttachmentsManager::removeAttachment(&builder, test.square));
    QVERIFY(!PDFMarkupAttachmentsManager::removeAttachment(nullptr, test.square));
    QVERIFY(PDFMarkupAttachmentsManager::getAttachments(builder.getStorage(), test.link).empty());
    QVERIFY(PDFMarkupAttachmentsManager::getData(builder.getStorage(), PDFObjectReference()).isEmpty());

    const PDFDocument document = builder.build();
    QVERIFY(PDFMarkupAttachmentsManager::getAttachments(&document.getStorage(), test.square).empty());
}

void MarkupAttachmentsTest::writtenAndReadBack()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    const QByteArray photo = createPng(80, 60);
    const QString fileName = QString::fromUtf8("Pole P-3 \xC3\xBC\xC5\x99.png");
    QVERIFY(PDFMarkupAttachmentsManager::attachFile(&builder, test.square, fileName, photo, QString::fromUtf8("Jos\xC3\xA9")).isValid());
    const PDFDocument document = writeAndRead(builder.build());
    QVERIFY(document.getCatalog());

    const PDFObjectReference square = document.getCatalog()->getPage(0)->getAnnotations().front();
    const PDFMarkupAttachments attachments = PDFMarkupAttachmentsManager::getAttachments(&document.getStorage(), square);
    QCOMPARE(attachments.size(), size_t(1));
    QCOMPARE(attachments.front().fileName, fileName);
    QCOMPARE(attachments.front().author, QString::fromUtf8("Jos\xC3\xA9"));
    QCOMPARE(attachments.front().mimeType, QByteArray("image/png"));
    QCOMPARE(PDFMarkupAttachmentsManager::getData(&document.getStorage(), attachments.front().annotation), photo);

    // Entry F is a plain ASCII name for older applications
    const PDFFileAttachmentAnnotation* fileAnnotation = dynamic_cast<const PDFFileAttachmentAnnotation*>(PDFAnnotation::parse(&document.getStorage(), attachments.front().annotation).data());
    QVERIFY(fileAnnotation);
    QCOMPARE(fileAnnotation->getFileSpecification().getF(), QByteArray("Pole P-3 __.png"));
}

void MarkupAttachmentsTest::markupsListShowsAttachments()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    PDFMarkupAttachmentsManager::attachFile(&builder, test.square, "IMG_0012.png", createPng(16, 16), "Me");
    PDFMarkupAttachmentsManager::attachFile(&builder, test.square, "A1 cut sheet.pdf", "%PDF-1.4", "Me");
    PDFAnnotationManipulator::addReply(&builder, test.square, "Me", "Replace the base");
    const PDFDocument document = builder.build();

    // The files are not separate rows and not replies
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    QCOMPARE(items.size(), size_t(1));
    const PDFMarkupsListItem& item = items.front();
    QCOMPARE(item.annotation, test.square);
    QCOMPARE(item.replyCount, 1);
    QCOMPARE(item.attachments.size(), size_t(2));
    QCOMPARE(PDFMarkupsList::getCellText(item, PDFMarkupsList::ColumnAttachments), QString("IMG_0012.png, A1 cut sheet.pdf"));
    QCOMPARE(PDFMarkupsList::getColumnTitle(PDFMarkupsList::ColumnAttachments), QString("Attachments"));

    const std::vector<QStringList> table = PDFMarkupsList::createTable(items);
    const qsizetype column = table.front().indexOf(QString("Attachments"));
    QVERIFY(column > 0);
    QCOMPARE(table[1][column], QString("IMG_0012.png | A1 cut sheet.pdf"));
}

void MarkupAttachmentsTest::removeAttachment()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference first = PDFMarkupAttachmentsManager::attachFile(&builder, test.square, "a.png", createPng(16, 16), "Me");
    const PDFObjectReference second = PDFMarkupAttachmentsManager::attachFile(&builder, test.square, "b.png", createPng(16, 16), "Me");
    const PDFDocument document = builder.build();

    PDFModifiedDocument result;
    QVERIFY(PDFMarkupAttachmentUI::removeAttachment(&document, first, &result));
    QVERIFY(result.hasFlag(PDFModifiedDocument::Annotation));
    const PDFMarkupAttachments attachments = PDFMarkupAttachmentsManager::getAttachments(&result.getDocument()->getStorage(), test.square);
    QCOMPARE(attachments.size(), size_t(1));
    QCOMPARE(attachments.front().annotation, second);
    QVERIFY(!PDFMarkupAttachmentUI::removeAttachment(&document, test.square, &result));
}

void MarkupAttachmentsTest::removedAndCopiedWithMarkup()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    const QByteArray photo = createPng(16, 16);
    const PDFObjectReference attachment = PDFMarkupAttachmentsManager::attachFile(&builder, test.square, "a.png", photo, "Me");

    // Copy of the markup on another page has its own copy of the attachment
    const PDFObjectReference copy = PDFAnnotationManipulator::copyAnnotation(&builder, test.square, test.page2);
    QVERIFY(copy.isValid());
    const PDFMarkupAttachments copiedAttachments = PDFMarkupAttachmentsManager::getAttachments(builder.getStorage(), copy);
    QCOMPARE(copiedAttachments.size(), size_t(1));
    QVERIFY(copiedAttachments.front().annotation != attachment);
    QCOMPARE(copiedAttachments.front().page, test.page2);
    QCOMPARE(PDFMarkupAttachmentsManager::getData(builder.getStorage(), copiedAttachments.front().annotation), photo);

    // Removed markup takes its files with it
    builder.removeAnnotation(test.page1, test.square);
    const PDFDocument document = builder.build();
    const std::vector<PDFObjectReference> annots = document.getCatalog()->getPage(0)->getAnnotations();
    QVERIFY(std::find(annots.cbegin(), annots.cend(), attachment) == annots.cend());
    QCOMPARE(PDFMarkupsList::collect(&document).size(), size_t(1));
    QCOMPARE(PDFMarkupsList::collect(&document).front().attachments.size(), size_t(1));
}

void MarkupAttachmentsTest::fileNames()
{
    QCOMPARE(PDFMarkupAttachmentsManager::getSafeFileName("C:\\Users\\Me\\IMG 1.jpg"), QString("IMG 1.jpg"));
    QCOMPARE(PDFMarkupAttachmentsManager::getSafeFileName("/home/me/../a.pdf"), QString("a.pdf"));
    QCOMPARE(PDFMarkupAttachmentsManager::getSafeFileName("a<b>:c?.txt"), QString("a_b__c_.txt"));
    QCOMPARE(PDFMarkupAttachmentsManager::getSafeFileName(".."), QString("attachment"));
    QCOMPARE(PDFMarkupAttachmentsManager::getSafeFileName(""), QString("attachment"));
    QCOMPARE(PDFMarkupAttachmentsManager::getSafeFileName("dir/"), QString("attachment"));

    QVERIFY(PDFMarkupAttachmentsManager::isExecutableFileName("setup.exe"));
    QVERIFY(PDFMarkupAttachmentsManager::isExecutableFileName("SCRIPT.Ps1"));
    QVERIFY(PDFMarkupAttachmentsManager::isExecutableFileName("invoice.pdf.exe. . "));
    QVERIFY(PDFMarkupAttachmentsManager::isExecutableFileName("C:\\x\\run.bat"));
    QVERIFY(PDFMarkupAttachmentsManager::isExecutableFileName("README"));
    QVERIFY(!PDFMarkupAttachmentsManager::isExecutableFileName("photo.JPG"));
    QVERIFY(!PDFMarkupAttachmentsManager::isExecutableFileName("cut sheet.pdf"));
    QVERIFY(!PDFMarkupAttachmentsManager::isExecutableFileName("takeoff.xlsx"));

    // Only the known types of documents are opened, everything else can be only saved
    for (const QString fileName : { "photo.JPG", "cut sheet.pdf", "takeoff.xlsx", "letter.docx", "plan.dwg", "notes.txt" })
    {
        QVERIFY2(PDFMarkupAttachmentsManager::isOpenableFileName(fileName), qPrintable(fileName));
    }
    for (const QString fileName : { "setup.exe", "photo.jpg.exe", "photo.jpg.exe. ", "help.chm", "macro.docm", "macro.xlsm", "disk.iso", "page.html", "link.url", "unknown.xyz", "README", "" })
    {
        QVERIFY2(!PDFMarkupAttachmentsManager::isOpenableFileName(fileName), qPrintable(fileName));
    }
    QVERIFY(PDFMarkupAttachmentsManager::isPictureOrPdfFileName("C:\\x\\photo.PNG"));
    QVERIFY(PDFMarkupAttachmentsManager::isPictureOrPdfFileName("cut sheet.pdf"));
    QVERIFY(!PDFMarkupAttachmentsManager::isPictureOrPdfFileName("letter.docx"));

    QCOMPARE(PDFMarkupAttachmentsManager::formatSize(-1), QString());
    QCOMPARE(PDFMarkupAttachmentsManager::formatSize(512), QString("512 B"));
    QCOMPARE(PDFMarkupAttachmentsManager::formatSize(2048), QString("2 KB"));
    QCOMPARE(PDFMarkupAttachmentsManager::formatSize(3 * 1024 * 1024 + 300 * 1024), QString("3.3 MB"));

    QCOMPARE(PDFMarkupAttachmentsManager::getMimeType("a.png", QByteArray()), QByteArray("image/png"));
    QCOMPARE(PDFMarkupAttachmentsManager::getMimeType("a.unknownextension", QByteArray("\x01\x02\x03", 3)), QByteArray());
}

void MarkupAttachmentsTest::thumbnailOfPhoto()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference photo = PDFMarkupAttachmentsManager::attachFile(&builder, test.square, "photo.png", createPng(800, 400), "Me");
    const PDFObjectReference text = PDFMarkupAttachmentsManager::attachFile(&builder, test.square, "note.txt", "text", "Me");
    const PDFDocument document = builder.build();

    PDFMarkupAttachment info;
    QVERIFY(PDFMarkupAttachmentsManager::getAttachment(&document.getStorage(), photo, &info));
    const QImage thumbnail = PDFMarkupAttachmentUI::getThumbnail(&document, info, 100);
    QVERIFY(!thumbnail.isNull());
    QCOMPARE(thumbnail.width(), 100);
    QCOMPARE(thumbnail.height(), 50);
    QCOMPARE(PDFMarkupAttachmentUI::getDescription(info), QString("photo.png (%1)").arg(PDFMarkupAttachmentsManager::formatSize(info.size)));

    QVERIFY(PDFMarkupAttachmentsManager::getAttachment(&document.getStorage(), text, &info));
    QVERIFY(PDFMarkupAttachmentUI::getThumbnail(&document, info, 100).isNull());
}

void MarkupAttachmentsTest::uiAttachesFiles()
{
    TestDocument test = createTestDocument();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QByteArray photo = createPng(40, 30);
    const QString photoFileName = directory.filePath("IMG_0001.png");
    QFile photoFile(photoFileName);
    QVERIFY(photoFile.open(QFile::WriteOnly));
    photoFile.write(photo);
    photoFile.close();

    // One modification of the document, a missing file is reported
    PDFModifiedDocument result;
    QString errorMessage;
    QVERIFY(PDFMarkupAttachmentUI::attachFiles(&test.document, test.square, { photoFileName, directory.filePath("missing.png") }, &result, &errorMessage));
    QVERIFY(errorMessage.contains("missing.png"));
    QVERIFY(result.hasFlag(PDFModifiedDocument::Annotation));
    const PDFDocument* document = result.getDocument();
    const PDFMarkupAttachments attachments = PDFMarkupAttachmentsManager::getAttachments(&document->getStorage(), test.square);
    QCOMPARE(attachments.size(), size_t(1));
    QCOMPARE(attachments.front().fileName, QString("IMG_0001.png"));

    // Nothing attached to a link
    QVERIFY(!PDFMarkupAttachmentUI::attachFiles(&test.document, test.link, { photoFileName }, &result, &errorMessage));
    QVERIFY(!errorMessage.isEmpty());
    QVERIFY(!PDFMarkupAttachmentUI::attachFiles(&test.document, test.square, { }, &result, &errorMessage));

    // The attached file is written into a temporary directory under its name
    const QString temporaryFileName = PDFMarkupAttachmentUI::writeTemporaryFile(document, attachments.front().annotation, &errorMessage);
    QVERIFY2(!temporaryFileName.isEmpty(), qPrintable(errorMessage));
    QCOMPARE(QFileInfo(temporaryFileName).fileName(), QString("IMG_0001.png"));
    QFile temporaryFile(temporaryFileName);
    QVERIFY(temporaryFile.open(QFile::ReadOnly));
    QCOMPARE(temporaryFile.readAll(), photo);
    temporaryFile.close();
    QFile::remove(temporaryFileName);
    QDir().rmdir(QFileInfo(temporaryFileName).absolutePath());

    QVERIFY(PDFMarkupAttachmentUI::writeTemporaryFile(document, test.square, &errorMessage).isEmpty());
    QVERIFY(!errorMessage.isEmpty());
}

void MarkupAttachmentsTest::markupsListWidgetColumn()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    PDFMarkupAttachmentsManager::attachFile(&builder, test.square, "IMG_0012.png", createPng(16, 16), "Me");
    PDFDocumentPointer document(new PDFDocument(builder.build()));

    PDFCMSManager cms(nullptr);
    PDFProgress progress(nullptr);
    PDFWidget widget(&cms, RendererEngine::QPainter, nullptr);
    widget.resize(800, 600);
    widget.getDrawWidgetProxy()->setProgress(&progress);
    widget.setDocument(PDFModifiedDocument(document, nullptr), {});
    pdfviewer::PDFMarkupsListWidget list(widget.getDrawWidgetProxy(), nullptr);
    list.setDocument(PDFModifiedDocument(document, nullptr));
    list.show();
    QCoreApplication::processEvents();

    QStandardItemModel* model = list.getModel();
    QCOMPARE(model->rowCount(), 1);
    QCOMPARE(model->horizontalHeaderItem(PDFMarkupsList::ColumnAttachments)->text(), QString("Attachments"));
    const QStandardItem* cell = model->item(0, PDFMarkupsList::ColumnAttachments);
    QVERIFY(cell);
    QCOMPARE(cell->text(), QString("IMG_0012.png"));
    QVERIFY(cell->toolTip().contains("IMG_0012.png"));
    QVERIFY(!cell->icon().isNull());

    // An attachment added later is shown after the document is changed
    PDFDocumentBuilder secondBuilder(document.data());
    PDFMarkupAttachmentsManager::attachFile(&secondBuilder, test.square, "cut sheet.pdf", "%PDF-1.4", "Me");
    PDFDocumentPointer secondDocument(new PDFDocument(secondBuilder.build()));
    list.setDocument(PDFModifiedDocument(secondDocument, nullptr, PDFModifiedDocument::Annotation));
    QCoreApplication::processEvents();
    QCOMPARE(model->item(0, PDFMarkupsList::ColumnAttachments)->text(), QString("IMG_0012.png, cut sheet.pdf"));

    list.setDocument(PDFModifiedDocument());
    widget.setDocument(PDFModifiedDocument(), {});
}

QTEST_MAIN(MarkupAttachmentsTest)

#include "tst_markupattachmentstest.moc"
