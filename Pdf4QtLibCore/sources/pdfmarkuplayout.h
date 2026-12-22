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

#ifndef PDFMARKUPLAYOUT_H
#define PDFMARKUPLAYOUT_H

#include "pdfglobal.h"
#include "pdfobject.h"

#include <QColor>
#include <QLineF>
#include <QPolygonF>
#include <QString>

#include <vector>

namespace pdf
{
class PDFObjectStorage;
class PDFDocumentBuilder;

/// Joists and grids of the takeoff (the Joist and Grid tools of PlanSwift):
/// members laid across an area at a spacing - floor or ceiling joists, rafters,
/// studs, rebar, landscape edging rows, light poles in a parking grid - and a grid
/// in two directions (ceiling grid, paving joints, a footcandle grid) with its tiles.
///
/// The layout is stored as an ink annotation, whose strokes are the members (other
/// PDF viewers show the lines), with the entry PDF4QT_Layout describing it: type,
/// spacings, angle, count and total length of the members in the unit of the
/// measurements and the count of the tiles of a grid. The markups list shows it as
/// a measured length with the members and tiles as the derived properties.
///
/// The members and the length of the takeoff are the strokes, which are drawn: the
/// layout stores the real length of one unit of the page (Scale) and the quantities
/// are read from the ink list, so a layout resized by its handles or with members
/// removed by the eraser is counted as it is drawn. The count of the tiles can't be
/// read from the strokes, it stays as it was computed (a resized grid has the same
/// tiles, erased members do not change it).
///
/// Geometry is computed in the default user space of the page, the conversion of a
/// real spacing to the page is done by the caller.
class PDF4QTLIBCORESHARED_EXPORT PDFMarkupLayout
{
public:
    PDFMarkupLayout() = delete;

    /// Key of the annotation dictionary with the layout
    static constexpr const char* LAYOUT_KEY = "PDF4QT_Layout";

    enum class Type
    {
        Joists,     ///< Parallel members at a spacing
        Grid        ///< Members in two perpendicular directions, tiles between them
    };

    /// Direction of the members
    enum class Direction
    {
        AlongLongestSide,   ///< Members parallel to the longest side of the area
        AcrossLongestSide,  ///< Members perpendicular to the longest side of the area
        Angle               ///< Members at the angle (degrees counterclockwise from the x axis of the page)
    };

    struct Settings
    {
        Type type = Type::Joists;
        Direction direction = Direction::AcrossLongestSide;
        PDFReal angle = 0.0;        ///< Angle of the members in degrees (Direction::Angle)
        PDFReal spacing = 0.0;      ///< Spacing of the members (page units)
        PDFReal spacing2 = 0.0;     ///< Spacing of the cross members of a grid (page units)
        bool membersAtEdges = true; ///< Members are placed at both edges of the area (the first and the last joist)
    };

    struct Result
    {
        std::vector<QLineF> members;        ///< Members (page coordinates)
        std::vector<QLineF> crossMembers;   ///< Cross members of a grid
        PDFReal length = 0.0;               ///< Total length of the members (page units)
        PDFReal crossLength = 0.0;          ///< Total length of the cross members (page units)
        int tiles = 0;                      ///< Count of the tiles of a grid (cells, which overlap the area, partial tiles included)
        int fullTiles = 0;                  ///< Count of the whole tiles of a grid
        PDFReal angle = 0.0;                ///< Angle of the members, which was used (degrees)
        bool isTooDense = false;            ///< The layout was refused, because the spacing gives too many members

        int getMemberCount() const { return int(members.size() + crossMembers.size()); }
        bool isValid() const { return !members.empty() || !crossMembers.empty(); }
    };

    /// Information about the layout stored in an annotation
    struct Info
    {
        Type type = Type::Joists;
        PDFReal spacing = 0.0;      ///< Spacing in the unit of the measurements
        PDFReal spacing2 = 0.0;
        PDFReal angle = 0.0;
        int members = 0;            ///< Count of the members (cross members included)
        PDFReal length = 0.0;       ///< Total length of the members in the unit
        int tiles = 0;
        QString unit;               ///< Unit of the length ("ft", "m")
        PDFReal scale = 0.0;        ///< Real length of one unit of the page (0 in layouts of older versions)
        Direction direction = Direction::Angle; ///< Direction, which was chosen (the angle is the angle used on the page)
        bool membersAtEdges = true;
        PDFObjectReference area;    ///< Area markup, on which the layout was laid (can be invalid or removed)
        PDFReal pageLength = 0.0;   ///< Total length of the strokes (page units)

        bool isValid() const { return members > 0; }
    };

    /// Maximal count of the members (a too small spacing is refused)
    static constexpr int MAXIMAL_MEMBERS = 5000;

    /// Returns the angle (degrees) of the longest side of the outline
    static PDFReal getLongestSideAngle(const QPolygonF& outline);

    /// Computes the members of the layout of the area
    /// \param outline Outline of the area (page coordinates)
    /// \param cutouts Cutouts (holes) of the area, members are interrupted by them
    /// \param settings Settings (spacings in page units)
    /// \returns Members; an invalid result for an empty area, a zero spacing or too many members
    static Result compute(const QPolygonF& outline, const std::vector<QPolygonF>& cutouts, const Settings& settings);

    /// Creates the ink annotation of the layout on the page
    /// \param builder Builder of the document
    /// \param page Page
    /// \param result Computed layout
    /// \param settings Settings, which were used
    /// \param realPerPageUnit Real length of one unit of the page (scale of the sheet)
    /// \param unit Unit of the real lengths ("ft")
    /// \param color Color of the members
    /// \param lineWidth Line width of the members
    /// \param author Author
    /// \param subject Subject (label in the takeoff); empty = default name of the layout
    /// \param area Area markup, on which the layout is laid (the layout is computed again
    ///        from it, when the scale of the sheet changes)
    static PDFObjectReference createAnnotation(PDFDocumentBuilder* builder,
                                               PDFObjectReference page,
                                               const Result& result,
                                               const Settings& settings,
                                               PDFReal realPerPageUnit,
                                               const QString& unit,
                                               QColor color,
                                               PDFReal lineWidth,
                                               const QString& author,
                                               const QString& subject,
                                               PDFObjectReference area = PDFObjectReference());

    /// Replaces the members of a layout annotation by the result computed again (another
    /// scale of the sheet, changed area). The subject, the color, the takeoff item and other
    /// data of the annotation are kept, the text of the annotation is replaced, when it is
    /// the summary written by createAnnotation.
    /// \returns False, if the annotation is not a layout or the result is not valid
    static bool updateAnnotation(PDFDocumentBuilder* builder,
                                 PDFObjectReference annotation,
                                 const Result& result,
                                 const Settings& settings,
                                 PDFReal realPerPageUnit,
                                 const QString& unit);

    /// Sets another scale to a layout annotation, whose members stay as they are drawn
    /// (a layout without its area): the length and the spacings follow the new scale.
    static bool rescaleAnnotation(PDFDocumentBuilder* builder, PDFObjectReference annotation, PDFReal realPerPageUnit);

    /// Returns the strokes of an ink annotation (ink list)
    static std::vector<QPolygonF> getStrokes(const PDFObjectStorage* storage, const PDFDictionary* annotationDictionary);

    /// Returns the layout stored in the annotation (invalid, if it has none). The count
    /// and the length of the members are read from the strokes of the annotation, when the
    /// layout stores its scale.
    static Info getInfo(const PDFObjectStorage* storage, const PDFDictionary* annotationDictionary);

    /// Returns the default subject of the layout ("Joists 16 in O.C.", "Grid 2 x 4 ft")
    static QString getDefaultSubject(Type type, PDFReal spacing, PDFReal spacing2, const QString& unit);

    /// Returns the text of the layout ("24 joists, 312.5 ft")
    static QString getSummaryText(Type type, int members, PDFReal length, int tiles, const QString& unit);

    /// Formats a spacing given in the unit ("16 in" for 1.3333 ft, "0.6 m")
    static QString formatSpacing(PDFReal spacing, const QString& unit);
};

}   // namespace pdf

#endif // PDFMARKUPLAYOUT_H
