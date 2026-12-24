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

        const QPointF direction = isVertical ? up : right;
        const QPointF normal = isVertical ? -right : up;
        const PDFReal length = isVertical ? extentUp : extentRight;
        const PDFReal height = isVertical ? extentRight : extentUp;

        // Start of the text is the corner of the rectangle at the beginning of the
        // text and at its bottom
        QPointF start = rectangle.center() - direction * (length * 0.5) - normal * (height * 0.5);
        const PDFReal advance = length / text.size();
        const PDFReal angle = qRound(QLineF(QPointF(0.0, 0.0), direction).angle());

        for (int i = 0; i < text.size(); ++i)
        {
            const QPointF bottomLeft = start + direction * (advance * i);
            if (text[i].isSpace())
            {
                continue;
            }

            TextCharacter character;
            character.character = text[i];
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
