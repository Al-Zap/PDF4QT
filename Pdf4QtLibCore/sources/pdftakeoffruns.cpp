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

#include "pdftakeoffruns.h"
#include "pdftakeoffitems.h"
#include "pdfestimate.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfutils.h"

#include <QLineF>

#include <map>
#include <set>

namespace pdf
{

/// Helper functions of the runs
class PDFTakeoffRunsHelper
{
public:
    PDFTakeoffRunsHelper() = delete;

    /// Returns the key of the name (case and spaces ignored)
    static QString getNameKey(const QString& name) { return name.simplified().toCaseFolded(); }

    /// Returns the text of the value of the property (empty for a blank or an error)
    static QString getText(const PDFTakeoffFormulaContext& context, PDFTakeoffRuns::Property property);

    /// Returns the number of the property, the default, if it is blank or not a number;
    /// the error is stored, if the value is an error
    static PDFReal getNumber(const PDFTakeoffFormulaContext& context, PDFTakeoffRuns::Property property, PDFReal defaultValue, QString& error);

    /// Joins the texts (each once, in the order of their first occurence)
    static void addText(QString& texts, const QString& text);

    /// Formats the length in feet without decimals
    static QString formatFeet(PDFReal feet) { return QString::number(qRound64(feet)); }
};

QString PDFTakeoffRunsHelper::getText(const PDFTakeoffFormulaContext& context, PDFTakeoffRuns::Property property)
{
    bool found = false;
    const PDFExpression::Value value = context.getPropertyValue(PDFTakeoffRuns::getPropertyName(property), found);
    if (!found || value.isError() || value.isBlank())
    {
        return QString();
    }
    if (value.isNumber())
    {
        return QString::number(value.number, 'g', 10);
    }
    return value.text.trimmed();
}

PDFReal PDFTakeoffRunsHelper::getNumber(const PDFTakeoffFormulaContext& context, PDFTakeoffRuns::Property property, PDFReal defaultValue, QString& error)
{
    bool found = false;
    const PDFExpression::Value value = context.getPropertyValue(PDFTakeoffRuns::getPropertyName(property), found);
    if (!found || value.isBlank())
    {
        return defaultValue;
    }
    if (value.isError())
    {
        if (error.isEmpty())
        {
            error = value.text;
        }
        return defaultValue;
    }

    PDFReal number = 0.0;
    if (value.isNumber())
    {
        number = value.number;
    }
    else if (!value.toNumber(number))
    {
        return defaultValue;
    }
    return std::isfinite(number) ? number : defaultValue;
}

void PDFTakeoffRunsHelper::addText(QString& texts, const QString& text)
{
    if (text.isEmpty())
    {
        return;
    }

    const QStringList parts = texts.split(QStringLiteral(", "), Qt::SkipEmptyParts);
    if (!parts.contains(text, Qt::CaseInsensitive))
    {
        texts = texts.isEmpty() ? text : QString("%1, %2").arg(texts, text);
    }
}

QString PDFTakeoffRuns::getPropertyName(Property property)
{
    switch (property)
    {
        case Property::Panel:
            return PDFTranslationContext::tr("Panel");
        case Property::Circuit:
            return PDFTranslationContext::tr("Circuit");
        case Property::ConduitSize:
            return PDFTranslationContext::tr("Conduit Size");
        case Property::Conductors:
            return PDFTranslationContext::tr("Conductors");
        case Property::ConductorSize:
            return PDFTranslationContext::tr("Conductor Size");
        case Property::DropLength:
            return PDFTranslationContext::tr("Drop Length");
        case Property::ExtraDrops:
            return PDFTranslationContext::tr("Extra Drops");
        case Property::WastePercent:
            return PDFTranslationContext::tr("Waste %");
        case Property::Homerun:
            return PDFTranslationContext::tr("Homerun");
        case Property::HomerunLength:
            return PDFTranslationContext::tr("Homerun Length");
        case Property::ConduitLength:
            return PDFTranslationContext::tr("Conduit Length");
        case Property::DropTotal:
            return PDFTranslationContext::tr("Drop Total");
        case Property::WireLength:
            return PDFTranslationContext::tr("Wire Length");
        default:
            break;
    }

    Q_ASSERT(false);
    return QString();
}

PDFTakeoffPropertyList PDFTakeoffRuns::createRunProperties()
{
    auto name = [](Property property) { return getPropertyName(property); };
    const QString ft = PDFTranslationContext::tr("ft");

    // Conduit: measured run and the homerun to the panel. Drops: detected fixtures
    // and the extra drops (fixtures without a marker), never negative. Wire: all
    // conductors of the conduit and the drops with the waste.
    const QString conduitFormula = QString("= [LengthFt] + If([%1] > 0, [%2], 0)").arg(name(Property::Homerun), name(Property::HomerunLength));
    const QString dropFormula = QString("= Max([Drops] + [%1], 0) * [%2]").arg(name(Property::ExtraDrops), name(Property::DropLength));
    const QString wireFormula = QString("= ([%1] + [%2]) * (1 + [%3] / 100) * [%4]").arg(name(Property::ConduitLength), name(Property::DropTotal), name(Property::WastePercent), name(Property::Conductors));

    return { { name(Property::Panel), QString(), QString() },
             { name(Property::Circuit), QString(), QString() },
             { name(Property::ConduitSize), QStringLiteral("1"), PDFTranslationContext::tr("in") },
             { name(Property::Conductors), QStringLiteral("3"), QString() },
             { name(Property::ConductorSize), QStringLiteral("#10"), QString() },
             { name(Property::DropLength), QStringLiteral("10"), ft },
             { name(Property::ExtraDrops), QStringLiteral("0"), QString() },
             { name(Property::WastePercent), QStringLiteral("10"), QStringLiteral("%") },
             { name(Property::Homerun), QStringLiteral("0"), QString() },
             { name(Property::HomerunLength), QStringLiteral("50"), ft },
             { name(Property::ConduitLength), conduitFormula, ft },
             { name(Property::DropTotal), dropFormula, ft },
             { name(Property::WireLength), wireFormula, ft } };
}

int PDFTakeoffRuns::addMissingRunProperties(PDFTakeoffPropertyList& properties)
{
    int added = 0;
    for (const PDFTakeoffProperty& runProperty : createRunProperties())
    {
        const QString key = PDFTakeoffRunsHelper::getNameKey(runProperty.name);
        const bool exists = std::any_of(properties.cbegin(), properties.cend(), [&key](const PDFTakeoffProperty& property) { return PDFTakeoffRunsHelper::getNameKey(property.name) == key; });
        if (!exists)
        {
            properties.push_back(runProperty);
            ++added;
        }
    }
    return added;
}

PDFTakeoffItem PDFTakeoffRuns::createRunItem(const QString& name, const QString& folder)
{
    PDFTakeoffItem item;
    item.id = PDFEstimateLibrary::createId();
    item.name = name.trimmed();
    item.folder = PDFTakeoffItemLibrary::normalizeFolder(folder);
    item.kind = PDFTakeoffItemKind::Length;
    item.run = true;
    item.color = QColor(0, 102, 204);
    item.lineWidth = 2.0;
    item.description = PDFTranslationContext::tr("Conduit run with wire, a drop at each fixture it touches");
    item.properties = createRunProperties();
    return item;
}

PDFTakeoffItem PDFTakeoffRuns::getDefaultRunItem()
{
    PDFTakeoffItem item = createRunItem(PDFTranslationContext::tr("Conduit Run"), PDFTranslationContext::tr("Site Lighting") + QStringLiteral("/") + PDFTranslationContext::tr("Runs"));
    item.id = QString::fromLatin1(DEFAULT_RUN_ITEM_ID);
    return item;
}

const PDFTakeoffItem* PDFTakeoffRuns::findRunItem(const PDFTakeoffItemLibrary& library)
{
    const PDFTakeoffItem* result = nullptr;
    for (const PDFTakeoffItem& item : library.items)
    {
        if (item.isRun() && item.isValid() && (!result || PDFStringUtils::isNaturallyLess(item.getPath(), result->getPath())))
        {
            result = &item;
        }
    }
    return result;
}

QPolygonF PDFTakeoffRuns::getRunPoints(const PDFObjectStorage* storage, const PDFDictionary* annotationDictionary)
{
    QPolygonF polygon;
    if (!storage || !annotationDictionary)
    {
        return polygon;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    const QByteArray subtype = loader.readNameFromDictionary(annotationDictionary, "Subtype");
    std::vector<PDFReal> coordinates;
    if (subtype == "PolyLine" || subtype == "Polygon")
    {
        coordinates = loader.readNumberArrayFromDictionary(annotationDictionary, "Vertices");
    }
    else if (subtype == "Line")
    {
        coordinates = loader.readNumberArrayFromDictionary(annotationDictionary, "L");
    }

    for (size_t i = 0; i + 1 < coordinates.size(); i += 2)
    {
        polygon << QPointF(coordinates[i], coordinates[i + 1]);
    }

    // A closed shape goes back to its first point
    if (subtype == "Polygon" && polygon.size() > 2)
    {
        polygon << polygon.front();
    }

    return polygon;
}

PDFReal PDFTakeoffRuns::getDistance(const QPolygonF& polyline, const QPointF& point)
{
    if (polyline.isEmpty())
    {
        return std::numeric_limits<PDFReal>::infinity();
    }

    PDFReal distance = QLineF(polyline.front(), point).length();
    for (qsizetype i = 1; i < polyline.size(); ++i)
    {
        const QPointF a = polyline[i - 1];
        const QPointF b = polyline[i];
        const QPointF ab = b - a;
        const PDFReal lengthSquared = QPointF::dotProduct(ab, ab);
        PDFReal t = 0.0;
        if (lengthSquared > 0.0)
        {
            t = qBound(0.0, QPointF::dotProduct(point - a, ab) / lengthSquared, 1.0);
        }
        distance = qMin(distance, QLineF(a + ab * t, point).length());
    }
    return distance;
}

bool PDFTakeoffRuns::isTouching(const QPolygonF& run, const QRectF& markerRectangle, PDFReal tolerance)
{
    if (run.size() < 2 || !markerRectangle.isValid())
    {
        return false;
    }

    const PDFReal radius = qMax(markerRectangle.width(), markerRectangle.height()) * 0.5;
    return getDistance(run, markerRectangle.center()) <= radius + tolerance;
}

QString PDFTakeoffRuns::getDropPropertyName()
{
    return PDFTranslationContext::tr("Drop");
}

bool PDFTakeoffRuns::isDropFixture(const PDFMarkupsListItem& item)
{
    if (item.kind != PDFMarkupKind::Count || !PDFEstimator::isPriced(item))
    {
        return false;
    }

    bool found = false;
    const PDFExpression::Value value = PDFTakeoffFormulaContext(item).getPropertyValue(getDropPropertyName(), found);
    if (!found || value.isBlank() || value.isError())
    {
        return true;
    }

    // No, False and 0 switch the drop off
    PDFReal number = 0.0;
    return !value.toNumber(number) || number != 0.0;
}

bool PDFTakeoffRuns::clearQuantitiesOfWholeRun(PDFDocumentBuilder* builder, PDFObjectReference annotation)
{
    if (!builder || !annotation.isValid())
    {
        return false;
    }

    const PDFObjectStorage* storage = builder->getStorage();
    const PDFTakeoffItemAssignment assignment = PDFTakeoffItems::getAssignment(storage, storage->getDictionaryFromObject(storage->getObject(annotation)));
    if (!assignment.isValid())
    {
        return false;
    }

    auto hasProperty = [](const PDFTakeoffPropertyList& properties, const QString& name)
    {
        const QString key = PDFTakeoffRunsHelper::getNameKey(name);
        return std::any_of(properties.cbegin(), properties.cend(), [&key](const PDFTakeoffProperty& property) { return PDFTakeoffRunsHelper::getNameKey(property.name) == key; });
    };

    PDFTakeoffPropertyList inputs;
    for (const Property property : { Property::Homerun, Property::ExtraDrops })
    {
        const QString name = getPropertyName(property);
        if (hasProperty(assignment.properties, name) || hasProperty(assignment.inputs, name))
        {
            PDFTakeoffProperty input;
            input.name = name;
            input.value = QStringLiteral("0");
            inputs.push_back(std::move(input));
        }
    }

    return !inputs.empty() && PDFTakeoffItems::setInputs(builder, storage, { annotation }, inputs) > 0;
}

void PDFTakeoffRuns::clearQuantitiesOfWholeMarkup(PDFDocumentBuilder* builder, PDFObjectReference annotation, const PDFMarkupColumns& columns)
{
    clearQuantitiesOfWholeRun(builder, annotation);

    const PDFMarkupColumnSet::Values values = PDFMarkupColumnSet::getValues(builder->getStorage(), annotation);
    for (const PDFMarkupColumn& column : columns)
    {
        const bool isSummedNumber = column.type == PDFMarkupColumnType::Number && column.total == PDFMarkupColumnTotal::Sum;
        if (isSummedNumber && (values.count(column.id) || !column.defaultValue.trimmed().isEmpty()))
        {
            PDFMarkupColumnSet::setValue(builder, annotation, column.id, QStringLiteral("0"));
        }
    }
}

bool PDFTakeoffRuns::isSamePlace(const QRectF& first, const QRectF& second)
{
    if (!first.isValid() || !second.isValid())
    {
        return false;
    }

    const PDFReal radius = qMax(qMax(first.width(), first.height()), qMax(second.width(), second.height())) * 0.5;
    return QLineF(first.center(), second.center()).length() <= radius;
}

std::vector<PDFObjectReference> PDFTakeoffRuns::findTouchedFixtures(const PDFMarkupsListItems& items, PDFInteger pageIndex, const QPolygonF& polyline)
{
    std::vector<PDFObjectReference> fixtures;
    std::vector<QRectF> places;
    for (const PDFMarkupsListItem& item : items)
    {
        if (item.pageIndex != pageIndex || !isTouching(polyline, item.rectangle) || !isDropFixture(item))
        {
            continue;
        }

        const QRectF& rectangle = item.rectangle;
        if (std::none_of(places.cbegin(), places.cend(), [&rectangle](const QRectF& place) { return isSamePlace(place, rectangle); }))
        {
            places.push_back(rectangle);
            fixtures.push_back(item.annotation);
        }
    }
    return fixtures;
}

void PDFTakeoffRuns::detectDrops(PDFMarkupsListItems& items)
{
    // Fixtures of each page
    std::map<PDFInteger, std::vector<size_t>> fixturesOfPage;
    for (size_t i = 0; i < items.size(); ++i)
    {
        if (isDropFixture(items[i]))
        {
            fixturesOfPage[items[i].pageIndex].push_back(i);
        }
    }

    // A place (a fixture, or a pole and its heads counted by markers lying on each other)
    // drops from the first run of each circuit, which touches it
    std::map<std::pair<PDFInteger, QString>, std::vector<QRectF>> usedPlaces;
    for (PDFMarkupsListItem& item : items)
    {
        item.drops = 0;
        item.dropFixtures.clear();
        if (!item.takeoffRun || item.runPoints.size() < 2 || !PDFEstimator::isPriced(item))
        {
            continue;
        }

        auto it = fixturesOfPage.find(item.pageIndex);
        if (it == fixturesOfPage.end())
        {
            continue;
        }

        const PDFTakeoffFormulaContext context(item);
        const QString circuit = PDFTakeoffRunsHelper::getNameKey(PDFTakeoffRunsHelper::getText(context, Property::Panel) + QChar('\n') +
                                                                 PDFTakeoffRunsHelper::getText(context, Property::Circuit));
        std::vector<QRectF>& places = usedPlaces[std::make_pair(item.pageIndex, circuit)];
        for (size_t fixtureIndex : it->second)
        {
            const PDFMarkupsListItem& fixture = items[fixtureIndex];
            if (!isTouching(item.runPoints, fixture.rectangle))
            {
                continue;
            }

            const QRectF& rectangle = fixture.rectangle;
            if (std::none_of(places.cbegin(), places.cend(), [&rectangle](const QRectF& place) { return isSamePlace(place, rectangle); }))
            {
                places.push_back(rectangle);
                item.dropFixtures.push_back(fixture.annotation);
            }
        }
        item.drops = int(item.dropFixtures.size());
    }
}

PDFTakeoffRuns::RunValues PDFTakeoffRuns::getRunValues(const PDFMarkupsListItem& item)
{
    RunValues values;
    const PDFTakeoffFormulaContext context(item);

    values.panel = PDFTakeoffRunsHelper::getText(context, Property::Panel);
    values.circuit = PDFTakeoffRunsHelper::getText(context, Property::Circuit);
    values.conduitSize = PDFTakeoffRunsHelper::getText(context, Property::ConduitSize);
    values.conductorSize = PDFTakeoffRunsHelper::getText(context, Property::ConductorSize);

    PDFReal measured = 0.0;
    if (item.hasLength() && PDFEstimator::convertLength(item.length, item.lengthUnit, QStringLiteral("ft"), measured))
    {
        values.measuredLength = measured;
    }

    const PDFReal extraDrops = PDFTakeoffRunsHelper::getNumber(context, Property::ExtraDrops, 0.0, values.error);
    values.drops = qMax(0, item.drops + int(qRound64(extraDrops)));
    values.conductors = int(qMax(0.0, PDFTakeoffRunsHelper::getNumber(context, Property::Conductors, 0.0, values.error)));
    values.homerun = PDFTakeoffRunsHelper::getNumber(context, Property::Homerun, 0.0, values.error) > 0.0;

    // Item without the formulas: conduit is the measured length, drops by the drop length
    const PDFReal dropLength = PDFTakeoffRunsHelper::getNumber(context, Property::DropLength, 0.0, values.error);
    const PDFReal homerunLength = values.homerun ? PDFTakeoffRunsHelper::getNumber(context, Property::HomerunLength, 0.0, values.error) : 0.0;
    values.conduitLength = PDFTakeoffRunsHelper::getNumber(context, Property::ConduitLength, values.measuredLength + homerunLength, values.error);
    values.dropLength = PDFTakeoffRunsHelper::getNumber(context, Property::DropTotal, values.drops * dropLength, values.error);
    values.wireLength = PDFTakeoffRunsHelper::getNumber(context, Property::WireLength, (values.conduitLength + values.dropLength) * values.conductors, values.error);
    return values;
}

PDFTakeoffCircuitTotals PDFTakeoffRuns::createCircuitTotals(const PDFMarkupsListItems& items)
{
    PDFTakeoffCircuitTotals totals;

    for (const PDFMarkupsListItem& item : items)
    {
        if (!item.takeoffRun)
        {
            continue;
        }

        const RunValues values = getRunValues(item);
        auto it = std::find_if(totals.begin(), totals.end(), [&values](const PDFTakeoffCircuitTotal& total)
        {
            return PDFTakeoffRunsHelper::getNameKey(total.panel) == PDFTakeoffRunsHelper::getNameKey(values.panel) &&
                   PDFTakeoffRunsHelper::getNameKey(total.circuit) == PDFTakeoffRunsHelper::getNameKey(values.circuit);
        });
        if (it == totals.end())
        {
            PDFTakeoffCircuitTotal total;
            total.panel = values.panel;
            total.circuit = values.circuit;
            totals.push_back(total);
            it = std::prev(totals.end());
        }

        it->runs += 1;
        it->drops += values.drops;
        it->homeruns += values.homerun ? 1 : 0;
        it->conductors = qMax(it->conductors, values.conductors);
        PDFTakeoffRunsHelper::addText(it->conduitSize, values.conduitSize.isEmpty() ? QString() : QString("%1 in").arg(values.conduitSize));
        PDFTakeoffRunsHelper::addText(it->conductorSize, values.conductorSize);
        it->measuredLength += values.measuredLength;
        it->conduitLength += values.conduitLength;
        it->dropLength += values.dropLength;
        it->wireLength += values.wireLength;
        it->errorCount += values.error.isEmpty() ? 0 : 1;
    }

    std::sort(totals.begin(), totals.end(), [](const PDFTakeoffCircuitTotal& l, const PDFTakeoffCircuitTotal& r)
    {
        if (l.circuit.isEmpty() != r.circuit.isEmpty())
        {
            return r.circuit.isEmpty();
        }
        if (PDFTakeoffRunsHelper::getNameKey(l.panel) != PDFTakeoffRunsHelper::getNameKey(r.panel))
        {
            return PDFStringUtils::isNaturallyLess(l.panel, r.panel);
        }
        return PDFStringUtils::isNaturallyLess(l.circuit, r.circuit);
    });

    return totals;
}

std::vector<QStringList> PDFTakeoffRuns::createCircuitTable(const PDFTakeoffCircuitTotals& totals)
{
    std::vector<QStringList> table;
    table.push_back({ PDFTranslationContext::tr("Panel"), PDFTranslationContext::tr("Circuit"), PDFTranslationContext::tr("Runs"),
                      PDFTranslationContext::tr("Drops"), PDFTranslationContext::tr("Homeruns"), PDFTranslationContext::tr("Conduit"),
                      PDFTranslationContext::tr("Conduit (ft)"), PDFTranslationContext::tr("Drops (ft)"), PDFTranslationContext::tr("Cond."),
                      PDFTranslationContext::tr("Wire"), PDFTranslationContext::tr("Total Wire (ft)") });

    PDFTakeoffCircuitTotal sum;
    for (const PDFTakeoffCircuitTotal& total : totals)
    {
        table.push_back({ total.panel,
                          total.circuit.isEmpty() ? PDFTranslationContext::tr("(no circuit)") : total.circuit,
                          QString::number(total.runs),
                          QString::number(total.drops),
                          QString::number(total.homeruns),
                          total.conduitSize,
                          PDFTakeoffRunsHelper::formatFeet(total.conduitLength),
                          PDFTakeoffRunsHelper::formatFeet(total.dropLength),
                          QString::number(total.conductors),
                          total.conductorSize,
                          PDFTakeoffRunsHelper::formatFeet(total.wireLength) });

        sum.runs += total.runs;
        sum.drops += total.drops;
        sum.homeruns += total.homeruns;
        sum.conduitLength += total.conduitLength;
        sum.dropLength += total.dropLength;
        sum.wireLength += total.wireLength;
    }

    table.push_back({ PDFTranslationContext::tr("Total"), QString(), QString::number(sum.runs), QString::number(sum.drops), QString::number(sum.homeruns), QString(),
                      PDFTakeoffRunsHelper::formatFeet(sum.conduitLength), PDFTakeoffRunsHelper::formatFeet(sum.dropLength), QString(), QString(),
                      PDFTakeoffRunsHelper::formatFeet(sum.wireLength) });
    return table;
}

}   // namespace pdf
