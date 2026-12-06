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

#include "markupshapecontroller.h"
#include "drawinglinetool.h"

#include "pdfannotationmanipulator.h"
#include "pdfdocumentbuilder.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgettool.h"
#include "pdfwidgetutils.h"

#include <QAction>
#include <QComboBox>
#include <QCoreApplication>
#include <QCursor>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QIcon>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QVBoxLayout>

namespace pdfplugin
{

MarkupShapeDialog::MarkupShapeDialog(Mode mode,
                                     pdf::PDFReal distance,
                                     pdf::PDFMarkupShapes::OffsetSide side,
                                     bool hasOpenShapes,
                                     bool hasClosedShapes,
                                     const QString& unitSymbol,
                                     const QString& scaleText,
                                     QWidget* parent) :
    BaseClass(parent),
    m_distanceSpinBox(nullptr),
    m_sideComboBox(nullptr),
    m_summaryLabel(nullptr),
    m_okButton(nullptr)
{
    setWindowTitle(mode == Mode::Offset ? tr("Offset") : tr("Round Corners"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    QFormLayout* formLayout = new QFormLayout();
    layout->addLayout(formLayout);

    m_distanceSpinBox = new QDoubleSpinBox(this);
    m_distanceSpinBox->setObjectName("distanceSpinBox");
    m_distanceSpinBox->setDecimals(2);
    m_distanceSpinBox->setRange(0.01, 1.0e6);
    m_distanceSpinBox->setSuffix(QString(" %1").arg(unitSymbol));
    m_distanceSpinBox->setValue(distance);
    formLayout->addRow(mode == Mode::Offset ? tr("Distance:") : tr("Radius:"), m_distanceSpinBox);

    if (mode == Mode::Offset)
    {
        m_sideComboBox = new QComboBox(this);
        m_sideComboBox->setObjectName("sideComboBox");

        QString leftText;
        QString rightText;
        if (hasOpenShapes && hasClosedShapes)
        {
            leftText = tr("Left of the line / outside of the area");
            rightText = tr("Right of the line / inside of the area");
        }
        else if (hasClosedShapes)
        {
            leftText = tr("Outside");
            rightText = tr("Inside");
        }
        else
        {
            leftText = tr("Left (in the drawing direction)");
            rightText = tr("Right (in the drawing direction)");
        }

        m_sideComboBox->addItem(leftText, int(pdf::PDFMarkupShapes::OffsetSide::Left));
        m_sideComboBox->addItem(rightText, int(pdf::PDFMarkupShapes::OffsetSide::Right));
        m_sideComboBox->addItem(tr("Both sides"), int(pdf::PDFMarkupShapes::OffsetSide::Both));
        setSide(side);
        formLayout->addRow(tr("Side:"), m_sideComboBox);
        connect(m_sideComboBox, &QComboBox::currentIndexChanged, this, &MarkupShapeDialog::settingsChanged);
    }

    QLabel* scaleLabel = new QLabel(tr("Scale: %1").arg(scaleText), this);
    scaleLabel->setWordWrap(true);
    layout->addWidget(scaleLabel);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName("summaryLabel");
    m_summaryLabel->setWordWrap(true);
    layout->addWidget(m_summaryLabel);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_okButton = buttonBox->button(QDialogButtonBox::Ok);
    layout->addWidget(buttonBox);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_distanceSpinBox, &QDoubleSpinBox::valueChanged, this, &MarkupShapeDialog::settingsChanged);

    setMinimumWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, 360));
}

pdf::PDFReal MarkupShapeDialog::getDistance() const
{
    return m_distanceSpinBox->value();
}

void MarkupShapeDialog::setDistance(pdf::PDFReal distance)
{
    m_distanceSpinBox->setValue(distance);
}

pdf::PDFMarkupShapes::OffsetSide MarkupShapeDialog::getSide() const
{
    return m_sideComboBox ? pdf::PDFMarkupShapes::OffsetSide(m_sideComboBox->currentData().toInt()) : pdf::PDFMarkupShapes::OffsetSide::Left;
}

void MarkupShapeDialog::setSide(pdf::PDFMarkupShapes::OffsetSide side)
{
    if (m_sideComboBox)
    {
        m_sideComboBox->setCurrentIndex(qMax(0, m_sideComboBox->findData(int(side))));
    }
}

void MarkupShapeDialog::setSummary(const QString& text, bool isValid)
{
    m_summaryLabel->setText(text);
    m_okButton->setEnabled(isValid);
}

MarkupShapeController::MarkupShapeController(pdf::PDFWidget* widget,
                                             ScaleFunction scaleFunction,
                                             MeasurementFunction measurementFunction,
                                             QStringList genericSubjects,
                                             QObject* parent) :
    BaseClass(parent),
    m_widget(widget),
    m_scaleFunction(std::move(scaleFunction)),
    m_measurementFunction(std::move(measurementFunction)),
    m_genericSubjects(std::move(genericSubjects)),
    m_offsetAction(nullptr),
    m_roundCornersAction(nullptr),
    m_convertAction(nullptr),
    m_drawingLineAction(nullptr),
    m_drawingLineTool(nullptr)
{
    m_offsetAction = new QAction(QIcon(":/pdfplugins/dimensiontool/offset.svg"), tr("&Offset..."), this);
    m_offsetAction->setObjectName("dimensiontool_OffsetAction");
    m_offsetAction->setToolTip(tr("Copies of the selected lines, polylines and areas at a distance at the scale of the sheet "
                                  "(curb offset, trench along the edge of pavement, setback). The copies keep the style and the layer."));
    connect(m_offsetAction, &QAction::triggered, this, &MarkupShapeController::offsetSelection);

    m_roundCornersAction = new QAction(QIcon(":/pdfplugins/dimensiontool/round-corners.svg"), tr("&Round Corners..."), this);
    m_roundCornersAction->setObjectName("dimensiontool_RoundCornersAction");
    m_roundCornersAction->setToolTip(tr("Rounds the corners of the selected polygons, polylines and rectangles by a radius at the scale of the sheet"));
    connect(m_roundCornersAction, &QAction::triggered, this, &MarkupShapeController::roundCornersSelection);

    m_convertAction = new QAction(QIcon(":/pdfplugins/dimensiontool/convert-markup.svg"), tr("Con&vert To..."), this);
    m_convertAction->setObjectName("dimensiontool_ConvertMarkupAction");
    m_convertAction->setToolTip(tr("Converts the selected markups to another type (polyline to area, line to length measurement, "
                                   "cloud to rectangle, ...), keeping their style and layer"));
    connect(m_convertAction, &QAction::triggered, this, &MarkupShapeController::showConvertMenu);

    m_drawingLineAction = new QAction(QIcon(":/pdfplugins/dimensiontool/drawing-line.svg"), tr("Measure &Drawing Line"), this);
    m_drawingLineAction->setObjectName("dimensiontool_DrawingLineAction");
    m_drawingLineAction->setToolTip(tr("Measures a line of the drawing by a single click (a curb, an edge of pavement or a property line drawn by CAD). "
                                       "A closed line is measured as an area, Shift + click measures its length."));
    m_drawingLineAction->setCheckable(true);

    m_drawingLineTool = new DrawingLineTool(widget->getDrawWidgetProxy(), m_drawingLineAction, this);
    widget->getToolManager()->addTool(m_drawingLineTool);
    connect(m_drawingLineTool, &DrawingLineTool::linePicked, this, [this](pdf::PDFInteger pageIndex, std::vector<QPointF> points, bool isArea)
    {
        if (!m_lineMeasurementFunction || !m_lineMeasurementFunction(pageIndex, points, isArea))
        {
            showStatusMessage(tr("The line cannot be measured."));
        }
    });

    widget->getDrawWidgetProxy()->registerDrawInterface(this);

    if (pdf::PDFWidgetAnnotationManager* annotationManager = widget->getAnnotationManager())
    {
        connect(annotationManager, &pdf::PDFWidgetAnnotationManager::selectionChanged, this, &MarkupShapeController::updateActions);
        connect(annotationManager, &pdf::PDFWidgetAnnotationManager::selectionContextMenuCreated, this, &MarkupShapeController::addContextMenuItems);
    }

    updateActions();
}

MarkupShapeController::~MarkupShapeController()
{
    if (m_widget)
    {
        m_widget->getDrawWidgetProxy()->unregisterDrawInterface(this);
    }
}

void MarkupShapeController::setDocument(const pdf::PDFModifiedDocument& document)
{
    m_document = document;
    updateActions();
}

void MarkupShapeController::setLineFunctions(LineMeasurementFunction measurementFunction, LineTextFunction textFunction)
{
    m_lineMeasurementFunction = std::move(measurementFunction);
    m_drawingLineTool->setTextFunction(std::move(textFunction));
}

void MarkupShapeController::updateActions()
{
    pdf::PDFWidgetAnnotationManager* annotationManager = m_widget ? m_widget->getAnnotationManager() : nullptr;
    const bool canModify = m_document && annotationManager && annotationManager->isModificationAllowed();
    const std::vector<pdf::PDFObjectReference> selection = canModify ? getShapeSelection() : std::vector<pdf::PDFObjectReference>();

    bool canRound = false;
    for (const pdf::PDFObjectReference& markup : selection)
    {
        canRound = canRound || pdf::PDFMarkupShapes::canRoundCorners(&m_document->getStorage(), markup);
    }

    m_offsetAction->setEnabled(!selection.empty());
    m_roundCornersAction->setEnabled(canRound);
    m_convertAction->setEnabled(!getAvailableTargets(selection).empty());
    m_drawingLineAction->setEnabled(m_document != nullptr);
}

void MarkupShapeController::showStatusMessage(const QString& text)
{
    if (QMainWindow* mainWindow = m_widget ? qobject_cast<QMainWindow*>(m_widget->window()) : nullptr)
    {
        mainWindow->statusBar()->showMessage(text, 8000);
    }
}

std::vector<pdf::PDFObjectReference> MarkupShapeController::getShapeSelection() const
{
    std::vector<pdf::PDFObjectReference> result;
    pdf::PDFWidgetAnnotationManager* annotationManager = m_widget ? m_widget->getAnnotationManager() : nullptr;
    if (!m_document || !annotationManager)
    {
        return result;
    }

    for (const pdf::PDFObjectReference& annotation : annotationManager->getSelectedAnnotations())
    {
        if (pdf::PDFMarkupShapes::getShape(&m_document->getStorage(), annotation).isValid())
        {
            result.push_back(annotation);
        }
    }

    return result;
}

std::vector<pdf::PDFMarkupShapes::Target> MarkupShapeController::getAvailableTargets(const std::vector<pdf::PDFObjectReference>& markups) const
{
    std::vector<pdf::PDFMarkupShapes::Target> result;
    if (!m_document)
    {
        return result;
    }

    for (const pdf::PDFObjectReference& markup : markups)
    {
        for (const pdf::PDFMarkupShapes::Target target : pdf::PDFMarkupShapes::getTargets(&m_document->getStorage(), markup))
        {
            if (std::find(result.cbegin(), result.cend(), target) == result.cend())
            {
                result.push_back(target);
            }
        }
    }

    std::sort(result.begin(), result.end());
    return result;
}

pdf::PDFInteger MarkupShapeController::getPageIndex(pdf::PDFObjectReference markup) const
{
    if (!m_document)
    {
        return -1;
    }

    const size_t pageIndex = m_document->getCatalog()->getPageIndexFromPageReference(pdf::PDFAnnotationManipulator::findAnnotationPage(&m_document->getStorage(), markup));
    return pageIndex == pdf::PDFCatalog::INVALID_PAGE_INDEX ? -1 : pdf::PDFInteger(pageIndex);
}

pdf::PDFReal MarkupShapeController::getPageDistance(pdf::PDFObjectReference markup, pdf::PDFReal realDistance) const
{
    const pdf::PDFMarkupShapes::Shape shape = pdf::PDFMarkupShapes::getShape(&m_document->getStorage(), markup);
    const pdf::PDFInteger pageIndex = getPageIndex(markup);
    if (!shape.isValid() || pageIndex < 0 || !m_scaleFunction)
    {
        return 0.0;
    }

    const ScaleInfo scale = m_scaleFunction(pageIndex, shape.points.front());
    return scale.realPerPageUnit > 0.0 ? realDistance / scale.realPerPageUnit : 0.0;
}

bool MarkupShapeController::finishModification(pdf::PDFDocumentModifier& modifier, const std::vector<pdf::PDFObjectReference>& selection)
{
    if (!modifier.finalize())
    {
        return false;
    }

    Q_EMIT m_widget->getToolManager()->documentModified(pdf::PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));

    if (pdf::PDFWidgetAnnotationManager* annotationManager = m_widget->getAnnotationManager())
    {
        annotationManager->setSelectedAnnotations(selection);
    }

    return true;
}

size_t MarkupShapeController::offsetMarkups(const std::vector<pdf::PDFObjectReference>& markups, pdf::PDFReal realDistance, pdf::PDFMarkupShapes::OffsetSide side)
{
    if (!m_document || markups.empty() || !(realDistance > 0.0))
    {
        return 0;
    }

    pdf::PDFDocumentModifier modifier(m_document);
    modifier.markAnnotationsChanged();

    std::vector<pdf::PDFObjectReference> copies;
    for (const pdf::PDFObjectReference& markup : markups)
    {
        const pdf::PDFReal distance = getPageDistance(markup, realDistance);
        if (distance > 0.0)
        {
            const std::vector<pdf::PDFObjectReference> markupCopies = pdf::PDFMarkupShapes::createOffsetCopies(modifier.getBuilder(), markup, distance, side);
            copies.insert(copies.end(), markupCopies.cbegin(), markupCopies.cend());
        }
    }

    if (copies.empty() || !finishModification(modifier, copies))
    {
        return 0;
    }

    return copies.size();
}

size_t MarkupShapeController::roundCornersOfMarkups(const std::vector<pdf::PDFObjectReference>& markups, pdf::PDFReal realRadius)
{
    if (!m_document || markups.empty() || !(realRadius > 0.0))
    {
        return 0;
    }

    pdf::PDFDocumentModifier modifier(m_document);
    modifier.markAnnotationsChanged();

    std::vector<pdf::PDFObjectReference> modified;
    for (const pdf::PDFObjectReference& markup : markups)
    {
        const pdf::PDFReal radius = getPageDistance(markup, realRadius);
        if (radius > 0.0 && pdf::PDFMarkupShapes::roundCorners(modifier.getBuilder(), markup, radius))
        {
            modified.push_back(markup);
        }
    }

    if (modified.empty() || !finishModification(modifier, modified))
    {
        return 0;
    }

    return modified.size();
}

size_t MarkupShapeController::convertMarkups(const std::vector<pdf::PDFObjectReference>& markups, pdf::PDFMarkupShapes::Target target)
{
    if (!m_document || markups.empty())
    {
        return 0;
    }

    pdf::PDFDocumentModifier modifier(m_document);
    modifier.markAnnotationsChanged();

    std::vector<pdf::PDFObjectReference> converted;
    for (const pdf::PDFObjectReference& markup : markups)
    {
        const pdf::PDFInteger pageIndex = getPageIndex(markup);
        pdf::PDFMarkupShapes::MeasurementFunction measurementFunction;
        if (m_measurementFunction && pageIndex >= 0)
        {
            measurementFunction = [this, pageIndex](pdf::PDFMarkupShapes::Target measuredTarget, const std::vector<QPointF>& points)
            {
                return m_measurementFunction(pageIndex, measuredTarget, points);
            };
        }

        if (pdf::PDFMarkupShapes::convert(modifier.getBuilder(), markup, target, measurementFunction, m_genericSubjects))
        {
            converted.push_back(markup);
        }
    }

    if (converted.empty() || !finishModification(modifier, converted))
    {
        return 0;
    }

    return converted.size();
}

void MarkupShapeController::setPreview(std::map<pdf::PDFInteger, std::vector<QPolygonF>> preview)
{
    m_preview = std::move(preview);
    if (m_widget)
    {
        m_widget->getDrawWidget()->getWidget()->update();
    }
}

void MarkupShapeController::offsetSelection()
{
    const std::vector<pdf::PDFObjectReference> selection = getShapeSelection();
    if (!m_document || !m_widget || !m_widget->getAnnotationManager()->isModificationAllowed())
    {
        return;
    }

    if (selection.empty())
    {
        QMessageBox::information(m_widget, tr("Offset"), tr("Select a line, polyline, polygon or rectangle first, then choose Offset."));
        return;
    }

    bool hasOpenShapes = false;
    bool hasClosedShapes = false;
    for (const pdf::PDFObjectReference& markup : selection)
    {
        const bool isClosed = pdf::PDFMarkupShapes::getShape(&m_document->getStorage(), markup).isClosed;
        hasOpenShapes = hasOpenShapes || !isClosed;
        hasClosedShapes = hasClosedShapes || isClosed;
    }

    const pdf::PDFMarkupShapes::Shape firstShape = pdf::PDFMarkupShapes::getShape(&m_document->getStorage(), selection.front());
    const ScaleInfo scale = m_scaleFunction(getPageIndex(selection.front()), firstShape.points.front());

    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("MarkupShapes");
    const pdf::PDFReal lastDistance = settings.value("offsetDistance", 5.0).toDouble();
    const pdf::PDFMarkupShapes::OffsetSide lastSide = pdf::PDFMarkupShapes::OffsetSide(qBound(0, settings.value("offsetSide", 0).toInt(), 2));

    MarkupShapeDialog dialog(MarkupShapeDialog::Mode::Offset, lastDistance, lastSide, hasOpenShapes, hasClosedShapes, scale.unitSymbol, scale.scaleText, m_widget);

    auto updatePreview = [&]()
    {
        std::map<pdf::PDFInteger, std::vector<QPolygonF>> preview;
        size_t count = 0;
        for (const pdf::PDFObjectReference& markup : selection)
        {
            const pdf::PDFReal distance = getPageDistance(markup, dialog.getDistance());
            const pdf::PDFMarkupShapes::Shape shape = pdf::PDFMarkupShapes::getShape(&m_document->getStorage(), markup);
            std::vector<QPolygonF> shapes = pdf::PDFMarkupShapes::getOffsetShapes(shape, distance, dialog.getSide());
            if (shape.isClosed)
            {
                for (QPolygonF& polygon : shapes)
                {
                    polygon << polygon.front();
                }
            }

            count += shapes.size();
            std::vector<QPolygonF>& pagePreview = preview[getPageIndex(markup)];
            pagePreview.insert(pagePreview.end(), shapes.cbegin(), shapes.cend());
        }

        setPreview(std::move(preview));
        dialog.setSummary(count > 0 ? tr("%n offset copies will be created.", nullptr, int(count))
                                    : tr("The distance is too large, the shape vanishes."), count > 0);
    };

    connect(&dialog, &MarkupShapeDialog::settingsChanged, &dialog, updatePreview);
    updatePreview();

    const int result = dialog.exec();
    setPreview({ });

    if (result != QDialog::Accepted)
    {
        return;
    }

    settings.setValue("offsetDistance", dialog.getDistance());
    settings.setValue("offsetSide", int(dialog.getSide()));

    const size_t count = offsetMarkups(selection, dialog.getDistance(), dialog.getSide());
    showStatusMessage(count > 0 ? tr("%n offset copies created (Ctrl+Z undoes them).", nullptr, int(count)) : tr("No offset copy was created."));
}

void MarkupShapeController::roundCornersSelection()
{
    if (!m_document || !m_widget || !m_widget->getAnnotationManager()->isModificationAllowed())
    {
        return;
    }

    std::vector<pdf::PDFObjectReference> selection;
    for (const pdf::PDFObjectReference& markup : getShapeSelection())
    {
        if (pdf::PDFMarkupShapes::canRoundCorners(&m_document->getStorage(), markup))
        {
            selection.push_back(markup);
        }
    }

    if (selection.empty())
    {
        QMessageBox::information(m_widget, tr("Round Corners"), tr("Select a polygon, polyline or rectangle first, then choose Round Corners."));
        return;
    }

    const pdf::PDFMarkupShapes::Shape firstShape = pdf::PDFMarkupShapes::getShape(&m_document->getStorage(), selection.front());
    const ScaleInfo scale = m_scaleFunction(getPageIndex(selection.front()), firstShape.points.front());

    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("MarkupShapes");
    const pdf::PDFReal lastRadius = settings.value("cornerRadius", 5.0).toDouble();

    MarkupShapeDialog dialog(MarkupShapeDialog::Mode::RoundCorners, lastRadius, pdf::PDFMarkupShapes::OffsetSide::Left, false, false, scale.unitSymbol, scale.scaleText, m_widget);

    auto updatePreview = [&]()
    {
        std::map<pdf::PDFInteger, std::vector<QPolygonF>> preview;
        for (const pdf::PDFObjectReference& markup : selection)
        {
            const pdf::PDFReal radius = getPageDistance(markup, dialog.getDistance());
            const pdf::PDFMarkupShapes::Shape shape = pdf::PDFMarkupShapes::getShape(&m_document->getStorage(), markup);
            const std::vector<QPointF> points = pdf::PDFMarkupShapes::roundCorners(shape.points, shape.isClosed, radius);
            QPolygonF polygon(QList<QPointF>(points.cbegin(), points.cend()));
            if (shape.isClosed && !polygon.isEmpty())
            {
                polygon << polygon.front();
            }
            preview[getPageIndex(markup)].push_back(polygon);
        }

        setPreview(std::move(preview));
        dialog.setSummary(tr("Corners of %n markups will be rounded. A corner with short sides gets a smaller radius.", nullptr, int(selection.size())), true);
    };

    connect(&dialog, &MarkupShapeDialog::settingsChanged, &dialog, updatePreview);
    updatePreview();

    const int result = dialog.exec();
    setPreview({ });

    if (result != QDialog::Accepted)
    {
        return;
    }

    settings.setValue("cornerRadius", dialog.getDistance());

    const size_t count = roundCornersOfMarkups(selection, dialog.getDistance());
    showStatusMessage(count > 0 ? tr("Corners of %n markups rounded (Ctrl+Z undoes it).", nullptr, int(count)) : tr("No corner was rounded."));
}

bool MarkupShapeController::fillConvertMenu(QMenu* menu)
{
    const std::vector<pdf::PDFObjectReference> selection = getShapeSelection();
    const std::vector<pdf::PDFMarkupShapes::Target> targets = getAvailableTargets(selection);
    const bool canModify = m_widget && m_widget->getAnnotationManager()->isModificationAllowed();

    for (const pdf::PDFMarkupShapes::Target target : targets)
    {
        QAction* action = menu->addAction(QCoreApplication::translate("pdf::PDFMarkupShapes", pdf::PDFMarkupShapes::getTargetName(target)));
        action->setObjectName(QString("convertTo_%1").arg(int(target)));
        action->setEnabled(canModify);
        connect(action, &QAction::triggered, this, [this, selection, target]()
        {
            const size_t count = convertMarkups(selection, target);
            showStatusMessage(count > 0 ? tr("%n markups converted (Ctrl+Z undoes it).", nullptr, int(count)) : tr("No markup was converted."));
        });
    }

    return !targets.empty();
}

void MarkupShapeController::showConvertMenu()
{
    if (!m_widget)
    {
        return;
    }

    QMenu menu(m_widget);
    menu.setObjectName("convertMenu");
    if (!fillConvertMenu(&menu))
    {
        QMessageBox::information(m_widget, tr("Convert To"), tr("Select a line, polyline, polygon, rectangle or cloud first, then choose Convert To."));
        return;
    }

    menu.exec(QCursor::pos());
}

void MarkupShapeController::addContextMenuItems(QMenu* menu)
{
    const std::vector<pdf::PDFObjectReference> selection = getShapeSelection();
    if (selection.empty())
    {
        return;
    }

    menu->addAction(m_offsetAction);
    if (m_roundCornersAction->isEnabled())
    {
        menu->addAction(m_roundCornersAction);
    }

    QMenu* convertMenu = menu->addMenu(tr("Convert To"));
    convertMenu->setObjectName("convertMenu");
    if (!fillConvertMenu(convertMenu))
    {
        convertMenu->menuAction()->setEnabled(false);
    }
}

void MarkupShapeController::drawPage(QPainter* painter,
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

    auto it = m_preview.find(pageIndex);
    if (it == m_preview.cend())
    {
        return;
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    QPen pen(convertor.convert(QColor(224, 90, 43), false, true));
    pen.setWidthF(qMax(2.0, pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 2.0)));
    pen.setStyle(Qt::DashLine);
    pen.setCosmetic(true);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);

    for (const QPolygonF& polygon : it->second)
    {
        painter->drawPolyline(pagePointToDevicePointMatrix.map(polygon));
    }

    painter->restore();
}

}   // namespace pdfplugin
