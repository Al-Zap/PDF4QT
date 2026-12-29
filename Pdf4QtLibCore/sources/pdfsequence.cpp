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

#include "pdfsequence.h"
#include "pdfdocumentbuilder.h"
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfdocument.h"
#include "pdfcatalog.h"
#include "pdfpage.h"
#include "pdfjsonhelper.h"

#include <QDir>
#include <QFile>
#include <QUuid>
#include <QPainter>
#include <QFileInfo>
#include <QSaveFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QFontMetricsF>
#include <QPainterPath>
#include <QtMath>
#include <QStandardPaths>

#include <map>
#include <set>
#include <cmath>
#include <utility>
#include <algorithm>

namespace pdf
{

class PDFSequenceHelper
{
public:
    PDFSequenceHelper() = delete;

    static constexpr PDFReal MINIMAL_FONT_SIZE = 4.0;
    static constexpr PDFReal MAXIMAL_FONT_SIZE = 72.0;
    static constexpr PDFInteger MAXIMAL_NUMBER = 999999999;

    /// Font of the tag (size in points of the tag)
    static QFont getFont(const PDFSequence& sequence);

    /// Fonts are measured in points (72 dpi) independently of the screen
    static QFontMetricsF getMetrics(const QFont& font);

    /// Returns the outline of the label, the origin is on the baseline at the
    /// left side of the text, units are the points of the tag
    static QPainterPath getTextPath(const PDFSequence& sequence, const QString& label);

    /// Returns the size of the text of the label
    static QSizeF getTextSize(const PDFSequence& sequence, const QString& label);

    /// Width of the border
    static PDFReal getBorderWidth(const PDFSequence& sequence);

    /// Returns the outline of the shape in the rectangle
    static QPainterPath getShapePath(PDFSequence::Shape shape, const QRectF& rectangle, PDFReal radius);

    /// Creates the appearance stream of the tag, returns the form and the annotation rectangle
    static PDFObjectReference createAppearance(PDFDocumentBuilder* builder, const PDFSequence& sequence, const QString& label, QPointF center, int rotation, QRectF& rectangle);

    /// Writes the number, the label and the current style of the sequence into a tag
    static void setNumber(PDFDocumentBuilder* builder, const PDFSequence& sequence, PDFObjectReference annotation, QPointF center, int rotation, PDFInteger number);

    /// Returns the rotation of the drawn tag in degrees (as createAppearance uses it). It is not
    /// always the rotation of the page - the view or the tag itself can be rotated by the user.
    static int getRotation(const PDFDocument* document, PDFObjectReference annotation);

    /// Returns the name of the shape in the JSON file
    static QString getShapeName(PDFSequence::Shape shape);
    static PDFSequence::Shape getShape(const QString& name);
    static QString getFormatName(PDFSequence::NumberFormat format);
    static PDFSequence::NumberFormat getFormat(const QString& name);
};

QFont PDFSequenceHelper::getFont(const PDFSequence& sequence)
{
    QFont font(QStringLiteral("Helvetica"));
    font.setPointSizeF(qBound(MINIMAL_FONT_SIZE, sequence.fontSize, MAXIMAL_FONT_SIZE));
    font.setBold(true);
    return font;
}

QFontMetricsF PDFSequenceHelper::getMetrics(const QFont& font)
{
    QImage image(1, 1, QImage::Format_ARGB32);
    image.setDotsPerMeterX(qRound(72.0 / 0.0254));
    image.setDotsPerMeterY(qRound(72.0 / 0.0254));
    return QFontMetricsF(font, &image);
}

QPainterPath PDFSequenceHelper::getTextPath(const PDFSequence& sequence, const QString& label)
{
    // Outline is created from a large font and scaled down (no hinting, no
    // dependence on the resolution of the screen)
    constexpr int PIXEL_SIZE = 1000;
    QFont font = getFont(sequence);
    const PDFReal fontSize = font.pointSizeF();
    font.setPixelSize(PIXEL_SIZE);

    QPainterPath path;
    path.addText(QPointF(0, 0), font, label);

    const PDFReal scale = fontSize / PIXEL_SIZE;
    return QTransform::fromScale(scale, scale).map(path);
}

QSizeF PDFSequenceHelper::getTextSize(const PDFSequence& sequence, const QString& label)
{
    const QFontMetricsF metrics = getMetrics(getFont(sequence));

    // Height of the capitals and digits (labels have rarely descenders), so the
    // text is centered in the shape optically
    const PDFReal width = qMax(metrics.horizontalAdvance(label), metrics.horizontalAdvance(QChar('0')));
    return QSizeF(width, metrics.capHeight());
}

PDFReal PDFSequenceHelper::getBorderWidth(const PDFSequence& sequence)
{
    return qMax(0.75, qBound(MINIMAL_FONT_SIZE, sequence.fontSize, MAXIMAL_FONT_SIZE) / 10.0);
}

QPainterPath PDFSequenceHelper::getShapePath(PDFSequence::Shape shape, const QRectF& rectangle, PDFReal radius)
{
    QPainterPath path;
    const QPointF center = rectangle.center();

    switch (shape)
    {
        case PDFSequence::Shape::None:
            break;

        case PDFSequence::Shape::Box:
            path.addRect(rectangle);
            break;

        case PDFSequence::Shape::RoundedBox:
            path.addRoundedRect(rectangle, radius, radius);
            break;

        case PDFSequence::Shape::Circle:
            path.addEllipse(rectangle);
            break;

        case PDFSequence::Shape::Hexagon:
        {
            const PDFReal tip = rectangle.height() * 0.5;
            QPolygonF polygon;
            polygon << QPointF(rectangle.left(), center.y())
                    << QPointF(rectangle.left() + tip, rectangle.top())
                    << QPointF(rectangle.right() - tip, rectangle.top())
                    << QPointF(rectangle.right(), center.y())
                    << QPointF(rectangle.right() - tip, rectangle.bottom())
                    << QPointF(rectangle.left() + tip, rectangle.bottom());
            path.addPolygon(polygon);
            path.closeSubpath();
            break;
        }

        case PDFSequence::Shape::Diamond:
        {
            QPolygonF polygon;
            polygon << QPointF(rectangle.left(), center.y())
                    << QPointF(center.x(), rectangle.top())
                    << QPointF(rectangle.right(), center.y())
                    << QPointF(center.x(), rectangle.bottom());
            path.addPolygon(polygon);
            path.closeSubpath();
            break;
        }
    }

    return path;
}

QString PDFSequenceHelper::getShapeName(PDFSequence::Shape shape)
{
    switch (shape)
    {
        case PDFSequence::Shape::None:
            return QStringLiteral("none");
        case PDFSequence::Shape::Box:
            return QStringLiteral("box");
        case PDFSequence::Shape::RoundedBox:
            return QStringLiteral("rounded-box");
        case PDFSequence::Shape::Circle:
            return QStringLiteral("circle");
        case PDFSequence::Shape::Hexagon:
            return QStringLiteral("hexagon");
        case PDFSequence::Shape::Diamond:
            return QStringLiteral("diamond");
    }

    return QStringLiteral("circle");
}

PDFSequence::Shape PDFSequenceHelper::getShape(const QString& name)
{
    for (PDFSequence::Shape shape : { PDFSequence::Shape::None, PDFSequence::Shape::Box, PDFSequence::Shape::RoundedBox,
                                      PDFSequence::Shape::Circle, PDFSequence::Shape::Hexagon, PDFSequence::Shape::Diamond })
    {
        if (getShapeName(shape) == name)
        {
            return shape;
        }
    }

    return PDFSequence::Shape::Circle;
}

QString PDFSequenceHelper::getFormatName(PDFSequence::NumberFormat format)
{
    switch (format)
    {
        case PDFSequence::NumberFormat::Decimal:
            return QStringLiteral("decimal");
        case PDFSequence::NumberFormat::UpperLetters:
            return QStringLiteral("upper-letters");
        case PDFSequence::NumberFormat::LowerLetters:
            return QStringLiteral("lower-letters");
    }

    return QStringLiteral("decimal");
}

PDFSequence::NumberFormat PDFSequenceHelper::getFormat(const QString& name)
{
    for (PDFSequence::NumberFormat format : { PDFSequence::NumberFormat::Decimal, PDFSequence::NumberFormat::UpperLetters, PDFSequence::NumberFormat::LowerLetters })
    {
        if (getFormatName(format) == name)
        {
            return format;
        }
    }

    return PDFSequence::NumberFormat::Decimal;
}

PDFObjectReference PDFSequenceHelper::createAppearance(PDFDocumentBuilder* builder, const PDFSequence& sequence, const QString& label, QPointF center, int rotation, QRectF& rectangle)
{
    const QSizeF size = PDFSequenceLibrary::getSize(sequence, label);

    // Appearance stream is painted by the painter into a content stream
    PDFContentStreamBuilder contentBuilder(size, PDFContentStreamBuilder::CoordinateSystem::Qt);
    QPainter* painter = contentBuilder.begin();
    PDFSequenceLibrary::draw(painter, sequence, label);
    PDFContentStreamBuilder::ContentStream contentStream = contentBuilder.end(painter);

    std::vector<PDFObject> copiedObjects = builder->copyFrom({ contentStream.resources, contentStream.contents }, contentStream.document.getStorage(), true);
    Q_ASSERT(copiedObjects.size() == 2);
    const PDFObjectReference resourcesReference = copiedObjects[0].getReference();
    const PDFObjectReference formReference = copiedObjects[1].getReference();

    // Tag is upright on the screen also on a rotated page - the form is rotated
    // against the rotation of the page. Rotation of the page is clockwise.
    rotation = ((rotation % 360) + 360) % 360;
    QTransform matrix;
    matrix.rotate(rotation);
    const QRectF bbox(QPointF(0, 0), size);
    const QRectF transformedBox = matrix.mapRect(bbox);
    matrix = matrix * QTransform::fromTranslate(-transformedBox.left(), -transformedBox.top());
    rectangle = QRectF(center.x() - transformedBox.width() * 0.5, center.y() - transformedBox.height() * 0.5, transformedBox.width(), transformedBox.height());

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << WrapName("XObject");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subtype");
    factory << WrapName("Form");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("BBox");
    factory << bbox;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Matrix");
    factory.beginArray();
    factory << matrix.m11() << matrix.m12() << matrix.m21() << matrix.m22() << matrix.dx() << matrix.dy();
    factory.endArray();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Resources");
    factory << resourcesReference;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->mergeTo(formReference, factory.takeObject());

    return formReference;
}

void PDFSequenceHelper::setNumber(PDFDocumentBuilder* builder, const PDFSequence& sequence, PDFObjectReference annotation, QPointF center, int rotation, PDFInteger number)
{
    const QString label = PDFSequenceLibrary::getLabel(sequence, number);
    QRectF rectangle;
    const PDFObjectReference formReference = createAppearance(builder, sequence, label, center, rotation, rectangle);

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Rect");
    factory << rectangle;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("C");
    factory << WrapAnnotationColor(sequence.color);
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subj");
    factory << sequence.name;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Contents");
    factory << label;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("M");
    factory << WrapCurrentDateTime();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("AP");
    factory.beginDictionary();
    factory.beginDictionaryItem("N");
    factory << formReference;
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.beginDictionaryItem(PDFSequenceLibrary::SEQUENCE_KEY);
    factory.beginDictionary();
    factory.beginDictionaryItem("Id");
    factory << sequence.id;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("N");
    factory << number;
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->mergeTo(annotation, factory.takeObject());
}

int PDFSequenceHelper::getRotation(const PDFDocument* document, PDFObjectReference annotation)
{
    const PDFDictionary* dictionary = document->getDictionaryFromObject(document->getObjectByReference(annotation));
    const PDFDictionary* appearance = dictionary ? document->getDictionaryFromObject(dictionary->get("AP")) : nullptr;
    const PDFObject formObject = appearance ? document->getObject(appearance->get("N")) : PDFObject();
    if (!formObject.isStream())
    {
        return 0;
    }

    PDFDocumentDataLoaderDecorator loader(document);
    const QTransform matrix = loader.readMatrixFromDictionary(formObject.getStream()->getDictionary(), "Matrix", QTransform());
    return qRound(qRadiansToDegrees(std::atan2(matrix.m12(), matrix.m11())));
}

QJsonObject PDFSequence::toJson() const
{
    QJsonObject object;
    object["id"] = id;
    object["name"] = name;
    object["prefix"] = prefix;
    object["suffix"] = suffix;
    object["start"] = qint64(start);
    object["step"] = qint64(step);
    object["digits"] = digits;
    object["format"] = PDFSequenceHelper::getFormatName(format);
    object["shape"] = PDFSequenceHelper::getShapeName(shape);
    object["scope"] = scope == Scope::Page ? QStringLiteral("page") : QStringLiteral("document");
    object["fontSize"] = fontSize;
    object["color"] = color.name(QColor::HexRgb);
    object["filled"] = filled;
    return object;
}

PDFSequence PDFSequence::fromJson(const QJsonObject& object)
{
    PDFSequence sequence;
    sequence.id = object["id"].toString();
    sequence.name = object["name"].toString();
    sequence.prefix = object["prefix"].toString();
    sequence.suffix = object["suffix"].toString();
    sequence.start = qBound(PDFInteger(0), PDFInteger(object["start"].toInteger(1)), PDFSequenceHelper::MAXIMAL_NUMBER);
    sequence.step = qBound(PDFInteger(1), PDFInteger(object["step"].toInteger(1)), PDFInteger(1000));
    sequence.digits = qBound(1, object["digits"].toInt(1), 9);
    sequence.format = PDFSequenceHelper::getFormat(object["format"].toString());
    sequence.shape = PDFSequenceHelper::getShape(object["shape"].toString());
    sequence.scope = object["scope"].toString() == QLatin1String("page") ? Scope::Page : Scope::Document;
    sequence.fontSize = qBound(PDFSequenceHelper::MINIMAL_FONT_SIZE, object["fontSize"].toDouble(10.0), PDFSequenceHelper::MAXIMAL_FONT_SIZE);
    const QColor color = QColor::fromString(object["color"].toString());
    if (color.isValid())
    {
        sequence.color = color;
    }
    sequence.filled = object["filled"].toBool(true);
    return sequence;
}

PDFSequences PDFSequenceLibrary::getDefaultSequences()
{
    PDFSequences sequences;

    PDFSequence poles;
    poles.id = QStringLiteral("PoleTag");
    poles.name = PDFTranslationContext::tr("Pole Tag");
    poles.prefix = QStringLiteral("P");
    poles.shape = PDFSequence::Shape::Circle;
    poles.color = QColor(198, 40, 40);
    sequences.push_back(poles);

    PDFSequence circuits;
    circuits.id = QStringLiteral("CircuitTag");
    circuits.name = PDFTranslationContext::tr("Circuit Tag");
    circuits.prefix = QStringLiteral("C");
    circuits.shape = PDFSequence::Shape::RoundedBox;
    circuits.color = QColor(21, 101, 192);
    sequences.push_back(circuits);

    PDFSequence keynotes;
    keynotes.id = QStringLiteral("Keynote");
    keynotes.name = PDFTranslationContext::tr("Keynote");
    keynotes.shape = PDFSequence::Shape::Hexagon;
    keynotes.scope = PDFSequence::Scope::Page;
    keynotes.color = QColor(66, 66, 66);
    sequences.push_back(keynotes);

    PDFSequence areas;
    areas.id = QStringLiteral("AreaTag");
    areas.name = PDFTranslationContext::tr("Area Tag");
    areas.format = PDFSequence::NumberFormat::UpperLetters;
    areas.shape = PDFSequence::Shape::Diamond;
    areas.color = QColor(46, 125, 50);
    sequences.push_back(areas);

    return sequences;
}

QString PDFSequenceLibrary::createId()
{
    return QUuid::createUuid().toString(QUuid::Id128).left(12);
}

QString PDFSequenceLibrary::formatNumber(const PDFSequence& sequence, PDFInteger number)
{
    if (sequence.format != PDFSequence::NumberFormat::Decimal && number > 0)
    {
        // Bijective base 26: 1 = A, 26 = Z, 27 = AA
        const char16_t first = sequence.format == PDFSequence::NumberFormat::UpperLetters ? u'A' : u'a';
        QString text;
        PDFInteger value = number;
        while (value > 0)
        {
            --value;
            text.prepend(QChar(char16_t(first + value % 26)));
            value /= 26;
        }
        return text;
    }

    QString text = QString::number(qAbs(number)).rightJustified(qBound(1, sequence.digits, 9), QChar('0'));
    if (number < 0)
    {
        text.prepend(QChar('-'));
    }
    return text;
}

QString PDFSequenceLibrary::getLabel(const PDFSequence& sequence, PDFInteger number)
{
    return sequence.prefix + formatNumber(sequence, number) + sequence.suffix;
}

QSizeF PDFSequenceLibrary::getSize(const PDFSequence& sequence, const QString& label)
{
    const QSizeF textSize = PDFSequenceHelper::getTextSize(sequence, label);
    const PDFReal fontSize = qBound(PDFSequenceHelper::MINIMAL_FONT_SIZE, sequence.fontSize, PDFSequenceHelper::MAXIMAL_FONT_SIZE);
    const PDFReal padding = fontSize * 0.4;
    const PDFReal border = PDFSequenceHelper::getBorderWidth(sequence);
    const PDFReal w = textSize.width();
    const PDFReal h = textSize.height();

    QSizeF size;
    switch (sequence.shape)
    {
        case PDFSequence::Shape::None:
            size = QSizeF(w + padding, h + padding);
            break;

        case PDFSequence::Shape::Box:
        case PDFSequence::Shape::RoundedBox:
            size = QSizeF(w + 2.0 * padding, h + 2.0 * padding);
            break;

        case PDFSequence::Shape::Circle:
        {
            // Circle around the text box, short labels are not in a tiny circle
            const PDFReal diameter = qMax(std::hypot(w, h) + padding, h + 3.0 * padding);
            size = QSizeF(diameter, diameter);
            break;
        }

        case PDFSequence::Shape::Hexagon:
        {
            const PDFReal height = h + 2.5 * padding;
            size = QSizeF(w + height + padding * 0.5, height);
            break;
        }

        case PDFSequence::Shape::Diamond:
        {
            // Text box touches the sides of the diamond with a diagonal of twice its size
            size = QSizeF(2.0 * w + 2.0 * padding, 2.0 * h + 2.0 * padding);
            break;
        }
    }

    return QSizeF(size.width() + border, size.height() + border);
}

void PDFSequenceLibrary::draw(QPainter* painter, const PDFSequence& sequence, const QString& label)
{
    const QSizeF size = getSize(sequence, label);
    const PDFReal border = PDFSequenceHelper::getBorderWidth(sequence);
    const QRectF shapeRect = QRectF(QPointF(0, 0), size).adjusted(border * 0.5, border * 0.5, -border * 0.5, -border * 0.5);
    const PDFReal fontSize = qBound(PDFSequenceHelper::MINIMAL_FONT_SIZE, sequence.fontSize, PDFSequenceHelper::MAXIMAL_FONT_SIZE);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);

    const QPainterPath path = PDFSequenceHelper::getShapePath(sequence.shape, shapeRect, fontSize * 0.35);
    if (!path.isEmpty())
    {
        painter->setPen(QPen(sequence.color, border, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        painter->setBrush(sequence.filled ? QBrush(Qt::white) : QBrush(Qt::NoBrush));
        painter->drawPath(path);
    }
    else if (sequence.filled)
    {
        painter->fillRect(QRectF(QPointF(0, 0), size), Qt::white);
    }

    // Text is placed on the baseline, centered by the height of the capitals. Text
    // is drawn as outlines - the appearance stream has no font, so it looks the same
    // in all applications and it is not affected by font caches of a viewer, which
    // can hold a font of the same object number from an undone change.
    const QFont font = PDFSequenceHelper::getFont(sequence);
    const QFontMetricsF metrics = PDFSequenceHelper::getMetrics(font);
    const PDFReal textWidth = metrics.horizontalAdvance(label);
    const QPointF baseline((size.width() - textWidth) * 0.5, (size.height() + metrics.capHeight()) * 0.5);
    painter->setPen(Qt::NoPen);
    painter->setBrush(sequence.color);
    painter->drawPath(PDFSequenceHelper::getTextPath(sequence, label).translated(baseline));

    painter->restore();
}

QImage PDFSequenceLibrary::renderPreview(const PDFSequence& sequence, const QString& label, PDFReal scale)
{
    const QSizeF size = getSize(sequence, label);
    QImage image((size * scale).toSize().expandedTo(QSize(1, 1)), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    image.setDotsPerMeterX(qRound(72.0 * scale / 0.0254));
    image.setDotsPerMeterY(qRound(72.0 * scale / 0.0254));

    QPainter painter(&image);
    painter.scale(scale, scale);
    draw(&painter, sequence, label);
    painter.end();

    return image;
}

std::vector<PDFSequenceLibrary::Tag> PDFSequenceLibrary::findTags(const PDFDocument* document, const QString& sequenceId, PDFInteger pageIndex)
{
    std::vector<Tag> tags;
    if (!document || !document->getCatalog() || sequenceId.isEmpty())
    {
        return tags;
    }

    const PDFCatalog* catalog = document->getCatalog();
    const size_t pageCount = catalog->getPageCount();
    const size_t firstPage = pageIndex >= 0 ? size_t(pageIndex) : 0;
    const size_t lastPage = pageIndex >= 0 ? qMin(size_t(pageIndex) + 1, pageCount) : pageCount;

    PDFDocumentDataLoaderDecorator loader(document);
    for (size_t i = firstPage; i < lastPage; ++i)
    {
        const PDFPage* page = catalog->getPage(i);
        if (!page)
        {
            continue;
        }

        for (const PDFObjectReference& annotationReference : page->getAnnotations())
        {
            const PDFDictionary* dictionary = document->getDictionaryFromObject(document->getObjectByReference(annotationReference));
            const PDFDictionary* sequenceDictionary = dictionary ? document->getDictionaryFromObject(dictionary->get(SEQUENCE_KEY)) : nullptr;
            if (!sequenceDictionary || loader.readTextStringFromDictionary(sequenceDictionary, "Id", QString()) != sequenceId)
            {
                continue;
            }

            Tag tag;
            tag.annotation = annotationReference;
            tag.pageIndex = PDFInteger(i);
            tag.number = loader.readIntegerFromDictionary(sequenceDictionary, "N", 0);
            tag.rectangle = loader.readRectangle(dictionary->get("Rect"), QRectF());
            tags.push_back(tag);
        }
    }

    std::stable_sort(tags.begin(), tags.end(), [](const Tag& left, const Tag& right) { return std::make_pair(left.pageIndex, left.number) < std::make_pair(right.pageIndex, right.number); });
    return tags;
}

PDFInteger PDFSequenceLibrary::getNextNumber(const PDFDocument* document, const PDFSequence& sequence, PDFInteger pageIndex)
{
    const PDFInteger step = qMax<PDFInteger>(1, sequence.step);
    const std::vector<Tag> tags = findTags(document, sequence.id, sequence.scope == PDFSequence::Scope::Page ? pageIndex : -1);
    if (tags.empty())
    {
        return sequence.start;
    }

    PDFInteger highest = tags.front().number;
    for (const Tag& tag : tags)
    {
        highest = qMax(highest, tag.number);
    }

    return qMin(qMax(sequence.start, highest + step), PDFSequenceHelper::MAXIMAL_NUMBER);
}

PDFObjectReference PDFSequenceLibrary::createAnnotation(PDFDocumentBuilder* builder,
                                                        PDFObjectReference page,
                                                        QPointF center,
                                                        const PDFSequence& sequence,
                                                        PDFInteger number,
                                                        const QString& author,
                                                        int rotation)
{
    const QString label = getLabel(sequence, number);
    QRectF rectangle;
    const PDFObjectReference formReference = PDFSequenceHelper::createAppearance(builder, sequence, label, center, rotation, rectangle);

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << WrapName("Annot");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subtype");
    factory << WrapName("Stamp");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Rect");
    factory << rectangle;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("P");
    factory << page;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Name");
    factory << WrapName("PDF4QT_Tag");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("F");
    factory << PDFInteger(PDFAnnotation::Print);
    factory.endDictionaryItem();
    factory.beginDictionaryItem("C");
    factory << WrapAnnotationColor(sequence.color);
    factory.endDictionaryItem();
    factory.beginDictionaryItem("T");
    factory << author;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subj");
    factory << sequence.name;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Contents");
    factory << label;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("M");
    factory << WrapCurrentDateTime();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("CreationDate");
    factory << WrapCurrentDateTime();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("AP");
    factory.beginDictionary();
    factory.beginDictionaryItem("N");
    factory << formReference;
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.beginDictionaryItem(SEQUENCE_KEY);
    factory.beginDictionary();
    factory.beginDictionaryItem("Id");
    factory << sequence.id;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("N");
    factory << number;
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();

    const PDFObjectReference annotation = builder->addObject(factory.takeObject());

    factory.beginDictionary();
    factory.beginDictionaryItem("Annots");
    factory.beginArray();
    factory << annotation;
    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->appendTo(page, factory.takeObject());

    return annotation;
}

int PDFSequenceLibrary::renumber(PDFDocumentBuilder* builder, const PDFSequence& sequence)
{
    const PDFDocument document = builder->build();
    std::vector<Tag> tags = findTags(&document, sequence.id);

    // Order of the tags: by the numbers (and by the pages for the same number), for
    // the sequences starting again on each page by the pages first
    if (sequence.scope == PDFSequence::Scope::Document)
    {
        std::stable_sort(tags.begin(), tags.end(), [](const Tag& left, const Tag& right) { return std::make_pair(left.number, left.pageIndex) < std::make_pair(right.number, right.pageIndex); });
    }

    const PDFInteger step = qMax<PDFInteger>(1, sequence.step);
    PDFInteger number = sequence.start;
    PDFInteger currentPage = -1;
    int changedCount = 0;

    for (const Tag& tag : tags)
    {
        if (sequence.scope == PDFSequence::Scope::Page && tag.pageIndex != currentPage)
        {
            currentPage = tag.pageIndex;
            number = sequence.start;
        }

        const PDFPage* page = document.getCatalog()->getPage(tag.pageIndex);
        const int rotation = page ? int(page->getPageRotation()) * 90 : 0;
        PDFSequenceHelper::setNumber(builder, sequence, tag.annotation, tag.rectangle.center(), rotation, number);

        ++changedCount;
        number = qMin(number + step, PDFSequenceHelper::MAXIMAL_NUMBER);
    }

    return changedCount;
}

int PDFSequenceLibrary::renumberCopies(PDFDocumentBuilder* builder, const std::vector<PDFObjectReference>& copies)
{
    const PDFObjectStorage* storage = builder->getStorage();
    const bool hasTag = std::any_of(copies.cbegin(), copies.cend(), [storage](const PDFObjectReference& copy)
    {
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObjectByReference(copy));
        return dictionary && dictionary->hasKey(SEQUENCE_KEY);
    });
    return hasTag ? renumberCopies(builder, copies, load()) : 0;
}

int PDFSequenceLibrary::renumberCopies(PDFDocumentBuilder* builder, const std::vector<PDFObjectReference>& copies, const PDFSequences& sequences)
{
    int changedCount = 0;
    const PDFDocument document = builder->build();

    for (const PDFSequence& sequence : sequences)
    {
        // Numbers used by the other tags. All pages are under the key -1, unless each page starts again.
        std::map<PDFInteger, std::set<PDFInteger>> usedNumbers;
        std::map<PDFObjectReference, Tag> copiedTags;
        for (const Tag& tag : findTags(&document, sequence.id))
        {
            if (std::find(copies.cbegin(), copies.cend(), tag.annotation) != copies.cend())
            {
                copiedTags[tag.annotation] = tag;
            }
            else
            {
                usedNumbers[sequence.scope == PDFSequence::Scope::Page ? tag.pageIndex : -1].insert(tag.number);
            }
        }

        const PDFInteger step = qMax<PDFInteger>(1, sequence.step);
        for (const PDFObjectReference& copy : copies)
        {
            auto it = copiedTags.find(copy);
            if (it == copiedTags.end())
            {
                continue;
            }

            const Tag& tag = it->second;
            std::set<PDFInteger>& numbers = usedNumbers[sequence.scope == PDFSequence::Scope::Page ? tag.pageIndex : -1];
            if (numbers.insert(tag.number).second)
            {
                continue;
            }

            const PDFInteger number = qMin(qMax(sequence.start, *numbers.rbegin() + step), PDFSequenceHelper::MAXIMAL_NUMBER);
            numbers.insert(number);

            const QPointF center = tag.rectangle.center();
            const int rotation = PDFSequenceHelper::getRotation(&document, copy);
            PDFSequenceHelper::setNumber(builder, sequence, copy, center, rotation, number);

            // A tag enlarged by the user has copies of the same size
            const QRectF styleRectangle = QTransform().rotate(rotation).mapRect(QRectF(QPointF(0, 0), getSize(sequence, getLabel(sequence, tag.number))));
            const PDFReal scale = styleRectangle.height() > 0.0 ? tag.rectangle.height() / styleRectangle.height() : 1.0;
            if (scale > 0.0 && qAbs(scale - 1.0) > 0.01)
            {
                QTransform transform;
                transform.translate(center.x(), center.y());
                transform.scale(scale, scale);
                transform.translate(-center.x(), -center.y());
                PDFAnnotationManipulator::transformAnnotation(builder, copy, transform);
            }

            ++changedCount;
        }
    }

    return changedCount;
}

QByteArray PDFSequenceLibrary::toJson(const PDFSequences& sequences)
{
    QJsonArray array;
    for (const PDFSequence& sequence : sequences)
    {
        array.append(sequence.toJson());
    }

    QJsonObject object;
    object["type"] = QStringLiteral("PDF4QT-Sequences");
    object["version"] = 1;
    object["sequences"] = array;
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

PDFSequences PDFSequenceLibrary::fromJson(const QByteArray& data, bool* ok)
{
    PDFSequences sequences;

    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(data, &error);
    const bool isValid = error.error == QJsonParseError::NoError && document.isObject() && document.object()["type"].toString() == QLatin1String("PDF4QT-Sequences");
    if (ok)
    {
        *ok = isValid;
    }

    if (!isValid)
    {
        return sequences;
    }

    for (const QJsonValue& value : document.object()["sequences"].toArray())
    {
        PDFSequence sequence = PDFSequence::fromJson(value.toObject());
        if (sequence.isValid())
        {
            sequences.push_back(std::move(sequence));
        }
    }

    return sequences;
}

QString PDFSequenceLibrary::getDefaultFileName()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("sequences.json"));
}

PDFSequences PDFSequenceLibrary::load(const QString& fileName)
{
    QFile file(fileName.isEmpty() ? getDefaultFileName() : fileName);
    if (!file.open(QFile::ReadOnly))
    {
        return getDefaultSequences();
    }

    return fromJson(file.readAll());
}

bool PDFSequenceLibrary::save(const PDFSequences& sequences, const QString& fileName)
{
    const QString effectiveFileName = fileName.isEmpty() ? getDefaultFileName() : fileName;
    QDir().mkpath(QFileInfo(effectiveFileName).absolutePath());

    QSaveFile file(effectiveFileName);
    if (!PDFJsonHelper::keepDamagedFile(effectiveFileName) || !file.open(QFile::WriteOnly))
    {
        return false;
    }

    file.write(toJson(sequences));
    return file.commit();
}

}   // namespace pdf
