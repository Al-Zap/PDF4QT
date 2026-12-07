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

#ifndef PDFMARKUPSHAPES_H
#define PDFMARKUPSHAPES_H

#include "pdfglobal.h"
#include "pdfobject.h"

#include <QPointF>
#include <QPolygonF>
#include <QString>
#include <QStringList>

#include <functional>
#include <vector>

namespace pdf
{
class PDFObjectStorage;
class PDFDocumentBuilder;

/// Editing of the shapes of the markups used in a takeoff: an offset copy of
/// a line, polyline or area at a distance (curb offset, trench along the edge
/// of pavement, setback), round corners of polygons and polylines, and the
/// conversion of a markup to another type (polyline to area, line to length
/// measurement, cloud to rectangle, ...). The markups keep their style (colors,
/// line width, dashes, opacity), their layer (optional content), author,
/// subject and the comment thread. A converted markup keeps its object
/// reference, so its popup, replies and its place in the drawing order stay.
///
/// All coordinates and distances are in the default user space of the page,
/// the conversion of a real distance to the page is done by the caller.
class PDF4QTLIBCORESHARED_EXPORT PDFMarkupShapes
{
public:
    PDFMarkupShapes() = delete;

    /// Target type of a conversion
    enum class Target
    {
        Polyline,           ///< Open polyline (from a line, a polygon or a rectangle)
        Polygon,            ///< Closed polygon (from a polyline or a rectangle)
        Rectangle,          ///< Rectangle without a cloud (from a cloud or a polygon)
        LengthMeasurement,  ///< Measured length of a line or a polyline
        AreaMeasurement,    ///< Measured area of a closed shape
        PlainMarkup         ///< Measurement turned to an ordinary markup of the same shape
    };

    /// Geometry of a markup, which can be offset, rounded or converted
    struct Shape
    {
        std::vector<QPointF> points;    ///< Points of the shape (vertices, end points of a line, corners of a rectangle)
        bool isClosed = false;          ///< The points form a closed shape (polygon, rectangle)
        bool isMeasurement = false;     ///< The markup is a measurement (it has a measure dictionary)
        bool isCloud = false;           ///< The shape is drawn as a cloud
        bool isRectangle = false;       ///< The markup is a rectangle (square annotation)
        bool isLine = false;            ///< The markup is a line annotation

        bool isValid() const { return points.size() >= (isClosed ? 3 : 2); }
    };

    /// Measurement written to a converted markup. It is created by the caller,
    /// who knows the scale of the sheet and the units of the measurements.
    struct Measurement
    {
        PDFObject measure;  ///< Measure dictionary (scale of the sheet)
        QString contents;   ///< Displayed measured value ("125.50 ft")
        QString subject;    ///< Subject of a measurement of this type ("Length")

        bool isValid() const { return !measure.isNull(); }
    };

    /// Creates the measurement of the shape (the points are final points of the converted markup)
    using MeasurementFunction = std::function<Measurement(Target target, const std::vector<QPointF>& points)>;

    /// Returns the shape of the markup. Markups, whose shape is not a line,
    /// a polyline, a polygon or a rectangle (a polygon with curves, a circle,
    /// a stamp, a space of the takeoff, ...), return an invalid shape.
    static Shape getShape(const PDFObjectStorage* storage, PDFObjectReference annotation);

    /// Returns the targets, to which the markup can be converted
    static std::vector<Target> getTargets(const PDFObjectStorage* storage, PDFObjectReference annotation);

    /// Returns the untranslated name of the target (for the menus, translate it by the caller)
    static const char* getTargetName(Target target);

    /// Returns the points of the markup converted to the target
    static std::vector<QPointF> getConvertedPoints(const Shape& shape, Target target);

    /// Converts the markup to the target in place (the object reference stays).
    /// \param builder Builder of the modified document
    /// \param annotation Markup
    /// \param target Target type (see \p getTargets)
    /// \param measurementFunction Creates the measurement (needed only for the measurement targets)
    /// \param genericSubjects Subjects given to the markups by default ("Polyline", "Length", ...).
    ///        Only such a subject is replaced by the subject of the measurement, a subject
    ///        written by the user (a fixture type, "Trench") is kept.
    /// \returns true, if the markup has been converted
    static bool convert(PDFDocumentBuilder* builder,
                        PDFObjectReference annotation,
                        Target target,
                        const MeasurementFunction& measurementFunction = MeasurementFunction(),
                        const QStringList& genericSubjects = QStringList());

    /// Side of an offset
    enum class OffsetSide
    {
        Left,       ///< Left of the drawing direction of a line, outside of a closed shape
        Right,      ///< Right of the drawing direction of a line, inside of a closed shape
        Both        ///< Both sides
    };

    /// Returns the offset of an open polyline. The segments are moved by the distance
    /// to the left of the drawing direction (to the right for a negative distance),
    /// neighbouring segments are joined at their intersection, a too sharp corner
    /// is beveled. Returns an empty polyline for less than two distinct points.
    static QPolygonF offsetPolyline(const QPolygonF& polyline, PDFReal distance);

    /// Returns the offset of a closed polygon - grown by a positive distance, shrunk
    /// by a negative one, corners stay sharp (mitered). A shrunk polygon can split
    /// into more polygons, or it can vanish (an empty vector is returned).
    static std::vector<QPolygonF> offsetPolygon(const QPolygonF& polygon, PDFReal distance);

    /// Returns the offset shapes of the shape at the distance at the side
    static std::vector<QPolygonF> getOffsetShapes(const Shape& shape, PDFReal distance, OffsetSide side);

    /// Creates offset copies of the markup at the distance at the side. The copies
    /// keep the style, layer, author and subject of the markup (not its comment thread),
    /// a copy of a rectangle is a polygon, a copy of a measurement measures its own shape.
    /// \returns References of the copies (empty, if no copy was created)
    static std::vector<PDFObjectReference> createOffsetCopies(PDFDocumentBuilder* builder,
                                                              PDFObjectReference annotation,
                                                              PDFReal distance,
                                                              OffsetSide side);

    /// Returns the points with round corners. Each corner is replaced by an arc
    /// of the radius tangent to both segments (approximated by short segments),
    /// the radius is reduced at a corner, whose segments are too short for it.
    /// End points of an open polyline stay where they are.
    /// \param points Points
    /// \param isClosed The points form a closed polygon
    /// \param radius Radius of the corners
    static std::vector<QPointF> roundCorners(const std::vector<QPointF>& points, bool isClosed, PDFReal radius);

    /// Rounds the corners of a polygon or a polyline markup (in place)
    /// \returns true, if the markup has been modified
    static bool roundCorners(PDFDocumentBuilder* builder, PDFObjectReference annotation, PDFReal radius);

    /// Returns true, if the markup has corners, which can be rounded (polygon, polyline with three or more points)
    static bool canRoundCorners(const PDFObjectStorage* storage, PDFObjectReference annotation);

    /// Largest count of the points of an arc of a round corner
    static constexpr int MAXIMAL_ARC_SEGMENTS = 16;
};

}   // namespace pdf

#endif // PDFMARKUPSHAPES_H
