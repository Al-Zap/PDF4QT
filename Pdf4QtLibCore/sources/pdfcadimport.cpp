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

#include "pdfcadimport.h"
#include "pdfdocumentbuilder.h"
#include "pdfstreamfilters.h"
#include "pdfencoding.h"
#include "pdfpagestamper.h"

#include <QDir>
#include <QFileInfo>
#include <QPainterPath>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QTransform>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace pdf
{

/// Group code and its value (the value points into the data of the file)
struct PDFCadCode
{
    int code = 0;
    QByteArray value;
};

/// Entity of a DXF file: its group codes and the entities following it
/// (vertices of a POLYLINE, attributes of an INSERT)
struct PDFCadEntity
{
    QByteArray type;
    std::vector<PDFCadCode> codes;
    std::vector<PDFCadEntity> children;

    const QByteArray* find(int code) const
    {
        for (const PDFCadCode& item : codes)
        {
            if (item.code == code)
            {
                return &item.value;
            }
        }
        return nullptr;
    }

    bool has(int code) const { return find(code) != nullptr; }

    PDFReal getReal(int code, PDFReal defaultValue = 0.0) const
    {
        const QByteArray* value = find(code);
        if (!value)
        {
            return defaultValue;
        }
        bool ok = false;
        const PDFReal result = value->trimmed().toDouble(&ok);
        return ok && std::isfinite(result) ? result : defaultValue;
    }

    int getInt(int code, int defaultValue = 0) const
    {
        const QByteArray* value = find(code);
        if (!value)
        {
            return defaultValue;
        }
        bool ok = false;
        const int result = value->trimmed().toInt(&ok);
        return ok ? result : defaultValue;
    }

    QByteArray getString(int code) const
    {
        const QByteArray* value = find(code);
        return value ? *value : QByteArray();
    }

    QPointF getPoint(int code, QPointF defaultValue = QPointF()) const
    {
        return QPointF(getReal(code, defaultValue.x()), getReal(code + 10, defaultValue.y()));
    }
};

struct PDFCadLayer
{
    QString name;
    QColor color = Qt::black;
    bool visible = true;
    bool frozen = false;    ///< Objects of a block inserted on a frozen layer are hidden too
    QByteArray linetype;
    int lineWeight = -3;
};

struct PDFCadBlock
{
    QByteArray name;
    QPointF base;
    std::vector<PDFCadEntity> entities;
    QString externalReference;  ///< File (or name) of the external drawing (xref), empty for the blocks of the drawing
};

struct PDFCadLayout
{
    QString name;
    int tabOrder = 0;
    QByteArray blockRecord;
    QRectF limits;
    int paperUnits = -1;    ///< 0 inches, 1 millimeters, -1 unknown
};

struct PDFCadDrawing
{
    int insUnits = 0;
    int measurement = 0;
    int linearUnits = 2;
    PDFReal ltScale = 1.0;
    PDFReal dimArrowSize = 0.18;
    PDFReal dimScale = 1.0;
    bool utf8 = false;

    std::map<QString, PDFCadLayer> layers;                  ///< Key is the upper case name
    std::map<QByteArray, QString> layerHandles;             ///< Handle -> upper case name
    std::map<QByteArray, std::vector<PDFReal>> linetypes;   ///< Key is the upper case name
    std::map<QByteArray, PDFCadBlock> blocks;               ///< Key is the upper case name
    std::map<QByteArray, QByteArray> blockRecords;          ///< Handle -> name
    std::vector<PDFCadEntity> modelEntities;
    std::vector<PDFCadEntity> paperEntities;
    std::vector<PDFCadLayout> layouts;

    bool isMetric() const
    {
        switch (insUnits)
        {
            case 4: case 5: case 6: case 7: case 14:
                return true;
            case 1: case 2: case 10: case 21:
                return false;
            default:
                return measurement == 1;
        }
    }

    QString decode(const QByteArray& text) const
    {
        QString result;
        if (utf8)
        {
            result = QString::fromUtf8(text);
        }
        else
        {
            QStringDecoder decoder("Windows-1252");
            result = decoder.isValid() ? decoder.decode(text) : QString::fromLatin1(text);
        }

        // Unicode characters written as \U+XXXX
        static const QRegularExpression unicodeExpression(QStringLiteral("\\\\[Uu]\\+([0-9A-Fa-f]{4})"));
        if (result.contains(QStringLiteral("\\U+"), Qt::CaseInsensitive))
        {
            QString decoded;
            qsizetype last = 0;
            QRegularExpressionMatchIterator it = unicodeExpression.globalMatch(result);
            while (it.hasNext())
            {
                const QRegularExpressionMatch match = it.next();
                decoded += result.mid(last, match.capturedStart() - last);
                decoded += QChar(char16_t(match.captured(1).toUInt(nullptr, 16)));
                last = match.capturedEnd();
            }
            decoded += result.mid(last);
            result = decoded;
        }

        // Special characters of the texts
        result.replace(QStringLiteral("%%c"), QString(QChar(0x00D8)), Qt::CaseInsensitive);
        result.replace(QStringLiteral("%%d"), QString(QChar(0x00B0)), Qt::CaseInsensitive);
        result.replace(QStringLiteral("%%p"), QString(QChar(0x00B1)), Qt::CaseInsensitive);
        result.replace(QStringLiteral("%%u"), QString(), Qt::CaseInsensitive);
        result.replace(QStringLiteral("%%o"), QString(), Qt::CaseInsensitive);
        result.replace(QStringLiteral("%%%"), QStringLiteral("%"));
        return result;
    }
};

/// Reader of the DXF files
class PDFCadImportReader
{
public:
    PDFCadImportReader() = delete;

    static PDFOperationResult read(const QByteArray& data, PDFCadDrawing& drawing);

private:
    static void readPairs(const QByteArray& data, std::vector<PDFCadCode>& pairs);
    static size_t readEntities(const std::vector<PDFCadCode>& pairs, size_t i, std::vector<PDFCadEntity>& entities, const char* endMarker);
    static size_t readEntity(const std::vector<PDFCadCode>& pairs, size_t i, PDFCadEntity& entity);
    static void readHeader(const std::vector<PDFCadCode>& pairs, size_t begin, size_t end, PDFCadDrawing& drawing);
    static void readTableEntry(const PDFCadEntity& entry, PDFCadDrawing& drawing);
    static void readLayout(const PDFCadEntity& entity, PDFCadDrawing& drawing);
    static bool isEnd(const PDFCadCode& pair, const char* name) { return pair.code == 0 && pair.value.trimmed() == name; }
};

void PDFCadImportReader::readPairs(const QByteArray& data, std::vector<PDFCadCode>& pairs)
{
    pairs.reserve(data.size() / 12);
    const char* begin = data.constData();
    const qsizetype size = data.size();
    qsizetype position = 0;

    auto readLine = [&]() -> QByteArray
    {
        const qsizetype start = position;
        while (position < size && begin[position] != '\n')
        {
            ++position;
        }
        qsizetype end = position;
        if (position < size)
        {
            ++position;
        }
        if (end > start && begin[end - 1] == '\r')
        {
            --end;
        }
        return QByteArray::fromRawData(begin + start, end - start);
    };

    while (position < size)
    {
        const QByteArray codeLine = readLine();
        if (position >= size && codeLine.trimmed().isEmpty())
        {
            break;
        }
        const QByteArray valueLine = readLine();
        bool ok = false;
        const int code = codeLine.trimmed().toInt(&ok);
        if (!ok)
        {
            continue;
        }
        pairs.push_back(PDFCadCode{ code, valueLine });
    }
}

size_t PDFCadImportReader::readEntity(const std::vector<PDFCadCode>& pairs, size_t i, PDFCadEntity& entity)
{
    entity.type = pairs[i].value.trimmed().toUpper();
    ++i;
    while (i < pairs.size() && pairs[i].code != 0)
    {
        entity.codes.push_back(pairs[i]);
        ++i;
    }
    return i;
}

size_t PDFCadImportReader::readEntities(const std::vector<PDFCadCode>& pairs, size_t i, std::vector<PDFCadEntity>& entities, const char* endMarker)
{
    while (i < pairs.size())
    {
        if (pairs[i].code != 0)
        {
            ++i;
            continue;
        }

        const QByteArray type = pairs[i].value.trimmed().toUpper();
        if (type == endMarker || type == "ENDSEC" || type == "EOF")
        {
            return i;
        }

        PDFCadEntity entity;
        i = readEntity(pairs, i, entity);

        // Vertices of a polyline, attributes of a block reference
        const bool hasChildren = entity.type == "POLYLINE" || (entity.type == "INSERT" && entity.getInt(66) == 1);
        if (hasChildren)
        {
            while (i < pairs.size() && pairs[i].code == 0)
            {
                const QByteArray childType = pairs[i].value.trimmed().toUpper();
                if (childType == "SEQEND")
                {
                    PDFCadEntity sequenceEnd;
                    i = readEntity(pairs, i, sequenceEnd);
                    break;
                }
                if (childType != "VERTEX" && childType != "ATTRIB")
                {
                    break;
                }
                PDFCadEntity child;
                i = readEntity(pairs, i, child);
                entity.children.push_back(std::move(child));
            }
        }

        entities.push_back(std::move(entity));
    }
    return i;
}

void PDFCadImportReader::readHeader(const std::vector<PDFCadCode>& pairs, size_t begin, size_t end, PDFCadDrawing& drawing)
{
    QByteArray variable;
    for (size_t i = begin; i < end; ++i)
    {
        const PDFCadCode& pair = pairs[i];
        if (pair.code == 9)
        {
            variable = pair.value.trimmed().toUpper();
            continue;
        }

        const QByteArray value = pair.value.trimmed();
        if (variable == "$INSUNITS" && pair.code == 70)
        {
            drawing.insUnits = value.toInt();
        }
        else if (variable == "$MEASUREMENT" && pair.code == 70)
        {
            drawing.measurement = value.toInt();
        }
        else if (variable == "$LUNITS" && pair.code == 70)
        {
            drawing.linearUnits = value.toInt();
        }
        else if (variable == "$LTSCALE" && pair.code == 40)
        {
            drawing.ltScale = value.toDouble() > 0.0 ? value.toDouble() : 1.0;
        }
        else if (variable == "$DIMASZ" && pair.code == 40)
        {
            drawing.dimArrowSize = value.toDouble();
        }
        else if (variable == "$DIMSCALE" && pair.code == 40)
        {
            drawing.dimScale = value.toDouble() > 0.0 ? value.toDouble() : 1.0;
        }
        else if (variable == "$ACADVER" && pair.code == 1)
        {
            // AutoCAD 2007 and newer write UTF-8
            drawing.utf8 = value.toUpper() >= QByteArray("AC1021");
        }
    }
}

void PDFCadImportReader::readTableEntry(const PDFCadEntity& entry, PDFCadDrawing& drawing)
{
    if (entry.type == "LAYER")
    {
        PDFCadLayer layer;
        layer.name = drawing.decode(entry.getString(2).trimmed());
        const int colorIndex = entry.getInt(62, 7);
        if (entry.has(420))
        {
            layer.color = QColor::fromRgb(QRgb(entry.getInt(420) & 0xFFFFFF));
        }
        else
        {
            layer.color = PDFCadImport::getIndexColor(std::abs(colorIndex));
        }
        layer.frozen = entry.getInt(70) & 1;

        // A layer, which is not plotted, is not on the sheets of the drawing
        const bool plotted = entry.getInt(290, 1) != 0;
        layer.visible = colorIndex >= 0 && !layer.frozen && plotted && layer.name.compare(QLatin1String("Defpoints"), Qt::CaseInsensitive) != 0;
        layer.linetype = entry.getString(6).trimmed().toUpper();
        layer.lineWeight = entry.getInt(370, -3);
        if (!layer.name.isEmpty())
        {
            drawing.layers[layer.name.toUpper()] = layer;
            drawing.layerHandles[entry.getString(5).trimmed().toUpper()] = layer.name.toUpper();
        }
    }
    else if (entry.type == "LTYPE")
    {
        std::vector<PDFReal> pattern;
        for (const PDFCadCode& code : entry.codes)
        {
            if (code.code == 49)
            {
                pattern.push_back(code.value.trimmed().toDouble());
            }
        }
        drawing.linetypes[entry.getString(2).trimmed().toUpper()] = std::move(pattern);
    }
    else if (entry.type == "BLOCK_RECORD")
    {
        drawing.blockRecords[entry.getString(5).trimmed().toUpper()] = entry.getString(2).trimmed().toUpper();
    }
}

void PDFCadImportReader::readLayout(const PDFCadEntity& entity, PDFCadDrawing& drawing)
{
    PDFCadLayout layout;
    QByteArray subclass;
    QPointF limitsMin;
    QPointF limitsMax;
    for (const PDFCadCode& code : entity.codes)
    {
        const QByteArray value = code.value.trimmed();
        if (code.code == 100)
        {
            subclass = value;
            continue;
        }

        if (subclass == "AcDbPlotSettings" && code.code == 72)
        {
            layout.paperUnits = value.toInt();
        }
        else if (subclass == "AcDbLayout")
        {
            switch (code.code)
            {
                case 1: layout.name = drawing.decode(value); break;
                case 71: layout.tabOrder = value.toInt(); break;
                case 10: limitsMin.setX(value.toDouble()); break;
                case 20: limitsMin.setY(value.toDouble()); break;
                case 11: limitsMax.setX(value.toDouble()); break;
                case 21: limitsMax.setY(value.toDouble()); break;
                case 330: layout.blockRecord = value.toUpper(); break;
                default: break;
            }
        }
    }

    layout.limits = QRectF(limitsMin, limitsMax).normalized();
    drawing.layouts.push_back(layout);
}

PDFOperationResult PDFCadImportReader::read(const QByteArray& data, PDFCadDrawing& drawing)
{
    if (data.startsWith("AutoCAD Binary DXF"))
    {
        return PDFCadImport::tr("Binary DXF files are not supported. Save the drawing as an ASCII DXF file.");
    }

    std::vector<PDFCadCode> pairs;
    readPairs(data, pairs);

    bool hasSection = false;
    size_t i = 0;
    while (i < pairs.size())
    {
        if (!isEnd(pairs[i], "SECTION") || i + 1 >= pairs.size())
        {
            ++i;
            continue;
        }

        hasSection = true;
        const QByteArray section = pairs[i + 1].value.trimmed().toUpper();
        i += 2;

        size_t end = i;
        while (end < pairs.size() && !isEnd(pairs[end], "ENDSEC"))
        {
            ++end;
        }

        if (section == "HEADER")
        {
            readHeader(pairs, i, end, drawing);
        }
        else if (section == "TABLES")
        {
            size_t j = i;
            while (j < end)
            {
                if (pairs[j].code == 0)
                {
                    PDFCadEntity entry;
                    j = readEntity(pairs, j, entry);
                    readTableEntry(entry, drawing);
                }
                else
                {
                    ++j;
                }
            }
        }
        else if (section == "BLOCKS")
        {
            size_t j = i;
            while (j < end)
            {
                if (!isEnd(pairs[j], "BLOCK"))
                {
                    ++j;
                    continue;
                }

                PDFCadEntity blockEntity;
                j = readEntity(pairs, j, blockEntity);
                PDFCadBlock block;
                block.name = blockEntity.getString(2).trimmed().toUpper();
                block.base = blockEntity.getPoint(10);
                if (blockEntity.getInt(70) & 12)
                {
                    // External reference (4) or its overlay (8), the path of the drawing is in the code 1
                    const QByteArray path = blockEntity.getString(1).trimmed();
                    block.externalReference = drawing.decode(path.isEmpty() ? blockEntity.getString(2).trimmed() : path);
                }
                j = readEntities(pairs, j, block.entities, "ENDBLK");
                if (!block.name.isEmpty())
                {
                    drawing.blocks[block.name] = std::move(block);
                }
            }
        }
        else if (section == "ENTITIES")
        {
            std::vector<PDFCadEntity> entities;
            readEntities(pairs, i, entities, "ENDSEC");
            for (PDFCadEntity& entity : entities)
            {
                if (entity.getInt(67) == 1)
                {
                    drawing.paperEntities.push_back(std::move(entity));
                }
                else
                {
                    drawing.modelEntities.push_back(std::move(entity));
                }
            }
        }
        else if (section == "OBJECTS")
        {
            size_t j = i;
            while (j < end)
            {
                if (isEnd(pairs[j], "LAYOUT"))
                {
                    PDFCadEntity layout;
                    j = readEntity(pairs, j, layout);
                    readLayout(layout, drawing);
                }
                else
                {
                    ++j;
                }
            }
        }

        i = end + 1;
    }

    if (!hasSection)
    {
        return PDFCadImport::tr("The file is not a DXF drawing.");
    }

    return true;
}

/// Writes the entities of a drawing into a content stream (or measures their bounds)
class PDFCadImportRenderer
{
public:
    explicit PDFCadImportRenderer(const PDFCadDrawing& drawing) :
        m_drawing(drawing)
    {

    }

    /// Context of the drawn entities (transformation and the properties of the block reference)
    struct Context
    {
        QTransform transform;
        QString blockLayer;
        QColor blockColor = Qt::black;
        int blockLineWeight = -3;
        QByteArray blockLinetype;
        QString frozenLayer;    ///< Upper case name of the frozen layer of a block reference (the whole block is hidden)
        int depth = 0;
    };

    /// Measures the bounds of the visible entities instead of writing them
    void setBoundsMode(bool boundsMode) { m_boundsMode = boundsMode; m_bounds = QRectF(); m_hasBounds = false; }
    QRectF getBounds() const { return m_bounds; }

    void drawEntities(const std::vector<PDFCadEntity>& entities, const Context& context);

    /// Sets the layers (upper case names) frozen in the drawn viewport, their entities are not written
    void setViewportFrozenLayers(std::set<QString> layers) { m_viewportFrozenLayers = std::move(layers); }
    /// Measures the bounds of each visible entity (entities drawing nothing are left out),
    /// the bounds mode is switched on and off
    std::vector<QRectF> measureEntities(const std::vector<PDFCadEntity>& entities, const Context& context);

    /// Begins a clipped region (viewport) - the layer and graphic state are closed
    void beginClip(const QRectF& rect);
    void endClip();

    /// Finishes the content (closes the marked content of the layer)
    QByteArray finish();

    /// Layers used by the content, by their upper case names
    const std::map<QString, int>& getLayerIndices() const { return m_layerIndices; }
    const std::vector<QString>& getLayerNames() const { return m_layerNames; }

    /// Returns the warnings about the objects, which were not drawn: kinds of objects,
    /// which are not supported, and external drawings, whose content is not in the file
    QStringList getWarnings() const;

    void setOperationControl(const PDFOperationControl* operationControl) { m_operationControl = operationControl; }
    bool isCancelled() const { return m_operationControl && m_operationControl->isOperationCancelled(); }

private:
    struct Style
    {
        QString layerKey;
        bool visible = true;
        QColor color = Qt::black;
        PDFReal lineWidth = 0.0;    ///< Points
        QByteArray dash;            ///< Dash operator (empty = solid line)
        int lineWeight = -3;
        QByteArray linetype;
    };

    Style resolveStyle(const PDFCadEntity& entity, const Context& context, bool withLinetype) const;

    /// Returns the context of the entities of a block drawn with the style of its reference
    Context getBlockContext(const Style& style, const Context& context) const;
    static PDFReal getLinearScale(const QTransform& transform);
    static QTransform getObjectTransform(const PDFCadEntity& entity);
    static void addArc(QPainterPath& path, QPointF center, QPointF u, QPointF v, PDFReal t0, PDFReal t1, bool moveTo);
    static void addBulge(QPainterPath& path, QPointF p1, QPointF p2, PDFReal bulge);
    static QPolygonF evaluateSpline(int degree, const std::vector<PDFReal>& knots, const std::vector<QPointF>& controls, const std::vector<PDFReal>& weights);

    void drawEntity(const PDFCadEntity& entity, const Context& context);
    void drawPolyline(const PDFCadEntity& entity, const Context& context);
    void drawText(const PDFCadEntity& entity, const Context& context, bool isAttribute);
    void drawMText(const PDFCadEntity& entity, const Context& context);
    void drawInsert(const PDFCadEntity& entity, const Context& context);
    void drawHatch(const PDFCadEntity& entity, const Context& context);
    void drawSpline(const PDFCadEntity& entity, const Context& context);
    void drawLeader(const PDFCadEntity& entity, const Context& context);

    /// Writes a path given in the coordinates of the entity
    void writePath(const Style& style, const QPainterPath& path, const QTransform& transform, bool stroke, bool fill, PDFReal lineWidth = -1.0, bool flatCaps = false);
    void writeText(const Style& style, const QString& text, const QTransform& textToOutput);

    /// Writes a dot (point entity) as a filled circle of the diameter in points
    void writeDot(const Style& style, QPointF point, const QTransform& transform, PDFReal diameter);

    /// Is the rectangle of the output, enlarged by the margin, completely outside of the clipped region?
    bool isOutsideOfClip(const QRectF& rect, PDFReal margin) const;

    void setLayer(const QString& layerKey);
    void setStrokeColor(const QColor& color);
    void setFillColor(const QColor& color);
    void setLineWidth(PDFReal width);
    void setDash(const QByteArray& dash);
    void resetState();

    static QByteArray formatNumber(PDFReal value);
    static QByteArray formatColor(const QColor& color);
    static QStringList parseMText(const QString& text);

    const PDFCadDrawing& m_drawing;
    const PDFOperationControl* m_operationControl = nullptr;
    bool m_boundsMode = false;
    QRectF m_bounds;
    bool m_hasBounds = false;
    bool m_hasClip = false;
    QRectF m_clipRect;
    QByteArray m_content;
    std::map<QString, int> m_layerIndices;
    std::vector<QString> m_layerNames;
    std::set<QByteArray> m_skippedTypes;

    /// Maximal number of entities drawn by the blocks inserted into a drawing
    static constexpr qint64 MAXIMAL_EXPANDED_ENTITY_COUNT = 10000000;
    qint64 m_expandedEntityCounter = 0;
    std::set<QString> m_missingReferences;
    std::set<QString> m_viewportFrozenLayers;
    int m_entityCounter = 0;

    int m_currentLayer = -1;
    QColor m_strokeColor;
    QColor m_fillColor;
    PDFReal m_lineWidth = -1.0;
    QByteArray m_dash = "none";
};

QByteArray PDFCadImportRenderer::formatNumber(PDFReal value)
{
    if (!std::isfinite(value) || std::abs(value) < 0.0005)
    {
        return QByteArrayLiteral("0");
    }

    QByteArray text = QByteArray::number(value, 'f', 3);
    while (text.endsWith('0'))
    {
        text.chop(1);
    }
    if (text.endsWith('.'))
    {
        text.chop(1);
    }
    return text;
}

QByteArray PDFCadImportRenderer::formatColor(const QColor& color)
{
    return formatNumber(color.redF()) + ' ' + formatNumber(color.greenF()) + ' ' + formatNumber(color.blueF());
}

PDFReal PDFCadImportRenderer::getLinearScale(const QTransform& transform)
{
    return std::sqrt(std::abs(transform.m11() * transform.m22() - transform.m12() * transform.m21()));
}

QTransform PDFCadImportRenderer::getObjectTransform(const PDFCadEntity& entity)
{
    // Object coordinate system of an entity with the extrusion (0, 0, -1) is mirrored
    if (entity.getReal(230, 1.0) < 0.0)
    {
        return QTransform(-1.0, 0.0, 0.0, 1.0, 0.0, 0.0);
    }
    return QTransform();
}

PDFCadImportRenderer::Style PDFCadImportRenderer::resolveStyle(const PDFCadEntity& entity, const Context& context, bool withLinetype) const
{
    Style style;

    QString layerName = m_drawing.decode(entity.getString(8).trimmed());
    if (layerName.isEmpty())
    {
        layerName = QStringLiteral("0");
    }
    if (layerName == QLatin1String("0") && !context.blockLayer.isEmpty())
    {
        layerName = context.blockLayer;
    }
    style.layerKey = layerName.toUpper();

    PDFCadLayer layer;
    layer.name = layerName;
    auto it = m_drawing.layers.find(style.layerKey);
    if (it != m_drawing.layers.cend())
    {
        layer = it->second;
    }
    style.visible = layer.visible;
    if (!context.frozenLayer.isEmpty())
    {
        style.layerKey = context.frozenLayer;
        style.visible = false;
    }

    const int colorIndex = entity.getInt(62, 256);
    if (entity.has(420))
    {
        style.color = QColor::fromRgb(QRgb(entity.getInt(420) & 0xFFFFFF));
    }
    else if (colorIndex == 0)
    {
        style.color = context.blockColor;
    }
    else if (colorIndex >= 256 || colorIndex < 0)
    {
        style.color = layer.color;
    }
    else
    {
        style.color = PDFCadImport::getIndexColor(colorIndex);
    }

    // White is drawn black on the paper
    if (style.color.lightness() >= 250)
    {
        style.color = Qt::black;
    }

    style.lineWeight = entity.getInt(370, -1);
    if (style.lineWeight == -1)
    {
        style.lineWeight = layer.lineWeight;
    }
    else if (style.lineWeight == -2)
    {
        style.lineWeight = context.blockLineWeight;
    }
    if (style.lineWeight < 0)
    {
        style.lineWeight = 25;
    }
    style.lineWidth = style.lineWeight / 100.0 / 25.4 * 72.0;

    QByteArray linetype = entity.getString(6).trimmed().toUpper();
    if (linetype.isEmpty() || linetype == "BYLAYER")
    {
        linetype = layer.linetype;
    }
    else if (linetype == "BYBLOCK")
    {
        linetype = context.blockLinetype;
    }
    style.linetype = linetype;

    if (withLinetype && !linetype.isEmpty() && linetype != "CONTINUOUS")
    {
        auto patternIt = m_drawing.linetypes.find(linetype);
        if (patternIt != m_drawing.linetypes.cend() && !patternIt->second.empty())
        {
            const PDFReal scale = m_drawing.ltScale * entity.getReal(48, 1.0) * getLinearScale(context.transform);
            std::vector<PDFReal> dashes;
            bool lastOn = false;
            PDFReal total = 0.0;
            for (PDFReal element : patternIt->second)
            {
                const bool on = element >= 0.0;
                const PDFReal length = std::abs(element) * scale;
                total += length;
                if (!dashes.empty() && on == lastOn)
                {
                    dashes.back() += length;
                }
                else
                {
                    if (dashes.empty() && !on)
                    {
                        dashes.push_back(0.0);
                    }
                    dashes.push_back(length);
                }
                lastOn = on;
            }

            // Too dense patterns are drawn as continuous lines
            if (total >= 1.0 && dashes.size() >= 2)
            {
                QByteArray dash = "[";
                for (size_t i = 0; i < dashes.size(); ++i)
                {
                    if (i > 0)
                    {
                        dash += ' ';
                    }
                    dash += formatNumber(dashes[i]);
                }
                dash += "] 0 d";
                style.dash = dash;
            }
        }
    }

    return style;
}

PDFCadImportRenderer::Context PDFCadImportRenderer::getBlockContext(const Style& style, const Context& context) const
{
    Context blockContext = context;
    auto it = m_drawing.layers.find(style.layerKey);
    blockContext.blockLayer = it != m_drawing.layers.cend() ? it->second.name : style.layerKey;
    blockContext.blockColor = style.color;
    blockContext.blockLineWeight = style.lineWeight;
    blockContext.blockLinetype = style.linetype;
    blockContext.depth = context.depth + 1;
    if (it != m_drawing.layers.cend() && it->second.frozen)
    {
        blockContext.frozenLayer = style.layerKey;
    }
    return blockContext;
}

void PDFCadImportRenderer::addArc(QPainterPath& path, QPointF center, QPointF u, QPointF v, PDFReal t0, PDFReal t1, bool moveTo)
{
    auto point = [&](PDFReal t) { return center + u * std::cos(t) + v * std::sin(t); };
    auto derivative = [&](PDFReal t) { return -u * std::sin(t) + v * std::cos(t); };

    const PDFReal sweep = t1 - t0;
    const int segments = std::max(1, int(std::ceil(std::abs(sweep) / (M_PI / 2.0) - 1e-9)));
    const PDFReal step = sweep / segments;
    const PDFReal k = 4.0 / 3.0 * std::tan(step / 4.0);

    if (moveTo)
    {
        path.moveTo(point(t0));
    }
    else if (path.elementCount() == 0)
    {
        path.moveTo(point(t0));
    }
    else
    {
        path.lineTo(point(t0));
    }

    for (int i = 0; i < segments; ++i)
    {
        const PDFReal a = t0 + i * step;
        const PDFReal b = a + step;
        const QPointF p0 = point(a);
        const QPointF p3 = point(b);
        path.cubicTo(p0 + derivative(a) * k, p3 - derivative(b) * k, p3);
    }
}

void PDFCadImportRenderer::addBulge(QPainterPath& path, QPointF p1, QPointF p2, PDFReal bulge)
{
    if (std::abs(bulge) < 1e-9 || p1 == p2)
    {
        path.lineTo(p2);
        return;
    }

    const QPointF chord = p2 - p1;
    const QPointF normal(-chord.y(), chord.x());
    const QPointF center = p1 + chord * 0.5 + normal * ((1.0 - bulge * bulge) / (4.0 * bulge));
    const QPointF r = p1 - center;
    const PDFReal radius = std::hypot(r.x(), r.y());
    const PDFReal start = std::atan2(r.y(), r.x());
    const PDFReal sweep = 4.0 * std::atan(bulge);
    addArc(path, center, QPointF(radius, 0.0), QPointF(0.0, radius), start, start + sweep, false);
}

QPolygonF PDFCadImportRenderer::evaluateSpline(int degree, const std::vector<PDFReal>& knots, const std::vector<QPointF>& controls, const std::vector<PDFReal>& weights)
{
    QPolygonF polygon;
    const int n = int(controls.size());
    if (n < 2)
    {
        return polygon;
    }

    degree = qBound(1, degree, n - 1);
    std::vector<PDFReal> knotVector = knots;
    if (int(knotVector.size()) != n + degree + 1)
    {
        // Clamped uniform knots
        knotVector.clear();
        for (int i = 0; i < n + degree + 1; ++i)
        {
            knotVector.push_back(qBound(0, i - degree, n - degree));
        }
    }

    const bool rational = int(weights.size()) == n;
    const PDFReal tStart = knotVector[degree];
    const PDFReal tEnd = knotVector[n];
    if (!(tEnd > tStart))
    {
        for (const QPointF& point : controls)
        {
            polygon << point;
        }
        return polygon;
    }

    // Splines of a few spans are long curves, splines of many spans are contours
    const int samples = std::clamp((n - degree) * 8, 48, 20000);
    for (int sample = 0; sample <= samples; ++sample)
    {
        const PDFReal t = std::min(tStart + (tEnd - tStart) * sample / samples, tEnd - 1e-12 * (tEnd - tStart));

        int span = degree;
        while (span < n - 1 && t >= knotVector[span + 1])
        {
            ++span;
        }

        // de Boor in homogeneous coordinates
        std::vector<PDFReal> x(degree + 1), y(degree + 1), w(degree + 1);
        for (int j = 0; j <= degree; ++j)
        {
            const int index = qBound(0, span - degree + j, n - 1);
            const PDFReal weight = rational ? weights[index] : 1.0;
            x[j] = controls[index].x() * weight;
            y[j] = controls[index].y() * weight;
            w[j] = weight;
        }
        for (int r = 1; r <= degree; ++r)
        {
            for (int j = degree; j >= r; --j)
            {
                const int i = span - degree + j;
                const PDFReal denominator = knotVector[i + degree - r + 1] - knotVector[i];
                const PDFReal alpha = denominator != 0.0 ? (t - knotVector[i]) / denominator : 0.0;
                x[j] = (1.0 - alpha) * x[j - 1] + alpha * x[j];
                y[j] = (1.0 - alpha) * y[j - 1] + alpha * y[j];
                w[j] = (1.0 - alpha) * w[j - 1] + alpha * w[j];
            }
        }
        if (w[degree] != 0.0)
        {
            polygon << QPointF(x[degree] / w[degree], y[degree] / w[degree]);
        }
    }
    return polygon;
}

void PDFCadImportRenderer::resetState()
{
    m_currentLayer = -1;
    m_strokeColor = QColor();
    m_fillColor = QColor();
    m_lineWidth = -1.0;
    m_dash = "none";
}

void PDFCadImportRenderer::setLayer(const QString& layerKey)
{
    auto it = m_layerIndices.find(layerKey);
    int index = 0;
    if (it == m_layerIndices.cend())
    {
        index = int(m_layerNames.size());
        m_layerIndices[layerKey] = index;
        auto layerIt = m_drawing.layers.find(layerKey);
        m_layerNames.push_back(layerIt != m_drawing.layers.cend() ? layerIt->second.name : layerKey);
    }
    else
    {
        index = it->second;
    }

    if (index != m_currentLayer)
    {
        if (m_currentLayer >= 0)
        {
            m_content += "EMC\n";
        }
        m_content += "/OC /L" + QByteArray::number(index) + " BDC\n";
        m_currentLayer = index;
    }
}

void PDFCadImportRenderer::setStrokeColor(const QColor& color)
{
    if (color != m_strokeColor)
    {
        m_content += formatColor(color) + " RG\n";
        m_strokeColor = color;
    }
}

void PDFCadImportRenderer::setFillColor(const QColor& color)
{
    if (color != m_fillColor)
    {
        m_content += formatColor(color) + " rg\n";
        m_fillColor = color;
    }
}

void PDFCadImportRenderer::setLineWidth(PDFReal width)
{
    if (std::abs(width - m_lineWidth) > 1e-4)
    {
        m_content += formatNumber(width) + " w\n";
        m_lineWidth = width;
    }
}

void PDFCadImportRenderer::setDash(const QByteArray& dash)
{
    if (dash != m_dash)
    {
        m_content += (dash.isEmpty() ? QByteArrayLiteral("[] 0 d") : dash) + "\n";
        m_dash = dash;
    }
}

void PDFCadImportRenderer::beginClip(const QRectF& rect)
{
    if (m_boundsMode)
    {
        return;
    }
    if (m_currentLayer >= 0)
    {
        m_content += "EMC\n";
    }
    resetState();
    m_hasClip = true;
    m_clipRect = rect.normalized();
    m_content += "q " + formatNumber(rect.left()) + ' ' + formatNumber(rect.top()) + ' ' + formatNumber(rect.width()) + ' ' + formatNumber(rect.height()) + " re W n\n";
}

void PDFCadImportRenderer::endClip()
{
    if (m_boundsMode)
    {
        return;
    }
    if (m_currentLayer >= 0)
    {
        m_content += "EMC\n";
    }
    m_content += "Q\n";
    m_hasClip = false;
    resetState();
}

bool PDFCadImportRenderer::isOutsideOfClip(const QRectF& rect, PDFReal margin) const
{
    // Not QRectF::intersects, which is false for the bounds of horizontal and vertical lines
    return m_hasClip && (rect.right() + margin < m_clipRect.left() || rect.left() - margin > m_clipRect.right() ||
                         rect.bottom() + margin < m_clipRect.top() || rect.top() - margin > m_clipRect.bottom());
}

QByteArray PDFCadImportRenderer::finish()
{
    if (m_currentLayer >= 0)
    {
        m_content += "EMC\n";
    }
    resetState();
    return std::exchange(m_content, QByteArray());
}

void PDFCadImportRenderer::writePath(const Style& style, const QPainterPath& path, const QTransform& transform, bool stroke, bool fill, PDFReal lineWidth, bool flatCaps)
{
    if (path.isEmpty() || m_viewportFrozenLayers.count(style.layerKey))
    {
        return;
    }

    const QPainterPath mappedPath = transform.map(path);
    if (m_boundsMode)
    {
        if (style.visible)
        {
            const QRectF rect = mappedPath.controlPointRect();
            m_bounds = m_bounds.isNull() ? rect : m_bounds.united(rect);
            m_hasBounds = true;
        }
        return;
    }

    // Paths completely outside of the viewport are not written (the control points bound the path,
    // the margin covers the line width with its caps and joins)
    if (isOutsideOfClip(mappedPath.controlPointRect(), 2.0 * std::max(lineWidth >= 0.0 ? lineWidth : style.lineWidth, 0.0) + 1.0))
    {
        return;
    }

    setLayer(style.layerKey);
    if (stroke)
    {
        setStrokeColor(style.color);
        setLineWidth(lineWidth >= 0.0 ? lineWidth : style.lineWidth);
        setDash(style.dash);
        if (flatCaps)
        {
            m_content += "0 J 0 j\n";
        }
    }
    if (fill)
    {
        setFillColor(style.color);
    }

    for (int i = 0; i < mappedPath.elementCount(); ++i)
    {
        const QPainterPath::Element element = mappedPath.elementAt(i);
        switch (element.type)
        {
            case QPainterPath::MoveToElement:
                m_content += formatNumber(element.x) + ' ' + formatNumber(element.y) + " m\n";
                break;
            case QPainterPath::LineToElement:
                m_content += formatNumber(element.x) + ' ' + formatNumber(element.y) + " l\n";
                break;
            case QPainterPath::CurveToElement:
                if (i + 2 < mappedPath.elementCount())
                {
                    const QPainterPath::Element c2 = mappedPath.elementAt(i + 1);
                    const QPainterPath::Element p = mappedPath.elementAt(i + 2);
                    m_content += formatNumber(element.x) + ' ' + formatNumber(element.y) + ' ' +
                                 formatNumber(c2.x) + ' ' + formatNumber(c2.y) + ' ' +
                                 formatNumber(p.x) + ' ' + formatNumber(p.y) + " c\n";
                    i += 2;
                }
                break;
            case QPainterPath::CurveToDataElement:
                break;
        }
    }

    if (stroke && fill)
    {
        m_content += "B*\n";
    }
    else if (fill)
    {
        m_content += "f*\n";
    }
    else
    {
        m_content += "S\n";
    }

    if (stroke && flatCaps)
    {
        m_content += "1 J 1 j\n";
    }
}

void PDFCadImportRenderer::writeText(const Style& style, const QString& text, const QTransform& textToOutput)
{
    const QString representableText = PDFPageStamper::getRepresentableText(text);
    if (representableText.trimmed().isEmpty() || m_viewportFrozenLayers.count(style.layerKey))
    {
        return;
    }

    if (m_boundsMode)
    {
        if (style.visible)
        {
            const PDFReal width = PDFPageStamper::getTextWidth(PDFStampFont::Helvetica, representableText, 1.0);
            const QRectF rect = textToOutput.mapRect(QRectF(0.0, -0.25, width, 1.0));
            m_bounds = m_bounds.isNull() ? rect : m_bounds.united(rect);
            m_hasBounds = true;
        }
        return;
    }

    // Texts completely outside of the viewport are not written, so they are not found on the sheet;
    // the box is half of the font size larger than the text on each side
    if (m_hasClip)
    {
        const PDFReal width = PDFPageStamper::getTextWidth(PDFStampFont::Helvetica, representableText, 1.0);
        if (isOutsideOfClip(textToOutput.mapRect(QRectF(-0.5, -0.75, width + 1.0, 2.0)), 1.0))
        {
            return;
        }
    }

    setLayer(style.layerKey);
    setFillColor(style.color);
    const QByteArray encoded = PDFEncoding::convertToEncoding(representableText, PDFEncoding::Encoding::WinAnsi);
    m_content += "BT /F1 1 Tf " + formatNumber(textToOutput.m11()) + ' ' + formatNumber(textToOutput.m12()) + ' ' +
                 formatNumber(textToOutput.m21()) + ' ' + formatNumber(textToOutput.m22()) + ' ' +
                 formatNumber(textToOutput.dx()) + ' ' + formatNumber(textToOutput.dy()) + " Tm <" + encoded.toHex() + "> Tj ET\n";
}

void PDFCadImportRenderer::writeDot(const Style& style, QPointF point, const QTransform& transform, PDFReal diameter)
{
    // A line of zero length is not a path for QPainterPath (and some viewers do not draw its caps),
    // the dot is a filled circle in the coordinates of the output
    const QPointF center = transform.map(point);
    const PDFReal radius = diameter / 2.0;
    QPainterPath path;
    path.addEllipse(center, radius, radius);
    writePath(style, path, QTransform(), false, true);
}

std::vector<QRectF> PDFCadImportRenderer::measureEntities(const std::vector<PDFCadEntity>& entities, const Context& context)
{
    std::vector<QRectF> rectangles;
    rectangles.reserve(entities.size());
    setBoundsMode(true);
    for (const PDFCadEntity& entity : entities)
    {
        if ((++m_entityCounter % 1024) == 0 && isCancelled())
        {
            break;
        }
        m_bounds = QRectF();
        m_hasBounds = false;
        drawEntity(entity, context);
        if (m_hasBounds)
        {
            rectangles.push_back(m_bounds.normalized());
        }
    }
    setBoundsMode(false);
    return rectangles;
}

QStringList PDFCadImportRenderer::parseMText(const QString& text)
{
    QStringList lines;
    QString line;
    const qsizetype size = text.size();
    for (qsizetype i = 0; i < size; ++i)
    {
        const QChar character = text[i];
        if (character == QChar('{') || character == QChar('}'))
        {
            continue;
        }
        if (character != QChar('\\') || i + 1 >= size)
        {
            line += character;
            continue;
        }

        const QChar code = text[i + 1];
        ++i;
        switch (code.unicode())
        {
            case 'P':
            case 'X':
                lines << line;
                line.clear();
                break;
            case '~':
                line += QChar(' ');
                break;
            case '\\':
            case '{':
            case '}':
                line += code;
                break;
            case 'L': case 'l': case 'O': case 'o': case 'K': case 'k': case 'N':
                break;
            case 'S':
            {
                // Stacked text a^b, a/b, a#b up to the semicolon
                const qsizetype end = text.indexOf(QChar(';'), i + 1);
                QString stacked = text.mid(i + 1, (end < 0 ? size : end) - i - 1);
                stacked.replace(QChar('^'), QChar('/'));
                stacked.replace(QChar('#'), QChar('/'));
                line += stacked.trimmed();
                i = end < 0 ? size : end;
                break;
            }
            default:
            {
                // Formatting codes with a value ended by a semicolon (\f, \H, \C, \A, \Q, \T, \W, \p ...)
                const qsizetype end = text.indexOf(QChar(';'), i + 1);
                if (code.isLetter() && end >= 0)
                {
                    i = end;
                }
                else
                {
                    line += code;
                }
                break;
            }
        }
    }
    lines << line;
    return lines;
}

void PDFCadImportRenderer::drawEntities(const std::vector<PDFCadEntity>& entities, const Context& context)
{
    if (context.depth == 0)
    {
        m_expandedEntityCounter = 0;
    }

    for (const PDFCadEntity& entity : entities)
    {
        if ((++m_entityCounter % 1024) == 0 && isCancelled())
        {
            return;
        }

        // Blocks can be inserted into other blocks many times, so a small file can
        // contain an arbitrary number of entities
        if (context.depth > 0 && ++m_expandedEntityCounter > MAXIMAL_EXPANDED_ENTITY_COUNT)
        {
            m_skippedTypes.insert("INSERT (too many objects in the blocks)");
            return;
        }

        drawEntity(entity, context);
    }
}

void PDFCadImportRenderer::drawEntity(const PDFCadEntity& entity, const Context& context)
{
    // Invisible entities
    if (entity.getInt(60) == 1)
    {
        return;
    }

    const QByteArray& type = entity.type;
    const QTransform objectTransform = getObjectTransform(entity) * context.transform;

    if (type == "LINE")
    {
        QPainterPath path;
        path.moveTo(entity.getPoint(10));
        path.lineTo(entity.getPoint(11));
        writePath(resolveStyle(entity, context, true), path, context.transform, true, false);
    }
    else if (type == "LWPOLYLINE" || type == "POLYLINE")
    {
        drawPolyline(entity, context);
    }
    else if (type == "CIRCLE" || type == "ARC")
    {
        const QPointF center = entity.getPoint(10);
        const PDFReal radius = entity.getReal(40);
        if (radius <= 0.0)
        {
            return;
        }

        QPainterPath path;
        if (type == "CIRCLE")
        {
            addArc(path, center, QPointF(radius, 0.0), QPointF(0.0, radius), 0.0, 2.0 * M_PI, true);
            path.closeSubpath();
        }
        else
        {
            const PDFReal start = qDegreesToRadians(entity.getReal(50));
            PDFReal end = qDegreesToRadians(entity.getReal(51));
            while (end <= start)
            {
                end += 2.0 * M_PI;
            }
            addArc(path, center, QPointF(radius, 0.0), QPointF(0.0, radius), start, end, true);
        }
        writePath(resolveStyle(entity, context, true), path, objectTransform, true, false);
    }
    else if (type == "ELLIPSE")
    {
        const QPointF center = entity.getPoint(10);
        const QPointF major = entity.getPoint(11);
        const PDFReal ratio = entity.getReal(40, 1.0);
        const bool flipped = entity.getReal(230, 1.0) < 0.0;
        const QPointF minor = flipped ? QPointF(major.y(), -major.x()) * ratio : QPointF(-major.y(), major.x()) * ratio;
        const PDFReal start = entity.getReal(41, 0.0);
        PDFReal end = entity.getReal(42, 2.0 * M_PI);
        while (end <= start)
        {
            end += 2.0 * M_PI;
        }
        QPainterPath path;
        addArc(path, center, major, minor, start, end, true);
        if (std::abs(end - start - 2.0 * M_PI) < 1e-6)
        {
            path.closeSubpath();
        }
        writePath(resolveStyle(entity, context, true), path, context.transform, true, false);
    }
    else if (type == "SPLINE")
    {
        drawSpline(entity, context);
    }
    else if (type == "POINT")
    {
        const Style style = resolveStyle(entity, context, false);
        writeDot(style, entity.getPoint(10), context.transform, std::max(style.lineWidth, 1.0));
    }
    else if (type == "SOLID" || type == "TRACE")
    {
        const QPointF p1 = entity.getPoint(10);
        const QPointF p2 = entity.getPoint(11);
        const QPointF p3 = entity.getPoint(12);
        const QPointF p4 = entity.has(13) ? entity.getPoint(13) : p3;
        QPainterPath path;
        path.moveTo(p1);
        path.lineTo(p2);
        path.lineTo(p4);
        path.lineTo(p3);
        path.closeSubpath();
        writePath(resolveStyle(entity, context, false), path, objectTransform, false, true);
    }
    else if (type == "TEXT")
    {
        drawText(entity, context, false);
    }
    else if (type == "MTEXT")
    {
        drawMText(entity, context);
    }
    else if (type == "INSERT" || (type == "ACAD_TABLE" && m_drawing.blocks.count(entity.getString(2).trimmed().toUpper())))
    {
        // A table is drawn by its anonymous block
        drawInsert(entity, context);
    }
    else if (type == "DIMENSION")
    {
        auto it = m_drawing.blocks.find(entity.getString(2).trimmed().toUpper());
        if (it != m_drawing.blocks.cend() && context.depth < 16)
        {
            const Style style = resolveStyle(entity, context, false);
            if (!m_viewportFrozenLayers.count(style.layerKey))
            {
                drawEntities(it->second.entities, getBlockContext(style, context));
            }
        }
    }
    else if (type == "LEADER")
    {
        drawLeader(entity, context);
    }
    else if (type == "HATCH")
    {
        drawHatch(entity, context);
    }
    else if (type == "ATTDEF" || type == "VIEWPORT" || type == "SEQEND" || type == "VERTEX" || type == "ATTRIB")
    {
        // Templates of attributes are not drawn, viewports are drawn by the layouts
    }
    else
    {
        m_skippedTypes.insert(type);
    }
}

void PDFCadImportRenderer::drawPolyline(const PDFCadEntity& entity, const Context& context)
{
    struct Vertex
    {
        QPointF point;
        PDFReal bulge = 0.0;
        PDFReal startWidth = 0.0;   ///< Width at the start of the segment following the vertex
        PDFReal endWidth = 0.0;     ///< Width at the end of the segment following the vertex
    };

    std::vector<Vertex> vertices;
    const PDFReal width = entity.getReal(43, 0.0);
    const int flags = entity.getInt(70);

    if (entity.type == "LWPOLYLINE")
    {
        for (const PDFCadCode& code : entity.codes)
        {
            const PDFReal value = code.value.trimmed().toDouble();
            switch (code.code)
            {
                case 10:
                    vertices.push_back(Vertex{ QPointF(value, 0.0), 0.0, width, width });
                    break;
                case 20:
                    if (!vertices.empty())
                    {
                        vertices.back().point.setY(value);
                    }
                    break;
                case 42:
                    if (!vertices.empty())
                    {
                        vertices.back().bulge = value;
                    }
                    break;
                case 40:
                    if (!vertices.empty())
                    {
                        vertices.back().startWidth = value;
                    }
                    break;
                case 41:
                    if (!vertices.empty())
                    {
                        vertices.back().endWidth = value;
                    }
                    break;
                default:
                    break;
            }
        }
    }
    else
    {
        // Meshes and polyface meshes are not drawn
        if (flags & (16 | 64))
        {
            m_skippedTypes.insert("POLYLINE (mesh)");
            return;
        }

        const PDFReal defaultStartWidth = entity.getReal(40, 0.0);
        const PDFReal defaultEndWidth = entity.getReal(41, 0.0);
        for (const PDFCadEntity& vertex : entity.children)
        {
            // Control points of the spline frame are not drawn
            if (vertex.type != "VERTEX" || (vertex.getInt(70) & 16))
            {
                continue;
            }
            vertices.push_back(Vertex{ vertex.getPoint(10), vertex.getReal(42), vertex.getReal(40, defaultStartWidth), vertex.getReal(41, defaultEndWidth) });
        }
    }

    if (vertices.empty())
    {
        return;
    }

    const bool closed = flags & 1;
    QPainterPath path;
    path.moveTo(vertices.front().point);
    for (size_t i = 1; i < vertices.size(); ++i)
    {
        addBulge(path, vertices[i - 1].point, vertices[i].point, vertices[i - 1].bulge);
    }
    if (closed && vertices.size() > 1)
    {
        addBulge(path, vertices.back().point, vertices.front().point, vertices.back().bulge);
        path.closeSubpath();
    }

    // 3D polylines are in the world coordinates
    const QTransform transform = (flags & 8) ? context.transform : getObjectTransform(entity) * context.transform;
    const Style style = resolveStyle(entity, context, true);

    const size_t segmentCount = closed && vertices.size() > 1 ? vertices.size() : vertices.size() - 1;
    const PDFReal firstWidth = vertices.front().startWidth;
    const bool constantWidth = segmentCount == 0 || std::all_of(vertices.cbegin(), vertices.cbegin() + segmentCount, [firstWidth](const Vertex& vertex)
    {
        return qAbs(vertex.startWidth - firstWidth) < 1e-9 && qAbs(vertex.endWidth - firstWidth) < 1e-9;
    });

    if (vertices.size() == 1)
    {
        // A polyline of one vertex is a dot
        writeDot(style, vertices.front().point, transform, std::max({ firstWidth * getLinearScale(transform), style.lineWidth, 1.0 }));
        return;
    }

    if (constantWidth)
    {
        // The ends of a wide polyline are flat (a filled rectangle can be a single short wide segment)
        const bool isWide = firstWidth > 0.0 && segmentCount > 0;
        writePath(style, path, transform, true, false, isWide ? std::max(firstWidth * getLinearScale(transform), style.lineWidth) : -1.0, isWide);
        return;
    }

    // Segments of different widths (arrows): the tapered segments are filled, the segments
    // without a width are lines
    for (size_t i = 0; i < segmentCount; ++i)
    {
        const Vertex& vertex = vertices[i];
        QPainterPath segment;
        segment.moveTo(vertex.point);
        addBulge(segment, vertex.point, vertices[(i + 1) % vertices.size()].point, vertex.bulge);

        if (vertex.startWidth <= 0.0 && vertex.endWidth <= 0.0)
        {
            writePath(style, segment, transform, true, false);
            continue;
        }

        const PDFReal length = segment.length();
        if (length <= 0.0)
        {
            continue;
        }

        const int steps = std::abs(vertex.bulge) < 1e-9 ? 1 : 24;
        QPolygonF left;
        QPolygonF right;
        for (int step = 0; step <= steps; ++step)
        {
            const PDFReal t = PDFReal(step) / steps;
            const QPointF point = segment.pointAtPercent(t);
            const QPointF before = segment.pointAtPercent(std::max(t - 0.001, 0.0));
            const QPointF after = segment.pointAtPercent(std::min(t + 0.001, 1.0));
            const QPointF direction = after - before;
            const PDFReal directionLength = std::hypot(direction.x(), direction.y());
            const QPointF normal = directionLength > 0.0 ? QPointF(-direction.y(), direction.x()) / directionLength : QPointF();
            const PDFReal halfWidth = 0.5 * (vertex.startWidth + (vertex.endWidth - vertex.startWidth) * t);
            left << point + normal * halfWidth;
            right.prepend(point - normal * halfWidth);
        }

        QPainterPath outline;
        outline.addPolygon(left + right);
        outline.closeSubpath();
        writePath(style, outline, transform, false, true);
    }
}

void PDFCadImportRenderer::drawSpline(const PDFCadEntity& entity, const Context& context)
{
    std::vector<PDFReal> knots;
    std::vector<PDFReal> weights;
    std::vector<QPointF> controls;
    std::vector<QPointF> fits;
    for (const PDFCadCode& code : entity.codes)
    {
        const PDFReal value = code.value.trimmed().toDouble();
        switch (code.code)
        {
            case 40: knots.push_back(value); break;
            case 41: weights.push_back(value); break;
            case 10: controls.emplace_back(value, 0.0); break;
            case 20: if (!controls.empty()) { controls.back().setY(value); } break;
            case 11: fits.emplace_back(value, 0.0); break;
            case 21: if (!fits.empty()) { fits.back().setY(value); } break;
            default: break;
        }
    }

    QPolygonF polygon = controls.size() >= 2 ? evaluateSpline(entity.getInt(71, 3), knots, controls, weights) : QPolygonF();
    if (polygon.size() < 2)
    {
        polygon = QPolygonF(fits.cbegin(), fits.cend());
    }
    if (polygon.size() < 2)
    {
        return;
    }

    QPainterPath path;
    path.addPolygon(polygon);
    if (entity.getInt(70) & 1)
    {
        path.closeSubpath();
    }
    writePath(resolveStyle(entity, context, true), path, context.transform, true, false);
}

void PDFCadImportRenderer::drawLeader(const PDFCadEntity& entity, const Context& context)
{
    std::vector<QPointF> points;
    for (const PDFCadCode& code : entity.codes)
    {
        if (code.code == 10)
        {
            points.emplace_back(code.value.trimmed().toDouble(), 0.0);
        }
        else if (code.code == 20 && !points.empty())
        {
            points.back().setY(code.value.trimmed().toDouble());
        }
    }
    if (points.size() < 2)
    {
        return;
    }

    const Style style = resolveStyle(entity, context, true);
    QPainterPath path;
    path.addPolygon(QPolygonF(points.cbegin(), points.cend()));
    writePath(style, path, context.transform, true, false);

    // Arrow head at the first point
    if (entity.getInt(71, 1) != 0)
    {
        const PDFReal size = (m_drawing.dimArrowSize > 0.0 ? m_drawing.dimArrowSize : 0.18) * m_drawing.dimScale;
        const QPointF direction = points[0] - points[1];
        const PDFReal length = std::hypot(direction.x(), direction.y());
        if (length > 0.0)
        {
            const QPointF unit = direction / length;
            const QPointF normal(-unit.y(), unit.x());
            const QPointF base = points[0] - unit * size;
            QPainterPath arrow;
            arrow.moveTo(points[0]);
            arrow.lineTo(base + normal * size / 6.0);
            arrow.lineTo(base - normal * size / 6.0);
            arrow.closeSubpath();
            Style arrowStyle = style;
            arrowStyle.dash.clear();
            writePath(arrowStyle, arrow, context.transform, false, true);
        }
    }
}

void PDFCadImportRenderer::drawText(const PDFCadEntity& entity, const Context& context, bool isAttribute)
{
    if (isAttribute && (entity.getInt(70) & 1))
    {
        return;
    }

    const QString text = m_drawing.decode(entity.getString(1));
    const PDFReal height = entity.getReal(40, 1.0);
    if (text.trimmed().isEmpty() || height <= 0.0)
    {
        return;
    }

    // Height of the text is the height of the capitals
    const PDFReal fontSize = height / 0.718;
    PDFReal widthFactor = entity.getReal(41, 1.0);
    if (widthFactor <= 0.0)
    {
        widthFactor = 1.0;
    }
    const PDFReal oblique = qDegreesToRadians(entity.getReal(51, 0.0));
    PDFReal rotation = qDegreesToRadians(entity.getReal(50, 0.0));
    const int generation = entity.getInt(71, 0);
    const int horizontal = entity.getInt(72, 0);
    const int vertical = entity.getInt(isAttribute ? 74 : 73, 0);

    const QString representableText = PDFPageStamper::getRepresentableText(text);
    PDFReal width = PDFPageStamper::getTextWidth(PDFStampFont::Helvetica, representableText, fontSize) * widthFactor;

    QPointF origin = entity.getPoint(10);
    const QPointF alignment = entity.has(11) ? entity.getPoint(11) : origin;
    PDFReal size = fontSize;
    PDFReal offsetX = 0.0;
    PDFReal offsetY = 0.0;

    if ((horizontal == 3 || horizontal == 5) && alignment != origin)
    {
        // Aligned and fit texts fill the baseline between the two points
        const QPointF baseline = alignment - origin;
        const PDFReal baselineLength = std::hypot(baseline.x(), baseline.y());
        rotation = std::atan2(baseline.y(), baseline.x());
        if (width > 0.0)
        {
            if (horizontal == 3)
            {
                size = fontSize * baselineLength / width;
            }
            else
            {
                widthFactor *= baselineLength / width;
            }
            width = baselineLength;
        }
    }
    else if (horizontal != 0 || vertical != 0)
    {
        origin = alignment;
        switch (horizontal)
        {
            case 1: case 4: offsetX = -width / 2.0; break;
            case 2: offsetX = -width; break;
            default: break;
        }
        switch (vertical)
        {
            case 1: offsetY = height * 0.3; break;
            case 2: offsetY = -height / 2.0; break;
            case 3: offsetY = -height; break;
            default: break;
        }
        if (horizontal == 4 && vertical == 0)
        {
            offsetY = -height / 2.0;
        }
    }

    QTransform textTransform;
    textTransform.scale(size * widthFactor, size);
    textTransform *= QTransform(1.0, 0.0, std::tan(oblique), 1.0, 0.0, 0.0);
    if (generation & 2)
    {
        textTransform *= QTransform(-1.0, 0.0, 0.0, 1.0, width, 0.0);
    }
    if (generation & 4)
    {
        textTransform *= QTransform(1.0, 0.0, 0.0, -1.0, 0.0, height);
    }
    textTransform *= QTransform::fromTranslate(offsetX, offsetY);
    textTransform *= QTransform().rotateRadians(rotation);
    textTransform *= QTransform::fromTranslate(origin.x(), origin.y());

    writeText(resolveStyle(entity, context, false), text, textTransform * getObjectTransform(entity) * context.transform);
}

void PDFCadImportRenderer::drawMText(const PDFCadEntity& entity, const Context& context)
{
    QByteArray rawText;
    for (const PDFCadCode& code : entity.codes)
    {
        if (code.code == 3)
        {
            rawText += code.value;
        }
    }
    rawText += entity.getString(1);

    const PDFReal height = entity.getReal(40, 1.0);
    if (height <= 0.0)
    {
        return;
    }
    const PDFReal fontSize = height / 0.718;
    const PDFReal referenceWidth = entity.getReal(41, 0.0);
    const int attachment = qBound(1, entity.getInt(71, 1), 9);
    const PDFReal lineSpacing = height * 5.0 / 3.0 * entity.getReal(44, 1.0);

    // The rotation is written in degrees (the reference of the DXF format says radians)
    PDFReal rotation = qDegreesToRadians(entity.getReal(50, 0.0));
    if (entity.has(11))
    {
        const QPointF direction = entity.getPoint(11);
        rotation = std::atan2(direction.y(), direction.x());
    }

    // Lines of the paragraphs, wrapped in the reference width
    QStringList lines;
    for (const QString& paragraph : parseMText(m_drawing.decode(rawText)))
    {
        if (referenceWidth <= 0.0)
        {
            lines << paragraph;
            continue;
        }

        QString line;
        for (const QString& word : paragraph.split(QChar(' ')))
        {
            const QString candidate = line.isEmpty() ? word : line + QChar(' ') + word;
            if (!line.isEmpty() && PDFPageStamper::getTextWidth(PDFStampFont::Helvetica, PDFPageStamper::getRepresentableText(candidate), fontSize) > referenceWidth * 1.02)
            {
                lines << line;
                line = word;
            }
            else
            {
                line = candidate;
            }
        }
        lines << line;
    }

    const PDFReal totalHeight = height + (lines.size() - 1) * lineSpacing;
    const int row = (attachment - 1) / 3;
    const int column = (attachment - 1) % 3;
    PDFReal firstBaseline = -height;
    if (row == 1)
    {
        firstBaseline += totalHeight / 2.0;
    }
    else if (row == 2)
    {
        firstBaseline += totalHeight;
    }

    const Style style = resolveStyle(entity, context, false);
    const QTransform placement = QTransform().rotateRadians(rotation) * QTransform::fromTranslate(entity.getReal(10), entity.getReal(20)) * context.transform;
    for (int i = 0; i < lines.size(); ++i)
    {
        const PDFReal width = PDFPageStamper::getTextWidth(PDFStampFont::Helvetica, PDFPageStamper::getRepresentableText(lines[i]), fontSize);
        PDFReal x = 0.0;
        if (column == 1)
        {
            x = -width / 2.0;
        }
        else if (column == 2)
        {
            x = -width;
        }
        const PDFReal y = firstBaseline - i * lineSpacing;
        const QTransform textTransform = QTransform::fromScale(fontSize, fontSize) * QTransform::fromTranslate(x, y) * placement;
        writeText(style, lines[i], textTransform);
    }
}

void PDFCadImportRenderer::drawInsert(const PDFCadEntity& entity, const Context& context)
{
    const Style style = resolveStyle(entity, context, false);
    if (m_viewportFrozenLayers.count(style.layerKey))
    {
        return;
    }
    Context blockContext = getBlockContext(style, context);

    auto it = m_drawing.blocks.find(entity.getString(2).trimmed().toUpper());
    if (it != m_drawing.blocks.cend() && context.depth < 16)
    {
        const PDFCadBlock& block = it->second;
        if (block.entities.empty() && !block.externalReference.isEmpty())
        {
            m_missingReferences.insert(block.externalReference);
        }

        // The codes of the scale and of the array have another meaning in a table,
        // its rotation is given by the direction of its rows
        const bool isTable = entity.type == "ACAD_TABLE";
        const QPointF tableDirection = entity.getPoint(11, QPointF(1.0, 0.0));
        const QPointF position = entity.getPoint(10);
        const PDFReal scaleX = isTable ? 1.0 : entity.getReal(41, 1.0);
        const PDFReal scaleY = isTable ? 1.0 : entity.getReal(42, 1.0);
        const PDFReal rotation = isTable ? std::atan2(tableDirection.y(), tableDirection.x()) : qDegreesToRadians(entity.getReal(50, 0.0));
        const int columns = isTable ? 1 : qBound(1, entity.getInt(70, 1), 1000);
        const int rows = isTable ? 1 : qBound(1, entity.getInt(71, 1), 1000);
        const PDFReal columnSpacing = entity.getReal(44, 0.0);
        const PDFReal rowSpacing = entity.getReal(45, 0.0);

        const QTransform objectTransform = getObjectTransform(entity) * context.transform;
        const bool isTooLarge = columns * rows > 100000;
        if (isTooLarge)
        {
            m_skippedTypes.insert("INSERT (array of " + QByteArray::number(columns) + " x " + QByteArray::number(rows) + ")");
        }

        for (int row = 0; row < rows && !isTooLarge; ++row)
        {
            for (int column = 0; column < columns; ++column)
            {
                if (m_expandedEntityCounter > MAXIMAL_EXPANDED_ENTITY_COUNT || isCancelled())
                {
                    return;
                }

                blockContext.transform = QTransform::fromTranslate(-block.base.x(), -block.base.y()) *
                                         QTransform::fromScale(scaleX, scaleY) *
                                         QTransform::fromTranslate(column * columnSpacing, row * rowSpacing) *
                                         QTransform().rotateRadians(rotation) *
                                         QTransform::fromTranslate(position.x(), position.y()) *
                                         objectTransform;
                drawEntities(block.entities, blockContext);
            }
        }
    }

    // Attributes are in the coordinates of the drawing
    Context attributeContext = context;
    attributeContext.frozenLayer = blockContext.frozenLayer;
    for (const PDFCadEntity& attribute : entity.children)
    {
        if (attribute.type == "ATTRIB")
        {
            drawText(attribute, attributeContext, true);
        }
    }
}

QStringList PDFCadImportRenderer::getWarnings() const
{
    QStringList warnings;

    if (!m_skippedTypes.empty())
    {
        QStringList types;
        for (const QByteArray& type : m_skippedTypes)
        {
            types << QString::fromLatin1(type);
        }
        warnings << PDFTranslationContext::tr("Some objects of the drawing were not drawn: %1.").arg(types.join(QStringLiteral(", ")));
    }

    if (!m_missingReferences.empty())
    {
        const QStringList references(m_missingReferences.cbegin(), m_missingReferences.cend());
        warnings << PDFTranslationContext::tr("External drawings (xrefs) are not in the file and were not drawn: %1. Bind them in the CAD program and export the drawing again.").arg(references.join(QStringLiteral(", ")));
    }

    return warnings;
}

void PDFCadImportRenderer::drawHatch(const PDFCadEntity& entity, const Context& context)
{
    const std::vector<PDFCadCode>& codes = entity.codes;
    size_t i = 0;
    while (i < codes.size() && codes[i].code != 91)
    {
        ++i;
    }
    if (i >= codes.size())
    {
        return;
    }

    auto current = [&]() { return i < codes.size() ? codes[i].code : -1; };
    auto take = [&](int code, PDFReal defaultValue = 0.0) -> PDFReal
    {
        if (current() == code)
        {
            return codes[i++].value.trimmed().toDouble();
        }
        return defaultValue;
    };
    auto takePoint = [&](int code) { const PDFReal x = take(code); const PDFReal y = take(code + 10); return QPointF(x, y); };

    QPainterPath boundary;
    boundary.setFillRule(Qt::OddEvenFill);
    const int pathCount = int(take(91));
    for (int pathIndex = 0; pathIndex < pathCount && i < codes.size(); ++pathIndex)
    {
        while (i < codes.size() && current() != 92)
        {
            ++i;
        }
        const int flags = int(take(92));
        QPainterPath loop;
        if (flags & 2)
        {
            const bool hasBulge = take(72) != 0.0;
            take(73);
            const int count = int(take(93));
            std::vector<std::pair<QPointF, PDFReal>> vertices;
            for (int k = 0; k < count && current() == 10; ++k)
            {
                const QPointF point = takePoint(10);
                const PDFReal bulge = hasBulge ? take(42) : 0.0;
                vertices.emplace_back(point, bulge);
            }
            if (!vertices.empty())
            {
                loop.moveTo(vertices.front().first);
                for (size_t k = 0; k < vertices.size(); ++k)
                {
                    const auto& next = vertices[(k + 1) % vertices.size()];
                    addBulge(loop, vertices[k].first, next.first, vertices[k].second);
                }
                loop.closeSubpath();
            }
        }
        else
        {
            const int edgeCount = int(take(93));
            for (int edge = 0; edge < edgeCount && current() == 72; ++edge)
            {
                const int edgeType = int(take(72));
                switch (edgeType)
                {
                    case 1:
                    {
                        const QPointF start = takePoint(10);
                        const QPointF end = takePoint(11);
                        if (loop.elementCount() == 0)
                        {
                            loop.moveTo(start);
                        }
                        else
                        {
                            loop.lineTo(start);
                        }
                        loop.lineTo(end);
                        break;
                    }
                    case 2:
                    case 3:
                    {
                        const QPointF center = takePoint(10);
                        QPointF u;
                        QPointF v;
                        if (edgeType == 2)
                        {
                            const PDFReal radius = take(40);
                            u = QPointF(radius, 0.0);
                            v = QPointF(0.0, radius);
                        }
                        else
                        {
                            u = takePoint(11);
                            const PDFReal ratio = take(40, 1.0);
                            v = QPointF(-u.y(), u.x()) * ratio;
                        }
                        PDFReal start = qDegreesToRadians(take(50));
                        PDFReal end = qDegreesToRadians(take(51));
                        const bool counterClockwise = take(73, 1.0) != 0.0;
                        if (!counterClockwise)
                        {
                            start = -start;
                            end = -end;
                            while (end >= start)
                            {
                                end -= 2.0 * M_PI;
                            }
                        }
                        else
                        {
                            while (end <= start)
                            {
                                end += 2.0 * M_PI;
                            }
                        }
                        addArc(loop, center, u, v, start, end, false);
                        break;
                    }
                    case 4:
                    {
                        const int degree = int(take(94, 3.0));
                        take(73);
                        take(74);
                        take(95);
                        take(96);
                        std::vector<PDFReal> knots;
                        std::vector<QPointF> controls;
                        std::vector<PDFReal> weights;
                        while (current() == 40)
                        {
                            knots.push_back(take(40));
                        }
                        while (current() == 10)
                        {
                            controls.push_back(takePoint(10));
                            if (current() == 42)
                            {
                                weights.push_back(take(42));
                            }
                        }
                        std::vector<QPointF> fits;
                        if (current() == 97)
                        {
                            take(97);
                            while (current() == 11)
                            {
                                fits.push_back(takePoint(11));
                            }
                        }
                        while (current() == 12 || current() == 22 || current() == 13 || current() == 23)
                        {
                            ++i;
                        }
                        QPolygonF polygon = evaluateSpline(degree, knots, controls, weights);
                        if (polygon.size() < 2)
                        {
                            polygon = QPolygonF(fits.cbegin(), fits.cend());
                        }
                        for (const QPointF& point : polygon)
                        {
                            if (loop.elementCount() == 0)
                            {
                                loop.moveTo(point);
                            }
                            else
                            {
                                loop.lineTo(point);
                            }
                        }
                        break;
                    }
                    default:
                        break;
                }
            }
            loop.closeSubpath();
        }

        // Source objects of the boundary
        const int sourceCount = int(take(97));
        for (int k = 0; k < sourceCount && current() == 330; ++k)
        {
            ++i;
        }
        boundary.addPath(loop);
    }

    if (boundary.isEmpty())
    {
        return;
    }

    const QTransform transform = getObjectTransform(entity) * context.transform;
    Style style = resolveStyle(entity, context, false);
    const bool solid = entity.getInt(70) == 1 || entity.getInt(450) == 1;
    if (solid)
    {
        writePath(style, boundary, transform, false, true);
        return;
    }

    // Pattern lines clipped by the boundary (even-odd)
    while (i < codes.size() && current() != 78)
    {
        ++i;
    }
    const int lineCount = int(take(78));
    const QList<QPolygonF> polygons = boundary.toSubpathPolygons();
    const QRectF bounds = boundary.boundingRect();
    const std::array<QPointF, 4> corners = { bounds.topLeft(), bounds.topRight(), bounds.bottomLeft(), bounds.bottomRight() };

    QPainterPath pattern;
    int segmentCount = 0;
    constexpr int MAXIMAL_SEGMENTS = 100000;
    for (int line = 0; line < lineCount && segmentCount <= MAXIMAL_SEGMENTS; ++line)
    {
        const PDFReal angle = qDegreesToRadians(take(53));

        // These codes follow each other (43, 44), not by tens as the codes of the points
        const PDFReal baseX = take(43);
        const PDFReal baseY = take(44);
        const PDFReal offsetX = take(45);
        const PDFReal offsetY = take(46);
        const QPointF base(baseX, baseY);
        const QPointF offset(offsetX, offsetY);
        const int dashCount = int(take(79));
        std::vector<PDFReal> dashes;
        for (int k = 0; k < dashCount && current() == 49; ++k)
        {
            dashes.push_back(take(49));
        }

        const QPointF direction(std::cos(angle), std::sin(angle));
        const QPointF normal(-direction.y(), direction.x());
        const PDFReal spacing = QPointF::dotProduct(offset, normal);
        if (std::abs(spacing) < bounds.width() * 1e-5 + bounds.height() * 1e-5 + 1e-9)
        {
            continue;
        }

        PDFReal minimum = std::numeric_limits<PDFReal>::max();
        PDFReal maximum = std::numeric_limits<PDFReal>::lowest();
        for (const QPointF& corner : corners)
        {
            const PDFReal distance = QPointF::dotProduct(corner - base, normal) / spacing;
            minimum = std::min(minimum, distance);
            maximum = std::max(maximum, distance);
        }
        if (maximum - minimum > MAXIMAL_SEGMENTS)
        {
            segmentCount = MAXIMAL_SEGMENTS + 1;
            break;
        }

        PDFReal patternLength = 0.0;
        for (PDFReal dash : dashes)
        {
            patternLength += std::abs(dash);
        }

        for (int k = int(std::floor(minimum)); k <= int(std::ceil(maximum)) && segmentCount <= MAXIMAL_SEGMENTS; ++k)
        {
            const QPointF origin = base + offset * k;

            // Crossings of the line with the boundary
            std::vector<PDFReal> crossings;
            for (const QPolygonF& polygon : polygons)
            {
                for (int p = 0; p + 1 < polygon.size(); ++p)
                {
                    const PDFReal d1 = QPointF::dotProduct(polygon[p] - origin, normal);
                    const PDFReal d2 = QPointF::dotProduct(polygon[p + 1] - origin, normal);
                    if ((d1 < 0.0) != (d2 < 0.0))
                    {
                        const QPointF crossing = polygon[p] + (polygon[p + 1] - polygon[p]) * (d1 / (d1 - d2));
                        crossings.push_back(QPointF::dotProduct(crossing - origin, direction));
                    }
                }
            }
            std::sort(crossings.begin(), crossings.end());

            for (size_t c = 0; c + 1 < crossings.size(); c += 2)
            {
                const PDFReal t0 = crossings[c];
                const PDFReal t1 = crossings[c + 1];
                if (dashes.empty() || patternLength <= 0.0)
                {
                    pattern.moveTo(origin + direction * t0);
                    pattern.lineTo(origin + direction * t1);
                    ++segmentCount;
                    continue;
                }

                PDFReal position = std::floor(t0 / patternLength) * patternLength;
                while (position < t1 && segmentCount <= MAXIMAL_SEGMENTS)
                {
                    for (PDFReal dash : dashes)
                    {
                        const PDFReal length = std::abs(dash);
                        if (dash >= 0.0)
                        {
                            const PDFReal a = std::max(position, t0);
                            const PDFReal b = std::min(position + length, t1);
                            if (b >= a && (dash > 0.0 ? b > a : position >= t0))
                            {
                                pattern.moveTo(origin + direction * a);
                                pattern.lineTo(origin + direction * b);
                                ++segmentCount;
                            }
                        }
                        position += length;
                    }
                }
            }
        }
    }

    if (segmentCount > MAXIMAL_SEGMENTS)
    {
        // Too dense pattern: a light tint of the color
        style.color = QColor::fromRgbF(0.75 + style.color.redF() * 0.25, 0.75 + style.color.greenF() * 0.25, 0.75 + style.color.blueF() * 0.25);
        writePath(style, boundary, transform, false, true);
        return;
    }

    writePath(style, pattern, transform, true, false);
}

// PDFCadImport

class PDFCadImportHelper
{
public:
    PDFCadImportHelper() = delete;

    enum class LengthKind
    {
        Imperial,
        Metric,
        Plain
    };

    /// Length of a scale
    struct Length
    {
        PDFReal value = 0.0;    ///< Inches, the number itself for a plain number
        LengthKind kind = LengthKind::Plain;
    };

    /// Number: whole, decimal, fraction or whole with a fraction
    static std::optional<PDFReal> parseNumber(const QString& number)
    {
        static const QRegularExpression numberExpression(QStringLiteral("^(?:(\\d+)\\s+(\\d+)/(\\d+)|(\\d+)/(\\d+)|(\\d+(?:\\.\\d+)?))$"));
        const QRegularExpressionMatch numberMatch = numberExpression.match(number.trimmed());
        if (!numberMatch.hasMatch())
        {
            return std::nullopt;
        }
        if (!numberMatch.captured(6).isEmpty())
        {
            return numberMatch.captured(6).toDouble();
        }
        const bool mixed = !numberMatch.captured(1).isEmpty();
        const PDFReal whole = mixed ? numberMatch.captured(1).toDouble() : 0.0;
        const PDFReal numerator = numberMatch.captured(mixed ? 2 : 4).toDouble();
        const PDFReal denominator = numberMatch.captured(mixed ? 3 : 5).toDouble();
        if (denominator <= 0.0)
        {
            return std::nullopt;
        }
        return whole + numerator / denominator;
    }

    /// Length with a unit: 1", 1/8", 1 1/2", 1'-0", 20', 1 cm, 5 m, 1 inch, 1 in, 50 ft; a plain number has no unit
    static std::optional<Length> parseLength(QString part)
    {
        part = part.trimmed().toLower();
        while (part.endsWith(QChar('.')))
        {
            part.chop(1);
            part = part.trimmed();
        }
        static const QRegularExpression inchExpression(QStringLiteral("(?<![a-z])in(?![a-z])\\.?"));
        part.replace(QStringLiteral("inches"), QStringLiteral("\""));
        part.replace(QStringLiteral("inch"), QStringLiteral("\""));
        part.replace(inchExpression, QStringLiteral("\""));
        part.replace(QStringLiteral("feet"), QStringLiteral("'"));
        part.replace(QStringLiteral("foot"), QStringLiteral("'"));
        part.replace(QStringLiteral("ft."), QStringLiteral("'"));
        part.replace(QStringLiteral("ft"), QStringLiteral("'"));
        part.replace(QChar(0x2032), QChar('\''));
        part.replace(QChar(0x2033), QChar('"'));
        part.replace(QChar(0x201D), QChar('"'));
        part.replace(QChar(0x2019), QChar('\''));

        static const QRegularExpression metricExpression(QStringLiteral("^(\\d+(?:[.,]\\d+)?)\\s*(mm|cm|m)$"));
        const QRegularExpressionMatch metricMatch = metricExpression.match(part);
        if (metricMatch.hasMatch())
        {
            const PDFReal value = metricMatch.captured(1).replace(QChar(','), QChar('.')).toDouble();
            const QString unit = metricMatch.captured(2);
            const PDFReal millimeters = unit == QLatin1String("mm") ? value : (unit == QLatin1String("cm") ? value * 10.0 : value * 1000.0);
            return Length{ millimeters / 25.4, LengthKind::Metric };
        }

        PDFReal inches = 0.0;
        bool hasValue = false;
        const qsizetype feetIndex = part.indexOf(QChar('\''));
        if (feetIndex >= 0)
        {
            const std::optional<PDFReal> feet = parseNumber(part.left(feetIndex));
            if (!feet)
            {
                return std::nullopt;
            }
            inches += *feet * 12.0;
            hasValue = true;
            part = part.mid(feetIndex + 1).trimmed();
            if (part.startsWith(QChar('-')))
            {
                part = part.mid(1).trimmed();
            }
        }
        if (part.endsWith(QChar('"')))
        {
            const std::optional<PDFReal> value = parseNumber(part.chopped(1));
            if (!value)
            {
                return std::nullopt;
            }
            inches += *value;
            hasValue = true;
        }
        else if (!part.isEmpty())
        {
            // A number without a unit
            const std::optional<PDFReal> value = hasValue ? std::nullopt : parseNumber(part);
            if (!value)
            {
                return std::nullopt;
            }
            return Length{ *value, LengthKind::Plain };
        }
        return hasValue ? std::optional<Length>(Length{ inches, LengthKind::Imperial }) : std::nullopt;
    }

    /// Bounds of two rectangles, also of the bounds of points and of horizontal or vertical lines
    static QRectF uniteRectangles(const QRectF& first, const QRectF& second)
    {
        return QRectF(QPointF(std::min(first.left(), second.left()), std::min(first.top(), second.top())),
                      QPointF(std::max(first.right(), second.right()), std::max(first.bottom(), second.bottom())));
    }

    static QRectF uniteRectangles(const std::vector<QRectF>& rectangles)
    {
        QRectF bounds;
        for (size_t i = 0; i < rectangles.size(); ++i)
        {
            bounds = i == 0 ? rectangles[i] : uniteRectangles(bounds, rectangles[i]);
        }
        return bounds;
    }

    /// Do the rectangles touch or overlap?
    static bool isTouching(const QRectF& first, const QRectF& second)
    {
        return first.left() <= second.right() && second.left() <= first.right() && first.top() <= second.bottom() && second.top() <= first.bottom();
    }

    /// Paper of a layout, whose limits do not cover the sheet (the page setup was never set to the sheet):
    /// the limits are enlarged over the objects and viewports reaching out of them by more than 2 % of
    /// the size of the limits, and then over the objects touching the enlarged paper. Objects, which do not
    /// touch the paper (notes and viewports kept next to the sheet), do not enlarge it.
    static QRectF getLayoutPaper(const QRectF& limits, const std::vector<QRectF>& rectangles)
    {
        const PDFReal tolerance = 0.02 * std::max(limits.width(), limits.height());
        QRectF paper = limits;
        std::vector<char> used(rectangles.size(), 0);
        bool changed = true;
        while (changed)
        {
            changed = false;
            const QRectF tolerated = paper.adjusted(-tolerance, -tolerance, tolerance, tolerance);
            for (size_t i = 0; i < rectangles.size(); ++i)
            {
                const QRectF& rectangle = rectangles[i];
                if (used[i] || !isTouching(rectangle, paper))
                {
                    continue;
                }
                used[i] = 1;
                if (rectangle.left() < tolerated.left() || rectangle.right() > tolerated.right() || rectangle.top() < tolerated.top() || rectangle.bottom() > tolerated.bottom())
                {
                    paper = uniteRectangles(paper, rectangle);
                    changed = true;
                }
            }
        }
        return paper;
    }

    /// Bounds of the drawing without the objects left far away from it (a block or a line at the origin of
    /// a drawing in state plane coordinates), which would decide the scale of the page. A group of objects
    /// is left out only when all of this holds:
    ///  - an empty band over the whole drawing (in x or in y) separates it from all other objects,
    ///  - the band is at least 20 times wider than the larger side of the bounds of the other objects
    ///    (with the group the drawing would take less than 1 / 20 of the page),
    ///  - the objects left out are at most 2 % of the objects (at least one), and fewer than the others.
    /// The objects left out are still drawn, they are outside of the page.
    /// \param rectangles Bounds of the objects
    /// \param[out] leftOutCount Number of the objects left out
    static QRectF getRobustBounds(const std::vector<QRectF>& rectangles, int& leftOutCount)
    {
        constexpr PDFReal GAP_FACTOR = 20.0;
        leftOutCount = 0;
        std::vector<QRectF> kept = rectangles;
        const size_t limit = std::max<size_t>(1, rectangles.size() / 50);

        bool changed = true;
        while (changed && size_t(leftOutCount) < limit && kept.size() > 2)
        {
            changed = false;
            const size_t count = kept.size();
            const size_t remaining = limit - size_t(leftOutCount);

            PDFReal bestGap = 0.0;
            std::vector<QRectF> bestKept;
            for (const bool horizontal : { true, false })
            {
                std::vector<QRectF> sorted = kept;
                auto low = [horizontal](const QRectF& rectangle) { return horizontal ? rectangle.left() : rectangle.top(); };
                auto high = [horizontal](const QRectF& rectangle) { return horizontal ? rectangle.right() : rectangle.bottom(); };
                std::sort(sorted.begin(), sorted.end(), [&low](const QRectF& left, const QRectF& right) { return low(left) < low(right); });

                // Bounds of the first i and of the last count - i objects
                std::vector<QRectF> prefix(count + 1);
                std::vector<QRectF> suffix(count + 1);
                for (size_t i = 0; i < count; ++i)
                {
                    prefix[i + 1] = i == 0 ? sorted[i] : uniteRectangles(prefix[i], sorted[i]);
                    suffix[count - 1 - i] = i == 0 ? sorted[count - 1 - i] : uniteRectangles(suffix[count - i], sorted[count - 1 - i]);
                }

                for (size_t i = 1; i < count; ++i)
                {
                    const size_t strayCount = std::min(i, count - i);
                    if (strayCount > remaining || 2 * strayCount >= count)
                    {
                        continue;
                    }
                    const PDFReal gap = low(sorted[i]) - high(prefix[i]);
                    const QRectF& keptBounds = i < count - i ? suffix[i] : prefix[i];
                    const PDFReal keptSize = std::max(keptBounds.width(), keptBounds.height());
                    if (keptSize > 0.0 && gap >= GAP_FACTOR * keptSize && gap > bestGap)
                    {
                        bestGap = gap;
                        bestKept = i < count - i ? std::vector<QRectF>(sorted.cbegin() + i, sorted.cend()) : std::vector<QRectF>(sorted.cbegin(), sorted.cbegin() + i);
                    }
                }
            }

            if (bestGap > 0.0)
            {
                leftOutCount += int(count - bestKept.size());
                kept = std::move(bestKept);
                changed = true;
            }
        }

        return uniteRectangles(kept);
    }

    static PDFObject createMeasure(PDFReal ratio, bool metric)
    {
        PDFObjectFactory factory;
        auto numberFormat = [&factory](const QString& unit, PDFReal conversion)
        {
            factory.beginDictionary();
            factory.beginDictionaryItem("Type");
            factory << WrapName("NumberFormat");
            factory.endDictionaryItem();
            factory.beginDictionaryItem("U");
            factory << unit;
            factory.endDictionaryItem();
            factory.beginDictionaryItem("C");
            factory << conversion;
            factory.endDictionaryItem();
            factory.beginDictionaryItem("D");
            factory << PDFInteger(100);
            factory.endDictionaryItem();
            factory.endDictionary();
        };

        const QString lengthUnit = metric ? QStringLiteral("m") : QStringLiteral("ft");
        const QString areaUnit = metric ? QStringLiteral("sq m") : QStringLiteral("sq ft");
        const PDFReal conversion = metric ? ratio * 25.4 / 72.0 / 1000.0 : ratio / 72.0 / 12.0;

        factory.beginDictionary();
        factory.beginDictionaryItem("Type");
        factory << WrapName("Measure");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Subtype");
        factory << WrapName("RL");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("R");
        factory << PDFCadImport::getScaleText(ratio, metric);
        factory.endDictionaryItem();
        factory.beginDictionaryItem("X");
        factory.beginArray();
        numberFormat(lengthUnit, conversion);
        factory.endArray();
        factory.endDictionaryItem();
        factory.beginDictionaryItem("D");
        factory.beginArray();
        numberFormat(lengthUnit, 1.0);
        factory.endArray();
        factory.endDictionaryItem();
        factory.beginDictionaryItem("A");
        factory.beginArray();
        numberFormat(areaUnit, 1.0);
        factory.endArray();
        factory.endDictionaryItem();
        factory.endDictionary();
        return factory.takeObject();
    }

    static PDFObject createViewport(const QRectF& rect, const QString& name, PDFReal ratio, bool metric)
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Type");
        factory << WrapName("Viewport");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("BBox");
        factory << rect;
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Name");
        factory << name;
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Measure");
        factory << createMeasure(ratio, metric);
        factory.endDictionaryItem();
        factory.endDictionary();
        return factory.takeObject();
    }

    static PDFReal getDrawingUnitInches(const PDFCadDrawing& drawing, PDFCadUnit unit)
    {
        if (unit != PDFCadUnit::Automatic)
        {
            return PDFCadImport::getUnitInches(unit);
        }

        switch (drawing.insUnits)
        {
            case 1: return 1.0;
            case 2: return 12.0;
            case 3: return 63360.0;
            case 4: return 1.0 / 25.4;
            case 5: return 1.0 / 2.54;
            case 6: return 1000.0 / 25.4;
            case 7: return 1000000.0 / 25.4;
            case 8: return 1e-6;
            case 9: return 0.001;
            case 10: return 36.0;
            case 14: return 100.0 / 25.4;
            case 21: return 1200.0 / 3937.0 * 12.0 * 3.2808333333;
            default:
                break;
        }

        // Unitless drawing: millimeters in metric drawings, inches in architectural
        // and engineering drawings (feet and inches), feet in decimal drawings (civil)
        if (drawing.measurement == 1)
        {
            return 1.0 / 25.4;
        }
        return drawing.linearUnits == 3 || drawing.linearUnits == 4 ? 1.0 : 12.0;
    }
};

PDFReal PDFCadImport::getUnitInches(PDFCadUnit unit)
{
    switch (unit)
    {
        case PDFCadUnit::Feet: return 12.0;
        case PDFCadUnit::Millimeters: return 1.0 / 25.4;
        case PDFCadUnit::Centimeters: return 1.0 / 2.54;
        case PDFCadUnit::Meters: return 1000.0 / 25.4;
        case PDFCadUnit::Inches:
        case PDFCadUnit::Automatic:
            break;
    }
    return 1.0;
}

QColor PDFCadImport::getIndexColor(int index)
{
    switch (index)
    {
        case 1: return QColor(255, 0, 0);
        case 2: return QColor(255, 255, 0);
        case 3: return QColor(0, 255, 0);
        case 4: return QColor(0, 255, 255);
        case 5: return QColor(0, 0, 255);
        case 6: return QColor(255, 0, 255);
        case 7: return QColor(0, 0, 0);     // White on the screen, black on the paper
        case 8: return QColor(128, 128, 128);
        case 9: return QColor(192, 192, 192);
        default:
            break;
    }

    if (index >= 250 && index <= 255)
    {
        static const int grays[] = { 51, 91, 132, 173, 214, 255 };
        const int gray = grays[index - 250];
        return QColor(gray, gray, gray);
    }

    if (index >= 10 && index <= 249)
    {
        static const PDFReal values[] = { 1.0, 0.65, 0.5, 0.3, 0.15 };
        const int hue = ((index / 10) - 1) * 15;
        const PDFReal value = values[(index % 10) / 2];
        const PDFReal saturation = (index % 2) ? 0.5 : 1.0;
        return QColor::fromHsvF(hue / 360.0, saturation, value);
    }

    return QColor(0, 0, 0);
}

std::optional<PDFReal> PDFCadImport::parseScale(const QString& text)
{
    QString scale = text.simplified();
    if (scale.isEmpty())
    {
        return std::nullopt;
    }

    // Ratio 1:100
    static const QRegularExpression ratioExpression(QStringLiteral("^(\\d+(?:[.,]\\d+)?)\\s*:\\s*(\\d+(?:[.,]\\d+)?)$"));
    QRegularExpressionMatch match = ratioExpression.match(scale);
    if (match.hasMatch())
    {
        const PDFReal paper = match.captured(1).replace(QChar(','), QChar('.')).toDouble();
        const PDFReal real = match.captured(2).replace(QChar(','), QChar('.')).toDouble();
        if (paper > 0.0 && real > 0.0)
        {
            return real / paper;
        }
        return std::nullopt;
    }

    const qsizetype equals = scale.indexOf(QChar('='));
    if (equals < 0)
    {
        return std::nullopt;
    }

    using LengthKind = PDFCadImportHelper::LengthKind;
    const std::optional<PDFCadImportHelper::Length> paper = PDFCadImportHelper::parseLength(scale.left(equals));
    const std::optional<PDFCadImportHelper::Length> real = PDFCadImportHelper::parseLength(scale.mid(equals + 1));
    if (!paper || !real)
    {
        return std::nullopt;
    }

    // A plain number is inches on the paper and feet of the drawing (1" = 20, 1 = 20', 1 = 20),
    // it is not combined with a metric length
    if ((paper->kind == LengthKind::Plain && real->kind == LengthKind::Metric) || (paper->kind == LengthKind::Metric && real->kind == LengthKind::Plain))
    {
        return std::nullopt;
    }
    const PDFReal paperInches = paper->value;
    const PDFReal realInches = real->kind == LengthKind::Plain ? real->value * 12.0 : real->value;
    if (paperInches <= 0.0 || realInches <= 0.0)
    {
        return std::nullopt;
    }
    return realInches / paperInches;
}

QString PDFCadImport::getScaleText(PDFReal ratio, bool metric)
{
    if (metric)
    {
        return QString("1:%1").arg(QString::number(ratio, 'g', 6));
    }

    // Architectural scales (inch fraction = 1'-0") for ratios of 12 / fraction
    static const std::pair<PDFReal, const char*> architectural[] = {
        { 12.0, "1\" = 1'-0\"" }, { 16.0, "3/4\" = 1'-0\"" }, { 24.0, "1/2\" = 1'-0\"" }, { 32.0, "3/8\" = 1'-0\"" },
        { 48.0, "1/4\" = 1'-0\"" }, { 64.0, "3/16\" = 1'-0\"" }, { 96.0, "1/8\" = 1'-0\"" }, { 128.0, "3/32\" = 1'-0\"" },
        { 192.0, "1/16\" = 1'-0\"" }, { 384.0, "1/32\" = 1'-0\"" }, { 8.0, "1 1/2\" = 1'-0\"" }, { 4.0, "3\" = 1'-0\"" } };
    for (const auto& [value, text] : architectural)
    {
        if (std::abs(ratio - value) < 1e-6 && std::fmod(ratio, 120.0) != 0.0)
        {
            return QString::fromLatin1(text);
        }
    }

    return QString("1\" = %1'").arg(QString::number(ratio / 12.0, 'g', 6));
}

PDFReal PDFCadImport::chooseScale(QSizeF drawingSize, QSizeF paperSize, bool metric)
{
    std::vector<PDFReal> ratios;
    if (metric)
    {
        const PDFReal bases[] = { 1.0, 2.0, 2.5, 5.0 };
        for (PDFReal power = 1.0; power <= 1e6; power *= 10.0)
        {
            for (PDFReal base : bases)
            {
                ratios.push_back(base * power);
            }
        }
    }
    else
    {
        ratios = { 1.0, 2.0, 4.0, 8.0, 12.0, 16.0, 24.0, 32.0, 48.0, 64.0, 96.0, 120.0, 128.0, 192.0, 240.0, 360.0, 384.0, 480.0, 600.0, 720.0,
                   1200.0, 1800.0, 2400.0, 3600.0, 4800.0, 6000.0, 12000.0, 24000.0, 60000.0, 120000.0, 240000.0, 600000.0, 1200000.0 };
    }

    for (PDFReal ratio : ratios)
    {
        if (drawingSize.width() / ratio <= paperSize.width() && drawingSize.height() / ratio <= paperSize.height())
        {
            return ratio;
        }
    }

    // Larger than every usual scale
    return std::max(drawingSize.width() / std::max(paperSize.width(), 1.0), drawingSize.height() / std::max(paperSize.height(), 1.0));
}

QString PDFCadImport::findDwgConverter()
{
    const QString overridden = QProcessEnvironment::systemEnvironment().value(QStringLiteral("PDF4QT_ODA_CONVERTER"));
    if (!overridden.isEmpty())
    {
        return QFileInfo::exists(overridden) ? overridden : QString();
    }

    const QString found = QStandardPaths::findExecutable(QStringLiteral("ODAFileConverter"));
    if (!found.isEmpty())
    {
        return found;
    }

#ifdef Q_OS_WIN
    const QStringList roots = { QStringLiteral("C:/Program Files/ODA"), QStringLiteral("C:/Program Files (x86)/ODA") };
    const QString executable = QStringLiteral("ODAFileConverter.exe");
#else
    const QStringList roots = { QStringLiteral("/opt"), QStringLiteral("/usr/local/opt"), QStringLiteral("/Applications") };
    const QString executable = QStringLiteral("ODAFileConverter");
#endif

    for (const QString& root : roots)
    {
        QDir directory(root);
        QStringList entries = directory.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed);
        for (const QString& entry : entries)
        {
            if (!entry.contains(QStringLiteral("ODA"), Qt::CaseInsensitive) && root.endsWith(QStringLiteral("ODA")) == false)
            {
                continue;
            }
            const QString path = directory.filePath(entry + QChar('/') + executable);
            if (QFileInfo::exists(path))
            {
                return path;
            }
        }
    }

    return QString();
}

QString PDFCadImport::getDwgConverterDescription()
{
    const QString converter = findDwgConverter();
    if (!converter.isEmpty())
    {
        return tr("DWG drawings are converted by the ODA File Converter (%1).").arg(QDir::toNativeSeparators(converter));
    }
    return tr("DWG drawings need the free ODA File Converter (www.opendesign.com/guestfiles/oda_file_converter). DXF drawings are opened without it.");
}

PDFOperationResult PDFCadImport::importDxf(const QByteArray& data,
                                           const QString& title,
                                           const PDFCadImportSettings& settings,
                                           PDFDocument* document,
                                           QStringList* warnings,
                                           const PDFOperationControl* operationControl)
{
    PDFCadDrawing drawing;
    PDFOperationResult readResult = PDFCadImportReader::read(data, drawing);
    if (!readResult)
    {
        return readResult;
    }

    const bool metric = settings.unit == PDFCadUnit::Automatic ? drawing.isMetric()
                                                               : (settings.unit != PDFCadUnit::Inches && settings.unit != PDFCadUnit::Feet);
    const PDFReal unitInches = PDFCadImportHelper::getDrawingUnitInches(drawing, settings.unit);
    constexpr PDFReal MAXIMAL_PAGE_SIZE = 199.0 * 72.0;

    struct Page
    {
        QString name;
        QRectF mediaBox;
        QByteArray content;
        std::vector<PDFObject> viewports;
    };
    std::vector<Page> pages;

    PDFCadImportRenderer renderer(drawing);
    renderer.setOperationControl(operationControl);

    // Layouts with a content
    if (settings.layouts)
    {
        std::vector<PDFCadLayout> layouts = drawing.layouts;
        std::stable_sort(layouts.begin(), layouts.end(), [](const PDFCadLayout& left, const PDFCadLayout& right) { return left.tabOrder < right.tabOrder; });
        for (const PDFCadLayout& layout : layouts)
        {
            const QByteArray blockName = drawing.blockRecords.count(layout.blockRecord) ? drawing.blockRecords.at(layout.blockRecord) : QByteArray();
            if (blockName.isEmpty() || blockName == "*MODEL_SPACE" || layout.name.compare(QLatin1String("Model"), Qt::CaseInsensitive) == 0)
            {
                continue;
            }

            std::vector<PDFCadEntity> entities;
            auto blockIt = drawing.blocks.find(blockName);
            if (blockIt != drawing.blocks.cend())
            {
                entities = blockIt->second.entities;
            }
            if (blockName == "*PAPER_SPACE")
            {
                entities.insert(entities.end(), drawing.paperEntities.cbegin(), drawing.paperEntities.cend());
            }

            std::vector<const PDFCadEntity*> viewports;
            bool hasContent = false;
            for (const PDFCadEntity& entity : entities)
            {
                if (entity.type == "VIEWPORT")
                {
                    if (entity.getInt(69, 2) != 1 && entity.getInt(68, 1) != 0 && entity.getReal(41) > 0.0 && entity.getReal(45) > 0.0)
                    {
                        viewports.push_back(&entity);
                        hasContent = true;
                    }
                }
                else
                {
                    hasContent = true;
                }
            }
            if (!hasContent)
            {
                continue;
            }

            const bool paperMillimeters = layout.paperUnits == 1 || (layout.paperUnits < 0 && metric);
            const PDFReal paperUnitPoints = paperMillimeters ? 72.0 / 25.4 : 72.0;
            const PDFReal paperUnitInches = paperMillimeters ? 1.0 / 25.4 : 1.0;

            // Bounds of the objects of the paper and of the viewports
            std::vector<QRectF> paperRectangles = renderer.measureEntities(entities, PDFCadImportRenderer::Context());
            for (const PDFCadEntity* viewport : viewports)
            {
                const QPointF center = viewport->getPoint(10);
                const QSizeF size(viewport->getReal(40), viewport->getReal(41));
                paperRectangles.emplace_back(center.x() - size.width() / 2.0, center.y() - size.height() / 2.0, size.width(), size.height());
            }

            QRectF paperRect = layout.limits;
            if (!paperRect.isValid() || paperRect.width() * paperUnitPoints < 72.0 || paperRect.height() * paperUnitPoints < 72.0)
            {
                // No limits: the paper is the bounds of the objects and of all viewports
                paperRect = PDFCadImportHelper::uniteRectangles(paperRectangles);
                if (!paperRect.isValid())
                {
                    continue;
                }
            }
            else
            {
                // Limits smaller than the sheet (the page setup was not set to the sheet)
                const QRectF paper = PDFCadImportHelper::getLayoutPaper(paperRect, paperRectangles);
                if (paper != paperRect)
                {
                    paperRect = paper;
                    if (warnings)
                    {
                        *warnings << tr("The drawing of the layout '%1' is larger than the paper of the layout, the page was enlarged to the drawing.").arg(layout.name);
                    }
                }
            }

            Page page;
            page.name = layout.name;
            page.mediaBox = QRectF(0.0, 0.0, std::min(paperRect.width() * paperUnitPoints, MAXIMAL_PAGE_SIZE), std::min(paperRect.height() * paperUnitPoints, MAXIMAL_PAGE_SIZE));
            const QTransform paperToPage = QTransform::fromTranslate(-paperRect.left(), -paperRect.top()) * QTransform::fromScale(paperUnitPoints, paperUnitPoints);

            int viewportIndex = 0;
            for (const PDFCadEntity* viewport : viewports)
            {
                const QPointF center = viewport->getPoint(10);
                const QSizeF size(viewport->getReal(40), viewport->getReal(41));
                const QPointF viewCenter = viewport->getPoint(12);
                const QPointF target = viewport->getPoint(17);
                const PDFReal viewHeight = viewport->getReal(45);
                const PDFReal twist = qDegreesToRadians(viewport->getReal(51));
                const PDFReal scale = size.height() / viewHeight;

                PDFCadImportRenderer::Context context;
                context.transform = QTransform::fromTranslate(-target.x(), -target.y()) *
                                    QTransform().rotateRadians(twist) *
                                    QTransform::fromTranslate(-viewCenter.x(), -viewCenter.y()) *
                                    QTransform::fromScale(scale, scale) *
                                    QTransform::fromTranslate(center.x(), center.y()) *
                                    paperToPage;
                const QRectF clipRect = paperToPage.mapRect(QRectF(center.x() - size.width() / 2.0, center.y() - size.height() / 2.0, size.width(), size.height()));

                // Layers frozen in this viewport only (soft and hard pointers)
                std::set<QString> frozenLayers;
                for (const PDFCadCode& code : viewport->codes)
                {
                    if (code.code == 331 || code.code == 341)
                    {
                        auto layerIt = drawing.layerHandles.find(code.value.trimmed().toUpper());
                        if (layerIt != drawing.layerHandles.cend())
                        {
                            frozenLayers.insert(layerIt->second);
                        }
                    }
                }

                renderer.setViewportFrozenLayers(std::move(frozenLayers));
                renderer.beginClip(clipRect);
                renderer.drawEntities(drawing.modelEntities, context);
                renderer.endClip();
                renderer.setViewportFrozenLayers({ });

                const PDFReal ratio = (1.0 / scale) * unitInches / paperUnitInches;
                page.viewports.push_back(PDFCadImportHelper::createViewport(clipRect, tr("Viewport %1").arg(++viewportIndex), ratio, metric));
            }

            PDFCadImportRenderer::Context context;
            context.transform = paperToPage;
            renderer.drawEntities(entities, context);
            page.content = renderer.finish();
            pages.push_back(std::move(page));

            if (renderer.isCancelled())
            {
                return tr("The import of the drawing was cancelled.");
            }
        }
    }

    // Model space
    if (pages.empty())
    {
        PDFCadImportRenderer::Context context;
        const std::vector<QRectF> modelRectangles = renderer.measureEntities(drawing.modelEntities, context);
        if (renderer.isCancelled())
        {
            return tr("The import of the drawing was cancelled.");
        }

        // Bounds of the drawing, objects left far away from it do not decide the scale
        int leftOutCount = 0;
        const QRectF bounds = PDFCadImportHelper::getRobustBounds(modelRectangles, leftOutCount);
        if (leftOutCount > 0 && warnings)
        {
            *warnings << tr("The page leaves out %n object(s) far away from the drawing, with them the drawing would be too small to read.", nullptr, leftOutCount);
        }
        if (!bounds.isValid() && !(bounds.width() > 0.0 || bounds.height() > 0.0))
        {
            return QStringList(QStringList(tr("The drawing has no visible objects.")) + renderer.getWarnings()).join(QChar(' '));
        }

        const QSizeF drawingInches(std::max(bounds.width(), 1e-6) * unitInches, std::max(bounds.height(), 1e-6) * unitInches);
        const PDFReal marginInches = settings.margin / 72.0;
        QSizeF paperInches = settings.paperSize.isValid() ? settings.paperSize / 72.0 : QSizeF(36.0, 24.0);
        if ((paperInches.width() > paperInches.height()) != (drawingInches.width() > drawingInches.height()))
        {
            paperInches.transpose();
        }
        const QSizeF availableInches(std::max(paperInches.width() - 2.0 * marginInches, 1.0), std::max(paperInches.height() - 2.0 * marginInches, 1.0));

        std::optional<PDFReal> ratio = parseScale(settings.scale);
        const bool isScaleOfUser = ratio.has_value();
        if (!ratio)
        {
            ratio = chooseScale(drawingInches, availableInches, metric);
            if (warnings && !settings.scale.trimmed().isEmpty())
            {
                *warnings << tr("The scale '%1' was not understood, the drawing was drawn at the automatic scale %2.").arg(settings.scale.trimmed(), getScaleText(*ratio, metric));
            }
        }

        QSizeF pageInches = settings.paperSize.isValid() ? paperInches : QSizeF(drawingInches.width() / *ratio + 2.0 * marginInches, drawingInches.height() / *ratio + 2.0 * marginInches);
        if (pageInches.width() * 72.0 > MAXIMAL_PAGE_SIZE || pageInches.height() * 72.0 > MAXIMAL_PAGE_SIZE)
        {
            // Too large for a PDF page: the scale is reduced to fit 199 inches
            ratio = chooseScale(drawingInches, QSizeF(MAXIMAL_PAGE_SIZE / 72.0 - 2.0 * marginInches, MAXIMAL_PAGE_SIZE / 72.0 - 2.0 * marginInches), metric);
            pageInches = QSizeF(std::min(drawingInches.width() / *ratio + 2.0 * marginInches, MAXIMAL_PAGE_SIZE / 72.0),
                                std::min(drawingInches.height() / *ratio + 2.0 * marginInches, MAXIMAL_PAGE_SIZE / 72.0));
            if (warnings)
            {
                *warnings << tr("The drawing is too large for the scale %1, it was drawn at %2.").arg(settings.scale, getScaleText(*ratio, metric));
            }
        }
        else if (isScaleOfUser && settings.paperSize.isValid() && warnings)
        {
            // The paper is kept, the edges of a drawing larger than the paper are cut
            const QSizeF scaledInches(drawingInches.width() / *ratio, drawingInches.height() / *ratio);
            if (scaledInches.width() > pageInches.width() + 0.01 || scaledInches.height() > pageInches.height() + 0.01)
            {
                const PDFReal unitFactor = metric ? 25.4 : 1.0;
                *warnings << tr("The drawing at the scale %1 is %2 x %3 %4, larger than the paper, so its edges are not on the page. Choose a larger paper, the size of the drawing or a smaller scale.")
                                 .arg(getScaleText(*ratio, metric), QString::number(scaledInches.width() * unitFactor, 'f', 1), QString::number(scaledInches.height() * unitFactor, 'f', 1),
                                      metric ? tr("mm") : tr("in"));
            }
        }

        Page page;
        page.name = tr("Model");
        page.mediaBox = QRectF(0.0, 0.0, pageInches.width() * 72.0, pageInches.height() * 72.0);
        const PDFReal factor = unitInches / *ratio * 72.0;
        context.transform = QTransform::fromTranslate(-bounds.center().x(), -bounds.center().y()) *
                            QTransform::fromScale(factor, factor) *
                            QTransform::fromTranslate(page.mediaBox.center().x(), page.mediaBox.center().y());
        renderer.drawEntities(drawing.modelEntities, context);
        page.content = renderer.finish();
        page.viewports.push_back(PDFCadImportHelper::createViewport(page.mediaBox, tr("Model"), *ratio, metric));
        pages.push_back(std::move(page));

        if (renderer.isCancelled())
        {
            return tr("The import of the drawing was cancelled.");
        }
    }

    // Document
    PDFDocumentBuilder builder;

    PDFObjectFactory fontFactory;
    fontFactory.beginDictionary();
    fontFactory.beginDictionaryItem("Type");
    fontFactory << WrapName("Font");
    fontFactory.endDictionaryItem();
    fontFactory.beginDictionaryItem("Subtype");
    fontFactory << WrapName("Type1");
    fontFactory.endDictionaryItem();
    fontFactory.beginDictionaryItem("BaseFont");
    fontFactory << WrapName("Helvetica");
    fontFactory.endDictionaryItem();
    fontFactory.beginDictionaryItem("Encoding");
    fontFactory << WrapName("WinAnsiEncoding");
    fontFactory.endDictionaryItem();
    fontFactory.endDictionary();
    const PDFObjectReference font = builder.addObject(fontFactory.takeObject());

    // Layers
    std::vector<PDFObjectReference> layerReferences;
    std::vector<PDFObjectReference> hiddenLayers;
    PDFDictionaryBuilder properties;
    for (size_t i = 0; i < renderer.getLayerNames().size(); ++i)
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Type");
        factory << WrapName("OCG");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Name");
        factory << renderer.getLayerNames()[i];
        factory.endDictionaryItem();
        factory.endDictionary();
        const PDFObjectReference reference = builder.addObject(factory.takeObject());
        layerReferences.push_back(reference);
        properties.setEntry(PDFInplaceOrMemoryString(QByteArray("L") + QByteArray::number(qint64(i))), PDFObject::createReference(reference));

        auto layerIt = drawing.layers.find(renderer.getLayerNames()[i].toUpper());
        if (layerIt != drawing.layers.cend() && !layerIt->second.visible)
        {
            hiddenLayers.push_back(reference);
        }
    }

    PDFDictionaryBuilder fonts;
    fonts.setEntry(PDFInplaceOrMemoryString("F1"), PDFObject::createReference(font));
    PDFDictionaryBuilder resources;
    resources.setEntry(PDFInplaceOrMemoryString("Font"), PDFObject::createDictionary(std::move(fonts)));
    resources.setEntry(PDFInplaceOrMemoryString("Properties"), PDFObject::createDictionary(std::move(properties)));
    const PDFObjectReference resourcesReference = builder.addObject(PDFObject::createDictionary(std::move(resources)));

    for (Page& page : pages)
    {
        const PDFObjectReference pageReference = builder.appendPage(page.mediaBox);
        const QByteArray content = "1 J 1 j\n" + page.content;

        PDFDictionaryBuilder streamDictionary;
        streamDictionary.setEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createName("FlateDecode"));
        const PDFObjectReference contentStream = builder.addObject(PDFObject::createStream(PDFStream(std::move(streamDictionary), PDFFlateDecodeFilter::compress(content))));

        PDFDictionaryBuilder pageDictionary;
        pageDictionary.setEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createReference(contentStream));
        pageDictionary.setEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createReference(resourcesReference));
        if (!page.viewports.empty())
        {
            PDFArrayBuilder viewports;
            for (const PDFObject& viewport : page.viewports)
            {
                viewports.appendItem(viewport);
            }
            pageDictionary.setEntry(PDFInplaceOrMemoryString("VP"), PDFObject::createArray(std::move(viewports)));
        }
        builder.mergeTo(pageReference, PDFObject::createDictionary(std::move(pageDictionary)));
    }

    // Catalog: layers and the names of the sheets as page labels
    PDFObjectFactory catalogFactory;
    catalogFactory.beginDictionary();
    if (!layerReferences.empty())
    {
        catalogFactory.beginDictionaryItem("OCProperties");
        catalogFactory.beginDictionary();
        catalogFactory.beginDictionaryItem("OCGs");
        catalogFactory << layerReferences;
        catalogFactory.endDictionaryItem();
        catalogFactory.beginDictionaryItem("D");
        catalogFactory.beginDictionary();
        catalogFactory.beginDictionaryItem("Name");
        catalogFactory << tr("Layers of the drawing");
        catalogFactory.endDictionaryItem();
        catalogFactory.beginDictionaryItem("Order");
        catalogFactory << layerReferences;
        catalogFactory.endDictionaryItem();
        catalogFactory.beginDictionaryItem("OFF");
        catalogFactory << hiddenLayers;
        catalogFactory.endDictionaryItem();
        catalogFactory.endDictionary();
        catalogFactory.endDictionaryItem();
        catalogFactory.endDictionary();
        catalogFactory.endDictionaryItem();
    }
    catalogFactory.beginDictionaryItem("PageLabels");
    catalogFactory.beginDictionary();
    catalogFactory.beginDictionaryItem("Nums");
    catalogFactory.beginArray();
    for (size_t i = 0; i < pages.size(); ++i)
    {
        catalogFactory << PDFInteger(i);
        catalogFactory.beginDictionary();
        catalogFactory.beginDictionaryItem("P");
        catalogFactory << pages[i].name;
        catalogFactory.endDictionaryItem();
        catalogFactory.endDictionary();
    }
    catalogFactory.endArray();
    catalogFactory.endDictionaryItem();
    catalogFactory.endDictionary();
    catalogFactory.endDictionaryItem();
    catalogFactory.endDictionary();
    builder.mergeTo(builder.getCatalogReference(), catalogFactory.takeObject());

    builder.setDocumentTitle(title);
    *document = builder.build();

    if (warnings)
    {
        *warnings << renderer.getWarnings();
    }

    return true;
}

}   // namespace pdf
