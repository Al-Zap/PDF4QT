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

#include "pdfcompactpath.h"

#include "pdfdbgheap.h"

#include <QHashFunctions>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>

namespace pdf
{

/// Reading and writing of the values, which are not aligned in the memory
class PDFCompactPathHelper
{
public:
    PDFCompactPathHelper() = delete;

    template<typename T>
    static T read(const uint8_t*& data)
    {
        T value;
        std::memcpy(&value, data, sizeof(T));
        data += sizeof(T);
        return value;
    }

    template<typename T>
    static void write(uint8_t*& data, T value)
    {
        std::memcpy(data, &value, sizeof(T));
        data += sizeof(T);
    }

    template<typename T>
    static void append(std::vector<uint8_t>& data, T value)
    {
        const size_t size = data.size();
        data.resize(size + sizeof(T));
        std::memcpy(data.data() + size, &value, sizeof(T));
    }

    /// Reads a number stored by 7 bits in a byte
    static uint32_t readNumber(const uint8_t*& data)
    {
        uint32_t value = 0;
        int shift = 0;
        while (*data & 0x80)
        {
            value |= uint32_t(*data++ & 0x7F) << shift;
            shift += 7;
        }
        value |= uint32_t(*data++) << shift;
        return value;
    }

    static void writeNumber(uint8_t*& data, uint32_t value)
    {
        while (value >= 0x80)
        {
            *data++ = uint8_t(value) | 0x80;
            value >>= 7;
        }
        *data++ = uint8_t(value);
    }

    static size_t getNumberSize(uint32_t value)
    {
        size_t size = 1;
        while (value >= 0x80)
        {
            value >>= 7;
            ++size;
        }
        return size;
    }

    /// Powers of ten, they are exact in the double precision
    static constexpr std::array<double, 8> POWERS = { 1.0, 1.0e1, 1.0e2, 1.0e3, 1.0e4, 1.0e5, 1.0e6, 1.0e7 };
};

bool PDFCompactPathStorage::isExactDecimal(double value, double power, int32_t* integer)
{
    const double scaledValue = value * power;
    if (!(std::abs(scaledValue) < 2147483647.0))
    {
        return false;
    }

    *integer = int32_t(scaledValue + (scaledValue < 0.0 ? -0.5 : 0.5));

    // Decimal number of the content stream is the double nearest to it, and so is the
    // quotient of two integers, so the original value is obtained
    return double(*integer) / power == value;
}

int PDFCompactPathStorage::findExponent(const std::vector<QPointF>& points) const
{
    auto isExact = [&points](int exponent)
    {
        const double power = PDFCompactPathHelper::POWERS[exponent];
        int32_t integer = 0;
        return std::all_of(points.cbegin(), points.cend(), [power, &integer](const QPointF& point)
        {
            return isExactDecimal(point.x(), power, &integer) && isExactDecimal(point.y(), power, &integer);
        });
    };

    // Paths of the page have usually the same number of the decimal places
    if (isExact(m_lastExponent))
    {
        return m_lastExponent;
    }

    for (int exponent = 0; exponent <= MAXIMAL_EXPONENT; ++exponent)
    {
        if (exponent != m_lastExponent && isExact(exponent))
        {
            return exponent;
        }
    }

    return -1;
}

uint8_t* PDFCompactPathStorage::allocate(size_t size, Reference& reference)
{
    // Block shared with a copy of this storage is not written, because
    // the copy could write its own paths at the same place
    const bool isBlockUsable = !m_blocks.empty() && m_blocks.back().use_count() == 1 && m_blocks.back()->capacity - m_blocks.back()->size >= size;
    if (!isBlockUsable)
    {
        const size_t blockSize = m_blocks.empty() ? MINIMAL_BLOCK_SIZE : qBound(MINIMAL_BLOCK_SIZE, 2 * m_blocks.back()->capacity, MAXIMAL_BLOCK_SIZE);

        std::shared_ptr<Block> block = std::make_shared<Block>();
        block->capacity = qMax(blockSize, size);
        block->data.reset(new uint8_t[block->capacity]);
        m_blocks.push_back(std::move(block));
    }

    Block* block = m_blocks.back().get();
    reference.block = uint32_t(m_blocks.size() - 1);
    reference.offset = uint32_t(block->size);
    uint8_t* data = block->data.get() + block->size;
    block->size += size;
    return data;
}

PDFCompactPathStorage::Reference PDFCompactPathStorage::addPath(const QPainterPath& path, Precision precision)
{
    const int elementCount = path.elementCount();

    m_points.clear();
    m_types.clear();
    m_points.reserve(elementCount);

    bool hasTypes = false;
    for (int i = 0; i < elementCount; ++i)
    {
        const QPainterPath::Element element = path.elementAt(i);
        m_points.emplace_back(element.x, element.y);

        // Four elements in a byte
        if (i % 4 == 0)
        {
            m_types.push_back(0);
        }
        m_types.back() |= uint8_t(element.type) << (2 * (i % 4));
        hasTypes = hasTypes || element.type != (i == 0 ? QPainterPath::MoveToElement : QPainterPath::LineToElement);
    }

    const int exponent = findExponent(m_points);
    const double power = exponent >= 0 ? PDFCompactPathHelper::POWERS[exponent] : 1.0;
    Format format = precision == Precision::Single ? FormatSingle : FormatDouble;

    // The shape does not depend on the position of the path in the formats, which
    // store the differences, so it can be shared by more paths.
    m_shape.clear();
    if (hasTypes)
    {
        m_shape = m_types;
    }
    const size_t typesSize = m_shape.size();

    if (exponent >= 0)
    {
        m_lastExponent = exponent;
        format = FormatShortDecimal;

        int32_t previousX = 0;
        int32_t previousY = 0;
        for (int i = 0; i < elementCount; ++i)
        {
            int32_t x = 0;
            int32_t y = 0;
            isExactDecimal(m_points[i].x(), power, &x);
            isExactDecimal(m_points[i].y(), power, &y);

            if (i > 0)
            {
                const int64_t dx = int64_t(x) - previousX;
                const int64_t dy = int64_t(y) - previousY;
                if (dx != int16_t(dx) || dy != int16_t(dy))
                {
                    format = FormatDecimal;
                    break;
                }

                PDFCompactPathHelper::append(m_shape, int16_t(dx));
                PDFCompactPathHelper::append(m_shape, int16_t(dy));
            }

            previousX = x;
            previousY = y;
        }

        if (format == FormatDecimal)
        {
            m_shape.resize(typesSize);
            for (const QPointF& point : m_points)
            {
                int32_t x = 0;
                int32_t y = 0;
                isExactDecimal(point.x(), power, &x);
                isExactDecimal(point.y(), power, &y);
                PDFCompactPathHelper::append(m_shape, x);
                PDFCompactPathHelper::append(m_shape, y);
            }
        }
    }
    else if (format == FormatSingle)
    {
        for (int i = 1; i < elementCount; ++i)
        {
            const QPointF difference = m_points[i] - m_points[0];
            PDFCompactPathHelper::append(m_shape, float(difference.x()));
            PDFCompactPathHelper::append(m_shape, float(difference.y()));
        }
    }
    else
    {
        for (const QPointF& point : m_points)
        {
            PDFCompactPathHelper::append(m_shape, double(point.x()));
            PDFCompactPathHelper::append(m_shape, double(point.y()));
        }
    }

    // Search for the same shape
    const Shape* sharedShape = nullptr;
    const bool isShapeSharable = (format == FormatShortDecimal || format == FormatSingle) && m_shape.size() >= MINIMAL_SHARED_SHAPE_SIZE;
    size_t hash = 0;
    if (isShapeSharable)
    {
        hash = qHashBits(m_shape.data(), m_shape.size(), size_t(elementCount));
        auto it = m_shapes.find(hash);
        if (it != m_shapes.cend() && it->second.size == m_shape.size() && std::memcmp(getData(it->second.reference), m_shape.data(), m_shape.size()) == 0)
        {
            sharedShape = &it->second;
        }
    }

    uint8_t header = uint8_t(format);
    if (path.fillRule() == Qt::WindingFill)
    {
        header |= WindingFill;
    }
    if (hasTypes)
    {
        header |= HasTypes;
    }
    if (sharedShape)
    {
        header |= SharedShape;
    }
    if (exponent > 0)
    {
        header |= uint8_t(exponent << ExponentShift);
    }

    size_t originSize = 0;
    if (elementCount > 0)
    {
        originSize = format == FormatShortDecimal ? 2 * sizeof(int32_t) : (format == FormatSingle ? 2 * sizeof(double) : 0);
    }
    const size_t shapeSize = sharedShape ? sizeof(uint32_t) * 2 : m_shape.size();
    const size_t headerSize = sizeof(uint8_t) + PDFCompactPathHelper::getNumberSize(uint32_t(elementCount)) + originSize;

    Reference reference;
    uint8_t* data = allocate(headerSize + shapeSize, reference);
    PDFCompactPathHelper::write(data, header);
    PDFCompactPathHelper::writeNumber(data, uint32_t(elementCount));
    if (originSize > 0)
    {
        if (format == FormatShortDecimal)
        {
            int32_t x = 0;
            int32_t y = 0;
            isExactDecimal(m_points[0].x(), power, &x);
            isExactDecimal(m_points[0].y(), power, &y);
            PDFCompactPathHelper::write(data, x);
            PDFCompactPathHelper::write(data, y);
        }
        else
        {
            PDFCompactPathHelper::write(data, double(m_points[0].x()));
            PDFCompactPathHelper::write(data, double(m_points[0].y()));
        }
    }

    if (sharedShape)
    {
        PDFCompactPathHelper::write(data, sharedShape->reference.block);
        PDFCompactPathHelper::write(data, sharedShape->reference.offset);
    }
    else
    {
        if (!m_shape.empty())
        {
            std::memcpy(data, m_shape.data(), m_shape.size());
        }

        if (isShapeSharable)
        {
            Shape shape;
            shape.reference = reference;
            shape.reference.offset += uint32_t(headerSize);
            shape.size = uint32_t(m_shape.size());
            m_shapes[hash] = shape;
        }
    }

    return reference;
}

int PDFCompactPathStorage::getElementCount(const Reference& reference) const
{
    const uint8_t* data = getData(reference) + sizeof(uint8_t);
    return int(PDFCompactPathHelper::readNumber(data));
}

void PDFCompactPathStorage::shrink()
{
    m_shapes = std::unordered_map<size_t, Shape>();
    m_points = std::vector<QPointF>();
    m_types = std::vector<uint8_t>();
    m_shape = std::vector<uint8_t>();
    m_blocks.shrink_to_fit();

    if (!m_blocks.empty() && m_blocks.back()->size < m_blocks.back()->capacity)
    {
        // Block can be shared with a copy of this storage, so a new one is created
        const Block* oldBlock = m_blocks.back().get();
        std::shared_ptr<Block> block = std::make_shared<Block>();
        block->size = oldBlock->size;
        block->capacity = oldBlock->size;
        block->data.reset(new uint8_t[block->capacity]);
        std::memcpy(block->data.get(), oldBlock->data.get(), block->size);
        m_blocks.back() = std::move(block);
    }
}

qint64 PDFCompactPathStorage::getMemoryConsumption() const
{
    qint64 size = qint64(m_blocks.capacity() * sizeof(std::shared_ptr<Block>));
    for (const std::shared_ptr<Block>& block : m_blocks)
    {
        size += qint64(sizeof(Block) + block->capacity);
    }
    return size;
}

const QPainterPath& PDFCompactPathReader::read(const PDFCompactPathStorage& storage, const PDFCompactPathStorage::Reference& reference)
{
    using Storage = PDFCompactPathStorage;

    const uint8_t* data = storage.getData(reference);
    const uint8_t header = PDFCompactPathHelper::read<uint8_t>(data);
    const size_t elementCount = PDFCompactPathHelper::readNumber(data);

    if (elementCount == 0)
    {
        m_path = QPainterPath();
        if (header & Storage::WindingFill)
        {
            m_path.setFillRule(Qt::WindingFill);
        }
        return m_path;
    }

    // Decode the points
    const Storage::Format format = Storage::Format(header & Storage::FormatMask);
    const double power = PDFCompactPathHelper::POWERS[header >> Storage::ExponentShift];
    int32_t integerX = 0;
    int32_t integerY = 0;
    QPointF origin;
    if (format == Storage::FormatShortDecimal)
    {
        integerX = PDFCompactPathHelper::read<int32_t>(data);
        integerY = PDFCompactPathHelper::read<int32_t>(data);
    }
    else if (format == Storage::FormatSingle)
    {
        origin.rx() = PDFCompactPathHelper::read<double>(data);
        origin.ry() = PDFCompactPathHelper::read<double>(data);
    }

    if (header & Storage::SharedShape)
    {
        Storage::Reference shapeReference;
        shapeReference.block = PDFCompactPathHelper::read<uint32_t>(data);
        shapeReference.offset = PDFCompactPathHelper::read<uint32_t>(data);
        data = storage.getData(shapeReference);
    }

    const uint8_t* types = nullptr;
    if (header & Storage::HasTypes)
    {
        types = data;
        data += (elementCount + 3) / 4;
    }
    auto getType = [types](size_t index)
    {
        if (!types)
        {
            return index == 0 ? QPainterPath::MoveToElement : QPainterPath::LineToElement;
        }
        return QPainterPath::ElementType((types[index / 4] >> (2 * (index % 4))) & 0x03);
    };

    m_points.resize(elementCount);
    switch (format)
    {
        case Storage::FormatShortDecimal:
        {
            m_points[0] = QPointF(integerX / power, integerY / power);
            for (size_t i = 1; i < elementCount; ++i)
            {
                integerX += PDFCompactPathHelper::read<int16_t>(data);
                integerY += PDFCompactPathHelper::read<int16_t>(data);
                m_points[i] = QPointF(integerX / power, integerY / power);
            }
            break;
        }

        case Storage::FormatDecimal:
        {
            for (QPointF& point : m_points)
            {
                const int32_t x = PDFCompactPathHelper::read<int32_t>(data);
                const int32_t y = PDFCompactPathHelper::read<int32_t>(data);
                point = QPointF(x / power, y / power);
            }
            break;
        }

        case Storage::FormatSingle:
        {
            m_points[0] = origin;
            for (size_t i = 1; i < elementCount; ++i)
            {
                const float x = PDFCompactPathHelper::read<float>(data);
                const float y = PDFCompactPathHelper::read<float>(data);
                m_points[i] = origin + QPointF(x, y);
            }
            break;
        }

        case Storage::FormatDouble:
        {
            for (QPointF& point : m_points)
            {
                const double x = PDFCompactPathHelper::read<double>(data);
                const double y = PDFCompactPathHelper::read<double>(data);
                point = QPointF(x, y);
            }
            break;
        }
    }

    // Create the path. Painter path leaves out the lines and the curves of zero length, when
    // they are added, but they can be in the stored path (for example, a transformed path).
    // Lines are added as polygons, whose points are all used. Positions of the elements are
    // set at the end, if a line or a curve would be left out.
    m_path.clear();
    m_path.setFillRule((header & Storage::WindingFill) ? Qt::WindingFill : Qt::OddEvenFill);
    m_path.reserve(int(elementCount));

    auto getDifferentPoint = [](const QPointF& point) { return point + QPointF(1.0 + std::abs(point.x()), 0.0); };

    bool isExact = true;
    size_t index = 0;
    while (index < elementCount)
    {
        size_t end = index + 1;
        while (end < elementCount && getType(end) == QPainterPath::LineToElement)
        {
            ++end;
        }

        if (end == index + 1)
        {
            m_path.moveTo(m_points[index]);
        }
        else
        {
            m_polygon.assign(m_points.cbegin() + index, m_points.cbegin() + end);
            m_path.addPolygon(m_polygon);
        }

        // Curves (and the lines following them) up to the end of the subpath
        while (end < elementCount && getType(end) != QPainterPath::MoveToElement)
        {
            if (getType(end) == QPainterPath::CurveToElement && end + 2 < elementCount)
            {
                const QPointF& c1 = m_points[end];
                const QPointF& c2 = m_points[end + 1];
                const QPointF& endPoint = m_points[end + 2];
                isExact = isExact && !(m_points[end - 1] == c1 && c1 == c2 && c2 == endPoint);
                m_path.cubicTo(c1, isExact ? c2 : getDifferentPoint(endPoint), endPoint);
                end += 3;
            }
            else
            {
                isExact = isExact && !(m_points[end] == m_points[end - 1]);
                m_path.lineTo(isExact ? m_points[end] : getDifferentPoint(m_path.currentPosition()));
                ++end;
            }
        }

        index = end;
    }

    if (!isExact && m_path.elementCount() == int(elementCount))
    {
        for (size_t i = 0; i < elementCount; ++i)
        {
            m_path.setElementPositionAt(int(i), m_points[i].x(), m_points[i].y());
        }
    }

    return m_path;
}

}   // namespace pdf
