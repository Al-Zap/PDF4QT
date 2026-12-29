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

#include "pdfmarkupattachmentui.h"
#include "pdfdocumentbuilder.h"
#include "pdfutils.h"

#include <QDir>
#include <QFile>
#include <QMenu>
#include <QUuid>
#include <QDateTime>
#include <QFileInfo>
#include <QSaveFile>
#include <QFileDialog>
#include <QMessageBox>
#include <QImageReader>
#include <QBuffer>
#include <QStandardPaths>
#include <QDesktopServices>
#include <QUrl>
#include <QCoreApplication>

namespace pdf
{

bool PDFMarkupAttachmentUI::attachFiles(const PDFDocument* document,
                                        PDFObjectReference markup,
                                        const QStringList& fileNames,
                                        PDFModifiedDocument* result,
                                        QString* errorMessage)
{
    if (!document || fileNames.isEmpty())
    {
        return false;
    }

    PDFDocumentModifier modifier(document);
    modifier.markAnnotationsChanged();

    const QString author = PDFAuthorSettings::getAuthorName();
    QStringList errors;
    bool isModified = false;
    for (const QString& fileName : fileNames)
    {
        QFile file(fileName);
        if (file.size() > PDFMarkupAttachmentsManager::MAX_FILE_SIZE)
        {
            errors << QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "%1: the file is larger than %2.").arg(QFileInfo(fileName).fileName(), PDFMarkupAttachmentsManager::formatSize(PDFMarkupAttachmentsManager::MAX_FILE_SIZE));
            continue;
        }

        if (!file.open(QFile::ReadOnly))
        {
            errors << QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "%1: %2").arg(QFileInfo(fileName).fileName(), file.errorString());
            continue;
        }

        const QByteArray data = file.readAll();
        if (PDFMarkupAttachmentsManager::attachFile(modifier.getBuilder(), markup, QFileInfo(fileName).fileName(), data, author).isValid())
        {
            isModified = true;
        }
        else
        {
            errors << QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "%1: the file can't be attached to this annotation.").arg(QFileInfo(fileName).fileName());
        }
    }

    if (errorMessage)
    {
        *errorMessage = errors.join(QChar('\n'));
    }

    if (!isModified || !modifier.finalize())
    {
        return false;
    }

    if (result)
    {
        *result = PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags());
    }
    return true;
}

bool PDFMarkupAttachmentUI::attachFiles(QWidget* parent, const PDFDocument* document, PDFObjectReference markup, PDFModifiedDocument* result)
{
    const QStringList fileNames = QFileDialog::getOpenFileNames(parent,
                                                                QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "Attach Files to Markup"),
                                                                QString(),
                                                                QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "All files (*.*);;Pictures (*.jpg *.jpeg *.png *.heic *.tif *.tiff *.bmp);;PDF documents (*.pdf)"));
    if (fileNames.isEmpty())
    {
        return false;
    }

    QString errorMessage;
    const bool isAttached = attachFiles(document, markup, fileNames, result, &errorMessage);
    if (!errorMessage.isEmpty())
    {
        QMessageBox::warning(parent, QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "Attach Files"), errorMessage);
    }
    return isAttached;
}

bool PDFMarkupAttachmentUI::removeAttachment(const PDFDocument* document, PDFObjectReference attachment, PDFModifiedDocument* result)
{
    if (!document)
    {
        return false;
    }

    PDFDocumentModifier modifier(document);
    modifier.markAnnotationsChanged();
    if (!PDFMarkupAttachmentsManager::removeAttachment(modifier.getBuilder(), attachment) || !modifier.finalize())
    {
        return false;
    }

    if (result)
    {
        *result = PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags());
    }
    return true;
}

QString PDFMarkupAttachmentUI::writeTemporaryFile(const PDFDocument* document, PDFObjectReference attachment, QString* errorMessage)
{
    PDFMarkupAttachment info;
    if (!document || !PDFMarkupAttachmentsManager::getAttachment(&document->getStorage(), attachment, &info))
    {
        if (errorMessage)
        {
            *errorMessage = QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "The annotation is not an attached file.");
        }
        return QString();
    }

    const QByteArray data = PDFMarkupAttachmentsManager::getData(&document->getStorage(), attachment);
    if (data.isEmpty() && info.size != 0)
    {
        if (errorMessage)
        {
            *errorMessage = QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "The attached file '%1' can't be read.").arg(info.fileName);
        }
        return QString();
    }

    QString temporaryPath = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    if (temporaryPath.isEmpty())
    {
        temporaryPath = QDir::tempPath();
    }

    // Files opened earlier are not left in the computer forever (a file of the last
    // day can be still opened)
    const QDir attachmentsDirectory(QString("%1/PDF4QT/Attachments").arg(temporaryPath));
    const QDateTime oldestDateTime = QDateTime::currentDateTime().addDays(-1);
    for (const QFileInfo& oldDirectory : attachmentsDirectory.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks))
    {
        if (oldDirectory.lastModified() < oldestDateTime)
        {
            QDir(oldDirectory.absoluteFilePath()).removeRecursively();
        }
    }

    // Each file gets its own directory, so the name of the file is kept
    const QString directoryName = QString("%1/PDF4QT/Attachments/%2").arg(temporaryPath, QUuid::createUuid().toString(QUuid::Id128));
    if (!QDir().mkpath(directoryName))
    {
        if (errorMessage)
        {
            *errorMessage = QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "Failed to create a temporary directory for the attached file.");
        }
        return QString();
    }

    const QString fileName = QDir(directoryName).filePath(PDFMarkupAttachmentsManager::getSafeFileName(info.fileName));
    QFile file(fileName);
    if (!file.open(QFile::WriteOnly | QFile::Truncate) || file.write(data) != data.size())
    {
        if (errorMessage)
        {
            *errorMessage = QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "File '%1' can't be written: %2").arg(fileName, file.errorString());
        }
        return QString();
    }
    file.close();
    PDFMarkupAttachmentsManager::markExtractedFile(fileName);
    return fileName;
}

void PDFMarkupAttachmentUI::openAttachment(QWidget* parent, const PDFDocument* document, PDFObjectReference attachment)
{
    PDFMarkupAttachment info;
    if (!document || !PDFMarkupAttachmentsManager::getAttachment(&document->getStorage(), attachment, &info))
    {
        return;
    }

    const QString title = QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "Open Attached File");
    const QString displayedFileName = PDFMarkupAttachmentsManager::getSafeFileName(info.fileName);
    if (!PDFMarkupAttachmentsManager::isOpenableFileName(info.fileName))
    {
        // Jakub Melka: a program or a script in a document can be harmful, it is never run
        // from the document, the user can save it and decide by himself.
        const QString message = PDFMarkupAttachmentsManager::isExecutableFileName(info.fileName) ?
                                    QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "File '%1' can run a program, so it is not opened from the document. Do you want to save it?") :
                                    QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "Files of the type of '%1' are not opened from a document. Do you want to save it?");
        if (QMessageBox::warning(parent, title, message.arg(displayedFileName),
                                 QMessageBox::Save | QMessageBox::Cancel) == QMessageBox::Save)
        {
            saveAttachment(parent, document, attachment);
        }
        return;
    }

    // Type written in the document is not used, the application is chosen by the file name
    const bool isSafeType = PDFMarkupAttachmentsManager::isPictureOrPdfFileName(info.fileName);
    if (!isSafeType && QMessageBox::question(parent, title, QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "Would you like to open the attached file '%1' in the associated application?").arg(displayedFileName), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
    {
        return;
    }

    QString errorMessage;
    const QString fileName = writeTemporaryFile(document, attachment, &errorMessage);
    if (fileName.isEmpty())
    {
        QMessageBox::critical(parent, title, errorMessage);
        return;
    }

    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(fileName)))
    {
        QMessageBox::warning(parent, title, QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "Opening of the attached file '%1' failed.").arg(displayedFileName));
    }
}

void PDFMarkupAttachmentUI::saveAttachment(QWidget* parent, const PDFDocument* document, PDFObjectReference attachment)
{
    PDFMarkupAttachment info;
    if (!document || !PDFMarkupAttachmentsManager::getAttachment(&document->getStorage(), attachment, &info))
    {
        return;
    }

    const QString title = QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "Save Attached File");
    const QString fileName = QFileDialog::getSaveFileName(parent, title, PDFMarkupAttachmentsManager::getSafeFileName(info.fileName));
    if (fileName.isEmpty())
    {
        return;
    }

    const QByteArray data = PDFMarkupAttachmentsManager::getData(&document->getStorage(), attachment);
    QSaveFile file(fileName);
    if (!file.open(QFile::WriteOnly) || file.write(data) != data.size() || !file.commit())
    {
        QMessageBox::critical(parent, title, QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "File '%1' can't be written: %2").arg(fileName, file.errorString()));
        return;
    }
    PDFMarkupAttachmentsManager::markExtractedFile(fileName);
}

QImage PDFMarkupAttachmentUI::getThumbnail(const PDFDocument* document, const PDFMarkupAttachment& attachment, int size)
{
    if (!document || !attachment.isImage() || size <= 0)
    {
        return QImage();
    }

    QByteArray data = PDFMarkupAttachmentsManager::getData(&document->getStorage(), attachment.annotation);
    QBuffer buffer(&data);
    buffer.open(QBuffer::ReadOnly);

    // Photos of a phone are large, they are decoded at the reduced size,
    // and they are turned as the camera says (EXIF orientation)
    QImageReader reader(&buffer);
    reader.setAutoTransform(true);
    const QSize imageSize = reader.size();
    if (imageSize.isValid() && (imageSize.width() > size || imageSize.height() > size))
    {
        reader.setScaledSize(imageSize.scaled(size, size, Qt::KeepAspectRatio));
    }

    QImage image = reader.read();
    if (!image.isNull() && (image.width() > size || image.height() > size))
    {
        image = image.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    return image;
}

QString PDFMarkupAttachmentUI::getDescription(const PDFMarkupAttachment& attachment)
{
    const QString size = PDFMarkupAttachmentsManager::formatSize(attachment.size);
    return size.isEmpty() ? attachment.fileName : QString("%1 (%2)").arg(attachment.fileName, size);
}

void PDFMarkupAttachmentUI::addMenuActions(QMenu* menu,
                                           QWidget* parent,
                                           const PDFDocument* document,
                                           PDFObjectReference markup,
                                           bool canModify,
                                           DocumentModifiedFunction documentModified)
{
    if (!menu || !document)
    {
        return;
    }

    // Jakub Melka: the document can be replaced, before the action is triggered (the
    // menu is not modal for the document), the actions use the document of the time,
    // when the menu was created. It is the document shown, when the menu is open.
    if (canModify)
    {
        QAction* attachAction = menu->addAction(QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "Attach File..."));
        attachAction->setObjectName("markupAttachFileAction");
        attachAction->setToolTip(QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "Attach a photo or a file (a cut sheet, a report) to the markup. It is saved in the PDF file."));
        QObject::connect(attachAction, &QAction::triggered, menu, [parent, document, markup, documentModified]()
        {
            PDFModifiedDocument result;
            if (PDFMarkupAttachmentUI::attachFiles(parent, document, markup, &result) && documentModified)
            {
                documentModified(result);
            }
        });
    }

    const PDFMarkupAttachments attachments = PDFMarkupAttachmentsManager::getAttachments(&document->getStorage(), markup);
    if (attachments.empty())
    {
        return;
    }

    QMenu* attachmentsMenu = menu->addMenu(QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "Attached Files (%1)").arg(attachments.size()));
    attachmentsMenu->setObjectName("markupAttachedFilesMenu");
    for (const PDFMarkupAttachment& attachment : attachments)
    {
        QMenu* fileMenu = attachmentsMenu->addMenu(getDescription(attachment));
        const PDFObjectReference reference = attachment.annotation;
        QObject::connect(fileMenu->addAction(QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "Open")), &QAction::triggered, menu, [parent, document, reference]() { openAttachment(parent, document, reference); });
        QObject::connect(fileMenu->addAction(QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "Save As...")), &QAction::triggered, menu, [parent, document, reference]() { saveAttachment(parent, document, reference); });
        if (canModify)
        {
            QObject::connect(fileMenu->addAction(QCoreApplication::translate("pdf::PDFMarkupAttachmentUI", "Remove")), &QAction::triggered, menu, [document, reference, documentModified]()
            {
                PDFModifiedDocument result;
                if (PDFMarkupAttachmentUI::removeAttachment(document, reference, &result) && documentModified)
                {
                    documentModified(result);
                }
            });
        }
    }
}

}   // namespace pdf
