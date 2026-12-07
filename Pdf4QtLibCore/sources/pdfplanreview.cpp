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

#include "pdfplanreview.h"
#include "pdfredact.h"
#include "pdfdocumentbuilder.h"

#include <QHash>
#include <QSet>

#include <algorithm>
#include <map>
#include <numeric>

#include "pdfdbgheap.h"

namespace pdf
{

/// Helper functions of the plan review
class PDFPlanReviewHelper
{
public:
    PDFPlanReviewHelper() = delete;

    /// Expression of a sheet number without the boundaries
    static QString getSheetNumberPattern()
    {
        return QStringLiteral("[A-Z]{1,3}[-.]?\\d{1,3}(?:\\.\\d{1,2})?[A-Z]?");
    }

    /// Returns the size of the text of the rectangle (smaller side)
    static qreal getTextHeight(const QRectF& rectangle)
    {
        return qMax<qreal>(0.01, qMin(rectangle.width(), rectangle.height()));
    }

    /// Union of the sets
    static size_t findRoot(std::vector<size_t>& parents, size_t index)
    {
        while (parents[index] != index)
        {
            parents[index] = parents[parents[index]];
            index = parents[index];
        }
        return index;
    }

    /// Maximal count of the numbers skipped in a sequence, which are reported
    /// (a single tag P1000 among P1 to P20 is a typing error, not 980 missing poles)
    static constexpr PDFInteger MAXIMAL_SKIPPED = 200;
};

QString PDFPlanReview::getSheetKey(const QString& number)
{
    QString key = number.toUpper();
    key.remove(QChar('-'));
    key.remove(QChar(' '));
    return key;
}

QRegularExpression PDFPlanReview::getReferenceExpression()
{
    const QString sheet = PDFPlanReviewHelper::getSheetNumberPattern();
    const QString sheetWord = QStringLiteral("(?i:SHEETS?|SHTS?\\.?|DWGS?\\.?|DRAWINGS?)");
    const QString number = QStringLiteral("(?:\\s*(?i:NO\\.?|#))?\\s*:?\\s*");
    const QString prefix = QStringLiteral("(?i:SEE|REFER\\s+TO|REF\\.?|CONT(?:INUED|\\.)?\\s+ON|MATCH\\s*LINE(?:\\s*[-:,])?(?:\\s*SEE)?)\\s*(?:%1%2)?").arg(sheetWord, number);
    const QString pattern = QStringLiteral("(?<![A-Za-z0-9])(?:%1|%2%3|\\d{1,2}\\s*/\\s*)(?<![A-Za-z0-9])%4(?:\\s*(?:,|&|(?i:AND))\\s*%4)*(?![A-Za-z0-9]|[-.]\\d)")
                                .arg(prefix, sheetWord, number, sheet);
    return QRegularExpression(pattern);
}

QStringList PDFPlanReview::getSetSheetNumbers(const PDFSheetLinks::Sheets& sheets, const QStringList& sheetNames)
{
    QStringList numbers;
    for (const PDFSheetLinks::Sheet& sheet : sheets)
    {
        if (!sheet.number.isEmpty() && !numbers.contains(sheet.number))
        {
            numbers << sheet.number;
        }
    }

    const QRegularExpression expression = PDFSheetLinks::getSheetNumberExpression();
    for (const QString& name : sheetNames)
    {
        QRegularExpressionMatchIterator iterator = expression.globalMatch(name);
        while (iterator.hasNext())
        {
            const QString number = iterator.next().captured();
            if (!numbers.contains(number))
            {
                numbers << number;
            }
        }
    }

    return numbers;
}

PDFPlanReviewIssues PDFPlanReview::findMissingSheets(const PDFTextLayoutStorage& storage, const QStringList& setSheetNumbers)
{
    PDFPlanReviewIssues issues;

    QSet<QString> setKeys;
    for (const QString& number : setSheetNumbers)
    {
        setKeys.insert(getSheetKey(number));
    }

    const QRegularExpression sheetExpression(QStringLiteral("(?<![A-Za-z0-9])(?<![A-Za-z0-9][-.])%1(?![A-Za-z0-9]|[-.]\\d)").arg(PDFPlanReviewHelper::getSheetNumberPattern()));
    for (const PDFRedactSearch::Match& match : PDFRedactSearch::find(storage, getReferenceExpression()))
    {
        const QRectF rectangle = match.getBoundingRect();
        if (!rectangle.isValid())
        {
            continue;
        }

        // Keywords and the number of a detail callout are not sheet numbers
        QString matched = match.matched.simplified();
        const qsizetype slash = matched.indexOf(QChar('/'));
        if (slash >= 0 && slash <= 3)
        {
            matched = matched.mid(slash + 1);
        }

        QRegularExpressionMatchIterator iterator = sheetExpression.globalMatch(matched);
        while (iterator.hasNext())
        {
            const QString number = iterator.next().captured();
            if (setKeys.contains(getSheetKey(number)))
            {
                continue;
            }

            const bool isDuplicate = std::any_of(issues.cbegin(), issues.cend(), [&](const PDFPlanReviewIssue& issue)
            {
                return issue.pageIndex == match.pageIndex && issue.text == number && issue.rectangle == rectangle;
            });
            if (isDuplicate)
            {
                continue;
            }

            PDFPlanReviewIssue issue;
            issue.kind = PDFPlanReviewIssue::Kind::MissingSheet;
            issue.pageIndex = match.pageIndex;
            issue.rectangle = rectangle;
            issue.text = number;
            issue.description = PDFTranslationContext::tr("Sheet %1 is referenced (\"%2\"), but it is not in the set.").arg(number, match.matched.simplified());
            issues.push_back(std::move(issue));
        }
    }

    return issues;
}

void PDFPlanReview::addNumberIssues(PDFPlanReviewIssues& issues,
                                    std::vector<NumberedItem> items,
                                    PDFInteger start,
                                    PDFInteger step,
                                    bool duplicates,
                                    bool skipped,
                                    const std::function<QString(PDFInteger)>& formatLabel)
{
    if (items.empty())
    {
        return;
    }

    step = qMax<PDFInteger>(1, step);
    std::stable_sort(items.begin(), items.end(), [](const NumberedItem& l, const NumberedItem& r) { return l.number < r.number; });

    if (duplicates)
    {
        for (size_t i = 0; i < items.size();)
        {
            size_t j = i + 1;
            while (j < items.size() && items[j].number == items[i].number)
            {
                ++j;
            }

            if (j - i > 1)
            {
                const QString label = formatLabel(items[i].number);
                for (size_t k = i; k < j; ++k)
                {
                    PDFPlanReviewIssue issue;
                    issue.kind = PDFPlanReviewIssue::Kind::DuplicateTag;
                    issue.pageIndex = items[k].pageIndex;
                    issue.rectangle = items[k].rectangle;
                    issue.text = label;
                    issue.annotation = items[k].annotation;
                    issue.description = PDFTranslationContext::tr("Tag %1 is used %2 times.").arg(label).arg(j - i);
                    issues.push_back(std::move(issue));
                }
            }
            i = j;
        }
    }

    if (skipped)
    {
        // Numbers of the sequence from its start (or from the lowest tag, if it is
        // lower) to the highest tag, which have no tag
        const PDFInteger first = qMin(start, items.front().number);
        const PDFInteger last = items.back().number;
        if ((last - first) / step > PDFPlanReviewHelper::MAXIMAL_SKIPPED + PDFInteger(items.size()))
        {
            return;
        }

        QSet<PDFInteger> used;
        for (const NumberedItem& item : items)
        {
            used.insert(item.number);
        }

        PDFInteger gapStart = -1;
        PDFInteger gapEnd = -1;
        auto addGap = [&]()
        {
            // The gap is shown at the tag before it (or the first tag)
            const NumberedItem* before = &items.front();
            for (const NumberedItem& item : items)
            {
                if (item.number < gapStart)
                {
                    before = &item;
                }
            }

            const QString text = gapStart == gapEnd ? formatLabel(gapStart) : PDFTranslationContext::tr("%1 to %2").arg(formatLabel(gapStart), formatLabel(gapEnd));
            PDFPlanReviewIssue issue;
            issue.kind = PDFPlanReviewIssue::Kind::SkippedTag;
            issue.pageIndex = before->pageIndex;
            issue.rectangle = before->rectangle;
            issue.text = text;
            issue.annotation = before->annotation;
            issue.description = gapStart == gapEnd ? PDFTranslationContext::tr("Tag %1 is missing (skipped after %2).").arg(text, formatLabel(before->number))
                                                   : PDFTranslationContext::tr("Tags %1 are missing (skipped after %2).").arg(text, formatLabel(before->number));
            if (before->number > gapEnd)
            {
                issue.description = gapStart == gapEnd ? PDFTranslationContext::tr("Tag %1 is missing (the tags start at %2).").arg(text, formatLabel(before->number))
                                                       : PDFTranslationContext::tr("Tags %1 are missing (the tags start at %2).").arg(text, formatLabel(before->number));
            }
            issues.push_back(std::move(issue));
        };

        bool inGap = false;
        for (PDFInteger number = first; number <= last; number += step)
        {
            if (!used.contains(number))
            {
                if (!inGap)
                {
                    gapStart = number;
                    inGap = true;
                }
                gapEnd = number;
            }
            else if (inGap)
            {
                addGap();
                inGap = false;
            }
        }
    }
}

PDFPlanReviewIssues PDFPlanReview::checkSequenceTags(const PDFDocument* document, const PDFSequences& sequences, bool duplicates, bool skipped)
{
    PDFPlanReviewIssues issues;
    if (!document)
    {
        return issues;
    }

    struct SequenceTags
    {
        QString label;  ///< Label of the first tag (prefix of an unknown sequence)
        std::vector<NumberedItem> items;
    };

    // Tags of all sequences, in the order of their first appearance
    std::vector<QString> order;
    std::map<QString, SequenceTags> tagsOfSequences;

    const PDFCatalog* catalog = document->getCatalog();
    PDFDocumentDataLoaderDecorator loader(document);
    for (size_t i = 0; i < catalog->getPageCount(); ++i)
    {
        const PDFPage* page = catalog->getPage(i);
        if (!page)
        {
            continue;
        }

        for (const PDFObjectReference& annotationReference : page->getAnnotations())
        {
            const PDFDictionary* dictionary = document->getDictionaryFromObject(document->getObjectByReference(annotationReference));
            const PDFDictionary* sequenceDictionary = dictionary ? document->getDictionaryFromObject(dictionary->get(PDFSequenceLibrary::SEQUENCE_KEY)) : nullptr;
            if (!sequenceDictionary)
            {
                continue;
            }

            const QString id = loader.readTextStringFromDictionary(sequenceDictionary, "Id", QString());
            if (id.isEmpty())
            {
                continue;
            }

            auto it = tagsOfSequences.find(id);
            if (it == tagsOfSequences.end())
            {
                order.push_back(id);
                it = tagsOfSequences.emplace(id, SequenceTags()).first;
                it->second.label = loader.readTextStringFromDictionary(dictionary, "Contents", QString()).trimmed();
            }

            NumberedItem item;
            item.pageIndex = PDFInteger(i);
            item.number = loader.readIntegerFromDictionary(sequenceDictionary, "N", 0);
            item.rectangle = loader.readRectangle(dictionary->get("Rect"), QRectF()).normalized();
            item.annotation = annotationReference;
            it->second.items.push_back(item);
        }
    }

    for (const QString& id : order)
    {
        const SequenceTags& tags = tagsOfSequences[id];
        auto sequenceIt = std::find_if(sequences.cbegin(), sequences.cend(), [&id](const PDFSequence& sequence) { return sequence.id == id; });

        PDFSequence sequence;
        std::function<QString(PDFInteger)> formatLabel;
        if (sequenceIt != sequences.cend())
        {
            sequence = *sequenceIt;
            formatLabel = [sequence](PDFInteger number) { return PDFSequenceLibrary::getLabel(sequence, number); };
        }
        else
        {
            // Sequence of another user: decimal numbers after the prefix of its first tag
            QString prefix = tags.label;
            while (!prefix.isEmpty() && prefix.back().isDigit())
            {
                prefix.chop(1);
            }
            sequence.start = 1;
            sequence.step = 1;
            sequence.scope = PDFSequence::Scope::Document;
            formatLabel = [prefix](PDFInteger number) { return prefix + QString::number(number); };
        }

        if (sequence.scope == PDFSequence::Scope::Page)
        {
            std::map<PDFInteger, std::vector<NumberedItem>> itemsOfPages;
            for (const NumberedItem& item : tags.items)
            {
                itemsOfPages[item.pageIndex].push_back(item);
            }

            for (auto& item : itemsOfPages)
            {
                addNumberIssues(issues, std::move(item.second), sequence.start, sequence.step, duplicates, skipped, formatLabel);
            }
        }
        else
        {
            addNumberIssues(issues, tags.items, sequence.start, sequence.step, duplicates, skipped, formatLabel);
        }
    }

    return issues;
}

QRegularExpression PDFPlanReview::getTextTagExpression(const QStringList& prefixes)
{
    QStringList escaped;
    for (const QString& prefix : prefixes)
    {
        QString trimmed = prefix.trimmed().toUpper();
        while (trimmed.endsWith(QChar('-')))
        {
            trimmed.chop(1);
        }

        if (!trimmed.isEmpty() && !escaped.contains(QRegularExpression::escape(trimmed)))
        {
            escaped << QRegularExpression::escape(trimmed);
        }
    }

    if (escaped.isEmpty())
    {
        return QRegularExpression();
    }

    // Longer prefixes first, so POLE is not matched as P
    std::sort(escaped.begin(), escaped.end(), [](const QString& l, const QString& r) { return l.length() > r.length(); });
    return QRegularExpression(QStringLiteral("(?<![A-Za-z0-9])(?<![A-Za-z0-9][-.])(%1)[-]?(\\d{1,4})(?![A-Za-z0-9]|[-.]\\d)").arg(escaped.join(QChar('|'))));
}

PDFPlanReviewTextTags PDFPlanReview::findTextTags(const PDFTextLayoutStorage& storage, const QStringList& prefixes)
{
    PDFPlanReviewTextTags tags;

    const QRegularExpression expression = getTextTagExpression(prefixes);
    if (expression.pattern().isEmpty())
    {
        return tags;
    }

    for (const PDFRedactSearch::Match& match : PDFRedactSearch::find(storage, expression))
    {
        const QRegularExpressionMatch tagMatch = expression.match(match.matched.trimmed());
        const QRectF rectangle = match.getBoundingRect();
        if (!tagMatch.hasMatch() || !rectangle.isValid())
        {
            continue;
        }

        PDFPlanReviewTextTag tag;
        tag.pageIndex = match.pageIndex;
        tag.text = tagMatch.captured();
        tag.prefix = tagMatch.captured(1);
        tag.number = tagMatch.captured(2).toLongLong();
        tag.rectangle = rectangle;
        tags.push_back(std::move(tag));
    }

    // Tags in the columns of a table (pole schedule) are not the plan
    PDFPlanReviewTextTags result;
    for (size_t i = 0; i < tags.size();)
    {
        size_t j = i;
        std::vector<QRectF> rectangles;
        while (j < tags.size() && tags[j].pageIndex == tags[i].pageIndex)
        {
            rectangles.push_back(tags[j].rectangle);
            ++j;
        }

        const std::vector<bool> inTable = findTableColumns(rectangles);
        for (size_t k = i; k < j; ++k)
        {
            if (!inTable[k - i])
            {
                result.push_back(tags[k]);
            }
        }
        i = j;
    }

    return result;
}

PDFPlanReviewIssues PDFPlanReview::checkTextTags(const PDFPlanReviewTextTags& tags, bool perSheet, bool duplicates, bool skipped)
{
    PDFPlanReviewIssues issues;

    std::vector<std::pair<PDFInteger, QString>> order;
    std::map<std::pair<PDFInteger, QString>, std::vector<NumberedItem>> groups;
    for (const PDFPlanReviewTextTag& tag : tags)
    {
        const std::pair<PDFInteger, QString> key(perSheet ? tag.pageIndex : -1, tag.prefix);
        auto it = groups.find(key);
        if (it == groups.end())
        {
            order.push_back(key);
            it = groups.emplace(key, std::vector<NumberedItem>()).first;
        }

        NumberedItem item;
        item.pageIndex = tag.pageIndex;
        item.number = tag.number;
        item.rectangle = tag.rectangle;
        it->second.push_back(item);
    }

    for (const auto& key : order)
    {
        const QString prefix = key.second;
        std::vector<NumberedItem>& items = groups[key];
        const PDFInteger lowest = std::min_element(items.cbegin(), items.cend(), [](const NumberedItem& l, const NumberedItem& r) { return l.number < r.number; })->number;
        addNumberIssues(issues, std::move(items), qMin<PDFInteger>(1, lowest), 1, duplicates, skipped, [prefix](PDFInteger number) { return prefix + QString::number(number); });
    }

    return issues;
}

std::vector<bool> PDFPlanReview::findTableColumns(const std::vector<QRectF>& rectangles)
{
    const size_t count = rectangles.size();
    std::vector<bool> result(count, false);

    std::vector<size_t> parents(count);
    std::iota(parents.begin(), parents.end(), 0);

    for (size_t i = 0; i < count; ++i)
    {
        const QRectF& a = rectangles[i];
        const qreal heightA = PDFPlanReviewHelper::getTextHeight(a);
        for (size_t j = i + 1; j < count; ++j)
        {
            const QRectF& b = rectangles[j];
            const qreal heightB = PDFPlanReviewHelper::getTextHeight(b);
            const qreal minimalHeight = qMin(heightA, heightB);
            const qreal maximalHeight = qMax(heightA, heightB);
            if (maximalHeight > 1.5 * minimalHeight)
            {
                continue;
            }

            // Stacked above each other (not on the same line), at most three heights apart
            const qreal verticalDistance = qAbs(a.center().y() - b.center().y());
            if (verticalDistance < 0.6 * minimalHeight || verticalDistance > 3.5 * maximalHeight)
            {
                continue;
            }

            // Aligned left, centered or aligned right
            const qreal tolerance = 0.5 * minimalHeight;
            const bool isAligned = qAbs(a.left() - b.left()) < tolerance ||
                                   qAbs(a.center().x() - b.center().x()) < tolerance ||
                                   qAbs(a.right() - b.right()) < tolerance;
            if (isAligned)
            {
                parents[PDFPlanReviewHelper::findRoot(parents, i)] = PDFPlanReviewHelper::findRoot(parents, j);
            }
        }
    }

    std::vector<size_t> sizes(count, 0);
    for (size_t i = 0; i < count; ++i)
    {
        ++sizes[PDFPlanReviewHelper::findRoot(parents, i)];
    }

    for (size_t i = 0; i < count; ++i)
    {
        result[i] = sizes[PDFPlanReviewHelper::findRoot(parents, i)] >= 3;
    }

    return result;
}

std::vector<std::pair<PDFObjectReference, PDFObjectReference>> PDFPlanReview::getCloudAnnotations(const PDFDocument* document)
{
    std::vector<std::pair<PDFObjectReference, PDFObjectReference>> annotations;
    if (!document)
    {
        return annotations;
    }

    const PDFCatalog* catalog = document->getCatalog();
    for (size_t pageIndex = 0; pageIndex < catalog->getPageCount(); ++pageIndex)
    {
        const PDFPage* page = catalog->getPage(pageIndex);
        if (!page)
        {
            continue;
        }

        for (const PDFObjectReference& annotationReference : page->getAnnotations())
        {
            const PDFDictionary* dictionary = document->getDictionaryFromObject(document->getObjectByReference(annotationReference));
            if (dictionary && dictionary->hasKey(REVIEW_CLOUD_KEY))
            {
                annotations.emplace_back(page->getPageReference(), annotationReference);
            }
        }
    }

    return annotations;
}

int PDFPlanReview::createClouds(PDFDocumentBuilder* builder, const PDFDocument* document, const PDFPlanReviewIssues& issues, const QString& author)
{
    const PDFCatalog* catalog = document->getCatalog();
    PDFDocumentDataLoaderDecorator loader(document);

    // Clouds of an earlier review are not created again
    struct ExistingCloud
    {
        PDFInteger pageIndex = -1;
        QRectF rectangle;
        QString contents;
    };
    std::vector<ExistingCloud> existingClouds;
    for (size_t pageIndex = 0; pageIndex < catalog->getPageCount(); ++pageIndex)
    {
        const PDFPage* page = catalog->getPage(pageIndex);
        if (!page)
        {
            continue;
        }

        for (const PDFObjectReference& annotationReference : page->getAnnotations())
        {
            const PDFDictionary* dictionary = document->getDictionaryFromObject(document->getObjectByReference(annotationReference));
            if (dictionary && dictionary->hasKey(REVIEW_CLOUD_KEY))
            {
                ExistingCloud cloud;
                cloud.pageIndex = PDFInteger(pageIndex);
                cloud.rectangle = loader.readRectangle(dictionary->get("Rect"), QRectF()).normalized();
                cloud.contents = loader.readTextStringFromDictionary(dictionary, "Contents", QString());
                existingClouds.push_back(cloud);
            }
        }
    }

    int count = 0;
    for (const PDFPlanReviewIssue& issue : issues)
    {
        const PDFPage* page = catalog->getPage(issue.pageIndex);
        if (!page || !issue.rectangle.isValid())
        {
            continue;
        }

        // Margin around the item, so the cloud does not cover it, and a minimal size
        const qreal height = PDFPlanReviewHelper::getTextHeight(issue.rectangle);
        const qreal margin = qBound<qreal>(4.0, 0.5 * height, 36.0);
        QRectF rectangle = issue.rectangle.normalized().adjusted(-margin, -margin, margin, margin);
        const qreal minimalSize = 18.0;
        if (rectangle.width() < minimalSize)
        {
            rectangle.adjust(-(minimalSize - rectangle.width()) * 0.5, 0.0, (minimalSize - rectangle.width()) * 0.5, 0.0);
        }
        if (rectangle.height() < minimalSize)
        {
            rectangle.adjust(0.0, -(minimalSize - rectangle.height()) * 0.5, 0.0, (minimalSize - rectangle.height()) * 0.5);
        }

        const bool exists = std::any_of(existingClouds.cbegin(), existingClouds.cend(), [&](const ExistingCloud& cloud)
        {
            const QRectF intersection = cloud.rectangle.intersected(rectangle);
            return cloud.pageIndex == issue.pageIndex && cloud.contents == issue.description && intersection.isValid() &&
                   intersection.width() * intersection.height() > 0.5 * rectangle.width() * rectangle.height();
        });
        if (exists)
        {
            continue;
        }

        const PDFObjectReference annotation = builder->createAnnotationSquare(page->getPageReference(), rectangle, 1.5, QColor(), QColor(220, 0, 0), author, getCloudSubject(), issue.description);
        builder->setAnnotationCloudyBorder(annotation, 1.0);

        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem(REVIEW_CLOUD_KEY);
        factory << PDFInteger(issue.kind);
        factory.endDictionaryItem();
        factory.endDictionary();
        builder->mergeTo(annotation, factory.takeObject());
        builder->updateAnnotationAppearanceStreams(annotation);

        ExistingCloud cloud;
        cloud.pageIndex = issue.pageIndex;
        cloud.rectangle = rectangle;
        cloud.contents = issue.description;
        existingClouds.push_back(cloud);
        ++count;
    }

    return count;
}

int PDFPlanReview::removeClouds(PDFDocumentBuilder* builder, const PDFDocument* document)
{
    const auto annotations = getCloudAnnotations(document);
    for (const auto& item : annotations)
    {
        builder->removeAnnotation(item.first, item.second);
    }
    return int(annotations.size());
}

int PDFPlanReview::getCloudCount(const PDFDocument* document)
{
    return int(getCloudAnnotations(document).size());
}

QString PDFPlanReview::getKindName(PDFPlanReviewIssue::Kind kind)
{
    switch (kind)
    {
        case PDFPlanReviewIssue::Kind::MissingSheet:
            return PDFTranslationContext::tr("Sheet not in set");
        case PDFPlanReviewIssue::Kind::DuplicateTag:
            return PDFTranslationContext::tr("Duplicate tag");
        case PDFPlanReviewIssue::Kind::SkippedTag:
            return PDFTranslationContext::tr("Skipped number");
        case PDFPlanReviewIssue::Kind::UncountedTag:
            return PDFTranslationContext::tr("Tag not counted");
        case PDFPlanReviewIssue::Kind::UncountedSheet:
            return PDFTranslationContext::tr("Sheet not counted");
        case PDFPlanReviewIssue::Kind::MarkerTagMismatch:
            return PDFTranslationContext::tr("Marker and tag differ");
    }

    return QString();
}

QString PDFPlanReview::getCloudSubject()
{
    return PDFTranslationContext::tr("Plan Review");
}

PDFPlanReviewIssues PDFPlanReview::sortIssues(PDFPlanReviewIssues issues)
{
    std::stable_sort(issues.begin(), issues.end(), [](const PDFPlanReviewIssue& l, const PDFPlanReviewIssue& r)
    {
        if (l.pageIndex != r.pageIndex)
        {
            return l.pageIndex < r.pageIndex;
        }
        if (l.kind != r.kind)
        {
            return int(l.kind) < int(r.kind);
        }
        // From the top of the page (the y axis of the page points up)
        if (!qFuzzyCompare(l.rectangle.center().y(), r.rectangle.center().y()))
        {
            return l.rectangle.center().y() > r.rectangle.center().y();
        }
        return l.rectangle.center().x() < r.rectangle.center().x();
    });
    return issues;
}

QString PDFPlanReview::getSheetName(const QStringList& sheetNames, PDFInteger pageIndex)
{
    if (pageIndex >= 0 && pageIndex < sheetNames.size() && !sheetNames[pageIndex].isEmpty())
    {
        return sheetNames[pageIndex];
    }
    return PDFTranslationContext::tr("Page %1").arg(pageIndex + 1);
}

std::vector<QStringList> PDFPlanReview::createTable(const PDFPlanReviewIssues& issues, const QStringList& sheetNames)
{
    std::vector<QStringList> table;
    table.push_back({ PDFTranslationContext::tr("Sheet"), PDFTranslationContext::tr("Check"), PDFTranslationContext::tr("Item"), PDFTranslationContext::tr("Problem") });
    for (const PDFPlanReviewIssue& issue : issues)
    {
        table.push_back({ getSheetName(sheetNames, issue.pageIndex), getKindName(issue.kind), issue.text, issue.description });
    }
    return table;
}

}   // namespace pdf
