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

#ifndef PDFSPACES_H
#define PDFSPACES_H

#include "pdfglobal.h"
#include "pdfobject.h"

#include <QColor>
#include <QPolygonF>
#include <QStringList>

#include <cmath>
#include <vector>

namespace pdf
{
class PDFDocument;
class PDFDocumentBuilder;
class PDFAnnotation;
class PDFDictionary;

/// Space - a named area of a sheet (lot, building, phase, parking area). Counted
/// fixtures, measurements and other markups inside of the space are grouped under
/// its name in the takeoff (count panel, markups list, takeoff summary, estimate
/// and the exports). Spaces with the same name on several sheets are one space
/// of the takeoff (a phase drawn on each sheet of the set).
///
/// A space is stored as an ordinary polygon annotation with the private entry
/// \p PDFSpaces::SPACE_KEY. The name is the text of the annotation (Contents),
/// so it is visible in other viewers and it can be changed in the properties
/// of the annotation. The space can be moved, resized and removed as any other
/// annotation, and it is drawn below the other annotations of the page.
struct PDF4QTLIBCORESHARED_EXPORT PDFSpace
{
    PDFObjectReference annotation;
    PDFInteger pageIndex = -1;
    QString name;
    QPolygonF polygon;          ///< Outline in the page coordinate system
    QColor color;

    /// Area and perimeter in the units of the scale of the sheet (viewport of the page
    /// containing the space). NaN, if the page has no scale at the space.
    PDFReal area = qQNaN();
    QString areaUnit;
    PDFReal perimeter = qQNaN();
    QString lengthUnit;

    /// Area in the page coordinate system (square points), used to choose
    /// the innermost of nested spaces
    PDFReal pageArea = 0.0;

    bool hasArea() const { return !std::isnan(area); }

    /// Returns true, if the point lies in the space
    bool contains(const QPointF& point) const;
};

using PDFSpaceList = std::vector<PDFSpace>;

/// Total of a space over all sheets (spaces of the same name are summed)
struct PDF4QTLIBCORESHARED_EXPORT PDFSpaceTotal
{
    QString name;
    int count = 0;              ///< Number of the drawn spaces of the name
    PDFReal area = 0.0;
    QString areaUnit;
    bool hasArea = false;
    QStringList sheets;         ///< Names of the sheets, where the space is drawn
};

using PDFSpaceTotals = std::vector<PDFSpaceTotal>;

/// Reading, creating and grouping of the spaces
class PDF4QTLIBCORESHARED_EXPORT PDFSpaces
{
public:
    PDFSpaces() = delete;

    /// Key of the annotation dictionary, which marks the polygon as a space
    static constexpr const char* SPACE_KEY = "PDF4QT_Space";

    /// Opacity of the interior of a new space, so the drawing stays readable
    static constexpr PDFReal FILL_OPACITY = 0.12;

    /// Returns true, if the annotation dictionary is a space
    static bool isSpace(const PDFDictionary* dictionary);

    /// Collects the spaces of all pages of the document, ordered by the page
    /// and by the order of the annotations on the page
    /// \param document Document (can be nullptr)
    static PDFSpaceList collect(const PDFDocument* document);

    /// Computes the area and the perimeter of the space (its page index and polygon
    /// must be set) in the scale of the sheet - the viewport of the page at the space.
    /// The values stay NaN, if the page has no scale there.
    static void measureSpace(const PDFDocument* document, PDFSpace& space);

    /// Returns the space containing the point. If more spaces contain it (a building
    /// drawn inside of a lot), the smallest one is returned. Returns nullptr,
    /// if the point is outside of all spaces of the page.
    /// \param spaces Spaces
    /// \param pageIndex Page index
    /// \param point Point in the page coordinate system
    static const PDFSpace* findSpace(const PDFSpaceList& spaces, PDFInteger pageIndex, const QPointF& point);

    /// Returns the name of the space of a markup given by its reference points
    /// (see \p getReferencePoints). The first point (the center of the markup)
    /// decides, if it lies in a space. Otherwise the space containing most of the
    /// other points is used (a run or an outline, whose center is outside of the
    /// space). Returns an empty string, if the markup is outside of all spaces.
    /// \param spaces Spaces
    /// \param pageIndex Page index
    /// \param points Reference points of the markup
    static QString findSpaceName(const PDFSpaceList& spaces, PDFInteger pageIndex, const std::vector<QPointF>& points);

    /// Returns the reference points of the annotation: the center of its rectangle
    /// first, then the vertices of its geometry (line, polygon, polyline, ink)
    static std::vector<QPointF> getReferencePoints(const PDFAnnotation* annotation);

    /// Returns the names of the spaces (each name once) in the natural order
    /// (Lot 2 before Lot 10)
    static QStringList getSpaceNames(const PDFSpaceList& spaces);

    /// Returns the totals of the spaces of each name in the natural order
    /// \param spaces Spaces
    /// \param sheetNames Names of the pages (see PDFMarkupsList::getSheetNames)
    static PDFSpaceTotals getTotals(const PDFSpaceList& spaces, const QStringList& sheetNames);

    /// Compares two space names in the natural order, the empty name (no space)
    /// is the last one. Returns a negative number, zero or a positive number.
    static int compareNames(const QString& left, const QString& right);

    /// Returns the text shown for the markups outside of all spaces
    static QString getNoSpaceText();

    /// Returns the text shown for the space name (the text for no space,
    /// if the name is empty)
    static QString getDisplayName(const QString& name);

    /// Returns a default color of the space with the given index (consecutive
    /// spaces have distinct colors)
    static QColor getDefaultColor(int index);

    /// Creates a space on the page. The space is placed at the beginning of the
    /// annotation array of the page, so it is drawn below the other annotations
    /// and a click on a marker inside of it selects the marker.
    /// \param builder Document builder
    /// \param page Page reference
    /// \param polygon Outline of the space in the page coordinate system
    /// \param name Name of the space
    /// \param color Color of the space
    /// \param author Author of the annotation
    /// \returns Reference of the annotation, invalid reference, if the polygon has less than three points
    static PDFObjectReference createSpace(PDFDocumentBuilder* builder,
                                          PDFObjectReference page,
                                          const QPolygonF& polygon,
                                          const QString& name,
                                          const QColor& color,
                                          const QString& author);

    /// Renames the space (the text of its annotation) and updates its appearance
    /// \param builder Document builder
    /// \param annotation Annotation of the space
    /// \param name New name
    /// \returns true, if the annotation is a space
    static bool renameSpace(PDFDocumentBuilder* builder, PDFObjectReference annotation, const QString& name);

    /// Renames all spaces with the given name (on all sheets)
    /// \returns Number of the renamed spaces
    static int renameSpaces(PDFDocumentBuilder* builder, const PDFSpaceList& spaces, const QString& oldName, const QString& newName);
};

}   // namespace pdf

#endif // PDFSPACES_H
