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

#include "pdfsheetscale.h"
#include "pdfexecutionpolicy.h"
#include "pdfrenderer.h"

#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <numeric>

#include "pdfdbgheap.h"

namespace pdf
{

/// Word of a line of the page text
struct PDFSheetScale::Word
{
    QString text;
    QRectF rectangle;           ///< Rectangle in the page space
    QRectF displayedRectangle;  ///< Rectangle on the displayed page (points, y goes down)
    PDFReal fontSize = 0.0;
    bool isHorizontal = false;  ///< Text runs from the left to the right on the displayed page
};

PDFReal PDFSheetScale::Note::getRatio() const
{
    if (!isValid())
    {
        return 0.0;
    }

    const PDFReal paper = paperValue * getUnitInInches(paperUnit);
    const PDFReal real = realValue * getUnitInInches(realUnit);
    return (paper > 0.0) ? real / paper : 0.0;
}

bool PDFSheetScale::isSameRatio(PDFReal first, PDFReal second)
{
    return first > 0.0 && second > 0.0 && qAbs(first - second) <= 0.01 * qMax(first, second);
}

PDFReal PDFSheetScale::getUnitInInches(const QByteArray& unit)
{
    if (unit == "in")
    {
        return 1.0;
    }
    if (unit == "ft")
    {
        return 12.0;
    }
    if (unit == "mm")
    {
        return 1.0 / 25.4;
    }
    if (unit == "cm")
    {
        return 1.0 / 2.54;
    }
    if (unit == "m")
    {
        return 1000.0 / 25.4;
    }
    return 0.0;
}

PDFReal PDFSheetScale::parseNumber(const QString& text)
{
    static const QRegularExpression expression(QStringLiteral("^\\s*(?:(\\d*\\.?\\d+)(?:[\\s-]+(\\d+)/(\\d+))?|(\\d+)/(\\d+))\\s*$"));
    const QRegularExpressionMatch match = expression.match(text);
    if (!match.hasMatch())
    {
        return 0.0;
    }

    if (match.hasCaptured(4))
    {
        const PDFReal denominator = match.captured(5).toDouble();
        return denominator > 0.0 ? match.captured(4).toDouble() / denominator : 0.0;
    }

    PDFReal value = match.captured(1).toDouble();
    if (match.hasCaptured(2))
    {
        const PDFReal denominator = match.captured(3).toDouble();
        if (denominator <= 0.0)
        {
            return 0.0;
        }
        value += match.captured(2).toDouble() / denominator;
    }
    return value;
}

QByteArray PDFSheetScale::parseUnit(const QString& text)
{
    const QString unit = text.trimmed().toUpper().remove(QChar('.'));
    if (unit == "'" || unit == "FT" || unit == "FEET" || unit == "FOOT")
    {
        return "ft";
    }
    if (unit == "\"" || unit == "IN" || unit == "INCH" || unit == "INCHES")
    {
        return "in";
    }
    if (unit == "MM")
    {
        return "mm";
    }
    if (unit == "CM")
    {
        return "cm";
    }
    if (unit == "M" || unit == "METER" || unit == "METERS" || unit == "METRE" || unit == "METRES")
    {
        return "m";
    }
    return QByteArray();
}

PDFSheetScale::Notes PDFSheetScale::parseText(const QString& text)
{
    Notes notes;
    for (Match& match : parseMatches(text))
    {
        notes.push_back(std::move(match.note));
    }
    return notes;
}

std::vector<PDFSheetScale::Match> PDFSheetScale::parseMatches(const QString& originalText)
{
    std::vector<Match> matches;

    // Typographic quotes and primes are the marks of feet and inches. The replacements
    // keep the length of the text, so the positions of the matches stay valid.
    QString text = originalText;
    for (QChar& character : text)
    {
        switch (character.unicode())
        {
            case 0x2018:
            case 0x2019:
            case 0x2032:
            case 0x00B4:
                character = QChar('\'');
                break;

            case 0x201C:
            case 0x201D:
            case 0x2033:
                character = QChar('"');
                break;

            default:
                break;
        }
    }
    text.replace(QStringLiteral("''"), QStringLiteral("\" "));

    const QString number = QStringLiteral("(\\d*\\.?\\d+(?:(?:\\s+|\\s*-\\s*)\\d+/\\d+)?|\\d+/\\d+)");
    const QString inch = QStringLiteral("(?:\"|\\s*IN(?:CH(?:ES)?)?\\b\\.?)");
    const QString foot = QStringLiteral("(?:'|\\s*F(?:EE|OO)?T\\b\\.?)");
    const QString metric = QStringLiteral("\\s*(MM|CM|M|METERS?|METRES?)\\b");

    // 1" = 30'-0", 1/8" = 1'-0", 1 inch = 50 ft., 3" = 1'
    static const QRegularExpression imperialExpression(number + inch + QStringLiteral("\\s*=\\s*") + number + QStringLiteral("(?:(") + foot +
                                                       QStringLiteral(")(?:\\s*-\\s*") + number + QStringLiteral("\\s*\"?|\\s+") + number + QStringLiteral("\\s*\")?|") + inch + QStringLiteral(")"),
                                                       QRegularExpression::CaseInsensitiveOption);
    // 1 cm = 5 m, 1 mm = 0.5 m
    static const QRegularExpression metricExpression(number + metric + QStringLiteral("\\s*=\\s*") + number + metric, QRegularExpression::CaseInsensitiveOption);
    // 1:100, 1 : 2500
    static const QRegularExpression ratioExpression(QStringLiteral("(?<![\\d.:])1\\s*:\\s*(\\d+(?:[.,]\\d+)?)(?![\\d:])"));
    static const QRegularExpression notToScaleExpression(QStringLiteral("\\bN\\.?\\s?T\\.?\\s?S\\b\\.?|\\bNOT\\s+TO\\s+SCALE\\b|\\bNO\\s+SCALE\\b"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression labelExpression(QStringLiteral("\\bSCALE\\b\\s*[:=-]?\\s*"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression verticalExpression(QStringLiteral("\\bVERT(?:\\.|ICAL)?\\s*$"), QRegularExpression::CaseInsensitiveOption);

    // Ends of the SCALE labels: a note starting right after a label is labeled
    std::vector<std::pair<qsizetype, qsizetype>> labels;
    for (auto iterator = labelExpression.globalMatch(text); iterator.hasNext();)
    {
        const QRegularExpressionMatch match = iterator.next();
        labels.emplace_back(match.capturedStart(), match.capturedEnd());
    }

    auto addMatch = [&](Note note, qsizetype start, qsizetype length)
    {
        for (const Match& existing : matches)
        {
            if (start < existing.start + existing.length && existing.start < start + length)
            {
                return;
            }
        }

        for (const auto& label : labels)
        {
            if (start >= label.second && start <= label.second + 2)
            {
                note.isLabeled = true;
                note.isVertical = verticalExpression.match(text.left(label.first).trimmed()).hasMatch();
            }
        }

        note.text = originalText.mid(start, length).simplified();
        Match match;
        match.note = std::move(note);
        match.start = start;
        match.length = length;
        matches.push_back(std::move(match));
    };

    for (auto iterator = imperialExpression.globalMatch(text); iterator.hasNext();)
    {
        const QRegularExpressionMatch match = iterator.next();

        Note note;
        note.paperValue = parseNumber(match.captured(1));
        note.paperUnit = "in";

        const PDFReal realValue = parseNumber(match.captured(2));
        if (match.hasCaptured(3))
        {
            // Feet and inches (30'-0", 1'-6", 20 FT)
            const QString inches = match.hasCaptured(4) ? match.captured(4) : match.captured(5);
            note.realUnit = "ft";
            note.realValue = realValue + (inches.isEmpty() ? 0.0 : parseNumber(inches) / 12.0);
        }
        else
        {
            note.realUnit = "in";
            note.realValue = realValue;
        }

        if (note.isValid())
        {
            addMatch(std::move(note), match.capturedStart(), match.capturedLength());
        }
    }

    for (auto iterator = metricExpression.globalMatch(text); iterator.hasNext();)
    {
        const QRegularExpressionMatch match = iterator.next();

        Note note;
        note.paperValue = parseNumber(match.captured(1));
        note.paperUnit = parseUnit(match.captured(2));
        note.realValue = parseNumber(match.captured(3));
        note.realUnit = parseUnit(match.captured(4));
        if (note.isValid())
        {
            addMatch(std::move(note), match.capturedStart(), match.capturedLength());
        }
    }

    for (auto iterator = ratioExpression.globalMatch(text); iterator.hasNext();)
    {
        const QRegularExpressionMatch match = iterator.next();

        // A ratio is a scale only after a SCALE label (1:30 is a time otherwise)
        const bool isLabeled = std::any_of(labels.cbegin(), labels.cend(), [&match](const auto& label) { return match.capturedStart() >= label.second && match.capturedStart() <= label.second + 2; });
        const PDFReal ratio = QString(match.captured(1)).replace(QChar(','), QChar('.')).toDouble();
        if (!isLabeled || ratio < 1.0)
        {
            continue;
        }

        Note note;
        note.paperValue = 1.0;
        note.paperUnit = "mm";
        note.realValue = ratio;
        note.realUnit = "mm";
        if (ratio >= 1000.0)
        {
            note.realValue = ratio / 1000.0;
            note.realUnit = "m";
        }
        addMatch(std::move(note), match.capturedStart(), match.capturedLength());
    }

    for (auto iterator = notToScaleExpression.globalMatch(text); iterator.hasNext();)
    {
        const QRegularExpressionMatch match = iterator.next();

        // NOT TO SCALE in a sentence of a note (an aerial image not to scale) is not a mark of the sheet
        const bool isLabeled = std::any_of(labels.cbegin(), labels.cend(), [&match](const auto& label) { return match.capturedStart() >= label.second && match.capturedStart() <= label.second + 2; });
        if (!isLabeled && text.simplified().size() > match.capturedLength() + 2)
        {
            continue;
        }

        Note note;
        note.kind = Kind::NotToScale;
        addMatch(std::move(note), match.capturedStart(), match.capturedLength());
    }

    std::sort(matches.begin(), matches.end(), [](const Match& l, const Match& r) { return l.start < r.start; });
    return matches;
}

PDFSheetScale::Notes PDFSheetScale::findNotes(const PDFPage* page, const PDFTextLayout& layout)
{
    Notes notes;
    if (!page)
    {
        return notes;
    }

    const QRectF displayedRectangle = page->getRotatedMediaBox();
    if (displayedRectangle.isEmpty())
    {
        return notes;
    }

    const QTransform matrix = PDFRenderer::createPagePointToDevicePointMatrix(page, QRectF(QPointF(0, 0), displayedRectangle.size()));
    std::vector<Word> words;

    for (const PDFTextBlock& block : layout.getTextBlocks())
    {
        for (const PDFTextLine& line : block.getLines())
        {
            const TextCharacters& characters = line.getCharacters();
            if (characters.empty())
            {
                continue;
            }

            // Text of the line, spaces are guessed from the gaps (as in the text flow);
            // each character of the text knows its character of the line (-1 for a guessed space)
            QString text;
            std::vector<int> indices;
            for (size_t i = 0; i < characters.size(); ++i)
            {
                const TextCharacter& character = characters[i];
                if (i > 0 && !character.character.isSpace())
                {
                    const TextCharacter& previous = characters[i - 1];
                    if (!previous.character.isSpace() && QLineF(previous.position, character.position).length() > previous.advance * 1.2)
                    {
                        text += QChar(' ');
                        indices.push_back(-1);
                    }
                }
                text += character.character;
                indices.push_back(int(i));
            }

            auto getRectangle = [&](qsizetype start, qsizetype length, PDFReal* fontSize)
            {
                QRectF rectangle;
                for (qsizetype i = start; i < start + length && i < qsizetype(indices.size()); ++i)
                {
                    if (indices[i] >= 0)
                    {
                        const TextCharacter& character = characters[indices[i]];
                        rectangle = rectangle.united(character.boundingBox.boundingRect());
                        if (fontSize)
                        {
                            *fontSize = qMax(*fontSize, character.fontSize);
                        }
                    }
                }
                return rectangle;
            };

            // Direction of the line on the displayed page
            QPointF direction(1.0, 0.0);
            if (characters.size() > 1)
            {
                const QPointF delta = matrix.map(characters.back().position) - matrix.map(characters.front().position);
                const PDFReal length = std::hypot(delta.x(), delta.y());
                if (length > 0.0)
                {
                    direction = delta / length;
                }
            }
            else
            {
                // Angle of the character as QLineF::angle of its baseline in the page space
                QLineF baseline = QLineF::fromPolar(1.0, characters.front().angle);
                baseline.translate(characters.front().position);
                baseline = matrix.map(baseline);
                direction = QPointF(baseline.dx(), baseline.dy()) / qMax(baseline.length(), 1e-9);
            }
            const bool isHorizontal = direction.x() > 0.95;

            for (Match& match : parseMatches(text))
            {
                Note note = std::move(match.note);
                note.rectangle = getRectangle(match.start, match.length, nullptr);

                const QRectF displayed = matrix.mapRect(note.rectangle);
                const QPointF center(displayed.center().x() / displayedRectangle.width(), displayed.center().y() / displayedRectangle.height());
                const PDFReal right = displayed.right() / displayedRectangle.width();
                note.isInTitleBlock = right > 0.82 || (center.x() > 0.5 && center.y() > 0.8);
                notes.push_back(std::move(note));
            }

            // Words for the scale bars
            static const QRegularExpression wordExpression(QStringLiteral("\\S+"));
            for (auto iterator = wordExpression.globalMatch(text); iterator.hasNext();)
            {
                const QRegularExpressionMatch match = iterator.next();
                Word word;
                word.text = match.captured(0);
                word.rectangle = getRectangle(match.capturedStart(), match.capturedLength(), &word.fontSize);
                word.displayedRectangle = matrix.mapRect(word.rectangle);
                word.isHorizontal = isHorizontal;
                words.push_back(std::move(word));
            }
        }
    }

    Notes scaleBars = findScaleBars(words);
    notes.insert(notes.end(), std::make_move_iterator(scaleBars.begin()), std::make_move_iterator(scaleBars.end()));
    return notes;
}

PDFSheetScale::Notes PDFSheetScale::findScaleBars(const std::vector<Word>& words)
{
    Notes notes;

    static const QRegularExpression integerExpression(QStringLiteral("^\\d{1,5}$"));
    std::vector<const Word*> numbers;
    for (const Word& word : words)
    {
        if (word.isHorizontal && word.fontSize > 0.0 && integerExpression.match(word.text).hasMatch())
        {
            numbers.push_back(&word);
        }
    }

    std::sort(numbers.begin(), numbers.end(), [](const Word* l, const Word* r) { return l->displayedRectangle.center().x() < r->displayedRectangle.center().x(); });

    for (const Word* zero : numbers)
    {
        if (zero->text != QLatin1String("0"))
        {
            continue;
        }

        const QPointF origin = zero->displayedRectangle.center();
        const PDFReal fontSize = zero->fontSize;

        // Numbers of the bar on the same baseline and of the same size, increasing to the right
        std::vector<const Word*> bar = { zero };
        PDFReal lastValue = 0.0;
        PDFReal lastX = origin.x();
        for (const Word* word : numbers)
        {
            const QPointF center = word->displayedRectangle.center();
            if (center.x() <= lastX + fontSize * 0.5 || qAbs(center.y() - origin.y()) > fontSize * 0.4 || qAbs(word->fontSize - fontSize) > fontSize * 0.15)
            {
                continue;
            }

            if (center.x() - lastX > fontSize * 25.0)
            {
                break;
            }

            const PDFReal value = word->text.toDouble();
            if (value <= lastValue)
            {
                break;
            }

            bar.push_back(word);
            lastValue = value;
            lastX = center.x();
        }

        if (bar.size() < 3)
        {
            continue;
        }

        // Values proportional to the distances from the zero
        PDFReal sumVD = 0.0;
        PDFReal sumDD = 0.0;
        for (const Word* word : bar)
        {
            const PDFReal distance = word->displayedRectangle.center().x() - origin.x();
            sumVD += word->text.toDouble() * distance;
            sumDD += distance * distance;
        }

        if (sumDD <= 0.0)
        {
            continue;
        }

        const PDFReal unitsPerPoint = sumVD / sumDD;
        bool isLinear = unitsPerPoint > 0.0;
        for (const Word* word : bar)
        {
            const PDFReal distance = word->displayedRectangle.center().x() - origin.x();
            isLinear = isLinear && qAbs(word->text.toDouble() - unitsPerPoint * distance) <= 0.03 * lastValue;
        }

        if (!isLinear)
        {
            continue;
        }

        // Unit (FEET, METERS) or a SCALE label near the bar
        QRectF barRectangle;
        QRectF barPageRectangle;
        QStringList texts;
        for (const Word* word : bar)
        {
            barRectangle = barRectangle.united(word->displayedRectangle);
            barPageRectangle = barPageRectangle.united(word->rectangle);
            texts << word->text;
        }

        const QRectF neighbourhood = barRectangle.adjusted(-fontSize * 10.0, -fontSize * 5.0, fontSize * 10.0, fontSize * 5.0);
        QByteArray unit;
        bool hasLabel = false;
        QString unitText;
        for (const Word& word : words)
        {
            if (!neighbourhood.intersects(word.displayedRectangle))
            {
                continue;
            }

            QString text = word.text.toUpper();
            text.remove(QChar('(')).remove(QChar(')'));
            const QByteArray wordUnit = parseUnit(text);
            if (wordUnit == "ft" || wordUnit == "m")
            {
                if (unit.isEmpty() && text != "'" && text != "M")
                {
                    unit = wordUnit;
                    unitText = word.text;
                }
            }
            hasLabel = hasLabel || text.startsWith(QLatin1String("SCALE"));
        }

        if (unit.isEmpty())
        {
            if (!hasLabel)
            {
                continue;
            }

            // Graphic scale of an American plan without the unit
            unit = "ft";
        }

        Note note;
        note.kind = Kind::ScaleBar;
        note.text = texts.join(QChar(' '));
        if (!unitText.isEmpty())
        {
            note.text += QChar(' ') + unitText;
        }
        note.rectangle = barPageRectangle;
        note.isInTitleBlock = false;

        // Real length of one inch of the paper, rounded to two significant digits,
        // when it is close to them (the centers of the numbers are not exact)
        auto roundValue = [](PDFReal value)
        {
            const PDFReal magnitude = std::pow(10.0, std::floor(std::log10(value)) - 1.0);
            const PDFReal rounded = std::round(value / magnitude) * magnitude;
            return qAbs(rounded - value) <= 0.03 * value ? rounded : value;
        };

        if (unit == "ft")
        {
            note.paperValue = 1.0;
            note.paperUnit = "in";
            note.realValue = roundValue(unitsPerPoint * 72.0);
            note.realUnit = "ft";
        }
        else
        {
            note.paperValue = 1.0;
            note.paperUnit = "mm";
            note.realValue = roundValue(unitsPerPoint * 72.0 / 25.4);
            note.realUnit = "m";
        }

        notes.push_back(std::move(note));
    }

    return notes;
}

PDFSheetScale::SheetScale PDFSheetScale::proposeScale(Notes notes)
{
    SheetScale result;
    result.notes = std::move(notes);

    struct Group
    {
        PDFReal ratio = 0.0;
        int score = 0;
        std::optional<size_t> best;
        int bestScore = -1;
        bool hasScaleBar = false;
    };
    std::vector<Group> groups;

    bool hasNotToScale = false;
    for (size_t i = 0; i < result.notes.size(); ++i)
    {
        const Note& note = result.notes[i];
        if (note.kind == Kind::NotToScale)
        {
            hasNotToScale = true;
            continue;
        }

        if (!note.isValid() || note.isVertical)
        {
            continue;
        }

        const PDFReal ratio = note.getRatio();
        auto it = std::find_if(groups.begin(), groups.end(), [ratio](const Group& group) { return isSameRatio(group.ratio, ratio); });
        if (it == groups.end())
        {
            Group group;
            group.ratio = ratio;
            groups.push_back(group);
            it = std::prev(groups.end());
        }

        // The note of the title block is the scale of the sheet (it wins over the notes of the
        // details), then the notes after a label,
        // a scale bar confirms a scale written by a text
        const int score = (note.kind == Kind::ScaleBar) ? 2 : 1 + (note.isLabeled ? 2 : 0) + (note.isInTitleBlock ? 8 : 0);
        it->score += score;
        it->hasScaleBar = it->hasScaleBar || note.kind == Kind::ScaleBar;

        const int noteScore = (note.kind == Kind::ScaleBar) ? 0 : score;
        if (noteScore > it->bestScore)
        {
            it->bestScore = noteScore;
            it->best = i;
        }
    }

    auto best = std::max_element(groups.cbegin(), groups.cend(), [](const Group& l, const Group& r) { return l.score < r.score; });
    if (best != groups.cend())
    {
        result.proposed = best->best;
        result.isConfirmedByScaleBar = best->hasScaleBar && result.notes[*best->best].kind != Kind::ScaleBar;
        result.hasMoreScales = groups.size() > 1;
    }
    else
    {
        result.isNotToScale = hasNotToScale;
    }

    return result;
}

PDFSheetScale::SheetScales PDFSheetScale::findSheetScales(const PDFDocument* document, const PDFTextLayoutStorage& storage)
{
    SheetScales result;
    if (!document)
    {
        return result;
    }

    const PDFCatalog* catalog = document->getCatalog();
    result.resize(catalog->getPageCount());

    std::vector<size_t> pageIndices(result.size());
    std::iota(pageIndices.begin(), pageIndices.end(), size_t(0));
    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Page, pageIndices.cbegin(), pageIndices.cend(), [&](size_t pageIndex)
    {
        const PDFTextLayout layout = (pageIndex < storage.getCount()) ? storage.getTextLayout(PDFInteger(pageIndex)) : PDFTextLayout();
        result[pageIndex] = proposeScale(findNotes(catalog->getPage(pageIndex), layout));
    });

    return result;
}

}   // namespace pdf
