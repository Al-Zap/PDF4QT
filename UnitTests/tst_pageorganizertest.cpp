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

#include "pdfpageorganizer.h"
#include "pdfannotation.h"
#include "pdfaction.h"
#include "pdfoutline.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentmanipulator.h"
#include "pdfmeasure.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfform.h"
#include "pdfmarkupcolumns.h"
#include "pdftakeoffitems.h"
#include "pdftypicalmultipliers.h"
#include "pdfnumbertreeloader.h"
#include "pdfoptionalcontent.h"

#include <QtTest>
#include <QDir>
#include <QProcess>
#include <QTemporaryDir>
#include <QBuffer>
#include <QElapsedTimer>
#include <QFileInfo>

#include <algorithm>

using namespace pdf;

/// Tests of PDFPageOrganizer (organizing of the pages in the main window)
/// and of the revision clouds (cloudy border effect of the annotations)
class PageOrganizerTest : public QObject
{
    Q_OBJECT

private slots:
    void rotatePages();
    void rotatedSheetKeepsScale();
    void cropOfPageWithShiftedOrigin();
    void deletePages();
    void movePages();
    void movePagesIdentity();
    void insertDocument();
    void insertDocumentKeepsOutlines();
    void insertDocumentInTheMiddleKeepsOutlines();
    void insertDocumentKeepsFormsAndNamedDestinations();
    void insertDocumentWithSameNames();
    void insertDocumentKeepsTakeoffData();
    void insertDocumentKeepsLayers_data();
    void insertDocumentKeepsLayers();
    void insertDocumentKeepsDocumentInformation();
    void removedPagesAreNotKept();
    void outlineWithNamedDestinationsSurvivesDelete();
    void outlineKeepsActionsAndNameTypes();
    void extractedDocumentHasOnlyItsFields();
    void pageLabelsFollowPages();
    void realDocument();
    void insertBlankPages();
    void extractPages();
    void splitPages();
    void uniteAndSeparateByPdfTool();
    void annotationsFollowMovedPages();
    void organizedDocumentRoundTrip();
    void organizedDocumentKeepsObjectNumbers();
    void cloudyPathSurroundsPolygon();
    void cloudyPolygonAnnotation();
    void cloudySquareAnnotation();

private:
    /// Creates a document, whose page i has width 100 + 10 * i, so the pages can be identified
    static PDFDocument createDocument(int pageCount, int firstWidth = 100);

    /// Returns the identifiers (widths) of the pages of the document
    static std::vector<int> getPageWidths(const PDFDocument& document);

    /// Description of a document created by createRichDocument
    struct RichDocument
    {
        int pageCount = 0;
        int firstWidth = 100;
        QString title;
        std::vector<std::pair<QString, int>> fields;                ///< Name of the field and index of the page of its widget
        std::vector<std::pair<QByteArray, int>> namedDestinations;  ///< Name of the destination and index of its page
        std::vector<std::pair<QString, int>> pageLabels;            ///< Prefix and index of the first page of the label range
    };

    /// Creates a document with form fields, named destinations (in the name tree), page labels and a title
    static PDFDocument createRichDocument(const RichDocument& description);

    /// Creates a document of one page with the layers A (visible), B (hidden) and C (hidden),
    /// the names of the layers have the prefix. The layers and the named destinations are
    /// written directly in the catalog, or as indirect objects (also the parts of the layers).
    static PDFDocument createLayeredDocument(const QString& prefix, bool isIndirect, bool isBaseStateOff, bool hasOrder);

    /// Returns the layers of the document with their default states
    static std::map<QString, OCState> getLayerStates(const PDFDocument& document);

    /// Returns the names of the form fields of the document
    static QStringList getFieldNames(const PDFDocument& document);

    /// Returns the named destinations of the document with the widths of their pages (-1 for a page, which is not in the document)
    static std::map<QByteArray, int> getNamedDestinationPageWidths(const PDFDocument& document);

    /// Returns the labels of the pages of the document
    static QStringList getPageLabels(const PDFDocument& document);

    /// Returns the number of the page objects in the storage of the document
    static int getPageObjectCount(const PDFDocument& document);

    /// Returns the titles of the top level outline items
    static QStringList getTopLevelOutlineTitles(const PDFDocument& document);

    using Entries = std::vector<std::pair<const char*, PDFObject>>;
    static PDFObject createDictionary(const Entries& entries);

    static QByteArray write(const PDFDocument& document);
    static PDFDocument read(const QByteArray& data);
};

PDFDocument PageOrganizerTest::createDocument(int pageCount, int firstWidth)
{
    PDFDocumentBuilder builder;
    for (int i = 0; i < pageCount; ++i)
    {
        builder.appendPage(QRectF(0, 0, firstWidth + 10 * i, 500));
    }
    return builder.build();
}

PDFDocument PageOrganizerTest::createRichDocument(const RichDocument& description)
{
    PDFDocumentBuilder builder;

    std::vector<PDFObjectReference> pages;
    for (int i = 0; i < description.pageCount; ++i)
    {
        pages.push_back(builder.appendPage(QRectF(0, 0, description.firstWidth + 10 * i, 500)));
    }

    if (!description.title.isEmpty())
    {
        builder.setDocumentTitle(description.title);
    }

    if (!description.fields.empty())
    {
        PDFObjectReferenceVector fields;
        for (const auto& field : description.fields)
        {
            const PDFObjectReference fieldReference = builder.createFormFieldSignature(field.first, { }, PDFObjectReference());
            builder.createFormFieldWidget(fieldReference, pages.at(field.second), PDFObjectReference(), QRectF(10, 10, 50, 20));
            fields.push_back(fieldReference);
        }
        builder.createAcroForm(fields);
    }

    if (!description.namedDestinations.empty())
    {
        std::map<QByteArray, int> destinations(description.namedDestinations.cbegin(), description.namedDestinations.cend());

        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Dests");
        factory.beginDictionary();
        factory.beginDictionaryItem("Names");
        factory.beginArray();
        for (const auto& destination : destinations)
        {
            factory << WrapString(destination.first);
            factory << PDFDestination::createFit(pages.at(destination.second));
        }
        factory.endArray();
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.setCatalogNames(builder.addObject(factory.takeObject()));
    }

    if (!description.pageLabels.empty())
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("PageLabels");
        factory.beginDictionary();
        factory.beginDictionaryItem("Nums");
        factory.beginArray();
        for (const auto& pageLabel : description.pageLabels)
        {
            factory << PDFInteger(pageLabel.second);
            factory.beginDictionary();
            factory.beginDictionaryItem("S");
            factory << WrapName("D");
            factory.endDictionaryItem();
            factory.beginDictionaryItem("P");
            factory << pageLabel.first;
            factory.endDictionaryItem();
            factory.endDictionary();
        }
        factory.endArray();
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(builder.getCatalogReference(), factory.takeObject());
    }

    // Documents are tested as they are read from a file
    return read(write(builder.build()));
}

QStringList PageOrganizerTest::getFieldNames(const PDFDocument& document)
{
    QStringList names;
    const PDFForm form = PDFForm::parse(&document, document.getCatalog()->getFormObject());
    for (const PDFFormFieldPointer& field : form.getFormFields())
    {
        names << field->getName(PDFFormField::NameType::FullyQualified);
    }
    names.sort();
    return names;
}

std::map<QByteArray, int> PageOrganizerTest::getNamedDestinationPageWidths(const PDFDocument& document)
{
    std::map<QByteArray, int> result;
    for (const auto& item : document.getCatalog()->getNamedDestinations())
    {
        const size_t pageIndex = document.getCatalog()->getPageIndexFromPageReference(item.second.getPageReference());
        result[item.first] = pageIndex != PDFCatalog::INVALID_PAGE_INDEX ? qRound(document.getCatalog()->getPage(pageIndex)->getMediaBox().width()) : -1;
    }
    return result;
}

QStringList PageOrganizerTest::getPageLabels(const PDFDocument& document)
{
    QStringList result;

    const PDFDictionary* catalogDictionary = document.getDictionaryFromObject(document.getTrailerDictionary()->get("Root"));
    std::vector<PDFPageLabel> pageLabels = PDFNumberTreeLoader<PDFPageLabel>::parse(&document.getStorage(), catalogDictionary->get("PageLabels"));
    std::stable_sort(pageLabels.begin(), pageLabels.end());

    for (size_t i = 0; i < document.getCatalog()->getPageCount(); ++i)
    {
        QString label;
        for (const PDFPageLabel& pageLabel : pageLabels)
        {
            if (pageLabel.getPageIndex() <= PDFInteger(i))
            {
                label = pageLabel.getPrefix() + QString::number(pageLabel.getPageStartNumber() + PDFInteger(i) - pageLabel.getPageIndex());
            }
        }
        result << label;
    }

    return result;
}

int PageOrganizerTest::getPageObjectCount(const PDFDocument& document)
{
    int count = 0;
    for (const PDFObjectStorage::Entry& entry : document.getStorage().getObjects())
    {
        if (entry.object.isDictionary())
        {
            const PDFObject& type = entry.object.getDictionary()->get("Type");
            if (type.isName() && type.getString() == "Page")
            {
                ++count;
            }
        }
    }
    return count;
}

QStringList PageOrganizerTest::getTopLevelOutlineTitles(const PDFDocument& document)
{
    QStringList titles;
    if (QSharedPointer<PDFOutlineItem> root = document.getCatalog()->getOutlineRootPtr())
    {
        for (size_t i = 0; i < root->getChildCount(); ++i)
        {
            titles << root->getChild(i)->getTitle();
        }
    }
    return titles;
}

std::vector<int> PageOrganizerTest::getPageWidths(const PDFDocument& document)
{
    std::vector<int> widths;
    for (size_t i = 0; i < document.getCatalog()->getPageCount(); ++i)
    {
        widths.push_back(qRound(document.getCatalog()->getPage(i)->getMediaBox().width()));
    }
    return widths;
}

PDFObject PageOrganizerTest::createDictionary(const Entries& entries)
{
    PDFDictionaryBuilder dictionary;
    for (const auto& [key, value] : entries)
    {
        dictionary.setEntry(PDFInplaceOrMemoryString(key), PDFObject(value));
    }
    return PDFObject::createDictionary(std::move(dictionary));
}

QByteArray PageOrganizerTest::write(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QIODevice::ReadWrite);
    PDFDocumentWriter(nullptr).write(&buffer, &document);
    return buffer.data();
}

PDFDocument PageOrganizerTest::read(const QByteArray& data)
{
    PDFDocumentReader reader(nullptr, nullptr, false, false);
    PDFDocument document = reader.readFromBuffer(data);
    if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
    {
        qWarning() << reader.getErrorMessage();
    }
    return document;
}

void PageOrganizerTest::rotatePages()
{
    PDFDocument document = createDocument(3);

    QVERIFY(PDFPageOrganizer::rotatePages(&document, { 0, 2, 2, 7, -1 }, true));
    QCOMPARE(document.getCatalog()->getPage(0)->getPageRotation(), PageRotation::Rotate90);
    QCOMPARE(document.getCatalog()->getPage(1)->getPageRotation(), PageRotation::None);
    QCOMPARE(document.getCatalog()->getPage(2)->getPageRotation(), PageRotation::Rotate90);

    QVERIFY(PDFPageOrganizer::rotatePages(&document, { 0, 1 }, false));
    QCOMPARE(document.getCatalog()->getPage(0)->getPageRotation(), PageRotation::None);
    QCOMPARE(document.getCatalog()->getPage(1)->getPageRotation(), PageRotation::Rotate270);

    // Four rotations give the original rotation
    for (int i = 0; i < 4; ++i)
    {
        QVERIFY(PDFPageOrganizer::rotatePages(&document, { 2 }, true));
    }
    QCOMPARE(document.getCatalog()->getPage(2)->getPageRotation(), PageRotation::Rotate90);
    QCOMPARE(getPageWidths(document), std::vector<int>({ 100, 110, 120 }));

    // Nothing selected - document is not changed
    const PDFDocument original = document;
    QVERIFY(PDFPageOrganizer::rotatePages(&document, { }, true));
    QVERIFY(document == original);
}

void PageOrganizerTest::rotatedSheetKeepsScale()
{
    // Sheet 1728 x 2592 rotated by 270 degrees, Bluebeam writes the viewport of
    // the drawing in the displayed orientation
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 1728, 2592));
    builder.setPageRotation(page, PageRotation::Rotate270);
    QVERIFY(PDFViewport::addViewport(&builder, page, PDFViewport::createViewport(QRectF(0, 0, 2592, 1728), "Drawing", PDFObject(), false)));
    PDFDocument document = builder.build();

    auto getBoundingBox = [](const PDFDocument& viewportDocument)
    {
        const std::vector<PDFViewport> viewports = PDFViewport::parseViewports(&viewportDocument.getStorage(), viewportDocument.getCatalog()->getPage(0));
        return viewports.size() == 1 ? viewports.front().getBoundingBox() : QRectF();
    };
    QCOMPARE(getBoundingBox(document), QRectF(0, 0, 1728, 2592));

    // The viewport covers the sheet in each rotation
    for (int i = 0; i < 4; ++i)
    {
        QVERIFY(PDFPageOrganizer::rotatePages(&document, { 0 }, true));
        QCOMPARE(getBoundingBox(document), QRectF(0, 0, 1728, 2592));
    }

    // Rotated by the document manipulator (Page Master)
    const PDFDocument source = builder.build();
    PDFDocumentManipulator manipulator;
    manipulator.addDocument(1, &source);
    PDFDocumentManipulator::AssembledPages pages = PDFDocumentManipulator::createAllDocumentPages(1, &source);
    QCOMPARE(pages.size(), size_t(1));
    pages.front().pageRotation = PageRotation::None;
    QVERIFY(manipulator.assemble(pages));
    const PDFDocument assembled = manipulator.takeAssembledDocument();
    QCOMPARE(assembled.getCatalog()->getPage(0)->getPageRotation(), PageRotation::None);
    QCOMPARE(getBoundingBox(assembled), QRectF(0, 0, 1728, 2592));
}

void PageOrganizerTest::cropOfPageWithShiftedOrigin()
{
    // The lower left corner of the page is not at the origin
    const QRectF mediaBox(1000, 2000, 720, 1440);
    PDFDocumentBuilder builder;
    builder.appendPage(mediaBox);
    const PDFDocument document = builder.build();

    PDFDocumentManipulator manipulator;
    manipulator.addDocument(1, &document);
    PDFDocumentManipulator::AssembledPages pages = PDFDocumentManipulator::createAllDocumentPages(1, &document);
    QCOMPARE(pages.size(), size_t(1));
    pages.front().sourcePageSize = mediaBox.size() * PDF_POINT_TO_MM;
    pages.front().cropMarginsMM = QMarginsF(25.4, 50.8, 0.0, 0.0);
    QVERIFY(manipulator.assemble(pages));

    const PDFDocument assembled = manipulator.takeAssembledDocument();
    const QRectF cropBox = assembled.getCatalog()->getPage(0)->getCropBox();
    QVERIFY(qAbs(cropBox.left() - 1072.0) < 0.01);
    QVERIFY(qAbs(cropBox.right() - 1720.0) < 0.01);
    QVERIFY(qAbs(cropBox.top() - 2000.0) < 0.01);
    QVERIFY(qAbs(cropBox.bottom() - 3296.0) < 0.01);
}

void PageOrganizerTest::deletePages()
{
    PDFDocument document = createDocument(5);
    QVERIFY(PDFPageOrganizer::deletePages(&document, { 3, 1, 1, 10 }));
    QCOMPARE(getPageWidths(document), std::vector<int>({ 100, 120, 140 }));

    // All pages can't be deleted, document stays unchanged
    const PDFDocument beforeDelete = document;
    PDFOperationResult result = PDFPageOrganizer::deletePages(&document, { 0, 1, 2 });
    QVERIFY(!result);
    QVERIFY(!result.getErrorMessage().isEmpty());
    QVERIFY(document == beforeDelete);

    QVERIFY(!PDFPageOrganizer::deletePages(nullptr, { 0 }));
}

void PageOrganizerTest::movePages()
{
    struct TestCase
    {
        std::vector<PDFInteger> pages;
        PDFInteger insertPosition;
        std::vector<int> expected;
    };

    const std::vector<TestCase> testCases = {
        { { 0 }, 5, { 110, 120, 130, 140, 100 } },          // first page to the end
        { { 4 }, 0, { 140, 100, 110, 120, 130 } },          // last page to the beginning
        { { 3, 4 }, 1, { 100, 130, 140, 110, 120 } },       // block moved up
        { { 0, 1 }, 4, { 120, 130, 100, 110, 140 } },       // block moved down
        { { 0, 2, 4 }, 2, { 110, 100, 120, 140, 130 } },    // scattered pages, dropped before the third page
        { { 4, 0 }, 99, { 110, 120, 130, 100, 140 } },      // order of the selection doesn't matter, position is clamped
        { { 1 }, -5, { 110, 100, 120, 130, 140 } },         // negative position means the beginning
    };

    for (const TestCase& testCase : testCases)
    {
        PDFDocument document = createDocument(5);
        QVERIFY(PDFPageOrganizer::movePages(&document, testCase.pages, testCase.insertPosition));
        QCOMPARE(getPageWidths(document), testCase.expected);
    }
}

void PageOrganizerTest::movePagesIdentity()
{
    // Pages dropped at their own position don't change the document
    const PDFDocument original = createDocument(4);

    for (const auto& [pages, position] : std::vector<std::pair<std::vector<PDFInteger>, PDFInteger>>{ { { 1 }, 1 }, { { 1 }, 2 }, { { 1, 2 }, 3 }, { { 3 }, 4 }, { { }, 0 } })
    {
        PDFDocument document = original;
        QVERIFY(PDFPageOrganizer::movePages(&document, pages, position));
        QVERIFY(document == original);
    }
}

void PageOrganizerTest::insertDocument()
{
    PDFDocument document = createDocument(3);
    const PDFDocument inserted = createDocument(2, 500);

    QVERIFY(PDFPageOrganizer::insertDocument(&document, &inserted, 1));
    QCOMPARE(getPageWidths(document), std::vector<int>({ 100, 500, 510, 110, 120 }));

    // Selected pages of the inserted document in the given order, at the end
    QVERIFY(PDFPageOrganizer::insertDocument(&document, &inserted, 100, { 1, 0, 1 }));
    QCOMPARE(getPageWidths(document), std::vector<int>({ 100, 500, 510, 110, 120, 510, 500 }));

    // Inserted document is a copy - the same document can be inserted into itself
    const PDFDocument copy = document;
    QVERIFY(PDFPageOrganizer::insertDocument(&document, &copy, 0, { 6 }));
    QCOMPARE(getPageWidths(document).front(), 500);
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(8));

    // Invalid pages only - error, document is unchanged
    const PDFDocument beforeInsert = document;
    QVERIFY(!PDFPageOrganizer::insertDocument(&document, &inserted, 0, { 5 }));
    QVERIFY(document == beforeInsert);
}

void PageOrganizerTest::insertDocumentKeepsOutlines()
{
    auto createDocumentWithOutline = [](int firstWidth, const QString& title)
    {
        PDFDocumentBuilder builder;
        const PDFObjectReference page = builder.appendPage(QRectF(0, 0, firstWidth, 500));
        builder.appendPage(QRectF(0, 0, firstWidth + 10, 500));

        PDFOutlineItem root;
        QSharedPointer<PDFOutlineItem> item(new PDFOutlineItem());
        item->setTitle(title);
        item->setAction(PDFActionPtr(new PDFActionGoTo(PDFDestination::createFit(page), PDFDestination())));
        root.addChild(item);
        builder.setOutline(&root);
        return builder.build();
    };

    auto getTopLevelTitles = [](const PDFDocument& document)
    {
        QStringList titles;
        if (QSharedPointer<PDFOutlineItem> root = document.getCatalog()->getOutlineRootPtr())
        {
            for (size_t i = 0; i < root->getChildCount(); ++i)
            {
                titles << root->getChild(i)->getTitle();
            }
        }
        return titles;
    };

    // Bookmarks of both documents are kept, no extra item is created for each document
    PDFDocument document = createDocumentWithOutline(100, "Sheet A");
    const PDFDocument inserted = createDocumentWithOutline(500, "Sheet B");
    QVERIFY(PDFPageOrganizer::insertDocument(&document, &inserted, 2));
    QCOMPARE(getTopLevelTitles(document), QStringList({ "Sheet A", "Sheet B" }));

    // Documents without bookmarks get no bookmarks
    PDFDocument plainDocument = createDocument(2);
    const PDFDocument plainInserted = createDocument(1, 500);
    QVERIFY(PDFPageOrganizer::insertDocument(&plainDocument, &plainInserted, 1));
    QVERIFY(getTopLevelTitles(plainDocument).isEmpty());

    // Bookmarks survive reordering of the pages
    QVERIFY(PDFPageOrganizer::movePages(&document, { 0 }, 4));
    QCOMPARE(getTopLevelTitles(document), QStringList({ "Sheet A", "Sheet B" }));
}

void PageOrganizerTest::insertDocumentInTheMiddleKeepsOutlines()
{
    auto createDocumentWithOutline = [](int firstWidth, const QString& title)
    {
        PDFDocumentBuilder builder;
        const PDFObjectReference page = builder.appendPage(QRectF(0, 0, firstWidth, 500));
        builder.appendPage(QRectF(0, 0, firstWidth + 10, 500));

        PDFOutlineItem root;
        QSharedPointer<PDFOutlineItem> item(new PDFOutlineItem());
        item->setTitle(title);
        item->setAction(PDFActionPtr(new PDFActionGoTo(PDFDestination::createFit(page), PDFDestination())));
        root.addChild(item);
        builder.setOutline(&root);
        return read(write(builder.build()));
    };

    // Pages of the document are split by the inserted pages, bookmarks of both documents are kept
    PDFDocument document = createDocumentWithOutline(100, "Sheet A");
    const PDFDocument inserted = createDocumentWithOutline(500, "Sheet B");
    QVERIFY(PDFPageOrganizer::insertDocument(&document, &inserted, 1));
    QCOMPARE(getPageWidths(document), std::vector<int>({ 100, 500, 510, 110 }));
    QCOMPARE(getTopLevelOutlineTitles(document), QStringList({ "Sheet A", "Sheet B" }));

    // Only a part of the inserted document: bookmark of the page, which is not inserted, is omitted
    PDFDocument documentWithPart = createDocumentWithOutline(100, "Sheet A");
    QVERIFY(PDFPageOrganizer::insertDocument(&documentWithPart, &inserted, 1, { 1 }));
    QCOMPARE(getPageWidths(documentWithPart), std::vector<int>({ 100, 510, 110 }));
    QCOMPARE(getTopLevelOutlineTitles(documentWithPart), QStringList({ "Sheet A" }));
    QCOMPARE(getPageObjectCount(documentWithPart), 3);

    PDFDocument documentWithFirstPage = createDocumentWithOutline(100, "Sheet A");
    QVERIFY(PDFPageOrganizer::insertDocument(&documentWithFirstPage, &inserted, 0, { 0 }));
    QCOMPARE(getTopLevelOutlineTitles(documentWithFirstPage), QStringList({ "Sheet B", "Sheet A" }));

    // Bookmarks point to their pages also in the written file
    const PDFDocument reread = read(write(document));
    QSharedPointer<PDFOutlineItem> root = reread.getCatalog()->getOutlineRootPtr();
    QVERIFY(root);
    QCOMPARE(root->getChildCount(), size_t(2));
    const PDFActionGoTo* action = dynamic_cast<const PDFActionGoTo*>(root->getChild(1)->getAction());
    QVERIFY(action);
    QCOMPARE(reread.getCatalog()->getPageIndexFromPageReference(action->getDestination().getPageReference()), size_t(1));
}

void PageOrganizerTest::insertDocumentKeepsFormsAndNamedDestinations()
{
    RichDocument descriptionA;
    descriptionA.pageCount = 2;
    descriptionA.fields = { { "fieldA", 0 } };
    descriptionA.namedDestinations = { { "destinationA", 1 } };

    RichDocument descriptionB;
    descriptionB.pageCount = 2;
    descriptionB.firstWidth = 500;
    descriptionB.fields = { { "fieldB", 1 } };
    descriptionB.namedDestinations = { { "destinationB", 0 } };

    const PDFDocument inserted = createRichDocument(descriptionB);
    const std::map<QByteArray, int> expectedDestinations = { { "destinationA", 110 }, { "destinationB", 500 } };

    // At the end, at the beginning and in the middle
    for (const PDFInteger position : { 2, 0, 1 })
    {
        PDFDocument document = createRichDocument(descriptionA);
        QVERIFY(PDFPageOrganizer::insertDocument(&document, &inserted, position));
        QCOMPARE(document.getCatalog()->getPageCount(), size_t(4));
        QCOMPARE(getFieldNames(document), QStringList({ "fieldA", "fieldB" }));
        QCOMPARE(getNamedDestinationPageWidths(document), expectedDestinations);

        const PDFDocument reread = read(write(document));
        QCOMPARE(getFieldNames(reread), QStringList({ "fieldA", "fieldB" }));
        QCOMPARE(getNamedDestinationPageWidths(reread), expectedDestinations);
        QCOMPARE(getPageObjectCount(reread), 4);
    }

    // Document without a form and named destinations gets them from the inserted document
    PDFDocument plainDocument = createDocument(2);
    QVERIFY(PDFPageOrganizer::insertDocument(&plainDocument, &inserted, 1));
    QCOMPARE(getFieldNames(plainDocument), QStringList({ "fieldB" }));
    QCOMPARE(getNamedDestinationPageWidths(plainDocument), (std::map<QByteArray, int>{ { "destinationB", 500 } }));

    // ... and keeps its own, when a plain document is inserted
    PDFDocument document = createRichDocument(descriptionA);
    const PDFDocument plainInserted = createDocument(1, 700);
    QVERIFY(PDFPageOrganizer::insertDocument(&document, &plainInserted, 1));
    QCOMPARE(getFieldNames(document), QStringList({ "fieldA" }));
    QCOMPARE(getNamedDestinationPageWidths(document), (std::map<QByteArray, int>{ { "destinationA", 110 } }));

    // Only the fields and the destinations of the inserted pages are added
    PDFDocument documentWithPart = createRichDocument(descriptionA);
    QVERIFY(PDFPageOrganizer::insertDocument(&documentWithPart, &inserted, 1, { 0 }));
    QCOMPARE(getPageWidths(documentWithPart), std::vector<int>({ 100, 500, 110 }));
    QCOMPARE(getFieldNames(documentWithPart), QStringList({ "fieldA" }));
    QCOMPARE(getNamedDestinationPageWidths(documentWithPart), expectedDestinations);
    QCOMPARE(getPageObjectCount(read(write(documentWithPart))), 3);
}

void PageOrganizerTest::insertDocumentWithSameNames()
{
    // Both documents have the destination "detail" and the attached file "notes.txt". The first
    // page of each document has links going to its own destinations.
    auto createLinkedDocument = [](int firstWidth, const QByteArray& notes)
    {
        PDFDocumentBuilder builder;
        std::vector<PDFObjectReference> pages;
        for (int i = 0; i < 3; ++i)
        {
            pages.push_back(builder.appendPage(QRectF(0, 0, firstWidth + 10 * i, 500)));
        }

        auto addLink = [&](const char* key, PDFObject value)
        {
            const PDFObjectReference link = builder.addObject(createDictionary({ { "Type", PDFObject::createName("Annot") }, { "Subtype", PDFObject::createName("Link") }, { key, std::move(value) } }));
            PDFObjectFactory factory;
            factory << QRectF(10, 10, 50, 20);
            builder.mergeTo(link, createDictionary({ { "Rect", factory.takeObject() } }));
            PDFArrayBuilder annotations;
            annotations.appendItem(PDFObject::createReference(link));
            builder.appendTo(pages.front(), createDictionary({ { "Annots", PDFObject::createArray(std::move(annotations)) } }));
        };
        addLink("Dest", PDFObject::createString("detail"));
        addLink("A", createDictionary({ { "S", PDFObject::createName("GoTo") }, { "D", PDFObject::createString("detail") } }));
        addLink("Dest", PDFObject::createName("old"));

        const PDFObjectReference file = builder.addObject(PDFObject::createStream(PDFStream(PDFDictionaryBuilder(), QByteArray(notes))));
        const PDFObject specification = createDictionary({ { "Type", PDFObject::createName("Filespec") }, { "F", PDFObject::createString(notes) }, { "EF", createDictionary({ { "F", PDFObject::createReference(file) } }) } });
        PDFArrayBuilder files;
        files.appendItem(PDFObject::createString("notes.txt"));
        files.appendItem(specification);
        PDFObjectFactory destinations;
        destinations.beginArray();
        destinations << WrapString("detail") << PDFDestination::createFit(pages[1]);
        destinations.endArray();
        PDFObjectFactory oldDestination;
        oldDestination << PDFDestination::createFit(pages[2]);
        const PDFObject names = createDictionary({ { "Dests", createDictionary({ { "Names", destinations.takeObject() } }) }, { "EmbeddedFiles", createDictionary({ { "Names", PDFObject::createArray(std::move(files)) } }) } });
        builder.mergeTo(builder.getCatalogReference(), createDictionary({ { "Names", names }, { "Dests", createDictionary({ { "old", oldDestination.takeObject() } }) } }));
        return read(write(builder.build()));
    };

    // Returns the widths of the pages, to which the links of the page go
    auto getLinkedWidths = [](const PDFDocument& document, size_t pageIndex)
    {
        std::vector<int> widths;
        for (const PDFObjectReference& reference : document.getCatalog()->getPage(pageIndex)->getAnnotations())
        {
            const PDFDictionary* annotation = document.getDictionaryFromObject(document.getObjectByReference(reference));
            PDFObject destinationObject = annotation->get("Dest");
            if (const PDFDictionary* action = document.getDictionaryFromObject(annotation->get("A")))
            {
                destinationObject = action->get("D");
            }
            PDFDestination destination = PDFDestination::parse(&document.getStorage(), destinationObject);
            if (destination.isNamedDestination())
            {
                const PDFDestination* namedDestination = document.getCatalog()->getNamedDestination(destination.getName());
                destination = namedDestination ? *namedDestination : PDFDestination();
            }
            const size_t linkedPageIndex = document.getCatalog()->getPageIndexFromPageReference(destination.getPageReference());
            widths.push_back(linkedPageIndex != PDFCatalog::INVALID_PAGE_INDEX ? qRound(document.getCatalog()->getPage(linkedPageIndex)->getMediaBox().width()) : -1);
        }
        return widths;
    };

    PDFDocument document = createLinkedDocument(100, "first");
    const PDFDocument inserted = createLinkedDocument(500, "second");
    QCOMPARE(getLinkedWidths(document, 0), std::vector<int>({ 110, 110, 120 }));
    QCOMPARE(getLinkedWidths(inserted, 0), std::vector<int>({ 510, 510, 520 }));

    QVERIFY(PDFPageOrganizer::insertDocument(&document, &inserted, 3));
    document = read(write(document));
    QCOMPARE(getPageWidths(document), std::vector<int>({ 100, 110, 120, 500, 510, 520 }));
    QCOMPARE(getLinkedWidths(document, 0), std::vector<int>({ 110, 110, 120 }));
    QCOMPARE(getLinkedWidths(document, 3), std::vector<int>({ 510, 510, 520 }));

    // Both attached files are kept
    std::map<QByteArray, QByteArray> files;
    for (const auto& [name, specification] : document.getCatalog()->getEmbeddedFiles())
    {
        files[name] = specification.getF();
    }
    QCOMPARE(files, (std::map<QByteArray, QByteArray>{ { "notes.txt", "first" }, { "notes.txt (2)", "second" } }));
}

void PageOrganizerTest::insertDocumentKeepsTakeoffData()
{
    auto createColumn = [](const QString& id, const QString& name)
    {
        PDFMarkupColumn column;
        column.id = id;
        column.name = name;
        column.type = PDFMarkupColumnType::Number;
        return column;
    };

    // Creates a document with a markup of a takeoff item with values of the columns
    auto createTakeoff = [](const QByteArray& itemId, const PDFMarkupColumns& columns, const PDFMarkupColumnSet::Values& values, const std::map<QString, int>& multipliers)
    {
        PDFDocumentBuilder builder;
        const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 600, 600));
        const PDFObjectReference markup = builder.createAnnotationSquare(page, QRectF(100, 100, 20, 20), 1.0, Qt::blue, Qt::blue, "Estimator", "Item", QString());
        builder.mergeTo(markup, createDictionary({ { PDFTakeoffItems::TAKEOFF_ITEM_KEY, createDictionary({ { "ID", PDFObject::createString(itemId) }, { "Kind", PDFObject::createName("Count") } }) } }));
        PDFMarkupColumnSet::setColumns(&builder, columns);
        for (const auto& [id, value] : values)
        {
            PDFMarkupColumnSet::setValue(&builder, markup, id, value);
        }
        for (const auto& [id, multiplier] : multipliers)
        {
            PDFTypicalMultipliers::setItemMultiplier(&builder, id, id, multiplier);
        }
        return read(write(builder.build()));
    };

    PDFDocument document = createTakeoff("pole", { createColumn("C1", "Depth") }, { { "C1", "24" } }, { { "conduit", 2 } });
    const PDFDocument inserted = createTakeoff("handhole", { createColumn("C1", "Hours"), createColumn("C2", "Depth") }, { { "C1", "3" }, { "C2", "36" } },
                                               { { "handhole", 4 }, { "conduit", 5 }, { "pole", 6 } });
    QVERIFY(PDFPageOrganizer::insertDocument(&document, &inserted, 1));
    document = read(write(document));

    // Multipliers of the target document win, also of the item used by its markups once
    const PDFTypicalMultipliers multipliers = PDFTypicalMultipliers::read(&document);
    QCOMPARE(multipliers.getItemMultiplier("handhole"), 4);
    QCOMPARE(multipliers.getItemMultiplier("conduit"), 2);
    QCOMPARE(multipliers.getItemMultiplier("pole"), 1);

    // Columns: Depth is one column, Hours are added with an id not used by Depth
    const PDFMarkupColumns columns = PDFMarkupColumnSet::getColumns(&document);
    QCOMPARE(columns.size(), size_t(2));
    QCOMPARE(columns[0].name, QString("Depth"));
    QCOMPARE(columns[0].id, QString("C1"));
    QCOMPARE(columns[1].name, QString("Hours"));
    QVERIFY(columns[1].id != "C1");

    auto getValues = [&document](size_t pageIndex)
    {
        return PDFMarkupColumnSet::getValues(&document.getStorage(), document.getCatalog()->getPage(pageIndex)->getAnnotations().front());
    };
    QCOMPARE(getValues(0), (PDFMarkupColumnSet::Values{ { "C1", "24" } }));
    QCOMPARE(getValues(1), (PDFMarkupColumnSet::Values{ { "C1", "36" }, { columns[1].id, "3" } }));

    // A document without a takeoff gets everything
    PDFDocument plainDocument = createDocument(1);
    QVERIFY(PDFPageOrganizer::insertDocument(&plainDocument, &inserted, 1));
    QCOMPARE(PDFMarkupColumnSet::getColumns(&plainDocument).size(), size_t(2));
    QCOMPARE(PDFTypicalMultipliers::read(&plainDocument).getItemMultipliers().size(), size_t(3));
}

PDFDocument PageOrganizerTest::createLayeredDocument(const QString& prefix, bool isIndirect, bool isBaseStateOff, bool hasOrder)
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 100, 500));

    std::vector<PDFObjectReference> groups;
    for (const char* name : { "A", "B", "C" })
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Type");
        factory << WrapName("OCG");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Name");
        factory << prefix + name;
        factory.endDictionaryItem();
        factory.endDictionary();
        groups.push_back(builder.addObject(factory.takeObject()));
    }

    auto store = [&](PDFObject object) { return isIndirect ? PDFObject::createReference(builder.addObject(std::move(object))) : object; };
    auto createArray = [](const std::vector<PDFObjectReference>& references)
    {
        PDFObjectFactory factory;
        factory << references;
        return factory.takeObject();
    };

    PDFObjectFactory factory;
    factory.beginDictionary();
    if (isBaseStateOff)
    {
        factory.beginDictionaryItem("BaseState");
        factory << WrapName("OFF");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("ON");
        factory << createArray({ groups[0] });
        factory.endDictionaryItem();
    }
    else
    {
        factory.beginDictionaryItem("OFF");
        factory << createArray({ groups[1], groups[2] });
        factory.endDictionaryItem();
    }
    if (hasOrder)
    {
        factory.beginDictionaryItem("Order");
        factory << store(createArray(groups));
        factory.endDictionaryItem();
    }
    factory.endDictionary();
    const PDFObject configuration = store(factory.takeObject());
    const PDFObject groupsArray = store(createArray(groups));

    factory.beginDictionary();
    factory.beginDictionaryItem("OCGs");
    factory << groupsArray;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("D");
    factory << configuration;
    factory.endDictionaryItem();
    factory.endDictionary();
    const PDFObject properties = store(factory.takeObject());

    factory.beginDictionary();
    factory.beginDictionaryItem("Dests");
    factory.beginDictionary();
    factory.beginDictionaryItem("Names");
    factory.beginArray();
    factory << WrapString(prefix.toLatin1());
    factory << PDFDestination::createFit(page);
    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    const PDFObject names = store(factory.takeObject());

    factory.beginDictionary();
    factory.beginDictionaryItem("OCProperties");
    factory << properties;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Names");
    factory << names;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(builder.getCatalogReference(), factory.takeObject());

    // The layers are used by the page, so they are copied with it
    factory.beginDictionary();
    factory.beginDictionaryItem("Resources");
    factory.beginDictionary();
    factory.beginDictionaryItem("Properties");
    factory.beginDictionary();
    for (size_t i = 0; i < groups.size(); ++i)
    {
        factory.beginDictionaryItem(QByteArray("L") + QByteArray::number(int(i)));
        factory << groups[i];
        factory.endDictionaryItem();
    }
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(page, factory.takeObject());

    return read(write(builder.build()));
}

std::map<QString, OCState> PageOrganizerTest::getLayerStates(const PDFDocument& document)
{
    std::map<QString, OCState> result;
    const PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    const PDFOptionalContentProperties* properties = document.getCatalog()->getOptionalContentProperties();
    for (const PDFObjectReference& reference : properties->getAllOptionalContentGroups())
    {
        result[properties->getOptionalContentGroup(reference).getName()] = activity.getState(reference);
    }
    return result;
}

void PageOrganizerTest::insertDocumentKeepsLayers_data()
{
    QTest::addColumn<bool>("isFirstIndirect");
    QTest::addColumn<bool>("isSecondIndirect");
    QTest::addColumn<bool>("isFirstOff");
    QTest::addColumn<bool>("isSecondOff");
    QTest::addColumn<bool>("hasFirstOrder");

    for (int i = 0; i < 32; ++i)
    {
        const bool flags[5] = { (i & 1) != 0, (i & 2) != 0, (i & 4) != 0, (i & 8) != 0, (i & 16) != 0 };
        QTest::addRow("%s + %s, base state %s + %s, %s", flags[0] ? "indirect" : "direct", flags[1] ? "indirect" : "direct",
                      flags[2] ? "OFF" : "ON", flags[3] ? "OFF" : "ON", flags[4] ? "order" : "no order")
            << flags[0] << flags[1] << flags[2] << flags[3] << flags[4];
    }
}

void PageOrganizerTest::insertDocumentKeepsLayers()
{
    QFETCH(bool, isFirstIndirect);
    QFETCH(bool, isSecondIndirect);
    QFETCH(bool, isFirstOff);
    QFETCH(bool, isSecondOff);
    QFETCH(bool, hasFirstOrder);

    PDFDocument result = createLayeredDocument("First ", isFirstIndirect, isFirstOff, hasFirstOrder);
    const PDFDocument insertedDocument = createLayeredDocument("Second ", isSecondIndirect, isSecondOff, true);

    const PDFOperationResult operationResult = PDFPageOrganizer::insertDocument(&result, &insertedDocument, 1);
    QVERIFY2(operationResult, qPrintable(operationResult.getErrorMessage()));
    result = read(write(result));

    // Hidden layers of both documents stay hidden
    const std::map<QString, OCState> expectedStates = { { "First A", OCState::ON }, { "First B", OCState::OFF }, { "First C", OCState::OFF },
                                                        { "Second A", OCState::ON }, { "Second B", OCState::OFF }, { "Second C", OCState::OFF } };
    QCOMPARE(getLayerStates(result), expectedStates);

    // All layers are offered in the panel
    const PDFObject& order = result.getObject(result.getCatalog()->getOptionalContentProperties()->getDefaultConfiguration().getOrder());
    QVERIFY(order.isArray());
    QCOMPARE(order.getArray()->getCount(), size_t(6));

    // Named destinations of both documents
    QCOMPARE(getNamedDestinationPageWidths(result).size(), size_t(2));
}

void PageOrganizerTest::insertDocumentKeepsDocumentInformation()
{
    RichDocument descriptionA;
    descriptionA.pageCount = 2;
    descriptionA.title = "Plan set A";

    RichDocument descriptionB;
    descriptionB.pageCount = 1;
    descriptionB.firstWidth = 500;
    descriptionB.title = "Plan set B";

    PDFDocument document = createRichDocument(descriptionA);
    const PDFDocument inserted = createRichDocument(descriptionB);
    QVERIFY(PDFPageOrganizer::insertDocument(&document, &inserted, 1));
    QCOMPARE(document.getInfo()->title, QString("Plan set A"));
    QCOMPARE(read(write(document)).getInfo()->title, QString("Plan set A"));

    QVERIFY(PDFPageOrganizer::insertBlankPages(&document, 0, 1));
    QVERIFY(PDFPageOrganizer::deletePages(&document, { 1 }));
    QVERIFY(PDFPageOrganizer::movePages(&document, { 0 }, 3));
    QCOMPARE(document.getInfo()->title, QString("Plan set A"));
}

void PageOrganizerTest::removedPagesAreNotKept()
{
    RichDocument description;
    description.pageCount = 3;
    description.fields = { { "field0", 0 }, { "field1", 1 }, { "field2", 2 } };
    description.namedDestinations = { { "destination0", 0 }, { "destination1", 1 }, { "destination2", 2 } };

    // Nested bookmarks: the bookmark of the page 0 has the bookmarks of the pages 1 and 2 as its children
    PDFDocument document = createRichDocument(description);
    {
        PDFDocumentBuilder builder(&document);
        const std::vector<PDFObjectReference> pages = builder.getPages();

        auto createItem = [&pages](const QString& title, size_t pageIndex)
        {
            QSharedPointer<PDFOutlineItem> item(new PDFOutlineItem());
            item->setTitle(title);
            item->setAction(PDFActionPtr(new PDFActionGoTo(PDFDestination::createFit(pages.at(pageIndex)), PDFDestination())));
            return item;
        };

        PDFOutlineItem root;
        QSharedPointer<PDFOutlineItem> item0 = createItem("Page 0", 0);
        item0->addChild(createItem("Page 1", 1));
        item0->addChild(createItem("Page 2", 2));
        root.addChild(item0);
        root.addChild(createItem("Page 1 again", 1));
        builder.setOutline(&root);
        document = read(write(builder.build()));
    }
    QCOMPARE(getPageObjectCount(document), 3);

    // Page 1 is deleted: its field, named destination and bookmarks are removed, the page is not in the file
    PDFDocument deleted = document;
    QVERIFY(PDFPageOrganizer::deletePages(&deleted, { 1 }));
    for (const PDFDocument& result : { deleted, read(write(deleted)) })
    {
        QCOMPARE(getPageWidths(result), std::vector<int>({ 100, 120 }));
        QCOMPARE(getPageObjectCount(result), 2);
        QCOMPARE(getFieldNames(result), QStringList({ "field0", "field2" }));
        QCOMPARE(getNamedDestinationPageWidths(result), (std::map<QByteArray, int>{ { "destination0", 100 }, { "destination2", 120 } }));
        QCOMPARE(getTopLevelOutlineTitles(result), QStringList({ "Page 0" }));

        QSharedPointer<PDFOutlineItem> root = result.getCatalog()->getOutlineRootPtr();
        QCOMPARE(root->getChild(0)->getChildCount(), size_t(1));
        QCOMPARE(root->getChild(0)->getChild(0)->getTitle(), QString("Page 2"));
    }

    // Page 0 is deleted: its bookmark stays as a heading of the remaining bookmark
    deleted = document;
    QVERIFY(PDFPageOrganizer::deletePages(&deleted, { 0 }));
    QCOMPARE(getPageObjectCount(read(write(deleted))), 2);
    QCOMPARE(getFieldNames(deleted), QStringList({ "field1", "field2" }));
    QCOMPARE(getTopLevelOutlineTitles(deleted), QStringList({ "Page 0", "Page 1 again" }));
    QSharedPointer<PDFOutlineItem> root = deleted.getCatalog()->getOutlineRootPtr();
    QVERIFY(!dynamic_cast<const PDFActionGoTo*>(root->getChild(0)->getAction()));
    QCOMPARE(root->getChild(0)->getChildCount(), size_t(2));

    // Moved pages keep everything
    PDFDocument moved = document;
    QVERIFY(PDFPageOrganizer::movePages(&moved, { 0 }, 3));
    QCOMPARE(getPageObjectCount(moved), 3);
    QCOMPARE(getFieldNames(moved), QStringList({ "field0", "field1", "field2" }));
    QCOMPARE(getNamedDestinationPageWidths(moved).size(), size_t(3));
    QCOMPARE(getTopLevelOutlineTitles(moved), QStringList({ "Page 0", "Page 1 again" }));
}

void PageOrganizerTest::outlineWithNamedDestinationsSurvivesDelete()
{
    RichDocument description;
    description.pageCount = 3;
    description.namedDestinations = { { "destination0", 0 }, { "destination1", 1 } };

    PDFDocument document = createRichDocument(description);
    {
        PDFDocumentBuilder builder(&document);

        auto createItem = [](const QString& title, const QByteArray& name)
        {
            QSharedPointer<PDFOutlineItem> item(new PDFOutlineItem());
            item->setTitle(title);
            item->setAction(PDFActionPtr(new PDFActionGoTo(PDFDestination::createNamed(name), PDFDestination())));
            return item;
        };

        PDFOutlineItem root;
        root.addChild(createItem("Page 0", "destination0"));
        root.addChild(createItem("Page 1", "destination1"));
        builder.setOutline(&root);
        document = read(write(builder.build()));
    }
    QCOMPARE(getTopLevelOutlineTitles(document), QStringList({ "Page 0", "Page 1" }));

    // Bookmarks with the named destinations are not removed with an unrelated page
    PDFDocument deleted = document;
    QVERIFY(PDFPageOrganizer::deletePages(&deleted, { 2 }));
    QCOMPARE(getTopLevelOutlineTitles(deleted), QStringList({ "Page 0", "Page 1" }));

    // ... they are removed with their page
    deleted = document;
    QVERIFY(PDFPageOrganizer::deletePages(&deleted, { 1 }));
    QCOMPARE(getTopLevelOutlineTitles(deleted), QStringList({ "Page 0" }));
    QCOMPARE(getNamedDestinationPageWidths(deleted), (std::map<QByteArray, int>{ { "destination0", 100 } }));
}

void PageOrganizerTest::outlineKeepsActionsAndNameTypes()
{
    auto createDocumentWithOutline = [](const RichDocument& description)
    {
        PDFDocument document = createRichDocument(description);
        PDFDocumentBuilder builder(&document);

        // Outline written directly: web link, another file, script and two named destinations
        auto createAction = [](const char* type, const char* key, PDFObject value)
        {
            PDFDictionaryBuilder dictionary;
            dictionary.setEntry(PDFInplaceOrMemoryString("S"), PDFObject::createName(type));
            dictionary.setEntry(PDFInplaceOrMemoryString(key), std::move(value));
            return PDFObject::createDictionary(std::move(dictionary));
        };
        std::vector<std::tuple<const char*, const char*, PDFObject>> items;
        items.emplace_back("Web", "A", createAction("URI", "URI", PDFObject::createString("https://example.com/")));
        items.emplace_back("File", "A", PDFObject::createReference(builder.addObject(createAction("Launch", "F", PDFObject::createString("other.pdf")))));
        items.emplace_back("Script", "A", createAction("JavaScript", "JS", PDFObject::createString("app.beep(0);")));
        items.emplace_back("String", "Dest", PDFObject::createString("destination0"));
        items.emplace_back("Name", "Dest", PDFObject::createName("destination1"));

        std::vector<PDFObjectReference> references;
        for (size_t i = 0; i < items.size(); ++i)
        {
            references.push_back(builder.addObject(PDFObject()));
        }
        for (size_t i = 0; i < items.size(); ++i)
        {
            PDFDictionaryBuilder item;
            item.setEntry(PDFInplaceOrMemoryString("Title"), PDFObject::createString(std::get<0>(items[i])));
            item.setEntry(PDFInplaceOrMemoryString(std::get<1>(items[i])), PDFObject(std::get<2>(items[i])));
            if (i + 1 < items.size())
            {
                item.setEntry(PDFInplaceOrMemoryString("Next"), PDFObject::createReference(references[i + 1]));
            }
            builder.setObject(references[i], PDFObject::createDictionary(std::move(item)));
        }

        PDFDictionaryBuilder root;
        root.setEntry(PDFInplaceOrMemoryString("First"), PDFObject::createReference(references.front()));
        root.setEntry(PDFInplaceOrMemoryString("Last"), PDFObject::createReference(references.back()));
        const PDFObjectReference rootReference = builder.addObject(PDFObject::createDictionary(std::move(root)));
        PDFDictionaryBuilder catalog;
        catalog.setEntry(PDFInplaceOrMemoryString("Outlines"), PDFObject::createReference(rootReference));
        builder.mergeTo(builder.getCatalogReference(), PDFObject::createDictionary(std::move(catalog)));
        return read(write(builder.build()));
    };

    // Returns the item of the outline as it is written in the document
    auto getOutlineItem = [](const PDFDocument& document, const QByteArray& title) -> PDFDictionaryBuilder
    {
        for (const PDFObjectStorage::Entry& entry : document.getStorage().getObjects())
        {
            const PDFDictionary* dictionary = entry.object.isDictionary() ? entry.object.getDictionary() : nullptr;
            if (dictionary && dictionary->hasKey("Parent") && document.getObject(dictionary->get("Title")).isString() && document.getObject(dictionary->get("Title")).getString() == title)
            {
                return PDFDictionaryBuilder(*dictionary);
            }
        }
        return PDFDictionaryBuilder();
    };

    auto checkActions = [&](const PDFDocument& document)
    {
        for (const auto& [title, key, value] : { std::make_tuple("Web", "URI", "https://example.com/"), std::make_tuple("File", "F", "other.pdf"), std::make_tuple("Script", "JS", "app.beep(0);") })
        {
            const PDFDictionaryBuilder item = getOutlineItem(document, title);
            const PDFDictionary* action = document.getDictionaryFromObject(item.getDictionary()->get("A"));
            QVERIFY2(action, title);
            QCOMPARE(document.getObject(action->get(key)).getString(), QByteArray(value));
        }
    };

    RichDocument description;
    description.pageCount = 3;
    description.namedDestinations = { { "destination0", 0 }, { "destination1", 1 } };
    const PDFDocument document = createDocumentWithOutline(description);

    // A page is removed
    PDFDocument deleted = document;
    QVERIFY(PDFPageOrganizer::deletePages(&deleted, { 2 }));
    deleted = read(write(deleted));
    QCOMPARE(getTopLevelOutlineTitles(deleted), QStringList({ "Web", "File", "Script", "String", "Name" }));
    checkActions(deleted);
    QVERIFY(getOutlineItem(deleted, "String").getDictionary()->get("Dest").isString());
    QVERIFY(getOutlineItem(deleted, "Name").getDictionary()->get("Dest").isName());

    // The document is inserted into another document
    PDFDocument target = createDocument(2, 700);
    QVERIFY(PDFPageOrganizer::insertDocument(&target, &document, 1));
    target = read(write(target));
    QCOMPARE(getTopLevelOutlineTitles(target), QStringList({ "Web", "File", "Script", "String", "Name" }));
    checkActions(target);
}

void PageOrganizerTest::extractedDocumentHasOnlyItsFields()
{
    RichDocument description;
    description.pageCount = 4;
    description.title = "Plan set";
    description.fields = { { "field0", 0 }, { "field1", 1 }, { "field2", 2 }, { "field3", 3 } };
    description.namedDestinations = { { "destination0", 0 }, { "destination3", 3 } };

    const PDFDocument document = createRichDocument(description);

    PDFDocument extracted;
    QVERIFY(PDFPageOrganizer::extractPages(&document, { 3, 1 }, &extracted));

    const PDFDocument reread = read(write(extracted));
    QCOMPARE(getPageWidths(reread), std::vector<int>({ 130, 110 }));
    QCOMPARE(getPageObjectCount(reread), 2);
    QCOMPARE(getFieldNames(reread), QStringList({ "field1", "field3" }));
    QCOMPARE(getNamedDestinationPageWidths(reread), (std::map<QByteArray, int>{ { "destination3", 130 } }));

    // The source document is not changed
    QCOMPARE(getFieldNames(document).size(), qsizetype(4));
    QCOMPARE(getPageObjectCount(document), 4);
}

void PageOrganizerTest::pageLabelsFollowPages()
{
    RichDocument description;
    description.pageCount = 4;
    description.pageLabels = { { "C-", 0 }, { "E-", 2 } };

    const PDFDocument document = createRichDocument(description);
    QCOMPARE(getPageLabels(document), QStringList({ "C-1", "C-2", "E-1", "E-2" }));

    PDFDocument moved = document;
    QVERIFY(PDFPageOrganizer::movePages(&moved, { 0 }, 4));
    QCOMPARE(getPageLabels(moved), QStringList({ "C-2", "E-1", "E-2", "C-1" }));
    QCOMPARE(getPageLabels(read(write(moved))), QStringList({ "C-2", "E-1", "E-2", "C-1" }));

    PDFDocument deleted = document;
    QVERIFY(PDFPageOrganizer::deletePages(&deleted, { 1, 2 }));
    QCOMPARE(getPageLabels(deleted), QStringList({ "C-1", "E-2" }));

    // Inserted pages keep their labels, pages without labels are numbered by their position
    RichDocument insertedDescription;
    insertedDescription.pageCount = 2;
    insertedDescription.firstWidth = 500;
    insertedDescription.pageLabels = { { "L-", 0 } };

    PDFDocument inserted = document;
    const PDFDocument insertedDocument = createRichDocument(insertedDescription);
    QVERIFY(PDFPageOrganizer::insertDocument(&inserted, &insertedDocument, 1));
    QCOMPARE(getPageLabels(inserted), QStringList({ "C-1", "L-1", "L-2", "C-2", "E-1", "E-2" }));

    PDFDocument insertedPlain = document;
    const PDFDocument plainDocument = createDocument(1, 700);
    QVERIFY(PDFPageOrganizer::insertDocument(&insertedPlain, &plainDocument, 2));
    QCOMPARE(getPageLabels(insertedPlain), QStringList({ "C-1", "C-2", "3", "E-1", "E-2" }));

    PDFDocument blank = document;
    QVERIFY(PDFPageOrganizer::insertBlankPages(&blank, 0, 1));
    QCOMPARE(getPageLabels(blank), QStringList({ "1", "C-1", "C-2", "E-1", "E-2" }));

    // Document without page labels gets none
    PDFDocument plain = createDocument(3);
    QVERIFY(PDFPageOrganizer::movePages(&plain, { 0 }, 3));
    const PDFDictionary* catalogDictionary = plain.getDictionaryFromObject(plain.getTrailerDictionary()->get("Root"));
    QVERIFY(!catalogDictionary->hasKey("PageLabels"));
}

void PageOrganizerTest::realDocument()
{
    // Organizes the pages of a real document, the test is run only, when PDF4QT_PAGE_ORGANIZER_TEST_FILE is set
    const QString fileName = qEnvironmentVariable("PDF4QT_PAGE_ORGANIZER_TEST_FILE");
    if (fileName.isEmpty())
    {
        QSKIP("PDF4QT_PAGE_ORGANIZER_TEST_FILE is not set.");
    }

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    const PDFDocument document = reader.readFromFile(fileName);
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));

    const PDFInteger pageCount = PDFInteger(document.getCatalog()->getPageCount());
    const std::vector<int> pageWidths = getPageWidths(document);
    const QStringList fieldNames = getFieldNames(document);
    const size_t namedDestinationCount = document.getCatalog()->getNamedDestinations().size();
    QElapsedTimer timer;

    // Insertion of the document into itself, all pages twice
    PDFDocument inserted = document;
    timer.start();
    QVERIFY(PDFPageOrganizer::insertDocument(&inserted, &document, pageCount / 2));
    qInfo() << "insert:" << timer.elapsed() << "ms, pages:" << pageCount;
    QCOMPARE(PDFInteger(inserted.getCatalog()->getPageCount()), 2 * pageCount);
    QCOMPARE(inserted.getInfo()->title, document.getInfo()->title);
    QVERIFY(getFieldNames(inserted).size() >= fieldNames.size());
    QVERIFY(inserted.getCatalog()->getNamedDestinations().size() >= namedDestinationCount);

    PDFDocument reread = read(write(inserted));
    QCOMPARE(PDFInteger(reread.getCatalog()->getPageCount()), 2 * pageCount);
    QCOMPARE(getPageObjectCount(reread), int(2 * pageCount));

    // The first page is moved to the end
    PDFDocument moved = document;
    timer.start();
    QVERIFY(PDFPageOrganizer::movePages(&moved, { 0 }, pageCount));
    qInfo() << "move:" << timer.elapsed() << "ms";
    std::vector<int> movedPageWidths = pageWidths;
    std::rotate(movedPageWidths.begin(), movedPageWidths.begin() + 1, movedPageWidths.end());
    QCOMPARE(getPageWidths(moved), movedPageWidths);
    QCOMPARE(getFieldNames(moved), fieldNames);
    QCOMPARE(moved.getCatalog()->getNamedDestinations().size(), namedDestinationCount);
    QCOMPARE(getPageObjectCount(read(write(moved))), int(pageCount));

    // The first page is deleted
    if (pageCount > 1)
    {
        PDFDocument deleted = document;
        timer.start();
        QVERIFY(PDFPageOrganizer::deletePages(&deleted, { 0 }));
        qInfo() << "delete:" << timer.elapsed() << "ms";
        QCOMPARE(PDFInteger(deleted.getCatalog()->getPageCount()), pageCount - 1);

        const QByteArray data = write(deleted);
        reread = read(data);
        QCOMPARE(PDFInteger(reread.getCatalog()->getPageCount()), pageCount - 1);
        QCOMPARE(getPageObjectCount(reread), int(pageCount - 1));
        qInfo() << "size of the file without the first page:" << data.size() << "bytes, original" << QFileInfo(fileName).size() << "bytes";
    }
}

void PageOrganizerTest::insertBlankPages()
{
    PDFDocument document = createDocument(2);
    QVERIFY(PDFPageOrganizer::rotatePages(&document, { 1 }, true));

    QVERIFY(PDFPageOrganizer::insertBlankPages(&document, 1, 2));
    QCOMPARE(getPageWidths(document), std::vector<int>({ 100, 110, 110, 110 }));

    // Blank pages take the size and the rotation of the page, before which they are inserted
    QCOMPARE(document.getCatalog()->getPage(1)->getPageRotation(), PageRotation::Rotate90);
    QCOMPARE(qRound(document.getCatalog()->getPage(1)->getMediaBox().height()), 500);

    // At the end, the last page is used
    QVERIFY(PDFPageOrganizer::insertBlankPages(&document, 4, 1));
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(5));
    QCOMPARE(getPageWidths(document).back(), 110);

    const PDFDocument beforeInsert = document;
    QVERIFY(PDFPageOrganizer::insertBlankPages(&document, 0, 0));
    QVERIFY(document == beforeInsert);
}

void PageOrganizerTest::extractPages()
{
    const PDFDocument document = createDocument(5);

    PDFDocument extracted;
    QVERIFY(PDFPageOrganizer::extractPages(&document, { 3, 0, 3, 9 }, &extracted));
    QCOMPARE(getPageWidths(extracted), std::vector<int>({ 130, 100 }));
    QCOMPARE(getPageWidths(document), std::vector<int>({ 100, 110, 120, 130, 140 }));

    PDFDocument empty;
    QVERIFY(!PDFPageOrganizer::extractPages(&document, { }, &empty));
    QVERIFY(!PDFPageOrganizer::extractPages(&document, { 0 }, nullptr));
}

void PageOrganizerTest::splitPages()
{
    using Parts = std::vector<std::vector<PDFInteger>>;
    QCOMPARE(PDFPageOrganizer::splitPages(5, 2), Parts({ { 0, 1 }, { 2, 3 }, { 4 } }));
    QCOMPARE(PDFPageOrganizer::splitPages(3, 1), Parts({ { 0 }, { 1 }, { 2 } }));
    QCOMPARE(PDFPageOrganizer::splitPages(3, 10), Parts({ { 0, 1, 2 } }));
    QCOMPARE(PDFPageOrganizer::splitPages(0, 1), Parts());
    QCOMPARE(PDFPageOrganizer::splitPages(3, 0), Parts());
}

void PageOrganizerTest::uniteAndSeparateByPdfTool()
{
    const QDir toolDirectory(QCoreApplication::applicationDirPath());
    QString pdfTool;
    for (const QString& name : { QStringLiteral("PdfTool"), QStringLiteral("PdfTool.exe") })
    {
        if (toolDirectory.exists(name))
        {
            pdfTool = toolDirectory.absoluteFilePath(name);
        }
    }
    if (pdfTool.isEmpty())
    {
        QSKIP("PdfTool is not built next to the test");
    }

    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    auto writeFile = [&directory](const QString& name, const PDFDocument& document)
    {
        const QString fileName = directory.filePath(name);
        PDFDocumentWriter writer(nullptr);
        return writer.write(fileName, &document, false) ? fileName : QString();
    };
    auto readFile = [](const QString& fileName)
    {
        PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
        return reader.readFromFile(fileName);
    };
    auto run = [&pdfTool](const QStringList& arguments)
    {
        QProcess process;
        process.start(pdfTool, arguments);
        return process.waitForFinished(120000) ? process.exitCode() : -1;
    };

    const QString firstFile = writeFile("first.pdf", createRichDocument({ 2, 100, "First", { { "first", 0 } }, { { "a", 1 } }, { { "A-", 0 } } }));
    const QString secondFile = writeFile("second.pdf", createRichDocument({ 3, 500, "Second", { { "second", 2 }, { "other", 0 } }, { { "b", 2 }, { "c", 0 } }, { { "B-", 0 } } }));
    QVERIFY(!firstFile.isEmpty() && !secondFile.isEmpty());

    // The united document has the pages, fields, destinations and page labels of both documents
    const QString unitedFile = directory.filePath("united.pdf");
    QCOMPARE(run({ "unite", firstFile, secondFile, unitedFile }), 0);
    const PDFDocument united = readFile(unitedFile);
    QCOMPARE(getPageWidths(united), std::vector<int>({ 100, 110, 500, 510, 520 }));
    QStringList fieldNames = getFieldNames(united);
    fieldNames.sort();
    QCOMPARE(fieldNames, QStringList({ "first", "other", "second" }));
    QCOMPARE(getNamedDestinationPageWidths(united), (std::map<QByteArray, int>{ { "a", 110 }, { "b", 520 }, { "c", 500 } }));
    QCOMPARE(getPageLabels(united).at(2), getPageLabels(readFile(secondFile)).at(0));

    // Nothing of the other pages stays in the files of the pages
    QCOMPARE(run({ "separate", secondFile, directory.filePath("page-%.pdf") }), 0);
    for (int i = 0; i < 3; ++i)
    {
        const PDFDocument page = readFile(directory.filePath(QString("page-%1.pdf").arg(i + 1)));
        QCOMPARE(getPageWidths(page), std::vector<int>({ 500 + 10 * i }));
        QCOMPARE(getPageObjectCount(page), 1);
        QCOMPARE(getFieldNames(page), i == 0 ? QStringList("other") : (i == 2 ? QStringList("second") : QStringList()));
    }
}

void PageOrganizerTest::annotationsFollowMovedPages()
{
    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 100, 500));
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 110, 500));
    builder.createAnnotationSquare(page, QRectF(10, 10, 50, 50), 1.0, QColor(), Qt::red, "Author", QString(), "Note");
    PDFDocument document = builder.build();

    QVERIFY(PDFPageOrganizer::movePages(&document, { 1 }, 0));
    QCOMPARE(getPageWidths(document), std::vector<int>({ 110, 100 }));
    QCOMPARE(document.getCatalog()->getPage(0)->getAnnotations().size(), size_t(1));
    QCOMPARE(document.getCatalog()->getPage(1)->getAnnotations().size(), size_t(0));

    PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), document.getCatalog()->getPage(0)->getAnnotations().front());
    QVERIFY(annotation);
    QCOMPARE(annotation->getType(), AnnotationType::Square);
    QCOMPARE(annotation->getContents(), QString("Note"));
}

void PageOrganizerTest::organizedDocumentRoundTrip()
{
    PDFDocument document = createDocument(4);
    const PDFDocument inserted = createDocument(1, 700);

    QVERIFY(PDFPageOrganizer::movePages(&document, { 3 }, 0));
    QVERIFY(PDFPageOrganizer::insertDocument(&document, &inserted, 2));
    QVERIFY(PDFPageOrganizer::deletePages(&document, { 4 }));
    QVERIFY(PDFPageOrganizer::rotatePages(&document, { 0 }, true));

    const PDFDocument reread = read(write(document));
    QCOMPARE(getPageWidths(reread), std::vector<int>({ 130, 100, 700, 110 }));
    QCOMPARE(reread.getCatalog()->getPage(0)->getPageRotation(), PageRotation::Rotate90);
}

void PageOrganizerTest::organizedDocumentKeepsObjectNumbers()
{
    RichDocument description;
    description.pageCount = 4;
    description.title = "Plan set";
    description.fields = { { "field0", 0 }, { "field1", 1 }, { "field2", 2 }, { "field3", 3 } };
    const PDFDocument original = createRichDocument(description);
    const std::vector<PDFObjectReference> originalPages = PDFDocumentBuilder(&original).getPages();

    auto getFieldReferences = [](const PDFDocument& document)
    {
        std::map<QString, PDFObjectReference> references;
        const PDFForm form = PDFForm::parse(&document, document.getCatalog()->getFormObject());
        for (const PDFFormFieldPointer& field : form.getFormFields())
        {
            references[field->getName(PDFFormField::NameType::FullyQualified)] = field->getSelfReference();
        }
        return references;
    };
    const std::map<QString, PDFObjectReference> originalFields = getFieldReferences(original);
    QCOMPARE(originalFields.size(), size_t(4));

    // Objects of the original document, which are not changed by the page organizing,
    // stay at their object numbers with the same content (no renumbering, no merging)
    auto checkKeptObjects = [&](const PDFDocument& document, const std::vector<size_t>& keptPages)
    {
        const std::vector<PDFObjectReference> pages = PDFDocumentBuilder(&document).getPages();
        QCOMPARE(pages.size(), keptPages.size());
        for (size_t i = 0; i < pages.size(); ++i)
        {
            QVERIFY(pages[i] == originalPages.at(keptPages[i]));
        }

        const std::map<QString, PDFObjectReference> fields = getFieldReferences(document);
        for (const auto& field : fields)
        {
            QVERIFY(originalFields.count(field.first));
            QVERIFY(field.second == originalFields.at(field.first));
            QVERIFY(document.getObjectByReference(field.second) == original.getObjectByReference(field.second));
        }

        QVERIFY(document.getTrailerDictionary()->get("Info") == original.getTrailerDictionary()->get("Info"));
        QVERIFY(document.getStorage().getObjects().size() >= original.getStorage().getObjects().size());
    };

    PDFDocument document = original;
    QVERIFY(PDFPageOrganizer::movePages(&document, { 0 }, 3));
    checkKeptObjects(document, { 1, 2, 0, 3 });

    QVERIFY(PDFPageOrganizer::deletePages(&document, { 1 }));
    checkKeptObjects(document, { 1, 0, 3 });
    QCOMPARE(getFieldNames(document), QStringList({ "field0", "field1", "field3" }));
    QVERIFY(original.getObjectByReference(originalPages[2]).isDictionary());
    QVERIFY(document.getObjectByReference(originalPages[2]).isNull());

    // Inserted pages get new object numbers after the objects of the organized document
    const PDFDocument inserted = createDocument(2, 500);
    QVERIFY(PDFPageOrganizer::insertDocument(&document, &inserted, 1));
    QCOMPARE(getPageWidths(document), std::vector<int>({ 110, 500, 510, 100, 130 }));
    const std::vector<PDFObjectReference> pages = PDFDocumentBuilder(&document).getPages();
    QVERIFY(pages[0] == originalPages[1]);
    QVERIFY(pages[3] == originalPages[0]);
    QVERIFY(pages[4] == originalPages[3]);
    QVERIFY(size_t(pages[1].objectNumber) >= original.getStorage().getObjects().size());
    QVERIFY(size_t(pages[2].objectNumber) >= original.getStorage().getObjects().size());

    // The organized document is still a valid file
    const PDFDocument reread = read(write(document));
    QCOMPARE(getPageWidths(reread), std::vector<int>({ 110, 500, 510, 100, 130 }));
    QCOMPARE(getFieldNames(reread), QStringList({ "field0", "field1", "field3" }));
    QCOMPARE(getPageObjectCount(reread), 5);

    // Extracted pages are a new compact file, the object numbers are not kept
    PDFDocument extracted;
    QVERIFY(PDFPageOrganizer::extractPages(&original, { 3 }, &extracted));
    QCOMPARE(getPageWidths(extracted), std::vector<int>({ 130 }));
    QVERIFY(extracted.getStorage().getObjects().size() < original.getStorage().getObjects().size());
}

void PageOrganizerTest::cloudyPathSurroundsPolygon()
{
    const QRectF rectangle(100, 100, 200, 100);
    const PDFReal radius = PDFAnnotationBorderEffect::getCloudyArcRadius(1.0);
    QVERIFY(radius > 0.0);
    QVERIFY(PDFAnnotationBorderEffect::getCloudyArcRadius(0.0) < radius);
    QVERIFY(PDFAnnotationBorderEffect::getCloudyArcRadius(2.0) > radius);
    QCOMPARE(PDFAnnotationBorderEffect::getCloudyArcRadius(5.0), PDFAnnotationBorderEffect::getCloudyArcRadius(2.0));
    QCOMPARE(PDFAnnotationBorderEffect::getCloudyBorderMargin(1.0, 2.0), radius + 1.0);

    // Arcs bulge outward regardless of the orientation of the polygon
    QPolygonF clockwise = QPolygonF(rectangle);
    QPolygonF counterClockwise;
    for (auto it = clockwise.crbegin(); it != clockwise.crend(); ++it)
    {
        counterClockwise << *it;
    }

    for (const QPolygonF& polygon : { clockwise, counterClockwise })
    {
        const QPainterPath path = PDFAnnotationBorderEffect::createCloudyPath(polygon, 1.0);
        const QRectF bounds = path.boundingRect();

        QVERIFY(bounds.contains(rectangle));
        QVERIFY(bounds.left() < rectangle.left() - 0.5 * radius);
        QVERIFY(bounds.top() < rectangle.top() - 0.5 * radius);
        QVERIFY(bounds.right() > rectangle.right() + 0.5 * radius);
        QVERIFY(bounds.bottom() > rectangle.bottom() + 0.5 * radius);
        QVERIFY(rectangle.adjusted(-radius - 0.01, -radius - 0.01, radius + 0.01, radius + 0.01).contains(bounds));

        // Center of the polygon lies inside of the cloud
        QVERIFY(path.contains(rectangle.center()));

        // Each edge is divided into several arcs (two cubic curves per arc)
        QVERIFY(path.elementCount() > 2 * 3 * 8);
    }

    // Degenerated polygon gives a plain path
    const QPainterPath linePath = PDFAnnotationBorderEffect::createCloudyPath(QPolygonF({ QPointF(0, 0), QPointF(10, 10) }), 1.0);
    QCOMPARE(linePath.elementCount(), 2);
}

void PageOrganizerTest::cloudyPolygonAnnotation()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 600, 600));

    QPolygonF polygon;
    polygon << QPointF(100, 100) << QPointF(300, 100) << QPointF(300, 250) << QPointF(100, 250) << QPointF(100, 100);
    const PDFObjectReference annotationReference = builder.createAnnotationPolygon(page, polygon, 1.0, QColor(), Qt::red, "Author", QString(), QString());
    builder.setAnnotationCloudyBorder(annotationReference, 1.0);
    builder.updateAnnotationAppearanceStreams(annotationReference);

    const PDFDocument document = read(write(builder.build()));
    PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), document.getCatalog()->getPage(0)->getAnnotations().front());
    const PDFPolygonalGeometryAnnotation* polygonAnnotation = dynamic_cast<const PDFPolygonalGeometryAnnotation*>(annotation.data());
    QVERIFY(polygonAnnotation);
    QVERIFY(polygonAnnotation->getBorderEffect().isCloudy());
    QCOMPARE(polygonAnnotation->getBorderEffect().getIntensity(), 1.0);
    QCOMPARE(polygonAnnotation->getIntent(), PDFPolygonalGeometryAnnotation::Intent::Cloud);

    // The annotation rectangle contains the arcs, the appearance stream is generated
    const PDFReal margin = PDFAnnotationBorderEffect::getCloudyBorderMargin(1.0, 1.0);
    const QRectF rectangle = annotation->getRectangle();
    QVERIFY(rectangle.contains(QRectF(100 - margin + 0.1, 100 - margin + 0.1, 200 + 2 * margin - 0.2, 150 + 2 * margin - 0.2)));
    QVERIFY(!annotation->getAppearanceStreams().getAppearanceKeys().empty());

    const PDFDictionary* dictionary = document.getDictionaryFromObject(document.getObjectByReference(annotationReference));
    QVERIFY(dictionary);
    const PDFDictionary* borderEffect = document.getDictionaryFromObject(dictionary->get("BE"));
    QVERIFY(borderEffect);
    QCOMPARE(borderEffect->get("S").getString(), QByteArray("C"));
}

void PageOrganizerTest::cloudySquareAnnotation()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 600, 600));

    const QRectF cloudRectangle(100, 100, 200, 150);
    const PDFObjectReference annotationReference = builder.createAnnotationSquare(page, cloudRectangle, 2.0, QColor(), Qt::red, "Author", QString(), QString());
    builder.setAnnotationCloudyBorder(annotationReference, 2.0);
    builder.updateAnnotationAppearanceStreams(annotationReference);

    const PDFDocument document = builder.build();
    PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), annotationReference);
    const PDFSimpleGeometryAnnotation* squareAnnotation = dynamic_cast<const PDFSimpleGeometryAnnotation*>(annotation.data());
    QVERIFY(squareAnnotation);
    QVERIFY(squareAnnotation->getBorderEffect().isCloudy());

    // Rectangle differences keep the original rectangle as the geometry of the cloud,
    // the annotation rectangle is enlarged by the margin of the cloud
    const PDFReal margin = PDFAnnotationBorderEffect::getCloudyBorderMargin(2.0, 2.0);
    const QRectF geometry = squareAnnotation->getGeometryRectangle();
    QVERIFY(qAbs(geometry.left() - cloudRectangle.left()) < 0.01);
    QVERIFY(qAbs(geometry.width() - cloudRectangle.width()) < 0.01);
    QVERIFY(qAbs(annotation->getRectangle().width() - (cloudRectangle.width() + 2 * margin)) < 0.01);
    QVERIFY(!annotation->getAppearanceStreams().getAppearanceKeys().empty());
}

QTEST_MAIN(PageOrganizerTest)

#include "tst_pageorganizertest.moc"
