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

#ifndef PDFSHEETSCALE_H
#define PDFSHEETSCALE_H

#include "pdfdocument.h"
#include "pdftextlayout.h"

#include <QRectF>

#include <optional>

namespace pdf
{

/// Scales of the sheets read from the drawing text ("Auto Scale"): scale notes
/// like SCALE: 1" = 30'-0", 1/8" = 1'-0", 1 inch = 50 ft., 1:100, and graphic
/// scale bars, whose numbers are a text (0 15 30 60 FEET). The scale proposed
/// for a sheet is the scale of the title block or the scale written by the most
/// notes, confirmed by a scale bar; sheets marked NOT TO SCALE are recognized.
class PDF4QTLIBCORESHARED_EXPORT PDFSheetScale
{
public:
    PDFSheetScale() = delete;

    enum class Kind
    {
        Scale,          ///< Scale written as a text (1" = 30'-0", 1:100)
        ScaleBar,       ///< Scale measured from the numbers of a graphic scale bar
        NotToScale      ///< NTS, NOT TO SCALE
    };

    /// Scale note found in the text of a sheet. The scale is "paperValue paperUnit
    /// on the paper is realValue realUnit in the reality". Units are "in", "ft",
    /// "mm", "cm" and "m" (the identifiers of the length units of the measurements).
    struct PDF4QTLIBCORESHARED_EXPORT Note
    {
        Kind kind = Kind::Scale;
        QString text;                   ///< Text of the note as written on the sheet
        PDFReal paperValue = 0.0;
        QByteArray paperUnit;
        PDFReal realValue = 0.0;
        QByteArray realUnit;
        QRectF rectangle;               ///< Bounding rectangle in the page space
        bool isLabeled = false;         ///< The note follows a SCALE label
        bool isInTitleBlock = false;    ///< The note is in the title block of the displayed page
        bool isVertical = false;        ///< Vertical scale of a profile (VERT. SCALE), not a scale of the plan

        /// Returns true, if the note defines a usable scale
        bool isValid() const { return kind != Kind::NotToScale && paperValue > 0.0 && realValue > 0.0 && !paperUnit.isEmpty() && !realUnit.isEmpty(); }

        /// Returns the ratio of the real length to the length on the paper
        /// (1" = 30' is 360), 0 for an invalid note
        PDFReal getRatio() const;
    };
    using Notes = std::vector<Note>;

    /// Scale of one sheet
    struct SheetScale
    {
        Notes notes;                    ///< All notes and scale bars found on the sheet
        std::optional<size_t> proposed; ///< Index of the proposed note
        bool isNotToScale = false;      ///< Sheet is marked not to scale and has no scale
        bool hasMoreScales = false;     ///< Sheet has notes of more different scales (details)
        bool isConfirmedByScaleBar = false;   ///< A scale bar of the sheet has the proposed scale

        const Note* getProposedNote() const { return proposed ? &notes[*proposed] : nullptr; }
    };
    using SheetScales = std::vector<SheetScale>;

    /// Parses the scale notes of a line of text. A ratio (1:100) is accepted
    /// only after a SCALE label, so times and references are not scales.
    /// \param text Text of a line
    static Notes parseText(const QString& text);

    /// Finds the scale notes and the scale bars of a page
    /// \param page Page
    /// \param layout Text layout of the page
    static Notes findNotes(const PDFPage* page, const PDFTextLayout& layout);

    /// Proposes the scale of a sheet from its notes
    /// \param notes Notes of the sheet, see \p findNotes
    static SheetScale proposeScale(Notes notes);

    /// Finds the scales of all sheets of the document
    /// \param document Document
    /// \param storage Text layouts of all pages of the document
    static SheetScales findSheetScales(const PDFDocument* document, const PDFTextLayoutStorage& storage);

    /// Returns true, if the two ratios are the same scale (within 1 %)
    static bool isSameRatio(PDFReal first, PDFReal second);

private:
    struct Word;
    struct Match
    {
        Note note;
        qsizetype start = 0;
        qsizetype length = 0;
    };

    /// Parses the scale notes of a line of text with their positions in the text
    static std::vector<Match> parseMatches(const QString& text);

    /// Returns the length of the unit in inches, 0 for an unknown unit
    static PDFReal getUnitInInches(const QByteArray& unit);

    /// Parses a number written as 30, 2.5, 1/8, 1 1/2 or 1-1/2, returns 0 when it is not a number
    static PDFReal parseNumber(const QString& text);

    /// Returns the unit identifier of a unit word (FT, FEET, ', M, METERS...), empty if it is not a unit
    static QByteArray parseUnit(const QString& text);

    /// Finds the graphic scale bars among the words of a page (numbers starting by 0 on one
    /// baseline, positions proportional to the values, a unit or a SCALE label next to them)
    static Notes findScaleBars(const std::vector<Word>& words);
};

}   // namespace pdf

#endif // PDFSHEETSCALE_H
