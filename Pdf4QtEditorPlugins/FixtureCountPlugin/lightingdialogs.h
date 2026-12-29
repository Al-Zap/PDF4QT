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


#ifndef LIGHTINGDIALOGS_H
#define LIGHTINGDIALOGS_H

#include "fixtureschedule.h"
#include "fixtureschedulecheck.h"
#include "footcandlestats.h"
#include "lightingcodecheck.h"
#include "wiretakeoff.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;

namespace pdfplugin
{

/// Settings of the footcandle statistics
struct FootcandleSettings
{
    bool ignoreZeros = false;
    QString unit = QStringLiteral("fc");
    QString label;
};

/// Displays the statistics of the calculation points in the selected area
class FootcandleStatsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit FootcandleStatsDialog(const FootcandleValues& values, const FootcandleSettings& settings, QWidget* parent);

    /// Result code of the button, which places the table on the sheet
    static constexpr int PlaceResult = 2;

    /// Result code of the button, which checks the area against a lighting code
    static constexpr int CodeCheckResult = 3;

    FootcandleSettings getSettings() const;
    FootcandleStatistics getStatistics() const;

    /// Returns the text of the statistics (copied to the clipboard)
    QString getText() const;

private:
    void updateStatistics();

    FootcandleValues m_values;
    QCheckBox* m_ignoreZerosCheckBox;
    QComboBox* m_unitComboBox;
    QLineEdit* m_labelEdit;
    QLabel* m_countLabel;
    QLabel* m_averageLabel;
    QLabel* m_maximumLabel;
    QLabel* m_minimumLabel;
    QLabel* m_averageToMinimumLabel;
    QLabel* m_maximumToMinimumLabel;
    QPushButton* m_placeButton;
    QPushButton* m_codeCheckButton;
};

/// Checks the calculation areas (read from the statistics table of the sheet,
/// computed from the calculation points or typed by the user) against the
/// targets of a lighting code and shows pass or fail of each area
class LightingCodeCheckDialog : public QDialog
{
    Q_OBJECT

public:
    /// Creates the dialog
    /// \param areas Calculation areas
    /// \param criteria Targets used last time
    /// \param userPresets Presets saved by the user
    /// \param parent Parent widget
    explicit LightingCodeCheckDialog(const LightingCalcAreas& areas, const LightingCriteria& criteria, const LightingCriteriaList& userPresets, QWidget* parent);

    /// Result code of the button, which places the table on the sheet
    static constexpr int PlaceResult = 2;

    /// Sets the text describing, where the values come from
    void setSourceText(const QString& text);

    /// Returns the areas (in the unit of the criteria)
    LightingCalcAreas getAreas() const { return m_areas; }

    /// Returns the targets (the name is empty for custom targets)
    LightingCriteria getCriteria() const;

    LightingCriteriaList getUserPresets() const { return m_userPresets; }

    /// Saves the current targets as a preset of the user (a preset of the same name is replaced)
    void savePreset(const QString& name);

    /// Removes the selected preset of the user
    void deletePreset();

    /// Returns the text of the check (copied to the clipboard)
    QString getText() const;

private:
    void fillPresets(int selectData);
    void setCriteria(const LightingCriteria& criteria);
    void fillAreas();
    void updateResults();
    void onPresetChanged();
    void onLimitChanged();
    void onUnitChanged();
    void onCellChanged(int row, int column);
    void onAddArea();
    void onRemoveArea();
    void onSavePresetClicked();

    LightingCalcAreas m_areas;
    LightingCriteriaList m_userPresets;
    QString m_unit;
    bool m_updating;

    QLabel* m_sourceLabel;
    QComboBox* m_presetComboBox;
    QPushButton* m_savePresetButton;
    QPushButton* m_deletePresetButton;
    QComboBox* m_unitComboBox;
    std::array<QDoubleSpinBox*, size_t(LightingCriterion::Count)> m_limitSpinBoxes;

    /// Limits shown by the spin boxes before their rounding to two decimals (0.1 fc are
    /// 1.0764 lx, a value equal to the limit must pass also after a change of the unit)
    std::array<pdf::PDFReal, size_t(LightingCriterion::Count)> m_exactLimits = { };
    QTableWidget* m_areasTable;
    QLabel* m_summaryLabel;
    QPushButton* m_placeButton;

    /// Offset of the data of the presets of the user in the combo box
    static constexpr int USER_PRESET_OFFSET = 1000;
};

/// Displays the fixture schedule read from the sheet. The columns of the types
/// and the descriptions can be chosen, the table can be exported to a CSV file
/// and its rows can become the fixture types of the count.
class FixtureScheduleDialog : public QDialog
{
    Q_OBJECT

public:
    explicit FixtureScheduleDialog(const FixtureScheduleTable& table, QWidget* parent);

    /// Result code of the button, which creates the fixture types
    static constexpr int CreateTypesResult = 2;

    /// Result code of the button, which checks the plan against the schedule
    static constexpr int CheckPlanResult = 3;
    /// Result code of the button, which builds a submittal package of the types
    static constexpr int SubmittalPackageResult = 4;

    /// Returns the table (wrapped rows are joined, if requested)
    FixtureScheduleTable getTable() const;

    int getHeaderRow() const;
    int getTypeColumn() const;
    int getDescriptionColumn() const;
    bool isJoinWrappedRows() const;

signals:
    /// Export of the table to a CSV file was requested
    void exportRequested(const FixtureScheduleTable& table);

private:
    void updateColumns();
    void updatePreview();

    FixtureScheduleTable m_table;
    QSpinBox* m_headerRowSpinBox;
    QComboBox* m_typeColumnComboBox;
    QComboBox* m_descriptionColumnComboBox;
    QCheckBox* m_joinWrappedRowsCheckBox;
    QTableWidget* m_previewTable;
    QLabel* m_typesLabel;
    QPushButton* m_createTypesButton;
};

/// Check of the plan against the fixture schedule: types counted or tagged on
/// the sheets, which are not in the schedule, scheduled types never placed and
/// quantity differences. The columns of the schedule can be changed, the result
/// is updated at once. A double click on a row shows its first sheet.
class FixtureScheduleCheckDialog : public QDialog
{
    Q_OBJECT

public:
    /// \param table Table of the schedule read from the sheet
    /// \param data Count of the document
    /// \param pageTags Tags of the sheets (the schedule area removed)
    /// \param sheetNames Names of the sheets
    /// \param parent Parent widget
    explicit FixtureScheduleCheckDialog(const FixtureScheduleTable& table,
                                        const FixtureCountData& data,
                                        const std::map<pdf::PDFInteger, FixtureTag::Tags>& pageTags,
                                        const QStringList& sheetNames,
                                        QWidget* parent);

    /// Sets the columns chosen in the schedule dialog
    void setColumns(int headerRow, int typeColumn, int descriptionColumn, bool joinWrappedRows);

    const FixtureScheduleCheckResult& getResult() const { return m_result; }

signals:
    /// Export of the result to a CSV file was requested
    void exportRequested(const std::vector<QStringList>& table);

    /// The sheet with the given index should be shown
    void sheetRequested(pdf::PDFInteger pageIndex);

private:
    void updateColumns();
    void updateResult();
    void fillResults();
    int getHeaderRow() const;
    int getColumn(QComboBox* comboBox) const;

    FixtureScheduleTable m_table;
    FixtureCountData m_data;
    std::map<pdf::PDFInteger, FixtureTag::Tags> m_pageTags;
    QStringList m_sheetNames;
    FixtureScheduleCheckResult m_result;
    bool m_joinWrappedRows;

    QSpinBox* m_headerRowSpinBox;
    QComboBox* m_typeColumnComboBox;
    QComboBox* m_descriptionColumnComboBox;
    QComboBox* m_quantityColumnComboBox;
    QCheckBox* m_issuesOnlyCheckBox;
    QLabel* m_summaryLabel;
    QTableWidget* m_resultsTable;
};

/// Properties of a new wire run
class WireRunDialog : public QDialog
{
    Q_OBJECT

public:
    /// \param circuits Existing circuits (offered in the combo box)
    /// \param circuit Default circuit
    /// \param conductors Default count of the conductors
    /// \param paperLength Length of the run in the default user space
    /// \param scale Scale of the drawing (if it is invalid, the user enters it)
    /// \param userUnit User unit of the page
    /// \param parent Parent widget
    explicit WireRunDialog(const QStringList& circuits,
                           const QString& circuit,
                           int conductors,
                           pdf::PDFReal paperLength,
                           const WireScale& scale,
                           pdf::PDFReal userUnit,
                           QWidget* parent);

    QString getCircuit() const;
    int getFixtures() const;
    int getConductors() const;
    WireScale getScale() const;

    /// Sets the scale entered by the user last time (used, when the drawing has no scale)
    void setManualScale(pdf::PDFReal paperInches, pdf::PDFReal realLength, const QString& unit);

    /// Sets the count of the fixtures touched by the run (the default count of the fed fixtures)
    void setTouchedFixtures(int fixtures);

    pdf::PDFReal getPaperInches() const;
    pdf::PDFReal getRealLength() const;
    QString getRealUnit() const;

    virtual void accept() override;

private:
    void updateLength();

    pdf::PDFReal m_paperLength;
    WireScale m_drawingScale;
    pdf::PDFReal m_userUnit;
    QComboBox* m_circuitComboBox;
    QSpinBox* m_fixturesSpinBox;
    QLabel* m_touchedLabel = nullptr;
    QSpinBox* m_conductorsSpinBox;
    QDoubleSpinBox* m_paperInchesSpinBox;
    QDoubleSpinBox* m_realLengthSpinBox;
    QComboBox* m_realUnitComboBox;
    QLabel* m_lengthLabel;
};

/// Name and color of a new space (named area of the sheet: lot, building, phase).
/// Names of the existing spaces are offered, a space of the same name on another
/// sheet is the same space of the takeoff.
class LightingSpaceDialog : public QDialog
{
    Q_OBJECT

public:
    /// \param names Names of the existing spaces
    /// \param name Default name
    /// \param color Default color
    /// \param areaText Area of the drawn space (empty, if the sheet has no scale)
    /// \param parent Parent widget
    explicit LightingSpaceDialog(const QStringList& names, const QString& name, const QColor& color, const QString& areaText, QWidget* parent);

    QString getName() const;
    QColor getColor() const { return m_color; }

    virtual void accept() override;

private:
    void updateColorButton();

    QColor m_color;
    QComboBox* m_nameComboBox;
    QPushButton* m_colorButton;
};

/// Wire and conduit takeoff by circuit
class WireTakeoffDialog : public QDialog
{
    Q_OBJECT

public:
    explicit WireTakeoffDialog(const WireRuns& runs, const WireTakeoffSettings& settings, QWidget* parent);

    /// Result code of the button, which places the table on the sheet
    static constexpr int PlaceResult = 2;

    WireTakeoffSettings getSettings() const;

signals:
    /// Export of the table to a CSV file was requested
    void exportRequested(const LightingTable& table);

private:
    void updatePreview();
    LightingTable createTable() const;

    WireRuns m_runs;
    QDoubleSpinBox* m_dropLengthSpinBox;
    QDoubleSpinBox* m_wasteSpinBox;
    QSpinBox* m_conductorsSpinBox;
    QComboBox* m_unitComboBox;
    QTableWidget* m_previewTable;
    QLabel* m_infoLabel;
};

}   // namespace pdfplugin

#endif // LIGHTINGDIALOGS_H
