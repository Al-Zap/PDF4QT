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


#include "pdfpolecounts.h"
#include "pdfestimate.h"
#include "pdftakeoffitems.h"
#include "pdfutils.h"

#include <QLineF>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <map>

namespace pdf
{

/// Helper functions of the counts of the poles
class PDFPoleCountsHelper
{
public:
    PDFPoleCountsHelper() = delete;

    /// Returns the numeric value of the property of the markup (NaN, if the markup doesn't have it)
    static PDFReal getNumber(const PDFTakeoffFormulaContext& context, const char* name);

    /// Normalized fixture type (case, spaces, dashes and dots ignored)
    static QString normalizeType(const QString& type);

    /// Marker of a pole or of a head with its position
    struct Marker
    {
        const PDFMarkupsListItem* markup = nullptr;
        PDFReal heads = 0.0;
        int headsMarked = 0;
    };
};

PDFReal PDFPoleCountsHelper::getNumber(const PDFTakeoffFormulaContext& context, const char* name)
{
    bool found = false;
    const PDFTakeoffFormulaContext::Value value = context.getPropertyValue(QString::fromLatin1(name), found);
    PDFReal number = 0.0;
    if (!found || !value.toNumber(number) || !std::isfinite(number))
    {
        return qQNaN();
    }
    return number;
}

QString PDFPoleCountsHelper::normalizeType(const QString& type)
{
    QString result = type.toUpper();
    result.remove(QRegularExpression(QStringLiteral("[\\s\\-\\.]")));
    return result;
}

const PDFPoleCountRow* PDFPoleCounts::findRow(const QString& label) const
{
    auto it = std::find_if(rows.cbegin(), rows.cend(), [&label](const PDFPoleCountRow& row) { return row.label.compare(label, Qt::CaseInsensitive) == 0; });
    return it != rows.cend() ? &*it : nullptr;
}

PDFPoleCounts PDFPoleCounts::calculate(const PDFMarkupsListItems& markups)
{
    PDFPoleCounts result;
    std::map<QString, PDFPoleCountRow> rows;
    std::vector<PDFPoleCountsHelper::Marker> poleMarkers;
    std::vector<PDFPoleCountsHelper::Marker> headMarkers;

    for (const PDFMarkupsListItem& markup : markups)
    {
        if (markup.kind != PDFMarkupKind::Count || !PDFEstimator::isPriced(markup))
        {
            continue;
        }

        const PDFTakeoffFormulaContext context(markup);
        const PDFReal polesValue = PDFPoleCountsHelper::getNumber(context, POLES_PROPERTY);
        const PDFReal basesValue = PDFPoleCountsHelper::getNumber(context, BASES_PROPERTY);
        const PDFReal headsValue = PDFPoleCountsHelper::getNumber(context, HEADS_PROPERTY);
        const bool isPole = !std::isnan(polesValue) && polesValue > 0.0;
        const bool isPlainFixture = markup.takeoffItemId.isEmpty() && markup.takeoffProperties.empty();

        PDFReal poles = 0.0;
        PDFReal heads = 0.0;
        PDFReal bases = 0.0;
        if (isPole)
        {
            poles = polesValue;
            heads = std::isnan(headsValue) ? 1.0 : std::max(headsValue, 0.0);
            bases = std::isnan(basesValue) ? poles : std::max(basesValue, 0.0);
        }
        else
        {
            heads = std::isnan(headsValue) ? (isPlainFixture ? 1.0 : 0.0) : std::max(headsValue, 0.0);
            bases = std::isnan(basesValue) ? 0.0 : std::max(basesValue, 0.0);
        }

        if (!isPole && heads <= 0.0 && bases <= 0.0)
        {
            // Handholes, panels and other counts are no poles and no heads
            continue;
        }

        const int multiplier = std::max(markup.multiplier, 1);
        const QString label = markup.getLabel();
        PDFPoleCountRow& row = rows[label];
        row.label = label;
        row.isPole = row.isPole || isPole;
        row.markups += multiplier;
        row.poles += poles * multiplier;
        row.bases += bases * multiplier;
        row.heads += heads * multiplier;

        result.poles += poles * multiplier;
        result.bases += bases * multiplier;
        if (isPole)
        {
            result.poleHeads += heads * multiplier;
            poleMarkers.push_back({ &markup, heads, 0 });
        }
        else
        {
            result.fixtureHeads += heads * multiplier;
            if (heads > 0.0)
            {
                headMarkers.push_back({ &markup, heads, 0 });
            }
        }
    }

    // Head markers at the poles (each head belongs to the nearest pole)
    for (const PDFPoleCountsHelper::Marker& head : headMarkers)
    {
        const QPointF headCenter = head.markup->rectangle.center();
        PDFPoleCountsHelper::Marker* nearestPole = nullptr;
        PDFReal nearestDistance = 0.0;
        for (PDFPoleCountsHelper::Marker& pole : poleMarkers)
        {
            if (pole.markup->pageIndex != head.markup->pageIndex)
            {
                continue;
            }

            const QRectF& poleRectangle = pole.markup->rectangle;
            const QRectF& headRectangle = head.markup->rectangle;
            const PDFReal size = std::max({ poleRectangle.width(), poleRectangle.height(), headRectangle.width(), headRectangle.height() });
            const PDFReal distance = QLineF(poleRectangle.center(), headCenter).length();
            if (distance <= size && (!nearestPole || distance < nearestDistance))
            {
                nearestPole = &pole;
                nearestDistance = distance;
            }
        }

        if (nearestPole)
        {
            nearestPole->headsMarked += int(std::lround(head.heads));
            result.headsAtPoles += head.heads;
        }
    }

    for (const PDFPoleCountsHelper::Marker& pole : poleMarkers)
    {
        if (pole.headsMarked == 0)
        {
            continue;
        }

        ++result.polesWithMarkedHeads;
        const int heads = int(std::lround(pole.heads));
        if (pole.headsMarked != heads)
        {
            PDFPoleCountIssue issue;
            issue.pageIndex = pole.markup->pageIndex;
            issue.annotation = pole.markup->annotation;
            issue.sheet = pole.markup->sheet;
            issue.label = pole.markup->getLabel();
            issue.message = pole.headsMarked > heads ? PDFTranslationContext::tr("%1 has %n head(s), but %2 heads are marked at it - a twin-arm pole? Set its Heads to %2.", nullptr, heads).arg(issue.label).arg(pole.headsMarked)
                                                     : PDFTranslationContext::tr("%1 has %n head(s), but only %2 head(s) are marked at it.", nullptr, heads).arg(issue.label).arg(pole.headsMarked);
            result.issues.push_back(std::move(issue));
        }
    }

    // Poles without a base, bases without a pole
    if (result.poles > 0.0 && std::abs(result.bases - result.poles) > 0.5)
    {
        const PDFReal bollardBases = [&rows]()
        {
            PDFReal sum = 0.0;
            for (const auto& [label, row] : rows)
            {
                if (!row.isPole)
                {
                    sum += row.bases;
                }
            }
            return sum;
        }();

        if (std::abs(result.bases - bollardBases - result.poles) > 0.5)
        {
            PDFPoleCountIssue issue;
            issue.message = PDFTranslationContext::tr("%1 poles, but %2 pole bases.").arg(PDFMarkupsList::formatValue(result.poles), PDFMarkupsList::formatValue(result.bases - bollardBases));
            result.issues.push_back(std::move(issue));
        }
    }

    for (auto& [label, row] : rows)
    {
        result.rows.push_back(std::move(row));
    }
    std::stable_sort(result.rows.begin(), result.rows.end(), [](const PDFPoleCountRow& left, const PDFPoleCountRow& right)
    {
        if (left.isPole != right.isPole)
        {
            return left.isPole;
        }
        return PDFStringUtils::isNaturallyLess(left.label, right.label);
    });

    return result;
}

int PDFPoleCounts::getHeadsFromDescription(const QString& description)
{
    const QString text = description.toUpper();

    // "2 @ 180", "(2) @ 90", "4@90"
    static const QRegularExpression atExpression(QStringLiteral("\\(?\\b([2-4])\\)?\\s*@\\s*(90|120|180)\\b"));
    const QRegularExpressionMatch atMatch = atExpression.match(text);
    if (atMatch.hasMatch())
    {
        return atMatch.captured(1).toInt();
    }

    // D180, T90, Q90 of the mounting configurations
    static const QRegularExpression configurationExpression(QStringLiteral("\\b(D180|D90|T90|T120|Q90|2-?180|2-?90|3-?90|3-?120|4-?90)\\b"));
    const QRegularExpressionMatch configurationMatch = configurationExpression.match(text);
    if (configurationMatch.hasMatch())
    {
        const QString configuration = configurationMatch.captured(1);
        if (configuration.startsWith('D') || configuration.startsWith('2'))
        {
            return 2;
        }
        if (configuration.startsWith('T') || configuration.startsWith('3'))
        {
            return 3;
        }
        return 4;
    }

    static const QRegularExpression quadExpression(QStringLiteral("\\bQUAD\\b|\\bFOUR\\s+HEADS?\\b|\\b4\\s*-?\\s*HEADS?\\b"));
    if (quadExpression.match(text).hasMatch())
    {
        return 4;
    }

    static const QRegularExpression tripleExpression(QStringLiteral("\\bTRIPLE\\b|\\bTHREE\\s+HEADS?\\b|\\b3\\s*-?\\s*HEADS?\\b"));
    if (tripleExpression.match(text).hasMatch())
    {
        return 3;
    }

    static const QRegularExpression twinExpression(QStringLiteral("\\bTWIN\\b|\\bDOUBLE\\b|\\bDUAL\\b|\\bBACK[\\s\\-]+TO[\\s\\-]+BACK\\b|\\bB2B\\b|\\bTWO\\s+HEADS?\\b|\\b2\\s*-?\\s*HEADS?\\b|\\(2\\)\\s*HEADS?\\b|\\(2\\)\\s*FIXTURES?\\b"));
    if (twinExpression.match(text).hasMatch())
    {
        return 2;
    }

    return 0;
}

void PDFPoleCounts::compareWithSchedule(const std::vector<std::pair<QString, PDFReal>>& schedule)
{
    for (const auto& [type, quantity] : schedule)
    {
        if (!std::isfinite(quantity) || quantity <= 0.0)
        {
            continue;
        }

        const QString key = PDFPoleCountsHelper::normalizeType(type);
        auto it = std::find_if(rows.cbegin(), rows.cend(), [&key](const PDFPoleCountRow& row) { return PDFPoleCountsHelper::normalizeType(row.label) == key; });
        if (it == rows.cend() || std::abs(it->heads - quantity) < 0.5)
        {
            continue;
        }

        PDFPoleCountIssue issue;
        issue.label = it->label;
        const PDFReal counted = it->heads;
        const PDFReal ratio = counted > 0.0 ? quantity / counted : 0.0;
        const int multiple = int(std::lround(ratio));
        if (multiple >= 2 && multiple <= 4 && std::abs(ratio - multiple) < 1e-6)
        {
            issue.message = PDFTranslationContext::tr("Type %1: the schedule lists %2 heads, %3 are counted - %4 times as many. Are these poles with %4 heads (twin-arm) counted as 1 head?")
                            .arg(it->label, PDFMarkupsList::formatValue(quantity), PDFMarkupsList::formatValue(counted)).arg(multiple);
        }
        else
        {
            issue.message = PDFTranslationContext::tr("Type %1: the schedule lists %2 heads, %3 are counted.").arg(it->label, PDFMarkupsList::formatValue(quantity), PDFMarkupsList::formatValue(counted));
        }
        issues.push_back(std::move(issue));
    }
}

std::vector<QStringList> PDFPoleCounts::createTable() const
{
    std::vector<QStringList> table;
    table.push_back({ PDFTranslationContext::tr("Item"), PDFTranslationContext::tr("Markups"), PDFTranslationContext::tr("Poles"), PDFTranslationContext::tr("Bases"), PDFTranslationContext::tr("Heads") });
    for (const PDFPoleCountRow& row : rows)
    {
        table.push_back({ row.label, QString::number(row.markups), PDFMarkupsList::formatValue(row.poles), PDFMarkupsList::formatValue(row.bases), PDFMarkupsList::formatValue(row.heads) });
    }
    table.push_back({ PDFTranslationContext::tr("Total"), QString(), PDFMarkupsList::formatValue(poles), PDFMarkupsList::formatValue(bases),
                      PDFMarkupsList::formatValue(poleHeads + fixtureHeads - headsAtPoles) });
    return table;
}

}   // namespace pdf
