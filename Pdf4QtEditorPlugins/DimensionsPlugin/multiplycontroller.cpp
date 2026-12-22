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

#include "multiplycontroller.h"
#include "multiplytool.h"

#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfdocumentbuilder.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgettool.h"
#include "pdfwidgetutils.h"

#include <QAction>
#include <QIcon>
#include <QLocale>
#include <QMainWindow>
#include <QMessageBox>
#include <QStatusBar>

namespace pdfplugin
{

MultiplyController::MultiplyController(pdf::PDFWidget* widget, ScaleFunction scaleFunction, QObject* parent) :
    BaseClass(parent),
    m_widget(widget),
    m_scaleFunction(std::move(scaleFunction)),
    m_action(nullptr),
    m_tool(nullptr)
{
    m_action = new QAction(QIcon(":/pdfplugins/dimensiontool/multiply.svg"), tr("&Multiply..."), this);
    m_action->setObjectName("dimensiontool_MultiplyAction");
    m_action->setToolTip(tr("Copies of the selected markups (a count marker, pole symbol, stamp, ...) at a set spacing at the scale of the sheet: "
                            "along a line you draw, along a selected line markup, or in rows and columns. "
                            "Copies of count markers are counted like the markers placed by hand."));
    connect(m_action, &QAction::triggered, this, &MultiplyController::multiplySelection);

    m_tool = new MultiplyTool(widget->getDrawWidgetProxy(), this);
    widget->getToolManager()->addTool(m_tool);
    connect(m_tool, &MultiplyTool::pathFinished, this, &MultiplyController::onPathFinished);

    widget->getDrawWidgetProxy()->registerDrawInterface(this);

    if (pdf::PDFWidgetAnnotationManager* annotationManager = widget->getAnnotationManager())
    {
        connect(annotationManager, &pdf::PDFWidgetAnnotationManager::selectionChanged, this, &MultiplyController::updateAction);
        connect(annotationManager, &pdf::PDFWidgetAnnotationManager::multiplySelectionRequested, this, &MultiplyController::multiplySelection);
    }

    updateAction();
}

MultiplyController::~MultiplyController()
{
    if (m_widget)
    {
        m_widget->getDrawWidgetProxy()->unregisterDrawInterface(this);
    }
}

void MultiplyController::setDocument(const pdf::PDFModifiedDocument& document)
{
    m_document = document;

    if (document.hasReset() && m_tool->isActive())
    {
        // Another document, the markups do not exist anymore
        m_tool->setActive(false);
    }

    updateAction();
}

void MultiplyController::setSnapToDrawing(bool snapToDrawing)
{
    m_tool->setSnapToDrawing(snapToDrawing);
}

void MultiplyController::updateAction()
{
    pdf::PDFWidgetAnnotationManager* annotationManager = m_widget ? m_widget->getAnnotationManager() : nullptr;
    m_action->setEnabled(m_document && annotationManager && annotationManager->hasSelection() && annotationManager->isModificationAllowed());
}

void MultiplyController::showStatusMessage(const QString& text)
{
    if (QMainWindow* mainWindow = pdf::PDFWidgetUtils::getMainWindow(m_widget))
    {
        mainWindow->statusBar()->showMessage(text, 8000);
    }
}

MultiplyController::Selection MultiplyController::createSelection(const pdf::PDFDocument* document,
                                                                  const std::vector<pdf::PDFObjectReference>& annotations,
                                                                  QString* errorMessage)
{
    Selection selection;
    QString error;

    if (!document || annotations.empty())
    {
        error = tr("Select the markup to be copied first (for example a count marker or a pole symbol), then choose Multiply.");
    }
    else
    {
        const pdf::PDFObjectStorage* storage = &document->getStorage();
        const pdf::PDFCatalog* catalog = document->getCatalog();

        std::vector<pdf::PDFObjectReference> lines;
        std::vector<pdf::PDFObjectReference> others;
        bool isSinglePage = true;
        for (const pdf::PDFObjectReference& annotation : annotations)
        {
            const size_t pageIndex = catalog->getPageIndexFromPageReference(pdf::PDFAnnotationManipulator::findAnnotationPage(storage, annotation));
            if (pageIndex == pdf::PDFCatalog::INVALID_PAGE_INDEX)
            {
                continue;
            }

            if (selection.pageIndex == -1)
            {
                selection.pageIndex = pdf::PDFInteger(pageIndex);
            }
            else if (selection.pageIndex != pdf::PDFInteger(pageIndex))
            {
                isSinglePage = false;
            }

            const pdf::PDFAnnotationPtr parsedAnnotation = pdf::PDFAnnotation::parse(storage, annotation);
            if (!parsedAnnotation || !pdf::PDFAnnotationManipulator::isTransformable(parsedAnnotation->getType()))
            {
                continue;
            }

            const pdf::AnnotationType type = parsedAnnotation->getType();
            if (type == pdf::AnnotationType::Line || type == pdf::AnnotationType::Polyline)
            {
                lines.push_back(annotation);
            }
            else
            {
                others.push_back(annotation);
            }
        }

        if (!isSinglePage)
        {
            error = tr("The selected markups lie on several pages. Select markups on a single page.");
            selection = Selection();
        }
        else
        {
            selection.markups = others;
            if (lines.size() == 1 && !others.empty())
            {
                // The single line among other markups is the path of the copies
                selection.pathAnnotation = lines.front();
                const pdf::PDFAnnotationPtr parsedAnnotation = pdf::PDFAnnotation::parse(storage, selection.pathAnnotation);
                const pdf::PDFAnnotationManipulator::EditablePoints points = pdf::PDFAnnotationManipulator::getEditablePoints(parsedAnnotation.get());
                for (const QPointF& point : points.points)
                {
                    selection.path << point;
                }

                if (selection.path.size() < 2)
                {
                    selection.pathAnnotation = pdf::PDFObjectReference();
                    selection.path.clear();
                    selection.markups.push_back(lines.front());
                }
            }
            else
            {
                selection.markups.insert(selection.markups.end(), lines.cbegin(), lines.cend());
            }

            selection.rectangle = pdf::PDFMarkupMultiplier::getBoundingRectangle(storage, selection.markups);
            if (selection.markups.empty() || !selection.rectangle.isValid())
            {
                error = tr("The selected markups cannot be copied this way. Select a count marker, symbol, stamp, shape or line.");
                selection = Selection();
            }
        }
    }

    if (errorMessage)
    {
        *errorMessage = error;
    }

    return selection;
}

void MultiplyController::getScreenDirections(pdf::PageRotation rotation, QPointF* right, QPointF* down)
{
    // The y axis of the page goes up, the rotation of the page turns it clockwise on the screen
    switch (rotation)
    {
        case pdf::PageRotation::None:
            *right = QPointF(1, 0);
            *down = QPointF(0, -1);
            break;
        case pdf::PageRotation::Rotate90:
            *right = QPointF(0, 1);
            *down = QPointF(1, 0);
            break;
        case pdf::PageRotation::Rotate180:
            *right = QPointF(-1, 0);
            *down = QPointF(0, 1);
            break;
        case pdf::PageRotation::Rotate270:
            *right = QPointF(0, -1);
            *down = QPointF(-1, 0);
            break;
    }
}

MultiplyController::Plan MultiplyController::planPath(const QPolygonF& path, const QPointF& anchor, const MultiplySettings& settings, const ScaleInfo& scale)
{
    Plan plan;
    QLocale locale;

    const bool bySpacing = settings.distribution == pdf::PDFMarkupMultiplier::Distribution::Spacing;
    if (bySpacing && !(scale.realPerPageUnit > 0.0))
    {
        plan.summary = tr("The sheet has no scale. Calibrate it first, or place a number of copies.");
        return plan;
    }

    bool isTruncated = false;
    const std::vector<QPointF> positions = pdf::PDFMarkupMultiplier::getPathPositions(path, settings.getPathSettings(scale.realPerPageUnit), &isTruncated);
    plan.offsets = pdf::PDFMarkupMultiplier::getOffsets(positions, anchor);

    const pdf::PDFReal length = pdf::PDFMarkupMultiplier::getLength(path) * scale.realPerPageUnit;
    const QString lengthText = QString("%1 %2").arg(locale.toString(length, 'f', 1), scale.unitSymbol);
    const int count = int(plan.offsets.size());

    if (plan.offsets.empty())
    {
        plan.summary = bySpacing ? tr("No copy fits, the line (%1) is shorter than the spacing.").arg(lengthText) : tr("The line is too short.");
        return plan;
    }

    if (bySpacing)
    {
        plan.summary = tr("%n copies every %1 %2 along %3", nullptr, count).arg(locale.toString(settings.spacing, 'f', 1), scale.unitSymbol, lengthText);
    }
    else
    {
        const int gaps = settings.includeStart ? count - 1 : count;
        const pdf::PDFReal spacing = gaps > 0 ? length / gaps : 0.0;
        plan.summary = tr("%n copies %1 %2 apart along %3", nullptr, count).arg(locale.toString(spacing, 'f', 1), scale.unitSymbol, lengthText);
    }

    if (isTruncated)
    {
        plan.summary += QChar('\n');
        plan.summary += tr("Only the first %1 copies are placed, check the spacing.").arg(pdf::PDFMarkupMultiplier::MAXIMAL_COPY_COUNT);
    }

    return plan;
}

MultiplyController::Plan MultiplyController::planGrid(const QPointF& right, const QPointF& down, const MultiplySettings& settings, const ScaleInfo& scale)
{
    Plan plan;

    if (!(scale.realPerPageUnit > 0.0))
    {
        plan.summary = tr("The sheet has no scale. Calibrate it first.");
        return plan;
    }

    if ((settings.columns > 1 && qFuzzyIsNull(settings.columnSpacing)) || (settings.rows > 1 && qFuzzyIsNull(settings.rowSpacing)))
    {
        plan.summary = tr("The distance of the columns and of the rows must not be zero.");
        return plan;
    }

    pdf::PDFMarkupMultiplier::GridSettings gridSettings;
    gridSettings.rows = settings.rows;
    gridSettings.columns = settings.columns;
    gridSettings.columnStep = right * (settings.columnSpacing / scale.realPerPageUnit);
    gridSettings.rowStep = down * (settings.rowSpacing / scale.realPerPageUnit);

    bool isTruncated = false;
    plan.offsets = pdf::PDFMarkupMultiplier::getGridOffsets(gridSettings, &isTruncated);
    if (plan.offsets.empty())
    {
        plan.summary = tr("Set more than one column or row.");
        return plan;
    }

    plan.summary = tr("%n copies in %1 columns and %2 rows", nullptr, int(plan.offsets.size())).arg(settings.columns).arg(settings.rows);
    if (isTruncated)
    {
        plan.summary += QChar('\n');
        plan.summary += tr("Only the first %1 copies are placed.").arg(pdf::PDFMarkupMultiplier::MAXIMAL_COPY_COUNT);
    }
    return plan;
}

MultiplyController::Plan MultiplyController::createPlan(const Selection& selection, const MultiplySettings& settings, const QPolygonF& path) const
{
    const QPointF anchor = selection.rectangle.center();

    if (settings.layout == MultiplySettings::Layout::Grid)
    {
        pdf::PageRotation rotation = m_widget->getDrawWidgetProxy()->getPageRotation();
        if (const pdf::PDFPage* page = m_document ? m_document->getCatalog()->getPage(selection.pageIndex) : nullptr)
        {
            rotation = pdf::getPageRotationCombined(page->getPageRotation(), rotation);
        }

        QPointF right;
        QPointF down;
        getScreenDirections(rotation, &right, &down);
        return planGrid(right, down, settings, m_scaleFunction(selection.pageIndex, anchor));
    }

    if (path.size() < 2)
    {
        return Plan();
    }

    return planPath(path, anchor, settings, m_scaleFunction(selection.pageIndex, path.front()));
}

void MultiplyController::multiplySelection()
{
    pdf::PDFWidgetAnnotationManager* annotationManager = m_widget->getAnnotationManager();
    if (!m_document || !annotationManager || !annotationManager->isModificationAllowed())
    {
        return;
    }

    if (m_tool->isActive())
    {
        m_tool->setActive(false);
    }

    QString errorMessage;
    Selection selection = createSelection(m_document, annotationManager->getSelectedAnnotations(), &errorMessage);
    if (!selection.isValid())
    {
        QMessageBox::information(m_widget, tr("Multiply"), errorMessage);
        return;
    }

    const ScaleInfo scale = m_scaleFunction(selection.pageIndex, selection.path.isEmpty() ? selection.rectangle.center() : selection.path.front());

    MultiplyDialog dialog(MultiplySettings::load(), scale.unitSymbol, scale.scaleText, !selection.path.isEmpty(), int(selection.markups.size()), m_widget);
    m_selection = selection;

    auto updatePreview = [this, &dialog]()
    {
        const MultiplySettings settings = dialog.getSettings();
        m_previewPositions.clear();

        if (settings.layout != MultiplySettings::Layout::DrawnPath)
        {
            const Plan plan = createPlan(m_selection, settings, m_selection.path);
            const QPointF anchor = m_selection.rectangle.center();
            for (const QPointF& offset : plan.offsets)
            {
                m_previewPositions.push_back(anchor + offset);
            }
            dialog.setSummary(plan.summary, !plan.offsets.empty());
        }

        m_widget->getDrawWidget()->getWidget()->update();
    };

    connect(&dialog, &MultiplyDialog::settingsChanged, this, updatePreview);
    updatePreview();

    const int result = dialog.exec();
    const MultiplySettings settings = dialog.getSettings();
    cancelPreview();

    if (result != QDialog::Accepted)
    {
        m_selection = Selection();
        return;
    }

    settings.save();
    m_settings = settings;

    if (settings.layout == MultiplySettings::Layout::DrawnPath)
    {
        m_tool->prepare(selection.pageIndex, selection.rectangle, [this](pdf::PDFInteger pageIndex, const QPolygonF& path, QString* text)
        {
            Q_UNUSED(pageIndex);
            const Plan plan = createPlan(m_selection, m_settings, path);
            *text = plan.summary;

            std::vector<QPointF> positions;
            const QPointF anchor = m_selection.rectangle.center();
            for (const QPointF& offset : plan.offsets)
            {
                positions.push_back(anchor + offset);
            }
            return positions;
        });
        m_widget->getToolManager()->setActiveTool(m_tool);
        return;
    }

    const Plan plan = createPlan(selection, settings, selection.path);
    createCopies(selection, plan.offsets);
    m_selection = Selection();
}

void MultiplyController::onPathFinished(pdf::PDFInteger pageIndex, QPolygonF path)
{
    m_widget->getToolManager()->setActiveTool(nullptr);

    if (pageIndex != m_selection.pageIndex || !m_selection.isValid())
    {
        return;
    }

    const Selection selection = m_selection;
    m_selection = Selection();

    const Plan plan = createPlan(selection, m_settings, path);
    if (plan.offsets.empty())
    {
        showStatusMessage(plan.summary);
        return;
    }

    createCopies(selection, plan.offsets);
}

void MultiplyController::cancelPreview()
{
    m_previewPositions.clear();
    m_widget->getDrawWidget()->getWidget()->update();
}

bool MultiplyController::createCopies(const Selection& selection, const std::vector<QPointF>& offsets)
{
    if (!m_document || offsets.empty() || !selection.isValid())
    {
        return false;
    }

    const pdf::PDFPage* page = m_document->getCatalog()->getPage(selection.pageIndex);
    if (!page)
    {
        return false;
    }

    pdf::PDFDocumentModifier modifier(m_document);
    modifier.markAnnotationsChanged();

    const std::vector<pdf::PDFObjectReference> copies = pdf::PDFMarkupMultiplier::createCopies(modifier.getBuilder(), page->getPageReference(), selection.markups, offsets);
    if (copies.empty() || !modifier.finalize())
    {
        return false;
    }

    Q_EMIT m_widget->getToolManager()->documentModified(pdf::PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));

    // The copies are selected, so they can be moved or deleted at once
    if (pdf::PDFWidgetAnnotationManager* annotationManager = m_widget->getAnnotationManager())
    {
        annotationManager->setSelectedAnnotations(copies);
    }

    const int copyCount = int(offsets.size());
    showStatusMessage(tr("%n copies placed (Ctrl+Z undoes them).", nullptr, copyCount));
    return true;
}

void MultiplyController::drawPage(QPainter* painter,
                                  pdf::PDFInteger pageIndex,
                                  const pdf::PDFPrecompiledPage* compiledPage,
                                  pdf::PDFTextLayoutGetter& layoutGetter,
                                  const QTransform& pagePointToDevicePointMatrix,
                                  const pdf::PDFColorConvertor& convertor,
                                  QList<pdf::PDFRenderError>& errors) const
{
    Q_UNUSED(compiledPage);
    Q_UNUSED(layoutGetter);
    Q_UNUSED(errors);

    if (pageIndex == m_selection.pageIndex && !m_previewPositions.empty())
    {
        MultiplyTool::drawCopies(painter, m_selection.rectangle, m_previewPositions, pagePointToDevicePointMatrix, convertor);
    }
}

}   // namespace pdfplugin
