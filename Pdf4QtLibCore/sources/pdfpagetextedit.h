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


#ifndef PDFPAGETEXTEDIT_H
#define PDFPAGETEXTEDIT_H

#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"

#include <QColor>
#include <QPolygonF>

#include <memory>
#include <vector>

namespace pdf
{

class PDFCMS;
class PDFFontCache;
class PDFICCProfileCache;
class PDFOptionalContentActivity;

/// Line of text of a page, which can be edited in place. A line is a sequence
/// of the text showing operators of a single text object (BT ... ET), which use
/// the same font, size, color and rendering mode and whose characters follow each
/// other on the same baseline (words placed by separate operators are joined).
struct PDF4QTLIBCORESHARED_EXPORT PDFPageTextLine
{
    /// Text of the line. Words placed by separate operators are separated
    /// by a space, characters without the unicode value are U+FFFD.
    QString text;

    /// Bounding quadrilateral of the line in the page space: bottom left, bottom right,
    /// top right and top left corner in the reading direction (from the descent to
    /// the ascent of the font)
    QPolygonF boundingPolygon;

    /// Start and end of the baseline in the page space
    QPointF baselineStart;
    QPointF baselineEnd;

    /// Height of the font in the page space (font size multiplied by the scale of the
    /// text matrix and of the transformation matrix)
    PDFReal fontHeight = 0.0;

    /// Angle of the baseline in degrees (counterclockwise, 0 for the horizontal text)
    PDFReal angle = 0.0;

    /// PostScript name of the font (without the subset prefix)
    QString fontName;

    bool isBold = false;
    bool isItalic = false;
    bool isSerif = false;
    bool isFixedPitch = false;

    /// Fill color of the text
    QColor color = Qt::black;

    /// Can the line be changed? A line can't be changed, if the content stream
    /// can't be read reliably (for example, it contains a damaged token), if it
    /// is a part of a pattern or of a glyph of a Type 3 font, or if it is invisible
    /// (text of the AutoCAD SHX fonts drawn by lines, text layers of the scans).
    bool isEditable = false;

    /// Reason, why the line can't be changed (empty for an editable line)
    QString notEditableReason;
};

/// Edits existing text of a page in place: the text showing operators of a line
/// are replaced in the content stream, in which the line is written, everything else
/// in the page stays as it was (byte by byte). The new text keeps the font, its size,
/// color, character and word spacing, horizontal scaling and the start of the baseline.
/// When the font can't write some of the characters (a subset of the font embedded
/// in the file doesn't contain them, or the encoding of the font has no code for
/// them), the whole line is written by another font: the same font installed in the
/// system (for example Calibri or Arial), embedded as a subset of the characters of
/// the line; otherwise a standard font (Helvetica, Times or Courier, regular or bold,
/// chosen by the original font), which is not embedded; and for characters outside
/// of the standard encoding a font of the application (Liberation Sans, Serif or Mono),
/// embedded as a subset.
///
/// Text written by a form XObject is changed in a copy of the form, which is used
/// only by the page (other pages using the same form are not changed).
class PDF4QTLIBCORESHARED_EXPORT PDFPageTextEditor
{
public:
    /// Analyzes the text of the page
    /// \param document Document
    /// \param pageIndex Index of the page
    /// \param fontCache Font cache of the document (if nullptr, own cache is created)
    /// \param iccProfileCache Cache of the ICC profiles of the document (can be nullptr)
    /// \param cms Color management system (if nullptr, generic one is used)
    /// \param optionalContentActivity Activity of the optional content (if nullptr,
    ///        the default configuration of the document is used)
    explicit PDFPageTextEditor(const PDFDocument* document,
                               PDFInteger pageIndex,
                               const PDFFontCache* fontCache = nullptr,
                               const PDFICCProfileCache* iccProfileCache = nullptr,
                               const PDFCMS* cms = nullptr,
                               const PDFOptionalContentActivity* optionalContentActivity = nullptr);
    ~PDFPageTextEditor();

    PDFPageTextEditor(const PDFPageTextEditor&) = delete;
    PDFPageTextEditor& operator=(const PDFPageTextEditor&) = delete;

    enum class Alignment
    {
        Left,       ///< Start of the baseline stays at its place
        Center,     ///< Center of the line stays at its place
        Right       ///< End of the baseline stays at its place
    };

    /// Block of lines of text, which wrap onto the next line (a paragraph of a spec
    /// sheet or of a note). Lines are joined into a paragraph, when they are written
    /// in the same content stream by the same font, size and color, follow each other
    /// with the same line spacing, are aligned to the left, to the center or to the
    /// right, and the first word of each next line wouldn't fit onto the previous line.
    /// Every line is in exactly one paragraph, most paragraphs have a single line.
    struct Paragraph
    {
        /// Lines of the paragraph from the top to the bottom
        std::vector<size_t> lineIndices;

        /// Text of the lines joined by spaces (a line ending with a hyphen
        /// is joined without a space)
        QString text;

        /// Bounding quadrilateral of the paragraph in the page space (the same order
        /// of the corners as PDFPageTextLine::boundingPolygon)
        QPolygonF boundingPolygon;

        /// Distance of the baselines in the page space (0 for a single line)
        PDFReal lineSpacing = 0.0;

        /// Width of the paragraph in the page space (the longest line)
        PDFReal width = 0.0;

        /// Alignment of the lines detected from their positions
        Alignment alignment = Alignment::Left;

        /// Can the paragraph be reflowed? (all lines are editable and the text
        /// state of the first line allows to write more lines in its place)
        bool isEditable = false;
        QString notEditableReason;
    };

    /// Change of a single line
    struct Edit
    {
        size_t lineIndex = 0;
        QString text;
        Alignment alignment = Alignment::Left;
    };

    struct Result
    {
        bool success = false;

        /// Document with the changed text (null, if the text was not changed)
        PDFDocumentPointer document;
        PDFModifiedDocument::ModificationFlags flags = PDFModifiedDocument::None;

        /// Error message (if not successful)
        QString errorMessage;

        /// Lines written by a standard font, because the font of the page
        /// can't write some of the characters
        std::vector<size_t> fallbackLines;

        /// Name of the font used for the last of the fallback lines: a standard font
        /// (Helvetica, Times, Courier), or the family of the font of the system embedded
        /// as a subset (the font of the system matching the font of the text, or a font
        /// of the application for the characters outside of the standard encoding)
        QString fallbackFontName;

        /// Characters, which caused the fallback
        QString missingCharacters;
    };

    /// Returns index of the page
    PDFInteger getPageIndex() const;

    /// Returns all lines of the page in the order of the content stream
    const std::vector<PDFPageTextLine>& getLines() const;

    /// Returns index of the line under the point (or -1, if no line is there). If more lines
    /// are under the point, the smallest one is returned (a small text over a large one).
    /// \param point Point in the page space
    /// \param tolerance Tolerance in the page space (the line rectangles are enlarged by it)
    PDFInteger findLine(QPointF point, PDFReal tolerance = 0.0) const;

    /// Replaces text of a single line
    /// \param lineIndex Index of the line
    /// \param text New text (empty text removes the line)
    /// \param alignment Which point of the line stays at its place
    Result replaceLineText(size_t lineIndex, const QString& text, Alignment alignment = Alignment::Left) const;

    /// Returns all paragraphs of the page in the order of the content stream
    const std::vector<Paragraph>& getParagraphs() const;

    /// Returns index of the paragraph containing the line (or -1 for an invalid line)
    PDFInteger getParagraphOfLine(size_t lineIndex) const;

    /// Replaces text of the paragraph. The text is wrapped into lines, which fit into
    /// the width of the paragraph, and the lines are placed from the baseline of the first
    /// line downwards with the line spacing of the paragraph (a longer text makes the
    /// paragraph longer, a shorter one shorter). New line characters in the text start
    /// a new line. Font, size, color and character spacing of the first line are used
    /// for all lines; when the font can't write some of the characters, the whole paragraph
    /// is written by a standard font (see the class description).
    /// \param paragraphIndex Index of the paragraph
    /// \param text New text (empty text removes the paragraph)
    /// \param alignment Alignment of the lines in the width of the paragraph
    /// \param width Width of the paragraph in the page space (0 keeps the width)
    Result replaceParagraphText(size_t paragraphIndex, const QString& text, Alignment alignment, PDFReal width = 0.0) const;

    /// Replaces text of more lines at once (each line can be changed only once)
    Result replaceText(const std::vector<Edit>& edits) const;

    /// Replaces each occurrence of the text in all lines of the given pages. Occurrences,
    /// which span over more lines (for example a phrase broken onto the next line, or
    /// written by more fonts), are not found.
    /// \param document Document
    /// \param pageIndices Pages (all pages, if empty)
    /// \param findText Text to find
    /// \param replaceText Replacement
    /// \param caseSensitivity Case sensitivity of the search
    /// \param wholeWords Find whole words only
    /// \param[out] replacedCount Number of replaced occurrences
    /// \param[out] fallbackCount Number of lines written by a standard font
    static Result replaceAll(const PDFDocument* document,
                             std::vector<PDFInteger> pageIndices,
                             const QString& findText,
                             const QString& replaceText,
                             Qt::CaseSensitivity caseSensitivity,
                             bool wholeWords,
                             PDFInteger* replacedCount,
                             PDFInteger* fallbackCount);

    /// New text added into the page content
    struct TextBox
    {
        /// Text (new line characters start a new line)
        QString text;

        /// Top left corner of the box in the page space (the text is upright
        /// in the displayed page, also on rotated pages)
        QPointF position;

        /// Width of the box in the points of the displayed page, lines longer
        /// than the width are wrapped (0 - lines are not wrapped)
        PDFReal width = 0.0;

        /// Family of the font of the system (empty - the font of the application
        /// metric compatible with Arial). The font is embedded as a subset of the
        /// characters of the text; when it can't be embedded, the font of the
        /// application is used.
        QString fontFamily;
        PDFReal fontSize = 12.0;
        bool bold = false;
        bool italic = false;
        QColor color = Qt::black;
        Alignment alignment = Alignment::Left;

        /// Distance of the baselines as a multiple of the font size
        PDFReal lineSpacing = 1.2;
    };

    /// Adds a new text into the page content. The text is written by a font of the system
    /// embedded as a subset into a content stream appended to the page (the existing content
    /// is enclosed between q / Q), so it is a real text of the page - it can be searched,
    /// selected and changed later by the editor. \p Result::fallbackFontName holds the family
    /// of the embedded font.
    static Result addTextBox(const PDFDocument* document, PDFInteger pageIndex, const TextBox& textBox);

    /// Replaces occurrences of the text in a single string (the same matching as replaceAll)
    /// \returns Number of replaced occurrences
    static PDFInteger replaceInString(QString& text,
                                      const QString& findText,
                                      const QString& replaceText,
                                      Qt::CaseSensitivity caseSensitivity,
                                      bool wholeWords);

private:
    class Implementation;
    std::unique_ptr<Implementation> m_impl;
};

}   // namespace pdf

#endif // PDFPAGETEXTEDIT_H
