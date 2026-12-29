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

#include "pdfmarkupslist.h"
#include "pdftakeoffitems.h"
#include "pdfmarkuplayout.h"
#include "pdftypicalmultipliers.h"
#include "pdftakeoffruns.h"
#include "pdfmarkuplegend.h"
#include "pdfmarkuplayers.h"
#include "pdfmarkupcolumns.h"
#include "pdfbluebeam.h"
#include "pdfaction.h"
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfcatalog.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfestimate.h"
#include "pdfmeasure.h"
#include "pdfocrpagepreparer.h"
#include "pdfoutline.h"
#include "pdfsheetreplace.h"
#include "pdfspaces.h"

#include <QFile>
#include <QPainter>
#include <QPdfWriter>
#include <QPageLayout>
#include <QFontMetricsF>
#include <QRegularExpression>

#include <map>
#include <algorithm>
#include <numeric>
#include <set>

namespace pdf
{

/// Helper functions of the markups list
class PDFMarkupsListHelper
{
public:
    PDFMarkupsListHelper() = delete;

    /// Key of the annotation dictionary, which holds the fixture type of a count marker
    static constexpr const char* FIXTURE_TYPE_KEY = "PDF4QT_FixtureType";

    /// Determines the kind of the markup
    static PDFMarkupKind getKind(const PDFObjectStorage* storage, const PDFAnnotation* annotation, const PDFDictionary* dictionary, bool isMeasurement, bool isAngle, bool ignoreTakeoffItem);

    /// Returns the page index of the destination, or -1
    static PDFInteger getDestinationPageIndex(const PDFDocument* document, const PDFDestination& destination);

    /// Assigns the titles of the bookmarks to the pages they point to
    static void collectSheetNames(const PDFDocument* document, const PDFOutlineItem* item, QStringList& names, std::vector<bool>& assigned);

    /// Sort order of the kinds in the takeoff summary
    static int getKindOrder(PDFMarkupKind kind);

    /// Draws a table of the report. Returns the y coordinate below the table.
    /// New pages are started, when the table doesn't fit.
    static qreal drawTable(QPdfWriter* writer,
                           QPainter* painter,
                           const std::vector<QStringList>& table,
                           const std::vector<qreal>& columnWeights,
                           qreal y,
                           const QRectF& pageRect);

    /// Header of a custom column in the exported tables ("Trench Depth (in)")
    static QString getColumnHeader(const PDFMarkupColumn& column);

    /// Returns true, if the criteria of COUNTIFS and SUMIFS can take the texts as equal:
    /// texts different only in the case of the letters, or two numbers ("1" and "01")
    static bool isEqualInExcel(const QString& left, const QString& right);

    /// Header of the total of a custom column ("Total Trench Volume (cu yd)")
    static QString getTotalHeader(const PDFMarkupColumn& column);

    /// Exported text of a custom column (numbers without the unit)
    static QString getColumnExportText(const PDFMarkupsListItem& item, size_t columnIndex);
};

QString PDFMarkupsListHelper::getColumnHeader(const PDFMarkupColumn& column)
{
    return column.unit.isEmpty() || !column.isNumeric() || column.type == PDFMarkupColumnType::Check ? column.name : QString("%1 (%2)").arg(column.name, column.unit);
}

QString PDFMarkupsListHelper::getTotalHeader(const PDFMarkupColumn& column)
{
    const QString name = getColumnHeader(column);
    return column.total == PDFMarkupColumnTotal::Average ? PDFTranslationContext::tr("Average %1").arg(name) : PDFTranslationContext::tr("Total %1").arg(name);
}

QString PDFMarkupsListHelper::getColumnExportText(const PDFMarkupsListItem& item, size_t columnIndex)
{
    if (!item.columns || columnIndex >= item.columnValues.size() || !item.columnValues[columnIndex].applies)
    {
        return QString();
    }

    const PDFMarkupColumn& column = (*item.columns)[columnIndex];
    const PDFMarkupColumnValue& value = item.columnValues[columnIndex];
    if (value.hasNumber() && column.type != PDFMarkupColumnType::Check)
    {
        return PDFMarkupColumnSet::formatNumber(column, value.number, false);
    }
    return value.text;
}

QString PDFMarkupsListItem::getLabel() const
{
    if (!subject.trimmed().isEmpty())
    {
        return subject.trimmed();
    }

    return PDFMarkupsList::getKindName(kind);
}

bool PDFMarkupsListHelper::isEqualInExcel(const QString& left, const QString& right)
{
    // All texts of numbers, dates and fractions are taken as equal, the exact
    // formula is right also for the different ones
    static const QRegularExpression numberExpression(QStringLiteral("^(?=.*\\d)[\\s\\d.,:/$%()+\\-eE]+$"));
    return left.compare(right, Qt::CaseInsensitive) == 0 ||
           (numberExpression.match(left).hasMatch() && numberExpression.match(right).hasMatch());
}

PDFMarkupKind PDFMarkupsListHelper::getKind(const PDFObjectStorage* storage, const PDFAnnotation* annotation, const PDFDictionary* dictionary, bool isMeasurement, bool isAngle, bool ignoreTakeoffItem)
{
    if (dictionary && dictionary->hasKey(FIXTURE_TYPE_KEY))
    {
        return PDFMarkupKind::Count;
    }

    // Stamps, notes and shapes of a count item are counted
    if (!ignoreTakeoffItem && PDFTakeoffItems::getAssignment(storage, dictionary).kind == PDFTakeoffItemKind::Count)
    {
        return PDFMarkupKind::Count;
    }

    // Joists and grids are lengths of their members
    if (dictionary && dictionary->hasKey(PDFMarkupLayout::LAYOUT_KEY))
    {
        return PDFMarkupKind::Length;
    }

    if (isMeasurement)
    {
        if (isAngle)
        {
            return PDFMarkupKind::Angle;
        }

        return annotation->getType() == AnnotationType::Polygon ? PDFMarkupKind::Area : PDFMarkupKind::Length;
    }

    switch (annotation->getType())
    {
        case AnnotationType::Text:
            return PDFMarkupKind::Note;

        case AnnotationType::FreeText:
        {
            const PDFFreeTextAnnotation* freeText = static_cast<const PDFFreeTextAnnotation*>(annotation);
            switch (freeText->getIntent())
            {
                case PDFFreeTextAnnotation::Intent::Callout:
                    return PDFMarkupKind::Callout;
                case PDFFreeTextAnnotation::Intent::TypeWriter:
                    return PDFMarkupKind::Typewriter;
                default:
                    break;
            }

            // Callout line without the intent
            return freeText->getCalloutLine().isValid() ? PDFMarkupKind::Callout : PDFMarkupKind::TextBox;
        }

        case AnnotationType::Line:
        {
            const PDFLineAnnotation* line = static_cast<const PDFLineAnnotation*>(annotation);
            const bool hasArrow = line->getStartLineEnding() != AnnotationLineEnding::None || line->getEndLineEnding() != AnnotationLineEnding::None;
            return hasArrow ? PDFMarkupKind::Arrow : PDFMarkupKind::Line;
        }

        case AnnotationType::Square:
        case AnnotationType::Circle:
        {
            const PDFSimpleGeometryAnnotation* geometry = static_cast<const PDFSimpleGeometryAnnotation*>(annotation);
            if (geometry->getBorderEffect().isCloudy())
            {
                return PDFMarkupKind::Cloud;
            }
            return annotation->getType() == AnnotationType::Square ? PDFMarkupKind::Rectangle : PDFMarkupKind::Ellipse;
        }

        case AnnotationType::Polygon:
        case AnnotationType::Polyline:
        {
            const PDFPolygonalGeometryAnnotation* geometry = static_cast<const PDFPolygonalGeometryAnnotation*>(annotation);
            if (geometry->getBorderEffect().isCloudy() || geometry->getIntent() == PDFPolygonalGeometryAnnotation::Intent::Cloud)
            {
                return PDFMarkupKind::Cloud;
            }
            return annotation->getType() == AnnotationType::Polygon ? PDFMarkupKind::Polygon : PDFMarkupKind::Polyline;
        }

        case AnnotationType::Ink:
            return PDFMarkupKind::Ink;

        case AnnotationType::Highlight:
        case AnnotationType::Underline:
        case AnnotationType::Squiggly:
        case AnnotationType::StrikeOut:
            return PDFMarkupKind::TextMarkup;

        case AnnotationType::Stamp:
            return PDFMarkupKind::Stamp;

        default:
            break;
    }

    return PDFMarkupKind::Other;
}

PDFInteger PDFMarkupsListHelper::getDestinationPageIndex(const PDFDocument* document, const PDFDestination& destination)
{
    const PDFCatalog* catalog = document->getCatalog();
    const PDFDestination* resolvedDestination = &destination;

    if (destination.getDestinationType() == DestinationType::Named)
    {
        resolvedDestination = catalog->getNamedDestination(destination.getName());
        if (!resolvedDestination)
        {
            return -1;
        }
    }

    if (resolvedDestination->getPageReference().isValid())
    {
        const size_t pageIndex = catalog->getPageIndexFromPageReference(resolvedDestination->getPageReference());
        return pageIndex != PDFCatalog::INVALID_PAGE_INDEX ? PDFInteger(pageIndex) : -1;
    }

    const PDFInteger pageIndex = resolvedDestination->getPageIndex();
    if (pageIndex >= 0 && size_t(pageIndex) < catalog->getPageCount())
    {
        return pageIndex;
    }

    return -1;
}

void PDFMarkupsListHelper::collectSheetNames(const PDFDocument* document, const PDFOutlineItem* item, QStringList& names, std::vector<bool>& assigned)
{
    if (!item)
    {
        return;
    }

    const PDFAction* action = item->getAction();
    if (action && action->getType() == ActionType::GoTo && !item->getTitle().trimmed().isEmpty())
    {
        const PDFActionGoTo* goToAction = static_cast<const PDFActionGoTo*>(action);
        const PDFInteger pageIndex = getDestinationPageIndex(document, goToAction->getDestination());
        if (pageIndex >= 0 && !assigned[pageIndex])
        {
            names[pageIndex] = item->getTitle().simplified();
            assigned[pageIndex] = true;
        }
    }

    for (size_t i = 0; i < item->getChildCount(); ++i)
    {
        collectSheetNames(document, item->getChild(i), names, assigned);
    }
}

int PDFMarkupsListHelper::getKindOrder(PDFMarkupKind kind)
{
    switch (kind)
    {
        case PDFMarkupKind::Count:
            return 0;
        case PDFMarkupKind::Length:
            return 1;
        case PDFMarkupKind::Area:
            return 2;
        case PDFMarkupKind::Angle:
            return 3;
        default:
            break;
    }

    return 4;
}

QStringList PDFMarkupsList::getSheetNames(const PDFDocument* document)
{
    QStringList names;

    if (!document)
    {
        return names;
    }

    const PDFCatalog* catalog = document->getCatalog();
    const size_t pageCount = catalog->getPageCount();
    std::vector<bool> assigned(pageCount, false);

    for (size_t i = 0; i < pageCount; ++i)
    {
        // Page label of a plan set is the sheet number (E-101). AutoCAD writes
        // the index of the layout before it ("[1] Light LT-1"). Plain page
        // numbers are not sheet names.
        QString label = PDFOCRPagePreparer::getPageLabel(document, PDFInteger(i)).simplified();
        if (label.startsWith(QChar('[')) && label.indexOf(QChar(']')) > 0)
        {
            label = label.mid(label.indexOf(QChar(']')) + 1).trimmed();
        }

        const bool hasLetter = std::any_of(label.cbegin(), label.cend(), [](QChar character) { return character.isLetter(); });
        names << (hasLetter ? label : PDFTranslationContext::tr("Page %1").arg(i + 1));
    }

    PDFMarkupsListHelper::collectSheetNames(document, catalog->getOutlineRootPtr().get(), names, assigned);
    return names;
}

PDFMarkupsListItems PDFMarkupsList::collect(const PDFDocument* document)
{
    PDFMarkupsListItems items;

    if (!document)
    {
        return items;
    }

    const PDFObjectStorage* storage = &document->getStorage();
    const PDFCatalog* catalog = document->getCatalog();
    const QStringList sheetNames = getSheetNames(document);
    const PDFSpaceList spaces = PDFSpaces::collect(document);
    const PDFTypicalMultipliers multipliers = PDFTypicalMultipliers::read(document, &spaces);
    PDFDocumentDataLoaderDecorator loader(document);

    // Custom columns, shared by all items
    PDFMarkupColumns columnList = PDFMarkupColumnSet::getColumns(document);
    const PDFMarkupColumnsPtr columns = columnList.empty() ? PDFMarkupColumnsPtr() : std::make_shared<const PDFMarkupColumns>(std::move(columnList));

    // Index of the item of each listed annotation (replies can be on another page,
    // than the annotation they reply to, so they are assigned after all pages are read)
    std::map<PDFObjectReference, size_t> itemIndices;

    struct Reply
    {
        PDFObjectReference inReplyTo;
        PDFAnnotationPtr annotation;
        size_t order = 0;
    };
    std::vector<Reply> replies;
    size_t order = 0;

    const size_t pageCount = catalog->getPageCount();
    for (size_t pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        const PDFPage* page = catalog->getPage(pageIndex);
        for (const PDFObjectReference& annotationReference : page->getAnnotations())
        {
            PDFAnnotationPtr annotation = PDFAnnotation::parse(storage, annotationReference);
            if (!annotation)
            {
                continue;
            }

            const PDFMarkupAnnotation* markupAnnotation = annotation->asMarkupAnnotation();
            if (!markupAnnotation)
            {
                continue;
            }

            if (markupAnnotation->getInReplyTo().isValid())
            {
                // Grouped annotations (RT = Group) are listed as the annotation they belong to
                if (markupAnnotation->getReplyType() == PDFMarkupAnnotation::ReplyType::Reply)
                {
                    replies.push_back(Reply{ markupAnnotation->getInReplyTo(), annotation, order++ });
                }
                continue;
            }

            const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotationReference));

            // Text of the AutoCAD SHX fonts (invisible annotations, hundreds of them on a sheet)
            // is a part of the drawing, not a markup
            if (PDFSheetReplace::isDrawingAnnotation(annotation.data()))
            {
                continue;
            }

            // Spaces are the areas, into which the markups are grouped, not markups
            if (PDFSpaces::isSpace(dictionary))
            {
                continue;
            }

            // Legends and other tables placed on the sheet are not markups
            if (PDFMarkupLegend::isTable(dictionary))
            {
                continue;
            }

            // Measured values
            const PDFMeasure measure = PDFMeasure::parse(storage, dictionary ? dictionary->get("Measure") : PDFObject());
            const bool isMeasureValid = measure.isRectilinear() && measure.getUnitsPerUserSpaceUnit() > 0.0;
            const std::vector<PDFAnnotationManipulator::MeasuredValue> values = PDFAnnotationManipulator::getMeasuredValues(annotation.data(), isMeasureValid ? measure : PDFMeasure());
            const bool isAngle = PDFAnnotationManipulator::isAngularMeasurement(annotation.data());

            PDFMarkupsListItem item;
            item.annotation = annotationReference;
            item.pageIndex = PDFInteger(pageIndex);
            item.sheet = pageIndex < size_t(sheetNames.size()) ? sheetNames[pageIndex] : PDFTranslationContext::tr("Page %1").arg(pageIndex + 1);
            item.kind = PDFMarkupsListHelper::getKind(storage, annotation.data(), dictionary, !values.empty(), isAngle, false);
            item.subject = markupAnnotation->getSubject().trimmed();
            item.contents = markupAnnotation->getContents().trimmed();
            item.author = markupAnnotation->getWindowTitle().trimmed();
            item.modified = annotation->getLastModifiedDateTime().isValid() ? annotation->getLastModifiedDateTime() : markupAnnotation->getCreationDate();
            item.color = PDFAnnotation::getFillColorFromAnnotationColor(annotation->getColor(), 1.0);
            item.rectangle = annotation->getRectangle();
            item.space = PDFSpaces::findSpaceName(spaces, item.pageIndex, PDFSpaces::getReferencePoints(annotation.data()));
            item.layer = PDFMarkupLayers::getAnnotationLayerName(storage, annotationReference);
            item.hidden = annotation->getFlags().testFlag(PDFAnnotation::Hidden);

            if (item.kind == PDFMarkupKind::Count)
            {
                const QString fixtureType = loader.readTextStringFromDictionary(dictionary, PDFMarkupsListHelper::FIXTURE_TYPE_KEY, QString()).trimmed();
                if (!fixtureType.isEmpty())
                {
                    item.subject = fixtureType;
                }
            }

            // Takeoff item gives the label of the markup, also if the subject was changed by another application
            const PDFTakeoffItemAssignment takeoffItem = PDFTakeoffItems::getAssignment(storage, dictionary);
            if (takeoffItem.isValid())
            {
                item.subject = takeoffItem.name;
                item.takeoffItemId = takeoffItem.id;
                item.takeoffItemPath = takeoffItem.folder.isEmpty() ? takeoffItem.name : QString("%1/%2").arg(takeoffItem.folder, takeoffItem.name);
                item.takeoffAssemblyId = takeoffItem.assemblyId;
                item.takeoffProperties = takeoffItem.properties;
                item.takeoffInputs = takeoffItem.inputs;
                item.takeoffRun = takeoffItem.run;
                if (item.takeoffRun)
                {
                    item.runPoints = PDFTakeoffRuns::getRunPoints(storage, dictionary);
                }
            }

            // Only the takeoff is multiplied, comments and clouds of a typical sheet count once
            if (item.kind == PDFMarkupKind::Count || item.kind == PDFMarkupKind::Length || item.kind == PDFMarkupKind::Area)
            {
                item.multiplier = multipliers.getMultiplier(item.pageIndex, item.space, item.takeoffItemId);
            }

            if (isMeasureValid && !values.empty())
            {
                item.scale = measure.getScaleRatio().trimmed();
            }

            if (isAngle && !values.empty())
            {
                item.angle = values.front().value;
            }
            else if (!values.empty())
            {
                // Values are in the units of the measure, the default user space
                // is measured in points, if the measure is not valid
                item.length = values.front().value;
                item.lengthUnit = isMeasureValid ? values.front().unit : PDFTranslationContext::tr("pt");
                item.planLength = item.length;

                if (values.size() > 1)
                {
                    item.area = values[1].value;
                    item.areaUnit = isMeasureValid ? values[1].unit : PDFTranslationContext::tr("sq pt");
                    item.planArea = item.area;
                }
            }

            // Joists and grids: total length of the members, count of the members and tiles
            const PDFMarkupLayout::Info layout = PDFMarkupLayout::getInfo(storage, dictionary);
            if (layout.isValid())
            {
                item.length = layout.length;
                item.lengthUnit = layout.unit;
                item.planLength = layout.length;
                item.area = qQNaN();
                item.planArea = qQNaN();
                item.layoutMembers = layout.members;
                item.layoutTiles = layout.tiles;
            }

            itemIndices[annotationReference] = items.size();
            items.push_back(std::move(item));
        }
    }

    // Lengths along the slopes and areas of the pitched surfaces of the takeoff items
    PDFTakeoffSlope::applySlopes(items);

    // Replies: state replies define the status, the others are the discussion
    std::stable_sort(replies.begin(), replies.end(), [](const Reply& left, const Reply& right)
    {
        const QDateTime leftDate = left.annotation->getLastModifiedDateTime();
        const QDateTime rightDate = right.annotation->getLastModifiedDateTime();
        if (leftDate.isValid() && rightDate.isValid() && leftDate != rightDate)
        {
            return leftDate < rightDate;
        }
        return left.order < right.order;
    });

    for (const Reply& reply : replies)
    {
        // Replies to replies belong to the thread of the root annotation
        PDFObjectReference root = reply.inReplyTo;
        bool isStateOfRoot = true;
        std::set<PDFObjectReference> visited;
        while (itemIndices.find(root) == itemIndices.end() && visited.insert(root).second)
        {
            PDFAnnotationPtr parent = PDFAnnotation::parse(storage, root);
            if (!parent || !parent->asMarkupAnnotation() || !parent->asMarkupAnnotation()->getInReplyTo().isValid())
            {
                break;
            }
            const PDFDictionary* parentDictionary = storage->getDictionaryFromObject(storage->getObject(root));
            isStateOfRoot = isStateOfRoot && parentDictionary && parentDictionary->hasKey("State");
            root = parent->asMarkupAnnotation()->getInReplyTo();
        }

        auto it = itemIndices.find(root);
        if (it == itemIndices.end())
        {
            continue;
        }

        PDFMarkupsListItem& item = items[it->second];
        const PDFMarkupAnnotation* markupAnnotation = reply.annotation->asMarkupAnnotation();

        // Files attached to the markup (or to its replies) are not the discussion
        PDFMarkupAttachment attachment;
        if (PDFMarkupAttachmentsManager::getAttachment(storage, reply.annotation->getSelfReference(), &attachment))
        {
            item.attachments.push_back(std::move(attachment));
            continue;
        }
        const PDFTextAnnotation* textAnnotation = dynamic_cast<const PDFTextAnnotation*>(reply.annotation.data());

        // Jakub Melka: the parser of the text annotation fills in the default state
        // model (Marked), so a state reply is recognized by the entry State
        const PDFDictionary* replyDictionary = storage->getDictionaryFromObject(storage->getObject(reply.annotation->getSelfReference()));
        if (textAnnotation && replyDictionary && replyDictionary->hasKey("State"))
        {
            // Only the review model defines the status (Marked / Unmarked is a private check mark)
            // It is a state of the markup, also when it replies to an earlier state (Acrobat chains
            // the states of one reviewer), but not a state of a comment in the discussion
            if (textAnnotation->getStateModel() == QLatin1String("Review") && isStateOfRoot)
            {
                item.status = getStatusFromState(textAnnotation->getState());
                item.statusAuthor = markupAnnotation->getWindowTitle();
                item.statusDate = reply.annotation->getLastModifiedDateTime();
            }
            continue;
        }

        ++item.replyCount;
        const QString author = markupAnnotation->getWindowTitle().trimmed();
        const QString text = markupAnnotation->getContents().trimmed();
        item.replies << (author.isEmpty() ? text : QString("%1: %2").arg(author, text));
    }

    // Drops of the conduit / wire runs at the fixtures they touch, rejected markups
    // are not priced, so the status is needed
    PDFTakeoffRuns::detectDrops(items);

    // Custom columns - formulas can use the status, so they are evaluated after the replies
    if (columns)
    {
        for (PDFMarkupsListItem& item : items)
        {
            PDFMarkupColumnSet::Values values = PDFMarkupColumnSet::getValues(storage, item.annotation);
            PDFBluebeam::addColumnValues(storage, item.annotation, values);
            PDFMarkupColumnSet::evaluate(columns, item, values);
        }
    }

    return items;
}

PDFMarkupColumnsPtr PDFMarkupsList::getColumns(const PDFMarkupsListItems& items)
{
    for (const PDFMarkupsListItem& item : items)
    {
        if (item.columns)
        {
            return item.columns;
        }
    }
    return PDFMarkupColumnsPtr();
}

QString PDFMarkupsList::getColumnCellText(const PDFMarkupsListItem& item, size_t columnIndex)
{
    if (columnIndex >= item.columnValues.size() || !item.columnValues[columnIndex].applies)
    {
        return QString();
    }
    return item.columnValues[columnIndex].text;
}

QString PDFMarkupsList::getColumnTotalText(const PDFMarkupsSummaryItem& item, size_t columnIndex)
{
    if (!item.columns || columnIndex >= item.columnTotals.size() || std::isnan(item.columnTotals[columnIndex]))
    {
        return QString();
    }
    return PDFMarkupColumnSet::formatNumber((*item.columns)[columnIndex], item.columnTotals[columnIndex], true);
}

PDFReal PDFMarkupsSummaryItem::getColumnTotal(const QString& columnName) const
{
    if (!columns)
    {
        return qQNaN();
    }

    const QString name = columnName.simplified();
    for (size_t i = 0; i < columns->size() && i < columnTotals.size(); ++i)
    {
        if ((*columns)[i].name.simplified().compare(name, Qt::CaseInsensitive) == 0)
        {
            return columnTotals[i];
        }
    }
    return qQNaN();
}

bool PDFMarkupsList::hasSpaces(const PDFMarkupsListItems& items)
{
    return std::any_of(items.cbegin(), items.cend(), [](const PDFMarkupsListItem& item) { return !item.space.isEmpty(); });
}

bool PDFMarkupsList::hasMultipliers(const PDFMarkupsListItems& items)
{
    return std::any_of(items.cbegin(), items.cend(), [](const PDFMarkupsListItem& item) { return item.multiplier != 1; });
}

PDFMarkupKind PDFMarkupsList::getMarkupKind(const PDFObjectStorage* storage, PDFObjectReference annotationReference, bool ignoreTakeoffItem)
{
    if (!storage)
    {
        return PDFMarkupKind::Other;
    }

    PDFAnnotationPtr annotation = PDFAnnotation::parse(storage, annotationReference);
    if (!annotation || !annotation->asMarkupAnnotation())
    {
        return PDFMarkupKind::Other;
    }

    const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotationReference));

    // Spaces, legends and tables are not markups (as in collect)
    if (PDFSpaces::isSpace(dictionary) || PDFMarkupLegend::isTable(dictionary))
    {
        return PDFMarkupKind::Other;
    }

    const PDFMeasure measure = PDFMeasure::parse(storage, dictionary ? dictionary->get("Measure") : PDFObject());
    const bool isMeasureValid = measure.isRectilinear() && measure.getUnitsPerUserSpaceUnit() > 0.0;
    const std::vector<PDFAnnotationManipulator::MeasuredValue> values = PDFAnnotationManipulator::getMeasuredValues(annotation.data(), isMeasureValid ? measure : PDFMeasure());
    const bool isAngle = PDFAnnotationManipulator::isAngularMeasurement(annotation.data());
    return PDFMarkupsListHelper::getKind(storage, annotation.data(), dictionary, !values.empty(), isAngle, ignoreTakeoffItem);
}

PDFMarkupsSummaryItems PDFMarkupsList::summarize(const PDFMarkupsListItems& items, bool bySpace)
{
    PDFMarkupsSummaryItems summary;

    // Rows whose markups link to different assemblies (or partly to none) are priced by the label
    std::vector<bool> isAssemblyMixed;

    for (size_t itemIndex = 0; itemIndex < items.size(); ++itemIndex)
    {
        const PDFMarkupsListItem& item = items[itemIndex];
        const QString label = item.getLabel();
        const QString space = bySpace ? item.space : QString();
        auto it = std::find_if(summary.begin(), summary.end(), [&](const PDFMarkupsSummaryItem& summaryItem)
        {
            return summaryItem.label == label &&
                   summaryItem.space == space &&
                   summaryItem.kind == item.kind &&
                   (!item.hasLength() || !summaryItem.hasLength || summaryItem.lengthUnit == item.lengthUnit) &&
                   (!item.hasArea() || !summaryItem.hasArea || summaryItem.areaUnit == item.areaUnit);
        });

        if (it == summary.end())
        {
            PDFMarkupsSummaryItem summaryItem;
            summaryItem.space = space;
            summaryItem.label = label;
            summaryItem.kind = item.kind;
            summaryItem.takeoffItemId = item.takeoffItemId;
            summaryItem.assemblyId = item.takeoffAssemblyId;
            summaryItem.takeoffProperties = item.takeoffProperties;
            summary.push_back(summaryItem);
            isAssemblyMixed.push_back(false);
            it = std::prev(summary.end());
        }

        // Typical multiplier - the markup counts so many times
        const int multiplier = std::max(item.multiplier, 1);
        it->count += multiplier;
        ++it->markupCount;
        it->hasMultiplier = it->hasMultiplier || multiplier != 1;
        it->drops += item.drops * multiplier;
        ++it->statusCounts[size_t(item.status)];
        it->markupIndices.push_back(itemIndex);

        if (it->takeoffItemId.isEmpty())
        {
            it->takeoffItemId = item.takeoffItemId;
            it->takeoffProperties = item.takeoffProperties;
        }

        if (it->assemblyId != item.takeoffAssemblyId)
        {
            isAssemblyMixed[std::distance(summary.begin(), it)] = true;
        }

        // Quantities of the takeoff item (formula properties), evaluated for the markup; plain
        // inputs such as Width or Depth are not quantities, their sum would mean nothing
        if (!item.takeoffProperties.empty() || !item.takeoffInputs.empty() || item.layoutMembers > 0)
        {
            PDFTakeoffFormulaContext context(item);
            for (const PDFTakeoffProperty& property : context.getProperties())
            {
                if (!property.isFormula())
                {
                    continue;
                }

                bool found = false;
                const PDFExpression::Value value = context.getPropertyValue(property.name, found);
                PDFReal number = 0.0;
                const bool isNumber = value.isNumber() || (value.isText() && value.toNumber(number));
                if (!isNumber && !value.isError())
                {
                    continue;
                }

                const QString key = property.name.simplified().toCaseFolded();
                auto totalIt = std::find_if(it->propertyTotals.begin(), it->propertyTotals.end(), [&key](const PDFMarkupsSummaryItem::PropertyTotal& total) { return total.name.simplified().toCaseFolded() == key; });
                if (totalIt == it->propertyTotals.end())
                {
                    PDFMarkupsSummaryItem::PropertyTotal total;
                    total.name = property.name;
                    total.unit = property.unit;
                    it->propertyTotals.push_back(total);
                    totalIt = std::prev(it->propertyTotals.end());
                }

                if (value.isError())
                {
                    if (totalIt->errorCount++ == 0)
                    {
                        totalIt->error = value.text;
                    }
                }
                else
                {
                    totalIt->total += (value.isNumber() ? value.number : number) * PDFReal(item.multiplier);
                }
            }
        }

        if (item.columns)
        {
            const size_t columnCount = item.columns->size();
            if (it->columnTotals.size() != columnCount)
            {
                it->columns = item.columns;
                it->columnTotals.assign(columnCount, qQNaN());
                it->columnValueCounts.assign(columnCount, 0);
            }

            for (size_t i = 0; i < columnCount && i < item.columnValues.size(); ++i)
            {
                const PDFMarkupColumnValue& value = item.columnValues[i];
                if ((*item.columns)[i].total == PDFMarkupColumnTotal::None || !value.applies || !value.hasNumber())
                {
                    continue;
                }

                // Sums are multiplied, averages are weighted by the multipliers
                it->columnTotals[i] = (it->columnValueCounts[i] == 0 ? 0.0 : it->columnTotals[i]) + value.number * multiplier;
                it->columnValueCounts[i] += multiplier;
            }
        }

        if (item.hasLength())
        {
            it->length += item.length * multiplier;
            it->lengthUnit = item.lengthUnit;
            it->hasLength = true;
        }

        if (item.hasArea())
        {
            it->area += item.area * multiplier;
            it->areaUnit = item.areaUnit;
            it->hasArea = true;
        }
    }

    for (size_t i = 0; i < summary.size(); ++i)
    {
        if (isAssemblyMixed[i])
        {
            summary[i].assemblyId.clear();
        }
    }

    // Averages of the columns
    for (PDFMarkupsSummaryItem& summaryItem : summary)
    {
        for (size_t i = 0; i < summaryItem.columnTotals.size(); ++i)
        {
            if ((*summaryItem.columns)[i].total == PDFMarkupColumnTotal::Average && summaryItem.columnValueCounts[i] > 0)
            {
                summaryItem.columnTotals[i] /= PDFReal(summaryItem.columnValueCounts[i]);
            }
        }
    }

    std::stable_sort(summary.begin(), summary.end(), [](const PDFMarkupsSummaryItem& left, const PDFMarkupsSummaryItem& right)
    {
        if (left.space != right.space)
        {
            return PDFSpaces::compareNames(left.space, right.space) < 0;
        }

        const int leftOrder = PDFMarkupsListHelper::getKindOrder(left.kind);
        const int rightOrder = PDFMarkupsListHelper::getKindOrder(right.kind);
        if (leftOrder != rightOrder)
        {
            return leftOrder < rightOrder;
        }

        return QString::localeAwareCompare(left.label, right.label) < 0;
    });

    return summary;
}

PDFObjectReference PDFMarkupsList::setStatus(PDFDocumentBuilder* builder, PDFObjectReference annotation, PDFMarkupStatus status, const QString& author)
{
    const PDFObjectStorage* storage = builder->getStorage();
    const PDFObjectReference page = PDFAnnotationManipulator::findAnnotationPage(storage, annotation);
    const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));

    if (!page.isValid() || !dictionary)
    {
        return PDFObjectReference();
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    const QRectF rectangle = loader.readRectangle(dictionary->get("Rect"), QRectF());
    const QString statusName = getStatusName(status);

    // Hidden reply, as other PDF applications create it - text annotation
    // with the state, which refers to the markup by the entry IRT
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << WrapName("Annot");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subtype");
    factory << WrapName("Text");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Rect");
    factory << QRectF(rectangle.topLeft(), QSizeF(0.0, 0.0)).normalized();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("P");
    factory << page;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("F");
    factory << PDFInteger(PDFAnnotation::Hidden | PDFAnnotation::NoZoom | PDFAnnotation::NoRotate | PDFAnnotation::Print);
    factory.endDictionaryItem();
    factory.beginDictionaryItem("IRT");
    factory << annotation;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("StateModel");
    factory << WrapString("Review");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("State");
    factory << WrapString(getStateName(status).constData());
    factory.endDictionaryItem();
    factory.beginDictionaryItem("T");
    factory << author;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Contents");
    factory << (author.isEmpty() ? statusName : PDFTranslationContext::tr("%1 set by %2").arg(statusName, author));
    factory.endDictionaryItem();
    factory.beginDictionaryItem("M");
    factory << WrapCurrentDateTime();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("CreationDate");
    factory << WrapCurrentDateTime();
    factory.endDictionaryItem();
    factory.endDictionary();

    const PDFObjectReference reply = builder->addObject(factory.takeObject());

    factory.beginDictionary();
    factory.beginDictionaryItem("Annots");
    factory.beginArray();
    factory << reply;
    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->appendTo(page, factory.takeObject());

    return reply;
}

PDFMarkupStatus PDFMarkupsList::getStatusFromState(const QString& state)
{
    if (state == QLatin1String("Accepted"))
    {
        return PDFMarkupStatus::Accepted;
    }
    if (state == QLatin1String("Rejected"))
    {
        return PDFMarkupStatus::Rejected;
    }
    if (state == QLatin1String("Cancelled"))
    {
        return PDFMarkupStatus::Cancelled;
    }
    if (state == QLatin1String("Completed"))
    {
        return PDFMarkupStatus::Done;
    }

    return PDFMarkupStatus::Open;
}

QByteArray PDFMarkupsList::getStateName(PDFMarkupStatus status)
{
    switch (status)
    {
        case PDFMarkupStatus::Accepted:
            return "Accepted";
        case PDFMarkupStatus::Rejected:
            return "Rejected";
        case PDFMarkupStatus::Cancelled:
            return "Cancelled";
        case PDFMarkupStatus::Done:
            return "Completed";
        default:
            break;
    }

    return "None";
}

QString PDFMarkupsList::getStatusName(PDFMarkupStatus status)
{
    switch (status)
    {
        case PDFMarkupStatus::Open:
            return PDFTranslationContext::tr("Open");
        case PDFMarkupStatus::Accepted:
            return PDFTranslationContext::tr("Accepted");
        case PDFMarkupStatus::Rejected:
            return PDFTranslationContext::tr("Rejected");
        case PDFMarkupStatus::Cancelled:
            return PDFTranslationContext::tr("Cancelled");
        case PDFMarkupStatus::Done:
            return PDFTranslationContext::tr("Done");
        default:
            break;
    }

    return QString();
}

QString PDFMarkupsList::getKindName(PDFMarkupKind kind)
{
    switch (kind)
    {
        case PDFMarkupKind::Note:
            return PDFTranslationContext::tr("Note");
        case PDFMarkupKind::TextBox:
            return PDFTranslationContext::tr("Text Box");
        case PDFMarkupKind::Callout:
            return PDFTranslationContext::tr("Callout");
        case PDFMarkupKind::Typewriter:
            return PDFTranslationContext::tr("Typewriter");
        case PDFMarkupKind::Line:
            return PDFTranslationContext::tr("Line");
        case PDFMarkupKind::Arrow:
            return PDFTranslationContext::tr("Arrow");
        case PDFMarkupKind::Rectangle:
            return PDFTranslationContext::tr("Rectangle");
        case PDFMarkupKind::Ellipse:
            return PDFTranslationContext::tr("Ellipse");
        case PDFMarkupKind::Polygon:
            return PDFTranslationContext::tr("Polygon");
        case PDFMarkupKind::Polyline:
            return PDFTranslationContext::tr("Polyline");
        case PDFMarkupKind::Cloud:
            return PDFTranslationContext::tr("Cloud");
        case PDFMarkupKind::Ink:
            return PDFTranslationContext::tr("Freehand");
        case PDFMarkupKind::TextMarkup:
            return PDFTranslationContext::tr("Text Markup");
        case PDFMarkupKind::Stamp:
            return PDFTranslationContext::tr("Stamp");
        case PDFMarkupKind::Count:
            return PDFTranslationContext::tr("Count");
        case PDFMarkupKind::Length:
            return PDFTranslationContext::tr("Length");
        case PDFMarkupKind::Area:
            return PDFTranslationContext::tr("Area");
        case PDFMarkupKind::Angle:
            return PDFTranslationContext::tr("Angle");
        case PDFMarkupKind::Other:
            return PDFTranslationContext::tr("Other");
    }

    return QString();
}

QString PDFMarkupsList::getColumnTitle(Column column)
{
    switch (column)
    {
        case ColumnSheet:
            return PDFTranslationContext::tr("Sheet");
        case ColumnSpace:
            return PDFTranslationContext::tr("Space");
        case ColumnKind:
            return PDFTranslationContext::tr("Type");
        case ColumnSubject:
            return PDFTranslationContext::tr("Subject");
        case ColumnContents:
            return PDFTranslationContext::tr("Comment");
        case ColumnMeasurement:
            return PDFTranslationContext::tr("Measurement");
        case ColumnStatus:
            return PDFTranslationContext::tr("Status");
        case ColumnAuthor:
            return PDFTranslationContext::tr("Author");
        case ColumnDate:
            return PDFTranslationContext::tr("Date");
        case ColumnReplies:
            return PDFTranslationContext::tr("Replies");
        case ColumnAttachments:
            return PDFTranslationContext::tr("Attachments");
        case ColumnLayer:
            return PDFTranslationContext::tr("Layer");
        default:
            break;
    }

    return QString();
}

QString PDFMarkupsList::formatValue(PDFReal value)
{
    return formatValue(value, QString());
}

int PDFMarkupsList::getValueDecimals(const QString& unit)
{
    PDFReal squareMeters = 0.0;
    if (unit.isEmpty() || !PDFEstimator::convertArea(1.0, unit, QStringLiteral("sq m"), squareMeters))
    {
        return 2;
    }

    return squareMeters > 100000.0 ? 6 : (squareMeters > 1000.0 ? 4 : 2);
}

QString PDFMarkupsList::formatValue(PDFReal value, const QString& unit)
{
    // Trailing zeros are removed
    QString text = QString::number(value, 'f', getValueDecimals(unit));
    if (text.contains(QChar('.')))
    {
        while (text.endsWith(QChar('0')))
        {
            text.chop(1);
        }
        if (text.endsWith(QChar('.')))
        {
            text.chop(1);
        }
    }
    return text;
}

QString PDFMarkupsList::getMeasurementText(const PDFMarkupsListItem& item)
{
    auto valueWithUnit = [](PDFReal value, const QString& unit)
    {
        return unit.isEmpty() ? formatValue(value) : QString("%1 %2").arg(formatValue(value, unit), unit);
    };

    if (item.hasAngle())
    {
        return QString("%1°").arg(formatValue(item.angle));
    }

    // Measurements along a slope show the slope and the plan value
    const bool isSloped = item.slopeGrade != 0.0;
    if (item.hasArea())
    {
        QString text = PDFTranslationContext::tr("A = %1, P = %2").arg(valueWithUnit(item.area, item.areaUnit), valueWithUnit(item.length, item.lengthUnit));
        if (isSloped && !std::isnan(item.planArea))
        {
            text += PDFTranslationContext::tr(" (slope %1, plan A = %2)").arg(PDFTakeoffSlope::getGradeText(item.slopeGrade), valueWithUnit(item.planArea, item.areaUnit));
        }
        return text;
    }

    if (item.hasLength())
    {
        QString text = valueWithUnit(item.length, item.lengthUnit);
        if (isSloped && !std::isnan(item.planLength))
        {
            text += PDFTranslationContext::tr(" (slope %1, plan %2)").arg(PDFTakeoffSlope::getGradeText(item.slopeGrade), valueWithUnit(item.planLength, item.lengthUnit));
        }
        return text;
    }

    return QString();
}

QString PDFMarkupsList::getCellText(const PDFMarkupsListItem& item, Column column)
{
    switch (column)
    {
        case ColumnSheet:
            return item.sheet;
        case ColumnSpace:
            return item.space;
        case ColumnKind:
            return getKindName(item.kind);
        case ColumnSubject:
            return item.subject;
        case ColumnContents:
            return item.contents;
        case ColumnMeasurement:
            return getMeasurementText(item);
        case ColumnStatus:
            return getStatusName(item.status);
        case ColumnAuthor:
            return item.author;
        case ColumnDate:
            return item.modified.isValid() ? item.modified.toLocalTime().toString("yyyy-MM-dd HH:mm") : QString();
        case ColumnReplies:
            return item.replyCount > 0 ? QString::number(item.replyCount) : QString();
        case ColumnAttachments:
        {
            QStringList fileNames;
            for (const PDFMarkupAttachment& attachment : item.attachments)
            {
                fileNames << attachment.fileName;
            }
            return fileNames.join(QStringLiteral(", "));
        }
        case ColumnLayer:
            return item.hidden ? (item.layer.isEmpty() ? PDFTranslationContext::tr("(hidden)") : PDFTranslationContext::tr("%1 (hidden)").arg(item.layer)) : item.layer;
        default:
            break;
    }

    return QString();
}

std::vector<QStringList> PDFMarkupsList::createTable(const PDFMarkupsListItems& items)
{
    std::vector<QStringList> table;

    QStringList header;
    header << getColumnTitle(ColumnSheet)
           << PDFTranslationContext::tr("Page")
           << getColumnTitle(ColumnSpace)
           << getColumnTitle(ColumnKind)
           << getColumnTitle(ColumnSubject)
           << getColumnTitle(ColumnContents)
           << PDFTranslationContext::tr("Length")
           << PDFTranslationContext::tr("Length Unit")
           << PDFTranslationContext::tr("Area")
           << PDFTranslationContext::tr("Area Unit")
           << PDFTranslationContext::tr("Angle")
           << PDFTranslationContext::tr("Scale")
           << getColumnTitle(ColumnStatus)
           << PDFTranslationContext::tr("Status By")
           << getColumnTitle(ColumnAuthor)
           << getColumnTitle(ColumnDate)
           << PDFTranslationContext::tr("Color")
           << getColumnTitle(ColumnReplies)
           << getColumnTitle(ColumnAttachments)
           << getColumnTitle(ColumnLayer);

    // Custom columns - numbers without the unit (the unit is in the header), so they can be summed
    const PDFMarkupColumnsPtr columns = getColumns(items);
    if (columns)
    {
        for (const PDFMarkupColumn& column : *columns)
        {
            header << PDFMarkupsListHelper::getColumnHeader(column);
        }
    }

    // Typical multipliers (sheet x space x takeoff item)
    const bool hasMultiplier = hasMultipliers(items);
    if (hasMultiplier)
    {
        header << PDFTranslationContext::tr("Multiplier");
    }
    table.push_back(header);

    for (const PDFMarkupsListItem& item : items)
    {
        QStringList row;
        row << item.sheet
            << QString::number(item.pageIndex + 1)
            << item.space
            << getKindName(item.kind)
            << item.subject
            << item.contents
            << (item.hasLength() ? formatValue(item.length) : QString())
            << (item.hasLength() ? item.lengthUnit : QString())
            << (item.hasArea() ? formatValue(item.area, item.areaUnit) : QString())
            << (item.hasArea() ? item.areaUnit : QString())
            << (item.hasAngle() ? formatValue(item.angle) : QString())
            << item.scale
            << getStatusName(item.status)
            << item.statusAuthor
            << item.author
            << getCellText(item, ColumnDate)
            << (item.color.isValid() ? item.color.name() : QString())
            << item.replies.join(QStringLiteral(" | "))
            << getCellText(item, ColumnAttachments).replace(QStringLiteral(", "), QStringLiteral(" | "))
            << getCellText(item, ColumnLayer);
        if (columns)
        {
            for (size_t i = 0; i < columns->size(); ++i)
            {
                row << PDFMarkupsListHelper::getColumnExportText(item, i);
            }
        }
        if (hasMultiplier)
        {
            row << QString::number(item.multiplier);
        }
        table.push_back(row);
    }

    return table;
}

std::vector<QStringList> PDFMarkupsList::createSummaryTable(const PDFMarkupsSummaryItems& items)
{
    std::vector<QStringList> table;
    const bool bySpace = std::any_of(items.cbegin(), items.cend(), [](const PDFMarkupsSummaryItem& item) { return !item.space.isEmpty(); });
    const bool hasMultiplier = std::any_of(items.cbegin(), items.cend(), [](const PDFMarkupsSummaryItem& item) { return item.hasMultiplier; });

    QStringList header;
    if (bySpace)
    {
        header << getColumnTitle(ColumnSpace);
    }
    header << PDFTranslationContext::tr("Item")
           << getColumnTitle(ColumnKind)
           << PDFTranslationContext::tr("Count");
    if (hasMultiplier)
    {
        // Count is multiplied by the typical multipliers, the markups drawn are listed too
        header << PDFTranslationContext::tr("Markups");
    }
    header << PDFTranslationContext::tr("Total Length")
           << PDFTranslationContext::tr("Total Area");
    for (size_t i = 0; i < size_t(PDFMarkupStatus::LastStatus); ++i)
    {
        header << getStatusName(PDFMarkupStatus(i));
    }

    // Totals of the custom columns
    PDFMarkupColumnsPtr columns;
    for (const PDFMarkupsSummaryItem& item : items)
    {
        if (item.columns)
        {
            columns = item.columns;
            break;
        }
    }
    std::vector<size_t> totalColumns;
    if (columns)
    {
        for (size_t i = 0; i < columns->size(); ++i)
        {
            const PDFMarkupColumn& column = (*columns)[i];
            if (column.total != PDFMarkupColumnTotal::None)
            {
                totalColumns.push_back(i);
                header << PDFMarkupsListHelper::getTotalHeader(column);
            }
        }
    }
    // Totals of the properties of the takeoff items
    const bool hasProperties = std::any_of(items.cbegin(), items.cend(), [](const PDFMarkupsSummaryItem& item) { return !item.propertyTotals.empty(); });
    if (hasProperties)
    {
        header << PDFTranslationContext::tr("Properties");
    }
    table.push_back(header);

    for (const PDFMarkupsSummaryItem& item : items)
    {
        QStringList row;
        if (bySpace)
        {
            row << PDFSpaces::getDisplayName(item.space);
        }
        row << item.label
            << getKindName(item.kind)
            << QString::number(item.count);
        if (hasMultiplier)
        {
            row << QString::number(item.markupCount);
        }
        row << (item.hasLength ? QString("%1 %2").arg(formatValue(item.length), item.lengthUnit).trimmed() : QString())
            << (item.hasArea ? QString("%1 %2").arg(formatValue(item.area, item.areaUnit), item.areaUnit).trimmed() : QString());
        for (int statusCount : item.statusCounts)
        {
            row << QString::number(statusCount);
        }
        for (size_t columnIndex : totalColumns)
        {
            row << getColumnTotalText(item, columnIndex);
        }
        if (hasProperties)
        {
            row << getPropertyTotalsText(item);
        }
        table.push_back(row);
    }

    return table;
}

QString PDFMarkupsList::getPropertyTotalsText(const PDFMarkupsSummaryItem& item)
{
    QStringList texts;
    for (const PDFMarkupsSummaryItem::PropertyTotal& total : item.propertyTotals)
    {
        if (total.errorCount > 0)
        {
            texts << PDFTranslationContext::tr("%1: error (%2)").arg(total.name, total.error);
        }
        else
        {
            texts << QString("%1: %2 %3").arg(total.name, formatValue(total.total, total.unit), total.unit).trimmed();
        }
    }
    return texts.join(QStringLiteral("; "));
}

QString PDFMarkupsList::escapeCsvField(const QString& fieldText)
{
    // Spreadsheets evaluate a field starting with these characters as a formula.
    // The text comes from the document (comments, subjects), so it is prefixed
    // by an apostrophe, which makes it a plain text.
    QString text = fieldText;
    // A negative number (an angle, a decrease of the cost, also with a currency symbol
    // and the separators of any locale) stays a number
    static const QRegularExpression negativeNumberExpression(QStringLiteral("^-\\s?\\p{Sc}?\\s?\\d+([.,'\\x{2019}\\s]\\d+)*(\\s?[\\p{Sc}%])?$"), QRegularExpression::UseUnicodePropertiesOption);
    bool isNumber = false;
    text.toDouble(&isNumber);
    const bool isNegativeNumber = text.startsWith(QChar('-')) && (isNumber || negativeNumberExpression.match(text).hasMatch());
    if (!text.isEmpty() && !isNegativeNumber && QStringLiteral("=+-@\t\r").contains(text.front()))
    {
        text.prepend(QChar('\''));
    }

    if (text.contains(QChar(',')) || text.contains(QChar(';')) || text.contains(QChar('\t')) || text.contains(QChar('"')) || text.contains(QChar('\n')) || text.contains(QChar('\r')) ||
        text.startsWith(QChar(' ')) || text.endsWith(QChar(' ')))
    {
        QString escapedText = text;
        escapedText.replace(QChar('"'), QString("\"\""));
        return QString("\"%1\"").arg(escapedText);
    }

    return text;
}

QString PDFMarkupsList::createCsv(const std::vector<QStringList>& table, QChar separator)
{
    QString csv;
    for (const QStringList& row : table)
    {
        QStringList fields;
        for (const QString& field : row)
        {
            // The semicolon is used in the locales with the decimal comma,
            // so the decimal numbers are written with the comma too (otherwise
            // Excel reads "1.5" as a date and "12.25" as a text)
            bool isNumber = false;
            field.toDouble(&isNumber);
            if (isNumber && separator == QChar(';') && field.contains(QChar('.')))
            {
                fields << escapeCsvField(QString(field).replace(QChar('.'), QChar(',')));
            }
            else
            {
                fields << escapeCsvField(field);
            }
        }
        csv += fields.join(separator);
        csv += QStringLiteral("\r\n");
    }
    return csv;
}

qreal PDFMarkupsListHelper::drawTable(QPdfWriter* writer,
                                      QPainter* painter,
                                      const std::vector<QStringList>& table,
                                      const std::vector<qreal>& columnWeights,
                                      qreal y,
                                      const QRectF& pageRect)
{
    if (table.empty())
    {
        return y;
    }

    const qreal totalWeight = std::accumulate(columnWeights.cbegin(), columnWeights.cend(), 0.0);
    std::vector<qreal> columnWidths;
    for (qreal weight : columnWeights)
    {
        columnWidths.push_back(pageRect.width() * weight / totalWeight);
    }

    QFont font = painter->font();
    const QFont normalFont = font;
    QFont boldFont = font;
    boldFont.setBold(true);

    const qreal padding = writer->resolution() * 0.03;
    const qreal lineHeight = QFontMetricsF(normalFont, writer).height();
    const int maximalLines = 4;

    auto getRowHeight = [&](const QStringList& row, const QFont& rowFont)
    {
        QFontMetricsF metrics(rowFont, writer);
        qreal height = lineHeight;
        for (int i = 0; i < row.size() && i < int(columnWidths.size()); ++i)
        {
            const QRectF bounds = metrics.boundingRect(QRectF(0, 0, columnWidths[i] - 2 * padding, lineHeight * maximalLines), Qt::TextWordWrap, row[i]);
            height = qMax(height, qMin(bounds.height(), lineHeight * maximalLines));
        }
        return height + 2 * padding;
    };

    auto drawRow = [&](const QStringList& row, bool isHeader, int rowIndex)
    {
        const QFont& rowFont = isHeader ? boldFont : normalFont;
        painter->setFont(rowFont);
        const qreal height = getRowHeight(row, rowFont);

        if (isHeader)
        {
            painter->fillRect(QRectF(pageRect.left(), y, pageRect.width(), height), QColor(220, 226, 235));
        }
        else if (rowIndex % 2 == 0)
        {
            painter->fillRect(QRectF(pageRect.left(), y, pageRect.width(), height), QColor(246, 247, 249));
        }

        qreal x = pageRect.left();
        for (int i = 0; i < int(columnWidths.size()); ++i)
        {
            const QRectF cell(x + padding, y + padding, columnWidths[i] - 2 * padding, height - 2 * padding);
            if (i < row.size())
            {
                painter->save();
                painter->setClipRect(cell);
                painter->drawText(cell, Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, row[i]);
                painter->restore();
            }
            x += columnWidths[i];
        }

        painter->setPen(QPen(QColor(200, 200, 200), 0));
        painter->drawLine(QPointF(pageRect.left(), y + height), QPointF(pageRect.right(), y + height));
        painter->setPen(Qt::black);
        y += height;
    };

    drawRow(table.front(), true, 0);

    for (size_t i = 1; i < table.size(); ++i)
    {
        const qreal height = getRowHeight(table[i], normalFont);
        if (y + height > pageRect.bottom())
        {
            writer->newPage();
            y = pageRect.top();
            drawRow(table.front(), true, 0);
        }

        drawRow(table[i], false, int(i));
    }

    painter->setFont(normalFont);
    return y;
}

qreal PDFMarkupsList::drawReportTable(QPdfWriter* writer,
                                      QPainter* painter,
                                      const std::vector<QStringList>& table,
                                      const std::vector<qreal>& columnWeights,
                                      qreal y,
                                      const QRectF& pageRect)
{
    return PDFMarkupsListHelper::drawTable(writer, painter, table, columnWeights, y, pageRect);
}

bool PDFMarkupsList::writePdfReport(const QString& fileName, const QString& title, const PDFMarkupsListItems& items, QString* errorMessage)
{
    // QPdfWriter doesn't report the reason, why the file can't be written
    {
        QFile file(fileName);
        if (!file.open(QFile::WriteOnly | QFile::Truncate))
        {
            if (errorMessage)
            {
                *errorMessage = PDFTranslationContext::tr("Can't write the file '%1': %2").arg(fileName, file.errorString());
            }
            return false;
        }
    }

    QPdfWriter writer(fileName);
    writer.setPageLayout(QPageLayout(QPageSize(QPageSize::Letter), QPageLayout::Landscape, QMarginsF(12.7, 12.7, 12.7, 12.7), QPageLayout::Millimeter));
    writer.setResolution(300);
    writer.setTitle(PDFTranslationContext::tr("Markups Summary - %1").arg(title));
    writer.setCreator(QStringLiteral("PDF4QT"));

    QPainter painter;
    if (!painter.begin(&writer))
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("Can't write the file '%1'.").arg(fileName);
        }
        return false;
    }

    const QRectF pageRect(QPointF(0, 0), QSizeF(writer.width(), writer.height()));

    QFont titleFont(QStringLiteral("Helvetica"));
    titleFont.setPointSizeF(16);
    titleFont.setBold(true);
    QFont headingFont(QStringLiteral("Helvetica"));
    headingFont.setPointSizeF(12);
    headingFont.setBold(true);
    QFont textFont(QStringLiteral("Helvetica"));
    textFont.setPointSizeF(8);

    qreal y = pageRect.top();
    auto drawLine = [&](const QString& text, const QFont& font, qreal spaceAfter)
    {
        painter.setFont(font);
        const qreal height = QFontMetricsF(font, &writer).height();
        painter.drawText(QRectF(pageRect.left(), y, pageRect.width(), height), Qt::AlignLeft | Qt::AlignVCenter, text);
        y += height + spaceAfter;
    };

    const qreal gap = writer.resolution() * 0.12;
    drawLine(PDFTranslationContext::tr("Markups Summary"), titleFont, gap * 0.25);
    drawLine(title, textFont, 0);
    drawLine(PDFTranslationContext::tr("Created %1, %2 markups").arg(QLocale().toString(QDateTime::currentDateTime(), QLocale::ShortFormat)).arg(items.size()), textFont, gap);

    // Takeoff summary
    drawLine(PDFTranslationContext::tr("Takeoff Summary"), headingFont, gap * 0.25);
    painter.setFont(textFont);
    const bool bySpace = hasSpaces(items);
    std::vector<qreal> summaryWeights = { 3.0, 1.2, 0.8, 1.5, 1.5, 0.8, 0.8, 0.8, 0.8, 0.8 };
    if (hasMultipliers(items))
    {
        // Column Markups after the multiplied count
        summaryWeights.insert(summaryWeights.begin() + 3, 0.8);
    }
    if (bySpace)
    {
        summaryWeights.insert(summaryWeights.begin(), 2.0);
    }
    const std::vector<QStringList> summaryTable = createSummaryTable(summarize(items, bySpace));
    if (!summaryTable.empty())
    {
        // Totals of the custom columns
        summaryWeights.resize(size_t(summaryTable.front().size()), 1.4);
    }
    y = PDFMarkupsListHelper::drawTable(&writer, &painter, summaryTable, summaryWeights, y, pageRect);
    y += gap;

    // List of the markups (with the space, if the markups lie in spaces)
    std::vector<Column> columns = { ColumnSheet, ColumnKind, ColumnSubject, ColumnContents, ColumnMeasurement, ColumnStatus, ColumnAuthor, ColumnDate };
    std::vector<qreal> columnWeights = { 1.2, 1.0, 1.4, 3.0, 1.6, 0.8, 1.0, 1.2, 2.0 };
    if (bySpace)
    {
        columns.insert(columns.begin() + 1, ColumnSpace);
        columnWeights.insert(columnWeights.begin() + 1, 1.2);
    }

    std::vector<QStringList> table;
    QStringList header;
    for (Column column : columns)
    {
        header << getColumnTitle(column);
    }
    header << getColumnTitle(ColumnReplies);

    // Custom columns
    const PDFMarkupColumnsPtr customColumns = getColumns(items);
    if (customColumns)
    {
        for (const PDFMarkupColumn& column : *customColumns)
        {
            header << column.name;
            columnWeights.push_back(1.1);
        }
    }

    // Typical multipliers
    const bool hasMultiplier = hasMultipliers(items);
    if (hasMultiplier)
    {
        header << PDFTranslationContext::tr("Multiplier");
        columnWeights.push_back(0.8);
    }
    table.push_back(header);

    for (const PDFMarkupsListItem& item : items)
    {
        QStringList row;
        for (Column column : columns)
        {
            row << getCellText(item, column);
        }
        row << item.replies.join(QChar('\n'));
        if (customColumns)
        {
            for (size_t i = 0; i < customColumns->size(); ++i)
            {
                row << getColumnCellText(item, i);
            }
        }
        if (hasMultiplier)
        {
            row << PDFTypicalMultipliers::formatMultiplier(item.multiplier);
        }
        table.push_back(row);
    }

    const qreal headingHeight = QFontMetricsF(headingFont, &writer).height() + QFontMetricsF(textFont, &writer).height() * 3;
    if (y + headingHeight > pageRect.bottom())
    {
        writer.newPage();
        y = pageRect.top();
    }
    drawLine(PDFTranslationContext::tr("Markups"), headingFont, gap * 0.25);
    painter.setFont(textFont);
    PDFMarkupsListHelper::drawTable(&writer, &painter, table, columnWeights, y, pageRect);

    if (!painter.end())
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("Can't write the file '%1'.").arg(fileName);
        }
        return false;
    }

    return true;
}

PDFXlsxWorkbook PDFMarkupsList::createTakeoffWorkbook(const PDFMarkupsListItems& items, const QString& title, bool sheetTabs)
{
    using Cell = PDFXlsxWorkbook::Cell;
    using Row = PDFXlsxWorkbook::Row;

    // Columns of the sheet of all markups
    enum MarkupColumn
    {
        MarkupSheet, MarkupPage, MarkupKind, MarkupItem, MarkupSubject, MarkupContents,
        MarkupLength, MarkupLengthUnit, MarkupArea, MarkupAreaUnit, MarkupAngle, MarkupScale,
        MarkupStatus, MarkupStatusBy, MarkupAuthor, MarkupDate, MarkupColor, MarkupReplies,
        MarkupColumnCount
    };

    struct TakeoffRow
    {
        QString label;
        PDFMarkupKind kind = PDFMarkupKind::Other;
        TakeoffQuantity quantity = TakeoffQuantity::Count;
        QString unit;
        int column = -1;        ///< Index of the custom column of TakeoffQuantity::Column

        /// The formulas of Excel ignore the case of the texts, so labels, which differ
        /// only by the case, must be one row, otherwise each of them has the sum of both
        bool operator==(const TakeoffRow& other) const
        {
            return kind == other.kind && quantity == other.quantity && column == other.column &&
                   label.compare(other.label, Qt::CaseInsensitive) == 0 && unit.compare(other.unit, Qt::CaseInsensitive) == 0;
        }
    };

    const PDFMarkupColumnsPtr customColumns = getColumns(items);
    const int customColumnCount = customColumns ? int(customColumns->size()) : 0;

    // Typical multipliers - column after the custom columns of the sheet of all markups
    const bool hasMultiplier = hasMultipliers(items);
    const int multiplierColumn = MarkupColumnCount + customColumnCount;

    auto getTakeoffRows = [&customColumns](const PDFMarkupsListItem& item)
    {
        std::vector<TakeoffRow> rows;
        if (item.hasLength())
        {
            rows.push_back({ item.getLabel(), item.kind, TakeoffQuantity::Length, item.lengthUnit, -1 });
        }
        if (item.hasArea())
        {
            rows.push_back({ item.getLabel(), item.kind, TakeoffQuantity::Area, item.areaUnit, -1 });
        }
        if (rows.empty())
        {
            rows.push_back({ item.getLabel(), item.kind, TakeoffQuantity::Count, PDFTranslationContext::tr("ea"), -1 });
        }

        // Summed custom columns (trench volume, labor hours)
        if (customColumns)
        {
            for (size_t i = 0; i < customColumns->size() && i < item.columnValues.size(); ++i)
            {
                const PDFMarkupColumn& column = (*customColumns)[i];
                const PDFMarkupColumnValue& value = item.columnValues[i];
                if (column.total == PDFMarkupColumnTotal::Sum && value.applies && value.hasNumber())
                {
                    rows.push_back({ item.getLabel(), item.kind, TakeoffQuantity::Column, column.unit, int(i) });
                }
            }
        }
        return rows;
    };

    auto getValue = [](const PDFMarkupsListItem& item, const TakeoffRow& row)
    {
        switch (row.quantity)
        {
            case TakeoffQuantity::Length:
                return item.length;
            case TakeoffQuantity::Area:
                return item.area;
            case TakeoffQuantity::Column:
                return item.columnValues[size_t(row.column)].number;
            default:
                return 1.0;
        }
    };

    auto getQuantityName = [&customColumns](const TakeoffRow& row)
    {
        switch (row.quantity)
        {
            case TakeoffQuantity::Length:
                return PDFTranslationContext::tr("Length");
            case TakeoffQuantity::Area:
                return PDFTranslationContext::tr("Area");
            case TakeoffQuantity::Column:
                return (*customColumns)[size_t(row.column)].name;
            default:
                return PDFTranslationContext::tr("Count");
        }
    };

    // Sheets of the takeoff. The markups of a plan set come from more files, so
    // a page index alone is not a sheet there - the first pages of two files are
    // two sheets (their names are unique in the set).
    struct TakeoffSheet
    {
        PDFInteger pageIndex = -1;
        QString name;
    };
    std::vector<TakeoffSheet> sheets;
    auto findSheet = [&sheets](const PDFMarkupsListItem& item)
    {
        auto it = std::find_if(sheets.cbegin(), sheets.cend(), [&item](const TakeoffSheet& sheet) { return sheet.pageIndex == item.pageIndex && sheet.name == item.sheet; });
        return size_t(std::distance(sheets.cbegin(), it));
    };

    // Rows of the takeoff - counts, then measurements, ordered by the label
    std::vector<TakeoffRow> takeoffRows;
    for (const PDFMarkupsListItem& item : items)
    {
        for (const TakeoffRow& row : getTakeoffRows(item))
        {
            if (std::find(takeoffRows.cbegin(), takeoffRows.cend(), row) == takeoffRows.cend())
            {
                takeoffRows.push_back(row);
            }
        }

        if (findSheet(item) == sheets.size())
        {
            sheets.push_back({ item.pageIndex, item.sheet });
        }
    }

    // Sheets of one document are ordered by the pages, sheets of more files stay
    // in the order of the files. The formulas of the sheets of more files need
    // the name of the sheet next to the page number.
    std::set<PDFInteger> usedPageIndices;
    for (const TakeoffSheet& sheet : sheets)
    {
        usedPageIndices.insert(sheet.pageIndex);
    }
    const bool hasSharedPages = usedPageIndices.size() < sheets.size();
    if (!hasSharedPages)
    {
        std::sort(sheets.begin(), sheets.end(), [](const TakeoffSheet& left, const TakeoffSheet& right) { return left.pageIndex < right.pageIndex; });
    }

    std::vector<size_t> itemSheets;
    itemSheets.reserve(items.size());
    for (const PDFMarkupsListItem& item : items)
    {
        itemSheets.push_back(findSheet(item));
    }
    std::stable_sort(takeoffRows.begin(), takeoffRows.end(), [](const TakeoffRow& left, const TakeoffRow& right)
    {
        const int leftOrder = PDFMarkupsListHelper::getKindOrder(left.kind);
        const int rightOrder = PDFMarkupsListHelper::getKindOrder(right.kind);
        if (leftOrder != rightOrder)
        {
            return leftOrder < rightOrder;
        }

        const int labelOrder = QString::localeAwareCompare(left.label, right.label);
        if (labelOrder != 0)
        {
            return labelOrder < 0;
        }

        if (left.quantity != right.quantity)
        {
            return left.quantity < right.quantity;
        }

        return left.column < right.column;
    });

    const QString summarySheetName = PDFXlsxWorkbook::sanitizeSheetName(PDFTranslationContext::tr("Takeoff Summary"));
    QString markupsSheetName = PDFXlsxWorkbook::sanitizeSheetName(PDFTranslationContext::tr("All Markups"));
    if (markupsSheetName.compare(summarySheetName, Qt::CaseInsensitive) == 0)
    {
        markupsSheetName += QStringLiteral(" (2)");
    }
    const QString markups = PDFXlsxWorkbook::quoteSheetName(markupsSheetName) + QChar('!');

    auto getColumnRange = [&markups](int column)
    {
        const QString name = PDFXlsxWorkbook::getColumnName(column);
        return QString("%1$%2:$%2").arg(markups, name);
    };

    // Range of the rows of the markups (SUMPRODUCT can't take whole columns with the header)
    const int lastMarkupRow = int(items.size()) + 1;
    auto getRowsRange = [&markups, lastMarkupRow](int column)
    {
        const QString name = PDFXlsxWorkbook::getColumnName(column);
        return QString("%1$%2$2:$%2$%3").arg(markups, name).arg(lastMarkupRow);
    };

    // Check columns are written as texts (Yes), their total is the count of the checked markups
    auto isCheckColumn = [&customColumns](const TakeoffRow& row)
    {
        return row.quantity == TakeoffQuantity::Column && (*customColumns)[size_t(row.column)].type == PDFMarkupColumnType::Check;
    };

    // COUNTIFS / SUMIFS ignore the case of the letters and compare texts of numbers as numbers
    // ("Conduit" = "CONDUIT", "1" = "01"), so rows and sheets, which differ only in this way,
    // would have the sum of all of them, each of them. A count is counted from the markups
    // without a length and an area, other markups of the same label can have them.
    auto needsExactFormula = [&](const TakeoffRow& row, size_t sheetIndex)
    {
        const bool isOtherRowTaken = std::any_of(takeoffRows.cbegin(), takeoffRows.cend(), [&row](const TakeoffRow& other)
        {
            if (other == row || other.kind != row.kind || !PDFMarkupsListHelper::isEqualInExcel(other.label, row.label))
            {
                return false;
            }

            switch (row.quantity)
            {
                case TakeoffQuantity::Count:
                    return other.quantity != TakeoffQuantity::Column;
                case TakeoffQuantity::Column:
                    return other.label != row.label;
                default:
                    return other.quantity == row.quantity && PDFMarkupsListHelper::isEqualInExcel(other.unit, row.unit);
            }
        });

        const TakeoffSheet& sheet = sheets[sheetIndex];
        return isOtherRowTaken || std::any_of(sheets.cbegin(), sheets.cend(), [&sheet](const TakeoffSheet& other)
        {
            return other.pageIndex == sheet.pageIndex && other.name != sheet.name && PDFMarkupsListHelper::isEqualInExcel(other.name, sheet.name);
        });
    };

    // Formula of the quantity of the row on the sheet and its value
    auto createQuantityCell = [&](const TakeoffRow& row, size_t sheetIndex)
    {
        const PDFInteger pageIndex = sheets[sheetIndex].pageIndex;
        QString criteria = QString("%1,%2,%3,%4,%5,%6").arg(getColumnRange(MarkupPage)).arg(pageIndex + 1)
                                                        .arg(getColumnRange(MarkupKind), PDFXlsxWorkbook::getExactCriterion(getKindName(row.kind)))
                                                        .arg(getColumnRange(MarkupItem), PDFXlsxWorkbook::getExactCriterion(row.label));
        if (hasSharedPages)
        {
            criteria = QString("%1,%2,%3").arg(getColumnRange(MarkupSheet), PDFXlsxWorkbook::getExactCriterion(sheets[sheetIndex].name), criteria);
        }
        QString formula;
        int style = PDFXlsxWorkbook::StyleNumber;
        if (hasMultiplier || needsExactFormula(row, sheetIndex))
        {
            // Quantities of the markups multiplied by their typical multipliers:
            // SUMPRODUCT of the conditions, the values and the multipliers. The texts
            // are compared by EXACT, the operator = ignores the case of the letters.
            QString conditions = QString("(%1=%2)*(%3=%4)*EXACT(%5,%6)").arg(getRowsRange(MarkupPage)).arg(pageIndex + 1)
                                                                 .arg(getRowsRange(MarkupKind), PDFXlsxWorkbook::quoteFormulaText(getKindName(row.kind)))
                                                                 .arg(getRowsRange(MarkupItem), PDFXlsxWorkbook::quoteFormulaText(row.label));
            if (hasSharedPages)
            {
                conditions = QString("EXACT(%1,%2)*%3").arg(getRowsRange(MarkupSheet), PDFXlsxWorkbook::quoteFormulaText(sheets[sheetIndex].name), conditions);
            }
            QString values;
            switch (row.quantity)
            {
                case TakeoffQuantity::Count:
                    conditions += QString("*(%1=\"\")*(%2=\"\")").arg(getRowsRange(MarkupLengthUnit), getRowsRange(MarkupAreaUnit));
                    style = PDFXlsxWorkbook::StyleInteger;
                    break;
                case TakeoffQuantity::Length:
                    conditions += QString("*EXACT(%1,%2)").arg(getRowsRange(MarkupLengthUnit), PDFXlsxWorkbook::quoteFormulaText(row.unit));
                    values = getRowsRange(MarkupLength);
                    break;
                case TakeoffQuantity::Area:
                    conditions += QString("*EXACT(%1,%2)").arg(getRowsRange(MarkupAreaUnit), PDFXlsxWorkbook::quoteFormulaText(row.unit));
                    values = getRowsRange(MarkupArea);
                    break;
                case TakeoffQuantity::Column:
                    if (isCheckColumn(row))
                    {
                        conditions += QString("*(%1=%2)").arg(getRowsRange(MarkupColumnCount + row.column), PDFXlsxWorkbook::quoteFormulaText(PDFTranslationContext::tr("Yes")));
                    }
                    else
                    {
                        values = getRowsRange(MarkupColumnCount + row.column);
                    }
                    break;
            }

            QStringList arguments = { conditions };
            if (!values.isEmpty())
            {
                arguments << values;
            }
            if (hasMultiplier)
            {
                arguments << getRowsRange(multiplierColumn);
            }
            formula = QString("SUMPRODUCT(%1)").arg(arguments.join(QChar(',')));
        }
        else switch (row.quantity)
        {
            case TakeoffQuantity::Count:
                formula = QString("COUNTIFS(%1)").arg(criteria);
                style = PDFXlsxWorkbook::StyleInteger;
                break;
            case TakeoffQuantity::Length:
                formula = QString("SUMIFS(%1,%2,%3,%4)").arg(getColumnRange(MarkupLength), criteria, getColumnRange(MarkupLengthUnit), PDFXlsxWorkbook::getExactCriterion(row.unit));
                break;
            case TakeoffQuantity::Area:
                formula = QString("SUMIFS(%1,%2,%3,%4)").arg(getColumnRange(MarkupArea), criteria, getColumnRange(MarkupAreaUnit), PDFXlsxWorkbook::getExactCriterion(row.unit));
                break;
            case TakeoffQuantity::Column:
                formula = isCheckColumn(row) ? QString("COUNTIFS(%1,%2,%3)").arg(criteria, getColumnRange(MarkupColumnCount + row.column), PDFXlsxWorkbook::getExactCriterion(PDFTranslationContext::tr("Yes")))
                                             : QString("SUMIFS(%1,%2)").arg(getColumnRange(MarkupColumnCount + row.column), criteria);
                break;
        }

        PDFReal value = 0.0;
        bool found = false;
        for (size_t i = 0; i < items.size(); ++i)
        {
            const PDFMarkupsListItem& item = items[i];
            if (itemSheets[i] == sheetIndex)
            {
                const std::vector<TakeoffRow> itemRows = getTakeoffRows(item);
                if (std::find(itemRows.cbegin(), itemRows.cend(), row) != itemRows.cend())
                {
                    value += getValue(item, row) * std::max(item.multiplier, 1);
                    found = true;
                }
            }
        }

        return std::make_pair(found ? Cell::createFormula(formula, value, style) : Cell(), value);
    };

    PDFXlsxWorkbook workbook;

    // Summary - items in the rows, sheets in the columns
    {
        std::vector<Row> rows;
        rows.push_back({ Cell::createText(title.trimmed().isEmpty() ? PDFTranslationContext::tr("Takeoff Summary")
                                                                    : PDFTranslationContext::tr("Takeoff Summary - %1").arg(title.trimmed()),
                                          PDFXlsxWorkbook::StyleTitle) });
        rows.push_back({ });

        Row header = { Cell::createText(PDFTranslationContext::tr("Item"), PDFXlsxWorkbook::StyleBold),
                       Cell::createText(getColumnTitle(ColumnKind), PDFXlsxWorkbook::StyleBold),
                       Cell::createText(PDFTranslationContext::tr("Quantity"), PDFXlsxWorkbook::StyleBold),
                       Cell::createText(PDFTranslationContext::tr("Unit"), PDFXlsxWorkbook::StyleBold) };
        for (const TakeoffSheet& sheet : sheets)
        {
            header.push_back(Cell::createText(sheet.name, PDFXlsxWorkbook::StyleBold));
        }
        header.push_back(Cell::createText(PDFTranslationContext::tr("Total"), PDFXlsxWorkbook::StyleBold));
        header.push_back(Cell::createText(PDFTranslationContext::tr("Named Cell"), PDFXlsxWorkbook::StyleBold));
        rows.push_back(std::move(header));

        // Each total is a named cell (LT_1_Count), the user's own sheets use the
        // names, so their formulas stay valid, when the rows of the summary move.
        // A row measured in points (a sheet without a scale) does not take the plain
        // name of a row, which has a real unit.
        QStringList usedNames;
        auto createDefinedName = [&usedNames, &takeoffRows](const TakeoffRow& takeoffRow, const QString& quantityName)
        {
            auto isUnscaled = [](const TakeoffRow& row)
            {
                return (row.quantity == TakeoffQuantity::Length && row.unit == PDFTranslationContext::tr("pt")) ||
                       (row.quantity == TakeoffQuantity::Area && row.unit == PDFTranslationContext::tr("sq pt"));
            };
            const bool isUnscaledDuplicate = isUnscaled(takeoffRow) &&
                                             std::any_of(takeoffRows.cbegin(), takeoffRows.cend(), [&](const TakeoffRow& other)
            {
                return other.label == takeoffRow.label && other.quantity == takeoffRow.quantity && !isUnscaled(other);
            });

            QStringList candidates = { takeoffRow.label + QChar('_') + quantityName,
                                             takeoffRow.label + QChar('_') + quantityName + QChar('_') + takeoffRow.unit,
                                             takeoffRow.label + QChar('_') + getKindName(takeoffRow.kind) + QChar('_') + quantityName + QChar('_') + takeoffRow.unit };
            if (isUnscaledDuplicate)
            {
                candidates.removeFirst();
            }

            QString name;
            for (const QString& candidate : candidates)
            {
                name = PDFXlsxWorkbook::sanitizeDefinedName(candidate);
                if (!usedNames.contains(name, Qt::CaseInsensitive))
                {
                    usedNames << name;
                    return name;
                }
            }

            const QString baseName = name;
            for (int i = 2; usedNames.contains(name, Qt::CaseInsensitive); ++i)
            {
                name = PDFXlsxWorkbook::sanitizeDefinedName(QString("%1_%2").arg(baseName).arg(i));
            }
            usedNames << name;
            return name;
        };

        const int firstSheetColumn = 4;
        const int lastSheetColumn = firstSheetColumn + int(sheets.size()) - 1;
        const int totalColumn = lastSheetColumn + 1;
        for (const TakeoffRow& takeoffRow : takeoffRows)
        {
            Row row = { Cell::createText(takeoffRow.label),
                        Cell::createText(getKindName(takeoffRow.kind)),
                        Cell::createText(getQuantityName(takeoffRow)),
                        Cell::createText(takeoffRow.unit) };

            PDFReal total = 0.0;
            for (size_t sheetIndex = 0; sheetIndex < sheets.size(); ++sheetIndex)
            {
                auto [cell, value] = createQuantityCell(takeoffRow, sheetIndex);
                row.push_back(std::move(cell));
                total += value;
            }

            const int rowIndex = int(rows.size());
            const int totalStyle = takeoffRow.quantity == TakeoffQuantity::Count ? PDFXlsxWorkbook::StyleInteger : PDFXlsxWorkbook::StyleBoldNumber;
            const QString totalFormula = sheets.empty() ? QStringLiteral("0")
                                                             : QString("SUM(%1:%2)").arg(PDFXlsxWorkbook::getCellReference(rowIndex, firstSheetColumn),
                                                                                         PDFXlsxWorkbook::getCellReference(rowIndex, lastSheetColumn));
            row.push_back(Cell::createFormula(totalFormula, total, totalStyle));

            const QString definedName = createDefinedName(takeoffRow, getQuantityName(takeoffRow));
            row.push_back(Cell::createText(definedName));
            workbook.addDefinedName(definedName, summarySheetName, rowIndex, totalColumn);
            rows.push_back(std::move(row));
        }

        std::vector<int> widths = { 24, 12, 10, 8 };
        widths.insert(widths.end(), sheets.size(), 14);
        widths.push_back(12);
        widths.push_back(24);
        workbook.addSheet(summarySheetName, std::move(rows), std::move(widths), 3);
    }

    // All markups
    auto createMarkupRows = [&customColumns, hasMultiplier](const PDFMarkupsListItems& markupItems)
    {
        std::vector<Row> rows;
        const QStringList titles = { getColumnTitle(ColumnSheet), PDFTranslationContext::tr("Page"), getColumnTitle(ColumnKind),
                                     PDFTranslationContext::tr("Item"), getColumnTitle(ColumnSubject), getColumnTitle(ColumnContents),
                                     PDFTranslationContext::tr("Length"), PDFTranslationContext::tr("Length Unit"),
                                     PDFTranslationContext::tr("Area"), PDFTranslationContext::tr("Area Unit"),
                                     PDFTranslationContext::tr("Angle"), PDFTranslationContext::tr("Scale"),
                                     getColumnTitle(ColumnStatus), PDFTranslationContext::tr("Status By"), getColumnTitle(ColumnAuthor),
                                     getColumnTitle(ColumnDate), PDFTranslationContext::tr("Color"), getColumnTitle(ColumnReplies) };
        Q_ASSERT(titles.size() == MarkupColumnCount);

        Row header;
        for (const QString& text : titles)
        {
            header.push_back(Cell::createText(text, PDFXlsxWorkbook::StyleBold));
        }
        if (customColumns)
        {
            for (const PDFMarkupColumn& column : *customColumns)
            {
                header.push_back(Cell::createText(PDFMarkupsListHelper::getColumnHeader(column), PDFXlsxWorkbook::StyleBold));
            }
        }
        if (hasMultiplier)
        {
            header.push_back(Cell::createText(PDFTranslationContext::tr("Multiplier"), PDFXlsxWorkbook::StyleBold));
        }
        rows.push_back(std::move(header));

        for (const PDFMarkupsListItem& item : markupItems)
        {
            auto createNumber = [](bool hasValue, PDFReal value) { return hasValue ? Cell::createNumber(value, PDFXlsxWorkbook::StyleNumber) : Cell(); };
            auto createOptionalText = [](bool hasValue, const QString& text) { return hasValue ? Cell::createText(text) : Cell(); };

            rows.push_back({ Cell::createText(item.sheet),
                             Cell::createNumber(PDFReal(item.pageIndex + 1)),
                             Cell::createText(getKindName(item.kind)),
                             Cell::createText(item.getLabel()),
                             Cell::createText(item.subject),
                             Cell::createText(item.contents),
                             createNumber(item.hasLength(), item.length),
                             createOptionalText(item.hasLength(), item.lengthUnit),
                             createNumber(item.hasArea(), item.area),
                             createOptionalText(item.hasArea(), item.areaUnit),
                             createNumber(item.hasAngle(), item.angle),
                             Cell::createText(item.scale),
                             Cell::createText(getStatusName(item.status)),
                             Cell::createText(item.statusAuthor),
                             Cell::createText(item.author),
                             Cell::createText(getCellText(item, ColumnDate)),
                             Cell::createText(item.color.isValid() ? item.color.name() : QString()),
                             Cell::createText(item.replies.join(QStringLiteral(" | "))) });

            if (customColumns)
            {
                Row& row = rows.back();
                for (size_t i = 0; i < customColumns->size(); ++i)
                {
                    const PDFMarkupColumn& column = (*customColumns)[i];
                    const PDFMarkupColumnValue* value = i < item.columnValues.size() ? &item.columnValues[i] : nullptr;
                    if (!value || !value->applies)
                    {
                        row.push_back(Cell());
                    }
                    else if (value->hasNumber() && column.type != PDFMarkupColumnType::Check)
                    {
                        row.push_back(Cell::createNumber(value->number, PDFXlsxWorkbook::StyleNumber));
                    }
                    else
                    {
                        row.push_back(value->text.isEmpty() ? Cell() : Cell::createText(value->text));
                    }
                }
            }
            if (hasMultiplier)
            {
                rows.back().push_back(Cell::createNumber(PDFReal(std::max(item.multiplier, 1)), PDFXlsxWorkbook::StyleInteger));
            }
        }
        return rows;
    };
    std::vector<int> markupWidths = { 18, 6, 10, 20, 16, 30, 10, 8, 10, 8, 8, 16, 10, 12, 12, 16, 9, 30 };
    markupWidths.insert(markupWidths.end(), size_t(customColumnCount), 14);
    if (hasMultiplier)
    {
        markupWidths.push_back(10);
    }
    workbook.addSheet(markupsSheetName, createMarkupRows(items), markupWidths, 1);

    // One sheet for each sheet of the plan set
    if (sheetTabs)
    {
        for (size_t sheetIndex = 0; sheetIndex < sheets.size(); ++sheetIndex)
        {
            const PDFInteger pageIndex = sheets[sheetIndex].pageIndex;
            const QString& sheetName = sheets[sheetIndex].name;

            std::vector<Row> rows;
            rows.push_back({ Cell::createText(sheetName, PDFXlsxWorkbook::StyleTitle) });
            rows.push_back({ });
            rows.push_back({ Cell::createText(PDFTranslationContext::tr("Item"), PDFXlsxWorkbook::StyleBold),
                             Cell::createText(getColumnTitle(ColumnKind), PDFXlsxWorkbook::StyleBold),
                             Cell::createText(PDFTranslationContext::tr("Quantity"), PDFXlsxWorkbook::StyleBold),
                             Cell::createText(PDFTranslationContext::tr("Unit"), PDFXlsxWorkbook::StyleBold),
                             Cell::createText(PDFTranslationContext::tr("Total"), PDFXlsxWorkbook::StyleBold) });

            for (const TakeoffRow& takeoffRow : takeoffRows)
            {
                auto [cell, value] = createQuantityCell(takeoffRow, sheetIndex);
                Q_UNUSED(value);
                if (cell.type != Cell::Type::Empty)
                {
                    rows.push_back({ Cell::createText(takeoffRow.label),
                                     Cell::createText(getKindName(takeoffRow.kind)),
                                     Cell::createText(getQuantityName(takeoffRow)),
                                     Cell::createText(takeoffRow.unit),
                                     std::move(cell) });
                }
            }

            rows.push_back({ });
            rows.push_back({ });

            PDFMarkupsListItems pageItems;
            for (size_t i = 0; i < items.size(); ++i)
            {
                if (itemSheets[i] == sheetIndex)
                {
                    pageItems.push_back(items[i]);
                }
            }
            for (Row& row : createMarkupRows(pageItems))
            {
                rows.push_back(std::move(row));
            }

            workbook.addSheet(sheetName.isEmpty() ? PDFTranslationContext::tr("Page %1").arg(pageIndex + 1) : sheetName, std::move(rows), markupWidths);
        }
    }

    return workbook;
}

}   // namespace pdf
