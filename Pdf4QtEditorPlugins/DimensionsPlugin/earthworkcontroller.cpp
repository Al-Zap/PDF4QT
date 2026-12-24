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

#include "earthworkcontroller.h"
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfdocumentbuilder.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfmarkuplayout.h"
#include "pdfmarkupshapes.h"
#include "pdfspaces.h"
#include "pdftakeoffitems.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgettool.h"
#include "pdfwidgetutils.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QHBoxLayout>
#include <QMainWindow>
#include <QMessageBox>
#include <QStatusBar>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>

namespace pdfplugin
{

/// Columns of the table of the markups of the earthwork dialog
class EarthworkDialogHelper
{
public:
    EarthworkDialogHelper() = delete;

    enum Column
    {
        NameColumn,
        RoleColumn,
        ElevationColumn,
        ColumnCount
    };

    static QString getRoleName(EarthworkMarkup::Role role)
    {
        switch (role)
        {
            case EarthworkMarkup::Role::SiteArea:
                return EarthworkDialog::tr("Site area");
            case EarthworkMarkup::Role::Existing:
                return EarthworkDialog::tr("Existing grade");
            case EarthworkMarkup::Role::Proposed:
                return EarthworkDialog::tr("Proposed grade");
            default:
                return EarthworkDialog::tr("Not used");
        }
    }

    /// Lines of the subpaths of the path, curves are approximated by short lines
    static std::vector<std::vector<QPointF>> getLines(const QPainterPath& path)
    {
        // The curves are flattened in a finer scale than the points of the page
        constexpr qreal SCALE = 4.0;
        std::vector<std::vector<QPointF>> lines;
        for (const QPolygonF& polygon : path.toSubpathPolygons(QTransform::fromScale(SCALE, SCALE)))
        {
            std::vector<QPointF> line;
            for (const QPointF& point : polygon)
            {
                const QPointF pagePoint = point / SCALE;
                if (line.empty() || line.back() != pagePoint)
                {
                    line.push_back(pagePoint);
                }
            }
            if (line.size() > 1)
            {
                lines.push_back(std::move(line));
            }
        }
        return lines;
    }

    /// Elevation typed by the user: a number of the locale or with a decimal point or
    /// a decimal comma, also with the unit (102.5 ft)
    static bool parseElevation(const QString& text, const QString& unit, pdf::PDFReal& elevation)
    {
        bool ok = false;
        elevation = QLocale().toDouble(text, &ok);
        if (!ok)
        {
            elevation = text.toDouble(&ok);
        }
        if (!ok)
        {
            static const QRegularExpression expression(QStringLiteral("^([-+]?\\d+(?:[.,]\\d+)?)\\s*(.*)$"));
            const QRegularExpressionMatch match = expression.match(text);
            const QString suffix = match.captured(2);
            const bool isUnit = suffix.isEmpty() || suffix == QLatin1String("'") || suffix.compare(unit, Qt::CaseInsensitive) == 0 ||
                                QStringList({ "ft", "ft.", "feet", "m", "m." }).contains(suffix, Qt::CaseInsensitive);
            if (match.hasMatch() && isUnit)
            {
                elevation = match.captured(1).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
            }
        }
        return ok && std::isfinite(elevation);
    }

    static pdf::PDFReal getPolygonArea(const std::vector<QPointF>& points)
    {
        pdf::PDFReal area = 0.0;
        for (size_t i = 0; i < points.size(); ++i)
        {
            const QPointF& a = points[i];
            const QPointF& b = points[(i + 1) % points.size()];
            area += a.x() * b.y() - b.x() * a.y();
        }
        return std::abs(area) * 0.5;
    }
};

EarthworkDialog::EarthworkDialog(std::vector<EarthworkMarkup> markups, const pdf::PDFEarthworkSettings& settings,
                                 pdf::PDFReal realPerPageUnit, const QString& unit, const QString& scaleText, QWidget* parent) :
    BaseClass(parent),
    m_markups(std::move(markups)),
    m_realPerPageUnit(realPerPageUnit),
    m_unit(unit)
{
    setWindowTitle(tr("Earthwork Cut and Fill"));

    QLabel* helpLabel = new QLabel(tr("Choose the site area and the surface and elevation of each contour line and spot elevation. "
                                      "Elevations written in the markups (EG 102.5, FG 103) are filled in already."), this);
    helpLabel->setWordWrap(true);

    m_table = new QTableWidget(int(m_markups.size()), EarthworkDialogHelper::ColumnCount, this);
    m_table->setObjectName("earthworkTable");
    m_table->setHorizontalHeaderLabels({ tr("Markup"), tr("Use as"), tr("Elevation (%1)").arg(unit) });
    m_table->horizontalHeader()->setSectionResizeMode(EarthworkDialogHelper::NameColumn, QHeaderView::Stretch);
    m_table->verticalHeader()->hide();
    for (int row = 0; row < int(m_markups.size()); ++row)
    {
        const EarthworkMarkup& markup = m_markups[row];
        QTableWidgetItem* nameItem = new QTableWidgetItem(markup.name);
        nameItem->setFlags(nameItem->flags() & ~Qt::ItemIsEditable);
        m_table->setItem(row, EarthworkDialogHelper::NameColumn, nameItem);

        QComboBox* roleComboBox = new QComboBox(m_table);
        roleComboBox->setObjectName(QStringLiteral("earthworkRole%1").arg(row));
        for (EarthworkMarkup::Role role : { EarthworkMarkup::Role::SiteArea, EarthworkMarkup::Role::Existing, EarthworkMarkup::Role::Proposed, EarthworkMarkup::Role::NotUsed })
        {
            if (role == EarthworkMarkup::Role::SiteArea && !markup.closed)
            {
                continue;
            }
            roleComboBox->addItem(EarthworkDialogHelper::getRoleName(role), int(role));
        }
        roleComboBox->setCurrentIndex(qMax(0, roleComboBox->findData(int(markup.role))));
        connect(roleComboBox, &QComboBox::currentIndexChanged, this, &EarthworkDialog::recalculate);
        pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(roleComboBox);
        m_table->setCellWidget(row, EarthworkDialogHelper::RoleColumn, roleComboBox);

        QTableWidgetItem* elevationItem = new QTableWidgetItem(markup.hasElevation ? QLocale().toString(markup.elevation, 'g', 10) : QString());
        elevationItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_table->setItem(row, EarthworkDialogHelper::ElevationColumn, elevationItem);
    }
    m_table->resizeColumnToContents(EarthworkDialogHelper::RoleColumn);
    connect(m_table, &QTableWidget::itemChanged, this, &EarthworkDialog::recalculate);

    auto createSpinBox = [this](const QString& name, pdf::PDFReal minimum, pdf::PDFReal maximum, pdf::PDFReal value, const QString& suffix, int decimals)
    {
        QDoubleSpinBox* spinBox = new QDoubleSpinBox(this);
        spinBox->setObjectName(name);
        spinBox->setRange(minimum, maximum);
        spinBox->setDecimals(decimals);
        spinBox->setSuffix(suffix);
        spinBox->setValue(value);
        connect(spinBox, &QDoubleSpinBox::valueChanged, this, &EarthworkDialog::recalculate);
        return spinBox;
    };

    m_padCheckBox = new QCheckBox(tr("Proposed grade is a flat pad at"), this);
    m_padCheckBox->setObjectName("earthworkPadCheckBox");
    m_padCheckBox->setChecked(settings.usePad);
    connect(m_padCheckBox, &QCheckBox::toggled, this, &EarthworkDialog::recalculate);
    m_padSpinBox = createSpinBox("earthworkPadSpinBox", -100000.0, 100000.0, settings.padElevation, QStringLiteral(" ") + unit, 3);

    const QString unitSuffix = QStringLiteral(" ") + unit;
    m_gridSpinBox = createSpinBox("earthworkGridSpinBox", 0.01, 10000.0, settings.gridSpacing, unitSuffix, 2);
    m_gridSpinBox->setToolTip(tr("Size of the cells of the grid - smaller cells are more exact"));
    m_stripSpinBox = createSpinBox("earthworkStripSpinBox", 0.0, 100.0, settings.stripDepth, unitSuffix, 3);
    m_stripSpinBox->setToolTip(tr("Topsoil stripped over the whole site before the grading (0.5 ft = 6 in)"));
    m_shrinkSpinBox = createSpinBox("earthworkShrinkSpinBox", -50.0, 100.0, settings.shrinkPercent, QStringLiteral(" %"), 1);
    m_shrinkSpinBox->setToolTip(tr("Compacted fill needs more cut: the fill is increased by the shrinkage"));
    m_swellSpinBox = createSpinBox("earthworkSwellSpinBox", -50.0, 100.0, settings.swellPercent, QStringLiteral(" %"), 1);
    m_swellSpinBox->setToolTip(tr("Excess cut hauled away is loose: its volume is increased by the swell"));

    m_mapCheckBox = new QCheckBox(tr("Draw the cut and fill map on the sheet (red cut, green fill)"), this);
    m_mapCheckBox->setObjectName("earthworkMapCheckBox");
    m_mapCheckBox->setChecked(true);

    m_resultLabel = new QLabel(this);
    m_resultLabel->setObjectName("earthworkResultLabel");
    m_resultLabel->setWordWrap(true);
    m_resultLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

    QHBoxLayout* padLayout = new QHBoxLayout();
    padLayout->addWidget(m_padCheckBox);
    padLayout->addWidget(m_padSpinBox);
    padLayout->addStretch(1);

    QFormLayout* formLayout = new QFormLayout();
    formLayout->addRow(padLayout);
    formLayout->addRow(tr("Grid spacing:"), m_gridSpinBox);
    formLayout->addRow(tr("Topsoil strip:"), m_stripSpinBox);
    formLayout->addRow(tr("Shrinkage of the fill:"), m_shrinkSpinBox);
    formLayout->addRow(tr("Swell of the haul:"), m_swellSpinBox);
    formLayout->addRow(QString(), m_mapCheckBox);
    formLayout->addRow(new QLabel(tr("Scale: %1").arg(scaleText), this));

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttonBox->button(QDialogButtonBox::Ok)->setText(tr("Apply"));
    buttonBox->button(QDialogButtonBox::Ok)->setObjectName("earthworkApplyButton");
    connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addWidget(helpLabel);
    layout->addWidget(m_table, 1);
    layout->addLayout(formLayout);
    layout->addWidget(m_resultLabel);
    layout->addWidget(buttonBox);

    resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(640, 620)));
    recalculate();
}

EarthworkDialog::~EarthworkDialog()
{

}

std::vector<EarthworkMarkup> EarthworkDialog::getMarkups() const
{
    std::vector<EarthworkMarkup> markups = m_markups;
    for (int row = 0; row < int(markups.size()); ++row)
    {
        EarthworkMarkup& markup = markups[row];
        if (QComboBox* roleComboBox = qobject_cast<QComboBox*>(m_table->cellWidget(row, EarthworkDialogHelper::RoleColumn)))
        {
            markup.role = EarthworkMarkup::Role(roleComboBox->currentData().toInt());
        }

        const QString text = m_table->item(row, EarthworkDialogHelper::ElevationColumn)->text().trimmed();
        pdf::PDFReal elevation = 0.0;
        markup.invalidElevation.clear();
        if (text.isEmpty())
        {
            markup.hasElevation = false;
            markup.elevation = 0.0;
        }
        else if (EarthworkDialogHelper::parseElevation(text, m_unit, elevation))
        {
            markup.hasElevation = true;
            markup.elevation = elevation;
        }
        else
        {
            // The elevation the markup had is kept, the text is reported
            markup.invalidElevation = text;
        }
    }
    return markups;
}

pdf::PDFEarthworkSettings EarthworkDialog::getSettings() const
{
    pdf::PDFEarthworkSettings settings;
    settings.gridSpacing = m_gridSpinBox->value();
    settings.stripDepth = m_stripSpinBox->value();
    settings.shrinkPercent = m_shrinkSpinBox->value();
    settings.swellPercent = m_swellSpinBox->value();
    settings.usePad = m_padCheckBox->isChecked();
    settings.padElevation = m_padSpinBox->value();
    return settings;
}

bool EarthworkDialog::isMapRequested() const
{
    return m_mapCheckBox->isChecked();
}

pdf::PDFEarthworkResult EarthworkDialog::calculate(const std::vector<EarthworkMarkup>& markups, const pdf::PDFEarthworkSettings& settings, pdf::PDFReal realPerPageUnit)
{
    QPolygonF area;
    std::vector<QPolygonF> cutouts;
    pdf::PDFEarthworkSurfaceData existing;
    pdf::PDFEarthworkSurfaceData proposed;
    proposed.flat = settings.usePad;
    proposed.flatElevation = settings.padElevation;

    for (const EarthworkMarkup& markup : markups)
    {
        switch (markup.role)
        {
            case EarthworkMarkup::Role::SiteArea:
                if (area.isEmpty())
                {
                    area = QPolygonF(QList<QPointF>(markup.points.cbegin(), markup.points.cend()));
                    cutouts = markup.cutouts;
                }
                else
                {
                    pdf::PDFEarthworkResult result;
                    result.errorMessage = tr("Choose one site area.");
                    return result;
                }
                break;

            case EarthworkMarkup::Role::Existing:
            case EarthworkMarkup::Role::Proposed:
            {
                if (!markup.invalidElevation.isEmpty())
                {
                    pdf::PDFEarthworkResult result;
                    result.errorMessage = tr("The elevation \"%1\" of the markup \"%2\" is not a number.").arg(markup.invalidElevation, markup.name);
                    return result;
                }
                if (!markup.hasElevation || markup.points.empty())
                {
                    break;
                }

                pdf::PDFEarthworkSurfaceData& surface = markup.role == EarthworkMarkup::Role::Existing ? existing : proposed;
                if (markup.points.size() == 1)
                {
                    surface.spots.push_back(pdf::PDFEarthworkSurfaceData::Spot{ markup.points.front(), markup.elevation });
                }
                else
                {
                    surface.contours.push_back(pdf::PDFEarthworkSurfaceData::Contour{ markup.points, markup.closed, markup.elevation });
                    for (const std::vector<QPointF>& line : markup.otherLines)
                    {
                        surface.contours.push_back(pdf::PDFEarthworkSurfaceData::Contour{ line, false, markup.elevation });
                    }
                }
                break;
            }

            default:
                break;
        }
    }

    return pdf::PDFEarthwork::calculate(area, cutouts, existing, proposed, settings, realPerPageUnit);
}

QStringList EarthworkDialog::getResultLines(const pdf::PDFEarthworkResult& result, const QString& unit)
{
    QLocale locale;
    QString volumeUnit;
    auto volume = [&](pdf::PDFReal value) { return QStringLiteral("%1 %2").arg(locale.toString(pdf::PDFEarthwork::convertVolume(value, unit, &volumeUnit), 'f', 1), volumeUnit); };
    const QString areaUnit = tr("sq %1").arg(unit);

    QStringList lines;
    lines << tr("Cut: %1 over %2 %3 (deepest %4 %5)").arg(volume(result.cutVolume), locale.toString(result.cutArea, 'f', 0), areaUnit, locale.toString(result.maxCut, 'f', 2), unit);
    lines << tr("Fill: %1 over %2 %3 (deepest %4 %5)").arg(volume(result.fillVolume), locale.toString(result.fillArea, 'f', 0), areaUnit, locale.toString(result.maxFill, 'f', 2), unit);
    if (result.stripVolume > 0.0)
    {
        lines << tr("Topsoil strip: %1").arg(volume(result.stripVolume));
    }
    if (result.adjustedFillVolume != result.fillVolume)
    {
        lines << tr("Fill with the shrinkage: %1").arg(volume(result.adjustedFillVolume));
    }
    if (result.netVolume >= 0.0)
    {
        lines << tr("Net: %1 of excess cut to export (%2 loose)").arg(volume(result.netVolume), volume(result.haulVolume));
    }
    else
    {
        lines << tr("Net: %1 of fill to import").arg(volume(-result.netVolume));
    }
    lines << tr("Site area %1 %2, grid %3 %4, %5 cells").arg(locale.toString(result.area, 'f', 0), areaUnit, locale.toString(result.gridSpacing, 'f', 2), unit).arg(result.cells.size());
    return lines;
}

void EarthworkDialog::recalculate()
{
    const pdf::PDFEarthworkSettings settings = getSettings();
    m_padSpinBox->setEnabled(settings.usePad);
    const std::vector<EarthworkMarkup> markups = getMarkups();
    m_result = calculate(markups, settings, m_realPerPageUnit);

    // Elevations, which are not numbers
    {
        QSignalBlocker blocker(m_table);
        for (int row = 0; row < int(markups.size()); ++row)
        {
            QTableWidgetItem* item = m_table->item(row, EarthworkDialogHelper::ElevationColumn);
            const bool isInvalid = !markups[row].invalidElevation.isEmpty();
            item->setData(Qt::ForegroundRole, isInvalid ? QVariant(QBrush(Qt::red)) : QVariant());
            item->setToolTip(isInvalid ? tr("This is not a number. Type the elevation as a number, for example 102.5.") : QString());
        }
    }

    QPushButton* applyButton = findChild<QPushButton*>("earthworkApplyButton");
    if (applyButton)
    {
        applyButton->setEnabled(m_result.isValid());
    }

    QStringList lines = m_result.isValid() ? getResultLines(m_result, m_unit) : QStringList(m_result.errorMessage);
    const auto missingCount = std::count_if(markups.cbegin(), markups.cend(), [](const EarthworkMarkup& markup)
    {
        return (markup.role == EarthworkMarkup::Role::Existing || markup.role == EarthworkMarkup::Role::Proposed) && !markup.hasElevation;
    });
    if (missingCount > 0)
    {
        lines << tr("%n markup(s) without an elevation are not used in the calculation.", nullptr, int(missingCount));
    }
    m_resultLabel->setText(lines.join(QLatin1Char('\n')));
}

EarthworkController::EarthworkController(pdf::PDFWidget* widget, ScaleFunction scaleFunction, QObject* parent) :
    BaseClass(parent),
    m_widget(widget),
    m_scaleFunction(std::move(scaleFunction)),
    m_action(nullptr)
{
    m_action = new QAction(QIcon(":/pdfplugins/dimensiontool/earthwork.svg"), tr("&Earthwork..."), this);
    m_action->setObjectName("dimensiontool_EarthworkAction");
    m_action->setToolTip(tr("Earthwork cut and fill: select the site area with the contour lines and spot elevations of the existing "
                            "and the proposed grade (polylines and markers), then choose Earthwork - cut, fill and net volumes by the grid method"));
    connect(m_action, &QAction::triggered, this, &EarthworkController::showDialog);
    m_action->setEnabled(false);
}

EarthworkController::~EarthworkController()
{

}

void EarthworkController::setDocument(const pdf::PDFModifiedDocument& document)
{
    m_document = document;
    m_action->setEnabled(m_document != nullptr);
}

pdf::PDFInteger EarthworkController::getPageIndex(pdf::PDFObjectReference markup) const
{
    if (!m_document)
    {
        return -1;
    }

    const size_t pageIndex = m_document->getCatalog()->getPageIndexFromPageReference(pdf::PDFAnnotationManipulator::findAnnotationPage(&m_document->getStorage(), markup));
    return pageIndex == pdf::PDFCatalog::INVALID_PAGE_INDEX ? -1 : pdf::PDFInteger(pageIndex);
}

std::vector<EarthworkMarkup> EarthworkController::getMarkups(const std::vector<pdf::PDFObjectReference>& selection) const
{
    std::vector<EarthworkMarkup> markups;
    if (!m_document)
    {
        return markups;
    }

    const pdf::PDFObjectStorage* storage = &m_document->getStorage();
    std::vector<bool> storedElevations;
    for (const pdf::PDFObjectReference& reference : selection)
    {
        const pdf::PDFDictionary* dictionary = m_document->getDictionaryFromObject(m_document->getObjectByReference(reference));
        if (!dictionary || dictionary->hasKey(pdf::PDFEarthwork::MAP_KEY))
        {
            continue;
        }

        pdf::PDFAnnotationPtr annotation = pdf::PDFAnnotation::parse(storage, reference);
        if (!annotation)
        {
            continue;
        }

        EarthworkMarkup markup;
        markup.annotation = reference;

        QString subject;
        if (const pdf::PDFMarkupAnnotation* markupAnnotation = annotation->asMarkupAnnotation())
        {
            subject = markupAnnotation->getSubject();
        }
        const QString contents = annotation->getContents();
        markup.name = subject.isEmpty() ? contents : (contents.isEmpty() ? subject : QStringLiteral("%1: %2").arg(subject, contents));

        // Measurements, markups of the takeoff items and spaces carry their own numbers
        // (measured values, names), which are no elevations
        const bool isSpace = pdf::PDFSpaces::isSpace(dictionary);
        const bool isLayout = dictionary->hasKey(pdf::PDFMarkupLayout::LAYOUT_KEY);
        const bool isTakeoffItem = dictionary->hasKey(pdf::PDFTakeoffItems::TAKEOFF_ITEM_KEY) || isSpace || isLayout;
        const bool isTakeoffMarkup = isTakeoffItem || dictionary->hasKey("Measure");

        const pdf::PDFMarkupShapes::Shape shape = pdf::PDFMarkupShapes::getShape(storage, reference);
        const pdf::PDFPolygonalGeometryAnnotation* polygon = dynamic_cast<const pdf::PDFPolygonalGeometryAnnotation*>(annotation.data());
        const pdf::PDFInkAnnotation* ink = dynamic_cast<const pdf::PDFInkAnnotation*>(annotation.data());
        const pdf::PDFFreeTextAnnotation* freeText = dynamic_cast<const pdf::PDFFreeTextAnnotation*>(annotation.data());
        std::vector<std::vector<QPointF>> lines;
        if (shape.isValid())
        {
            markup.points = shape.points;
            markup.closed = shape.isClosed;
        }
        else if (polygon && !isSpace)
        {
            // Line or area with curves
            lines = EarthworkDialogHelper::getLines(polygon->getPath());
            markup.closed = !lines.empty() && polygon->getType() == pdf::AnnotationType::Polygon;
        }
        else if (ink && !isLayout)
        {
            // Contour drawn by hand
            lines = EarthworkDialogHelper::getLines(ink->getInkPath());
        }

        if (!lines.empty())
        {
            markup.points = std::move(lines.front());
            if (!markup.closed)
            {
                markup.otherLines.assign(std::make_move_iterator(std::next(lines.begin())), std::make_move_iterator(lines.end()));
            }
        }

        const bool isLine = !markup.points.empty();
        if (isLine)
        {
            if (polygon)
            {
                for (const std::vector<QPointF>& cutout : polygon->getCutouts())
                {
                    markup.cutouts.emplace_back(QList<QPointF>(cutout.cbegin(), cutout.cend()));
                }
            }
        }
        else if (freeText && freeText->getCalloutLine().isValid())
        {
            // The elevation is at the arrow of the callout, not in its text
            markup.points = { freeText->getCalloutLine().getPoint(0) };
        }
        else
        {
            const QRectF rect = annotation->getRectangle();
            if (!rect.isValid())
            {
                continue;
            }
            markup.points = { rect.center() };
        }

        if (markup.name.isEmpty())
        {
            markup.name = markup.points.size() == 1 ? tr("Spot elevation") : (markup.closed ? tr("Closed shape") : tr("Line"));
        }

        // Only a stored elevation or a text, which looks like an elevation label, is proposed
        pdf::PDFEarthworkSurface surface = pdf::PDFEarthworkSurface::None;
        pdf::PDFReal elevation = 0.0;
        const bool isStored = pdf::PDFEarthwork::readElevation(storage, dictionary, surface, elevation);

        // The text of a measurement is its measured value, the elevation can be in its name only
        // (a contour measured as a polyline and named EG 102)
        const bool isGuessed = !isStored &&
                               ((!isTakeoffMarkup && pdf::PDFEarthwork::guessElevation(contents, surface, elevation)) ||
                                (!isTakeoffItem && pdf::PDFEarthwork::guessElevation(subject, surface, elevation)));
        if (isStored || isGuessed)
        {
            markup.role = surface == pdf::PDFEarthworkSurface::Proposed ? EarthworkMarkup::Role::Proposed : EarthworkMarkup::Role::Existing;
            markup.elevation = elevation;
            markup.hasElevation = true;
        }
        else
        {
            // A plain line or shape is probably a contour waiting for its elevation,
            // other markups (notes, markers, measurements) are not used
            markup.role = (isLine && !isTakeoffMarkup) ? EarthworkMarkup::Role::Existing : EarthworkMarkup::Role::NotUsed;
        }
        storedElevations.push_back(isStored);
        markups.push_back(std::move(markup));
    }

    // The site area: an area with a calculation, otherwise the largest closed shape without an elevation,
    // otherwise the largest closed shape with an elevation guessed from its text (a site named
    // "Building pad 2"). A closed contour with a stored elevation is not proposed.
    int siteArea = -1;
    int siteAreaRank = 0;
    pdf::PDFReal siteAreaSize = 0.0;
    for (int i = 0; i < int(markups.size()); ++i)
    {
        const EarthworkMarkup& markup = markups[i];
        if (!markup.closed)
        {
            continue;
        }

        const pdf::PDFDictionary* dictionary = m_document->getDictionaryFromObject(m_document->getObjectByReference(markup.annotation));
        const pdf::PDFReal size = EarthworkDialogHelper::getPolygonArea(markup.points);
        int rank = 0;
        if (dictionary && dictionary->hasKey(pdf::PDFEarthwork::EARTHWORK_KEY))
        {
            rank = 3;
        }
        else if (!markup.hasElevation)
        {
            rank = 2;
        }
        else if (!storedElevations[i])
        {
            rank = 1;
        }
        else
        {
            continue;
        }

        if (rank > siteAreaRank || (rank == siteAreaRank && size > siteAreaSize))
        {
            siteAreaRank = rank;
            siteAreaSize = size;
            siteArea = i;
        }
    }
    if (siteArea >= 0)
    {
        markups[siteArea].role = EarthworkMarkup::Role::SiteArea;

        // Markups selected on other sheets are at other places
        const pdf::PDFInteger pageIndex = getPageIndex(markups[siteArea].annotation);
        std::erase_if(markups, [this, pageIndex](const EarthworkMarkup& markup) { return getPageIndex(markup.annotation) != pageIndex; });
    }

    return markups;
}

EarthworkController::ScaleInfo EarthworkController::getScale(const std::vector<EarthworkMarkup>& markups) const
{
    for (const EarthworkMarkup& markup : markups)
    {
        if (markup.role == EarthworkMarkup::Role::SiteArea && m_scaleFunction)
        {
            const QPolygonF polygon(QList<QPointF>(markup.points.cbegin(), markup.points.cend()));
            return m_scaleFunction(getPageIndex(markup.annotation), polygon.boundingRect().center());
        }
    }
    return ScaleInfo();
}

bool EarthworkController::apply(const std::vector<EarthworkMarkup>& markups, const pdf::PDFEarthworkSettings& settings, bool createMap)
{
    if (!m_document || !m_widget)
    {
        return false;
    }

    const ScaleInfo scale = getScale(markups);
    const pdf::PDFEarthworkResult result = EarthworkDialog::calculate(markups, settings, scale.realPerPageUnit);
    if (!result.isValid())
    {
        return false;
    }

    pdf::PDFDocumentModifier modifier(m_document);
    modifier.markAnnotationsChanged();
    pdf::PDFDocumentBuilder* builder = modifier.getBuilder();

    pdf::PDFObjectReference area;
    for (const EarthworkMarkup& markup : markups)
    {
        switch (markup.role)
        {
            case EarthworkMarkup::Role::SiteArea:
                area = markup.annotation;
                break;
            case EarthworkMarkup::Role::Existing:
            case EarthworkMarkup::Role::Proposed:
                pdf::PDFEarthwork::writeElevation(builder, markup.annotation,
                                                  !markup.hasElevation ? pdf::PDFEarthworkSurface::None :
                                                  (markup.role == EarthworkMarkup::Role::Existing ? pdf::PDFEarthworkSurface::Existing : pdf::PDFEarthworkSurface::Proposed),
                                                  markup.elevation);
                break;
            default:
                pdf::PDFEarthwork::writeElevation(builder, markup.annotation, pdf::PDFEarthworkSurface::None, 0.0);
                break;
        }
    }

    pdf::PDFEarthwork::writeCalculation(builder, area, settings, result, scale.unitSymbol);
    const QString summary = pdf::PDFEarthwork::getSummary(result, scale.unitSymbol);
    if (createMap)
    {
        pdf::PDFEarthwork::createMap(builder, m_document, getPageIndex(area), area, result, summary);
    }
    else
    {
        // An earlier map would show other depths than the calculation
        pdf::PDFEarthwork::removeMaps(builder, m_document, getPageIndex(area), area);
    }

    if (!modifier.finalize())
    {
        return false;
    }

    Q_EMIT m_widget->getToolManager()->documentModified(pdf::PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    if (QMainWindow* mainWindow = pdf::PDFWidgetUtils::getMainWindow(m_widget))
    {
        mainWindow->statusBar()->showMessage(tr("Earthwork: %1").arg(summary), 15000);
    }
    return true;
}

void EarthworkController::showDialog()
{
    if (!m_document || !m_widget || !m_widget->getAnnotationManager()->isModificationAllowed())
    {
        return;
    }

    const std::vector<EarthworkMarkup> markups = getMarkups(m_widget->getAnnotationManager()->getSelectedAnnotations());
    const bool hasArea = std::any_of(markups.cbegin(), markups.cend(), [](const EarthworkMarkup& markup) { return markup.role == EarthworkMarkup::Role::SiteArea; });
    if (!hasArea)
    {
        QMessageBox::information(m_widget, tr("Earthwork"),
                                 tr("Select the site area (an area measurement or a polygon) together with the contour lines (polylines) "
                                    "and the spot elevations (count markers, notes) of the existing and the proposed grade, then choose Earthwork. "
                                    "A flat building pad needs only the existing grade."));
        return;
    }

    pdf::PDFEarthworkSettings settings;
    for (const EarthworkMarkup& markup : markups)
    {
        if (markup.role == EarthworkMarkup::Role::SiteArea)
        {
            settings = pdf::PDFEarthwork::readSettings(&m_document->getStorage(), m_document->getDictionaryFromObject(m_document->getObjectByReference(markup.annotation)));
        }
    }

    const ScaleInfo scale = getScale(markups);
    EarthworkDialog dialog(markups, settings, scale.realPerPageUnit, scale.unitSymbol, scale.scaleText, m_widget);
    const bool accepted = m_dialogFunction ? m_dialogFunction(&dialog) : (dialog.exec() == QDialog::Accepted);
    if (!accepted)
    {
        return;
    }

    if (!apply(dialog.getMarkups(), dialog.getSettings(), dialog.isMapRequested()))
    {
        QMessageBox::warning(m_widget, tr("Earthwork"), dialog.getResult().isValid() ? tr("The earthwork can't be written into the document.") : dialog.getResult().errorMessage);
    }
}

}   // namespace pdfplugin
