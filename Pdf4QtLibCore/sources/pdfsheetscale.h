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
#include "pdfocrmodel.h"

#include <QRectF>

#include <optional>

namespace pdf
{
class PDFOCREngine;
class PDFOperationControl;
struct PDFOCRConfiguration;
struct PDFOCRResolvedModelSet;

/// Scales of the sheets read from the drawing text ("Auto Scale"): scale notes
/// like SCALE: 1" = 30'-0", 1/8" = 1'-0", 1 inch = 50 ft., 1:100, and graphic
/// scale bars, whose numbers are a text (0 15 30 60 FEET). The scale proposed
/// for a sheet is the scale of its best note (title block, then a note after a
/// SCALE label, then other notes), a scale bar confirms it. The number of the notes
/// does not decide, so the details do not outvote the plan; scales of the same
/// weight, a scale bar measuring another scale (a reduced print) and a note inside
/// of a sentence are reported and the user chooses. Sheets marked NOT TO SCALE are recognized.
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
        bool isRecognized = false;      ///< The note was read by OCR from a sheet without text
        bool isRatio = false;           ///< The note is written as a ratio (1:20), which is 1" = 20' on some plans drawn in feet
        bool isInSentence = false;      ///< The note has no label and words on both sides (MOUNT AT 1" = 1' OFFSET), it is hardly the scale of the sheet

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
        bool isAmbiguous = false;       ///< Another scale of the sheet is as likely as the proposed one (two plans, a sheet of details)
        bool isContradictedByScaleBar = false;  ///< A scale bar of the sheet measures another scale than the proposed note (a reduced print)
        bool isWeak = false;            ///< The proposed note is a part of a sentence and no scale bar confirms it

        const Note* getProposedNote() const { return proposed ? &notes[*proposed] : nullptr; }

        /// Returns true, if the proposed scale can be used without a decision of the user
        bool isReliable() const { return proposed && !isAmbiguous && !isContradictedByScaleBar && !isWeak; }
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

    /// Areas of the displayed page read by \p recognizeNotes, in fractions of the displayed
    /// page (y goes down): the right strip and the bottom band, where the title block and
    /// the titles of the drawings with their scales are
    static std::vector<QRectF> getRecognizedAreas();

    /// Reads the scale notes of a sheet without text (the letters are drawn as lines, as
    /// in plans printed into PDF by a printer driver, or the sheet is a scan) by OCR. The
    /// page is compiled without the large vector paths (lines of the drawing) and the areas
    /// of \p getRecognizedAreas are rasterized in tiles and recognized horizontally. When the
    /// title block has no scale, its turned text (a title block along the right edge read from
    /// the bottom to the top or from the top to the bottom) is recognized too.
    /// \param document Document
    /// \param pageIndex Page index
    /// \param engine Prepared OCR engine (PDFOCREngine::prepare was called with \p configuration and \p models)
    /// \param configuration Configuration of the recognition (resolution, languages)
    /// \param models Models of the engine
    /// \param operationControl Operation control (cancellation)
    /// \param error Error of the recognition (optional)
    static Notes recognizeNotes(const PDFDocument* document,
                                PDFInteger pageIndex,
                                PDFOCREngine* engine,
                                const PDFOCRConfiguration& configuration,
                                const PDFOCRResolvedModelSet& models,
                                const PDFOperationControl* operationControl,
                                PDFOCRError* error);

    /// Corrects the frequent errors of the recognition of a scale note: the letter O next
    /// to a digit, a quote or a dash is a zero, the letters l and I before a quote are a one
    /// (1" = 4O'-O" is 1" = 40'-0"), a dash between inches and feet is the equal sign only
    /// in a note starting the line or following a SCALE label (MIN. COVER 18" - 24" and
    /// POLE 6" - 8' LONG are not scales). Other characters are not changed, the length stays.
    static QString normalizeRecognizedText(const QString& text);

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

    /// Word recognized by OCR, rectangle in the raster of the displayed page
    struct RecognizedWord
    {
        QString text;
        QRectF rect;
    };
    using RecognizedLine = std::vector<RecognizedWord>;

    /// Joins the recognized lines of one baseline following each other closely (the sparse
    /// text of the engine splits a note into more lines: 1" | = | 40'-0")
    static void joinRecognizedLines(std::vector<RecognizedLine>& lines);

    /// Returns true, if a note at the rectangle (fractions of the displayed page, y goes down)
    /// is in the title block of the sheet
    static bool isInTitleBlock(const QRectF& displayedFraction);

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
