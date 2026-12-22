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

#ifndef JOISTGRIDCONTROLLER_H
#define JOISTGRIDCONTROLLER_H

#include "pdfdocument.h"
#include "pdfdocumentdrawinterface.h"
#include "pdfmarkuplayout.h"

#include <QDialog>
#include <QObject>
#include <QPointer>

#include <functional>
#include <map>
#include <set>

class QAction;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QMenu;
class QPushButton;

namespace pdf
{
class PDFDocumentBuilder;
class PDFDocumentModifier;
class PDFObjectStorage;
class PDFWidget;
}

namespace pdfplugin
{

/// Dialog of the Joists and Grid tools: spacings typed as lengths (16", 1'-4",
/// 0.4 m), direction of the members, members at the edges and the label
class JoistGridDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    /// \param type Joists or grid (can be changed in the dialog)
    /// \param unitSymbol Unit of the measurements ("ft", "m")
    /// \param scaleText Description of the scale of the sheet
    /// \param parent Parent widget
    explicit JoistGridDialog(pdf::PDFMarkupLayout::Type type, const QString& unitSymbol, const QString& scaleText, QWidget* parent);

    pdf::PDFMarkupLayout::Type getType() const;
    void setType(pdf::PDFMarkupLayout::Type type);

    /// Returns the spacing in the unit of the measurements (0, if the text is not a length)
    pdf::PDFReal getSpacing() const;

    /// Returns the cross spacing of a grid in the unit of the measurements (0, if the text is not a length)
    pdf::PDFReal getSpacing2() const;

    pdf::PDFMarkupLayout::Direction getDirection() const;
    pdf::PDFReal getAngle() const;
    bool isMembersAtEdges() const;
    QString getSubject() const;

    QComboBox* getTypeComboBox() const { return m_typeComboBox; }
    QLineEdit* getSpacingEdit() const { return m_spacingEdit; }
    QLineEdit* getSpacing2Edit() const { return m_spacing2Edit; }
    QComboBox* getDirectionComboBox() const { return m_directionComboBox; }
    QDoubleSpinBox* getAngleSpinBox() const { return m_angleSpinBox; }
    QCheckBox* getEdgesCheckBox() const { return m_edgesCheckBox; }
    QLineEdit* getSubjectEdit() const { return m_subjectEdit; }

    /// Shows the summary of the result (count of the members, length)
    void setSummary(const QString& text, bool isValid);

    /// Saves the settings of the dialog
    void saveSettings() const;

signals:
    void settingsChanged();

private:
    void loadSettings();
    void updateWidgets();

    QString m_unitSymbol;
    QComboBox* m_typeComboBox;
    QLineEdit* m_spacingEdit;
    QLabel* m_spacing2Label;
    QLineEdit* m_spacing2Edit;
    QComboBox* m_directionComboBox;
    QDoubleSpinBox* m_angleSpinBox;
    QCheckBox* m_edgesCheckBox;
    QLineEdit* m_subjectEdit;
    QLabel* m_summaryLabel;
    QPushButton* m_okButton;
};

/// Joists and Grid (PlanSwift's Joist and Grid tools): members laid across the
/// selected areas at a spacing at the scale of the sheet - joists, rafters, studs,
/// rebar, a ceiling grid with its tiles - created as one markup of each area,
/// counted and measured in the takeoff.
class JoistGridController : public QObject, public pdf::IDocumentDrawInterface
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    struct ScaleInfo
    {
        pdf::PDFReal realPerPageUnit = 0.0;
        QString unitSymbol;
        QString scaleText;
    };

    using ScaleFunction = std::function<ScaleInfo(pdf::PDFInteger pageIndex, const QPointF& point)>;

    explicit JoistGridController(pdf::PDFWidget* widget, ScaleFunction scaleFunction, QObject* parent);
    virtual ~JoistGridController() override;

    QAction* getJoistsAction() const { return m_joistsAction; }
    QAction* getGridAction() const { return m_gridAction; }

    void setDocument(const pdf::PDFModifiedDocument& document);

    /// Areas of the selection (closed shapes: polygons, rectangles, area measurements)
    std::vector<pdf::PDFObjectReference> getAreaSelection() const;

    /// Opens the dialog for the selected areas
    void layoutSelection(pdf::PDFMarkupLayout::Type type);

    /// Returns the outline and the cutouts of an area markup
    bool getArea(pdf::PDFObjectReference markup, QPolygonF& outline, std::vector<QPolygonF>& cutouts) const;

    /// Computes the layout of the area markup; the spacings are real spacings in the unit of the
    /// measurements, the angle of Direction::Angle is the angle on the screen (0 = horizontal
    /// as the sheet is displayed, also on rotated pages)
    pdf::PDFMarkupLayout::Result computeLayout(pdf::PDFObjectReference markup, const pdf::PDFMarkupLayout::Settings& realSettings) const;

    /// Creates the layouts of the areas (one undo step). The spacings of the settings
    /// are real spacings in the unit of the measurements.
    /// \returns Created markups
    std::vector<pdf::PDFObjectReference> createLayouts(const std::vector<pdf::PDFObjectReference>& markups,
                                                       const pdf::PDFMarkupLayout::Settings& realSettings,
                                                       const QString& subject);

    /// Returns the angle on the page (degrees, 0 to 180) of a line, which has the angle
    /// on the screen (counterclockwise, 0 = horizontal) on the displayed page
    pdf::PDFReal getPageAngle(pdf::PDFInteger pageIndex, pdf::PDFReal screenAngle) const;

    /// Returns the scale, at which the layout of the area markup is laid: the measure of
    /// the area itself, when it is a measurement, otherwise the scale of the sheet at the
    /// first point of the area (as the measurements do)
    ScaleInfo getScale(pdf::PDFObjectReference markup) const;

    /// Returns the layouts of the document laid at another scale than their sheet has now
    /// (the scale of the sheet was changed after the layout was laid)
    /// \param updatedAreas Area measurements, which are going to be updated to the scale of the
    ///        sheet - their layouts are stale too
    std::vector<pdf::PDFObjectReference> getStaleLayouts(const std::set<pdf::PDFObjectReference>& updatedAreas = { }) const;

    /// Lays the layouts again at the scale in effect: the members of a layout, whose area
    /// still exists, are computed again with its spacing (a layout changed by hand or without
    /// its area keeps its members and gets the lengths of the scale). The areas are read from
    /// the builder, so measurements updated in the same modification are used.
    /// \returns Count of the changed layouts
    int updateLayouts(pdf::PDFDocumentBuilder* builder, const std::vector<pdf::PDFObjectReference>& layouts) const;

    /// Updates the stale layouts in one modification of the document
    /// \returns Count of the changed layouts
    int updateStaleLayouts();

    /// Adds the commands for the selected areas to the context menu
    void addContextMenuItems(QMenu* menu);

    /// Returns the page index of the markup (-1, if it is not on a page)
    pdf::PDFInteger getPageIndex(pdf::PDFObjectReference markup) const;

    virtual void drawPage(QPainter* painter,
                          pdf::PDFInteger pageIndex,
                          const pdf::PDFPrecompiledPage* compiledPage,
                          pdf::PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const pdf::PDFColorConvertor& convertor,
                          QList<pdf::PDFRenderError>& errors) const override;

private:
    void updateActions();
    void showStatusMessage(const QString& text);
    void setPreview(std::map<pdf::PDFInteger, std::vector<QLineF>> preview);
    bool getArea(const pdf::PDFObjectStorage* storage, pdf::PDFObjectReference markup, QPolygonF& outline, std::vector<QPolygonF>& cutouts) const;
    ScaleInfo getScale(const pdf::PDFObjectStorage* storage, pdf::PDFObjectReference markup) const;
    pdf::PDFMarkupLayout::Settings getPageSettings(pdf::PDFObjectReference markup, const pdf::PDFMarkupLayout::Settings& realSettings, const ScaleInfo& scale) const;

    QPointer<pdf::PDFWidget> m_widget;
    ScaleFunction m_scaleFunction;
    QAction* m_joistsAction;
    QAction* m_gridAction;
    const pdf::PDFDocument* m_document = nullptr;

    /// Members previewed while the dialog is open, by pages
    std::map<pdf::PDFInteger, std::vector<QLineF>> m_preview;
};

}   // namespace pdfplugin

#endif // JOISTGRIDCONTROLLER_H
