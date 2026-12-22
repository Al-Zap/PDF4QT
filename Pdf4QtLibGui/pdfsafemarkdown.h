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

#ifndef PDFSAFEMARKDOWN_H
#define PDFSAFEMARKDOWN_H

#include "pdfviewerglobal.h"

#include <QString>

class QTextDocument;

namespace pdfviewer
{

/// Markdown texts, whose parts come from documents, from the network or from an AI model.
/// Such a text must not load anything: a picture of a text document is read from the disk
/// or from another computer as soon as the text is laid out, and HTML can hide the rest
/// of the text.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFSafeMarkdown
{
public:
    PDFSafeMarkdown() = delete;

    /// Sets the text to the text document. Pictures are shown as links and
    /// HTML as a plain text.
    /// \param document Text document
    /// \param markdown Text
    static void setMarkdown(QTextDocument* document, const QString& markdown);

    /// Returns the text of a single line, which is shown as it is (without any formatting)
    /// \param text Plain text (for example a name of a sheet)
    static QString escape(const QString& text);
};

}   // namespace pdfviewer

#endif // PDFSAFEMARKDOWN_H
