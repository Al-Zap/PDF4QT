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
#include "pdfannotation.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfexception.h"
#include "pdfobjectutils.h"
#include "pdfparser.h"
#include "pdfstreamfilters.h"

#include <QXmlStreamReader>
#include <QCryptographicHash>

#include <map>
#include <set>
#include <algorithm>
#include <cctype>

namespace pdf
{

class PDFBluebeamHelper
{
public:
    PDFBluebeamHelper() = delete;

    /// Objects parsed from the data of a tool - the annotation dictionary
    /// and the indirect objects
    struct ParsedObjects
    {
        PDFObject main;
        std::map<PDFObjectReference, PDFObject> objects;
    };

    static void parseObjects(const QByteArray& data, ParsedObjects& result);
    static bool isZlibHeader(const QByteArray& data);
    static QByteArray uncompress(const QByteArray& data);
    static QRectF getGeometryBounds(const PDFDocumentDataLoaderDecorator& loader, const PDFDictionary* dictionary);
    static PDFObject createRectangle(const QRectF& rectangle);
    static QString normalizeName(const QString& name);
    static PDFMarkupColumnType getColumnType(const PDFBluebeam::Column& column);
    static bool isColumnDefinitions(const PDFObjectStorage* storage, const PDFObject& object);
    static QStringList readStrings(const PDFObjectStorage* storage, const PDFObject& object);
};

bool PDFBluebeamHelper::isZlibHeader(const QByteArray& data)
{
    if (data.size() < 2)
    {
        return false;
    }

    const uchar first = uchar(data[0]);
    const uchar second = uchar(data[1]);
    return (first & 0x0F) == 8 && ((first << 8) | second) % 31 == 0;
}

QByteArray PDFBluebeamHelper::uncompress(const QByteArray& data)
{
    try
    {
        PDFFlateDecodeFilter filter;
        PDFObjectFetcher fetcher = [](const PDFObject& object) -> const PDFObject& { return object; };
        return filter.apply(data, fetcher, PDFObject(), nullptr);
    }
    catch (const PDFException&)
    {
        return QByteArray();
    }
}

void PDFBluebeamHelper::parseObjects(const QByteArray& data, ParsedObjects& result)
{
    if (data.isEmpty())
    {
        return;
    }

    try
    {
        PDFParsingContext context([](PDFParsingContext*, PDFObjectReference) { return PDFObject(); });
        PDFParser parser(data, &context, PDFParser::AllowStreams);

        while (parser.lookahead().type != PDFLexicalAnalyzer::TokenType::EndOfFile)
        {
            PDFObject object = parser.getObject();

            if (object.isInt())
            {
                // Indirect object "N G obj ... endobj"
                PDFObject generation = parser.getObject();
                if (!generation.isInt() || !parser.fetchCommand("obj"))
                {
                    break;
                }

                PDFObject value = parser.getObject();
                parser.fetchCommand("endobj");
                result.objects[PDFObjectReference(object.getInteger(), generation.getInteger())] = std::move(value);
                continue;
            }

            if (result.main.isNull() && object.isDictionary())
            {
                result.main = std::move(object);
                continue;
            }

            break;
        }
    }
    catch (const PDFException&)
    {
        // Objects parsed until the error are used
    }
}

QRectF PDFBluebeamHelper::getGeometryBounds(const PDFDocumentDataLoaderDecorator& loader, const PDFDictionary* dictionary)
{
    QRectF bounds;
    std::vector<PDFReal> points;

    for (const char* key : { "Vertices", "L", "CL", "QuadPoints" })
    {
        std::vector<PDFReal> numbers = loader.readNumberArrayFromDictionary(dictionary, key);
        points.insert(points.end(), numbers.cbegin(), numbers.cend());
    }

    const PDFObject& inkList = dictionary->get("InkList");
    if (inkList.isArray())
    {
        const PDFArray* array = inkList.getArray();
        for (size_t i = 0; i < array->getCount(); ++i)
        {
            std::vector<PDFReal> numbers = loader.readNumberArray(array->getItem(i));
            points.insert(points.end(), numbers.cbegin(), numbers.cend());
        }
    }

    if (points.size() < 2)
    {
        return QRectF();
    }

    // Extremes of the points (a horizontal line has zero height)
    PDFReal left = points[0];
    PDFReal right = points[0];
    PDFReal bottom = points[1];
    PDFReal top = points[1];
    for (size_t i = 0; i + 1 < points.size(); i += 2)
    {
        left = qMin(left, points[i]);
        right = qMax(right, points[i]);
        bottom = qMin(bottom, points[i + 1]);
        top = qMax(top, points[i + 1]);
    }
    bounds = QRectF(QPointF(left, bottom), QPointF(right, top));
    return bounds;
}

PDFObject PDFBluebeamHelper::createRectangle(const QRectF& rectangle)
{
    PDFArrayBuilder array;
    array.appendItem(PDFObject::createReal(rectangle.left()));
    array.appendItem(PDFObject::createReal(rectangle.top()));
    array.appendItem(PDFObject::createReal(rectangle.right()));
    array.appendItem(PDFObject::createReal(rectangle.bottom()));
    return PDFObject::createArray(std::move(array));
}

QString PDFBluebeamHelper::normalizeName(const QString& name)
{
    return name.simplified().toLower();
}

PDFMarkupColumnType PDFBluebeamHelper::getColumnType(const PDFBluebeam::Column& column)
{
    const QString subtype = column.subtype.toLower();

    if (!column.expression.trimmed().isEmpty() || subtype.contains("formula") || subtype.contains("expression"))
    {
        return PDFMarkupColumnType::Formula;
    }
    if (subtype.contains("number") || subtype.contains("currency") || subtype.contains("decimal") || subtype.contains("percent") || subtype.contains("integer"))
    {
        return PDFMarkupColumnType::Number;
    }
    if (subtype.contains("date"))
    {
        return PDFMarkupColumnType::Date;
    }
    if (subtype.contains("yesno") || subtype.contains("check") || subtype.contains("bool"))
    {
        return PDFMarkupColumnType::Check;
    }
    if ((subtype.contains("choice") || subtype.contains("drop") || subtype.contains("list")) && !column.choices.isEmpty())
    {
        return PDFMarkupColumnType::Choice;
    }
    return PDFMarkupColumnType::Text;
}

QStringList PDFBluebeamHelper::readStrings(const PDFObjectStorage* storage, const PDFObject& object)
{
    QStringList result;
    PDFDocumentDataLoaderDecorator loader(storage);

    const PDFObject& dereferenced = storage->getObject(object);
    if (!dereferenced.isArray())
    {
        return result;
    }

    const PDFArray* array = dereferenced.getArray();
    for (size_t i = 0; i < array->getCount(); ++i)
    {
        const PDFObject& item = storage->getObject(array->getItem(i));
        QString text;
        if (item.isDictionary())
        {
            const PDFDictionary* dictionary = item.getDictionary();
            text = loader.readTextStringFromDictionary(dictionary, "Name", QString());
            if (text.isEmpty())
            {
                text = loader.readTextStringFromDictionary(dictionary, "Value", QString());
            }
        }
        else if (item.isString())
        {
            text = loader.readTextString(item, QString());
        }
        else if (item.isName())
        {
            text = QString::fromUtf8(item.getString());
        }
        else if (item.isInt() || item.isReal())
        {
            text = QString::number(loader.readNumber(item, 0.0));
        }

        text = text.trimmed();
        if (!text.isEmpty() && !result.contains(text))
        {
            result << text;
        }
    }

    return result;
}

bool PDFBluebeamHelper::isColumnDefinitions(const PDFObjectStorage* storage, const PDFObject& object)
{
    const PDFObject& dereferenced = storage->getObject(object);
    if (!dereferenced.isArray() || dereferenced.getArray()->getCount() == 0)
    {
        return false;
    }

    const PDFArray* array = dereferenced.getArray();
    for (size_t i = 0; i < array->getCount(); ++i)
    {
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(array->getItem(i));
        if (!dictionary || !dictionary->hasKey("Name") || (!dictionary->hasKey("DisplayOrder") && !dictionary->hasKey("Subtype")))
        {
            return false;
        }
    }

    return true;
}

bool PDFBluebeam::isToolSet(const QByteArray& data)
{
    QXmlStreamReader reader(data);
    while (!reader.atEnd())
    {
        if (reader.readNext() == QXmlStreamReader::StartElement)
        {
            return reader.name() == QLatin1String("BluebeamRevuToolSet");
        }
    }
    return false;
}

PDFBluebeam::ToolSet PDFBluebeam::readToolSet(const QByteArray& data, bool* ok)
{
    ToolSet toolSet;

    if (ok)
    {
        *ok = false;
    }

    QXmlStreamReader reader(data);
    if (!reader.readNextStartElement() || reader.name() != QLatin1String("BluebeamRevuToolSet"))
    {
        return toolSet;
    }

    while (reader.readNextStartElement())
    {
        if (reader.name() == QLatin1String("Title"))
        {
            toolSet.title = reader.readElementText().trimmed();
        }
        else if (reader.name() == QLatin1String("ToolChestItem"))
        {
            std::map<QString, QString> elements;
            while (reader.readNextStartElement())
            {
                const QString elementName = reader.name().toString();
                elements[elementName] = reader.readElementText(QXmlStreamReader::IncludeChildElements);
            }

            const QString name = elements["Name"].trimmed();
            const QString type = elements["Type"].trimmed();
            const QByteArray raw = decodeData(elements["Raw"].toLatin1());
            const QByteArray resources = decodeData(elements["Resource"].toLatin1());

            PDFToolChestItem item = createToolChestItem(name, type, raw, resources);
            if (item.isValid())
            {
                toolSet.items.push_back(std::move(item));
            }
            else
            {
                toolSet.skippedTools << (name.isEmpty() ? type : name);
            }
        }
        else
        {
            reader.skipCurrentElement();
        }
    }

    if (reader.hasError() && reader.error() != QXmlStreamReader::PrematureEndOfDocumentError)
    {
        // Damaged file - tools read before the error are kept
        if (toolSet.items.empty())
        {
            return toolSet;
        }
    }

    if (ok)
    {
        *ok = true;
    }
    return toolSet;
}

QByteArray PDFBluebeam::decodeData(const QByteArray& text)
{
    QByteArray simplified = text;
    simplified.replace(' ', QByteArray()).replace('\n', QByteArray()).replace('\r', QByteArray()).replace('\t', QByteArray());
    if (simplified.isEmpty())
    {
        return QByteArray();
    }

    const bool isHex = simplified.size() % 2 == 0 && std::all_of(simplified.cbegin(), simplified.cend(), [](char c) { return std::isxdigit(uchar(c)); });
    if (isHex)
    {
        const QByteArray bytes = QByteArray::fromHex(simplified);
        if (PDFBluebeamHelper::isZlibHeader(bytes))
        {
            QByteArray uncompressed = PDFBluebeamHelper::uncompress(bytes);
            if (!uncompressed.isEmpty())
            {
                return uncompressed;
            }
        }
        return bytes;
    }

    // Base 64 of compressed data
    const QByteArray::FromBase64Result base64 = QByteArray::fromBase64Encoding(simplified, QByteArray::AbortOnBase64DecodingErrors);
    if (base64 && PDFBluebeamHelper::isZlibHeader(*base64))
    {
        QByteArray uncompressed = PDFBluebeamHelper::uncompress(*base64);
        if (!uncompressed.isEmpty())
        {
            return uncompressed;
        }
    }

    return text.trimmed();
}

QByteArray PDFBluebeam::encodeData(const QByteArray& data)
{
    // PDFFlateDecodeFilter::compress writes the zlib stream (with the header)
    return PDFFlateDecodeFilter::compress(data).toHex().toUpper();
}

QByteArray PDFBluebeam::getSubtypeFromType(const QString& type)
{
    QString name = type.section(QChar('.'), -1).trimmed();
    if (name.startsWith("Annotation", Qt::CaseInsensitive))
    {
        name = name.mid(10);
    }

    const QString key = name.toLower();
    static const std::pair<const char*, const char*> subtypes[] = {
        { "circle", "Circle" },
        { "ellipse", "Circle" },
        { "square", "Square" },
        { "rectangle", "Square" },
        { "polygon", "Polygon" },
        { "polyline", "PolyLine" },
        { "line", "Line" },
        { "arrow", "Line" },
        { "ink", "Ink" },
        { "pen", "Ink" },
        { "freetext", "FreeText" },
        { "textbox", "FreeText" },
        { "callout", "FreeText" },
        { "stamp", "Stamp" },
        { "image", "Stamp" },
        { "text", "Text" },
        { "note", "Text" },
        { "highlight", "Highlight" },
        { "underline", "Underline" },
        { "strikeout", "StrikeOut" },
        { "squiggly", "Squiggly" },
        { "caret", "Caret" },
        { "fileattachment", "FileAttachment" },
        { "sound", "Sound" },
        // Measurements
        { "measurearea", "Polygon" },
        { "measurevolume", "Polygon" },
        { "measureperimeter", "PolyLine" },
        { "measurepolylength", "PolyLine" },
        { "measurelength", "Line" },
        { "measuredistance", "Line" },
        { "measureangle", "PolyLine" },
        { "measureradius", "Circle" },
        { "measurediameter", "Circle" },
    };

    for (const auto& [typeKey, subtype] : subtypes)
    {
        if (key == QLatin1String(typeKey))
        {
            return subtype;
        }
    }

    return QByteArray();
}

PDFToolChestItem PDFBluebeam::createToolChestItem(const QString& name, const QString& type, const QByteArray& raw, const QByteArray& resources)
{
    PDFToolChestItem item;

    PDFBluebeamHelper::ParsedObjects parsed;
    PDFBluebeamHelper::parseObjects(raw, parsed);
    PDFBluebeamHelper::parseObjects(resources, parsed);

    if (parsed.main.isNull())
    {
        // Only indirect objects - the annotation is the first annotation dictionary
        for (const auto& [reference, object] : parsed.objects)
        {
            if (!object.isDictionary())
            {
                continue;
            }

            const PDFDictionary* dictionary = object.getDictionary();
            const PDFObject& typeObject = dictionary->get("Type");
            if ((typeObject.isName() && typeObject.getString() == "Annot") || (parsed.main.isNull() && dictionary->hasKey("Subtype") && !dictionary->hasKey("BBox")))
            {
                parsed.main = object;
                parsed.objects.erase(reference);
                break;
            }
        }
    }

    if (parsed.main.isNull() || !parsed.main.isDictionary())
    {
        return item;
    }

    try
    {
        PDFDocumentBuilder builder;
        builder.createDocument();
        const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 612, 792));

        // Objects get new numbers, references to missing objects become references to null
        std::map<PDFObjectReference, PDFObjectReference> mapping;
        for (const auto& entry : parsed.objects)
        {
            mapping[entry.first] = builder.addObject(PDFObject());
        }

        const PDFObjectReference nullReference = builder.addObject(PDFObject());
        std::set<PDFObjectReference> references = PDFObjectUtils::getDirectReferences(parsed.main);
        for (const auto& entry : parsed.objects)
        {
            std::set<PDFObjectReference> objectReferences = PDFObjectUtils::getDirectReferences(entry.second);
            references.insert(objectReferences.cbegin(), objectReferences.cend());
        }
        for (const PDFObjectReference& reference : references)
        {
            if (!mapping.count(reference))
            {
                mapping[reference] = nullReference;
            }
        }

        for (const auto& entry : parsed.objects)
        {
            builder.setObject(mapping.at(entry.first), PDFObjectUtils::replaceReferences(entry.second, mapping));
        }

        PDFObject annotationObject = PDFObjectUtils::replaceReferences(parsed.main, mapping);
        PDFDictionaryBuilder dictionary(*annotationObject.getDictionary());

        // Annotation of the tool
        dictionary.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Annot"));
        const PDFObject& subtypeObject = dictionary.get("Subtype");
        if (!subtypeObject.isName())
        {
            const QByteArray subtype = getSubtypeFromType(type);
            if (subtype.isEmpty())
            {
                return item;
            }
            dictionary.setEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName(subtype));
        }
        for (const char* key : { "P", "Popup", "IRT", "Parent", "RT", "NM" })
        {
            dictionary.removeEntry(key);
        }
        if (!dictionary.hasKey("F"))
        {
            dictionary.setEntry(PDFInplaceOrMemoryString("F"), PDFObject::createInteger(4));
        }
        dictionary.setEntry(PDFInplaceOrMemoryString("P"), PDFObject::createReference(page));

        // Rectangle - the geometry must lie inside of it
        PDFDocumentDataLoaderDecorator loader(builder.getStorage());
        const PDFDictionary* currentDictionary = dictionary.getDictionary();
        QRectF rectangle = loader.readRectangle(currentDictionary->get("Rect"), QRectF()).normalized();
        QRectF geometry = PDFBluebeamHelper::getGeometryBounds(loader, currentDictionary);
        if (geometry.isValid() || (!geometry.isNull() && (geometry.width() > 0.0 || geometry.height() > 0.0)))
        {
            PDFReal margin = 1.0;
            if (const PDFDictionary* borderStyle = builder.getStorage()->getDictionaryFromObject(currentDictionary->get("BS")))
            {
                margin = loader.readNumberFromDictionary(borderStyle, "W", 1.0);
            }
            margin = qMax(margin, 1.0) * 4.0;
            geometry.adjust(-margin, -margin, margin, margin);

            if (!rectangle.isValid() || !rectangle.contains(geometry))
            {
                rectangle = rectangle.isValid() && rectangle.intersects(geometry) ? rectangle.united(geometry) : geometry;
            }
        }
        if (!rectangle.isValid())
        {
            // Stamps and symbols - size of the appearance stream
            QSizeF size(36.0, 36.0);
            if (const PDFDictionary* appearance = builder.getStorage()->getDictionaryFromObject(currentDictionary->get("AP")))
            {
                const PDFObject& normal = builder.getStorage()->getObject(appearance->get("N"));
                if (normal.isStream())
                {
                    const QRectF box = loader.readRectangle(normal.getStream()->getDictionary()->get("BBox"), QRectF()).normalized();
                    if (box.isValid())
                    {
                        size = box.size();
                    }
                }
            }
            rectangle = QRectF(QPointF(0.0, 0.0), size);
        }
        dictionary.setEntry(PDFInplaceOrMemoryString("Rect"), PDFBluebeamHelper::createRectangle(rectangle));

        const bool hasSubject = dictionary.hasKey("Subj");
        const PDFObjectReference annotation = builder.addObject(PDFObject::createDictionary(std::move(dictionary)));

        // Name of the tool is the subject, if the markup has none
        if (!hasSubject && !name.isEmpty())
        {
            PDFObjectFactory factory;
            factory.beginDictionary();
            factory.beginDictionaryItem("Subj");
            factory << name;
            factory.endDictionaryItem();
            factory.endDictionary();
            builder.mergeTo(annotation, factory.takeObject());
        }

        PDFArrayBuilder annotations;
        annotations.appendItem(PDFObject::createReference(annotation));
        PDFDictionaryBuilder pageEntries;
        pageEntries.setEntry(PDFInplaceOrMemoryString("Annots"), PDFObject::createArray(std::move(annotations)));
        builder.appendTo(page, PDFObject::createDictionary(std::move(pageEntries)));

        // Markups without the appearance get one (lines, polygons, clouds...)
        builder.updateAnnotationAppearanceStreams(annotation, true);

        const PDFDocument document = builder.build();
        PDFAnnotationPtr parsedAnnotation = PDFAnnotation::parse(&document.getStorage(), annotation);
        if (!parsedAnnotation || !parsedAnnotation->asMarkupAnnotation())
        {
            return item;
        }

        item = PDFToolChest::createItem(&document, { annotation }, name);
        if (item.isValid())
        {
            QCryptographicHash hash(QCryptographicHash::Sha1);
            hash.addData(type.toUtf8());
            hash.addData(raw);
            hash.addData(resources);
            item.id = QStringLiteral("bluebeam-") + QString::fromLatin1(hash.result().toHex().left(24));
        }
    }
    catch (const PDFException&)
    {
        item = PDFToolChestItem();
    }

    return item;
}

std::vector<PDFBluebeam::Column> PDFBluebeam::getColumns(const PDFDocument* document)
{
    std::vector<Column> columns;
    if (!document)
    {
        return columns;
    }

    const PDFObjectStorage* storage = &document->getStorage();

    const PDFDictionary* trailerDictionary = storage->getDictionaryFromObject(storage->getTrailerDictionary());
    const PDFDictionary* catalogDictionary = trailerDictionary ? storage->getDictionaryFromObject(trailerDictionary->get("Root")) : nullptr;
    if (!catalogDictionary)
    {
        return columns;
    }

    // Definitions are an array of dictionaries (Name, Subtype, DisplayOrder, ...).
    // Entries of Bluebeam (BSI...) are searched first, also one level deeper.
    PDFObject definitions;
    for (int pass = 0; pass < 2 && definitions.isNull(); ++pass)
    {
        for (size_t i = 0; i < catalogDictionary->getCount() && definitions.isNull(); ++i)
        {
            const QByteArray key = catalogDictionary->getKey(i).getString();
            const bool isBluebeamKey = key.startsWith("BSI");
            if ((pass == 0) != isBluebeamKey)
            {
                continue;
            }

            const PDFObject& value = storage->getObject(catalogDictionary->getValue(i));
            if (PDFBluebeamHelper::isColumnDefinitions(storage, value))
            {
                definitions = value;
            }
            else if (isBluebeamKey && value.isDictionary())
            {
                const PDFDictionary* dictionary = value.getDictionary();
                for (size_t j = 0; j < dictionary->getCount(); ++j)
                {
                    const PDFObject& innerValue = storage->getObject(dictionary->getValue(j));
                    if (PDFBluebeamHelper::isColumnDefinitions(storage, innerValue))
                    {
                        definitions = innerValue;
                        break;
                    }
                }
            }
        }
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    if (definitions.isArray())
    {
        const PDFArray* array = definitions.getArray();
        for (size_t i = 0; i < array->getCount(); ++i)
        {
            const PDFDictionary* dictionary = storage->getDictionaryFromObject(array->getItem(i));

            Column column;
            column.index = int(i);
            column.name = loader.readTextStringFromDictionary(dictionary, "Name", QString()).simplified();
            column.subtype = QString::fromLatin1(loader.readNameFromDictionary(dictionary, "Subtype"));
            if (column.subtype.isEmpty())
            {
                column.subtype = loader.readTextStringFromDictionary(dictionary, "Subtype", QString());
            }
            column.displayOrder = int(loader.readIntegerFromDictionary(dictionary, "DisplayOrder", PDFInteger(i)));
            column.expression = loader.readTextStringFromDictionary(dictionary, "Expression", QString()).trimmed();
            for (const char* key : { "Items", "Choices", "Values", "Options", "Opt" })
            {
                if (column.choices.isEmpty())
                {
                    column.choices = PDFBluebeamHelper::readStrings(storage, dictionary->get(key));
                }
            }
            for (const char* key : { "Default", "DefaultValue", "DV" })
            {
                if (column.defaultValue.isEmpty())
                {
                    column.defaultValue = loader.readTextStringFromDictionary(dictionary, key, QString()).trimmed();
                }
            }

            if (column.name.isEmpty())
            {
                column.name = PDFTranslationContext::tr("Bluebeam Column %1").arg(i + 1);
            }
            columns.push_back(std::move(column));
        }

        return columns;
    }

    // No definitions - columns are created from the values of the markups
    size_t count = 0;
    const PDFCatalog* catalog = document->getCatalog();
    for (size_t pageIndex = 0; pageIndex < catalog->getPageCount(); ++pageIndex)
    {
        for (const PDFObjectReference& annotation : catalog->getPage(pageIndex)->getAnnotations())
        {
            const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
            const PDFObject& data = dictionary ? storage->getObject(dictionary->get(COLUMN_DATA_KEY)) : PDFObject();
            if (data.isArray())
            {
                count = qMax(count, data.getArray()->getCount());
            }
        }
    }

    for (size_t i = 0; i < count; ++i)
    {
        Column column;
        column.index = int(i);
        column.name = PDFTranslationContext::tr("Bluebeam Column %1").arg(i + 1);
        column.subtype = QStringLiteral("Text");
        column.displayOrder = int(i);
        columns.push_back(std::move(column));
    }

    return columns;
}

QStringList PDFBluebeam::getColumnData(const PDFObjectStorage* storage, PDFObjectReference annotation)
{
    QStringList result;

    const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
    const PDFObject& data = dictionary ? storage->getObject(dictionary->get(COLUMN_DATA_KEY)) : PDFObject();
    if (!data.isArray())
    {
        return result;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    const PDFArray* array = data.getArray();
    for (size_t i = 0; i < array->getCount(); ++i)
    {
        const PDFObject& item = storage->getObject(array->getItem(i));
        if (item.isInt() || item.isReal())
        {
            result << QString::number(loader.readNumber(item, 0.0), 'g', 12);
        }
        else if (item.isName())
        {
            result << QString::fromUtf8(item.getString());
        }
        else if (item.isBool())
        {
            result << (item.getBool() ? QStringLiteral("Yes") : QString());
        }
        else
        {
            result << loader.readTextString(item, QString()).trimmed();
        }
    }

    return result;
}

void PDFBluebeam::addColumnValues(const PDFObjectStorage* storage, PDFObjectReference annotation, PDFMarkupColumnSet::Values& values)
{
    const QStringList data = getColumnData(storage, annotation);
    for (int i = 0; i < data.size(); ++i)
    {
        if (!data[i].isEmpty())
        {
            values[QString::fromLatin1(VALUE_KEY_PREFIX) + QString::number(i)] = data[i];
        }
    }
}

void PDFBluebeam::addMarkupColumns(const PDFDocument* document, PDFMarkupColumns& columns)
{
    std::vector<Column> bluebeamColumns = getColumns(document);
    if (bluebeamColumns.empty())
    {
        return;
    }

    std::stable_sort(bluebeamColumns.begin(), bluebeamColumns.end(), [](const Column& left, const Column& right) { return left.displayOrder < right.displayOrder; });

    const QStringList builtInNames = PDFMarkupColumnSet::getBuiltInNames();
    std::vector<size_t> addedFormulaColumns;

    for (const Column& bluebeamColumn : bluebeamColumns)
    {
        QString name = bluebeamColumn.name;
        name.remove(QChar('[')).remove(QChar(']'));
        name = name.simplified();
        if (std::any_of(builtInNames.cbegin(), builtInNames.cend(), [&name](const QString& builtInName) { return builtInName.compare(name, Qt::CaseInsensitive) == 0; }))
        {
            name = PDFTranslationContext::tr("%1 (Bluebeam)").arg(name);
        }

        const QString normalizedName = PDFBluebeamHelper::normalizeName(name);
        auto it = std::find_if(columns.begin(), columns.end(), [&normalizedName](const PDFMarkupColumn& column) { return PDFBluebeamHelper::normalizeName(column.name) == normalizedName; });
        if (it != columns.end())
        {
            // Column of the document with the same name gets the values of Bluebeam
            if (it->bluebeamIndex < 0)
            {
                it->bluebeamIndex = bluebeamColumn.index;
            }
            continue;
        }

        PDFMarkupColumn column;
        column.id = QString::fromLatin1(COLUMN_ID_PREFIX) + QString::number(bluebeamColumn.index);
        while (std::any_of(columns.cbegin(), columns.cend(), [&column](const PDFMarkupColumn& existingColumn) { return existingColumn.id == column.id; }))
        {
            column.id += QChar('_');
        }
        column.name = name;
        column.type = PDFBluebeamHelper::getColumnType(bluebeamColumn);
        column.choices = bluebeamColumn.choices;
        column.defaultValue = bluebeamColumn.defaultValue;
        column.bluebeamIndex = bluebeamColumn.index;
        if (column.type == PDFMarkupColumnType::Formula)
        {
            column.formula = bluebeamColumn.expression;
            addedFormulaColumns.push_back(columns.size());
        }
        if (column.type == PDFMarkupColumnType::Number || column.type == PDFMarkupColumnType::Formula)
        {
            column.total = PDFMarkupColumnTotal::Sum;
            if (bluebeamColumn.subtype.contains("currency", Qt::CaseInsensitive))
            {
                column.decimals = 2;
            }
        }
        columns.push_back(std::move(column));
    }

    // Formulas, which can't be evaluated here (unknown names, other syntax), show
    // the values of Bluebeam. Formulas are switched on one by one, so a formula,
    // which can't be used, does not switch off the others (formulas can use the
    // other formulas, so it is repeated, while a formula is switched on).
    std::vector<QString> formulas;
    for (size_t index : addedFormulaColumns)
    {
        PDFMarkupColumn& column = columns[index];
        formulas.push_back(column.formula);
        column.type = PDFMarkupColumnType::Text;
        column.formula.clear();
        column.total = PDFMarkupColumnTotal::None;
    }

    bool changed = true;
    std::vector<bool> enabled(addedFormulaColumns.size(), false);
    while (changed)
    {
        changed = false;
        for (size_t i = 0; i < addedFormulaColumns.size(); ++i)
        {
            if (enabled[i])
            {
                continue;
            }

            PDFMarkupColumn& column = columns[addedFormulaColumns[i]];
            column.type = PDFMarkupColumnType::Formula;
            column.formula = formulas[i];
            column.total = PDFMarkupColumnTotal::Sum;

            if (PDFMarkupColumnSet::validate(columns).isEmpty())
            {
                enabled[i] = true;
                changed = true;
            }
            else
            {
                column.type = PDFMarkupColumnType::Text;
                column.formula.clear();
                column.total = PDFMarkupColumnTotal::None;
            }
        }
    }
}

}   // namespace pdf
