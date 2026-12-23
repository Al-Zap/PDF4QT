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


#include "pdfpagetextedit.h"
#include "pdfcms.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfedittexttool.h"
#include "pdfprogress.h"
#include "pdfwidgettool.h"

#include <QtTest>
#include <QAction>
#include <QBuffer>
#include <QFontDatabase>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QPainter>
#include <QPdfWriter>

#include <array>

using namespace pdf;

class PageTextEditTest : public QObject
{
    Q_OBJECT

private slots:
    void simpleTextIsReplaced();
    void wordsAreJoinedIntoLine();
    void linesAreSeparate();
    void alignment();
    void quoteOperators();
    void positionedPartsOfArray();
    void textAfterInlineImage();
    void emptyTextRemovesLine();
    void invisibleTextIsNotEditable();
    void embeddedSubsetKeepsFont();
    void embeddedSubsetFallback();
    void notRepresentableCharacters();
    void formXObjectIsCopied();
    void formPaintedSeveralTimes();
    void replaceAll();
    void replaceInString();
    void writtenAndReadBack();
    void toolEditsTextInPlace();
    void toolEscapeCancels();
    void toolCommitsBeforeOtherCommands();
    void toolDropsTextOfReplacedDocument();
    void paragraphsAreDetected();
    void paragraphIsReflowed();
    void paragraphAlignmentAndWidth();
    void paragraphOfQuoteOperatorsAndJustifiedText();
    void paragraphOfSubsetFontFallback();
    void toolEditsParagraph();
    void systemFontForMissingCharacters();
    void bundledFontForCharactersOutsideOfStandardEncoding();
    void textBoxIsAdded();
    void textBoxOnRotatedPage();
    void toolAddsText();

private:
    struct PageDescription
    {
        QByteArray content;
        bool sharedForm = false;     ///< Page paints the shared form /Fm1
    };

    static PDFDocument createDocument(const std::vector<PageDescription>& pages, const QByteArray& formContent = QByteArray());
    static PDFDocument createSubsetFontDocument(const QString& text);
    static QByteArray write(const PDFDocument& document);
    static PDFDocument read(const QByteArray& data);
    static QStringList getLineTexts(const PDFDocument* document, PDFInteger pageIndex);
    static QByteArray getPageContent(const PDFDocument* document, PDFInteger pageIndex);
    static PDFInteger findLine(const PDFPageTextEditor& editor, const QString& text);
    static PDFInteger findParagraph(const PDFPageTextEditor& editor, const QString& text);
    static void checkParagraphLines(const PDFPageTextEditor& editor, const QStringList& texts, QPointF start, PDFReal spacing, PDFReal width);
};

PDFDocument PageTextEditTest::createDocument(const std::vector<PageDescription>& pages, const QByteArray& formContent)
{
    PDFDocumentBuilder builder;

    PDFDictionaryBuilder fontDictionary;
    fontDictionary.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Font"));
    fontDictionary.setEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Type1"));
    fontDictionary.setEntry(PDFInplaceOrMemoryString("BaseFont"), PDFObject::createName("Helvetica"));
    fontDictionary.setEntry(PDFInplaceOrMemoryString("Encoding"), PDFObject::createName("WinAnsiEncoding"));
    const PDFObjectReference font = builder.addObject(PDFObject::createDictionary(std::move(fontDictionary)));

    auto createFontResources = [font]()
    {
        PDFDictionaryBuilder fonts;
        fonts.setEntry(PDFInplaceOrMemoryString("F1"), PDFObject::createReference(font));
        return fonts;
    };

    PDFObjectReference form;
    if (!formContent.isEmpty())
    {
        PDFDictionaryBuilder resources;
        resources.setEntry(PDFInplaceOrMemoryString("Font"), PDFObject::createDictionary(createFontResources()));

        PDFArrayBuilder bbox(std::vector<PDFObject>{ PDFObject::createInteger(0), PDFObject::createInteger(0), PDFObject::createInteger(612), PDFObject::createInteger(792) });
        PDFDictionaryBuilder formDictionary;
        formDictionary.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
        formDictionary.setEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Form"));
        formDictionary.setEntry(PDFInplaceOrMemoryString("BBox"), PDFObject::createArray(std::move(bbox)));
        formDictionary.setEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createDictionary(std::move(resources)));
        formDictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(formContent.size()));
        form = builder.addObject(PDFObject::createStream(PDFStream(std::move(formDictionary), QByteArray(formContent))));
    }

    for (const PageDescription& description : pages)
    {
        const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 612, 792));

        PDFDictionaryBuilder contentDictionary;
        contentDictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(description.content.size()));
        const PDFObjectReference content = builder.addObject(PDFObject::createStream(PDFStream(std::move(contentDictionary), QByteArray(description.content))));

        PDFDictionaryBuilder resources;
        resources.setEntry(PDFInplaceOrMemoryString("Font"), PDFObject::createDictionary(createFontResources()));
        if (description.sharedForm && form.isValid())
        {
            PDFDictionaryBuilder xobjects;
            xobjects.setEntry(PDFInplaceOrMemoryString("Fm1"), PDFObject::createReference(form));
            resources.setEntry(PDFInplaceOrMemoryString("XObject"), PDFObject::createDictionary(std::move(xobjects)));
        }

        PDFDictionaryBuilder pageEntries;
        pageEntries.setEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createReference(content));
        pageEntries.setEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createDictionary(std::move(resources)));
        builder.mergeTo(page, PDFObject::createDictionary(std::move(pageEntries)));
    }

    return read(write(builder.build()));
}

PDFDocument PageTextEditTest::createSubsetFontDocument(const QString& text)
{
    QBuffer buffer;
    buffer.open(QIODevice::ReadWrite);

    {
        QPdfWriter writer(&buffer);
        writer.setPageSize(QPageSize(QPageSize::Letter));
        writer.setResolution(72);
        QPainter painter(&writer);
        // The font is taken from the resources of Pdf4QtLibCore, because the offscreen
        // platform of Windows has no fonts of the system (Qt no longer ships fonts)
        static const int fontId = QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/liberation-fonts-ttf/LiberationSans-Regular.ttf"));
        const QStringList families = QFontDatabase::applicationFontFamilies(fontId);
        QFont font(!families.isEmpty() ? families.front() : QStringLiteral("Arial"));
        font.setStyleHint(QFont::SansSerif);
        font.setPixelSize(14);
        painter.setFont(font);
        painter.drawText(QPointF(72, 100), text);
    }

    return read(buffer.data());
}

QByteArray PageTextEditTest::write(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QIODevice::ReadWrite);
    PDFDocumentWriter(nullptr).write(&buffer, &document);
    return buffer.data();
}

PDFDocument PageTextEditTest::read(const QByteArray& data)
{
    PDFDocumentReader reader(nullptr, nullptr, false, false);
    PDFDocument document = reader.readFromBuffer(data);
    if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
    {
        qWarning() << reader.getErrorMessage();
    }
    return document;
}

QStringList PageTextEditTest::getLineTexts(const PDFDocument* document, PDFInteger pageIndex)
{
    QStringList result;
    PDFPageTextEditor editor(document, pageIndex);
    for (const PDFPageTextLine& line : editor.getLines())
    {
        result << line.text;
    }
    return result;
}

QByteArray PageTextEditTest::getPageContent(const PDFDocument* document, PDFInteger pageIndex)
{
    const PDFPage* page = document->getCatalog()->getPage(pageIndex);
    const PDFObject& contents = page->getContents();
    QByteArray result;
    if (contents.isStream())
    {
        result = document->getDecodedStream(contents.getStream());
    }
    else if (contents.isArray())
    {
        for (size_t i = 0; i < contents.getArray()->getCount(); ++i)
        {
            const PDFObject& object = document->getObject(contents.getArray()->getItem(i));
            if (object.isStream())
            {
                result += document->getDecodedStream(object.getStream());
                result += "\n";
            }
        }
    }
    return result;
}

PDFInteger PageTextEditTest::findLine(const PDFPageTextEditor& editor, const QString& text)
{
    const std::vector<PDFPageTextLine>& lines = editor.getLines();
    for (size_t i = 0; i < lines.size(); ++i)
    {
        if (lines[i].text == text)
        {
            return PDFInteger(i);
        }
    }
    return -1;
}

void PageTextEditTest::simpleTextIsReplaced()
{
    const PDFDocument document = createDocument({ { "q 0 0 1 rg 100 100 50 50 re f Q\nBT /F1 12 Tf 72 700 Td (Hello World) Tj ET\n1 0 0 RG 10 10 m 200 10 l S\n", false } });

    PDFPageTextEditor editor(&document, 0);
    QCOMPARE(editor.getLines().size(), size_t(1));
    const PDFPageTextLine line = editor.getLines().front();
    QCOMPARE(line.text, QString("Hello World"));
    QVERIFY(line.isEditable);
    QCOMPARE(line.fontName, QString("Helvetica"));
    QVERIFY(qAbs(line.baselineStart.x() - 72.0) < 0.01);
    QVERIFY(qAbs(line.baselineStart.y() - 700.0) < 0.01);
    QVERIFY(qAbs(line.fontHeight - 12.0) < 0.01);
    QCOMPARE(editor.findLine(QPointF(80, 704)), PDFInteger(0));
    QCOMPARE(editor.findLine(QPointF(80, 650)), PDFInteger(-1));

    PDFPageTextEditor::Result result = editor.replaceLineText(0, "Hello PDF4QT");
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    QVERIFY(result.document);
    QVERIFY(result.fallbackLines.empty());
    QVERIFY(result.flags.testFlag(PDFModifiedDocument::PageContents));

    PDFPageTextEditor changedEditor(result.document.data(), 0);
    QCOMPARE(changedEditor.getLines().size(), size_t(1));
    const PDFPageTextLine& changedLine = changedEditor.getLines().front();
    QCOMPARE(changedLine.text, QString("Hello PDF4QT"));
    QCOMPARE(changedLine.fontName, QString("Helvetica"));
    QVERIFY(qAbs(changedLine.baselineStart.x() - 72.0) < 0.01);
    QVERIFY(qAbs(changedLine.baselineStart.y() - 700.0) < 0.01);
    QVERIFY(qAbs(changedLine.fontHeight - 12.0) < 0.01);

    // Everything else in the content stream stays as it was
    const QByteArray content = getPageContent(result.document.data(), 0);
    QVERIFY(content.startsWith("q 0 0 1 rg 100 100 50 50 re f Q\nBT /F1 12 Tf 72 700 Td (Hello PDF4QT) Tj ET\n1 0 0 RG 10 10 m 200 10 l S\n"));

    // Original document is not changed
    QCOMPARE(getLineTexts(&document, 0), QStringList({ "Hello World" }));

    // The same text does not change the document
    PDFPageTextEditor::Result sameResult = editor.replaceLineText(0, "Hello World");
    QVERIFY(sameResult.success);
    QVERIFY(!sameResult.document);
}

void PageTextEditTest::wordsAreJoinedIntoLine()
{
    const PDFDocument document = createDocument({ { "BT /F1 10 Tf 72 700 Td (Fixture) Tj 40 0 Td (Type) Tj 30 0 Td [(A) -20 (1)] TJ ET\n", false } });

    PDFPageTextEditor editor(&document, 0);
    QCOMPARE(editor.getLines().size(), size_t(1));
    QCOMPARE(editor.getLines().front().text, QString("Fixture Type A1"));

    PDFPageTextEditor::Result result = editor.replaceLineText(0, "Fixture Type B12");
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    QCOMPARE(getLineTexts(result.document.data(), 0), QStringList({ "Fixture Type B12" }));
    QVERIFY(qAbs(PDFPageTextEditor(result.document.data(), 0).getLines().front().baselineStart.x() - 72.0) < 0.01);
}

void PageTextEditTest::linesAreSeparate()
{
    const PDFDocument document = createDocument({ { "BT /F1 10 Tf 72 700 Td (PROJECT: LOT A) Tj 0 -14 Td (SHEET LT-1) Tj ET\n"
                                                    "BT /F1 8 Tf 400 100 Td (DATE 2025-07-21) Tj ET\n", false } });

    PDFPageTextEditor editor(&document, 0);
    QCOMPARE(editor.getLines().size(), size_t(3));
    QCOMPARE(editor.getLines()[0].text, QString("PROJECT: LOT A"));
    QCOMPARE(editor.getLines()[1].text, QString("SHEET LT-1"));
    QCOMPARE(editor.getLines()[2].text, QString("DATE 2025-07-21"));

    PDFPageTextEditor::Result result = editor.replaceLineText(1, "SHEET LT-2 (REV 3)");
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    QCOMPARE(getLineTexts(result.document.data(), 0), QStringList({ "PROJECT: LOT A", "SHEET LT-2 (REV 3)", "DATE 2025-07-21" }));

    PDFPageTextEditor changedEditor(result.document.data(), 0);
    QVERIFY(qAbs(changedEditor.getLines()[1].baselineStart.y() - 686.0) < 0.01);
    QVERIFY(qAbs(changedEditor.getLines()[2].baselineStart.y() - 100.0) < 0.01);

    // Two lines at once
    PDFPageTextEditor::Result multipleResult = editor.replaceText({ { 0, "PROJECT: LOT B", PDFPageTextEditor::Alignment::Left },
                                                                    { 2, "DATE 2026-12-06", PDFPageTextEditor::Alignment::Left } });
    QVERIFY2(multipleResult.success, qPrintable(multipleResult.errorMessage));
    QCOMPARE(getLineTexts(multipleResult.document.data(), 0), QStringList({ "PROJECT: LOT B", "SHEET LT-1", "DATE 2026-12-06" }));

    // A line can be changed only once
    PDFPageTextEditor::Result twiceResult = editor.replaceText({ { 0, "A", PDFPageTextEditor::Alignment::Left }, { 0, "B", PDFPageTextEditor::Alignment::Left } });
    QVERIFY(!twiceResult.success);
}

void PageTextEditTest::alignment()
{
    const PDFDocument document = createDocument({ { "BT /F1 12 Tf 2 0 0 2 100 500 Tm (12 FIXTURES) Tj ET\n", false } });

    PDFPageTextEditor editor(&document, 0);
    const PDFPageTextLine line = editor.getLines().front();
    QVERIFY(qAbs(line.fontHeight - 24.0) < 0.01);

    PDFPageTextEditor::Result rightResult = editor.replaceLineText(0, "9 FIXTURES", PDFPageTextEditor::Alignment::Right);
    QVERIFY2(rightResult.success, qPrintable(rightResult.errorMessage));
    const PDFPageTextLine rightLine = PDFPageTextEditor(rightResult.document.data(), 0).getLines().front();
    QCOMPARE(rightLine.text, QString("9 FIXTURES"));
    QVERIFY2(qAbs(rightLine.baselineEnd.x() - line.baselineEnd.x()) < 0.05, qPrintable(QString("%1 %2").arg(rightLine.baselineEnd.x()).arg(line.baselineEnd.x())));
    QVERIFY(rightLine.baselineStart.x() > line.baselineStart.x() + 5.0);

    PDFPageTextEditor::Result centerResult = editor.replaceLineText(0, "120 FIXTURES TOTAL", PDFPageTextEditor::Alignment::Center);
    QVERIFY2(centerResult.success, qPrintable(centerResult.errorMessage));
    const PDFPageTextLine centerLine = PDFPageTextEditor(centerResult.document.data(), 0).getLines().front();
    const PDFReal oldCenter = (line.baselineStart.x() + line.baselineEnd.x()) * 0.5;
    const PDFReal newCenter = (centerLine.baselineStart.x() + centerLine.baselineEnd.x()) * 0.5;
    QVERIFY2(qAbs(oldCenter - newCenter) < 0.05, qPrintable(QString("%1 %2").arg(oldCenter).arg(newCenter)));
}

void PageTextEditTest::quoteOperators()
{
    const PDFDocument document = createDocument({ { "BT /F1 12 Tf 14 TL 72 700 Td (Line one) Tj (Line two) ' 2 1 (Line three) \" ET\n", false } });

    PDFPageTextEditor editor(&document, 0);
    QCOMPARE(getLineTexts(&document, 0), QStringList({ "Line one", "Line two", "Line three" }));

    PDFPageTextEditor::Result result = editor.replaceText({ { 1, "Second line", PDFPageTextEditor::Alignment::Left },
                                                            { 2, "Third line", PDFPageTextEditor::Alignment::Left } });
    QVERIFY2(result.success, qPrintable(result.errorMessage));

    PDFPageTextEditor changedEditor(result.document.data(), 0);
    QCOMPARE(getLineTexts(result.document.data(), 0), QStringList({ "Line one", "Second line", "Third line" }));
    QVERIFY(qAbs(changedEditor.getLines()[1].baselineStart.y() - 686.0) < 0.01);
    QVERIFY(qAbs(changedEditor.getLines()[2].baselineStart.y() - 672.0) < 0.01);
}

void PageTextEditTest::positionedPartsOfArray()
{
    // Values of a calculation grid written by a single TJ operator, words separated by kerning
    const PDFDocument document = createDocument({ { "BT /F1 10 Tf 72 700 Td [(0.1) -3000 (0.2) -3000 (0.3)] TJ ET\n"
                                                    "BT /F1 10 Tf 72 600 Td [(Hello) -333 (W) 80 (orld)] TJ ET\n", false } });

    PDFPageTextEditor editor(&document, 0);
    QCOMPARE(getLineTexts(&document, 0), QStringList({ "0.1", "0.2", "0.3", "Hello World" }));
    const std::vector<PDFPageTextLine> lines = editor.getLines();

    PDFPageTextEditor::Result result = editor.replaceText({ { 1, "12.75", PDFPageTextEditor::Alignment::Left },
                                                            { 3, "Hello Plans", PDFPageTextEditor::Alignment::Left } });
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    QCOMPARE(getLineTexts(result.document.data(), 0), QStringList({ "0.1", "12.75", "0.3", "Hello Plans" }));

    // Other values stay at their places
    PDFPageTextEditor changedEditor(result.document.data(), 0);
    const std::vector<PDFPageTextLine>& changedLines = changedEditor.getLines();
    for (size_t i : { size_t(0), size_t(1), size_t(2), size_t(3) })
    {
        QVERIFY2(QLineF(changedLines[i].baselineStart, lines[i].baselineStart).length() < 0.01, qPrintable(QString::number(i)));
    }

    // Removal of a value keeps the others in place too
    PDFPageTextEditor::Result removeResult = editor.replaceLineText(0, QString());
    QVERIFY2(removeResult.success, qPrintable(removeResult.errorMessage));
    PDFPageTextEditor removedEditor(removeResult.document.data(), 0);
    QCOMPARE(getLineTexts(removeResult.document.data(), 0), QStringList({ "0.2", "0.3", "Hello World" }));
    QVERIFY(QLineF(removedEditor.getLines()[0].baselineStart, lines[1].baselineStart).length() < 0.01);

    // Fallback font inside of the array (the array is split)
    PDFPageTextEditor::Result fallbackResult = editor.replaceLineText(1, QString::fromUtf8("0.2 \xe2\x82\xac"));
    QVERIFY2(fallbackResult.success, qPrintable(fallbackResult.errorMessage));
    QCOMPARE(getLineTexts(fallbackResult.document.data(), 0), QStringList({ "0.1", QString::fromUtf8("0.2 \xe2\x82\xac"), "0.3", "Hello World" }));
    PDFPageTextEditor fallbackEditor(fallbackResult.document.data(), 0);
    QVERIFY(QLineF(fallbackEditor.getLines()[2].baselineStart, lines[2].baselineStart).length() < 0.01);
}

void PageTextEditTest::textAfterInlineImage()
{
    const PDFDocument document = createDocument({ { "q 10 0 0 10 50 50 cm BI /W 2 /H 1 /BPC 8 /CS /G ID \x80\xff EI Q\nBT /F1 12 Tf 72 700 Td (After image) Tj ET\n", false } });

    PDFPageTextEditor editor(&document, 0);
    QCOMPARE(editor.getLines().size(), size_t(1));
    QVERIFY2(editor.getLines().front().isEditable, qPrintable(editor.getLines().front().notEditableReason));

    PDFPageTextEditor::Result result = editor.replaceLineText(0, "Changed");
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    QCOMPARE(getLineTexts(result.document.data(), 0), QStringList({ "Changed" }));
    QVERIFY(getPageContent(result.document.data(), 0).contains("ID \x80\xff EI"));
}

void PageTextEditTest::emptyTextRemovesLine()
{
    const PDFDocument document = createDocument({ { "BT /F1 12 Tf 72 700 Td (Keep) Tj 0 -20 Td (Remove me) Tj ET\n", false } });

    PDFPageTextEditor editor(&document, 0);
    PDFPageTextEditor::Result result = editor.replaceLineText(1, QString());
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    QCOMPARE(getLineTexts(result.document.data(), 0), QStringList({ "Keep" }));
}

void PageTextEditTest::invisibleTextIsNotEditable()
{
    // AutoCAD draws the letters of the SHX fonts as lines and writes the text invisible over them
    const PDFDocument document = createDocument({ { "BT /F1 12 Tf 3 Tr 72 700 Td (LOT A) Tj ET\nBT /F1 12 Tf 0 Tr 72 600 Td (LOT A visible) Tj ET\n", false } });

    PDFPageTextEditor editor(&document, 0);
    QCOMPARE(editor.getLines().size(), size_t(2));
    QVERIFY(!editor.getLines()[0].isEditable);
    QVERIFY(!editor.getLines()[0].notEditableReason.isEmpty());
    QVERIFY(editor.getLines()[1].isEditable);

    PDFPageTextEditor::Result result = editor.replaceLineText(0, "LOT B");
    QVERIFY(!result.success);

    PDFInteger replaced = 0;
    result = PDFPageTextEditor::replaceAll(&document, { }, "LOT A", "LOT B", Qt::CaseSensitive, false, &replaced, nullptr);
    QVERIFY(result.success);
    QCOMPARE(replaced, PDFInteger(1));
    QCOMPARE(getLineTexts(result.document.data(), 0), QStringList({ "LOT A", "LOT B visible" }));
}

void PageTextEditTest::embeddedSubsetKeepsFont()
{
    const PDFDocument document = createSubsetFontDocument("Hello World 2025");
    PDFPageTextEditor editor(&document, 0);
    const PDFInteger lineIndex = findLine(editor, "Hello World 2025");
    QVERIFY2(lineIndex >= 0, qPrintable(getLineTexts(&document, 0).join('|')));
    const PDFPageTextLine line = editor.getLines()[lineIndex];

    // Only characters of the subset are used
    PDFPageTextEditor::Result result = editor.replaceLineText(lineIndex, "World Hello 2052");
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    QVERIFY(result.fallbackLines.empty());

    PDFPageTextEditor changedEditor(result.document.data(), 0);
    const PDFInteger changedIndex = findLine(changedEditor, "World Hello 2052");
    QVERIFY2(changedIndex >= 0, qPrintable(getLineTexts(result.document.data(), 0).join('|')));
    const PDFPageTextLine& changedLine = changedEditor.getLines()[changedIndex];
    QCOMPARE(changedLine.fontName, line.fontName);
    QVERIFY(QLineF(changedLine.baselineStart, line.baselineStart).length() < 0.01);
    QVERIFY(qAbs(changedLine.fontHeight - line.fontHeight) < 0.01);
}

void PageTextEditTest::embeddedSubsetFallback()
{
    const PDFDocument document = createSubsetFontDocument("Hello World");
    PDFPageTextEditor editor(&document, 0);
    const PDFInteger lineIndex = findLine(editor, "Hello World");
    QVERIFY(lineIndex >= 0);
    const PDFPageTextLine line = editor.getLines()[lineIndex];

    // 'Z', 'b', 'a' are not in the subset
    PDFPageTextEditor::Result result = editor.replaceLineText(lineIndex, "Hello Zebra");
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    QCOMPARE(result.fallbackLines.size(), size_t(1));
    QVERIFY(result.missingCharacters.contains('Z'));
    QVERIFY(result.missingCharacters.contains('b'));
    QVERIFY(result.missingCharacters.contains('a'));
    // The font of the subset is installed (registered by the test), so it is embedded again
    QCOMPARE(result.fallbackFontName, QString("Liberation Sans"));

    PDFPageTextEditor changedEditor(result.document.data(), 0);
    const PDFInteger changedIndex = findLine(changedEditor, "Hello Zebra");
    QVERIFY2(changedIndex >= 0, qPrintable(getLineTexts(result.document.data(), 0).join('|')));
    const PDFPageTextLine& changedLine = changedEditor.getLines()[changedIndex];
    QVERIFY(changedLine.fontName.startsWith("LiberationSans"));
    QVERIFY(QLineF(changedLine.baselineStart, line.baselineStart).length() < 0.01);
    QVERIFY(qAbs(changedLine.fontHeight - line.fontHeight) < 0.01);
}

void PageTextEditTest::notRepresentableCharacters()
{
    const PDFDocument document = createSubsetFontDocument("Hello World");
    PDFPageTextEditor editor(&document, 0);
    const PDFInteger lineIndex = findLine(editor, "Hello World");
    QVERIFY(lineIndex >= 0);

    PDFPageTextEditor::Result result = editor.replaceLineText(lineIndex, QString::fromUtf8("Hello \xe4\xb8\xad"));
    QVERIFY(!result.success);
    QVERIFY(!result.document);
    QVERIFY(!result.errorMessage.isEmpty());
}

void PageTextEditTest::formXObjectIsCopied()
{
    const QByteArray formContent = "BT /F1 10 Tf 450 60 Td (TITLE BLOCK: LOT A) Tj ET\n";
    const PDFDocument document = createDocument({ { "q /Fm1 Do Q\nBT /F1 12 Tf 72 700 Td (Page one) Tj ET\n", true },
                                                  { "q /Fm1 Do Q\n", true } }, formContent);

    PDFPageTextEditor editor(&document, 0);
    QCOMPARE(getLineTexts(&document, 0), QStringList({ "TITLE BLOCK: LOT A", "Page one" }));
    const PDFInteger lineIndex = findLine(editor, "TITLE BLOCK: LOT A");
    QVERIFY(lineIndex >= 0);
    QVERIFY2(editor.getLines()[lineIndex].isEditable, qPrintable(editor.getLines()[lineIndex].notEditableReason));

    PDFPageTextEditor::Result result = editor.replaceLineText(lineIndex, "TITLE BLOCK: LOT B");
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    QCOMPARE(getLineTexts(result.document.data(), 0), QStringList({ "TITLE BLOCK: LOT B", "Page one" }));

    // Other page uses the original form
    QCOMPARE(getLineTexts(result.document.data(), 1), QStringList({ "TITLE BLOCK: LOT A" }));

    // Page content is not changed, only the resources of the page
    QCOMPARE(getPageContent(result.document.data(), 0), getPageContent(&document, 0));
}

void PageTextEditTest::formPaintedSeveralTimes()
{
    // Revision tag, which is a form painted three times on the page
    const QByteArray formContent = "BT /F1 10 Tf 40 60 Td (REV A) Tj ET\nBT /F1 10 Tf 40 20 Td (REV A NOTE) Tj ET\n";
    const PDFDocument document = createDocument({ { "q /Fm1 Do Q q 1 0 0 1 200 0 cm /Fm1 Do Q q 1 0 0 1 200 300 cm /Fm1 Do Q\n", true } }, formContent);
    QCOMPARE(getLineTexts(&document, 0).count("REV A"), 3);

    PDFInteger replaced = 0;
    PDFInteger fallbacks = 0;
    PDFPageTextEditor::Result result = PDFPageTextEditor::replaceAll(&document, { }, "REV A", "REV 10", Qt::CaseSensitive, true, &replaced, &fallbacks);
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    QVERIFY(result.document);
    QStringList texts = getLineTexts(result.document.data(), 0);
    QCOMPARE(texts.count("REV 10"), 3);
    QCOMPARE(texts.count("REV 10 NOTE"), 3);
    QCOMPARE(texts.size(), 6);
    QCOMPARE(replaced, PDFInteger(6));

    // Shorter and empty text
    result = PDFPageTextEditor::replaceAll(&document, { }, "REV A", "R", Qt::CaseSensitive, true, &replaced, &fallbacks);
    QVERIFY(result.success && result.document);
    texts = getLineTexts(result.document.data(), 0);
    QCOMPARE(texts.count("R"), 3);
    QCOMPARE(texts.count("R NOTE"), 3);

    // Only one text of the form can't be two texts, nothing is changed
    PDFPageTextEditor editor(&document, 0);
    std::vector<size_t> lineIndices;
    for (size_t i = 0; i < editor.getLines().size(); ++i)
    {
        if (editor.getLines()[i].text == "REV A")
        {
            lineIndices.push_back(i);
        }
    }
    QCOMPARE(lineIndices.size(), size_t(3));
    result = editor.replaceText({ { lineIndices[0], "REV B", PDFPageTextEditor::Alignment::Left }, { lineIndices[1], "REV C", PDFPageTextEditor::Alignment::Left } });
    QVERIFY(!result.success);
    QVERIFY(!result.document);
    QVERIFY(!result.errorMessage.isEmpty());
}

void PageTextEditTest::replaceAll()
{
    const PDFDocument document = createDocument({ { "BT /F1 10 Tf 72 700 Td (Project: Lot A) Tj 0 -14 Td (Lot AB parking) Tj ET\n", false },
                                                  { "BT /F1 10 Tf 72 700 Td (PROJECT: LOT A) Tj ET\n", false },
                                                  { "BT /F1 10 Tf 72 700 Td (Nothing here) Tj ET\n", false } });

    PDFInteger replaced = 0;
    PDFInteger fallbacks = 0;
    PDFPageTextEditor::Result result = PDFPageTextEditor::replaceAll(&document, { }, "Lot A", "Lot B", Qt::CaseInsensitive, true, &replaced, &fallbacks);
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    QCOMPARE(replaced, PDFInteger(2));
    QCOMPARE(fallbacks, PDFInteger(0));
    QCOMPARE(getLineTexts(result.document.data(), 0), QStringList({ "Project: Lot B", "Lot AB parking" }));
    QCOMPARE(getLineTexts(result.document.data(), 1), QStringList({ "PROJECT: Lot B" }));
    QCOMPARE(getLineTexts(result.document.data(), 2), QStringList({ "Nothing here" }));

    // Case sensitive, not whole words, only the second page
    result = PDFPageTextEditor::replaceAll(&document, { 0 }, "Lot A", "Lot C", Qt::CaseSensitive, false, &replaced, &fallbacks);
    QVERIFY(result.success);
    QCOMPARE(replaced, PDFInteger(2));
    QCOMPARE(getLineTexts(result.document.data(), 0), QStringList({ "Project: Lot C", "Lot CB parking" }));
    QCOMPARE(getLineTexts(result.document.data(), 1), QStringList({ "PROJECT: LOT A" }));

    // Nothing found
    result = PDFPageTextEditor::replaceAll(&document, { }, "Building 7", "Building 8", Qt::CaseInsensitive, false, &replaced, &fallbacks);
    QVERIFY(result.success);
    QVERIFY(!result.document);
    QCOMPARE(replaced, PDFInteger(0));
}

void PageTextEditTest::replaceInString()
{
    QString text = "Type A1, type a1 and TYPE A12";
    QCOMPARE(PDFPageTextEditor::replaceInString(text, "type a1", "Type B2", Qt::CaseInsensitive, true), PDFInteger(2));
    QCOMPARE(text, QString("Type B2, Type B2 and TYPE A12"));

    text = "a.b a.b";
    QCOMPARE(PDFPageTextEditor::replaceInString(text, "a.b", "\\1", Qt::CaseSensitive, false), PDFInteger(2));
    QCOMPARE(text, QString("\\1 \\1"));

    text = "abc";
    QCOMPARE(PDFPageTextEditor::replaceInString(text, QString(), "x", Qt::CaseSensitive, false), PDFInteger(0));
    QCOMPARE(text, QString("abc"));
}

void PageTextEditTest::writtenAndReadBack()
{
    const PDFDocument subsetDocument = createSubsetFontDocument("Hello World");
    PDFPageTextEditor editor(&subsetDocument, 0);
    const PDFInteger lineIndex = findLine(editor, "Hello World");
    QVERIFY(lineIndex >= 0);
    PDFPageTextEditor::Result result = editor.replaceLineText(lineIndex, "Hello Zebra");
    QVERIFY(result.success);

    const PDFDocument document = read(write(*result.document));
    PDFPageTextEditor readEditor(&document, 0);
    QVERIFY(findLine(readEditor, "Hello Zebra") >= 0);

    // Second change of the line written by the fallback font
    const PDFInteger readIndex = findLine(readEditor, "Hello Zebra");
    PDFPageTextEditor::Result secondResult = readEditor.replaceLineText(readIndex, "Hello Zebras");
    QVERIFY2(secondResult.success, qPrintable(secondResult.errorMessage));
    QVERIFY(secondResult.fallbackLines.empty());
    QVERIFY(findLine(PDFPageTextEditor(secondResult.document.data(), 0), "Hello Zebras") >= 0);
}

/// Widget with the tool manager, connected as in the application
struct EditTextFixture
{
    PDFDocumentPointer document;
    PDFCMSManager cms{ nullptr };
    PDFProgress progress{ nullptr };
    PDFWidget widget{ &cms, RendererEngine::QPainter, nullptr };
    std::array<QAction, 10> actions;
    PDFToolManager tools{ widget.getDrawWidgetProxy(),
        { &actions[0], &actions[1], &actions[2], &actions[3], &actions[4], &actions[5],
          &actions[6], &actions[7], &actions[8], &actions[9] }, nullptr, &widget };
    QAction editTextAction;
    PDFEditPageTextTool* tool = nullptr;
    int modificationCount = 0;

    explicit EditTextFixture(PDFDocument initialDocument) :
        document(new PDFDocument(std::move(initialDocument)))
    {
        widget.resize(800, 800);
        widget.getDrawWidget()->getWidget()->resize(800, 800);
        widget.setToolManager(&tools);
        widget.getDrawWidgetProxy()->setProgress(&progress);

        editTextAction.setCheckable(true);
        tool = new PDFEditPageTextTool(widget.getDrawWidgetProxy(), &tools, &editTextAction, &widget);
        tools.addTool(tool);
        apply(PDFModifiedDocument(document, nullptr));

        QObject::connect(&tools, &PDFToolManager::documentModified, &tools, [this](PDFModifiedDocument modified)
        {
            ++modificationCount;
            document = modified;
            apply(PDFModifiedDocument(document, nullptr, modified.getFlags()));
        });
    }

    ~EditTextFixture()
    {
        tools.setDocument(PDFModifiedDocument());
        widget.setDocument(PDFModifiedDocument(), {});
        widget.setToolManager(nullptr);
    }

    void apply(PDFModifiedDocument modified)
    {
        widget.setDocument(modified, {});
        tools.setDocument(modified);
    }

    /// Widget position of the point of the page
    QPoint toWidget(PDFInteger pageIndex, QPointF pagePoint) const
    {
        const PDFWidgetSnapshot snapshot = widget.getDrawWidgetProxy()->getSnapshot();
        const PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(pageIndex);
        return item ? item->pageToDeviceMatrix.map(pagePoint).toPoint() : QPoint();
    }

    void click(QPoint position, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QWidget* target = widget.getDrawWidget()->getWidget();
        QMouseEvent move(QEvent::MouseMove, position, target->mapToGlobal(position), Qt::NoButton, Qt::NoButton, modifiers);
        QCoreApplication::sendEvent(target, &move);
        QMouseEvent press(QEvent::MouseButtonPress, position, target->mapToGlobal(position), Qt::LeftButton, Qt::LeftButton, modifiers);
        QCoreApplication::sendEvent(target, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, position, target->mapToGlobal(position), Qt::LeftButton, Qt::NoButton, modifiers);
        QCoreApplication::sendEvent(target, &release);
    }
};

void PageTextEditTest::toolEditsTextInPlace()
{
    EditTextFixture fixture(createDocument({ { "BT /F1 24 Tf 72 700 Td (Hello World) Tj ET\n", false } }));
    fixture.editTextAction.trigger();
    QVERIFY(fixture.tool->isActive());

    fixture.click(fixture.toWidget(0, QPointF(100, 708)));
    QLineEdit* lineEdit = fixture.tool->getLineEdit();
    QVERIFY(lineEdit);
    QCOMPARE(lineEdit->text(), QString("Hello World"));

    lineEdit->setText("Hello Plan");
    QTest::keyClick(lineEdit, Qt::Key_Return);

    QCOMPARE(fixture.modificationCount, 1);
    QVERIFY(!fixture.tool->getLineEdit());
    QCOMPARE(getLineTexts(fixture.document.data(), 0), QStringList({ "Hello Plan" }));
    QVERIFY(fixture.tool->isActive());

    // Click on the changed line opens it again (the page is analyzed again)
    fixture.click(fixture.toWidget(0, QPointF(100, 708)));
    QVERIFY(fixture.tool->getLineEdit());
    QCOMPARE(fixture.tool->getLineEdit()->text(), QString("Hello Plan"));

    // Right alignment from the editor
    fixture.tool->setAlignment(PDFPageTextEditor::Alignment::Right);
    fixture.tool->getLineEdit()->setText("Hi Plan");
    QVERIFY(fixture.tool->commitEdit());
    QCOMPARE(getLineTexts(fixture.document.data(), 0), QStringList({ "Hi Plan" }));
    QCOMPARE(fixture.modificationCount, 2);

    // Click outside of the text does not open the editor
    fixture.click(fixture.toWidget(0, QPointF(300, 300)));
    QVERIFY(!fixture.tool->getLineEdit());
}

void PageTextEditTest::toolEscapeCancels()
{
    EditTextFixture fixture(createDocument({ { "BT /F1 24 Tf 72 700 Td (Hello World) Tj ET\n", false } }));
    fixture.editTextAction.trigger();

    QVERIFY(fixture.tool->beginEdit(0, 0));
    QLineEdit* lineEdit = fixture.tool->getLineEdit();
    QVERIFY(lineEdit);
    lineEdit->setText("Changed");
    QTest::keyClick(lineEdit, Qt::Key_Escape);

    QVERIFY(!fixture.tool->getLineEdit());
    QCOMPARE(fixture.modificationCount, 0);
    QCOMPARE(getLineTexts(fixture.document.data(), 0), QStringList({ "Hello World" }));

    // Deactivation of the tool writes the text being edited
    QVERIFY(fixture.tool->beginEdit(0, 0));
    fixture.tool->getLineEdit()->setText("Written");
    fixture.editTextAction.trigger();
    QVERIFY(!fixture.tool->isActive());
    QCOMPARE(fixture.modificationCount, 1);
    QCOMPARE(getLineTexts(fixture.document.data(), 0), QStringList({ "Written" }));
}

static const QByteArray PARAGRAPH_CONTENT =
        "BT /F1 14 Tf 72 740 Td (LUMINAIRE SPECIFICATION) Tj ET\n"
        "BT /F1 10 Tf 72 700 Td (The luminaire shall be a full cutoff LED area light with a) Tj 0 -12 Td (die cast aluminum housing, a bronze finish and a type IV) Tj "
        "0 -12 Td (distribution.) Tj 0 -30 Td (NOTES FOLLOW) Tj ET\n"
        "BT /F1 10 Tf 400 700 Td (120V) Tj 0 -12 Td (277V) Tj ET\n";

PDFInteger PageTextEditTest::findParagraph(const PDFPageTextEditor& editor, const QString& text)
{
    const std::vector<PDFPageTextEditor::Paragraph>& paragraphs = editor.getParagraphs();
    for (size_t i = 0; i < paragraphs.size(); ++i)
    {
        if (paragraphs[i].text == text)
        {
            return PDFInteger(i);
        }
    }
    return -1;
}

void PageTextEditTest::checkParagraphLines(const PDFPageTextEditor& editor, const QStringList& texts, QPointF start, PDFReal spacing, PDFReal width)
{
    // Lines of the text are placed from the start downwards and they fit into the width
    for (const QString& text : texts)
    {
        const PDFInteger lineIndex = findLine(editor, text);
        QVERIFY2(lineIndex >= 0, qPrintable(text));
    }

    for (int i = 0; i < texts.size(); ++i)
    {
        const PDFPageTextLine& line = editor.getLines()[findLine(editor, texts[i])];
        QVERIFY2(qAbs(line.baselineStart.y() - (start.y() - spacing * i)) < 0.01, qPrintable(QString("%1: %2").arg(texts[i]).arg(line.baselineStart.y())));
        QVERIFY2(line.baselineEnd.x() - start.x() <= width + 0.01, qPrintable(texts[i]));
    }
}

void PageTextEditTest::paragraphsAreDetected()
{
    const PDFDocument document = createDocument({ { PARAGRAPH_CONTENT, false } });
    PDFPageTextEditor editor(&document, 0);

    const QString paragraphText = "The luminaire shall be a full cutoff LED area light with a die cast aluminum housing, a bronze finish and a type IV distribution.";
    const PDFInteger paragraphIndex = findParagraph(editor, paragraphText);
    QVERIFY(paragraphIndex >= 0);

    const PDFPageTextEditor::Paragraph& paragraph = editor.getParagraphs()[paragraphIndex];
    QCOMPARE(paragraph.lineIndices.size(), size_t(3));
    QVERIFY(paragraph.isEditable);
    QCOMPARE(paragraph.alignment, PDFPageTextEditor::Alignment::Left);
    QVERIFY(qAbs(paragraph.lineSpacing - 12.0) < 0.01);
    QVERIFY(paragraph.width > 200.0);
    for (size_t lineIndex : paragraph.lineIndices)
    {
        QCOMPARE(editor.getParagraphOfLine(lineIndex), paragraphIndex);
    }

    // Bounding polygon covers all lines
    const QRectF rect = paragraph.boundingPolygon.boundingRect();
    QVERIFY(rect.top() < 676.0 - 2.0 && rect.bottom() > 700.0 + 7.0);

    // Heading (other size), the note after a gap and the cells of a table are separate
    for (const QString& text : { QString("LUMINAIRE SPECIFICATION"), QString("NOTES FOLLOW"), QString("120V"), QString("277V") })
    {
        const PDFInteger index = findParagraph(editor, text);
        QVERIFY2(index >= 0, qPrintable(text));
        QCOMPARE(editor.getParagraphs()[index].lineIndices.size(), size_t(1));
    }
    QCOMPARE(editor.getParagraphs().size(), size_t(5));
}

void PageTextEditTest::paragraphIsReflowed()
{
    const PDFDocument document = createDocument({ { PARAGRAPH_CONTENT, false } });
    PDFPageTextEditor editor(&document, 0);
    const PDFInteger paragraphIndex = findParagraph(editor, "The luminaire shall be a full cutoff LED area light with a die cast aluminum housing, a bronze finish and a type IV distribution.");
    QVERIFY(paragraphIndex >= 0);
    const PDFReal width = editor.getParagraphs()[paragraphIndex].width;

    // Longer text - more lines, the text after the paragraph stays at its place
    const QString longerText = "The luminaire shall be a full cutoff LED area light with a die cast aluminum housing, a dark bronze polyester powder coat finish, "
                               "a type IV distribution, a 4000 K color temperature and an integral photocell.";
    PDFPageTextEditor::Result result = editor.replaceParagraphText(size_t(paragraphIndex), longerText, PDFPageTextEditor::Alignment::Left);
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    QVERIFY(result.document);
    QVERIFY(result.fallbackLines.empty());

    PDFPageTextEditor changedEditor(result.document.data(), 0);
    const PDFInteger changedIndex = findParagraph(changedEditor, longerText);
    QVERIFY2(changedIndex >= 0, qPrintable(getLineTexts(result.document.data(), 0).join(" | ")));
    const PDFPageTextEditor::Paragraph& changedParagraph = changedEditor.getParagraphs()[changedIndex];
    QVERIFY(changedParagraph.lineIndices.size() >= 4);

    QStringList lineTexts;
    for (size_t lineIndex : changedParagraph.lineIndices)
    {
        lineTexts << changedEditor.getLines()[lineIndex].text;
    }
    checkParagraphLines(changedEditor, lineTexts, QPointF(72, 700), 12.0, width);

    // Text after the paragraph (Td relative to the line matrix) and the other text objects stay
    const PDFPageTextLine& notes = changedEditor.getLines()[findLine(changedEditor, "NOTES FOLLOW")];
    QVERIFY(qAbs(notes.baselineStart.x() - 72.0) < 0.01);
    QVERIFY(qAbs(notes.baselineStart.y() - 646.0) < 0.01);
    const PDFPageTextLine& cell = changedEditor.getLines()[findLine(changedEditor, "277V")];
    QVERIFY(qAbs(cell.baselineStart.x() - 400.0) < 0.01);
    QVERIFY(qAbs(cell.baselineStart.y() - 688.0) < 0.01);

    // Shorter text - a single line
    PDFPageTextEditor::Result shorterResult = editor.replaceParagraphText(size_t(paragraphIndex), "Full cutoff LED area light.", PDFPageTextEditor::Alignment::Left);
    QVERIFY2(shorterResult.success, qPrintable(shorterResult.errorMessage));
    PDFPageTextEditor shorterEditor(shorterResult.document.data(), 0);
    QCOMPARE(getLineTexts(shorterResult.document.data(), 0), QStringList({ "LUMINAIRE SPECIFICATION", "Full cutoff LED area light.", "NOTES FOLLOW", "120V", "277V" }));
    QVERIFY(qAbs(shorterEditor.getLines()[1].baselineStart.y() - 700.0) < 0.01);
    QVERIFY(qAbs(shorterEditor.getLines()[2].baselineStart.y() - 646.0) < 0.01);

    // New lines start a new line, empty lines make a gap
    PDFPageTextEditor::Result breakResult = editor.replaceParagraphText(size_t(paragraphIndex), "Type A1\n\nType B2", PDFPageTextEditor::Alignment::Left);
    QVERIFY2(breakResult.success, qPrintable(breakResult.errorMessage));
    PDFPageTextEditor breakEditor(breakResult.document.data(), 0);
    checkParagraphLines(breakEditor, { "Type A1" }, QPointF(72, 700), 12.0, width);
    checkParagraphLines(breakEditor, { "Type B2" }, QPointF(72, 676), 12.0, width);

    // Empty text removes the paragraph
    PDFPageTextEditor::Result removeResult = editor.replaceParagraphText(size_t(paragraphIndex), QString(), PDFPageTextEditor::Alignment::Left);
    QVERIFY2(removeResult.success, qPrintable(removeResult.errorMessage));
    QCOMPARE(getLineTexts(removeResult.document.data(), 0), QStringList({ "LUMINAIRE SPECIFICATION", "NOTES FOLLOW", "120V", "277V" }));
    QVERIFY(qAbs(PDFPageTextEditor(removeResult.document.data(), 0).getLines()[1].baselineStart.y() - 646.0) < 0.01);

    // The same text does not change the document
    PDFPageTextEditor::Result sameResult = editor.replaceParagraphText(size_t(paragraphIndex), editor.getParagraphs()[paragraphIndex].text, PDFPageTextEditor::Alignment::Left);
    QVERIFY(sameResult.success);
    QVERIFY(!sameResult.document);

    // Written and read back
    const PDFDocument readDocument = read(write(*result.document));
    QVERIFY(findParagraph(PDFPageTextEditor(&readDocument, 0), longerText) >= 0);
}

void PageTextEditTest::paragraphAlignmentAndWidth()
{
    const PDFDocument document = createDocument({ { PARAGRAPH_CONTENT, false } });
    PDFPageTextEditor editor(&document, 0);
    const PDFInteger paragraphIndex = findParagraph(editor, "The luminaire shall be a full cutoff LED area light with a die cast aluminum housing, a bronze finish and a type IV distribution.");
    QVERIFY(paragraphIndex >= 0);
    const PDFPageTextEditor::Paragraph paragraph = editor.getParagraphs()[paragraphIndex];

    // Centered lines
    PDFPageTextEditor::Result result = editor.replaceParagraphText(size_t(paragraphIndex), paragraph.text, PDFPageTextEditor::Alignment::Center, paragraph.width);
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    PDFPageTextEditor centeredEditor(result.document.data(), 0);
    const PDFInteger centeredIndex = findParagraph(centeredEditor, paragraph.text);
    QVERIFY(centeredIndex >= 0);
    QCOMPARE(centeredEditor.getParagraphs()[centeredIndex].alignment, PDFPageTextEditor::Alignment::Center);
    const PDFReal center = 72.0 + paragraph.width * 0.5;
    for (size_t lineIndex : centeredEditor.getParagraphs()[centeredIndex].lineIndices)
    {
        const PDFPageTextLine& line = centeredEditor.getLines()[lineIndex];
        QVERIFY(qAbs((line.baselineStart.x() + line.baselineEnd.x()) * 0.5 - center) < 0.05);
    }

    // Right aligned
    PDFPageTextEditor::Result rightResult = editor.replaceParagraphText(size_t(paragraphIndex), paragraph.text, PDFPageTextEditor::Alignment::Right, paragraph.width);
    QVERIFY2(rightResult.success, qPrintable(rightResult.errorMessage));
    PDFPageTextEditor rightEditor(rightResult.document.data(), 0);
    const PDFInteger rightIndex = findParagraph(rightEditor, paragraph.text);
    QVERIFY(rightIndex >= 0);
    for (size_t lineIndex : rightEditor.getParagraphs()[rightIndex].lineIndices)
    {
        QVERIFY(qAbs(rightEditor.getLines()[lineIndex].baselineEnd.x() - (72.0 + paragraph.width)) < 0.05);
    }

    // Narrower width - more lines
    PDFPageTextEditor::Result narrowResult = editor.replaceParagraphText(size_t(paragraphIndex), paragraph.text, PDFPageTextEditor::Alignment::Left, 120.0);
    QVERIFY2(narrowResult.success, qPrintable(narrowResult.errorMessage));
    PDFPageTextEditor narrowEditor(narrowResult.document.data(), 0);
    const PDFInteger narrowIndex = findParagraph(narrowEditor, paragraph.text);
    QVERIFY(narrowIndex >= 0);
    QVERIFY(narrowEditor.getParagraphs()[narrowIndex].lineIndices.size() > paragraph.lineIndices.size());
    QVERIFY(narrowEditor.getParagraphs()[narrowIndex].width <= 120.01);
}

void PageTextEditTest::paragraphOfQuoteOperatorsAndJustifiedText()
{
    // Lines written by the ' operator, justified by the word spacing (the following
    // text is moved by T* and must stay at its place)
    const PDFDocument document = createDocument({ { "BT /F1 10 Tf 12 TL 72 700 Td 1.5 Tw (The fixture shall be mounted on a square steel pole) Tj "
                                                    "0.8 Tw (with a concrete base and anchor bolts as shown on) ' 0 Tw (the detail.) ' (NEXT LINE) ' ET\n", false } });
    PDFPageTextEditor editor(&document, 0);
    const QString text = "The fixture shall be mounted on a square steel pole with a concrete base and anchor bolts as shown on the detail.";
    const PDFInteger paragraphIndex = findParagraph(editor, text);
    QVERIFY2(paragraphIndex >= 0, qPrintable(getLineTexts(&document, 0).join(" | ")));
    QCOMPARE(editor.getParagraphs()[paragraphIndex].lineIndices.size(), size_t(3));

    const QString newText = "The fixture shall be mounted on a round tapered aluminum pole with a concrete base and stainless steel anchor bolts as shown on the detail.";
    PDFPageTextEditor::Result result = editor.replaceParagraphText(size_t(paragraphIndex), newText, PDFPageTextEditor::Alignment::Left);
    QVERIFY2(result.success, qPrintable(result.errorMessage));

    PDFPageTextEditor changedEditor(result.document.data(), 0);
    QVERIFY2(findParagraph(changedEditor, newText) >= 0, qPrintable(getLineTexts(result.document.data(), 0).join(" | ")));
    const PDFPageTextLine& next = changedEditor.getLines()[findLine(changedEditor, "NEXT LINE")];
    QVERIFY(qAbs(next.baselineStart.x() - 72.0) < 0.01);
    QVERIFY(qAbs(next.baselineStart.y() - 664.0) < 0.01);
}

void PageTextEditTest::paragraphOfSubsetFontFallback()
{
    // Two lines of an embedded subset - characters outside of the subset write
    // the whole paragraph by a standard font
    QBuffer buffer;
    buffer.open(QIODevice::ReadWrite);
    {
        QPdfWriter writer(&buffer);
        writer.setPageSize(QPageSize(QPageSize::Letter));
        writer.setResolution(72);
        QPainter painter(&writer);
        static const int fontId = QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/liberation-fonts-ttf/LiberationSans-Regular.ttf"));
        const QStringList families = QFontDatabase::applicationFontFamilies(fontId);
        QFont font(!families.isEmpty() ? families.front() : QStringLiteral("Arial"));
        font.setPixelSize(12);
        painter.setFont(font);
        painter.drawText(QPointF(72, 100), QStringLiteral("Poles shall be painted dark bronze to match the"));
        painter.drawText(QPointF(72, 115), QStringLiteral("luminaires of the existing parking lot."));
    }
    const PDFDocument document = read(buffer.data());

    PDFPageTextEditor editor(&document, 0);
    const QString text = "Poles shall be painted dark bronze to match the luminaires of the existing parking lot.";
    const PDFInteger paragraphIndex = findParagraph(editor, text);
    QVERIFY2(paragraphIndex >= 0, qPrintable(getLineTexts(&document, 0).join(" | ")));
    QVERIFY(editor.getParagraphs()[paragraphIndex].isEditable);

    // Characters of the subset keep the embedded font
    const QString sameFontText = "Poles shall be painted bronze to match the luminaires of the parking lot.";
    PDFPageTextEditor::Result result = editor.replaceParagraphText(size_t(paragraphIndex), sameFontText, PDFPageTextEditor::Alignment::Left);
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    QVERIFY(result.fallbackLines.empty());
    PDFPageTextEditor sameFontEditor(result.document.data(), 0);
    QVERIFY2(findParagraph(sameFontEditor, sameFontText) >= 0, qPrintable(getLineTexts(result.document.data(), 0).join(" | ")));

    // "Q" and "Z" are not in the subset
    const QString fallbackText = "Poles shall be painted ZINC QUALITY bronze to match the luminaires of the existing parking lot.";
    PDFPageTextEditor::Result fallbackResult = editor.replaceParagraphText(size_t(paragraphIndex), fallbackText, PDFPageTextEditor::Alignment::Left);
    QVERIFY2(fallbackResult.success, qPrintable(fallbackResult.errorMessage));
    QCOMPARE(fallbackResult.fallbackLines.size(), size_t(2));
    QCOMPARE(fallbackResult.fallbackFontName, QString("Liberation Sans"));

    PDFPageTextEditor fallbackEditor(fallbackResult.document.data(), 0);
    const PDFInteger fallbackIndex = findParagraph(fallbackEditor, fallbackText);
    QVERIFY2(fallbackIndex >= 0, qPrintable(getLineTexts(fallbackResult.document.data(), 0).join(" | ")));
    for (size_t lineIndex : fallbackEditor.getParagraphs()[fallbackIndex].lineIndices)
    {
        QVERIFY(fallbackEditor.getLines()[lineIndex].fontName.startsWith("LiberationSans"));
    }
}

void PageTextEditTest::toolEditsParagraph()
{
    EditTextFixture fixture(createDocument({ { PARAGRAPH_CONTENT, false } }));
    fixture.editTextAction.trigger();

    // Click on the second line of the paragraph opens the whole paragraph
    fixture.click(fixture.toWidget(0, QPointF(100, 691)));
    QPlainTextEdit* paragraphEdit = fixture.tool->getParagraphEdit();
    QVERIFY(paragraphEdit);
    QVERIFY(!fixture.tool->getLineEdit());
    QCOMPARE(paragraphEdit->toPlainText(), QString("The luminaire shall be a full cutoff LED area light with a die cast aluminum housing, a bronze finish and a type IV distribution."));

    // Enter starts a new line, Ctrl + Enter writes the text
    paragraphEdit->setPlainText("Full cutoff LED area light.");
    QTextCursor cursor = paragraphEdit->textCursor();
    cursor.movePosition(QTextCursor::End);
    paragraphEdit->setTextCursor(cursor);
    QTest::keyClick(paragraphEdit, Qt::Key_Return);
    QTest::keyClicks(paragraphEdit, "Bronze");
    QCOMPARE(fixture.modificationCount, 0);
    QTest::keyClick(paragraphEdit, Qt::Key_Return, Qt::ControlModifier);

    QCOMPARE(fixture.modificationCount, 1);
    QVERIFY(!fixture.tool->getParagraphEdit());
    QCOMPARE(getLineTexts(fixture.document.data(), 0), QStringList({ "LUMINAIRE SPECIFICATION", "Full cutoff LED area light.", "Bronze", "NOTES FOLLOW", "120V", "277V" }));

    // Alt + click edits a single line of a paragraph
    EditTextFixture lineFixture(createDocument({ { PARAGRAPH_CONTENT, false } }));
    lineFixture.editTextAction.trigger();
    lineFixture.click(lineFixture.toWidget(0, QPointF(100, 691)), Qt::AltModifier);
    QVERIFY(lineFixture.tool->getLineEdit());
    QVERIFY(!lineFixture.tool->getParagraphEdit());
    QCOMPARE(lineFixture.tool->getLineEdit()->text(), QString("die cast aluminum housing, a bronze finish and a type IV"));

    // Escape cancels the paragraph
    lineFixture.tool->cancelEdit();
    QVERIFY(lineFixture.tool->beginParagraphEdit(0, 1));
    QVERIFY(lineFixture.tool->getParagraphEdit());
    lineFixture.tool->getParagraphEdit()->setPlainText("Changed");
    QTest::keyClick(lineFixture.tool->getParagraphEdit(), Qt::Key_Escape);
    QVERIFY(!lineFixture.tool->getParagraphEdit());
    QCOMPARE(lineFixture.modificationCount, 0);

    // A cell of a table opens a line editor
    lineFixture.click(lineFixture.toWidget(0, QPointF(405, 703)));
    QVERIFY(lineFixture.tool->getLineEdit());
    QCOMPARE(lineFixture.tool->getLineEdit()->text(), QString("120V"));
    lineFixture.tool->cancelEdit();
}

void PageTextEditTest::systemFontForMissingCharacters()
{
    // Subset of Liberation Sans (registered in the application) lacks the characters -
    // the same font is embedded as a new subset, also for characters outside of WinAnsi
    const PDFDocument document = createSubsetFontDocument("Hello World");
    PDFPageTextEditor editor(&document, 0);
    const PDFInteger lineIndex = findLine(editor, "Hello World");
    QVERIFY(lineIndex >= 0);
    const PDFPageTextLine line = editor.getLines()[lineIndex];

    const QString text = QString::fromUtf8("Hello \xce\xa9 \xe2\x89\xa5 5");
    PDFPageTextEditor::Result result = editor.replaceLineText(size_t(lineIndex), text);
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    QCOMPARE(result.fallbackLines.size(), size_t(1));
    QCOMPARE(result.fallbackFontName, QString("Liberation Sans"));

    const PDFDocument readDocument = read(write(*result.document));
    PDFPageTextEditor changedEditor(&readDocument, 0);
    const PDFInteger changedIndex = findLine(changedEditor, text);
    QVERIFY2(changedIndex >= 0, qPrintable(getLineTexts(&readDocument, 0).join('|')));
    const PDFPageTextLine& changedLine = changedEditor.getLines()[changedIndex];
    QVERIFY(changedLine.fontName.startsWith("LiberationSans"));
    QVERIFY(changedLine.isEditable);
    QVERIFY(QLineF(changedLine.baselineStart, line.baselineStart).length() < 0.01);
    QVERIFY(qAbs(changedLine.fontHeight - line.fontHeight) < 0.01);

    // The changed line can be changed again by its new font
    PDFPageTextEditor::Result againResult = changedEditor.replaceLineText(size_t(changedIndex), QString::fromUtf8("Hello \xce\xa9"));
    QVERIFY2(againResult.success, qPrintable(againResult.errorMessage));
    QVERIFY(againResult.fallbackLines.empty());
}

void PageTextEditTest::bundledFontForCharactersOutsideOfStandardEncoding()
{
    // Helvetica (standard font, WinAnsi) can't write Omega - a font of the application
    // is embedded as a subset
    const PDFDocument document = createDocument({ { "BT /F1 12 Tf 72 700 Td (Output 5 Ohm) Tj ET\n", false } });
    PDFPageTextEditor editor(&document, 0);
    const QString text = QString::fromUtf8("Output 5 \xce\xa9");
    PDFPageTextEditor::Result result = editor.replaceLineText(0, text);
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    QCOMPARE(result.fallbackLines.size(), size_t(1));
    QVERIFY(!result.fallbackFontName.isEmpty());

    const PDFDocument readDocument = read(write(*result.document));
    QCOMPARE(getLineTexts(&readDocument, 0), QStringList({ text }));
    PDFPageTextEditor changedEditor(&readDocument, 0);
    QVERIFY(changedEditor.getLines().front().fontName != QString("Helvetica"));
    QVERIFY(qAbs(changedEditor.getLines().front().baselineStart.x() - 72.0) < 0.01);

    // WinAnsi characters still use the standard font
    PDFPageTextEditor::Result standardResult = editor.replaceLineText(0, QString::fromUtf8("Output 5 \xc2\xb1"));
    QVERIFY2(standardResult.success, qPrintable(standardResult.errorMessage));
}

void PageTextEditTest::textBoxIsAdded()
{
    const PDFDocument document = createDocument({ { "q 0 0 1 rg 100 100 50 50 re f\nBT /F1 12 Tf 72 700 Td (Existing) Tj ET\n1 0 0 1 10 10 cm\n", false } });

    PDFPageTextEditor::TextBox textBox;
    textBox.text = QString::fromUtf8("NOTE: Poles shall be painted dark bronze to match the existing luminaires.\nSee detail 3 \xe2\x80\x93 \xce\xa9");
    textBox.position = QPointF(72, 600);
    textBox.width = 180.0;
    textBox.fontSize = 10.0;
    textBox.color = QColor(200, 0, 0);

    PDFPageTextEditor::Result result = PDFPageTextEditor::addTextBox(&document, 0, textBox);
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    QVERIFY(result.document);
    QVERIFY(result.flags.testFlag(PDFModifiedDocument::PageContents));
    QVERIFY(!result.fallbackFontName.isEmpty());

    const PDFDocument readDocument = read(write(*result.document));
    PDFPageTextEditor editor(&readDocument, 0);

    // Existing text is not moved by the unbalanced q and cm of the content
    const PDFInteger existingIndex = findLine(editor, "Existing");
    QVERIFY(existingIndex >= 0);
    QVERIFY(qAbs(editor.getLines()[existingIndex].baselineStart.x() - 72.0) < 0.01);

    // Wrapped lines form a paragraph (a full line followed by a hard break can't
    // be told from a wrapped one, so the last line can be a part of it too)
    QCOMPARE(getLineTexts(&readDocument, 0), QStringList({ "Existing", "NOTE: Poles shall be painted dark", "bronze to match the existing luminaires.", QString::fromUtf8("See detail 3 \xe2\x80\x93 \xce\xa9") }));
    const PDFInteger paragraphIndex = editor.getParagraphOfLine(size_t(findLine(editor, "NOTE: Poles shall be painted dark")));
    QVERIFY(paragraphIndex >= 0);
    const PDFPageTextEditor::Paragraph& paragraph = editor.getParagraphs()[paragraphIndex];
    QVERIFY(paragraph.text.startsWith("NOTE: Poles shall be painted dark bronze to match the existing luminaires."));
    QVERIFY(paragraph.lineIndices.size() >= 2);
    QVERIFY(paragraph.width <= 180.01);
    QVERIFY(qAbs(paragraph.lineSpacing - 12.0) < 0.01);
    const PDFPageTextLine& firstLine = editor.getLines()[paragraph.lineIndices.front()];
    QVERIFY(qAbs(firstLine.baselineStart.x() - 72.0) < 0.01);
    QVERIFY(firstLine.baselineStart.y() < 600.0 && firstLine.baselineStart.y() > 590.0);
    QVERIFY(qAbs(firstLine.fontHeight - 10.0) < 0.01);
    QCOMPARE(firstLine.color.rgb(), QColor(200, 0, 0).rgb());

    // Added text is editable by the editor
    const QString newText = "NOTE: Poles shall be painted black.";
    PDFPageTextEditor::Result editResult = editor.replaceParagraphText(size_t(paragraphIndex), newText, PDFPageTextEditor::Alignment::Left);
    QVERIFY2(editResult.success, qPrintable(editResult.errorMessage));
    QVERIFY(findLine(PDFPageTextEditor(editResult.document.data(), 0), newText) >= 0);

    // Empty text changes nothing
    textBox.text = "  \n ";
    PDFPageTextEditor::Result emptyResult = PDFPageTextEditor::addTextBox(&document, 0, textBox);
    QVERIFY(emptyResult.success);
    QVERIFY(!emptyResult.document);
}

void PageTextEditTest::textBoxOnRotatedPage()
{
    PDFDocument document = createDocument({ { "BT /F1 12 Tf 72 700 Td (Existing) Tj ET\n", false } });
    {
        PDFDocumentModifier modifier(&document);
        const PDFObjectReference pageReference = document.getCatalog()->getPage(0)->getPageReference();
        PDFDictionaryBuilder pageDictionary(*document.getStorage().getDictionaryFromObject(document.getStorage().getObjectByReference(pageReference)));
        pageDictionary.setEntry(PDFInplaceOrMemoryString("Rotate"), PDFObject::createInteger(90));
        modifier.getBuilder()->setObject(pageReference, PDFObject::createDictionary(std::move(pageDictionary)));
        modifier.markReset();
        QVERIFY(modifier.finalize());
        document = read(write(*modifier.getDocument()));
    }

    PDFPageTextEditor::TextBox textBox;
    textBox.text = "SHEET LT-1";
    textBox.position = QPointF(500, 500);
    PDFPageTextEditor::Result result = PDFPageTextEditor::addTextBox(&document, 0, textBox);
    QVERIFY2(result.success, qPrintable(result.errorMessage));

    PDFPageTextEditor editor(result.document.data(), 0);
    const PDFInteger lineIndex = findLine(editor, "SHEET LT-1");
    QVERIFY(lineIndex >= 0);

    // Upright in the displayed page - the baseline goes up in the page space (Rotate 90)
    const PDFPageTextLine& line = editor.getLines()[lineIndex];
    QVERIFY(line.baselineEnd.y() - line.baselineStart.y() > 20.0);
    QVERIFY(qAbs(line.baselineEnd.x() - line.baselineStart.x()) < 0.01);
}

void PageTextEditTest::toolCommitsBeforeOtherCommands()
{
    EditTextFixture fixture(createDocument({ { "BT /F1 24 Tf 72 700 Td (Hello World) Tj ET\n", false } }));
    fixture.editTextAction.trigger();
    fixture.widget.show();

    // A press of a button of another command writes the text first (the buttons of the ribbon don't take the focus)
    QPushButton otherCommand;
    otherCommand.setFocusPolicy(Qt::NoFocus);
    otherCommand.show();
    QStringList textsOfCommand;
    QObject::connect(&otherCommand, &QPushButton::clicked, &otherCommand, [&]() { textsOfCommand = getLineTexts(fixture.document.data(), 0); });

    QVERIFY(fixture.tool->beginEdit(0, 0));
    fixture.tool->getLineEdit()->setText("Hello Plan");
    QTest::mouseClick(&otherCommand, Qt::LeftButton);
    QCOMPARE(textsOfCommand, QStringList({ "Hello Plan" }));
    QCOMPARE(fixture.modificationCount, 1);
    QVERIFY(!fixture.tool->getLineEdit());

    // A click into the editor doesn't write the text
    QVERIFY(fixture.tool->beginEdit(0, 0));
    fixture.tool->getLineEdit()->setText("Hello Sheet");
    QTest::mouseClick(fixture.tool->getLineEdit(), Qt::LeftButton);
    QVERIFY(fixture.tool->getLineEdit());
    QCOMPARE(fixture.modificationCount, 1);

    // Commit before saving
    fixture.tools.commitPendingInput();
    QCOMPARE(fixture.modificationCount, 2);
    QVERIFY(!fixture.tool->getLineEdit());
    QCOMPARE(getLineTexts(fixture.document.data(), 0), QStringList({ "Hello Sheet" }));

    fixture.tools.commitPendingInput();
    QCOMPARE(fixture.modificationCount, 2);
}

void PageTextEditTest::toolDropsTextOfReplacedDocument()
{
    EditTextFixture fixture(createDocument({ { "BT /F1 24 Tf 72 700 Td (Hello World) Tj ET\n", false } }));
    fixture.editTextAction.trigger();
    QVERIFY(fixture.tool->beginEdit(0, 0));
    fixture.tool->getLineEdit()->setText("Hello Plan");

    // The document is replaced by another command, the old document with the text must not return
    // (the old document lives in the undo stack of the application)
    const PDFDocumentPointer oldDocument = fixture.document;
    fixture.document = PDFDocumentPointer(new PDFDocument(createDocument({ { "BT /F1 24 Tf 72 700 Td (New sheet) Tj ET\n", false } })));
    fixture.apply(PDFModifiedDocument(fixture.document, nullptr));
    QCoreApplication::processEvents();
    QVERIFY(!fixture.tool->getLineEdit());
    QCOMPARE(fixture.modificationCount, 0);
    QCOMPARE(getLineTexts(fixture.document.data(), 0), QStringList({ "New sheet" }));
}

void PageTextEditTest::toolAddsText()
{
    EditTextFixture fixture(createDocument({ { "BT /F1 12 Tf 72 700 Td (Existing) Tj ET\n", false } }));
    QAction& addTextAction = *new QAction(&fixture.widget);
    addTextAction.setCheckable(true);
    PDFAddPageTextTool* tool = new PDFAddPageTextTool(fixture.widget.getDrawWidgetProxy(), &fixture.tools, &addTextAction, &fixture.widget);
    fixture.tools.addTool(tool);
    fixture.tools.setDocument(PDFModifiedDocument(fixture.document, nullptr));
    QVERIFY(addTextAction.isEnabled());
    addTextAction.trigger();
    QVERIFY(tool->isActive());

    // Click places the text, Enter starts a new line, Ctrl + Enter writes the text
    fixture.click(fixture.toWidget(0, QPointF(100, 500)));
    QPlainTextEdit* textEdit = tool->getTextEdit();
    QVERIFY(textEdit);
    QTest::keyClicks(textEdit, "SHEET LT-1");
    QTest::keyClick(textEdit, Qt::Key_Return);
    QTest::keyClicks(textEdit, "REV 3");
    QCOMPARE(fixture.modificationCount, 0);
    QTest::keyClick(textEdit, Qt::Key_Return, Qt::ControlModifier);
    QCOMPARE(fixture.modificationCount, 1);
    QVERIFY(!tool->getTextEdit());
    QCOMPARE(getLineTexts(fixture.document.data(), 0), QStringList({ "Existing", "SHEET LT-1", "REV 3" }));

    PDFPageTextEditor editor(fixture.document.data(), 0);
    const PDFPageTextLine& line = editor.getLines()[findLine(editor, "SHEET LT-1")];
    QVERIFY(qAbs(line.baselineStart.x() - 100.0) < 1.5);
    QVERIFY(line.baselineStart.y() < 500.0 && line.baselineStart.y() > 488.0);
    QVERIFY(qAbs(line.fontHeight - tool->getStyle().fontSize) < 0.01);

    // Drag sets the width, the lines are wrapped
    PDFPageTextEditor::TextBox style = tool->getStyle();
    style.fontSize = 12.0;
    tool->setStyle(style);
    QVERIFY(tool->beginText(0, QPointF(72, 400), 100.0));
    tool->getTextEdit()->setPlainText("Poles shall be painted dark bronze.");
    QVERIFY(tool->commitText());
    QCOMPARE(fixture.modificationCount, 2);
    PDFPageTextEditor wrappedEditor(fixture.document.data(), 0);
    const QStringList texts = getLineTexts(fixture.document.data(), 0);
    QVERIFY2(texts.size() >= 5, qPrintable(texts.join(" | ")));
    for (const PDFPageTextLine& wrappedLine : wrappedEditor.getLines())
    {
        if (qAbs(wrappedLine.baselineStart.x() - 72.0) < 0.01 && wrappedLine.baselineStart.y() < 400.0)
        {
            QVERIFY(wrappedLine.baselineEnd.x() - 72.0 <= 100.01);
        }
    }

    // Escape cancels, empty text writes nothing
    QVERIFY(tool->beginText(0, QPointF(72, 300), 0.0));
    tool->getTextEdit()->setPlainText("Cancelled");
    QTest::keyClick(tool->getTextEdit(), Qt::Key_Escape);
    QVERIFY(!tool->getTextEdit());
    QVERIFY(tool->beginText(0, QPointF(72, 300), 0.0));
    QVERIFY(!tool->commitText());
    QCOMPARE(fixture.modificationCount, 2);

    // Deactivation writes the text being typed
    QVERIFY(tool->beginText(0, QPointF(72, 200), 0.0));
    tool->getTextEdit()->setPlainText("Written");
    addTextAction.trigger();
    QVERIFY(!tool->isActive());
    QCOMPARE(fixture.modificationCount, 3);
    QVERIFY(getLineTexts(fixture.document.data(), 0).contains("Written"));
}

QTEST_MAIN(PageTextEditTest)

#include "tst_pagetextedittest.moc"
