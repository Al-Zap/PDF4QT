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
#include "pdfocrengine.h"
#include "pdfocrpagepreparer.h"
#include "pdfcms.h"
#include "pdffont.h"
#include "pdfoptionalcontent.h"
#include "pdfcolorspaces.h"
#include "pdfpainter.h"
#include "pdfmeshqualitysettings.h"
#include "pdfconstants.h"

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
    // The inches of the feet are not followed by another digit or by "x" (1" = 30' - 24x36
    // and 1" = 20' 24"x36" end by the size of the paper)
    const QString noSize = QStringLiteral("(?!\\s*[xX\\x{00D7}]\\s*\\d)");
    static const QRegularExpression imperialExpression(number + inch + QStringLiteral("\\s*=\\s*") + number + QStringLiteral("(?:(") + foot +
                                                       QStringLiteral(")(?:\\s*-\\s*") + number + QStringLiteral("(?![\\d./])\\s*\"?") + noSize +
                                                       QStringLiteral("|\\s+") + number + QStringLiteral("\\s*\"") + noSize + QStringLiteral(")?|") + inch + QStringLiteral(")"),
                                                       QRegularExpression::CaseInsensitiveOption);
    // 1 cm = 5 m, 1 mm = 0.5 m
    static const QRegularExpression metricExpression(number + metric + QStringLiteral("\\s*=\\s*") + number + metric, QRegularExpression::CaseInsensitiveOption);
    // 1:100, 1 : 2500
    static const QRegularExpression ratioExpression(QStringLiteral("(?<![\\d.:])1\\s*:\\s*(\\d{1,3}(?:,\\d{3})+|\\d+(?:[.,]\\d+)?)(?![\\d:,])"));
    static const QRegularExpression notToScaleExpression(QStringLiteral("\\bN\\.?\\s?T\\.?\\s?S\\b\\.?|\\bNOT\\s+TO\\s+SCALE\\b|\\bNO\\s+SCALE\\b"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression labelExpression(QStringLiteral("\\bSCALE\\b\\s*[:=-]?\\s*"), QRegularExpression::CaseInsensitiveOption);
    // VERT. SCALE:, VERTICAL SCALE:, V. SCALE: before the label; VERT: 1" = 5' and V: 1" = 5' without it
    static const QRegularExpression verticalExpression(QStringLiteral("(?:\\bVERT(?:\\.|ICAL)?|\\bV\\.?)\\s*$"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression verticalPrefixExpression(QStringLiteral("(?:\\bVERT(?:\\.|ICAL)?\\s*[:=-]?|\\bV\\.?\\s*[:=])\\s*$"), QRegularExpression::CaseInsensitiveOption);
    // 1" = 5' VERT., 1" = 5' (VERTICAL), 1" = 5' (V)
    static const QRegularExpression verticalSuffixExpression(QStringLiteral("^\\s*(?:\\(\\s*(?:VERT(?:\\.|ICAL)?|V\\.?)\\s*\\)|VERT(?:\\.|ICAL)?(?![A-Z])(?!\\.?\\s*SCALE))"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression wordExpression(QStringLiteral("[A-Za-z]{2,}"));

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

        if (note.kind == Kind::Scale)
        {
            note.isVertical = note.isVertical || verticalPrefixExpression.match(text.left(start)).hasMatch() ||
                              verticalSuffixExpression.match(text.mid(start + length)).hasMatch();

            // A note without a label between the words of a sentence (MOUNT AT 1" = 1' OFFSET)
            note.isInSentence = !note.isLabeled && !note.isVertical && wordExpression.match(text.left(start)).hasMatch() &&
                                wordExpression.match(text.mid(start + length)).hasMatch();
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

        // Whole inches before a fraction are only 1 (1 1/2" = 1'-0"): in DETAIL 5 1/2" = 1'-0"
        // the number of the detail is not a part of the scale
        qsizetype start = match.capturedStart();
        static const QRegularExpression mixedExpression(QStringLiteral("^(\\d*\\.?\\d+)(?:\\s+|\\s*-\\s*)(\\d+/\\d+)$"));
        const QRegularExpressionMatch mixedMatch = mixedExpression.match(match.captured(1));
        if (mixedMatch.hasMatch() && mixedMatch.captured(1) != QLatin1String("1"))
        {
            note.paperValue = parseNumber(mixedMatch.captured(2));
            start += mixedMatch.capturedStart(2);
        }

        const PDFReal realValue = parseNumber(match.captured(2));
        if (match.hasCaptured(3))
        {
            // Feet and inches (30'-0", 1'-6", 20 FT); twelve and more inches are another number
            const QString inchesText = match.hasCaptured(4) ? match.captured(4) : match.captured(5);
            const PDFReal inches = inchesText.isEmpty() ? 0.0 : parseNumber(inchesText);
            note.realUnit = "ft";
            note.realValue = realValue + (inches < 12.0 ? inches / 12.0 : 0.0);
        }
        else
        {
            note.realUnit = "in";
            note.realValue = realValue;
        }

        if (note.isValid())
        {
            addMatch(std::move(note), start, match.capturedEnd() - start);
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
        // 1:1,000 and 1:2,500 have thousands separators, 1:2,5 has a decimal comma
        static const QRegularExpression thousandsExpression(QStringLiteral("^\\d{1,3}(?:,\\d{3})+$"));
        QString ratioText = match.captured(1);
        if (thousandsExpression.match(ratioText).hasMatch())
        {
            ratioText.remove(QChar(','));
        }
        const PDFReal ratio = ratioText.replace(QChar(','), QChar('.')).toDouble();
        if (!isLabeled || ratio < 1.0)
        {
            continue;
        }

        Note note;
        note.isRatio = true;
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
                note.isInTitleBlock = isInTitleBlock(QRectF(displayed.left() / displayedRectangle.width(), displayed.top() / displayedRectangle.height(),
                                                            displayed.width() / displayedRectangle.width(), displayed.height() / displayedRectangle.height()));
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

bool PDFSheetScale::isInTitleBlock(const QRectF& displayedFraction)
{
    const QPointF center = displayedFraction.center();
    return displayedFraction.right() > 0.82 || (center.x() > 0.5 && center.y() > 0.8);
}

std::vector<QRectF> PDFSheetScale::getRecognizedAreas()
{
    // Right strip of the title block and the bottom band with the titles of the drawings
    return { QRectF(0.78, 0.0, 0.22, 1.0), QRectF(0.0, 0.75, 0.78, 0.25) };
}

QString PDFSheetScale::normalizeRecognizedText(const QString& text)
{
    auto isDigit = [&text](qsizetype index) { return index >= 0 && index < text.size() && text[index].isDigit(); };
    auto isMark = [&text](qsizetype index)
    {
        if (index < 0 || index >= text.size())
        {
            return false;
        }

        switch (text[index].unicode())
        {
            case '\'':
            case '"':
            case '-':
            case 0x2018:
            case 0x2019:
            case 0x201C:
            case 0x201D:
            case 0x2032:
            case 0x2033:
                return true;

            default:
                return false;
        }
    };

    QString result = text;
    for (qsizetype i = 0; i < text.size(); ++i)
    {
        const QChar character = text[i];
        if ((character == QChar('O') || character == QChar('o') || character == QChar('Q')) && (isDigit(i - 1) || isDigit(i + 1) || isMark(i - 1) || isMark(i + 1)))
        {
            // 4O' is 40', O" after a dash is 0"
            result[i] = QChar('0');
        }
        else if ((character == QChar('-') || character == QChar(0x2013) || character == QChar(0x2014) || character == QChar('~')) &&
                 i > 1 && i + 1 < text.size() && text[i - 1].isSpace() && text[i + 1].isSpace() && isMark(i - 2))
        {
            // The equal sign of 1" = 30' is often read as a dash. Only inches before it, starting
            // the line or following a SCALE label, and feet after it are a scale: MIN. COVER 18" - 24"
            // is a range and POLE 6" - 8' LONG a size
            static const QRegularExpression paperExpression(QStringLiteral("(?:^|\\bSCALE\\b\\s*[:=.-]?)\\s*[0-9lI|][0-9/ .-]*[\"\\x{201C}\\x{201D}\\x{2033}]\\s$"), QRegularExpression::CaseInsensitiveOption);
            static const QRegularExpression realExpression(QStringLiteral("^\\s[0-9OoQ]+\\s*['\\x{2018}\\x{2019}\\x{2032}]"));
            if (paperExpression.match(text.left(i)).hasMatch() && realExpression.match(text.mid(i + 1)).hasMatch())
            {
                result[i] = QChar('=');
            }
        }
        else if ((character == QChar('l') || character == QChar('I') || character == QChar('|')) && isMark(i + 1) && (i == 0 || text[i - 1].isSpace() || text[i - 1] == QChar(':')))
        {
            // l" = 30' is 1" = 30'
            result[i] = QChar('1');
        }
    }
    return result;
}

void PDFSheetScale::joinRecognizedLines(std::vector<RecognizedLine>& lines)
{
    auto getRectangle = [](const RecognizedLine& line)
    {
        QRectF rectangle;
        for (const RecognizedWord& word : line)
        {
            rectangle = rectangle.united(word.rect);
        }
        return rectangle;
    };

    std::sort(lines.begin(), lines.end(), [&getRectangle](const RecognizedLine& l, const RecognizedLine& r) { return getRectangle(l).left() < getRectangle(r).left(); });

    bool joined = true;
    while (joined)
    {
        joined = false;
        for (size_t i = 0; i < lines.size() && !joined; ++i)
        {
            const QRectF first = getRectangle(lines[i]);
            for (size_t j = 0; j < lines.size(); ++j)
            {
                if (i == j)
                {
                    continue;
                }

                // The next line starts right of the end of the first one, within two heights
                // of the letters, and both lines have the same vertical extent (a dash or
                // an equal sign is lower than the letters, it lies within them)
                const QRectF second = getRectangle(lines[j]);
                const PDFReal height = qMax(first.height(), second.height());
                const PDFReal gap = second.left() - first.right();
                const PDFReal overlap = qMin(first.bottom(), second.bottom()) - qMax(first.top(), second.top());
                if (gap < -0.25 * height || gap > 2.0 * height || overlap < 0.6 * qMin(first.height(), second.height()))
                {
                    continue;
                }

                lines[i].insert(lines[i].end(), lines[j].begin(), lines[j].end());
                lines.erase(lines.begin() + j);
                joined = true;
                break;
            }
        }
    }
}

PDFSheetScale::Notes PDFSheetScale::recognizeNotes(const PDFDocument* document,
                                                   PDFInteger pageIndex,
                                                   PDFOCREngine* engine,
                                                   const PDFOCRConfiguration& configuration,
                                                   const PDFOCRResolvedModelSet& models,
                                                   const PDFOperationControl* operationControl,
                                                   PDFOCRError* error)
{
    Notes notes;

    auto setError = [error](PDFOCRError value)
    {
        if (error)
        {
            *error = std::move(value);
        }
    };
    setError(PDFOCRError::none());

    // Tiles of 8 x 8 inches overlapping by 1.5 inch (a note lies whole in the tile of its
    // center), paths larger than 1 inch are the lines of the drawing, not the letters
    constexpr double TileInches = 8.0;
    constexpr double OverlapInches = 1.5;
    constexpr double MaximalPathInches = 1.0;
    constexpr int MinimumInkPixels = 64;
    constexpr qint64 MaximalAreaPixels = qint64(64) * 1000 * 1000;

    const PDFCatalog* catalog = document ? document->getCatalog() : nullptr;
    if (!engine || !catalog || pageIndex < 0 || size_t(pageIndex) >= catalog->getPageCount())
    {
        setError(PDFOCRError::create(PDFOCRErrorCode::InvalidConfiguration, PDFTranslationContext::tr("Invalid page or OCR engine.")));
        return notes;
    }

    const PDFPage* page = catalog->getPage(pageIndex);
    const double dpi = configuration.dpi > 0.0 ? configuration.dpi : 300.0;
    const PDFOCRPageGeometry geometry = PDFOCRPagePreparer::createPageGeometry(page, dpi, dpi);
    const QSize rasterSize = geometry.rasterSize;
    if (rasterSize.isEmpty() || !geometry.pageToRaster.isInvertible())
    {
        setError(PDFOCRError::create(PDFOCRErrorCode::RasterizationFailed, PDFTranslationContext::tr("Page %1 has invalid size.").arg(pageIndex + 1)));
        return notes;
    }
    const QTransform rasterToPage = geometry.pageToRaster.inverted();

    // Rendering environment of the page
    PDFOptionalContentActivity optionalContentActivity(const_cast<PDFDocument*>(document), OCUsage::View, nullptr);
    PDFCMSGeneric cms;
    PDFMeshQualitySettings meshQualitySettings;
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    PDFModifiedDocument modifiedDocument(const_cast<PDFDocument*>(document), &optionalContentActivity);
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);
    PDFFontCacheShrinkGuard fontCacheGuard(&fontCache);

    PDFOCRPagePreparer preparer(document, &fontCache, &iccProfileCache, &cms, &optionalContentActivity, meshQualitySettings, RendererEngine::QPainter);
    const double userUnit = page->getUserUnit() > 0.0 && std::isfinite(page->getUserUnit()) ? page->getUserUnit() : 1.0;
    PDFPrecompiledPage compiledPage;
    if (PDFOCRError compileError = preparer.compileDrawing(pageIndex, &compiledPage, MaximalPathInches * 72.0 / userUnit, operationControl))
    {
        setError(std::move(compileError));
        return notes;
    }

    // Only the paths of the recognized areas are drawn
    std::vector<QRect> areaRects;
    std::vector<QRectF> pageAreas;
    for (const QRectF& area : getRecognizedAreas())
    {
        const QRect areaRect = QRectF(area.left() * rasterSize.width(), area.top() * rasterSize.height(),
                                      area.width() * rasterSize.width(), area.height() * rasterSize.height()).toAlignedRect().intersected(QRect(QPoint(0, 0), rasterSize));
        if (!areaRect.isEmpty())
        {
            areaRects.push_back(areaRect);
            pageAreas.push_back(rasterToPage.mapRect(QRectF(areaRect)));
        }
    }
    compiledPage.removePathsOutside(pageAreas);

    const PDFOCREngineCapabilities capabilities = engine->getCapabilities();
    int tileSize = qRound(dpi * TileInches);
    if (!capabilities.maximumImageSize.isEmpty())
    {
        tileSize = qMin(tileSize, qMin(capabilities.maximumImageSize.width(), capabilities.maximumImageSize.height()));
    }
    tileSize = qMax(tileSize, 256);
    const int overlap = qMin(qRound(dpi * OverlapInches), tileSize / 4);

    // Words of the recognized lines for the scale bars (displayed page in points)
    std::vector<Word> words;
    const PDFReal pointsPerPixel = 72.0 / dpi;

    // Reads an area by its tiles turned by the rotation (degrees clockwise), so the text
    // of the direction is horizontal in the read image. Returns false on an error.
    auto recognizeArea = [&](const QRect& areaRect, QImage& areaImage, int rotation) -> bool
    {
        // Drawing of a sheet with millions of paths takes seconds, the whole area is drawn
        // at once and the tiles are cut from it (unless the area is too large)
        if (areaImage.isNull() && qint64(areaRect.width()) * qint64(areaRect.height()) <= MaximalAreaPixels)
        {
            areaImage = preparer.rasterizeDrawingTile(compiledPage, page, geometry.pageToRaster, areaRect, {});
        }

        for (PDFOCRPagePreparer::DrawingTile tile : PDFOCRPagePreparer::getDrawingTiles(areaRect.size(), tileSize, overlap))
        {
            if (PDFOperationControl::isOperationCancelled(operationControl))
            {
                setError(PDFOCRError::create(PDFOCRErrorCode::Cancelled, PDFTranslationContext::tr("Recognition was stopped.")));
                return false;
            }

            tile.rect.translate(areaRect.topLeft());
            tile.core.translate(areaRect.topLeft());

            const QImage tileImage = !areaImage.isNull() ? areaImage.copy(tile.rect.translated(-areaRect.topLeft()))
                                                         : preparer.rasterizeDrawingTile(compiledPage, page, geometry.pageToRaster, tile.rect, {});
            if (tileImage.isNull())
            {
                setError(PDFOCRError::create(PDFOCRErrorCode::OutOfMemory, PDFTranslationContext::tr("Not enough memory for a tile of the page %1.").arg(pageIndex + 1)));
                return false;
            }

            // Empty tiles are not recognized
            int inkPixels = 0;
            for (int y = 0; y < tileImage.height() && inkPixels < MinimumInkPixels; ++y)
            {
                const uchar* line = tileImage.constScanLine(y);
                for (int x = 0; x < tileImage.width(); ++x)
                {
                    inkPixels += line[x] < 128 ? 1 : 0;
                }
            }
            if (inkPixels < MinimumInkPixels)
            {
                continue;
            }

            QImage inputImage = tileImage;
            QTransform inputToRaster;
            if (rotation != 0)
            {
                QTransform rotationMatrix;
                rotationMatrix.rotate(rotation);
                inputImage = tileImage.transformed(rotationMatrix, Qt::FastTransformation);
                inputToRaster = QImage::trueMatrix(rotationMatrix, tileImage.width(), tileImage.height()).inverted();
            }
            inputToRaster *= QTransform::fromTranslate(tile.rect.left(), tile.rect.top());

            PDFOCRRecognitionInput input;
            input.image = inputImage;
            input.dpi = dpi;
            input.region = inputImage.rect();
            input.configuration = configuration;
            input.models = models;

            const PDFOCRRecognitionOutput output = engine->recognize(input, operationControl, PDFOCRProgressCallback());
            if (output.cancelled)
            {
                setError(PDFOCRError::create(PDFOCRErrorCode::Cancelled, PDFTranslationContext::tr("Recognition was stopped.")));
                return false;
            }
            if (output.error)
            {
                setError(output.error);
                return false;
            }

            // The sparse text splits a note into more lines (1" | = | 40'-0"), the words
            // of one baseline following each other closely are joined into one line
            std::vector<RecognizedLine> recognizedLines;
            for (const PDFOCRRawBlock& block : output.blocks)
            {
                for (const PDFOCRRawLine& line : block.lines)
                {
                    RecognizedLine lineWords;
                    for (const PDFOCRRawWord& word : line.words)
                    {
                        const QString wordText = word.text.trimmed();
                        if (!wordText.isEmpty() && word.rect.isValid())
                        {
                            lineWords.push_back({ wordText, word.rect });
                        }
                    }
                    if (!lineWords.empty())
                    {
                        recognizedLines.push_back(std::move(lineWords));
                    }
                }
            }
            joinRecognizedLines(recognizedLines);

            for (const RecognizedLine& recognizedLine : recognizedLines)
            {
                // Text of the line and the raster rectangles of its words
                QString text;
                std::vector<std::pair<qsizetype, QRectF>> lineWords;
                for (const RecognizedWord& word : recognizedLine)
                {
                    if (!text.isEmpty())
                    {
                        text += QChar(' ');
                    }
                    lineWords.emplace_back(text.size(), inputToRaster.mapRect(word.rect));
                    text += word.text;
                }

                // A line belongs to the tile of the center of its first word
                if (lineWords.empty() || !QRectF(tile.core).contains(lineWords.front().second.center()))
                {
                    continue;
                }

                text = normalizeRecognizedText(text);
                auto getRasterRectangle = [&](qsizetype start, qsizetype length)
                {
                    QRectF rectangle;
                    for (size_t i = 0; i < lineWords.size(); ++i)
                    {
                        const qsizetype wordStart = lineWords[i].first;
                        const qsizetype wordEnd = (i + 1 < lineWords.size()) ? lineWords[i + 1].first - 1 : text.size();
                        if (wordStart < start + length && start < wordEnd)
                        {
                            rectangle = rectangle.united(lineWords[i].second);
                        }
                    }
                    return rectangle;
                };

                for (Match& match : parseMatches(text))
                {
                    Note note = std::move(match.note);
                    const QRectF noteRectangle = getRasterRectangle(match.start, match.length);
                    note.rectangle = rasterToPage.mapRect(noteRectangle);
                    note.isRecognized = true;
                    note.isInTitleBlock = isInTitleBlock(QRectF(noteRectangle.left() / rasterSize.width(), noteRectangle.top() / rasterSize.height(),
                                                                noteRectangle.width() / rasterSize.width(), noteRectangle.height() / rasterSize.height()));
                    notes.push_back(std::move(note));
                }

                // Numbers of a scale bar are horizontal
                for (size_t i = 0; rotation == 0 && i < lineWords.size(); ++i)
                {
                    const qsizetype wordEnd = (i + 1 < lineWords.size()) ? lineWords[i + 1].first - 1 : text.size();
                    Word word;
                    word.text = text.mid(lineWords[i].first, wordEnd - lineWords[i].first);
                    word.rectangle = rasterToPage.mapRect(lineWords[i].second);
                    const QRectF& rect = lineWords[i].second;
                    word.displayedRectangle = QRectF(rect.left() * pointsPerPixel, rect.top() * pointsPerPixel, rect.width() * pointsPerPixel, rect.height() * pointsPerPixel);

                    // The height of the digits is about 70 % of the font size
                    word.fontSize = word.displayedRectangle.height() / 0.7;
                    word.isHorizontal = true;
                    words.push_back(std::move(word));
                }
            }
        }

        return true;
    };

    std::vector<QImage> areaImages(areaRects.size());
    for (size_t i = 0; i < areaRects.size(); ++i)
    {
        if (!recognizeArea(areaRects[i], areaImages[i], 0))
        {
            return notes;
        }

        if (i > 0)
        {
            // Only the image of the right strip is used again
            areaImages[i] = QImage();
        }
    }

    // The title block along the right edge is often turned (read from the bottom to the top,
    // rarely from the top to the bottom). It takes as long as the horizontal text, so it is
    // read only when the horizontal text of the title block has no scale.
    auto hasScaleInTitleBlock = [&notes]()
    {
        return std::any_of(notes.cbegin(), notes.cend(), [](const Note& note)
        {
            return note.kind == Kind::Scale && note.isValid() && note.isInTitleBlock && !note.isVertical && !note.isInSentence;
        });
    };
    for (const int rotation : { 90, 270 })
    {
        if (areaRects.empty() || hasScaleInTitleBlock())
        {
            break;
        }

        if (!recognizeArea(areaRects.front(), areaImages.front(), rotation))
        {
            return notes;
        }
    }

    Notes scaleBars = findScaleBars(words);
    for (Note& note : scaleBars)
    {
        note.isRecognized = true;
        notes.push_back(std::move(note));
    }
    return notes;
}

PDFSheetScale::Notes PDFSheetScale::findScaleBars(const std::vector<Word>& words)
{
    Notes notes;

    // Numbers of the bar, also with foot marks (0 30' 60')
    static const QRegularExpression integerExpression(QStringLiteral("^(\\d{1,5})(['\\x{2019}\\x{2032}]?)$"));
    auto getValue = [](const Word* word) { return integerExpression.match(word->text).captured(1).toDouble(); };
    auto hasFootMark = [](const Word* word) { return !integerExpression.match(word->text).captured(2).isEmpty(); };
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
        if (integerExpression.match(zero->text).captured(1) != QLatin1String("0"))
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

            const PDFReal value = getValue(word);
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
            sumVD += getValue(word) * distance;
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
            isLinear = isLinear && qAbs(getValue(word) - unitsPerPoint * distance) <= 0.03 * lastValue;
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
        if (std::any_of(bar.cbegin(), bar.cend(), hasFootMark))
        {
            unit = "ft";
        }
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

    // Notes of one scale. The weight of a scale is the weight of its best note, not the
    // sum of its notes: four details of one scale do not outvote the scale of the plan.
    struct Group
    {
        PDFReal ratio = 0.0;
        std::optional<size_t> best;         ///< Best note written as a text
        int bestScore = -1;
        std::optional<size_t> scaleBar;

        int getScore() const
        {
            // A scale bar alone is better than a note without a label, a note after a label
            // is better than a scale bar, a scale bar of the same scale confirms a note
            return best ? 4 * bestScore + (scaleBar ? 2 : 0) : 5;
        }
    };
    std::vector<Group> groups;

    bool hasNotToScale = false;
    bool hasNotToScaleInTitleBlock = false;
    bool hasScaleInTitleBlock = false;
    for (size_t i = 0; i < result.notes.size(); ++i)
    {
        const Note& note = result.notes[i];
        if (note.kind == Kind::NotToScale)
        {
            hasNotToScale = true;
            hasNotToScaleInTitleBlock = hasNotToScaleInTitleBlock || note.isInTitleBlock;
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

        if (note.kind == Kind::ScaleBar)
        {
            if (!it->scaleBar)
            {
                it->scaleBar = i;
            }
            continue;
        }

        // The note of the title block is the scale of the sheet (it wins over the notes of the
        // details), then the notes after a label; a note inside of a sentence is the last
        const int score = note.isInSentence ? 0 : 1 + (note.isLabeled ? 2 : 0) + (note.isInTitleBlock ? 8 : 0);
        hasScaleInTitleBlock = hasScaleInTitleBlock || (note.isInTitleBlock && !note.isInSentence);
        if (score > it->bestScore)
        {
            it->bestScore = score;
            it->best = i;
        }
    }

    result.hasMoreScales = groups.size() > 1;

    // The title block says NOT TO SCALE and has no scale: the scales of the sheet belong
    // to its details, none of them is the scale of the sheet
    if (groups.empty() || (hasNotToScaleInTitleBlock && !hasScaleInTitleBlock))
    {
        result.isNotToScale = hasNotToScale;
        result.hasMoreScales = !groups.empty();
        return result;
    }

    auto best = std::max_element(groups.cbegin(), groups.cend(), [](const Group& l, const Group& r) { return l.getScore() < r.getScore(); });
    result.proposed = best->best ? best->best : best->scaleBar;
    result.isConfirmedByScaleBar = best->best && best->scaleBar;
    result.isAmbiguous = std::count_if(groups.cbegin(), groups.cend(), [&best](const Group& group) { return group.getScore() == best->getScore(); }) > 1;
    result.isContradictedByScaleBar = best->best && !best->scaleBar &&
                                      std::any_of(groups.cbegin(), groups.cend(), [](const Group& group) { return group.scaleBar.has_value(); });
    result.isWeak = best->best && best->bestScore == 0 && !best->scaleBar;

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
