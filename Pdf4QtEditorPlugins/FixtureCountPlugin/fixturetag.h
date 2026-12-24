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



#ifndef FIXTURETAG_H
#define FIXTURETAG_H

#include "pdfglobal.h"

#include <QPointF>
#include <QString>

#include <vector>

namespace pdf
{
class PDFTextLayout;
}

namespace pdfplugin
{

/// Tag of a fixture symbol: the short text placed next to each symbol of a
/// lighting plan, which gives the fixture type (A, B2, S3, SA-1...). Fixture
/// types are often drawn by the same symbol (a dot, a pole head) and only the
/// tag tells them apart, so Find Similar keeps only the symbols with the tag
/// of the sample.
class FixtureTag
{
public:
    FixtureTag() = delete;

    /// Tag found next to a symbol
    struct Tag
    {
        QString text;

        /// Center of the text in the page coordinate system
        QPointF center;

        pdf::PDFReal fontSize = 0.0;

        /// Half of the text along its baseline (vector from the center to the end of the text)
        QPointF halfLength;
    };

    using Tags = std::vector<Tag>;

    /// Maximal distance of the text of the tag from the edge of the symbol
    /// (relative to the font size of the tag)
    static constexpr pdf::PDFReal MAXIMAL_DISTANCE = 1.2;

    /// Difference of the distances of two texts from the symbol, by which they are
    /// about equally near (relative to the font size of the tag)
    static constexpr pdf::PDFReal SAME_DISTANCE = 0.5;

    /// Maximal length of a tag
    static constexpr int MAXIMAL_LENGTH = 8;

    /// Returns true, if the text can be a tag: a short word of capital letters,
    /// digits and the separators - . /, with at least one letter. Numbers
    /// (light levels, heights) and ordinary words are not tags.
    static bool isTag(const QString& text);

    /// Gap between the characters (relative to the font size), which ends a word
    static constexpr pdf::PDFReal WORD_GAP = 0.3;

    /// Returns all words of the page, which can be tags. Words are made of the
    /// characters of the same font size on the same baseline, so a tag placed
    /// over the light levels of the calculation grid (another font) is read
    /// alone, although the text layout puts it on one line with them.
    /// \param layout Text layout of the page (page coordinate system)
    static Tags getTags(const pdf::PDFTextLayout& layout);

    /// Returns the distance of the point from the text of the tag (zero inside of the text)
    static pdf::PDFReal getDistance(const Tag& tag, const QPointF& point);

    /// Returns the tag of the symbol: the nearest tag, whose text is at most
    /// \ref MAXIMAL_DISTANCE times its font size from the edge of the symbol.
    /// The distance is measured to the text, not to its center, so a long tag
    /// (SL2BHS) starting next to the symbol is not lost. Of the texts nearly as
    /// near as the nearest one (\ref SAME_DISTANCE), the text with the nearer
    /// center wins, so a long text passing the symbol (the name of a road) does
    /// not win over the short tag written next to it.
    /// Returns an empty string, if the symbol has no tag.
    /// \param tags Tags of the page
    /// \param center Center of the symbol in the page coordinate system
    /// \param radius Radius of the symbol
    static QString findTag(const Tags& tags, const QPointF& center, pdf::PDFReal radius);

    /// Returns true, if the tags are the same (letter case is ignored)
    static bool isSameTag(const QString& tag1, const QString& tag2);
};

}   // namespace pdfplugin

#endif // FIXTURETAG_H
