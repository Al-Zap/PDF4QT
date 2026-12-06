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


#include "pdfmarkuplegendcontroller.h"
#include "pdfmarkuplegenddialog.h"
#include "pdfprogramcontroller.h"
#include "pdfdocumentbuilder.h"
#include "pdfdrawwidget.h"
#include "pdfwidgettool.h"

#include <QMenu>
#include <QAction>

namespace pdfviewer
{

/// Tool, which places the markup legend by a click (top left corner)
class PDFMarkupLegendPlaceTool : public pdf::PDFWidgetTool
{
public:
    explicit PDFMarkupLegendPlaceTool(pdf::PDFDrawWidgetProxy* proxy, QObject* parent) :
        pdf::PDFWidgetTool(proxy, parent),
        m_pickTool(new pdf::PDFPickTool(proxy, pdf::PDFPickTool::Mode::Points, this))
    {
        addTool(m_pickTool);
    }

    pdf::PDFPickTool* getPickTool() const { return m_pickTool; }

private:
    pdf::PDFPickTool* m_pickTool;
};

PDFMarkupLegendController::PDFMarkupLegendController(PDFProgramController* programController, QWidget* dialogParent, QObject* parent) :
    BaseClass(parent),
    m_programController(programController),
    m_dialogParent(dialogParent)
{
    m_placeAction = new QAction(QIcon(QStringLiteral(":/resources/ribbon-markup-legend.svg")), tr("Markup Legend..."), this);
    m_placeAction->setObjectName("actionMarkupLegend");
    m_placeAction->setToolTip(tr("Place a legend of the markups of the sheet or of all sheets: symbol, count, length, area and custom columns, "
                                 "rewritten after each change of the markups"));
    connect(m_placeAction, &QAction::triggered, this, &PDFMarkupLegendController::placeLegend);
}

PDFMarkupLegendController::~PDFMarkupLegendController()
{

}

void PDFMarkupLegendController::fillContextMenu(QMenu* menu, const std::vector<pdf::PDFObjectReference>& annotations)
{
    const pdf::PDFDocument* document = m_programController->getDocument();
    if (!document || annotations.size() != 1)
    {
        return;
    }

    const pdf::PDFObjectReference annotation = annotations.front();
    if (!pdf::PDFMarkupLegend::isLegend(document->getDictionaryFromObject(document->getObjectByReference(annotation))))
    {
        return;
    }

    menu->addSeparator();
    QAction* settingsAction = menu->addAction(QIcon(QStringLiteral(":/resources/ribbon-markup-legend.svg")), tr("Legend Settings..."));
    settingsAction->setObjectName("contextLegendSettingsAction");
    connect(settingsAction, &QAction::triggered, this, [this, annotation]() { editLegend(annotation); });
}

void PDFMarkupLegendController::placeLegend()
{
    const pdf::PDFDocument* document = m_programController->getDocument();
    if (!document)
    {
        return;
    }

    PDFMarkupLegendDialog dialog(pdf::PDFMarkupColumnSet::getColumns(document), PDFMarkupLegendDialog::loadSettings(), true, m_dialogParent);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    const pdf::PDFMarkupLegendSettings settings = dialog.getSettings();
    PDFMarkupLegendDialog::saveSettings(settings);
    startPlacing(settings);
}

void PDFMarkupLegendController::startPlacing(const pdf::PDFMarkupLegendSettings& settings)
{
    pdf::PDFWidgetTool* tool = getPlaceTool();
    if (!tool || !m_programController->getDocument())
    {
        return;
    }

    m_placeSettings = settings;
    m_programController->getToolManager()->setActiveTool(tool);
    showMessage(tr("Click where the top left corner of the legend goes. The legend can be moved later like any markup."), 10000);
}

pdf::PDFObjectReference PDFMarkupLegendController::placeLegendAt(pdf::PDFInteger pageIndex, const QPointF& topLeft)
{
    pdf::PDFObjectReference legend;
    modifyDocument([&](pdf::PDFDocumentBuilder* builder, const pdf::PDFDocument* document)
    {
        legend = pdf::PDFMarkupLegend::createLegend(builder, document, pageIndex, topLeft, m_placeSettings);
    });

    if (legend.isValid())
    {
        showMessage(tr("Legend placed. It is rewritten after each change of the markups."), 5000);
    }
    return legend;
}

void PDFMarkupLegendController::editLegend(pdf::PDFObjectReference annotation)
{
    const pdf::PDFDocument* document = m_programController->getDocument();
    const pdf::PDFMarkupLegend::LegendAnnotation legend = pdf::PDFMarkupLegend::findLegend(document, annotation);
    if (!legend.annotation.isValid())
    {
        return;
    }

    PDFMarkupLegendDialog dialog(pdf::PDFMarkupColumnSet::getColumns(document), legend.settings, false, m_dialogParent);
    if (dialog.exec() == QDialog::Accepted)
    {
        applyLegendSettings(annotation, dialog.getSettings());
    }
}

void PDFMarkupLegendController::applyLegendSettings(pdf::PDFObjectReference annotation, const pdf::PDFMarkupLegendSettings& settings)
{
    modifyDocument([&](pdf::PDFDocumentBuilder* builder, const pdf::PDFDocument* document)
    {
        pdf::PDFMarkupLegend::setSettings(builder, document, annotation, settings);
    });
}

pdf::PDFWidgetTool* PDFMarkupLegendController::getPlaceTool()
{
    if (!m_placeTool && m_programController->getPdfWidget() && m_programController->getToolManager())
    {
        PDFMarkupLegendPlaceTool* tool = new PDFMarkupLegendPlaceTool(m_programController->getPdfWidget()->getDrawWidgetProxy(), this);
        m_programController->getToolManager()->addTool(tool);
        connect(tool->getPickTool(), &pdf::PDFPickTool::pointPicked, this, [this](pdf::PDFInteger pageIndex, QPointF pagePoint)
        {
            m_programController->getToolManager()->setActiveTool(nullptr);
            placeLegendAt(pageIndex, pagePoint);
        });
        m_placeTool = tool;
    }

    return m_placeTool;
}

bool PDFMarkupLegendController::isPlacing() const
{
    return m_placeTool && m_placeTool->isActive();
}

void PDFMarkupLegendController::showMessage(const QString& text, int timeout)
{
    if (IMainWindow* mainWindow = dynamic_cast<IMainWindow*>(m_dialogParent))
    {
        mainWindow->setStatusBarMessage(text, timeout);
    }
}

void PDFMarkupLegendController::modifyDocument(const std::function<void(pdf::PDFDocumentBuilder*, const pdf::PDFDocument*)>& modification)
{
    const pdf::PDFDocument* document = m_programController->getDocument();
    if (!document)
    {
        return;
    }

    pdf::PDFDocumentBuilder builder(document);
    modification(&builder, document);
    pdf::PDFDocumentPointer pointer(new pdf::PDFDocument(builder.build()));
    m_programController->onDocumentModified(pdf::PDFModifiedDocument(std::move(pointer), m_programController->getOptionalContentActivity(), pdf::PDFModifiedDocument::Annotation));
}

}   // namespace pdfviewer
