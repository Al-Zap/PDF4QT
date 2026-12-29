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

#include "pdfmarkupcaption.h"
#include "pdfmarkuplayers.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfmarkupcolumns.h"

#include <QLocale>

#include <set>

namespace pdf
{

/// Helper functions of the custom captions
class PDFMarkupCaptionHelper
{
public:
    PDFMarkupCaptionHelper() = delete;

    /// Field of the template
    struct Token
    {
        bool isField = false;
        QString text;       ///< Literal text, or the name of the field (lower case)
        int decimals = -1;  ///< Number of decimals of a measured value, -1 = default
    };

    static std::vector<Token> parse(const QString& captionTemplate)
    {
        std::vector<Token> tokens;
        QString literal;

        auto flushLiteral = [&]()
        {
            if (!literal.isEmpty())
            {
                tokens.push_back(Token{ false, literal, -1 });
                literal.clear();
            }
        };

        const qsizetype length = captionTemplate.size();
        for (qsizetype i = 0; i < length; ++i)
        {
            const QChar character = captionTemplate[i];
            if (character == QChar('{'))
            {
                if (i + 1 < length && captionTemplate[i + 1] == QChar('{'))
                {
                    literal += character;
                    ++i;
                    continue;
                }

                const qsizetype end = captionTemplate.indexOf(QChar('}'), i + 1);
                if (end < 0)
                {
                    literal += captionTemplate.mid(i);
                    break;
                }

                QString field = captionTemplate.mid(i + 1, end - i - 1).trimmed();
                int decimals = -1;
                const qsizetype colon = field.indexOf(QChar(':'));
                if (colon >= 0)
                {
                    bool ok = false;
                    const int value = field.mid(colon + 1).trimmed().toInt(&ok);
                    if (ok && value >= 0 && value <= 6)
                    {
                        decimals = value;
                    }
                    field = field.left(colon).trimmed();
                }

                flushLiteral();
                tokens.push_back(Token{ true, field.toLower(), decimals });
                i = end;
                continue;
            }

            if (character == QChar('}') && i + 1 < length && captionTemplate[i + 1] == QChar('}'))
            {
                ++i;
            }
            literal += character;
        }

        flushLiteral();
        return tokens;
    }

    static QString formatValue(PDFReal value, int decimals)
    {
        if (decimals < 0)
        {
            return PDFMarkupsList::formatValue(value);
        }
        return QString::number(value, 'f', decimals);
    }

    static QString formatValueWithUnit(PDFReal value, const QString& unit, int decimals)
    {
        const QString text = decimals < 0 ? PDFMarkupsList::formatValue(value, unit) : formatValue(value, decimals);
        return unit.isEmpty() ? text : QString("%1 %2").arg(text, unit);
    }

    static QString getFieldValue(const Token& token, const PDFMarkupCaption::Context& context)
    {
        const PDFMarkupsListItem& item = context.item;
        const QString& field = token.text;

        // Custom column of the markups list with the name of the field
        const PDFMarkupColumn* column = nullptr;
        const PDFMarkupColumnValue* columnValue = nullptr;
        if (item.columns)
        {
            for (size_t i = 0; i < item.columns->size() && i < item.columnValues.size(); ++i)
            {
                if ((*item.columns)[i].name.simplified().toLower() == field)
                {
                    column = &(*item.columns)[i];
                    columnValue = &item.columnValues[i];
                    break;
                }
            }
        }

        // Own fields have precedence, so a field of the user can override a computed value
        // (an empty own field doesn't hide the value of a column)
        auto it = context.fields.find(field);
        if (it != context.fields.cend() && (!column || !it->second.isEmpty()))
        {
            return it->second;
        }

        if (column)
        {
            if (!columnValue->applies)
            {
                return QString();
            }
            if (columnValue->hasNumber() && column->type != PDFMarkupColumnType::Check)
            {
                PDFMarkupColumn formatColumn = *column;
                if (token.decimals >= 0)
                {
                    formatColumn.decimals = token.decimals;
                }
                return PDFMarkupColumnSet::formatNumber(formatColumn, columnValue->number, true);
            }
            return columnValue->text;
        }

        if (field == "subject")
        {
            return item.subject;
        }
        if (field == "type")
        {
            return item.getLabel();
        }
        if (field == "kind")
        {
            return PDFMarkupsList::getKindName(item.kind);
        }
        if (field == "length")
        {
            return item.hasLength() ? formatValueWithUnit(item.length, item.lengthUnit, token.decimals) : QString();
        }
        if (field == "perimeter")
        {
            return item.hasArea() && item.hasLength() ? formatValueWithUnit(item.length, item.lengthUnit, token.decimals) : QString();
        }
        if (field == "area")
        {
            return item.hasArea() ? formatValueWithUnit(item.area, item.areaUnit, token.decimals) : QString();
        }
        if (field == "angle")
        {
            return item.hasAngle() ? QString("%1°").arg(formatValue(item.angle, token.decimals)) : QString();
        }
        if (field == "measurement")
        {
            return PDFMarkupsList::getMeasurementText(item);
        }
        if (field == "count")
        {
            return QString::number(context.sheetCount);
        }
        if (field == "total")
        {
            return QString::number(context.totalCount);
        }
        if (field == "sheet")
        {
            return item.sheet;
        }
        if (field == "page")
        {
            return item.pageIndex >= 0 ? QString::number(item.pageIndex + 1) : QString();
        }
        if (field == "author")
        {
            return item.author;
        }
        if (field == "date")
        {
            return item.modified.isValid() ? QLocale::system().toString(item.modified.date(), QLocale::ShortFormat) : QString();
        }
        if (field == "layer")
        {
            return item.layer;
        }
        if (field == "scale")
        {
            return item.scale;
        }
        if (field == "status")
        {
            return PDFMarkupsList::getStatusName(item.status);
        }

        return QString();
    }

    static QString getContents(const PDFObjectStorage* storage, PDFObjectReference annotation)
    {
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
        PDFDocumentDataLoaderDecorator loader(storage);
        return dictionary ? loader.readTextStringFromDictionary(dictionary, "Contents", QString()) : QString();
    }
};

QStringList PDFMarkupCaption::getStandardFieldNames()
{
    return { "type", "subject", "kind", "length", "area", "perimeter", "angle", "measurement",
             "count", "total", "sheet", "page", "layer", "scale", "author", "date", "status" };
}

QString PDFMarkupCaption::getFieldDescription(const QString& field)
{
    const QString name = field.toLower();
    if (name == "name") { return PDFTranslationContext::tr("Name of the markup (filled in by you)"); }
    if (name == "type") { return PDFTranslationContext::tr("Type - subject, fixture type of a count marker, or the kind of the markup"); }
    if (name == "subject") { return PDFTranslationContext::tr("Subject of the markup"); }
    if (name == "kind") { return PDFTranslationContext::tr("Kind of the markup (Length, Area, Cloud...)"); }
    if (name == "length") { return PDFTranslationContext::tr("Measured length (perimeter of an area) with the unit, {length:1} = one decimal"); }
    if (name == "area") { return PDFTranslationContext::tr("Measured area with the unit"); }
    if (name == "perimeter") { return PDFTranslationContext::tr("Perimeter of a measured area with the unit"); }
    if (name == "angle") { return PDFTranslationContext::tr("Measured angle"); }
    if (name == "measurement") { return PDFTranslationContext::tr("Measured value as shown in the markups list"); }
    if (name == "count") { return PDFTranslationContext::tr("Count of the markups of the same type on the sheet"); }
    if (name == "total") { return PDFTranslationContext::tr("Count of the markups of the same type on all sheets"); }
    if (name == "sheet") { return PDFTranslationContext::tr("Name of the sheet"); }
    if (name == "page") { return PDFTranslationContext::tr("Page number"); }
    if (name == "layer") { return PDFTranslationContext::tr("Markup layer"); }
    if (name == "scale") { return PDFTranslationContext::tr("Scale of the measurement"); }
    if (name == "author") { return PDFTranslationContext::tr("Author"); }
    if (name == "date") { return PDFTranslationContext::tr("Date of the last change"); }
    if (name == "status") { return PDFTranslationContext::tr("Review status"); }
    return PDFTranslationContext::tr("Own field (filled in by you)");
}

QStringList PDFMarkupCaption::getTemplateFieldNames(const QString& captionTemplate)
{
    QStringList result;
    for (const PDFMarkupCaptionHelper::Token& token : PDFMarkupCaptionHelper::parse(captionTemplate))
    {
        if (token.isField && !token.text.isEmpty() && !result.contains(token.text))
        {
            result << token.text;
        }
    }
    return result;
}

QStringList PDFMarkupCaption::getOwnFieldNames(const QString& captionTemplate, const QStringList& columnNames)
{
    const QStringList standardFields = getStandardFieldNames();
    QStringList lowerColumnNames;
    for (const QString& name : columnNames)
    {
        lowerColumnNames << name.simplified().toLower();
    }

    QStringList result;
    for (const QString& field : getTemplateFieldNames(captionTemplate))
    {
        if (!standardFields.contains(field) && !lowerColumnNames.contains(field))
        {
            result << field;
        }
    }
    return result;
}

QString PDFMarkupCaption::evaluate(const QString& captionTemplate, const Context& context)
{
    QString text;
    for (const PDFMarkupCaptionHelper::Token& token : PDFMarkupCaptionHelper::parse(captionTemplate))
    {
        text += token.isField ? PDFMarkupCaptionHelper::getFieldValue(token, context) : token.text;
    }

    QStringList lines = text.split(QChar('\n'));
    for (QString& line : lines)
    {
        line = line.trimmed();
    }
    return lines.join(QChar('\n')).trimmed();
}

QString PDFMarkupCaption::getTemplate(const PDFObjectStorage* storage, PDFObjectReference annotation)
{
    const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
    PDFDocumentDataLoaderDecorator loader(storage);
    return dictionary ? loader.readTextStringFromDictionary(dictionary, CAPTION_KEY, QString()) : QString();
}

PDFMarkupCaption::Fields PDFMarkupCaption::getFields(const PDFObjectStorage* storage, PDFObjectReference annotation)
{
    Fields fields;

    const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
    const PDFDictionary* fieldsDictionary = dictionary ? storage->getDictionaryFromObject(dictionary->get(FIELDS_KEY)) : nullptr;
    if (!fieldsDictionary)
    {
        return fields;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    for (size_t i = 0, count = fieldsDictionary->getCount(); i < count; ++i)
    {
        const QString name = QString::fromUtf8(fieldsDictionary->getKey(i).getString()).toLower();
        fields[name] = loader.readTextString(fieldsDictionary->getValue(i), QString());
    }

    return fields;
}

void PDFMarkupCaption::setCaption(PDFDocumentBuilder* builder, PDFObjectReference annotation, const QString& captionTemplate, const Fields& fields)
{
    const PDFObjectStorage* storage = builder->getStorage();
    const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
    if (!dictionary)
    {
        return;
    }

    PDFDictionaryBuilder annotationBuilder(*dictionary);
    if (captionTemplate.trimmed().isEmpty())
    {
        annotationBuilder.removeEntry(CAPTION_KEY);
    }
    else
    {
        PDFObjectFactory factory;
        factory << captionTemplate;
        annotationBuilder.setEntry(PDFInplaceOrMemoryString(CAPTION_KEY), factory.takeObject());
    }

    PDFDictionaryBuilder fieldsBuilder;
    for (const auto& [name, value] : fields)
    {
        if (name.trimmed().isEmpty() || value.isEmpty())
        {
            continue;
        }

        PDFObjectFactory factory;
        factory << value;
        fieldsBuilder.setEntry(PDFInplaceOrMemoryString(name.trimmed().toLower().toUtf8()), factory.takeObject());
    }

    if (fieldsBuilder.isEmpty())
    {
        annotationBuilder.removeEntry(FIELDS_KEY);
    }
    else
    {
        annotationBuilder.setEntry(PDFInplaceOrMemoryString(FIELDS_KEY), PDFObject::createDictionary(std::move(fieldsBuilder)));
    }

    builder->setObject(annotation, PDFObject::createDictionary(std::move(annotationBuilder)));
}

bool PDFMarkupCaption::hasCaptions(const PDFDocument* document)
{
    if (!document)
    {
        return false;
    }

    const PDFObjectStorage* storage = &document->getStorage();
    const PDFCatalog* catalog = document->getCatalog();
    for (size_t pageIndex = 0, pageCount = catalog->getPageCount(); pageIndex < pageCount; ++pageIndex)
    {
        for (const PDFObjectReference& annotation : catalog->getPage(pageIndex)->getAnnotations())
        {
            const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
            if (dictionary && dictionary->hasKey(CAPTION_KEY))
            {
                return true;
            }
        }
    }

    return false;
}

std::vector<PDFMarkupCaption::Context> PDFMarkupCaption::createContexts(const PDFDocument* document, const std::vector<PDFObjectReference>& annotations)
{
    std::vector<Context> contexts(annotations.size());
    if (!document)
    {
        return contexts;
    }

    const PDFObjectStorage* storage = &document->getStorage();
    const PDFMarkupsListItems items = PDFMarkupsList::collect(document);

    // Counts of the markups with the same label and kind
    using Key = std::tuple<PDFInteger, QString, int>;
    std::map<Key, int> sheetCounts;
    std::map<std::pair<QString, int>, int> totalCounts;
    std::map<PDFObjectReference, size_t> itemIndices;
    for (size_t i = 0; i < items.size(); ++i)
    {
        const PDFMarkupsListItem& item = items[i];
        const QString label = item.getLabel();
        ++sheetCounts[Key(item.pageIndex, label, int(item.kind))];
        ++totalCounts[std::make_pair(label, int(item.kind))];
        itemIndices[item.annotation] = i;
    }

    for (size_t i = 0; i < annotations.size(); ++i)
    {
        Context& context = contexts[i];
        context.fields = getFields(storage, annotations[i]);

        auto it = itemIndices.find(annotations[i]);
        if (it == itemIndices.cend())
        {
            continue;
        }

        context.item = items[it->second];
        const QString label = context.item.getLabel();
        context.sheetCount = sheetCounts[Key(context.item.pageIndex, label, int(context.item.kind))];
        context.totalCount = totalCounts[std::make_pair(label, int(context.item.kind))];
    }

    return contexts;
}

std::vector<PDFObjectReference> PDFMarkupCaption::updateCaptions(PDFDocumentBuilder* builder, const PDFDocument* document)
{
    std::vector<PDFObjectReference> changed;
    if (!document)
    {
        return changed;
    }

    const PDFObjectStorage* storage = &document->getStorage();
    const PDFCatalog* catalog = document->getCatalog();

    std::vector<PDFObjectReference> annotations;
    for (size_t pageIndex = 0, pageCount = catalog->getPageCount(); pageIndex < pageCount; ++pageIndex)
    {
        for (const PDFObjectReference& annotation : catalog->getPage(pageIndex)->getAnnotations())
        {
            const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
            if (dictionary && dictionary->hasKey(CAPTION_KEY))
            {
                annotations.push_back(annotation);
            }
        }
    }

    if (annotations.empty())
    {
        return changed;
    }

    const std::vector<Context> contexts = createContexts(document, annotations);
    for (size_t i = 0; i < annotations.size(); ++i)
    {
        const QString captionTemplate = getTemplate(storage, annotations[i]);
        if (captionTemplate.trimmed().isEmpty() || !contexts[i].item.annotation.isValid())
        {
            continue;
        }

        const QString text = evaluate(captionTemplate, contexts[i]);
        if (text != PDFMarkupCaptionHelper::getContents(storage, annotations[i]))
        {
            builder->setAnnotationContents(annotations[i], text);
            builder->updateAnnotationAppearanceStreams(annotations[i]);
            changed.push_back(annotations[i]);
        }
    }

    return changed;
}

}   // namespace pdf
