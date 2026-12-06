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


#include "pdfmarkupcolumnsdialog.h"
#include "pdfwidgetutils.h"
#include "pdfutils.h"

#include <QDir>
#include <QFile>
#include <QLabel>
#include <QMenu>
#include <QSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QSaveFile>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>
#include <QFileDialog>
#include <QPlainTextEdit>
#include <QStandardPaths>
#include <QDialogButtonBox>

namespace pdfviewer
{

/// Helper functions of the dialog of the columns
class PDFMarkupColumnsDialogHelper
{
public:
    PDFMarkupColumnsDialogHelper() = delete;

    /// Kinds of the markups behind the check box "Other markups"
    static std::vector<pdf::PDFMarkupKind> getOtherKinds();

    /// Text of the column in the list
    static QString getColumnText(const pdf::PDFMarkupColumn& column);
};

std::vector<pdf::PDFMarkupKind> PDFMarkupColumnsDialogHelper::getOtherKinds()
{
    std::vector<pdf::PDFMarkupKind> kinds;
    for (int i = 0; i <= int(pdf::PDFMarkupKind::Other); ++i)
    {
        const pdf::PDFMarkupKind kind = pdf::PDFMarkupKind(i);
        if (kind != pdf::PDFMarkupKind::Count && kind != pdf::PDFMarkupKind::Length && kind != pdf::PDFMarkupKind::Area)
        {
            kinds.push_back(kind);
        }
    }
    return kinds;
}

QString PDFMarkupColumnsDialogHelper::getColumnText(const pdf::PDFMarkupColumn& column)
{
    QString text = QString("%1 (%2)").arg(column.name.isEmpty() ? PDFMarkupColumnsDialog::tr("(no name)") : column.name, pdf::PDFMarkupColumnSet::getTypeName(column.type));
    if (column.type == pdf::PDFMarkupColumnType::Formula)
    {
        text += QStringLiteral(" = ") + column.formula;
    }
    return text;
}

PDFMarkupColumnsDialog::PDFMarkupColumnsDialog(pdf::PDFMarkupColumns columns, QWidget* parent) :
    BaseClass(parent),
    m_columns(std::move(columns))
{
    setObjectName("markupColumnsDialog");
    setWindowTitle(tr("Markup Columns"));

    // List of the columns with the buttons
    m_columnsList = new QListWidget(this);
    m_columnsList->setObjectName("markupColumnsList");

    QToolButton* addButton = new QToolButton(this);
    addButton->setObjectName("markupColumnsAddButton");
    addButton->setText(tr("Add"));
    addButton->setPopupMode(QToolButton::InstantPopup);
    QMenu* addMenu = new QMenu(addButton);
    for (int i = 0; i < int(pdf::PDFMarkupColumnType::LastType); ++i)
    {
        const pdf::PDFMarkupColumnType type = pdf::PDFMarkupColumnType(i);
        addMenu->addAction(tr("%1 Column").arg(pdf::PDFMarkupColumnSet::getTypeName(type)), this, [this, type]() { addColumn(type); });
    }
    addButton->setMenu(addMenu);

    QToolButton* presetButton = new QToolButton(this);
    presetButton->setObjectName("markupColumnsPresetButton");
    presetButton->setText(tr("Add Preset"));
    presetButton->setToolTip(tr("Ready-made columns for volumes, labor and wire"));
    presetButton->setPopupMode(QToolButton::InstantPopup);
    QMenu* presetMenu = new QMenu(presetButton);
    for (int i = 0; i < int(pdf::PDFMarkupColumnSet::Preset::LastPreset); ++i)
    {
        const pdf::PDFMarkupColumnSet::Preset preset = pdf::PDFMarkupColumnSet::Preset(i);
        QAction* action = presetMenu->addAction(pdf::PDFMarkupColumnSet::getPresetName(preset), this, [this, preset]() { addPreset(preset); });
        action->setToolTip(pdf::PDFMarkupColumnSet::getPresetDescription(preset));
        action->setStatusTip(action->toolTip());
    }
    presetMenu->setToolTipsVisible(true);
    presetButton->setMenu(presetMenu);

    QPushButton* removeButton = new QPushButton(tr("Remove"), this);
    removeButton->setObjectName("markupColumnsRemoveButton");
    QPushButton* upButton = new QPushButton(tr("Up"), this);
    QPushButton* downButton = new QPushButton(tr("Down"), this);

    QHBoxLayout* listButtonsLayout = new QHBoxLayout();
    listButtonsLayout->addWidget(addButton);
    listButtonsLayout->addWidget(presetButton);
    listButtonsLayout->addWidget(removeButton);
    listButtonsLayout->addWidget(upButton);
    listButtonsLayout->addWidget(downButton);
    listButtonsLayout->addStretch(1);

    QVBoxLayout* listLayout = new QVBoxLayout();
    listLayout->addWidget(m_columnsList, 1);
    listLayout->addLayout(listButtonsLayout);

    // Editor of the selected column
    m_editor = new QWidget(this);
    m_nameEdit = new QLineEdit(m_editor);
    m_nameEdit->setObjectName("markupColumnNameEdit");
    m_typeComboBox = new QComboBox(m_editor);
    m_typeComboBox->setObjectName("markupColumnTypeComboBox");
    for (int i = 0; i < int(pdf::PDFMarkupColumnType::LastType); ++i)
    {
        m_typeComboBox->addItem(pdf::PDFMarkupColumnSet::getTypeName(pdf::PDFMarkupColumnType(i)), i);
    }

    m_formulaEdit = new QLineEdit(m_editor);
    m_formulaEdit->setObjectName("markupColumnFormulaEdit");
    m_formulaEdit->setPlaceholderText(tr("e.g. LengthFt * [Trench Width] / 12 * [Trench Depth] / 12 / 27"));
    m_formulaEdit->setToolTip(tr("Numbers, + - * / ^, ( ), names of the measured values (Length, Area, Count, LengthFt, AreaSqFt...) "
                                 "and of the other columns in square brackets, functions Ceil, Floor, Round, Min, Max, Sum, Abs, Sqrt, "
                                 "If(condition, then, else), IfBlank(value, default). Texts in quotes, comparisons = <> < > <= >=, and, or, not."));
    m_insertNameComboBox = new QComboBox(m_editor);
    m_insertNameComboBox->setObjectName("markupColumnInsertNameComboBox");
    m_insertNameComboBox->setToolTip(tr("Insert a name into the formula"));

    QHBoxLayout* formulaLayout = new QHBoxLayout();
    formulaLayout->setContentsMargins(0, 0, 0, 0);
    formulaLayout->addWidget(m_formulaEdit, 1);
    formulaLayout->addWidget(m_insertNameComboBox);

    m_unitEdit = new QLineEdit(m_editor);
    m_unitEdit->setObjectName("markupColumnUnitEdit");
    m_unitEdit->setPlaceholderText(tr("e.g. cu yd, hr, in"));
    m_decimalsSpinBox = new QSpinBox(m_editor);
    m_decimalsSpinBox->setObjectName("markupColumnDecimalsSpinBox");
    m_decimalsSpinBox->setRange(0, 6);
    m_totalComboBox = new QComboBox(m_editor);
    m_totalComboBox->setObjectName("markupColumnTotalComboBox");
    m_totalComboBox->setToolTip(tr("Total of the column in the takeoff summary, in Excel and in the estimate"));
    for (int i = 0; i < int(pdf::PDFMarkupColumnTotal::LastTotal); ++i)
    {
        m_totalComboBox->addItem(pdf::PDFMarkupColumnSet::getTotalName(pdf::PDFMarkupColumnTotal(i)), i);
    }
    m_defaultEdit = new QLineEdit(m_editor);
    m_defaultEdit->setObjectName("markupColumnDefaultEdit");
    m_defaultEdit->setToolTip(tr("Value used for the markups, which have no value of their own"));
    m_choicesEdit = new QPlainTextEdit(m_editor);
    m_choicesEdit->setObjectName("markupColumnChoicesEdit");
    m_choicesEdit->setPlaceholderText(tr("One value on each line"));
    m_choicesEdit->setMaximumHeight(pdf::PDFWidgetUtils::scaleDPI_y(this, 80));

    QWidget* kindsWidget = new QWidget(m_editor);
    QHBoxLayout* kindsLayout = new QHBoxLayout(kindsWidget);
    kindsLayout->setContentsMargins(0, 0, 0, 0);
    const QStringList kindNames = { pdf::PDFMarkupsList::getKindName(pdf::PDFMarkupKind::Count),
                                    pdf::PDFMarkupsList::getKindName(pdf::PDFMarkupKind::Length),
                                    pdf::PDFMarkupsList::getKindName(pdf::PDFMarkupKind::Area),
                                    tr("Other markups") };
    for (int i = 0; i < 4; ++i)
    {
        m_kindCheckBoxes[i] = new QCheckBox(kindNames[i], kindsWidget);
        m_kindCheckBoxes[i]->setObjectName(QString("markupColumnKindCheckBox%1").arg(i));
        kindsLayout->addWidget(m_kindCheckBoxes[i]);
        connect(m_kindCheckBoxes[i], &QCheckBox::toggled, this, &PDFMarkupColumnsDialog::onEditorChanged);
    }
    kindsLayout->addStretch(1);

    m_labelsEdit = new QLineEdit(m_editor);
    m_labelsEdit->setObjectName("markupColumnLabelsEdit");
    m_labelsEdit->setPlaceholderText(tr("All types; or e.g. Trench, Conduit"));
    m_labelsEdit->setToolTip(tr("Fixture types or subjects, separated by commas, whose markups use the column"));

    QFormLayout* editorLayout = new QFormLayout(m_editor);
    editorLayout->setContentsMargins(0, 0, 0, 0);
    editorLayout->addRow(tr("Name:"), m_nameEdit);
    editorLayout->addRow(tr("Type:"), m_typeComboBox);
    editorLayout->addRow(tr("Formula:"), formulaLayout);
    editorLayout->addRow(tr("Values:"), m_choicesEdit);
    editorLayout->addRow(tr("Unit:"), m_unitEdit);
    editorLayout->addRow(tr("Decimals:"), m_decimalsSpinBox);
    editorLayout->addRow(tr("Default:"), m_defaultEdit);
    editorLayout->addRow(tr("Total:"), m_totalComboBox);
    editorLayout->addRow(tr("Used for:"), kindsWidget);
    editorLayout->addRow(tr("Only types:"), m_labelsEdit);

    QHBoxLayout* mainLayout = new QHBoxLayout();
    mainLayout->addLayout(listLayout, 2);
    mainLayout->addWidget(m_editor, 3);

    m_errorLabel = new QLabel(this);
    m_errorLabel->setObjectName("markupColumnsErrorLabel");
    m_errorLabel->setWordWrap(true);
    QPalette errorPalette = m_errorLabel->palette();
    errorPalette.setColor(QPalette::WindowText, QColor(198, 40, 40));
    m_errorLabel->setPalette(errorPalette);

    QLabel* hintLabel = new QLabel(tr("Values are typed in the Markups List (double-click a cell, or right-click the selected markups). "
                                      "Formulas are computed for each markup and summed in the takeoff summary. "
                                      "Captions can show a column as {column name}."), this);
    hintLabel->setWordWrap(true);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_okButton = buttonBox->button(QDialogButtonBox::Ok);
    QPushButton* importButton = buttonBox->addButton(tr("Import..."), QDialogButtonBox::ResetRole);
    QPushButton* exportButton = buttonBox->addButton(tr("Export..."), QDialogButtonBox::ResetRole);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addLayout(mainLayout, 1);
    layout->addWidget(hintLabel);
    layout->addWidget(m_errorLabel);
    layout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::accepted, this, &PDFMarkupColumnsDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &PDFMarkupColumnsDialog::reject);
    connect(importButton, &QPushButton::clicked, this, &PDFMarkupColumnsDialog::onImportClicked);
    connect(exportButton, &QPushButton::clicked, this, &PDFMarkupColumnsDialog::onExportClicked);
    connect(removeButton, &QPushButton::clicked, this, [this]() { removeColumn(m_columnsList->currentRow()); });
    connect(upButton, &QPushButton::clicked, this, [this]() { moveColumn(-1); });
    connect(downButton, &QPushButton::clicked, this, [this]() { moveColumn(1); });
    connect(m_columnsList, &QListWidget::currentRowChanged, this, &PDFMarkupColumnsDialog::onSelectionChanged);
    connect(m_nameEdit, &QLineEdit::textEdited, this, &PDFMarkupColumnsDialog::onEditorChanged);
    connect(m_typeComboBox, &QComboBox::currentIndexChanged, this, &PDFMarkupColumnsDialog::onEditorChanged);
    connect(m_formulaEdit, &QLineEdit::textEdited, this, &PDFMarkupColumnsDialog::onEditorChanged);
    connect(m_unitEdit, &QLineEdit::textEdited, this, &PDFMarkupColumnsDialog::onEditorChanged);
    connect(m_decimalsSpinBox, &QSpinBox::valueChanged, this, &PDFMarkupColumnsDialog::onEditorChanged);
    connect(m_totalComboBox, &QComboBox::currentIndexChanged, this, &PDFMarkupColumnsDialog::onEditorChanged);
    connect(m_defaultEdit, &QLineEdit::textEdited, this, &PDFMarkupColumnsDialog::onEditorChanged);
    connect(m_choicesEdit, &QPlainTextEdit::textChanged, this, &PDFMarkupColumnsDialog::onEditorChanged);
    connect(m_labelsEdit, &QLineEdit::textEdited, this, &PDFMarkupColumnsDialog::onEditorChanged);
    connect(m_insertNameComboBox, &QComboBox::activated, this, [this](int index)
    {
        if (index > 0)
        {
            const QString name = m_insertNameComboBox->itemData(index).toString();
            m_formulaEdit->insert(name.contains(QChar(' ')) || name.contains(QChar('%')) ? QString("[%1]").arg(name) : name);
            m_insertNameComboBox->setCurrentIndex(0);
            onEditorChanged();
            m_formulaEdit->setFocus();
        }
    });

    updateList();
    selectColumn(m_columns.empty() ? -1 : 0);
    updateEditor();
    updateValidation();

    resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(860, 480)));
}

PDFMarkupColumnsDialog::~PDFMarkupColumnsDialog()
{

}

pdf::PDFMarkupColumn* PDFMarkupColumnsDialog::getSelectedColumn()
{
    const int row = m_columnsList->currentRow();
    return row >= 0 && row < int(m_columns.size()) ? &m_columns[row] : nullptr;
}

int PDFMarkupColumnsDialog::addColumn(pdf::PDFMarkupColumnType type)
{
    pdf::PDFMarkupColumn column;
    column.id = pdf::PDFMarkupColumnSet::createId(m_columns);
    column.type = type;

    // Unique name
    const QString baseName = pdf::PDFMarkupColumnSet::getTypeName(type);
    QString name = baseName;
    for (int i = 2; std::any_of(m_columns.cbegin(), m_columns.cend(), [&name](const pdf::PDFMarkupColumn& existing) { return existing.name.compare(name, Qt::CaseInsensitive) == 0; }); ++i)
    {
        name = QString("%1 %2").arg(baseName).arg(i);
    }
    column.name = name;

    switch (type)
    {
        case pdf::PDFMarkupColumnType::Formula:
            column.formula = QStringLiteral("Count");
            column.total = pdf::PDFMarkupColumnTotal::Sum;
            break;
        case pdf::PDFMarkupColumnType::Choice:
            column.choices = QStringList() << tr("Option 1") << tr("Option 2");
            break;
        case pdf::PDFMarkupColumnType::Check:
            column.decimals = 0;
            column.total = pdf::PDFMarkupColumnTotal::Sum;
            break;
        default:
            break;
    }

    m_columns.push_back(column);
    updateList();
    selectColumn(int(m_columns.size()) - 1);
    updateValidation();
    m_nameEdit->setFocus();
    m_nameEdit->selectAll();
    return int(m_columns.size()) - 1;
}

void PDFMarkupColumnsDialog::addPreset(pdf::PDFMarkupColumnSet::Preset preset)
{
    const size_t oldCount = m_columns.size();
    pdf::PDFMarkupColumnSet::addPreset(m_columns, preset);
    updateList();
    selectColumn(m_columns.size() > oldCount ? int(m_columns.size()) - 1 : m_columnsList->currentRow());
    updateValidation();
}

void PDFMarkupColumnsDialog::removeColumn(int index)
{
    if (index < 0 || index >= int(m_columns.size()))
    {
        return;
    }

    m_columns.erase(m_columns.begin() + index);
    updateList();
    selectColumn(qMin(index, int(m_columns.size()) - 1));
    updateValidation();
}

void PDFMarkupColumnsDialog::moveColumn(int offset)
{
    const int row = m_columnsList->currentRow();
    const int newRow = row + offset;
    if (row < 0 || newRow < 0 || newRow >= int(m_columns.size()))
    {
        return;
    }

    std::swap(m_columns[row], m_columns[newRow]);
    updateList();
    selectColumn(newRow);
}

void PDFMarkupColumnsDialog::selectColumn(int index)
{
    m_columnsList->setCurrentRow(index);
    updateEditor();
}

QString PDFMarkupColumnsDialog::getError() const
{
    return pdf::PDFMarkupColumnSet::validate(m_columns);
}

void PDFMarkupColumnsDialog::updateList()
{
    pdf::PDFTemporaryValueChange<bool> guard(&m_updating, true);

    const int row = m_columnsList->currentRow();
    if (m_columnsList->count() != int(m_columns.size()))
    {
        m_columnsList->clear();
        for (const pdf::PDFMarkupColumn& column : m_columns)
        {
            m_columnsList->addItem(PDFMarkupColumnsDialogHelper::getColumnText(column));
        }
        m_columnsList->setCurrentRow(qMin(row, m_columnsList->count() - 1));
    }
    else
    {
        for (int i = 0; i < m_columnsList->count(); ++i)
        {
            m_columnsList->item(i)->setText(PDFMarkupColumnsDialogHelper::getColumnText(m_columns[i]));
        }
    }
}

void PDFMarkupColumnsDialog::updateEditor()
{
    pdf::PDFTemporaryValueChange<bool> guard(&m_updating, true);

    const pdf::PDFMarkupColumn* column = getSelectedColumn();
    m_editor->setEnabled(column != nullptr);

    const pdf::PDFMarkupColumn emptyColumn;
    const pdf::PDFMarkupColumn& current = column ? *column : emptyColumn;
    const bool isFormula = current.type == pdf::PDFMarkupColumnType::Formula;
    const bool isNumeric = current.isNumeric() && current.type != pdf::PDFMarkupColumnType::Check;

    m_nameEdit->setText(current.name);
    m_typeComboBox->setCurrentIndex(int(current.type));
    m_formulaEdit->setText(current.formula);
    m_formulaEdit->setEnabled(isFormula);
    m_insertNameComboBox->setEnabled(isFormula);
    m_choicesEdit->setPlainText(current.choices.join(QChar('\n')));
    m_choicesEdit->setEnabled(current.type == pdf::PDFMarkupColumnType::Choice);
    m_unitEdit->setText(current.unit);
    m_unitEdit->setEnabled(isNumeric);
    m_decimalsSpinBox->setValue(current.decimals);
    m_decimalsSpinBox->setEnabled(isNumeric);
    m_totalComboBox->setCurrentIndex(int(current.total));
    m_totalComboBox->setEnabled(current.isNumeric());
    m_defaultEdit->setText(current.defaultValue);
    m_defaultEdit->setEnabled(!isFormula);
    m_labelsEdit->setText(current.labels.join(QStringLiteral(", ")));

    const bool allKinds = current.kinds.empty();
    auto hasKind = [&current](pdf::PDFMarkupKind kind) { return std::find(current.kinds.cbegin(), current.kinds.cend(), kind) != current.kinds.cend(); };
    m_kindCheckBoxes[0]->setChecked(allKinds || hasKind(pdf::PDFMarkupKind::Count));
    m_kindCheckBoxes[1]->setChecked(allKinds || hasKind(pdf::PDFMarkupKind::Length));
    m_kindCheckBoxes[2]->setChecked(allKinds || hasKind(pdf::PDFMarkupKind::Area));
    const std::vector<pdf::PDFMarkupKind> otherKinds = PDFMarkupColumnsDialogHelper::getOtherKinds();
    m_kindCheckBoxes[3]->setChecked(allKinds || std::any_of(otherKinds.cbegin(), otherKinds.cend(), hasKind));

    // Names, which can be inserted into the formula
    m_insertNameComboBox->clear();
    m_insertNameComboBox->addItem(tr("Insert..."), QString());
    for (const pdf::PDFMarkupColumn& otherColumn : m_columns)
    {
        if (&otherColumn != column)
        {
            m_insertNameComboBox->addItem(otherColumn.name, otherColumn.name);
            m_insertNameComboBox->setItemData(m_insertNameComboBox->count() - 1, tr("Column"), Qt::ToolTipRole);
        }
    }
    for (const QString& name : pdf::PDFMarkupColumnSet::getBuiltInNames())
    {
        m_insertNameComboBox->addItem(name, name);
        m_insertNameComboBox->setItemData(m_insertNameComboBox->count() - 1, pdf::PDFMarkupColumnSet::getBuiltInDescription(name), Qt::ToolTipRole);
    }
}

void PDFMarkupColumnsDialog::updateValidation()
{
    const QString error = getError();
    m_errorLabel->setText(error);
    m_errorLabel->setVisible(!error.isEmpty());
    m_okButton->setEnabled(error.isEmpty());
}

void PDFMarkupColumnsDialog::onSelectionChanged()
{
    if (!m_updating)
    {
        updateEditor();
    }
}

void PDFMarkupColumnsDialog::onEditorChanged()
{
    pdf::PDFMarkupColumn* column = getSelectedColumn();
    if (m_updating || !column)
    {
        return;
    }

    const pdf::PDFMarkupColumnType oldType = column->type;
    column->name = m_nameEdit->text().simplified();
    column->type = pdf::PDFMarkupColumnType(m_typeComboBox->currentData().toInt());
    column->formula = m_formulaEdit->text().trimmed();
    column->unit = m_unitEdit->text().trimmed();
    column->decimals = m_decimalsSpinBox->value();
    column->total = column->isNumeric() ? pdf::PDFMarkupColumnTotal(m_totalComboBox->currentData().toInt()) : pdf::PDFMarkupColumnTotal::None;
    column->defaultValue = column->isInput() ? m_defaultEdit->text().trimmed() : QString();

    column->choices.clear();
    for (const QString& line : m_choicesEdit->toPlainText().split(QChar('\n')))
    {
        if (!line.trimmed().isEmpty() && !column->choices.contains(line.trimmed()))
        {
            column->choices << line.trimmed();
        }
    }

    column->labels.clear();
    for (const QString& label : m_labelsEdit->text().split(QChar(',')))
    {
        if (!label.trimmed().isEmpty())
        {
            column->labels << label.trimmed();
        }
    }

    // At least one kind of the markups uses the column
    if (std::none_of(std::begin(m_kindCheckBoxes), std::end(m_kindCheckBoxes), [](const QCheckBox* checkBox) { return checkBox->isChecked(); }))
    {
        pdf::PDFTemporaryValueChange<bool> guard(&m_updating, true);
        QCheckBox* checkBox = qobject_cast<QCheckBox*>(sender());
        (checkBox ? checkBox : m_kindCheckBoxes[0])->setChecked(true);
    }

    const bool count = m_kindCheckBoxes[0]->isChecked();
    const bool length = m_kindCheckBoxes[1]->isChecked();
    const bool area = m_kindCheckBoxes[2]->isChecked();
    const bool other = m_kindCheckBoxes[3]->isChecked();
    column->kinds.clear();
    if (!(count && length && area && other))
    {
        if (count) { column->kinds.push_back(pdf::PDFMarkupKind::Count); }
        if (length) { column->kinds.push_back(pdf::PDFMarkupKind::Length); }
        if (area) { column->kinds.push_back(pdf::PDFMarkupKind::Area); }
        if (other)
        {
            const std::vector<pdf::PDFMarkupKind> otherKinds = PDFMarkupColumnsDialogHelper::getOtherKinds();
            column->kinds.insert(column->kinds.end(), otherKinds.cbegin(), otherKinds.cend());
        }
    }

    updateList();
    if (oldType != column->type)
    {
        updateEditor();
    }
    updateValidation();
}

void PDFMarkupColumnsDialog::onImportClicked()
{
    const QString fileName = QFileDialog::getOpenFileName(this, tr("Import Columns"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation), tr("Markup columns (*.json)"));
    if (fileName.isEmpty())
    {
        return;
    }

    QFile file(fileName);
    bool ok = false;
    pdf::PDFMarkupColumns columns;
    if (file.open(QFile::ReadOnly))
    {
        columns = pdf::PDFMarkupColumnSet::fromJson(file.readAll(), &ok);
    }

    if (!ok)
    {
        QMessageBox::critical(this, tr("Import Columns"), tr("The file '%1' is not a file of markup columns.").arg(QDir::toNativeSeparators(fileName)));
        return;
    }

    pdf::PDFMarkupColumnSet::merge(m_columns, columns);
    updateList();
    selectColumn(m_columns.empty() ? -1 : 0);
    updateValidation();
}

void PDFMarkupColumnsDialog::onExportClicked()
{
    const QString defaultFileName = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(tr("Markup Columns.json"));
    const QString fileName = QFileDialog::getSaveFileName(this, tr("Export Columns"), defaultFileName, tr("Markup columns (*.json)"));
    if (fileName.isEmpty())
    {
        return;
    }

    QSaveFile file(fileName);
    if (!file.open(QFile::WriteOnly) || file.write(pdf::PDFMarkupColumnSet::toJson(m_columns)) < 0 || !file.commit())
    {
        QMessageBox::critical(this, tr("Export Columns"), tr("Can't write the file '%1'.").arg(QDir::toNativeSeparators(fileName)));
    }
}

}   // namespace pdfviewer
