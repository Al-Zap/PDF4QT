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

#ifndef PDFCADIMPORT_H
#define PDFCADIMPORT_H

#include "pdfglobal.h"
#include "pdfdocument.h"
#include "pdfoperationcontrol.h"
#include "pdfutils.h"

#include <QColor>
#include <QSizeF>
#include <QStringList>
#include <QCoreApplication>

#include <optional>

namespace pdf
{

/// Units of the coordinates of a CAD drawing
enum class PDFCadUnit
{
    Automatic,      ///< Units of the drawing ($INSUNITS), unitless drawings guessed
    Inches,
    Feet,
    Millimeters,
    Centimeters,
    Meters
};

/// Settings of the import of CAD drawings (DXF, DWG)
struct PDF4QTLIBCORESHARED_EXPORT PDFCadImportSettings
{
    /// Scale of the model space page: "1\" = 20'", "1/8\" = 1'-0\"", "1:100"
    /// or an empty text (automatic - the largest usual scale fitting the paper);
    /// a text, which is not a scale, is reported by a warning and the automatic scale is used
    QString scale;

    /// Paper of the model space page in points, an invalid size means a page of
    /// the size of the drawing at the scale (automatic scale fits 36 x 24 in)
    QSizeF paperSize = QSizeF(36.0 * 72.0, 24.0 * 72.0);

    /// Units of the drawing
    PDFCadUnit unit = PDFCadUnit::Automatic;

    /// Margin around the drawing of the model space page, in points
    PDFReal margin = 36.0;

    /// The layouts (paper space sheets with their viewports) are pages; the model
    /// space is a page only when there are no layouts with a content
    bool layouts = true;

    bool operator==(const PDFCadImportSettings&) const = default;
};

/// Import of CAD drawings. DXF files (ASCII, all versions) are read by an own reader
/// and written as a PDF document: each layout with a content is a page of the size of
/// its paper, the viewports of the layout show the clipped model space and are written
/// as viewports with the measure of their scale, so the takeoff measures in the units
/// of the drawing; without layouts the model space is a page at the chosen scale. The
/// layers of the drawing are optional content groups (layers turned off or frozen are
/// hidden). Lines, polylines with bulges and widths, circles, arcs, ellipses, splines,
/// solids, hatches (solid and patterns), points, texts, multiline texts, attributes,
/// leaders, dimensions and blocks (also arrays and nested blocks) are drawn with their
/// colors, line weights and line types; texts are drawn by the Helvetica font.
/// DWG files are converted into DXF by the free ODA File Converter, when it is installed.
class PDF4QTLIBCORESHARED_EXPORT PDFCadImport
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFCadImport)

public:
    PDFCadImport() = delete;

    /// Creates a document of the DXF data
    /// \param data Content of the DXF file
    /// \param title Title of the document (file name)
    /// \param settings Settings
    /// \param document Created document
    /// \param warnings Warnings (skipped kinds of entities, objects far away left out of the page,
    ///        a drawing cut by the paper, an enlarged layout, an invalid scale), can be nullptr
    /// \param operationControl Cancellation, can be nullptr
    static PDFOperationResult importDxf(const QByteArray& data,
                                        const QString& title,
                                        const PDFCadImportSettings& settings,
                                        PDFDocument* document,
                                        QStringList* warnings = nullptr,
                                        const PDFOperationControl* operationControl = nullptr);

    /// Returns the ratio of the real length to the length on the paper of the scale:
    /// "1\" = 20'" = 240, "1/8\" = 1'-0\"" = 96, "1:100" = 100, "1 cm = 5 m" = 500,
    /// "1 in = 20 ft" = 240; a number without a unit is inches on the paper and feet
    /// of the drawing ("1\" = 20", "1 = 20" = 240). Returns nothing for an empty or invalid text.
    static std::optional<PDFReal> parseScale(const QString& text);

    /// Returns the text of the scale ratio ("1\" = 20'", "1/4\" = 1'-0\"", "1:100")
    static QString getScaleText(PDFReal ratio, bool metric);

    /// Returns the smallest usual scale ratio (engineering and architectural scales,
    /// or metric scales), at which the drawing of the size fits the paper
    /// \param drawingSize Size of the drawing in inches
    /// \param paperSize Size of the paper available for the drawing in inches
    /// \param metric Metric scales
    static PDFReal chooseScale(QSizeF drawingSize, QSizeF paperSize, bool metric);

    /// Returns the color of the AutoCAD color index (1 - 255)
    static QColor getIndexColor(int index);

    /// Returns the path of the ODA File Converter (empty, if it is not installed),
    /// the environment variable PDF4QT_ODA_CONVERTER overrides the search
    static QString findDwgConverter();

    /// Translated description of the converter of the DWG files
    static QString getDwgConverterDescription();

    /// Units of the drawing in inches
    static PDFReal getUnitInches(PDFCadUnit unit);
};

}   // namespace pdf

#endif // PDFCADIMPORT_H
