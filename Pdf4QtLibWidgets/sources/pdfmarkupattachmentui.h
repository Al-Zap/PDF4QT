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

#ifndef PDFMARKUPATTACHMENTUI_H
#define PDFMARKUPATTACHMENTUI_H

#include "pdfwidgetsglobal.h"
#include "pdfdocument.h"
#include "pdfmarkupattachments.h"

#include <QImage>
#include <QStringList>

#include <functional>

class QMenu;
class QWidget;

namespace pdf
{

/// Commands of the files attached to the markups (see PDFMarkupAttachmentsManager),
/// shared by the popup window of a markup, the context menu of the annotations
/// and the markups list.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFMarkupAttachmentUI
{
public:
    PDFMarkupAttachmentUI() = delete;

    /// Attaches the files to the markup - one modification of the document.
    /// \param document Document
    /// \param markup Markup annotation
    /// \param fileNames Files to be attached
    /// \param result Modified document
    /// \param errorMessage Files, which could not be attached (missing, too large, ...)
    /// \returns true, if at least one file was attached
    static bool attachFiles(const PDFDocument* document,
                            PDFObjectReference markup,
                            const QStringList& fileNames,
                            PDFModifiedDocument* result,
                            QString* errorMessage);

    /// Asks the user for the files and attaches them to the markup
    static bool attachFiles(QWidget* parent, const PDFDocument* document, PDFObjectReference markup, PDFModifiedDocument* result);

    /// Removes the attached file - one modification of the document
    static bool removeAttachment(const PDFDocument* document, PDFObjectReference attachment, PDFModifiedDocument* result);

    /// Writes the attached file into a new temporary directory. Returns the name of
    /// the written file, or an empty string, if it can't be written.
    static QString writeTemporaryFile(const PDFDocument* document, PDFObjectReference attachment, QString* errorMessage);

    /// Opens the attached file in the associated application. Programs and scripts are
    /// never opened (they are offered to be saved), files other than pictures and PDF
    /// documents are opened after a question.
    static void openAttachment(QWidget* parent, const PDFDocument* document, PDFObjectReference attachment);

    /// Asks the user for the name of the file and saves the attached file
    static void saveAttachment(QWidget* parent, const PDFDocument* document, PDFObjectReference attachment);

    /// Returns a thumbnail of the attached picture (null image, if it is not a picture)
    static QImage getThumbnail(const PDFDocument* document, const PDFMarkupAttachment& attachment, int size);

    /// Text describing the attachment ("photo.jpg (2.1 MB)")
    static QString getDescription(const PDFMarkupAttachment& attachment);

    /// Function applying the modified document
    using DocumentModifiedFunction = std::function<void(const PDFModifiedDocument&)>;

    /// Adds the commands of the attachments of the markup to the menu (attach,
    /// open, save, remove). Commands changing the document are added only, if
    /// \p canModify is true.
    static void addMenuActions(QMenu* menu,
                               QWidget* parent,
                               const PDFDocument* document,
                               PDFObjectReference markup,
                               bool canModify,
                               DocumentModifiedFunction documentModified);
};

}   // namespace pdf

#endif // PDFMARKUPATTACHMENTUI_H
