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

#ifndef PDFFORMFIELDDETECTOR_H
#define PDFFORMFIELDDETECTOR_H

#include "pdfformdesigner.h"
#include "pdfmeshqualitysettings.h"

#include <QLineF>
#include <QRectF>

#include <vector>

namespace pdf
{
class PDFDocument;
class PDFFontCache;
class PDFICCProfileCache;
class PDFCMS;
class PDFOptionalContentActivity;

/// Finds places of a flat (not fillable) form, where form fields belong:
/// empty boxes and cells of tables, lines to write on, runs of underscores,
/// small squares and box characters (check boxes) and labels followed by an
/// empty space. Fields are named by their labels, a label with the word "date"
/// gets a date format, a label "signature" a signature field.
class PDF4QTLIBCORESHARED_EXPORT PDFFormFieldDetector
{
public:
    PDFFormFieldDetector() = delete;

    /// Character of the page, in the coordinates of the page
    struct Character
    {
        QChar character;
        QRectF rect;
        PDFReal fontSize = 0.0;
        int line = 0;           ///< Index of the line of the text layout
    };

    /// Primitives of a page, from which fields are detected
    struct PageContent
    {
        QRectF pageRect;                    ///< Visible area of the page
        std::vector<QLineF> lines;          ///< Horizontal and vertical lines (also thin filled rectangles)
        std::vector<QRectF> boxes;          ///< Stroked rectangles
        std::vector<Character> characters;  ///< Characters (spaces are skipped)
        std::vector<QRectF> occupiedAreas;  ///< Areas, where no field is created (existing widgets)
    };

    /// Reads the primitives of the page (paths and text) and existing widgets
    static PageContent readPage(const PDFDocument* document,
                                PDFInteger pageIndex,
                                const PDFFontCache* fontCache,
                                const PDFICCProfileCache* iccProfileCache,
                                const PDFCMS* cms,
                                const PDFOptionalContentActivity* optionalContentActivity,
                                const PDFMeshQualitySettings& meshQualitySettings);

    /// Detects fields of the page content. Names of the fields are their labels
    /// (or empty, then a default name is used when the field is created).
    static std::vector<PDFFormFieldDesign> detect(const PageContent& content, PDFInteger pageIndex);

    /// Detects fields of the page of the document
    static std::vector<PDFFormFieldDesign> detect(const PDFDocument* document,
                                                  PDFInteger pageIndex,
                                                  const PDFFontCache* fontCache,
                                                  const PDFICCProfileCache* iccProfileCache,
                                                  const PDFCMS* cms,
                                                  const PDFOptionalContentActivity* optionalContentActivity,
                                                  const PDFMeshQualitySettings& meshQualitySettings);

    /// Returns a field name made of the text of a label ("Name:" -> "Name")
    static QString getNameFromLabel(const QString& label);

    /// Returns appearance of the detected fields (transparent, without border,
    /// so the printed form is not changed)
    static PDFFormFieldDesign createDetectedField(PDFFormFieldDesign::Type type, PDFInteger pageIndex, const QRectF& rect, const QString& label);
};

}   // namespace pdf

#endif // PDFFORMFIELDDETECTOR_H
