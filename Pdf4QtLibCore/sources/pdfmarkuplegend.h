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


#ifndef PDFMARKUPLEGEND_H
#define PDFMARKUPLEGEND_H

#include "pdfglobal.h"
#include "pdfobject.h"
#include "pdfpage.h"
#include "pdfmarkupslist.h"

#include <QColor>
#include <QSizeF>
#include <QJsonObject>
#include <QTransform>
#include <QStringList>

#include <vector>

namespace pdf
{
class PDFDocument;
class PDFDocumentBuilder;
class PDFDictionary;

/// Scope of a markup legend
enum class PDFMarkupLegendScope
{
    Sheet,      ///< Markups of the sheet, on which the legend is placed
    Document    ///< Markups of all sheets of the document
};

/// Settings of a markup legend. They are stored in the legend annotation,
/// so the legend is rewritten the same way after each change of the markups.
struct PDF4QTLIBCORESHARED_EXPORT PDFMarkupLegendSettings
{
    PDFMarkupLegendScope scope = PDFMarkupLegendScope::Sheet;
    bool takeoffOnly = true;    ///< Only counts, lengths and areas (other markups are left out)
    bool showKind = false;      ///< Column with the kind of the markups
    bool showCount = true;      ///< Column with the count of the markups
    bool showLength = true;     ///< Column with the summed lengths (left out, if no row has a length)
    bool showArea = true;       ///< Column with the summed areas (left out, if no row has an area)
    bool showTotal = true;      ///< Last row with the totals
    QStringList columnIds;      ///< Custom columns (PDFMarkupColumn::id) shown after the fixed columns
    QString title;              ///< Title of the legend, empty = automatic title

    bool operator==(const PDFMarkupLegendSettings&) const = default;

    QJsonObject toJson() const;
    static PDFMarkupLegendSettings fromJson(const QJsonObject& object);
};

/// Symbol of a row of the legend, it shows how the markups of the row look
/// on the sheet. Counts, stamps and notes are drawn by the appearance stream
/// of a markup of the row (scaled into the symbol cell), other markups
/// are drawn as a sample line or shape in their colors.
struct PDF4QTLIBCORESHARED_EXPORT PDFMarkupLegendSymbol
{
    enum class Shape
    {
        None,
        Appearance,     ///< Appearance stream of the markup
        Line,           ///< Horizontal line
        Dimension,      ///< Horizontal line with the end ticks (measured length)
        Rectangle,
        Ellipse,
        Highlight       ///< Filled rectangle without the border (text markup)
    };

    Shape shape = Shape::None;
    QColor strokeColor;         ///< Color of the border (blended with the white paper), invalid = no border
    QColor fillColor;           ///< Color of the interior (blended with the white paper), invalid = no interior
    PDFReal lineWidth = 1.0;
    std::vector<PDFReal> dashPattern;
    PDFObjectReference appearance;  ///< Form XObject of the appearance stream
    QRectF appearanceBox;           ///< Bounding box of the form mapped by its matrix

    bool isValid() const { return shape != Shape::None; }
};

/// Row of the markup legend
struct PDF4QTLIBCORESHARED_EXPORT PDFMarkupLegendRow
{
    QStringList cells;
    PDFMarkupLegendSymbol symbol;
    bool bold = false;          ///< Header and total rows
};

/// Table of the markup legend
struct PDF4QTLIBCORESHARED_EXPORT PDFMarkupLegendTable
{
    QString title;
    std::vector<PDFMarkupLegendRow> rows;

    /// Columns, whose cells are right aligned (counts, measured values, numbers)
    std::vector<bool> rightAligned;

    int getColumnCount() const;

    /// Returns the text of the table (rows on separate lines, cells separated by tabs)
    QString getText() const;
};

/// Markup legend: a table placed on the sheet, which lists the markups of the
/// sheet or of the whole document by their subject (label of the takeoff
/// summary) with a symbol of the markups, the count, the summed length and area
/// and the totals of the custom columns. The legend is a stamp annotation with
/// its own appearance stream (standard Helvetica fonts), so it is visible and
/// printed in every viewer and it can be moved like any markup. The settings
/// are stored in the annotation (entry PDF4QT_MarkupLegend) and the editor
/// rewrites the legends after each change of the markups, so the legend
/// always matches the markups. The legend is drawn upright on rotated sheets.
class PDF4QTLIBCORESHARED_EXPORT PDFMarkupLegend
{
public:
    PDFMarkupLegend() = delete;

    /// Key of the annotation dictionary, which holds the settings of the legend
    static constexpr const char* LEGEND_KEY = "PDF4QT_MarkupLegend";

    /// Key of the annotation dictionary, which holds the font size of the legend
    static constexpr const char* FONT_SIZE_KEY = "PDF4QT_LegendFontSize";

    /// Name of the stamp of the legends
    static constexpr const char* STAMP_NAME = "PDF4QT_MarkupLegend";

    /// Legend annotation found in the document
    struct LegendAnnotation
    {
        PDFInteger pageIndex = -1;
        PDFObjectReference annotation;
        QRectF rect;
        PDFReal fontSize = 0.0;
        PDFMarkupLegendSettings settings;
    };

    using LegendAnnotations = std::vector<LegendAnnotation>;

    /// Returns true, if the annotation dictionary is a markup legend
    static bool isLegend(const PDFDictionary* dictionary);

    /// Returns true, if the annotation dictionary is a table placed on the sheet
    /// (markup legend, count legend and other tables of the lighting tools),
    /// such annotations are not markups
    static bool isTable(const PDFDictionary* dictionary);

    /// Returns true, if the document has a markup legend
    static bool hasLegends(const PDFDocument* document);

    /// Scans all pages of the document and returns the legends
    static LegendAnnotations scan(const PDFDocument* document);

    /// Returns the legend annotation, or a legend with invalid annotation reference
    static LegendAnnotation findLegend(const PDFDocument* document, PDFObjectReference annotation);

    /// Creates the table of the legend
    /// \param document Document of the markups (symbols are taken from it)
    /// \param items Markups of the document (see PDFMarkupsList::collect)
    /// \param settings Settings of the legend
    /// \param pageIndex Page of the legend (markups of a sheet legend)
    /// \param sheetName Name of the sheet (title of a sheet legend)
    static PDFMarkupLegendTable createTable(const PDFDocument* document,
                                            const PDFMarkupsListItems& items,
                                            const PDFMarkupLegendSettings& settings,
                                            PDFInteger pageIndex,
                                            const QString& sheetName);

    /// Returns the symbol of the markup
    static PDFMarkupLegendSymbol getSymbol(const PDFDocument* document, PDFObjectReference annotation, PDFMarkupKind kind);

    /// Returns the font size of the legend for the sheet of the given size
    static PDFReal getDefaultFontSize(const QSizeF& pageSize);

    /// Returns the size of the table (upright, before the rotation of the page)
    static QSizeF getTableSize(const PDFMarkupLegendTable& table, PDFReal fontSize);

    /// Creates the content stream drawing the table into the box (0, 0, width, height)
    /// of the table size. Appearance streams of the symbols are XObjects /PDF4QT_S0,
    /// /PDF4QT_S1... in the order of the rows, which have them.
    static QByteArray createContentStream(const PDFMarkupLegendTable& table, PDFReal fontSize);

    /// Returns the matrix, which keeps the table upright on the page with the given rotation
    static QTransform getRotationMatrix(PageRotation rotation);

    /// Returns the rectangle of the annotation, whose upright top left corner is at the point
    static QRectF getAnnotationRect(const QPointF& topLeft, const QSizeF& size, PageRotation rotation);

    /// Returns the upright top left corner of the rectangle of the annotation
    static QPointF getTopLeft(const QRectF& rect, PageRotation rotation);

    /// Creates the legend on the page
    /// \param builder Builder of the document
    /// \param document Document (the same as the document of the builder)
    /// \param pageIndex Page of the legend
    /// \param topLeft Top left corner as displayed (page coordinate system)
    /// \param settings Settings of the legend
    /// \param fontSize Font size (zero = default font size of the page)
    static PDFObjectReference createLegend(PDFDocumentBuilder* builder,
                                           const PDFDocument* document,
                                           PDFInteger pageIndex,
                                           const QPointF& topLeft,
                                           const PDFMarkupLegendSettings& settings,
                                           PDFReal fontSize = 0.0);

    /// Changes the settings of the legend and rewrites it
    static bool setSettings(PDFDocumentBuilder* builder, const PDFDocument* document, PDFObjectReference annotation, const PDFMarkupLegendSettings& settings);

    /// Rewrites all legends of the document with the current markups. A legend
    /// showing the same table at the same place is not written again.
    /// \param builder Builder of the document
    /// \param document Document (the same as the document of the builder)
    /// \returns Count of the rewritten legends
    static int updateLegends(PDFDocumentBuilder* builder, const PDFDocument* document);

    /// Returns the translated automatic title of the legend
    static QString getAutomaticTitle(PDFMarkupLegendScope scope, const QString& sheetName);

private:
    static bool writeLegend(PDFDocumentBuilder* builder,
                            const PDFDocument* document,
                            const LegendAnnotation& legend,
                            const PDFMarkupsListItems& items,
                            const QStringList& sheetNames,
                            bool force,
                            const QPointF* topLeftOverride = nullptr);
};

}   // namespace pdf

#endif // PDFMARKUPLEGEND_H
