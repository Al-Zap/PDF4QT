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

#include "pdftextlayoutgenerator.h"
#include "pdfsheetreplace.h"
#include "pdfdbgheap.h"

#include <QLineF>

#include <cmath>

namespace pdf
{

PDFTextLayout PDFTextLayoutGenerator::createTextLayout()
{
    m_textLayout.perform();
    m_textLayout.optimize();
    return qMove(m_textLayout);
}

void PDFTextLayoutGenerator::addDrawingAnnotationText()
{
    const PDFPage* page = getPage();
    const PDFDocument* document = getDocument();
    if (!page || !document)
    {
        return;
    }

    // Directions of the displayed page in the page space (the page is rotated
    // clockwise by /Rotate for displaying)
    QPointF right(1.0, 0.0);
    QPointF up(0.0, 1.0);
    switch (page->getPageRotation())
    {
        case PageRotation::None:
            break;
        case PageRotation::Rotate90:
            right = QPointF(0.0, 1.0);
            up = QPointF(-1.0, 0.0);
            break;
        case PageRotation::Rotate180:
            right = QPointF(-1.0, 0.0);
            up = QPointF(0.0, -1.0);
            break;
        case PageRotation::Rotate270:
            right = QPointF(0.0, -1.0);
            up = QPointF(1.0, 0.0);
            break;
    }

    PDFDocumentDataLoaderDecorator loader(document);
    for (const PDFObjectReference& annotationReference : page->getAnnotations())
    {
        const PDFDictionary* annotationDictionary = document->getDictionaryFromObject(document->getObjectByReference(annotationReference));
        if (!annotationDictionary || !PDFSheetReplace::isDrawingAnnotation(&document->getStorage(), annotationDictionary))
        {
            continue;
        }

        QString text = loader.readTextStringFromDictionary(annotationDictionary, "Contents", QString()).simplified();
        const QRectF rectangle = loader.readRectangle(annotationDictionary->get("Rect"), QRectF()).normalized();
        if (text.isEmpty() || rectangle.isEmpty())
        {
            continue;
        }

        const PDFReal extentRight = std::abs(rectangle.width() * right.x()) + std::abs(rectangle.height() * right.y());
        const PDFReal extentUp = std::abs(rectangle.width() * up.x()) + std::abs(rectangle.height() * up.y());

        // A character of the SHX fonts is about 0.7 of the height wide, the text reads
        // in the direction, in which the rectangle has the proportions of the text
        const PDFReal expectedAspect = 0.7 * text.size();
        const PDFReal horizontalError = std::abs(std::log((extentRight / extentUp) / expectedAspect));
        const PDFReal verticalError = std::abs(std::log((extentUp / extentRight) / expectedAspect));
        const bool isVertical = verticalError < horizontalError;

        auto addLine = [this](const QString& line, QPointF start, QPointF direction, QPointF normal, PDFReal advance, PDFReal height)
        {
            const PDFReal angle = qRound(QLineF(QPointF(0.0, 0.0), direction).angle());

            for (int i = 0; i < line.size(); ++i)
            {
                const QPointF bottomLeft = start + direction * (advance * i);
                if (line[i].isSpace())
                {
                    continue;
                }

                TextCharacter character;
                character.character = line[i];
                character.position = bottomLeft;
                character.angle = angle;
                character.fontSize = height;
                character.advance = advance;
                character.boundingBox = PDFTextBoundingBox(PDFTextBoundingBox::Points{ bottomLeft,
                                                                                       bottomLeft + direction * advance,
                                                                                       bottomLeft + direction * advance + normal * height,
                                                                                       bottomLeft + normal * height });
                m_textLayout.addCharacter(qMove(character));
            }
        };

        // A note of more lines (multiline text of AutoCAD) is one annotation with the
        // rectangle around all lines. Its rectangle has the proportions of the text in
        // neither direction, it is too short for them. The lines are not known, the words are wrapped into the
        // number of lines estimated from the rectangle, so they lie about over the words
        // of the drawing (as one line, the characters were thin bars next to the note).
        constexpr PDFReal CHARACTER_ASPECT = 0.7;
        constexpr PDFReal LINE_SPACING = 1.5;
        const QStringList words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        const PDFReal rectangleAspect = std::max(extentRight, extentUp) / std::min(extentRight, extentUp);
        if (words.size() > 1 && rectangleAspect * 4.0 < expectedAspect)
        {
            const PDFReal estimatedLineCount = std::sqrt(CHARACTER_ASPECT * text.size() * extentUp / (LINE_SPACING * extentRight));
            const qsizetype lineCount = qBound(qsizetype(2), qsizetype(qRound(estimatedLineCount)), qsizetype(words.size()));

            // The narrowest wrapping with at most the estimated number of the lines
            QStringList lines;
            for (qsizetype lineLength = (text.size() + lineCount - 1) / lineCount; lineLength <= text.size(); ++lineLength)
            {
                lines.clear();
                QString line;
                for (const QString& word : words)
                {
                    if (!line.isEmpty() && line.size() + 1 + word.size() > lineLength)
                    {
                        lines << line;
                        line.clear();
                    }

                    if (!line.isEmpty())
                    {
                        line += QLatin1Char(' ');
                    }
                    line += word;
                }
                lines << line;

                if (lines.size() <= lineCount)
                {
                    break;
                }
            }

            qsizetype longestLine = 1;
            for (const QString& line : lines)
            {
                longestLine = qMax(longestLine, line.size());
            }

            const PDFReal lineHeight = extentUp / lines.size();
            const PDFReal characterHeight = lineHeight / LINE_SPACING;
            const PDFReal advance = extentRight / longestLine;
            const QPointF topLeft = rectangle.center() - right * (extentRight * 0.5) + up * (extentUp * 0.5);

            for (qsizetype i = 0; i < lines.size(); ++i)
            {
                const QPointF start = topLeft - up * (lineHeight * (i + 1) - (lineHeight - characterHeight) * 0.5);
                addLine(lines[i], start, right, up, advance, characterHeight);
            }

            continue;
        }

        const QPointF direction = isVertical ? up : right;
        const QPointF normal = isVertical ? -right : up;
        const PDFReal length = isVertical ? extentUp : extentRight;
        const PDFReal height = isVertical ? extentRight : extentUp;

        // Start of the text is the corner of the rectangle at the beginning of the
        // text and at its bottom
        const QPointF start = rectangle.center() - direction * (length * 0.5) - normal * (height * 0.5);
        addLine(text, start, direction, normal, length / text.size(), height);
    }
}

bool PDFTextLayoutGenerator::isContentSuppressedByOC(PDFObjectReference ocgOrOcmd)
{
    if (m_features.testFlag(PDFRenderer::IgnoreOptionalContent))
    {
        return false;
    }

    return PDFPageContentProcessor::isContentSuppressedByOC(ocgOrOcmd);
}

bool PDFTextLayoutGenerator::isContentKindSuppressed(ContentKind kind) const
{
    switch (kind)
    {
        case ContentKind::Shapes:
        case ContentKind::Text:
        case ContentKind::Images:
        case ContentKind::Shading:
            return true;

        case ContentKind::Tiling:
            return false; // Tiling can have text

        case ContentKind::Forms:
            return false; // Forms can have text

        default:
        {
            Q_ASSERT(false);
            break;
        }
    }

    return false;
}

void PDFTextLayoutGenerator::performOutputCharacter(const PDFTextCharacterInfo& info)
{
    if (!isContentSuppressed() && !info.character.isSpace())
    {
        m_textLayout.addCharacter(info);
    }
}

}   // namespace pdf
