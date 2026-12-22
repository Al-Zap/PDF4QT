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

#ifndef PDFMARKUPATTACHMENTS_H
#define PDFMARKUPATTACHMENTS_H

#include "pdfglobal.h"
#include "pdfobject.h"

#include <QDateTime>
#include <QString>

#include <vector>

namespace pdf
{
class PDFDocumentBuilder;
class PDFObjectStorage;

/// File attached to a markup (a site photo on a pole tag, a cut sheet on
/// a fixture, ...)
struct PDF4QTLIBCORESHARED_EXPORT PDFMarkupAttachment
{
    PDFObjectReference annotation;  ///< File attachment annotation holding the file
    PDFObjectReference markup;      ///< Markup, to which the file is attached
    PDFObjectReference page;        ///< Page of the markup
    QString fileName;               ///< Name of the file (without a path)
    QString description;            ///< Description of the file (Contents of the annotation)
    QString author;                 ///< Author, who attached the file
    QByteArray mimeType;            ///< MIME type of the embedded file (Subtype), can be empty
    PDFInteger size = -1;           ///< Size of the file in bytes, -1 if unknown
    QDateTime date;                 ///< Date, when the file was attached

    /// Returns true, if the file is a picture, which can be shown as a thumbnail
    bool isImage() const;
};

using PDFMarkupAttachments = std::vector<PDFMarkupAttachment>;

/// Files attached to markups. A file is stored as the PDF file attachment
/// annotation with an embedded file, which replies to the markup (entries IRT
/// and RT /R), on the page of the markup. So the file:
///  - is a part of the comment thread of the markup - it is copied, moved and
///    removed together with the markup, it is shown in the popup window and in
///    the markups list of the markup (it is not a separate row),
///  - can be opened in other PDF applications (attachments panel, comment list,
///    paperclip icon in the upper right corner of the markup).
class PDF4QTLIBCORESHARED_EXPORT PDFMarkupAttachmentsManager
{
public:
    PDFMarkupAttachmentsManager() = delete;

    /// Files larger than this are not attached (a PDF with large videos is
    /// not usable as a drawing set)
    static constexpr PDFInteger MAX_FILE_SIZE = 256 * 1024 * 1024;

    /// Attaches a file to the markup. Returns the reference of the new file
    /// attachment annotation, or an invalid reference, if the markup is not
    /// a markup annotation on a page, the file name is empty or the file
    /// is too large.
    /// \param builder Builder of the document
    /// \param markup Markup annotation
    /// \param fileName Name of the file (a path is removed)
    /// \param data Content of the file
    /// \param author Author of the attachment
    /// \param description Description (the file name, if it is empty)
    static PDFObjectReference attachFile(PDFDocumentBuilder* builder,
                                         PDFObjectReference markup,
                                         const QString& fileName,
                                         const QByteArray& data,
                                         const QString& author,
                                         const QString& description = QString());

    /// Removes the attached file (the file attachment annotation and its replies)
    /// \returns true, if the annotation was a file attached to a markup
    static bool removeAttachment(PDFDocumentBuilder* builder, PDFObjectReference attachment);

    /// Returns the files attached to the markup, in the order of the annotations
    /// of the page. Files attached to replies of the markup are included.
    static PDFMarkupAttachments getAttachments(const PDFObjectStorage* storage, PDFObjectReference markup);

    /// Returns the attachment, if the annotation is a file attached to a markup
    /// (file attachment annotation replying to another annotation). The entry
    /// markup is the annotation, to which it directly replies.
    /// \param storage Storage of the objects
    /// \param annotation File attachment annotation
    /// \param attachment Information about the file is filled in
    static bool getAttachment(const PDFObjectStorage* storage, PDFObjectReference annotation, PDFMarkupAttachment* attachment);

    /// Returns true, if the annotation dictionary is a file attached to a markup
    static bool isAttachment(const PDFObjectStorage* storage, const PDFDictionary* dictionary);

    /// Returns the decoded content of the attached file (empty, if it can't be read)
    static QByteArray getData(const PDFObjectStorage* storage, PDFObjectReference attachment);

    /// Returns the MIME type of the file determined by its name and content
    static QByteArray getMimeType(const QString& fileName, const QByteArray& data);

    /// Returns true, if the file can run code, when it is opened (programs,
    /// scripts, shortcuts, installers). Such files are only saved, never opened.
    static bool isExecutableFileName(const QString& fileName);

    /// Returns true, if a file from a document can be opened in the associated
    /// application, when the user agrees with it: documents, pictures, drawings and
    /// media files. Other files (programs, scripts, installers, shortcuts, documents
    /// with macros, archives and unknown types) can be only saved.
    /// \param fileName File name
    static bool isOpenableFileName(const QString& fileName);

    /// Returns true, if the file is a picture or a pdf according to its name. The type
    /// written in the document is not used, the associated application is chosen by the name.
    /// \param fileName File name
    static bool isPictureOrPdfFileName(const QString& fileName);

    /// Marks file, which was extracted from a document, as a file from the internet
    /// ("mark of the web"), so the system and the applications treat it with care.
    /// It does nothing on other systems than Windows.
    /// \param fileName File name of the extracted file
    static void markExtractedFile(const QString& fileName);

    /// Returns a safe name of the file - the path is removed and characters,
    /// which are not allowed in the file names, are replaced
    static QString getSafeFileName(const QString& fileName);

    /// Formats the size of the file (bytes, KB, MB)
    static QString formatSize(PDFInteger size);
};

}   // namespace pdf

#endif // PDFMARKUPATTACHMENTS_H
