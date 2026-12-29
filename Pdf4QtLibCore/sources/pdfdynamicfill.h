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

#ifndef PDFDYNAMICFILL_H
#define PDFDYNAMICFILL_H

#include "pdfglobal.h"

#include <QPolygonF>
#include <QRectF>
#include <QPainterPath>
#include <QTransform>
#include <QImage>
#include <QMutex>

#include <memory>
#include <vector>

namespace pdf
{
class PDFPrecompiledPage;

/// Area of the page enclosed by the lines of the drawing, which was found by
/// a click inside of it (Dynamic Fill of the measuring tools). Coordinates are
/// page coordinates. The outer boundaries are oriented counter clockwise
/// (positive area in the page coordinates), the cutouts (islands of the
/// drawing inside of the area, for example a building inside of a parking lot)
/// clockwise. A region can consist of more separate parts, when the user has
/// added areas, which do not touch each other.
class PDF4QTLIBCORESHARED_EXPORT PDFDynamicFillRegion
{
public:
    explicit PDFDynamicFillRegion() = default;

    struct Part
    {
        QPolygonF outer;                ///< Outer boundary (not closed - the last point is not repeated)
        std::vector<QPolygonF> holes;   ///< Cutouts (not closed)
    };

    bool isEmpty() const { return m_parts.empty(); }
    const std::vector<Part>& getParts() const { return m_parts; }
    void setParts(std::vector<Part> parts) { m_parts = std::move(parts); }

    /// Returns the area (cutouts are subtracted) in square page units
    PDFReal getArea() const;

    /// Returns the length of the outer boundaries in page units
    PDFReal getOuterPerimeter() const;

    /// Returns the length of the boundaries of the cutouts in page units
    PDFReal getHolesPerimeter() const;

    /// Returns count of the cutouts of all parts
    size_t getHoleCount() const;

    /// Returns true, if the point lies inside of the region (not in a cutout)
    bool contains(QPointF point) const;

    /// Returns the region as a painter path (odd even fill)
    QPainterPath toPainterPath() const;

    /// Returns bounding rectangle of the region
    QRectF getBoundingRect() const;

    /// Returns union of two regions. Areas, which touch each other along
    /// a common line of the drawing, are merged into one part.
    static PDFDynamicFillRegion unite(const PDFDynamicFillRegion& region1, const PDFDynamicFillRegion& region2);

    /// Returns the first region without the second one
    static PDFDynamicFillRegion subtract(const PDFDynamicFillRegion& region1, const PDFDynamicFillRegion& region2);

    /// Returns signed area of the polygon (positive for counter clockwise orientation
    /// in a coordinate system with the y axis going up)
    static PDFReal getSignedArea(const QPolygonF& polygon);

    /// Returns length of the closed polygon
    static PDFReal getClosedLength(const QPolygonF& polygon);

    /// Difference between the real area (perimeter) of an outline with cutouts and the plain
    /// sums (area of the outline minus the areas of the cutouts, length of all the edges)
    struct Correction
    {
        PDFReal area = 0.0;
        PDFReal perimeter = 0.0;
    };

    /// Returns the correction of the plain sums. It is zero for a simple outline with separate
    /// cutouts inside of it. Cutouts, which overlap each other or the outline, are subtracted
    /// only once and only inside of the outline, and the lobes of an outline crossing itself
    /// do not cancel each other.
    /// \param outline Outline of the area (closed or not)
    /// \param cutouts Cutouts of the area (closed or not)
    static Correction getCorrection(const QPolygonF& outline, const std::vector<QPolygonF>& cutouts);

    /// Returns the cutouts, which do not overlap each other and lie inside of the outline.
    /// Separate cutouts inside of the outline are returned as they are.
    /// \param outline Outline of the area (closed or not)
    /// \param cutouts Cutouts of the area (closed or not)
    static std::vector<QPolygonF> getNetCutouts(const QPolygonF& outline, const std::vector<QPolygonF>& cutouts);

private:
    std::vector<Part> m_parts;
};

/// Finds the area enclosed by the vector lines of a page around a given point,
/// like a flood fill of a paint program, but exactly - the boundary of the area
/// lies on the lines of the drawing (on the center lines of the strokes), so it
/// can be measured. Small gaps in the lines (a curb line broken by a label,
/// lines which do not exactly meet at a corner) are closed up to the gap
/// tolerance. Islands of the drawing inside of the area become cutouts, unless
/// they are small (symbols, light poles, labels drawn by lines).
///
/// Algorithm: the lines in a window around the point are thickened by half of
/// the gap tolerance and united (the "ink"). The face of the window without the
/// ink, which contains the point, is then grown back by the same half of the
/// gap tolerance with mitered corners, which moves its boundary exactly back
/// onto the center lines of the straight lines, closes the slits left by the lines
/// ending inside of the area and removes the cutouts of the lines, which
/// enclose nothing. If the face touches the border of the window, the window
/// is enlarged; a face touching the border of the page is not closed.
///
/// The area is first found in a raster of the page (the rasters are created
/// when they are needed for the first time and kept for the last gap tolerance),
/// then only the lines touching it are processed exactly.
///
/// The object is not changed after it is created (except its raster cache,
/// which is guarded by a mutex), so it can be used by more threads.
class PDF4QTLIBCORESHARED_EXPORT PDFDynamicFill
{
public:
    explicit PDFDynamicFill() = default;
    PDFDynamicFill(const PDFDynamicFill& other) : m_polylines(other.m_polylines), m_pageBounds(other.m_pageBounds) { }
    PDFDynamicFill(PDFDynamicFill&& other) noexcept : m_polylines(std::move(other.m_polylines)), m_pageBounds(other.m_pageBounds) { }
    PDFDynamicFill& operator=(const PDFDynamicFill& other) { m_polylines = other.m_polylines; m_pageBounds = other.m_pageBounds; clearRasters(); return *this; }
    PDFDynamicFill& operator=(PDFDynamicFill&& other) noexcept { m_polylines = std::move(other.m_polylines); m_pageBounds = other.m_pageBounds; clearRasters(); return *this; }

    struct Settings
    {
        /// Largest gap between the lines, which is closed, in page units
        PDFReal gapTolerance = 2.0;

        /// Islands smaller than this area (square page units) are not cut out
        PDFReal minimalHoleArea = 300.0;

        /// Islands smaller than this ratio of the area are not cut out
        PDFReal minimalHoleAreaRatio = 0.0025;

        /// Size of the first window around the point, in page units
        PDFReal initialWindowSize = 400.0;
    };

    enum class Status
    {
        Found,              ///< The area was found
        NoGeometry,         ///< There are no lines on the page
        PointOnLine,        ///< The point lies on a line of the drawing (within the gap tolerance)
        NotClosed,          ///< The area around the point is not closed by lines, it touches the border of the page
        Invalid             ///< Invalid input (point outside of the page)
    };

    struct Result
    {
        Status status = Status::Invalid;
        PDFDynamicFillRegion region;
        QRectF window;      ///< Last window used by the search (page coordinates)
        size_t polylineCount = 0; ///< Count of the polylines of the last window
        size_t ignoredIslandCount = 0;      ///< Count of the islands of the area, which are not cut out, because they are too small
        PDFReal ignoredIslandArea = 0.0;    ///< Area of these islands (square page units), it is a part of the area of the region
    };

    /// Smallest island cut out of an area on a sheet of the scale: islands of
    /// 25 square feet on the ground (a landscape island, a column are larger,
    /// a pole base, a symbol and a label drawn by lines are smaller), but not
    /// smaller than 40 and not larger than 300 square units of the page. A ratio
    /// of the area is not used with it: a parking island is 0.1 % of a large lot.
    /// \param scaleFactor Real length of the unit of the page in the units of the page
    ///        (360 for 1 in = 30 ft), zero or negative if the scale is not known
    static PDFReal getMinimalHoleArea(PDFReal scaleFactor);

    /// Creates the object from the vector graphics of a compiled page. Text is
    /// not included (glyphs of real fonts are not lines of the drawing).
    /// \param compiledPage Compiled page
    /// \param pageBounds Bounds of the page in the page coordinates (the area must lie inside of them)
    static PDFDynamicFill create(const PDFPrecompiledPage* compiledPage, QRectF pageBounds);

    /// Adds all subpaths of a path as polylines (curves are flattened)
    /// \param path Path
    /// \param matrix Matrix mapping the path to the page coordinates
    void addPath(const QPainterPath& path, const QTransform& matrix);

    /// Adds a single polyline in page coordinates
    void addPolyline(QPolygonF polyline);

    /// Sets the bounds of the page in the page coordinates
    void setPageBounds(QRectF pageBounds) { m_pageBounds = pageBounds; clearRasters(); }
    QRectF getPageBounds() const { return m_pageBounds; }

    size_t getPolylineCount() const { return m_polylines.size(); }

    /// Finds the area around the point
    /// \param point Point in the page coordinates
    /// \param settings Settings
    Result findRegion(QPointF point, const Settings& settings) const;

    /// Finds the area around the point, with additional boundary lines drawn
    /// by the user (to close an opening of the area, for example an entrance
    /// of a parking lot)
    /// \param point Point in the page coordinates
    /// \param settings Settings
    /// \param boundaries Additional boundary polylines in the page coordinates
    Result findRegion(QPointF point, const Settings& settings, const std::vector<QPolygonF>& boundaries) const;

private:
    void clearRasters() { QMutexLocker lock(&m_rasterMutex); m_rasters.clear(); }

    struct Polyline
    {
        QPolygonF points;
        QRectF boundingRect;
    };

    /// Raster of the lines of the page, used to find the area quickly
    struct InkRaster
    {
        PDFReal halfGap = 0.0;
        bool isThick = false;       ///< The lines are thicker (otherwise thinner) than the thickened lines of the exact computation
        PDFReal pixelSize = 1.0;    ///< Size of a pixel in page units
        PDFReal lineWidth = 0.0;    ///< Width of the drawn lines in page units
        QTransform pageToPixel;
        QImage image;               ///< Lines are white, the rest is black
    };

    /// Area found in the raster with the thin lines
    struct RasterFace
    {
        enum class Status
        {
            Found,      ///< The area was found, the exact area lies inside of it
            NotClosed,  ///< The area is surely not closed (it leaks out also in the raster with the thick lines)
            Unknown     ///< The exact computation must decide
        };

        Status status = Status::Unknown;
        QRectF window;                  ///< Window of the exact computation (page coordinates)
        QTransform pageToPixel;
        PDFReal pixelSize = 1.0;
        QRect tableRect;                ///< Rectangle of the summed area table (pixels)
        int searchRadius = 0;           ///< Lines nearer to the area than this distance (pixels) touch it
        std::vector<uint32_t> table;    ///< Summed area table of the pixels of the area

        /// Returns true, if the polyline (page coordinates) touches the area
        bool isTouching(const QPolygonF& polyline, const QRectF& boundingRect) const;
    };

    /// Finds the area exactly in a window
    Result findRegionInWindow(QPointF point, const Settings& settings, const std::vector<const Polyline*>& polylines, QRectF window) const;

    /// Returns the raster of the lines, it is created when it is needed for the first time
    std::shared_ptr<const InkRaster> getInkRaster(PDFReal halfGap, bool isThick) const;

    /// Finds the area in the raster
    RasterFace findRasterFace(QPointF point, PDFReal halfGap, const std::vector<Polyline>& boundaries) const;

    std::vector<Polyline> m_polylines;
    QRectF m_pageBounds;

    mutable QMutex m_rasterMutex;
    mutable std::vector<std::shared_ptr<const InkRaster>> m_rasters;
};

}   // namespace pdf

#endif // PDFDYNAMICFILL_H
