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

#include "pdfdocumentmanipulator.h"
#include "pdfdocumentbuilder.h"
#include "pdfmarkupcolumns.h"
#include "pdfmeasure.h"
#include "pdfoptimizer.h"
#include "pdfnametreeloader.h"
#include "pdfnumbertreeloader.h"
#include "pdftypicalmultipliers.h"

#include <algorithm>
#include <optional>

#include "pdfdbgheap.h"

namespace pdf
{

static QMarginsF mapCropMarginsToUnrotatedPage(QMarginsF cropMargins, PageRotation visualRotation)
{
    switch (visualRotation)
    {
        case PageRotation::None:
            return cropMargins;

        case PageRotation::Rotate90:
            return QMarginsF(cropMargins.top(), cropMargins.right(), cropMargins.bottom(), cropMargins.left());

        case PageRotation::Rotate180:
            return QMarginsF(cropMargins.right(), cropMargins.bottom(), cropMargins.left(), cropMargins.top());

        case PageRotation::Rotate270:
            return QMarginsF(cropMargins.bottom(), cropMargins.left(), cropMargins.top(), cropMargins.right());
    }

    return cropMargins;
}

/// Helper functions of the document manipulator
class PDFDocumentManipulatorHelper
{
public:
    PDFDocumentManipulatorHelper() = delete;

    /// Removes the widgets, which are on the removed pages, from the form field (and from
    /// its descendants). Returns true, if no widget of the field remains, so the field
    /// itself must be removed from its parent.
    static bool pruneFormField(PDFDocumentBuilder& documentBuilder,
                               PDFObjectReference fieldReference,
                               const std::set<PDFObjectReference>& removedPages,
                               const std::set<PDFObjectReference>& removedAnnotations,
                               std::set<PDFObjectReference>& visitedFields,
                               std::set<PDFObjectReference>& removedFields)
    {
        if (!visitedFields.insert(fieldReference).second)
        {
            // Cycle in the field tree, or a field used twice
            return false;
        }

        const PDFObject fieldObject = documentBuilder.getObjectByReference(fieldReference);
        const PDFDictionary* fieldDictionary = documentBuilder.getDictionaryFromObject(fieldObject);
        if (!fieldDictionary)
        {
            return false;
        }

        bool isRemoved = false;
        const PDFObject kidsObject = documentBuilder.getObject(fieldDictionary->get("Kids"));
        if (kidsObject.isArray() && kidsObject.getArray()->getCount() > 0)
        {
            std::vector<PDFObject> kids;
            bool isChanged = false;

            for (const PDFObject& kid : *kidsObject.getArray())
            {
                if (kid.isReference() && pruneFormField(documentBuilder, kid.getReference(), removedPages, removedAnnotations, visitedFields, removedFields))
                {
                    isChanged = true;
                    continue;
                }

                kids.push_back(kid);
            }

            if (kids.empty())
            {
                isRemoved = true;
            }
            else if (isChanged)
            {
                PDFObjectFactory factory;
                factory.beginDictionary();
                factory.beginDictionaryItem("Kids");
                factory << kids;
                factory.endDictionaryItem();
                factory.endDictionary();
                documentBuilder.mergeTo(fieldReference, factory.takeObject());
            }
        }
        else
        {
            // Widget (or a field merged with its only widget)
            const PDFObject& pageObject = fieldDictionary->get("P");
            isRemoved = removedAnnotations.count(fieldReference) || (pageObject.isReference() && removedPages.count(pageObject.getReference()));
        }

        if (isRemoved)
        {
            removedFields.insert(fieldReference);
        }

        return isRemoved;
    }

    /// Merges the optional content properties of two documents, whose objects are in the
    /// storage. The layers of both documents stay in the list of the layers and keep their
    /// default state, although the base states of the documents are different. The first
    /// document wins in the entries, which can't be merged (name, creator).
    static PDFObject mergeOptionalContentProperties(const PDFObjectStorage* storage, const PDFObject& first, const PDFObject& second)
    {
        const PDFDictionary* firstDictionary = storage->getDictionaryFromObject(first);
        const PDFDictionary* secondDictionary = storage->getDictionaryFromObject(second);
        if (!firstDictionary || !secondDictionary)
        {
            return firstDictionary ? storage->getObject(first) : (secondDictionary ? storage->getObject(second) : PDFObject());
        }

        const std::vector<PDFObject> firstGroups = getArrayItems(storage, firstDictionary->get("OCGs"));
        const std::vector<PDFObject> secondGroups = getArrayItems(storage, secondDictionary->get("OCGs"));

        PDFDictionaryBuilder result(*firstDictionary);
        addMissingEntries(result, secondDictionary);
        result.setEntry(PDFInplaceOrMemoryString("OCGs"), createArray(firstGroups, secondGroups));
        result.setEntry(PDFInplaceOrMemoryString("D"), mergeOptionalContentConfigurations(storage, storage->getDictionaryFromObject(firstDictionary->get("D")), firstGroups,
                                                                                          storage->getDictionaryFromObject(secondDictionary->get("D")), secondGroups));
        if (firstDictionary->hasKey("Configs") && secondDictionary->hasKey("Configs"))
        {
            result.setEntry(PDFInplaceOrMemoryString("Configs"), createArray(getArrayItems(storage, firstDictionary->get("Configs")), getArrayItems(storage, secondDictionary->get("Configs"))));
        }
        return PDFObject::createDictionary(std::move(result));
    }

    /// Removes the items of the outline, which point to the removed pages. An item with
    /// remaining children is kept without its action.
    static void filterOutlineItems(PDFOutlineItem* item,
                                   const std::set<PDFObjectReference>& removedPages,
                                   const std::set<QByteArray>& removedNamedDestinations)
    {
        for (size_t i = 0; i < item->getChildCount();)
        {
            QSharedPointer<PDFOutlineItem> child = item->getChildPtr(i);
            filterOutlineItems(child.data(), removedPages, removedNamedDestinations);

            bool pointsToRemovedPage = false;
            if (const PDFActionGoTo* actionGoTo = dynamic_cast<const PDFActionGoTo*>(child->getAction()))
            {
                const PDFDestination& destination = actionGoTo->getDestination();
                if (destination.getDestinationType() == DestinationType::Named)
                {
                    pointsToRemovedPage = removedNamedDestinations.count(destination.getName()) > 0;
                }
                else
                {
                    pointsToRemovedPage = destination.getPageReference().isValid() && removedPages.count(destination.getPageReference()) > 0;
                }
            }

            if (pointsToRemovedPage)
            {
                if (child->getChildCount() == 0)
                {
                    item->removeChild(i);
                    continue;
                }

                child->setAction(PDFActionPtr());
            }

            ++i;
        }
    }

    /// Returns the items of the array (or an empty list, if the object is not an array)
    static std::vector<PDFObject> getArrayItems(const PDFObjectStorage* storage, const PDFObject& object)
    {
        const PDFObject& arrayObject = storage->getObject(object);
        return arrayObject.isArray() ? std::vector<PDFObject>(arrayObject.getArray()->begin(), arrayObject.getArray()->end()) : std::vector<PDFObject>();
    }

    static PDFObject createArray(const std::vector<PDFObject>& first, const std::vector<PDFObject>& second)
    {
        PDFArrayBuilder builder;
        for (const std::vector<PDFObject>* items : { &first, &second })
        {
            for (const PDFObject& item : *items)
            {
                builder.appendItem(item);
            }
        }
        return PDFObject::createArray(std::move(builder));
    }

    static void addMissingEntries(PDFDictionaryBuilder& result, const PDFDictionary* dictionary)
    {
        for (size_t i = 0; i < dictionary->getCount(); ++i)
        {
            if (!result.hasKey(dictionary->getKey(i).getString()))
            {
                result.setEntry(dictionary->getKey(i), PDFObject(dictionary->getValue(i)));
            }
        }
    }

    /// Merges the default configurations of the layers. A missing configuration is valid,
    /// all its groups are visible.
    static PDFObject mergeOptionalContentConfigurations(const PDFObjectStorage* storage,
                                                        const PDFDictionary* first,
                                                        const std::vector<PDFObject>& firstGroups,
                                                        const PDFDictionary* second,
                                                        const std::vector<PDFObject>& secondGroups)
    {
        const PDFDictionaryBuilder emptyDictionary;
        first = first ? first : emptyDictionary.getDictionary();
        second = second ? second : emptyDictionary.getDictionary();

        auto isBaseStateOff = [storage](const PDFDictionary* configuration)
        {
            const PDFObject& baseState = storage->getObject(configuration->get("BaseState"));
            return baseState.isName() && baseState.getString() == "OFF";
        };
        const bool isFirstOff = isBaseStateOff(first);
        const bool isSecondOff = isBaseStateOff(second);

        std::vector<PDFObject> on = getArrayItems(storage, second->get("ON"));
        std::vector<PDFObject> off = getArrayItems(storage, second->get("OFF"));
        if (isFirstOff != isSecondOff)
        {
            // The base state of the first document is used, so the groups of the second
            // document, which have its base state, must be listed
            std::vector<PDFObject>& implicitGroups = isSecondOff ? off : on;
            const std::vector<PDFObject>& explicitGroups = isSecondOff ? on : off;
            for (const PDFObject& group : secondGroups)
            {
                if (std::find(explicitGroups.cbegin(), explicitGroups.cend(), group) == explicitGroups.cend() &&
                    std::find(implicitGroups.cbegin(), implicitGroups.cend(), group) == implicitGroups.cend())
                {
                    implicitGroups.push_back(group);
                }
            }
        }

        PDFDictionaryBuilder result(*first);
        PDFDictionaryBuilder otherEntries(*second);
        otherEntries.removeEntry("BaseState");
        addMissingEntries(result, otherEntries.getDictionary());

        auto setArray = [&result](const char* key, const std::vector<PDFObject>& firstItems, const std::vector<PDFObject>& secondItems)
        {
            if (!firstItems.empty() || !secondItems.empty())
            {
                result.setEntry(PDFInplaceOrMemoryString(key), createArray(firstItems, secondItems));
            }
        };
        setArray("ON", getArrayItems(storage, first->get("ON")), on);
        setArray("OFF", getArrayItems(storage, first->get("OFF")), off);
        for (const char* key : { "Locked", "AS", "RBGroups" })
        {
            setArray(key, getArrayItems(storage, first->get(key)), getArrayItems(storage, second->get(key)));
        }

        // Layers, which are not in the order, are not offered to the user
        if (first->hasKey("Order") || second->hasKey("Order"))
        {
            setArray("Order",
                     first->hasKey("Order") ? getArrayItems(storage, first->get("Order")) : firstGroups,
                     second->hasKey("Order") ? getArrayItems(storage, second->get("Order")) : secondGroups);
        }

        return PDFObject::createDictionary(std::move(result));
    }

    /// Returns true, if the destination (array, or dictionary with entry D) points to a removed page
    static bool isDestinationOfRemovedPage(const PDFObjectStorage* storage, const PDFObject& object, const std::set<PDFObjectReference>& removedPages)
    {
        PDFObject destinationObject = storage->getObject(object);
        if (destinationObject.isDictionary())
        {
            destinationObject = storage->getObject(destinationObject.getDictionary()->get("D"));
        }

        const PDFDestination destination = PDFDestination::parse(storage, destinationObject);
        return destination.getPageReference().isValid() && removedPages.count(destination.getPageReference()) > 0;
    }

    using NamedDestinations = std::map<QByteArray, PDFObject>;

    /// Returns the named destinations of the Names dictionary (name tree)
    static NamedDestinations getDestinationsOfNameTree(const PDFObjectStorage* storage, const PDFObject& namesObject)
    {
        const PDFDictionary* namesDictionary = storage->getDictionaryFromObject(namesObject);
        if (!namesDictionary)
        {
            return NamedDestinations();
        }

        auto getObject = [](const PDFObjectStorage*, const PDFObject& object) { return object; };
        return PDFNameTreeLoader<PDFObject>::parse(storage, namesDictionary->get("Dests"), getObject);
    }

    /// Returns the named destinations of the Dests dictionary of the catalog (PDF 1.1)
    static NamedDestinations getDestinationsOfCatalog(const PDFObjectStorage* storage, const PDFDictionary* catalogDictionary)
    {
        NamedDestinations destinations;
        if (const PDFDictionary* dictionary = catalogDictionary ? storage->getDictionaryFromObject(catalogDictionary->get("Dests")) : nullptr)
        {
            for (size_t i = 0; i < dictionary->getCount(); ++i)
            {
                destinations[dictionary->getKey(i).getString()] = dictionary->getValue(i);
            }
        }
        return destinations;
    }

    /// Replaces the names of the destinations in the links, bookmarks and actions of the object
    /// by the destinations. Returns true, if the object was changed.
    static bool replaceNamedDestinations(const PDFObjectStorage* storage, PDFObject& object, const NamedDestinations& destinations)
    {
        if (object.isArray())
        {
            std::vector<PDFObject> items(object.getArray()->begin(), object.getArray()->end());
            bool isChanged = false;
            for (PDFObject& item : items)
            {
                isChanged = replaceNamedDestinations(storage, item, destinations) || isChanged;
            }
            if (isChanged)
            {
                object = createArray(items, std::vector<PDFObject>());
            }
            return isChanged;
        }

        if (!object.isDictionary())
        {
            return false;
        }

        // The dictionary is copied, only if something is changed in it
        const PDFObject originalObject = object;
        const PDFDictionary* dictionary = originalObject.getDictionary();
        const PDFObject& actionType = storage->getObject(dictionary->get("S"));
        const bool isGoToAction = actionType.isName() && actionType.getString() == "GoTo";

        std::optional<PDFDictionaryBuilder> newDictionary;
        for (size_t i = 0; i < dictionary->getCount(); ++i)
        {
            const PDFInplaceOrMemoryString& key = dictionary->getKey(i);
            PDFObject value = dictionary->getValue(i);
            bool isChanged = false;

            if (key == "Dest" || (isGoToAction && key == "D"))
            {
                const PDFObject& nameObject = storage->getObject(value);
                if (nameObject.isString() || nameObject.isName())
                {
                    auto it = destinations.find(nameObject.getString());
                    if (it != destinations.cend())
                    {
                        value = it->second;
                        isChanged = true;
                    }
                }
            }

            if (isChanged || replaceNamedDestinations(storage, value, destinations))
            {
                if (!newDictionary)
                {
                    newDictionary.emplace(*dictionary);
                }
                newDictionary->setEntry(key, std::move(value));
            }
        }

        if (!newDictionary)
        {
            return false;
        }

        object = PDFObject::createDictionary(std::move(*newDictionary));
        return true;
    }

    /// Named destinations of a document, which is going to be copied into the target document,
    /// can have the same names as the destinations of the target document (or are not copied at
    /// all, when they are in the catalog). The links and the bookmarks of the copied document
    /// using them would go to a sheet of the target document, so they get the destination
    /// itself instead of its name.
    /// \param target Target document
    /// \param mergedNames Merged Names dictionary of the target document
    /// \param source Copied document, its links and bookmarks are changed
    static void resolveCollidingNamedDestinations(const PDFDocumentBuilder& target, PDFObjectReference mergedNames, PDFDocumentBuilder& source)
    {
        const PDFObjectStorage* sourceStorage = source.getStorage();
        const PDFDictionary* sourceCatalog = source.getDictionaryFromObject(source.getObjectByReference(source.getCatalogReference()));
        if (!sourceCatalog)
        {
            return;
        }

        NamedDestinations destinations = getDestinationsOfNameTree(sourceStorage, sourceCatalog->get("Names"));
        const NamedDestinations catalogDestinations = getDestinationsOfCatalog(sourceStorage, sourceCatalog);
        if (destinations.empty() && catalogDestinations.empty())
        {
            return;
        }

        const PDFObjectStorage* targetStorage = target.getStorage();
        const PDFDictionary* targetCatalog = target.getDictionaryFromObject(target.getObjectByReference(target.getCatalogReference()));
        NamedDestinations targetDestinations = getDestinationsOfNameTree(targetStorage, target.getObjectByReference(mergedNames));
        if (targetCatalog)
        {
            targetDestinations.merge(getDestinationsOfNameTree(targetStorage, targetCatalog->get("Names")));
            targetDestinations.merge(getDestinationsOfCatalog(targetStorage, targetCatalog));
        }

        // Destinations in the name tree with an unused name are copied with the name
        for (auto it = destinations.begin(); it != destinations.end();)
        {
            it = targetDestinations.count(it->first) ? std::next(it) : destinations.erase(it);
        }
        for (const auto& [name, destination] : catalogDestinations)
        {
            destinations.emplace(name, destination);
        }

        // Explicit destinations - the value is the array, or a dictionary with the array
        for (auto it = destinations.begin(); it != destinations.end();)
        {
            PDFObject destination = sourceStorage->getObject(it->second);
            if (destination.isDictionary())
            {
                destination = sourceStorage->getObject(destination.getDictionary()->get("D"));
            }

            if (destination.isArray())
            {
                it->second = std::move(destination);
                ++it;
            }
            else
            {
                it = destinations.erase(it);
            }
        }

        if (destinations.empty())
        {
            return;
        }

        const PDFInteger objectCount = PDFInteger(sourceStorage->getObjects().size());
        for (PDFInteger i = 0; i < objectCount; ++i)
        {
            const PDFObjectReference reference(i, sourceStorage->getObjects()[size_t(i)].generation);
            PDFObject object = sourceStorage->getObjects()[size_t(i)].object;
            if (replaceNamedDestinations(sourceStorage, object, destinations))
            {
                source.setObject(reference, std::move(object));
            }
        }
    }

    /// Returns the page labels of the document sorted by the page index
    static std::vector<PDFPageLabel> getPageLabels(const PDFDocument* document)
    {
        std::vector<PDFPageLabel> pageLabels;
        if (const PDFDictionary* catalogDictionary = document->getDictionaryFromObject(document->getTrailerDictionary()->get("Root")))
        {
            pageLabels = PDFNumberTreeLoader<PDFPageLabel>::parse(&document->getStorage(), catalogDictionary->get("PageLabels"));
            std::stable_sort(pageLabels.begin(), pageLabels.end());
        }
        return pageLabels;
    }
};

PDFOperationResult PDFDocumentManipulator::assemble(const AssembledPages& pages)
{
    if (pages.empty())
    {
        return tr("Empty page list.");
    }

    m_flags = None;
    m_mergedObjects = { };
    m_assembledDocument = PDFDocument();
    m_outlines.clear();
    m_removedPages.clear();
    m_removedNamedDestinations.clear();

    try
    {
        classify(pages);
        const PDFDocument* singleDocument = nullptr;

        pdf::PDFDocumentBuilder documentBuilder;
        if (m_flags.testFlag(SingleDocument))
        {
            PDFInteger documentIndex = -1;

            for (const AssembledPage& assembledPage : pages)
            {
                if (assembledPage.isDocumentPage())
                {
                    documentIndex = assembledPage.documentIndex;
                }
            }

            if (documentIndex == -1 || !m_documents.count(documentIndex))
            {
                throw PDFException(tr("Invalid document."));
            }

            singleDocument = m_documents.at(documentIndex);
            documentBuilder.setDocument(singleDocument);
        }
        else if (m_flags.testFlag(PrimaryDocument))
        {
            // Pages of the other documents are added to the primary document,
            // which keeps everything, what is not related to the pages.
            documentBuilder.setDocument(m_documents.at(m_primaryDocumentIndex));
        }
        else
        {
            documentBuilder.createDocument();
        }

        initializeMergedObjects(documentBuilder);

        ProcessedPages processedPages = processPages(documentBuilder, pages);
        std::vector<PDFObjectReference> adjustedPages;
        std::transform(processedPages.cbegin(), processedPages.cend(), std::back_inserter(adjustedPages), [](const auto& page) { return page.targetPageReference; });
        documentBuilder.setPages(adjustedPages);

        // Correct page tree (invalid parents are present)
        documentBuilder.flattenPageTree();

        const bool isNewDocument = !m_flags.testFlag(SingleDocument) && !m_flags.testFlag(PrimaryDocument);
        if (isNewDocument)
        {
            documentBuilder.removeOutline();
        }

        if (isNewDocument || m_flags.testFlag(RemovedPages))
        {
            documentBuilder.removeThreads();
            documentBuilder.removeDocumentActions();
            documentBuilder.removeStructureTree();
        }

        // Form fields, layers and named destinations of the merged documents
        finalizeMergedObjects(documentBuilder);

        // Removed pages must not stay in the document, because a form field,
        // a named destination or an outline item points to them.
        removeReferencesToRemovedPages(documentBuilder);

        // Jakub Melka: we also create document parts for each document part (if we aren't
        // manipulating a single document).
        if (isNewDocument)
        {
            addOutlineAndDocumentParts(documentBuilder, pages, adjustedPages);
        }
        else if (m_flags.testFlag(PrimaryDocument))
        {
            mergeOutlines(documentBuilder, pages);
        }
        else if (m_flags.testFlag(RemovedPages) && singleDocument)
        {
            filterOutline(documentBuilder, singleDocument);
        }

        updatePageLabels(documentBuilder, processedPages);

        pdf::PDFDocument mergedDocument = documentBuilder.build();

        // Optimize document - remove unused objects and shrink object storage
        finalizeDocument(&mergedDocument);
    }
    catch (const PDFException& exception)
    {
        return exception.getMessage();
    }

    return true;
}

PDFDocumentManipulator::AssembledPages PDFDocumentManipulator::createAllDocumentPages(int documentIndex, const PDFDocument* document)
{
    AssembledPages assembledPages;
    size_t pageCount = document->getCatalog()->getPageCount();

    for (size_t i = 0; i < pageCount; ++i)
    {
        pdf::PDFDocumentManipulator::AssembledPage assembledPage;

        assembledPage.documentIndex = documentIndex;
        assembledPage.imageIndex = -1;
        assembledPage.pageIndex = i;

        const pdf::PDFPage* page = document->getCatalog()->getPage(i);
        const pdf::PageRotation originalPageRotation = page->getPageRotation();

        assembledPage.pageRotation = originalPageRotation;
        assembledPage.sourcePageRotation = originalPageRotation;
        assembledPage.pageSize = page->getMediaBox().size();
        assembledPage.sourcePageSize = assembledPage.pageSize;

        assembledPages.emplace_back(assembledPage);
    }

    return assembledPages;
}

PDFDocumentManipulator::ProcessedPages PDFDocumentManipulator::processPages(PDFDocumentBuilder& documentBuilder, const AssembledPages& pages)
{
    ProcessedPages processedPages;

    // First, decide, if we are manipulating a single document, or
    // an array of documents. If the former is the case, then we do not
    // want to copy objects, it is just unnecessary. If the latter is the case,
    // then we must

    if (m_flags.testFlag(SingleDocument))
    {
        documentBuilder.flattenPageTree();
        std::vector<PDFObjectReference> pageReferences = documentBuilder.getPages();
        std::set<PDFObjectReference> usedPages;

        processedPages.reserve(pageReferences.size());
        for (const AssembledPage& assembledPage : pages)
        {
            ProcessedPage processedPage;
            processedPage.assembledPage = assembledPage;

            if (assembledPage.isDocumentPage())
            {
                const PDFInteger pageIndex = assembledPage.pageIndex;

                if (pageIndex < 0 || pageIndex >= PDFInteger(pageReferences.size()))
                {
                    throw PDFException(tr("Missing page (%1) in a document.").arg(pageIndex));
                }

                PDFObjectReference pageReference = pageReferences[pageIndex];
                if (!usedPages.count(pageReference))
                {
                    processedPage.targetPageReference = pageReference;
                    usedPages.insert(pageReference);
                }
                else
                {
                    // Page is being cloned. So we must clone it...
                    std::vector<pdf::PDFObjectReference> references = pdf::PDFDocumentBuilder::createReferencesFromObjects(documentBuilder.copyFrom(pdf::PDFDocumentBuilder::createObjectsFromReferences({ pageReference }), *documentBuilder.getStorage(), true));
                    Q_ASSERT(references.size() == 1);
                    processedPage.targetPageReference = references.front();
                    usedPages.insert(references.front());
                }
            }

            processedPages.push_back(processedPage);
        }

        for (const PDFObjectReference& pageReference : pageReferences)
        {
            if (!usedPages.count(pageReference))
            {
                m_removedPages.insert(pageReference);
            }
        }
    }
    else
    {
        processedPages = collectObjectsAndCopyPages(documentBuilder, pages);
    }

    // Now, create "special" pages, such as image pages or blank pages, and rotate
    // final pages (we must check, that page object exists).
    for (ProcessedPage& processedPage : processedPages)
    {
        if (processedPage.assembledPage.isBlankPage() || processedPage.assembledPage.isImagePage())
        {
            QImage image;

            if (processedPage.assembledPage.isImagePage())
            {
                const PDFInteger imageIndex = processedPage.assembledPage.imageIndex;

                if (!m_images.count(imageIndex))
                {
                    throw PDFException(tr("Missing image."));
                }

                image = m_images.at(imageIndex);

                if (image.isNull())
                {
                    throw PDFException(tr("Missing image."));
                }
            }

            QRectF pageRect = QRectF(QPointF(0, 0), processedPage.assembledPage.pageSize * PDF_MM_TO_POINT);
            processedPage.targetPageReference = documentBuilder.appendPage(pageRect);
            PDFPageContentStreamBuilder contentStreamBuilder(&documentBuilder);

            QPainter* painter = contentStreamBuilder.begin(processedPage.targetPageReference);

            if (processedPage.assembledPage.isImagePage())
            {
                QSizeF sourcePageSize = processedPage.assembledPage.sourcePageSize;
                if (sourcePageSize.isEmpty())
                {
                    sourcePageSize = processedPage.assembledPage.pageSize;
                }

                const QMarginsF cropMargins = processedPage.assembledPage.cropMarginsMM;
                QRectF sourceImageRect(QPointF(0.0, 0.0), QSizeF(image.size()));
                if (!sourcePageSize.isEmpty())
                {
                    const double left = cropMargins.left() / sourcePageSize.width() * image.width();
                    const double top = cropMargins.top() / sourcePageSize.height() * image.height();
                    const double right = cropMargins.right() / sourcePageSize.width() * image.width();
                    const double bottom = cropMargins.bottom() / sourcePageSize.height() * image.height();
                    sourceImageRect.adjust(left, top, -right, -bottom);
                    sourceImageRect = sourceImageRect.intersected(QRectF(QPointF(0.0, 0.0), QSizeF(image.size())));
                }
                if (!sourceImageRect.isValid())
                {
                    sourceImageRect = QRectF(QPointF(0.0, 0.0), QSizeF(image.size()));
                }
                painter->drawImage(pageRect, image, sourceImageRect);
            }

            contentStreamBuilder.end(painter);
        }

        if (!processedPage.targetPageReference.isValid())
        {
            throw PDFException(tr("Error occured during page creation."));
        }

        const PDFPage* sourcePage = nullptr;
        if (processedPage.assembledPage.isDocumentPage())
        {
            auto documentIt = m_documents.find(processedPage.assembledPage.documentIndex);
            if (documentIt != m_documents.cend() && processedPage.assembledPage.pageIndex < PDFInteger(documentIt->second->getCatalog()->getPageCount()))
            {
                sourcePage = documentIt->second->getCatalog()->getPage(processedPage.assembledPage.pageIndex);
            }
        }

        std::optional<QRectF> newCropBox;
        if (processedPage.assembledPage.isDocumentPage() &&
            (processedPage.assembledPage.cropMarginsMM.left() > 0.0 ||
             processedPage.assembledPage.cropMarginsMM.top() > 0.0 ||
             processedPage.assembledPage.cropMarginsMM.right() > 0.0 ||
             processedPage.assembledPage.cropMarginsMM.bottom() > 0.0))
        {
            QSizeF unrotatedSourcePageSize = PDFPage::getRotatedSize(processedPage.assembledPage.sourcePageSize,
                                                                      processedPage.assembledPage.sourcePageRotation);
            if (unrotatedSourcePageSize.isEmpty())
            {
                unrotatedSourcePageSize = processedPage.assembledPage.pageSize;
            }

            const QMarginsF cropMargins = mapCropMarginsToUnrotatedPage(processedPage.assembledPage.cropMarginsMM,
                                                                        processedPage.assembledPage.sourcePageRotation);
            QRectF cropBox(cropMargins.left() * PDF_MM_TO_POINT,
                           cropMargins.bottom() * PDF_MM_TO_POINT,
                           qMax(1.0, unrotatedSourcePageSize.width() - cropMargins.left() - cropMargins.right()) * PDF_MM_TO_POINT,
                           qMax(1.0, unrotatedSourcePageSize.height() - cropMargins.top() - cropMargins.bottom()) * PDF_MM_TO_POINT);

            // Lower left corner of the page is not always at the origin
            if (sourcePage)
            {
                cropBox.translate(sourcePage->getMediaBox().normalized().topLeft());
            }
            newCropBox = cropBox;
        }

        if (sourcePage)
        {
            PDFViewport::updateViewportsOfChangedPage(&documentBuilder, processedPage.targetPageReference, sourcePage->getCropBox(), sourcePage->getPageRotation(),
                                                      newCropBox.value_or(sourcePage->getCropBox()), processedPage.assembledPage.pageRotation);
        }

        documentBuilder.setPageRotation(processedPage.targetPageReference, processedPage.assembledPage.pageRotation);
        if (newCropBox)
        {
            documentBuilder.setPageCropBox(processedPage.targetPageReference, *newCropBox);
        }
    }

    return processedPages;
}

PDFDocumentManipulator::ProcessedPages PDFDocumentManipulator::collectObjectsAndCopyPages(PDFDocumentBuilder& documentBuilder, const AssembledPages& pages)
{
    ProcessedPages processedPages;
    processedPages.reserve(pages.size());

    std::map<std::pair<int, int>, PDFObjectReference> documentPages;

    for (const AssembledPage& assembledPage : pages)
    {
        ProcessedPage processedPage;
        processedPage.assembledPage = assembledPage;
        processedPages.push_back(processedPage);

        if (assembledPage.isDocumentPage())
        {
            documentPages[std::make_pair(assembledPage.documentIndex, assembledPage.pageIndex)] = PDFObjectReference();
        }
    }

    for (auto it = documentPages.begin(); it != documentPages.end();)
    {
        const int documentIndex = it->first.first;

        // Jakub Melka: we will find end of a single document page range
        auto itEnd = it;
        while (itEnd != documentPages.end() && itEnd->first.first == documentIndex)
        {
            ++itEnd;
        }

        if (documentIndex != -1)
        {
            // Check we have the document
            if (!m_documents.count(documentIndex))
            {
                throw PDFException(tr("Invalid document."));
            }
            const PDFDocument* document = m_documents.at(documentIndex);
            const bool isPrimaryDocument = m_flags.testFlag(PrimaryDocument) && documentIndex == m_primaryDocumentIndex;

            // Copy the pages into the target document builder
            std::vector<PDFInteger> pageIndices;
            for (auto currentIt = it; currentIt != itEnd; ++currentIt)
            {
                pageIndices.push_back(currentIt->first.second);
            }

            // Objects of the primary document are already in the target document builder
            std::optional<pdf::PDFDocumentBuilder> temporaryBuilderStorage;
            if (!isPrimaryDocument)
            {
                temporaryBuilderStorage.emplace(document);
            }
            pdf::PDFDocumentBuilder& temporaryBuilder = isPrimaryDocument ? documentBuilder : *temporaryBuilderStorage;
            temporaryBuilder.flattenPageTree();

            std::vector<pdf::PDFObjectReference> currentPages = temporaryBuilder.getPages();
            std::vector<pdf::PDFObjectReference> objectsToMerge;
            objectsToMerge.reserve(std::distance(it, itEnd));

            for (PDFInteger pageIndex : pageIndices)
            {
                if (pageIndex < 0 || pageIndex >= static_cast< PDFInteger >(currentPages.size()))
                {
                    throw PDFException(tr("Missing page (%1) in a document.").arg(pageIndex));
                }

                objectsToMerge.push_back(currentPages[pageIndex]);
            }

            pdf::PDFObjectReference acroFormReference;
            pdf::PDFObjectReference namesReference;
            pdf::PDFObjectReference ocPropertiesReference;
            pdf::PDFObjectReference outlineReference;
            pdf::PDFObject directNames;
            pdf::PDFObject directOCProperties;
            pdf::PDFObject directOutline;

            pdf::PDFObject formObject = document->getCatalog()->getFormObject();
            if (formObject.isReference())
            {
                acroFormReference = formObject.getReference();
            }
            else
            {
                acroFormReference = temporaryBuilder.addObject(formObject);
            }

            if (const pdf::PDFDictionary* catalogDictionary = temporaryBuilder.getDictionaryFromObject(temporaryBuilder.getObjectByReference(temporaryBuilder.getCatalogReference())))
            {
                pdf::PDFObject namesObject = catalogDictionary->get("Names");
                if (namesObject.isReference())
                {
                    namesReference = namesObject.getReference();
                }
                else if (namesObject.isDictionary())
                {
                    // Dictionary written directly in the catalog
                    directNames = namesObject;
                }

                pdf::PDFObject ocPropertiesObject = catalogDictionary->get("OCProperties");
                if (ocPropertiesObject.isReference())
                {
                    ocPropertiesReference = ocPropertiesObject.getReference();
                }
                else if (ocPropertiesObject.isDictionary())
                {
                    directOCProperties = ocPropertiesObject;
                }

                pdf::PDFObject outlineObject = catalogDictionary->get("Outlines");
                if (outlineObject.isReference())
                {
                    outlineReference = outlineObject.getReference();
                }
                else if (outlineObject.isDictionary())
                {
                    directOutline = outlineObject;
                }
            }

            if (!namesReference.isValid())
            {
                namesReference = temporaryBuilder.addObject(directNames);
            }

            if (!ocPropertiesReference.isValid())
            {
                ocPropertiesReference = temporaryBuilder.addObject(directOCProperties);
            }

            if (!outlineReference.isValid())
            {
                outlineReference = temporaryBuilder.addObject(directOutline);
            }

            objectsToMerge.insert(objectsToMerge.end(), { acroFormReference, namesReference, ocPropertiesReference, outlineReference });

            // Pages, which are not used, are copied too (they are referenced from the page tree
            // and from other objects), so we know them and can remove them.
            std::set<PDFInteger> usedPageIndices(pageIndices.cbegin(), pageIndices.cend());
            size_t unusedPageCount = 0;
            for (size_t pageIndex = 0; pageIndex < currentPages.size(); ++pageIndex)
            {
                if (!usedPageIndices.count(PDFInteger(pageIndex)))
                {
                    objectsToMerge.push_back(currentPages[pageIndex]);
                    ++unusedPageCount;
                }
            }

            // Now, we are ready to merge objects into target document builder
            std::vector<pdf::PDFObjectReference> references;
            if (isPrimaryDocument)
            {
                references = objectsToMerge;
            }
            else
            {
                PDFDocumentManipulatorHelper::resolveCollidingNamedDestinations(documentBuilder, m_mergedObjects[MOT_Names], temporaryBuilder);

                // Data of the takeoff stored in the catalog, the document copied first wins
                PDFMarkupColumnSet::mergeDocumentColumns(&documentBuilder, &temporaryBuilder);
                PDFTypicalMultipliers::mergeItemMultipliers(&documentBuilder, temporaryBuilder.getStorage());

                references = pdf::PDFDocumentBuilder::createReferencesFromObjects(documentBuilder.copyFrom(pdf::PDFDocumentBuilder::createObjectsFromReferences(objectsToMerge), *temporaryBuilder.getStorage(), true));
            }

            for (size_t i = 0; i < unusedPageCount; ++i)
            {
                m_removedPages.insert(references.back());
                references.pop_back();
            }

            if (isPrimaryDocument && unusedPageCount > 0)
            {
                m_flags.setFlag(RemovedPages, true);
            }

            outlineReference = references.back();
            references.pop_back();
            ocPropertiesReference = references.back();
            references.pop_back();
            namesReference = references.back();
            references.pop_back();
            acroFormReference = references.back();
            references.pop_back();

            documentBuilder.setObject(m_mergedObjects[MOT_OCProperties], PDFDocumentManipulatorHelper::mergeOptionalContentProperties(documentBuilder.getStorage(),
                                                                                                                                     documentBuilder.getObjectByReference(m_mergedObjects[MOT_OCProperties]),
                                                                                                                                     documentBuilder.getObjectByReference(ocPropertiesReference)));
            documentBuilder.appendTo(m_mergedObjects[MOT_Form], documentBuilder.getObjectByReference(acroFormReference));
            documentBuilder.mergeNames(m_mergedObjects[MOT_Names], namesReference);
            m_outlines[documentIndex] = outlineReference;

            Q_ASSERT(references.size() == size_t(std::distance(it, itEnd)));

            auto referenceIt = references.begin();
            for (auto currentIt = it; currentIt != itEnd; ++currentIt, ++referenceIt)
            {
                currentIt->second = *referenceIt;
            }
        }

        // Advance the index
        it = itEnd;
    }

    std::set<PDFObjectReference> usedReferences;
    for (ProcessedPage& processedPage : processedPages)
    {
        if (processedPage.assembledPage.isDocumentPage())
        {
            auto key = std::make_pair(processedPage.assembledPage.documentIndex, processedPage.assembledPage.pageIndex);
            Q_ASSERT(documentPages.count(key));

            PDFObjectReference pageReference = documentPages.at(key);
            if (!usedReferences.count(pageReference))
            {
                processedPage.targetPageReference = pageReference;
                usedReferences.insert(pageReference);
            }
            else
            {
                // Page is being cloned. So we must clone it...
                std::vector<pdf::PDFObjectReference> references = pdf::PDFDocumentBuilder::createReferencesFromObjects(documentBuilder.copyFrom(pdf::PDFDocumentBuilder::createObjectsFromReferences({ pageReference }), *documentBuilder.getStorage(), true));
                Q_ASSERT(references.size() == 1);
                processedPage.targetPageReference = references.front();
                usedReferences.insert(references.front());
            }
        }
    }

    return processedPages;
}

void PDFDocumentManipulator::classify(const AssembledPages& pages)
{
    m_flags = None;

    std::set<PDFInteger> documentIndices;
    std::set<PDFInteger> pageIndices;
    for (const AssembledPage& assembledPage : pages)
    {
        documentIndices.insert(assembledPage.documentIndex);
        pageIndices.insert(assembledPage.pageIndex);
    }

    documentIndices.erase(-1);
    pageIndices.erase(-1);

    m_flags.setFlag(SingleDocument, documentIndices.size() == 1);
    m_flags.setFlag(PrimaryDocument, documentIndices.size() > 1 && documentIndices.count(m_primaryDocumentIndex) && m_documents.count(m_primaryDocumentIndex));

    if (m_flags.testFlag(SingleDocument) && m_documents.count(*documentIndices.begin()))
    {
        const PDFDocument* document = m_documents.at(*documentIndices.begin());
        const bool pagesRemoved = pageIndices.size() < document->getCatalog()->getPageCount();
        m_flags.setFlag(RemovedPages, pagesRemoved);
    }
}

void PDFDocumentManipulator::initializeMergedObjects(PDFDocumentBuilder& documentBuilder)
{
    m_mergedObjects[MOT_OCProperties] = documentBuilder.addObject(PDFObject());
    m_mergedObjects[MOT_Form] = documentBuilder.addObject(PDFObject());
    m_mergedObjects[MOT_Names] = documentBuilder.addObject(PDFObject());
}

void PDFDocumentManipulator::finalizeMergedObjects(PDFDocumentBuilder& documentBuilder)
{
    if (!m_flags.testFlag(SingleDocument))
    {
        if (!documentBuilder.getObjectByReference(m_mergedObjects[MOT_OCProperties]).isNull())
        {
            documentBuilder.setCatalogOptionalContentProperties(m_mergedObjects[MOT_OCProperties]);
        }

        if (!documentBuilder.getObjectByReference(m_mergedObjects[MOT_Names]).isNull())
        {
            documentBuilder.setCatalogNames(m_mergedObjects[MOT_Names]);
        }

        if (!documentBuilder.getObjectByReference(m_mergedObjects[MOT_Form]).isNull())
        {
            documentBuilder.setCatalogAcroForm(m_mergedObjects[MOT_Form]);
        }
    }
}

void PDFDocumentManipulator::finalizeDocument(PDFDocument* document)
{
    auto optimizationFlags = pdf::PDFOptimizer::OptimizationFlags(PDFOptimizer::RemoveUnusedObjects |
                                                                  PDFOptimizer::ShrinkObjectStorage |
                                                                  PDFOptimizer::DereferenceSimpleObjects |
                                                                  PDFOptimizer::MergeIdenticalObjects);

    // The document edited in place keeps its object numbers, only the objects,
    // which are no longer used (removed pages, old page tree), are removed.
    const bool isEditedDocument = m_flags.testFlag(SingleDocument) || m_flags.testFlag(PrimaryDocument);
    if (m_keepObjectNumbers && isEditedDocument)
    {
        optimizationFlags = PDFOptimizer::OptimizationFlags(PDFOptimizer::RemoveUnusedObjects);
    }

    PDFOptimizer optimizer(optimizationFlags, nullptr);
    optimizer.setDocument(document);
    optimizer.optimize();
    PDFDocument mergedDocument = optimizer.takeOptimizedDocument();

    // We must adjust some objects - they can have merged objects
    pdf::PDFDocumentBuilder finalBuilder(&mergedDocument);
    if (const pdf::PDFDictionary* dictionary = finalBuilder.getDictionaryFromObject(finalBuilder.getObjectByReference(finalBuilder.getCatalogReference())))
    {
        pdf::PDFDocumentDataLoaderDecorator loader(finalBuilder.getStorage());
        pdf::PDFObjectReference ocPropertiesReference = loader.readReferenceFromDictionary(dictionary, "OCProperties");
        if (ocPropertiesReference.isValid())
        {
            finalBuilder.setObject(ocPropertiesReference, pdf::PDFObjectManipulator::removeDuplicitReferencesInArrays(finalBuilder.getObjectByReference(ocPropertiesReference)));
        }
        pdf::PDFObjectReference acroFormReference = loader.readReferenceFromDictionary(dictionary, "AcroForm");
        if (acroFormReference.isValid())
        {
            finalBuilder.setObject(acroFormReference, pdf::PDFObjectManipulator::removeDuplicitReferencesInArrays(finalBuilder.getObjectByReference(acroFormReference)));
        }
    }
    m_assembledDocument = finalBuilder.build();
}

void PDFDocumentManipulator::filterOutline(PDFDocumentBuilder& documentBuilder,
                                           const PDFDocument* singleDocument)
{
    QSharedPointer<PDFOutlineItem> outline = singleDocument->getCatalog()->getOutlineRootPtr();
    if (outline)
    {
        outline = outline->clone();
        PDFDocumentManipulatorHelper::filterOutlineItems(outline.data(), m_removedPages, m_removedNamedDestinations);

        if (outline->getChildCount() > 0)
        {
            documentBuilder.setOutline(outline.data());
        }
        else
        {
            documentBuilder.removeOutline();
        }
    }
}

void PDFDocumentManipulator::mergeOutlines(PDFDocumentBuilder& documentBuilder, const AssembledPages& pages)
{
    // Outlines of the documents follow each other in the order,
    // in which the documents appear in the assembled document.
    std::vector<PDFInteger> documentIndices;
    for (const AssembledPage& page : pages)
    {
        if (page.isDocumentPage() && std::find(documentIndices.cbegin(), documentIndices.cend(), page.documentIndex) == documentIndices.cend())
        {
            documentIndices.push_back(page.documentIndex);
        }
    }

    QSharedPointer<PDFOutlineItem> rootItem(new PDFOutlineItem());
    bool hasOutline = false;
    bool hasOutlineOfOtherDocument = false;

    for (const PDFInteger documentIndex : documentIndices)
    {
        auto it = m_outlines.find(documentIndex);
        if (it == m_outlines.cend())
        {
            continue;
        }

        QSharedPointer<PDFOutlineItem> outline = PDFOutlineItem::parse(documentBuilder.getStorage(), PDFObject::createReference(it->second));
        if (!outline || outline->getChildCount() == 0)
        {
            continue;
        }

        hasOutline = true;
        PDFDocumentManipulatorHelper::filterOutlineItems(outline.data(), m_removedPages, m_removedNamedDestinations);

        for (size_t i = 0; i < outline->getChildCount(); ++i)
        {
            rootItem->addChild(outline->getChildPtr(i));
            hasOutlineOfOtherDocument = hasOutlineOfOtherDocument || documentIndex != m_primaryDocumentIndex;
        }
    }

    const bool isPrimaryOutlineUnchanged = m_flags.testFlag(PrimaryDocument) && !hasOutlineOfOtherDocument && m_removedPages.empty();
    if (!hasOutline || isPrimaryOutlineUnchanged)
    {
        // Outline of the primary document is kept as it is
        return;
    }

    if (rootItem->getChildCount() > 0)
    {
        documentBuilder.setOutline(rootItem.data());
    }
    else
    {
        documentBuilder.removeOutline();
    }
}

void PDFDocumentManipulator::removeReferencesToRemovedPages(PDFDocumentBuilder& documentBuilder)
{
    if (m_removedPages.empty())
    {
        return;
    }

    const PDFObjectStorage* storage = documentBuilder.getStorage();
    const PDFObjectReference catalogReference = documentBuilder.getCatalogReference();

    // Objects are held by value, because the storage is modified
    const PDFObject catalogObject = documentBuilder.getObjectByReference(catalogReference);
    const PDFDictionary* catalogDictionary = documentBuilder.getDictionaryFromObject(catalogObject);
    if (!catalogDictionary)
    {
        return;
    }

    // 1) Form fields, whose widgets are on the removed pages
    std::set<PDFObjectReference> removedAnnotations;
    for (const PDFObjectReference& pageReference : m_removedPages)
    {
        const PDFObject pageObject = documentBuilder.getObjectByReference(pageReference);
        if (const PDFDictionary* pageDictionary = documentBuilder.getDictionaryFromObject(pageObject))
        {
            const PDFObject annotationsObject = documentBuilder.getObject(pageDictionary->get("Annots"));
            if (annotationsObject.isArray())
            {
                for (const PDFObject& annotation : *annotationsObject.getArray())
                {
                    if (annotation.isReference())
                    {
                        removedAnnotations.insert(annotation.getReference());
                    }
                }
            }
        }
    }

    const PDFObject formObject = catalogDictionary->get("AcroForm");
    const PDFObject formDictionaryObject = documentBuilder.getObject(formObject);
    if (const PDFDictionary* formDictionary = documentBuilder.getDictionaryFromObject(formDictionaryObject))
    {
        const PDFObject fieldsObject = documentBuilder.getObject(formDictionary->get("Fields"));
        if (fieldsObject.isArray())
        {
            std::set<PDFObjectReference> visitedFields;
            std::set<PDFObjectReference> removedFields;
            std::vector<PDFObject> fields;

            for (const PDFObject& field : *fieldsObject.getArray())
            {
                if (field.isReference() && PDFDocumentManipulatorHelper::pruneFormField(documentBuilder, field.getReference(), m_removedPages, removedAnnotations, visitedFields, removedFields))
                {
                    continue;
                }

                fields.push_back(field);
            }

            if (!removedFields.empty())
            {
                PDFObjectFactory factory;
                factory.beginDictionary();
                factory.beginDictionaryItem("Fields");
                factory << fields;
                factory.endDictionaryItem();

                // Calculation order
                const PDFObject calculationOrderObject = documentBuilder.getObject(formDictionary->get("CO"));
                if (calculationOrderObject.isArray())
                {
                    std::vector<PDFObject> calculationOrder;
                    for (const PDFObject& field : *calculationOrderObject.getArray())
                    {
                        if (!field.isReference() || !removedFields.count(field.getReference()))
                        {
                            calculationOrder.push_back(field);
                        }
                    }

                    factory.beginDictionaryItem("CO");
                    if (calculationOrder.empty())
                    {
                        factory << PDFObject();
                    }
                    else
                    {
                        factory << calculationOrder;
                    }
                    factory.endDictionaryItem();
                }

                factory.endDictionary();

                PDFObjectReference formReference;
                if (formObject.isReference())
                {
                    formReference = formObject.getReference();
                }
                else
                {
                    formReference = documentBuilder.addObject(formDictionaryObject);
                    documentBuilder.setCatalogAcroForm(formReference);
                }
                documentBuilder.mergeTo(formReference, factory.takeObject());
            }
        }
    }

    // 2) Named destinations in the name tree
    const PDFObject namesObject = catalogDictionary->get("Names");
    const PDFObject namesDictionaryObject = documentBuilder.getObject(namesObject);
    if (const PDFDictionary* namesDictionary = documentBuilder.getDictionaryFromObject(namesDictionaryObject))
    {
        auto getObject = [](const PDFObjectStorage*, const PDFObject& object) { return object; };
        std::map<QByteArray, PDFObject> destinations = PDFNameTreeLoader<PDFObject>::parse(storage, namesDictionary->get("Dests"), getObject);

        bool isChanged = false;
        for (auto it = destinations.begin(); it != destinations.end();)
        {
            if (PDFDocumentManipulatorHelper::isDestinationOfRemovedPage(storage, it->second, m_removedPages))
            {
                m_removedNamedDestinations.insert(it->first);
                it = destinations.erase(it);
                isChanged = true;
            }
            else
            {
                ++it;
            }
        }

        if (isChanged)
        {
            PDFObjectFactory factory;
            factory.beginDictionary();
            factory.beginDictionaryItem("Dests");

            if (destinations.empty())
            {
                factory << PDFObject();
            }
            else
            {
                PDFObjectFactory treeFactory;
                treeFactory.beginDictionary();
                treeFactory.beginDictionaryItem("Names");
                treeFactory.beginArray();
                for (const auto& item : destinations)
                {
                    treeFactory << WrapString(item.first);
                    treeFactory << item.second;
                }
                treeFactory.endArray();
                treeFactory.endDictionaryItem();
                treeFactory.beginDictionaryItem("Limits");
                treeFactory.beginArray();
                treeFactory << WrapString(destinations.begin()->first);
                treeFactory << WrapString(destinations.rbegin()->first);
                treeFactory.endArray();
                treeFactory.endDictionaryItem();
                treeFactory.endDictionary();

                // New object - the old tree is replaced, not merged with the new one
                factory << documentBuilder.addObject(treeFactory.takeObject());
            }

            factory.endDictionaryItem();
            factory.endDictionary();

            PDFObjectReference namesReference;
            if (namesObject.isReference())
            {
                namesReference = namesObject.getReference();
            }
            else
            {
                namesReference = documentBuilder.addObject(namesDictionaryObject);
                documentBuilder.setCatalogNames(namesReference);
            }
            documentBuilder.mergeTo(namesReference, factory.takeObject());
        }
    }

    // 3) Named destinations in the dictionary of the catalog (PDF 1.1)
    const PDFObject destinationsObject = documentBuilder.getObject(catalogDictionary->get("Dests"));
    if (const PDFDictionary* destinationsDictionary = documentBuilder.getDictionaryFromObject(destinationsObject))
    {
        PDFObjectFactory factory;
        factory.beginDictionary();

        bool isChanged = false;
        for (size_t i = 0; i < destinationsDictionary->getCount(); ++i)
        {
            if (PDFDocumentManipulatorHelper::isDestinationOfRemovedPage(storage, destinationsDictionary->getValue(i), m_removedPages))
            {
                const QByteArray name = destinationsDictionary->getKey(i).getString();
                m_removedNamedDestinations.insert(name);
                factory.beginDictionaryItem(name);
                factory << PDFObject();
                factory.endDictionaryItem();
                isChanged = true;
            }
        }

        factory.endDictionary();

        if (isChanged)
        {
            PDFObject removedDestinations = factory.takeObject();
            if (catalogDictionary->get("Dests").isReference())
            {
                documentBuilder.mergeTo(catalogDictionary->get("Dests").getReference(), qMove(removedDestinations));
            }
            else
            {
                factory.beginDictionary();
                factory.beginDictionaryItem("Dests");
                factory << removedDestinations;
                factory.endDictionaryItem();
                factory.endDictionary();
                documentBuilder.mergeTo(catalogReference, factory.takeObject());
            }
        }
    }

    // 4) Nothing else can keep the content of the removed pages in the document.
    // A reference to a removed page (for example a destination of a link) is
    // a reference to the null object.
    for (const PDFObjectReference& pageReference : m_removedPages)
    {
        documentBuilder.setObject(pageReference, PDFObject());
    }
}

void PDFDocumentManipulator::updatePageLabels(PDFDocumentBuilder& documentBuilder, const ProcessedPages& processedPages)
{
    // Page labels of the source documents
    std::map<PDFInteger, std::vector<PDFPageLabel>> pageLabelsOfDocuments;
    bool hasPageLabels = false;

    for (const ProcessedPage& processedPage : processedPages)
    {
        const PDFInteger documentIndex = processedPage.assembledPage.documentIndex;
        if (processedPage.assembledPage.isDocumentPage() && !pageLabelsOfDocuments.count(documentIndex) && m_documents.count(documentIndex))
        {
            std::vector<PDFPageLabel> pageLabels = PDFDocumentManipulatorHelper::getPageLabels(m_documents.at(documentIndex));
            hasPageLabels = hasPageLabels || !pageLabels.empty();
            pageLabelsOfDocuments[documentIndex] = std::move(pageLabels);
        }
    }

    if (!hasPageLabels)
    {
        return;
    }

    // Each page keeps the label it had in its document, pages without
    // a label (blank pages, documents without page labels) are numbered
    // by their position in the assembled document.
    struct Label
    {
        PDFPageLabel::NumberingStyle style = PDFPageLabel::NumberingStyle::DecimalArabic;
        QString prefix;
        PDFInteger number = 1;
    };

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Nums");
    factory.beginArray();

    Label previousLabel;
    for (size_t i = 0; i < processedPages.size(); ++i)
    {
        const AssembledPage& assembledPage = processedPages[i].assembledPage;

        Label label;
        label.number = PDFInteger(i) + 1;

        auto it = pageLabelsOfDocuments.find(assembledPage.documentIndex);
        if (assembledPage.isDocumentPage() && it != pageLabelsOfDocuments.cend() && !it->second.empty())
        {
            const std::vector<PDFPageLabel>& pageLabels = it->second;
            auto labelIt = std::upper_bound(pageLabels.cbegin(), pageLabels.cend(), assembledPage.pageIndex, [](PDFInteger pageIndex, const PDFPageLabel& pageLabel) { return pageIndex < pageLabel.getPageIndex(); });
            if (labelIt != pageLabels.cbegin())
            {
                const PDFPageLabel& pageLabel = *std::prev(labelIt);
                label.style = pageLabel.getNumberingStyle();
                label.prefix = pageLabel.getPrefix();
                label.number = pageLabel.getPageStartNumber() + assembledPage.pageIndex - pageLabel.getPageIndex();
            }
            else
            {
                label.number = assembledPage.pageIndex + 1;
            }
        }

        const bool isContinuation = i > 0 && label.style == previousLabel.style && label.prefix == previousLabel.prefix && label.number == previousLabel.number + 1;
        previousLabel = label;

        if (isContinuation)
        {
            continue;
        }

        factory << PDFInteger(i);
        factory.beginDictionary();

        const char* styleName = nullptr;
        switch (label.style)
        {
            case PDFPageLabel::NumberingStyle::None:
                break;

            case PDFPageLabel::NumberingStyle::DecimalArabic:
                styleName = "D";
                break;

            case PDFPageLabel::NumberingStyle::UppercaseRoman:
                styleName = "R";
                break;

            case PDFPageLabel::NumberingStyle::LowercaseRoman:
                styleName = "r";
                break;

            case PDFPageLabel::NumberingStyle::UppercaseLetters:
                styleName = "A";
                break;

            case PDFPageLabel::NumberingStyle::LowercaseLetters:
                styleName = "a";
                break;
        }

        if (styleName)
        {
            factory.beginDictionaryItem("S");
            factory << WrapName(styleName);
            factory.endDictionaryItem();
        }

        if (!label.prefix.isEmpty())
        {
            factory.beginDictionaryItem("P");
            factory << label.prefix;
            factory.endDictionaryItem();
        }

        if (label.number != 1)
        {
            factory.beginDictionaryItem("St");
            factory << label.number;
            factory.endDictionaryItem();
        }

        factory.endDictionary();
    }

    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();

    // New object - the old number tree is replaced, not merged with the new one
    const PDFObjectReference pageLabelsReference = documentBuilder.addObject(factory.takeObject());

    factory.beginDictionary();
    factory.beginDictionaryItem("PageLabels");
    factory << pageLabelsReference;
    factory.endDictionaryItem();
    factory.endDictionary();
    documentBuilder.mergeTo(documentBuilder.getCatalogReference(), factory.takeObject());
}

void PDFDocumentManipulator::addOutlineAndDocumentParts(PDFDocumentBuilder& documentBuilder,
                                                        const AssembledPages& pages,
                                                        const std::vector<PDFObjectReference>& adjustedPages)
{
    PDFInteger lastDocumentIndex = pages.front().documentIndex;

    struct DocumentPartInfo
    {
        size_t pageCount = 0;
        PDFInteger documentIndex = 0;
        bool isWholeDocument = false;
        QString caption;
        PDFObjectReference firstPageReference;
    };
    std::vector<DocumentPartInfo> documentParts = { DocumentPartInfo() };

    PDFClosedIntervalSet pageNumbers;
    PDFInteger imageCount = 0;
    PDFInteger blankPageCount = 0;
    PDFInteger totalPageCount = 0;

    auto addDocumentPartCaption = [&](PDFInteger documentIndex)
    {
        DocumentPartInfo& info = documentParts.back();

        QString documentTitle;
        if (documentIndex != -1 && m_documents.count(documentIndex))
        {
            const PDFDocument* document = m_documents.at(documentIndex);
            documentTitle = document->getInfo()->title;
            if (documentTitle.isEmpty())
            {
                documentTitle = tr("Document %1").arg(documentIndex);
            }

            if (pageNumbers.getTotalLength() < PDFInteger(document->getCatalog()->getPageCount()))
            {
                documentTitle = tr("%1, p. %2").arg(documentTitle, pageNumbers.toText(true));
            }
            else
            {
                info.isWholeDocument = true;
            }
        }
        else if (imageCount > 0 && blankPageCount == 0)
        {
            documentTitle = tr("%1 Images").arg(imageCount);
        }
        else
        {
            documentTitle = tr("%1 Pages").arg(imageCount + blankPageCount);
        }

        info.caption = documentTitle;
        info.documentIndex = documentIndex;
        info.firstPageReference = (totalPageCount < PDFInteger(adjustedPages.size())) ? adjustedPages[totalPageCount] : PDFObjectReference();

        pageNumbers = PDFClosedIntervalSet();
        imageCount = 0;
        blankPageCount = 0;
        totalPageCount += info.pageCount;
    };

    for (const AssembledPage& page : pages)
    {
        if (page.documentIndex == lastDocumentIndex)
        {
            ++documentParts.back().pageCount;
        }
        else
        {
            addDocumentPartCaption(lastDocumentIndex);
            documentParts.push_back(DocumentPartInfo());
            ++documentParts.back().pageCount;
            lastDocumentIndex = page.documentIndex;
        }

        if (page.isDocumentPage())
        {
            pageNumbers.addValue(page.pageIndex + 1);
        }

        if (page.isImagePage())
        {
            ++imageCount;
        }

        if (page.isBlankPage())
        {
            ++blankPageCount;
        }
    }
    addDocumentPartCaption(lastDocumentIndex);

    std::vector<size_t> documentPartPageCounts;
    std::transform(documentParts.cbegin(), documentParts.cend(), std::back_inserter(documentPartPageCounts), [](const auto& part) { return part.pageCount; });
    documentBuilder.createDocumentParts(documentPartPageCounts);

    if (m_outlineMode == OutlineMode::Merge)
    {
        // Top level items of the outlines of the documents follow each other,
        // items pointing to the pages, which are not used, are omitted.
        mergeOutlines(documentBuilder, pages);
    }
    else if (m_outlineMode != OutlineMode::NoOutline)
    {
        QSharedPointer<PDFOutlineItem> rootItem(new PDFOutlineItem());

        for (const DocumentPartInfo& info : documentParts)
        {
            QSharedPointer<PDFOutlineItem> documentPartItem(new PDFOutlineItem);
            documentPartItem->setAction(PDFActionPtr(new PDFActionGoTo(PDFDestination::createFit(info.firstPageReference), PDFDestination())));
            documentPartItem->setTitle(info.caption);
            documentPartItem->setFontBold(true);

            if (m_outlineMode == OutlineMode::Join && info.isWholeDocument)
            {
                const PDFInteger documentIndex = info.documentIndex;
                QSharedPointer<PDFOutlineItem> outline = PDFOutlineItem::parse(documentBuilder.getStorage(), PDFObject::createReference(m_outlines.at(documentIndex)));
                if (outline)
                {
                    for (size_t i = 0; i < outline->getChildCount(); ++i)
                    {
                        documentPartItem->addChild(outline->getChildPtr(i));
                    }
                }
            }

            rootItem->addChild(std::move(documentPartItem));
        }

        documentBuilder.setOutline(rootItem.data());
    }
}

PDFDocumentManipulator::OutlineMode PDFDocumentManipulator::getOutlineMode() const
{
    return m_outlineMode;
}

void PDFDocumentManipulator::setOutlineMode(OutlineMode outlineMode)
{
    m_outlineMode = outlineMode;
}

}   // namespace pdf
