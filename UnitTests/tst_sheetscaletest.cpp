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

#include "pdfsheetscale.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfredact.h"
#include "pdffont.h"
#include "pdfcms.h"
#include "pdfconstants.h"
#include "pdfoptionalcontent.h"
#include "pdfocrengine.h"
#include "pdfocrjobcontroller.h"

#ifdef PDF4QT_OCR_TESSERACT
#include "pdftesseractocrengine.h"
#endif

#include "autoscaledialog.h"
#include "scaledialog.h"

#include <QtTest>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QBuffer>
#include <QPainter>
#include <QPainterPath>
#include <QFontDatabase>
#include <QPdfWriter>

using namespace pdf;

/// Scales of the sheets read from the drawing text (PDFSheetScale, Auto Scale)
class SheetScaleTest : public QObject
{
    Q_OBJECT

private slots:
    void parseImperialNotes();
    void parseMetricNotesAndRatios();
    void parseNotToScale();
    void parseMisreadNotes();
    void titleBlockScale();
    void detailsDoNotOutvoteThePlan();
    void uncertainScales();
    void scaleBar();
    void scaleBarAlone();
    void scaleBarWithFootMarks();
    void notToScaleSheet();
    void rotatedPage();
    void dialog();
    void dialogUncertainScales();
    void scaleDialogPresetName();
    void normalizeRecognizedText();
    void recognizedNotes();
    void recognizedSheetDialog();
    void sheetWithFewWords();
    void recognizedTurnedTitleBlock();
    void recognizeByTesseract();
    void realDocument();

private:
    using Entries = std::vector<std::pair<QByteArray, PDFObject>>;

    static PDFObject createDictionary(Entries entries);
    static PDFObjectReference addPage(PDFDocumentBuilder* builder, QRectF mediaBox, QByteArray content);
    static PDFTextLayoutStorage getTextLayouts(const PDFDocument& document);
    static PDFSheetScale::Note parseSingle(const QString& text);

    /// Creates a sheet 36 x 24 inches without text: the border, lines of the drawing and
    /// the title block, whose letters are drawn as paths (as a printer driver writes them)
    /// \param scaleText Text of the scale
    /// \param rotation Rotation of the text in the title block (degrees clockwise, -90 is read from the bottom to the top)
    static PDFDocument createSheetWithoutText(const QString& scaleText, int rotation = 0);
};

/// Engine of the test: the ink of the image is one line of the given words of equal widths
class SheetScaleTestEngine : public PDFOCREngine
{
public:
    explicit SheetScaleTestEngine(QStringList words) : m_words(std::move(words)) { }

    virtual QString getIdentifier() const override { return QStringLiteral("sheet-scale-test"); }
    virtual QString getName() const override { return getIdentifier(); }
    virtual QString getVersion() const override { return QStringLiteral("1"); }
    virtual PDFOCREngineCapabilities getCapabilities() const override { return PDFOCREngineCapabilities(); }
    virtual PDFOCRError validateConfiguration(const PDFOCRConfiguration&, const PDFOCRResolvedModelSet&) const override { return PDFOCRError::none(); }
    virtual PDFOCRError prepare(const PDFOCRConfiguration&, const PDFOCRResolvedModelSet&) override { return PDFOCRError::none(); }
    virtual void release() override { }

    virtual PDFOCRRecognitionOutput recognize(const PDFOCRRecognitionInput& input, const PDFOperationControl*, const PDFOCRProgressCallback&) override
    {
        ++recognizedTiles;

        QRect ink;
        const QImage image = input.image.convertToFormat(QImage::Format_Grayscale8);
        for (int y = 0; y < image.height(); ++y)
        {
            const uchar* line = image.constScanLine(y);
            for (int x = 0; x < image.width(); ++x)
            {
                if (line[x] < 128)
                {
                    ink = ink.united(QRect(x, y, 1, 1));
                }
            }
        }

        PDFOCRRecognitionOutput output;
        output.imageSize = input.image.size();
        if (ink.isEmpty())
        {
            return output;
        }

        PDFOCRRawLine line;
        line.rect = ink;
        if (ink.height() > ink.width())
        {
            // The text is turned, the engine reads only horizontal text
            return output;
        }

        ++readTiles;
        const qreal wordWidth = qreal(ink.width()) / m_words.size();
        for (qsizetype i = 0; i < m_words.size(); ++i)
        {
            PDFOCRRawWord word;
            word.text = m_words[i];
            word.rect = QRectF(ink.left() + i * wordWidth, ink.top(), wordWidth, ink.height());
            word.rawConfidence = 90.0;
            line.words.push_back(word);
        }

        PDFOCRRawBlock block;
        block.rect = ink;
        block.lines.push_back(line);
        output.blocks.push_back(block);
        return output;
    }

    int recognizedTiles = 0;
    int readTiles = 0;

private:
    QStringList m_words;
};

PDFDocument SheetScaleTest::createSheetWithoutText(const QString& scaleText, int rotation)
{
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    {
        QPdfWriter writer(&buffer);
        writer.setResolution(72);
        writer.setPageSize(QPageSize(QSizeF(36.0, 24.0), QPageSize::Inch));
        writer.setPageMargins(QMarginsF(0, 0, 0, 0));

        QPainter painter(&writer);
        painter.setRenderHint(QPainter::Antialiasing);

        // Border and lines of the drawing (larger than an inch)
        painter.setPen(QPen(Qt::black, 2.0));
        painter.drawRect(QRectF(36, 36, 2592 - 72, 1728 - 72));
        painter.drawLine(QPointF(2100, 36), QPointF(2100, 1692));
        painter.drawLine(QPointF(200, 400), QPointF(1800, 1200));

        // Letters of the title block drawn as paths (the font of the application,
        // the build machines may have no fonts installed)
        static const int fontId = QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/liberation-fonts-ttf/LiberationSans-Regular.ttf"));
        const QStringList families = QFontDatabase::applicationFontFamilies(fontId);
        QFont font(!families.isEmpty() ? families.front() : QStringLiteral("Liberation Sans"));
        font.setPixelSize(20);
        QPainterPath path;
        if (rotation == 0)
        {
            path.addText(QPointF(2160, 1600), font, scaleText);
        }
        else
        {
            // Text of a title block along the right edge
            path.addText(QPointF(0, 0), font, scaleText);
            path = (QTransform().rotate(rotation) * QTransform::fromTranslate(2500, 1200)).map(path);
        }
        painter.fillPath(path, Qt::black);
    }

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    PDFDocument document = reader.readFromBuffer(buffer.data());
    return document;
}

PDFObject SheetScaleTest::createDictionary(Entries entries)
{
    PDFDictionaryBuilder dictionary;
    for (auto& entry : entries)
    {
        dictionary.addEntry(PDFInplaceOrMemoryString(entry.first), std::move(entry.second));
    }
    return PDFObject::createDictionary(std::move(dictionary));
}

PDFObjectReference SheetScaleTest::addPage(PDFDocumentBuilder* builder, QRectF mediaBox, QByteArray content)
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

PDFTextLayoutStorage SheetScaleTest::getTextLayouts(const PDFDocument& document)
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

PDFSheetScale::Note SheetScaleTest::parseSingle(const QString& text)
{
    const PDFSheetScale::Notes notes = PDFSheetScale::parseText(text);
    if (notes.size() != 1)
    {
        qWarning() << text << "gives" << notes.size() << "notes";
        return PDFSheetScale::Note();
    }
    return notes.front();
}

void SheetScaleTest::parseImperialNotes()
{
    struct Case
    {
        const char* text;
        PDFReal ratio;
        bool isLabeled;
    };

    const Case cases[] = {
        { "SCALE: 1\" = 30'-0\"", 360.0, true },
        { "SCALE 1\"=20'", 240.0, true },
        { "1\" = 50'", 600.0, false },
        { "1 inch = 50 ft.", 600.0, false },
        { "1 IN = 40 FT", 480.0, false },
        { "SCALE: 1/8\" = 1'-0\"", 96.0, true },
        { "3/16\"=1'-0\"", 64.0, false },
        { "1/4\" = 1'", 48.0, false },
        { "1 1/2\" = 1'-0\"", 8.0, false },
        { "SCALE: 3/4\" = 1'-6\"", 24.0, true },
        { "SCALE: 1″ = 30′", 360.0, true },
        { "SCALE: 1'' = 20'", 240.0, true },
        { "3\" = 1\"", 1.0 / 3.0, false },
    };

    for (const Case& testCase : cases)
    {
        const PDFSheetScale::Note note = parseSingle(QString::fromUtf8(testCase.text));
        QVERIFY2(note.isValid(), testCase.text);
        QVERIFY2(qAbs(note.getRatio() - testCase.ratio) < 1e-6 * testCase.ratio, qPrintable(QString("%1: %2").arg(testCase.text).arg(note.getRatio())));
        QVERIFY2(note.isLabeled == testCase.isLabeled, testCase.text);
        QCOMPARE(note.kind, PDFSheetScale::Kind::Scale);
    }

    // Feet and inches of the real length
    const PDFSheetScale::Note note = parseSingle("SCALE: 1\" = 30'-0\"");
    QCOMPARE(note.paperValue, 1.0);
    QCOMPARE(note.paperUnit, QByteArray("in"));
    QCOMPARE(note.realValue, 30.0);
    QCOMPARE(note.realUnit, QByteArray("ft"));
    QCOMPARE(note.text, QString("1\" = 30'-0\""));

    // More notes on a line; the inches of the feet are not a following number
    const PDFSheetScale::Notes notes = PDFSheetScale::parseText("HORIZ. SCALE: 1\" = 30' VERT. SCALE: 1\" = 3'");
    QCOMPARE(notes.size(), size_t(2));
    QCOMPARE(notes[0].getRatio(), 360.0);
    QVERIFY(!notes[0].isVertical);
    QCOMPARE(notes[1].getRatio(), 36.0);
    QVERIFY(notes[1].isVertical);

    QCOMPARE(parseSingle("1\" = 30' 2 SITE PLAN").getRatio(), 360.0);

    // Texts, which are not scales
    for (const char* text : { "30' POLE", "12'-6\"", "MOUNTING HEIGHT = 20'", "1 = 30", "SEE SHEET E-1", "" })
    {
        QVERIFY2(PDFSheetScale::parseText(text).empty(), text);
    }
}

void SheetScaleTest::parseMetricNotesAndRatios()
{
    PDFSheetScale::Note note = parseSingle("SCALE 1:100");
    QVERIFY(note.isValid());
    QCOMPARE(note.getRatio(), 100.0);
    QVERIFY(note.isLabeled);

    note = parseSingle("Scale: 1 : 2500");
    QCOMPARE(note.getRatio(), 2500.0);
    QCOMPARE(note.realUnit, QByteArray("m"));

    note = parseSingle("1 cm = 5 m");
    QVERIFY(qAbs(note.getRatio() - 500.0) < 1e-9);

    note = parseSingle("1 mm = 0.5 m");
    QVERIFY(qAbs(note.getRatio() - 500.0) < 1e-9);

    // A ratio without a label is a time or a reference, not a scale
    for (const char* text : { "1:30 PM", "1:100", "DETAIL 1:3", "SCALE: 1:30:45" })
    {
        QVERIFY2(PDFSheetScale::parseText(text).empty(), text);
    }
}

void SheetScaleTest::parseNotToScale()
{
    for (const char* text : { "SCALE: NTS", "N.T.S.", "NOT TO SCALE", "SCALE: N.T.S." })
    {
        const PDFSheetScale::Notes notes = PDFSheetScale::parseText(text);
        QVERIFY2(notes.size() == 1 && notes.front().kind == PDFSheetScale::Kind::NotToScale, text);
        QVERIFY(!notes.front().isValid());
    }

    // A sentence of a note is not a mark of the sheet
    QVERIFY(PDFSheetScale::parseText("2. Aerial image for reference only. Not to scale.").empty());
    QVERIFY(PDFSheetScale::parseText("PLANTS NTSX").empty());
}

void SheetScaleTest::parseMisreadNotes()
{
    // The size of the paper after the scale is not the inches of the feet
    QCOMPARE(parseSingle("SCALE: 1\" = 20' 24\"x36\"").getRatio(), 240.0);
    QCOMPARE(parseSingle("SCALE: 1\" = 30' - 24x36").getRatio(), 360.0);
    QCOMPARE(parseSingle("SCALE: 1\" = 30' - 24 X 36").getRatio(), 360.0);
    QCOMPARE(parseSingle("SCALE: 1\" = 40' 36\" SHEET").getRatio(), 480.0);
    QCOMPARE(parseSingle("SCALE: 3/4\" = 1'-6\"").getRatio(), 24.0);
    QCOMPARE(parseSingle("1\" = 2' 6\"").getRatio(), 30.0);

    // The number of a detail is not the whole inches of its scale
    PDFSheetScale::Note note = parseSingle("DETAIL 5 1/2\" = 1'-0\"");
    QCOMPARE(note.getRatio(), 24.0);
    QCOMPARE(note.text, QString("1/2\" = 1'-0\""));
    QCOMPARE(parseSingle("12 3/4\" = 1'-0\"").getRatio(), 16.0);
    QCOMPARE(parseSingle("1 1/2\" = 1'-0\"").getRatio(), 8.0);
    QCOMPARE(parseSingle("1-1/2\" = 1'-0\"").getRatio(), 8.0);

    // Thousands separators of a ratio
    note = parseSingle("SCALE: 1:1,000");
    QCOMPARE(note.getRatio(), 1000.0);
    QVERIFY(note.isRatio);
    QCOMPARE(parseSingle("SCALE 1:2,500").getRatio(), 2500.0);
    QCOMPARE(parseSingle("SCALE 1:2,5").getRatio(), 2.5);
    QVERIFY(!parseSingle("SCALE: 1\" = 30'").isRatio);

    // Vertical scales of profiles
    for (const char* text : { "V. SCALE: 1\" = 5'", "V SCALE: 1\" = 5'", "VERT: 1\" = 5'", "V: 1\" = 5'", "1\" = 5' VERT.", "1\" = 5' (VERTICAL)", "SCALE: 1\" = 5' (V)" })
    {
        QVERIFY2(parseSingle(text).isVertical, text);
    }
    for (const char* text : { "H. SCALE: 1\" = 50'", "SCALE: 1\" = 50'", "1\" = 50' VIEW A", "HORIZ: 1\" = 50'" })
    {
        QVERIFY2(!parseSingle(text).isVertical, text);
    }
    const PDFSheetScale::Notes notes = PDFSheetScale::parseText("SCALE: H: 1\" = 50' V: 1\" = 5'");
    QCOMPARE(notes.size(), size_t(2));
    QVERIFY(!notes[0].isVertical);
    QVERIFY(notes[1].isVertical);

    // A note between the words of a sentence
    QVERIFY(parseSingle("MOUNT AT 1\" = 1' OFFSET").isInSentence);
    QVERIFY(!parseSingle("SITE PLAN 1\" = 30'").isInSentence);
    QVERIFY(!parseSingle("1\" = 30' 2 SITE PLAN").isInSentence);
    QVERIFY(!parseSingle("PLAN SCALE: 1\" = 30' NORTH").isInSentence);
}

void SheetScaleTest::titleBlockScale()
{
    // Scale of the title block wins over the scales of the details; the details are reported
    PDFDocumentBuilder builder;
    addPage(&builder, QRectF(0, 0, 1224, 792), "BT /F1 9 Tf 1010 90 Td (SCALE: 1\" = 30'-0\") Tj ET\n"
                                               "BT /F1 12 Tf 200 300 Td (LIGHT POLE BASE DETAIL) Tj ET\n"
                                               "BT /F1 9 Tf 200 285 Td (SCALE: 1/2\" = 1'-0\") Tj ET\n"
                                               "BT /F1 12 Tf 500 300 Td (JUNCTION BOX DETAIL) Tj ET\n"
                                               "BT /F1 9 Tf 500 285 Td (SCALE: 1/2\" = 1'-0\") Tj ET\n"
                                               "BT /F1 9 Tf 300 600 Td (MOUNTING HEIGHT = 20') Tj ET\n");
    // A sheet without any scale
    addPage(&builder, QRectF(0, 0, 1224, 792), "BT /F1 12 Tf 200 300 Td (LUMINAIRE SCHEDULE) Tj ET\n");

    const PDFDocument document = builder.build();
    const PDFSheetScale::SheetScales scales = PDFSheetScale::findSheetScales(&document, getTextLayouts(document));
    QCOMPARE(scales.size(), size_t(2));

    const PDFSheetScale::Note* proposed = scales[0].getProposedNote();
    QVERIFY(proposed);
    QCOMPARE(proposed->getRatio(), 360.0);
    QVERIFY(proposed->isInTitleBlock);
    QVERIFY(proposed->isLabeled);
    QVERIFY(scales[0].hasMoreScales);
    QCOMPARE(scales[0].notes.size(), size_t(3));
    QVERIFY(proposed->rectangle.left() > 1000 && proposed->rectangle.right() < 1224 && proposed->rectangle.top() < 100);

    QVERIFY(!scales[1].proposed);
    QVERIFY(scales[1].notes.empty());
    QVERIFY(!scales[1].isNotToScale);
}

void SheetScaleTest::detailsDoNotOutvoteThePlan()
{
    // The scale of the title block and four details of another scale: the number
    // of the notes does not decide, the title block is the scale of the sheet
    PDFDocumentBuilder builder;
    QByteArray content = "BT /F1 9 Tf 1010 90 Td (SCALE: 1\" = 30') Tj ET\n";
    for (int i = 0; i < 4; ++i)
    {
        content += QString("BT /F1 12 Tf %1 300 Td (POLE BASE DETAIL %2) Tj ET\nBT /F1 9 Tf %1 285 Td (SCALE: 3/4\" = 1'-0\") Tj ET\n").arg(100 + i * 200).arg(i + 1).toLatin1();
    }
    addPage(&builder, QRectF(0, 0, 1224, 792), content);

    // A plan and two enlarged plans, none of them in the title block: the user chooses
    addPage(&builder, QRectF(0, 0, 1224, 792), "BT /F1 9 Tf 200 500 Td (SCALE: 1\" = 40') Tj ET\n"
                                               "BT /F1 9 Tf 200 285 Td (SCALE: 1\" = 20') Tj ET\n"
                                               "BT /F1 9 Tf 500 285 Td (SCALE: 1\" = 20') Tj ET\n");

    // The title block says not to scale, the scale belongs to a detail
    addPage(&builder, QRectF(0, 0, 1224, 792), "BT /F1 9 Tf 1010 90 Td (SCALE: NTS) Tj ET\n"
                                               "BT /F1 9 Tf 200 285 Td (SCALE: 1/2\" = 1'-0\") Tj ET\n");

    const PDFDocument document = builder.build();
    const PDFSheetScale::SheetScales scales = PDFSheetScale::findSheetScales(&document, getTextLayouts(document));
    QCOMPARE(scales.size(), size_t(3));

    QVERIFY(scales[0].getProposedNote());
    QCOMPARE(scales[0].getProposedNote()->getRatio(), 360.0);
    QVERIFY(scales[0].hasMoreScales);
    QVERIFY(scales[0].isReliable());

    QVERIFY(scales[1].getProposedNote());
    QVERIFY(scales[1].isAmbiguous);
    QVERIFY(!scales[1].isReliable());

    QVERIFY(!scales[2].proposed);
    QVERIFY(scales[2].isNotToScale);
    QVERIFY(scales[2].hasMoreScales);
    QCOMPARE(scales[2].notes.size(), size_t(2));
}

void SheetScaleTest::uncertainScales()
{
    auto createNote = [](const QString& text, bool isInTitleBlock)
    {
        PDFSheetScale::Note note = parseSingle(text);
        note.isInTitleBlock = isInTitleBlock;
        return note;
    };
    auto createScaleBar = [](PDFReal feetPerInch)
    {
        PDFSheetScale::Note note;
        note.kind = PDFSheetScale::Kind::ScaleBar;
        note.paperValue = 1.0;
        note.paperUnit = "in";
        note.realValue = feetPerInch;
        note.realUnit = "ft";
        return note;
    };

    // A reduced print: the title block says 1" = 30', the scale bar measures 1" = 60'
    PDFSheetScale::SheetScale scale = PDFSheetScale::proposeScale({ createNote("SCALE: 1\" = 30'", true), createScaleBar(60.0) });
    QCOMPARE(scale.getProposedNote()->getRatio(), 360.0);
    QVERIFY(scale.isContradictedByScaleBar);
    QVERIFY(!scale.isConfirmedByScaleBar);
    QVERIFY(!scale.isReliable());

    // A scale bar of the same scale confirms the note, the bar of a detail does not contradict it
    scale = PDFSheetScale::proposeScale({ createNote("SCALE: 1\" = 30'", true), createScaleBar(30.0), createScaleBar(4.0) });
    QVERIFY(scale.isConfirmedByScaleBar);
    QVERIFY(!scale.isContradictedByScaleBar);
    QVERIFY(scale.isReliable());

    // A scale bar wins over a note without a label, a note after a label over a scale bar
    scale = PDFSheetScale::proposeScale({ createNote("1\" = 30'", false), createScaleBar(60.0) });
    QCOMPARE(scale.getProposedNote()->kind, PDFSheetScale::Kind::ScaleBar);
    scale = PDFSheetScale::proposeScale({ createNote("SCALE: 1\" = 30'", false), createScaleBar(60.0) });
    QCOMPARE(scale.getProposedNote()->kind, PDFSheetScale::Kind::Scale);
    QVERIFY(scale.isContradictedByScaleBar);

    // A note of a sentence is weak, also in the title block; any other note wins over it
    scale = PDFSheetScale::proposeScale({ createNote("MOUNT AT 1\" = 1' OFFSET", true) });
    QVERIFY(scale.getProposedNote());
    QVERIFY(scale.isWeak);
    QVERIFY(!scale.isReliable());
    scale = PDFSheetScale::proposeScale({ createNote("MOUNT AT 1\" = 1' OFFSET", true), createNote("1\" = 30'", false) });
    QCOMPARE(scale.getProposedNote()->getRatio(), 360.0);
    QVERIFY(scale.isReliable());

    // Two notes of the same scale are one scale
    scale = PDFSheetScale::proposeScale({ createNote("SCALE: 1\" = 30'", false), createNote("SCALE: 1\" = 30'-0\"", false) });
    QVERIFY(scale.isReliable());
    QVERIFY(!scale.hasMoreScales);

    // The title block has a scale and a detail is not to scale
    scale = PDFSheetScale::proposeScale({ createNote("SCALE: 1\" = 30'", true), createNote("SCALE: NTS", false) });
    QVERIFY(scale.isReliable());
    QVERIFY(!scale.isNotToScale);
}

void SheetScaleTest::scaleBar()
{
    // Graphic scale 1" = 30': the numbers 0 30 60 120 are centered over the ticks
    // 72 pt apart; it confirms the note of the title block
    QByteArray content = "BT /F1 9 Tf 1010 90 Td (SCALE: 1\" = 30') Tj ET\n"
                         "BT /F1 10 Tf 820 140 Td (GRAPHIC SCALE) Tj ET\n"
                         "BT /F1 8 Tf 820 105 Td (\\( IN FEET \\)) Tj ET\n";
    const struct { const char* text; PDFReal x; } numbers[] = { { "0", 800.0 }, { "30", 872.0 }, { "60", 944.0 }, { "120", 1088.0 } };
    for (const auto& number : numbers)
    {
        // Helvetica digits are 0.556 em wide, the number is centered at the tick
        const PDFReal width = 0.556 * 8.0 * qstrlen(number.text);
        content += QString("BT /F1 8 Tf %1 120 Td (%2) Tj ET\n").arg(number.x - width * 0.5).arg(number.text).toLatin1();
    }

    // Grid of the calculation points (integers on one baseline) is not a scale bar
    content += "BT /F1 6 Tf 100 600 Td (0) Tj ET\nBT /F1 6 Tf 114 600 Td (1) Tj ET\nBT /F1 6 Tf 128 600 Td (2) Tj ET\nBT /F1 6 Tf 142 600 Td (3) Tj ET\n";

    PDFDocumentBuilder builder;
    addPage(&builder, QRectF(0, 0, 1224, 792), content);
    const PDFDocument document = builder.build();
    const PDFSheetScale::SheetScales scales = PDFSheetScale::findSheetScales(&document, getTextLayouts(document));

    const PDFSheetScale::SheetScale& scale = scales.front();
    QVERIFY(scale.getProposedNote());
    QCOMPARE(scale.getProposedNote()->kind, PDFSheetScale::Kind::Scale);
    QCOMPARE(scale.getProposedNote()->getRatio(), 360.0);
    QVERIFY(scale.isConfirmedByScaleBar);
    QVERIFY(!scale.hasMoreScales);

    auto it = std::find_if(scale.notes.cbegin(), scale.notes.cend(), [](const PDFSheetScale::Note& note) { return note.kind == PDFSheetScale::Kind::ScaleBar; });
    QVERIFY(it != scale.notes.cend());
    QCOMPARE(it->realValue, 30.0);
    QCOMPARE(it->realUnit, QByteArray("ft"));
    QCOMPARE(std::count_if(scale.notes.cbegin(), scale.notes.cend(), [](const PDFSheetScale::Note& note) { return note.kind == PDFSheetScale::Kind::ScaleBar; }), 1);
}

void SheetScaleTest::scaleBarAlone()
{
    // Only a metric scale bar (0 10 20 40 m, 1 mm = 0.5 m): 10 m are 20 mm
    const PDFReal step = 20.0 / 25.4 * 72.0;
    QByteArray content = "BT /F1 8 Tf 820 105 Td (METERS) Tj ET\n";
    const struct { const char* text; PDFReal value; } numbers[] = { { "0", 0.0 }, { "10", 1.0 }, { "20", 2.0 }, { "40", 4.0 } };
    for (const auto& number : numbers)
    {
        const PDFReal width = 0.556 * 8.0 * qstrlen(number.text);
        content += QString("BT /F1 8 Tf %1 120 Td (%2) Tj ET\n").arg(800.0 + number.value * step - width * 0.5).arg(number.text).toLatin1();
    }

    PDFDocumentBuilder builder;
    addPage(&builder, QRectF(0, 0, 1224, 792), content);
    const PDFDocument document = builder.build();
    const PDFSheetScale::SheetScales scales = PDFSheetScale::findSheetScales(&document, getTextLayouts(document));

    const PDFSheetScale::Note* note = scales.front().getProposedNote();
    QVERIFY(note);
    QCOMPARE(note->kind, PDFSheetScale::Kind::ScaleBar);
    QCOMPARE(note->paperUnit, QByteArray("mm"));
    QCOMPARE(note->realUnit, QByteArray("m"));
    QCOMPARE(note->realValue, 0.5);
    QVERIFY(qAbs(note->getRatio() - 500.0) < 1e-6);
    QVERIFY(!scales.front().isConfirmedByScaleBar);
}

void SheetScaleTest::scaleBarWithFootMarks()
{
    // Scale bar with the unit written as foot marks and without any other label: 0 20' 40' 80'
    QByteArray content;
    const struct { const char* text; PDFReal x; } numbers[] = { { "0", 800.0 }, { "20'", 872.0 }, { "40'", 944.0 }, { "80'", 1088.0 } };
    for (const auto& number : numbers)
    {
        const PDFReal width = 0.556 * 8.0 * qstrlen(number.text);
        content += QString("BT /F1 8 Tf %1 120 Td (%2) Tj ET\n").arg(number.x - width * 0.5).arg(number.text).toLatin1();
    }

    PDFDocumentBuilder builder;
    addPage(&builder, QRectF(0, 0, 1224, 792), content);
    const PDFDocument document = builder.build();
    const PDFSheetScale::SheetScales scales = PDFSheetScale::findSheetScales(&document, getTextLayouts(document));

    const PDFSheetScale::Note* note = scales.front().getProposedNote();
    QVERIFY(note);
    QCOMPARE(note->kind, PDFSheetScale::Kind::ScaleBar);
    QCOMPARE(note->realUnit, QByteArray("ft"));
    QCOMPARE(note->realValue, 20.0);
}

void SheetScaleTest::notToScaleSheet()
{
    PDFDocumentBuilder builder;
    addPage(&builder, QRectF(0, 0, 1224, 792), "BT /F1 9 Tf 1010 90 Td (SCALE: N.T.S.) Tj ET\n"
                                               "BT /F1 9 Tf 300 300 Td (2. Aerial image for reference only. Not to scale.) Tj ET\n");
    const PDFDocument document = builder.build();
    const PDFSheetScale::SheetScales scales = PDFSheetScale::findSheetScales(&document, getTextLayouts(document));
    QVERIFY(!scales.front().proposed);
    QVERIFY(scales.front().isNotToScale);
    QCOMPARE(scales.front().notes.size(), size_t(1));
}

void SheetScaleTest::rotatedPage()
{
    // Portrait page displayed as landscape: the note in the top right corner of the page
    // (bottom right corner of the displayed sheet) is in the title block, a scale bar drawn
    // along the displayed sheet is read too
    QByteArray content = "BT /F1 9 Tf 0 1 -1 0 700 1080 Tm (SCALE: 1\" = 40') Tj ET\n"
                         "BT /F1 9 Tf 0 1 -1 0 300 300 Tm (SCALE: 1\" = 10') Tj ET\n"
                         "BT /F1 8 Tf 0 1 -1 0 640 860 Tm (FEET) Tj ET\n";
    const struct { const char* text; PDFReal y; } numbers[] = { { "0", 800.0 }, { "40", 872.0 }, { "80", 944.0 }, { "160", 1088.0 } };
    for (const auto& number : numbers)
    {
        const PDFReal width = 0.556 * 8.0 * qstrlen(number.text);
        content += QString("BT /F1 8 Tf 0 1 -1 0 660 %1 Tm (%2) Tj ET\n").arg(number.y - width * 0.5).arg(number.text).toLatin1();
    }

    PDFDocumentBuilder builder;
    PDFObjectReference page = addPage(&builder, QRectF(0, 0, 792, 1224), content);
    builder.setPageRotation(page, PageRotation::Rotate90);
    const PDFDocument document = builder.build();
    const PDFSheetScale::SheetScales scales = PDFSheetScale::findSheetScales(&document, getTextLayouts(document));

    const PDFSheetScale::SheetScale& scale = scales.front();
    QVERIFY(scale.getProposedNote());
    QCOMPARE(scale.getProposedNote()->getRatio(), 480.0);
    QVERIFY(scale.getProposedNote()->isInTitleBlock);
    QVERIFY(scale.isConfirmedByScaleBar);
    QVERIFY(scale.hasMoreScales);
}

void SheetScaleTest::dialog()
{
    using pdfplugin::AutoScaleDialog;

    auto createSheet = [](PDFInteger pageIndex, QString text)
    {
        AutoScaleDialog::Sheet sheet;
        sheet.pageIndex = pageIndex;
        // The first note is in the title block
        PDFSheetScale::Notes notes = PDFSheetScale::parseText(text);
        if (!notes.empty())
        {
            notes.front().isInTitleBlock = true;
        }
        sheet.scale = PDFSheetScale::proposeScale(std::move(notes));
        return sheet;
    };

    std::vector<AutoScaleDialog::Sheet> sheets;
    sheets.push_back(createSheet(0, "SCALE: 1\" = 30'-0\""));
    sheets.back().name = "E-101 SITE LIGHTING PLAN";
    sheets.push_back(createSheet(1, "SCALE: 1\" = 20' DETAIL SCALE: 1/2\" = 1'-0\""));
    sheets.push_back(createSheet(2, "LUMINAIRE SCHEDULE"));
    // The sheet has the scale already
    sheets.push_back(createSheet(3, "SCALE: 1\" = 40'"));
    sheets.back().currentScale = DimensionScale(1.0, "in", 40.0, "ft");
    sheets.back().isCurrentScaleSet = true;
    // The drawing defines its scale (CAD viewport)
    sheets.push_back(createSheet(4, "SCALE: 1\" = 50'"));
    sheets.back().hasDrawingScale = true;
    sheets.back().currentScale = DimensionScale(1.0, "in", 50.0, "ft");
    sheets.back().isCurrentScaleSet = true;
    sheets.push_back(createSheet(5, "SCALE: NTS"));

    AutoScaleDialog dialog(nullptr, sheets);
    QTableWidget* table = dialog.getTable();
    QCOMPARE(table->rowCount(), 6);
    QCOMPARE(table->item(0, AutoScaleDialog::SheetColumn)->text(), QString("E-101 SITE LIGHTING PLAN (page 1)"));
    QCOMPARE(table->item(0, AutoScaleDialog::FoundColumn)->text(), QString("1\" = 30'-0\""));
    QCOMPARE(table->item(2, AutoScaleDialog::SheetColumn)->text(), QString("Page 3"));

    // Proposed scales are selected, other scales of the sheet can be chosen
    QCOMPARE(dialog.getScaleComboBox(0)->currentIndex(), 1);
    QCOMPARE(dialog.getScaleComboBox(1)->count(), 3);
    QVERIFY(!dialog.getScaleComboBox(2)->isEnabled());
    QCOMPARE(dialog.getScaleComboBox(3)->currentIndex(), 0);
    QCOMPARE(dialog.getScaleComboBox(4)->currentIndex(), 0);
    QVERIFY(table->item(2, AutoScaleDialog::StatusColumn)->text().contains("No scale found"));
    QVERIFY(table->item(1, AutoScaleDialog::StatusColumn)->text().contains("More scales"));
    QVERIFY(table->item(3, AutoScaleDialog::StatusColumn)->text().contains("Already set"));
    QCOMPARE(table->item(5, AutoScaleDialog::StatusColumn)->text(), QString("Not to scale"));

    std::vector<std::pair<PDFInteger, DimensionScale>> chosen = dialog.getChosenScales();
    QCOMPARE(chosen.size(), size_t(2));
    QCOMPARE(chosen[0].first, PDFInteger(0));
    QCOMPARE(chosen[0].second.getScaleFactor(), 360.0);
    QCOMPARE(chosen[0].second.getRealUnitId(), QByteArray("ft"));
    QCOMPARE(chosen[1].first, PDFInteger(1));
    QCOMPARE(chosen[1].second.getScaleFactor(), 240.0);

    // The detail scale chosen instead, the first sheet kept
    dialog.getScaleComboBox(1)->setCurrentIndex(2);
    dialog.getScaleComboBox(0)->setCurrentIndex(0);
    chosen = dialog.getChosenScales();
    QCOMPARE(chosen.size(), size_t(1));
    QCOMPARE(chosen[0].second.getScaleFactor(), 24.0);

    QLabel* summary = dialog.findChild<QLabel*>("autoScaleSummaryLabel");
    QVERIFY(summary);
    QVERIFY(summary->text().contains("1 sheet(s) will get a new scale"));
    QVERIFY(summary->text().contains("2 sheet(s) have no scale"));

    // Selected row goes to its page
    QSignalSpy spy(&dialog, &AutoScaleDialog::pageSelected);
    table->setCurrentCell(3, 0);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.front().front().value<PDFInteger>(), PDFInteger(3));
}

void SheetScaleTest::dialogUncertainScales()
{
    using pdfplugin::AutoScaleDialog;

    auto createSheet = [](PDFInteger pageIndex, QString text, bool isInTitleBlock)
    {
        AutoScaleDialog::Sheet sheet;
        sheet.pageIndex = pageIndex;
        PDFSheetScale::Notes notes = PDFSheetScale::parseText(text);
        if (!notes.empty())
        {
            notes.front().isInTitleBlock = isInTitleBlock;
        }
        sheet.scale = PDFSheetScale::proposeScale(std::move(notes));
        return sheet;
    };

    const QLocale locale;
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));

    std::vector<AutoScaleDialog::Sheet> sheets;
    // 0: two plans of different scales, none in the title block
    sheets.push_back(createSheet(0, "SCALE: 1\" = 40' ENLARGED PLAN SCALE: 1\" = 20'", false));
    // 1: the user has calibrated the sheet (a reduced print), the note differs
    sheets.push_back(createSheet(1, "SCALE: 1\" = 30'", true));
    sheets.back().currentScale = DimensionScale(1.0, "in", 60.0, "ft");
    sheets.back().isCurrentScaleSet = true;
    sheets.back().isCurrentScaleOfSheet = true;
    // 2: the scale of the whole document differs from the note of the sheet
    sheets.push_back(createSheet(2, "SCALE: 1\" = 30'", true));
    sheets.back().currentScale = DimensionScale(1.0, "in", 20.0, "ft");
    sheets.back().isCurrentScaleSet = true;
    // 3: a ratio of a plan in feet
    sheets.push_back(createSheet(3, "SCALE: 1:20", true));
    // 4: the title block is not to scale, a detail has a scale
    sheets.push_back(createSheet(4, "SCALE: NTS DETAIL SCALE: 1/2\" = 1'-0\"", true));
    // 5: a note of a sentence
    sheets.push_back(createSheet(5, "MOUNT AT 1\" = 1' OFFSET", false));
    // 6: a ratio, which is not an engineering scale
    sheets.push_back(createSheet(6, "SCALE: 1:250", true));

    AutoScaleDialog dialog(nullptr, sheets);
    QTableWidget* table = dialog.getTable();
    auto getStatus = [table](int row) { return table->item(row, AutoScaleDialog::StatusColumn)->text(); };
    const QColor warningColor(192, 0, 0);

    // Equally likely scales: nothing is selected, both are offered
    QCOMPARE(dialog.getScaleComboBox(0)->currentIndex(), 0);
    QCOMPARE(dialog.getScaleComboBox(0)->count(), 3);
    QVERIFY2(getStatus(0).contains("equally likely"), qPrintable(getStatus(0)));
    QCOMPARE(table->item(0, AutoScaleDialog::StatusColumn)->foreground().color(), warningColor);

    // The own scale of the sheet is kept, the scale of the document is replaced
    QCOMPARE(dialog.getScaleComboBox(1)->currentIndex(), 0);
    QVERIFY2(getStatus(1).contains("its own scale"), qPrintable(getStatus(1)));
    QCOMPARE(table->item(1, AutoScaleDialog::StatusColumn)->foreground().color(), warningColor);
    QCOMPARE(dialog.getScaleComboBox(2)->currentIndex(), 1);

    // 1:20 is offered as a ratio and as 1 in = 20 ft
    QCOMPARE(dialog.getScaleComboBox(3)->currentIndex(), 0);
    QCOMPARE(dialog.getScaleComboBox(3)->count(), 3);
    QVERIFY2(getStatus(3).contains("1 in = 20 ft"), qPrintable(getStatus(3)));
    QCOMPARE(table->item(3, AutoScaleDialog::FoundColumn)->text(), QString("1:20"));

    // The scale of a detail is not selected on a sheet not to scale
    QCOMPARE(dialog.getScaleComboBox(4)->currentIndex(), 0);
    QCOMPARE(dialog.getScaleComboBox(4)->count(), 2);
    QVERIFY2(getStatus(4).startsWith("Not to scale"), qPrintable(getStatus(4)));

    QCOMPARE(dialog.getScaleComboBox(5)->currentIndex(), 0);
    QVERIFY2(getStatus(5).contains("sentence"), qPrintable(getStatus(5)));

    QCOMPARE(dialog.getScaleComboBox(6)->currentIndex(), 1);
    QCOMPARE(dialog.getScaleComboBox(6)->count(), 2);

    // Only the certain scales are applied without a choice
    std::vector<std::pair<PDFInteger, DimensionScale>> chosen = dialog.getChosenScales();
    QCOMPARE(chosen.size(), size_t(2));
    QCOMPARE(chosen[0].first, PDFInteger(2));
    QCOMPARE(chosen[0].second.getScaleFactor(), 360.0);
    QCOMPARE(chosen[1].first, PDFInteger(6));

    QLabel* summary = dialog.findChild<QLabel*>("autoScaleSummaryLabel");
    QVERIFY(summary);
    QVERIFY2(summary->text().contains("The scale of 3 sheet(s) is not certain"), qPrintable(summary->text()));

    // The reading in feet chosen
    dialog.getScaleComboBox(3)->setCurrentIndex(2);
    chosen = dialog.getChosenScales();
    QCOMPARE(chosen.size(), size_t(3));
    QCOMPARE(chosen[1].first, PDFInteger(3));
    QCOMPARE(chosen[1].second.getScaleFactor(), 240.0);
    QCOMPARE(chosen[1].second.getRealUnitId(), QByteArray("ft"));
    QVERIFY(summary->text().contains("The scale of 2 sheet(s) is not certain"));

    // A metric user and a sheet without feet: the ratio is the scale
    QLocale::setDefault(QLocale(QLocale::German, QLocale::Germany));
    QVERIFY(!AutoScaleDialog::isRatioInFeetPossible(sheets[3].scale));
    PDFSheetScale::Notes notes = PDFSheetScale::parseText("SCALE: 1:20 DETAIL SCALE: 1\" = 1'");
    notes.front().isInTitleBlock = true;
    QVERIFY(AutoScaleDialog::isRatioInFeetPossible(PDFSheetScale::proposeScale(notes)));

    QLocale::setDefault(locale);
}

void SheetScaleTest::scaleDialogPresetName()
{
    // Custom Scale opened with the scale of the sheet, which is a preset. The ratio
    // is changed for this job - the result must not be saved under the name
    // of the preset, every later job would get the changed scale.
    const DimensionScale preset(1.0, "in", 20.0, "ft", QString("Engineering 1 in = 20 ft"), QString("Site plans"));

    {
        ScaleDialog dialog(nullptr, preset, ScaleDialog::Mode::Edit);
        QLineEdit* nameEdit = dialog.findChild<QLineEdit*>("nameEdit");
        QLineEdit* descriptionEdit = dialog.findChild<QLineEdit*>("descriptionEdit");
        QDoubleSpinBox* realValueSpinBox = dialog.findChild<QDoubleSpinBox*>("realValueSpinBox");
        QVERIFY(nameEdit && descriptionEdit && realValueSpinBox);

        // Untouched dialog returns the preset
        QCOMPARE(nameEdit->text(), preset.getName());
        QCOMPARE(dialog.getScale().getName(), preset.getName());
        QVERIFY(dialog.getScale().hasSameRatio(preset));

        realValueSpinBox->setValue(40.0);
        QVERIFY(nameEdit->text().isEmpty());
        QVERIFY(descriptionEdit->text().isEmpty());
        QVERIFY(nameEdit->placeholderText().contains(preset.getName()));

        DimensionScale scale = dialog.getScale();
        QVERIFY(scale.isValid());
        QVERIFY(scale.getName().isEmpty());
        QVERIFY(qFuzzyCompare(scale.getScaleFactor(), 480.0));

        // The ratio set back is the preset again
        realValueSpinBox->setValue(20.0);
        QCOMPARE(nameEdit->text(), preset.getName());
        QCOMPARE(descriptionEdit->text(), preset.getDescription());
        QVERIFY(nameEdit->placeholderText().isEmpty());
        QCOMPARE(dialog.getScale().getName(), preset.getName());

        // A new name is a new preset
        realValueSpinBox->setValue(40.0);
        nameEdit->setText("Engineering 1 in = 40 ft");
        realValueSpinBox->setValue(50.0);
        scale = dialog.getScale();
        QCOMPARE(scale.getName(), QString("Engineering 1 in = 40 ft"));
        QVERIFY(qFuzzyCompare(scale.getScaleFactor(), 600.0));

        // The name of the preset typed again by the user replaces the preset
        nameEdit->setText(preset.getName());
        QCOMPARE(dialog.getScale().getName(), preset.getName());
    }

    {
        // The same ratio in other units keeps the name
        ScaleDialog dialog(nullptr, preset, ScaleDialog::Mode::Edit);
        QComboBox* realUnitComboBox = dialog.findChild<QComboBox*>("realUnitComboBox");
        QDoubleSpinBox* realValueSpinBox = dialog.findChild<QDoubleSpinBox*>("realValueSpinBox");
        QLineEdit* nameEdit = dialog.findChild<QLineEdit*>("nameEdit");
        QVERIFY(realUnitComboBox && realValueSpinBox && nameEdit);

        const int inchIndex = realUnitComboBox->findData(QByteArray("in"));
        QVERIFY(inchIndex != -1);
        QSignalBlocker blocker(realValueSpinBox);
        realValueSpinBox->setValue(240.0);
        blocker.unblock();
        realUnitComboBox->setCurrentIndex(inchIndex);
        QCOMPARE(nameEdit->text(), preset.getName());
        QCOMPARE(dialog.getScale().getName(), preset.getName());
    }

    {
        // A scale shown rounded by the dialog is not a changed scale
        const DimensionScale fine(0.09375, "in", 1.0, "ft", QString("Architectural 3/32 in = 1 ft"));
        ScaleDialog dialog(nullptr, fine, ScaleDialog::Mode::Edit);
        QCOMPARE(dialog.getScale().getName(), fine.getName());
    }

    {
        // A scale without a name stays without it, a typed name is kept
        ScaleDialog dialog(nullptr, DimensionScale(1.0, "in", 20.0, "ft"), ScaleDialog::Mode::Edit);
        QLineEdit* nameEdit = dialog.findChild<QLineEdit*>("nameEdit");
        QDoubleSpinBox* realValueSpinBox = dialog.findChild<QDoubleSpinBox*>("realValueSpinBox");
        QVERIFY(nameEdit && realValueSpinBox);
        nameEdit->setText("Mine");
        realValueSpinBox->setValue(40.0);
        QCOMPARE(dialog.getScale().getName(), QString("Mine"));
        QVERIFY(nameEdit->placeholderText().isEmpty());
    }
}

void SheetScaleTest::normalizeRecognizedText()
{
    QCOMPARE(PDFSheetScale::normalizeRecognizedText("SCALE: l\" = 4O'-O\""), QString("SCALE: 1\" = 40'-0\""));
    QCOMPARE(PDFSheetScale::normalizeRecognizedText("1\" = 2O'"), QString("1\" = 20'"));
    QCOMPARE(PDFSheetScale::normalizeRecognizedText("SCALE: AS NOTED"), QString("SCALE: AS NOTED"));
    QCOMPARE(PDFSheetScale::normalizeRecognizedText("NOTES: SITE LIGHTING"), QString("NOTES: SITE LIGHTING"));
    QCOMPARE(PDFSheetScale::parseText(PDFSheetScale::normalizeRecognizedText("SCALE: l\" = 4O'-O\"")).front().getRatio(), 480.0);

    // A dash read for the equal sign, only in a scale
    QCOMPARE(PDFSheetScale::normalizeRecognizedText("SCALE: 1\" - 30'"), QString("SCALE: 1\" = 30'"));
    QCOMPARE(PDFSheetScale::normalizeRecognizedText("l\" - 4O'-O\""), QString("1\" = 40'-0\""));
    QCOMPARE(PDFSheetScale::normalizeRecognizedText("SCALE 1/8\" - 1'-O\""), QString("SCALE 1/8\" = 1'-0\""));
    QCOMPARE(PDFSheetScale::normalizeRecognizedText("MIN. COVER 18\" - 24\""), QString("MIN. COVER 18\" - 24\""));
    QCOMPARE(PDFSheetScale::normalizeRecognizedText("POLE 6\" - 8' LONG"), QString("POLE 6\" - 8' LONG"));
    QVERIFY(PDFSheetScale::parseText(PDFSheetScale::normalizeRecognizedText("MIN. COVER 18\" - 24\"")).empty());
    QVERIFY(PDFSheetScale::parseText(PDFSheetScale::normalizeRecognizedText("POLE 6\" - 8' LONG")).empty());
}

void SheetScaleTest::recognizedNotes()
{
    const PDFDocument document = createSheetWithoutText("SCALE: 1\" = 40'-0\"");
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));

    // The sheet has no text at all
    const PDFTextLayoutStorage storage = getTextLayouts(document);
    QVERIFY(storage.getTextLayout(0).getTextBlocks().empty());
    QVERIFY(!PDFSheetScale::findSheetScales(&document, storage).front().proposed);

    // The letters are read by the engine (with the usual errors of the recognition)
    SheetScaleTestEngine engine({ "SCALE:", "l\"", "=", "4O'-O\"" });
    PDFOCRConfiguration configuration;
    configuration.dpi = 150.0;
    PDFOCRResolvedModelSet models;
    PDFOCRError error;
    const PDFSheetScale::Notes notes = PDFSheetScale::recognizeNotes(&document, 0, &engine, configuration, models, nullptr, &error);
    QVERIFY2(!error, qPrintable(error.message));
    QVERIFY(engine.recognizedTiles > 0);
    QCOMPARE(notes.size(), size_t(1));

    const PDFSheetScale::Note& note = notes.front();
    QCOMPARE(note.getRatio(), 480.0);
    QVERIFY(note.isRecognized);
    QVERIFY(note.isLabeled);
    QVERIFY(note.isInTitleBlock);

    // The rectangle of the note lies at the letters in the page space (y goes up)
    QVERIFY2(note.rectangle.left() > 2150 && note.rectangle.right() < 2592 && note.rectangle.top() > 80 && note.rectangle.bottom() < 160,
             qPrintable(QString("%1 %2 %3 %4").arg(note.rectangle.left()).arg(note.rectangle.top()).arg(note.rectangle.right()).arg(note.rectangle.bottom())));

    const PDFSheetScale::SheetScale scale = PDFSheetScale::proposeScale(notes);
    QVERIFY(scale.getProposedNote());
    QVERIFY(scale.getProposedNote()->isRecognized);

    // Cancelled recognition
    PDFOCRCancelToken cancel;
    cancel.cancel();
    PDFSheetScale::recognizeNotes(&document, 0, &engine, configuration, models, &cancel, &error);
    QCOMPARE(error.code, PDFOCRErrorCode::Cancelled);
}

void SheetScaleTest::recognizedTurnedTitleBlock()
{
    PDFOCRConfiguration configuration;
    configuration.dpi = 150.0;
    const PDFOCRResolvedModelSet models;

    // The title block has a horizontal scale, the turned text is not read
    SheetScaleTestEngine horizontalEngine({ "SCALE:", "1\"", "=", "40'-0\"" });
    PDFOCRError error;
    const PDFDocument horizontalDocument = createSheetWithoutText("SCALE: 1\" = 40'-0\"");
    PDFSheetScale::recognizeNotes(&horizontalDocument, 0, &horizontalEngine, configuration, models, nullptr, &error);
    QVERIFY(!error);
    QCOMPARE(horizontalEngine.recognizedTiles, horizontalEngine.readTiles);

    // Text read from the bottom to the top and from the top to the bottom
    for (const int rotation : { -90, 90 })
    {
        const PDFDocument document = createSheetWithoutText("SCALE: 1\" = 40'-0\"", rotation);
        SheetScaleTestEngine engine({ "SCALE:", "1\"", "=", "40'-0\"" });
        const PDFSheetScale::Notes notes = PDFSheetScale::recognizeNotes(&document, 0, &engine, configuration, models, nullptr, &error);
        QVERIFY2(!error, qPrintable(error.message));
        QCOMPARE(notes.size(), size_t(1));

        const PDFSheetScale::Note& note = notes.front();
        QCOMPARE(note.getRatio(), 480.0);
        QVERIFY(note.isInTitleBlock);

        // The rectangle of the note is tall and lies at the letters in the page space (y goes
        // up). The words of the engine are of equal widths and the label is not in the note,
        // so the note starts at a quarter of the text in the direction of the reading
        const QRectF rectangle = note.rectangle;
        const QString text = QString("%1: %2 %3 %4 %5").arg(rotation).arg(rectangle.left()).arg(rectangle.top()).arg(rectangle.right()).arg(rectangle.bottom());
        QVERIFY2(rectangle.height() > 3.0 * rectangle.width(), qPrintable(text));
        QVERIFY2(rectangle.left() > 2475 && rectangle.right() < 2525, qPrintable(text));
        if (rotation < 0)
        {
            QVERIFY2(rectangle.top() > 1728 - 1200 + 20 && rectangle.bottom() < 1728 - 1200 + 260, qPrintable(text));
        }
        else
        {
            QVERIFY2(rectangle.bottom() < 1728 - 1200 - 20 && rectangle.top() > 1728 - 1200 - 260, qPrintable(text));
        }
    }
}

void SheetScaleTest::recognizedSheetDialog()
{
    using pdfplugin::AutoScaleDialog;

    PDFSheetScale::Notes notes = PDFSheetScale::parseText("SCALE: 1\" = 40'-0\"");
    notes.front().isRecognized = true;
    notes.front().isInTitleBlock = true;

    std::vector<AutoScaleDialog::Sheet> sheets(2);
    sheets[0].pageIndex = 0;
    sheets[0].hasText = false;
    sheets[0].scale = PDFSheetScale::proposeScale(notes);
    sheets[0].name = "E1.0 SITE LIGHTING - PLAN WITH A LONG TITLE OF THE SHEET";
    sheets[1].pageIndex = 1;
    sheets[1].hasText = false;

    AutoScaleDialog dialog(nullptr, sheets);
    dialog.setRecognitionMessage("2 sheet(s) have no text");
    QTableWidget* table = dialog.getTable();
    QCOMPARE(dialog.getScaleComboBox(0)->currentIndex(), 1);
    QVERIFY(table->item(0, AutoScaleDialog::StatusColumn)->text().contains("Read by OCR"));
    QVERIFY(table->item(1, AutoScaleDialog::StatusColumn)->text().contains("No text or only a few words on the sheet"));
    QCOMPARE(dialog.getChosenScales().size(), size_t(1));

    QLabel* label = dialog.findChild<QLabel*>("autoScaleRecognitionLabel");
    QVERIFY(label);
    QCOMPARE(label->text(), QString("2 sheet(s) have no text"));

    // All columns are visible, the long status texts are wrapped in the last column
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    int columnsWidth = 0;
    for (int column = 0; column < AutoScaleDialog::StatusColumn; ++column)
    {
        columnsWidth += table->columnWidth(column);
    }
    QVERIFY2(columnsWidth < table->viewport()->width(), qPrintable(QString("%1 %2").arg(columnsWidth).arg(table->viewport()->width())));
    QVERIFY(table->columnWidth(AutoScaleDialog::StatusColumn) >= table->viewport()->width() - columnsWidth - 2);
    QVERIFY(table->wordWrap());

    // A narrow dialog (small screen, large fonts) narrows the wrapped columns, the status stays visible
    dialog.resize(table->columnWidth(AutoScaleDialog::ScaleColumn) + table->columnWidth(AutoScaleDialog::CurrentColumn) + 500, dialog.height());
    QCoreApplication::processEvents();
    columnsWidth = 0;
    for (int column = 0; column < AutoScaleDialog::StatusColumn; ++column)
    {
        columnsWidth += table->columnWidth(column);
    }
    QVERIFY2(columnsWidth + 100 < table->viewport()->width(), qPrintable(QString("%1 %2").arg(columnsWidth).arg(table->viewport()->width())));
    QVERIFY(table->columnWidth(AutoScaleDialog::SheetColumn) < 280);
}

void SheetScaleTest::sheetWithFewWords()
{
    using pdfplugin::AutoScaleDialog;

    // A sheet whose letters are drawn as lines, which was signed or stamped later: the few
    // words are not the text of the sheet, its title block is still read by OCR
    PDFDocumentBuilder builder;
    addPage(&builder, QRectF(0, 0, 1224, 792), "0 0 m 100 100 l S\n");
    addPage(&builder, QRectF(0, 0, 1224, 792), "BT /F1 8 Tf 20 20 Td (Digitally signed by A. Engineer, P.E. Date: 2026.10.05 10:22:33 -04'00') Tj ET\n");

    QByteArray content;
    for (int i = 0; i < 20; ++i)
    {
        content += QString("BT /F1 8 Tf 20 %1 Td (GENERAL NOTE NUMBER %2 OF THE SHEET) Tj ET\n").arg(700 - 20 * i).arg(i).toLatin1();
    }
    addPage(&builder, QRectF(0, 0, 1224, 792), content);

    const PDFDocument document = builder.build();
    const PDFTextLayoutStorage storage = getTextLayouts(document);
    QVERIFY(AutoScaleDialog::isTextMissing(storage.getTextLayout(0)));
    QVERIFY(AutoScaleDialog::isTextMissing(storage.getTextLayout(1)));
    QVERIFY(!AutoScaleDialog::isTextMissing(storage.getTextLayout(2)));
}

void SheetScaleTest::recognizeByTesseract()
{
#ifndef PDF4QT_OCR_TESSERACT
    QSKIP("Tesseract is not compiled in");
#else
    PDFTesseractOCREngineFactory::registerEngine();

    // Horizontal text, text read from the bottom to the top and from the top to the bottom
    for (const int rotation : { 0, -90, 90 })
    {
        const PDFDocument document = createSheetWithoutText("SCALE: 1\" = 40'-0\"", rotation);
        PDFSheetScale::SheetScales scales(1);
        const pdfplugin::AutoScaleDialog::RecognitionResult result = pdfplugin::AutoScaleDialog::recognizeSheetsWithoutText(nullptr, &document, { 0 }, scales);
        if (!result.errorMessage.isEmpty() && result.errorMessage.contains("not available"))
        {
            QSKIP(qPrintable(result.errorMessage));
        }

        QVERIFY2(result.errorMessage.isEmpty(), qPrintable(result.errorMessage));
        QCOMPARE(result.recognizedSheets, 1);
        QVERIFY2(result.foundScales == 1, qPrintable(QString("rotation %1").arg(rotation)));
        const PDFSheetScale::Note* proposed = scales.front().getProposedNote();
        QVERIFY(proposed);
        QCOMPARE(proposed->getRatio(), 480.0);
        QVERIFY(proposed->isRecognized);
    }
#endif
}

void SheetScaleTest::realDocument()
{
    const QString fileName = qEnvironmentVariable("PDF4QT_SHEET_SCALE_TEST_FILE");
    if (fileName.isEmpty())
    {
        QSKIP("PDF4QT_SHEET_SCALE_TEST_FILE is not set");
    }

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    const PDFDocument document = reader.readFromFile(fileName);
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);

    QElapsedTimer timer;
    timer.start();
    const PDFTextLayoutStorage storage = getTextLayouts(document);
    const qint64 textTime = timer.restart();
    PDFSheetScale::SheetScales scales = PDFSheetScale::findSheetScales(&document, storage);
    qInfo() << "Text" << textTime << "ms, scales" << timer.elapsed() << "ms";

    // Sheets without text are read by OCR, as in the program
    std::vector<PDFInteger> pagesWithoutText;
    for (size_t i = 0; i < scales.size(); ++i)
    {
        if (!scales[i].proposed && pdfplugin::AutoScaleDialog::isTextMissing(storage.getTextLayout(PDFInteger(i))))
        {
            pagesWithoutText.push_back(PDFInteger(i));
        }
    }
    if (!pagesWithoutText.empty())
    {
#ifdef PDF4QT_OCR_TESSERACT
        PDFTesseractOCREngineFactory::registerEngine();
#endif
        timer.restart();
        const pdfplugin::AutoScaleDialog::RecognitionResult result = pdfplugin::AutoScaleDialog::recognizeSheetsWithoutText(nullptr, &document, pagesWithoutText, scales);
        qInfo().noquote() << QString("OCR of %1 sheet(s) without text: %2 ms, %3 scale(s) found %4").arg(pagesWithoutText.size()).arg(timer.elapsed()).arg(result.foundScales).arg(result.errorMessage);
    }
    for (size_t i = 0; i < scales.size(); ++i)
    {
        const PDFSheetScale::Note* proposed = scales[i].getProposedNote();
        qInfo().noquote() << QString("%1: proposed [%2] ratio %3%4%5%6").arg(i + 1).arg(proposed ? proposed->text : QString()).arg(proposed ? proposed->getRatio() : 0.0)
                                                                         .arg(scales[i].isConfirmedByScaleBar ? " confirmed by bar" : "")
                                                                         .arg(scales[i].hasMoreScales ? " more scales" : "")
                                                                         .arg(scales[i].isNotToScale ? " NTS" : "");
        for (const PDFSheetScale::Note& note : scales[i].notes)
        {
            qInfo().noquote() << QString("    %1 [%2] ratio %3 labeled %4 title block %5").arg(int(note.kind)).arg(note.text).arg(note.getRatio()).arg(note.isLabeled).arg(note.isInTitleBlock);
        }
    }
}

QTEST_MAIN(SheetScaleTest)

#include "tst_sheetscaletest.moc"
