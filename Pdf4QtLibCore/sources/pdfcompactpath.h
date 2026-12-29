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

#ifndef PDFCOMPACTPATH_H
#define PDFCOMPACTPATH_H

#include "pdfglobal.h"

#include <QPainterPath>
#include <QPolygonF>

#include <memory>
#include <unordered_map>
#include <vector>

namespace pdf
{

/// Storage of the painter paths of a compiled page. A plan sheet has hundreds of thousands
/// of small paths (a single line is a path of two elements) and each \p QPainterPath has its
/// private data, two memory allocations and 24 bytes for each element, so such sheet takes
/// hundreds of megabytes. Here, all paths of the page are written into a few blocks of memory:
///
///     - Coordinates, which are decimal numbers of the same number of digits (coordinates
///       of a content stream are), are stored as integers, and the points are stored as
///       differences from the previous point, if they fit into 16 bits. The stored
///       coordinates are exactly the same as the original ones.
///     - Outlines of the glyphs are transformed by the matrix of the text, so their coordinates
///       are not such decimal numbers. They are stored as differences from the first point
///       of the glyph in the single precision.
///     - Other paths are stored in the double precision.
///     - Paths, which differ only by their position (the same glyph, the same symbol
///       of a drawing), share the data of their shape.
///
/// Stored paths are immutable, they can be read by multiple threads at once (each thread uses
/// its own \p PDFCompactPathReader). Copies of the storage share the blocks of memory, paths
/// can be added to each copy independently.
class PDF4QTLIBCORESHARED_EXPORT PDFCompactPathStorage
{
public:
    /// Position of the path in the storage
    struct Reference
    {
        uint32_t block = 0;
        uint32_t offset = 0;
    };

    /// Precision of the coordinates, which can't be stored exactly as integers
    enum class Precision
    {
        Single, ///< Differences from the first point are stored in the single precision (glyphs)
        Double  ///< Coordinates are stored exactly
    };

    /// Adds the path to the storage
    /// \param path Path
    /// \param precision Precision of the coordinates, which can't be stored as integers
    Reference addPath(const QPainterPath& path, Precision precision);

    /// Returns number of the elements of the path
    int getElementCount(const Reference& reference) const;

    /// Releases the memory needed only for adding of the paths and the unused part
    /// of the last block of memory. Paths can be still added.
    void shrink();

    /// Returns the size of the memory in bytes
    qint64 getMemoryConsumption() const;

private:
    friend class PDFCompactPathReader;

    /// Encoding of the coordinates
    enum Format : uint8_t
    {
        FormatShortDecimal = 0, ///< First point as 32-bit integers, differences as 16-bit integers
        FormatDecimal = 1,      ///< 32-bit integers
        FormatSingle = 2,       ///< First point in the double precision, differences from it in the single precision
        FormatDouble = 3        ///< Double precision
    };

    enum Header : uint8_t
    {
        FormatMask = 0x03,
        WindingFill = 0x04,     ///< Fill rule
        HasTypes = 0x08,        ///< Types of the elements are stored, otherwise the path is a single polyline
        SharedShape = 0x10,     ///< Reference to the shape follows instead of the shape
        ExponentShift = 5       ///< Number of the decimal places (3 bits)
    };

    /// Maximal number of the decimal places of the coordinates stored as integers
    static constexpr int MAXIMAL_EXPONENT = 7;

    /// Size of the blocks of memory. The first block is small, so the storage
    /// of a simple page is small too.
    static constexpr size_t MINIMAL_BLOCK_SIZE = 4 * 1024;
    static constexpr size_t MAXIMAL_BLOCK_SIZE = 1024 * 1024;

    /// Shapes smaller than this are not searched among the shapes, which are already stored
    static constexpr size_t MINIMAL_SHARED_SHAPE_SIZE = 40;

    struct Block
    {
        std::unique_ptr<uint8_t[]> data;
        size_t size = 0;
        size_t capacity = 0;
    };

    struct Shape
    {
        Reference reference;
        uint32_t size = 0;
    };

    const uint8_t* getData(const Reference& reference) const { return m_blocks[reference.block]->data.get() + reference.offset; }

    /// Allocates the memory in the last block or in a new block
    uint8_t* allocate(size_t size, Reference& reference);

    /// Finds the smallest number of decimal places, for which all coordinates are integers
    /// (converted back exactly to the same coordinates). Returns -1, if there is none.
    int findExponent(const std::vector<QPointF>& points) const;

    static bool isExactDecimal(double value, double power, int32_t* integer);

    std::vector<std::shared_ptr<Block>> m_blocks;

    // Data used only when the paths are being added
    std::unordered_map<size_t, Shape> m_shapes;  ///< Hash of the shape -> stored shape
    std::vector<QPointF> m_points;
    std::vector<uint8_t> m_types;
    std::vector<uint8_t> m_shape;
    int m_lastExponent = 0;
};

/// Reads the paths from the storage. The painter path (and its memory) is used again
/// for each path. The reader is used by a single thread.
class PDF4QTLIBCORESHARED_EXPORT PDFCompactPathReader
{
public:
    /// Reads the path. The returned path is valid until the next path is read.
    /// It shares no data with the storage.
    /// \param storage Storage
    /// \param reference Position of the path in the storage
    const QPainterPath& read(const PDFCompactPathStorage& storage, const PDFCompactPathStorage::Reference& reference);

private:
    QPainterPath m_path;
    QPolygonF m_polygon;
    std::vector<QPointF> m_points;
};

}   // namespace pdf

#endif // PDFCOMPACTPATH_H
