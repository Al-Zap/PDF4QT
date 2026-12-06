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

#include "multiplydialog.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace pdfplugin
{

pdf::PDFMarkupMultiplier::PathSettings MultiplySettings::getPathSettings(pdf::PDFReal realPerPageUnit) const
{
    pdf::PDFMarkupMultiplier::PathSettings pathSettings;
    pathSettings.distribution = distribution;
    pathSettings.spacing = realPerPageUnit > 0.0 ? spacing / realPerPageUnit : 0.0;
    pathSettings.count = count;
    pathSettings.includeStart = includeStart;
    return pathSettings;
}

MultiplySettings MultiplySettings::load()
{
    MultiplySettings result;

    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("DimensionsPlugin_Multiply");
    result.layout = static_cast<Layout>(qBound(0, settings.value("layout", int(result.layout)).toInt(), int(Layout::Grid)));
    result.distribution = settings.value("byCount", false).toBool() ? pdf::PDFMarkupMultiplier::Distribution::Count : pdf::PDFMarkupMultiplier::Distribution::Spacing;
    result.spacing = settings.value("spacing", result.spacing).toDouble();
    result.count = settings.value("count", result.count).toInt();
    result.includeStart = settings.value("includeStart", result.includeStart).toBool();
    result.rows = settings.value("rows", result.rows).toInt();
    result.columns = settings.value("columns", result.columns).toInt();
    result.columnSpacing = settings.value("columnSpacing", result.columnSpacing).toDouble();
    result.rowSpacing = settings.value("rowSpacing", result.rowSpacing).toDouble();
    settings.endGroup();

    if (!(result.spacing > 0.0))
    {
        result.spacing = MultiplySettings().spacing;
    }
    result.count = qBound(1, result.count, int(pdf::PDFMarkupMultiplier::MAXIMAL_COPY_COUNT));
    result.rows = qBound(1, result.rows, int(pdf::PDFMarkupMultiplier::MAXIMAL_COPY_COUNT));
    result.columns = qBound(1, result.columns, int(pdf::PDFMarkupMultiplier::MAXIMAL_COPY_COUNT));
    return result;
}

void MultiplySettings::save() const
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("DimensionsPlugin_Multiply");
    settings.setValue("layout", int(layout));
    settings.setValue("byCount", distribution == pdf::PDFMarkupMultiplier::Distribution::Count);
    settings.setValue("spacing", spacing);
    settings.setValue("count", count);
    settings.setValue("includeStart", includeStart);
    settings.setValue("rows", rows);
    settings.setValue("columns", columns);
    settings.setValue("columnSpacing", columnSpacing);
    settings.setValue("rowSpacing", rowSpacing);
    settings.endGroup();
}

MultiplyDialog::MultiplyDialog(const MultiplySettings& settings,
                               const QString& unitSymbol,
                               const QString& scaleText,
                               bool selectedLineAvailable,
                               int markupCount,
                               QWidget* parent) :
    BaseClass(parent)
{
    setWindowTitle(tr("Multiply"));
    setObjectName("dimensiontool_MultiplyDialog");

    QVBoxLayout* mainLayout = new QVBoxLayout(this);

    QLabel* introLabel = new QLabel(markupCount == 1 ? tr("Copies of the selected markup are placed at a set spacing.")
                                                     : tr("Copies of the %1 selected markups are placed at a set spacing, they keep their positions to each other.").arg(markupCount), this);
    introLabel->setWordWrap(true);
    mainLayout->addWidget(introLabel);

    // Where the copies go
    QGroupBox* layoutGroupBox = new QGroupBox(tr("Place the copies"), this);
    QVBoxLayout* layoutGroupLayout = new QVBoxLayout(layoutGroupBox);
    m_drawnPathButton = new QRadioButton(tr("Along a line I draw (click the points, double click to finish)"), layoutGroupBox);
    m_selectedLineButton = new QRadioButton(tr("Along the selected line markup"), layoutGroupBox);
    m_gridButton = new QRadioButton(tr("In rows and columns"), layoutGroupBox);
    m_drawnPathButton->setObjectName("multiply_DrawnPathButton");
    m_selectedLineButton->setObjectName("multiply_SelectedLineButton");
    m_gridButton->setObjectName("multiply_GridButton");
    m_selectedLineButton->setEnabled(selectedLineAvailable);
    if (!selectedLineAvailable)
    {
        m_selectedLineButton->setToolTip(tr("Select a line or polyline markup together with the markups to be copied, the copies are then placed along it"));
    }
    layoutGroupLayout->addWidget(m_drawnPathButton);
    layoutGroupLayout->addWidget(m_selectedLineButton);
    layoutGroupLayout->addWidget(m_gridButton);
    mainLayout->addWidget(layoutGroupBox);

    QButtonGroup* layoutButtons = new QButtonGroup(this);
    layoutButtons->addButton(m_drawnPathButton);
    layoutButtons->addButton(m_selectedLineButton);
    layoutButtons->addButton(m_gridButton);

    m_pages = new QStackedWidget(this);

    // Spacing along a path
    QGroupBox* pathGroupBox = new QGroupBox(tr("Spacing along the line"), m_pages);
    QFormLayout* pathLayout = new QFormLayout(pathGroupBox);
    m_spacingButton = new QRadioButton(tr("Every"), pathGroupBox);
    m_spacingEdit = new QDoubleSpinBox(pathGroupBox);
    m_spacingEdit->setObjectName("multiply_SpacingEdit");
    m_spacingEdit->setDecimals(2);
    m_spacingEdit->setRange(0.01, 1e7);
    m_spacingEdit->setSuffix(QString(" %1").arg(unitSymbol));
    m_countButton = new QRadioButton(tr("Number of copies"), pathGroupBox);
    m_countEdit = new QSpinBox(pathGroupBox);
    m_countEdit->setObjectName("multiply_CountEdit");
    m_countEdit->setRange(1, int(pdf::PDFMarkupMultiplier::MAXIMAL_COPY_COUNT));
    m_spacingButton->setObjectName("multiply_SpacingButton");
    m_countButton->setObjectName("multiply_CountButton");
    m_includeStartCheckBox = new QCheckBox(tr("Also place a copy at the start of the line"), pathGroupBox);
    m_includeStartCheckBox->setObjectName("multiply_IncludeStartCheckBox");
    m_includeStartCheckBox->setToolTip(tr("Leave it off, when the line starts at the original markup, so it is not copied onto itself"));
    pathLayout->addRow(m_spacingButton, m_spacingEdit);
    pathLayout->addRow(m_countButton, m_countEdit);
    pathLayout->addRow(m_includeStartCheckBox);
    QButtonGroup* distributionButtons = new QButtonGroup(this);
    distributionButtons->addButton(m_spacingButton);
    distributionButtons->addButton(m_countButton);
    m_pages->addWidget(pathGroupBox);

    // Rows and columns
    QGroupBox* gridGroupBox = new QGroupBox(tr("Rows and columns"), m_pages);
    QFormLayout* gridLayout = new QFormLayout(gridGroupBox);
    m_columnsEdit = new QSpinBox(gridGroupBox);
    m_columnsEdit->setObjectName("multiply_ColumnsEdit");
    m_rowsEdit = new QSpinBox(gridGroupBox);
    m_rowsEdit->setObjectName("multiply_RowsEdit");
    m_columnsEdit->setRange(1, int(pdf::PDFMarkupMultiplier::MAXIMAL_COPY_COUNT));
    m_rowsEdit->setRange(1, int(pdf::PDFMarkupMultiplier::MAXIMAL_COPY_COUNT));
    m_columnSpacingEdit = new QDoubleSpinBox(gridGroupBox);
    m_columnSpacingEdit->setObjectName("multiply_ColumnSpacingEdit");
    m_rowSpacingEdit = new QDoubleSpinBox(gridGroupBox);
    m_rowSpacingEdit->setObjectName("multiply_RowSpacingEdit");
    for (QDoubleSpinBox* spinBox : { m_columnSpacingEdit, m_rowSpacingEdit })
    {
        spinBox->setDecimals(2);
        spinBox->setRange(-1e7, 1e7);
        spinBox->setSuffix(QString(" %1").arg(unitSymbol));
    }
    m_columnSpacingEdit->setToolTip(tr("Distance of the columns, to the right on the screen (a negative distance to the left)"));
    m_rowSpacingEdit->setToolTip(tr("Distance of the rows, down on the screen (a negative distance up)"));
    gridLayout->addRow(tr("Columns:"), m_columnsEdit);
    gridLayout->addRow(tr("Distance of the columns:"), m_columnSpacingEdit);
    gridLayout->addRow(tr("Rows:"), m_rowsEdit);
    gridLayout->addRow(tr("Distance of the rows:"), m_rowSpacingEdit);
    m_pages->addWidget(gridGroupBox);

    mainLayout->addWidget(m_pages);

    QLabel* scaleLabel = new QLabel(tr("Scale: %1").arg(scaleText), this);
    scaleLabel->setObjectName("multiply_ScaleLabel");
    scaleLabel->setWordWrap(true);
    mainLayout->addWidget(scaleLabel);

    m_hintLabel = new QLabel(this);
    m_hintLabel->setWordWrap(true);
    mainLayout->addWidget(m_hintLabel);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName("multiply_SummaryLabel");
    m_summaryLabel->setWordWrap(true);
    QFont summaryFont = m_summaryLabel->font();
    summaryFont.setBold(true);
    m_summaryLabel->setFont(summaryFont);
    m_summaryLabel->setVisible(false);
    mainLayout->addWidget(m_summaryLabel);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_okButton = buttonBox->button(QDialogButtonBox::Ok);
    mainLayout->addWidget(buttonBox);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &MultiplyDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &MultiplyDialog::reject);

    // Initial values
    MultiplySettings::Layout initialLayout = settings.layout;
    if (initialLayout == MultiplySettings::Layout::SelectedLine && !selectedLineAvailable)
    {
        initialLayout = MultiplySettings::Layout::DrawnPath;
    }
    else if (selectedLineAvailable)
    {
        // The user selected the line together with the markups on purpose
        initialLayout = MultiplySettings::Layout::SelectedLine;
    }

    switch (initialLayout)
    {
        case MultiplySettings::Layout::DrawnPath:
            m_drawnPathButton->setChecked(true);
            break;
        case MultiplySettings::Layout::SelectedLine:
            m_selectedLineButton->setChecked(true);
            break;
        case MultiplySettings::Layout::Grid:
            m_gridButton->setChecked(true);
            break;
    }

    const bool byCount = settings.distribution == pdf::PDFMarkupMultiplier::Distribution::Count;
    m_spacingButton->setChecked(!byCount);
    m_countButton->setChecked(byCount);
    m_spacingEdit->setValue(settings.spacing);
    m_countEdit->setValue(settings.count);
    m_includeStartCheckBox->setChecked(settings.includeStart);
    m_rowsEdit->setValue(settings.rows);
    m_columnsEdit->setValue(settings.columns);
    m_columnSpacingEdit->setValue(settings.columnSpacing);
    m_rowSpacingEdit->setValue(settings.rowSpacing);

    updateControls();

    auto onChanged = [this]()
    {
        updateControls();
        Q_EMIT settingsChanged();
    };

    for (QRadioButton* button : { m_drawnPathButton, m_selectedLineButton, m_gridButton, m_spacingButton, m_countButton })
    {
        connect(button, &QRadioButton::toggled, this, [onChanged](bool checked) { if (checked) { onChanged(); } });
    }
    for (QDoubleSpinBox* spinBox : { m_spacingEdit, m_columnSpacingEdit, m_rowSpacingEdit })
    {
        connect(spinBox, &QDoubleSpinBox::valueChanged, this, onChanged);
    }
    for (QSpinBox* spinBox : { m_countEdit, m_rowsEdit, m_columnsEdit })
    {
        connect(spinBox, &QSpinBox::valueChanged, this, onChanged);
    }
    connect(m_includeStartCheckBox, &QCheckBox::toggled, this, onChanged);
}

MultiplySettings MultiplyDialog::getSettings() const
{
    MultiplySettings settings;

    if (m_selectedLineButton->isChecked())
    {
        settings.layout = MultiplySettings::Layout::SelectedLine;
    }
    else if (m_gridButton->isChecked())
    {
        settings.layout = MultiplySettings::Layout::Grid;
    }
    else
    {
        settings.layout = MultiplySettings::Layout::DrawnPath;
    }

    settings.distribution = m_countButton->isChecked() ? pdf::PDFMarkupMultiplier::Distribution::Count : pdf::PDFMarkupMultiplier::Distribution::Spacing;
    settings.spacing = m_spacingEdit->value();
    settings.count = m_countEdit->value();
    settings.includeStart = m_includeStartCheckBox->isChecked();
    settings.rows = m_rowsEdit->value();
    settings.columns = m_columnsEdit->value();
    settings.columnSpacing = m_columnSpacingEdit->value();
    settings.rowSpacing = m_rowSpacingEdit->value();
    return settings;
}

void MultiplyDialog::setSummary(const QString& text, bool isValid)
{
    m_summaryLabel->setText(text);
    m_summaryLabel->setVisible(!text.isEmpty());
    m_okButton->setEnabled(isValid);
}

void MultiplyDialog::updateControls()
{
    const MultiplySettings settings = getSettings();
    const bool isGrid = settings.layout == MultiplySettings::Layout::Grid;
    m_pages->setCurrentIndex(isGrid ? 1 : 0);

    const bool byCount = settings.distribution == pdf::PDFMarkupMultiplier::Distribution::Count;
    m_spacingEdit->setEnabled(!byCount);
    m_countEdit->setEnabled(byCount);

    switch (settings.layout)
    {
        case MultiplySettings::Layout::DrawnPath:
            m_hintLabel->setText(tr("After OK, click the points of the line on the sheet, starting at the original markup. "
                                    "The copies are shown while you draw. Double click or press Enter to place them, "
                                    "Backspace removes the last point, Escape cancels."));
            break;
        case MultiplySettings::Layout::SelectedLine:
            m_hintLabel->setText(tr("The copies are placed along the selected line from its first point, the line itself is not copied. "
                                    "They are shown on the sheet now."));
            break;
        case MultiplySettings::Layout::Grid:
            m_hintLabel->setText(tr("The original markup is the first copy of the first row. The copies are shown on the sheet now."));
            break;
    }

    if (settings.layout == MultiplySettings::Layout::DrawnPath)
    {
        // Nothing to count before the line is drawn
        setSummary(QString(), true);
    }
}

}   // namespace pdfplugin
