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

#ifndef PDFMARKUPMULTIPLIER_H
#define PDFMARKUPMULTIPLIER_H

#include "pdfglobal.h"
#include "pdfobject.h"

#include <QPointF>
#include <QPolygonF>
#include <QRectF>

#include <vector>

namespace pdf
{
class PDFObjectStorage;
class PDFDocumentBuilder;

/// Copies of markups placed at a regular spacing (Multiply): along a path
/// (a pole every 120 ft along a drive, or a given count of evenly spaced
/// copies), or in rows and columns. The copies are made by
/// \p PDFAnnotationManipulator::copyAnnotation, so they keep all the data
/// of the original markup (for example the fixture type of a count marker,
/// so the copies are counted exactly as markers placed by hand), and they
/// get their own unique names and popup windows.
///
/// All coordinates and distances are in the default user space of the page,
/// the conversion of a real distance to the page is done by the caller.
class PDF4QTLIBCORESHARED_EXPORT PDFMarkupMultiplier
{
public:
    PDFMarkupMultiplier() = delete;

    /// Largest count of the positions (copies of the whole selection), which
    /// is created at once. A wrong spacing (1 ft instead of 100 ft) must not
    /// fill the sheet with tens of thousands of markups.
    static constexpr size_t MAXIMAL_COPY_COUNT = 1000;

    /// How the copies are distributed along a path
    enum class Distribution
    {
        Spacing,    ///< A copy at every multiple of the spacing from the start of the path
        Count       ///< Given count of copies spaced evenly, the last one at the end of the path
    };

    struct PathSettings
    {
        Distribution distribution = Distribution::Spacing;

        /// Distance between the copies along the path (Spacing)
        PDFReal spacing = 0.0;

        /// Count of the copies (Count)
        int count = 0;

        /// A copy is placed also at the start of the path. It is off, when
        /// the path starts at the original markup, which is not copied again.
        bool includeStart = false;
    };

    /// Copies arranged in rows and columns, the original markup is the first
    /// copy of the first row. Steps are vectors in the page coordinates, so
    /// rows and columns follow the rotation of the page on the screen.
    struct GridSettings
    {
        int rows = 1;
        int columns = 1;
        QPointF columnStep;     ///< Shift from one column to the next one
        QPointF rowStep;        ///< Shift from one row to the next one
    };

    /// Returns the length of the path (open polyline)
    static PDFReal getLength(const QPolygonF& path);

    /// Returns the point of the path at the distance from its start, measured
    /// along the path. Distances outside of the path are clamped to its ends.
    /// \param path Path (open polyline)
    /// \param distance Distance from the start of the path
    static QPointF getPointAtDistance(const QPolygonF& path, PDFReal distance);

    /// Returns the positions of the copies along the path. An empty vector
    /// is returned, if the path is shorter than two points, or the settings
    /// do not define any copy (zero spacing or count).
    /// \param path Path (open polyline)
    /// \param settings Distribution of the copies
    /// \param[out] isTruncated Set to true, if there would be more than
    ///             \p MAXIMAL_COPY_COUNT positions (only that many are returned)
    static std::vector<QPointF> getPathPositions(const QPolygonF& path, const PathSettings& settings, bool* isTruncated = nullptr);

    /// Returns the shifts of the copies in rows and columns from the original
    /// markup, the original position (first column of the first row) is not
    /// included. An empty vector is returned for less than two cells.
    /// \param settings Rows and columns
    /// \param[out] isTruncated Set to true, if there would be more than
    ///             \p MAXIMAL_COPY_COUNT copies (only that many are returned)
    static std::vector<QPointF> getGridOffsets(const GridSettings& settings, bool* isTruncated = nullptr);

    /// Returns the shifts, which move the anchor onto the positions
    static std::vector<QPointF> getOffsets(const std::vector<QPointF>& positions, const QPointF& anchor);

    /// Returns the union of the rectangles of the annotations (an empty
    /// rectangle, if no annotation has a valid rectangle)
    static QRectF getBoundingRectangle(const PDFObjectStorage* storage, const std::vector<PDFObjectReference>& annotations);

    /// Returns true, if the annotation can be multiplied (its type can be moved
    /// by \p PDFAnnotationManipulator::transformAnnotation)
    static bool canMultiply(const PDFObjectStorage* storage, PDFObjectReference annotation);

    /// Creates the copies of the annotations onto the page, each shifted
    /// by each of the offsets. Annotations, which cannot be multiplied
    /// (see \p canMultiply), are skipped.
    /// \param builder Builder of the modified document
    /// \param page Page, on which the copies are placed
    /// \param annotations Annotations to be copied (the original markups)
    /// \param offsets Shift of each copy of the annotations
    /// \returns References of the copies (main annotations, without popups and replies)
    static std::vector<PDFObjectReference> createCopies(PDFDocumentBuilder* builder,
                                                        PDFObjectReference page,
                                                        const std::vector<PDFObjectReference>& annotations,
                                                        const std::vector<QPointF>& offsets);
};

}   // namespace pdf

#endif // PDFMARKUPMULTIPLIER_H
