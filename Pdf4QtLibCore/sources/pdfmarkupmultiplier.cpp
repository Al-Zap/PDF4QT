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

#include "pdfmarkupmultiplier.h"
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfsequence.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"

#include <QLineF>

#include <algorithm>
#include <cmath>

namespace pdf
{

PDFReal PDFMarkupMultiplier::getLength(const QPolygonF& path)
{
    PDFReal length = 0.0;
    for (qsizetype i = 1; i < path.size(); ++i)
    {
        length += QLineF(path[i - 1], path[i]).length();
    }
    return length;
}

QPointF PDFMarkupMultiplier::getPointAtDistance(const QPolygonF& path, PDFReal distance)
{
    if (path.isEmpty())
    {
        return QPointF();
    }

    if (distance <= 0.0)
    {
        return path.front();
    }

    PDFReal remaining = distance;
    for (qsizetype i = 1; i < path.size(); ++i)
    {
        const QLineF segment(path[i - 1], path[i]);
        const PDFReal segmentLength = segment.length();
        if (remaining <= segmentLength && segmentLength > 0.0)
        {
            return segment.pointAt(remaining / segmentLength);
        }
        remaining -= segmentLength;
    }

    return path.back();
}

std::vector<QPointF> PDFMarkupMultiplier::getPathPositions(const QPolygonF& path, const PathSettings& settings, bool* isTruncated)
{
    std::vector<QPointF> positions;
    if (isTruncated)
    {
        *isTruncated = false;
    }

    const PDFReal length = getLength(path);
    if (path.size() < 2 || !(length > 0.0))
    {
        return positions;
    }

    std::vector<PDFReal> distances;
    bool truncated = false;

    switch (settings.distribution)
    {
        case Distribution::Spacing:
        {
            if (!(settings.spacing > 0.0) || !std::isfinite(settings.spacing))
            {
                return positions;
            }

            // A copy, which would lie at the end of the path up to a rounding
            // error (path drawn exactly 10 x 120 ft long), must not be lost
            const PDFReal tolerance = length * 1e-9;
            const PDFReal firstIndex = settings.includeStart ? 0.0 : 1.0;
            const PDFReal steps = std::floor((length + tolerance) / settings.spacing);
            const PDFReal count = steps - firstIndex + 1.0;
            if (count > PDFReal(MAXIMAL_COPY_COUNT))
            {
                truncated = true;
            }

            const size_t positionCount = count > 0.0 ? size_t(qMin(count, PDFReal(MAXIMAL_COPY_COUNT))) : 0;
            for (size_t i = 0; i < positionCount; ++i)
            {
                distances.push_back(qMin((firstIndex + PDFReal(i)) * settings.spacing, length));
            }
            break;
        }

        case Distribution::Count:
        {
            if (settings.count <= 0)
            {
                return positions;
            }

            size_t count = size_t(settings.count);
            if (count > MAXIMAL_COPY_COUNT)
            {
                count = MAXIMAL_COPY_COUNT;
                truncated = true;
            }

            if (settings.includeStart)
            {
                // From the start to the end of the path, a single copy at the start
                for (size_t i = 0; i < count; ++i)
                {
                    distances.push_back(count > 1 ? length * PDFReal(i) / PDFReal(count - 1) : 0.0);
                }
            }
            else
            {
                // The start belongs to the original markup, the last copy is at the end
                for (size_t i = 1; i <= count; ++i)
                {
                    distances.push_back(length * PDFReal(i) / PDFReal(count));
                }
            }
            break;
        }
    }

    positions.reserve(distances.size());
    for (const PDFReal distance : distances)
    {
        positions.push_back(getPointAtDistance(path, distance));
    }

    if (isTruncated)
    {
        *isTruncated = truncated;
    }

    return positions;
}

std::vector<QPointF> PDFMarkupMultiplier::getGridOffsets(const GridSettings& settings, bool* isTruncated)
{
    std::vector<QPointF> offsets;
    if (isTruncated)
    {
        *isTruncated = false;
    }

    if (settings.rows <= 0 || settings.columns <= 0)
    {
        return offsets;
    }

    for (int row = 0; row < settings.rows; ++row)
    {
        for (int column = 0; column < settings.columns; ++column)
        {
            if (row == 0 && column == 0)
            {
                // The original markup
                continue;
            }

            if (offsets.size() == MAXIMAL_COPY_COUNT)
            {
                if (isTruncated)
                {
                    *isTruncated = true;
                }
                return offsets;
            }

            offsets.push_back(settings.columnStep * PDFReal(column) + settings.rowStep * PDFReal(row));
        }
    }

    return offsets;
}

std::vector<QPointF> PDFMarkupMultiplier::getOffsets(const std::vector<QPointF>& positions, const QPointF& anchor)
{
    std::vector<QPointF> offsets;
    offsets.reserve(positions.size());
    for (const QPointF& position : positions)
    {
        offsets.push_back(position - anchor);
    }
    return offsets;
}

QRectF PDFMarkupMultiplier::getBoundingRectangle(const PDFObjectStorage* storage, const std::vector<PDFObjectReference>& annotations)
{
    QRectF boundingRectangle;
    if (!storage)
    {
        return boundingRectangle;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    for (const PDFObjectReference& annotation : annotations)
    {
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObjectByReference(annotation));
        if (!dictionary)
        {
            continue;
        }

        const QRectF rectangle = loader.readRectangle(dictionary->get("Rect"), QRectF()).normalized();
        if (rectangle.isValid())
        {
            boundingRectangle = boundingRectangle.united(rectangle);
        }
    }

    return boundingRectangle;
}

bool PDFMarkupMultiplier::canMultiply(const PDFObjectStorage* storage, PDFObjectReference annotation)
{
    if (!storage || !annotation.isValid() || !storage->getDictionaryFromObject(storage->getObjectByReference(annotation)))
    {
        return false;
    }

    const PDFAnnotationPtr parsedAnnotation = PDFAnnotation::parse(storage, annotation);
    return parsedAnnotation && PDFAnnotationManipulator::isTransformable(parsedAnnotation->getType());
}

std::vector<PDFObjectReference> PDFMarkupMultiplier::createCopies(PDFDocumentBuilder* builder,
                                                                  PDFObjectReference page,
                                                                  const std::vector<PDFObjectReference>& annotations,
                                                                  const std::vector<QPointF>& offsets)
{
    std::vector<PDFObjectReference> copies;
    if (!builder || !page.isValid())
    {
        return copies;
    }

    std::vector<PDFObjectReference> sources;
    for (const PDFObjectReference& annotation : annotations)
    {
        if (canMultiply(builder->getStorage(), annotation))
        {
            sources.push_back(annotation);
        }
    }

    // Markups grouped with another one are copied (and moved) together with it
    std::vector<PDFObjectReference> replies;
    for (const PDFObjectReference& annotation : sources)
    {
        const std::vector<PDFObjectReference> annotationReplies = PDFAnnotationManipulator::getReplies(builder->getStorage(), page, annotation);
        replies.insert(replies.end(), annotationReplies.cbegin(), annotationReplies.cend());
    }
    std::erase_if(sources, [&replies](PDFObjectReference annotation) { return std::find(replies.cbegin(), replies.cend(), annotation) != replies.cend(); });

    copies.reserve(sources.size() * offsets.size());
    for (const QPointF& offset : offsets)
    {
        for (const PDFObjectReference& annotation : sources)
        {
            const PDFObjectReference copy = PDFAnnotationManipulator::copyAnnotation(builder, annotation, page);
            if (!copy.isValid())
            {
                continue;
            }

            if (!offset.isNull())
            {
                const QTransform translation = QTransform::fromTranslate(offset.x(), offset.y());
                PDFAnnotationManipulator::transformAnnotation(builder, copy, translation);
                for (const PDFObjectReference& reply : PDFAnnotationManipulator::getReplies(builder->getStorage(), page, copy))
                {
                    PDFAnnotationManipulator::transformAnnotation(builder, reply, translation);
                }
            }
            copies.push_back(copy);
        }
    }

    // Numbered tags count up
    PDFSequenceLibrary::renumberCopies(builder, copies);
    return copies;
}

}   // namespace pdf
