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

#ifndef PDFWORKINGAREA_H
#define PDFWORKINGAREA_H

#include "pdfwidgetsglobal.h"
#include "pdfwidgettool.h"
#include "pdfdocumentdrawinterface.h"

#include <QRectF>
#include <QPointer>

#include <map>
#include <set>
#include <optional>

namespace pdf
{

/// Working area of the sheets: the view shows a rectangle of a sheet, the rest of
/// the sheet is dimmed or hidden (PlanSwift "crop view"). The areas are kept by the view
/// only, the document is not changed. Areas are kept for the page objects, so they
/// follow the pages, when the pages are moved. An area of all pages is used for pages
/// without their own area.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFWorkingArea : public QObject, public IDocumentDrawInterface
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    enum class Mode
    {
        Dim,    ///< Outside of the area is dimmed
        Hide    ///< Outside of the area is covered by the paper
    };

    explicit PDFWorkingArea(PDFDrawWidgetProxy* proxy, QObject* parent);
    virtual ~PDFWorkingArea() override;

    /// Sets the area of a page (page space). An empty rectangle removes the area of the page.
    void setArea(PDFInteger pageIndex, QRectF area);

    /// Sets the area of all pages (pages with own areas keep them, unless \p replaceOwnAreas is set)
    void setAreaOfAllPages(QRectF area, bool replaceOwnAreas);

    /// Returns the area of the page (own area or the area of all pages), or an empty rectangle
    QRectF getArea(PDFInteger pageIndex) const;

    /// Returns true, if the page has an own area (not the area of all pages)
    bool hasOwnArea(PDFInteger pageIndex) const;

    /// Returns true, if some page has a working area
    bool hasAnyArea() const;

    /// Removes the area of the page (the area of all pages is removed too, so the page is shown whole)
    void clearArea(PDFInteger pageIndex);

    /// Removes all areas
    void clear();

    Mode getMode() const { return m_mode; }
    void setMode(Mode mode);

    /// Zooms the view to the area of the page, returns false, if the page has no area
    bool zoomToArea(PDFInteger pageIndex);

    virtual void drawPage(QPainter* painter,
                          PDFInteger pageIndex,
                          const PDFPrecompiledPage* compiledPage,
                          PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const PDFColorConvertor& convertor,
                          QList<PDFRenderError>& errors) const override;

    virtual int getDrawPriority() const override;

signals:
    void areasChanged();

private:
    std::optional<PDFObjectReference> getPageReference(PDFInteger pageIndex) const;
    void update();

    QPointer<PDFDrawWidgetProxy> m_proxy;
    std::map<PDFObjectReference, QRectF> m_areas;
    QRectF m_areaOfAllPages;
    std::set<PDFObjectReference> m_wholePages;
    Mode m_mode = Mode::Dim;
};

/// Tool, by which the working area is dragged over a sheet
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFWorkingAreaTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    explicit PDFWorkingAreaTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent);

signals:
    /// The area was picked (page space)
    void areaPicked(pdf::PDFInteger pageIndex, QRectF pageRectangle);

private:
    void onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle);

    PDFPickTool* m_pickTool;
};

}   // namespace pdf

#endif // PDFWORKINGAREA_H
