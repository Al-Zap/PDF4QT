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

#include "pdfsheetnames.h"
#include "pdfsheetlinks.h"
#include "pdfredact.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentwriter.h"
#include "pdfdocumentreader.h"
#include "pdfaction.h"
#include "pdffont.h"
#include "pdfcms.h"
#include "pdfconstants.h"
#include "pdfoptionalcontent.h"
#include "pdfocrpagepreparer.h"
#include "pdfmarkupslist.h"

#include <QtTest>
#include <QBuffer>

using namespace pdf;

/// Names of the sheets read from the title blocks and the page labels (PDFSheetNames)
class SheetNamesTest : public QObject
{
    Q_OBJECT

private slots:
    void titleWordsAndExcludedLines();
    void pageLabels();
    void titleBelowLabel();
    void largestTitleAndJoinedLines();
    void verticalTitleStrip();
    void rotatedPage();
    void namesFromPageLabels();
    void writtenLabelsAndBookmarks();
    void bookmarksInFrontOfExistingOnes();
    void defaultBookmarkMode();
    void numbersDeducedFromReferences();
    void numbersFromMatchlines();
    void distinctTitlesFromHeadings();
    void realDocument();

private:
    using Entries = std::vector<std::pair<QByteArray, PDFObject>>;

    static PDFObject createDictionary(Entries entries);
    static PDFObjectReference addPage(PDFDocumentBuilder* builder, QRectF mediaBox, QByteArray content);
    static void setPageLabels(PDFDocumentBuilder* builder, const QStringList& prefixes);
    static PDFTextLayoutStorage getTextLayouts(const PDFDocument& document);
    static PDFDocument writeAndRead(const PDFDocument& document);
    static PDFDocument applyNames(const PDFDocument& document, const PDFSheetNames::SheetNames& names, const PDFSheetNames::Settings& settings);
    static QStringList getPageLabels(const PDFDocument& document);
    static QStringList getBookmarks(const PDFDocument& document);
    static PDFSheetNames::SheetName name(QString number, QString title);
};

PDFObject SheetNamesTest::createDictionary(Entries entries)
{
    PDFDictionaryBuilder dictionary;
    for (auto& entry : entries)
    {
        dictionary.addEntry(PDFInplaceOrMemoryString(entry.first), std::move(entry.second));
    }
    return PDFObject::createDictionary(std::move(dictionary));
}

PDFObjectReference SheetNamesTest::addPage(PDFDocumentBuilder* builder, QRectF mediaBox, QByteArray content)
{
    PDFObjectReference font = builder->addObject(createDictionary({ { "Type", PDFObject::createName("Font") },
                                                                    { "Subtype", PDFObject::createName("Type1") },
                                                                    { "BaseFont", PDFObject::createName("Helvetica") },
                                                                    { "Encoding", PDFObject::createName("WinAnsiEncoding") } }));

    PDFDictionaryBuilder streamDictionary;
    streamDictionary.addEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(content.size()));
    PDFObjectReference contentReference = builder->addObject(PDFObject::createStream(PDFStream(std::move(streamDictionary), std::move(content))));

    PDFObjectReference page = builder->appendPage(mediaBox);
    builder->mergeTo(page, createDictionary({ { "Resources", createDictionary({ { "Font", createDictionary({ { "F1", PDFObject::createReference(font) } }) } }) },
                                              { "Contents", PDFObject::createReference(contentReference) } }));
    return page;
}

void SheetNamesTest::setPageLabels(PDFDocumentBuilder* builder, const QStringList& prefixes)
{
    PDFArrayBuilder nums;
    for (int i = 0; i < prefixes.size(); ++i)
    {
        nums.appendItem(PDFObject::createInteger(i));
        nums.appendItem(createDictionary({ { "P", PDFObject::createString(prefixes[i].toLatin1()) } }));
    }
    builder->mergeTo(builder->getCatalogReference(), createDictionary({ { "PageLabels", createDictionary({ { "Nums", PDFObject::createArray(std::move(nums)) } }) } }));
}

PDFTextLayoutStorage SheetNamesTest::getTextLayouts(const PDFDocument& document)
{
    PDFCMSGeneric cms;
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    PDFModifiedDocument modifiedDocument(const_cast<PDFDocument*>(&document), &activity);
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);
    fontCache.setCacheShrinkEnabled(nullptr, false);
    return PDFRedactSearch::createTextLayouts(&document, &fontCache, &iccProfileCache, &cms, &activity, PDFMeshQualitySettings());
}

PDFDocument SheetNamesTest::writeAndRead(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    PDFDocumentWriter writer(nullptr);
    writer.write(&buffer, &document);
    buffer.close();

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    PDFDocument result = reader.readFromBuffer(buffer.data());
    if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
    {
        qWarning() << "Document was not read back";
    }
    return result;
}

PDFDocument SheetNamesTest::applyNames(const PDFDocument& document, const PDFSheetNames::SheetNames& names, const PDFSheetNames::Settings& settings)
{
    PDFDocumentModifier modifier(&document);
    PDFSheetNames::apply(modifier.getBuilder(), &document, names, settings);
    modifier.markReset();
    if (!modifier.finalize())
    {
        return document;
    }
    return writeAndRead(*modifier.getDocument());
}

QStringList SheetNamesTest::getPageLabels(const PDFDocument& document)
{
    QStringList labels;
    for (size_t i = 0; i < document.getCatalog()->getPageCount(); ++i)
    {
        labels << PDFOCRPagePreparer::getPageLabel(&document, PDFInteger(i));
    }
    return labels;
}

QStringList SheetNamesTest::getBookmarks(const PDFDocument& document)
{
    QStringList titles;
    if (const PDFOutlineItem* root = document.getCatalog()->getOutlineRootPtr().get())
    {
        for (size_t i = 0; i < root->getChildCount(); ++i)
        {
            titles << root->getChild(i)->getTitle();
        }
    }
    return titles;
}

PDFSheetNames::SheetName SheetNamesTest::name(QString number, QString title)
{
    PDFSheetNames::SheetName result;
    result.number = std::move(number);
    result.title = std::move(title);
    return result;
}

void SheetNamesTest::titleWordsAndExcludedLines()
{
    for (const char* text : { "SITE LIGHTING PLAN", "Photometric Plan", "LIGHTING DETAILS", "Luminaire Schedule", "COVER SHEET", "ELECTRICAL SITE PLAN" })
    {
        QVERIFY2(PDFSheetNames::hasTitleWord(text), text);
    }
    for (const char* text : { "Devon Park", "Rohers Quarry", "Civil Engineering | Land Planning", "Triple Crown Corporation" })
    {
        QVERIFY2(!PDFSheetNames::hasTitleWord(text), text);
    }
}

void SheetNamesTest::pageLabels()
{
    QString number;
    QString title;

    PDFSheetNames::parsePageLabel("[1] Light LT-1", number, title);
    QCOMPARE(number, QString("LT-1"));
    QCOMPARE(title, QString("Light"));

    PDFSheetNames::parsePageLabel("[1] 5 DEMOLITION PLAN 2", number, title);
    QCOMPARE(number, QString("5"));
    QCOMPARE(title, QString("DEMOLITION PLAN 2"));

    PDFSheetNames::parsePageLabel("E-101 - Site Lighting Plan", number, title);
    QCOMPARE(number, QString("E-101"));
    QCOMPARE(title, QString("Site Lighting Plan"));

    PDFSheetNames::parsePageLabel("COVER SHEET", number, title);
    QVERIFY(number.isEmpty());
    QCOMPARE(title, QString("COVER SHEET"));

    // Plain page numbers and default layout names
    for (const char* label : { "3", "", "[1] Lighting Plan-4-23-25-Layout1", "[2] Layout2", "Model", "Page 4" })
    {
        PDFSheetNames::parsePageLabel(label, number, title);
        QVERIFY2(number.isEmpty() && title.isEmpty(), label);
    }
}

void SheetNamesTest::titleBelowLabel()
{
    // Title block in the bottom right corner: the title is below its label, written on two
    // lines; the larger name of the project and the company are not the title
    PDFDocumentBuilder builder;
    addPage(&builder, QRectF(0, 0, 1224, 792), "BT /F1 20 Tf 1010 260 Td (MAPLE STREET APARTMENTS) Tj ET\n"
                                               "BT /F1 9 Tf 1010 230 Td (ACME LIGHTING DESIGN, LLC) Tj ET\n"
                                               "BT /F1 6 Tf 1010 200 Td (SHEET TITLE) Tj ET\n"
                                               "BT /F1 14 Tf 1010 182 Td (SITE LIGHTING) Tj ET\n"
                                               "BT /F1 14 Tf 1010 166 Td (PLAN) Tj ET\n"
                                               "BT /F1 6 Tf 1010 120 Td (DATE) Tj ET\n"
                                               "BT /F1 8 Tf 1010 110 Td (10/23/2026) Tj ET\n"
                                               "BT /F1 8 Tf 1010 90 Td (SCALE: 1\" = 20') Tj ET\n"
                                               "BT /F1 6 Tf 1100 70 Td (SHEET NO.) Tj ET\n"
                                               "BT /F1 28 Tf 1100 40 Td (E-101) Tj ET\n"
                                               "BT /F1 16 Tf 300 400 Td (PARKING LOT LIGHTING PLAN NOTES) Tj ET\n");
    // Label and the title on the same line
    addPage(&builder, QRectF(0, 0, 1224, 792), "BT /F1 12 Tf 1010 150 Td (TITLE: LIGHTING DETAILS) Tj ET\n"
                                               "BT /F1 28 Tf 1100 40 Td (E-501) Tj ET\n");

    const PDFDocument document = builder.build();
    const PDFSheetNames::SheetNames names = PDFSheetNames::findSheetNames(&document, getTextLayouts(document));
    QCOMPARE(names.size(), size_t(2));
    QCOMPARE(names[0].number, QString("E-101"));
    QCOMPARE(names[0].title, QString("SITE LIGHTING PLAN"));
    QCOMPARE(names[0].numberSource, PDFSheetNames::Source::TitleBlock);
    QCOMPARE(names[0].titleSource, PDFSheetNames::Source::TitleBlock);
    QCOMPARE(names[0].getName(), QString("E-101 SITE LIGHTING PLAN"));
    QCOMPARE(names[1].getName(), QString("E-501 LIGHTING DETAILS"));
}

void SheetNamesTest::largestTitleAndJoinedLines()
{
    // Title block in the right strip (as the Devon Park plan): the project name is larger,
    // but it has no word of a title; the two lines of the title are joined, the legend,
    // the notes, the address and the date are not a part of it
    PDFDocumentBuilder builder;
    addPage(&builder, QRectF(0, 0, 1224, 792), "BT /F1 18 Tf 1010 560 Td (TRAFFIC | SURVEY | PLANNING) Tj ET\n"
                                               "BT /F1 16 Tf 1010 520 Td (Devon Park) Tj ET\n"
                                               "BT /F1 10 Tf 1010 505 Td (435 Devon Park Drive) Tj ET\n"
                                               "BT /F1 14 Tf 1010 440 Td (Site Lighting) Tj ET\n"
                                               "BT /F1 14 Tf 1010 425 Td (Photometric Plan) Tj ET\n"
                                               "BT /F1 6.5 Tf 1010 390 Td (ISOLINE LEGEND) Tj ET\n"
                                               "BT /F1 8.5 Tf 1010 310 Td (1. Light levels shown in horizontal foot-candles) Tj ET\n"
                                               "BT /F1 10 Tf 1010 95 Td (10/23/2026) Tj ET\n"
                                               "BT /F1 7.5 Tf 1080 25 Td (Sheet 1 of 1) Tj ET\n"
                                               "BT /F1 28 Tf 1080 45 Td (L-1) Tj ET\n");
    // Labels of a location map and of a key map in the corner are not titles
    addPage(&builder, QRectF(0, 0, 1224, 792), "BT /F1 24 Tf 1050 200 Td (SITE) Tj ET\n"
                                               "BT /F1 16 Tf 1050 100 Td (SITE KEY MAP) Tj ET\n"
                                               "BT /F1 16 Tf 1050 60 Td (MATCHLINE - SEE SHEET C09.2) Tj ET\n");

    const PDFDocument document = builder.build();
    const PDFSheetNames::SheetNames names = PDFSheetNames::findSheetNames(&document, getTextLayouts(document));
    QCOMPARE(names[0].getName(), QString("L-1 Site Lighting Photometric Plan"));
    QCOMPARE(names[1].title, QString());
}

void SheetNamesTest::verticalTitleStrip()
{
    // Title strip along the right edge with the text rotated by 90 degrees (reading upwards):
    // the title and the larger project name are next to each other, the project name is not
    // joined; the sheet number is a plain number after the label SHEET
    PDFDocumentBuilder builder;
    addPage(&builder, QRectF(0, 0, 2592, 1728), "BT /F1 38 Tf 0 1 -1 0 2455 1300 Tm (Lighting Plan) Tj ET\n"
                                                "BT /F1 40 Tf 0 1 -1 0 2500 1300 Tm (Rohers Quarry) Tj ET\n"
                                                "BT /F1 18 Tf 0 1 -1 0 2440 500 Tm (Design/Installation) Tj ET\n"
                                                "BT /F1 15 Tf 0 1 -1 0 2490 500 Tm (717-625-0805) Tj ET\n"
                                                "BT /F1 15 Tf 0 1 -1 0 2490 1600 Tm (SHEET 1) Tj ET\n");
    addPage(&builder, QRectF(0, 0, 2592, 1728), "BT /F1 38 Tf 0 1 -1 0 2455 1300 Tm (Photometric Plan) Tj ET\n"
                                                "BT /F1 15 Tf 0 1 -1 0 2490 1600 Tm (SHEET 2) Tj ET\n");
    // A tiny fixture tag of the drawing in the corner is not the sheet number
    addPage(&builder, QRectF(0, 0, 2592, 1728), "BT /F1 38 Tf 0 1 -1 0 2455 1300 Tm (Lighting Details) Tj ET\n"
                                                "BT /F1 4.8 Tf 1700 300 Td (PIG2) Tj ET\n"
                                                "BT /F1 15 Tf 0 1 -1 0 2490 1600 Tm (SHEET 3) Tj ET\n");

    const PDFDocument document = builder.build();
    const PDFSheetNames::SheetNames names = PDFSheetNames::findSheetNames(&document, getTextLayouts(document));
    QCOMPARE(names[0].number, QString("1"));
    QCOMPARE(names[0].title, QString("Lighting Plan"));
    QCOMPARE(names[1].getName(), QString("2 Photometric Plan"));
    QCOMPARE(names[2].getName(), QString("3 Lighting Details"));
}

void SheetNamesTest::rotatedPage()
{
    // Portrait page displayed as landscape (rotated by 90 degrees clockwise): the title
    // block in the bottom right corner of the displayed sheet is the top right corner of
    // the page, a text with a title word in the bottom right corner of the page is not it
    PDFDocumentBuilder builder;
    PDFObjectReference page = addPage(&builder, QRectF(0, 0, 792, 1224), "BT /F1 14 Tf 0 1 -1 0 700 1080 Tm (LIGHTING PLAN) Tj ET\n"
                                                                          "BT /F1 24 Tf 0 1 -1 0 750 1150 Tm (E-102) Tj ET\n"
                                                                          "BT /F1 30 Tf 600 40 Td (AREA PLAN) Tj ET\n");
    builder.setPageRotation(page, PageRotation::Rotate90);

    const PDFDocument document = builder.build();
    const PDFSheetNames::SheetNames names = PDFSheetNames::findSheetNames(&document, getTextLayouts(document));
    QCOMPARE(names[0].title, QString("LIGHTING PLAN"));
}

void SheetNamesTest::namesFromPageLabels()
{
    // Sheets without text in the title block (shapes of a CAD font) are named by
    // the page labels; default layout names give nothing
    PDFDocumentBuilder builder;
    addPage(&builder, QRectF(0, 0, 1224, 792), "BT /F1 10 Tf 100 400 Td (PLAN VIEW) Tj ET\n");
    addPage(&builder, QRectF(0, 0, 1224, 792), "BT /F1 10 Tf 100 400 Td (PLAN VIEW) Tj ET\n");
    addPage(&builder, QRectF(0, 0, 1224, 792), "BT /F1 10 Tf 100 400 Td (PLAN VIEW) Tj ET\n");
    // Name of the layout is preferred to a detail title and a detail number in the title block
    addPage(&builder, QRectF(0, 0, 1224, 792), "BT /F1 18 Tf 1010 300 Td (STANDARD CONSTRUCTION DETAIL) Tj ET\n"
                                               "BT /F1 24 Tf 1100 40 Td (R-3) Tj ET\n");
    setPageLabels(&builder, { "[1] 1 COVER SHEET", "[1] Light LT-2", "[3] Lighting Plan-Layout3", "[1] 164 E&S PLAN DETAILS" });

    const PDFDocument document = builder.build();
    const PDFSheetNames::SheetNames names = PDFSheetNames::findSheetNames(&document, getTextLayouts(document));
    QCOMPARE(names[0].getName(), QString("1 COVER SHEET"));
    QCOMPARE(names[0].numberSource, PDFSheetNames::Source::PageLabel);
    QCOMPARE(names[0].titleSource, PDFSheetNames::Source::PageLabel);
    QCOMPARE(names[1].getName(), QString("LT-2 Light"));
    QCOMPARE(names[2].getName(), QString());
    QCOMPARE(names[2].numberSource, PDFSheetNames::Source::None);
    QCOMPARE(names[3].getName(), QString("164 E&S PLAN DETAILS"));
}

void SheetNamesTest::writtenLabelsAndBookmarks()
{
    PDFDocumentBuilder builder;
    for (int i = 0; i < 4; ++i)
    {
        addPage(&builder, QRectF(0, 0, 1224, 792), "BT /F1 10 Tf 100 400 Td (TEXT) Tj ET\n");
    }
    const PDFDocument document = builder.build();

    // Page without a number is numbered by its position, a page without a name has no bookmark
    const PDFSheetNames::SheetNames names = { name("E-001", "COVER SHEET"), name("E-101", "SITE LIGHTING PLAN"), name(QString(), QString()), name(QString(), "DETAILS") };
    PDFSheetNames::Settings settings;
    settings.bookmarkMode = PDFSheetNames::BookmarkMode::Replace;
    const PDFDocument named = applyNames(document, names, settings);

    QCOMPARE(getPageLabels(named), QStringList({ "E-001", "E-101", "3", "4" }));
    QCOMPARE(getBookmarks(named), QStringList({ "E-001 COVER SHEET", "E-101 SITE LIGHTING PLAN", "DETAILS" }));

    // Counts, markups list and legends see the names
    QCOMPARE(PDFMarkupsList::getSheetNames(&named), QStringList({ "E-001 COVER SHEET", "E-101 SITE LIGHTING PLAN", "Page 3", "DETAILS" }));

    // Bookmarks go to their sheets
    const PDFOutlineItem* root = named.getCatalog()->getOutlineRootPtr().get();
    const PDFActionGoTo* action = dynamic_cast<const PDFActionGoTo*>(root->getChild(1)->getAction());
    QVERIFY(action);
    QCOMPARE(named.getCatalog()->getPageIndexFromPageReference(action->getDestination().getPageReference()), size_t(1));

    // Names found again in the named document (re-run), bookmarks are not duplicated
    const PDFSheetNames::SheetNames foundAgain = PDFSheetNames::findSheetNames(&named, getTextLayouts(named));
    QCOMPARE(foundAgain[1].getName(), QString("E-101 SITE LIGHTING PLAN"));
    settings.bookmarkMode = PDFSheetNames::BookmarkMode::InFront;
    const PDFDocument namedAgain = applyNames(named, foundAgain, settings);
    QCOMPARE(getBookmarks(namedAgain), QStringList({ "E-001 COVER SHEET", "E-101 SITE LIGHTING PLAN", "DETAILS" }));

    // Only the bookmarks, the labels are kept
    PDFSheetNames::Settings bookmarksOnly;
    bookmarksOnly.setPageLabels = false;
    bookmarksOnly.bookmarkMode = PDFSheetNames::BookmarkMode::Replace;
    const PDFDocument onlyBookmarks = applyNames(document, names, bookmarksOnly);
    QCOMPARE(getPageLabels(onlyBookmarks), getPageLabels(document));
    QCOMPARE(getBookmarks(onlyBookmarks).size(), 3);
}

void SheetNamesTest::bookmarksInFrontOfExistingOnes()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page1 = addPage(&builder, QRectF(0, 0, 1224, 792), "BT /F1 10 Tf 100 400 Td (TEXT) Tj ET\n");
    addPage(&builder, QRectF(0, 0, 1224, 792), "BT /F1 10 Tf 100 400 Td (TEXT) Tj ET\n");

    PDFOutlineItem root;
    QSharedPointer<PDFOutlineItem> specifications(new PDFOutlineItem());
    specifications->setTitle("Specifications");
    specifications->setAction(PDFActionPtr(new PDFActionGoTo(PDFDestination::createFit(page1), PDFDestination())));
    root.addChild(specifications);
    builder.setOutline(&root);
    const PDFDocument document = writeAndRead(builder.build());
    QCOMPARE(PDFSheetNames::getDefaultBookmarkMode(&document), PDFSheetNames::BookmarkMode::InFront);

    const PDFSheetNames::SheetNames names = { name("E-101", "LIGHTING PLAN"), name("E-102", "DETAILS") };
    PDFSheetNames::Settings settings;
    const PDFDocument named = applyNames(document, names, settings);
    QCOMPARE(getBookmarks(named), QStringList({ "E-101 LIGHTING PLAN", "E-102 DETAILS", "Specifications" }));

    // A corrected name replaces the bookmark of the same sheet number
    const PDFSheetNames::SheetNames corrected = { name("E-101", "SITE LIGHTING PLAN"), name("E-102", "DETAILS") };
    const PDFDocument namedAgain = applyNames(named, corrected, settings);
    QCOMPARE(getBookmarks(namedAgain), QStringList({ "E-101 SITE LIGHTING PLAN", "E-102 DETAILS", "Specifications" }));

    // Keep leaves the bookmarks as they are
    settings.bookmarkMode = PDFSheetNames::BookmarkMode::Keep;
    QCOMPARE(getBookmarks(applyNames(document, names, settings)), QStringList({ "Specifications" }));
}

void SheetNamesTest::defaultBookmarkMode()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page1 = addPage(&builder, QRectF(0, 0, 1224, 792), "BT /F1 10 Tf 100 400 Td (TEXT) Tj ET\n");
    const PDFDocument withoutBookmarks = builder.build();
    QCOMPARE(PDFSheetNames::getDefaultBookmarkMode(&withoutBookmarks), PDFSheetNames::BookmarkMode::Replace);

    // Default bookmarks of AutoCAD
    PDFOutlineItem root;
    QSharedPointer<PDFOutlineItem> sheets(new PDFOutlineItem());
    sheets->setTitle("Sheets and Views");
    QSharedPointer<PDFOutlineItem> layout(new PDFOutlineItem());
    layout->setTitle("Lighting Plan-4-23-25-Layout1");
    layout->setAction(PDFActionPtr(new PDFActionGoTo(PDFDestination::createFit(page1), PDFDestination())));
    sheets->addChild(layout);
    root.addChild(sheets);
    builder.setOutline(&root);
    const PDFDocument document = writeAndRead(builder.build());
    QCOMPARE(PDFSheetNames::getDefaultBookmarkMode(&document), PDFSheetNames::BookmarkMode::Replace);

    PDFSheetNames::Settings settings;
    settings.bookmarkMode = PDFSheetNames::getDefaultBookmarkMode(&document);
    QCOMPARE(getBookmarks(applyNames(document, { name("1", "Lighting Plan") }, settings)), QStringList({ "1 Lighting Plan" }));
}

void SheetNamesTest::numbersDeducedFromReferences()
{
    // Yeatman: the sheets split by matchlines refer to their neighbours, the sheet of the
    // details refers to none. C09.3 and C09.5 refer to the same sheets, the order of the
    // pages decides between them.
    const std::vector<QStringList> yeatman = { { "C09.2" }, { "C09.1", "C09.3", "C09.5" }, { "C09.2", "C09.4" }, { "C09.3", "C09.5" }, { "C09.2", "C09.4" }, { } };
    QCOMPARE(PDFSheetLinks::deduceNumbersFromReferences(yeatman, std::vector<QString>(6)),
             std::vector<QString>({ "C09.1", "C09.2", "C09.3", "C09.4", "C09.5", QString() }));

    // Pages in another order get the numbers of their own references
    const std::vector<QStringList> shuffled = { { "C09.3", "C09.5" }, { "C09.2" }, { "C09.1", "C09.3", "C09.5" }, { "C09.2", "C09.4" } };
    QCOMPARE(PDFSheetLinks::deduceNumbersFromReferences(shuffled, std::vector<QString>(4)), std::vector<QString>({ "C09.4", "C09.1", "C09.2", "C09.5" }));

    // A known number is kept and not given to another page; the other two sheets refer to each other
    const std::vector<QStringList> known = { { "A-2" }, { "A-1", "E-1" }, { "A-2" } };
    QCOMPARE(PDFSheetLinks::deduceNumbersFromReferences(known, { QString(), QString(), "E-1" }), std::vector<QString>({ "A-1", "A-2", QString() }));

    // References, which are not mutual, give more equally good answers, so nothing is deduced
    const std::vector<QStringList> cycle = { { "S2" }, { "S3" }, { "S1" } };
    QCOMPARE(PDFSheetLinks::deduceNumbersFromReferences(cycle, std::vector<QString>(3)), std::vector<QString>(3));

    // A single page, or a page referring only to one sheet, gives nothing
    QCOMPARE(PDFSheetLinks::deduceNumbersFromReferences({ { "C1", "C2" } }, std::vector<QString>(1)), std::vector<QString>(1));
    QCOMPARE(PDFSheetLinks::deduceNumbersFromReferences({ { "C1" }, { "C1" } }, std::vector<QString>(2)), std::vector<QString>(2));
}

void SheetNamesTest::numbersFromMatchlines()
{
    // Title blocks drawn by lines (no text): the numbers of the sheets come from the
    // matchlines along the edges of the drawings (rotated pages as Yeatman, the references
    // are written vertically), the details sheet without matchlines stays without a number
    PDFDocumentBuilder builder;
    const QList<QByteArray> contents = {
        "BT /F1 14 Tf 0 1 -1 0 300 1500 Tm (MATCHLINE - SEE SHEET C09.2) Tj ET\n",
        "BT /F1 14 Tf 0 1 -1 0 300 400 Tm (MATCHLINE - SEE SHEET C09.1) Tj ET\nBT /F1 14 Tf 1000 200 Td (MATCHLINE - SEE SHEET C09.3) Tj ET\nBT /F1 14 Tf 0 1 -1 0 1800 900 Tm (MATCHLINE - SEE SHEET C09.5) Tj ET\n",
        "BT /F1 14 Tf 1000 2000 Td (MATCHLINE - SEE SHEET C09.2) Tj ET\nBT /F1 14 Tf 0 1 -1 0 1800 900 Tm (MATCHLINE - SEE SHEET C09.4) Tj ET\n",
        "BT /F1 14 Tf 0 1 -1 0 300 900 Tm (MATCHLINE - SEE SHEET C09.3) Tj ET\nBT /F1 14 Tf 1000 2000 Td (MATCHLINE - SEE SHEET C09.5) Tj ET\n",
        "BT /F1 14 Tf 1000 200 Td (MATCHLINE - See Sheet C09.2) Tj ET\nBT /F1 14 Tf 0 1 -1 0 300 900 Tm (MATCHLINE - SEE SHEET C09.4) Tj ET\nBT /F1 7 Tf 900 900 Td (Type SC 80) Tj ET\n",
        "BT /F1 10 Tf 200 200 Td (Civil Engineering | Land Planning) Tj ET\n"
    };
    for (const QByteArray& content : contents)
    {
        PDFObjectReference page = addPage(&builder, QRectF(0, 0, 2160, 3024), content);
        builder.setPageRotation(page, PageRotation::Rotate270);
    }

    const PDFDocument document = builder.build();
    const PDFTextLayoutStorage storage = getTextLayouts(document);
    const PDFSheetNames::SheetNames names = PDFSheetNames::findSheetNames(&document, storage);
    QCOMPARE(names.size(), size_t(6));
    for (int i = 0; i < 5; ++i)
    {
        QCOMPARE(names[i].number, QString("C09.%1").arg(i + 1));
        QCOMPARE(names[i].numberSource, PDFSheetNames::Source::References);
    }
    QCOMPARE(names[5].number, QString());

    // The deduced numbers are linked by the sheet links
    const PDFSheetLinks::Sheets sheets = PDFSheetLinks::findSheets(&document, storage);
    QVERIFY(sheets[1].fromReferences);
    const PDFSheetLinks::Links links = PDFSheetLinks::findLinks(&document, storage, sheets);
    QCOMPARE(links.size(), size_t(10));
    QVERIFY(std::any_of(links.cbegin(), links.cend(), [](const PDFSheetLinks::Link& link) { return link.pageIndex == 1 && link.targetPageIndex == 4; }));
}

void SheetNamesTest::distinctTitlesFromHeadings()
{
    // The title block of the company says Lighting Plan on both sheets (Rohers Quarry,
    // Lighting Plan-4-23-25): the second sheet holds the schedules and gets their headings,
    // the note common to both sheets and the sentences of the notes are not headings
    PDFDocumentBuilder builder;
    const QByteArray titleBlock = "BT /F1 38 Tf 0 1 -1 0 2455 1300 Tm (Lighting Plan) Tj ET\n"
                                  "BT /F1 40 Tf 0 1 -1 0 2500 1300 Tm (Rohers Quarry) Tj ET\n";
    addPage(&builder, QRectF(0, 0, 2592, 1728), titleBlock + "BT /F1 15 Tf 0 1 -1 0 2490 1600 Tm (SHEET 1) Tj ET\n"
                                                             "BT /F1 18 Tf 1800 100 Td (Isolines at 1 and 0.1 Footcandles) Tj ET\n"
                                                             "BT /F1 18 Tf 900 800 Td (PROP. TWO-STORY HEADQUARTERS) Tj ET\n");
    addPage(&builder, QRectF(0, 0, 2592, 1728), titleBlock + "BT /F1 15 Tf 0 1 -1 0 2490 1600 Tm (SHEET 2) Tj ET\n"
                                                             "BT /F1 18 Tf 70 440 Td (Isolines at 1 and 0.1 Footcandles) Tj ET\n"
                                                             "BT /F1 15 Tf 80 400 Td (Calculation Summary) Tj ET\n"
                                                             "BT /F1 15 Tf 80 250 Td (Luminaire Schedule) Tj ET\n"
                                                             "BT /F1 15 Tf 80 600 Td (House side shields shall be installed on site per the detail) Tj ET\n");
    // A third sheet with its own title is not changed
    addPage(&builder, QRectF(0, 0, 2592, 1728), "BT /F1 38 Tf 0 1 -1 0 2455 1300 Tm (Photometric Plan) Tj ET\n"
                                                "BT /F1 15 Tf 0 1 -1 0 2490 1600 Tm (SHEET 3) Tj ET\n"
                                                "BT /F1 15 Tf 80 250 Td (Luminaire Schedule) Tj ET\n");

    const PDFDocument document = builder.build();
    const PDFSheetNames::SheetNames names = PDFSheetNames::findSheetNames(&document, getTextLayouts(document));
    QCOMPARE(names[0].getName(), QString("1 Lighting Plan"));
    QCOMPARE(names[0].titleSource, PDFSheetNames::Source::TitleBlock);
    QCOMPARE(names[1].getName(), QString("2 Lighting Plan - Calculation Summary, Luminaire Schedule"));
    QCOMPARE(names[1].titleSource, PDFSheetNames::Source::Heading);
    QCOMPARE(names[2].getName(), QString("3 Photometric Plan"));

    const PDFTextLayoutStorage storage = getTextLayouts(document);
    QCOMPARE(PDFSheetNames::findHeadings(document.getCatalog()->getPage(1), storage.getTextLayout(1)), QStringList({ "Calculation Summary", "Luminaire Schedule" }));
}

void SheetNamesTest::realDocument()
{
    const QString fileName = qEnvironmentVariable("PDF4QT_SHEET_NAMES_TEST_FILE");
    if (fileName.isEmpty())
    {
        QSKIP("PDF4QT_SHEET_NAMES_TEST_FILE is not set");
    }

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    const PDFDocument document = reader.readFromFile(fileName);
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);

    QElapsedTimer timer;
    timer.start();
    const PDFTextLayoutStorage storage = getTextLayouts(document);
    const qint64 textTime = timer.restart();
    const PDFSheetNames::SheetNames names = PDFSheetNames::findSheetNames(&document, storage);
    qInfo() << "Text" << textTime << "ms, names" << timer.elapsed() << "ms";
    for (size_t i = 0; i < names.size(); ++i)
    {
        qInfo().noquote() << QString("%1: [%2] [%3]").arg(i + 1).arg(names[i].number, names[i].title);
    }
}

QTEST_MAIN(SheetNamesTest)

#include "tst_sheetnamestest.moc"
