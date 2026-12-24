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



#include "fixturetag.h"

#include "pdftextlayout.h"

#include <QLineF>

#include <limits>
#include <utility>
#include <vector>

namespace pdfplugin
{

bool FixtureTag::isTag(const QString& text)
{
    if (text.isEmpty() || text.size() > MAXIMAL_LENGTH)
    {
        return false;
    }

    bool hasLetter = false;
    for (const QChar character : text)
    {
        if (character.isLetter())
        {
            if (!character.isUpper())
            {
                return false;
            }
            hasLetter = true;
        }
        else if (!character.isDigit() && character != QChar('-') && character != QChar('.') && character != QChar('/'))
        {
            return false;
        }
    }

    // A tag starts by a letter or a digit (-A or .5 is not a tag)
    return hasLetter && text.front().isLetterOrNumber();
}

FixtureTag::Tags FixtureTag::getTags(const pdf::PDFTextLayout& layout)
{
    /// Word being read
    struct Word
    {
        QString text;
        QPointF start;
        QPointF end;
        QPointF direction;
        QPointF up;
        pdf::PDFReal fontSize = 0.0;
        bool finished = false;
    };

    Tags tags;
    auto finishWord = [&tags](Word& word)
    {
        if (!word.finished && word.fontSize > 0.0 && isTag(word.text))
        {
            const QPointF center = (word.start + word.end) * 0.5 + word.up * (0.35 * word.fontSize);
            tags.push_back(Tag{ word.text, center, word.fontSize, (word.end - word.start) * 0.5 });
        }
        word.finished = true;
    };

    for (const pdf::PDFTextBlock& block : layout.getTextBlocks())
    {
        for (const pdf::PDFTextLine& line : block.getLines())
        {
            // Characters of a line can belong to more words placed over each other
            std::vector<Word> words;

            for (const pdf::TextCharacter& character : line.getCharacters())
            {
                if (character.fontSize <= 0.0)
                {
                    continue;
                }

                Word* currentWord = nullptr;
                for (Word& word : words)
                {
                    if (word.finished || std::abs(word.fontSize - character.fontSize) > 0.05 * word.fontSize)
                    {
                        continue;
                    }

                    // Gap along the baseline and the shift across it from the end of the word
                    const QPointF difference = character.position - word.end;
                    const pdf::PDFReal gap = difference.x() * word.direction.x() + difference.y() * word.direction.y();
                    const pdf::PDFReal shift = difference.x() * word.up.x() + difference.y() * word.up.y();
                    if (std::abs(shift) > 0.2 * word.fontSize || gap < -0.3 * word.fontSize)
                    {
                        continue;
                    }

                    if (gap > WORD_GAP * word.fontSize || character.character.isSpace())
                    {
                        finishWord(word);
                        continue;
                    }

                    currentWord = &word;
                    break;
                }

                if (character.character.isSpace())
                {
                    continue;
                }

                if (!currentWord)
                {
                    Word word;
                    word.start = character.position;
                    word.direction = QLineF::fromPolar(1.0, character.angle).p2();
                    word.up = QPointF(-word.direction.y(), word.direction.x());
                    word.fontSize = character.fontSize;
                    words.push_back(word);
                    currentWord = &words.back();
                }

                currentWord->text += character.character;
                currentWord->end = QLineF::fromPolar(qMax(character.advance, 0.0), character.angle).translated(character.position).p2();
            }

            for (Word& word : words)
            {
                finishWord(word);
            }
        }
    }

    return tags;
}

QString FixtureTag::findTag(const Tags& tags, const QPointF& center, pdf::PDFReal radius)
{
    // Texts near the symbol and the nearest distance of a text from the symbol
    std::vector<std::pair<const Tag*, pdf::PDFReal>> nearTags;
    pdf::PDFReal minimalDistance = std::numeric_limits<pdf::PDFReal>::infinity();
    for (const Tag& tag : tags)
    {
        const pdf::PDFReal distance = getDistance(tag, center);
        if (distance <= radius + MAXIMAL_DISTANCE * tag.fontSize)
        {
            nearTags.emplace_back(&tag, distance);
            minimalDistance = std::min(minimalDistance, distance);
        }
    }

    // Of the texts about as near as the nearest one, the text centered nearer is the tag
    const Tag* nearestTag = nullptr;
    pdf::PDFReal nearestDistance = 0.0;
    for (const auto& [tag, distance] : nearTags)
    {
        const pdf::PDFReal centerDistance = QLineF(tag->center, center).length();
        if (distance <= minimalDistance + SAME_DISTANCE * tag->fontSize && (!nearestTag || centerDistance < nearestDistance))
        {
            nearestTag = tag;
            nearestDistance = centerDistance;
        }
    }
    return nearestTag ? nearestTag->text : QString();
}

pdf::PDFReal FixtureTag::getDistance(const Tag& tag, const QPointF& point)
{
    const pdf::PDFReal halfLength = std::hypot(tag.halfLength.x(), tag.halfLength.y());
    const QPointF direction = halfLength > 0.0 ? tag.halfLength / halfLength : QPointF(1.0, 0.0);
    const QPointF difference = point - tag.center;
    const pdf::PDFReal along = std::abs(difference.x() * direction.x() + difference.y() * direction.y());
    const pdf::PDFReal across = std::abs(difference.y() * direction.x() - difference.x() * direction.y());

    // Capitals and digits of the tag are about 0.7 of the font size high
    const pdf::PDFReal outsideAlong = std::max(along - halfLength, 0.0);
    const pdf::PDFReal outsideAcross = std::max(across - 0.35 * tag.fontSize, 0.0);
    return std::hypot(outsideAlong, outsideAcross);
}

bool FixtureTag::isSameTag(const QString& tag1, const QString& tag2)
{
    return tag1.compare(tag2, Qt::CaseInsensitive) == 0;
}

}   // namespace pdfplugin
