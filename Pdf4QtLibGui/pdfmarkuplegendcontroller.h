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


#ifndef PDFMARKUPLEGENDCONTROLLER_H
#define PDFMARKUPLEGENDCONTROLLER_H

#include "pdfviewerglobal.h"
#include "pdfmarkuplegend.h"

#include <QObject>
#include <QPointer>

class QMenu;
class QAction;
class QWidget;

namespace pdf
{
class PDFWidgetTool;
}

namespace pdfviewer
{
class PDFProgramController;

/// Commands of the markup legends in the editor: Markup Legend (settings
/// dialog, then a click places the top left corner of the legend) and Legend
/// Settings / Update Legends in the context menu of a legend. Legends are
/// rewritten with the other changes of the markups by the filter of the
/// modifications of the document (see PDFMarkupLayersController).
class PDF4QTLIBGUILIBSHARED_EXPORT PDFMarkupLegendController : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFMarkupLegendController(PDFProgramController* programController, QWidget* dialogParent, QObject* parent);
    virtual ~PDFMarkupLegendController() override;

    /// Action, which places a new markup legend
    QAction* getPlaceAction() const { return m_placeAction; }

    /// Adds the commands for a legend into the context menu
    void fillContextMenu(QMenu* menu, const std::vector<pdf::PDFObjectReference>& annotations);

    /// Opens the dialog of a new legend and starts the placing tool
    void placeLegend();

    /// Starts the placing tool with the settings (no dialog)
    void startPlacing(const pdf::PDFMarkupLegendSettings& settings);

    /// Places the legend with the settings of the placing tool
    /// \param pageIndex Page
    /// \param topLeft Top left corner of the legend as displayed (page coordinates)
    pdf::PDFObjectReference placeLegendAt(pdf::PDFInteger pageIndex, const QPointF& topLeft);

    /// Opens the settings of the legend and rewrites it
    void editLegend(pdf::PDFObjectReference annotation);

    /// Changes the settings of the legend and rewrites it
    void applyLegendSettings(pdf::PDFObjectReference annotation, const pdf::PDFMarkupLegendSettings& settings);

    /// Returns the placing tool (created on the first use)
    pdf::PDFWidgetTool* getPlaceTool();

    /// Returns true, if the legend is being placed
    bool isPlacing() const;

private:
    void showMessage(const QString& text, int timeout);
    void modifyDocument(const std::function<void(pdf::PDFDocumentBuilder*, const pdf::PDFDocument*)>& modification);

    PDFProgramController* m_programController;
    QWidget* m_dialogParent;
    QAction* m_placeAction = nullptr;
    pdf::PDFWidgetTool* m_placeTool = nullptr;
    pdf::PDFMarkupLegendSettings m_placeSettings;
};

}   // namespace pdfviewer

#endif // PDFMARKUPLEGENDCONTROLLER_H
