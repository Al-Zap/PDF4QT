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
    void replaceAll();
    void replaceInString();
    void writtenAndReadBack();
    void toolEditsTextInPlace();
    void toolEscapeCancels();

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
    QVERIFY(result.fallbackFontName.startsWith("Helvetica"));

    PDFPageTextEditor changedEditor(result.document.data(), 0);
    const PDFInteger changedIndex = findLine(changedEditor, "Hello Zebra");
    QVERIFY2(changedIndex >= 0, qPrintable(getLineTexts(result.document.data(), 0).join('|')));
    const PDFPageTextLine& changedLine = changedEditor.getLines()[changedIndex];
    QVERIFY(changedLine.fontName.startsWith("Helvetica"));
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

    void click(QPoint position)
    {
        QWidget* target = widget.getDrawWidget()->getWidget();
        QMouseEvent move(QEvent::MouseMove, position, target->mapToGlobal(position), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(target, &move);
        QMouseEvent press(QEvent::MouseButtonPress, position, target->mapToGlobal(position), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(target, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, position, target->mapToGlobal(position), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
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

QTEST_MAIN(PageTextEditTest)

#include "tst_pagetextedittest.moc"
