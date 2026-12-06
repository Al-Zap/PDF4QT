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

#ifndef PDFMARKUPCAPTION_H
#define PDFMARKUPCAPTION_H

#include "pdfglobal.h"
#include "pdfobject.h"
#include "pdfmarkupslist.h"

#include <QString>
#include <QStringList>

#include <map>
#include <vector>

namespace pdf
{
class PDFDocument;
class PDFDocumentBuilder;
class PDFObjectStorage;

/// Custom captions of the markups. The text displayed by a measurement (or by
/// the text of any other markup) is built from a template with fields, for
/// example "{name} {length} @ {circuit}" or "{type}: A = {area:0}". Fields are
/// the data of the markup (measured values, subject, sheet, layer, author, count
/// of the markups of the same type on the sheet...) and own fields of the
/// markup, which the user fills in (name, circuit, wire size...), and the custom
/// columns of the markups list ({trench volume:1}, see PDFMarkupColumn). The template
/// is stored in the annotation (entry PDF4QT_Caption, own fields in the entry
/// PDF4QT_CaptionFields) and the evaluated text is written into the entry
/// Contents, so other PDF applications display the caption too. Captions are
/// updated, when the markup is changed (for example the measured length).
class PDF4QTLIBCORESHARED_EXPORT PDFMarkupCaption
{
public:
    PDFMarkupCaption() = delete;

    /// Key of the caption template in the annotation dictionary
    static constexpr const char* CAPTION_KEY = "PDF4QT_Caption";

    /// Key of the dictionary of the own fields in the annotation dictionary
    static constexpr const char* FIELDS_KEY = "PDF4QT_CaptionFields";

    /// Own fields of the markup (lower case name -> value)
    using Fields = std::map<QString, QString>;

    /// Data, from which the caption of a markup is evaluated
    struct Context
    {
        PDFMarkupsListItem item;    ///< Markup (measured values, subject, sheet...)
        Fields fields;              ///< Own fields of the markup
        int sheetCount = 0;         ///< Count of the markups with the same label and kind on the sheet
        int totalCount = 0;         ///< Count of the markups with the same label and kind in the document
    };

    /// Returns names of the fields computed from the data of the markup
    static QStringList getStandardFieldNames();

    /// Returns the translated description of the standard field
    static QString getFieldDescription(const QString& field);

    /// Returns names of the fields used in the template (lower case, each once)
    static QStringList getTemplateFieldNames(const QString& captionTemplate);

    /// Returns names of the fields of the template, which are not standard
    /// fields - own fields filled in by the user ("name" is always an own field).
    /// Fields named as the custom columns of the markups list (\p columnNames)
    /// show the values of the columns, they are not own fields.
    static QStringList getOwnFieldNames(const QString& captionTemplate, const QStringList& columnNames = QStringList());

    /// Evaluates the template. Fields are written in braces, an optional number
    /// of decimals after a colon ({length:1}), double braces are written as
    /// a single brace. Fields without a value are empty, spaces at the start and
    /// at the end of the lines are removed.
    static QString evaluate(const QString& captionTemplate, const Context& context);

    /// Returns the caption template of the annotation, or an empty string
    static QString getTemplate(const PDFObjectStorage* storage, PDFObjectReference annotation);

    /// Returns the own fields of the annotation
    static Fields getFields(const PDFObjectStorage* storage, PDFObjectReference annotation);

    /// Stores the caption template and the own fields into the annotation. An empty
    /// template removes the caption (the text of the markup is kept). The text is
    /// not updated - call \p updateCaptions on the built document.
    static void setCaption(PDFDocumentBuilder* builder, PDFObjectReference annotation, const QString& captionTemplate, const Fields& fields);

    /// Returns true, if any markup of the document has a caption template
    static bool hasCaptions(const PDFDocument* document);

    /// Creates the contexts of the annotations (in the order of the annotations,
    /// an annotation, which is not a markup, gets a default context)
    static std::vector<Context> createContexts(const PDFDocument* document, const std::vector<PDFObjectReference>& annotations);

    /// Updates the text (entry Contents) and the appearance streams of all markups
    /// with a caption template, whose evaluated caption differs from their text.
    /// Returns the changed annotations.
    /// \param builder Builder initialized by the document
    /// \param document Document
    static std::vector<PDFObjectReference> updateCaptions(PDFDocumentBuilder* builder, const PDFDocument* document);
};

}   // namespace pdf

#endif // PDFMARKUPCAPTION_H
