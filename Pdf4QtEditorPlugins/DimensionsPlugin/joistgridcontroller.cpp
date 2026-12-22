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

#include "joistgridcontroller.h"

#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfdocumentbuilder.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdflengthentry.h"
#include "pdfmarkupshapes.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgettool.h"
#include "pdfwidgetutils.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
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

JoistGridDialog::JoistGridDialog(pdf::PDFMarkupLayout::Type type, const QString& unitSymbol, const QString& scaleText, QWidget* parent) :
    BaseClass(parent),
    m_unitSymbol(unitSymbol),
    m_typeComboBox(nullptr),
    m_spacingEdit(nullptr),
    m_spacing2Label(nullptr),
    m_spacing2Edit(nullptr),
    m_directionComboBox(nullptr),
    m_angleSpinBox(nullptr),
    m_edgesCheckBox(nullptr),
    m_subjectEdit(nullptr),
    m_summaryLabel(nullptr),
    m_okButton(nullptr)
{
    setWindowTitle(tr("Joists and Grid"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    QFormLayout* formLayout = new QFormLayout();
    layout->addLayout(formLayout);

    m_typeComboBox = new QComboBox(this);
    m_typeComboBox->setObjectName("typeComboBox");
    m_typeComboBox->addItem(tr("Joists - parallel members at a spacing"), int(pdf::PDFMarkupLayout::Type::Joists));
    m_typeComboBox->addItem(tr("Grid - members in both directions and tiles"), int(pdf::PDFMarkupLayout::Type::Grid));
    formLayout->addRow(tr("Layout:"), m_typeComboBox);

    const QString lengthHint = tr("A length, for example 16\", 1'-4\", 2 ft or 0.4 m (a number alone is in %1)").arg(unitSymbol);
    m_spacingEdit = new QLineEdit(this);
    m_spacingEdit->setObjectName("spacingEdit");
    m_spacingEdit->setToolTip(lengthHint);
    formLayout->addRow(tr("Spacing (on center):"), m_spacingEdit);

    m_spacing2Edit = new QLineEdit(this);
    m_spacing2Edit->setObjectName("spacing2Edit");
    m_spacing2Edit->setToolTip(lengthHint);
    m_spacing2Edit->setPlaceholderText(tr("The same as the spacing"));
    m_spacing2Label = new QLabel(tr("Cross spacing:"), this);
    formLayout->addRow(m_spacing2Label, m_spacing2Edit);

    m_directionComboBox = new QComboBox(this);
    m_directionComboBox->setObjectName("directionComboBox");
    m_directionComboBox->addItem(tr("Across the longest side (spanning the short way)"), int(pdf::PDFMarkupLayout::Direction::AcrossLongestSide));
    m_directionComboBox->addItem(tr("Along the longest side"), int(pdf::PDFMarkupLayout::Direction::AlongLongestSide));
    m_directionComboBox->addItem(tr("At an angle"), int(pdf::PDFMarkupLayout::Direction::Angle));
    formLayout->addRow(tr("Members run:"), m_directionComboBox);

    m_angleSpinBox = new QDoubleSpinBox(this);
    m_angleSpinBox->setObjectName("angleSpinBox");
    m_angleSpinBox->setRange(0.0, 179.99);
    m_angleSpinBox->setDecimals(2);
    m_angleSpinBox->setSuffix(tr("°"));
    m_angleSpinBox->setToolTip(tr("0° = horizontal on the page, 90° = vertical"));
    formLayout->addRow(tr("Angle:"), m_angleSpinBox);

    m_edgesCheckBox = new QCheckBox(tr("Members at both edges of the area"), this);
    m_edgesCheckBox->setObjectName("edgesCheckBox");
    m_edgesCheckBox->setToolTip(tr("The first and the last member lie on the edges (rim joists, wall angles). Off: members only at the spacing inside of the area."));
    formLayout->addRow(QString(), m_edgesCheckBox);

    m_subjectEdit = new QLineEdit(this);
    m_subjectEdit->setObjectName("subjectEdit");
    m_subjectEdit->setPlaceholderText(tr("Automatic, for example Joists 16 in O.C."));
    m_subjectEdit->setToolTip(tr("Label of the layout in the takeoff (a takeoff item can be assigned to it later too)"));
    formLayout->addRow(tr("Label:"), m_subjectEdit);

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

    loadSettings();
    setType(type);
    updateWidgets();

    connect(m_typeComboBox, &QComboBox::currentIndexChanged, this, [this]() { updateWidgets(); Q_EMIT settingsChanged(); });
    connect(m_spacingEdit, &QLineEdit::textChanged, this, &JoistGridDialog::settingsChanged);
    connect(m_spacing2Edit, &QLineEdit::textChanged, this, &JoistGridDialog::settingsChanged);
    connect(m_directionComboBox, &QComboBox::currentIndexChanged, this, [this]() { updateWidgets(); Q_EMIT settingsChanged(); });
    connect(m_angleSpinBox, &QDoubleSpinBox::valueChanged, this, &JoistGridDialog::settingsChanged);
    connect(m_edgesCheckBox, &QCheckBox::toggled, this, &JoistGridDialog::settingsChanged);

    setMinimumWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, 420));
}

pdf::PDFMarkupLayout::Type JoistGridDialog::getType() const
{
    return pdf::PDFMarkupLayout::Type(m_typeComboBox->currentData().toInt());
}

void JoistGridDialog::setType(pdf::PDFMarkupLayout::Type type)
{
    m_typeComboBox->setCurrentIndex(qMax(0, m_typeComboBox->findData(int(type))));
}

pdf::PDFReal JoistGridDialog::getSpacing() const
{
    const std::optional<pdf::PDFReal> spacing = pdf::PDFLengthEntry::parseLength(m_spacingEdit->text(), m_unitSymbol);
    return spacing && *spacing > 0.0 ? *spacing : 0.0;
}

pdf::PDFReal JoistGridDialog::getSpacing2() const
{
    if (m_spacing2Edit->text().trimmed().isEmpty())
    {
        return getSpacing();
    }

    const std::optional<pdf::PDFReal> spacing = pdf::PDFLengthEntry::parseLength(m_spacing2Edit->text(), m_unitSymbol);
    return spacing && *spacing > 0.0 ? *spacing : 0.0;
}

pdf::PDFMarkupLayout::Direction JoistGridDialog::getDirection() const
{
    return pdf::PDFMarkupLayout::Direction(m_directionComboBox->currentData().toInt());
}

pdf::PDFReal JoistGridDialog::getAngle() const
{
    return m_angleSpinBox->value();
}

bool JoistGridDialog::isMembersAtEdges() const
{
    return m_edgesCheckBox->isChecked();
}

QString JoistGridDialog::getSubject() const
{
    return m_subjectEdit->text().trimmed();
}

void JoistGridDialog::setSummary(const QString& text, bool isValid)
{
    m_summaryLabel->setText(text);
    m_okButton->setEnabled(isValid);
}

void JoistGridDialog::updateWidgets()
{
    const bool isGrid = getType() == pdf::PDFMarkupLayout::Type::Grid;
    m_spacing2Label->setVisible(isGrid);
    m_spacing2Edit->setVisible(isGrid);
    m_angleSpinBox->setEnabled(getDirection() == pdf::PDFMarkupLayout::Direction::Angle);
}

void JoistGridDialog::loadSettings()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("JoistGrid");
    const bool isMetric = m_unitSymbol == QLatin1String("m") || m_unitSymbol == QLatin1String("cm") || m_unitSymbol == QLatin1String("mm");
    m_spacingEdit->setText(settings.value(QString("spacing_%1").arg(m_unitSymbol), isMetric ? QStringLiteral("0.4 m") : QStringLiteral("16\"")).toString());
    m_spacing2Edit->setText(settings.value(QString("spacing2_%1").arg(m_unitSymbol), QString()).toString());
    m_directionComboBox->setCurrentIndex(qMax(0, m_directionComboBox->findData(settings.value("direction", int(pdf::PDFMarkupLayout::Direction::AcrossLongestSide)).toInt())));
    m_angleSpinBox->setValue(settings.value("angle", 0.0).toDouble());
    m_edgesCheckBox->setChecked(settings.value("edges", true).toBool());
}

void JoistGridDialog::saveSettings() const
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("JoistGrid");
    settings.setValue(QString("spacing_%1").arg(m_unitSymbol), m_spacingEdit->text().trimmed());
    settings.setValue(QString("spacing2_%1").arg(m_unitSymbol), m_spacing2Edit->text().trimmed());
    settings.setValue("direction", int(getDirection()));
    settings.setValue("angle", getAngle());
    settings.setValue("edges", isMembersAtEdges());
}

JoistGridController::JoistGridController(pdf::PDFWidget* widget, ScaleFunction scaleFunction, QObject* parent) :
    BaseClass(parent),
    m_widget(widget),
    m_scaleFunction(std::move(scaleFunction)),
    m_joistsAction(nullptr),
    m_gridAction(nullptr)
{
    m_joistsAction = new QAction(QIcon(":/pdfplugins/dimensiontool/joists.svg"), tr("&Joists..."), this);
    m_joistsAction->setObjectName("dimensiontool_JoistsAction");
    m_joistsAction->setToolTip(tr("Lays joists, rafters, studs or rebar across the selected areas at a spacing (16\" O.C.) at the scale of the sheet; "
                                  "the count and the total length of the members go to the takeoff"));
    connect(m_joistsAction, &QAction::triggered, this, [this]() { layoutSelection(pdf::PDFMarkupLayout::Type::Joists); });

    m_gridAction = new QAction(QIcon(":/pdfplugins/dimensiontool/grid.svg"), tr("&Grid..."), this);
    m_gridAction->setObjectName("dimensiontool_GridAction");
    m_gridAction->setToolTip(tr("Lays a grid over the selected areas (ceiling grid 2 x 4, paving joints, a layout grid); "
                                "the count and the length of the members and the count of the tiles go to the takeoff"));
    connect(m_gridAction, &QAction::triggered, this, [this]() { layoutSelection(pdf::PDFMarkupLayout::Type::Grid); });

    widget->getDrawWidgetProxy()->registerDrawInterface(this);

    if (pdf::PDFWidgetAnnotationManager* annotationManager = widget->getAnnotationManager())
    {
        connect(annotationManager, &pdf::PDFWidgetAnnotationManager::selectionChanged, this, &JoistGridController::updateActions);
        connect(annotationManager, &pdf::PDFWidgetAnnotationManager::selectionContextMenuCreated, this, &JoistGridController::addContextMenuItems);
    }

    updateActions();
}

JoistGridController::~JoistGridController()
{
    if (m_widget)
    {
        m_widget->getDrawWidgetProxy()->unregisterDrawInterface(this);
    }
}

void JoistGridController::setDocument(const pdf::PDFModifiedDocument& document)
{
    m_document = document;
    updateActions();
}

void JoistGridController::updateActions()
{
    // The actions stay enabled with a document, so a click without a selection explains, what to select
    const bool hasDocument = m_document != nullptr;
    m_joistsAction->setEnabled(hasDocument);
    m_gridAction->setEnabled(hasDocument);
}

void JoistGridController::showStatusMessage(const QString& text)
{
    if (QMainWindow* mainWindow = m_widget ? qobject_cast<QMainWindow*>(m_widget->window()) : nullptr)
    {
        mainWindow->statusBar()->showMessage(text, 8000);
    }
}

void JoistGridController::setPreview(std::map<pdf::PDFInteger, std::vector<QLineF>> preview)
{
    m_preview = std::move(preview);
    if (m_widget)
    {
        m_widget->getDrawWidget()->getWidget()->update();
    }
}

pdf::PDFInteger JoistGridController::getPageIndex(pdf::PDFObjectReference markup) const
{
    if (!m_document)
    {
        return -1;
    }

    const size_t pageIndex = m_document->getCatalog()->getPageIndexFromPageReference(pdf::PDFAnnotationManipulator::findAnnotationPage(&m_document->getStorage(), markup));
    return pageIndex == pdf::PDFCatalog::INVALID_PAGE_INDEX ? -1 : pdf::PDFInteger(pageIndex);
}

bool JoistGridController::getArea(pdf::PDFObjectReference markup, QPolygonF& outline, std::vector<QPolygonF>& cutouts) const
{
    outline.clear();
    cutouts.clear();
    if (!m_document)
    {
        return false;
    }

    const pdf::PDFMarkupShapes::Shape shape = pdf::PDFMarkupShapes::getShape(&m_document->getStorage(), markup);
    if (!shape.isValid() || !shape.isClosed)
    {
        return false;
    }

    outline = QPolygonF(QList<QPointF>(shape.points.cbegin(), shape.points.cend()));

    // Cutouts of an area measurement (doors, islands)
    pdf::PDFAnnotationPtr annotation = pdf::PDFAnnotation::parse(&m_document->getStorage(), markup);
    if (const pdf::PDFPolygonalGeometryAnnotation* polygon = dynamic_cast<const pdf::PDFPolygonalGeometryAnnotation*>(annotation.data()))
    {
        for (const std::vector<QPointF>& cutout : polygon->getCutouts())
        {
            cutouts.emplace_back(QList<QPointF>(cutout.cbegin(), cutout.cend()));
        }
    }

    return true;
}

std::vector<pdf::PDFObjectReference> JoistGridController::getAreaSelection() const
{
    std::vector<pdf::PDFObjectReference> result;
    pdf::PDFWidgetAnnotationManager* annotationManager = m_widget ? m_widget->getAnnotationManager() : nullptr;
    if (!m_document || !annotationManager)
    {
        return result;
    }

    for (const pdf::PDFObjectReference& annotation : annotationManager->getSelectedAnnotations())
    {
        QPolygonF outline;
        std::vector<QPolygonF> cutouts;
        if (getArea(annotation, outline, cutouts))
        {
            result.push_back(annotation);
        }
    }

    return result;
}

JoistGridController::ScaleInfo JoistGridController::getScale(pdf::PDFObjectReference markup) const
{
    QPolygonF outline;
    std::vector<QPolygonF> cutouts;
    const pdf::PDFInteger pageIndex = getPageIndex(markup);
    if (!m_scaleFunction || pageIndex < 0 || !getArea(markup, outline, cutouts))
    {
        return ScaleInfo();
    }
    return m_scaleFunction(pageIndex, outline.boundingRect().center());
}

pdf::PDFMarkupLayout::Result JoistGridController::computeLayout(pdf::PDFObjectReference markup, const pdf::PDFMarkupLayout::Settings& realSettings) const
{
    QPolygonF outline;
    std::vector<QPolygonF> cutouts;
    const ScaleInfo scale = getScale(markup);
    if (!(scale.realPerPageUnit > 0.0) || !getArea(markup, outline, cutouts))
    {
        return pdf::PDFMarkupLayout::Result();
    }

    pdf::PDFMarkupLayout::Settings settings = realSettings;
    settings.spacing = realSettings.spacing / scale.realPerPageUnit;
    settings.spacing2 = realSettings.spacing2 / scale.realPerPageUnit;
    return pdf::PDFMarkupLayout::compute(outline, cutouts, settings);
}

std::vector<pdf::PDFObjectReference> JoistGridController::createLayouts(const std::vector<pdf::PDFObjectReference>& markups,
                                                                        const pdf::PDFMarkupLayout::Settings& realSettings,
                                                                        const QString& subject)
{
    std::vector<pdf::PDFObjectReference> created;
    if (!m_document || !m_widget || markups.empty() || !(realSettings.spacing > 0.0))
    {
        return created;
    }

    pdf::PDFDocumentModifier modifier(m_document);
    modifier.markAnnotationsChanged();

    for (const pdf::PDFObjectReference& markup : markups)
    {
        const pdf::PDFMarkupLayout::Result result = computeLayout(markup, realSettings);
        const ScaleInfo scale = getScale(markup);
        const pdf::PDFInteger pageIndex = getPageIndex(markup);
        if (!result.isValid() || pageIndex < 0)
        {
            continue;
        }

        pdf::PDFMarkupLayout::Settings pageSettings = realSettings;
        pageSettings.spacing = realSettings.spacing / scale.realPerPageUnit;
        pageSettings.spacing2 = realSettings.spacing2 / scale.realPerPageUnit;

        // Members are drawn in the color of the area
        QColor color(Qt::darkCyan);
        QString author;
        if (pdf::PDFAnnotationPtr annotation = pdf::PDFAnnotation::parse(&m_document->getStorage(), markup))
        {
            const QColor areaColor = pdf::PDFAnnotation::getFillColorFromAnnotationColor(annotation->getColor(), 1.0);
            if (areaColor.isValid())
            {
                color = areaColor;
            }
            if (const pdf::PDFMarkupAnnotation* markupAnnotation = annotation->asMarkupAnnotation())
            {
                author = markupAnnotation->getWindowTitle();
            }
        }

        const pdf::PDFObjectReference page = m_document->getCatalog()->getPage(size_t(pageIndex))->getPageReference();
        const pdf::PDFObjectReference layout = pdf::PDFMarkupLayout::createAnnotation(modifier.getBuilder(), page, result, pageSettings, scale.realPerPageUnit,
                                                                                      scale.unitSymbol, color, 1.0, author, subject);
        if (layout.isValid())
        {
            created.push_back(layout);
        }
    }

    if (created.empty() || !modifier.finalize())
    {
        return { };
    }

    Q_EMIT m_widget->getToolManager()->documentModified(pdf::PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    if (pdf::PDFWidgetAnnotationManager* annotationManager = m_widget->getAnnotationManager())
    {
        annotationManager->setSelectedAnnotations(created);
    }
    return created;
}

void JoistGridController::layoutSelection(pdf::PDFMarkupLayout::Type type)
{
    if (!m_document || !m_widget || !m_widget->getAnnotationManager()->isModificationAllowed())
    {
        return;
    }

    const std::vector<pdf::PDFObjectReference> selection = getAreaSelection();
    if (selection.empty())
    {
        QMessageBox::information(m_widget, type == pdf::PDFMarkupLayout::Type::Grid ? tr("Grid") : tr("Joists"),
                                 tr("Select an area first (an area measurement, a polygon or a rectangle - draw it with Area, "
                                    "Rectangle Area or Dynamic Fill), then choose %1.").arg(type == pdf::PDFMarkupLayout::Type::Grid ? tr("Grid") : tr("Joists")));
        return;
    }

    const ScaleInfo scale = getScale(selection.front());
    JoistGridDialog dialog(type, scale.unitSymbol, scale.scaleText, m_widget);

    auto getSettings = [&dialog]()
    {
        pdf::PDFMarkupLayout::Settings settings;
        settings.type = dialog.getType();
        settings.direction = dialog.getDirection();
        settings.angle = dialog.getAngle();
        settings.spacing = dialog.getSpacing();
        settings.spacing2 = settings.type == pdf::PDFMarkupLayout::Type::Grid ? dialog.getSpacing2() : 0.0;
        settings.membersAtEdges = dialog.isMembersAtEdges();
        return settings;
    };

    auto updatePreview = [&]()
    {
        const pdf::PDFMarkupLayout::Settings settings = getSettings();
        std::map<pdf::PDFInteger, std::vector<QLineF>> preview;
        int members = 0;
        int tiles = 0;
        pdf::PDFReal length = 0.0;
        int areas = 0;

        if (settings.spacing > 0.0 && (settings.type != pdf::PDFMarkupLayout::Type::Grid || settings.spacing2 > 0.0))
        {
            for (const pdf::PDFObjectReference& markup : selection)
            {
                const pdf::PDFMarkupLayout::Result result = computeLayout(markup, settings);
                if (!result.isValid())
                {
                    continue;
                }

                ++areas;
                members += result.getMemberCount();
                tiles += result.tiles;
                length += (result.length + result.crossLength) * getScale(markup).realPerPageUnit;
                std::vector<QLineF>& lines = preview[getPageIndex(markup)];
                lines.insert(lines.end(), result.members.cbegin(), result.members.cend());
                lines.insert(lines.end(), result.crossMembers.cbegin(), result.crossMembers.cend());
            }
        }

        setPreview(std::move(preview));
        if (!(settings.spacing > 0.0) || (settings.type == pdf::PDFMarkupLayout::Type::Grid && !(settings.spacing2 > 0.0)))
        {
            dialog.setSummary(tr("Type the spacing as a length, for example 16\", 1'-4\" or 0.4 m."), false);
        }
        else if (areas == 0)
        {
            dialog.setSummary(tr("The spacing is too small for the area (at most %1 members).").arg(pdf::PDFMarkupLayout::MAXIMAL_MEMBERS), false);
        }
        else
        {
            QString text = pdf::PDFMarkupLayout::getSummaryText(settings.type, members, length, tiles, scale.unitSymbol);
            if (selection.size() > 1)
            {
                text = tr("%1 (%n areas)", nullptr, areas).arg(text);
            }
            dialog.setSummary(text, true);
        }
    };

    connect(&dialog, &JoistGridDialog::settingsChanged, &dialog, updatePreview);
    updatePreview();

    const int dialogResult = dialog.exec();
    setPreview({ });
    if (dialogResult != QDialog::Accepted)
    {
        return;
    }

    dialog.saveSettings();
    const std::vector<pdf::PDFObjectReference> created = createLayouts(selection, getSettings(), dialog.getSubject());
    showStatusMessage(!created.empty() ? tr("%n layouts created (Ctrl+Z undoes them).", nullptr, int(created.size())) : tr("No layout was created."));
}

void JoistGridController::addContextMenuItems(QMenu* menu)
{
    if (getAreaSelection().empty())
    {
        return;
    }

    menu->addAction(m_joistsAction);
    menu->addAction(m_gridAction);
}

void JoistGridController::drawPage(QPainter* painter,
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
    pen.setWidthF(qMax(1.5, pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 1.5)));
    pen.setCosmetic(true);
    painter->setPen(pen);

    for (const QLineF& line : it->second)
    {
        painter->drawLine(pagePointToDevicePointMatrix.map(line));
    }

    painter->restore();
}

}   // namespace pdfplugin
