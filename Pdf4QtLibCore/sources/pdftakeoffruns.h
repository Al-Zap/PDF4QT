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

#ifndef PDFTAKEOFFRUNS_H
#define PDFTAKEOFFRUNS_H

#include "pdfglobal.h"
#include "pdfobject.h"
#include "pdfmarkupcolumns.h"
#include "pdfmarkupslist.h"

#include <QPolygonF>

#include <vector>

namespace pdf
{
class PDFDocument;
class PDFDocumentBuilder;
class PDFObjectStorage;
struct PDFTakeoffItem;
struct PDFTakeoffItemLibrary;

/// Totals of one circuit of the conduit / wire runs
struct PDF4QTLIBCORESHARED_EXPORT PDFTakeoffCircuitTotal
{
    QString panel;              ///< Panel of the circuit (property Panel), empty if not given
    QString circuit;            ///< Circuit (property Circuit), empty for the runs without a circuit
    int runs = 0;               ///< Count of the run markups
    int drops = 0;              ///< Drops (fixtures touched by the runs plus the extra drops)
    int homeruns = 0;           ///< Count of the runs marked as a homerun
    int conductors = 0;         ///< Largest count of the conductors of the runs
    QString conduitSize;        ///< Conduit sizes of the runs ("1 in", "1 in, 2 in")
    QString conductorSize;      ///< Conductor sizes of the runs ("#10")
    PDFReal measuredLength = 0.0;   ///< Measured length of the runs (ft)
    PDFReal conduitLength = 0.0;    ///< Conduit including the homeruns (ft)
    PDFReal dropLength = 0.0;       ///< Length of the drops (ft)
    PDFReal wireLength = 0.0;       ///< Total length of all conductors including the drops and the waste (ft)
    int errorCount = 0;             ///< Count of the runs, whose formulas give an error
};

using PDFTakeoffCircuitTotals = std::vector<PDFTakeoffCircuitTotal>;

/// Conduit and wire runs with drops (PlanSwift's "runs with drops"). A run is
/// a length markup of a takeoff item marked as a run (PDFTakeoffItem::run).
/// Each fixture (count marker) touched by the run gives a drop: the wire goes
/// down the pole or the wall to the fixture. A fixture touched by more runs of
/// the same circuit gives one drop only (to the first run in the order of the
/// pages and annotations), so a circuit drawn as separate runs from fixture to
/// fixture is not counted twice. The drops are detected, when the markups are
/// collected (PDFMarkupsList::collect), so they follow the moved markers.
///
/// The run item carries the properties of the run (see createRunProperties):
/// panel, circuit, conduit size, conductors and their size, drop length, extra
/// drops, waste, homerun and its length, and the formulas of the conduit, drop
/// and wire lengths. Variable Drops of the formulas is the count of the detected
/// drops of the markup.
class PDF4QTLIBCORESHARED_EXPORT PDFTakeoffRuns
{
public:
    PDFTakeoffRuns() = delete;

    enum class Property
    {
        Panel,
        Circuit,
        ConduitSize,
        Conductors,
        ConductorSize,
        DropLength,
        ExtraDrops,
        WastePercent,
        Homerun,
        HomerunLength,
        ConduitLength,
        DropTotal,
        WireLength,
        LastProperty
    };

    /// Returns the (translated) name of the property of a run item
    static QString getPropertyName(Property property);

    /// Returns the properties of a new run item: inputs with the default values
    /// and the formulas of the conduit, drop and wire lengths (ft)
    static PDFTakeoffPropertyList createRunProperties();

    /// Adds the properties of the runs, which the list does not have yet
    /// (properties of the same name are kept). Returns the count of the added properties.
    static int addMissingRunProperties(PDFTakeoffPropertyList& properties);

    /// Creates a run item of the name in the folder (new id, run properties)
    static PDFTakeoffItem createRunItem(const QString& name, const QString& folder);

    /// Returns the run item used, when the library of the user has no run item
    /// (fixed id DEFAULT_RUN_ITEM_ID, "Conduit Run" in the folder "Site Lighting/Runs")
    static PDFTakeoffItem getDefaultRunItem();

    /// Returns the first run item of the library (in the natural order of the paths), or nullptr
    static const PDFTakeoffItem* findRunItem(const PDFTakeoffItemLibrary& library);

    /// Id of the default run item
    static constexpr const char* DEFAULT_RUN_ITEM_ID = "pdf4qt-conduit-run";

    /// Returns the points of the markup of a run (vertices of a polyline or a polygon,
    /// end points of a line), in the page coordinates
    static QPolygonF getRunPoints(const PDFObjectStorage* storage, const PDFDictionary* annotationDictionary);

    /// Returns true, if the fixture marker with the rectangle is touched by the run:
    /// the center of the marker is nearer to the polyline than half of the size of
    /// the marker plus the tolerance
    static bool isTouching(const QPolygonF& run, const QRectF& markerRectangle, PDFReal tolerance = TOUCH_TOLERANCE);

    /// Returns the distance of the point from the polyline
    static PDFReal getDistance(const QPolygonF& polyline, const QPointF& point);

    /// Detects the drops of the run markups of the list (items with takeoffRun set):
    /// fills drops and dropFixtures. Fixtures are the count markers of the same page,
    /// see \p isDropFixture. Markers at one place (a pole and its heads counted by
    /// two markers, see \p isSamePlace) are one drop, a place drops once per panel
    /// and circuit to the first run touching it.
    static void detectDrops(PDFMarkupsListItems& items);

    /// Returns the count markers of the page (from the list), which are touched by the
    /// polyline and would be its drops: one marker of each place, markers which are
    /// not fixtures left out
    static std::vector<PDFObjectReference> findTouchedFixtures(const PDFMarkupsListItems& items, PDFInteger pageIndex, const QPolygonF& polyline);

    /// Returns the name of the property of a count item, which tells, if a run
    /// touching its marker drops to it ("Drop"). The value No (or 0) is for
    /// handholes, panels and other counted things, which are not fed by a drop.
    static QString getDropPropertyName();

    /// Returns true, if a run touching the markup drops to it: a count marker,
    /// unless it is rejected or its property Drop is No
    static bool isDropFixture(const PDFMarkupsListItem& item);

    /// Switches off the quantities, which a run has once as a whole - the homerun
    /// and the extra drops - by own values of the markup (0). It is used for the
    /// further parts of a run, which was split into more markups (a run crossing
    /// a matchline written back to its sheets by PDFSheetStitch::writeBack), so
    /// the homerun to the panel is not counted with each part.
    /// \param builder Builder with the markup
    /// \param annotation Markup with a takeoff item
    /// \returns true, if the markup has been changed
    static bool clearQuantitiesOfWholeRun(PDFDocumentBuilder* builder, PDFObjectReference annotation);

    /// Quantities, which a markup has once as a whole, are switched off for a further
    /// part of the markup, which was split into more markups (at a matchline, or by
    /// the Trim command): the homerun and the extra drops of a run and the numbers
    /// typed into the summed custom columns (extra length, hours of the markup).
    /// Values, by which the measured quantity is multiplied (depth, conductors),
    /// and texts stay in each part.
    /// \param builder Builder with the part
    /// \param annotation Part of the markup
    /// \param columns Custom columns of the markups
    static void clearQuantitiesOfWholeMarkup(PDFDocumentBuilder* builder, PDFObjectReference annotation, const PDFMarkupColumns& columns);

    /// Returns true, if the two markers are at one place (one pole): the center
    /// of one of them lies within the half of the size of the larger one
    static bool isSamePlace(const QRectF& first, const QRectF& second);

    /// Returns the totals of the runs by panel and circuit, ordered naturally,
    /// runs without a circuit are the last ones
    static PDFTakeoffCircuitTotals createCircuitTotals(const PDFMarkupsListItems& items);

    /// Values of a single run evaluated by the formulas of its item
    struct RunValues
    {
        QString panel;
        QString circuit;
        QString conduitSize;
        QString conductorSize;
        int drops = 0;              ///< Detected and extra drops
        int conductors = 0;
        bool homerun = false;
        PDFReal measuredLength = 0.0;   ///< ft
        PDFReal conduitLength = 0.0;    ///< ft
        PDFReal dropLength = 0.0;       ///< ft
        PDFReal wireLength = 0.0;       ///< ft
        QString error;              ///< First error of the formulas
    };

    /// Evaluates the run markup (its item properties with the own values of the markup)
    static RunValues getRunValues(const PDFMarkupsListItem& item);

    /// Returns the table of the circuit totals (header, circuits, total), lengths in feet
    static std::vector<QStringList> createCircuitTable(const PDFTakeoffCircuitTotals& totals);

    /// Distance (pt) of the center of a marker from the run beyond half of its size,
    /// at which the marker is still touched
    static constexpr PDFReal TOUCH_TOLERANCE = 3.0;
};

}   // namespace pdf

#endif // PDFTAKEOFFRUNS_H
