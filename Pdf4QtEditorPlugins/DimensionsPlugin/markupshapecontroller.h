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

#ifndef MARKUPSHAPECONTROLLER_H
#define MARKUPSHAPECONTROLLER_H

#include "pdfdocument.h"
#include "pdfdocumentdrawinterface.h"
#include "pdfmarkupshapes.h"

#include <QDialog>
#include <QObject>
#include <QPointer>

#include <functional>
#include <map>

class QAction;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QMenu;
class QPushButton;

namespace pdf
{
class PDFDocumentModifier;
class PDFWidget;
}

namespace pdfplugin
{
class DrawingLineTool;

/// Dialog of Offset and Round Corners - a distance (radius) in the units
/// of the measurements, and for Offset the side of the copies.
class MarkupShapeDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    enum class Mode
    {
        Offset,
        RoundCorners
    };

    /// \param mode Offset or round corners
    /// \param distance Initial distance (radius)
    /// \param side Initial side of the offset
    /// \param hasOpenShapes Some of the markups are lines (side is left / right)
    /// \param hasClosedShapes Some of the markups are closed shapes (side is outside / inside)
    /// \param unitSymbol Unit of the distance ("ft")
    /// \param scaleText Description of the scale of the sheet
    /// \param parent Parent widget
    explicit MarkupShapeDialog(Mode mode,
                               pdf::PDFReal distance,
                               pdf::PDFMarkupShapes::OffsetSide side,
                               bool hasOpenShapes,
                               bool hasClosedShapes,
                               const QString& unitSymbol,
                               const QString& scaleText,
                               QWidget* parent);

    pdf::PDFReal getDistance() const;
    void setDistance(pdf::PDFReal distance);

    pdf::PDFMarkupShapes::OffsetSide getSide() const;
    void setSide(pdf::PDFMarkupShapes::OffsetSide side);

    QDoubleSpinBox* getDistanceSpinBox() const { return m_distanceSpinBox; }
    QComboBox* getSideComboBox() const { return m_sideComboBox; }

    /// Shows the summary of the result (count of the created copies, ...)
    void setSummary(const QString& text, bool isValid);

signals:
    void settingsChanged();

private:
    QDoubleSpinBox* m_distanceSpinBox;
    QComboBox* m_sideComboBox;
    QLabel* m_summaryLabel;
    QPushButton* m_okButton;
};

/// Shape editing of the selected markups: Offset (copies of lines, polylines
/// and areas at a distance at the scale of the sheet), Round Corners, Convert
/// To (polyline to area, line to length measurement, cloud to rectangle, ...)
/// and the tool Measure Drawing Line, which measures a line of the drawing
/// (a curb or a property line drawn by CAD) picked by a single click.
class MarkupShapeController : public QObject, public pdf::IDocumentDrawInterface
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// Real length (in the unit of the measurements) of one unit of the page at
    /// a place of a sheet, the unit and the description of the scale
    struct ScaleInfo
    {
        pdf::PDFReal realPerPageUnit = 0.0;
        QString unitSymbol;
        QString scaleText;
    };

    using ScaleFunction = std::function<ScaleInfo(pdf::PDFInteger pageIndex, const QPointF& point)>;

    /// Creates the measurement of a converted markup on a page
    using MeasurementFunction = std::function<pdf::PDFMarkupShapes::Measurement(pdf::PDFInteger pageIndex, pdf::PDFMarkupShapes::Target target, const std::vector<QPointF>& points)>;

    /// Measures the line of the drawing picked by the tool (creates the measurement)
    using LineMeasurementFunction = std::function<bool(pdf::PDFInteger pageIndex, const std::vector<QPointF>& points, bool isArea)>;

    /// Returns the text of the measured value of a line of the drawing (shown while hovering)
    using LineTextFunction = std::function<QString(pdf::PDFInteger pageIndex, const std::vector<QPointF>& points, bool isArea)>;

    explicit MarkupShapeController(pdf::PDFWidget* widget,
                                   ScaleFunction scaleFunction,
                                   MeasurementFunction measurementFunction,
                                   QStringList genericSubjects,
                                   QObject* parent);
    virtual ~MarkupShapeController() override;

    QAction* getOffsetAction() const { return m_offsetAction; }
    QAction* getRoundCornersAction() const { return m_roundCornersAction; }
    QAction* getConvertAction() const { return m_convertAction; }
    QAction* getDrawingLineAction() const { return m_drawingLineAction; }
    DrawingLineTool* getDrawingLineTool() const { return m_drawingLineTool; }

    void setDocument(const pdf::PDFModifiedDocument& document);
    void setLineFunctions(LineMeasurementFunction measurementFunction, LineTextFunction textFunction);

    /// Opens the Offset dialog for the selected markups
    void offsetSelection();

    /// Opens the Round Corners dialog for the selected markups
    void roundCornersSelection();

    /// Shows the menu of the conversions of the selected markups at the cursor
    void showConvertMenu();

    /// Adds the commands for the selected markups to the context menu
    void addContextMenuItems(QMenu* menu);

    /// Fills the menu by the conversions of the selected markups
    /// \returns true, if some conversion is available
    bool fillConvertMenu(QMenu* menu);

    /// Markups of the selection, whose shape can be edited
    std::vector<pdf::PDFObjectReference> getShapeSelection() const;

    /// Creates the offset copies of the markups, the distance is a real distance
    /// converted by the scale at each markup. One step of undo.
    /// \returns Count of the created copies
    size_t offsetMarkups(const std::vector<pdf::PDFObjectReference>& markups, pdf::PDFReal realDistance, pdf::PDFMarkupShapes::OffsetSide side);

    /// Rounds the corners of the markups by the real radius. One step of undo.
    /// \returns Count of the modified markups
    size_t roundCornersOfMarkups(const std::vector<pdf::PDFObjectReference>& markups, pdf::PDFReal realRadius);

    /// Converts the markups to the target (those, which support it). One step of undo.
    /// \returns Count of the converted markups
    size_t convertMarkups(const std::vector<pdf::PDFObjectReference>& markups, pdf::PDFMarkupShapes::Target target);

    /// Returns the targets available for at least one of the markups, in the order of the enumeration
    std::vector<pdf::PDFMarkupShapes::Target> getAvailableTargets(const std::vector<pdf::PDFObjectReference>& markups) const;

    virtual void drawPage(QPainter* painter,
                          pdf::PDFInteger pageIndex,
                          const pdf::PDFPrecompiledPage* compiledPage,
                          pdf::PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const pdf::PDFColorConvertor& convertor,
                          QList<pdf::PDFRenderError>& errors) const override;

    /// Returns the page index of the markup (-1, if it is not on a page)
    pdf::PDFInteger getPageIndex(pdf::PDFObjectReference markup) const;

private:
    void updateActions();
    void showStatusMessage(const QString& text);
    void setPreview(std::map<pdf::PDFInteger, std::vector<QPolygonF>> preview);

    /// Distance of the page converted from the real distance at the first point of the markup
    pdf::PDFReal getPageDistance(pdf::PDFObjectReference markup, pdf::PDFReal realDistance) const;

    /// Finishes the modification - emits the modified document and selects the markups
    bool finishModification(pdf::PDFDocumentModifier& modifier, const std::vector<pdf::PDFObjectReference>& selection);

    QPointer<pdf::PDFWidget> m_widget;
    ScaleFunction m_scaleFunction;
    MeasurementFunction m_measurementFunction;
    LineMeasurementFunction m_lineMeasurementFunction;
    QStringList m_genericSubjects;
    QAction* m_offsetAction;
    QAction* m_roundCornersAction;
    QAction* m_convertAction;
    QAction* m_drawingLineAction;
    DrawingLineTool* m_drawingLineTool;
    const pdf::PDFDocument* m_document = nullptr;

    /// Shapes previewed while a dialog is open, by pages
    std::map<pdf::PDFInteger, std::vector<QPolygonF>> m_preview;
};

}   // namespace pdfplugin

#endif // MARKUPSHAPECONTROLLER_H
