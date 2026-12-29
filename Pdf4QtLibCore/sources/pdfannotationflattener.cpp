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

#include "pdfannotationflattener.h"
#include "pdfannotation.h"
#include "pdfcatalog.h"
#include "pdfdocumentbuilder.h"
#include "pdfexception.h"
#include "pdfmarkuplegend.h"
#include "pdfocrtextlayerwriter.h"
#include "pdfoptimizer.h"
#include "pdfpage.h"

#include <QTransform>

#include <map>
#include <set>

#include "pdfdbgheap.h"

namespace pdf
{

/// Helper functions of the flattening of the markups
class PDFAnnotationFlattenerHelper
{
public:
    PDFAnnotationFlattenerHelper() = delete;

    /// Markup of the markups list, which will be flattened
    struct Candidate
    {
        PDFAnnotationFlattener::Kind kind = PDFAnnotationFlattener::None;
        PDFInteger pageIndex = -1;
    };

    /// Returns the markups of the document (from the markups list) on the selected
    /// pages, without the redaction marks
    static std::map<PDFObjectReference, Candidate> collect(const PDFDocument* document, const std::vector<PDFInteger>& pageIndices);

    /// Creates a content stream with the Length entry
    static PDFObject createContentStream(QByteArray content);

    /// Returns the decoded content of the page (a stream, or an array of streams)
    static QByteArray getDecodedContent(const PDFObjectStorage* storage, const PDFObject& contents);

    /// Returns the matrix, which "unrotates" the annotation with the flag NoRotate
    /// on a rotated page (the same matrix as PDFAnnotationManager uses to draw it)
    static QTransform getNoRotateMatrix(PageRotation rotation, const QRectF& annotationRectangle);

    /// Returns the number in the content stream
    static QByteArray formatNumber(PDFReal value);

    /// Returns a name, which is not a key of the dictionary
    static QByteArray createUniqueName(const PDFDictionaryBuilder& dictionary, const char* prefix, int& index);
};

std::map<PDFObjectReference, PDFAnnotationFlattenerHelper::Candidate> PDFAnnotationFlattenerHelper::collect(const PDFDocument* document, const std::vector<PDFInteger>& pageIndices)
{
    std::map<PDFObjectReference, Candidate> result;
    if (!document)
    {
        return result;
    }

    const std::set<PDFInteger> selectedPages(pageIndices.cbegin(), pageIndices.cend());
    const PDFObjectStorage* storage = &document->getStorage();
    PDFDocumentDataLoaderDecorator loader(document);

    for (const PDFMarkupsListItem& item : PDFMarkupsList::collect(document))
    {
        if (!selectedPages.empty() && !selectedPages.count(item.pageIndex))
        {
            continue;
        }

        // Redaction marks are not flattened, the content under them must be removed by the redaction
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObjectByReference(item.annotation));
        if (!dictionary || loader.readNameFromDictionary(dictionary, "Subtype") == "Redact")
        {
            continue;
        }

        result[item.annotation] = Candidate{ PDFAnnotationFlattener::getKind(item.kind), item.pageIndex };
    }

    // Legends and tables are not rows of the markups list, but they are placed on the sheet as stamps
    const PDFCatalog* catalog = document->getCatalog();
    for (size_t pageIndex = 0, pageCount = catalog->getPageCount(); pageIndex < pageCount; ++pageIndex)
    {
        if (!selectedPages.empty() && !selectedPages.count(PDFInteger(pageIndex)))
        {
            continue;
        }

        for (const PDFObjectReference& reference : catalog->getPage(pageIndex)->getAnnotations())
        {
            if (PDFMarkupLegend::isTable(storage->getDictionaryFromObject(storage->getObjectByReference(reference))))
            {
                result[reference] = Candidate{ PDFAnnotationFlattener::Stamps, PDFInteger(pageIndex) };
            }
        }
    }

    return result;
}

QByteArray PDFAnnotationFlattenerHelper::getDecodedContent(const PDFObjectStorage* storage, const PDFObject& contents)
{
    QByteArray content;
    auto appendStream = [storage, &content](const PDFObject& object)
    {
        const PDFObject streamObject = storage->getObject(object);
        if (!streamObject.isStream())
        {
            return;
        }

        try
        {
            content += storage->getDecodedStream(streamObject.getStream());
            content += '\n';
        }
        catch (const PDFException&)
        {
            // Damaged stream is rendered as an empty one
        }
    };

    if (contents.isArray())
    {
        const PDFArray* array = contents.getArray();
        for (size_t i = 0; i < array->getCount(); ++i)
        {
            appendStream(array->getItem(i));
        }
    }
    else
    {
        appendStream(contents);
    }
    return content;
}

PDFObject PDFAnnotationFlattenerHelper::createContentStream(QByteArray content)
{
    PDFDictionaryBuilder dictionary;
    dictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(content.size()));
    return PDFObject::createStream(PDFStream(std::move(dictionary), std::move(content)));
}

QTransform PDFAnnotationFlattenerHelper::getNoRotateMatrix(PageRotation rotation, const QRectF& annotationRectangle)
{
    PDFReal rotationAngle = 0.0;
    switch (rotation)
    {
        case PageRotation::Rotate90:
            rotationAngle = -90.0;
            break;

        case PageRotation::Rotate180:
            rotationAngle = -180.0;
            break;

        case PageRotation::Rotate270:
            rotationAngle = -270.0;
            break;

        default:
            return QTransform();
    }

    QTransform rotationMatrix;
    rotationMatrix.rotate(-rotationAngle);
    const QPointF topLeft = annotationRectangle.bottomLeft(); // y is upward in the page space
    const QPointF difference = topLeft - rotationMatrix.map(topLeft);

    QTransform matrix;
    matrix.translate(difference.x(), difference.y());
    matrix.rotate(-rotationAngle);
    return matrix;
}

QByteArray PDFAnnotationFlattenerHelper::formatNumber(PDFReal value)
{
    if (qAbs(value) < 1e-9)
    {
        value = 0.0;
    }
    return QByteArray::number(value, 'f', 6);
}

QByteArray PDFAnnotationFlattenerHelper::createUniqueName(const PDFDictionaryBuilder& dictionary, const char* prefix, int& index)
{
    QByteArray name;
    do
    {
        name = QByteArray(prefix) + QByteArray::number(index++);
    }
    while (dictionary.hasKey(name));
    return name;
}

std::array<PDFAnnotationFlattener::Kind, PDFAnnotationFlattener::KIND_COUNT> PDFAnnotationFlattener::getKinds()
{
    return { Comments, Drawings, Stamps, Clouds, Measurements, Counts };
}

size_t PDFAnnotationFlattener::getKindIndex(Kind kind)
{
    const auto kinds = getKinds();
    for (size_t i = 0; i < kinds.size(); ++i)
    {
        if (kinds[i] == kind)
        {
            return i;
        }
    }

    Q_ASSERT(false);
    return 0;
}

QString PDFAnnotationFlattener::getKindName(Kind kind)
{
    switch (kind)
    {
        case Comments:
            return PDFTranslationContext::tr("Comments and text");
        case Drawings:
            return PDFTranslationContext::tr("Drawings");
        case Stamps:
            return PDFTranslationContext::tr("Stamps and tables");
        case Clouds:
            return PDFTranslationContext::tr("Revision clouds");
        case Measurements:
            return PDFTranslationContext::tr("Measurements");
        case Counts:
            return PDFTranslationContext::tr("Fixture count markers");
        default:
            break;
    }

    Q_ASSERT(false);
    return QString();
}

QString PDFAnnotationFlattener::getKindDescription(Kind kind)
{
    switch (kind)
    {
        case Comments:
            return PDFTranslationContext::tr("Sticky notes, text boxes, callouts, typewriter text, highlights, underlines and strikeouts");
        case Drawings:
            return PDFTranslationContext::tr("Lines, arrows, rectangles, ellipses, polygons, polylines and freehand drawings");
        case Stamps:
            return PDFTranslationContext::tr("Stamps, custom stamps, lighting tables and count legends");
        case Clouds:
            return PDFTranslationContext::tr("Cloudy rectangles, ellipses and polygons");
        case Measurements:
            return PDFTranslationContext::tr("Measured lengths, perimeters, areas and angles");
        case Counts:
            return PDFTranslationContext::tr("Markers of the fixture count");
        default:
            break;
    }

    Q_ASSERT(false);
    return QString();
}

QString PDFAnnotationFlattener::getKindId(Kind kind)
{
    switch (kind)
    {
        case Comments:
            return QStringLiteral("comments");
        case Drawings:
            return QStringLiteral("drawings");
        case Stamps:
            return QStringLiteral("stamps");
        case Clouds:
            return QStringLiteral("clouds");
        case Measurements:
            return QStringLiteral("measurements");
        case Counts:
            return QStringLiteral("counts");
        default:
            break;
    }

    Q_ASSERT(false);
    return QString();
}

PDFAnnotationFlattener::Kind PDFAnnotationFlattener::getKind(PDFMarkupKind kind)
{
    switch (kind)
    {
        case PDFMarkupKind::Note:
        case PDFMarkupKind::TextBox:
        case PDFMarkupKind::Callout:
        case PDFMarkupKind::Typewriter:
        case PDFMarkupKind::TextMarkup:
        case PDFMarkupKind::Other:
            return Comments;

        case PDFMarkupKind::Line:
        case PDFMarkupKind::Arrow:
        case PDFMarkupKind::Rectangle:
        case PDFMarkupKind::Ellipse:
        case PDFMarkupKind::Polygon:
        case PDFMarkupKind::Polyline:
        case PDFMarkupKind::Ink:
            return Drawings;

        case PDFMarkupKind::Stamp:
            return Stamps;

        case PDFMarkupKind::Cloud:
            return Clouds;

        case PDFMarkupKind::Length:
        case PDFMarkupKind::Area:
        case PDFMarkupKind::Angle:
            return Measurements;

        case PDFMarkupKind::Count:
            return Counts;
    }

    return Comments;
}

PDFAnnotationFlattener::KindCounts PDFAnnotationFlattener::countMarkups(const PDFDocument* document, const std::vector<PDFInteger>& pageIndices)
{
    KindCounts counts = { };
    for (const auto& item : PDFAnnotationFlattenerHelper::collect(document, pageIndices))
    {
        ++counts[getKindIndex(item.second.kind)];
    }
    return counts;
}

PDFAnnotationFlattener::Result PDFAnnotationFlattener::flatten(const PDFDocument* document, Kinds kinds, const std::vector<PDFInteger>& pageIndices)
{
    Result result;
    if (!document)
    {
        return result;
    }

    result.document = *document;

    // Markups to be drawn into the pages
    std::map<PDFObjectReference, PDFAnnotationFlattenerHelper::Candidate> flattened;
    for (const auto& item : PDFAnnotationFlattenerHelper::collect(document, pageIndices))
    {
        if (kinds.testFlag(item.second.kind))
        {
            flattened.insert(item);
        }
    }

    if (flattened.empty())
    {
        return result;
    }

    const PDFObjectStorage* originalStorage = &document->getStorage();
    PDFDocumentDataLoaderDecorator originalLoader(document);
    const PDFCatalog* catalog = document->getCatalog();
    const size_t pageCount = catalog->getPageCount();

    // Annotations grouped with a flattened markup (RT = Group) are drawn with it,
    // replies to the removed annotations (also replies to the replies) and the popup
    // windows of the removed annotations are removed.
    std::set<PDFObjectReference> drawn;
    std::set<PDFObjectReference> removed;
    for (const auto& item : flattened)
    {
        drawn.insert(item.first);
    }

    struct PageAnnotation
    {
        PDFObjectReference reference;
        PDFObjectReference inReplyTo;
        PDFObjectReference parent;
        bool isGroup = false;
        bool isPopup = false;
    };

    std::vector<PageAnnotation> allAnnotations;
    for (size_t pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        for (const PDFObjectReference& reference : catalog->getPage(pageIndex)->getAnnotations())
        {
            const PDFDictionary* dictionary = originalStorage->getDictionaryFromObject(originalStorage->getObjectByReference(reference));
            if (!dictionary)
            {
                continue;
            }

            PageAnnotation annotation;
            annotation.reference = reference;
            annotation.inReplyTo = originalLoader.readReferenceFromDictionary(dictionary, "IRT");
            annotation.parent = originalLoader.readReferenceFromDictionary(dictionary, "Parent");
            annotation.isGroup = originalLoader.readNameFromDictionary(dictionary, "RT") == "Group";
            annotation.isPopup = originalLoader.readNameFromDictionary(dictionary, "Subtype") == "Popup";
            allAnnotations.push_back(annotation);
        }
    }

    bool isChanged = true;
    while (isChanged)
    {
        isChanged = false;
        for (const PageAnnotation& annotation : allAnnotations)
        {
            if (drawn.count(annotation.reference) || removed.count(annotation.reference))
            {
                continue;
            }

            const bool isParentGone = annotation.inReplyTo.isValid() && (drawn.count(annotation.inReplyTo) || removed.count(annotation.inReplyTo));
            if (isParentGone && annotation.isGroup && drawn.count(annotation.inReplyTo))
            {
                drawn.insert(annotation.reference);
                isChanged = true;
            }
            else if (isParentGone)
            {
                removed.insert(annotation.reference);
                isChanged = true;
            }
            else if (annotation.isPopup && annotation.parent.isValid() && (drawn.count(annotation.parent) || removed.count(annotation.parent)))
            {
                removed.insert(annotation.reference);
                isChanged = true;
            }
        }
    }

    PDFDocumentBuilder builder(document);

    // Resources are inheritable, after flattening of the page tree,
    // each page has its own resources, which we can extend.
    builder.flattenPageTree();

    // Each drawn markup must have an appearance stream
    for (const PDFObjectReference& reference : drawn)
    {
        PDFAnnotationPtr annotation = PDFAnnotation::parse(builder.getStorage(), reference);
        if (annotation && annotation->getAppearanceStreams().getAppearance(PDFAppeareanceStreams::Appearance::Normal, annotation->getAppearanceState()).isNull() &&
            annotation->getAppearanceStreams().getAppearance(PDFAppeareanceStreams::Appearance::Normal).isNull())
        {
            builder.updateAnnotationAppearanceStreams(reference, true);
        }
    }

    const PDFObjectStorage* storage = builder.getStorage();
    PDFDocumentDataLoaderDecorator loader(storage);
    const std::vector<PDFObjectReference> pageReferences = builder.getPages();

    for (size_t pageIndex = 0; pageIndex < pageReferences.size(); ++pageIndex)
    {
        const PDFObjectReference pageReference = pageReferences[pageIndex];

        // Objects are copied (the content is shared), because objects
        // in the storage can be relocated, when a new object is added.
        const PDFObject pageObject = storage->getObjectByReference(pageReference);
        const PDFDictionary* pageDictionary = storage->getDictionaryFromObject(pageObject);
        if (!pageDictionary)
        {
            continue;
        }

        const PageRotation pageRotation = pageIndex < pageCount ? catalog->getPage(pageIndex)->getPageRotation() : PageRotation::None;
        const std::vector<PDFObjectReference> annotations = loader.readReferenceArrayFromDictionary(pageDictionary, "Annots");
        std::vector<PDFObjectReference> keptAnnotations;
        keptAnnotations.reserve(annotations.size());

        PDFDictionaryBuilder xobjects;
        PDFDictionaryBuilder properties;
        if (const PDFDictionary* resourcesDictionary = storage->getDictionaryFromObject(pageDictionary->get("Resources")))
        {
            if (const PDFDictionary* xobjectDictionary = storage->getDictionaryFromObject(resourcesDictionary->get("XObject")))
            {
                xobjects = PDFDictionaryBuilder(*xobjectDictionary);
            }
            if (const PDFDictionary* propertiesDictionary = storage->getDictionaryFromObject(resourcesDictionary->get("Properties")))
            {
                properties = PDFDictionaryBuilder(*propertiesDictionary);
            }
        }

        QByteArray flattenedContent;
        bool isPageChanged = false;
        bool isPropertiesChanged = false;
        int xobjectIndex = 0;
        int propertiesIndex = 0;

        for (const PDFObjectReference annotationReference : annotations)
        {
            if (removed.count(annotationReference))
            {
                isPageChanged = true;
                ++result.removedCount;
                continue;
            }

            if (!drawn.count(annotationReference))
            {
                keptAnnotations.push_back(annotationReference);
                continue;
            }

            isPageChanged = true;

            PDFAnnotationPtr annotation = PDFAnnotation::parse(storage, annotationReference);
            if (!annotation)
            {
                ++result.removedCount;
                continue;
            }

            const PDFAnnotation::Flags flags = annotation->getFlags();
            if (flags.testFlag(PDFAnnotation::Hidden) || flags.testFlag(PDFAnnotation::NoView))
            {
                // Hidden markups are not visible, so they are simply removed
                ++result.removedCount;
                continue;
            }

            PDFObject appearance = annotation->getAppearanceStreams().getAppearance(PDFAppeareanceStreams::Appearance::Normal, annotation->getAppearanceState());
            if (appearance.isNull())
            {
                appearance = annotation->getAppearanceStreams().getAppearance(PDFAppeareanceStreams::Appearance::Normal);
            }

            PDFObjectReference appearanceReference = appearance.isReference() ? appearance.getReference() : PDFObjectReference();
            const PDFObject appearanceObject = storage->getObject(appearance);
            const PDFStream* appearanceStream = appearanceObject.isStream() ? appearanceObject.getStream() : nullptr;
            const QRectF annotationRectangle = annotation->getRectangle().normalized();
            if (!appearanceStream || annotationRectangle.isEmpty())
            {
                // A markup, which can't be drawn into the page, must not be lost
                keptAnnotations.push_back(annotationReference);
                continue;
            }

            const PDFDictionary* appearanceDictionary = appearanceStream->getDictionary();
            const QRectF boundingBox = loader.readRectangle(appearanceDictionary->get("BBox"), QRectF()).normalized();
            const QTransform formMatrix = loader.readMatrixFromDictionary(appearanceDictionary, "Matrix", QTransform());
            const QRectF transformedBoundingBox = formMatrix.mapRect(boundingBox);
            if (!boundingBox.isValid() || transformedBoundingBox.width() <= 0.0 || transformedBoundingBox.height() <= 0.0)
            {
                keptAnnotations.push_back(annotationReference);
                continue;
            }

            // Form XObject used in the page content must have the Type and Subtype entries
            // and it must be an indirect object, so we can refer to it from the resources.
            if (!appearanceReference.isValid() ||
                loader.readNameFromDictionary(appearanceDictionary, "Subtype") != "Form" ||
                loader.readNameFromDictionary(appearanceDictionary, "Type") != "XObject")
            {
                PDFDictionaryBuilder dictionary(*appearanceDictionary);
                dictionary.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
                dictionary.setEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Form"));
                PDFObject formObject = PDFObject::createStream(PDFStream(std::move(dictionary), QByteArray(*appearanceStream->getContent())));

                if (appearanceReference.isValid())
                {
                    builder.setObject(appearanceReference, std::move(formObject));
                }
                else
                {
                    appearanceReference = builder.addObject(std::move(formObject));
                }
            }

            // PDF 2.0, 12.5.5, Algorithm: appearance streams. Bounding box transformed
            // by the form matrix is mapped onto the annotation rectangle by matrix A.
            const PDFReal scaleX = annotationRectangle.width() / transformedBoundingBox.width();
            const PDFReal scaleY = annotationRectangle.height() / transformedBoundingBox.height();
            const PDFReal translateX = annotationRectangle.left() - transformedBoundingBox.left() * scaleX;
            const PDFReal translateY = annotationRectangle.bottom() - transformedBoundingBox.bottom() * scaleY;
            QTransform matrix(scaleX, 0.0, 0.0, scaleY, translateX, translateY);

            if (annotation->getEffectiveFlags().testFlag(PDFAnnotation::NoRotate))
            {
                matrix = matrix * PDFAnnotationFlattenerHelper::getNoRotateMatrix(pageRotation, annotationRectangle);
            }

            const QByteArray xobjectName = PDFAnnotationFlattenerHelper::createUniqueName(xobjects, "PDF4QT_FlatMarkup", xobjectIndex);
            xobjects.setEntry(PDFInplaceOrMemoryString(xobjectName), PDFObject::createReference(appearanceReference));

            // Markups hidden by the optional content stay hidden by the same optional content
            QByteArray optionalContentName;
            const PDFObjectReference optionalContent = annotation->getOptionalContent();
            if (optionalContent.isValid())
            {
                optionalContentName = PDFAnnotationFlattenerHelper::createUniqueName(properties, "PDF4QT_FlatOC", propertiesIndex);
                properties.setEntry(PDFInplaceOrMemoryString(optionalContentName), PDFObject::createReference(optionalContent));
                isPropertiesChanged = true;
                flattenedContent += "/OC /" + optionalContentName + " BDC\n";
            }

            flattenedContent += "q " + PDFAnnotationFlattenerHelper::formatNumber(matrix.m11()) + " " +
                                PDFAnnotationFlattenerHelper::formatNumber(matrix.m12()) + " " +
                                PDFAnnotationFlattenerHelper::formatNumber(matrix.m21()) + " " +
                                PDFAnnotationFlattenerHelper::formatNumber(matrix.m22()) + " " +
                                PDFAnnotationFlattenerHelper::formatNumber(matrix.dx()) + " " +
                                PDFAnnotationFlattenerHelper::formatNumber(matrix.dy()) + " cm /" + xobjectName + " Do Q\n";

            if (optionalContent.isValid())
            {
                flattenedContent += "EMC\n";
            }

            ++result.flattenedCount;
            auto it = flattened.find(annotationReference);
            if (it != flattened.cend())
            {
                ++result.flattenedKinds[getKindIndex(it->second.kind)];
            }
        }

        if (!isPageChanged)
        {
            continue;
        }

        PDFDictionaryBuilder newPageDictionary(*pageDictionary);

        if (keptAnnotations.empty())
        {
            newPageDictionary.removeEntry("Annots");
        }
        else
        {
            PDFArrayBuilder newAnnotations;
            for (const PDFObjectReference annotationReference : keptAnnotations)
            {
                newAnnotations.appendItem(PDFObject::createReference(annotationReference));
            }
            newPageDictionary.setEntry(PDFInplaceOrMemoryString("Annots"), PDFObject::createArray(std::move(newAnnotations)));
        }

        if (!flattenedContent.isEmpty())
        {
            PDFDictionaryBuilder resources;
            if (const PDFDictionary* resourcesDictionary = storage->getDictionaryFromObject(pageDictionary->get("Resources")))
            {
                resources = PDFDictionaryBuilder(*resourcesDictionary);
            }
            resources.setEntry(PDFInplaceOrMemoryString("XObject"), PDFObject::createDictionary(std::move(xobjects)));
            if (isPropertiesChanged)
            {
                resources.setEntry(PDFInplaceOrMemoryString("Properties"), PDFObject::createDictionary(std::move(properties)));
            }
            newPageDictionary.setEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createDictionary(std::move(resources)));

            // The original content is enclosed in q/Q, so the graphic state left by it
            // does not affect the flattened markups. The content need not be balanced: a "Q"
            // without its "q" gets an extra "q", the operators left open are closed.
            const PDFObject contentsObject = pageDictionary->get("Contents");
            const PDFObject dereferencedContents = storage->getObject(contentsObject);
            const PDFOCRTextLayerWriter::ContentBalance balance = PDFOCRTextLayerWriter::computeContentBalance(PDFAnnotationFlattenerHelper::getDecodedContent(storage, dereferencedContents));
            const int missingBeginCount = qMax(0, -balance.minimumGraphicStateDepth);
            const QByteArray beginContent = QByteArray("q\n").repeated(1 + missingBeginCount);
            const QByteArray endContent = "\n" + QByteArray("ET\n").repeated(qMax(0, balance.textObjectDepth)) +
                                          QByteArray("EMC\n").repeated(qMax(0, balance.markedContentDepth)) +
                                          QByteArray("Q\n").repeated(qMax(1, 1 + missingBeginCount + balance.graphicStateDepth));

            PDFArrayBuilder contents;
            contents.appendItem(PDFObject::createReference(builder.addObject(PDFAnnotationFlattenerHelper::createContentStream(beginContent))));
            if (dereferencedContents.isArray())
            {
                const PDFArray* array = dereferencedContents.getArray();
                for (size_t i = 0; i < array->getCount(); ++i)
                {
                    contents.appendItem(array->getItem(i));
                }
            }
            else if (contentsObject.isReference())
            {
                contents.appendItem(contentsObject);
            }
            else if (dereferencedContents.isStream())
            {
                contents.appendItem(PDFObject::createReference(builder.addObject(dereferencedContents)));
            }

            contents.appendItem(PDFObject::createReference(builder.addObject(PDFAnnotationFlattenerHelper::createContentStream(endContent + flattenedContent))));
            newPageDictionary.setEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createArray(std::move(contents)));
        }

        builder.setObject(pageReference, PDFObject::createDictionary(std::move(newPageDictionary)));
    }

    PDFDocument flattenedDocument = builder.build();

    // Removed annotations (with the texts of the comments and the replies) are
    // not referenced anymore, they must be removed from the file.
    PDFOptimizer optimizer(PDFOptimizer::RemoveUnusedObjects, nullptr);
    optimizer.setDocument(&flattenedDocument);
    optimizer.optimize();

    result.document = PDFDocument(optimizer.takeStorage(), flattenedDocument.getInfo()->version, QByteArray());
    return result;
}

QString PDFAnnotationFlattener::getKindsSummary(Kinds kinds)
{
    if ((kinds & AllKinds) == AllKinds)
    {
        return PDFTranslationContext::tr("All markups");
    }

    QStringList names;
    for (Kind kind : getKinds())
    {
        if (kinds.testFlag(kind))
        {
            switch (kind)
            {
                case Comments:
                    names << PDFTranslationContext::tr("comments");
                    break;
                case Drawings:
                    names << PDFTranslationContext::tr("drawings");
                    break;
                case Stamps:
                    names << PDFTranslationContext::tr("stamps");
                    break;
                case Clouds:
                    names << PDFTranslationContext::tr("clouds");
                    break;
                case Measurements:
                    names << PDFTranslationContext::tr("measurements");
                    break;
                case Counts:
                    names << PDFTranslationContext::tr("count markers");
                    break;
                default:
                    break;
            }
        }
    }

    if (names.isEmpty())
    {
        return PDFTranslationContext::tr("No markups");
    }

    QString summary = names.join(QStringLiteral(", "));
    summary[0] = summary[0].toUpper();
    return summary;
}

QStringList PDFAnnotationFlattener::toIds(Kinds kinds)
{
    QStringList ids;
    for (Kind kind : getKinds())
    {
        if (kinds.testFlag(kind))
        {
            ids << getKindId(kind);
        }
    }
    return ids;
}

PDFAnnotationFlattener::Kinds PDFAnnotationFlattener::fromIds(const QStringList& ids)
{
    Kinds kinds = None;
    for (Kind kind : getKinds())
    {
        if (ids.contains(getKindId(kind)))
        {
            kinds |= kind;
        }
    }
    return kinds;
}

}   // namespace pdf
