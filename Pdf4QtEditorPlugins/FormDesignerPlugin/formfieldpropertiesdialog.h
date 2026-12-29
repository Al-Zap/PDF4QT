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

#ifndef FORMFIELDPROPERTIESDIALOG_H
#define FORMFIELDPROPERTIESDIALOG_H

#include "pdfformdesigner.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QSpinBox;
class QStackedWidget;
class QTableWidget;
class QToolButton;

namespace pdfplugin
{

/// Properties of a form field: name, tooltip, flags, appearance and the
/// options of the type of the field (format of a text field, export value
/// of a check box, items of a list...)
class FormFieldPropertiesDialog : public QDialog
{
    Q_OBJECT

public:
    /// \param storage Objects of the document (names of the other fields are checked)
    /// \param widget Widget of the edited field (invalid for a new field)
    /// \param design Properties of the field
    /// \param parent Parent widget
    explicit FormFieldPropertiesDialog(const pdf::PDFObjectStorage* storage, pdf::PDFObjectReference widget, const pdf::PDFFormFieldDesign& design, QWidget* parent);

    pdf::PDFFormFieldDesign getDesign() const;

    /// Returns true, if the appearance should be used for the new fields of the type
    bool isUseAsDefault() const;

    /// Returns error of the values, empty string means valid values
    QString validate() const;

    virtual void accept() override;

    /// Returns color of a color button (invalid color = no color)
    static QColor getButtonColor(const QToolButton* button);

    /// Sets color of a color button
    static void setButtonColor(QToolButton* button, const QColor& color);

private:
    QWidget* createGeneralPage();
    QWidget* createAppearancePage();
    QWidget* createOptionsPage();
    QToolButton* createColorButton(const QString& objectName, bool allowNoColor);
    void loadDesign();
    void updateEnabledState();
    void updateDefaultItems();

    const pdf::PDFObjectStorage* m_storage;
    pdf::PDFObjectReference m_widget;
    pdf::PDFFormFieldDesign m_design;

    // Values shown by the spin boxes for the original design (rounded and limited by them)
    double m_loadedBorderWidth = 0.0;
    double m_loadedFontSize = 0.0;

    // General
    QLineEdit* m_nameEdit = nullptr;
    QLineEdit* m_tooltipEdit = nullptr;
    QComboBox* m_visibilityCombo = nullptr;
    QCheckBox* m_readOnlyCheck = nullptr;
    QCheckBox* m_requiredCheck = nullptr;
    QCheckBox* m_noExportCheck = nullptr;

    // Appearance
    QToolButton* m_borderColorButton = nullptr;
    QToolButton* m_backgroundColorButton = nullptr;
    QToolButton* m_textColorButton = nullptr;
    QDoubleSpinBox* m_borderWidthSpin = nullptr;
    QComboBox* m_borderStyleCombo = nullptr;
    QDoubleSpinBox* m_fontSizeSpin = nullptr;
    QComboBox* m_alignmentCombo = nullptr;
    QCheckBox* m_useAsDefaultCheck = nullptr;

    // Options
    QStackedWidget* m_optionsStack = nullptr;
    QLineEdit* m_textValueEdit = nullptr;
    QCheckBox* m_multilineCheck = nullptr;
    QCheckBox* m_passwordCheck = nullptr;
    QCheckBox* m_scrollCheck = nullptr;
    QCheckBox* m_spellCheck = nullptr;
    QCheckBox* m_limitCheck = nullptr;
    QSpinBox* m_maxLengthSpin = nullptr;
    QCheckBox* m_combCheck = nullptr;
    QComboBox* m_formatCombo = nullptr;
    QSpinBox* m_decimalsSpin = nullptr;
    QComboBox* m_dateFormatCombo = nullptr;
    QComboBox* m_timeFormatCombo = nullptr;
    QLineEdit* m_exportValueEdit = nullptr;
    QComboBox* m_checkStyleCombo = nullptr;
    QCheckBox* m_checkedCheck = nullptr;
    QTableWidget* m_itemsTable = nullptr;
    QComboBox* m_defaultItemCombo = nullptr;
    QCheckBox* m_editableCheck = nullptr;
    QCheckBox* m_sortCheck = nullptr;
    QCheckBox* m_multiSelectCheck = nullptr;
    QCheckBox* m_commitCheck = nullptr;
    QLineEdit* m_captionEdit = nullptr;
    QComboBox* m_buttonActionCombo = nullptr;
};

}   // namespace pdfplugin

#endif // FORMFIELDPROPERTIESDIALOG_H
