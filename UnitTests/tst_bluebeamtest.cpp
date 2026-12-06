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


#include "pdfbluebeam.h"
#include "pdftoolchest.h"
#include "pdfmarkupcolumns.h"
#include "pdfmarkupslist.h"
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfparser.h"

#include <QtTest>
#include <QBuffer>

using namespace pdf;

/// Tests of the Bluebeam data (PDFBluebeam): tool sets (.btx) read into the tool
/// chest and the custom columns of Bluebeam (BSIColumnData) in the markups list
class BluebeamTest : public QObject
{
    Q_OBJECT

public:
    static void initMain()
    {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        {
            qputenv("QT_QPA_PLATFORM", "offscreen");
        }
    }

private slots:
    void decodeAndEncodeData();
    void subtypeFromType();
    void notAToolSet();
    void readToolSet();
    void toolsArePlaced();
    void toolWithObjectsOnly();
    void columnsFromDefinitions();
    void columnValuesInMarkupsList();
    void ownColumnGetsBluebeamValues();
    void editedValueWins();
    void columnsWithoutDefinitions();
    void documentWithoutBluebeamData();

private:
    struct Tool
    {
        QString name;
        QString type;
        QByteArray raw;
        QByteArray resource;
        bool encode = true;
    };

    static QByteArray createToolSet(const QString& title, const std::vector<Tool>& tools);
    static std::vector<Tool> createTools();
    static PDFObject parseObject(const QByteArray& text);
    static void setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value);
    static PDFAnnotationPtr getAnnotation(const PDFToolChestItem& item, PDFDocument* documentStorage = nullptr);
    static PDFDocument writeAndRead(const PDFDocument& document);

    /// Document with Bluebeam custom columns: definitions in the catalog (BSIColumns)
    /// and three markups with BSIColumnData
    struct ColumnDocument
    {
        PDFDocument document;
        PDFObjectReference conduit;
        PDFObjectReference pole;
        PDFObjectReference note;
    };
    static ColumnDocument createColumnDocument(bool withDefinitions);
    static const PDFMarkupsListItem* findItem(const PDFMarkupsListItems& items, PDFObjectReference annotation);
    static int findColumn(const PDFMarkupColumns& columns, const QString& name);
};

QByteArray BluebeamTest::createToolSet(const QString& title, const std::vector<Tool>& tools)
{
    QByteArray data;
    QXmlStreamWriter writer(&data);
    writer.writeStartDocument();
    writer.writeStartElement("BluebeamRevuToolSet");
    writer.writeAttribute("Version", "1");
    writer.writeTextElement("Title", title);
    int index = 0;
    for (const Tool& tool : tools)
    {
        writer.writeStartElement("ToolChestItem");
        writer.writeAttribute("Version", "1");
        if (!tool.resource.isEmpty())
        {
            writer.writeTextElement("Resource", QString::fromLatin1(PDFBluebeam::encodeData(tool.resource)));
        }
        writer.writeTextElement("Name", tool.name);
        writer.writeTextElement("Mode", "drawing");
        writer.writeTextElement("Type", tool.type);
        writer.writeTextElement("X", "0");
        writer.writeTextElement("Y", "0");
        writer.writeTextElement("Raw", tool.encode ? QString::fromLatin1(PDFBluebeam::encodeData(tool.raw)) : QString::fromLatin1(tool.raw));
        writer.writeTextElement("Index", QString::number(index++));
        writer.writeEndElement();
    }
    writer.writeEndElement();
    writer.writeEndDocument();
    return data;
}

std::vector<BluebeamTest::Tool> BluebeamTest::createTools()
{
    std::vector<Tool> tools;

    // Revision cloud - no Subtype, it is given by the type of the tool
    tools.push_back({ "Cloud+", "Bluebeam.PDF.Annotations.AnnotationPolygon",
                      "<</IT/PolygonCloud/Vertices[100 100 200 100 200 160 100 160]/BE<</S/C/I 1>>/C[1 0 0]/CA 1/BS<</W 2/S/S>>"
                      "/Subj(Cloud+)/Contents(Revision)/BSIColumnData[(Electrical)()()]/OC(Electrical)>>", QByteArray() });

    // Callout - red Helvetica text with the callout line
    tools.push_back({ "Callout", "Bluebeam.PDF.Annotations.AnnotationFreeText",
                      "<</Subtype/FreeText/IT/FreeTextCallout/Rect[0 0 120 60]/DA(1 0 0 rg /Helv 10 Tf)"
                      "/DS(font: Helvetica 10pt; text-align:left; color:#FF0000)/CL[5.5 5.5 40 35 53.8 35]/Contents(Verify pole base)/C[1 0 0]>>", QByteArray() });

    // Stamp with its appearance stream following the dictionary
    tools.push_back({ "Approved", "Bluebeam.PDF.Annotations.AnnotationStamp",
                      "<</Subtype/Stamp/Rect[10 10 50 30]/Name/Approved/AP<</N 1 0 R>>/P 99 0 R/Popup 98 0 R>>\n"
                      "1 0 obj <</Type/XObject/Subtype/Form/BBox[0 0 40 20]/Length 23>>stream\n1 0 0 rg 0 0 40 20 re f\nendstream endobj", QByteArray() });

    // Symbol - appearance stream in the resources of the tool, no rectangle
    tools.push_back({ "Pole Symbol", "Bluebeam.PDF.Annotations.AnnotationStamp",
                      "<</Name/Pole/AP<</N 7 0 R>>/Subj(Light Pole)>>",
                      "7 0 obj <</Type/XObject/Subtype/Form/BBox[0 0 24 24]/Length 25>>stream\n0 0 1 rg 0 0 24 24 re f\nendstream\nendobj" });

    // Length measurement with its scale
    tools.push_back({ "Trench", "Bluebeam.PDF.Annotations.AnnotationLine",
                      "<</IT/LineDimension/L[0 0 144 0]/C[0 0.5 0]/BS<</W 3>>/Subj(Trench)/Measure<</Type/Measure/Subtype/RL/R(1 in = 20 ft)"
                      "/X[<</U(ft)/C 0.277778/D 100>>]/D[<</U(ft)/C 1/D 100>>]/A[<</U(sq ft)/C 1/D 100>>]>>>>", QByteArray() });

    // Uncompressed raw data (plain PDF syntax)
    tools.push_back({ "Plain Box", "Bluebeam.PDF.Annotations.AnnotationSquare", "<</Rect[0 0 50 40]/C[0 0 1]/Subj(Box)>>", QByteArray(), false });

    // Damaged tools
    tools.push_back({ "Damaged", "Bluebeam.PDF.Annotations.AnnotationPolygon", "this is not PDF", QByteArray() });
    tools.push_back({ "Unknown", "Bluebeam.PDF.Annotations.AnnotationSomethingNew", "<</Rect[0 0 10 10]>>", QByteArray() });

    return tools;
}

PDFObject BluebeamTest::parseObject(const QByteArray& text)
{
    PDFParsingContext context([](PDFParsingContext*, PDFObjectReference) { return PDFObject(); });
    PDFParser parser(text, &context, PDFParser::None);
    return parser.getObject();
}

void BluebeamTest::setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value)
{
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem(key);
    factory << value;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(reference, factory.takeObject());
}

PDFAnnotationPtr BluebeamTest::getAnnotation(const PDFToolChestItem& item, PDFDocument* documentStorage)
{
    PDFAnnotationManipulator::SerializedAnnotations serialized = PDFAnnotationManipulator::deserializeAnnotations(item.data);
    if (!serialized.isValid() || serialized.annotations.size() != 1)
    {
        return PDFAnnotationPtr();
    }

    PDFAnnotationPtr annotation = PDFAnnotation::parse(&serialized.document.getStorage(), serialized.annotations.front());
    if (documentStorage)
    {
        *documentStorage = serialized.document;
    }
    return annotation;
}

PDFDocument BluebeamTest::writeAndRead(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QBuffer::ReadWrite);
    PDFDocumentWriter writer(nullptr);
    const PDFOperationResult result = writer.write(&buffer, &document);
    if (!result)
    {
        return PDFDocument();
    }

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    return reader.readFromBuffer(buffer.data());
}

void BluebeamTest::decodeAndEncodeData()
{
    const QByteArray text = "<</Subtype/Circle/Rect[0 0 10 10]>>";

    // Hexadecimal digits of zlib data (Bluebeam), also in lowercase and wrapped
    const QByteArray encoded = PDFBluebeam::encodeData(text);
    QVERIFY(encoded.startsWith("78"));
    QCOMPARE(PDFBluebeam::decodeData(encoded), text);
    QCOMPARE(PDFBluebeam::decodeData(encoded.toLower()), text);
    QByteArray wrapped = encoded;
    wrapped.insert(10, "\r\n  ");
    QCOMPARE(PDFBluebeam::decodeData(wrapped), text);

    // Hexadecimal digits of plain data, plain data, base 64 of zlib data
    QCOMPARE(PDFBluebeam::decodeData(text.toHex()), text);
    QCOMPARE(PDFBluebeam::decodeData(text), text);
    QCOMPARE(PDFBluebeam::decodeData(QByteArray::fromHex(encoded).toBase64()), text);
    QVERIFY(PDFBluebeam::decodeData(QByteArray()).isEmpty());
}

void BluebeamTest::subtypeFromType()
{
    QCOMPARE(PDFBluebeam::getSubtypeFromType("Bluebeam.PDF.Annotations.AnnotationCircle"), QByteArray("Circle"));
    QCOMPARE(PDFBluebeam::getSubtypeFromType("Bluebeam.PDF.Annotations.AnnotationPolyLine"), QByteArray("PolyLine"));
    QCOMPARE(PDFBluebeam::getSubtypeFromType("Bluebeam.PDF.Annotations.AnnotationPolygon"), QByteArray("Polygon"));
    QCOMPARE(PDFBluebeam::getSubtypeFromType("Bluebeam.PDF.Annotations.AnnotationFreeText"), QByteArray("FreeText"));
    QCOMPARE(PDFBluebeam::getSubtypeFromType("Bluebeam.PDF.Annotations.AnnotationStamp"), QByteArray("Stamp"));
    QCOMPARE(PDFBluebeam::getSubtypeFromType("Bluebeam.PDF.Annotations.AnnotationMeasureArea"), QByteArray("Polygon"));
    QCOMPARE(PDFBluebeam::getSubtypeFromType("Bluebeam.PDF.Annotations.AnnotationMeasureLength"), QByteArray("Line"));
    QVERIFY(PDFBluebeam::getSubtypeFromType("Bluebeam.PDF.Annotations.AnnotationSomethingNew").isEmpty());
}

void BluebeamTest::notAToolSet()
{
    bool ok = true;
    QVERIFY(!PDFBluebeam::isToolSet(PDFToolChest::toJson({ })));
    PDFBluebeam::readToolSet(PDFToolChest::toJson({ }), &ok);
    QVERIFY(!ok);
    QVERIFY(!PDFBluebeam::isToolSet("<?xml version=\"1.0\"?><Other/>"));
    PDFBluebeam::readToolSet("<?xml version=\"1.0\"?><Other/>", &ok);
    QVERIFY(!ok);
    QVERIFY(!PDFBluebeam::isToolSet(QByteArray()));

    // Empty tool set is a tool set
    const QByteArray empty = createToolSet("Empty", { });
    QVERIFY(PDFBluebeam::isToolSet(empty));
    const PDFBluebeam::ToolSet toolSet = PDFBluebeam::readToolSet(empty, &ok);
    QVERIFY(ok);
    QCOMPARE(toolSet.title, QString("Empty"));
    QVERIFY(toolSet.items.empty());
}

void BluebeamTest::readToolSet()
{
    const QByteArray data = createToolSet("Site Lighting", createTools());
    QVERIFY(PDFBluebeam::isToolSet(data));

    bool ok = false;
    const PDFBluebeam::ToolSet toolSet = PDFBluebeam::readToolSet(data, &ok);
    QVERIFY(ok);
    QCOMPARE(toolSet.title, QString("Site Lighting"));
    QCOMPARE(toolSet.skippedTools, QStringList({ "Damaged", "Unknown" }));
    QCOMPARE(toolSet.items.size(), size_t(6));

    QStringList names;
    std::set<QString> ids;
    for (const PDFToolChestItem& item : toolSet.items)
    {
        QVERIFY(item.isValid());
        QVERIFY(item.id.startsWith("bluebeam-"));
        names << item.name;
        ids.insert(item.id);
    }
    QCOMPARE(names, QStringList({ "Cloud+", "Callout", "Approved", "Pole Symbol", "Trench", "Plain Box" }));
    QCOMPARE(ids.size(), size_t(6));

    // Tools imported again have the same ids (the tool chest doesn't add them twice)
    const PDFBluebeam::ToolSet toolSet2 = PDFBluebeam::readToolSet(data);
    for (size_t i = 0; i < toolSet.items.size(); ++i)
    {
        QCOMPARE(toolSet2.items[i].id, toolSet.items[i].id);
    }

    // Cloud: polygon with the cloudy border, style, subject, layer name and column data kept
    PDFDocument document;
    PDFAnnotationPtr annotation = getAnnotation(toolSet.items[0], &document);
    QVERIFY(annotation);
    QCOMPARE(annotation->getType(), AnnotationType::Polygon);
    const PDFPolygonalGeometryAnnotation* polygon = static_cast<const PDFPolygonalGeometryAnnotation*>(annotation.data());
    QVERIFY(polygon->getBorderEffect().isCloudy());
    QCOMPARE(polygon->getVertices().size(), 4);
    QCOMPARE(polygon->getSubject(), QString("Cloud+"));
    QCOMPARE(polygon->getContents(), QString("Revision"));
    QVERIFY(polygon->getRectangle().contains(QRectF(100, 100, 100, 60)));
    QVERIFY(annotation->getColor().size() == 3);
    {
        PDFAnnotationManipulator::SerializedAnnotations serialized = PDFAnnotationManipulator::deserializeAnnotations(toolSet.items[0].data);
        const PDFDictionary* dictionary = serialized.document.getDictionaryFromObject(serialized.document.getObjectByReference(serialized.annotations.front()));
        QVERIFY(dictionary);
        QVERIFY(dictionary->get(PDFBluebeam::COLUMN_DATA_KEY).isArray());
        QVERIFY(!dictionary->get("P").isNull());
        QVERIFY(dictionary->get("Popup").isNull());
    }

    // Callout: free text with the callout line and the default appearance
    annotation = getAnnotation(toolSet.items[1]);
    QVERIFY(annotation);
    QCOMPARE(annotation->getType(), AnnotationType::FreeText);
    const PDFFreeTextAnnotation* freeText = static_cast<const PDFFreeTextAnnotation*>(annotation.data());
    QCOMPARE(freeText->getIntent(), PDFFreeTextAnnotation::Intent::Callout);
    QVERIFY(freeText->getCalloutLine().isValid());
    QCOMPARE(freeText->getContents(), QString("Verify pole base"));
    QCOMPARE(freeText->getSubject(), QString("Callout"));   // name of the tool, the markup has no subject

    // Stamp: appearance stream of the tool kept, references to objects, which are not in the tool, dropped
    annotation = getAnnotation(toolSet.items[2], &document);
    QVERIFY(annotation);
    QCOMPARE(annotation->getType(), AnnotationType::Stamp);
    QCOMPARE(annotation->getRectangle(), QRectF(10, 10, 40, 20));
    const PDFObject& normalAppearance = document.getObject(annotation->getAppearanceStreams().getAppearance());
    QVERIFY(normalAppearance.isStream());
    QVERIFY(document.getDecodedStream(normalAppearance.getStream()).contains("40 20 re f"));

    const QImage stampImage = PDFToolChest::renderItem(toolSet.items[2], QSize(64, 64));
    QVERIFY(!stampImage.isNull());
    const QColor center = stampImage.pixelColor(stampImage.width() / 2, stampImage.height() / 2);
    QVERIFY2(center.red() > 200 && center.green() < 60 && center.alpha() > 200, qPrintable(center.name(QColor::HexArgb)));

    // Symbol: appearance stream in the resources, rectangle of the size of the stream
    annotation = getAnnotation(toolSet.items[3], &document);
    QVERIFY(annotation);
    QCOMPARE(annotation->getType(), AnnotationType::Stamp);
    QCOMPARE(annotation->getRectangle().size(), QSizeF(24, 24));
    QCOMPARE(annotation->asMarkupAnnotation()->getSubject(), QString("Light Pole"));
    const QImage symbolImage = PDFToolChest::renderItem(toolSet.items[3], QSize(48, 48));
    QVERIFY(!symbolImage.isNull());
    const QColor symbolCenter = symbolImage.pixelColor(symbolImage.width() / 2, symbolImage.height() / 2);
    QVERIFY2(symbolCenter.blue() > 200 && symbolCenter.red() < 60, qPrintable(symbolCenter.name(QColor::HexArgb)));

    // Measurement: line with its measure dictionary, rectangle around the line
    annotation = getAnnotation(toolSet.items[4], &document);
    QVERIFY(annotation);
    QCOMPARE(annotation->getType(), AnnotationType::Line);
    QVERIFY(annotation->getRectangle().height() > 0.0);
    QVERIFY(annotation->getRectangle().left() <= 0.0 && annotation->getRectangle().right() >= 144.0);
    {
        PDFAnnotationManipulator::SerializedAnnotations serialized = PDFAnnotationManipulator::deserializeAnnotations(toolSet.items[4].data);
        const PDFDictionary* dictionary = serialized.document.getDictionaryFromObject(serialized.document.getObjectByReference(serialized.annotations.front()));
        QVERIFY(dictionary);
        const PDFDictionary* measure = serialized.document.getDictionaryFromObject(dictionary->get("Measure"));
        QVERIFY(measure);
        PDFDocumentDataLoaderDecorator loader(&serialized.document);
        QCOMPARE(loader.readTextStringFromDictionary(measure, "R", QString()), QString("1 in = 20 ft"));
    }
    QVERIFY(!PDFToolChest::renderItem(toolSet.items[4], QSize(64, 64)).isNull());

    // Plain data
    annotation = getAnnotation(toolSet.items[5]);
    QVERIFY(annotation);
    QCOMPARE(annotation->getType(), AnnotationType::Square);
    QCOMPARE(annotation->getRectangle(), QRectF(0, 0, 50, 40));

    // Items survive the tool chest file
    bool jsonOk = false;
    const PDFToolChestItems fromJson = PDFToolChest::fromJson(PDFToolChest::toJson(toolSet.items), &jsonOk);
    QVERIFY(jsonOk);
    QCOMPARE(fromJson.size(), toolSet.items.size());
}

void BluebeamTest::toolsArePlaced()
{
    const PDFBluebeam::ToolSet toolSet = PDFBluebeam::readToolSet(createToolSet("Site Lighting", createTools()));
    QCOMPARE(toolSet.items.size(), size_t(6));

    PDFDocumentBuilder builder;
    builder.createDocument();
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 1224, 792));

    std::vector<PDFObjectReference> placed;
    for (size_t i = 0; i < toolSet.items.size(); ++i)
    {
        const QPointF center(150.0 + 150.0 * i, 400.0);
        std::vector<PDFObjectReference> annotations = PDFToolChest::placeItem(&builder, page, center, toolSet.items[i], "Tester");
        QCOMPARE(annotations.size(), size_t(1));
        placed.push_back(annotations.front());
    }

    const PDFDocument document = writeAndRead(builder.build());
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));
    const std::vector<PDFObjectReference> annotations = document.getCatalog()->getPage(0)->getAnnotations();
    QCOMPARE(annotations.size(), size_t(6));

    for (size_t i = 0; i < annotations.size(); ++i)
    {
        PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), annotations[i]);
        QVERIFY(annotation);
        QVERIFY(annotation->asMarkupAnnotation());
        QCOMPARE(annotation->asMarkupAnnotation()->getWindowTitle(), QString("Tester"));
        QVERIFY(qAbs(annotation->getRectangle().center().x() - (150.0 + 150.0 * i)) < 1.0);
        QVERIFY(qAbs(annotation->getRectangle().center().y() - 400.0) < 1.0);
    }

    // Markups list sees the placed tools with their subjects and the measured length
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    QCOMPARE(items.size(), size_t(6));
    QCOMPARE(items[0].subject, QString("Cloud+"));
    QCOMPARE(items[0].kind, PDFMarkupKind::Cloud);
    QCOMPARE(items[4].subject, QString("Trench"));
    QCOMPARE(items[4].kind, PDFMarkupKind::Length);
    QVERIFY(qAbs(items[4].length - 40.0) < 0.1);       // 144 pt = 2 in = 40 ft
}

void BluebeamTest::toolWithObjectsOnly()
{
    // Annotation itself is an indirect object followed by its appearance stream
    Tool tool;
    tool.name = "Objects";
    tool.type = "Bluebeam.PDF.Annotations.AnnotationStamp";
    tool.raw = "5 0 obj <</Type/Annot/Subtype/Stamp/Rect[0 0 30 30]/AP<</N 6 0 R>>>> endobj\n"
               "6 0 obj <</Type/XObject/Subtype/Form/BBox[0 0 30 30]/Length 22>>stream\n0 1 0 rg 0 0 30 30 re f\nendstream endobj";

    const PDFBluebeam::ToolSet toolSet = PDFBluebeam::readToolSet(createToolSet("Objects", { tool }));
    QCOMPARE(toolSet.items.size(), size_t(1));
    PDFDocument document;
    PDFAnnotationPtr annotation = getAnnotation(toolSet.items.front(), &document);
    QVERIFY(annotation);
    QCOMPARE(annotation->getType(), AnnotationType::Stamp);
    QVERIFY(document.getObject(annotation->getAppearanceStreams().getAppearance()).isStream());
}

BluebeamTest::ColumnDocument BluebeamTest::createColumnDocument(bool withDefinitions)
{
    ColumnDocument result;

    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 1224, 792));

    result.conduit = builder.createAnnotationPolygon(page, QPolygonF({ QPointF(100, 100), QPointF(400, 100), QPointF(400, 300) }), 1.0, QColor(), Qt::blue, "Engineer", "Conduit", "Run 1");
    setEntry(builder, result.conduit, "Subtype", PDFObject::createName("PolyLine"));
    setEntry(builder, result.conduit, PDFBluebeam::COLUMN_DATA_KEY, parseObject("[(Electrical)(3)($1,250.50)(#10)(Yes)(11/25/2026)()(42)]"));

    result.pole = builder.createAnnotationCircle(page, QRectF(500, 500, 20, 20), 1.0, Qt::yellow, Qt::black, "Engineer", "Light Pole", "P1");
    setEntry(builder, result.pole, PDFBluebeam::COLUMN_DATA_KEY, parseObject("[(Site)(2)(100)(#8)(No)()(x)(7)]"));

    result.note = builder.createAnnotationSquare(page, QRectF(800, 100, 100, 60), 1.0, QColor(), Qt::red, "Engineer", "Revision", "Check");

    if (withDefinitions)
    {
        // Order of the array is the order of the values, DisplayOrder the order of the columns
        const PDFObjectReference definitions = builder.addObject(parseObject(
            "[<</Subtype/Text/Name(Description)/DisplayOrder 1/Multiline false>>"
            "<</Subtype/Number/Name(Quantity)/DisplayOrder 0>>"
            "<</Subtype/Currency/Name(Cost)/DisplayOrder 2>>"
            "<</Subtype/Choice/Name(Wire)/DisplayOrder 3/Items[(#10)(#8)(#6)]>>"
            "<</Subtype/YesNo/Name(Installed)/DisplayOrder 4>>"
            "<</Subtype/Date/Name(Inspected)/DisplayOrder 5>>"
            "<</Subtype/Formula/Name(Broken)/DisplayOrder 6/Expression(Foo\\([x)>>"
            "<</Subtype/Number/Name(Length)/DisplayOrder 7>>"
            "<</Subtype/Formula/Name(Total)/DisplayOrder 8/Expression([Quantity] * [Cost])>>]"));
        setEntry(builder, builder.getCatalogReference(), "BSIColumns", PDFObject::createReference(definitions));
    }

    result.document = builder.build();
    return result;
}

const PDFMarkupsListItem* BluebeamTest::findItem(const PDFMarkupsListItems& items, PDFObjectReference annotation)
{
    auto it = std::find_if(items.cbegin(), items.cend(), [annotation](const PDFMarkupsListItem& item) { return item.annotation == annotation; });
    return it != items.cend() ? &*it : nullptr;
}

int BluebeamTest::findColumn(const PDFMarkupColumns& columns, const QString& name)
{
    auto it = std::find_if(columns.cbegin(), columns.cend(), [&name](const PDFMarkupColumn& column) { return column.name == name; });
    return it != columns.cend() ? int(std::distance(columns.cbegin(), it)) : -1;
}

void BluebeamTest::columnsFromDefinitions()
{
    const ColumnDocument test = createColumnDocument(true);

    const std::vector<PDFBluebeam::Column> bluebeamColumns = PDFBluebeam::getColumns(&test.document);
    QCOMPARE(bluebeamColumns.size(), size_t(9));
    QCOMPARE(bluebeamColumns[0].name, QString("Description"));
    QCOMPARE(bluebeamColumns[3].choices, QStringList({ "#10", "#8", "#6" }));
    QCOMPARE(bluebeamColumns[8].expression, QString("[Quantity] * [Cost]"));

    const PDFMarkupColumns columns = PDFMarkupColumnSet::getColumns(&test.document);
    QStringList names;
    for (const PDFMarkupColumn& column : columns)
    {
        names << column.name;
    }
    QCOMPARE(names, QStringList({ "Quantity", "Description", "Cost", "Wire", "Installed", "Inspected", "Broken", "Length (Bluebeam)", "Total" }));

    QCOMPARE(columns[0].type, PDFMarkupColumnType::Number);
    QCOMPARE(columns[0].bluebeamIndex, 1);
    QCOMPARE(columns[0].total, PDFMarkupColumnTotal::Sum);
    QCOMPARE(columns[1].type, PDFMarkupColumnType::Text);
    QCOMPARE(columns[1].bluebeamIndex, 0);
    QCOMPARE(columns[2].type, PDFMarkupColumnType::Number);
    QCOMPARE(columns[3].type, PDFMarkupColumnType::Choice);
    QCOMPARE(columns[4].type, PDFMarkupColumnType::Check);
    QCOMPARE(columns[5].type, PDFMarkupColumnType::Date);
    QCOMPARE(columns[6].type, PDFMarkupColumnType::Text);       // formula, which can't be evaluated
    QCOMPARE(columns[8].type, PDFMarkupColumnType::Formula);
    QCOMPARE(columns[8].formula, QString("[Quantity] * [Cost]"));
    QVERIFY(PDFMarkupColumnSet::validate(columns).isEmpty());

    std::set<QString> ids;
    for (const PDFMarkupColumn& column : columns)
    {
        QVERIFY(column.id.startsWith(PDFBluebeam::COLUMN_ID_PREFIX));
        ids.insert(column.id);
    }
    QCOMPARE(ids.size(), columns.size());
}

void BluebeamTest::columnValuesInMarkupsList()
{
    const ColumnDocument test = createColumnDocument(true);
    const PDFDocument document = writeAndRead(test.document);
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    QCOMPARE(items.size(), size_t(3));

    const PDFMarkupsListItem* conduit = findItem(items, test.conduit);
    QVERIFY(conduit);
    QCOMPARE(conduit->subject, QString("Conduit"));
    QVERIFY(conduit->columns);
    const PDFMarkupColumns& columns = *conduit->columns;
    auto text = [&](const PDFMarkupsListItem* item, const QString& name) { return PDFMarkupsList::getColumnCellText(*item, size_t(findColumn(columns, name))); };

    QCOMPARE(text(conduit, "Description"), QString("Electrical"));
    QCOMPARE(text(conduit, "Quantity"), QString("3"));
    QCOMPARE(conduit->columnValues[size_t(findColumn(columns, "Cost"))].number, 1250.5);
    QCOMPARE(text(conduit, "Wire"), QString("#10"));
    QCOMPARE(conduit->columnValues[size_t(findColumn(columns, "Installed"))].number, 1.0);
    QCOMPARE(conduit->columnValues[size_t(findColumn(columns, "Inspected"))].raw, QString("2026-11-25"));
    QCOMPARE(conduit->columnValues[size_t(findColumn(columns, "Length (Bluebeam)"))].number, 42.0);
    QCOMPARE(conduit->columnValues[size_t(findColumn(columns, "Total"))].number, 3751.5);

    const PDFMarkupsListItem* pole = findItem(items, test.pole);
    QVERIFY(pole);
    QCOMPARE(text(pole, "Description"), QString("Site"));
    QCOMPARE(pole->columnValues[size_t(findColumn(columns, "Installed"))].number, 0.0);
    QCOMPARE(text(pole, "Broken"), QString("x"));
    QCOMPARE(pole->columnValues[size_t(findColumn(columns, "Total"))].number, 200.0);

    // Markup without data has empty cells
    const PDFMarkupsListItem* note = findItem(items, test.note);
    QVERIFY(note);
    QVERIFY(text(note, "Description").isEmpty());

    // Totals of the number columns in the takeoff summary
    const PDFMarkupsSummaryItems summary = PDFMarkupsList::summarize(items);
    PDFReal quantity = 0.0;
    for (const PDFMarkupsSummaryItem& row : summary)
    {
        const PDFReal value = row.getColumnTotal("Quantity");
        if (!std::isnan(value))
        {
            quantity += value;
        }
    }
    QCOMPARE(quantity, 5.0);
}

void BluebeamTest::ownColumnGetsBluebeamValues()
{
    const ColumnDocument test = createColumnDocument(true);

    // Column of the document with the name of a Bluebeam column shows its values,
    // the Bluebeam column is not added twice
    PDFMarkupColumn column;
    column.id = "C1";
    column.name = "description";
    column.type = PDFMarkupColumnType::Text;

    PDFDocumentBuilder builder(&test.document);
    PDFMarkupColumnSet::setColumns(&builder, { column });
    const PDFDocument document = builder.build();

    const PDFMarkupColumns columns = PDFMarkupColumnSet::getColumns(&document);
    QCOMPARE(columns.size(), size_t(9));
    QCOMPARE(columns[0].id, QString("C1"));
    QCOMPARE(columns[0].bluebeamIndex, 0);
    QCOMPARE(findColumn(columns, "Description"), -1);

    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    QCOMPARE(PDFMarkupsList::getColumnCellText(*findItem(items, test.conduit), 0), QString("Electrical"));

    // Columns stored by the columns dialog keep the values of Bluebeam
    PDFDocumentBuilder builder2(&test.document);
    PDFMarkupColumnSet::setColumns(&builder2, PDFMarkupColumnSet::getColumns(&test.document));
    const PDFDocument document2 = writeAndRead(builder2.build());
    const PDFMarkupColumns columns2 = PDFMarkupColumnSet::getColumns(&document2);
    QCOMPARE(columns2.size(), size_t(9));
    const PDFMarkupsListItems items2 = PDFMarkupsList::collect(&document2);
    QCOMPARE(PDFMarkupsList::getColumnCellText(*findItem(items2, test.conduit), size_t(findColumn(columns2, "Description"))), QString("Electrical"));
}

void BluebeamTest::editedValueWins()
{
    const ColumnDocument test = createColumnDocument(true);
    const PDFMarkupColumns columns = PDFMarkupColumnSet::getColumns(&test.document);
    const int description = findColumn(columns, "Description");
    const int quantity = findColumn(columns, "Quantity");
    QVERIFY(description >= 0 && quantity >= 0);

    PDFDocumentBuilder builder(&test.document);
    PDFMarkupColumnSet::setValue(&builder, test.conduit, columns[size_t(description)].id, "Lighting");
    PDFMarkupColumnSet::setValue(&builder, test.conduit, columns[size_t(quantity)].id, "10");
    const PDFDocument document = writeAndRead(builder.build());

    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    const PDFMarkupsListItem* conduit = findItem(items, test.conduit);
    QVERIFY(conduit);
    QCOMPARE(PDFMarkupsList::getColumnCellText(*conduit, size_t(description)), QString("Lighting"));
    QCOMPARE(conduit->columnValues[size_t(findColumn(columns, "Total"))].number, 12505.0);

    // Values of Bluebeam are not copied into the own values
    const PDFMarkupColumnSet::Values values = PDFMarkupColumnSet::getValues(&document.getStorage(), test.conduit);
    QCOMPARE(values.size(), size_t(2));
}

void BluebeamTest::columnsWithoutDefinitions()
{
    const ColumnDocument test = createColumnDocument(false);
    const PDFMarkupColumns columns = PDFMarkupColumnSet::getColumns(&test.document);
    QCOMPARE(columns.size(), size_t(8));
    QCOMPARE(columns[0].name, QString("Bluebeam Column 1"));
    QCOMPARE(columns[7].name, QString("Bluebeam Column 8"));

    const PDFMarkupsListItems items = PDFMarkupsList::collect(&test.document);
    const PDFMarkupsListItem* pole = findItem(items, test.pole);
    QVERIFY(pole);
    QCOMPARE(PDFMarkupsList::getColumnCellText(*pole, 0), QString("Site"));
    QCOMPARE(PDFMarkupsList::getColumnCellText(*pole, 3), QString("#8"));
}

void BluebeamTest::documentWithoutBluebeamData()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 612, 792));
    builder.createAnnotationSquare(page, QRectF(100, 100, 100, 60), 1.0, QColor(), Qt::red, "Engineer", "Revision", "Check");
    const PDFDocument document = builder.build();

    QVERIFY(PDFBluebeam::getColumns(&document).empty());
    QVERIFY(PDFMarkupColumnSet::getColumns(&document).empty());
    QVERIFY(PDFBluebeam::getColumns(nullptr).empty());
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    QCOMPARE(items.size(), size_t(1));
    QVERIFY(!items.front().columns);
}

QTEST_MAIN(BluebeamTest)

#include "tst_bluebeamtest.moc"
