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

#ifndef EARTHWORKCONTROLLER_H
#define EARTHWORKCONTROLLER_H

#include "pdfdocument.h"
#include "pdfearthwork.h"

#include <QDialog>
#include <QObject>
#include <QPointer>

#include <functional>

class QAction;
class QLabel;
class QCheckBox;
class QTableWidget;
class QDoubleSpinBox;

namespace pdf
{
class PDFWidget;
}

namespace pdfplugin
{

/// Markup used by the earthwork: the site area, a contour line or a spot elevation
struct EarthworkMarkup
{
    enum class Role
    {
        SiteArea,
        Existing,
        Proposed,
        NotUsed
    };

    pdf::PDFObjectReference annotation;
    QString name;                       ///< Subject and contents of the markup
    std::vector<QPointF> points;        ///< Points of a line, or one point of a spot elevation
    std::vector<std::vector<QPointF>> otherLines;   ///< Further strokes of a freehand line
    bool closed = false;                ///< Closed shape (it can be the site area)
    std::vector<QPolygonF> cutouts;     ///< Cutouts of an area measurement
    Role role = Role::NotUsed;
    pdf::PDFReal elevation = 0.0;
    bool hasElevation = false;
    QString invalidElevation;           ///< Elevation typed by the user, which is not a number (the elevation above is kept)
};

/// Dialog of the earthwork: role and elevation of each selected markup, settings
/// of the grid and the soil, live results
class EarthworkDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    explicit EarthworkDialog(std::vector<EarthworkMarkup> markups, const pdf::PDFEarthworkSettings& settings,
                             pdf::PDFReal realPerPageUnit, const QString& unit, const QString& scaleText, QWidget* parent);
    virtual ~EarthworkDialog() override;

    std::vector<EarthworkMarkup> getMarkups() const;
    pdf::PDFEarthworkSettings getSettings() const;
    bool isMapRequested() const;
    pdf::PDFEarthworkResult getResult() const { return m_result; }

    QTableWidget* getTable() const { return m_table; }

    /// Calculates the cut and fill of the markups
    static pdf::PDFEarthworkResult calculate(const std::vector<EarthworkMarkup>& markups, const pdf::PDFEarthworkSettings& settings, pdf::PDFReal realPerPageUnit);

    /// Results as rows of the table of the dialog
    static QStringList getResultLines(const pdf::PDFEarthworkResult& result, const QString& unit);

private:
    void recalculate();

    std::vector<EarthworkMarkup> m_markups;
    pdf::PDFReal m_realPerPageUnit;
    QString m_unit;
    pdf::PDFEarthworkResult m_result;

    QTableWidget* m_table = nullptr;
    QCheckBox* m_padCheckBox = nullptr;
    QDoubleSpinBox* m_padSpinBox = nullptr;
    QDoubleSpinBox* m_gridSpinBox = nullptr;
    QDoubleSpinBox* m_stripSpinBox = nullptr;
    QDoubleSpinBox* m_shrinkSpinBox = nullptr;
    QDoubleSpinBox* m_swellSpinBox = nullptr;
    QCheckBox* m_mapCheckBox = nullptr;
    QLabel* m_resultLabel = nullptr;
};

/// Earthwork cut and fill of the Measure tab: the selected site area, contour lines and
/// spot elevations (markups) are used to calculate the cut and fill by the grid method
class EarthworkController : public QObject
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

    /// Replaces the execution of the dialog in the tests (returns false for a cancelled dialog)
    using DialogFunction = std::function<bool(EarthworkDialog* dialog)>;

    explicit EarthworkController(pdf::PDFWidget* widget, ScaleFunction scaleFunction, QObject* parent);
    virtual ~EarthworkController() override;

    QAction* getAction() const { return m_action; }

    void setDocument(const pdf::PDFModifiedDocument& document);
    void setDialogFunction(DialogFunction function) { m_dialogFunction = std::move(function); }

    /// Markups of the selection with their roles (the largest closed shape is the site area).
    /// An elevation is proposed only for a markup with a stored elevation or with a text,
    /// which looks like an elevation label (\ref pdf::PDFEarthwork::guessElevation); measurements,
    /// markups of the takeoff items and spaces are never read as elevations.
    std::vector<EarthworkMarkup> getMarkups(const std::vector<pdf::PDFObjectReference>& selection) const;

    /// Writes the elevations, the calculation and the map in one modification
    bool apply(const std::vector<EarthworkMarkup>& markups, const pdf::PDFEarthworkSettings& settings, bool createMap);

    /// Earthwork of the selection (dialog)
    void showDialog();

private:
    pdf::PDFInteger getPageIndex(pdf::PDFObjectReference markup) const;
    ScaleInfo getScale(const std::vector<EarthworkMarkup>& markups) const;

    QPointer<pdf::PDFWidget> m_widget;
    ScaleFunction m_scaleFunction;
    DialogFunction m_dialogFunction;
    pdf::PDFDocument* m_document = nullptr;
    QAction* m_action;
};

}   // namespace pdfplugin

#endif // EARTHWORKCONTROLLER_H
