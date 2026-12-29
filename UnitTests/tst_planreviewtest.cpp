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

#include "fixturecount.h"
#include "fixtureplanreview.h"
#include "lightingtools.h"

#include "pdfannotation.h"
#include "pdfcms.h"
#include "pdfconstants.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdffont.h"
#include "pdfoptionalcontent.h"
#include "pdfplanreview.h"
#include "pdfprogress.h"
#include "pdfredact.h"
#include "pdfsequence.h"
#include "pdfwidgettool.h"

#include <QtTest>
#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableWidget>
#include <QTimer>

#include <array>
#include <functional>

using namespace pdf;
using namespace pdfplugin;

/// Checks of the plan review (PDFPlanReview, FixturePlanReview, PlanReviewDialog
/// and the Plan Review Checks action of the Lighting tab)
class PlanReviewTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void sheetKeysAndReferences();
    void missingSheets();
    void setSheetNumbersFromNames();
    void tableColumns();
    void textTags();
    void textTagsPerSheet();
    void sequenceTags();
    void countIssues();
    void oneMarkerCountsOneTag();
    void countIssuesOfTheText();
    void clouds();
    void cloudsSavedAndReopened();
    void dialog();
    void actionOfTheLightingTab();
    void realDocument();

private:
    using Entries = std::vector<std::pair<QByteArray, PDFObject>>;

    static PDFObject createDictionary(Entries entries);
    static PDFObjectReference addPage(PDFDocumentBuilder* builder, QByteArray content);
    static PDFDocument createPlanSet();
    static PDFTextLayoutStorage getTextLayouts(const PDFDocument& document);
    static std::map<PDFInteger, FixtureTag::Tags> getPageTags(const PDFDocument& document);
    static PDFDocument modify(const PDFDocument& document, const std::function<void(PDFDocumentBuilder*)>& function);
    static FixtureType type(const QString& name);
    static PDFPlanReviewIssues ofKind(const PDFPlanReviewIssues& issues, PDFPlanReviewIssue::Kind kind);
    static QStringList texts(const PDFPlanReviewIssues& issues);
    static QByteArray write(const PDFDocument& document);
    static PDFDocument read(const QByteArray& data);

    /// Calls the function with the next modal dialog (from a timer)
    static void handleNextDialog(const std::function<void(QDialog*)>& function);

    QTemporaryDir m_settingsDirectory;
};

PDFObject PlanReviewTest::createDictionary(Entries entries)
{
    PDFDictionaryBuilder dictionary;
    for (auto& entry : entries)
    {
        dictionary.addEntry(PDFInplaceOrMemoryString(entry.first), std::move(entry.second));
    }
    return PDFObject::createDictionary(std::move(dictionary));
}

PDFObjectReference PlanReviewTest::addPage(PDFDocumentBuilder* builder, QByteArray content)
{
    PDFObjectReference font = builder->addObject(createDictionary({ { "Type", PDFObject::createName("Font") },
                                                                    { "Subtype", PDFObject::createName("Type1") },
                                                                    { "BaseFont", PDFObject::createName("Helvetica") },
                                                                    { "Encoding", PDFObject::createName("WinAnsiEncoding") } }));

    PDFDictionaryBuilder streamDictionary;
    streamDictionary.addEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(content.size()));
    PDFObjectReference contentReference = builder->addObject(PDFObject::createStream(PDFStream(std::move(streamDictionary), std::move(content))));

    PDFObjectReference page = builder->appendPage(QRectF(0, 0, 1224, 792));
    builder->mergeTo(page, createDictionary({ { "Resources", createDictionary({ { "Font", createDictionary({ { "F1", PDFObject::createReference(font) } }) } }) },
                                              { "Contents", PDFObject::createReference(contentReference) } }));
    return page;
}

PDFDocument PlanReviewTest::createPlanSet()
{
    // Two landscape sheets 1224 x 792 with the sheet number in the title block
    PDFDocumentBuilder builder;

    // 0: E-101 - references (two sheets of the set, four sheets not in the set),
    //    pole tags P1 P2 P4 P4 (P4 twice, P3 skipped), a pole schedule column (P1, P2, P3),
    //    fixture tags A1 (counted), B2 (not counted), A1 with a marker of type B2 and a note
    //    with a type in a sentence
    PDFObjectReference page1 = addPage(&builder, "BT /F1 10 Tf 100 740 Td (SEE SHEET C09.2 FOR CONTINUATION) Tj ET\n"
                                                 "BT /F1 10 Tf 100 720 Td (SEE SHEET E-102) Tj ET\n"
                                                 "BT /F1 10 Tf 100 700 Td (REFER TO SHEETS E-102 AND E-109) Tj ET\n"
                                                 "BT /F1 10 Tf 100 680 Td (DETAIL 3/E-501) Tj ET\n"
                                                 "BT /F1 10 Tf 100 660 Td (MATCHLINE - SEE E-103) Tj ET\n"
                                                 "BT /F1 10 Tf 100 640 Td (TYPE SA1 POLE, E-102.5.3) Tj ET\n"
                                                 "BT /F1 10 Tf 200 500 Td (P1) Tj ET\n"
                                                 "BT /F1 10 Tf 300 500 Td (P2) Tj ET\n"
                                                 "BT /F1 10 Tf 400 500 Td (P4) Tj ET\n"
                                                 "BT /F1 10 Tf 500 500 Td (P4) Tj ET\n"
                                                 "BT /F1 10 Tf 900 300 Td (P1) Tj ET\n"
                                                 "BT /F1 10 Tf 900 285 Td (P2) Tj ET\n"
                                                 "BT /F1 10 Tf 900 270 Td (P3) Tj ET\n"
                                                 "BT /F1 10 Tf 200 300 Td (A1) Tj ET\n"
                                                 "BT /F1 10 Tf 400 300 Td (B2) Tj ET\n"
                                                 "BT /F1 10 Tf 600 300 Td (A1) Tj ET\n"
                                                 "BT /F1 10 Tf 100 150 Td (TYPE A1 FIXTURES SHALL BE MOUNTED AT 25 FT) Tj ET\n"
                                                 "BT /F1 24 Tf 1100 40 Td (E-101) Tj ET\n");

    // 1: E-102 - a reference to E-101 and a fixture tag without any count marker
    addPage(&builder, "BT /F1 10 Tf 100 740 Td (SEE SHEET E-101) Tj ET\n"
                      "BT /F1 10 Tf 300 300 Td (A1) Tj ET\n"
                      "BT /F1 24 Tf 1100 40 Td (E-102) Tj ET\n");

    FixtureCountEditor::createMarker(&builder, page1, QPointF(195, 296), 10.0, type("A1"));
    FixtureCountEditor::createMarker(&builder, page1, QPointF(595, 296), 10.0, type("B2"));
    return builder.build();
}

PDFTextLayoutStorage PlanReviewTest::getTextLayouts(const PDFDocument& document)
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

std::map<PDFInteger, FixtureTag::Tags> PlanReviewTest::getPageTags(const PDFDocument& document)
{
    const PDFTextLayoutStorage storage = getTextLayouts(document);
    std::map<PDFInteger, FixtureTag::Tags> pageTags;
    for (size_t i = 0; i < storage.getCount(); ++i)
    {
        pageTags[PDFInteger(i)] = FixtureTag::getTags(storage.getTextLayout(PDFInteger(i)));
    }
    return pageTags;
}

PDFDocument PlanReviewTest::modify(const PDFDocument& document, const std::function<void(PDFDocumentBuilder*)>& function)
{
    PDFDocumentModifier modifier(&document);
    function(modifier.getBuilder());
    modifier.markAnnotationsChanged();
    if (!modifier.finalize())
    {
        return document;
    }
    return *modifier.getDocument();
}

FixtureType PlanReviewTest::type(const QString& name)
{
    FixtureType result;
    result.name = name;
    result.color = Qt::red;
    return result;
}

PDFPlanReviewIssues PlanReviewTest::ofKind(const PDFPlanReviewIssues& issues, PDFPlanReviewIssue::Kind kind)
{
    PDFPlanReviewIssues result;
    std::copy_if(issues.cbegin(), issues.cend(), std::back_inserter(result), [kind](const PDFPlanReviewIssue& issue) { return issue.kind == kind; });
    return result;
}

QStringList PlanReviewTest::texts(const PDFPlanReviewIssues& issues)
{
    QStringList result;
    for (const PDFPlanReviewIssue& issue : issues)
    {
        result << issue.text;
    }
    return result;
}

QByteArray PlanReviewTest::write(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QBuffer::WriteOnly);
    PDFDocumentWriter writer(nullptr);
    const PDFOperationResult result = writer.write(&buffer, &document);
    buffer.close();
    return result ? buffer.data() : QByteArray();
}

PDFDocument PlanReviewTest::read(const QByteArray& data)
{
    PDFDocumentReader reader(nullptr, nullptr, false, false);
    return reader.readFromBuffer(data);
}

void PlanReviewTest::handleNextDialog(const std::function<void(QDialog*)>& function)
{
    QTimer::singleShot(0, [function]()
    {
        QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog)
        {
            handleNextDialog(function);
            return;
        }
        function(dialog);
    });
}

void PlanReviewTest::initTestCase()
{
    QVERIFY(m_settingsDirectory.isValid());
    QCoreApplication::setOrganizationName("PDF4QT-Tests");
    QCoreApplication::setApplicationName("PlanReview");
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDirectory.path());
    QStandardPaths::setTestModeEnabled(true);
}

void PlanReviewTest::sheetKeysAndReferences()
{
    QCOMPARE(PDFPlanReview::getSheetKey("E-101"), PDFPlanReview::getSheetKey("e101"));
    QCOMPARE(PDFPlanReview::getSheetKey("C09.2"), QString("C09.2"));
    QVERIFY(PDFPlanReview::getSheetKey("C09.2") != PDFPlanReview::getSheetKey("C092"));

    const QRegularExpression expression = PDFPlanReview::getReferenceExpression();
    for (const char* text : { "SEE SHEET C09.2", "SEE E-101", "See Sheet E-101", "REFER TO SHEET E2", "SHEET E-101", "SHT. E-101",
                              "CONTINUED ON E-102", "MATCHLINE - SEE C09.2", "MATCH LINE SEE E-101", "3/E-501", "SHEETS E-101 AND E-102", "DWG NO. E-1" })
    {
        QVERIFY2(expression.match(text).hasMatch(), text);
    }

    for (const char* text : { "TYPE SA1 POLE", "E-101", "SEE NOTE 3", "1/2", "SEE TYPE A1", "SEE E-101-2", "OVERSEE A1", "SHEET 2 OF 6" })
    {
        QVERIFY2(!expression.match(text).hasMatch(), text);
    }

    // All sheets of a list
    QCOMPARE(expression.match("SEE SHEETS E-101, E-102 & E-103").captured(), QString("SEE SHEETS E-101, E-102 & E-103"));
}

void PlanReviewTest::missingSheets()
{
    const PDFDocument document = createPlanSet();
    const PDFTextLayoutStorage storage = getTextLayouts(document);
    const PDFSheetLinks::Sheets sheets = PDFSheetLinks::findSheets(&document, storage);
    const QStringList setNumbers = PDFPlanReview::getSetSheetNumbers(sheets, QStringList());
    QCOMPARE(setNumbers, QStringList({ "E-101", "E-102" }));

    const PDFPlanReviewIssues issues = PDFPlanReview::sortIssues(PDFPlanReview::findMissingSheets(storage, setNumbers));
    QCOMPARE(texts(issues), QStringList({ "C09.2", "E-109", "E-501", "E-103" }));
    for (const PDFPlanReviewIssue& issue : issues)
    {
        QCOMPARE(issue.kind, PDFPlanReviewIssue::Kind::MissingSheet);
        QCOMPARE(issue.pageIndex, 0);
        QVERIFY(issue.rectangle.isValid());
        QVERIFY(issue.rectangle.left() >= 99.0 && issue.rectangle.left() < 200.0);
        QVERIFY(issue.description.contains(issue.text));
    }

    // The reference is placed on its line of the text
    QVERIFY(issues[0].rectangle.top() > 735 && issues[0].rectangle.bottom() < 755);
    QVERIFY(issues[0].description.contains("SEE SHEET C09.2"));

    // A sheet number written another way (E101) is the same sheet
    QVERIFY(PDFPlanReview::findMissingSheets(storage, { "E101", "E102", "C09.2", "E109", "E501", "E103" }).empty());

    // Without the sheet numbers of the set all references are missing
    QCOMPARE(PDFPlanReview::findMissingSheets(storage, { }).size(), size_t(7));
}

void PlanReviewTest::setSheetNumbersFromNames()
{
    PDFSheetLinks::Sheets sheets(3);
    sheets[0].number = "E-101";
    const QStringList numbers = PDFPlanReview::getSetSheetNumbers(sheets, { "E-101 LIGHTING PLAN", "C09.1 SITE PLAN", "Page 3" });
    QCOMPARE(numbers, QStringList({ "E-101", "C09.1" }));
}

void PlanReviewTest::tableColumns()
{
    // Column of a schedule (left aligned, centered), a row of tags, a single tag
    std::vector<QRectF> rectangles = { QRectF(100, 100, 20, 10), QRectF(100, 115, 30, 10), QRectF(100, 130, 15, 10),   // left aligned
                                       QRectF(300, 100, 20, 10), QRectF(295, 120, 30, 10), QRectF(302, 140, 16, 10),   // centered
                                       QRectF(500, 100, 20, 10), QRectF(600, 100, 20, 10), QRectF(700, 100, 20, 10),   // row
                                       QRectF(100, 300, 20, 10), QRectF(100, 400, 20, 10), QRectF(100, 500, 20, 10),   // column of poles far apart
                                       QRectF(900, 100, 20, 10), QRectF(900, 115, 20, 30) };                           // other size
    const std::vector<bool> result = PDFPlanReview::findTableColumns(rectangles);
    const std::vector<bool> expected = { true, true, true, true, true, true, false, false, false, false, false, false, false, false };
    QCOMPARE(result, expected);
}

void PlanReviewTest::textTags()
{
    const PDFDocument document = createPlanSet();
    const PDFTextLayoutStorage storage = getTextLayouts(document);

    QVERIFY(PDFPlanReview::getTextTagExpression({ }).pattern().isEmpty());
    const QRegularExpression expression = PDFPlanReview::getTextTagExpression({ "P", "pole-" });
    for (const char* text : { "P1", "P-12", "POLE3", "POLE-4" })
    {
        QVERIFY2(expression.match(text).hasMatch(), text);
    }
    for (const char* text : { "SP1", "P1A", "P12345", "P-1.5", "PA1" })
    {
        QVERIFY2(!expression.match(text).hasMatch(), text);
    }

    // The pole schedule (column at x = 900) is not the plan
    const PDFPlanReviewTextTags tags = PDFPlanReview::findTextTags(storage, { "P" });
    QStringList tagTexts;
    for (const PDFPlanReviewTextTag& tag : tags)
    {
        tagTexts << tag.text;
        QCOMPARE(tag.prefix, QString("P"));
        QVERIFY(tag.rectangle.left() < 800);
    }
    QCOMPARE(tagTexts, QStringList({ "P1", "P2", "P4", "P4" }));

    const PDFPlanReviewIssues issues = PDFPlanReview::checkTextTags(tags, false, true, true);
    QCOMPARE(texts(ofKind(issues, PDFPlanReviewIssue::Kind::DuplicateTag)), QStringList({ "P4", "P4" }));
    const PDFPlanReviewIssues skipped = ofKind(issues, PDFPlanReviewIssue::Kind::SkippedTag);
    QCOMPARE(texts(skipped), QStringList({ "P3" }));
    QVERIFY(skipped.front().description.contains("P2"));
    QVERIFY(qAbs(skipped.front().rectangle.left() - 300) < 2);

    // Options
    QCOMPARE(PDFPlanReview::checkTextTags(tags, false, false, true).size(), size_t(1));
    QCOMPARE(PDFPlanReview::checkTextTags(tags, false, true, false).size(), size_t(2));
    QVERIFY(PDFPlanReview::checkTextTags(tags, false, false, false).empty());

    // More skipped numbers in a row are one issue, numbers start at 1
    PDFPlanReviewTextTags gapTags;
    for (PDFInteger number : { 3, 4, 8 })
    {
        gapTags.push_back({ 0, QString("C%1").arg(number), "C", number, QRectF(number * 10.0, 0, 10, 10) });
    }
    QCOMPARE(texts(PDFPlanReview::checkTextTags(gapTags, false, true, true)), QStringList({ "C1 to C2", "C5 to C7" }));
}

void PlanReviewTest::textTagsPerSheet()
{
    PDFPlanReviewTextTags tags;
    tags.push_back({ 0, "P1", "P", 1, QRectF(0, 0, 10, 10) });
    tags.push_back({ 0, "P2", "P", 2, QRectF(20, 0, 10, 10) });
    tags.push_back({ 1, "P1", "P", 1, QRectF(0, 0, 10, 10) });
    tags.push_back({ 1, "P3", "P", 3, QRectF(20, 0, 10, 10) });

    // Over the set: P1 twice, nothing skipped
    QCOMPARE(texts(PDFPlanReview::checkTextTags(tags, false, true, true)), QStringList({ "P1", "P1" }));

    // Each sheet again: P2 skipped on the second sheet
    const PDFPlanReviewIssues issues = PDFPlanReview::checkTextTags(tags, true, true, true);
    QCOMPARE(texts(issues), QStringList({ "P2" }));
    QCOMPARE(issues.front().pageIndex, 1);
}

void PlanReviewTest::sequenceTags()
{
    PDFSequence sequence;
    sequence.id = "poles";
    sequence.name = "Poles";
    sequence.prefix = "P";
    sequence.start = 1;

    PDFSequence circuits = sequence;
    circuits.id = "circuits";
    circuits.name = "Circuits";
    circuits.prefix = "C";
    circuits.scope = PDFSequence::Scope::Page;

    PDFDocument document = createPlanSet();
    const PDFObjectReference page1 = document.getCatalog()->getPage(0)->getPageReference();
    const PDFObjectReference page2 = document.getCatalog()->getPage(1)->getPageReference();
    document = modify(document, [&](PDFDocumentBuilder* builder)
    {
        PDFSequenceLibrary::createAnnotation(builder, page1, QPointF(100, 400), sequence, 1, "Test");
        PDFSequenceLibrary::createAnnotation(builder, page1, QPointF(150, 400), sequence, 2, "Test");
        PDFSequenceLibrary::createAnnotation(builder, page2, QPointF(200, 400), sequence, 2, "Test");
        PDFSequenceLibrary::createAnnotation(builder, page2, QPointF(250, 400), sequence, 5, "Test");

        // Circuits start again on each page: C1, C3 on the first page, C1, C2 on the second one
        PDFSequenceLibrary::createAnnotation(builder, page1, QPointF(100, 450), circuits, 1, "Test");
        PDFSequenceLibrary::createAnnotation(builder, page1, QPointF(150, 450), circuits, 3, "Test");
        PDFSequenceLibrary::createAnnotation(builder, page2, QPointF(100, 450), circuits, 1, "Test");
        PDFSequenceLibrary::createAnnotation(builder, page2, QPointF(150, 450), circuits, 2, "Test");
    });

    const PDFPlanReviewIssues issues = PDFPlanReview::checkSequenceTags(&document, { sequence, circuits }, true, true);
    const PDFPlanReviewIssues duplicates = ofKind(issues, PDFPlanReviewIssue::Kind::DuplicateTag);
    QCOMPARE(texts(duplicates), QStringList({ "P2", "P2" }));
    QCOMPARE(duplicates[0].pageIndex, 0);
    QCOMPARE(duplicates[1].pageIndex, 1);
    QVERIFY(duplicates[0].annotation.isValid());
    QVERIFY(duplicates[0].description.contains("2 times"));
    QCOMPARE(texts(ofKind(issues, PDFPlanReviewIssue::Kind::SkippedTag)), QStringList({ "P3 to P4", "C2" }));

    // A sequence of another user: the prefix of its tags, the whole document
    const PDFPlanReviewIssues foreignIssues = PDFPlanReview::checkSequenceTags(&document, { }, true, true);
    QCOMPARE(texts(ofKind(foreignIssues, PDFPlanReviewIssue::Kind::SkippedTag)), QStringList({ "P3 to P4" }));
    QCOMPARE(texts(ofKind(foreignIssues, PDFPlanReviewIssue::Kind::DuplicateTag)), QStringList({ "P2", "P2", "C1", "C1" }));

    QVERIFY(PDFPlanReview::checkSequenceTags(&document, { sequence, circuits }, false, false).empty());
    QVERIFY(PDFPlanReview::checkSequenceTags(nullptr, { }, true, true).empty());
}

void PlanReviewTest::countIssues()
{
    // Tags given directly
    FixtureCountData data;
    {
        PDFDocument document = createPlanSet();
        data = FixtureCountData::scan(&document);
    }
    QCOMPARE(data.getMarkers().size(), size_t(2));

    std::map<PDFInteger, FixtureTag::Tags> pageTags;
    pageTags[0] = { { "A1", QPointF(207, 303), 10.0 }, { "B2", QPointF(407, 303), 10.0 }, { "A1", QPointF(607, 303), 10.0 } };
    pageTags[1] = { { "A1", QPointF(307, 303), 10.0 } };

    const PDFPlanReviewIssues issues = PDFPlanReview::sortIssues(FixturePlanReview::findCountIssues(data, { "A1", "B2" }, pageTags));
    QCOMPARE(issues.size(), size_t(3));
    QCOMPARE(issues[0].kind, PDFPlanReviewIssue::Kind::UncountedTag);
    QCOMPARE(issues[0].text, QString("B2"));
    QCOMPARE(issues[1].kind, PDFPlanReviewIssue::Kind::MarkerTagMismatch);
    QCOMPARE(issues[1].text, QString("B2"));
    QVERIFY(issues[1].annotation.isValid());
    QVERIFY(issues[1].description.contains("A1"));
    QCOMPARE(issues[2].kind, PDFPlanReviewIssue::Kind::UncountedSheet);
    QCOMPARE(issues[2].pageIndex, 1);
    QCOMPARE(issues[2].text, QString("A1"));

    // Types are compared without dashes and spaces, other words are not tags of a type
    QCOMPARE(FixturePlanReview::findCountIssues(data, { "a-1", "B 2" }, pageTags).size(), size_t(3));
    QVERIFY(FixturePlanReview::findCountIssues(data, { }, pageTags).empty());
    QCOMPARE(FixturePlanReview::findCountIssues(data, { "XL" }, pageTags).size(), size_t(0));

    // Tags in a column of a table are not the plan
    pageTags[1] = { { "A1", QPointF(307, 303), 10.0 }, { "B2", QPointF(307, 288), 10.0 }, { "A1", QPointF(307, 273), 10.0 } };
    QCOMPARE(ofKind(FixturePlanReview::findCountIssues(data, { "A1", "B2" }, pageTags), PDFPlanReviewIssue::Kind::UncountedSheet).size(), size_t(0));

    // Words of a sentence
    const FixtureTag::Tags sentence = { { "TYPE", QPointF(112, 153), 10.0 }, { "A1", QPointF(135, 153), 10.0 }, { "A1", QPointF(300, 153), 10.0 } };
    QCOMPARE(FixturePlanReview::findSentenceTags(sentence), std::vector<bool>({ false, true, false }));
}

void PlanReviewTest::oneMarkerCountsOneTag()
{
    auto createCount = [](const std::vector<std::pair<QPointF, QString>>& markers)
    {
        PDFDocumentBuilder builder;
        const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 1224, 792));
        for (const auto& [center, typeName] : markers)
        {
            FixtureCountEditor::createMarker(&builder, page, center, 10.0, type(typeName));
        }
        const PDFDocument document = builder.build();
        return FixtureCountData::scan(&document);
    };

    auto getUncountedPositions = [](const FixtureCountData& data, const FixtureTag::Tags& tags)
    {
        std::vector<QPointF> positions;
        for (const PDFPlanReviewIssue& issue : ofKind(FixturePlanReview::findCountIssues(data, { "A1", "B2" }, { { 0, tags } }), PDFPlanReviewIssue::Kind::UncountedTag))
        {
            positions.push_back(issue.rectangle.center());
        }
        return positions;
    };

    // Two fixtures close together, each with its tag: one marker counts one of them,
    // the other one is reported (the only marker hid both tags)
    const FixtureTag::Tags twins = { { "A1", QPointF(112, 100), 10.0 }, { "A1", QPointF(130, 104), 10.0 } };
    QCOMPARE(getUncountedPositions(createCount({ { QPointF(100, 100), "A1" } }), twins), std::vector<QPointF>({ QPointF(130, 104) }));
    QCOMPARE(getUncountedPositions(createCount({ { QPointF(142, 104), "A1" } }), twins), std::vector<QPointF>({ QPointF(112, 100) }));
    QVERIFY(getUncountedPositions(createCount({ { QPointF(100, 100), "A1" }, { QPointF(142, 104), "A1" } }), twins).empty());

    // A marker of another type does not count the tag
    QCOMPARE(getUncountedPositions(createCount({ { QPointF(100, 100), "A1" }, { QPointF(160, 104), "B2" } }), twins).size(), size_t(1));

    // The marker between the tags is the nearest one of both, the left tag has also its own marker
    // farther away - nothing is missing, whatever the order of the tags and of the markers is
    const FixtureTag::Tags pair = { { "A1", QPointF(100, 100), 10.0 }, { "A1", QPointF(122, 104), 10.0 } };
    const FixtureTag::Tags reversedPair = { pair[1], pair[0] };
    for (const FixtureTag::Tags& tags : { pair, reversedPair })
    {
        QVERIFY(getUncountedPositions(createCount({ { QPointF(110, 100), "A1" }, { QPointF(80, 100), "A1" } }), tags).empty());
        QVERIFY(getUncountedPositions(createCount({ { QPointF(80, 100), "A1" }, { QPointF(110, 100), "A1" } }), tags).empty());
    }

    // One tag of two fixtures (two markers) and a tag drawn twice at one place (one marker)
    QVERIFY(getUncountedPositions(createCount({ { QPointF(100, 100), "A1" }, { QPointF(124, 100), "A1" } }), { { "A1", QPointF(112, 100), 10.0 } }).empty());
    QVERIFY(getUncountedPositions(createCount({ { QPointF(100, 100), "A1" } }), { { "A1", QPointF(112, 100), 10.0 }, { "A1", QPointF(112.4, 100), 10.0 } }).empty());

    // Assignment: a counted tag gives its marker to another tag only when it gets another one
    using NearMarkers = std::vector<std::vector<std::pair<qreal, size_t>>>;
    QVERIFY(FixturePlanReview::findCountedTags(NearMarkers(), 0).empty());
    QCOMPARE(FixturePlanReview::findCountedTags(NearMarkers({ { { 2.0, 0 } }, { { 1.0, 0 } }, { } }), 1), std::vector<bool>({ false, true, false }));
    QCOMPARE(FixturePlanReview::findCountedTags(NearMarkers({ { { 1.0, 0 }, { 5.0, 1 } }, { { 2.0, 0 }, { 6.0, 1 } }, { { 3.0, 1 }, { 7.0, 2 } } }), 3), std::vector<bool>({ true, true, true }));
    QCOMPARE(FixturePlanReview::findCountedTags(NearMarkers({ { { 1.0, 0 } }, { { 2.0, 0 }, { 6.0, 1 } }, { { 7.0, 1 } } }), 2), std::vector<bool>({ true, true, false }));
}

void PlanReviewTest::countIssuesOfTheText()
{
    const PDFDocument document = createPlanSet();
    const FixtureCountData data = FixtureCountData::scan(&document);
    const PDFPlanReviewIssues issues = PDFPlanReview::sortIssues(FixturePlanReview::findCountIssues(data, { "A1", "B2" }, getPageTags(document)));

    QStringList result;
    for (const PDFPlanReviewIssue& issue : issues)
    {
        result << QString("%1 %2 %3").arg(issue.pageIndex).arg(PDFPlanReview::getKindName(issue.kind), issue.text);
    }
    QCOMPARE(result, QStringList({ "0 Tag not counted B2", "0 Marker and tag differ B2", "1 Sheet not counted A1" }));

    // The tag is at its text
    QVERIFY(issues[0].rectangle.contains(QPointF(407, 303)));
}

void PlanReviewTest::clouds()
{
    PDFDocument document = createPlanSet();
    const PDFTextLayoutStorage storage = getTextLayouts(document);
    const PDFPlanReviewIssues issues = PDFPlanReview::findMissingSheets(storage, { "E-101", "E-102" });
    QCOMPARE(issues.size(), size_t(4));
    QCOMPARE(PDFPlanReview::getCloudCount(&document), 0);

    int created = 0;
    document = modify(document, [&](PDFDocumentBuilder* builder) { created = PDFPlanReview::createClouds(builder, &document, issues, "Reviewer"); });
    QCOMPARE(created, 4);
    QCOMPARE(PDFPlanReview::getCloudCount(&document), 4);

    // Cloudy square around the reference with the problem as its comment
    const PDFPage* page = document.getCatalog()->getPage(0);
    int clouds = 0;
    for (const PDFObjectReference& reference : page->getAnnotations())
    {
        PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), reference);
        if (!annotation || annotation->getType() != AnnotationType::Square)
        {
            continue;
        }

        const PDFSimpleGeometryAnnotation* square = dynamic_cast<const PDFSimpleGeometryAnnotation*>(annotation.get());
        QVERIFY(square);
        QVERIFY(square->getBorderEffect().isCloudy());
        QVERIFY(!square->getAppearanceStreams().getAppearance().isNull());
        QCOMPARE(square->getSubject(), PDFPlanReview::getCloudSubject());
        QCOMPARE(square->getWindowTitle(), QString("Reviewer"));
        if (square->getContents().contains("C09.2"))
        {
            QVERIFY(square->getRectangle().contains(issues[0].rectangle));
        }
        ++clouds;
    }
    QCOMPARE(clouds, 4);

    // The same problems do not get a second cloud
    created = -1;
    document = modify(document, [&](PDFDocumentBuilder* builder) { created = PDFPlanReview::createClouds(builder, &document, issues, "Reviewer"); });
    QCOMPARE(created, 0);
    QCOMPARE(PDFPlanReview::getCloudCount(&document), 4);

    // Removal keeps other markups (count markers)
    const size_t markers = FixtureCountData::scan(&document).getMarkers().size();
    int removed = 0;
    document = modify(document, [&](PDFDocumentBuilder* builder) { removed = PDFPlanReview::removeClouds(builder, &document); });
    QCOMPARE(removed, 4);
    QCOMPARE(PDFPlanReview::getCloudCount(&document), 0);
    QCOMPARE(FixtureCountData::scan(&document).getMarkers().size(), markers);
}

void PlanReviewTest::cloudsSavedAndReopened()
{
    PDFDocument document = createPlanSet();
    PDFPlanReviewIssue issue;
    issue.kind = PDFPlanReviewIssue::Kind::DuplicateTag;
    issue.pageIndex = 1;
    issue.rectangle = QRectF(100, 100, 2, 2);
    issue.text = "P4";
    issue.description = "Tag P4 is used 2 times.";
    document = modify(document, [&](PDFDocumentBuilder* builder) { PDFPlanReview::createClouds(builder, &document, { issue }, "Reviewer"); });

    const PDFDocument reopened = read(write(document));
    QCOMPARE(PDFPlanReview::getCloudCount(&reopened), 1);
    const PDFObjectReference reference = reopened.getCatalog()->getPage(1)->getAnnotations().back();
    PDFAnnotationPtr annotation = PDFAnnotation::parse(&reopened.getStorage(), reference);
    QVERIFY(annotation);
    QCOMPARE(annotation->getContents(), issue.description);

    // A tiny item gets a cloud of a minimal size
    QVERIFY(annotation->getRectangle().width() >= 18.0 && annotation->getRectangle().height() >= 18.0);
}

void PlanReviewTest::dialog()
{
    // Settings
    PlanReviewSettings settings;
    settings.textTagPrefixes = "P, POLE;C";
    settings.duplicates = false;
    settings.countTags = false;
    QCOMPARE(settings.getPrefixes(), QStringList({ "P", "POLE", "C" }));
    QCOMPARE(PlanReviewSettings::fromJson(settings.toJson()), settings);
    QCOMPARE(PlanReviewSettings::fromJson(QJsonObject()), PlanReviewSettings());

    PlanReviewDialog dialog(settings, { "E-101", "E-102" }, nullptr);
    QCOMPARE(dialog.getSettings(), settings);
    QVERIFY(!dialog.findChild<QPushButton*>("cloudsButton")->isEnabled());
    QVERIFY(!dialog.findChild<QPushButton*>("exportButton")->isEnabled());

    PlanReviewSettings usedSettings;
    int runs = 0;
    dialog.setRunFunction([&](const PlanReviewSettings& runSettings) -> std::optional<PlanReviewResult>
    {
        usedSettings = runSettings;
        ++runs;
        PDFPlanReviewIssue missing;
        missing.kind = PDFPlanReviewIssue::Kind::MissingSheet;
        missing.pageIndex = 1;
        missing.rectangle = QRectF(10, 700, 50, 10);
        missing.text = "C09.2";
        missing.description = "Sheet C09.2 is missing.";
        PDFPlanReviewIssue duplicate;
        duplicate.kind = PDFPlanReviewIssue::Kind::DuplicateTag;
        duplicate.pageIndex = 0;
        duplicate.rectangle = QRectF(10, 10, 10, 10);
        duplicate.text = "P4";
        duplicate.description = "Tag P4 is used 2 times.";
        return PlanReviewResult{ { missing, duplicate }, { "Note of a check." } };
    });

    dialog.findChild<QCheckBox*>("countTagsCheckBox")->setChecked(true);
    dialog.findChild<QPushButton*>("runButton")->click();
    QCOMPARE(runs, 1);
    QVERIFY(usedSettings.countTags);
    QVERIFY(!usedSettings.duplicates);

    // Sorted by the sheets
    QTableWidget* table = dialog.findChild<QTableWidget*>("issuesTable");
    QCOMPARE(table->rowCount(), 2);
    QCOMPARE(table->item(0, 0)->text(), QString("E-101"));
    QCOMPARE(table->item(0, 2)->text(), QString("P4"));
    QCOMPARE(table->item(1, 0)->text(), QString("E-102"));
    QCOMPARE(table->item(1, 1)->text(), PDFPlanReview::getKindName(PDFPlanReviewIssue::Kind::MissingSheet));
    QVERIFY(dialog.findChild<QLabel*>("summaryLabel")->text().startsWith("2 problem(s) found."));
    QVERIFY(dialog.findChild<QLabel*>("summaryLabel")->text().endsWith("\nNote of a check."));

    // Selected row shows its place
    QSignalSpy locationSpy(&dialog, &PlanReviewDialog::locationRequested);
    table->selectRow(1);
    QCOMPARE(locationSpy.count(), 1);
    QCOMPARE(locationSpy.front().at(0).value<PDFInteger>(), PDFInteger(1));
    QCOMPARE(locationSpy.front().at(1).toRectF(), QRectF(10, 700, 50, 10));

    // Clouds for the checked rows only
    QSignalSpy cloudsSpy(&dialog, &PlanReviewDialog::cloudsRequested);
    table->item(0, 0)->setCheckState(Qt::Unchecked);
    QCOMPARE(dialog.getCheckedIssues().size(), size_t(1));
    dialog.findChild<QPushButton*>("cloudsButton")->click();
    QCOMPARE(cloudsSpy.count(), 1);
    QCOMPARE(dialog.getCheckedIssues().front().text, QString("C09.2"));

    table->item(1, 0)->setCheckState(Qt::Unchecked);
    QVERIFY(!dialog.findChild<QPushButton*>("cloudsButton")->isEnabled());

    // Export
    // (the signal carries this table; std::vector<QStringList> is not connected here,
    // MSVC can't instantiate its metatype in the test)
    QVERIFY(dialog.findChild<QPushButton*>("exportButton")->isEnabled());
    const std::vector<QStringList> exported = PDFPlanReview::createTable(dialog.getIssues(), { "E-101", "E-102" });
    QCOMPARE(exported.size(), size_t(3));
    QCOMPARE(exported[0], QStringList({ "Sheet", "Check", "Item", "Problem" }));

    // Removal of the clouds is offered only when there are some
    QPushButton* removeButton = dialog.findChild<QPushButton*>("removeCloudsButton");
    QVERIFY(!removeButton->isEnabled());
    dialog.setCloudCount(3);
    QVERIFY(removeButton->isEnabled());
    QVERIFY(removeButton->text().contains("3"));

    // Prefixes only with the text tags
    dialog.findChild<QCheckBox*>("textTagsCheckBox")->setChecked(false);
    QVERIFY(!dialog.findChild<QLineEdit*>("prefixesEdit")->isEnabled());

    // Cancelled run keeps the list
    dialog.setRunFunction([](const PlanReviewSettings&) { return std::optional<PlanReviewResult>(); });
    dialog.runChecks();
    QCOMPARE(table->rowCount(), 2);

    dialog.setIssues({ });
    QCOMPARE(dialog.findChild<QLabel*>("summaryLabel")->text(), QString("No problems were found."));
}

/// Widget with the lighting tools and a document; modified documents are applied
/// the same way as the application does it
struct PlanReviewFixture
{
    PDFDocumentPointer document;
    PDFCMSManager cms{ nullptr };
    PDFProgress progress{ nullptr };
    PDFWidget widget{ &cms, RendererEngine::QPainter, nullptr };
    std::array<QAction, 10> actions;
    PDFToolManager tools{ widget.getDrawWidgetProxy(),
        { &actions[0], &actions[1], &actions[2], &actions[3], &actions[4], &actions[5],
          &actions[6], &actions[7], &actions[8], &actions[9] }, nullptr, &widget };
    LightingTools lighting{ nullptr };
    FixtureTypes types;
    int modificationCount = 0;

    explicit PlanReviewFixture(PDFDocument initialDocument) :
        document(new PDFDocument(std::move(initialDocument)))
    {
        widget.resize(800, 800);
        widget.getDrawWidget()->getWidget()->resize(800, 800);
        widget.setToolManager(&tools);
        widget.getDrawWidgetProxy()->setProgress(&progress);
        lighting.initialize(&widget, nullptr);
        lighting.setTypesProvider([this]() { return types; });
        apply(PDFModifiedDocument(document, nullptr));

        QObject::connect(&tools, &PDFToolManager::documentModified, &tools, [this](PDFModifiedDocument modified)
        {
            ++modificationCount;
            document = modified;
            apply(PDFModifiedDocument(document, nullptr, modified.getFlags()));
        });
    }

    ~PlanReviewFixture()
    {
        tools.setActiveTool(nullptr);
        lighting.setDocument(nullptr);
        tools.setDocument(PDFModifiedDocument());
        widget.setDocument(PDFModifiedDocument(), {});
        widget.setToolManager(nullptr);
    }

    void apply(PDFModifiedDocument modified)
    {
        widget.setDocument(modified, {});
        tools.setDocument(modified);
        lighting.setDocument(modified);
    }

    QAction* action(const char* name) const
    {
        for (QAction* item : lighting.getActions())
        {
            if (item->objectName() == QLatin1String(name))
            {
                return item;
            }
        }
        return nullptr;
    }
};

void PlanReviewTest::actionOfTheLightingTab()
{
    PlanReviewFixture fixture(createPlanSet());
    fixture.types = { type("A1"), type("B2") };

    QAction* action = fixture.action("lighting_PlanReviewAction");
    QVERIFY(action);
    QVERIFY(action->isEnabled());

    QStringList kinds;
    QStringList items;
    bool removeEnabledAfterClouds = false;
    handleNextDialog([&](QDialog* dialog)
    {
        QVERIFY(qobject_cast<PlanReviewDialog*>(dialog));

        // No prefixes of the text tags by default: the first run has no pole tags
        QCOMPARE(dialog->findChild<QTableWidget*>("issuesTable")->rowCount(), 7);
        dialog->findChild<QLineEdit*>("prefixesEdit")->setText("P");
        dialog->findChild<QPushButton*>("runButton")->click();

        QTableWidget* table = dialog->findChild<QTableWidget*>("issuesTable");
        for (int i = 0; i < table->rowCount(); ++i)
        {
            kinds << table->item(i, 1)->text();
            items << table->item(i, 2)->text();
        }

        // The place of a problem is shown, clouds are drawn for all problems
        table->selectRow(0);
        dialog->findChild<QPushButton*>("cloudsButton")->click();
        removeEnabledAfterClouds = dialog->findChild<QPushButton*>("removeCloudsButton")->isEnabled();
        dialog->findChild<QLineEdit*>("prefixesEdit")->setText("P, POLE");
        dialog->reject();
    });
    action->trigger();

    QCOMPARE(items, QStringList({ "C09.2", "E-109", "E-501", "E-103", "P4", "P4", "P3", "B2", "B2", "A1" }));
    QCOMPARE(kinds.count("Sheet not in set"), 4);
    QCOMPARE(kinds.count("Duplicate tag"), 2);
    QCOMPARE(kinds.count("Skipped number"), 1);
    QCOMPARE(kinds.count("Tag not counted"), 1);
    QCOMPARE(kinds.count("Marker and tag differ"), 1);
    QCOMPARE(kinds.count("Sheet not counted"), 1);

    QCOMPARE(fixture.modificationCount, 1);
    QCOMPARE(PDFPlanReview::getCloudCount(fixture.document.get()), 10);
    QVERIFY(removeEnabledAfterClouds);

    // The checks are remembered; the clouds are removed in the next run
    handleNextDialog([&](QDialog* dialog)
    {
        QCOMPARE(dialog->findChild<QLineEdit*>("prefixesEdit")->text(), QString("P, POLE"));
        QCOMPARE(dialog->findChild<QTableWidget*>("issuesTable")->rowCount(), 10);
        QPushButton* removeButton = dialog->findChild<QPushButton*>("removeCloudsButton");
        QVERIFY(removeButton->text().contains("10"));
        removeButton->click();
        dialog->reject();
    });
    action->trigger();
    QCOMPARE(fixture.modificationCount, 2);
    QCOMPARE(PDFPlanReview::getCloudCount(fixture.document.get()), 0);
}

void PlanReviewTest::realDocument()
{
    const QString fileName = qEnvironmentVariable("PDF4QT_PLAN_REVIEW_TEST_FILE");
    if (fileName.isEmpty())
    {
        QSKIP("PDF4QT_PLAN_REVIEW_TEST_FILE is not set");
    }

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    const PDFDocument document = reader.readFromFile(fileName);
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));

    QElapsedTimer timer;
    timer.start();
    const PDFTextLayoutStorage storage = getTextLayouts(document);
    const qint64 textTime = timer.restart();

    const PDFSheetLinks::Sheets sheets = PDFSheetLinks::findSheets(&document, storage);
    const QStringList sheetNames = FixtureCountReport::getSheetNames(&document);
    const QStringList setNumbers = PDFPlanReview::getSetSheetNumbers(sheets, sheetNames);
    PDFPlanReviewIssues issues = PDFPlanReview::findMissingSheets(storage, setNumbers);

    const QStringList prefixes = qEnvironmentVariable("PDF4QT_PLAN_REVIEW_TEST_PREFIXES").split(QChar(','), Qt::SkipEmptyParts);
    const PDFPlanReviewIssues tagIssues = PDFPlanReview::checkTextTags(PDFPlanReview::findTextTags(storage, prefixes), false, true, true);
    issues.insert(issues.end(), tagIssues.cbegin(), tagIssues.cend());

    const FixtureCountData data = FixtureCountData::scan(&document);
    QStringList typeNames;
    for (const FixtureType& fixtureType : data.getTypes())
    {
        typeNames << fixtureType.name;
    }
    typeNames << qEnvironmentVariable("PDF4QT_PLAN_REVIEW_TEST_TYPES").split(QChar(','), Qt::SkipEmptyParts);
    std::map<PDFInteger, FixtureTag::Tags> pageTags;
    for (size_t i = 0; i < storage.getCount(); ++i)
    {
        pageTags[PDFInteger(i)] = FixtureTag::getTags(storage.getTextLayout(PDFInteger(i)));
    }
    const PDFPlanReviewIssues countIssues = FixturePlanReview::findCountIssues(data, typeNames, pageTags);
    issues.insert(issues.end(), countIssues.cbegin(), countIssues.cend());
    const qint64 checkTime = timer.elapsed();

    qInfo().noquote() << "Sheets of the set:" << setNumbers.join(", ");
    for (const QStringList& row : PDFPlanReview::createTable(PDFPlanReview::sortIssues(issues), sheetNames))
    {
        qInfo().noquote() << row.join(" | ");
    }
    qInfo().noquote() << QString("%1 problems, text %2 ms, checks %3 ms").arg(issues.size()).arg(textTime).arg(checkTime);
}

QTEST_MAIN(PlanReviewTest)
#include "tst_planreviewtest.moc"
