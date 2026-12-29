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

#include "pdfpagetransform.h"
#include "pdfannotationmanipulator.h"
#include "pdfconstants.h"
#include "pdfdocumentbuilder.h"
#include "pdfmeasure.h"
#include "pdfobjectutils.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrtextlayerwriter.h"
#include "pdfsheetreplace.h"

#include <QtMath>

#include <set>

namespace pdf
{

class PDFPageTransformHelper
{
public:
    PDFPageTransformHelper() = delete;

    static PDFObject createRectangle(const QRectF& rectangle)
    {
        const QRectF normalized = rectangle.normalized();
        PDFArrayBuilder array;
        array.setFixedSize(4);
        array.appendItem(PDFObject::createReal(normalized.left()));
        array.appendItem(PDFObject::createReal(normalized.top()));
        array.appendItem(PDFObject::createReal(normalized.right()));
        array.appendItem(PDFObject::createReal(normalized.bottom()));
        return PDFObject::createArray(std::move(array));
    }

    static PDFObject createArray(const std::vector<PDFObject>& items)
    {
        PDFArrayBuilder array;
        array.setFixedSize(items.size());
        for (const PDFObject& item : items)
        {
            array.appendItem(item);
        }
        return PDFObject::createArray(std::move(array));
    }

    static std::vector<PDFObject> getArrayItems(const PDFObjectStorage* storage, const PDFObject& object)
    {
        std::vector<PDFObject> items;
        const PDFObject& dereferenced = storage->getObject(object);
        if (dereferenced.isArray())
        {
            const PDFArray* array = dereferenced.getArray();
            items.assign(array->begin(), array->end());
        }
        return items;
    }

    static const PDFPage* getPage(const PDFDocument* document, PDFInteger pageIndex)
    {
        if (!document || pageIndex < 0 || pageIndex >= PDFInteger(document->getCatalog()->getPageCount()))
        {
            return nullptr;
        }
        return document->getCatalog()->getPage(pageIndex);
    }

    static QRectF getVisibleBox(const PDFPage* page)
    {
        const QRectF cropBox = page->getCropBox();
        return cropBox.isValid() ? cropBox : page->getMediaBox();
    }

    static QByteArray formatMatrix(const QTransform& matrix)
    {
        return PDFDocumentBuilder::formatPDFReal(matrix.m11()) + ' ' + PDFDocumentBuilder::formatPDFReal(matrix.m12()) + ' ' +
               PDFDocumentBuilder::formatPDFReal(matrix.m21()) + ' ' + PDFDocumentBuilder::formatPDFReal(matrix.m22()) + ' ' +
               PDFDocumentBuilder::formatPDFReal(matrix.dx()) + ' ' + PDFDocumentBuilder::formatPDFReal(matrix.dy()) + " cm\n";
    }

    static PDFObjectReference createStream(PDFDocumentBuilder* builder, const QByteArray& data)
    {
        PDFDictionaryBuilder streamDictionary;
        streamDictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(data.size()));
        return builder->addObject(PDFObject::createStream(PDFStream(std::move(streamDictionary), QByteArray(data))));
    }

    /// Moves the popup window to the transformed position (its size is kept)
    static void translatePopup(PDFDocumentBuilder* builder, PDFObjectReference popup, const QTransform& transform)
    {
        const PDFObjectStorage* storage = builder->getStorage();
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(PDFObject::createReference(popup));
        if (!dictionary)
        {
            return;
        }

        PDFDocumentDataLoaderDecorator loader(storage);
        const QRectF rectangle = loader.readRectangle(dictionary->get("Rect"), QRectF());
        if (!rectangle.isValid())
        {
            return;
        }

        const QPointF offset = transform.map(rectangle.center()) - rectangle.center();
        PDFDictionaryBuilder popupBuilder(*dictionary);
        popupBuilder.setEntry(PDFInplaceOrMemoryString("Rect"), createRectangle(rectangle.translated(offset)));
        builder->setObject(popup, PDFObject::createDictionary(std::move(popupBuilder)));
    }

    /// Writes the page labels with a new page inserted at the index
    static void insertPageLabel(PDFDocumentBuilder* builder, PDFInteger insertedIndex, PDFInteger oldPageCount, const QString& name)
    {
        const PDFObjectStorage* storage = builder->getStorage();
        const PDFDictionary* catalogDictionary = storage->getDictionaryFromObject(builder->getObjectByReference(builder->getCatalogReference()));
        if (!catalogDictionary)
        {
            return;
        }

        std::vector<std::pair<PDFInteger, PDFObject>> entries;
        if (catalogDictionary->hasKey("PageLabels"))
        {
            entries = PDFObjectUtils::readNumberTree(storage, catalogDictionary->get("PageLabels"));
            std::sort(entries.begin(), entries.end(), [](const auto& left, const auto& right) { return left.first < right.first; });
        }

        auto createDecimalLabel = [](PDFInteger startNumber)
        {
            PDFDictionaryBuilder label;
            label.addEntry(PDFInplaceOrMemoryString("S"), PDFObject::createName("D"));
            if (startNumber != 1)
            {
                label.addEntry(PDFInplaceOrMemoryString("St"), PDFObject::createInteger(startNumber));
            }
            return PDFObject::createDictionary(std::move(label));
        };

        if (entries.empty() || entries.front().first != 0)
        {
            // Pages without labels are numbered from 1 by the readers
            entries.insert(entries.begin(), std::make_pair(PDFInteger(0), createDecimalLabel(1)));
        }

        // The range of the old page at the inserted index continues after the new page
        std::vector<std::pair<PDFInteger, PDFObject>> newEntries;
        std::optional<std::pair<PDFInteger, PDFObject>> continuation;
        if (insertedIndex < oldPageCount)
        {
            auto it = std::upper_bound(entries.begin(), entries.end(), insertedIndex, [](PDFInteger index, const auto& entry) { return index < entry.first; });
            if (it != entries.begin())
            {
                const auto& range = *std::prev(it);
                if (range.first != insertedIndex)
                {
                    const PDFDictionary* rangeDictionary = storage->getDictionaryFromObject(range.second);
                    if (rangeDictionary)
                    {
                        PDFDocumentDataLoaderDecorator loader(storage);
                        const PDFInteger startNumber = loader.readIntegerFromDictionary(rangeDictionary, "St", 1);
                        PDFDictionaryBuilder continued(*rangeDictionary);
                        if (rangeDictionary->hasKey("S"))
                        {
                            continued.setEntry(PDFInplaceOrMemoryString("St"), PDFObject::createInteger(startNumber + insertedIndex - range.first));
                        }
                        continuation = std::make_pair(insertedIndex + 1, PDFObject::createDictionary(std::move(continued)));
                    }
                }
            }
        }


        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Nums");
        factory.beginArray();
        bool newWritten = false;
        auto writeNew = [&]()
        {
            factory << insertedIndex;
            factory.beginDictionary();
            factory.beginDictionaryItem("P");
            factory << name;
            factory.endDictionaryItem();
            factory.endDictionary();
            if (continuation)
            {
                factory << continuation->first;
                factory << continuation->second;
            }
            newWritten = true;
        };

        for (const auto& [index, label] : entries)
        {
            if (!newWritten && index >= insertedIndex)
            {
                writeNew();
            }
            factory << (index >= insertedIndex ? index + 1 : index);
            factory << label;
        }
        if (!newWritten)
        {
            writeNew();
        }
        factory.endArray();
        factory.endDictionaryItem();
        factory.endDictionary();

        // New object - the old number tree is replaced, not merged with the new one
        const PDFObjectReference pageLabelsReference = builder->addObject(factory.takeObject());
        PDFDictionaryBuilder newCatalog(*storage->getDictionaryFromObject(builder->getObjectByReference(builder->getCatalogReference())));
        newCatalog.setEntry(PDFInplaceOrMemoryString("PageLabels"), PDFObject::createReference(pageLabelsReference));
        builder->setObject(builder->getCatalogReference(), PDFObject::createDictionary(std::move(newCatalog)));
    }
};

PDFReal PDFPageTransform::getLevelAngle(const QPointF& first, const QPointF& second)
{
    const QPointF direction = second - first;
    if (qFuzzyIsNull(direction.x()) && qFuzzyIsNull(direction.y()))
    {
        return 0.0;
    }

    // Angle of the line (counterclockwise in the page space, y goes up), the nearest
    // multiple of 90 degrees is the target
    const PDFReal angle = qRadiansToDegrees(std::atan2(direction.y(), direction.x()));
    const PDFReal target = std::round(angle / 90.0) * 90.0;
    PDFReal rotation = target - angle;
    if (rotation <= -45.0)
    {
        rotation += 90.0;
    }
    else if (rotation > 45.0)
    {
        rotation -= 90.0;
    }
    return rotation;
}

QTransform PDFPageTransform::getLevelMatrix(const PDFPage* page, PDFReal angle)
{
    const QPointF center = PDFPageTransformHelper::getVisibleBox(page).center();
    return QTransform::fromTranslate(-center.x(), -center.y()) * QTransform().rotate(angle) * QTransform::fromTranslate(center.x(), center.y());
}

QTransform PDFPageTransform::getFlipMatrix(const PDFPage* page, Flip flip)
{
    // On a page rotated by 90 or 270 degrees, left and right of the displayed page
    // are the bottom and the top of the page space
    const PageRotation rotation = page->getPageRotation();
    const bool isTurned = rotation == PageRotation::Rotate90 || rotation == PageRotation::Rotate270;
    const bool isHorizontalInPageSpace = (flip == Flip::Horizontal) != isTurned;

    const QPointF center = PDFPageTransformHelper::getVisibleBox(page).center();
    const QTransform mirror = isHorizontalInPageSpace ? QTransform::fromScale(-1.0, 1.0) : QTransform::fromScale(1.0, -1.0);
    return QTransform::fromTranslate(-center.x(), -center.y()) * mirror * QTransform::fromTranslate(center.x(), center.y());
}

PDFPageTransform::Result PDFPageTransform::level(const PDFDocument* document, PDFInteger pageIndex, const QPointF& first, const QPointF& second)
{
    Result result;
    if (QLineF(first, second).length() < 1.0)
    {
        result.errorMessage = tr("Pick two points, which are farther apart.");
        return result;
    }

    const PDFReal angle = getLevelAngle(first, second);
    if (std::abs(angle) < 0.001)
    {
        result.errorMessage = tr("The drawing is already level.");
        return result;
    }

    const PDFPage* page = PDFPageTransformHelper::getPage(document, pageIndex);
    if (!page)
    {
        result.errorMessage = tr("Invalid page.");
        return result;
    }

    result = transformPage(document, pageIndex, getLevelMatrix(page, angle));
    result.angle = angle;
    return result;
}

PDFPageTransform::Result PDFPageTransform::flip(const PDFDocument* document, PDFInteger pageIndex, Flip flip)
{
    const PDFPage* page = PDFPageTransformHelper::getPage(document, pageIndex);
    if (!page)
    {
        Result result;
        result.errorMessage = tr("Invalid page.");
        return result;
    }

    return transformPage(document, pageIndex, getFlipMatrix(page, flip));
}

PDFPageTransform::Result PDFPageTransform::transformPage(const PDFDocument* document, PDFInteger pageIndex, const QTransform& matrix)
{
    Result result;
    result.pageIndex = pageIndex;

    const PDFPage* page = PDFPageTransformHelper::getPage(document, pageIndex);
    if (!page)
    {
        result.errorMessage = tr("Invalid page.");
        return result;
    }

    if (!matrix.isInvertible() || matrix.isIdentity())
    {
        result.errorMessage = tr("The page is not changed.");
        return result;
    }

    PDFDocumentModifier modifier(document);
    PDFDocumentBuilder* builder = modifier.getBuilder();
    const PDFObjectStorage* storage = builder->getStorage();
    const PDFObjectReference pageReference = page->getPageReference();
    const PDFDictionary* pageDictionary = storage->getDictionaryFromObject(PDFObject::createReference(pageReference));
    if (!pageDictionary)
    {
        result.errorMessage = tr("Invalid page.");
        return result;
    }

    // 1) Content: the original content streams are drawn by the matrix of a wrapper.
    // The original content can be unbalanced: closing operators are added after it,
    // and a "Q" without its "q" pops an extra "q" of the wrapper, so the matrix stays.
    std::vector<PDFObjectReference> contentReferences;
    const PDFObject& contents = pageDictionary->get("Contents");
    const PDFObject& dereferencedContents = storage->getObject(contents);
    if (contents.isReference() && dereferencedContents.isStream())
    {
        contentReferences.push_back(contents.getReference());
    }
    else if (dereferencedContents.isArray())
    {
        for (const PDFObject& item : *dereferencedContents.getArray())
        {
            if (item.isReference())
            {
                contentReferences.push_back(item.getReference());
            }
            else if (item.isStream())
            {
                contentReferences.push_back(builder->addObject(item));
            }
        }
    }
    else if (dereferencedContents.isStream())
    {
        contentReferences.push_back(builder->addObject(dereferencedContents));
    }

    QByteArray content;
    for (const PDFObjectReference& contentReference : contentReferences)
    {
        const PDFObject& object = builder->getObjectByReference(contentReference);
        if (object.isStream())
        {
            content += builder->getDecodedStream(object.getStream());
            content += '\n';
        }
    }

    const PDFOCRTextLayerWriter::ContentBalance balance = PDFOCRTextLayerWriter::computeContentBalance(content);
    QByteArray begin = "q " + PDFPageTransformHelper::formatMatrix(matrix);
    const int unmatchedRestores = -balance.minimumGraphicStateDepth;
    for (int k = 0; k < unmatchedRestores; ++k)
    {
        begin += "q\n";
    }

    QByteArray end;
    for (int k = 0; k < qMax(0, balance.textObjectDepth); ++k)
    {
        end += "ET\n";
    }
    for (int k = 0; k < qMax(0, balance.markedContentDepth); ++k)
    {
        end += "EMC\n";
    }
    for (int k = 0; k < 1 + unmatchedRestores + balance.graphicStateDepth; ++k)
    {
        end += "Q\n";
    }

    std::vector<PDFObject> newContents;
    newContents.push_back(PDFObject::createReference(PDFPageTransformHelper::createStream(builder, begin)));
    for (const PDFObjectReference& contentReference : contentReferences)
    {
        newContents.push_back(PDFObject::createReference(contentReference));
    }
    newContents.push_back(PDFObject::createReference(PDFPageTransformHelper::createStream(builder, end)));

    PDFDictionaryBuilder pageBuilder(*pageDictionary);
    pageBuilder.setEntry(PDFInplaceOrMemoryString("Contents"), PDFPageTransformHelper::createArray(newContents));
    pageBuilder.removeEntry("Thumb");

    // 2) Viewports follow the drawing (the bounding box of the transformed box)
    std::vector<PDFObject> viewports;
    for (const PDFObject& viewport : PDFPageTransformHelper::getArrayItems(storage, pageDictionary->get("VP")))
    {
        const PDFDictionary* viewportDictionary = storage->getDictionaryFromObject(viewport);
        if (!viewportDictionary)
        {
            viewports.push_back(viewport);
            continue;
        }

        PDFDocumentDataLoaderDecorator loader(storage);
        const QRectF boundingBox = loader.readRectangle(viewportDictionary->get("BBox"), QRectF());
        if (!boundingBox.isValid())
        {
            viewports.push_back(viewport);
            continue;
        }

        const QRectF userSpaceBox = PDFViewport::getUserSpaceBoundingBox(boundingBox, page->getCropBox(), page->getPageRotation());
        const QRectF newBox = PDFViewport::getStoredBoundingBox(matrix.mapRect(userSpaceBox), page->getCropBox(), page->getPageRotation());
        PDFDictionaryBuilder viewportBuilder(*viewportDictionary);
        viewportBuilder.setEntry(PDFInplaceOrMemoryString("BBox"), PDFPageTransformHelper::createRectangle(newBox));
        viewports.push_back(PDFObject::createDictionary(std::move(viewportBuilder)));
        ++result.viewportCount;
    }
    if (!viewports.empty())
    {
        pageBuilder.setEntry(PDFInplaceOrMemoryString("VP"), PDFPageTransformHelper::createArray(viewports));
    }
    builder->setObject(pageReference, PDFObject::createDictionary(std::move(pageBuilder)));

    // 3) Markups (and the drawing annotations) follow the drawing. Popup windows are
    // moved together with their markups, the other popup windows are moved separately.
    PDFDocumentDataLoaderDecorator loader(storage);
    std::vector<PDFObjectReference> popups;
    std::set<PDFObjectReference> movedPopups;
    for (const PDFObjectReference& annotationReference : page->getAnnotations())
    {
        const PDFDictionary* annotationDictionary = storage->getDictionaryFromObject(PDFObject::createReference(annotationReference));
        if (!annotationDictionary)
        {
            continue;
        }

        if (loader.readNameFromDictionary(annotationDictionary, "Subtype") == "Popup")
        {
            popups.push_back(annotationReference);
            continue;
        }

        const PDFObject& popupObject = annotationDictionary->get("Popup");
        if (PDFAnnotationManipulator::transformAnnotation(builder, annotationReference, matrix))
        {
            ++result.movedMarkupCount;
            if (popupObject.isReference())
            {
                movedPopups.insert(popupObject.getReference());
            }
        }
    }

    for (const PDFObjectReference& popup : popups)
    {
        if (!movedPopups.count(popup))
        {
            PDFPageTransformHelper::translatePopup(builder, popup, matrix);
        }
    }

    modifier.markPageContentsChanged();
    modifier.markAnnotationsChanged();
    if (!modifier.finalize())
    {
        result.errorMessage = tr("The page is not changed.");
        return result;
    }

    result.document = modifier.getDocument();
    result.flags = modifier.getFlags();
    return result;
}

QString PDFPageTransform::getDefaultCropName(const PDFDocument* document, PDFInteger pageIndex)
{
    QString label = PDFOCRPagePreparer::getPageLabel(document, pageIndex).trimmed();
    if (label.isEmpty())
    {
        label = tr("Page %1").arg(pageIndex + 1);
    }
    return tr("%1 - Detail").arg(label);
}

PDFPageTransform::Result PDFPageTransform::cropAsNewPage(const PDFDocument* document, PDFInteger pageIndex, const QRectF& area, const QString& name)
{
    Result result;

    const PDFPage* page = PDFPageTransformHelper::getPage(document, pageIndex);
    if (!page)
    {
        result.errorMessage = tr("Invalid page.");
        return result;
    }

    const QRectF box = area.normalized().intersected(PDFPageTransformHelper::getVisibleBox(page));
    if (box.width() < 1.0 || box.height() < 1.0)
    {
        result.errorMessage = tr("Drag a rectangle over the area of the sheet.");
        return result;
    }

    const QString pageName = name.trimmed().isEmpty() ? getDefaultCropName(document, pageIndex) : name.trimmed();
    const PDFInteger oldPageCount = PDFInteger(document->getCatalog()->getPageCount());

    PDFDocumentModifier modifier(document);
    PDFDocumentBuilder* builder = modifier.getBuilder();
    builder->flattenPageTree();

    std::vector<PDFObjectReference> pages = builder->getPages();
    if (pageIndex >= PDFInteger(pages.size()))
    {
        result.errorMessage = tr("Invalid page.");
        return result;
    }

    const PDFObjectStorage* storage = builder->getStorage();
    const PDFObjectReference pageReference = pages[pageIndex];
    const PDFDictionary* pageDictionary = storage->getDictionaryFromObject(PDFObject::createReference(pageReference));
    if (!pageDictionary)
    {
        result.errorMessage = tr("Invalid page.");
        return result;
    }

    // The new page shares the content and the resources of the sheet, its boxes are
    // the area. Entries bound to the sheet (annotations, thumbnail, structure, own
    // OCR layer, beads, actions) are not copied.
    PDFDictionaryBuilder newPage(*pageDictionary);
    for (const char* key : { "Annots", "Thumb", "StructParents", "PieceInfo", "B", "AA", "ID", "Metadata", "BleedBox", "TrimBox", "ArtBox", "BoxColorInfo", "Tabs", "VP" })
    {
        newPage.removeEntry(key);
    }
    newPage.setEntry(PDFInplaceOrMemoryString("MediaBox"), PDFPageTransformHelper::createRectangle(box));
    newPage.setEntry(PDFInplaceOrMemoryString("CropBox"), PDFPageTransformHelper::createRectangle(box));

    // Viewports over the area keep the scale of the drawing
    PDFDocumentDataLoaderDecorator loader(storage);
    std::vector<PDFObject> viewports;
    for (const PDFObject& viewport : PDFPageTransformHelper::getArrayItems(storage, pageDictionary->get("VP")))
    {
        const PDFDictionary* viewportDictionary = storage->getDictionaryFromObject(viewport);
        const QRectF boundingBox = viewportDictionary ? loader.readRectangle(viewportDictionary->get("BBox"), QRectF()) : QRectF();
        const QRectF userSpaceBox = PDFViewport::getUserSpaceBoundingBox(boundingBox, page->getCropBox(), page->getPageRotation());
        if (!userSpaceBox.normalized().intersects(box))
        {
            continue;
        }

        // The box must have the same meaning in the smaller page
        const QRectF newBox = PDFViewport::getStoredBoundingBox(userSpaceBox, box, page->getPageRotation());
        if (newBox == boundingBox)
        {
            viewports.push_back(viewport);
        }
        else
        {
            PDFDictionaryBuilder viewportBuilder(*viewportDictionary);
            viewportBuilder.setEntry(PDFInplaceOrMemoryString("BBox"), PDFPageTransformHelper::createRectangle(newBox));
            viewports.push_back(PDFObject::createDictionary(std::move(viewportBuilder)));
        }
    }
    result.viewportCount = int(viewports.size());
    if (!viewports.empty())
    {
        newPage.setEntry(PDFInplaceOrMemoryString("VP"), PDFPageTransformHelper::createArray(viewports));
    }

    const PDFObjectReference newPageReference = builder->addObject(PDFObject::createDictionary(std::move(newPage)));

    // Drawing annotations (AutoCAD SHX text) over the area are copied, so the text
    // of the drawing can be found on the new page too
    std::vector<PDFObject> annotations;
    for (const PDFObject& annotation : PDFPageTransformHelper::getArrayItems(storage, pageDictionary->get("Annots")))
    {
        const PDFDictionary* annotationDictionary = storage->getDictionaryFromObject(annotation);
        if (!annotationDictionary || !PDFSheetReplace::isDrawingAnnotation(storage, annotationDictionary))
        {
            continue;
        }

        const QRectF rectangle = loader.readRectangle(annotationDictionary->get("Rect"), QRectF());
        if (!rectangle.normalized().intersects(box))
        {
            continue;
        }

        PDFDictionaryBuilder annotationBuilder(*annotationDictionary);
        annotationBuilder.setEntry(PDFInplaceOrMemoryString("P"), PDFObject::createReference(newPageReference));
        annotationBuilder.removeEntry("Popup");
        annotationBuilder.removeEntry("IRT");
        annotations.push_back(PDFObject::createReference(builder->addObject(PDFObject::createDictionary(std::move(annotationBuilder)))));
    }
    if (!annotations.empty())
    {
        PDFDictionaryBuilder newPageWithAnnotations(*storage->getDictionaryFromObject(PDFObject::createReference(newPageReference)));
        newPageWithAnnotations.setEntry(PDFInplaceOrMemoryString("Annots"), PDFPageTransformHelper::createArray(annotations));
        builder->setObject(newPageReference, PDFObject::createDictionary(std::move(newPageWithAnnotations)));
    }

    pages.insert(pages.begin() + pageIndex + 1, newPageReference);
    builder->setPages(pages);
    PDFPageTransformHelper::insertPageLabel(builder, pageIndex + 1, oldPageCount, pageName);

    modifier.markReset();
    if (!modifier.finalize())
    {
        result.errorMessage = tr("The page can't be added.");
        return result;
    }

    result.document = modifier.getDocument();
    // The page count changes, so the page layout is reset, but the crop is an
    // ordinary edit of the document: it can be undone.
    result.flags = modifier.getFlags() | PDFModifiedDocument::PreserveUndoRedo | PDFModifiedDocument::PreserveView;
    result.pageIndex = pageIndex + 1;
    return result;
}

}   // namespace pdf
