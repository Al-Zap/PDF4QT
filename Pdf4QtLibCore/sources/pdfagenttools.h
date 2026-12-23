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


#ifndef PDFAGENTTOOLS_H
#define PDFAGENTTOOLS_H

#include "pdfglobal.h"
#include "pdfassistant.h"

#include <QColor>
#include <QTransform>

#include <functional>

namespace pdf
{
class PDFDocument;
class PDFDocumentModifier;

/// Access of the tools of an agent to the document of the editor. The tools
/// change the current document of the editor (not the copy of the tool context).
struct PDF4QTLIBCORESHARED_EXPORT PDFAgentEditor
{
    /// Returns the current document of the editor (nullptr, if no document is open)
    std::function<const PDFDocument*()> getDocument;

    /// Applies the finalized modification to the editor (one step of the undo history)
    std::function<void(PDFDocumentModifier&)> applyModification;

    /// Asks the user, if the agent can use a file (files on another computer), and if
    /// it can replace an existing file. Nothing is asked, when the functions are not set.
    std::function<bool(const QString& fileName)> confirmFileAccess;
    std::function<bool(const QString& fileName)> confirmOverwrite;
};

/// Tools of the agent connection, which change the markups of the document
/// (add_markup, remove_markups, set_markup_status) and export the takeoff
/// (export_takeoff). The tools changing the document run in the main thread.
class PDF4QTLIBCORESHARED_EXPORT PDFAgentDocumentTools
{
public:
    PDFAgentDocumentTools() = delete;

    /// Returns the tools
    /// \param editor Access to the document of the editor
    static PDFAssistantTools createTools(const PDFAgentEditor& editor);

    /// Returns the matrix from the fractions of the displayed page (top left
    /// origin) to the page coordinate system (inverse of
    /// \ref PDFAssistantToolContext::getPageToViewMatrix)
    static QTransform getViewToPageMatrix(const PDFDocument* document, PDFInteger pageIndex);

    /// Parses the color of the input ("#RRGGBB", "red", ...), returns
    /// \p defaultColor, if the color is not given or not valid
    static QColor getColor(const QJsonObject& input, const QString& key, const QColor& defaultColor);

    /// Reads the markup ids of the input (object numbers listed by list_markups)
    /// and returns the annotations of the document with these numbers
    static std::vector<PDFObjectReference> getMarkups(const PDFDocument* document, const QJsonObject& input, QString* errorMessage);
};

}   // namespace pdf

#endif // PDFAGENTTOOLS_H
