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

#include "pdfsheetnames.h"
#include "pdfsheetlinks.h"
#include "pdfdocumentbuilder.h"
#include "pdfocrpagepreparer.h"
#include "pdfrenderer.h"
#include "pdfaction.h"

#include <QHash>
#include <QRegularExpression>

#include <algorithm>
#include <functional>

#include "pdfdbgheap.h"

namespace pdf
{

/// Line of text in the title block area of a page
struct PDFSheetNames::TitleBlockLine
{
    QString text;
    qreal fontSize = 0.0;
    QRectF rectangle;           ///< Rectangle on the displayed page (points, y goes down)
    bool isVertical = false;    ///< Text runs vertically on the displayed page
    qreal order = 0.0;          ///< Position across the lines of the text (smaller is above)
    bool isExcluded = false;    ///< Line is not a part of a title
    bool hasTitleWord = false;
};

bool PDFSheetNames::hasTitleWord(const QString& text)
{
    static const QRegularExpression expression(QStringLiteral("\\b(?:PLANS?|LIGHTING|PHOTOMETRICS?|DETAILS?|SCHEDULES?|NOTES|ELEVATIONS?|SECTIONS?|COVER|LAYOUT|DIAGRAMS?|RISER|SPECIFICATIONS?|"
                                                              "LEGEND|INDEX|DEMOLITION|GRADING|UTILITY|UTILITIES|LANDSCAPE|LANDSCAPING|ELECTRICAL|POWER|SIGNAGE|PROFILES?|EROSION|"
                                                              "SEDIMENT|STORMWATER|DRAINAGE|SURVEY|FLOOR|ROOF|CEILING|PANEL|ONE-LINE|CALCULATIONS?|SITE|ENLARGED|OVERALL|AERIAL)\\b"),
                                              QRegularExpression::CaseInsensitiveOption);
    return expression.match(text).hasMatch();
}

bool PDFSheetNames::isTitleStart(const QString& text)
{
    // A single word is a title only, if it names the content of the sheet (SITE alone
    // is a label of a location map, PLAN alone the last line of a longer title)
    static const QRegularExpression singleWordExpression(QStringLiteral("^(?:DETAILS|NOTES|PHOTOMETRICS|SCHEDULES|SPECIFICATIONS|LEGEND|INDEX)$"), QRegularExpression::CaseInsensitiveOption);
    return text.simplified().contains(QChar(' ')) || singleWordExpression.match(text.simplified()).hasMatch();
}

bool PDFSheetNames::isTitleLabel(const QString& text)
{
    static const QRegularExpression expression(QStringLiteral("^(?:SHEET|DRAWING|DWG\\.?)?\\s*TITLE\\s*:?$"), QRegularExpression::CaseInsensitiveOption);
    return expression.match(text.simplified()).hasMatch();
}

bool PDFSheetNames::isExcludedLine(const QString& text)
{
    const QString simplified = text.simplified();
    const qsizetype letters = std::count_if(simplified.cbegin(), simplified.cend(), [](QChar character) { return character.isLetter(); });
    if (letters < 3 || simplified.length() > 60)
    {
        return true;
    }

    static const QRegularExpression expression(QStringLiteral(
        "@|www\\.|https?:|=|[|\\x{2022}\\x{25CF}\\x{00B7}]"                               // e-mail, web, scale, lists of services with bullets
        "|\\b(?:LLC|INC|CORP|CORPORATION|ASSOCIATES|ENGINEERS|CONSULTING|CONSULTANTS|ARCHITECTS|LTD|COMPANY)\\b"   // companies
        "|\\d{3}[-. )]+\\d{3}[-. ]\\d{4}"                                               // phone numbers
        "|\\b\\d{1,2}[/.-]\\d{1,2}[/.-]\\d{2,4}\\b"                                     // dates
        "|^\\d+[.)]\\s"                                                                 // numbered notes
        "|\\bSCALE\\b|\\bSHEET\\s+\\S+\\s+OF\\s+\\S+"                                   // scale, sheet 1 of 5
        "|\\b(?:KEY|LOCATION|VICINITY)\\s+(?:MAP|PLAN)\\b|\\bSEE\\s+SHEET\\b|MATCH\\s*LINE"           // insets and references
        "|NOT FOR CONSTRUCTION|FOR CONSTRUCTION|PRELIMINARY|ISSUED FOR|FOR REVIEW|FOR PERMIT|COPYRIGHT|\\bSEAL\\b"
        "|\\b\\d+\\s+\\w+.*\\b(?:ROAD|RD|PIKE|STREET|ST|AVENUE|AVE|LANE|LN|DRIVE|DR|BLVD|HIGHWAY|HWY|SUITE|WAY)\\b"   // addresses
        "|,\\s*[A-Z]{2}\\.?\\s+\\d{5}"                                                  // city, state and zip code
        "|^(?:SHEET(?:\\s+NO\\.?)?|DATE|DRAWN(?:\\s+BY)?|CHECKED(?:\\s+BY)?|DESIGNED(?:\\s+BY)?|APPROVED(?:\\s+BY)?|REV\\.?|REVISIONS?|DESCRIPTION"
        "|PROJECT(?:\\s+NO\\.?|\\s+NUMBER)?|JOB(?:\\s+NO\\.?)?|NAME|NOTES?|CLIENT|OWNER|(?:SHEET\\s+|DRAWING\\s+)?TITLE|BY|CHK|DWN|FILE)\\s*:?$"),
        QRegularExpression::CaseInsensitiveOption);
    return expression.match(simplified).hasMatch();
}

std::vector<PDFSheetNames::TitleBlockLine> PDFSheetNames::getTitleBlockLines(const PDFPage* page, const PDFTextLayout& layout, bool isTitleBlock)
{
    std::vector<TitleBlockLine> lines;

    const QRectF displayedRectangle = page->getRotatedMediaBox();
    if (displayedRectangle.isEmpty())
    {
        return lines;
    }

    const QTransform matrix = PDFRenderer::createPagePointToDevicePointMatrix(page, QRectF(QPointF(0, 0), displayedRectangle.size()));
    for (const PDFTextBlock& block : layout.getTextBlocks())
    {
        for (const PDFTextLine& line : block.getLines())
        {
            const TextCharacters& characters = line.getCharacters();
            if (characters.empty())
            {
                continue;
            }

            // Text of the line, spaces are guessed from the gaps (as in the text flow)
            TitleBlockLine titleBlockLine;
            for (size_t i = 0; i < characters.size(); ++i)
            {
                const TextCharacter& character = characters[i];
                if (i > 0 && !character.character.isSpace())
                {
                    const TextCharacter& previous = characters[i - 1];
                    if (!previous.character.isSpace() && QLineF(previous.position, character.position).length() > previous.advance * 1.2)
                    {
                        titleBlockLine.text += QChar(' ');
                    }
                }
                titleBlockLine.text += character.character;
                titleBlockLine.fontSize = qMax(titleBlockLine.fontSize, character.fontSize);
            }

            titleBlockLine.text = titleBlockLine.text.simplified();
            if (titleBlockLine.text.isEmpty())
            {
                continue;
            }

            const QRectF pageRectangle = line.getBoundingBox().boundingRect();
            titleBlockLine.rectangle = matrix.mapRect(pageRectangle);
            const QPointF center(titleBlockLine.rectangle.center().x() / displayedRectangle.width(), titleBlockLine.rectangle.center().y() / displayedRectangle.height());

            // Right strip (also short texts aligned to its left edge) or bottom right corner of the displayed page
            const bool isInside = center.x() >= 0.0 && center.y() >= 0.0 && center.x() <= 1.0 && center.y() <= 1.0;
            const qreal right = titleBlockLine.rectangle.right() / displayedRectangle.width();
            // Lines of the drawings are all lines left of the right strip (schedules of a sheet
            // without a drawing can be in the bottom right part of the page)
            const bool isInTitleBlock = right > 0.82 || (center.x() > 0.5 && center.y() > 0.8);
            if (!isInside || (isTitleBlock ? !isInTitleBlock : right > 0.82))
            {
                continue;
            }

            titleBlockLine.isVertical = titleBlockLine.rectangle.height() > titleBlockLine.rectangle.width();

            // Direction of the text in the page space (y goes up), the lines of a text
            // are ordered along the normal pointing down from the text
            QPointF direction(1.0, 0.0);
            const QPointF delta = characters.back().position - characters.front().position;
            const qreal length = std::hypot(delta.x(), delta.y());
            if (length > 0.0)
            {
                direction = delta / length;
            }
            else if (titleBlockLine.isVertical)
            {
                direction = QPointF(0.0, 1.0);
            }
            titleBlockLine.order = QPointF::dotProduct(pageRectangle.center(), QPointF(direction.y(), -direction.x()));

            titleBlockLine.isExcluded = isExcludedLine(titleBlockLine.text);
            titleBlockLine.hasTitleWord = hasTitleWord(titleBlockLine.text);
            lines.push_back(std::move(titleBlockLine));
        }
    }

    return lines;
}

QStringList PDFSheetNames::findHeadings(const PDFPage* page, const PDFTextLayout& layout)
{
    QStringList headings;
    if (!page)
    {
        return headings;
    }

    // A heading is a short line ending by a word naming the content (Luminaire Schedule,
    // Light Base Detail, Calculation Summary); sentences of notes are longer
    static const QRegularExpression headingExpression(QStringLiteral("^(?:\\S+\\s+){0,4}(?:SCHEDULES?|SUMMARY|DETAILS?|NOTES|LEGEND|DIAGRAMS?|ELEVATIONS?|SECTIONS?|CALCULATIONS?|SPECIFICATIONS?)\\s*:?$"),
                                                      QRegularExpression::CaseInsensitiveOption);

    std::vector<TitleBlockLine> lines = getTitleBlockLines(page, layout, false);
    std::stable_sort(lines.begin(), lines.end(), [](const TitleBlockLine& l, const TitleBlockLine& r)
    {
        if (!qFuzzyCompare(l.fontSize, r.fontSize))
        {
            return l.fontSize > r.fontSize;
        }
        return l.rectangle.top() < r.rectangle.top() || (l.rectangle.top() == r.rectangle.top() && l.rectangle.left() < r.rectangle.left());
    });

    for (const TitleBlockLine& line : lines)
    {
        if (line.isExcluded || !headingExpression.match(line.text).hasMatch())
        {
            continue;
        }

        QString heading = line.text;
        if (heading.endsWith(QChar(':')))
        {
            heading.chop(1);
        }
        heading = heading.simplified();

        const bool isDuplicate = std::any_of(headings.cbegin(), headings.cend(), [&heading](const QString& text) { return text.compare(heading, Qt::CaseInsensitive) == 0; });
        if (!isDuplicate)
        {
            headings << heading;
        }
    }

    return headings;
}

void PDFSheetNames::makeTitlesDistinct(const PDFDocument* document, const PDFTextLayoutStorage& storage, SheetNames& names)
{
    // Sheets with the same title in the title block (the title block of a company is
    // the same on all sheets: Lighting Plan) get the headings of their drawings, which
    // the other sheets of the same title do not have (Luminaire Schedule)
    QHash<QString, std::vector<size_t>> pagesOfTitle;
    for (size_t i = 0; i < names.size(); ++i)
    {
        if (names[i].titleSource == Source::TitleBlock && !names[i].title.isEmpty())
        {
            pagesOfTitle[names[i].title.toCaseFolded()].push_back(i);
        }
    }

    constexpr qsizetype MAX_HEADINGS = 2;
    for (auto it = pagesOfTitle.cbegin(); it != pagesOfTitle.cend(); ++it)
    {
        const std::vector<size_t>& pages = it.value();
        if (pages.size() < 2)
        {
            continue;
        }

        std::vector<QStringList> headings;
        for (size_t pageIndex : pages)
        {
            const PDFPage* page = document->getCatalog()->getPage(pageIndex);
            const PDFTextLayout layout = (pageIndex < storage.getCount()) ? storage.getTextLayout(pageIndex) : PDFTextLayout();
            headings.push_back(findHeadings(page, layout));
        }

        for (size_t i = 0; i < pages.size(); ++i)
        {
            QStringList distinctHeadings;
            for (const QString& heading : headings[i])
            {
                bool isOnOtherSheet = false;
                for (size_t j = 0; j < pages.size() && !isOnOtherSheet; ++j)
                {
                    isOnOtherSheet = j != i && headings[j].contains(heading, Qt::CaseInsensitive);
                }

                if (!isOnOtherSheet && distinctHeadings.size() < MAX_HEADINGS)
                {
                    distinctHeadings << heading;
                }
            }

            if (!distinctHeadings.isEmpty())
            {
                SheetName& name = names[pages[i]];
                name.title = QString("%1 - %2").arg(name.title, distinctHeadings.join(QStringLiteral(", ")));
                name.titleSource = Source::Heading;
            }
        }
    }
}

QString PDFSheetNames::findTitle(const PDFPage* page, const PDFTextLayout& layout, const QString& number)
{
    if (!page)
    {
        return QString();
    }

    std::vector<TitleBlockLine> lines = getTitleBlockLines(page, layout);
    for (TitleBlockLine& line : lines)
    {
        if (PDFSheetLinks::isSheetNumber(line.text) || (!number.isEmpty() && line.text.compare(number, Qt::CaseInsensitive) == 0))
        {
            line.isExcluded = true;
        }
    }

    auto getAlongOverlap = [](const TitleBlockLine& a, const TitleBlockLine& b)
    {
        return a.isVertical ? qMin(a.rectangle.bottom(), b.rectangle.bottom()) - qMax(a.rectangle.top(), b.rectangle.top())
                            : qMin(a.rectangle.right(), b.rectangle.right()) - qMax(a.rectangle.left(), b.rectangle.left());
    };
    auto getAcrossGap = [](const TitleBlockLine& a, const TitleBlockLine& b)
    {
        return a.isVertical ? qMax(a.rectangle.left(), b.rectangle.left()) - qMin(a.rectangle.right(), b.rectangle.right())
                            : qMax(a.rectangle.top(), b.rectangle.top()) - qMin(a.rectangle.bottom(), b.rectangle.bottom());
    };

    int startIndex = -1;
    QString labeledTitle;

    // 1) Text after a label (SHEET TITLE: SITE LIGHTING PLAN), or below the label
    static const QRegularExpression inlineLabelExpression(QStringLiteral("^(?:SHEET|DRAWING|DWG\\.?)?\\s*TITLE\\s*:\\s*(.+)$"), QRegularExpression::CaseInsensitiveOption);
    for (size_t i = 0; i < lines.size() && startIndex < 0 && labeledTitle.isEmpty(); ++i)
    {
        const TitleBlockLine& label = lines[i];
        const QRegularExpressionMatch inlineMatch = inlineLabelExpression.match(label.text);
        if (inlineMatch.hasMatch() && !isExcludedLine(inlineMatch.captured(1)))
        {
            labeledTitle = inlineMatch.captured(1).simplified();
            break;
        }

        if (!isTitleLabel(label.text))
        {
            continue;
        }

        qreal bestDistance = 0.0;
        for (size_t j = 0; j < lines.size(); ++j)
        {
            const TitleBlockLine& line = lines[j];
            const qreal distance = line.order - label.order;
            const qreal size = qMax(line.fontSize, label.fontSize);
            if (i == j || line.isExcluded || line.isVertical != label.isVertical || distance <= 0.0 || distance > 6.0 * size || getAlongOverlap(label, line) < -2.0 * size)
            {
                continue;
            }

            if (startIndex < 0 || distance < bestDistance)
            {
                startIndex = int(j);
                bestDistance = distance;
            }
        }
    }

    if (!labeledTitle.isEmpty())
    {
        return labeledTitle;
    }

    // 2) Largest text with a word of a sheet title
    if (startIndex < 0)
    {
        for (size_t i = 0; i < lines.size(); ++i)
        {
            const TitleBlockLine& line = lines[i];
            if (line.isExcluded || !line.hasTitleWord || !isTitleStart(line.text))
            {
                continue;
            }

            if (startIndex < 0 || line.fontSize > lines[startIndex].fontSize * 1.02 ||
                (line.fontSize > lines[startIndex].fontSize * 0.98 && line.text.length() > lines[startIndex].text.length()))
            {
                startIndex = int(i);
            }
        }
    }

    if (startIndex < 0)
    {
        return QString();
    }

    // Lines of a title written on more lines: the same size, next to each other,
    // with a word of a title, or after a line ending by a joining word
    static const QRegularExpression joiningExpression(QStringLiteral("(?:\\bAND|\\bOF|&|-|,)$"), QRegularExpression::CaseInsensitiveOption);
    std::vector<size_t> titleLines = { size_t(startIndex) };
    bool added = true;
    while (added && titleLines.size() < 4)
    {
        added = false;
        for (size_t i = 0; i < lines.size() && !added; ++i)
        {
            const TitleBlockLine& line = lines[i];
            if (line.isExcluded || std::find(titleLines.cbegin(), titleLines.cend(), i) != titleLines.cend())
            {
                continue;
            }

            for (size_t titleLineIndex : titleLines)
            {
                const TitleBlockLine& titleLine = lines[titleLineIndex];
                const qreal ratio = line.fontSize / titleLine.fontSize;
                if (line.isVertical != titleLine.isVertical || ratio < 0.8 || ratio > 1.25 ||
                    getAlongOverlap(line, titleLine) <= 0.0 || getAcrossGap(line, titleLine) > 0.9 * qMax(line.fontSize, titleLine.fontSize))
                {
                    continue;
                }

                const TitleBlockLine& upper = line.order < titleLine.order ? line : titleLine;
                if (line.hasTitleWord || joiningExpression.match(upper.text).hasMatch())
                {
                    titleLines.push_back(i);
                    added = true;
                    break;
                }
            }
        }
    }

    std::sort(titleLines.begin(), titleLines.end(), [&lines](size_t l, size_t r) { return lines[l].order < lines[r].order; });

    QStringList texts;
    for (size_t index : titleLines)
    {
        texts << lines[index].text;
    }
    return texts.join(QChar(' ')).simplified();
}

QString PDFSheetNames::findLabeledNumber(const PDFPage* page, const PDFTextLayout& layout, qreal* fontSize)
{
    if (!page)
    {
        return QString();
    }

    static const QRegularExpression expression(QStringLiteral("^(?:SHEET|SHT\\.?|DWG\\.?|DRAWING)\\s*(?:NO\\.?|NUMBER|#)?\\s*:?\\s*([A-Z]{0,3}[-.]?\\d{1,3}(?:\\.\\d{1,2})?[A-Z]?)(?:\\s+OF\\s+\\d+)?$"),
                                               QRegularExpression::CaseInsensitiveOption);

    QString number;
    qreal bestSize = 0.0;
    for (const TitleBlockLine& line : getTitleBlockLines(page, layout))
    {
        const QRegularExpressionMatch match = expression.match(line.text);
        if (match.hasMatch() && line.fontSize > bestSize)
        {
            number = match.captured(1).toUpper();
            bestSize = line.fontSize;
        }
    }

    if (fontSize)
    {
        *fontSize = bestSize;
    }
    return number;
}

void PDFSheetNames::parsePageLabel(const QString& label, QString& number, QString& title)
{
    number.clear();
    title.clear();

    QString text = label.simplified();
    static const QRegularExpression indexExpression(QStringLiteral("^\\[\\d+\\]\\s*"));
    text.remove(indexExpression);

    static const QRegularExpression genericExpression(QStringLiteral("(?:^|[-_ ])(?:LAYOUT|MODEL)\\s*\\d*$|^(?:PAGE|SHEET)\\s*\\d+$"), QRegularExpression::CaseInsensitiveOption);
    const qsizetype letters = std::count_if(text.cbegin(), text.cend(), [](QChar character) { return character.isLetter(); });
    if (letters == 0 || genericExpression.match(text).hasMatch())
    {
        return;
    }

    // Sheet number in the label (the last one), or a plain number in front of the title
    QRegularExpressionMatch lastMatch;
    QRegularExpressionMatchIterator iterator = PDFSheetLinks::getSheetNumberExpression().globalMatch(text);
    while (iterator.hasNext())
    {
        lastMatch = iterator.next();
    }

    if (lastMatch.hasMatch())
    {
        number = lastMatch.captured();
        text.remove(lastMatch.capturedStart(), lastMatch.capturedLength());
    }
    else
    {
        static const QRegularExpression leadingNumberExpression(QStringLiteral("^(\\d{1,3}(?:\\.\\d{1,2})?[A-Z]?)\\s+(?=\\S)"));
        const QRegularExpressionMatch match = leadingNumberExpression.match(text);
        if (match.hasMatch())
        {
            number = match.captured(1);
            text.remove(0, match.capturedLength());
        }
    }

    static const QRegularExpression separatorExpression(QStringLiteral("^[\\s\\-:\\x{2013}]+|[\\s\\-:\\x{2013}]+$"));
    text.remove(separatorExpression);
    text = text.simplified();
    if (std::count_if(text.cbegin(), text.cend(), [](QChar character) { return character.isLetter(); }) >= 3)
    {
        title = text;
    }
}

bool PDFSheetNames::isGenericBookmark(const QString& title)
{
    static const QRegularExpression expression(QStringLiteral("^(?:SHEETS AND VIEWS|SHEETS|VIEWS|MODEL|PAGE\\s*\\d+)$|(?:^|[-_ ])LAYOUT\\s*\\d*$"), QRegularExpression::CaseInsensitiveOption);
    return title.trimmed().isEmpty() || expression.match(title.simplified()).hasMatch();
}

bool PDFSheetNames::isGenericOutline(const PDFOutlineItem* item)
{
    for (size_t i = 0; i < item->getChildCount(); ++i)
    {
        const PDFOutlineItem* child = item->getChild(i);
        if (!isGenericBookmark(child->getTitle()) || !isGenericOutline(child))
        {
            return false;
        }
    }

    return true;
}

PDFInteger PDFSheetNames::getDestinationPageIndex(const PDFDocument* document, const PDFOutlineItem* item)
{
    const PDFAction* action = item->getAction();
    if (!action || action->getType() != ActionType::GoTo)
    {
        return -1;
    }

    const PDFCatalog* catalog = document->getCatalog();
    const PDFDestination* destination = &static_cast<const PDFActionGoTo*>(action)->getDestination();
    if (destination->getDestinationType() == DestinationType::Named)
    {
        destination = catalog->getNamedDestination(destination->getName());
        if (!destination)
        {
            return -1;
        }
    }

    if (destination->getPageReference().isValid())
    {
        const size_t pageIndex = catalog->getPageIndexFromPageReference(destination->getPageReference());
        return pageIndex != PDFCatalog::INVALID_PAGE_INDEX ? PDFInteger(pageIndex) : -1;
    }

    const PDFInteger pageIndex = destination->getPageIndex();
    return (pageIndex >= 0 && size_t(pageIndex) < catalog->getPageCount()) ? pageIndex : -1;
}

PDFSheetNames::SheetNames PDFSheetNames::findSheetNames(const PDFDocument* document, const PDFTextLayoutStorage& storage)
{
    SheetNames names;
    if (!document)
    {
        return names;
    }

    const PDFCatalog* catalog = document->getCatalog();
    const PDFInteger pageCount = PDFInteger(catalog->getPageCount());
    const PDFSheetLinks::Sheets sheets = PDFSheetLinks::findSheets(document, storage);
    names.resize(pageCount);

    // Title of the first bookmark of each page (sheet names written before)
    std::vector<QString> bookmarks(pageCount);
    std::function<void(const PDFOutlineItem*)> collectBookmarks = [&](const PDFOutlineItem* item)
    {
        for (size_t i = 0; i < item->getChildCount(); ++i)
        {
            const PDFOutlineItem* child = item->getChild(i);
            const PDFInteger pageIndex = getDestinationPageIndex(document, child);
            if (pageIndex >= 0 && pageIndex < pageCount && bookmarks[pageIndex].isEmpty() && !isGenericBookmark(child->getTitle()))
            {
                bookmarks[pageIndex] = child->getTitle().simplified();
            }
            collectBookmarks(child);
        }
    };
    if (const PDFOutlineItem* root = catalog->getOutlineRootPtr().get())
    {
        collectBookmarks(root);
    }

    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        const PDFPage* page = catalog->getPage(pageIndex);
        SheetName& name = names[pageIndex];

        QString labelNumber;
        QString labelTitle;
        parsePageLabel(PDFOCRPagePreparer::getPageLabel(document, pageIndex), labelNumber, labelTitle);

        const PDFTextLayout layout = (size_t(pageIndex) < storage.getCount()) ? storage.getTextLayout(pageIndex) : PDFTextLayout();

        // Number after a label (SHEET 2) is preferred to a much smaller number found
        // in the corner of the title block (a fixture tag in the drawing next to it)
        qreal labeledNumberSize = 0.0;
        const QString labeledNumber = page ? findLabeledNumber(page, layout, &labeledNumberSize) : QString();
        // A number deduced from the references of the sheets is used only, when the page has no other number
        const bool isFoundNumber = size_t(pageIndex) < sheets.size() && !sheets[pageIndex].number.isEmpty() &&
                                   (!sheets[pageIndex].fromReferences || (labelNumber.isEmpty() && labeledNumber.isEmpty()));
        const bool isLabeledNumberLarger = isFoundNumber && !sheets[pageIndex].fromPageLabel && !labeledNumber.isEmpty() &&
                                           labeledNumberSize > 1.5 * qMin(sheets[pageIndex].rectangle.width(), sheets[pageIndex].rectangle.height());

        // Number of the page label (name of the CAD layout, "[1] 164 E&S PLAN DETAILS")
        // is preferred to a number found in the corner of the title block
        if (isFoundNumber && (sheets[pageIndex].fromPageLabel || (labelNumber.isEmpty() && !isLabeledNumberLarger)))
        {
            name.number = sheets[pageIndex].number;
            name.numberSource = sheets[pageIndex].fromPageLabel ? Source::PageLabel : (sheets[pageIndex].fromReferences ? Source::References : Source::TitleBlock);
        }
        else if (!labelNumber.isEmpty())
        {
            name.number = labelNumber;
            name.numberSource = Source::PageLabel;
        }
        else if (!labeledNumber.isEmpty())
        {
            name.number = labeledNumber;
            name.numberSource = Source::TitleBlock;
        }

        // Title of the page label with more words is the name of the sheet given by its
        // author, a single word is usually only a prefix of the layouts ("Light LT-1")
        if (labelTitle.contains(QChar(' ')))
        {
            name.title = labelTitle;
            name.titleSource = Source::PageLabel;
            continue;
        }

        name.title = findTitle(page, layout, name.number);
        if (!name.title.isEmpty())
        {
            name.titleSource = Source::TitleBlock;
            continue;
        }

        // Bookmark of a sheet name written before ("E-101 SITE LIGHTING PLAN")
        const QString& bookmark = bookmarks[pageIndex];
        if (!bookmark.isEmpty() && !name.number.isEmpty() && bookmark.startsWith(name.number + QChar(' '), Qt::CaseInsensitive))
        {
            name.title = bookmark.mid(name.number.length() + 1).trimmed();
            name.titleSource = Source::PageLabel;
        }
        else if (!labelTitle.isEmpty())
        {
            name.title = labelTitle;
            name.titleSource = Source::PageLabel;
        }
        else if (!bookmark.isEmpty() && name.number.isEmpty())
        {
            name.title = bookmark;
            name.titleSource = Source::PageLabel;
        }
    }

    makeTitlesDistinct(document, storage, names);
    return names;
}

PDFSheetNames::BookmarkMode PDFSheetNames::getDefaultBookmarkMode(const PDFDocument* document)
{
    const PDFOutlineItem* root = document ? document->getCatalog()->getOutlineRootPtr().get() : nullptr;
    return (!root || isGenericOutline(root)) ? BookmarkMode::Replace : BookmarkMode::InFront;
}

void PDFSheetNames::writePageLabels(PDFDocumentBuilder* builder, const SheetNames& names)
{
    // Pages with a sheet number are labelled by it (prefix without numbering),
    // pages without one are numbered by their position in the document
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Nums");
    factory.beginArray();

    bool previousIsNumbered = false;
    for (size_t i = 0; i < names.size(); ++i)
    {
        const QString number = names[i].number.trimmed();
        if (number.isEmpty() && previousIsNumbered)
        {
            continue;
        }

        factory << PDFInteger(i);
        factory.beginDictionary();
        if (number.isEmpty())
        {
            factory.beginDictionaryItem("S");
            factory << WrapName("D");
            factory.endDictionaryItem();
            if (i > 0)
            {
                factory.beginDictionaryItem("St");
                factory << PDFInteger(i + 1);
                factory.endDictionaryItem();
            }
        }
        else
        {
            factory.beginDictionaryItem("P");
            factory << number;
            factory.endDictionaryItem();
        }
        factory.endDictionary();
        previousIsNumbered = number.isEmpty();
    }

    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();

    // New object - the old number tree is replaced, not merged with the new one
    const PDFObjectReference pageLabelsReference = builder->addObject(factory.takeObject());

    factory.beginDictionary();
    factory.beginDictionaryItem("PageLabels");
    factory << pageLabelsReference;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->mergeTo(builder->getCatalogReference(), factory.takeObject());
}

void PDFSheetNames::writeBookmarks(PDFDocumentBuilder* builder, const PDFDocument* document, const SheetNames& names, BookmarkMode mode)
{
    const PDFCatalog* catalog = document->getCatalog();

    std::vector<QSharedPointer<PDFOutlineItem>> items;
    std::vector<PDFInteger> itemPages;
    for (size_t i = 0; i < names.size(); ++i)
    {
        const PDFPage* page = catalog->getPage(i);
        const QString name = names[i].getName();
        if (!page || name.isEmpty())
        {
            continue;
        }

        QSharedPointer<PDFOutlineItem> item(new PDFOutlineItem());
        item->setTitle(name);
        item->setAction(PDFActionPtr(new PDFActionGoTo(PDFDestination::createFit(page->getPageReference()), PDFDestination())));
        items.push_back(std::move(item));
        itemPages.push_back(PDFInteger(i));
    }

    if (items.empty())
    {
        return;
    }

    QSharedPointer<PDFOutlineItem> root;
    const PDFOutlineItem* existingRoot = catalog->getOutlineRootPtr().get();
    if (mode == BookmarkMode::InFront && existingRoot)
    {
        root = existingRoot->clone();

        // Sheet bookmarks written before are replaced by the new ones
        for (size_t i = root->getChildCount(); i-- > 0;)
        {
            const PDFOutlineItem* child = root->getChild(i);
            const PDFInteger pageIndex = getDestinationPageIndex(document, child);
            if (pageIndex < 0 || size_t(pageIndex) >= names.size() || child->getChildCount() > 0 ||
                std::find(itemPages.cbegin(), itemPages.cend(), pageIndex) == itemPages.cend())
            {
                continue;
            }

            const SheetName& name = names[pageIndex];
            const QString title = child->getTitle().simplified();
            const bool isSameNumber = !name.number.isEmpty() && (title.compare(name.number, Qt::CaseInsensitive) == 0 || title.startsWith(name.number + QChar(' '), Qt::CaseInsensitive));
            if (isSameNumber || title.compare(name.getName(), Qt::CaseInsensitive) == 0)
            {
                root->removeChild(i);
            }
        }
    }
    else
    {
        root.reset(new PDFOutlineItem());
    }

    for (size_t i = 0; i < items.size(); ++i)
    {
        root->insertChild(i, items[i]);
    }

    builder->setOutline(root.data());
}

void PDFSheetNames::apply(PDFDocumentBuilder* builder, const PDFDocument* document, const SheetNames& names, const Settings& settings)
{
    if (!builder || !document)
    {
        return;
    }

    const bool hasNumber = std::any_of(names.cbegin(), names.cend(), [](const SheetName& name) { return !name.number.trimmed().isEmpty(); });
    if (settings.setPageLabels && hasNumber)
    {
        writePageLabels(builder, names);
    }

    if (settings.bookmarkMode != BookmarkMode::Keep)
    {
        writeBookmarks(builder, document, names, settings.bookmarkMode);
    }
}

}   // namespace pdf
