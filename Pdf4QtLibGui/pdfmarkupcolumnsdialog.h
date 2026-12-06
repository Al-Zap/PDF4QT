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


#ifndef PDFMARKUPCOLUMNSDIALOG_H
#define PDFMARKUPCOLUMNSDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfmarkupcolumns.h"

#include <QDialog>

class QLabel;
class QSpinBox;
class QLineEdit;
class QComboBox;
class QCheckBox;
class QListWidget;
class QPushButton;
class QPlainTextEdit;

namespace pdfviewer
{

/// Editor of the custom columns of the markups list: text, number, choice, date,
/// check and formula columns, ready-made columns (trench volume, area volume,
/// labor hours, wire length), import and export of the columns
class PDF4QTLIBGUILIBSHARED_EXPORT PDFMarkupColumnsDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    explicit PDFMarkupColumnsDialog(pdf::PDFMarkupColumns columns, QWidget* parent);
    virtual ~PDFMarkupColumnsDialog() override;

    const pdf::PDFMarkupColumns& getColumns() const { return m_columns; }

    /// Adds a new column of the type, selects it and returns its index
    int addColumn(pdf::PDFMarkupColumnType type);

    /// Adds the columns of the preset
    void addPreset(pdf::PDFMarkupColumnSet::Preset preset);

    /// Removes the column
    void removeColumn(int index);

    /// Moves the selected column up (-1) or down (+1)
    void moveColumn(int offset);

    /// Selects the column
    void selectColumn(int index);

    /// Returns the error of the columns (empty, if they are valid)
    QString getError() const;

    QListWidget* getColumnsList() const { return m_columnsList; }
    QLineEdit* getNameEdit() const { return m_nameEdit; }
    QComboBox* getTypeComboBox() const { return m_typeComboBox; }
    QLineEdit* getFormulaEdit() const { return m_formulaEdit; }
    QLineEdit* getUnitEdit() const { return m_unitEdit; }
    QSpinBox* getDecimalsSpinBox() const { return m_decimalsSpinBox; }
    QComboBox* getTotalComboBox() const { return m_totalComboBox; }
    QLineEdit* getDefaultEdit() const { return m_defaultEdit; }
    QPlainTextEdit* getChoicesEdit() const { return m_choicesEdit; }
    QLineEdit* getLabelsEdit() const { return m_labelsEdit; }
    QCheckBox* getKindCheckBox(int index) const { return m_kindCheckBoxes[index]; }
    QLabel* getErrorLabel() const { return m_errorLabel; }
    QPushButton* getOkButton() const { return m_okButton; }

private:
    void updateList();
    void updateEditor();
    void updateValidation();
    void onSelectionChanged();
    void onEditorChanged();
    void onImportClicked();
    void onExportClicked();
    pdf::PDFMarkupColumn* getSelectedColumn();

    pdf::PDFMarkupColumns m_columns;
    QListWidget* m_columnsList = nullptr;
    QWidget* m_editor = nullptr;
    QLineEdit* m_nameEdit = nullptr;
    QComboBox* m_typeComboBox = nullptr;
    QLineEdit* m_formulaEdit = nullptr;
    QComboBox* m_insertNameComboBox = nullptr;
    QLineEdit* m_unitEdit = nullptr;
    QSpinBox* m_decimalsSpinBox = nullptr;
    QComboBox* m_totalComboBox = nullptr;
    QLineEdit* m_defaultEdit = nullptr;
    QPlainTextEdit* m_choicesEdit = nullptr;
    QLineEdit* m_labelsEdit = nullptr;
    QCheckBox* m_kindCheckBoxes[4] = { };
    QLabel* m_errorLabel = nullptr;
    QPushButton* m_okButton = nullptr;
    bool m_updating = false;
};

}   // namespace pdfviewer

#endif // PDFMARKUPCOLUMNSDIALOG_H
