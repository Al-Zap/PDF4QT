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

#include "scaledialog.h"
#include "ui_scaledialog.h"

#include "pdfwidgetutils.h"

#include <QComboBox>
#include <QGridLayout>
#include <QLabel>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QLocale>
#include <QSignalBlocker>

#include <algorithm>

ScaleDialog::ScaleDialog(QWidget* parent, const DimensionScale& scale, Mode mode) :
    QDialog(parent),
    ui(new Ui::ScaleDialog),
    m_mode(mode),
    m_measuredLength(0.0)
{
    initialize(scale, mode);
}

ScaleDialog::ScaleDialog(QWidget* parent, pdf::PDFReal measuredLength, const DimensionScale& currentScale) :
    QDialog(parent),
    ui(new Ui::ScaleDialog),
    m_mode(Mode::Calibration),
    m_measuredLength(measuredLength)
{
    // The distance measured on the paper is given by the picked line, only its unit
    // is taken from the current scale. The real distance is prefilled with the
    // distance measured by the current scale, so the user sees what is wrong,
    // and it is selected, so the user just types the right one.
    const DimensionUnit paperUnit = currentScale.getPaperUnit();
    const DimensionUnit realUnit = currentScale.getRealUnit();
    const pdf::PDFReal measuredRealLength = measuredLength * currentScale.getScaleFactor() * realUnit.scale;
    DimensionScale scale(qMax(measuredLength * paperUnit.scale, 0.0001),
                         paperUnit.id,
                         qMax(measuredRealLength, 0.0001),
                         realUnit.id);

    initialize(scale, Mode::Calibration);
}

ScaleDialog::~ScaleDialog()
{
    delete ui;
}

void ScaleDialog::initialize(const DimensionScale& scale, Mode mode)
{
    ui->setupUi(this);

    m_lengthUnits = DimensionUnit::getLengthUnits();

    // Feet and inches is only a way of displaying the feet, a scale is always
    // defined by plain units
    m_lengthUnits.erase(std::remove_if(m_lengthUnits.begin(), m_lengthUnits.end(), [](const DimensionUnit& unit) { return unit.isFeetAndInches(); }), m_lengthUnits.end());

    const DimensionScale effectiveScale = scale.isValid() ? scale : DimensionScale::createIdentity();

    initializeUnitComboBox(ui->paperUnitComboBox, effectiveScale.getPaperUnitId());
    initializeUnitComboBox(ui->realUnitComboBox, effectiveScale.getRealUnitId());

    ui->paperValueSpinBox->setValue(effectiveScale.getPaperValue());
    ui->realValueSpinBox->setValue(effectiveScale.getRealValue());
    ui->nameEdit->setText(effectiveScale.getName());
    ui->descriptionEdit->setText(effectiveScale.getDescription());

    // The scale as the widgets show it (the values are rounded by the spin boxes),
    // so a scale, which was not touched, is not a changed scale
    m_originalScale = getWidgetScale();

    if (mode == Mode::Calibration)
    {
        setWindowTitle(tr("Calibrate Scale"));
        ui->infoLabel->setText(tr("Enter the real distance between the two points you have picked in the document. "
                                  "The scale of the drawing is calculated from it. If you name the scale, it is stored "
                                  "as a preset and you can use it for other documents."));
        ui->realValueSpinBox->setFocus();
        ui->realValueSpinBox->selectAll();
    }
    else
    {
        setWindowTitle(tr("Scale"));
        ui->infoLabel->setText(tr("Enter the distance measured on the paper and the real distance, which it represents. "
                                  "For example, a drawing in the scale 1:50 is defined as 1 mm = 50 mm."));
        ui->nameEdit->setFocus();
    }

    connect(ui->paperUnitComboBox, &QComboBox::currentIndexChanged, this, &ScaleDialog::onPaperUnitChanged);
    connect(ui->realUnitComboBox, &QComboBox::currentIndexChanged, this, &ScaleDialog::updateResultLabel);
    connect(ui->paperValueSpinBox, &QDoubleSpinBox::valueChanged, this, &ScaleDialog::updateResultLabel);
    connect(ui->realValueSpinBox, &QDoubleSpinBox::valueChanged, this, &ScaleDialog::updateResultLabel);

    // Another ratio under the name of a preset would replace the preset
    connect(ui->paperUnitComboBox, &QComboBox::currentIndexChanged, this, &ScaleDialog::updatePresetName);
    connect(ui->realUnitComboBox, &QComboBox::currentIndexChanged, this, &ScaleDialog::updatePresetName);
    connect(ui->paperValueSpinBox, &QDoubleSpinBox::valueChanged, this, &ScaleDialog::updatePresetName);
    connect(ui->realValueSpinBox, &QDoubleSpinBox::valueChanged, this, &ScaleDialog::updatePresetName);

    updateResultLabel();

    pdf::PDFWidgetUtils::style(this);
    updateDialogSize();
}

void ScaleDialog::updateDialogSize()
{
    // The dialog must open large enough to show all its rows. The minimal size
    // of the layout is not applied automatically, because it depends on the
    // word wrapped labels and it changes with the margins set by the style.
    layout()->activate();
    QSize size = layout()->totalSizeHint().expandedTo(layout()->totalMinimumSize()).expandedTo(pdf::PDFWidgetUtils::scaleDPI(this, QSize(480, 320)));
    if (layout()->hasHeightForWidth())
    {
        size.setHeight(qMax(size.height(), layout()->totalHeightForWidth(size.width())));
    }
    setMinimumSize(size);
    resize(size);
}

void ScaleDialog::initializeUnitComboBox(QComboBox* comboBox, const QByteArray& currentUnitId)
{
    for (const DimensionUnit& unit : m_lengthUnits)
    {
        comboBox->addItem(unit.symbol, unit.id);
    }

    const QByteArray unitId = (currentUnitId == DimensionUnit::FEET_AND_INCHES_ID) ? QByteArray("ft") : currentUnitId;
    const int index = comboBox->findData(unitId);
    comboBox->setCurrentIndex(index != -1 ? index : 0);
}

void ScaleDialog::onPaperUnitChanged()
{
    if (m_mode == Mode::Calibration && m_measuredLength > 0.0)
    {
        // The picked line has a fixed length, only the unit, in which it is
        // displayed, has changed
        const DimensionUnit unit = DimensionUnit::getLengthUnit(ui->paperUnitComboBox->currentData().toByteArray());
        QSignalBlocker blocker(ui->paperValueSpinBox);
        ui->paperValueSpinBox->setValue(m_measuredLength * unit.scale);
    }

    updateResultLabel();
}

void ScaleDialog::updateResultLabel()
{
    const DimensionScale scale = getScale();

    if (!scale.isValid())
    {
        ui->resultLabel->setText(QString());
        return;
    }

    QLocale locale;
    const pdf::PDFReal factor = scale.getScaleFactor();

    QString ratio;
    if (factor >= 1.0)
    {
        ratio = QString("1 : %1").arg(locale.toString(factor, 'g', 6));
    }
    else if (factor > 0.0)
    {
        ratio = QString("%1 : 1").arg(locale.toString(1.0 / factor, 'g', 6));
    }

    ui->resultLabel->setText(tr("Resulting scale: %1").arg(ratio));
}

void ScaleDialog::updatePresetName()
{
    if (m_originalScale.getName().isEmpty())
    {
        return;
    }

    const DimensionScale scale = getWidgetScale();
    const bool isRatioChanged = scale.isValid() && !scale.hasSameRatio(m_originalScale);
    if (isRatioChanged && !m_isPresetNameRemoved && scale.getName().compare(m_originalScale.getName(), Qt::CaseInsensitive) == 0)
    {
        m_isPresetNameRemoved = true;
        ui->nameEdit->clear();
        ui->descriptionEdit->clear();
        ui->nameEdit->setPlaceholderText(tr("Not the preset '%1' anymore - name it to save a new preset").arg(m_originalScale.getName()));
    }
    else if (!isRatioChanged && m_isPresetNameRemoved && scale.isValid())
    {
        m_isPresetNameRemoved = false;
        ui->nameEdit->setPlaceholderText(QString());
        if (ui->nameEdit->text().trimmed().isEmpty())
        {
            ui->nameEdit->setText(m_originalScale.getName());
            ui->descriptionEdit->setText(m_originalScale.getDescription());
        }
    }
}

void ScaleDialog::setApplyToSheetChoice(bool isThisSheetDefault, int pageNumber)
{
    if (!m_applyToComboBox)
    {
        m_applyToComboBox = new QComboBox(this);
        m_applyToComboBox->setObjectName("applyToComboBox");

        QGridLayout* layout = qobject_cast<QGridLayout*>(ui->scaleGroupBox->layout());
        Q_ASSERT(layout);
        const int row = layout->rowCount();
        layout->addWidget(new QLabel(tr("Apply to"), this), row, 0);
        layout->addWidget(m_applyToComboBox, row, 1, 1, 2);
    }

    m_applyToComboBox->clear();
    m_applyToComboBox->addItem(tr("All sheets"), false);
    m_applyToComboBox->addItem(tr("This sheet only (sheet %1)").arg(pageNumber), true);
    m_applyToComboBox->setCurrentIndex(isThisSheetDefault ? 1 : 0);

    // A row was added
    setMinimumSize(QSize(0, 0));
    updateDialogSize();
}

bool ScaleDialog::isAppliedToThisSheetOnly() const
{
    return m_applyToComboBox && m_applyToComboBox->currentData().toBool();
}

void ScaleDialog::setRegionName(const QString& regionName)
{
    if (!m_regionNameEdit)
    {
        m_regionNameEdit = new QLineEdit(this);
        m_regionNameEdit->setObjectName("regionNameEdit");

        QGridLayout* layout = qobject_cast<QGridLayout*>(ui->scaleGroupBox->layout());
        Q_ASSERT(layout);
        const int row = layout->rowCount();
        layout->addWidget(new QLabel(tr("Region"), this), row, 0);
        layout->addWidget(m_regionNameEdit, row, 1, 1, 2);

        if (m_mode == Mode::Calibration)
        {
            setWindowTitle(tr("Calibrate Scale Region"));
            ui->infoLabel->setText(tr("Enter the real distance between the two points you have picked in the scale region. "
                                      "Only the scale of this region is changed, the rest of the sheet keeps its scale."));
        }
        else
        {
            setWindowTitle(tr("Scale Region"));
            ui->infoLabel->setText(tr("Measurements inside of this region of the sheet (a detail, an enlarged plan) use the scale entered here, "
                                      "the rest of the sheet keeps its scale. Enter the distance measured on the paper and the real distance, "
                                      "which it represents, for example 1 in = 10 ft. The region is saved in the document."));
            m_regionNameEdit->setFocus();
        }

        // A row was added
        setMinimumSize(QSize(0, 0));
        updateDialogSize();
    }

    m_regionNameEdit->setText(regionName);
    if (m_mode != Mode::Calibration)
    {
        m_regionNameEdit->selectAll();
    }
}

QString ScaleDialog::getRegionName() const
{
    return m_regionNameEdit ? m_regionNameEdit->text().trimmed() : QString();
}

DimensionScale ScaleDialog::getScale() const
{
    // A name typed after the name of the preset was removed is a decision of the user,
    // also when it is the name of the preset again (the preset is to be replaced)
    return m_isPresetNameRemoved ? getWidgetScale() : DimensionScale::createEdited(m_originalScale, getWidgetScale());
}

DimensionScale ScaleDialog::getWidgetScale() const
{
    return DimensionScale(ui->paperValueSpinBox->value(),
                          ui->paperUnitComboBox->currentData().toByteArray(),
                          ui->realValueSpinBox->value(),
                          ui->realUnitComboBox->currentData().toByteArray(),
                          ui->nameEdit->text().trimmed(),
                          ui->descriptionEdit->text().trimmed());
}
