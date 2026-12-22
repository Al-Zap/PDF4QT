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

#include "pdfformfielddetector.h"
#include "pdftextlayoutgenerator.h"
#include "pdfdocument.h"
#include "pdfcatalog.h"
#include "pdfpage.h"

#include <QRegularExpression>

#include <algorithm>

namespace pdf
{

/// Collects text and paths of a page
class PDFFormFieldDetectorContentReader : public PDFTextLayoutGenerator
{
    using BaseClass = PDFTextLayoutGenerator;

public:
    using BaseClass::BaseClass;

    std::vector<QLineF> lines;
    std::vector<QRectF> boxes;

protected:
    virtual bool isContentKindSuppressed(ContentKind kind) const override
    {
        if (kind == ContentKind::Shapes)
        {
            return false;
        }
        return BaseClass::isContentKindSuppressed(kind);
    }

    virtual void performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule) override;
};

class PDFFormFieldDetectorHelper
{
public:
    PDFFormFieldDetectorHelper() = delete;

    struct TextRun
    {
        QString text;
        QRectF rect;
        PDFReal fontSize = 0.0;
        int line = 0;
    };

    struct Candidate
    {
        PDFFormFieldDesign design;
        int priority = 0;
    };

    static constexpr PDFReal LINE_TOLERANCE = 1.0;

    static bool isUnderscore(QChar character) { return character == QChar('_') || character == QChar(0xFF3F); }

    static bool isBoxCharacter(QChar character)
    {
        const char16_t code = character.unicode();
        return code == 0x2610 || code == 0x25A1 || code == 0x274F || code == 0x2750 || code == 0x25FB || code == 0x25FD || code == 0x2B1C;
    }

    static bool isWhite(const QColor& color) { return color.isValid() && color.lightness() > 245; }

    static PDFReal overlapRatio(const QRectF& a, const QRectF& b)
    {
        const QRectF intersection = a.intersected(b);
        if (intersection.isEmpty())
        {
            return 0.0;
        }
        const PDFReal smaller = qMin(a.width() * a.height(), b.width() * b.height());
        return smaller > 0.0 ? intersection.width() * intersection.height() / smaller : 0.0;
    }

    static std::vector<TextRun> createRuns(const std::vector<PDFFormFieldDetector::Character>& characters);
    static bool hasTextInside(const std::vector<PDFFormFieldDetector::Character>& characters, const QRectF& rect);
    static QString findLabel(const std::vector<TextRun>& runs, const QRectF& field, bool checkBox);
    static std::vector<QLineF> mergeLines(std::vector<QLineF> lines, bool horizontal);
    static void addTextField(std::vector<Candidate>& candidates, const QRectF& rect, const QString& label, PDFInteger pageIndex, int priority, bool allowMultiline);
};

void PDFFormFieldDetectorContentReader::performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule)
{
    Q_UNUSED(fillRule);

    if (text || (!stroke && !fill))
    {
        return;
    }

    const bool visibleStroke = stroke && !PDFFormFieldDetectorHelper::isWhite(getGraphicState()->getStrokeColor());
    const bool visibleFill = fill && !PDFFormFieldDetectorHelper::isWhite(getGraphicState()->getFillColor());
    if (!visibleStroke && !visibleFill)
    {
        return;
    }

    constexpr PDFReal epsilon = 0.6;
    constexpr PDFReal thin = 2.5;

    // Lines and boxes are compared with the text, which is in the page coordinates. Many
    // programs scale or flip the whole page, or draw it as a form.
    for (const QPolygonF& polygon : path.toSubpathPolygons(getCurrentWorldMatrix()))
    {
        if (polygon.size() < 2)
        {
            continue;
        }

        const QRectF bounds = polygon.boundingRect();

        // Axis aligned rectangle (4 corners, maybe closed by the fifth point)
        bool isRectangle = false;
        if (polygon.size() == 4 || polygon.size() == 5)
        {
            isRectangle = true;
            for (int i = 0; i < 4; ++i)
            {
                const QPointF& point = polygon[i];
                const bool onVerticalEdge = qAbs(point.x() - bounds.left()) < epsilon || qAbs(point.x() - bounds.right()) < epsilon;
                const bool onHorizontalEdge = qAbs(point.y() - bounds.top()) < epsilon || qAbs(point.y() - bounds.bottom()) < epsilon;
                isRectangle = isRectangle && onVerticalEdge && onHorizontalEdge;
            }
            if (polygon.size() == 5)
            {
                isRectangle = isRectangle && QLineF(polygon.front(), polygon.back()).length() < epsilon;
            }
        }

        if (isRectangle && bounds.width() > 0.0 && bounds.height() >= 0.0)
        {
            if (visibleFill && bounds.height() <= thin && bounds.width() > 4.0 * bounds.height())
            {
                // Thin filled rectangle - a horizontal line
                lines.emplace_back(bounds.left(), bounds.center().y(), bounds.right(), bounds.center().y());
                continue;
            }
            if (visibleFill && bounds.width() <= thin && bounds.height() > 4.0 * bounds.width())
            {
                lines.emplace_back(bounds.center().x(), bounds.top(), bounds.center().x(), bounds.bottom());
                continue;
            }
            if (visibleStroke && bounds.width() > thin && bounds.height() > thin)
            {
                boxes.push_back(bounds);

                // Edges of the boxes are lines too, so cells of tables can be
                // made of boxes and lines
                lines.emplace_back(bounds.topLeft(), bounds.topRight());
                lines.emplace_back(bounds.bottomLeft(), bounds.bottomRight());
                lines.emplace_back(bounds.topLeft(), bounds.bottomLeft());
                lines.emplace_back(bounds.topRight(), bounds.bottomRight());
                continue;
            }
        }

        if (!visibleStroke)
        {
            continue;
        }

        // Segments of a stroked path
        for (int i = 1; i < polygon.size(); ++i)
        {
            const QPointF& p1 = polygon[i - 1];
            const QPointF& p2 = polygon[i];
            if (qAbs(p1.y() - p2.y()) < epsilon && qAbs(p1.x() - p2.x()) > epsilon)
            {
                const PDFReal y = (p1.y() + p2.y()) * 0.5;
                lines.emplace_back(qMin(p1.x(), p2.x()), y, qMax(p1.x(), p2.x()), y);
            }
            else if (qAbs(p1.x() - p2.x()) < epsilon && qAbs(p1.y() - p2.y()) > epsilon)
            {
                const PDFReal x = (p1.x() + p2.x()) * 0.5;
                lines.emplace_back(x, qMin(p1.y(), p2.y()), x, qMax(p1.y(), p2.y()));
            }
        }
    }
}

std::vector<PDFFormFieldDetectorHelper::TextRun> PDFFormFieldDetectorHelper::createRuns(const std::vector<PDFFormFieldDetector::Character>& characters)
{
    std::map<int, std::vector<const PDFFormFieldDetector::Character*>> lines;
    for (const PDFFormFieldDetector::Character& character : characters)
    {
        if (!isUnderscore(character.character))
        {
            lines[character.line].push_back(&character);
        }
    }

    std::vector<TextRun> runs;
    for (auto& [lineIndex, lineCharacters] : lines)
    {
        std::sort(lineCharacters.begin(), lineCharacters.end(), [](const auto* l, const auto* r) { return l->rect.left() < r->rect.left(); });

        TextRun run;
        for (const PDFFormFieldDetector::Character* character : lineCharacters)
        {
            const PDFReal fontSize = qMax(character->fontSize, 1.0);
            if (!run.text.isEmpty())
            {
                const PDFReal gap = character->rect.left() - run.rect.right();
                if (gap > fontSize * 1.2 || qAbs(character->rect.center().y() - run.rect.center().y()) > fontSize)
                {
                    runs.push_back(run);
                    run = TextRun();
                }
                else if (gap > fontSize * 0.15)
                {
                    run.text += ' ';
                }
            }

            run.text += character->character;
            run.rect = run.rect.isNull() ? character->rect : run.rect.united(character->rect);
            run.fontSize = qMax(run.fontSize, character->fontSize);
            run.line = lineIndex;
        }

        if (!run.text.isEmpty())
        {
            runs.push_back(run);
        }
    }

    return runs;
}

bool PDFFormFieldDetectorHelper::hasTextInside(const std::vector<PDFFormFieldDetector::Character>& characters, const QRectF& rect)
{
    const QRectF inner = rect.adjusted(1.0, 1.0, -1.0, -1.0);
    return std::any_of(characters.cbegin(), characters.cend(), [&inner](const PDFFormFieldDetector::Character& character)
    {
        return !isUnderscore(character.character) && inner.contains(character.rect.center());
    });
}

QString PDFFormFieldDetectorHelper::findLabel(const std::vector<TextRun>& runs, const QRectF& field, bool checkBox)
{
    const TextRun* best = nullptr;
    PDFReal bestDistance = std::numeric_limits<PDFReal>::infinity();

    auto verticalOverlap = [&field](const QRectF& rect)
    {
        const PDFReal overlap = qMin(rect.bottom(), field.bottom() + 2.0) - qMax(rect.top(), field.top() - 2.0);
        return overlap >= rect.height() * 0.4;
    };

    auto consider = [&](const TextRun& run, PDFReal distance, PDFReal limit)
    {
        if (distance >= -2.0 && distance <= limit && distance < bestDistance)
        {
            best = &run;
            bestDistance = distance;
        }
    };

    // Check box - label on the right side
    if (checkBox)
    {
        for (const TextRun& run : runs)
        {
            if (verticalOverlap(run.rect))
            {
                consider(run, run.rect.left() - field.right(), qMax(3.0 * run.fontSize, 20.0));
            }
        }
        if (best)
        {
            return best->text;
        }
    }

    // Label on the left side, on the same line
    for (const TextRun& run : runs)
    {
        if (verticalOverlap(run.rect))
        {
            consider(run, field.left() - run.rect.right(), qMax(6.0 * run.fontSize, 40.0));
        }
    }
    if (best)
    {
        return best->text;
    }

    // Label above the field (top of a box) or below the line
    for (const TextRun& run : runs)
    {
        const bool horizontalOverlap = run.rect.left() < field.right() && run.rect.right() > field.left() &&
                                       run.rect.left() >= field.left() - run.fontSize * 2.0;
        if (!horizontalOverlap)
        {
            continue;
        }

        consider(run, run.rect.top() - field.bottom(), run.fontSize * 1.5);
        consider(run, field.top() - run.rect.bottom(), run.fontSize * 1.5);
    }
    return best ? best->text : QString();
}

std::vector<QLineF> PDFFormFieldDetectorHelper::mergeLines(std::vector<QLineF> lines, bool horizontal)
{
    // Lines are normalized: horizontal from left to right, vertical from bottom to top
    std::vector<QLineF> filtered;
    for (const QLineF& line : lines)
    {
        const bool isHorizontal = qAbs(line.y1() - line.y2()) < LINE_TOLERANCE;
        const bool isVertical = qAbs(line.x1() - line.x2()) < LINE_TOLERANCE;
        if (horizontal && isHorizontal && !isVertical)
        {
            filtered.emplace_back(qMin(line.x1(), line.x2()), line.y1(), qMax(line.x1(), line.x2()), line.y1());
        }
        else if (!horizontal && isVertical && !isHorizontal)
        {
            filtered.emplace_back(line.x1(), qMin(line.y1(), line.y2()), line.x1(), qMax(line.y1(), line.y2()));
        }
    }

    auto position = [horizontal](const QLineF& line) { return horizontal ? line.y1() : line.x1(); };
    auto start = [horizontal](const QLineF& line) { return horizontal ? line.x1() : line.y1(); };
    auto end = [horizontal](const QLineF& line) { return horizontal ? line.x2() : line.y2(); };

    std::sort(filtered.begin(), filtered.end(), [&](const QLineF& l, const QLineF& r)
    {
        if (qAbs(position(l) - position(r)) >= LINE_TOLERANCE)
        {
            return position(l) < position(r);
        }
        return start(l) < start(r);
    });

    std::vector<QLineF> merged;
    for (const QLineF& line : filtered)
    {
        if (!merged.empty())
        {
            QLineF& last = merged.back();
            if (qAbs(position(last) - position(line)) < LINE_TOLERANCE && start(line) <= end(last) + 1.5)
            {
                const PDFReal newEnd = qMax(end(last), end(line));
                last = horizontal ? QLineF(last.x1(), last.y1(), newEnd, last.y1()) : QLineF(last.x1(), last.y1(), last.x1(), newEnd);
                continue;
            }
        }
        merged.push_back(line);
    }
    return merged;
}

void PDFFormFieldDetectorHelper::addTextField(std::vector<Candidate>& candidates, const QRectF& rect, const QString& label, PDFInteger pageIndex, int priority, bool allowMultiline)
{
    const QString lowerLabel = label.toLower();
    PDFFormFieldDesign::Type type = PDFFormFieldDesign::Type::Text;
    if (lowerLabel.contains(QLatin1String("signature")) || lowerLabel.contains(QLatin1String("sign here")))
    {
        type = PDFFormFieldDesign::Type::Signature;
    }

    PDFFormFieldDesign design = PDFFormFieldDetector::createDetectedField(type, pageIndex, rect, label);
    if (type == PDFFormFieldDesign::Type::Text)
    {
        design.multiline = allowMultiline && rect.height() >= 30.0;
        if (QRegularExpression("\\bdate\\b|\\bdob\\b").match(lowerLabel).hasMatch())
        {
            design.format = PDFFormFieldDesign::Format::Date;
        }
    }
    candidates.push_back({ design, priority });
}

PDFFormFieldDesign PDFFormFieldDetector::createDetectedField(PDFFormFieldDesign::Type type, PDFInteger pageIndex, const QRectF& rect, const QString& label)
{
    PDFFormFieldDesign design = PDFFormFieldDesign::createDefault(type);
    design.pageIndex = pageIndex;
    design.rect = rect;
    design.name = getNameFromLabel(label);
    design.tooltip = design.name;
    design.borderColor = QColor();
    design.backgroundColor = QColor();
    return design;
}

QString PDFFormFieldDetector::getNameFromLabel(const QString& label)
{
    QString name = label;
    name.remove(QRegularExpression("[_\\x{2610}\\x{25A1}\\x{274F}\\x{2750}\\x{25FB}\\x{25FD}\\x{2B1C}]"));
    name = name.simplified();
    while (!name.isEmpty() && (name.endsWith(':') || name.endsWith('*') || name.endsWith('#') || name.endsWith('-')))
    {
        name.chop(1);
        name = name.trimmed();
    }
    if (name.size() > 40)
    {
        name = name.left(40).trimmed();
    }
    return PDFFormDesigner::sanitizeName(name);
}

PDFFormFieldDetector::PageContent PDFFormFieldDetector::readPage(const PDFDocument* document,
                                                                 PDFInteger pageIndex,
                                                                 const PDFFontCache* fontCache,
                                                                 const PDFICCProfileCache* iccProfileCache,
                                                                 const PDFCMS* cms,
                                                                 const PDFOptionalContentActivity* optionalContentActivity,
                                                                 const PDFMeshQualitySettings& meshQualitySettings)
{
    PageContent content;
    const PDFPage* page = (document && pageIndex >= 0 && pageIndex < PDFInteger(document->getCatalog()->getPageCount())) ? document->getCatalog()->getPage(pageIndex) : nullptr;
    if (!page)
    {
        return content;
    }

    content.pageRect = page->getCropBox().isValid() ? page->getCropBox() : page->getMediaBox();

    PDFFormFieldDetectorContentReader reader(PDFRenderer::None, page, document, fontCache, iccProfileCache, cms, optionalContentActivity, QTransform(), meshQualitySettings);
    reader.processContents();
    content.lines = std::move(reader.lines);
    content.boxes = std::move(reader.boxes);

    const PDFTextLayout layout = reader.createTextLayout();
    int lineIndex = 0;
    for (const PDFTextBlock& block : layout.getTextBlocks())
    {
        for (const PDFTextLine& line : block.getLines())
        {
            for (const TextCharacter& character : line.getCharacters())
            {
                if (character.character.isSpace() || character.character.isNull())
                {
                    continue;
                }
                content.characters.push_back({ character.character, character.boundingBox.boundingRect().normalized(), character.fontSize, lineIndex });
            }
            ++lineIndex;
        }
    }

    for (PDFObjectReference widget : PDFFormDesigner::getWidgets(document, pageIndex))
    {
        PDFDocumentDataLoaderDecorator loader(&document->getStorage());
        const PDFDictionary* dictionary = document->getDictionaryFromObject(document->getObjectByReference(widget));
        if (dictionary)
        {
            content.occupiedAreas.push_back(loader.readRectangle(dictionary->get("Rect"), QRectF()).normalized());
        }
    }

    return content;
}

std::vector<PDFFormFieldDesign> PDFFormFieldDetector::detect(const PDFDocument* document,
                                                             PDFInteger pageIndex,
                                                             const PDFFontCache* fontCache,
                                                             const PDFICCProfileCache* iccProfileCache,
                                                             const PDFCMS* cms,
                                                             const PDFOptionalContentActivity* optionalContentActivity,
                                                             const PDFMeshQualitySettings& meshQualitySettings)
{
    return detect(readPage(document, pageIndex, fontCache, iccProfileCache, cms, optionalContentActivity, meshQualitySettings), pageIndex);
}

std::vector<PDFFormFieldDesign> PDFFormFieldDetector::detect(const PageContent& content, PDFInteger pageIndex)
{
    using Helper = PDFFormFieldDetectorHelper;
    std::vector<Helper::Candidate> candidates;

    const QRectF pageRect = content.pageRect.isValid() ? content.pageRect : QRectF(0, 0, 612, 792);
    const std::vector<Helper::TextRun> runs = Helper::createRuns(content.characters);
    const std::vector<QLineF> horizontalLines = Helper::mergeLines(content.lines, true);
    const std::vector<QLineF> verticalLines = Helper::mergeLines(content.lines, false);

    // 1. Box characters (check boxes typed as text)
    for (const Character& character : content.characters)
    {
        if (Helper::isBoxCharacter(character.character))
        {
            QRectF rect = character.rect;
            const PDFReal size = qMax(qMin(rect.width(), rect.height()), 6.0);
            rect = QRectF(rect.center().x() - size * 0.5, rect.center().y() - size * 0.5, size, size);
            const QString label = Helper::findLabel(runs, rect, true);
            candidates.push_back({ createDetectedField(PDFFormFieldDesign::Type::CheckBox, pageIndex, rect, label), 0 });
        }
    }

    // 2. Rectangles - drawn boxes and cells of the tables made of lines
    std::vector<QRectF> rectangles = content.boxes;
    for (size_t bottomIndex = 0; bottomIndex < horizontalLines.size(); ++bottomIndex)
    {
        const QLineF& bottom = horizontalLines[bottomIndex];

        // The nearest line above, which forms at least one cell with the bottom line
        for (size_t topIndex = bottomIndex + 1; topIndex < horizontalLines.size(); ++topIndex)
        {
            const QLineF& top = horizontalLines[topIndex];
            const PDFReal height = top.y1() - bottom.y1();
            if (height < 8.0)
            {
                continue;
            }
            if (height > 250.0)
            {
                break;
            }

            const PDFReal left = qMax(bottom.x1(), top.x1());
            const PDFReal right = qMin(bottom.x2(), top.x2());
            if (right - left < 10.0)
            {
                continue;
            }

            std::vector<PDFReal> positions;
            for (const QLineF& vertical : verticalLines)
            {
                if (vertical.x1() >= left - 1.5 && vertical.x1() <= right + 1.5 &&
                    vertical.y1() <= bottom.y1() + 1.5 && vertical.y2() >= top.y1() - 1.5)
                {
                    positions.push_back(vertical.x1());
                }
            }
            std::sort(positions.begin(), positions.end());

            bool hasCell = false;
            for (size_t i = 1; i < positions.size(); ++i)
            {
                if (positions[i] - positions[i - 1] >= 6.0)
                {
                    rectangles.emplace_back(positions[i - 1], bottom.y1(), positions[i] - positions[i - 1], height);
                    hasCell = true;
                }
            }

            if (hasCell)
            {
                break;
            }
        }
    }

    // Duplicate rectangles (a box is also found as a cell of its edges)
    std::vector<QRectF> uniqueRectangles;
    for (const QRectF& rect : rectangles)
    {
        const bool exists = std::any_of(uniqueRectangles.cbegin(), uniqueRectangles.cend(), [&rect](const QRectF& other)
        {
            return qAbs(rect.left() - other.left()) < 1.5 && qAbs(rect.right() - other.right()) < 1.5 &&
                   qAbs(rect.top() - other.top()) < 1.5 && qAbs(rect.bottom() - other.bottom()) < 1.5;
        });
        if (!exists)
        {
            uniqueRectangles.push_back(rect);
        }
    }

    for (const QRectF& rect : uniqueRectangles)
    {
        // Frames of the page and containers of other rectangles are not fields
        if (rect.width() > pageRect.width() * 0.8 && rect.height() > pageRect.height() * 0.4)
        {
            continue;
        }

        const bool isContainer = std::any_of(uniqueRectangles.cbegin(), uniqueRectangles.cend(), [&rect](const QRectF& other)
        {
            return other != rect && rect.adjusted(-0.5, -0.5, 0.5, 0.5).contains(other) && other.width() * other.height() < rect.width() * rect.height() * 0.9;
        });
        if (isContainer)
        {
            continue;
        }

        const PDFReal side = qMin(rect.width(), rect.height());
        const PDFReal longSide = qMax(rect.width(), rect.height());

        if (side >= 5.0 && longSide <= 20.0 && longSide <= side * 1.4)
        {
            if (!Helper::hasTextInside(content.characters, rect))
            {
                candidates.push_back({ createDetectedField(PDFFormFieldDesign::Type::CheckBox, pageIndex, rect, Helper::findLabel(runs, rect, true)), 1 });
            }
            continue;
        }

        if (rect.width() < 24.0 || rect.height() < 9.0)
        {
            continue;
        }

        const QRectF inner = rect.adjusted(1.0, 1.0, -1.0, -1.0);
        std::vector<const Character*> inside;
        for (const Character& character : content.characters)
        {
            if (!Helper::isUnderscore(character.character) && inner.contains(character.rect.center()))
            {
                inside.push_back(&character);
            }
        }

        if (inside.empty())
        {
            Helper::addTextField(candidates, inner, Helper::findLabel(runs, rect, false), pageIndex, 1, true);
            continue;
        }

        // A label in the upper part of the cell, the field is below it
        PDFReal lowestText = rect.bottom();
        PDFReal fontSize = 0.0;
        for (const Character* character : inside)
        {
            lowestText = qMin(lowestText, character->rect.top());
            fontSize = qMax(fontSize, character->fontSize);
        }

        const PDFReal freeHeight = lowestText - rect.top() - 1.0;
        if (freeHeight >= qMax(9.0, fontSize) && lowestText >= rect.top() + rect.height() * 0.4)
        {
            QString label;
            for (const Helper::TextRun& run : runs)
            {
                if (inner.contains(run.rect.center()))
                {
                    label = label.isEmpty() ? run.text : label + " " + run.text;
                }
            }

            const QRectF field(inner.left(), inner.top(), inner.width(), freeHeight);
            Helper::addTextField(candidates, field, label, pageIndex, 1, true);
        }
    }

    // 3. Runs of underscores
    {
        std::map<int, std::vector<const Character*>> lines;
        for (const Character& character : content.characters)
        {
            lines[character.line].push_back(&character);
        }

        for (auto& [lineIndex, lineCharacters] : lines)
        {
            Q_UNUSED(lineIndex);
            std::sort(lineCharacters.begin(), lineCharacters.end(), [](const auto* l, const auto* r) { return l->rect.left() < r->rect.left(); });

            QString label;
            QRectF labelRect;
            for (size_t i = 0; i < lineCharacters.size();)
            {
                if (!Helper::isUnderscore(lineCharacters[i]->character))
                {
                    const Character* character = lineCharacters[i];
                    if (!labelRect.isNull() && character->rect.left() - labelRect.right() > qMax(character->fontSize, 1.0) * 1.2)
                    {
                        label.clear();
                        labelRect = QRectF();
                    }
                    else if (!labelRect.isNull() && character->rect.left() - labelRect.right() > qMax(character->fontSize, 1.0) * 0.15)
                    {
                        label += ' ';
                    }
                    label += character->character;
                    labelRect = labelRect.isNull() ? character->rect : labelRect.united(character->rect);
                    ++i;
                    continue;
                }

                size_t j = i;
                QRectF runRect;
                PDFReal fontSize = 0.0;
                while (j < lineCharacters.size() && Helper::isUnderscore(lineCharacters[j]->character))
                {
                    runRect = runRect.isNull() ? lineCharacters[j]->rect : runRect.united(lineCharacters[j]->rect);
                    fontSize = qMax(fontSize, lineCharacters[j]->fontSize);
                    ++j;
                }

                if (j - i >= 3 && runRect.width() >= 15.0)
                {
                    fontSize = qMax(fontSize, 8.0);
                    const PDFReal bottom = runRect.top() - fontSize * 0.1;
                    const QRectF field(runRect.left(), bottom, runRect.width(), qBound(10.0, fontSize * 1.3, 18.0));
                    Helper::addTextField(candidates, field, label.isEmpty() ? Helper::findLabel(runs, field, false) : label, pageIndex, 2, false);
                }

                label.clear();
                labelRect = QRectF();
                i = j;
            }
        }
    }

    // 4. Lines to write on
    for (const QLineF& line : horizontalLines)
    {
        const PDFReal length = line.x2() - line.x1();
        if (length < 30.0 || length > pageRect.width() * 0.95)
        {
            continue;
        }

        // Edges of the boxes and cells are not lines to write on
        const bool isEdge = std::any_of(uniqueRectangles.cbegin(), uniqueRectangles.cend(), [&line](const QRectF& rect)
        {
            const bool onEdge = qAbs(line.y1() - rect.top()) < 1.5 || qAbs(line.y1() - rect.bottom()) < 1.5;
            return onEdge && line.x1() < rect.right() - 1.0 && line.x2() > rect.left() + 1.0;
        });
        if (isEdge)
        {
            continue;
        }

        // Free space above the line
        PDFReal available = 18.0;
        for (const Character& character : content.characters)
        {
            if (Helper::isUnderscore(character.character))
            {
                continue;
            }
            if (character.rect.right() > line.x1() + 1.0 && character.rect.left() < line.x2() - 1.0 && character.rect.bottom() > line.y1() - 1.0)
            {
                available = qMin(available, character.rect.top() - line.y1());
            }
        }
        for (const QLineF& other : horizontalLines)
        {
            if (other.y1() > line.y1() + 0.5 && other.x2() > line.x1() + 1.0 && other.x1() < line.x2() - 1.0)
            {
                available = qMin(available, other.y1() - line.y1());
            }
        }

        if (available < 9.0)
        {
            continue;
        }

        const QRectF field(line.x1(), line.y1() + 1.0, length, qMin(available - 1.0, 16.0));
        const QString label = Helper::findLabel(runs, field, false);
        if (label.isEmpty() && length > pageRect.width() * 0.6)
        {
            // Separator of the parts of the page
            continue;
        }

        Helper::addTextField(candidates, field, label, pageIndex, 3, false);
    }

    // 5. Labels followed by an empty space (a column of labels, or a label with a colon)
    {
        // A label next to a field found above belongs to that field
        const size_t foundCount = candidates.size();
        auto hasField = [&](const Helper::TextRun& run)
        {
            const PDFReal distance = qMax(run.fontSize, 1.0) * 1.5;
            const QRectF area = run.rect.adjusted(-distance, -distance, distance, distance);
            for (size_t i = 0; i < foundCount; ++i)
            {
                if (area.intersects(candidates[i].design.rect))
                {
                    return true;
                }
            }
            return false;
        };

        // Right margin of the page is assumed to be the same as the left margin of the text
        PDFReal textLeft = pageRect.right();
        for (const Helper::TextRun& run : runs)
        {
            textLeft = qMin(textLeft, run.rect.left());
        }
        const PDFReal marginRight = pageRect.right() - qMax(textLeft - pageRect.left(), 0.0);

        auto freeSpaceRight = [&](const Helper::TextRun& run) -> PDFReal
        {
            PDFReal limit = pageRect.right() - run.rect.right();
            const PDFReal bandBottom = run.rect.top() - 2.0;
            const PDFReal bandTop = run.rect.bottom() + 2.0;
            for (const Character& character : content.characters)
            {
                if (character.rect.left() > run.rect.right() + 0.5 && character.rect.bottom() > bandBottom && character.rect.top() < bandTop)
                {
                    limit = qMin(limit, character.rect.left() - run.rect.right());
                }
            }
            for (const QLineF& vertical : verticalLines)
            {
                if (vertical.x1() > run.rect.right() + 0.5 && vertical.y2() > bandBottom && vertical.y1() < bandTop)
                {
                    limit = qMin(limit, vertical.x1() - run.rect.right());
                }
            }
            for (const QRectF& box : content.boxes)
            {
                if (box.left() > run.rect.right() + 0.5 && box.bottom() > bandBottom && box.top() < bandTop)
                {
                    limit = qMin(limit, box.left() - run.rect.right());
                }
            }
            return limit;
        };

        std::vector<const Helper::TextRun*> labels;
        for (const Helper::TextRun& run : runs)
        {
            const QString text = run.text.trimmed();
            if (text.size() < 2 || text.size() > 40 || text.split(' ', Qt::SkipEmptyParts).size() > 6 || text.endsWith('.'))
            {
                continue;
            }
            if (!text.front().isLetter())
            {
                continue;
            }
            labels.push_back(&run);
        }

        std::vector<bool> used(labels.size(), false);
        for (size_t i = 0; i < labels.size(); ++i)
        {
            if (used[i])
            {
                continue;
            }

            std::vector<size_t> group = { i };
            for (size_t j = i + 1; j < labels.size(); ++j)
            {
                if (!used[j] && qAbs(labels[j]->rect.left() - labels[i]->rect.left()) < 2.0 && qAbs(labels[j]->fontSize - labels[i]->fontSize) < 0.5)
                {
                    group.push_back(j);
                }
            }

            const bool isColumn = group.size() >= 3;
            std::vector<size_t> accepted;
            if (isColumn)
            {
                accepted = group;
            }
            else if (labels[i]->text.trimmed().endsWith(':'))
            {
                accepted = { i };
            }

            for (size_t index : accepted)
            {
                used[index] = true;
            }
            accepted.erase(std::remove_if(accepted.begin(), accepted.end(), [&](size_t index) { return hasField(*labels[index]); }), accepted.end());

            if (accepted.empty())
            {
                continue;
            }

            PDFReal fieldLeft = 0.0;
            for (size_t index : accepted)
            {
                fieldLeft = qMax(fieldLeft, labels[index]->rect.right() + 8.0);
            }

            for (size_t index : accepted)
            {
                const Helper::TextRun* run = labels[index];
                const PDFReal free = freeSpaceRight(*run);
                const PDFReal right = qMin(run->rect.right() + free - 4.0, marginRight);
                if (right - fieldLeft < 60.0 || free < 100.0)
                {
                    continue;
                }

                const PDFReal height = qBound(12.0, run->fontSize * 1.8, 24.0);
                const PDFReal centerY = run->rect.center().y();
                const QRectF field(fieldLeft, centerY - height * 0.5, right - fieldLeft, height);
                Helper::addTextField(candidates, field, run->text, pageIndex, 4, false);
            }
        }
    }

    // Overlapping candidates - the candidate of the higher priority stays
    std::stable_sort(candidates.begin(), candidates.end(), [](const Helper::Candidate& l, const Helper::Candidate& r) { return l.priority < r.priority; });

    std::vector<PDFFormFieldDesign> result;
    for (const Helper::Candidate& candidate : candidates)
    {
        const QRectF& rect = candidate.design.rect;
        if (rect.width() < 4.0 || rect.height() < 4.0)
        {
            continue;
        }

        const bool occupied = std::any_of(content.occupiedAreas.cbegin(), content.occupiedAreas.cend(), [&rect](const QRectF& area) { return Helper::overlapRatio(rect, area) > 0.3; }) ||
                              std::any_of(result.cbegin(), result.cend(), [&rect](const PDFFormFieldDesign& design) { return Helper::overlapRatio(rect, design.rect) > 0.2; });
        if (!occupied)
        {
            result.push_back(candidate.design);
        }
    }

    // Order of the fields - from top to bottom, from left to right
    std::stable_sort(result.begin(), result.end(), [](const PDFFormFieldDesign& l, const PDFFormFieldDesign& r)
    {
        if (qAbs(l.rect.center().y() - r.rect.center().y()) > qMin(l.rect.height(), r.rect.height()) * 0.5)
        {
            return l.rect.center().y() > r.rect.center().y();
        }
        return l.rect.left() < r.rect.left();
    });

    return result;
}

}   // namespace pdf
