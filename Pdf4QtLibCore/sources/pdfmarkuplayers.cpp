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

#include "pdfmarkuplayers.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfoptionalcontent.h"
#include "pdfannotation.h"

#include <set>

namespace pdf
{

/// Helper functions of the markup layers, which edit the optional content
/// properties of the catalog
class PDFMarkupLayersHelper
{
public:
    PDFMarkupLayersHelper() = delete;

    /// Returns the optional content properties of the catalog (dereferenced)
    static PDFDictionaryBuilder getOCProperties(const PDFDocumentBuilder* builder)
    {
        const PDFObjectStorage* storage = builder->getStorage();
        const PDFDictionary* catalog = storage->getDictionaryFromObject(builder->getObjectByReference(builder->getCatalogReference()));
        const PDFDictionary* properties = catalog ? storage->getDictionaryFromObject(catalog->get("OCProperties")) : nullptr;
        return properties ? PDFDictionaryBuilder(*properties) : PDFDictionaryBuilder();
    }

    /// Writes the optional content properties into the catalog
    static void setOCProperties(PDFDocumentBuilder* builder, PDFDictionaryBuilder properties)
    {
        const PDFObjectStorage* storage = builder->getStorage();
        const PDFDictionary* catalog = storage->getDictionaryFromObject(builder->getObjectByReference(builder->getCatalogReference()));
        const PDFObject propertiesObject = catalog ? catalog->get("OCProperties") : PDFObject();

        PDFObject object = PDFObject::createDictionary(std::move(properties));
        if (propertiesObject.isReference())
        {
            builder->setObject(propertiesObject.getReference(), std::move(object));
        }
        else
        {
            builder->setCatalogOptionalContentProperties(builder->addObject(std::move(object)));
        }
    }

    /// Returns the default configuration (entry D) of the optional content properties
    static PDFDictionaryBuilder getDefaultConfiguration(const PDFObjectStorage* storage, const PDFDictionaryBuilder& properties)
    {
        const PDFDictionary* configuration = storage->getDictionaryFromObject(properties.get("D"));
        return configuration ? PDFDictionaryBuilder(*configuration) : PDFDictionaryBuilder();
    }

    /// Returns items of the array (dereferenced object), or an empty array
    static PDFArrayBuilder getArray(const PDFObjectStorage* storage, const PDFObject& object)
    {
        const PDFObject& dereferencedObject = storage->getObject(object);
        return dereferencedObject.isArray() ? PDFArrayBuilder(*dereferencedObject.getArray()) : PDFArrayBuilder();
    }

    static bool containsReference(const PDFArrayBuilder& array, PDFObjectReference reference)
    {
        for (const PDFObject& item : array)
        {
            if (item.isReference() && item.getReference() == reference)
            {
                return true;
            }
        }
        return false;
    }

    /// Returns the array without the reference
    static PDFArrayBuilder removeReference(const PDFArrayBuilder& array, PDFObjectReference reference)
    {
        PDFArrayBuilder result;
        for (const PDFObject& item : array)
        {
            if (!(item.isReference() && item.getReference() == reference))
            {
                result.appendItem(item);
            }
        }
        return result;
    }

    /// Removes the reference from the order array and from its nested (direct)
    /// arrays. Nested arrays, which are empty or hold only their label, are removed.
    static PDFArrayBuilder removeReferenceFromOrder(const PDFArrayBuilder& array, PDFObjectReference reference)
    {
        PDFArrayBuilder result;
        for (const PDFObject& item : array)
        {
            if (item.isReference() && item.getReference() == reference)
            {
                continue;
            }

            if (item.isArray())
            {
                PDFArrayBuilder nested = removeReferenceFromOrder(PDFArrayBuilder(*item.getArray()), reference);
                const bool isOnlyLabel = nested.getCount() == 1 && nested.getItem(0).isString();
                if (nested.isEmpty() || isOnlyLabel)
                {
                    continue;
                }
                result.appendItem(PDFObject::createArray(std::move(nested)));
                continue;
            }

            result.appendItem(item);
        }
        return result;
    }

    /// Adds the reference to the group of the markup layers in the order array
    static PDFArrayBuilder addReferenceToOrder(const PDFObjectStorage* storage, const PDFArrayBuilder& array, PDFObjectReference reference)
    {
        PDFArrayBuilder result = array;
        for (size_t i = 0; i < result.getCount(); ++i)
        {
            const PDFObject& item = result.getItem(i);
            if (!item.isArray())
            {
                continue;
            }

            PDFArrayBuilder nested(*item.getArray());
            bool isMarkupGroup = nested.getCount() > 0 && nested.getItem(0).isString() &&
                                 nested.getItem(0).getString() == PDFMarkupLayers::ORDER_GROUP_LABEL;
            for (const PDFObject& nestedItem : nested)
            {
                if (nestedItem.isReference() && PDFMarkupLayers::isMarkupLayer(storage, nestedItem.getReference()))
                {
                    isMarkupGroup = true;
                }
            }

            if (isMarkupGroup)
            {
                nested.appendItem(PDFObject::createReference(reference));
                result.setItem(PDFObject::createArray(std::move(nested)), i);
                return result;
            }
        }

        PDFArrayBuilder group;
        group.appendItem(PDFObject::createString(QByteArray(PDFMarkupLayers::ORDER_GROUP_LABEL)));
        group.appendItem(PDFObject::createReference(reference));
        result.appendItem(PDFObject::createArray(std::move(group)));
        return result;
    }

    /// Collects the references of the optional content groups in the order array
    static void collectOrder(const PDFObjectStorage* storage, const PDFObject& object, std::vector<PDFObjectReference>& references, std::set<PDFObjectReference>& visited, int depth)
    {
        if (depth > 32)
        {
            return;
        }

        if (object.isReference())
        {
            const PDFObjectReference reference = object.getReference();
            if (visited.count(reference))
            {
                return;
            }
            visited.insert(reference);

            const PDFObject& dereferencedObject = storage->getObject(reference);
            if (dereferencedObject.isArray())
            {
                collectOrder(storage, dereferencedObject, references, visited, depth + 1);
            }
            else
            {
                references.push_back(reference);
            }
            return;
        }

        if (object.isArray())
        {
            for (const PDFObject& item : *object.getArray())
            {
                collectOrder(storage, item, references, visited, depth + 1);
            }
        }
    }

    /// Sets an entry of the dictionary of the annotation (null object removes it)
    static void setAnnotationEntry(PDFDocumentBuilder* builder, PDFObjectReference annotation, const char* key, PDFObject value)
    {
        const PDFObjectStorage* storage = builder->getStorage();
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
        if (!dictionary)
        {
            return;
        }

        PDFDictionaryBuilder annotationBuilder(*dictionary);
        if (value.isNull())
        {
            annotationBuilder.removeEntry(key);
        }
        else
        {
            annotationBuilder.setEntry(PDFInplaceOrMemoryString(key), std::move(value));
        }
        builder->setObject(annotation, PDFObject::createDictionary(std::move(annotationBuilder)));
    }

    /// Returns true, if the annotation dictionary is a markup, which can be placed on a layer
    static bool isLayerMarkup(const PDFObjectStorage* storage, const PDFDictionary* dictionary)
    {
        if (!dictionary)
        {
            return false;
        }

        PDFDocumentDataLoaderDecorator loader(storage);
        const QByteArray subtype = loader.readNameFromDictionary(dictionary, "Subtype");
        if (subtype.isEmpty() || subtype == "Link" || subtype == "Popup" || subtype == "Widget")
        {
            return false;
        }

        return !dictionary->hasKey("IRT");
    }
};

std::vector<PDFMarkupLayers::Layer> PDFMarkupLayers::getLayers(const PDFDocument* document)
{
    std::vector<Layer> layers;

    if (!document)
    {
        return layers;
    }

    const PDFObjectStorage* storage = &document->getStorage();
    const PDFOptionalContentProperties* properties = document->getCatalog()->getOptionalContentProperties();
    if (!properties || !properties->isValid())
    {
        return layers;
    }

    const PDFOptionalContentConfiguration& configuration = properties->getDefaultConfiguration();

    // Layers in the order of the layers panel, then the layers missing in the order
    std::vector<PDFObjectReference> references;
    std::set<PDFObjectReference> visited;
    PDFMarkupLayersHelper::collectOrder(storage, configuration.getOrder(), references, visited, 0);
    for (const PDFObjectReference& reference : properties->getAllOptionalContentGroups())
    {
        if (std::find(references.cbegin(), references.cend(), reference) == references.cend())
        {
            references.push_back(reference);
        }
    }

    const std::vector<PDFObjectReference>& onArray = configuration.getOnArray();
    const std::vector<PDFObjectReference>& offArray = configuration.getOffArray();

    for (const PDFObjectReference& reference : references)
    {
        if (!properties->hasOptionalContentGroup(reference) || !isMarkupLayer(storage, reference))
        {
            continue;
        }

        const PDFOptionalContentGroup& group = properties->getOptionalContentGroup(reference);

        Layer layer;
        layer.ocg = reference;
        layer.name = group.getName();

        if (configuration.getBaseState() == PDFOptionalContentConfiguration::BaseState::OFF)
        {
            layer.visible = std::find(onArray.cbegin(), onArray.cend(), reference) != onArray.cend();
        }
        else
        {
            layer.visible = std::find(offArray.cbegin(), offArray.cend(), reference) == offArray.cend();
        }

        layer.printed = group.getUsagePrintState() != OCState::OFF;
        layers.push_back(std::move(layer));
    }

    return layers;
}

bool PDFMarkupLayers::isMarkupLayer(const PDFObjectStorage* storage, PDFObjectReference ocg)
{
    const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(ocg));
    if (!dictionary)
    {
        return false;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    return loader.readNameFromDictionary(dictionary, "Type") == "OCG" && loader.readBooleanFromDictionary(dictionary, MARKUP_LAYER_KEY, false);
}

QString PDFMarkupLayers::getAnnotationLayerName(const PDFObjectStorage* storage, PDFObjectReference annotation)
{
    const PDFObjectReference layer = getAnnotationLayer(storage, annotation);
    const PDFDictionary* dictionary = layer.isValid() ? storage->getDictionaryFromObject(storage->getObject(layer)) : nullptr;
    if (!dictionary)
    {
        return QString();
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    if (loader.readNameFromDictionary(dictionary, "Type") == "OCMD")
    {
        // Membership dictionary - name of the first group
        const PDFObject& groups = storage->getObject(dictionary->get("OCGs"));
        PDFObjectReference group;
        if (groups.isArray() && groups.getArray()->getCount() > 0 && groups.getArray()->getItem(0).isReference())
        {
            group = groups.getArray()->getItem(0).getReference();
        }
        else if (dictionary->get("OCGs").isReference())
        {
            group = dictionary->get("OCGs").getReference();
        }

        dictionary = group.isValid() ? storage->getDictionaryFromObject(storage->getObject(group)) : nullptr;
        if (!dictionary)
        {
            return QString();
        }
    }

    return loader.readTextStringFromDictionary(dictionary, "Name", QString());
}

PDFObjectReference PDFMarkupLayers::getAnnotationLayer(const PDFObjectStorage* storage, PDFObjectReference annotation)
{
    const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
    if (dictionary && dictionary->get("OC").isReference())
    {
        return dictionary->get("OC").getReference();
    }

    return PDFObjectReference();
}

PDFObjectReference PDFMarkupLayers::createLayer(PDFDocumentBuilder* builder, const QString& name)
{
    const PDFObjectStorage* storage = builder->getStorage();

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << WrapName("OCG");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Name");
    factory << name;
    factory.endDictionaryItem();
    factory.beginDictionaryItem(MARKUP_LAYER_KEY);
    factory << true;
    factory.endDictionaryItem();
    factory.endDictionary();
    const PDFObjectReference ocg = builder->addObject(factory.takeObject());

    PDFDictionaryBuilder properties = PDFMarkupLayersHelper::getOCProperties(builder);
    PDFArrayBuilder groups = PDFMarkupLayersHelper::getArray(storage, properties.get("OCGs"));
    PDFDictionaryBuilder configuration = PDFMarkupLayersHelper::getDefaultConfiguration(storage, properties);

    // A document without an order lists all of its layers in the order, so the
    // layers panel still shows them, when the order is created
    const bool hasOrder = storage->getObject(configuration.get("Order")).isArray();
    PDFArrayBuilder order = PDFMarkupLayersHelper::getArray(storage, configuration.get("Order"));
    if (!hasOrder)
    {
        for (const PDFObject& group : groups)
        {
            order.appendItem(group);
        }
    }

    groups.appendItem(PDFObject::createReference(ocg));
    order = PDFMarkupLayersHelper::addReferenceToOrder(storage, order, ocg);

    if (configuration.getCount() == 0)
    {
        configuration.setEntry(PDFInplaceOrMemoryString("Name"), PDFObject::createString(QByteArray("Default")));
    }

    // Base state OFF would hide the new layer
    PDFArrayBuilder onArray = PDFMarkupLayersHelper::getArray(storage, configuration.get("ON"));
    PDFDocumentDataLoaderDecorator loader(storage);
    if (loader.readNameFromDictionary(configuration.getDictionary(), "BaseState") == "OFF")
    {
        onArray.appendItem(PDFObject::createReference(ocg));
        configuration.setEntry(PDFInplaceOrMemoryString("ON"), PDFObject::createArray(std::move(onArray)));
    }

    configuration.setEntry(PDFInplaceOrMemoryString("Order"), PDFObject::createArray(std::move(order)));
    properties.setEntry(PDFInplaceOrMemoryString("OCGs"), PDFObject::createArray(std::move(groups)));
    properties.setEntry(PDFInplaceOrMemoryString("D"), PDFObject::createDictionary(std::move(configuration)));
    PDFMarkupLayersHelper::setOCProperties(builder, std::move(properties));

    return ocg;
}

void PDFMarkupLayers::renameLayer(PDFDocumentBuilder* builder, PDFObjectReference ocg, const QString& name)
{
    const PDFObjectStorage* storage = builder->getStorage();
    const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(ocg));
    if (!dictionary)
    {
        return;
    }

    PDFObjectFactory factory;
    factory << name;

    PDFDictionaryBuilder groupBuilder(*dictionary);
    groupBuilder.setEntry(PDFInplaceOrMemoryString("Name"), factory.takeObject());
    builder->setObject(ocg, PDFObject::createDictionary(std::move(groupBuilder)));
}

void PDFMarkupLayers::removeLayer(PDFDocumentBuilder* builder, PDFObjectReference ocg)
{
    const PDFObjectStorage* storage = builder->getStorage();

    // Markups of the layer stay, they are moved out of the layer
    PDFDocument document = builder->build();
    setAnnotationsLayer(builder, getLayerAnnotations(&document, ocg), PDFObjectReference());

    PDFDictionaryBuilder properties = PDFMarkupLayersHelper::getOCProperties(builder);
    if (properties.isEmpty())
    {
        return;
    }

    PDFArrayBuilder groups = PDFMarkupLayersHelper::removeReference(PDFMarkupLayersHelper::getArray(storage, properties.get("OCGs")), ocg);
    PDFDictionaryBuilder configuration = PDFMarkupLayersHelper::getDefaultConfiguration(storage, properties);

    for (const char* key : { "ON", "OFF", "Locked" })
    {
        if (configuration.hasKey(key))
        {
            configuration.setEntry(PDFInplaceOrMemoryString(key), PDFObject::createArray(PDFMarkupLayersHelper::removeReference(PDFMarkupLayersHelper::getArray(storage, configuration.get(key)), ocg)));
        }
    }

    if (configuration.hasKey("Order"))
    {
        configuration.setEntry(PDFInplaceOrMemoryString("Order"), PDFObject::createArray(PDFMarkupLayersHelper::removeReferenceFromOrder(PDFMarkupLayersHelper::getArray(storage, configuration.get("Order")), ocg)));
    }

    if (configuration.hasKey("RBGroups"))
    {
        PDFArrayBuilder radioButtonGroups;
        for (const PDFObject& group : PDFMarkupLayersHelper::getArray(storage, configuration.get("RBGroups")))
        {
            radioButtonGroups.appendItem(PDFObject::createArray(PDFMarkupLayersHelper::removeReference(PDFMarkupLayersHelper::getArray(storage, group), ocg)));
        }
        configuration.setEntry(PDFInplaceOrMemoryString("RBGroups"), PDFObject::createArray(std::move(radioButtonGroups)));
    }

    if (configuration.hasKey("AS"))
    {
        PDFArrayBuilder usageApplications;
        for (const PDFObject& usageApplicationObject : PDFMarkupLayersHelper::getArray(storage, configuration.get("AS")))
        {
            const PDFDictionary* usageApplication = storage->getDictionaryFromObject(usageApplicationObject);
            if (!usageApplication)
            {
                continue;
            }

            PDFDictionaryBuilder usageApplicationBuilder(*usageApplication);
            usageApplicationBuilder.setEntry(PDFInplaceOrMemoryString("OCGs"), PDFObject::createArray(PDFMarkupLayersHelper::removeReference(PDFMarkupLayersHelper::getArray(storage, usageApplication->get("OCGs")), ocg)));
            usageApplications.appendItem(PDFObject::createDictionary(std::move(usageApplicationBuilder)));
        }
        configuration.setEntry(PDFInplaceOrMemoryString("AS"), PDFObject::createArray(std::move(usageApplications)));
    }

    if (groups.isEmpty())
    {
        // The last layer of the document - the optional content properties are removed
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("OCProperties");
        factory << PDFObject();
        factory.endDictionaryItem();
        factory.endDictionary();
        builder->mergeTo(builder->getCatalogReference(), factory.takeObject());
        return;
    }

    properties.setEntry(PDFInplaceOrMemoryString("OCGs"), PDFObject::createArray(std::move(groups)));
    properties.setEntry(PDFInplaceOrMemoryString("D"), PDFObject::createDictionary(std::move(configuration)));
    PDFMarkupLayersHelper::setOCProperties(builder, std::move(properties));
}

void PDFMarkupLayers::setLayerVisible(PDFDocumentBuilder* builder, PDFObjectReference ocg, bool visible)
{
    const PDFObjectStorage* storage = builder->getStorage();
    PDFDictionaryBuilder properties = PDFMarkupLayersHelper::getOCProperties(builder);
    if (properties.isEmpty())
    {
        return;
    }

    PDFDictionaryBuilder configuration = PDFMarkupLayersHelper::getDefaultConfiguration(storage, properties);
    PDFArrayBuilder onArray = PDFMarkupLayersHelper::removeReference(PDFMarkupLayersHelper::getArray(storage, configuration.get("ON")), ocg);
    PDFArrayBuilder offArray = PDFMarkupLayersHelper::removeReference(PDFMarkupLayersHelper::getArray(storage, configuration.get("OFF")), ocg);
    (visible ? onArray : offArray).appendItem(PDFObject::createReference(ocg));

    configuration.setEntry(PDFInplaceOrMemoryString("ON"), PDFObject::createArray(std::move(onArray)));
    configuration.setEntry(PDFInplaceOrMemoryString("OFF"), PDFObject::createArray(std::move(offArray)));
    properties.setEntry(PDFInplaceOrMemoryString("D"), PDFObject::createDictionary(std::move(configuration)));
    PDFMarkupLayersHelper::setOCProperties(builder, std::move(properties));
}

void PDFMarkupLayers::setLayerPrinted(PDFDocumentBuilder* builder, PDFObjectReference ocg, bool printed)
{
    const PDFObjectStorage* storage = builder->getStorage();
    const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(ocg));
    PDFDictionaryBuilder properties = PDFMarkupLayersHelper::getOCProperties(builder);
    if (!dictionary || properties.isEmpty())
    {
        return;
    }

    // Print usage of the group
    const PDFDictionary* usage = storage->getDictionaryFromObject(dictionary->get("Usage"));
    PDFDictionaryBuilder usageBuilder = usage ? PDFDictionaryBuilder(*usage) : PDFDictionaryBuilder();
    PDFDictionaryBuilder printBuilder;
    printBuilder.setEntry(PDFInplaceOrMemoryString("PrintState"), PDFObject::createName(QByteArray(printed ? "ON" : "OFF")));
    usageBuilder.setEntry(PDFInplaceOrMemoryString("Print"), PDFObject::createDictionary(std::move(printBuilder)));

    PDFDictionaryBuilder groupBuilder(*dictionary);
    groupBuilder.setEntry(PDFInplaceOrMemoryString("Usage"), PDFObject::createDictionary(std::move(usageBuilder)));
    builder->setObject(ocg, PDFObject::createDictionary(std::move(groupBuilder)));

    // The print usage is applied to printing by the usage application of the
    // default configuration (entry AS with the event Print)
    PDFDictionaryBuilder configuration = PDFMarkupLayersHelper::getDefaultConfiguration(storage, properties);
    PDFArrayBuilder usageApplications = PDFMarkupLayersHelper::getArray(storage, configuration.get("AS"));
    PDFDocumentDataLoaderDecorator loader(storage);

    bool found = false;
    for (size_t i = 0; i < usageApplications.getCount(); ++i)
    {
        const PDFDictionary* usageApplication = storage->getDictionaryFromObject(usageApplications.getItem(i));
        if (!usageApplication || loader.readNameFromDictionary(usageApplication, "Event") != "Print")
        {
            continue;
        }

        found = true;
        PDFArrayBuilder groups = PDFMarkupLayersHelper::getArray(storage, usageApplication->get("OCGs"));
        if (!PDFMarkupLayersHelper::containsReference(groups, ocg))
        {
            groups.appendItem(PDFObject::createReference(ocg));
            PDFDictionaryBuilder usageApplicationBuilder(*usageApplication);
            usageApplicationBuilder.setEntry(PDFInplaceOrMemoryString("OCGs"), PDFObject::createArray(std::move(groups)));
            usageApplications.setItem(PDFObject::createDictionary(std::move(usageApplicationBuilder)), i);
        }
        break;
    }

    if (!found)
    {
        PDFArrayBuilder groups;
        groups.appendItem(PDFObject::createReference(ocg));
        PDFArrayBuilder category;
        category.appendItem(PDFObject::createName(QByteArray("Print")));

        PDFDictionaryBuilder usageApplicationBuilder;
        usageApplicationBuilder.setEntry(PDFInplaceOrMemoryString("Event"), PDFObject::createName(QByteArray("Print")));
        usageApplicationBuilder.setEntry(PDFInplaceOrMemoryString("OCGs"), PDFObject::createArray(std::move(groups)));
        usageApplicationBuilder.setEntry(PDFInplaceOrMemoryString("Category"), PDFObject::createArray(std::move(category)));
        usageApplications.appendItem(PDFObject::createDictionary(std::move(usageApplicationBuilder)));
    }

    configuration.setEntry(PDFInplaceOrMemoryString("AS"), PDFObject::createArray(std::move(usageApplications)));
    properties.setEntry(PDFInplaceOrMemoryString("D"), PDFObject::createDictionary(std::move(configuration)));
    PDFMarkupLayersHelper::setOCProperties(builder, std::move(properties));
}

void PDFMarkupLayers::setAnnotationsLayer(PDFDocumentBuilder* builder, const std::vector<PDFObjectReference>& annotations, PDFObjectReference ocg)
{
    const PDFObjectStorage* storage = builder->getStorage();
    const PDFObject layerObject = ocg.isValid() ? PDFObject::createReference(ocg) : PDFObject();

    for (const PDFObjectReference& annotation : annotations)
    {
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
        if (!dictionary)
        {
            continue;
        }

        const PDFObject popupObject = dictionary->get("Popup");
        PDFMarkupLayersHelper::setAnnotationEntry(builder, annotation, "OC", layerObject);

        if (popupObject.isReference())
        {
            PDFMarkupLayersHelper::setAnnotationEntry(builder, popupObject.getReference(), "OC", layerObject);
        }
    }

}

void PDFMarkupLayers::setAnnotationsHidden(PDFDocumentBuilder* builder, const std::vector<PDFObjectReference>& annotations, bool hidden)
{
    const PDFObjectStorage* storage = builder->getStorage();
    PDFDocumentDataLoaderDecorator loader(storage);

    for (const PDFObjectReference& annotation : annotations)
    {
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
        if (!dictionary)
        {
            continue;
        }

        PDFInteger flags = loader.readIntegerFromDictionary(dictionary, "F", 0);
        flags = hidden ? (flags | PDFAnnotation::Hidden) : (flags & ~PDFInteger(PDFAnnotation::Hidden));
        PDFMarkupLayersHelper::setAnnotationEntry(builder, annotation, "F", PDFObject::createInteger(flags));
    }

}

bool PDFMarkupLayers::isAnnotationHidden(const PDFObjectStorage* storage, PDFObjectReference annotation)
{
    const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
    PDFDocumentDataLoaderDecorator loader(storage);
    return dictionary && (loader.readIntegerFromDictionary(dictionary, "F", 0) & PDFAnnotation::Hidden);
}

std::vector<PDFObjectReference> PDFMarkupLayers::getLayerAnnotations(const PDFDocument* document, PDFObjectReference ocg)
{
    std::vector<PDFObjectReference> result;
    if (!document || !ocg.isValid())
    {
        return result;
    }

    const PDFObjectStorage* storage = &document->getStorage();
    const PDFCatalog* catalog = document->getCatalog();
    for (size_t pageIndex = 0, pageCount = catalog->getPageCount(); pageIndex < pageCount; ++pageIndex)
    {
        for (const PDFObjectReference& annotation : catalog->getPage(pageIndex)->getAnnotations())
        {
            if (getAnnotationLayer(storage, annotation) == ocg)
            {
                result.push_back(annotation);
            }
        }
    }

    return result;
}

std::vector<PDFObjectReference> PDFMarkupLayers::getHiddenMarkups(const PDFDocument* document)
{
    std::vector<PDFObjectReference> result;
    if (!document)
    {
        return result;
    }

    const PDFObjectStorage* storage = &document->getStorage();
    const PDFCatalog* catalog = document->getCatalog();
    for (size_t pageIndex = 0, pageCount = catalog->getPageCount(); pageIndex < pageCount; ++pageIndex)
    {
        for (const PDFObjectReference& annotation : catalog->getPage(pageIndex)->getAnnotations())
        {
            const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
            if (PDFMarkupLayersHelper::isLayerMarkup(storage, dictionary) && isAnnotationHidden(storage, annotation))
            {
                result.push_back(annotation);
            }
        }
    }

    return result;
}

std::vector<PDFObjectReference> PDFMarkupLayers::findNewMarkups(const PDFDocument* oldDocument, const PDFDocument* newDocument)
{
    std::vector<PDFObjectReference> result;
    if (!oldDocument || !newDocument)
    {
        return result;
    }

    std::set<PDFObjectReference> oldAnnotations;
    const PDFCatalog* oldCatalog = oldDocument->getCatalog();
    for (size_t pageIndex = 0, pageCount = oldCatalog->getPageCount(); pageIndex < pageCount; ++pageIndex)
    {
        const std::vector<PDFObjectReference>& annotations = oldCatalog->getPage(pageIndex)->getAnnotations();
        oldAnnotations.insert(annotations.cbegin(), annotations.cend());
    }

    const PDFObjectStorage* storage = &newDocument->getStorage();
    const PDFCatalog* newCatalog = newDocument->getCatalog();
    for (size_t pageIndex = 0, pageCount = newCatalog->getPageCount(); pageIndex < pageCount; ++pageIndex)
    {
        for (const PDFObjectReference& annotation : newCatalog->getPage(pageIndex)->getAnnotations())
        {
            if (oldAnnotations.count(annotation))
            {
                continue;
            }

            const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
            if (PDFMarkupLayersHelper::isLayerMarkup(storage, dictionary) && !dictionary->hasKey("OC"))
            {
                result.push_back(annotation);
            }
        }
    }

    return result;
}

}   // namespace pdf
