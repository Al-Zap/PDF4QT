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

#include "pdfsheetreplace.h"
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfdocumentbuilder.h"
#include "pdfexecutionpolicy.h"
#include "pdfmarkupslist.h"
#include "pdfmeasure.h"
#include "pdfobjectutils.h"
#include "pdfoperationcontrol.h"
#include "pdfoptionalcontent.h"
#include "pdfprogress.h"
#include "pdfrevisionchanges.h"

#include <QRegularExpression>
#include <QSet>

#include <array>
#include <cmath>
#include <map>
#include <numeric>

#include "pdfdbgheap.h"

namespace pdf
{

/// Helper functions of the replacement of the sheets
class PDFSheetReplaceHelper
{
public:
    PDFSheetReplaceHelper() = delete;

    /// Entries of the page dictionary, which describe the content of the page and
    /// are replaced by the entries of the new sheet (or removed, when it hasn't them)
    static constexpr std::array<const char*, 16> CONTENT_KEYS = {
        "Contents", "Resources", "MediaBox", "CropBox", "BleedBox", "TrimBox", "ArtBox",
        "Rotate", "UserUnit", "Group", "Thumb", "PieceInfo", "LastModified",
        "StructParents", "BoxColorInfo", "SeparationInfo"
    };

    /// Title of the invisible annotations, by which AutoCAD writes the text of the SHX fonts
    static QLatin1String getDrawingAnnotationTitle() { return QLatin1String("AutoCAD SHX Text"); }

    /// Key of the temporary entry holding the copied annotations of the new drawing
    static constexpr const char* DRAWING_ANNOTATIONS_KEY = "PDF4QT_DrawingAnnotations";

    /// Entries copied from the new sheet as they are (if present)
    static constexpr std::array<const char*, 5> COPIED_KEYS = { "Contents", "Group", "PieceInfo", "BoxColorInfo", "UserUnit" };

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

    static bool isIdentity(const QTransform& transform)
    {
        constexpr PDFReal epsilon = 1e-6;
        return std::abs(transform.m11() - 1.0) < epsilon && std::abs(transform.m22() - 1.0) < epsilon &&
               std::abs(transform.m12()) < epsilon && std::abs(transform.m21()) < epsilon &&
               std::abs(transform.dx()) < 1e-4 && std::abs(transform.dy()) < 1e-4;
    }

    /// Returns normalized sheet name used to pair the sheets ("Page N" names are empty)
    static QStringList getPairingNames(const PDFDocument* document)
    {
        QStringList names = PDFMarkupsList::getSheetNames(document);
        for (int i = 0; i < names.size(); ++i)
        {
            if (names[i] == PDFTranslationContext::tr("Page %1").arg(i + 1))
            {
                names[i].clear();
            }
            else
            {
                names[i] = names[i].simplified().toUpper();
            }
        }
        return names;
    }

    /// Returns the names with the drawing name removed from the default names of the
    /// AutoCAD layouts ("LOT B 2025-7-21-LAYOUT1" is "LAYOUT1"). AutoCAD names the sheet
    /// by the drawing file and the layout, and the drawing file of a revision often has
    /// another date or revision number in its name.
    static QStringList getLayoutNames(const QStringList& names)
    {
        static const QRegularExpression expression(QStringLiteral("^.+?[-_ ]+((?:LAYOUT|MODEL)\\s*\\d*)$"));

        QStringList result = names;
        for (QString& name : result)
        {
            const QRegularExpressionMatch match = expression.match(name);
            if (match.hasMatch())
            {
                name = match.captured(1).remove(QChar(' '));
            }
        }
        return result;
    }

    /// Returns true, if the names (other than empty ones) are unique
    static bool hasUniqueNames(const QStringList& names)
    {
        QSet<QString> uniqueNames;
        for (const QString& name : names)
        {
            if (name.isEmpty())
            {
                continue;
            }

            if (uniqueNames.contains(name))
            {
                return false;
            }
            uniqueNames.insert(name);
        }
        return true;
    }

    /// Reads the names, by which the sheets of both documents are paired
    static void readPairingNames(const PDFDocument* document, const PDFDocument* revision, QStringList& names, QStringList& revisionNames)
    {
        names = getPairingNames(document);
        revisionNames = getPairingNames(revision);

        // Sheets named by AutoCAD by the drawing and the default layout name are paired by
        // the layout name, if it is unique in both documents (a revision of the drawing has
        // another file name, so the whole names differ)
        const QStringList layoutNames = getLayoutNames(names);
        const QStringList revisionLayoutNames = getLayoutNames(revisionNames);
        if ((layoutNames != names || revisionLayoutNames != revisionNames) &&
            hasUniqueNames(layoutNames) && hasUniqueNames(revisionLayoutNames))
        {
            names = layoutNames;
            revisionNames = revisionLayoutNames;
        }
    }

    /// Returns the sheet of the revision with the same name for each sheet (-1 = none).
    /// Only the names, which are unique in both documents, are used.
    static std::vector<PDFInteger> findNamedPages(const QStringList& names, const QStringList& revisionNames)
    {
        std::vector<PDFInteger> result(names.size(), -1);
        for (qsizetype i = 0; i < names.size(); ++i)
        {
            const QString& name = names[i];
            if (!name.isEmpty() && names.count(name) == 1 && revisionNames.count(name) == 1)
            {
                result[i] = revisionNames.indexOf(name);
            }
        }
        return result;
    }

    /// Returns true, if any sheet has a name
    static bool hasAnyName(const QStringList& names)
    {
        return std::any_of(names.cbegin(), names.cend(), [](const QString& name) { return !name.isEmpty(); });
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

    /// Returns the viewport dictionary with the bounding box transformed
    static PDFObject transformViewport(const PDFObjectStorage* storage, const PDFObject& viewport, const QTransform& transform)
    {
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(viewport);
        if (!dictionary)
        {
            return PDFObject();
        }

        PDFDocumentDataLoaderDecorator loader(storage);
        const QRectF boundingBox = loader.readRectangle(dictionary->get("BBox"), QRectF());
        if (!boundingBox.isValid())
        {
            return PDFObject();
        }

        PDFDictionaryBuilder builder(*dictionary);
        builder.setEntry(PDFInplaceOrMemoryString("BBox"), createRectangle(transform.mapRect(boundingBox)));
        return PDFObject::createDictionary(std::move(builder));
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

    /// Adds the optional content groups of the copied content into the optional
    /// content properties of the catalog, so the layers are listed, and layers,
    /// which were hidden in the revision, stay hidden and the others visible.
    static void registerOptionalContentGroups(PDFDocumentBuilder* builder,
                                              const std::vector<PDFObjectReference>& groups,
                                              const std::vector<PDFObjectReference>& hiddenGroups)
    {
        if (groups.empty())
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
        std::vector<PDFObject> onGroups = getArrayItems(storage, configurationBuilder.get("ON"));
        const PDFObject baseState = storage->getObject(configurationBuilder.get("BaseState"));
        const bool isBaseStateOff = baseState.isName() && baseState.getString() == "OFF";
        const bool hasOrder = configurationBuilder.hasKey("Order");
        std::vector<PDFObject> order = getArrayItems(storage, configurationBuilder.get("Order"));

        for (const PDFObjectReference& group : groups)
        {
            allGroups.push_back(PDFObject::createReference(group));
            if (hasOrder)
            {
                order.push_back(PDFObject::createReference(group));
            }
            // Layers not listed in the configuration are hidden by the base state OFF
            if (isBaseStateOff && std::find(hiddenGroups.cbegin(), hiddenGroups.cend(), group) == hiddenGroups.cend())
            {
                onGroups.push_back(PDFObject::createReference(group));
            }
        }
        for (const PDFObjectReference& group : hiddenGroups)
        {
            offGroups.push_back(PDFObject::createReference(group));
        }

        if (!onGroups.empty())
        {
            configurationBuilder.setEntry(PDFInplaceOrMemoryString("ON"), createArray(onGroups));
        }
        if (!offGroups.empty())
        {
            configurationBuilder.setEntry(PDFInplaceOrMemoryString("OFF"), createArray(offGroups));
        }
        if (hasOrder)
        {
            configurationBuilder.setEntry(PDFInplaceOrMemoryString("Order"), createArray(order));
        }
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
};

bool PDFSheetReplace::isDrawingAnnotation(const PDFObjectStorage* storage, const PDFDictionary* annotationDictionary)
{
    if (!annotationDictionary)
    {
        return false;
    }

    // AutoCAD writes the SHX text as invisible square annotations with this title,
    // so the text of the drawing can be searched
    PDFDocumentDataLoaderDecorator loader(storage);
    return loader.readTextStringFromDictionary(annotationDictionary, "T", QString()) == PDFSheetReplaceHelper::getDrawingAnnotationTitle();
}

bool PDFSheetReplace::isDrawingAnnotation(const PDFAnnotation* annotation)
{
    const PDFMarkupAnnotation* markupAnnotation = annotation ? annotation->asMarkupAnnotation() : nullptr;
    return markupAnnotation && markupAnnotation->getWindowTitle() == PDFSheetReplaceHelper::getDrawingAnnotationTitle();
}

int PDFSheetReplaceResult::getChangedAreaCount() const
{
    int count = 0;
    for (const PDFSheetReplacePageResult& page : pages)
    {
        count += page.isSuccess() ? int(page.changedAreas.size()) : 0;
    }
    return count;
}

int PDFSheetReplaceResult::getReplacedCount() const
{
    return int(std::count_if(pages.cbegin(), pages.cend(), [](const PDFSheetReplacePageResult& page) { return page.isSuccess(); }));
}

int PDFSheetReplaceResult::getKeptMarkupCount() const
{
    return std::accumulate(pages.cbegin(), pages.cend(), 0, [](int count, const PDFSheetReplacePageResult& page) { return count + (page.isSuccess() ? page.keptMarkupCount : 0); });
}

PDFSheetReplace::PDFSheetReplace(const PDFDocument* document, const PDFDocument* revision, const PDFSheetReplaceSettings& settings) :
    m_document(document),
    m_revision(revision),
    m_settings(settings)
{
    m_settings.resolution = qBound(20.0, m_settings.resolution, 600.0);
    m_settings.maximumShiftMM = qMax(0.0, m_settings.maximumShiftMM);
}

PDFSheetReplace::~PDFSheetReplace() = default;

PDFSheetReplacePairs PDFSheetReplace::createPairs(const std::vector<PDFInteger>& pages, const std::vector<PDFInteger>& revisionPages)
{
    PDFSheetReplacePairs pairs;
    const size_t count = qMin(pages.size(), revisionPages.size());
    pairs.reserve(count);
    for (size_t i = 0; i < count; ++i)
    {
        pairs.push_back(PDFSheetReplacePair{ pages[i], revisionPages[i] });
    }
    return pairs;
}

PDFSheetReplacePairs PDFSheetReplace::createPairs(const PDFDocument* document, const PDFDocument* revision)
{
    PDFSheetReplacePairs pairs;
    if (!document || !revision)
    {
        return pairs;
    }

    QStringList names;
    QStringList revisionNames;
    PDFSheetReplaceHelper::readPairingNames(document, revision, names, revisionNames);
    const PDFInteger pageCount = PDFInteger(names.size());
    const PDFInteger revisionPageCount = PDFInteger(revisionNames.size());

    // A few sheets without names (an addendum) can be any sheets of a named set, their
    // order says nothing. The user chooses the replaced sheets.
    const bool hasNames = PDFSheetReplaceHelper::hasAnyName(revisionNames);
    if (!hasNames && PDFSheetReplaceHelper::hasAnyName(names) && pageCount != revisionPageCount)
    {
        return pairs;
    }

    std::vector<PDFInteger> pairedRevisionPage = PDFSheetReplaceHelper::findNamedPages(names, revisionNames);
    std::vector<bool> isRevisionPageUsed(revisionPageCount, false);
    for (const PDFInteger revisionPage : pairedRevisionPage)
    {
        if (revisionPage != -1)
        {
            isRevisionPageUsed[revisionPage] = true;
        }
    }

    // Remaining sheets are paired in their order with the remaining sheets of the revision.
    // A sheet with a name, which is not in the revision, is not replaced, when the
    // documents are named sheet sets (the revision probably doesn't contain it).
    PDFInteger nextRevisionPage = 0;
    for (PDFInteger i = 0; i < pageCount; ++i)
    {
        if (pairedRevisionPage[i] != -1)
        {
            nextRevisionPage = pairedRevisionPage[i] + 1;
            continue;
        }

        if (hasNames && !names[i].isEmpty())
        {
            continue;
        }

        while (nextRevisionPage < revisionPageCount && (isRevisionPageUsed[nextRevisionPage] || (hasNames && !revisionNames[nextRevisionPage].isEmpty() && names.contains(revisionNames[nextRevisionPage]))))
        {
            ++nextRevisionPage;
        }

        if (nextRevisionPage < revisionPageCount)
        {
            pairedRevisionPage[i] = nextRevisionPage;
            isRevisionPageUsed[nextRevisionPage] = true;
            ++nextRevisionPage;
        }
    }

    for (PDFInteger i = 0; i < pageCount; ++i)
    {
        if (pairedRevisionPage[i] != -1)
        {
            pairs.push_back(PDFSheetReplacePair{ i, pairedRevisionPage[i] });
        }
    }

    return pairs;
}

PDFSheetReplacePairs PDFSheetReplace::createNamedPairs(const PDFDocument* document, const PDFDocument* revision)
{
    PDFSheetReplacePairs pairs;
    if (!document || !revision)
    {
        return pairs;
    }

    QStringList names;
    QStringList revisionNames;
    PDFSheetReplaceHelper::readPairingNames(document, revision, names, revisionNames);

    const std::vector<PDFInteger> namedPages = PDFSheetReplaceHelper::findNamedPages(names, revisionNames);
    const qsizetype namedCount = std::count_if(namedPages.cbegin(), namedPages.cend(), [](PDFInteger page) { return page != -1; });
    if (2 * namedCount <= qMin(names.size(), revisionNames.size()))
    {
        return pairs;
    }

    std::vector<PDFInteger> unnamedRevisionPages;
    for (qsizetype i = 0; i < revisionNames.size(); ++i)
    {
        if (revisionNames[i].isEmpty())
        {
            unnamedRevisionPages.push_back(PDFInteger(i));
        }
    }
    const bool isPairingUnnamed = size_t(std::count_if(names.cbegin(), names.cend(), [](const QString& name) { return name.isEmpty(); })) == unnamedRevisionPages.size();

    size_t unnamedIndex = 0;
    for (qsizetype i = 0; i < names.size(); ++i)
    {
        PDFInteger revisionPage = namedPages[i];
        if (names[i].isEmpty() && isPairingUnnamed)
        {
            revisionPage = unnamedRevisionPages[unnamedIndex++];
        }

        if (revisionPage != -1)
        {
            pairs.push_back(PDFSheetReplacePair{ PDFInteger(i), revisionPage });
        }
    }
    return pairs;
}

QTransform PDFSheetReplace::createTransform(const PDFPage* page, const PDFPage* revisionPage, const QPointF& shift)
{
    if (!page || !revisionPage)
    {
        return QTransform();
    }

    auto createPageToDisplayMatrix = [](const PDFPage* currentPage)
    {
        const QRectF cropBox = currentPage->getCropBox().isValid() ? currentPage->getCropBox() : currentPage->getMediaBox();
        const PageRotation rotation = currentPage->getPageRotation();
        const QRectF rotatedBox = PDFPage::getRotatedBox(cropBox, rotation);
        return PDFRenderer::createMediaBoxToDevicePointMatrix(rotatedBox, QRectF(QPointF(0.0, 0.0), rotatedBox.size()), rotation);
    };

    const QTransform oldMatrix = createPageToDisplayMatrix(page);
    const QTransform newMatrix = createPageToDisplayMatrix(revisionPage);

    bool isInvertible = false;
    const QTransform newMatrixInverted = newMatrix.inverted(&isInvertible);
    if (!isInvertible)
    {
        return QTransform();
    }

    return oldMatrix * QTransform::fromTranslate(shift.x(), shift.y()) * newMatrixInverted;
}

QPointF PDFSheetReplace::findShift(const PDFSheetReplacePair& pair, QString* errorMessage, std::vector<QRectF>* changedAreas) const
{
    const QSizeF pageSize = PDFVisualCompare::getPageSize(m_document, pair.pageIndex);
    const QSizeF revisionPageSize = PDFVisualCompare::getPageSize(m_revision, pair.revisionPageIndex);
    if (pageSize.isEmpty() || revisionPageSize.isEmpty())
    {
        if (errorMessage)
        {
            *errorMessage = tr("Sheet doesn't exist.");
        }
        return QPointF();
    }

    const QPointF centerShift((revisionPageSize.width() - pageSize.width()) * 0.5, (revisionPageSize.height() - pageSize.height()) * 0.5);

    QPointF shift;
    switch (m_settings.alignment)
    {
        case PDFVisualCompareSettings::Alignment::PageOrigin:
            break;

        case PDFVisualCompareSettings::Alignment::PageCenter:
            shift = centerShift;
            break;

        case PDFVisualCompareSettings::Alignment::Automatic:
            break;
    }

    // Without the comparison of the drawings, only the automatic alignment needs the images
    if (!changedAreas && m_settings.alignment != PDFVisualCompareSettings::Alignment::Automatic)
    {
        return shift;
    }

    PDFVisualCompareSettings settings;
    settings.resolution = m_settings.resolution;
    settings.maximumShiftMM = m_settings.maximumShiftMM;
    settings.alignment = m_settings.alignment;

    PDFVisualCompare compare(m_document, m_revision, settings);
    compare.setOperationControl(m_operationControl);

    QString renderError;
    const QImage image = compare.renderPage(m_document, pair.pageIndex, 1.0, &renderError);
    const QImage revisionImage = image.isNull() ? QImage() : compare.renderPage(m_revision, pair.revisionPageIndex, 1.0, &renderError);
    if (image.isNull() || revisionImage.isNull())
    {
        if (errorMessage && m_settings.alignment == PDFVisualCompareSettings::Alignment::Automatic)
        {
            *errorMessage = renderError;
        }
        return shift;
    }

    const PDFReal pointsPerPixel = 72.0 / settings.resolution;
    if (!changedAreas)
    {
        const QPoint offset = PDFVisualCompare::findOffset(image, revisionImage, settings);
        return QPointF(offset.x() * pointsPerPixel, offset.y() * pointsPerPixel);
    }

    // The comparison aligns the drawings in the same way and finds the changes
    const PDFVisualComparePageResult comparison = PDFVisualCompare::compareImages(image, revisionImage, settings, revisionPageSize);
    for (const PDFVisualCompareChange& change : comparison.changes)
    {
        const QRectF area = PDFRevisionChanges::getChangedArea(m_revision, pair.revisionPageIndex, change.pageRect);
        if (area.isValid())
        {
            changedAreas->push_back(area);
        }
    }

    if (m_settings.alignment == PDFVisualCompareSettings::Alignment::Automatic)
    {
        shift = QPointF(comparison.offset.x() * pointsPerPixel, comparison.offset.y() * pointsPerPixel);
    }
    return shift;
}

PDFSheetReplaceResult PDFSheetReplace::replace(const PDFSheetReplacePairs& pairs) const
{
    std::vector<QPointF> shifts(pairs.size());
    std::vector<QString> errors(pairs.size());
    std::vector<std::vector<QRectF>> changedAreas(pairs.size());

    if (m_progress)
    {
        ProgressStartupInfo info;
        info.showDialog = true;
        info.text = tr("Aligning sheets...");
        m_progress->start(pairs.size(), std::move(info));
    }

    // Each alignment renders two sheets, they are processed in batches,
    // so only a few large images are in the memory at once.
    PDFVisualCompareSettings compareSettings;
    compareSettings.resolution = m_settings.resolution;
    const PDFVisualCompare compare(m_document, m_revision, compareSettings);
    PDFVisualCompare::PagePairs pagePairs;
    for (const PDFSheetReplacePair& pair : pairs)
    {
        pagePairs.emplace_back(pair.pageIndex, pair.revisionPageIndex);
    }

    size_t batchSize = 0;
    for (size_t batchStart = 0; batchStart < pairs.size(); batchStart += batchSize)
    {
        if (PDFOperationControl::isOperationCancelled(m_operationControl))
        {
            break;
        }

        batchSize = compare.getBatchSize(pagePairs, batchStart);
        std::vector<size_t> indices(batchSize);
        std::iota(indices.begin(), indices.end(), batchStart);
        auto align = [&](size_t index)
        {
            shifts[index] = findShift(pairs[index], &errors[index], m_settings.recordBaseline ? &changedAreas[index] : nullptr);
            if (m_progress)
            {
                m_progress->step();
            }
        };
        PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Page, indices.begin(), indices.end(), align);
    }

    if (m_progress)
    {
        m_progress->finish();
    }

    if (PDFOperationControl::isOperationCancelled(m_operationControl))
    {
        PDFSheetReplaceResult result;
        result.cancelled = true;
        return result;
    }

    PDFSheetReplaceResult result = replaceImpl(pairs, shifts, changedAreas);
    for (size_t i = 0; i < result.pages.size() && i < errors.size(); ++i)
    {
        result.pages[i].alignmentError = errors[i];
    }
    return result;
}

PDFSheetReplaceResult PDFSheetReplace::replace(const PDFSheetReplacePairs& pairs, const std::vector<QPointF>& shifts) const
{
    return replaceImpl(pairs, shifts, std::vector<std::vector<QRectF>>());
}

PDFSheetReplaceResult PDFSheetReplace::replaceImpl(const PDFSheetReplacePairs& pairs, const std::vector<QPointF>& shifts, const std::vector<std::vector<QRectF>>& changedAreas) const
{
    PDFSheetReplaceResult result;

    if (!m_document || !m_revision || !m_document->getCatalog() || !m_revision->getCatalog())
    {
        result.errorMessage = tr("Invalid document.");
        return result;
    }

    if (pairs.size() != shifts.size())
    {
        result.errorMessage = tr("Invalid shifts of the sheets.");
        return result;
    }

    const PDFCatalog* catalog = m_document->getCatalog();
    const PDFCatalog* revisionCatalog = m_revision->getCatalog();
    const PDFObjectStorage& revisionStorage = m_revision->getStorage();
    const PDFInteger pageCount = PDFInteger(catalog->getPageCount());
    const PDFInteger revisionPageCount = PDFInteger(revisionCatalog->getPageCount());

    // 1) Validate the pairs, each sheet can be replaced only once
    std::set<PDFInteger> usedPages;
    std::vector<size_t> validPairs;
    for (size_t i = 0; i < pairs.size(); ++i)
    {
        const PDFSheetReplacePair& pair = pairs[i];
        PDFSheetReplacePageResult pageResult;
        pageResult.pageIndex = pair.pageIndex;
        pageResult.revisionPageIndex = pair.revisionPageIndex;

        if (pair.pageIndex < 0 || pair.pageIndex >= pageCount)
        {
            pageResult.errorMessage = tr("Sheet %1 doesn't exist.").arg(pair.pageIndex + 1);
        }
        else if (pair.revisionPageIndex < 0 || pair.revisionPageIndex >= revisionPageCount)
        {
            pageResult.errorMessage = tr("Sheet %1 of the revision doesn't exist.").arg(pair.revisionPageIndex + 1);
        }
        else if (!usedPages.insert(pair.pageIndex).second)
        {
            pageResult.errorMessage = tr("Sheet %1 is replaced more than once.").arg(pair.pageIndex + 1);
        }
        else
        {
            validPairs.push_back(i);
            if (i < changedAreas.size())
            {
                pageResult.changedAreas = changedAreas[i];
            }
        }

        result.pages.push_back(std::move(pageResult));
    }

    if (validPairs.empty())
    {
        result.errorMessage = tr("No sheet to replace.");
        return result;
    }

    // 2) Copy the content of the new sheets. All entries are copied at once, so the
    //    objects shared by the sheets (fonts, images, ...) are copied only once.
    const PDFOptionalContentProperties* revisionProperties = revisionCatalog->getOptionalContentProperties();
    const std::vector<PDFObjectReference>& revisionGroups = revisionProperties->getAllOptionalContentGroups();

    std::vector<PDFObject> objectsToCopy;
    objectsToCopy.reserve(validPairs.size() + revisionGroups.size());
    for (const size_t index : validPairs)
    {
        const PDFPage* revisionPage = revisionCatalog->getPage(pairs[index].revisionPageIndex);
        const PDFDictionary* revisionPageDictionary = revisionStorage.getDictionaryFromObject(PDFObject::createReference(revisionPage->getPageReference()));

        PDFDictionaryBuilder entries;
        if (revisionPageDictionary)
        {
            for (const char* key : PDFSheetReplaceHelper::COPIED_KEYS)
            {
                if (revisionPageDictionary->hasKey(key))
                {
                    entries.setEntry(PDFInplaceOrMemoryString(key), revisionPageDictionary->get(key));
                }
            }
            if (revisionPageDictionary->hasKey("VP"))
            {
                entries.setEntry(PDFInplaceOrMemoryString("VP"), revisionPageDictionary->get("VP"));
            }
        }

        // Inheritable entries are written to the page itself
        entries.setEntry(PDFInplaceOrMemoryString("Resources"), revisionPage->getResources());

        // Annotations, which are a part of the drawing (searchable text of AutoCAD),
        // are copied with the drawing. Links to the page are removed.
        PDFArrayBuilder drawingAnnotations;
        const std::vector<PDFObject> revisionAnnotations = revisionPageDictionary ? PDFSheetReplaceHelper::getArrayItems(&revisionStorage, revisionPageDictionary->get("Annots")) : std::vector<PDFObject>();
        for (const PDFObject& annotation : revisionAnnotations)
        {
            const PDFDictionary* annotationDictionary = revisionStorage.getDictionaryFromObject(annotation);
            if (annotationDictionary && isDrawingAnnotation(&revisionStorage, annotationDictionary))
            {
                PDFDictionaryBuilder annotationBuilder(*annotationDictionary);
                annotationBuilder.removeEntry("P");
                annotationBuilder.removeEntry("Popup");
                annotationBuilder.removeEntry("IRT");
                annotationBuilder.removeEntry("Parent");
                drawingAnnotations.appendItem(PDFObject::createDictionary(std::move(annotationBuilder)));
            }
        }
        if (!drawingAnnotations.isEmpty())
        {
            entries.setEntry(PDFInplaceOrMemoryString(PDFSheetReplaceHelper::DRAWING_ANNOTATIONS_KEY), PDFObject::createArray(std::move(drawingAnnotations)));
        }
        objectsToCopy.push_back(PDFObject::createDictionary(std::move(entries)));
    }

    // Layers of the copied content
    const std::set<PDFObjectReference> copiedReferences = PDFObjectUtils::getReferences(objectsToCopy, revisionStorage);
    std::vector<PDFObjectReference> copiedGroups;
    for (const PDFObjectReference& group : revisionGroups)
    {
        if (copiedReferences.count(group))
        {
            copiedGroups.push_back(group);
            objectsToCopy.push_back(PDFObject::createReference(group));
        }
    }

    PDFDocumentModifier modifier(m_document);
    PDFDocumentBuilder* builder = modifier.getBuilder();
    const std::vector<PDFObject> copiedObjects = builder->copyFrom(objectsToCopy, revisionStorage, false);
    const PDFObjectStorage* storage = builder->getStorage();

    std::vector<PDFObjectReference> newGroups;
    std::vector<PDFObjectReference> hiddenGroups;
    const PDFOptionalContentConfiguration& revisionConfiguration = revisionProperties->getDefaultConfiguration();
    const std::vector<PDFObjectReference>& revisionOnGroups = revisionConfiguration.getOnArray();
    const std::vector<PDFObjectReference>& revisionOffGroups = revisionConfiguration.getOffArray();
    const bool isRevisionBaseStateOff = revisionConfiguration.getBaseState() == PDFOptionalContentConfiguration::BaseState::OFF;
    for (size_t i = 0; i < copiedGroups.size(); ++i)
    {
        const PDFObjectReference newGroup = copiedObjects[validPairs.size() + i].getReference();
        newGroups.push_back(newGroup);
        const bool isOff = std::find(revisionOffGroups.cbegin(), revisionOffGroups.cend(), copiedGroups[i]) != revisionOffGroups.cend();
        const bool isOn = !isRevisionBaseStateOff || std::find(revisionOnGroups.cbegin(), revisionOnGroups.cend(), copiedGroups[i]) != revisionOnGroups.cend();
        if (isOff || !isOn)
        {
            hiddenGroups.push_back(newGroup);
        }
    }

    // 3) Replace the content of the pages, keep the page objects
    std::vector<PDFObject> replacedEntries;
    for (size_t validIndex = 0; validIndex < validPairs.size(); ++validIndex)
    {
        const size_t index = validPairs[validIndex];
        PDFSheetReplacePageResult& pageResult = result.pages[index];
        const PDFPage* page = catalog->getPage(pairs[index].pageIndex);
        const PDFPage* revisionPage = revisionCatalog->getPage(pairs[index].revisionPageIndex);
        const PDFObjectReference pageReference = page->getPageReference();

        const QTransform transform = createTransform(page, revisionPage, shifts[index]);
        const bool isIdentity = PDFSheetReplaceHelper::isIdentity(transform);
        pageResult.transform = transform;
        pageResult.shiftMM = QPointF(convertPDFPointToMM(shifts[index].x()), convertPDFPointToMM(shifts[index].y()));

        const PDFDictionary* pageDictionary = storage->getDictionaryFromObject(PDFObject::createReference(pageReference));
        const PDFDictionary* copiedEntries = copiedObjects[validIndex].getDictionary();
        if (!pageDictionary || !copiedEntries)
        {
            pageResult.errorMessage = tr("Invalid page of sheet %1.").arg(pairs[index].pageIndex + 1);
            continue;
        }

        PDFDictionaryBuilder pageBuilder(*pageDictionary);
        for (const char* key : PDFSheetReplaceHelper::CONTENT_KEYS)
        {
            if (pageDictionary->hasKey(key))
            {
                replacedEntries.push_back(pageDictionary->get(key));
            }
            pageBuilder.removeEntry(key);
        }

        for (size_t i = 0; i < copiedEntries->getCount(); ++i)
        {
            const QByteArray key = copiedEntries->getKey(i).getString();
            if (key != "VP" && key != PDFSheetReplaceHelper::DRAWING_ANNOTATIONS_KEY)
            {
                pageBuilder.setEntry(PDFInplaceOrMemoryString(key), copiedEntries->getValue(i));
            }
        }

        PDFObjectFactory factory;
        factory << revisionPage->getMediaBox();
        pageBuilder.setEntry(PDFInplaceOrMemoryString("MediaBox"), factory.takeObject());
        if (revisionPage->getCropBox().isValid() && revisionPage->getCropBox() != revisionPage->getMediaBox())
        {
            PDFObjectFactory cropBoxFactory;
            cropBoxFactory << revisionPage->getCropBox();
            pageBuilder.setEntry(PDFInplaceOrMemoryString("CropBox"), cropBoxFactory.takeObject());
        }

        const PDFDictionary* revisionPageDictionary = revisionStorage.getDictionaryFromObject(PDFObject::createReference(revisionPage->getPageReference()));
        const std::array<std::pair<const char*, QRectF>, 3> boxes = { std::make_pair("BleedBox", revisionPage->getBleedBox()),
                                                                     std::make_pair("TrimBox", revisionPage->getTrimBox()),
                                                                     std::make_pair("ArtBox", revisionPage->getArtBox()) };
        for (const auto& box : boxes)
        {
            if (revisionPageDictionary && revisionPageDictionary->hasKey(box.first) && box.second.isValid())
            {
                PDFObjectFactory boxFactory;
                boxFactory << box.second;
                pageBuilder.setEntry(PDFInplaceOrMemoryString(box.first), boxFactory.takeObject());
            }
        }

        // Rotation is always written, the page can inherit another rotation
        PDFObjectFactory rotationFactory;
        rotationFactory << revisionPage->getPageRotation();
        pageBuilder.setEntry(PDFInplaceOrMemoryString("Rotate"), rotationFactory.takeObject());

        // Viewports: the viewports of the new drawing replace the viewports of the old
        // drawing, the scale regions of the user are moved with the markups. When the
        // new drawing has no viewports, the viewports of the old sheet are kept (they
        // could have been calibrated by another application).
        std::vector<PDFObject> revisionViewports = PDFSheetReplaceHelper::getArrayItems(storage, copiedEntries->get("VP"));
        pageResult.hasRevisionViewports = !revisionViewports.empty();
        std::vector<PDFObject> viewports = revisionViewports;
        const std::vector<PDFObject> oldViewports = PDFSheetReplaceHelper::getArrayItems(storage, pageDictionary->get("VP"));
        for (const PDFObject& viewport : oldViewports)
        {
            const PDFDictionary* viewportDictionary = storage->getDictionaryFromObject(viewport);
            if (!viewportDictionary)
            {
                continue;
            }

            const bool isUserRegion = viewportDictionary->hasKey(PDFViewport::USER_REGION_KEY);
            if ((isUserRegion && !m_settings.keepScaleRegions) || (!isUserRegion && pageResult.hasRevisionViewports))
            {
                continue;
            }

            PDFObject transformedViewport = isIdentity ? viewport : PDFSheetReplaceHelper::transformViewport(storage, viewport, transform);
            if (!transformedViewport.isNull())
            {
                viewports.push_back(std::move(transformedViewport));
                if (isUserRegion)
                {
                    ++pageResult.scaleRegionCount;
                }
            }
        }

        if (pageDictionary->hasKey("VP"))
        {
            replacedEntries.push_back(pageDictionary->get("VP"));
        }
        if (viewports.empty())
        {
            pageBuilder.removeEntry("VP");
        }
        else
        {
            pageBuilder.setEntry(PDFInplaceOrMemoryString("VP"), PDFSheetReplaceHelper::createArray(viewports));
        }

        // Annotations of the old drawing are removed, annotations of the new drawing
        // are placed under the markups of the user
        std::vector<PDFObject> annotationItems;
        for (const PDFObject& drawingAnnotation : PDFSheetReplaceHelper::getArrayItems(storage, copiedEntries->get(PDFSheetReplaceHelper::DRAWING_ANNOTATIONS_KEY)))
        {
            const PDFDictionary* drawingAnnotationDictionary = storage->getDictionaryFromObject(drawingAnnotation);
            if (drawingAnnotationDictionary)
            {
                PDFDictionaryBuilder annotationBuilder(*drawingAnnotationDictionary);
                annotationBuilder.setEntry(PDFInplaceOrMemoryString("P"), PDFObject::createReference(pageReference));
                annotationItems.push_back(PDFObject::createReference(builder->addObject(PDFObject::createDictionary(std::move(annotationBuilder)))));
                ++pageResult.drawingAnnotationCount;
            }
        }

        // Array of the page is used instead of the annotations of the page, which are empty,
        // when an annotation is written directly in the array - all of them would be lost
        std::vector<PDFObjectReference> markups;
        for (const PDFObject& annotation : PDFSheetReplaceHelper::getArrayItems(storage, pageDictionary->get("Annots")))
        {
            if (!annotation.isReference() && !annotation.isDictionary())
            {
                continue;
            }

            const PDFObjectReference annotationReference = annotation.isReference() ? annotation.getReference() : builder->addObject(annotation);
            const PDFDictionary* annotationDictionary = storage->getDictionaryFromObject(PDFObject::createReference(annotationReference));
            if (annotationDictionary && isDrawingAnnotation(storage, annotationDictionary))
            {
                replacedEntries.push_back(PDFObject::createReference(annotationReference));
                continue;
            }

            markups.push_back(annotationReference);
            annotationItems.push_back(PDFObject::createReference(annotationReference));
        }

        if (pageDictionary->hasKey("Annots") || !annotationItems.empty())
        {
            if (pageDictionary->get("Annots").isReference())
            {
                replacedEntries.push_back(pageDictionary->get("Annots"));
            }

            if (annotationItems.empty())
            {
                pageBuilder.removeEntry("Annots");
            }
            else
            {
                pageBuilder.setEntry(PDFInplaceOrMemoryString("Annots"), PDFSheetReplaceHelper::createArray(annotationItems));
            }
        }

        builder->setObject(pageReference, PDFObject::createDictionary(std::move(pageBuilder)));

        // Markups follow the drawing. Popup windows are moved together with their
        // markups, the other popup windows are moved separately.
        PDFDocumentDataLoaderDecorator loader(storage);
        std::vector<PDFObjectReference> popups;
        std::set<PDFObjectReference> movedPopups;
        for (const PDFObjectReference& annotationReference : markups)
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
            ++pageResult.keptMarkupCount;
            if (m_settings.moveMarkups && !isIdentity && PDFAnnotationManipulator::transformAnnotation(builder, annotationReference, transform))
            {
                ++pageResult.movedMarkupCount;
                if (popupObject.isReference())
                {
                    movedPopups.insert(popupObject.getReference());
                }
            }
        }

        if (m_settings.moveMarkups && !isIdentity)
        {
            for (const PDFObjectReference& popup : popups)
            {
                if (!movedPopups.count(popup))
                {
                    PDFSheetReplaceHelper::translatePopup(builder, popup, transform);
                }
            }
        }
    }

    PDFSheetReplaceHelper::registerOptionalContentGroups(builder, newGroups, hiddenGroups);

    // 4) Content of the old sheets, which is not used anymore, is removed
    const std::set<PDFObjectReference> candidates = PDFObjectUtils::getReferences(replacedEntries, *storage);
    if (!candidates.empty())
    {
        const std::set<PDFObjectReference> usedReferences = PDFObjectUtils::getReferences({ storage->getTrailerDictionary() }, *storage);
        for (const PDFObjectReference& reference : candidates)
        {
            if (!usedReferences.count(reference))
            {
                builder->setObject(reference, PDFObject::createNull());
            }
        }
    }

    if (result.getReplacedCount() == 0)
    {
        result.errorMessage = tr("No sheet was replaced.");
        return result;
    }

    // Changed areas found by the earlier replacements follow the drawing too
    std::map<PDFObjectReference, QTransform> transforms;
    for (const PDFSheetReplacePageResult& pageResult : result.pages)
    {
        if (pageResult.isSuccess() && !PDFSheetReplaceHelper::isIdentity(pageResult.transform))
        {
            transforms[catalog->getPage(pageResult.pageIndex)->getPageReference()] = pageResult.transform;
        }
    }
    PDFRevisionChanges::transformChangedAreas(builder, transforms);

    // 5) Takeoff before the replacement, so the quantity changes can be reported
    if (m_settings.recordBaseline)
    {
        const QString name = !m_settings.revisionName.isEmpty() ? tr("Before %1").arg(m_settings.revisionName) : QString();
        PDFTakeoffBaseline baseline = PDFRevisionChanges::createBaseline(m_document, name);
        baseline.revision = m_settings.revisionName;

        const QStringList sheetNames = PDFMarkupsList::getSheetNames(m_document);
        const QStringList revisionSheetNames = PDFMarkupsList::getSheetNames(m_revision);
        for (const PDFSheetReplacePageResult& pageResult : result.pages)
        {
            if (!pageResult.isSuccess())
            {
                continue;
            }

            PDFRevisionChangedSheet sheet;
            sheet.page = catalog->getPage(pageResult.pageIndex)->getPageReference();
            sheet.sheet = sheetNames.value(pageResult.pageIndex);
            sheet.revisionSheet = revisionSheetNames.value(pageResult.revisionPageIndex);
            sheet.changedAreas = pageResult.changedAreas;
            baseline.sheets.push_back(std::move(sheet));
        }

        PDFRevisionChanges::addBaseline(builder, baseline);
        result.baselineId = baseline.id;
    }

    modifier.markReset();
    modifier.markPageContentsChanged();
    modifier.markAnnotationsChanged();
    if (!modifier.finalize())
    {
        result.errorMessage = tr("Sheets can't be replaced.");
        return result;
    }

    result.document = modifier.getDocument();
    // Page sizes can change, so the page layout is reset, but the replacement is
    // an ordinary edit of the document: it can be undone and the view stays.
    result.flags = modifier.getFlags() | PDFModifiedDocument::PreserveUndoRedo | PDFModifiedDocument::PreserveView;
    return result;
}

}   // namespace pdf
