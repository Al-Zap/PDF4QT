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


#include "lightingdialogs.h"

#include "pdfwidgetutils.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QPainter>
#include <QPixmap>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

#include <cmath>
#include <limits>

namespace pdfplugin
{

/// Helper functions of the dialogs
class LightingDialogsHelper
{
public:
    LightingDialogsHelper() = delete;

    /// Fills the table widget by the rows
    static void fillTable(QTableWidget* tableWidget, const std::vector<QStringList>& rows, int boldRow);
};

void LightingDialogsHelper::fillTable(QTableWidget* tableWidget, const std::vector<QStringList>& rows, int boldRow)
{
    int columnCount = 0;
    for (const QStringList& row : rows)
    {
        columnCount = qMax(columnCount, int(row.size()));
    }

    tableWidget->clear();
    tableWidget->setRowCount(int(rows.size()));
    tableWidget->setColumnCount(columnCount);

    for (int i = 0; i < int(rows.size()); ++i)
    {
        for (int j = 0; j < rows[i].size(); ++j)
        {
            QTableWidgetItem* item = new QTableWidgetItem(rows[i][j]);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            if (i == boldRow)
            {
                QFont font = item->font();
                font.setBold(true);
                item->setFont(font);
            }
            tableWidget->setItem(i, j, item);
        }
    }

    tableWidget->resizeColumnsToContents();
}

FootcandleStatsDialog::FootcandleStatsDialog(const FootcandleValues& values, const FootcandleSettings& settings, QWidget* parent) :
    QDialog(parent),
    m_values(values)
{
    setWindowTitle(tr("Footcandle Grid Statistics"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    QFormLayout* formLayout = new QFormLayout();

    m_labelEdit = new QLineEdit(settings.label, this);
    m_labelEdit->setPlaceholderText(tr("Parking Lot"));
    m_labelEdit->setObjectName("labelEdit");
    formLayout->addRow(tr("Area name:"), m_labelEdit);

    m_unitComboBox = new QComboBox(this);
    m_unitComboBox->setObjectName("unitComboBox");
    m_unitComboBox->addItem(tr("Footcandles (fc)"), QStringLiteral("fc"));
    m_unitComboBox->addItem(tr("Lux (lx)"), QStringLiteral("lx"));
    m_unitComboBox->setCurrentIndex(qMax(0, m_unitComboBox->findData(settings.unit)));
    formLayout->addRow(tr("Values are in:"), m_unitComboBox);

    m_ignoreZerosCheckBox = new QCheckBox(tr("Leave out the points with the value 0.0"), this);
    m_ignoreZerosCheckBox->setObjectName("ignoreZerosCheckBox");
    m_ignoreZerosCheckBox->setChecked(settings.ignoreZeros);
    formLayout->addRow(QString(), m_ignoreZerosCheckBox);
    layout->addLayout(formLayout);

    QGroupBox* resultsGroupBox = new QGroupBox(tr("Statistics"), this);
    QFormLayout* resultsLayout = new QFormLayout(resultsGroupBox);
    auto createLabel = [this](const char* name)
    {
        QLabel* label = new QLabel(this);
        label->setObjectName(name);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        QFont font = label->font();
        font.setBold(true);
        label->setFont(font);
        return label;
    };
    m_countLabel = createLabel("countLabel");
    m_averageLabel = createLabel("averageLabel");
    m_maximumLabel = createLabel("maximumLabel");
    m_minimumLabel = createLabel("minimumLabel");
    m_averageToMinimumLabel = createLabel("averageToMinimumLabel");
    m_maximumToMinimumLabel = createLabel("maximumToMinimumLabel");
    resultsLayout->addRow(tr("Calculation points:"), m_countLabel);
    resultsLayout->addRow(tr("Average:"), m_averageLabel);
    resultsLayout->addRow(tr("Maximum:"), m_maximumLabel);
    resultsLayout->addRow(tr("Minimum:"), m_minimumLabel);
    resultsLayout->addRow(tr("Avg:Min:"), m_averageToMinimumLabel);
    resultsLayout->addRow(tr("Max:Min:"), m_maximumToMinimumLabel);
    layout->addWidget(resultsGroupBox);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_placeButton = buttonBox->addButton(tr("Place Table on Sheet"), QDialogButtonBox::AcceptRole);
    m_placeButton->setObjectName("placeButton");
    m_placeButton->setDefault(true);
    m_codeCheckButton = buttonBox->addButton(tr("Check Against Code..."), QDialogButtonBox::ActionRole);
    m_codeCheckButton->setObjectName("codeCheckButton");
    m_codeCheckButton->setToolTip(tr("Compare the statistics with the targets of a lighting code (IES, ordinance) and show pass or fail"));
    connect(m_placeButton, &QPushButton::clicked, this, [this]() { done(PlaceResult); });
    connect(m_codeCheckButton, &QPushButton::clicked, this, [this]() { done(CodeCheckResult); });
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttonBox);

    connect(m_ignoreZerosCheckBox, &QCheckBox::toggled, this, &FootcandleStatsDialog::updateStatistics);
    connect(m_unitComboBox, &QComboBox::currentIndexChanged, this, &FootcandleStatsDialog::updateStatistics);

    updateStatistics();
    pdf::PDFWidgetUtils::style(this);
}

FootcandleSettings FootcandleStatsDialog::getSettings() const
{
    FootcandleSettings settings;
    settings.ignoreZeros = m_ignoreZerosCheckBox->isChecked();
    settings.unit = m_unitComboBox->currentData().toString();
    settings.label = m_labelEdit->text().trimmed();
    return settings;
}

FootcandleStatistics FootcandleStatsDialog::getStatistics() const
{
    return FootcandleStatistics::compute(m_values, m_ignoreZerosCheckBox->isChecked());
}

QString FootcandleStatsDialog::getText() const
{
    const FootcandleSettings settings = getSettings();
    const LightingTable table = FootcandleGrid::createTable(getStatistics(), settings.label, settings.unit);
    return LightingTableWriter::getText(table);
}

void FootcandleStatsDialog::updateStatistics()
{
    const FootcandleStatistics statistics = getStatistics();
    const QString unit = m_unitComboBox->currentData().toString();

    m_countLabel->setText(QString::number(statistics.count));
    m_placeButton->setEnabled(statistics.isValid());
    m_codeCheckButton->setEnabled(statistics.isValid());

    if (!statistics.isValid())
    {
        const QString none = tr("-");
        m_averageLabel->setText(none);
        m_maximumLabel->setText(none);
        m_minimumLabel->setText(none);
        m_averageToMinimumLabel->setText(none);
        m_maximumToMinimumLabel->setText(none);
        return;
    }

    m_averageLabel->setText(QString("%1 %2").arg(statistics.average, 0, 'f', statistics.decimals).arg(unit));
    m_maximumLabel->setText(QString("%1 %2").arg(statistics.maximum, 0, 'f', statistics.decimals).arg(unit));
    m_minimumLabel->setText(QString("%1 %2").arg(statistics.minimum, 0, 'f', statistics.decimals).arg(unit));
    m_averageToMinimumLabel->setText(FootcandleGrid::formatRatio(statistics.getAverageToMinimum(), statistics.hasRatios()));
    m_maximumToMinimumLabel->setText(FootcandleGrid::formatRatio(statistics.getMaximumToMinimum(), statistics.hasRatios()));
}

LightingCodeCheckDialog::LightingCodeCheckDialog(const LightingCalcAreas& areas, const LightingCriteria& criteria, const LightingCriteriaList& userPresets, QWidget* parent) :
    QDialog(parent),
    m_areas(areas),
    m_userPresets(userPresets),
    m_unit(criteria.unit == QLatin1String("lx") ? QStringLiteral("lx") : QStringLiteral("fc")),
    m_updating(false),
    m_limitSpinBoxes()
{
    setWindowTitle(tr("Lighting Code Check"));

    // Values of the areas are shown in the unit of the targets
    for (LightingCalcArea& area : m_areas)
    {
        area.average = LightingCodeCheck::convertIlluminance(area.average, area.unit, m_unit);
        area.maximum = LightingCodeCheck::convertIlluminance(area.maximum, area.unit, m_unit);
        area.minimum = LightingCodeCheck::convertIlluminance(area.minimum, area.unit, m_unit);
        area.unit = m_unit;
    }

    QVBoxLayout* layout = new QVBoxLayout(this);

    m_sourceLabel = new QLabel(this);
    m_sourceLabel->setObjectName("sourceLabel");
    m_sourceLabel->setWordWrap(true);
    m_sourceLabel->setVisible(false);
    layout->addWidget(m_sourceLabel);

    QGroupBox* targetsGroupBox = new QGroupBox(tr("Targets"), this);
    QVBoxLayout* targetsLayout = new QVBoxLayout(targetsGroupBox);

    QHBoxLayout* presetLayout = new QHBoxLayout();
    m_presetComboBox = new QComboBox(this);
    m_presetComboBox->setObjectName("presetComboBox");
    m_presetComboBox->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_savePresetButton = new QPushButton(tr("Save Preset..."), this);
    m_savePresetButton->setObjectName("savePresetButton");
    m_deletePresetButton = new QPushButton(tr("Delete Preset"), this);
    m_deletePresetButton->setObjectName("deletePresetButton");
    presetLayout->addWidget(new QLabel(tr("Preset:"), this));
    presetLayout->addWidget(m_presetComboBox, 1);
    presetLayout->addWidget(m_savePresetButton);
    presetLayout->addWidget(m_deletePresetButton);
    targetsLayout->addLayout(presetLayout);

    QGridLayout* limitsLayout = new QGridLayout();
    static constexpr const char* spinBoxNames[] = { "minAverageSpinBox", "maxAverageSpinBox", "minMinimumSpinBox", "maxMaximumSpinBox", "maxAverageToMinimumSpinBox", "maxMaximumToMinimumSpinBox" };
    for (size_t i = 0; i < m_limitSpinBoxes.size(); ++i)
    {
        const LightingCriterion criterion = LightingCriterion(i);
        QDoubleSpinBox* spinBox = new QDoubleSpinBox(this);
        spinBox->setObjectName(spinBoxNames[i]);
        spinBox->setRange(0.0, 100000.0);
        spinBox->setDecimals(2);
        spinBox->setSingleStep(LightingCodeCheck::isRatio(criterion) ? 1.0 : 0.1);
        spinBox->setSpecialValueText(tr("Not checked"));
        spinBox->setSuffix(LightingCodeCheck::isRatio(criterion) ? QStringLiteral(":1") : QString());
        m_limitSpinBoxes[i] = spinBox;

        const int row = int(i) / 2;
        const int column = (int(i) % 2) * 2;
        limitsLayout->addWidget(new QLabel(LightingCodeCheck::getCriterionName(criterion) + QStringLiteral(":"), this), row, column);
        limitsLayout->addWidget(spinBox, row, column + 1);
        connect(spinBox, &QDoubleSpinBox::valueChanged, this, &LightingCodeCheckDialog::onLimitChanged);
    }

    m_unitComboBox = new QComboBox(this);
    m_unitComboBox->setObjectName("unitComboBox");
    m_unitComboBox->addItem(tr("Footcandles (fc)"), QStringLiteral("fc"));
    m_unitComboBox->addItem(tr("Lux (lx)"), QStringLiteral("lx"));
    m_unitComboBox->setCurrentIndex(qMax(0, m_unitComboBox->findData(m_unit)));
    limitsLayout->addWidget(new QLabel(tr("Illuminance in:"), this), 3, 0);
    limitsLayout->addWidget(m_unitComboBox, 3, 1);
    targetsLayout->addLayout(limitsLayout);
    layout->addWidget(targetsGroupBox);

    QGroupBox* areasGroupBox = new QGroupBox(tr("Calculation Areas"), this);
    QVBoxLayout* areasLayout = new QVBoxLayout(areasGroupBox);
    m_areasTable = new QTableWidget(this);
    m_areasTable->setObjectName("areasTable");
    m_areasTable->setColumnCount(7);
    m_areasTable->verticalHeader()->setVisible(false);
    m_areasTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_areasTable->horizontalHeader()->setStretchLastSection(true);
    m_areasTable->setWordWrap(false);
    m_areasTable->setMinimumSize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(780, 220)));
    areasLayout->addWidget(m_areasTable);

    QHBoxLayout* areaButtonsLayout = new QHBoxLayout();
    QPushButton* addAreaButton = new QPushButton(tr("Add Area"), this);
    addAreaButton->setObjectName("addAreaButton");
    addAreaButton->setToolTip(tr("Add a row and type the values of an area (for example from a calculation summary, which is not text)"));
    QPushButton* removeAreaButton = new QPushButton(tr("Remove Area"), this);
    removeAreaButton->setObjectName("removeAreaButton");
    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName("summaryLabel");
    QFont summaryFont = m_summaryLabel->font();
    summaryFont.setBold(true);
    m_summaryLabel->setFont(summaryFont);
    areaButtonsLayout->addWidget(addAreaButton);
    areaButtonsLayout->addWidget(removeAreaButton);
    areaButtonsLayout->addStretch(1);
    areaButtonsLayout->addWidget(m_summaryLabel);
    areasLayout->addLayout(areaButtonsLayout);
    layout->addWidget(areasGroupBox, 1);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton* copyButton = buttonBox->addButton(tr("Copy"), QDialogButtonBox::ActionRole);
    copyButton->setObjectName("copyButton");
    m_placeButton = buttonBox->addButton(tr("Place Table on Sheet"), QDialogButtonBox::AcceptRole);
    m_placeButton->setObjectName("placeButton");
    m_placeButton->setDefault(true);
    connect(copyButton, &QPushButton::clicked, this, [this]() { QApplication::clipboard()->setText(getText()); });
    connect(m_placeButton, &QPushButton::clicked, this, [this]() { done(PlaceResult); });
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttonBox);

    connect(m_presetComboBox, &QComboBox::currentIndexChanged, this, &LightingCodeCheckDialog::onPresetChanged);
    connect(m_unitComboBox, &QComboBox::currentIndexChanged, this, &LightingCodeCheckDialog::onUnitChanged);
    connect(m_savePresetButton, &QPushButton::clicked, this, &LightingCodeCheckDialog::onSavePresetClicked);
    connect(m_deletePresetButton, &QPushButton::clicked, this, &LightingCodeCheckDialog::deletePreset);
    connect(addAreaButton, &QPushButton::clicked, this, &LightingCodeCheckDialog::onAddArea);
    connect(removeAreaButton, &QPushButton::clicked, this, &LightingCodeCheckDialog::onRemoveArea);
    connect(m_areasTable, &QTableWidget::cellChanged, this, &LightingCodeCheckDialog::onCellChanged);

    // The preset of the same name is selected, otherwise the targets are custom
    LightingCriteria initialCriteria = criteria;
    initialCriteria.unit = m_unit;
    setCriteria(initialCriteria);
    fillPresets(-1);
    const int presetIndex = m_presetComboBox->findText(criteria.name);
    {
        QSignalBlocker blocker(m_presetComboBox);
        m_presetComboBox->setCurrentIndex(criteria.name.isEmpty() || presetIndex == -1 ? 0 : presetIndex);
    }
    m_deletePresetButton->setEnabled(m_presetComboBox->currentData().toInt() >= USER_PRESET_OFFSET);

    fillAreas();
    updateResults();
    pdf::PDFWidgetUtils::style(this);
}

void LightingCodeCheckDialog::setSourceText(const QString& text)
{
    m_sourceLabel->setText(text);
    m_sourceLabel->setVisible(!text.isEmpty());
}

LightingCriteria LightingCodeCheckDialog::getCriteria() const
{
    LightingCriteria criteria;
    criteria.unit = m_unit;
    for (size_t i = 0; i < m_limitSpinBoxes.size(); ++i)
    {
        const pdf::PDFReal value = m_limitSpinBoxes[i]->value();
        criteria.limits[i] = (value > 0.0 && qAbs(value - m_exactLimits[i]) < 0.00501) ? m_exactLimits[i] : value;
    }
    if (m_presetComboBox->currentData().toInt() >= 0)
    {
        criteria.name = m_presetComboBox->currentText();
    }
    return criteria;
}

void LightingCodeCheckDialog::savePreset(const QString& name)
{
    const QString trimmedName = name.trimmed();
    if (trimmedName.isEmpty())
    {
        return;
    }

    LightingCriteria criteria = getCriteria();
    criteria.name = trimmedName;

    auto it = std::find_if(m_userPresets.begin(), m_userPresets.end(), [&trimmedName](const LightingCriteria& preset) { return preset.name == trimmedName; });
    int index = 0;
    if (it != m_userPresets.end())
    {
        *it = criteria;
        index = int(it - m_userPresets.begin());
    }
    else
    {
        index = int(m_userPresets.size());
        m_userPresets.push_back(criteria);
    }

    fillPresets(USER_PRESET_OFFSET + index);
}

void LightingCodeCheckDialog::deletePreset()
{
    const int index = m_presetComboBox->currentData().toInt() - USER_PRESET_OFFSET;
    if (index < 0 || index >= int(m_userPresets.size()))
    {
        return;
    }

    m_userPresets.erase(m_userPresets.begin() + index);
    fillPresets(-1);
}

QString LightingCodeCheckDialog::getText() const
{
    return LightingTableWriter::getText(LightingCodeCheck::createTable(m_areas, getCriteria()));
}

void LightingCodeCheckDialog::fillPresets(int selectData)
{
    QSignalBlocker blocker(m_presetComboBox);
    m_presetComboBox->clear();
    m_presetComboBox->addItem(tr("Custom"), -1);

    const LightingCriteriaList presets = LightingCodeCheck::getPresets();
    for (int i = 0; i < int(presets.size()); ++i)
    {
        m_presetComboBox->addItem(presets[i].name, i);
    }
    for (int i = 0; i < int(m_userPresets.size()); ++i)
    {
        m_presetComboBox->addItem(m_userPresets[i].name, USER_PRESET_OFFSET + i);
    }

    m_presetComboBox->setCurrentIndex(qMax(0, m_presetComboBox->findData(selectData)));
    m_deletePresetButton->setEnabled(selectData >= USER_PRESET_OFFSET);
}

void LightingCodeCheckDialog::setCriteria(const LightingCriteria& criteria)
{
    m_updating = true;
    const QString unit = criteria.unit == QLatin1String("lx") ? QStringLiteral("lx") : QStringLiteral("fc");
    for (size_t i = 0; i < m_limitSpinBoxes.size(); ++i)
    {
        pdf::PDFReal limit = criteria.limits[i];
        if (!LightingCodeCheck::isRatio(LightingCriterion(i)))
        {
            limit = LightingCodeCheck::convertIlluminance(limit, unit, m_unit);
            m_limitSpinBoxes[i]->setSuffix(QStringLiteral(" ") + m_unit);
        }
        m_exactLimits[i] = limit;
        m_limitSpinBoxes[i]->setValue(limit);
    }
    m_updating = false;
}

void LightingCodeCheckDialog::fillAreas()
{
    m_updating = true;

    m_areasTable->setHorizontalHeaderLabels({ tr("Area"), tr("Avg (%1)").arg(m_unit), tr("Max (%1)").arg(m_unit), tr("Min (%1)").arg(m_unit), tr("Avg:Min"), tr("Max:Min"), tr("Result") });
    m_areasTable->setRowCount(int(m_areas.size()));

    for (int i = 0; i < int(m_areas.size()); ++i)
    {
        const LightingCalcArea& area = m_areas[i];
        const QStringList cells = { area.label,
                                    LightingCodeCheck::formatValue(area.average, area.decimals),
                                    LightingCodeCheck::formatValue(area.maximum, area.decimals),
                                    LightingCodeCheck::formatValue(area.minimum, area.decimals),
                                    LightingCodeCheck::formatRatio(area.getAverageToMinimum()),
                                    LightingCodeCheck::formatRatio(area.getMaximumToMinimum()) };
        for (int j = 0; j < int(cells.size()); ++j)
        {
            QTableWidgetItem* item = new QTableWidgetItem(cells[j]);
            if (j > 0)
            {
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            }
            m_areasTable->setItem(i, j, item);
        }

        QTableWidgetItem* resultItem = new QTableWidgetItem();
        resultItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        m_areasTable->setItem(i, 6, resultItem);
    }

    m_updating = false;
}

void LightingCodeCheckDialog::updateResults()
{
    m_updating = true;

    const LightingCriteria criteria = getCriteria();
    int passed = 0;
    int failed = 0;
    int missing = 0;
    for (int i = 0; i < int(m_areas.size()); ++i)
    {
        const LightingAreaCheck check = LightingCodeCheck::check(m_areas[i], criteria);
        const LightingCheckStatus status = check.getStatus();
        switch (status)
        {
            case LightingCheckStatus::Pass:
                ++passed;
                break;
            case LightingCheckStatus::Fail:
                ++failed;
                break;
            case LightingCheckStatus::Missing:
                ++missing;
                break;
        }

        QTableWidgetItem* item = m_areasTable->item(i, 6);
        item->setText(LightingCodeCheck::formatResult(check, m_unit));
        item->setForeground(LightingCodeCheck::getStatusColor(status));
        QFont font = item->font();
        font.setBold(true);
        item->setFont(font);
        item->setToolTip(item->text());
    }

    m_areasTable->resizeColumnsToContents();

    QStringList summary;
    if (!criteria.hasLimits())
    {
        summary << tr("Set at least one target or choose a preset.");
    }
    else if (m_areas.empty())
    {
        summary << tr("No areas. Add an area and type its values.");
    }
    else
    {
        if (passed > 0)
        {
            summary << tr("Pass: %1").arg(passed);
        }
        if (failed > 0)
        {
            summary << tr("Fail: %1").arg(failed);
        }
        if (missing > 0)
        {
            summary << tr("Missing values: %1").arg(missing);
        }
    }
    m_summaryLabel->setText(summary.join(QLatin1String(", ")));

    QPalette palette = m_summaryLabel->palette();
    if (criteria.hasLimits() && !m_areas.empty())
    {
        palette.setColor(QPalette::WindowText, LightingCodeCheck::getStatusColor(failed > 0 ? LightingCheckStatus::Fail : (missing > 0 ? LightingCheckStatus::Missing : LightingCheckStatus::Pass)));
    }
    m_summaryLabel->setPalette(palette);

    m_placeButton->setEnabled(!m_areas.empty() && criteria.hasLimits());
    m_updating = false;
}

void LightingCodeCheckDialog::onPresetChanged()
{
    const int data = m_presetComboBox->currentData().toInt();
    m_deletePresetButton->setEnabled(data >= USER_PRESET_OFFSET);

    const LightingCriteriaList presets = LightingCodeCheck::getPresets();
    if (data >= 0 && data < int(presets.size()))
    {
        setCriteria(presets[data]);
    }
    else if (data >= USER_PRESET_OFFSET && data - USER_PRESET_OFFSET < int(m_userPresets.size()))
    {
        setCriteria(m_userPresets[data - USER_PRESET_OFFSET]);
    }

    updateResults();
}

void LightingCodeCheckDialog::onLimitChanged()
{
    if (m_updating)
    {
        return;
    }

    // Edited targets are no longer the preset
    if (m_presetComboBox->currentIndex() != 0)
    {
        QSignalBlocker blocker(m_presetComboBox);
        m_presetComboBox->setCurrentIndex(0);
        m_deletePresetButton->setEnabled(false);
    }
    updateResults();
}

void LightingCodeCheckDialog::onUnitChanged()
{
    const QString unit = m_unitComboBox->currentData().toString();
    if (unit == m_unit)
    {
        return;
    }

    LightingCriteria criteria = getCriteria();
    for (LightingCalcArea& area : m_areas)
    {
        area.average = LightingCodeCheck::convertIlluminance(area.average, m_unit, unit);
        area.maximum = LightingCodeCheck::convertIlluminance(area.maximum, m_unit, unit);
        area.minimum = LightingCodeCheck::convertIlluminance(area.minimum, m_unit, unit);
        area.unit = unit;

        // Two decimals of the converted footcandles (2.5 lx are 0.23 fc, not 0.2 fc)
        area.decimals = unit == QLatin1String("lx") ? 0 : 2;
    }

    m_unit = unit;
    setCriteria(criteria);
    fillAreas();
    updateResults();
}

void LightingCodeCheckDialog::onCellChanged(int row, int column)
{
    if (m_updating || row < 0 || row >= int(m_areas.size()))
    {
        return;
    }

    LightingCalcArea& area = m_areas[row];
    const QString text = m_areasTable->item(row, column)->text().trimmed();

    if (column == 0)
    {
        area.label = text;
        updateResults();
        return;
    }

    pdf::PDFReal value = std::numeric_limits<pdf::PDFReal>::quiet_NaN();
    int decimals = 0;
    if (!text.isEmpty() && text != QLatin1String("-") && !LightingCodeCheck::parseValue(QString(text).replace(QChar(','), QChar('.')), &value, &decimals, nullptr))
    {
        value = std::numeric_limits<pdf::PDFReal>::quiet_NaN();
    }

    switch (column)
    {
        case 1:
            area.average = value;
            break;
        case 2:
            area.maximum = value;
            break;
        case 3:
            area.minimum = value;
            break;
        case 4:
            area.averageToMinimum = value;
            break;
        case 5:
            area.maximumToMinimum = value;
            break;
        default:
            break;
    }

    if (column >= 1 && column <= 3)
    {
        // Ratios of the table no longer belong to the changed values
        area.averageToMinimum = std::numeric_limits<pdf::PDFReal>::quiet_NaN();
        area.maximumToMinimum = std::numeric_limits<pdf::PDFReal>::quiet_NaN();
        area.decimals = qBound(area.decimals, decimals, 2);
    }

    fillAreas();
    updateResults();
}

void LightingCodeCheckDialog::onAddArea()
{
    LightingCalcArea area;
    area.label = tr("Area %1").arg(m_areas.size() + 1);
    area.unit = m_unit;
    m_areas.push_back(area);
    fillAreas();
    updateResults();
    m_areasTable->setCurrentCell(int(m_areas.size()) - 1, 1);
}

void LightingCodeCheckDialog::onRemoveArea()
{
    const int row = m_areasTable->currentRow();
    if (row < 0 || row >= int(m_areas.size()))
    {
        return;
    }

    m_areas.erase(m_areas.begin() + row);
    fillAreas();
    updateResults();
}

void LightingCodeCheckDialog::onSavePresetClicked()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Save Preset"), tr("Name of the preset (for example the township and the zone):"), QLineEdit::Normal, QString(), &ok);
    if (ok)
    {
        savePreset(name);
    }
}

FixtureScheduleDialog::FixtureScheduleDialog(const FixtureScheduleTable& table, QWidget* parent) :
    QDialog(parent),
    m_table(table)
{
    setWindowTitle(tr("Fixture Schedule"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    QFormLayout* formLayout = new QFormLayout();

    m_headerRowSpinBox = new QSpinBox(this);
    m_headerRowSpinBox->setObjectName("headerRowSpinBox");
    m_headerRowSpinBox->setRange(0, qMax(int(table.size()), 1));
    m_headerRowSpinBox->setSpecialValueText(tr("None"));
    m_headerRowSpinBox->setValue(FixtureSchedule::findHeaderRow(table) + 1);
    formLayout->addRow(tr("Header row:"), m_headerRowSpinBox);

    m_typeColumnComboBox = new QComboBox(this);
    m_typeColumnComboBox->setObjectName("typeColumnComboBox");
    formLayout->addRow(tr("Fixture type column:"), m_typeColumnComboBox);

    m_descriptionColumnComboBox = new QComboBox(this);
    m_descriptionColumnComboBox->setObjectName("descriptionColumnComboBox");
    formLayout->addRow(tr("Description column:"), m_descriptionColumnComboBox);

    m_joinWrappedRowsCheckBox = new QCheckBox(tr("Join rows without a type to the row above (wrapped text)"), this);
    m_joinWrappedRowsCheckBox->setObjectName("joinWrappedRowsCheckBox");
    m_joinWrappedRowsCheckBox->setChecked(true);
    formLayout->addRow(QString(), m_joinWrappedRowsCheckBox);
    layout->addLayout(formLayout);

    m_previewTable = new QTableWidget(this);
    m_previewTable->setObjectName("previewTable");
    m_previewTable->setMinimumSize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(640, 260)));
    m_previewTable->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(m_previewTable, 1);

    m_typesLabel = new QLabel(this);
    m_typesLabel->setObjectName("typesLabel");
    m_typesLabel->setWordWrap(true);
    layout->addWidget(m_typesLabel);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton* exportButton = buttonBox->addButton(tr("Export to Excel..."), QDialogButtonBox::ActionRole);
    exportButton->setObjectName("exportButton");
    m_createTypesButton = buttonBox->addButton(tr("Create Count Types"), QDialogButtonBox::AcceptRole);
    m_createTypesButton->setObjectName("createTypesButton");
    QPushButton* checkPlanButton = buttonBox->addButton(tr("Check Plan..."), QDialogButtonBox::ActionRole);
    checkPlanButton->setObjectName("checkPlanButton");
    checkPlanButton->setToolTip(tr("Compare the schedule with the fixtures counted and tagged on the sheets"));
    connect(checkPlanButton, &QPushButton::clicked, this, [this]() { done(CheckPlanResult); });
    connect(exportButton, &QPushButton::clicked, this, [this]() { Q_EMIT exportRequested(getTable()); });
    QPushButton* submittalButton = buttonBox->addButton(tr("Submittal Package..."), QDialogButtonBox::ActionRole);
    submittalButton->setObjectName("submittalButton");
    submittalButton->setToolTip(tr("Build a submittal package of the types of the schedule: their cut sheets with a cover page, stamps and bookmarks in one PDF"));
    connect(m_createTypesButton, &QPushButton::clicked, this, [this]() { done(CreateTypesResult); });
    connect(submittalButton, &QPushButton::clicked, this, [this]() { done(SubmittalPackageResult); });
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttonBox);

    connect(m_headerRowSpinBox, &QSpinBox::valueChanged, this, &FixtureScheduleDialog::updateColumns);
    connect(m_typeColumnComboBox, &QComboBox::currentIndexChanged, this, &FixtureScheduleDialog::updatePreview);
    connect(m_descriptionColumnComboBox, &QComboBox::currentIndexChanged, this, &FixtureScheduleDialog::updatePreview);
    connect(m_joinWrappedRowsCheckBox, &QCheckBox::toggled, this, &FixtureScheduleDialog::updatePreview);

    updateColumns();
    pdf::PDFWidgetUtils::style(this);
}

FixtureScheduleTable FixtureScheduleDialog::getTable() const
{
    if (m_joinWrappedRowsCheckBox->isChecked())
    {
        return FixtureSchedule::joinWrappedRows(m_table, getHeaderRow(), getTypeColumn());
    }

    return m_table;
}

int FixtureScheduleDialog::getHeaderRow() const
{
    return m_headerRowSpinBox->value() - 1;
}

int FixtureScheduleDialog::getTypeColumn() const
{
    return m_typeColumnComboBox->currentData().toInt();
}

int FixtureScheduleDialog::getDescriptionColumn() const
{
    return m_descriptionColumnComboBox->currentData().toInt();
}

bool FixtureScheduleDialog::isJoinWrappedRows() const
{
    return m_joinWrappedRowsCheckBox->isChecked();
}

void FixtureScheduleDialog::updateColumns()
{
    const int headerRow = getHeaderRow();
    int columnCount = 0;
    for (const QStringList& row : m_table)
    {
        columnCount = qMax(columnCount, int(row.size()));
    }

    QSignalBlocker typeBlocker(m_typeColumnComboBox);
    QSignalBlocker descriptionBlocker(m_descriptionColumnComboBox);
    m_typeColumnComboBox->clear();
    m_descriptionColumnComboBox->clear();
    m_descriptionColumnComboBox->addItem(tr("None"), -1);

    for (int i = 0; i < columnCount; ++i)
    {
        QString name = tr("Column %1").arg(i + 1);
        if (headerRow >= 0 && headerRow < int(m_table.size()) && i < m_table[headerRow].size() && !m_table[headerRow][i].isEmpty())
        {
            name = QString("%1: %2").arg(name, m_table[headerRow][i]);
        }
        m_typeColumnComboBox->addItem(name, i);
        m_descriptionColumnComboBox->addItem(name, i);
    }

    const int typeColumn = FixtureSchedule::findTypeColumn(m_table, headerRow);
    m_typeColumnComboBox->setCurrentIndex(qMax(0, m_typeColumnComboBox->findData(typeColumn)));
    m_descriptionColumnComboBox->setCurrentIndex(qMax(0, m_descriptionColumnComboBox->findData(FixtureSchedule::findDescriptionColumn(m_table, headerRow, typeColumn))));

    updatePreview();
}

void FixtureScheduleDialog::updatePreview()
{
    const FixtureScheduleTable table = getTable();
    LightingDialogsHelper::fillTable(m_previewTable, table, getHeaderRow());

    const FixtureTypes types = FixtureSchedule::createTypes(table, getHeaderRow(), getTypeColumn(), getDescriptionColumn(), FixtureTypes());
    QStringList names;
    for (const FixtureType& type : types)
    {
        names << type.name;
    }

    m_createTypesButton->setEnabled(!types.empty());
    m_typesLabel->setText(types.empty() ? tr("No fixture types were found in the selected column.")
                                        : tr("Fixture types: %1").arg(names.join(QStringLiteral(", "))));
}

FixtureScheduleCheckDialog::FixtureScheduleCheckDialog(const FixtureScheduleTable& table,
                                                       const FixtureCountData& data,
                                                       const std::map<pdf::PDFInteger, FixtureTag::Tags>& pageTags,
                                                       const QStringList& sheetNames,
                                                       QWidget* parent) :
    QDialog(parent),
    m_table(table),
    m_data(data),
    m_pageTags(pageTags),
    m_sheetNames(sheetNames),
    m_joinWrappedRows(true)
{
    setWindowTitle(tr("Check Plan Against Schedule"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    QFormLayout* formLayout = new QFormLayout();

    m_headerRowSpinBox = new QSpinBox(this);
    m_headerRowSpinBox->setObjectName("headerRowSpinBox");
    m_headerRowSpinBox->setRange(0, qMax(int(table.size()), 1));
    m_headerRowSpinBox->setSpecialValueText(tr("None"));
    m_headerRowSpinBox->setValue(FixtureSchedule::findHeaderRow(table) + 1);
    formLayout->addRow(tr("Header row:"), m_headerRowSpinBox);

    m_typeColumnComboBox = new QComboBox(this);
    m_typeColumnComboBox->setObjectName("typeColumnComboBox");
    formLayout->addRow(tr("Fixture type column:"), m_typeColumnComboBox);

    m_descriptionColumnComboBox = new QComboBox(this);
    m_descriptionColumnComboBox->setObjectName("descriptionColumnComboBox");
    formLayout->addRow(tr("Description column:"), m_descriptionColumnComboBox);

    m_quantityColumnComboBox = new QComboBox(this);
    m_quantityColumnComboBox->setObjectName("quantityColumnComboBox");
    m_quantityColumnComboBox->setToolTip(tr("Column with the quantity of each type, compared with the count. Choose None, if the schedule has no quantities."));
    formLayout->addRow(tr("Quantity column:"), m_quantityColumnComboBox);
    layout->addLayout(formLayout);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName("summaryLabel");
    m_summaryLabel->setWordWrap(true);
    QFont summaryFont = m_summaryLabel->font();
    summaryFont.setBold(true);
    m_summaryLabel->setFont(summaryFont);
    layout->addWidget(m_summaryLabel);

    m_issuesOnlyCheckBox = new QCheckBox(tr("Show only the problems"), this);
    m_issuesOnlyCheckBox->setObjectName("issuesOnlyCheckBox");
    layout->addWidget(m_issuesOnlyCheckBox);

    m_resultsTable = new QTableWidget(this);
    m_resultsTable->setObjectName("resultsTable");
    m_resultsTable->setMinimumSize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(760, 300)));
    m_resultsTable->horizontalHeader()->setStretchLastSection(true);
    m_resultsTable->verticalHeader()->setVisible(false);
    m_resultsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_resultsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_resultsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_resultsTable->setToolTip(tr("Double click a row to show the first sheet, where the type is counted or tagged"));
    layout->addWidget(m_resultsTable, 1);

    QLabel* noteLabel = new QLabel(tr("Counted = markers of the fixture count. Tags = labels of the type found in the text of the sheets (outside of the schedule); "
                                      "a tag of an unknown type is listed when it has the form of a scheduled type (B4 next to B1)."), this);
    noteLabel->setWordWrap(true);
    layout->addWidget(noteLabel);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton* exportButton = buttonBox->addButton(tr("Export to Excel..."), QDialogButtonBox::ActionRole);
    exportButton->setObjectName("exportButton");
    connect(exportButton, &QPushButton::clicked, this, [this]() { Q_EMIT exportRequested(FixtureScheduleCheck::createTable(m_result, m_sheetNames)); });
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttonBox);

    connect(m_headerRowSpinBox, &QSpinBox::valueChanged, this, &FixtureScheduleCheckDialog::updateColumns);
    connect(m_typeColumnComboBox, &QComboBox::currentIndexChanged, this, &FixtureScheduleCheckDialog::updateResult);
    connect(m_descriptionColumnComboBox, &QComboBox::currentIndexChanged, this, &FixtureScheduleCheckDialog::updateResult);
    connect(m_quantityColumnComboBox, &QComboBox::currentIndexChanged, this, &FixtureScheduleCheckDialog::updateResult);
    connect(m_issuesOnlyCheckBox, &QCheckBox::toggled, this, &FixtureScheduleCheckDialog::fillResults);
    connect(m_resultsTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int)
    {
        QTableWidgetItem* item = m_resultsTable->item(row, 0);
        const pdf::PDFInteger pageIndex = item ? item->data(Qt::UserRole).toLongLong() : -1;
        if (pageIndex >= 0)
        {
            Q_EMIT sheetRequested(pageIndex);
        }
    });

    updateColumns();
    pdf::PDFWidgetUtils::style(this);
}

void FixtureScheduleCheckDialog::setColumns(int headerRow, int typeColumn, int descriptionColumn, bool joinWrappedRows)
{
    m_joinWrappedRows = joinWrappedRows;
    {
        QSignalBlocker blocker(m_headerRowSpinBox);
        m_headerRowSpinBox->setValue(headerRow + 1);
    }
    updateColumns();

    QSignalBlocker typeBlocker(m_typeColumnComboBox);
    QSignalBlocker descriptionBlocker(m_descriptionColumnComboBox);
    m_typeColumnComboBox->setCurrentIndex(qMax(0, m_typeColumnComboBox->findData(typeColumn)));
    m_descriptionColumnComboBox->setCurrentIndex(qMax(0, m_descriptionColumnComboBox->findData(descriptionColumn)));
    updateResult();
}

int FixtureScheduleCheckDialog::getHeaderRow() const
{
    return m_headerRowSpinBox->value() - 1;
}

int FixtureScheduleCheckDialog::getColumn(QComboBox* comboBox) const
{
    return comboBox->currentIndex() >= 0 ? comboBox->currentData().toInt() : -1;
}

void FixtureScheduleCheckDialog::updateColumns()
{
    const int headerRow = getHeaderRow();
    int columnCount = 0;
    for (const QStringList& row : m_table)
    {
        columnCount = qMax(columnCount, int(row.size()));
    }

    QSignalBlocker typeBlocker(m_typeColumnComboBox);
    QSignalBlocker descriptionBlocker(m_descriptionColumnComboBox);
    QSignalBlocker quantityBlocker(m_quantityColumnComboBox);
    m_typeColumnComboBox->clear();
    m_descriptionColumnComboBox->clear();
    m_quantityColumnComboBox->clear();
    m_descriptionColumnComboBox->addItem(tr("None"), -1);
    m_quantityColumnComboBox->addItem(tr("None"), -1);

    for (int i = 0; i < columnCount; ++i)
    {
        QString name = tr("Column %1").arg(i + 1);
        if (headerRow >= 0 && headerRow < int(m_table.size()) && i < m_table[headerRow].size() && !m_table[headerRow][i].isEmpty())
        {
            name = QString("%1: %2").arg(name, m_table[headerRow][i]);
        }
        m_typeColumnComboBox->addItem(name, i);
        m_descriptionColumnComboBox->addItem(name, i);
        m_quantityColumnComboBox->addItem(name, i);
    }

    const int typeColumn = FixtureSchedule::findTypeColumn(m_table, headerRow);
    m_typeColumnComboBox->setCurrentIndex(qMax(0, m_typeColumnComboBox->findData(typeColumn)));
    m_descriptionColumnComboBox->setCurrentIndex(qMax(0, m_descriptionColumnComboBox->findData(FixtureSchedule::findDescriptionColumn(m_table, headerRow, typeColumn))));
    m_quantityColumnComboBox->setCurrentIndex(qMax(0, m_quantityColumnComboBox->findData(FixtureScheduleCheck::findQuantityColumn(m_table, headerRow, typeColumn))));

    updateResult();
}

void FixtureScheduleCheckDialog::updateResult()
{
    const int headerRow = getHeaderRow();
    const int typeColumn = getColumn(m_typeColumnComboBox);
    const FixtureScheduleTable table = m_joinWrappedRows ? FixtureSchedule::joinWrappedRows(m_table, headerRow, typeColumn) : m_table;
    const FixtureScheduleEntries entries = FixtureScheduleCheck::readEntries(table, headerRow, typeColumn, getColumn(m_descriptionColumnComboBox), getColumn(m_quantityColumnComboBox));
    m_result = FixtureScheduleCheck::check(entries, m_data, m_pageTags);

    if (entries.empty())
    {
        m_summaryLabel->setText(tr("No fixture types were found in the selected column of the schedule."));
    }
    else
    {
        QString summary = FixtureScheduleCheck::getSummary(m_result);
        if (!m_result.hasCount)
        {
            summary += QStringLiteral(" ") + tr("Nothing is counted yet, so only the tags on the sheets are compared.");
        }
        m_summaryLabel->setText(summary);
    }

    fillResults();
}

void FixtureScheduleCheckDialog::fillResults()
{
    const std::vector<QStringList> table = FixtureScheduleCheck::createTable(m_result, m_sheetNames);
    const bool issuesOnly = m_issuesOnlyCheckBox->isChecked();
    const QStringList& header = table.front();

    m_resultsTable->clear();
    m_resultsTable->setColumnCount(int(header.size()));
    m_resultsTable->setHorizontalHeaderLabels(header);
    m_resultsTable->setRowCount(0);

    for (size_t i = 0; i < m_result.rows.size(); ++i)
    {
        const FixtureScheduleCheckRow& row = m_result.rows[i];
        if (issuesOnly && !row.isIssue())
        {
            continue;
        }

        const int tableRow = m_resultsTable->rowCount();
        m_resultsTable->insertRow(tableRow);
        const QStringList& cells = table[i + 1];
        for (int column = 0; column < cells.size(); ++column)
        {
            QTableWidgetItem* item = new QTableWidgetItem(cells[column]);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            if (column == 0)
            {
                item->setData(Qt::UserRole, qlonglong(row.getFirstPage()));
            }
            if (column == 5)
            {
                item->setForeground(FixtureScheduleCheck::getStatusColor(row.status));
                QFont font = item->font();
                font.setBold(row.isIssue());
                item->setFont(font);
            }
            m_resultsTable->setItem(tableRow, column, item);
        }
    }

    m_resultsTable->resizeColumnsToContents();
}

LightingSpaceDialog::LightingSpaceDialog(const QStringList& names, const QString& name, const QColor& color, const QString& areaText, QWidget* parent) :
    QDialog(parent),
    m_color(color),
    m_nameComboBox(nullptr),
    m_colorButton(nullptr)
{
    setWindowTitle(tr("Space"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    QFormLayout* formLayout = new QFormLayout();

    m_nameComboBox = new QComboBox(this);
    m_nameComboBox->setObjectName("spaceNameComboBox");
    m_nameComboBox->setEditable(true);
    m_nameComboBox->setInsertPolicy(QComboBox::NoInsert);
    m_nameComboBox->addItems(names);
    m_nameComboBox->setCurrentText(name);
    m_nameComboBox->setToolTip(tr("Name of the space (Lot A, Building 2, Phase 1). Spaces of the same name on other sheets are summed up together."));
    m_nameComboBox->lineEdit()->selectAll();
    formLayout->addRow(tr("Name:"), m_nameComboBox);

    m_colorButton = new QPushButton(this);
    m_colorButton->setObjectName("spaceColorButton");
    formLayout->addRow(tr("Color:"), m_colorButton);

    if (!areaText.isEmpty())
    {
        QLabel* areaLabel = new QLabel(areaText, this);
        areaLabel->setObjectName("spaceAreaLabel");
        formLayout->addRow(tr("Area:"), areaLabel);
    }

    layout->addLayout(formLayout);

    QLabel* infoLabel = new QLabel(tr("Fixtures, measurements and markups inside of the space are grouped under its name in the count panel, the markups list, the takeoff summary and the estimate."), this);
    infoLabel->setWordWrap(true);
    layout->addWidget(infoLabel);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    layout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::accepted, this, &LightingSpaceDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &LightingSpaceDialog::reject);
    connect(m_colorButton, &QPushButton::clicked, this, [this]()
    {
        const QColor newColor = QColorDialog::getColor(m_color, this, tr("Color of the Space"));
        if (newColor.isValid())
        {
            m_color = newColor;
            updateColorButton();
        }
    });

    updateColorButton();
    setMinimumWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, 360));
}

QString LightingSpaceDialog::getName() const
{
    return m_nameComboBox->currentText().simplified();
}

void LightingSpaceDialog::accept()
{
    if (getName().isEmpty())
    {
        QMessageBox::warning(this, tr("Space"), tr("Enter the name of the space."));
        return;
    }

    QDialog::accept();
}

void LightingSpaceDialog::updateColorButton()
{
    QPixmap pixmap(16, 16);
    pixmap.fill(m_color);
    m_colorButton->setIcon(QIcon(pixmap));
    m_colorButton->setText(m_color.name());
}

WireRunDialog::WireRunDialog(const QStringList& circuits,
                             const QString& circuit,
                             int conductors,
                             pdf::PDFReal paperLength,
                             const WireScale& scale,
                             pdf::PDFReal userUnit,
                             QWidget* parent) :
    QDialog(parent),
    m_paperLength(paperLength),
    m_drawingScale(scale),
    m_userUnit(userUnit),
    m_paperInchesSpinBox(nullptr),
    m_realLengthSpinBox(nullptr),
    m_realUnitComboBox(nullptr)
{
    setWindowTitle(tr("Wire Run"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    QFormLayout* formLayout = new QFormLayout();

    m_circuitComboBox = new QComboBox(this);
    m_circuitComboBox->setObjectName("circuitComboBox");
    m_circuitComboBox->setEditable(true);
    m_circuitComboBox->addItems(circuits);
    m_circuitComboBox->setCurrentText(circuit);
    formLayout->addRow(tr("Circuit:"), m_circuitComboBox);

    m_fixturesSpinBox = new QSpinBox(this);
    m_fixturesSpinBox->setObjectName("fixturesSpinBox");
    m_fixturesSpinBox->setRange(0, 999);
    m_fixturesSpinBox->setValue(1);
    m_fixturesSpinBox->setToolTip(tr("Count of the fixtures fed by this run, each of them adds a drop to the wire length"));
    formLayout->addRow(tr("Fixtures fed by the run:"), m_fixturesSpinBox);
    m_touchedLabel = new QLabel(this);
    m_touchedLabel->setObjectName("touchedLabel");
    m_touchedLabel->setWordWrap(true);
    m_touchedLabel->setVisible(false);
    formLayout->addRow(QString(), m_touchedLabel);

    m_conductorsSpinBox = new QSpinBox(this);
    m_conductorsSpinBox->setObjectName("conductorsSpinBox");
    m_conductorsSpinBox->setRange(1, 99);
    m_conductorsSpinBox->setValue(qBound(1, conductors, 99));
    m_conductorsSpinBox->setToolTip(tr("Count of the conductors pulled through the run (for example 2 hots and a ground)"));
    formLayout->addRow(tr("Conductors:"), m_conductorsSpinBox);

    if (!scale.isValid())
    {
        // The drawing defines no scale and nothing was measured on the sheet yet
        QWidget* scaleWidget = new QWidget(this);
        QHBoxLayout* scaleLayout = new QHBoxLayout(scaleWidget);
        scaleLayout->setContentsMargins(0, 0, 0, 0);
        m_paperInchesSpinBox = new QDoubleSpinBox(scaleWidget);
        m_paperInchesSpinBox->setObjectName("paperInchesSpinBox");
        m_paperInchesSpinBox->setRange(0.001, 1000.0);
        m_paperInchesSpinBox->setDecimals(3);
        m_paperInchesSpinBox->setValue(1.0);
        m_realLengthSpinBox = new QDoubleSpinBox(scaleWidget);
        m_realLengthSpinBox->setObjectName("realLengthSpinBox");
        m_realLengthSpinBox->setRange(0.001, 1000000.0);
        m_realLengthSpinBox->setDecimals(3);
        m_realLengthSpinBox->setValue(20.0);
        m_realUnitComboBox = new QComboBox(scaleWidget);
        m_realUnitComboBox->setObjectName("realUnitComboBox");
        m_realUnitComboBox->addItem(QStringLiteral("ft"));
        m_realUnitComboBox->addItem(QStringLiteral("m"));
        scaleLayout->addWidget(m_paperInchesSpinBox);
        scaleLayout->addWidget(new QLabel(tr("in on paper ="), scaleWidget));
        scaleLayout->addWidget(m_realLengthSpinBox);
        scaleLayout->addWidget(m_realUnitComboBox);
        formLayout->addRow(tr("Scale:"), scaleWidget);

        connect(m_paperInchesSpinBox, &QDoubleSpinBox::valueChanged, this, &WireRunDialog::updateLength);
        connect(m_realLengthSpinBox, &QDoubleSpinBox::valueChanged, this, &WireRunDialog::updateLength);
        connect(m_realUnitComboBox, &QComboBox::currentIndexChanged, this, &WireRunDialog::updateLength);
    }

    m_lengthLabel = new QLabel(this);
    m_lengthLabel->setObjectName("lengthLabel");
    formLayout->addRow(tr("Measured length:"), m_lengthLabel);
    layout->addLayout(formLayout);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttonBox);

    updateLength();
    pdf::PDFWidgetUtils::style(this);
}

QString WireRunDialog::getCircuit() const
{
    return m_circuitComboBox->currentText().trimmed();
}

void WireRunDialog::setTouchedFixtures(int fixtures)
{
    if (fixtures > 0)
    {
        m_fixturesSpinBox->setValue(fixtures);
        m_touchedLabel->setText(tr("The run touches %n fixture marker(s), each of them is a drop. Fixtures without a marker are added as extra drops.", nullptr, fixtures));
    }
    else
    {
        m_touchedLabel->setText(tr("The run touches no fixture marker. Fixtures fed by the run are added as extra drops."));
    }
    m_touchedLabel->setVisible(true);
}

int WireRunDialog::getFixtures() const
{
    return m_fixturesSpinBox->value();
}

int WireRunDialog::getConductors() const
{
    return m_conductorsSpinBox->value();
}

WireScale WireRunDialog::getScale() const
{
    if (m_drawingScale.isValid())
    {
        return m_drawingScale;
    }

    return WireScale::fromPaperScale(getPaperInches(), getRealLength(), getRealUnit(), m_userUnit);
}

void WireRunDialog::setManualScale(pdf::PDFReal paperInches, pdf::PDFReal realLength, const QString& unit)
{
    if (m_paperInchesSpinBox && paperInches > 0.0 && realLength > 0.0)
    {
        m_paperInchesSpinBox->setValue(paperInches);
        m_realLengthSpinBox->setValue(realLength);
        m_realUnitComboBox->setCurrentIndex(qMax(0, m_realUnitComboBox->findText(unit)));
    }
}

pdf::PDFReal WireRunDialog::getPaperInches() const
{
    return m_paperInchesSpinBox ? m_paperInchesSpinBox->value() : 0.0;
}

pdf::PDFReal WireRunDialog::getRealLength() const
{
    return m_realLengthSpinBox ? m_realLengthSpinBox->value() : 0.0;
}

QString WireRunDialog::getRealUnit() const
{
    return m_realUnitComboBox ? m_realUnitComboBox->currentText() : m_drawingScale.unit;
}

void WireRunDialog::accept()
{
    if (getCircuit().isEmpty())
    {
        QMessageBox::warning(this, tr("Wire Run"), tr("Enter the circuit of the run."));
        m_circuitComboBox->setFocus();
        return;
    }

    QDialog::accept();
}

void WireRunDialog::updateLength()
{
    const WireScale scale = getScale();
    if (!scale.isValid())
    {
        m_lengthLabel->setText(tr("unknown scale"));
        return;
    }

    const pdf::PDFReal length = m_paperLength * scale.unitsPerUserSpaceUnit;
    QString text = QString("%1 %2").arg(length, 0, 'f', 1).arg(scale.unit);
    if (!scale.ratio.isEmpty())
    {
        text += tr(" (scale %1)").arg(scale.ratio);
    }
    m_lengthLabel->setText(text);
}

WireTakeoffDialog::WireTakeoffDialog(const WireRuns& runs, const WireTakeoffSettings& settings, QWidget* parent) :
    QDialog(parent),
    m_runs(runs)
{
    setWindowTitle(tr("Wire Takeoff"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    QFormLayout* formLayout = new QFormLayout();

    m_unitComboBox = new QComboBox(this);
    m_unitComboBox->setObjectName("unitComboBox");
    m_unitComboBox->addItem(tr("Feet"), false);
    m_unitComboBox->addItem(tr("Meters"), true);
    m_unitComboBox->setCurrentIndex(settings.metric ? 1 : 0);
    formLayout->addRow(tr("Report in:"), m_unitComboBox);

    m_dropLengthSpinBox = new QDoubleSpinBox(this);
    m_dropLengthSpinBox->setObjectName("dropLengthSpinBox");
    m_dropLengthSpinBox->setRange(0.0, 1000.0);
    m_dropLengthSpinBox->setDecimals(1);
    m_dropLengthSpinBox->setValue(settings.metric ? settings.dropLength * WireTakeoff::METERS_PER_FOOT : settings.dropLength);
    m_dropLengthSpinBox->setToolTip(tr("Wire added for each fixture: pole height or wall drop plus the loop in the handhole"));
    formLayout->addRow(tr("Drop per fixture:"), m_dropLengthSpinBox);

    m_wasteSpinBox = new QDoubleSpinBox(this);
    m_wasteSpinBox->setObjectName("wasteSpinBox");
    m_wasteSpinBox->setRange(0.0, 200.0);
    m_wasteSpinBox->setDecimals(1);
    m_wasteSpinBox->setSuffix(QStringLiteral(" %"));
    m_wasteSpinBox->setValue(settings.wastePercent);
    formLayout->addRow(tr("Waste and slack:"), m_wasteSpinBox);

    m_conductorsSpinBox = new QSpinBox(this);
    m_conductorsSpinBox->setObjectName("conductorsSpinBox");
    m_conductorsSpinBox->setRange(1, 99);
    m_conductorsSpinBox->setValue(qBound(1, settings.defaultConductors, 99));
    m_conductorsSpinBox->setToolTip(tr("Conductors of the measured polylines, which were not drawn as wire runs"));
    formLayout->addRow(tr("Conductors of other runs:"), m_conductorsSpinBox);
    layout->addLayout(formLayout);

    m_previewTable = new QTableWidget(this);
    m_previewTable->setObjectName("previewTable");
    m_previewTable->setMinimumSize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(620, 220)));
    layout->addWidget(m_previewTable, 1);

    m_infoLabel = new QLabel(this);
    m_infoLabel->setObjectName("infoLabel");
    m_infoLabel->setWordWrap(true);
    layout->addWidget(m_infoLabel);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton* exportButton = buttonBox->addButton(tr("Export to Excel..."), QDialogButtonBox::ActionRole);
    exportButton->setObjectName("exportButton");
    QPushButton* placeButton = buttonBox->addButton(tr("Place Table on Sheet"), QDialogButtonBox::AcceptRole);
    placeButton->setObjectName("placeButton");
    connect(exportButton, &QPushButton::clicked, this, [this]() { Q_EMIT exportRequested(createTable()); });
    connect(placeButton, &QPushButton::clicked, this, [this]() { done(PlaceResult); });
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttonBox);

    connect(m_unitComboBox, &QComboBox::currentIndexChanged, this, [this]()
    {
        // Drop length is converted, so it stays the same length
        const bool metric = m_unitComboBox->currentData().toBool();
        QSignalBlocker blocker(m_dropLengthSpinBox);
        const pdf::PDFReal value = m_dropLengthSpinBox->value();
        m_dropLengthSpinBox->setValue(metric ? value * WireTakeoff::METERS_PER_FOOT : value / WireTakeoff::METERS_PER_FOOT);
        updatePreview();
    });
    connect(m_dropLengthSpinBox, &QDoubleSpinBox::valueChanged, this, &WireTakeoffDialog::updatePreview);
    connect(m_wasteSpinBox, &QDoubleSpinBox::valueChanged, this, &WireTakeoffDialog::updatePreview);
    connect(m_conductorsSpinBox, &QSpinBox::valueChanged, this, &WireTakeoffDialog::updatePreview);

    updatePreview();
    pdf::PDFWidgetUtils::style(this);
}

WireTakeoffSettings WireTakeoffDialog::getSettings() const
{
    WireTakeoffSettings settings;
    settings.metric = m_unitComboBox->currentData().toBool();
    settings.dropLength = settings.metric ? m_dropLengthSpinBox->value() / WireTakeoff::METERS_PER_FOOT : m_dropLengthSpinBox->value();
    settings.wastePercent = m_wasteSpinBox->value();
    settings.defaultConductors = m_conductorsSpinBox->value();
    return settings;
}

LightingTable WireTakeoffDialog::createTable() const
{
    const WireTakeoffSettings settings = getSettings();
    return WireTakeoff::createTable(WireTakeoff::createTotals(m_runs, settings), settings);
}

void WireTakeoffDialog::updatePreview()
{
    m_dropLengthSpinBox->setSuffix(m_unitComboBox->currentData().toBool() ? QStringLiteral(" m") : QStringLiteral(" ft"));

    const LightingTable table = createTable();
    std::vector<QStringList> rows;
    for (const LightingTableRow& row : table.rows)
    {
        rows.push_back(row.cells);
    }
    LightingDialogsHelper::fillTable(m_previewTable, rows, 0);

    const int unscaledRuns = int(std::count_if(m_runs.cbegin(), m_runs.cend(), [](const WireRun& run) { return !run.scale.isValid(); }));
    QString info = tr("%n run(s) on the sheets.", nullptr, int(m_runs.size()));
    if (unscaledRuns > 0)
    {
        info += QChar(' ') + tr("%n run(s) without a scale are not counted.", nullptr, unscaledRuns);
    }
    m_infoLabel->setText(info);
}

}   // namespace pdfplugin
