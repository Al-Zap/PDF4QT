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

#ifndef PDFEARTHWORK_H
#define PDFEARTHWORK_H

#include "pdfglobal.h"
#include "pdfobject.h"

#include <QColor>
#include <QPolygonF>
#include <QJsonObject>

#include <vector>

namespace pdf
{

class PDFDocument;
class PDFObjectStorage;
class PDFDocumentBuilder;
class PDFOperationControl;

/// Surface of the earthwork, to which a contour or a spot elevation belongs
enum class PDFEarthworkSurface
{
    None,
    Existing,   ///< Existing grade (EG)
    Proposed    ///< Proposed / finished grade (FG)
};

/// Elevations of a surface: contour lines and spot elevations in the page space, or a flat pad
struct PDF4QTLIBCORESHARED_EXPORT PDFEarthworkSurfaceData
{
    struct Contour
    {
        std::vector<QPointF> points;
        bool closed = false;
        PDFReal elevation = 0.0;
    };

    struct Spot
    {
        QPointF point;
        PDFReal elevation = 0.0;
    };

    std::vector<Contour> contours;
    std::vector<Spot> spots;
    bool flat = false;              ///< The surface is a flat pad at the flat elevation
    PDFReal flatElevation = 0.0;

    bool isEmpty() const { return !flat && contours.empty() && spots.empty(); }

    /// Elevation of the surface at a point of the page. With contours, the elevation is
    /// interpolated between the two nearest contours (or spots) of different elevations
    /// by their distances (contours and spots behind a contour of the nearest elevation are
    /// not used, a hilltop inside of the highest contour is level); spot elevations alone are interpolated by the inverse distance
    /// weighting. Returns NaN for an empty surface.
    PDFReal getElevation(const QPointF& point) const;
};

/// Settings of the cut and fill calculation. Lengths are real lengths in the unit of the
/// sheet (ft or m), percentages in percents.
struct PDF4QTLIBCORESHARED_EXPORT PDFEarthworkSettings
{
    PDFReal gridSpacing = 5.0;      ///< Size of the cells of the grid
    PDFReal stripDepth = 0.0;       ///< Topsoil stripped over the whole area before the grading
    PDFReal shrinkPercent = 0.0;    ///< Shrinkage of the fill (compacted fill needs more cut)
    PDFReal swellPercent = 0.0;     ///< Swell of the excess cut hauled away (loose volume)
    bool usePad = false;            ///< The proposed surface is a flat pad
    PDFReal padElevation = 0.0;     ///< Elevation of the pad

    bool operator==(const PDFEarthworkSettings&) const = default;

    QJsonObject toJson() const;
    static PDFEarthworkSettings fromJson(const QJsonObject& object);
};

/// Result of the cut and fill calculation. Areas and volumes are in the unit of the sheet
/// (square feet and cubic feet, or square meters and cubic meters).
struct PDF4QTLIBCORESHARED_EXPORT PDFEarthworkResult
{
    struct Cell
    {
        QRectF rect;                ///< Cell in the page space
        PDFReal depth = 0.0;        ///< Proposed minus existing (positive = fill, negative = cut)
    };

    bool isValid() const { return errorMessage.isEmpty(); }

    QString errorMessage;
    std::vector<Cell> cells;
    PDFReal gridSpacing = 0.0;      ///< Spacing of the grid used (enlarged for huge areas)
    PDFReal area = 0.0;
    PDFReal cutArea = 0.0;
    PDFReal fillArea = 0.0;
    PDFReal cutVolume = 0.0;        ///< Cut in the bank (positive)
    PDFReal fillVolume = 0.0;       ///< Fill in place (positive)
    PDFReal stripVolume = 0.0;      ///< Stripped topsoil
    PDFReal adjustedFillVolume = 0.0; ///< Fill with the shrinkage - bank volume needed for the fill
    PDFReal netVolume = 0.0;        ///< Cut minus the adjusted fill (positive = excess to haul off, negative = import)
    PDFReal haulVolume = 0.0;       ///< Excess cut with the swell (loose), 0 for an import
    PDFReal maxCut = 0.0;           ///< Largest cut depth (positive)
    PDFReal maxFill = 0.0;          ///< Largest fill depth
};

/// Earthwork cut and fill by the grid method (PlanSwift earthwork): the existing and the
/// proposed surfaces are given by contour lines and spot elevations drawn as markups, the
/// site area by an area markup. The grid of the area is evaluated at the centers of its
/// cells, the cell areas are scaled so that they sum to the exact area of the site.
///
/// Elevations of the markups are kept in the annotation entry \ref ELEVATION_KEY
/// (<< /S /Existing or /Proposed /Z elevation >>), the calculation in the entry
/// \ref EARTHWORK_KEY of the site area, the map of the cut and fill is a stamp with
/// \ref MAP_KEY, which is not a markup of the takeoff.
class PDF4QTLIBCORESHARED_EXPORT PDFEarthwork
{
public:
    PDFEarthwork() = delete;

    static constexpr const char* ELEVATION_KEY = "PDF4QT_Elevation";
    static constexpr const char* EARTHWORK_KEY = "PDF4QT_Earthwork";
    static constexpr const char* MAP_KEY = "PDF4QT_CutFillMap";

    /// Most cells of the grid, larger areas get a larger spacing
    static constexpr int MAX_CELLS = 250000;

    /// Calculates the cut and fill over the area (page space) without the cutouts
    static PDFEarthworkResult calculate(const QPolygonF& area,
                                        const std::vector<QPolygonF>& cutouts,
                                        const PDFEarthworkSurfaceData& existing,
                                        const PDFEarthworkSurfaceData& proposed,
                                        const PDFEarthworkSettings& settings,
                                        PDFReal realPerPageUnit,
                                        const PDFOperationControl* operationControl = nullptr);

    /// Reads the elevation of a markup, returns false, if it has none
    static bool readElevation(const PDFObjectStorage* storage, const PDFDictionary* annotation, PDFEarthworkSurface& surface, PDFReal& elevation);

    /// Writes (or removes for PDFEarthworkSurface::None) the elevation of a markup
    static void writeElevation(PDFDocumentBuilder* builder, PDFObjectReference annotation, PDFEarthworkSurface surface, PDFReal elevation);

    /// Guesses the surface and the elevation from the text of a markup, which looks like an
    /// elevation label: a number with the abbreviation of a grade ("EG 102.5", "FG 103.25",
    /// "T.C. 98.6", "98.60TC"), a word of a grade followed only by the number ("Pad 101",
    /// "Contour 100"), or a number alone ("845", "102.5ft", existing grade). Other texts with
    /// a number ("LT-1", "Lot 12", "Verify 3 poles", "100,105") are no elevations.
    static bool guessElevation(const QString& text, PDFEarthworkSurface& surface, PDFReal& elevation);

    /// Writes the settings and the result of the calculation into the site area
    static void writeCalculation(PDFDocumentBuilder* builder, PDFObjectReference area, const PDFEarthworkSettings& settings,
                                 const PDFEarthworkResult& result, const QString& unit);

    /// Reads the settings of the last calculation of the site area (default settings, when there is none)
    static PDFEarthworkSettings readSettings(const PDFObjectStorage* storage, const PDFDictionary* area);

    /// Creates the map of the cut and fill (colored cells, red cut, green fill, white near zero)
    /// as a stamp over the area, replaces the maps of the same area. Returns the stamp.
    static PDFObjectReference createMap(PDFDocumentBuilder* builder, const PDFDocument* document, PDFInteger pageIndex,
                                        PDFObjectReference area, const PDFEarthworkResult& result, const QString& summary);

    /// Removes the maps of the cut and fill of the area, returns true, if there was any
    static bool removeMaps(PDFDocumentBuilder* builder, const PDFDocument* document, PDFInteger pageIndex, PDFObjectReference area);

    /// Color of the depth in the map (\p range = largest depth of the scale)
    static QColor getDepthColor(PDFReal depth, PDFReal range);

    /// Volume converted to the unit of the earthwork: cubic yards for feet and inches, cubic meters for meters
    static PDFReal convertVolume(PDFReal volume, const QString& unit, QString* volumeUnit);

    /// Summary of the result ("Cut 1,234 CY, Fill 567 CY, Net 667 CY export")
    static QString getSummary(const PDFEarthworkResult& result, const QString& unit);

    static QString getSurfaceName(PDFEarthworkSurface surface);
};

}   // namespace pdf

#endif // PDFEARTHWORK_H
