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

#ifndef DYNAMICFILLTOOL_H
#define DYNAMICFILLTOOL_H

#include "dimensiontool.h"

#include "pdfdynamicfill.h"
#include "pdfwidgettool.h"

#include <QPoint>

#include <functional>

#include <map>
#include <memory>

/// Dynamic Fill: the user clicks inside of an area enclosed by the lines of
/// the drawing (a parking lot, a lawn, a photometric zone) and the area is
/// found and measured, islands inside of it are cut out. More clicks add more
/// areas, Ctrl + click removes an area, Shift + click draws a boundary line,
/// which closes an opening (an entrance of a parking lot). Enter or a double
/// click creates the area measurements, Backspace undoes the last step.
/// Islands smaller than 25 square feet at the scale of the sheet
/// (\p pdf::PDFDynamicFill::getMinimalHoleArea) are not cut out, their count and
/// area is displayed next to the cursor and in the status bar.
class DynamicFillTool : public pdf::PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = pdf::PDFWidgetTool;

public:
    explicit DynamicFillTool(pdf::PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent);

    /// Formatter of the measured value displayed next to the cursor. It gets the
    /// dimension and a point inside of it, whose scale applies.
    using ValueFormatter = std::function<QString(const Dimension&, QPointF)>;
    void setValueFormatter(ValueFormatter formatter) { m_valueFormatter = qMove(formatter); }

    /// Scale of a place of a sheet: real length of one unit of the page in the
    /// units of the page (360 for 1 in = 30 ft). The size of the islands, which
    /// are cut out, follows it.
    using ScaleProvider = std::function<pdf::PDFReal(pdf::PDFInteger pageIndex, QPointF point)>;
    void setScaleProvider(ScaleProvider provider) { m_scaleProvider = qMove(provider); }

    /// Count and area (square units of the page) of the small islands of the
    /// area found so far, which are not cut out
    size_t getIgnoredIslandCount() const { return m_state.ignoredIslandCount; }
    pdf::PDFReal getIgnoredIslandArea() const { return m_state.ignoredIslandArea; }

    /// Largest gap between the lines of the drawing, which is closed, in points of the page
    pdf::PDFReal getGapTolerance() const { return m_settings.gapTolerance; }
    void setGapTolerance(pdf::PDFReal gapTolerance);

    /// Returns the area found so far (not yet created)
    const pdf::PDFDynamicFillRegion& getRegion() const { return m_state.region; }
    pdf::PDFInteger getRegionPageIndex() const { return m_state.pageIndex; }

    /// Adds (or removes, if \p subtract is true) the area around the point.
    /// Returns the status of the search. It is the action of a click.
    pdf::PDFDynamicFill::Status fillAt(pdf::PDFInteger pageIndex, QPointF pagePoint, bool subtract);

    /// Adds a point of the boundary line (the action of Shift + click)
    void addBoundaryPoint(pdf::PDFInteger pageIndex, QPointF pagePoint);

    /// Creates the measurements of the found areas. Returns true, if something was created.
    bool finish();

    /// Undoes the last step. Returns true, if something was undone.
    bool undo();

    /// Removes everything found so far
    void reset();

    /// Creates the area dimensions of the parts of a region
    /// \param region Region in the page coordinates
    /// \param pageIndex Page index
    /// \param userUnit User unit of the page
    static std::vector<Dimension> createDimensions(const pdf::PDFDynamicFillRegion& region, pdf::PDFInteger pageIndex, pdf::PDFReal userUnit);

    virtual void keyPressEvent(QWidget* widget, QKeyEvent* event) override;
    virtual bool cancelPendingInput() override;
    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;

    void drawPage(QPainter* painter,
                  pdf::PDFInteger pageIndex,
                  const pdf::PDFPrecompiledPage* compiledPage,
                  pdf::PDFTextLayoutGetter& layoutGetter,
                  const QTransform& pagePointToDevicePointMatrix,
                  const pdf::PDFColorConvertor& convertor,
                  QList<pdf::PDFRenderError>& errors) const override;

signals:
    /// Emitted for each separate part of the measured area
    /// \param dimension Area dimension with its cutouts
    /// \param scalePoint Point inside of the area, its scale (scale region, viewport) applies
    void dimensionCreated(Dimension dimension, QPointF scalePoint);

protected:
    virtual void setActiveImpl(bool active) override;

private:
    struct State
    {
        pdf::PDFInteger pageIndex = -1;
        pdf::PDFDynamicFillRegion region;
        std::vector<QPolygonF> boundaries;  ///< Boundary lines drawn by the user
        std::vector<QPointF> clickPoints;   ///< Points of the added areas
        bool isBoundaryOpen = false;        ///< The last boundary line is being drawn
        size_t ignoredIslandCount = 0;      ///< Small islands of the added areas, which are not cut out
        pdf::PDFReal ignoredIslandArea = 0.0;   ///< Their area (square units of the page)
    };

    /// Returns the geometry of the page, it is created when it is needed for the first time
    std::shared_ptr<const pdf::PDFDynamicFill> getDynamicFill(pdf::PDFInteger pageIndex);

    void pushState();

    /// Returns a point inside of the part of the region, whose scale applies to it
    static QPointF getScalePoint(const pdf::PDFDynamicFillRegion::Part& part, const std::vector<QPointF>& clickPoints);
    void showMessage(const QString& text);
    QString getStatusText(pdf::PDFDynamicFill::Status status) const;
    QString getCursorText() const;

    /// Text about the small islands, which are not cut out ("2 small islands not cut out (486 sq ft)")
    QString getIgnoredIslandsText(size_t count, pdf::PDFReal area, pdf::PDFInteger pageIndex, QPointF scalePoint) const;
    void loadSettings();
    void saveSettings() const;

    State m_state;
    std::vector<State> m_undoStack;
    pdf::PDFDynamicFill::Settings m_settings;
    std::map<pdf::PDFInteger, std::shared_ptr<const pdf::PDFDynamicFill>> m_cache;
    const pdf::PDFDocument* m_cacheDocument = nullptr;
    ValueFormatter m_valueFormatter;
    ScaleProvider m_scaleProvider;
    QPoint m_mousePosition;
    QPoint m_pressPosition;
    bool m_isPressed = false;
    QString m_lastMessage;
};

#endif // DYNAMICFILLTOOL_H
