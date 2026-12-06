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

#include "pdfvectorsnapshot.h"
#include "pdfannotation.h"
#include "pdfannotationflattener.h"
#include "pdfcms.h"
#include "pdfconstants.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdffont.h"
#include "pdfimage.h"
#include "pdfoptionalcontent.h"
#include "pdfpagecontentprocessor.h"
#include "pdfsecurityhandler.h"

#include <QBuffer>
#include <QUuid>

#include <zlib.h>

#include <algorithm>
#include <memory>
#include <set>

#include "pdfdbgheap.h"

namespace pdf
{

/// Content processor, which reports the image XObjects drawn on the page and their
/// places, so the images not drawn in the region of the snapshot can be left out
class PDFVectorSnapshotImageCollector : public PDFPageContentProcessor
{
public:
    PDFVectorSnapshotImageCollector(const PDFPage* page,
                                    const PDFDocument* document,
                                    const PDFFontCache* fontCache,
                                    const PDFCMS* cms,
                                    const PDFOptionalContentActivity* optionalContentActivity,
                                    const PDFMeshQualitySettings& meshQualitySettings,
                                    const QRectF& region) :
        PDFPageContentProcessor(page, document, fontCache, nullptr, cms, optionalContentActivity, QTransform(), meshQualitySettings),
        m_region(region)
    {
    }

    /// Images drawn (at least once) in the region
    const std::set<PDFObjectReference>& getInsideImages() const { return m_insideImages; }

    /// Images drawn outside of the region (or hidden by a layer)
    const std::set<PDFObjectReference>& getOutsideImages() const { return m_outsideImages; }

protected:
    virtual bool isContentKindSuppressed(ContentKind kind) const override
    {
        switch (kind)
        {
            case ContentKind::Images:
            case ContentKind::Tiling:
            case ContentKind::Forms:
                return false;

            default:
                return true;
        }
    }

    virtual bool performOriginalImagePainting(const PDFImage& image, const PDFStream* stream, PDFObjectReference reference) override
    {
        Q_UNUSED(image);
        Q_UNUSED(stream);

        if (!reference.isValid())
        {
            // Inline images are part of the content stream
            return true;
        }

        if (isContentSuppressed())
        {
            m_outsideImages.insert(reference);
            return true;
        }

        // Image space is the unit square
        const QTransform& ctm = getGraphicState()->getCurrentTransformationMatrix();
        const QRectF imageRectangle = ctm.map(QPolygonF(QRectF(0.0, 0.0, 1.0, 1.0))).boundingRect();
        if (imageRectangle.intersects(m_region) || imageRectangle.isEmpty())
        {
            m_insideImages.insert(reference);
        }
        else
        {
            m_outsideImages.insert(reference);
        }
        return true;
    }

private:
    QRectF m_region;
    std::set<PDFObjectReference> m_insideImages;
    std::set<PDFObjectReference> m_outsideImages;
};

class PDFVectorSnapshotHelper
{
public:
    PDFVectorSnapshotHelper() = delete;

    /// Returns the decoded content streams of the page joined into one stream
    static QByteArray getPageContent(const PDFObjectStorage* storage, const PDFObject& contents)
    {
        QByteArray result;

        const PDFObject& object = storage->getObject(contents);
        if (object.isStream())
        {
            result = storage->getDecodedStream(object.getStream());
        }
        else if (object.isArray())
        {
            const PDFArray* array = object.getArray();
            for (size_t i = 0, count = array->getCount(); i < count; ++i)
            {
                const PDFObject& item = storage->getObject(array->getItem(i));
                if (item.isStream())
                {
                    // Content streams are separated by a white space (PDF 2.0, 7.8.2)
                    result.append(storage->getDecodedStream(item.getStream()));
                    result.append('\n');
                }
            }
        }

        return result;
    }

    /// Creates a form XObject drawing the content of the page. A single content stream
    /// of a document, which is not encrypted, is taken as it is (with its filters), so
    /// a large content of a sheet need not be decoded and compressed again.
    static PDFObject createContentForm(const PDFObjectStorage* storage, const PDFObject& contents, PDFDictionaryBuilder dictionary)
    {
        const PDFObject& object = storage->getObject(contents);
        const PDFSecurityHandler* securityHandler = storage->getSecurityHandler();
        const bool isEncrypted = securityHandler && securityHandler->getMode() != EncryptionMode::None;
        if (object.isStream() && !isEncrypted)
        {
            const PDFStream* stream = object.getStream();
            const PDFDictionary* streamDictionary = stream->getDictionary();
            for (const char* key : { "Filter", "DecodeParms" })
            {
                const PDFObject& value = storage->getObject(streamDictionary->get(key));
                if (!value.isNull())
                {
                    dictionary.setEntry(PDFInplaceOrMemoryString(key), value);
                }
            }

            QByteArray data = *stream->getContent();
            dictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(data.size()));
            return PDFObject::createStream(PDFStream(std::move(dictionary), std::move(data)));
        }

        return createFlateStream(std::move(dictionary), getPageContent(storage, contents));
    }

    /// Creates a stream compressed by the Flate filter (fast compression, the content
    /// of a sheet can have tens of megabytes)
    static PDFObject createFlateStream(PDFDictionaryBuilder dictionary, const QByteArray& data)
    {
        QByteArray compressed;
        uLongf compressedSize = compressBound(uLong(data.size()));
        compressed.resize(qsizetype(compressedSize));
        if (compress2(reinterpret_cast<Bytef*>(compressed.data()), &compressedSize, reinterpret_cast<const Bytef*>(data.constData()), uLong(data.size()), Z_BEST_SPEED) != Z_OK)
        {
            dictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(data.size()));
            return PDFObject::createStream(PDFStream(std::move(dictionary), QByteArray(data)));
        }
        compressed.resize(qsizetype(compressedSize));
        dictionary.setEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createName("FlateDecode"));
        dictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(compressed.size()));
        return PDFObject::createStream(PDFStream(std::move(dictionary), std::move(compressed)));
    }

    static PDFObject createRectangle(const QRectF& rectangle)
    {
        PDFArrayBuilder array;
        array.appendItem(PDFObject::createReal(rectangle.left()));
        array.appendItem(PDFObject::createReal(rectangle.top()));
        array.appendItem(PDFObject::createReal(rectangle.right()));
        array.appendItem(PDFObject::createReal(rectangle.bottom()));
        return PDFObject::createArray(std::move(array));
    }

    static PDFObject createMatrix(const QTransform& matrix)
    {
        PDFArrayBuilder array;
        array.appendItem(PDFObject::createReal(matrix.m11()));
        array.appendItem(PDFObject::createReal(matrix.m12()));
        array.appendItem(PDFObject::createReal(matrix.m21()));
        array.appendItem(PDFObject::createReal(matrix.m22()));
        array.appendItem(PDFObject::createReal(matrix.dx()));
        array.appendItem(PDFObject::createReal(matrix.dy()));
        return PDFObject::createArray(std::move(array));
    }

    static PDFObject createReferenceArray(const std::vector<PDFObjectReference>& references)
    {
        PDFArrayBuilder array;
        for (const PDFObjectReference& reference : references)
        {
            array.appendItem(PDFObject::createReference(reference));
        }
        return PDFObject::createArray(std::move(array));
    }

    static std::vector<PDFObject> getArrayItems(const PDFObjectStorage* storage, const PDFObject& object)
    {
        std::vector<PDFObject> result;
        const PDFObject& dereferenced = storage->getObject(object);
        if (dereferenced.isArray())
        {
            const PDFArray* array = dereferenced.getArray();
            for (size_t i = 0, count = array->getCount(); i < count; ++i)
            {
                result.push_back(array->getItem(i));
            }
        }
        return result;
    }

    static PDFObject createArray(const std::vector<PDFObject>& items)
    {
        PDFArrayBuilder array;
        for (const PDFObject& item : items)
        {
            array.appendItem(item);
        }
        return PDFObject::createArray(std::move(array));
    }

    /// Adds the hidden optional content groups into the optional content properties of
    /// the catalog of the target document (into the list of the groups and into the OFF
    /// array of the default configuration, not into the order - the layers of a pasted
    /// snapshot are not listed in the layers panel). Groups not listed in the properties
    /// are always visible, so the visible groups need not be registered.
    static void registerHiddenGroups(PDFDocumentBuilder* builder, const std::vector<PDFObjectReference>& hiddenGroups)
    {
        if (hiddenGroups.empty())
        {
            return;
        }

        const PDFObjectStorage* storage = builder->getStorage();
        const PDFObjectReference catalogReference = builder->getCatalogReference();
        const PDFDictionary* catalog = storage->getDictionaryFromObject(PDFObject::createReference(catalogReference));
        if (!catalog)
        {
            return;
        }

        const PDFObject& propertiesObject = catalog->get("OCProperties");
        const PDFDictionary* properties = storage->getDictionaryFromObject(propertiesObject);
        PDFDictionaryBuilder propertiesBuilder = properties ? PDFDictionaryBuilder(*properties) : PDFDictionaryBuilder();

        std::vector<PDFObject> allGroups = getArrayItems(storage, propertiesBuilder.get("OCGs"));
        const PDFDictionary* configuration = storage->getDictionaryFromObject(propertiesBuilder.get("D"));
        PDFDictionaryBuilder configurationBuilder = configuration ? PDFDictionaryBuilder(*configuration) : PDFDictionaryBuilder();
        std::vector<PDFObject> offGroups = getArrayItems(storage, configurationBuilder.get("OFF"));

        if (!configurationBuilder.hasKey("Order"))
        {
            // Without the order all groups would be listed as layers. Existing groups are
            // kept in the order, the hidden groups of the snapshot are left out of it.
            configurationBuilder.setEntry(PDFInplaceOrMemoryString("Order"), createArray(allGroups));
        }

        for (const PDFObjectReference& group : hiddenGroups)
        {
            allGroups.push_back(PDFObject::createReference(group));
            offGroups.push_back(PDFObject::createReference(group));
        }

        configurationBuilder.setEntry(PDFInplaceOrMemoryString("OFF"), createArray(offGroups));
        propertiesBuilder.setEntry(PDFInplaceOrMemoryString("OCGs"), createArray(allGroups));
        propertiesBuilder.setEntry(PDFInplaceOrMemoryString("D"), PDFObject::createDictionary(std::move(configurationBuilder)));
        PDFObject newProperties = PDFObject::createDictionary(std::move(propertiesBuilder));

        if (propertiesObject.isReference())
        {
            builder->setObject(propertiesObject.getReference(), std::move(newProperties));
        }
        else
        {
            PDFDictionaryBuilder catalogBuilder(*catalog);
            catalogBuilder.setEntry(PDFInplaceOrMemoryString("OCProperties"), std::move(newProperties));
            builder->setObject(catalogReference, PDFObject::createDictionary(std::move(catalogBuilder)));
        }
    }

    /// Returns the region of the page (crop box) of the snapshot and its rotation
    static QRectF getPageBox(const PDFPage* page)
    {
        return page->getCropBox().normalized();
    }
};

int PDFVectorSnapshot::getRotationDegrees(PageRotation rotation)
{
    switch (rotation)
    {
        case PageRotation::None:
            return 0;
        case PageRotation::Rotate90:
            return 90;
        case PageRotation::Rotate180:
            return 180;
        case PageRotation::Rotate270:
            return 270;
    }

    return 0;
}

QTransform PDFVectorSnapshot::getDisplayTransform(const QRectF& region, int rotation)
{
    // Page is rotated clockwise on the screen, which is a rotation by the negative
    // angle in the coordinates of the page (axis y goes up)
    rotation = ((rotation % 360) + 360) % 360;
    QTransform matrix;
    matrix.rotate(-rotation);
    const QRectF rotatedRegion = matrix.mapRect(region);
    return matrix * QTransform::fromTranslate(-rotatedRegion.left(), -rotatedRegion.top());
}

PDFDocument PDFVectorSnapshot::createSnapshot(const PDFDocument* document,
                                              PDFInteger pageIndex,
                                              const QRectF& pageRectangle,
                                              const PDFOptionalContentActivity* optionalContentActivity,
                                              bool includeMarkups,
                                              QString* errorMessage)
{
    auto setError = [errorMessage](const QString& message)
    {
        if (errorMessage)
        {
            *errorMessage = message;
        }
        return PDFDocument();
    };

    if (!document || pageIndex < 0 || pageIndex >= PDFInteger(document->getCatalog()->getPageCount()))
    {
        return setError(tr("Invalid page."));
    }

    const PDFPage* originalPage = document->getCatalog()->getPage(pageIndex);
    const QRectF region = pageRectangle.normalized().intersected(originalPage->getCropBox().normalized());
    if (region.width() < 1.0 || region.height() < 1.0)
    {
        return setError(tr("The selected region is outside of the page."));
    }

    // Markups are drawn into the page content
    PDFDocument source = *document;
    if (includeMarkups)
    {
        source = PDFAnnotationFlattener::flatten(document, PDFAnnotationFlattener::AllKinds, { pageIndex }).document;
    }

    const PDFPage* page = source.getCatalog()->getPage(pageIndex);
    if (!page)
    {
        return setError(tr("Invalid page."));
    }

    // States of the layers
    std::unique_ptr<PDFOptionalContentActivity> defaultActivity;
    if (!optionalContentActivity)
    {
        defaultActivity = std::make_unique<PDFOptionalContentActivity>(&source, OCUsage::View, nullptr);
        optionalContentActivity = defaultActivity.get();
    }

    std::vector<PDFObjectReference> allGroups;
    std::vector<PDFObjectReference> hiddenGroups;
    if (const PDFOptionalContentProperties* properties = source.getCatalog()->getOptionalContentProperties(); properties && properties->isValid())
    {
        allGroups = properties->getAllOptionalContentGroups();
        for (const PDFObjectReference& group : allGroups)
        {
            if (optionalContentActivity->getState(group) == OCState::OFF)
            {
                hiddenGroups.push_back(group);
            }
        }
    }

    // Images not drawn in the region are replaced by empty forms
    PDFObjectStorage::PDFObjects objects = source.getStorage().getObjects();
    {
        PDFCMSManager cmsManager(nullptr);
        cmsManager.setDocument(&source);
        cmsManager.setSettings(cmsManager.getDefaultSettings());
        PDFCMSPointer cms = cmsManager.getCurrentCMS();

        PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
        PDFModifiedDocument modifiedDocument(&source, const_cast<PDFOptionalContentActivity*>(optionalContentActivity));
        fontCache.setDocument(modifiedDocument);

        PDFMeshQualitySettings meshQualitySettings;
        PDFVectorSnapshotImageCollector collector(page, &source, &fontCache, cms.data(), optionalContentActivity, meshQualitySettings, region);
        collector.processContents();

        PDFDictionaryBuilder emptyFormDictionary;
        emptyFormDictionary.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
        emptyFormDictionary.setEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Form"));
        emptyFormDictionary.setEntry(PDFInplaceOrMemoryString("BBox"), PDFVectorSnapshotHelper::createRectangle(QRectF(0.0, 0.0, 0.0, 0.0)));
        emptyFormDictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(0));
        const PDFObject emptyForm = PDFObject::createStream(PDFStream(std::move(emptyFormDictionary), QByteArray()));

        const std::set<PDFObjectReference>& insideImages = collector.getInsideImages();
        for (const PDFObjectReference& reference : collector.getOutsideImages())
        {
            if (!insideImages.count(reference) && reference.objectNumber >= 0 && reference.objectNumber < PDFInteger(objects.size()))
            {
                objects[reference.objectNumber].object = emptyForm;
            }
        }
    }
    PDFObjectStorage storage(std::move(objects), PDFObject(source.getStorage().getTrailerDictionary()), PDFSecurityHandlerPointer());

    // Content of the page as a form XObject clipped to the region
    PDFDocumentBuilder builder;
    builder.setDocumentTitle(tr("Snapshot"));

    std::vector<PDFObject> copiedSourceObjects = { page->getResources() };
    for (const PDFObjectReference& group : allGroups)
    {
        copiedSourceObjects.push_back(PDFObject::createReference(group));
    }

    const std::vector<PDFObject> copiedObjects = builder.copyFrom(copiedSourceObjects, storage, true);
    Q_ASSERT(copiedObjects.size() == copiedSourceObjects.size());

    PDFDictionaryBuilder formDictionary;
    formDictionary.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
    formDictionary.setEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Form"));
    formDictionary.setEntry(PDFInplaceOrMemoryString("BBox"), PDFVectorSnapshotHelper::createRectangle(region));
    formDictionary.setEntry(PDFInplaceOrMemoryString("Resources"), copiedObjects.front());
    const PDFObjectReference form = builder.addObject(PDFVectorSnapshotHelper::createContentForm(&source.getStorage(), page->getContents(), std::move(formDictionary)));

    const int rotation = getRotationDegrees(page->getPageRotation());
    const QTransform displayTransform = getDisplayTransform(region, rotation);
    const QRectF displayedRegion = displayTransform.mapRect(region);
    const QRectF mediaBox(0.0, 0.0, displayedRegion.width(), displayedRegion.height());

    const QByteArray pageContent = QString("q\n%1 %2 %3 %4 %5 %6 cm\n/Fm0 Do\nQ\n").arg(displayTransform.m11(), 0, 'f', 6).arg(displayTransform.m12(), 0, 'f', 6)
                                                                                .arg(displayTransform.m21(), 0, 'f', 6).arg(displayTransform.m22(), 0, 'f', 6)
                                                                                .arg(displayTransform.dx(), 0, 'f', 6).arg(displayTransform.dy(), 0, 'f', 6).toLatin1();
    const PDFObjectReference pageContentReference = builder.addObject(PDFVectorSnapshotHelper::createFlateStream(PDFDictionaryBuilder(), pageContent));

    const PDFObjectReference snapshotPage = builder.appendPage(mediaBox);

    PDFDictionaryBuilder xobjects;
    xobjects.setEntry(PDFInplaceOrMemoryString("Fm0"), PDFObject::createReference(form));
    PDFDictionaryBuilder resources;
    resources.setEntry(PDFInplaceOrMemoryString("XObject"), PDFObject::createDictionary(std::move(xobjects)));

    PDFDictionaryBuilder marker;
    marker.setEntry(PDFInplaceOrMemoryString("Page"), PDFObject::createInteger(pageIndex + 1));
    marker.setEntry(PDFInplaceOrMemoryString("Rect"), PDFVectorSnapshotHelper::createRectangle(region));
    marker.setEntry(PDFInplaceOrMemoryString("Rotate"), PDFObject::createInteger(rotation));

    PDFDictionaryBuilder pageDictionary;
    pageDictionary.setEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createReference(pageContentReference));
    pageDictionary.setEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createDictionary(std::move(resources)));
    pageDictionary.setEntry(PDFInplaceOrMemoryString(ANNOTATION_NAME), PDFObject::createDictionary(std::move(marker)));
    builder.mergeTo(snapshotPage, PDFObject::createDictionary(std::move(pageDictionary)));

    // Layers: hidden layers stay hidden in the snapshot document
    if (!allGroups.empty())
    {
        std::vector<PDFObjectReference> copiedGroups;
        std::vector<PDFObjectReference> copiedHiddenGroups;
        for (size_t i = 0; i < allGroups.size(); ++i)
        {
            const PDFObjectReference copiedGroup = copiedObjects[i + 1].getReference();
            copiedGroups.push_back(copiedGroup);
            if (std::find(hiddenGroups.cbegin(), hiddenGroups.cend(), allGroups[i]) != hiddenGroups.cend())
            {
                copiedHiddenGroups.push_back(copiedGroup);
            }
        }

        PDFDictionaryBuilder configuration;
        configuration.setEntry(PDFInplaceOrMemoryString("Order"), PDFVectorSnapshotHelper::createReferenceArray(copiedGroups));
        configuration.setEntry(PDFInplaceOrMemoryString("OFF"), PDFVectorSnapshotHelper::createReferenceArray(copiedHiddenGroups));
        PDFDictionaryBuilder properties;
        properties.setEntry(PDFInplaceOrMemoryString("OCGs"), PDFVectorSnapshotHelper::createReferenceArray(copiedGroups));
        properties.setEntry(PDFInplaceOrMemoryString("D"), PDFObject::createDictionary(std::move(configuration)));
        builder.setCatalogOptionalContentProperties(builder.addObject(PDFObject::createDictionary(std::move(properties))));
    }

    PDFDocument result = builder.build();
    if (result.getCatalog()->getPageCount() != 1)
    {
        return setError(tr("The snapshot can't be created."));
    }

    return result;
}

QByteArray PDFVectorSnapshot::serialize(const PDFDocument& snapshot)
{
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    PDFDocumentWriter writer(nullptr);
    const PDFOperationResult result = writer.write(&buffer, &snapshot);
    buffer.close();
    return result ? buffer.data() : QByteArray();
}

PDFDocument PDFVectorSnapshot::deserialize(const QByteArray& data)
{
    if (data.isEmpty())
    {
        return PDFDocument();
    }

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    PDFDocument document = reader.readFromBuffer(data);
    if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
    {
        return PDFDocument();
    }

    return document;
}

bool PDFVectorSnapshot::isValid(const PDFDocument& snapshot)
{
    const PDFCatalog* catalog = snapshot.getCatalog();
    if (!catalog || catalog->getPageCount() != 1)
    {
        return false;
    }

    const QRectF box = PDFVectorSnapshotHelper::getPageBox(catalog->getPage(0));
    return box.isValid() && box.width() > 0.0 && box.height() > 0.0;
}

bool PDFVectorSnapshot::isSnapshot(const PDFDocument& snapshot)
{
    if (!isValid(snapshot))
    {
        return false;
    }

    const PDFPage* page = snapshot.getCatalog()->getPage(0);
    const PDFDictionary* pageDictionary = snapshot.getDictionaryFromObject(snapshot.getObjectByReference(page->getPageReference()));
    return pageDictionary && pageDictionary->hasKey(ANNOTATION_NAME);
}

QSizeF PDFVectorSnapshot::getSize(const PDFDocument& snapshot)
{
    if (!isValid(snapshot))
    {
        return QSizeF();
    }

    const PDFPage* page = snapshot.getCatalog()->getPage(0);
    const QRectF box = PDFVectorSnapshotHelper::getPageBox(page);
    return getDisplayTransform(box, getRotationDegrees(page->getPageRotation())).mapRect(box).size();
}

PDFReal PDFVectorSnapshot::getFitScale(const QSizeF& size, const QSizeF& availableSize)
{
    if (size.isEmpty() || availableSize.isEmpty())
    {
        return 1.0;
    }

    const PDFReal scale = 0.95 * qMin(availableSize.width() / size.width(), availableSize.height() / size.height());
    return qMin(scale, 1.0);
}

PDFObjectReference PDFVectorSnapshot::insertSnapshot(PDFDocumentBuilder* builder,
                                                     PDFObjectReference page,
                                                     const PDFDocument& snapshot,
                                                     const QPointF& center,
                                                     int pageRotation,
                                                     PDFReal scale,
                                                     const QString& author)
{
    if (!builder || !page.isValid() || !isValid(snapshot) || scale <= 0.0)
    {
        return PDFObjectReference();
    }

    const PDFObjectStorage* snapshotStorage = &snapshot.getStorage();
    const PDFPage* snapshotPage = snapshot.getCatalog()->getPage(0);
    const QRectF box = PDFVectorSnapshotHelper::getPageBox(snapshotPage);

    // Hidden layers of the snapshot
    std::vector<PDFObjectReference> hiddenGroups;
    if (const PDFOptionalContentProperties* properties = snapshot.getCatalog()->getOptionalContentProperties(); properties && properties->isValid())
    {
        PDFOptionalContentActivity activity(&snapshot, OCUsage::View, nullptr);
        for (const PDFObjectReference& group : properties->getAllOptionalContentGroups())
        {
            if (activity.getState(group) == OCState::OFF)
            {
                hiddenGroups.push_back(group);
            }
        }
    }

    std::vector<PDFObject> sourceObjects = { snapshotPage->getResources() };
    for (const PDFObjectReference& group : hiddenGroups)
    {
        sourceObjects.push_back(PDFObject::createReference(group));
    }
    const std::vector<PDFObject> copiedObjects = builder->copyFrom(sourceObjects, *snapshotStorage, true);
    Q_ASSERT(copiedObjects.size() == sourceObjects.size());

    std::vector<PDFObjectReference> copiedHiddenGroups;
    for (size_t i = 1; i < copiedObjects.size(); ++i)
    {
        copiedHiddenGroups.push_back(copiedObjects[i].getReference());
    }
    PDFVectorSnapshotHelper::registerHiddenGroups(builder, copiedHiddenGroups);

    // Appearance stream: the page of the snapshot upright on the screen of the target page
    pageRotation = ((pageRotation % 360) + 360) % 360;
    QTransform matrix = getDisplayTransform(box, getRotationDegrees(snapshotPage->getPageRotation()));
    QTransform targetRotation;
    targetRotation.rotate(pageRotation);
    matrix = matrix * targetRotation;
    const QRectF transformedBox = matrix.mapRect(box);
    matrix = matrix * QTransform::fromTranslate(-transformedBox.left(), -transformedBox.top());

    PDFDictionaryBuilder formDictionary;
    formDictionary.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
    formDictionary.setEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Form"));
    formDictionary.setEntry(PDFInplaceOrMemoryString("BBox"), PDFVectorSnapshotHelper::createRectangle(box));
    formDictionary.setEntry(PDFInplaceOrMemoryString("Matrix"), PDFVectorSnapshotHelper::createMatrix(matrix));
    formDictionary.setEntry(PDFInplaceOrMemoryString("Resources"), copiedObjects.front());
    const PDFObjectReference form = builder->addObject(PDFVectorSnapshotHelper::createContentForm(snapshotStorage, snapshotPage->getContents(), std::move(formDictionary)));

    const QSizeF size = transformedBox.size() * scale;
    const QRectF rectangle(center.x() - size.width() * 0.5, center.y() - size.height() * 0.5, size.width(), size.height());

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << WrapName("Annot");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subtype");
    factory << WrapName("Stamp");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Rect");
    factory << rectangle;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("P");
    factory << page;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Name");
    factory << WrapName(ANNOTATION_NAME);
    factory.endDictionaryItem();
    factory.beginDictionaryItem("NM");
    factory << QUuid::createUuid().toString(QUuid::WithoutBraces);
    factory.endDictionaryItem();
    factory.beginDictionaryItem("F");
    factory << PDFInteger(PDFAnnotation::Print);
    factory.endDictionaryItem();
    factory.beginDictionaryItem("T");
    factory << author;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subj");
    factory << tr("Snapshot");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("M");
    factory << WrapCurrentDateTime();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("CreationDate");
    factory << WrapCurrentDateTime();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("AP");
    factory.beginDictionary();
    factory.beginDictionaryItem("N");
    factory << form;
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();

    const PDFObjectReference annotation = builder->addObject(factory.takeObject());

    factory.beginDictionary();
    factory.beginDictionaryItem("Annots");
    factory.beginArray();
    factory << annotation;
    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->appendTo(page, factory.takeObject());

    return annotation;
}

}   // namespace pdf
