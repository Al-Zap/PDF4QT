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
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfencoding.h"
#include "pdffile.h"
#include "pdfstreamfilters.h"

#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QCryptographicHash>
#include <QUuid>

#include <algorithm>
#include <array>

namespace pdf
{

/// Helper functions of the attachments of the markups
class PDFMarkupAttachmentsHelper
{
public:
    PDFMarkupAttachmentsHelper() = delete;

    /// Size of the paperclip icon of the attachment (points), the same as the size of
    /// the icon in the appearance stream (PDFAnnotation::drawCharacterSymbol)
    static constexpr PDFReal ICON_WIDTH = 24.0;
    static constexpr PDFReal ICON_HEIGHT = 24.0;

    /// Returns ASCII form of the file name (entry F of the file specification
    /// is a byte string, the unicode name is in the entry UF)
    static QByteArray getAsciiFileName(const QString& fileName)
    {
        QByteArray result;
        for (const QChar character : fileName)
        {
            const char16_t code = character.unicode();
            result.append((code >= 0x20 && code < 0x7F) ? char(code) : '_');
        }
        return result;
    }

    /// Creates the file specification with the embedded file
    static PDFObjectReference createFileSpecification(PDFDocumentBuilder* builder, const QString& fileName, const QString& description, const QByteArray& data)
    {
        const QByteArray mimeType = PDFMarkupAttachmentsManager::getMimeType(fileName, data);
        const QByteArray checksum = QCryptographicHash::hash(data, QCryptographicHash::Md5);

        // Pictures and archives are compressed already, other files (texts,
        // drawings, spreadsheets) are compressed, if it helps
        QByteArray streamData = data;
        bool isCompressed = false;
        if (!mimeType.startsWith("image/") && !mimeType.startsWith("video/") && !mimeType.startsWith("audio/") && !data.isEmpty())
        {
            QByteArray compressedData = PDFFlateDecodeFilter::compress(data);
            if (!compressedData.isEmpty() && compressedData.size() < data.size() * 9 / 10)
            {
                streamData = std::move(compressedData);
                isCompressed = true;
            }
        }

        PDFObjectFactory streamFactory;
        streamFactory.beginDictionary();
        streamFactory.beginDictionaryItem("Type");
        streamFactory << WrapName("EmbeddedFile");
        streamFactory.endDictionaryItem();
        if (!mimeType.isEmpty())
        {
            streamFactory.beginDictionaryItem("Subtype");
            streamFactory << WrapName(mimeType);
            streamFactory.endDictionaryItem();
        }
        if (isCompressed)
        {
            streamFactory.beginDictionaryItem("Filter");
            streamFactory << WrapName("FlateDecode");
            streamFactory.endDictionaryItem();
        }
        streamFactory.beginDictionaryItem("Length");
        streamFactory << PDFInteger(streamData.size());
        streamFactory.endDictionaryItem();
        streamFactory.beginDictionaryItem("Params");
        streamFactory.beginDictionary();
        streamFactory.beginDictionaryItem("Size");
        streamFactory << PDFInteger(data.size());
        streamFactory.endDictionaryItem();
        streamFactory.beginDictionaryItem("CreationDate");
        streamFactory << WrapCurrentDateTime();
        streamFactory.endDictionaryItem();
        streamFactory.beginDictionaryItem("ModDate");
        streamFactory << WrapCurrentDateTime();
        streamFactory.endDictionaryItem();
        streamFactory.beginDictionaryItem("CheckSum");
        streamFactory << WrapString(checksum);
        streamFactory.endDictionaryItem();
        streamFactory.endDictionary();
        streamFactory.endDictionaryItem();
        streamFactory.endDictionary();

        PDFDictionaryBuilder streamDictionary(*streamFactory.takeObject().getDictionary());
        const PDFObjectReference embeddedFile = builder->addObject(PDFObject::createStream(PDFStream(std::move(streamDictionary), std::move(streamData))));

        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Type");
        factory << WrapName("Filespec");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("F");
        factory << WrapString(getAsciiFileName(fileName));
        factory.endDictionaryItem();
        factory.beginDictionaryItem("UF");
        factory << fileName;
        factory.endDictionaryItem();
        if (!description.isEmpty())
        {
            factory.beginDictionaryItem("Desc");
            factory << description;
            factory.endDictionaryItem();
        }
        factory.beginDictionaryItem("EF");
        factory.beginDictionary();
        factory.beginDictionaryItem("F");
        factory << embeddedFile;
        factory.endDictionaryItem();
        factory.beginDictionaryItem("UF");
        factory << embeddedFile;
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endDictionaryItem();
        factory.endDictionary();
        return builder->addObject(factory.takeObject());
    }
};

bool PDFMarkupAttachment::isImage() const
{
    if (mimeType.startsWith("image/"))
    {
        return true;
    }

    static constexpr std::array<const char*, 9> IMAGE_SUFFIXES = { "jpg", "jpeg", "png", "bmp", "gif", "tif", "tiff", "webp", "jfif" };
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    for (const char* imageSuffix : IMAGE_SUFFIXES)
    {
        if (suffix == QLatin1String(imageSuffix))
        {
            return true;
        }
    }
    return false;
}

PDFObjectReference PDFMarkupAttachmentsManager::attachFile(PDFDocumentBuilder* builder,
                                                           PDFObjectReference markup,
                                                           const QString& fileName,
                                                           const QByteArray& data,
                                                           const QString& author,
                                                           const QString& description)
{
    const QString safeFileName = getSafeFileName(fileName);
    if (!builder || fileName.trimmed().isEmpty() || PDFInteger(data.size()) > MAX_FILE_SIZE)
    {
        return PDFObjectReference();
    }

    const PDFObjectStorage* storage = builder->getStorage();
    PDFAnnotationPtr annotation = PDFAnnotation::parse(storage, markup);
    if (!annotation || !annotation->asMarkupAnnotation())
    {
        return PDFObjectReference();
    }

    const PDFObjectReference page = PDFAnnotationManipulator::findAnnotationPage(storage, markup);
    if (!page.isValid())
    {
        return PDFObjectReference();
    }

    // Jakub Melka: the icon is placed at the upper right corner of the markup, files
    // attached before are placed next to each other, so they do not cover each other
    // in the applications, which draw the replies.
    const size_t index = getAttachments(storage, markup).size();
    const QRectF markupRectangle = annotation->getRectangle().normalized();
    const QPointF corner(markupRectangle.right() + PDFReal(index) * (PDFMarkupAttachmentsHelper::ICON_WIDTH + 2.0), markupRectangle.bottom());
    const QRectF iconRectangle(corner.x(), corner.y() - PDFMarkupAttachmentsHelper::ICON_HEIGHT, PDFMarkupAttachmentsHelper::ICON_WIDTH, PDFMarkupAttachmentsHelper::ICON_HEIGHT);

    const QString effectiveDescription = description.trimmed().isEmpty() ? safeFileName : description.trimmed();
    const PDFObjectReference fileSpecification = PDFMarkupAttachmentsHelper::createFileSpecification(builder, safeFileName, effectiveDescription, data);

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << WrapName("Annot");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subtype");
    factory << WrapName("FileAttachment");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Rect");
    factory << iconRectangle;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("FS");
    factory << fileSpecification;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Name");
    factory << WrapName("Paperclip");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("T");
    factory << author;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subj");
    factory << PDFTranslationContext::tr("File Attachment");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Contents");
    factory << effectiveDescription;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("CreationDate");
    factory << WrapCurrentDateTime();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("M");
    factory << WrapCurrentDateTime();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("NM");
    factory << QUuid::createUuid().toString(QUuid::WithoutBraces);
    factory.endDictionaryItem();
    factory.beginDictionaryItem("P");
    factory << page;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("IRT");
    factory << markup;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("RT");
    factory << WrapName("R");
    factory.endDictionaryItem();
    factory.endDictionary();
    const PDFObjectReference attachment = builder->addObject(factory.takeObject());

    PDFObjectFactory annotsFactory;
    annotsFactory.beginDictionary();
    annotsFactory.beginDictionaryItem("Annots");
    annotsFactory.beginArray();
    annotsFactory << attachment;
    annotsFactory.endArray();
    annotsFactory.endDictionaryItem();
    annotsFactory.endDictionary();
    builder->appendTo(page, annotsFactory.takeObject());
    builder->updateAnnotationAppearanceStreams(attachment);
    return attachment;
}

bool PDFMarkupAttachmentsManager::removeAttachment(PDFDocumentBuilder* builder, PDFObjectReference attachment)
{
    if (!builder)
    {
        return false;
    }

    const PDFObjectStorage* storage = builder->getStorage();
    if (!isAttachment(storage, storage->getDictionaryFromObject(storage->getObject(attachment))))
    {
        return false;
    }

    const PDFObjectReference page = PDFAnnotationManipulator::findAnnotationPage(storage, attachment);
    if (!page.isValid())
    {
        return false;
    }

    builder->removeAnnotation(page, attachment);
    return true;
}

PDFMarkupAttachments PDFMarkupAttachmentsManager::getAttachments(const PDFObjectStorage* storage, PDFObjectReference markup)
{
    PDFMarkupAttachments result;

    const PDFObjectReference page = PDFAnnotationManipulator::findAnnotationPage(storage, markup);
    if (!page.isValid())
    {
        return result;
    }

    for (const PDFObjectReference& reply : PDFAnnotationManipulator::getReplies(storage, page, markup))
    {
        PDFMarkupAttachment attachment;
        if (getAttachment(storage, reply, &attachment))
        {
            result.push_back(std::move(attachment));
        }
    }

    return result;
}

bool PDFMarkupAttachmentsManager::getAttachment(const PDFObjectStorage* storage, PDFObjectReference annotation, PDFMarkupAttachment* attachment)
{
    const PDFDictionary* dictionary = storage ? storage->getDictionaryFromObject(storage->getObject(annotation)) : nullptr;
    if (!isAttachment(storage, dictionary))
    {
        return false;
    }

    if (attachment)
    {
        PDFDocumentDataLoaderDecorator loader(storage);
        const PDFFileSpecification specification = PDFFileSpecification::parse(storage, dictionary->get("FS"));
        const PDFEmbeddedFile* embeddedFile = specification.getPlatformFile();

        attachment->annotation = annotation;
        attachment->markup = loader.readReferenceFromDictionary(dictionary, "IRT");
        attachment->page = PDFAnnotationManipulator::findAnnotationPage(storage, annotation);
        attachment->fileName = getSafeFileName(specification.getPlatformFileName());
        attachment->description = loader.readTextStringFromDictionary(dictionary, "Contents", QString()).trimmed();
        attachment->author = loader.readTextStringFromDictionary(dictionary, "T", QString()).trimmed();
        attachment->mimeType = embeddedFile ? embeddedFile->getSubtype() : QByteArray();
        attachment->size = embeddedFile ? embeddedFile->getSize() : -1;

        attachment->date = embeddedFile && embeddedFile->getCreationDate().isValid() ? embeddedFile->getCreationDate() : QDateTime();
        const QByteArray creationDate = loader.readStringFromDictionary(dictionary, "CreationDate");
        const QByteArray modifiedDate = loader.readStringFromDictionary(dictionary, "M");
        const QDateTime annotationDate = PDFEncoding::convertToDateTime(!creationDate.isEmpty() ? creationDate : modifiedDate);
        if (annotationDate.isValid())
        {
            attachment->date = annotationDate;
        }

        if (attachment->size < 0 && embeddedFile && embeddedFile->getStream() && !embeddedFile->getStream()->getDictionary()->hasKey("Filter"))
        {
            attachment->size = PDFInteger(embeddedFile->getStream()->getContent()->size());
        }
    }

    return true;
}

bool PDFMarkupAttachmentsManager::isAttachment(const PDFObjectStorage* storage, const PDFDictionary* dictionary)
{
    if (!storage || !dictionary)
    {
        return false;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    return loader.readNameFromDictionary(dictionary, "Subtype") == "FileAttachment" && dictionary->get("IRT").isReference();
}

QByteArray PDFMarkupAttachmentsManager::getData(const PDFObjectStorage* storage, PDFObjectReference attachment)
{
    const PDFDictionary* dictionary = storage ? storage->getDictionaryFromObject(storage->getObject(attachment)) : nullptr;
    if (!dictionary)
    {
        return QByteArray();
    }

    const PDFFileSpecification specification = PDFFileSpecification::parse(storage, dictionary->get("FS"));
    const PDFEmbeddedFile* embeddedFile = specification.getPlatformFile();
    if (!embeddedFile || !embeddedFile->getStream())
    {
        return QByteArray();
    }

    return storage->getDecodedStream(embeddedFile->getStream());
}

QByteArray PDFMarkupAttachmentsManager::getMimeType(const QString& fileName, const QByteArray& data)
{
    QMimeDatabase database;
    const QMimeType mimeType = database.mimeTypeForFileNameAndData(fileName, data);
    if (!mimeType.isValid() || mimeType.isDefault())
    {
        return QByteArray();
    }
    return mimeType.name().toLatin1();
}

bool PDFMarkupAttachmentsManager::isExecutableFileName(const QString& fileName)
{
    static constexpr std::array<const char*, 38> EXECUTABLE_SUFFIXES = {
        "exe", "com", "bat", "cmd", "msi", "msp", "mst", "scr", "pif", "lnk", "url", "vb", "vbs", "vbe",
        "js", "jse", "wsf", "wsh", "wsc", "ps1", "psm1", "psd1", "hta", "cpl", "jar", "reg", "inf", "scf",
        "dll", "sys", "msc", "application", "gadget", "appref-ms", "sh", "command", "app", "desktop"
    };

    // A name with spaces or dots at the end is opened as the name without them by Windows
    QString name = getSafeFileName(fileName).trimmed();
    while (name.endsWith(QChar('.')) || name.endsWith(QChar(' ')))
    {
        name.chop(1);
    }

    const QString suffix = QFileInfo(name).suffix().toLower();
    if (suffix.isEmpty())
    {
        // File without a suffix can be a program on Unix systems
        return true;
    }

    for (const char* executableSuffix : EXECUTABLE_SUFFIXES)
    {
        if (suffix == QLatin1String(executableSuffix))
        {
            return true;
        }
    }
    return false;
}

bool PDFMarkupAttachmentsManager::isOpenableFileName(const QString& fileName)
{
    if (isExecutableFileName(fileName))
    {
        return false;
    }

    if (isPictureOrPdfFileName(fileName))
    {
        return true;
    }

    static constexpr std::array<const char*, 27> OPENABLE_SUFFIXES = {
        "txt", "csv", "log", "rtf", "doc", "docx", "xls", "xlsx", "ppt", "pptx", "odt", "ods", "odp",
        "dwg", "dxf", "dwf", "dwfx", "ies", "msg", "eml", "mp3", "wav", "m4a", "mp4", "mov", "avi", "wmv"
    };

    const QString suffix = QFileInfo(getSafeFileName(fileName)).suffix().toLower();
    return std::any_of(OPENABLE_SUFFIXES.cbegin(), OPENABLE_SUFFIXES.cend(), [&suffix](const char* openableSuffix) { return suffix == QLatin1String(openableSuffix); });
}

bool PDFMarkupAttachmentsManager::isPictureOrPdfFileName(const QString& fileName)
{
    static constexpr std::array<const char*, 11> SUFFIXES = {
        "pdf", "jpg", "jpeg", "png", "gif", "bmp", "tif", "tiff", "webp", "heic", "heif"
    };

    const QString suffix = QFileInfo(getSafeFileName(fileName)).suffix().toLower();
    return std::any_of(SUFFIXES.cbegin(), SUFFIXES.cend(), [&suffix](const char* safeSuffix) { return suffix == QLatin1String(safeSuffix); });
}

void PDFMarkupAttachmentsManager::markExtractedFile(const QString& fileName)
{
#ifdef Q_OS_WIN
    // Alternate data stream of the file, it is not supported by all file systems
    QFile file(fileName + QStringLiteral(":Zone.Identifier"));
    if (file.open(QFile::WriteOnly | QFile::Truncate))
    {
        file.write("[ZoneTransfer]\r\nZoneId=3\r\n");
    }
#else
    Q_UNUSED(fileName);
#endif
}

QString PDFMarkupAttachmentsManager::getSafeFileName(const QString& fileName)
{
    // Names of the files in PDF can contain paths of any platform
    QString name = fileName;
    const qsizetype lastSeparator = qMax(name.lastIndexOf(QChar('/')), name.lastIndexOf(QChar('\\')));
    if (lastSeparator >= 0)
    {
        name = name.mid(lastSeparator + 1);
    }

    for (QChar& character : name)
    {
        const char16_t code = character.unicode();
        if (code < 0x20 || code == 0x7F || QStringView(u"<>:\"|?*").contains(character))
        {
            character = QChar('_');
        }
    }

    name = name.trimmed();
    if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String(".."))
    {
        name = QStringLiteral("attachment");
    }
    return name;
}

QString PDFMarkupAttachmentsManager::formatSize(PDFInteger size)
{
    if (size < 0)
    {
        return QString();
    }

    if (size < 1024)
    {
        return PDFTranslationContext::tr("%1 B").arg(size);
    }

    if (size < 1024 * 1024)
    {
        return PDFTranslationContext::tr("%1 KB").arg(QString::number(PDFReal(size) / 1024.0, 'f', 0));
    }

    return PDFTranslationContext::tr("%1 MB").arg(QString::number(PDFReal(size) / (1024.0 * 1024.0), 'f', 1));
}

}   // namespace pdf
