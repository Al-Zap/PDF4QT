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

#include "pdfestimateworksheet.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfspaces.h"
#include "pdfpricelist.h"
#include "pdfxlsxwriter.h"

#include <QDate>
#include <QFile>
#include <QSaveFile>
#include <QPainter>
#include <QPalette>
#include <QPdfWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextFrame>
#include <QTextLayout>
#include <QTextDocument>
#include <QAbstractTextDocumentLayout>
#include <QRegularExpression>
#include <QPageLayout>
#include <QPageSize>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <tuple>

namespace pdf
{

/// Helper functions of the estimate worksheet
class PDFEstimateWorksheetHelper
{
public:
    PDFEstimateWorksheetHelper() = delete;

    /// Name of the place of the signatures in the proposal
    static constexpr const char* SIGNATURE_ANCHOR = "signatures";

    /// Returns true, if both values are equal (NaN equals NaN)
    static bool isSame(PDFReal a, PDFReal b) { return a == b || (std::isnan(a) && std::isnan(b)); }

    /// Writes a number into the object, if it is not NaN
    static void writeOptional(QJsonObject& object, const char* key, PDFReal value);

    /// Reads an optional number (NaN, if it is missing or invalid)
    static PDFReal readOptional(const QJsonObject& object, const char* key);

    /// Reads a finite number (default value, if it is missing or invalid)
    static PDFReal readNumber(const QJsonObject& object, const char* key, PDFReal defaultValue);

    /// Returns true, if the unit is an hour
    static bool isHourUnit(const QString& unit);

    /// Adds the row to the totals
    static void addRow(PDFWorksheetTotals& totals, const PDFWorksheetRow& row);

    /// Computes the markups, the tax, overhead and profit, contingency and bond of the totals
    static void finish(PDFWorksheetTotals& totals, const PDFWorksheetResult& result);

    /// Returns the name of the part of the bid (base bid or an alternate)
    static QString getPartName(const PDFWorksheetResult& result, const QString& alternateId);

    /// Returns the catalog dictionary of the document
    static const PDFDictionary* getCatalog(const PDFObjectStorage* storage);

    /// Returns the non-empty lines of the text (trimmed)
    static QStringList getLines(const QString& text);

    /// Returns the assumptions of the quote: the drawings with their revision first,
    /// the not-to-exceed quantities last
    static QStringList getAssumptions(const PDFWorksheetJob& job, const PDFWorksheetResult& result);

    /// Writes the document on numbered pages with a margin of 2 cm. Headings stay with their text
    /// and the signatures are not divided (QTextDocument::print ends the page anywhere).
    static void printDocument(QTextDocument& document, QPdfWriter& writer);
};

QStringList PDFEstimateWorksheetHelper::getLines(const QString& text)
{
    QStringList lines;
    for (const QString& line : text.split(QLatin1Char('\n')))
    {
        if (!line.trimmed().isEmpty())
        {
            lines << line.trimmed();
        }
    }
    return lines;
}

void PDFEstimateWorksheetHelper::printDocument(QTextDocument& document, QPdfWriter& writer)
{
    const QSizeF pageSize(writer.width(), writer.height());
    const qreal margin = std::floor(2.0 / 2.54 * writer.logicalDpiY());     // 2 cm
    QAbstractTextDocumentLayout* documentLayout = document.documentLayout();
    documentLayout->setPaintDevice(&writer);
    document.setPageSize(pageSize);
    auto setMargin = [&document](qreal value)
    {
        QTextFrameFormat rootFormat = document.rootFrame()->frameFormat();
        rootFormat.setMargin(value);
        document.rootFrame()->setFrameFormat(rootFormat);
    };
    setMargin(margin);

    // The layout multiplies the margin of the format by the ratio of the resolutions of the device
    // and of the screen
    const qreal laidOutMargin = documentLayout->blockBoundingRect(document.begin()).left();
    if (laidOutMargin > 0.0)
    {
        setMargin(margin * margin / laidOutMargin);
    }

    auto getPage = [&](const QTextBlock& block, bool isEnd)
    {
        // A line, which does not fit onto the page, is moved inside of the rectangle of its block
        const QRectF rect = documentLayout->blockBoundingRect(block);
        const QTextLayout* layout = block.layout();
        if (!layout || layout->lineCount() == 0)
        {
            return int(std::floor(rect.top() / pageSize.height()));
        }
        const QTextLine line = layout->lineAt(isEnd ? layout->lineCount() - 1 : 0);
        return int(std::floor((rect.top() + line.y() + 0.5 * line.height()) / pageSize.height()));
    };

    // A new page starts before a heading, whose text would be on the next page, and before the
    // signatures, which would be divided. It moves the following blocks, so the pages are checked
    // in the order of the blocks.
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next())
    {
        const bool isHeading = block.blockFormat().headingLevel() > 0;
        const bool isSignature = !block.begin().atEnd() && block.begin().fragment().charFormat().anchorNames().contains(QLatin1String(SIGNATURE_ANCHOR));
        const QTextBlock last = isSignature ? document.lastBlock() : block.next();
        if ((isHeading || isSignature) && last.isValid() && getPage(block, false) != getPage(last, isSignature))
        {
            QTextBlockFormat pageFormat;
            pageFormat.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
            QTextCursor(block).mergeBlockFormat(pageFormat);
        }
    }

    QPainter painter(&writer);
    const QFont pageNumberFont(document.defaultFont(), &writer);
    const int pageCount = document.pageCount();
    for (int page = 0; page < pageCount; ++page)
    {
        if (page > 0)
        {
            writer.newPage();
        }

        const QRectF pageRect(QPointF(0.0, page * pageSize.height()), pageSize);
        painter.save();
        painter.translate(-pageRect.topLeft());
        painter.setClipRect(pageRect);
        QAbstractTextDocumentLayout::PaintContext context;
        context.clip = pageRect;
        context.palette.setColor(QPalette::Text, Qt::black);
        documentLayout->draw(&painter, context);
        painter.restore();

        painter.setFont(pageNumberFont);
        painter.setPen(Qt::black);
        painter.drawText(QRectF(margin, pageSize.height() - 0.8 * margin, pageSize.width() - 2.0 * margin, 0.5 * margin), Qt::AlignRight | Qt::AlignVCenter, QString::number(page + 1));
    }
}

QStringList PDFEstimateWorksheetHelper::getAssumptions(const PDFWorksheetJob& job, const PDFWorksheetResult& result)
{
    QStringList assumptions;
    const QString drawings = job.drawings.simplified();
    const QString revision = job.revision.simplified();

    // The user can write the word too (Rev 2, Revision B)
    static const QRegularExpression revisionExpression(QStringLiteral("^rev(ision)?\\b"), QRegularExpression::CaseInsensitiveOption);
    if (revision.contains(revisionExpression))
    {
        assumptions << (!drawings.isEmpty() ? PDFTranslationContext::tr("Based on drawings %1, %2.").arg(drawings, revision)
                                            : PDFTranslationContext::tr("Based on the drawings of %1.").arg(revision));
    }
    else if (!drawings.isEmpty() && !revision.isEmpty())
    {
        assumptions << PDFTranslationContext::tr("Based on drawings %1, revision %2.").arg(drawings, revision);
    }
    else if (!drawings.isEmpty())
    {
        assumptions << PDFTranslationContext::tr("Based on drawings %1.").arg(drawings);
    }
    else if (!revision.isEmpty())
    {
        assumptions << PDFTranslationContext::tr("Based on the drawings of revision %1.").arg(revision);
    }
    assumptions << getLines(job.assumptions);
    for (const PDFWorksheetScopeLine& line : result.scopeLines)
    {
        if (line.hasNotToExceed())
        {
            assumptions << line.getNotToExceedNote();
        }
    }
    return assumptions;
}

void PDFEstimateWorksheetHelper::writeOptional(QJsonObject& object, const char* key, PDFReal value)
{
    if (std::isfinite(value))
    {
        object[key] = value;
    }
}

PDFReal PDFEstimateWorksheetHelper::readOptional(const QJsonObject& object, const char* key)
{
    const QJsonValue value = object[key];
    if (!value.isDouble() || !std::isfinite(value.toDouble()))
    {
        return qQNaN();
    }
    return value.toDouble();
}

PDFReal PDFEstimateWorksheetHelper::readNumber(const QJsonObject& object, const char* key, PDFReal defaultValue)
{
    const PDFReal value = readOptional(object, key);
    return std::isnan(value) ? defaultValue : value;
}

bool PDFEstimateWorksheetHelper::isHourUnit(const QString& unit)
{
    const QString normalized = unit.trimmed().toLower();
    return normalized == QLatin1String("hr") || normalized == QLatin1String("hrs") || normalized == QLatin1String("h") ||
           normalized == QLatin1String("hour") || normalized == QLatin1String("hours") || normalized == PDFTranslationContext::tr("hr").toLower();
}

void PDFEstimateWorksheetHelper::addRow(PDFWorksheetTotals& totals, const PDFWorksheetRow& row)
{
    totals.categoryCosts[size_t(row.category)] += row.total;
    totals.laborHours += row.laborHours;
    ++totals.lineCount;
}

void PDFEstimateWorksheetHelper::finish(PDFWorksheetTotals& totals, const PDFWorksheetResult& result)
{
    totals.cost = 0.0;
    totals.categoryMarkup = 0.0;
    for (size_t i = 0; i < totals.categoryCosts.size(); ++i)
    {
        totals.categoryMarkups[i] = totals.categoryCosts[i] * result.categoryMarkupPercents[i] / 100.0;
        totals.cost += totals.categoryCosts[i];
        totals.categoryMarkup += totals.categoryMarkups[i];
    }

    totals.tax = totals.categoryCosts[size_t(PDFCostCategory::Material)] * result.materialTaxPercent / 100.0;
    const PDFReal subtotal = totals.cost + totals.categoryMarkup + totals.tax;
    totals.overheadProfit = subtotal * result.overheadProfitPercent / 100.0;
    totals.contingency = (subtotal + totals.overheadProfit) * result.contingencyPercent / 100.0;
    totals.bond = (subtotal + totals.overheadProfit + totals.contingency) * result.bondPercent / 100.0;

    // The base bid and the alternates are printed as amounts of money: rounded to cents
    // each, so the total of the bid is the sum of the printed amounts
    totals.total = std::round((subtotal + totals.overheadProfit + totals.contingency + totals.bond) * 100.0) / 100.0;
}

QString PDFEstimateWorksheetHelper::getPartName(const PDFWorksheetResult& result, const QString& alternateId)
{
    for (const PDFWorksheetResult::AlternateTotal& alternate : result.alternates)
    {
        if (alternate.alternate.id == alternateId)
        {
            return alternate.alternate.name;
        }
    }

    return PDFTranslationContext::tr("Base Bid");
}

const PDFDictionary* PDFEstimateWorksheetHelper::getCatalog(const PDFObjectStorage* storage)
{
    const PDFDictionary* trailerDictionary = storage->getDictionaryFromObject(storage->getTrailerDictionary());
    return trailerDictionary ? storage->getDictionaryFromObject(trailerDictionary->get("Root")) : nullptr;
}

QJsonObject PDFWorksheetExtraLine::toJson() const
{
    QJsonObject object;
    object["id"] = id;
    object["description"] = description;
    object["category"] = PDFEstimator::getCategoryKey(category);
    object["quantity"] = quantity;
    object["unit"] = unit;
    object["unitCost"] = unitCost;
    if (!phase.isEmpty())
    {
        object["phase"] = phase;
    }
    if (!space.isEmpty())
    {
        object["space"] = space;
    }
    if (!alternateId.isEmpty())
    {
        object["alternate"] = alternateId;
    }
    if (!note.isEmpty())
    {
        object["note"] = note;
    }
    if (placeholder)
    {
        object["placeholder"] = true;
    }
    if (!laborOfLineId.isEmpty())
    {
        object["laborOf"] = laborOfLineId;
        object["laborPerUnit"] = laborPerUnit;
    }
    return object;
}

PDFWorksheetExtraLine PDFWorksheetExtraLine::fromJson(const QJsonObject& object)
{
    PDFWorksheetExtraLine line;
    line.id = object["id"].toString();
    line.description = object["description"].toString();
    line.category = PDFEstimator::getCategoryFromKey(object["category"].toString());
    line.quantity = PDFEstimateWorksheetHelper::readNumber(object, "quantity", 0.0);
    line.unit = object["unit"].toString();
    line.unitCost = PDFEstimateWorksheetHelper::readNumber(object, "unitCost", 0.0);
    line.phase = object["phase"].toString();
    line.space = object["space"].toString();
    line.alternateId = object["alternate"].toString();
    line.note = object["note"].toString();
    line.placeholder = object["placeholder"].toBool();
    line.laborOfLineId = object["laborOf"].toString();
    line.laborPerUnit = line.laborOfLineId.isEmpty() ? 0.0 : PDFEstimateWorksheetHelper::readNumber(object, "laborPerUnit", 0.0);
    return line;
}

bool PDFWorksheetOverride::isTakeoffChanged(PDFReal currentTakeoffQuantity) const
{
    if (!hasQuantity() || std::isnan(takeoffQuantity))
    {
        return false;
    }

    // Quantities are shown with two decimals, a rounding error is not a change of the plan
    return qAbs(takeoffQuantity - currentTakeoffQuantity) > qMax(0.005, 1e-6 * qAbs(takeoffQuantity));
}

bool PDFWorksheetOverride::operator==(const PDFWorksheetOverride& other) const
{
    return key == other.key &&
           PDFEstimateWorksheetHelper::isSame(quantity, other.quantity) &&
           PDFEstimateWorksheetHelper::isSame(takeoffQuantity, other.takeoffQuantity) &&
           PDFEstimateWorksheetHelper::isSame(unitCost, other.unitCost) &&
           excluded == other.excluded &&
           phase == other.phase &&
           alternateId == other.alternateId &&
           note == other.note &&
           separateLabor == other.separateLabor;
}

QJsonObject PDFWorksheetOverride::toJson() const
{
    QJsonObject object;
    object["key"] = key;
    PDFEstimateWorksheetHelper::writeOptional(object, "quantity", quantity);
    if (hasQuantity())
    {
        PDFEstimateWorksheetHelper::writeOptional(object, "takeoffQuantity", takeoffQuantity);
    }
    PDFEstimateWorksheetHelper::writeOptional(object, "unitCost", unitCost);
    if (excluded)
    {
        object["excluded"] = true;
    }
    if (!phase.isEmpty())
    {
        object["phase"] = phase;
    }
    if (!alternateId.isEmpty())
    {
        object["alternate"] = alternateId;
    }
    if (!note.isEmpty())
    {
        object["note"] = note;
    }
    if (separateLabor)
    {
        object["separateLabor"] = true;
    }

    return object;
}

PDFWorksheetOverride PDFWorksheetOverride::fromJson(const QJsonObject& object)
{
    PDFWorksheetOverride result;
    result.key = object["key"].toString();
    result.quantity = PDFEstimateWorksheetHelper::readOptional(object, "quantity");
    result.takeoffQuantity = result.hasQuantity() ? PDFEstimateWorksheetHelper::readOptional(object, "takeoffQuantity") : qQNaN();
    result.unitCost = PDFEstimateWorksheetHelper::readOptional(object, "unitCost");
    result.excluded = object["excluded"].toBool();
    result.phase = object["phase"].toString();
    result.alternateId = object["alternate"].toString();
    result.note = object["note"].toString();
    result.separateLabor = object["separateLabor"].toBool();
    return result;
}

QJsonObject PDFWorksheetAlternate::toJson() const
{
    QJsonObject object;
    object["id"] = id;
    object["name"] = name;
    object["deduct"] = deduct;
    object["accepted"] = accepted;
    if (option)
    {
        object["option"] = true;
    }
    return object;
}

PDFWorksheetAlternate PDFWorksheetAlternate::fromJson(const QJsonObject& object)
{
    PDFWorksheetAlternate alternate;
    alternate.id = object["id"].toString();
    alternate.name = object["name"].toString();
    alternate.deduct = object["deduct"].toBool();
    alternate.accepted = object["accepted"].toBool();
    alternate.option = object["option"].toBool();
    return alternate;
}

QJsonObject PDFWorksheetJob::toJson() const
{
    QJsonObject object;
    object["projectName"] = projectName;
    object["projectAddress"] = projectAddress;
    object["client"] = client;
    object["clientAddress"] = clientAddress;
    object["attention"] = attention;
    object["company"] = company;
    object["companyAddress"] = companyAddress;
    object["estimator"] = estimator;
    object["bidDate"] = bidDate;
    object["scope"] = scope;
    object["inclusions"] = inclusions;
    object["exclusions"] = exclusions;
    object["validityDays"] = validityDays;
    object["itemizedProposal"] = itemizedProposal;
    auto writeText = [&object](const char* key, const QString& text)
    {
        if (!text.isEmpty())
        {
            object[key] = text;
        }
    };
    if (lumpSumQuote)
    {
        object["lumpSumQuote"] = true;
    }
    writeText("intro", intro);
    writeText("assumptions", assumptions);
    writeText("terms", terms);
    writeText("drawings", drawings);
    writeText("revision", revision);
    writeText("addenda", addenda);
    if (addendaReviewed)
    {
        object["addendaReviewed"] = true;
    }
    writeText("openQuestions", openQuestions);
    return object;
}

PDFWorksheetJob PDFWorksheetJob::fromJson(const QJsonObject& object)
{
    PDFWorksheetJob job;
    job.projectName = object["projectName"].toString();
    job.projectAddress = object["projectAddress"].toString();
    job.client = object["client"].toString();
    job.clientAddress = object["clientAddress"].toString();
    job.attention = object["attention"].toString();
    job.company = object["company"].toString();
    job.companyAddress = object["companyAddress"].toString();
    job.estimator = object["estimator"].toString();
    job.bidDate = object["bidDate"].toString();
    job.scope = object["scope"].toString();
    job.inclusions = object["inclusions"].toString();
    job.exclusions = object["exclusions"].toString();
    job.validityDays = qBound(0, object["validityDays"].toInt(30), 3650);
    job.itemizedProposal = object["itemizedProposal"].toBool();
    job.lumpSumQuote = object["lumpSumQuote"].toBool();
    job.intro = object["intro"].toString();
    job.assumptions = object["assumptions"].toString();
    job.terms = object["terms"].toString();
    job.drawings = object["drawings"].toString();
    job.revision = object["revision"].toString();
    job.addenda = object["addenda"].toString();
    job.addendaReviewed = object["addendaReviewed"].toBool();
    job.openQuestions = object["openQuestions"].toString();
    return job;
}

PDFWorksheetJob PDFWorksheetJob::withWording(const PDFQuoteWording& wording) const
{
    PDFWorksheetJob job = *this;
    auto fill = [](QString& text, const QString& standardText)
    {
        if (text.trimmed().isEmpty())
        {
            text = standardText;
        }
    };
    fill(job.intro, wording.intro);
    fill(job.scope, wording.scope);
    fill(job.inclusions, wording.inclusions);
    fill(job.exclusions, wording.exclusions);
    fill(job.assumptions, wording.assumptions);
    fill(job.terms, wording.terms);
    return job;
}

QString PDFWorksheetScopeLine::getText() const
{
    const QString quantityText = PDFMarkupsList::formatValue(quantity);
    if (unit.compare(QLatin1String("ea"), Qt::CaseInsensitive) == 0 || unit.isEmpty())
    {
        return PDFTranslationContext::tr("(%1) %2").arg(quantityText, label);
    }
    QString text = PDFTranslationContext::tr("%1 - %2 %3").arg(label, quantityText, unit);
    if (hasNotToExceed())
    {
        text = PDFTranslationContext::tr("%1, not to exceed %2 %3").arg(text, PDFMarkupsList::formatValue(notToExceed), unit);
    }
    return text;
}

QString PDFWorksheetScopeLine::getNotToExceedNote() const
{
    if (!hasNotToExceed())
    {
        return QString();
    }
    return PDFTranslationContext::tr("%1: the quote includes up to %2 %3, additional %3 at %4 per %3.")
            .arg(label, PDFMarkupsList::formatValue(notToExceed), unit, PDFEstimator::formatCurrency(unitPrice));
}

bool PDFEstimateWorksheet::operator==(const PDFEstimateWorksheet& other) const
{
    for (size_t i = 0; i < categoryMarkupPercents.size(); ++i)
    {
        if (categoryMarkupPercents[i] != other.categoryMarkupPercents[i])
        {
            return false;
        }
    }

    return extraLines == other.extraLines &&
           overrides == other.overrides &&
           alternates == other.alternates &&
           job == other.job &&
           PDFEstimateWorksheetHelper::isSame(materialTaxPercent, other.materialTaxPercent) &&
           PDFEstimateWorksheetHelper::isSame(overheadProfitPercent, other.overheadProfitPercent) &&
           contingencyPercent == other.contingencyPercent &&
           bondPercent == other.bondPercent &&
           extraMobilizations == other.extraMobilizations &&
           notToExceed == other.notToExceed;
}

bool PDFEstimateWorksheet::isEmpty() const
{
    return *this == PDFEstimateWorksheet();
}

const PDFWorksheetOverride* PDFEstimateWorksheet::findOverride(const QString& key) const
{
    auto it = std::find_if(overrides.cbegin(), overrides.cend(), [&key](const PDFWorksheetOverride& item) { return item.key == key; });
    return it != overrides.cend() ? &*it : nullptr;
}

PDFWorksheetOverride& PDFEstimateWorksheet::getOverride(const QString& key)
{
    auto it = std::find_if(overrides.begin(), overrides.end(), [&key](const PDFWorksheetOverride& item) { return item.key == key; });
    if (it != overrides.end())
    {
        return *it;
    }

    PDFWorksheetOverride newOverride;
    newOverride.key = key;
    overrides.push_back(std::move(newOverride));
    return overrides.back();
}

void PDFEstimateWorksheet::removeEmptyOverrides()
{
    overrides.erase(std::remove_if(overrides.begin(), overrides.end(), [](const PDFWorksheetOverride& item) { return item.isEmpty(); }), overrides.end());
}

void PDFEstimateWorksheet::removeOverrides(const QStringList& keys)
{
    overrides.erase(std::remove_if(overrides.begin(), overrides.end(), [&keys](const PDFWorksheetOverride& item) { return keys.contains(item.key); }), overrides.end());
}

PDFWorksheetExtraLine* PDFEstimateWorksheet::findExtraLine(const QString& id)
{
    auto it = std::find_if(extraLines.begin(), extraLines.end(), [&id](const PDFWorksheetExtraLine& line) { return line.id == id; });
    return it != extraLines.end() ? &*it : nullptr;
}

void PDFEstimateWorksheet::setExtraLineQuantity(const QString& id, PDFReal quantity)
{
    PDFWorksheetExtraLine* line = findExtraLine(id);
    if (!line || !std::isfinite(quantity))
    {
        return;
    }

    if (line->quantity != quantity)
    {
        // The typed hours don't follow the item any more
        line->laborPerUnit = 0.0;
    }
    line->quantity = quantity;

    for (PDFWorksheetExtraLine& laborLine : extraLines)
    {
        if (laborLine.laborOfLineId == id && laborLine.laborPerUnit > 0.0)
        {
            laborLine.quantity = quantity * laborLine.laborPerUnit;
        }
    }
}

void PDFEstimateWorksheet::removeExtraLine(const QString& id)
{
    if (!id.isEmpty())
    {
        extraLines.erase(std::remove_if(extraLines.begin(), extraLines.end(), [&id](const PDFWorksheetExtraLine& line) { return line.id == id || line.laborOfLineId == id; }), extraLines.end());
    }
}

const PDFWorksheetAlternate* PDFEstimateWorksheet::findAlternate(const QString& id) const
{
    auto it = std::find_if(alternates.cbegin(), alternates.cend(), [&id](const PDFWorksheetAlternate& alternate) { return alternate.id == id; });
    return it != alternates.cend() ? &*it : nullptr;
}

void PDFEstimateWorksheet::removeAlternate(const QString& id)
{
    alternates.erase(std::remove_if(alternates.begin(), alternates.end(), [&id](const PDFWorksheetAlternate& alternate) { return alternate.id == id; }), alternates.end());
    for (PDFWorksheetExtraLine& line : extraLines)
    {
        if (line.alternateId == id)
        {
            line.alternateId.clear();
        }
    }
    for (PDFWorksheetOverride& item : overrides)
    {
        if (item.alternateId == id)
        {
            item.alternateId.clear();
        }
    }
    removeEmptyOverrides();
}

QString PDFEstimateWorksheet::getUniqueAlternateName(const QString& name, const QString& ignoredId) const
{
    auto isUsed = [this, &ignoredId](const QString& text)
    {
        return text.compare(PDFTranslationContext::tr("Base Bid"), Qt::CaseInsensitive) == 0 ||
               std::any_of(alternates.cbegin(), alternates.cend(), [&](const PDFWorksheetAlternate& alternate) { return alternate.id != ignoredId && alternate.name.compare(text, Qt::CaseInsensitive) == 0; });
    };

    QString result = name;
    for (int i = 2; isUsed(result); ++i)
    {
        result = QString("%1 (%2)").arg(name).arg(i);
    }
    return result;
}

void PDFEstimateWorksheet::makeAlternateNamesUnique()
{
    // The first one of the same name keeps it
    PDFEstimateWorksheet used;
    for (PDFWorksheetAlternate& alternate : alternates)
    {
        alternate.name = used.getUniqueAlternateName(alternate.name);
        used.alternates.push_back(alternate);
        used.alternates.back().id = QString::number(used.alternates.size());
    }
}

void PDFEstimateWorksheet::setLineState(const PDFEstimate& estimate,
                                        const std::vector<int>& rowIndices,
                                        const std::optional<bool>& excluded,
                                        const std::optional<QString>& phase,
                                        const std::optional<QString>& alternateId)
{
    PDFWorksheetResult result = calculate(estimate);
    std::vector<int> laborRowIndices;
    for (const int rowIndex : rowIndices)
    {
        if (rowIndex < 0 || size_t(rowIndex) >= result.rows.size())
        {
            continue;
        }

        const PDFWorksheetRow& row = result.rows[rowIndex];
        if (row.isExtraLine())
        {
            if (PDFWorksheetExtraLine* line = findExtraLine(row.extraLineId))
            {
                // The labor of the line goes with it, unless it was moved elsewhere
                for (PDFWorksheetExtraLine& laborLine : extraLines)
                {
                    if (laborLine.laborOfLineId == line->id && laborLine.phase == line->phase && laborLine.alternateId == line->alternateId)
                    {
                        laborLine.phase = phase.value_or(line->phase);
                        laborLine.alternateId = alternateId.value_or(line->alternateId);
                    }
                }
                line->phase = phase.value_or(line->phase);
                line->alternateId = alternateId.value_or(line->alternateId);
            }
            continue;
        }
        if (row.laborItemRowIndex >= 0)
        {
            laborRowIndices.push_back(rowIndex);
            continue;
        }

        PDFWorksheetOverride& lineOverride = getOverride(row.key);
        lineOverride.excluded = excluded.value_or(lineOverride.excluded);
        lineOverride.phase = phase.value_or(lineOverride.phase);
        if (!row.rule)
        {
            // Lines of the small job rules belong to the whole job, they are always in the base bid
            lineOverride.alternateId = alternateId.value_or(lineOverride.alternateId);
        }
    }

    if (!laborRowIndices.empty())
    {
        // The items could be changed together with their labor
        result = calculate(estimate);
        for (const int rowIndex : laborRowIndices)
        {
            const PDFWorksheetRow& row = result.rows[rowIndex];
            const PDFWorksheetRow& itemRow = result.rows[row.laborItemRowIndex];
            PDFWorksheetOverride& lineOverride = getOverride(row.key);
            lineOverride.excluded = excluded.value_or(row.excluded);
            lineOverride.phase = phase.value_or(row.phase);
            lineOverride.alternateId = alternateId.value_or(row.alternateId);
            lineOverride.separateLabor = lineOverride.excluded != itemRow.excluded || lineOverride.phase != itemRow.phase || lineOverride.alternateId != itemRow.alternateId;
            if (!lineOverride.separateLabor)
            {
                lineOverride.excluded = false;
                lineOverride.phase.clear();
                lineOverride.alternateId.clear();
            }
        }
    }
    removeEmptyOverrides();
}

QString PDFEstimateWorksheet::getLineKey(const PDFEstimateLine& line, const QString& previousItemKey)
{
    if (line.itemId.startsWith(QLatin1String(PDFEstimator::LABOR_LINE_PREFIX)) && !previousItemKey.isEmpty())
    {
        return QString("%1|%2").arg(previousItemKey, line.itemId);
    }

    return QString("%1|%2|%3|%4").arg(line.space, line.takeoffLabel, line.assemblyId, line.priced ? line.itemId : QStringLiteral("-"));
}

PDFWorksheetResult PDFEstimateWorksheet::calculate(const PDFEstimate& estimate) const
{
    PDFWorksheetResult result;
    result.materialTaxPercent = std::isnan(materialTaxPercent) ? estimate.materialTaxPercent : materialTaxPercent;
    result.overheadProfitPercent = std::isnan(overheadProfitPercent) ? estimate.markupPercent : overheadProfitPercent;
    result.categoryMarkupPercents = categoryMarkupPercents;
    result.contingencyPercent = contingencyPercent;
    result.bondPercent = bondPercent;
    result.unreadFiles = estimate.unreadFiles;
    result.multiplePricedRows = estimate.multiplePricedRows;
    result.unknownLaborFactors = estimate.unknownLaborFactors;

    PDFEstimateWorksheet uniqueWorksheet;
    uniqueWorksheet.alternates = alternates;
    uniqueWorksheet.makeAlternateNamesUnique();
    for (const PDFWorksheetAlternate& alternate : uniqueWorksheet.alternates)
    {
        PDFWorksheetResult::AlternateTotal alternateTotal;
        alternateTotal.alternate = alternate;
        result.alternates.push_back(std::move(alternateTotal));
    }

    auto getAlternateId = [this](const QString& id) { return findAlternate(id) ? id : QString(); };

    // The overrides are found by their keys, a job can have hundreds of them
    std::map<QString, const PDFWorksheetOverride*> overridesByKey;
    for (const PDFWorksheetOverride& item : overrides)
    {
        overridesByKey.emplace(item.key, &item);
    }
    auto getLineOverride = [&overridesByKey](const QString& key) -> const PDFWorksheetOverride*
    {
        auto it = overridesByKey.find(key);
        return it != overridesByKey.end() ? it->second : nullptr;
    };

    // Lines of the takeoff
    std::set<QString> usedKeys;
    QString previousItemKey;
    PDFReal previousItemRatio = 1.0;
    int previousItemRowIndex = -1;
    for (size_t i = 0; i < estimate.lines.size(); ++i)
    {
        const PDFEstimateLine& line = estimate.lines[i];
        const bool isLaborLine = line.itemId.startsWith(QLatin1String(PDFEstimator::LABOR_LINE_PREFIX));

        QString key = getLineKey(line, isLaborLine ? previousItemKey : QString());
        if (usedKeys.count(key))
        {
            // The same item twice in one assembly
            int index = 2;
            while (usedKeys.count(QString("%1#%2").arg(key).arg(index)))
            {
                ++index;
            }
            key = QString("%1#%2").arg(key).arg(index);
        }
        usedKeys.insert(key);

        PDFWorksheetRow row;
        row.key = key;
        row.estimateLineIndex = int(i);
        row.takeoffLabel = line.takeoffLabel;
        row.space = line.space;
        row.priced = line.priced;
        row.note = line.note;

        const PDFWorksheetOverride* lineOverride = getLineOverride(key);
        if (!line.priced)
        {
            row.description = line.takeoffLabel;
            row.quantity = line.takeoffQuantity;
            row.takeoffQuantity = line.takeoffQuantity;
            row.defaultQuantity = line.takeoffQuantity;
            row.unit = line.takeoffUnit;
            row.excluded = lineOverride && lineOverride->excluded;
            if (lineOverride)
            {
                row.phase = lineOverride->phase;
                row.alternateId = getAlternateId(lineOverride->alternateId);
            }
            if (!row.excluded)
            {
                ++result.unpricedCount;
            }
            result.rows.push_back(std::move(row));
            previousItemKey.clear();
            previousItemRowIndex = -1;
            continue;
        }

        row.description = line.itemName;
        row.category = line.category;
        row.takeoffQuantity = line.quantity;
        row.unit = line.unit;
        row.libraryUnitCost = line.unitCost;
        row.unitCost = line.unitCost;
        row.defaultQuantity = line.quantity;
        if (isLaborLine && previousItemRowIndex >= 0)
        {
            // Labor follows the changed quantity of its item. An item with zero quantity in the
            // takeoff has no hours to scale, they are computed from the hours per unit.
            const PDFWorksheetRow& itemRow = result.rows[previousItemRowIndex];
            row.defaultQuantity = qFuzzyIsNull(itemRow.takeoffQuantity) ? itemRow.quantity * line.laborPerItemUnit : line.quantity * previousItemRatio;
        }
        row.quantity = row.defaultQuantity;

        if (lineOverride && lineOverride->hasQuantity())
        {
            row.quantity = lineOverride->quantity;
            row.quantityOverridden = true;
            row.takeoffChanged = lineOverride->isTakeoffChanged(line.quantity);
        }

        if (lineOverride && lineOverride->hasUnitCost())
        {
            row.unitCost = lineOverride->unitCost;
            row.unitCostOverridden = true;
        }
        row.placeholder = line.placeholder && !row.unitCostOverridden;

        const PDFReal ratio = qFuzzyIsNull(line.quantity) ? 1.0 : row.quantity / line.quantity;
        row.laborHours = line.laborHours * ratio;
        if (qFuzzyIsNull(line.quantity) && line.category == PDFCostCategory::Labor && PDFEstimateWorksheetHelper::isHourUnit(line.unit))
        {
            row.laborHours = row.quantity;
        }
        row.total = row.quantity * row.unitCost;

        if (lineOverride)
        {
            row.excluded = lineOverride->excluded;
            row.phase = lineOverride->phase;
            row.alternateId = getAlternateId(lineOverride->alternateId);
            if (!lineOverride->note.isEmpty())
            {
                row.note = lineOverride->note;
            }
        }

        if (isLaborLine && previousItemRowIndex >= 0)
        {
            // Labor belongs to its item, unless it was separated from it
            row.laborItemRowIndex = previousItemRowIndex;
            if (!lineOverride || !lineOverride->separateLabor)
            {
                const PDFWorksheetRow& itemRow = result.rows[previousItemRowIndex];
                row.excluded = row.excluded || itemRow.excluded;
                row.phase = row.phase.isEmpty() ? itemRow.phase : row.phase;
                row.alternateId = row.alternateId.isEmpty() ? itemRow.alternateId : row.alternateId;
            }
        }

        if (row.takeoffChanged && row.isInBid())
        {
            const QString description = row.takeoffLabel.isEmpty() || row.takeoffLabel == row.description ? row.description : PDFTranslationContext::tr("%1 - %2").arg(row.takeoffLabel, row.description);
            result.changedTakeoffItems << PDFTranslationContext::tr("%1 (%2 typed when the plan had %3, now it has %4)")
                                          .arg(description, PDFMarkupsList::formatValue(row.quantity), PDFMarkupsList::formatValue(lineOverride->takeoffQuantity), PDFMarkupsList::formatValue(line.quantity));
        }

        if (!isLaborLine)
        {
            previousItemKey = key;
            previousItemRatio = ratio;
            previousItemRowIndex = int(result.rows.size());
        }

        result.rows.push_back(std::move(row));
    }

    for (const PDFWorksheetOverride& item : overrides)
    {
        if (!usedKeys.count(item.key) && !item.key.startsWith(QLatin1String(RULE_KEY_PREFIX)))
        {
            result.staleOverrides << item.key;
        }
    }

    // Lines, which are not on the plan
    for (const PDFWorksheetExtraLine& line : extraLines)
    {
        PDFWorksheetRow row;
        row.extraLineId = line.id;
        row.description = line.description;
        row.space = line.space;
        row.category = line.category;
        row.quantity = line.quantity;
        row.takeoffQuantity = line.quantity;
        row.defaultQuantity = line.quantity;
        row.unit = line.unit;
        row.unitCost = line.unitCost;
        row.libraryUnitCost = line.unitCost;
        row.total = line.quantity * line.unitCost;
        row.laborHours = (line.category == PDFCostCategory::Labor && PDFEstimateWorksheetHelper::isHourUnit(line.unit)) ? line.quantity : 0.0;
        row.phase = line.phase;
        row.alternateId = getAlternateId(line.alternateId);
        row.note = line.note;
        row.placeholder = line.placeholder;
        result.rows.push_back(std::move(row));
    }

    // Scope of the base bid: takeoff labels with their quantities. A row of the takeoff is
    // counted once, also when more assemblies price it. One label can have more rows (spaces,
    // sheets measured in different units).
    {
        using ScopeKey = std::tuple<int, QString, QString, QString>;
        auto getScopeKey = [](const PDFEstimateLine& line)
        {
            return ScopeKey(line.takeoffRowIndex, line.space, line.takeoffLabel, line.takeoffUnit);
        };

        // Quantities changed for the job: when every cost line of the label is changed in the
        // same way (12 fixtures instead of 10), the scope has the changed quantity too. When
        // only some of the lines are changed, the check before sending warns of them.
        struct LabelChange
        {
            PDFReal minimum = std::numeric_limits<PDFReal>::infinity();
            PDFReal maximum = -std::numeric_limits<PDFReal>::infinity();
        };
        std::map<ScopeKey, LabelChange> changes;
        for (const PDFWorksheetRow& row : result.rows)
        {
            if (row.estimateLineIndex < 0 || !row.isInBid() || !row.alternateId.isEmpty() || row.takeoffLabel.isEmpty() ||
                row.laborItemRowIndex >= 0 || qFuzzyIsNull(row.takeoffQuantity))
            {
                continue;
            }
            const PDFEstimateLine& line = estimate.lines[row.estimateLineIndex];
            LabelChange& change = changes[getScopeKey(line)];
            const PDFReal ratio = row.quantity / row.takeoffQuantity;
            change.minimum = qMin(change.minimum, ratio);
            change.maximum = qMax(change.maximum, ratio);
        }

        std::set<ScopeKey> usedRows;
        for (const PDFWorksheetRow& row : result.rows)
        {
            if (row.estimateLineIndex < 0 || !row.isInBid() || !row.alternateId.isEmpty() || row.takeoffLabel.isEmpty())
            {
                continue;
            }
            const PDFEstimateLine& line = estimate.lines[row.estimateLineIndex];
            if (!usedRows.insert(getScopeKey(line)).second)
            {
                continue;
            }
            auto it = std::find_if(result.scopeLines.begin(), result.scopeLines.end(), [&line](const PDFWorksheetScopeLine& scopeLine) { return scopeLine.label == line.takeoffLabel && scopeLine.unit == line.takeoffUnit; });
            if (it == result.scopeLines.end())
            {
                result.scopeLines.push_back(PDFWorksheetScopeLine{ line.takeoffLabel, 0.0, line.takeoffUnit });
                it = std::prev(result.scopeLines.end());
            }
            PDFReal ratio = 1.0;
            auto changeIt = changes.find(getScopeKey(line));
            if (changeIt != changes.end())
            {
                const LabelChange& change = changeIt->second;
                if (change.maximum - change.minimum <= 1e-9 * qMax(1.0, qAbs(change.maximum)))
                {
                    ratio = change.maximum;
                }
                else
                {
                    it->partlyChanged = true;
                }
            }
            it->quantity += line.takeoffQuantity * ratio;
        }
    }

    // Small job rules of the price library: labor rounded up to crew-days, travel, mobilizations
    const PDFSmallJobRules& rules = estimate.smallJobRules;
    result.minimumCharge = rules.minimumCharge;
    auto addRuleRow = [this, &result](const char* name, const QString& description, PDFCostCategory category, PDFReal quantity, const QString& unit, PDFReal unitCost, const QString& note)
    {
        PDFWorksheetRow row;
        row.key = QString("%1%2").arg(QLatin1String(RULE_KEY_PREFIX), QLatin1String(name));
        row.rule = true;
        row.description = description;
        row.category = category;
        row.quantity = quantity;
        row.takeoffQuantity = quantity;
        row.defaultQuantity = quantity;
        row.unit = unit;
        row.unitCost = unitCost;
        row.libraryUnitCost = unitCost;
        row.note = note;
        if (const PDFWorksheetOverride* ruleOverride = findOverride(row.key))
        {
            row.excluded = ruleOverride->excluded;
            row.phase = ruleOverride->phase;
            if (ruleOverride->hasQuantity())
            {
                row.quantity = ruleOverride->quantity;
                row.quantityOverridden = true;
            }
            if (ruleOverride->hasUnitCost())
            {
                row.unitCost = ruleOverride->unitCost;
                row.unitCostOverridden = true;
            }
            if (!ruleOverride->note.isEmpty())
            {
                row.note = ruleOverride->note;
            }
        }
        row.laborHours = (category == PDFCostCategory::Labor) ? row.quantity : 0.0;
        row.total = row.quantity * row.unitCost;
        result.rows.push_back(std::move(row));
    };

    // Accepted alternates are built in the same trips as the base bid (work of a deduct alternate is not done)
    auto getAlternateSign = [this](const PDFWorksheetRow& row)
    {
        const PDFWorksheetAlternate* alternate = row.alternateId.isEmpty() ? nullptr : findAlternate(row.alternateId);
        return !alternate ? 1.0 : (!alternate->isInTotal() ? 0.0 : (alternate->deduct ? -1.0 : 1.0));
    };

    PDFReal jobLaborHours = 0.0;
    PDFReal ratedLaborHours = 0.0;
    PDFReal ratedLaborCost = 0.0;
    for (const PDFWorksheetRow& row : result.rows)
    {
        const PDFReal sign = getAlternateSign(row);
        if (row.isInBid() && sign != 0.0 && row.laborHours > 0.0)
        {
            // Labor included in the sell price of its item counts with the rate of its crew
            const PDFEstimateLine* estimateLine = row.estimateLineIndex >= 0 ? &estimate.lines[row.estimateLineIndex] : nullptr;
            const bool isInSellPrice = estimateLine && estimateLine->laborInSellPrice && !row.unitCostOverridden;
            jobLaborHours += sign * row.laborHours;
            if (sign > 0.0)
            {
                ratedLaborHours += row.laborHours;
                ratedLaborCost += isInSellPrice ? row.laborHours * estimateLine->laborRate : row.total;
            }
        }
    }
    jobLaborHours = qMax(jobLaborHours, 0.0);
    result.crewDays = rules.getCrewDays(jobLaborHours);
    if (rules.roundUpToCrewDays && result.crewDays > 0)
    {
        const PDFReal extraHours = result.crewDays * rules.crewDayHours - jobLaborHours;
        if (extraHours > 0.01)
        {
            addRuleRow("crewdays", PDFTranslationContext::tr("Labor rounded up to %n crew-day(s)", nullptr, result.crewDays), PDFCostCategory::Labor,
                       extraHours, PDFTranslationContext::tr("hr"), ratedLaborHours > 0.0 ? ratedLaborCost / ratedLaborHours : 0.0,
                       PDFTranslationContext::tr("%1 hr of labor, crew-days of %2 hr").arg(PDFMarkupsList::formatValue(jobLaborHours), PDFMarkupsList::formatValue(rules.crewDayHours)));
        }
    }
    if (rules.travelPerCrewDay > 0.0 && result.crewDays > 0)
    {
        addRuleRow("travel", PDFTranslationContext::tr("Travel"), PDFCostCategory::Other, result.crewDays, PDFTranslationContext::tr("day"), rules.travelPerCrewDay,
                   PDFTranslationContext::tr("%n crew-day(s)", nullptr, result.crewDays));
    }
    if (rules.mobilizationCharge > 0.0 && extraMobilizations > 0)
    {
        addRuleRow("mobilization", PDFTranslationContext::tr("Extra mobilization"), PDFCostCategory::Other, extraMobilizations, PDFTranslationContext::tr("ea"), rules.mobilizationCharge, QString());
    }

    // Totals of the base bid and of the alternates
    for (const PDFWorksheetRow& row : result.rows)
    {
        if (!row.isInBid())
        {
            continue;
        }

        if (row.placeholder && !result.placeholderItems.contains(row.description))
        {
            result.placeholderItems << row.description;
        }

        // Prices and quantities, which are probably not finished. A price changed to $0
        // for this job is wanted.
        const PDFEstimateLine* estimateLine = row.estimateLineIndex >= 0 ? &estimate.lines[row.estimateLineIndex] : nullptr;
        if (row.quantity > 0.0 && qFuzzyIsNull(row.unitCost) && !row.unitCostOverridden && !row.rule && !(estimateLine && estimateLine->laborInSellPrice))
        {
            if (estimateLine && estimateLine->itemId.startsWith(QLatin1String(PDFEstimator::LABOR_LINE_PREFIX)))
            {
                result.laborHoursWithoutRate += row.laborHours;
            }
            else if (!result.zeroPriceItems.contains(row.description))
            {
                result.zeroPriceItems << row.description;
            }
        }
        if (estimateLine && estimateLine->formulaErrorCount > 0 && !row.quantityOverridden && !result.formulaErrorItems.contains(row.description))
        {
            result.formulaErrorItems << row.description;
        }

        if (row.alternateId.isEmpty())
        {
            PDFEstimateWorksheetHelper::addRow(result.base, row);
        }
        else
        {
            for (PDFWorksheetResult::AlternateTotal& alternate : result.alternates)
            {
                if (alternate.alternate.id == row.alternateId)
                {
                    PDFEstimateWorksheetHelper::addRow(alternate.totals, row);
                    break;
                }
            }
        }
    }

    PDFEstimateWorksheetHelper::finish(result.base, result);

    for (PDFWorksheetResult::AlternateTotal& alternate : result.alternates)
    {
        PDFEstimateWorksheetHelper::finish(alternate.totals, result);
        alternate.amount = alternate.alternate.deduct ? -alternate.totals.total : alternate.totals.total;
        if (alternate.alternate.isInTotal())
        {
            result.acceptedAlternates += alternate.amount;
        }
    }

    // Minimum charge: a line of the base bid, which brings the job (with the accepted
    // alternates) to the minimum with all markups
    const PDFReal jobTotal = result.base.total + result.acceptedAlternates;
    if (rules.minimumCharge > 0.0 && result.base.total > 0.0 && jobTotal < rules.minimumCharge - 0.005)
    {
        const size_t otherIndex = size_t(PDFCostCategory::Other);
        const PDFReal multiplier = (1.0 + result.categoryMarkupPercents[otherIndex] / 100.0) * (1.0 + result.overheadProfitPercent / 100.0) *
                                   (1.0 + result.contingencyPercent / 100.0) * (1.0 + result.bondPercent / 100.0);
        if (multiplier > 0.0)
        {
            addRuleRow("minimum", PDFTranslationContext::tr("Minimum charge"), PDFCostCategory::Other, 1.0, PDFTranslationContext::tr("ls"),
                       (rules.minimumCharge - jobTotal) / multiplier,
                       PDFTranslationContext::tr("Minimum charge %1").arg(PDFEstimator::formatCurrency(rules.minimumCharge)));
            const PDFWorksheetRow& minimumRow = result.rows.back();
            if (minimumRow.isInBid())
            {
                PDFEstimateWorksheetHelper::addRow(result.base, minimumRow);
                PDFEstimateWorksheetHelper::finish(result.base, result);
            }
        }
    }
    result.total = result.base.total + result.acceptedAlternates;

    // Not-to-exceed quantities and the prices of the units of the scope with the markups of the base bid
    const PDFReal baseMarkupRatio = result.base.cost > 0.0 ? result.base.total / result.base.cost : 1.0;
    for (PDFWorksheetScopeLine& scopeLine : result.scopeLines)
    {
        PDFReal labelCost = 0.0;
        for (const PDFWorksheetRow& row : result.rows)
        {
            if (row.estimateLineIndex >= 0 && row.isInBid() && row.alternateId.isEmpty() && row.takeoffLabel == scopeLine.label &&
                estimate.lines[row.estimateLineIndex].takeoffUnit == scopeLine.unit)
            {
                labelCost += row.total;
            }
        }
        scopeLine.unitPrice = scopeLine.quantity > 0.0 ? labelCost * baseMarkupRatio / scopeLine.quantity : 0.0;
        auto it = notToExceed.find(scopeLine.label);
        if (it != notToExceed.end())
        {
            scopeLine.notToExceed = it->second;
        }
    }

    return result;
}

PDFEstimateWorksheet PDFEstimateWorksheet::merge(const PDFEstimateWorksheet& base, const PDFEstimateWorksheet& own, const PDFEstimateWorksheet& other)
{
    if (other == base || other == own)
    {
        return own;
    }
    if (own == base)
    {
        return other;
    }

    // Value changed in one place only is taken from it, the own value wins otherwise
    auto mergeValue = [](const auto& baseValue, const auto& ownValue, const auto& otherValue) { return ownValue == baseValue ? otherValue : ownValue; };
    auto mergeNumber = [](PDFReal baseValue, PDFReal ownValue, PDFReal otherValue) { return PDFEstimateWorksheetHelper::isSame(ownValue, baseValue) ? otherValue : ownValue; };

    // Items with an id: items removed in one of the places are removed, items added in one
    // of them are added
    auto mergeItems = [&mergeValue](const auto& baseItems, const auto& ownItems, const auto& otherItems)
    {
        using Items = std::remove_cvref_t<decltype(ownItems)>;
        using Item = typename Items::value_type;
        auto find = [](const Items& items, const QString& id)
        {
            auto it = std::find_if(items.cbegin(), items.cend(), [&id](const Item& item) { return item.id == id; });
            return it != items.cend() ? std::optional<Item>(*it) : std::optional<Item>();
        };

        Items items;
        for (const Item& item : ownItems)
        {
            if (std::optional<Item> merged = mergeValue(find(baseItems, item.id), std::optional<Item>(item), find(otherItems, item.id)))
            {
                items.push_back(std::move(*merged));
            }
        }
        for (const Item& item : otherItems)
        {
            if (!find(ownItems, item.id) && !find(baseItems, item.id))
            {
                items.push_back(item);
            }
        }
        return items;
    };

    PDFEstimateWorksheet result;
    result.extraLines = mergeItems(base.extraLines, own.extraLines, other.extraLines);
    result.alternates = mergeItems(base.alternates, own.alternates, other.alternates);
    result.makeAlternateNamesUnique();

    // Changes of the lines of the takeoff, a line without a change has an empty one
    std::set<QString> keys;
    for (const PDFEstimateWorksheet* source : { &own, &other })
    {
        for (const PDFWorksheetOverride& item : source->overrides)
        {
            if (!keys.insert(item.key).second)
            {
                continue;
            }

            auto getOverrideOrEmpty = [&item](const PDFEstimateWorksheet& worksheet)
            {
                const PDFWorksheetOverride* lineOverride = worksheet.findOverride(item.key);
                return lineOverride ? *lineOverride : PDFWorksheetOverride();
            };
            const PDFWorksheetOverride baseOverride = getOverrideOrEmpty(base);
            const PDFWorksheetOverride ownOverride = getOverrideOrEmpty(own);
            const PDFWorksheetOverride otherOverride = getOverrideOrEmpty(other);

            // The quantity belongs to the quantity of the takeoff, for which it was typed
            const PDFWorksheetOverride& quantitySource = PDFEstimateWorksheetHelper::isSame(ownOverride.quantity, baseOverride.quantity) &&
                                                         PDFEstimateWorksheetHelper::isSame(ownOverride.takeoffQuantity, baseOverride.takeoffQuantity) ? otherOverride : ownOverride;

            PDFWorksheetOverride merged;
            merged.key = item.key;
            merged.quantity = quantitySource.quantity;
            merged.takeoffQuantity = quantitySource.takeoffQuantity;
            merged.unitCost = mergeNumber(baseOverride.unitCost, ownOverride.unitCost, otherOverride.unitCost);
            merged.excluded = mergeValue(baseOverride.excluded, ownOverride.excluded, otherOverride.excluded);
            merged.phase = mergeValue(baseOverride.phase, ownOverride.phase, otherOverride.phase);
            merged.alternateId = mergeValue(baseOverride.alternateId, ownOverride.alternateId, otherOverride.alternateId);
            merged.note = mergeValue(baseOverride.note, ownOverride.note, otherOverride.note);
            merged.separateLabor = mergeValue(baseOverride.separateLabor, ownOverride.separateLabor, otherOverride.separateLabor);
            if (!merged.isEmpty())
            {
                result.overrides.push_back(std::move(merged));
            }
        }
    }

    // Fields of the job
    auto mergeField = [&](auto field) { result.job.*field = mergeValue(base.job.*field, own.job.*field, other.job.*field); };
    mergeField(&PDFWorksheetJob::projectName);
    mergeField(&PDFWorksheetJob::projectAddress);
    mergeField(&PDFWorksheetJob::client);
    mergeField(&PDFWorksheetJob::clientAddress);
    mergeField(&PDFWorksheetJob::attention);
    mergeField(&PDFWorksheetJob::company);
    mergeField(&PDFWorksheetJob::companyAddress);
    mergeField(&PDFWorksheetJob::estimator);
    mergeField(&PDFWorksheetJob::bidDate);
    mergeField(&PDFWorksheetJob::scope);
    mergeField(&PDFWorksheetJob::inclusions);
    mergeField(&PDFWorksheetJob::exclusions);
    mergeField(&PDFWorksheetJob::validityDays);
    mergeField(&PDFWorksheetJob::itemizedProposal);
    mergeField(&PDFWorksheetJob::lumpSumQuote);
    mergeField(&PDFWorksheetJob::intro);
    mergeField(&PDFWorksheetJob::assumptions);
    mergeField(&PDFWorksheetJob::terms);
    mergeField(&PDFWorksheetJob::drawings);
    mergeField(&PDFWorksheetJob::revision);
    mergeField(&PDFWorksheetJob::addenda);
    mergeField(&PDFWorksheetJob::addendaReviewed);
    mergeField(&PDFWorksheetJob::openQuestions);

    if (own.job.addenda != other.job.addenda)
    {
        // Addenda added in one place were not reviewed by the check mark of the other place
        result.job.addendaReviewed = result.job.addenda == own.job.addenda ? own.job.addendaReviewed : other.job.addendaReviewed;
    }

    // Rates
    result.materialTaxPercent = mergeNumber(base.materialTaxPercent, own.materialTaxPercent, other.materialTaxPercent);
    result.overheadProfitPercent = mergeNumber(base.overheadProfitPercent, own.overheadProfitPercent, other.overheadProfitPercent);
    for (size_t i = 0; i < result.categoryMarkupPercents.size(); ++i)
    {
        result.categoryMarkupPercents[i] = mergeNumber(base.categoryMarkupPercents[i], own.categoryMarkupPercents[i], other.categoryMarkupPercents[i]);
    }
    result.contingencyPercent = mergeNumber(base.contingencyPercent, own.contingencyPercent, other.contingencyPercent);
    result.bondPercent = mergeNumber(base.bondPercent, own.bondPercent, other.bondPercent);
    result.extraMobilizations = mergeValue(base.extraMobilizations, own.extraMobilizations, other.extraMobilizations);

    // Not-to-exceed quantities
    std::set<QString> labels;
    for (const PDFEstimateWorksheet* source : { &own, &other })
    {
        for (const auto& item : source->notToExceed)
        {
            labels.insert(item.first);
        }
    }
    for (const QString& label : labels)
    {
        auto getQuantity = [&label](const PDFEstimateWorksheet& worksheet)
        {
            auto it = worksheet.notToExceed.find(label);
            return it != worksheet.notToExceed.end() ? it->second : qQNaN();
        };
        const PDFReal quantity = mergeNumber(getQuantity(base), getQuantity(own), getQuantity(other));
        if (!std::isnan(quantity))
        {
            result.notToExceed[label] = quantity;
        }
    }

    return result;
}

QByteArray PDFEstimateWorksheet::toJson() const
{
    QJsonObject object;
    object["version"] = 1;

    QJsonArray extraLinesArray;
    for (const PDFWorksheetExtraLine& line : extraLines)
    {
        extraLinesArray.append(line.toJson());
    }
    object["extraLines"] = extraLinesArray;

    QJsonArray overridesArray;
    for (const PDFWorksheetOverride& item : overrides)
    {
        if (!item.isEmpty())
        {
            overridesArray.append(item.toJson());
        }
    }
    object["overrides"] = overridesArray;

    QJsonArray alternatesArray;
    for (const PDFWorksheetAlternate& alternate : alternates)
    {
        alternatesArray.append(alternate.toJson());
    }
    object["alternates"] = alternatesArray;
    object["job"] = job.toJson();

    PDFEstimateWorksheetHelper::writeOptional(object, "materialTaxPercent", materialTaxPercent);
    PDFEstimateWorksheetHelper::writeOptional(object, "overheadProfitPercent", overheadProfitPercent);
    QJsonObject categoryMarkups;
    for (size_t i = 0; i < categoryMarkupPercents.size(); ++i)
    {
        if (!qFuzzyIsNull(categoryMarkupPercents[i]))
        {
            categoryMarkups[PDFEstimator::getCategoryKey(PDFCostCategory(i))] = categoryMarkupPercents[i];
        }
    }
    object["categoryMarkups"] = categoryMarkups;
    object["contingencyPercent"] = contingencyPercent;
    object["bondPercent"] = bondPercent;
    if (extraMobilizations > 0)
    {
        object["extraMobilizations"] = extraMobilizations;
    }
    if (!notToExceed.empty())
    {
        QJsonObject notToExceedObject;
        for (const auto& [label, quantity] : notToExceed)
        {
            notToExceedObject[label] = quantity;
        }
        object["notToExceed"] = notToExceedObject;
    }

    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

PDFEstimateWorksheet PDFEstimateWorksheet::fromJson(const QByteArray& data, bool* ok)
{
    PDFEstimateWorksheet worksheet;

    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(data, &error);
    if (ok)
    {
        *ok = error.error == QJsonParseError::NoError && document.isObject();
    }
    if (!document.isObject())
    {
        return worksheet;
    }

    const QJsonObject object = document.object();

    std::set<QString> ids;
    for (const QJsonValue& value : object["extraLines"].toArray())
    {
        PDFWorksheetExtraLine line = PDFWorksheetExtraLine::fromJson(value.toObject());
        if (line.id.isEmpty() || ids.count(line.id))
        {
            line.id = PDFEstimateLibrary::createId();
        }
        ids.insert(line.id);
        worksheet.extraLines.push_back(std::move(line));
    }

    std::set<QString> keys;
    for (const QJsonValue& value : object["overrides"].toArray())
    {
        PDFWorksheetOverride item = PDFWorksheetOverride::fromJson(value.toObject());
        if (item.key.isEmpty() || item.isEmpty() || !keys.insert(item.key).second)
        {
            continue;
        }
        worksheet.overrides.push_back(std::move(item));
    }

    std::set<QString> alternateIds;
    for (const QJsonValue& value : object["alternates"].toArray())
    {
        PDFWorksheetAlternate alternate = PDFWorksheetAlternate::fromJson(value.toObject());
        if (alternate.id.isEmpty() || !alternateIds.insert(alternate.id).second)
        {
            continue;
        }
        worksheet.alternates.push_back(std::move(alternate));
    }

    worksheet.job = PDFWorksheetJob::fromJson(object["job"].toObject());
    worksheet.materialTaxPercent = PDFEstimateWorksheetHelper::readOptional(object, "materialTaxPercent");
    worksheet.overheadProfitPercent = PDFEstimateWorksheetHelper::readOptional(object, "overheadProfitPercent");
    const QJsonObject categoryMarkups = object["categoryMarkups"].toObject();
    for (size_t i = 0; i < worksheet.categoryMarkupPercents.size(); ++i)
    {
        worksheet.categoryMarkupPercents[i] = PDFEstimateWorksheetHelper::readNumber(categoryMarkups, PDFEstimator::getCategoryKey(PDFCostCategory(i)).toLatin1().constData(), 0.0);
    }
    worksheet.contingencyPercent = PDFEstimateWorksheetHelper::readNumber(object, "contingencyPercent", 0.0);
    worksheet.bondPercent = PDFEstimateWorksheetHelper::readNumber(object, "bondPercent", 0.0);
    worksheet.extraMobilizations = qBound(0, object["extraMobilizations"].toInt(), 1000);
    const QJsonObject notToExceedObject = object["notToExceed"].toObject();
    for (auto it = notToExceedObject.begin(); it != notToExceedObject.end(); ++it)
    {
        const PDFReal quantity = it.value().toDouble(-1.0);
        if (!it.key().isEmpty() && std::isfinite(quantity) && quantity > 0.0)
        {
            worksheet.notToExceed[it.key()] = quantity;
        }
    }
    return worksheet;
}

PDFEstimateWorksheet PDFEstimateWorksheet::load(const PDFDocument* document)
{
    if (!document)
    {
        return PDFEstimateWorksheet();
    }

    const PDFObjectStorage* storage = &document->getStorage();
    const PDFDictionary* catalog = PDFEstimateWorksheetHelper::getCatalog(storage);
    const PDFObject& object = catalog ? storage->getObject(catalog->get(WORKSHEET_KEY)) : storage->getObject(PDFObject());
    if (!object.isStream())
    {
        return PDFEstimateWorksheet();
    }

    try
    {
        return fromJson(document->getDecodedStream(object.getStream()));
    }
    catch (const PDFException&)
    {
        return PDFEstimateWorksheet();
    }
}

void PDFEstimateWorksheet::store(PDFDocumentBuilder* builder, const PDFEstimateWorksheet& worksheet)
{
    const PDFObjectReference catalogReference = builder->getCatalogReference();
    const PDFObjectStorage* storage = builder->getStorage();
    const PDFDictionary* catalogDictionary = storage->getDictionaryFromObject(storage->getObject(catalogReference));
    if (!catalogDictionary)
    {
        return;
    }

    const PDFObject& oldEntry = catalogDictionary->get(WORKSHEET_KEY);
    PDFDictionaryBuilder catalogBuilder(*catalogDictionary);
    if (worksheet.isEmpty())
    {
        if (oldEntry.isReference())
        {
            builder->setObject(oldEntry.getReference(), PDFObject());
        }
        catalogBuilder.removeEntry(WORKSHEET_KEY);
    }
    else
    {
        QByteArray data = worksheet.toJson();
        PDFDictionaryBuilder streamDictionary;
        streamDictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(data.size()));
        PDFObject stream = PDFObject::createStream(PDFStream(std::move(streamDictionary), std::move(data)));

        PDFObjectReference reference;
        if (oldEntry.isReference() && storage->getObject(oldEntry).isStream())
        {
            reference = oldEntry.getReference();
            builder->setObject(reference, std::move(stream));
        }
        else
        {
            reference = builder->addObject(std::move(stream));
        }
        catalogBuilder.setEntry(PDFInplaceOrMemoryString(WORKSHEET_KEY), PDFObject::createReference(reference));
    }

    builder->setObject(catalogReference, PDFObject::createDictionary(std::move(catalogBuilder)));
}

QString PDFEstimateWorksheet::getGroupingName(PDFWorksheetGrouping grouping)
{
    switch (grouping)
    {
        case PDFWorksheetGrouping::Item:
            return PDFTranslationContext::tr("Takeoff Item");
        case PDFWorksheetGrouping::Space:
            return PDFTranslationContext::tr("Space");
        case PDFWorksheetGrouping::Phase:
            return PDFTranslationContext::tr("Phase");
        case PDFWorksheetGrouping::Category:
            return PDFTranslationContext::tr("Category");
        case PDFWorksheetGrouping::Alternate:
            return PDFTranslationContext::tr("Alternate");
        default:
            break;
    }

    return QString();
}

QString PDFEstimateWorksheet::getGroupName(const PDFWorksheetResult& result, const PDFWorksheetRow& row, PDFWorksheetGrouping grouping)
{
    switch (grouping)
    {
        case PDFWorksheetGrouping::Item:
            if (row.rule)
            {
                return PDFTranslationContext::tr("Small Job Rules");
            }
            return row.isExtraLine() ? PDFTranslationContext::tr("Additional Lines") : row.takeoffLabel;
        case PDFWorksheetGrouping::Space:
            return row.space.isEmpty() ? PDFTranslationContext::tr("(No space)") : PDFSpaces::getDisplayName(row.space);
        case PDFWorksheetGrouping::Phase:
            return row.phase.isEmpty() ? PDFTranslationContext::tr("(No phase)") : row.phase;
        case PDFWorksheetGrouping::Category:
            return row.priced ? PDFEstimator::getCategoryName(row.category) : PDFTranslationContext::tr("Not Priced");
        case PDFWorksheetGrouping::Alternate:
            return PDFEstimateWorksheetHelper::getPartName(result, row.alternateId);
        default:
            break;
    }

    return QString();
}

std::vector<QStringList> PDFEstimateWorksheet::createTable(const PDFWorksheetResult& result)
{
    std::vector<QStringList> table;
    table.push_back(QStringList() << PDFTranslationContext::tr("Description")
                                  << PDFTranslationContext::tr("Takeoff Item")
                                  << PDFTranslationContext::tr("Category")
                                  << PDFTranslationContext::tr("Quantity")
                                  << PDFTranslationContext::tr("Unit")
                                  << PDFTranslationContext::tr("Unit Cost")
                                  << PDFTranslationContext::tr("Total")
                                  << PDFTranslationContext::tr("Phase")
                                  << PDFTranslationContext::tr("Space")
                                  << PDFTranslationContext::tr("Bid Part")
                                  << PDFTranslationContext::tr("Note"));

    for (const PDFWorksheetRow& row : result.rows)
    {
        QString note = row.note;
        if (row.excluded)
        {
            note = note.isEmpty() ? PDFTranslationContext::tr("Excluded") : PDFTranslationContext::tr("Excluded - %1").arg(note);
        }

        table.push_back(QStringList() << row.description
                                      << (row.isExtraLine() ? QString() : row.takeoffLabel)
                                      << (row.priced ? PDFEstimator::getCategoryName(row.category) : PDFTranslationContext::tr("Not Priced"))
                                      << PDFMarkupsList::formatValue(row.quantity)
                                      << row.unit
                                      << (row.priced ? PDFPriceListImport::formatUnitCost(row.unitCost) : QString())
                                      << (row.isInBid() ? PDFEstimator::formatCurrency(row.total) : QString())
                                      << row.phase
                                      << (row.space.isEmpty() ? QString() : PDFSpaces::getDisplayName(row.space))
                                      << PDFEstimateWorksheetHelper::getPartName(result, row.alternateId)
                                      << note);
    }

    return table;
}

std::vector<QStringList> PDFEstimateWorksheet::createSummaryTable(const PDFWorksheetResult& result)
{
    std::vector<QStringList> table;
    auto add = [&table](const QString& label, PDFReal value)
    {
        table.push_back(QStringList() << label << PDFEstimator::formatCurrency(value));
    };
    auto addTotal = [&table](const QString& label, PDFReal value)
    {
        table.push_back(QStringList() << label << PDFEstimator::formatCurrency(value) << QStringLiteral("total"));
    };

    const PDFWorksheetTotals& base = result.base;
    for (size_t i = 0; i < base.categoryCosts.size(); ++i)
    {
        if (!qFuzzyIsNull(base.categoryCosts[i]))
        {
            add(PDFEstimator::getCategoryName(PDFCostCategory(i)), base.categoryCosts[i]);
        }
    }
    add(PDFTranslationContext::tr("Cost"), base.cost);
    for (size_t i = 0; i < base.categoryMarkups.size(); ++i)
    {
        if (!qFuzzyIsNull(base.categoryMarkups[i]))
        {
            add(PDFTranslationContext::tr("Markup on %1 (%2 %)").arg(PDFEstimator::getCategoryName(PDFCostCategory(i)), PDFMarkupsList::formatValue(result.categoryMarkupPercents[i])), base.categoryMarkups[i]);
        }
    }
    add(PDFTranslationContext::tr("Sales Tax on Material (%1 %)").arg(PDFMarkupsList::formatValue(result.materialTaxPercent)), base.tax);
    add(PDFTranslationContext::tr("Overhead & Profit (%1 %)").arg(PDFMarkupsList::formatValue(result.overheadProfitPercent)), base.overheadProfit);
    if (!qFuzzyIsNull(result.contingencyPercent))
    {
        add(PDFTranslationContext::tr("Contingency (%1 %)").arg(PDFMarkupsList::formatValue(result.contingencyPercent)), base.contingency);
    }
    if (!qFuzzyIsNull(result.bondPercent))
    {
        add(PDFTranslationContext::tr("Bond (%1 %)").arg(PDFMarkupsList::formatValue(result.bondPercent)), base.bond);
    }
    addTotal(PDFTranslationContext::tr("Base Bid"), base.total);

    for (const PDFWorksheetResult::AlternateTotal& alternate : result.alternates)
    {
        QString label = alternate.alternate.deduct ? PDFTranslationContext::tr("Deduct Alternate: %1").arg(alternate.alternate.name)
                                                   : PDFTranslationContext::tr("Add Alternate: %1").arg(alternate.alternate.name);
        if (alternate.alternate.option)
        {
            label = alternate.alternate.deduct ? PDFTranslationContext::tr("Deduct Option: %1 (not in the total)").arg(alternate.alternate.name)
                                               : PDFTranslationContext::tr("Option: %1 (not in the total)").arg(alternate.alternate.name);
        }
        else if (alternate.alternate.accepted)
        {
            label = PDFTranslationContext::tr("%1 (accepted)").arg(label);
        }
        add(label, alternate.amount);
    }

    if (!result.alternates.empty())
    {
        addTotal(PDFTranslationContext::tr("Total with Accepted Alternates"), result.total);
    }

    if (base.laborHours > 0.0)
    {
        table.push_back(QStringList() << PDFTranslationContext::tr("Labor Hours (base bid)") << PDFMarkupsList::formatValue(base.laborHours));
    }

    return table;
}

QByteArray PDFEstimateWorksheet::createXlsx(const PDFWorksheetResult& result, const PDFWorksheetJob& job, bool compress)
{
    using Cell = PDFXlsxWorkbook::Cell;
    using Row = PDFXlsxWorkbook::Row;

    PDFXlsxWorkbook workbook;

    // Sheet of the lines in the bid: G = D * F, the summary sums G by C (category) and J (part of the bid)
    std::vector<Row> rows;
    Row header;
    const std::vector<QStringList> table = createTable(result);
    for (const QString& text : table.front())
    {
        header.push_back(Cell::createText(text, PDFXlsxWorkbook::StyleBold));
    }
    rows.push_back(header);

    for (const PDFWorksheetRow& row : result.rows)
    {
        if (!row.isInBid())
        {
            continue;
        }

        const QString rowName = QString::number(rows.size() + 1);
        rows.push_back({ Cell::createText(row.description),
                         Cell::createText(row.isExtraLine() ? QString() : row.takeoffLabel),
                         Cell::createText(PDFEstimator::getCategoryName(row.category)),
                         Cell::createNumber(row.quantity, PDFXlsxWorkbook::StyleNumber),
                         Cell::createText(row.unit),
                         Cell::createNumber(row.unitCost, PDFXlsxWorkbook::StyleUnitPrice),
                         Cell::createFormula(QString("D%1*F%1").arg(rowName), row.total, PDFXlsxWorkbook::StyleCurrency),
                         Cell::createText(row.phase),
                         Cell::createText(row.space.isEmpty() ? QString() : PDFSpaces::getDisplayName(row.space)),
                         Cell::createText(PDFEstimateWorksheetHelper::getPartName(result, row.alternateId)),
                         Cell::createText(row.note) });
    }
    const int lastLineRow = qMax(2, int(rows.size()));
    const QString linesSheet = workbook.addSheet(PDFTranslationContext::tr("Worksheet"), std::move(rows), { 36, 18, 13, 12, 8, 14, 14, 14, 14, 20, 30 }, 1);

    auto getRange = [&linesSheet, lastLineRow](const QString& column)
    {
        return QString("%1!$%2$2:$%2$%3").arg(PDFXlsxWorkbook::quoteSheetName(linesSheet), column).arg(lastLineRow);
    };

    // Sheet of the bid summary: rates first, then a block of each part of the bid
    std::vector<Row> summary;
    const QString title = job.projectName.isEmpty() ? PDFTranslationContext::tr("Bid Summary") : PDFTranslationContext::tr("Bid Summary - %1").arg(job.projectName);
    summary.push_back({ Cell::createText(title, PDFXlsxWorkbook::StyleTitle) });
    if (!job.client.isEmpty())
    {
        summary.push_back({ Cell::createText(PDFTranslationContext::tr("Client")), Cell::createText(job.client) });
    }
    if (!job.bidDate.isEmpty())
    {
        summary.push_back({ Cell::createText(PDFTranslationContext::tr("Bid Date")), Cell::createText(job.bidDate) });
    }
    summary.push_back({ });
    summary.push_back({ Cell::createText(PDFTranslationContext::tr("Rates"), PDFXlsxWorkbook::StyleBold) });

    auto addRate = [&summary](const QString& label, PDFReal percent)
    {
        summary.push_back({ Cell::createText(label), Cell::createNumber(percent / 100.0, PDFXlsxWorkbook::StylePercent) });
        return QString("$B$%1").arg(summary.size());
    };

    std::array<QString, size_t(PDFCostCategory::LastCategory)> categoryRates;
    for (size_t i = 0; i < categoryRates.size(); ++i)
    {
        categoryRates[i] = addRate(PDFTranslationContext::tr("Markup on %1").arg(PDFEstimator::getCategoryName(PDFCostCategory(i))), result.categoryMarkupPercents[i]);
    }
    const QString taxRate = addRate(PDFTranslationContext::tr("Sales Tax on Material"), result.materialTaxPercent);
    const QString overheadRate = addRate(PDFTranslationContext::tr("Overhead & Profit"), result.overheadProfitPercent);
    const QString contingencyRate = addRate(PDFTranslationContext::tr("Contingency"), result.contingencyPercent);
    const QString bondRate = addRate(PDFTranslationContext::tr("Bond"), result.bondPercent);

    auto addPart = [&](const QString& partName, const PDFWorksheetTotals& totals, PDFReal sign) -> int
    {
        summary.push_back({ });
        summary.push_back({ Cell::createText(partName, PDFXlsxWorkbook::StyleBold),
                            Cell::createText(PDFTranslationContext::tr("Cost"), PDFXlsxWorkbook::StyleBold),
                            Cell::createText(PDFTranslationContext::tr("Markup"), PDFXlsxWorkbook::StyleBold) });

        const int firstCategoryRow = int(summary.size()) + 1;
        int materialRow = firstCategoryRow;
        for (size_t i = 0; i < totals.categoryCosts.size(); ++i)
        {
            const QString categoryName = PDFEstimator::getCategoryName(PDFCostCategory(i));
            const QString rowName = QString::number(summary.size() + 1);
            if (PDFCostCategory(i) == PDFCostCategory::Material)
            {
                materialRow = int(summary.size()) + 1;
            }
            summary.push_back({ Cell::createText(categoryName),
                                Cell::createFormula(QString("SUMIFS(%1,%2,%3,%4,%5)").arg(getRange("G"), getRange("C"), PDFXlsxWorkbook::getExactCriterion(categoryName),
                                                                                          getRange("J"), PDFXlsxWorkbook::getExactCriterion(partName)),
                                                    totals.categoryCosts[i], PDFXlsxWorkbook::StyleCurrency),
                                Cell::createFormula(QString("B%1*%2").arg(rowName, categoryRates[i]), totals.categoryMarkups[i], PDFXlsxWorkbook::StyleCurrency) });
        }
        const int lastCategoryRow = int(summary.size());

        auto addValue = [&summary](const QString& label, const QString& formula, PDFReal value, bool bold)
        {
            summary.push_back({ Cell::createText(label, bold ? PDFXlsxWorkbook::StyleBold : PDFXlsxWorkbook::StyleDefault),
                                Cell(),
                                Cell::createFormula(formula, value, bold ? PDFXlsxWorkbook::StyleBoldCurrency : PDFXlsxWorkbook::StyleCurrency) });
            return int(summary.size());
        };

        const PDFReal subtotal = totals.cost + totals.categoryMarkup + totals.tax;
        const int costRow = addValue(PDFTranslationContext::tr("Cost with Markups"), QString("SUM(B%1:C%2)").arg(firstCategoryRow).arg(lastCategoryRow), totals.cost + totals.categoryMarkup, false);
        const int taxRow = addValue(PDFTranslationContext::tr("Sales Tax on Material"), QString("B%1*%2").arg(materialRow).arg(taxRate), totals.tax, false);
        const int subtotalRow = addValue(PDFTranslationContext::tr("Subtotal"), QString("C%1+C%2").arg(costRow).arg(taxRow), subtotal, true);
        const int overheadRow = addValue(PDFTranslationContext::tr("Overhead & Profit"), QString("C%1*%2").arg(subtotalRow).arg(overheadRate), totals.overheadProfit, false);
        const int contingencyRow = addValue(PDFTranslationContext::tr("Contingency"), QString("(C%1+C%2)*%3").arg(subtotalRow).arg(overheadRow).arg(contingencyRate), totals.contingency, false);
        const int bondRow = addValue(PDFTranslationContext::tr("Bond"), QString("(C%1+C%2+C%3)*%4").arg(subtotalRow).arg(overheadRow).arg(contingencyRow).arg(bondRate), totals.bond, false);
        return addValue(PDFTranslationContext::tr("Total of %1").arg(partName),
                        QString("%1ROUND(C%2+C%3+C%4+C%5,2)").arg(sign < 0.0 ? QStringLiteral("-") : QString()).arg(subtotalRow).arg(overheadRow).arg(contingencyRow).arg(bondRow),
                        sign * totals.total, true);
    };

    const int baseRow = addPart(PDFTranslationContext::tr("Base Bid"), result.base, 1.0);
    QString totalFormula = QString("C%1").arg(baseRow);
    for (const PDFWorksheetResult::AlternateTotal& alternate : result.alternates)
    {
        const int alternateRow = addPart(alternate.alternate.name, alternate.totals, alternate.alternate.deduct ? -1.0 : 1.0);
        if (alternate.alternate.isInTotal())
        {
            totalFormula += QString("+C%1").arg(alternateRow);
        }
    }

    summary.push_back({ });
    summary.push_back({ Cell::createText(PDFTranslationContext::tr("Bid Total (base bid and accepted alternates)"), PDFXlsxWorkbook::StyleBold),
                        Cell(),
                        Cell::createFormula(totalFormula, result.total, PDFXlsxWorkbook::StyleBoldCurrency) });

    workbook.addSheet(PDFTranslationContext::tr("Bid Summary"), std::move(summary), { 40, 16, 16 });
    return workbook.create(compress);
}

QString PDFWorksheetResult::getPlaceholderError() const
{
    if (!hasPlaceholders())
    {
        return QString();
    }

    constexpr int MAX_LISTED = 8;
    QStringList listed = placeholderItems.mid(0, MAX_LISTED);
    if (placeholderItems.size() > MAX_LISTED)
    {
        listed << PDFTranslationContext::tr("and %1 more").arg(placeholderItems.size() - MAX_LISTED);
    }
    return PDFTranslationContext::tr("The quote uses %n placeholder price(s): %1. Enter the real prices in the price library or in the worksheet first.", nullptr, int(placeholderItems.size())).arg(listed.join(QStringLiteral(", ")));
}

QString PDFWorksheetResult::getFinalQuoteError() const
{
    QStringList errors;
    if (!unreadFiles.isEmpty())
    {
        errors << PDFEstimator::getUnreadFilesError(unreadFiles);
    }
    if (hasPlaceholders())
    {
        errors << getPlaceholderError();
    }
    return errors.join(QLatin1Char('\n'));
}

QString PDFEstimateWorksheet::createProposalHtml(const PDFWorksheetResult& result, const PDFWorksheetJob& job, const QDate& date, bool draft)
{
    auto escape = [](const QString& text) { return text.toHtmlEscaped().replace(QLatin1Char('\n'), QLatin1String("<br>")); };
    auto addList = [&escape](QString& html, const QString& title, const QString& text)
    {
        QStringList items;
        for (const QString& line : text.split(QLatin1Char('\n')))
        {
            if (!line.trimmed().isEmpty())
            {
                items << QString("<li>%1</li>").arg(escape(line.trimmed()));
            }
        }
        if (!items.isEmpty())
        {
            html += QString("<h3>%1</h3><ul>%2</ul>").arg(escape(title), items.join(QString()));
        }
    };

    QString html;
    html += QLatin1String("<html><body style=\"font-family: sans-serif; font-size: 10pt;\">");
    if (draft)
    {
        html += QString("<p style=\"font-size: 14pt; font-weight: bold; color: #c00000;\">%1</p>").arg(escape(PDFTranslationContext::tr("DRAFT - not for sending")));
        if (!result.isFinalQuoteAllowed())
        {
            html += QString("<p style=\"color: #c00000;\">%1</p>").arg(escape(result.getFinalQuoteError()));
        }
    }
    if (!job.company.isEmpty())
    {
        html += QString("<p style=\"font-size: 16pt; font-weight: bold;\">%1</p>").arg(escape(job.company));
    }
    if (!job.companyAddress.isEmpty())
    {
        html += QString("<p>%1</p>").arg(escape(job.companyAddress));
    }
    html += QString("<p>%1</p>").arg(escape(QLocale().toString(date, QLocale::LongFormat)));

    if (!job.client.isEmpty() || !job.clientAddress.isEmpty())
    {
        QStringList clientLines;
        for (const QString& text : { job.client.trimmed(), job.clientAddress.trimmed() })
        {
            if (!text.isEmpty())
            {
                clientLines << escape(text);
            }
        }
        html += QString("<p>%1</p>").arg(clientLines.join(QStringLiteral("<br>")));
    }
    if (!job.attention.isEmpty())
    {
        html += QString("<p>%1</p>").arg(escape(PDFTranslationContext::tr("Attn: %1").arg(job.attention)));
    }

    QString subject = PDFTranslationContext::tr("Proposal");
    if (!job.projectName.isEmpty())
    {
        subject = PDFTranslationContext::tr("Proposal - %1").arg(job.projectName);
    }
    html += QString("<h2>%1</h2>").arg(escape(subject));
    if (!job.projectAddress.isEmpty())
    {
        html += QString("<p>%1</p>").arg(escape(job.projectAddress));
    }

    if (!job.intro.trimmed().isEmpty())
    {
        html += QString("<p>%1</p>").arg(escape(job.intro.trimmed()));
    }
    else if (job.lumpSumQuote)
    {
        html += QString("<p>%1</p>").arg(escape(PDFTranslationContext::tr("We propose to furnish the labor and material for the work described below for the following lump sum.")));
    }
    else
    {
        html += QString("<p>%1</p>").arg(escape(PDFTranslationContext::tr("We propose to furnish the labor and material for the work described below for the following amounts.")));
    }

    const bool hasScopeLines = job.lumpSumQuote && !result.scopeLines.empty();
    if (!job.scope.trimmed().isEmpty() || hasScopeLines)
    {
        html += QString("<h3>%1</h3>").arg(escape(PDFTranslationContext::tr("Scope of Work")));
        if (!job.scope.trimmed().isEmpty())
        {
            html += QString("<p>%1</p>").arg(escape(job.scope.trimmed()));
        }
        if (hasScopeLines)
        {
            QStringList scopeItems;
            for (const PDFWorksheetScopeLine& line : result.scopeLines)
            {
                scopeItems << QString("<li>%1</li>").arg(escape(line.getText()));
            }
            html += QString("<ul>%1</ul>").arg(scopeItems.join(QString()));
        }
    }

    html += QLatin1String("<table cellspacing=\"0\" cellpadding=\"4\" style=\"border-collapse: collapse;\" width=\"100%\">");
    auto addAmountRow = [&html, &escape](const QString& label, PDFReal value, bool bold)
    {
        const QString style = bold ? QStringLiteral(" style=\"font-weight: bold;\"") : QString();
        html += QString("<tr><td%1>%2</td><td align=\"right\"%1>%3</td></tr>").arg(style, escape(label), escape(PDFEstimator::formatCurrency(value)));
    };

    if (job.itemizedProposal && !job.lumpSumQuote)
    {
        // Prices for the customer: the tax is in the material, the overhead and profit and the
        // contingency are spread into the categories, they are not the business of the customer
        const PDFWorksheetTotals& base = result.base;
        const PDFReal subtotal = base.cost + base.categoryMarkup + base.tax;
        const PDFReal multiplier = !qFuzzyIsNull(subtotal) ? (subtotal + base.overheadProfit + base.contingency) / subtotal : 1.0;
        std::vector<std::pair<QString, PDFReal>> amounts;
        for (size_t i = 0; i < base.categoryCosts.size(); ++i)
        {
            const bool isMaterial = PDFCostCategory(i) == PDFCostCategory::Material;
            const PDFReal value = (base.categoryCosts[i] + base.categoryMarkups[i] + (isMaterial ? base.tax : 0.0)) * multiplier;
            if (!qFuzzyIsNull(value))
            {
                const QString name = PDFEstimator::getCategoryName(PDFCostCategory(i));
                amounts.emplace_back(isMaterial && !qFuzzyIsNull(base.tax) ? PDFTranslationContext::tr("%1 (sales tax included)").arg(name) : name, std::round(value * 100.0) / 100.0);
            }
        }
        if (!amounts.empty())
        {
            // The rows add up to the printed total, the cent of the rounding is in the largest row
            PDFReal difference = std::round(base.total * 100.0) / 100.0 - std::round(base.bond * 100.0) / 100.0;
            for (const auto& [name, amount] : amounts)
            {
                difference -= amount;
            }
            std::max_element(amounts.begin(), amounts.end(), [](const auto& left, const auto& right) { return left.second < right.second; })->second += difference;
        }
        for (const auto& [name, amount] : amounts)
        {
            addAmountRow(name, amount, false);
        }
        if (!qFuzzyIsNull(base.bond))
        {
            addAmountRow(PDFTranslationContext::tr("Bond"), base.bond, false);
        }
    }
    addAmountRow(job.lumpSumQuote ? PDFTranslationContext::tr("Lump Sum") : PDFTranslationContext::tr("Base Bid"), result.base.total, true);
    html += QLatin1String("</table>");

    const bool hasAlternates = std::any_of(result.alternates.cbegin(), result.alternates.cend(), [](const PDFWorksheetResult::AlternateTotal& alternate) { return !alternate.alternate.option; });
    const bool hasAcceptedAlternates = std::any_of(result.alternates.cbegin(), result.alternates.cend(), [](const PDFWorksheetResult::AlternateTotal& alternate) { return alternate.alternate.isInTotal(); });
    const bool hasOptions = std::any_of(result.alternates.cbegin(), result.alternates.cend(), [](const PDFWorksheetResult::AlternateTotal& alternate) { return alternate.alternate.option; });
    if (hasAlternates)
    {
        html += QString("<h3>%1</h3>").arg(escape(PDFTranslationContext::tr("Alternates")));
        html += QLatin1String("<table cellspacing=\"0\" cellpadding=\"4\" width=\"100%\">");
        int number = 1;
        for (const PDFWorksheetResult::AlternateTotal& alternate : result.alternates)
        {
            if (alternate.alternate.option)
            {
                continue;
            }
            const QString label = alternate.alternate.deduct ? PDFTranslationContext::tr("Alternate %1 - %2 (deduct)").arg(number).arg(alternate.alternate.name)
                                                             : PDFTranslationContext::tr("Alternate %1 - %2 (add)").arg(number).arg(alternate.alternate.name);
            addAmountRow(alternate.alternate.isInTotal() ? PDFTranslationContext::tr("%1 - accepted").arg(label) : label, alternate.amount, false);
            ++number;
        }
        if (hasAcceptedAlternates)
        {
            addAmountRow(PDFTranslationContext::tr("Total with Accepted Alternates"), result.total, true);
        }
        html += QLatin1String("</table>");
    }
    if (hasOptions)
    {
        html += QString("<h3>%1</h3>").arg(escape(PDFTranslationContext::tr("Options")));
        html += QString("<p>%1</p>").arg(escape(PDFTranslationContext::tr("Options are priced separately and are not included in the base bid.")));
        html += QLatin1String("<table cellspacing=\"0\" cellpadding=\"4\" width=\"100%\">");
        int number = 1;
        for (const PDFWorksheetResult::AlternateTotal& alternate : result.alternates)
        {
            if (!alternate.alternate.option)
            {
                continue;
            }
            const QString label = alternate.alternate.deduct ? PDFTranslationContext::tr("Option %1 - %2 (deduct)").arg(number).arg(alternate.alternate.name)
                                                             : PDFTranslationContext::tr("Option %1 - %2 (add)").arg(number).arg(alternate.alternate.name);
            addAmountRow(label, alternate.amount, false);
            ++number;
        }
        html += QLatin1String("</table>");
    }

    addList(html, PDFTranslationContext::tr("Inclusions"), job.inclusions);
    const QStringList exclusions = PDFEstimateWorksheetHelper::getLines(job.exclusions);
    if (job.lumpSumQuote && !exclusions.isEmpty())
    {
        // Exclusions are lines of the quote at $0.00, so nobody reads them as included
        html += QString("<h3>%1</h3>").arg(escape(PDFTranslationContext::tr("Exclusions")));
        html += QLatin1String("<table cellspacing=\"0\" cellpadding=\"4\" width=\"100%\">");
        for (const QString& exclusion : exclusions)
        {
            addAmountRow(exclusion, 0.0, false);
        }
        html += QLatin1String("</table>");
    }
    else
    {
        addList(html, PDFTranslationContext::tr("Exclusions"), job.exclusions);
    }
    addList(html, PDFTranslationContext::tr("Assumptions"), PDFEstimateWorksheetHelper::getAssumptions(job, result).join(QLatin1Char('\n')));
    if (!job.terms.trimmed().isEmpty())
    {
        html += QString("<h3>%1</h3><p>%2</p>").arg(escape(PDFTranslationContext::tr("Terms and Conditions")), escape(job.terms.trimmed()));
    }

    if (job.validityDays > 0)
    {
        html += QString("<p>%1</p>").arg(escape(PDFTranslationContext::tr("This proposal is valid for %n day(s) from the date above.", nullptr, job.validityDays)));
    }

    html += QString("<p><a name=\"%1\"></a>%2</p>").arg(QLatin1String(PDFEstimateWorksheetHelper::SIGNATURE_ANCHOR), escape(PDFTranslationContext::tr("Respectfully submitted,")));
    html += QString("<p><br><br>______________________________<br>%1</p>").arg(escape(job.estimator.isEmpty() ? job.company : job.estimator));
    html += QString("<p><br>%1<br><br>______________________________&nbsp;&nbsp;&nbsp;%2 ______________</p>")
                .arg(escape(PDFTranslationContext::tr("Accepted by:")), escape(PDFTranslationContext::tr("Date:")));
    html += QLatin1String("</body></html>");
    return html;
}

QString PDFEstimateWorksheet::createQuoteText(const PDFWorksheetResult& result, const PDFWorksheetJob& job)
{
    QStringList lines;
    auto addLine = [&lines](const QString& description, const QString& amount)
    {
        QString text = description.simplified();
        text.replace(QLatin1Char('\t'), QLatin1Char(' '));
        lines << QString("%1\t%2").arg(text, amount);
    };
    auto formatAmount = [](PDFReal value) { return PDFEstimator::formatCurrency(value); };

    QString title = job.lumpSumQuote ? PDFTranslationContext::tr("Lump sum") : PDFTranslationContext::tr("Base bid");
    if (!job.projectName.isEmpty())
    {
        title = PDFTranslationContext::tr("%1 - %2").arg(title, job.projectName);
    }
    addLine(title, formatAmount(result.base.total));
    for (const QString& scopeLine : PDFEstimateWorksheetHelper::getLines(job.scope))
    {
        addLine(scopeLine, QString());
    }
    if (job.lumpSumQuote)
    {
        for (const PDFWorksheetScopeLine& line : result.scopeLines)
        {
            addLine(line.getText(), QString());
        }
    }

    int alternateNumber = 1;
    int optionNumber = 1;
    bool hasAcceptedAlternates = false;
    for (const PDFWorksheetResult::AlternateTotal& alternate : result.alternates)
    {
        // The amount is in the text, so the options and alternates are not added into the total of the estimate
        const QString name = alternate.alternate.option ? PDFTranslationContext::tr("Option %1 - %2 (not included): %3").arg(optionNumber++).arg(alternate.alternate.name, formatAmount(alternate.amount))
                                                        : PDFTranslationContext::tr("Alternate %1 - %2: %3").arg(alternateNumber++).arg(alternate.alternate.name, formatAmount(alternate.amount));
        const bool isAccepted = alternate.alternate.isInTotal();
        hasAcceptedAlternates = hasAcceptedAlternates || isAccepted;
        addLine(isAccepted ? PDFTranslationContext::tr("%1 - accepted").arg(name) : name, QString());
    }
    if (hasAcceptedAlternates)
    {
        addLine(PDFTranslationContext::tr("Total with accepted alternates: %1").arg(formatAmount(result.total)), QString());
    }

    for (const QString& inclusion : PDFEstimateWorksheetHelper::getLines(job.inclusions))
    {
        addLine(PDFTranslationContext::tr("Included: %1").arg(inclusion), QString());
    }
    for (const QString& exclusion : PDFEstimateWorksheetHelper::getLines(job.exclusions))
    {
        addLine(PDFTranslationContext::tr("Excluded: %1").arg(exclusion), formatAmount(0.0));
    }
    for (const QString& assumption : PDFEstimateWorksheetHelper::getAssumptions(job, result))
    {
        addLine(assumption, QString());
    }

    return lines.join(QLatin1Char('\n'));
}

bool PDFEstimateWorksheet::writeProposal(const QString& fileName, const PDFWorksheetResult& result, const PDFWorksheetJob& job, const QDate& date, QString* errorMessage, bool draft)
{
    if (!draft && !result.isFinalQuoteAllowed())
    {
        if (errorMessage)
        {
            *errorMessage = result.getFinalQuoteError();
        }
        return false;
    }

    // An earlier proposal is replaced only by a completely written one
    QSaveFile file(fileName);
    if (!file.open(QFile::WriteOnly))
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("Can't write the file '%1': %2").arg(fileName, file.errorString());
        }
        return false;
    }

    {
        QPdfWriter writer(&file);
        // The margin of 2 cm with the page number is drawn by the document
        writer.setPageLayout(QPageLayout(QPageSize(QPageSize::Letter), QPageLayout::Portrait, QMarginsF(0, 0, 0, 0), QPageLayout::Point));
        writer.setResolution(300);
        writer.setTitle(job.projectName.isEmpty() ? PDFTranslationContext::tr("Proposal") : PDFTranslationContext::tr("Proposal - %1").arg(job.projectName));
        writer.setCreator(QStringLiteral("PDF4QT"));

        QTextDocument document;
        document.setHtml(createProposalHtml(result, job, date, draft));
        PDFEstimateWorksheetHelper::printDocument(document, writer);
    }

    if (file.error() != QFile::NoError || !file.commit())
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("Can't write the file '%1': %2").arg(fileName, file.errorString());
        }
        return false;
    }

    return true;
}

bool PDFEstimateWorksheet::writeXlsx(const QString& fileName, const PDFWorksheetResult& result, const PDFWorksheetJob& job, QString* errorMessage)
{
    if (!result.unreadFiles.isEmpty())
    {
        if (errorMessage)
        {
            *errorMessage = PDFEstimator::getUnreadFilesError(result.unreadFiles);
        }
        return false;
    }

    QSaveFile file(fileName);
    if (!file.open(QFile::WriteOnly) || file.write(createXlsx(result, job)) < 0 || !file.commit())
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("Can't write the file '%1': %2").arg(fileName, file.errorString());
        }
        return false;
    }

    return true;
}

}   // namespace pdf
