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

#include "formfieldpropertiesdialog.h"

#include "pdfwidgetutils.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace pdfplugin
{

FormFieldPropertiesDialog::FormFieldPropertiesDialog(const pdf::PDFObjectStorage* storage, pdf::PDFObjectReference widget, const pdf::PDFFormFieldDesign& design, QWidget* parent) :
    QDialog(parent),
    m_storage(storage),
    m_widget(widget),
    m_design(design)
{
    setWindowTitle(tr("%1 Properties").arg(pdf::PDFFormFieldDesign::getTypeName(design.type)));
    setObjectName("FormFieldPropertiesDialog");

    QVBoxLayout* layout = new QVBoxLayout(this);
    QTabWidget* tabs = new QTabWidget(this);
    tabs->setObjectName("tabs");
    tabs->addTab(createGeneralPage(), tr("General"));
    tabs->addTab(createAppearancePage(), tr("Appearance"));
    tabs->addTab(createOptionsPage(), tr("Options"));
    layout->addWidget(tabs);

    QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->setObjectName("buttonBox");
    connect(buttons, &QDialogButtonBox::accepted, this, &FormFieldPropertiesDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &FormFieldPropertiesDialog::reject);
    layout->addWidget(buttons);

    loadDesign();
    updateEnabledState();

    m_nameEdit->setFocus();
    m_nameEdit->selectAll();
    pdf::PDFWidgetUtils::style(this);
    resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(460, 420)));
}

QToolButton* FormFieldPropertiesDialog::createColorButton(const QString& objectName, bool allowNoColor)
{
    QToolButton* button = new QToolButton(this);
    button->setObjectName(objectName);
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button->setMinimumWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, 120));

    QMenu* menu = new QMenu(button);
    menu->addAction(tr("Choose Color..."), this, [this, button]()
    {
        const QColor color = QColorDialog::getColor(getButtonColor(button).isValid() ? getButtonColor(button) : QColor(Qt::black), this, tr("Select Color"));
        if (color.isValid())
        {
            setButtonColor(button, color);
        }
    });
    if (allowNoColor)
    {
        menu->addAction(tr("No Color"), this, [button]() { setButtonColor(button, QColor()); });
    }
    button->setMenu(menu);
    button->setPopupMode(QToolButton::InstantPopup);
    return button;
}

QColor FormFieldPropertiesDialog::getButtonColor(const QToolButton* button)
{
    return button->property("color").value<QColor>();
}

void FormFieldPropertiesDialog::setButtonColor(QToolButton* button, const QColor& color)
{
    button->setProperty("color", color);

    QPixmap pixmap(16, 16);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setPen(Qt::gray);
    if (color.isValid())
    {
        painter.setBrush(color);
        painter.drawRect(0, 0, 15, 15);
    }
    else
    {
        painter.setBrush(Qt::white);
        painter.drawRect(0, 0, 15, 15);
        painter.setPen(Qt::red);
        painter.drawLine(1, 14, 14, 1);
    }
    painter.end();

    button->setIcon(QIcon(pixmap));
    button->setText(color.isValid() ? color.name().toUpper() : tr("None"));
}

QWidget* FormFieldPropertiesDialog::createGeneralPage()
{
    QWidget* page = new QWidget(this);
    QFormLayout* layout = new QFormLayout(page);

    m_nameEdit = new QLineEdit(page);
    m_nameEdit->setObjectName("nameEdit");
    m_tooltipEdit = new QLineEdit(page);
    m_tooltipEdit->setObjectName("tooltipEdit");
    m_visibilityCombo = new QComboBox(page);
    m_visibilityCombo->setObjectName("visibilityCombo");
    m_visibilityCombo->addItem(tr("Visible"), int(pdf::PDFFormFieldDesign::Visibility::Visible));
    m_visibilityCombo->addItem(tr("Hidden"), int(pdf::PDFFormFieldDesign::Visibility::Hidden));
    m_visibilityCombo->addItem(tr("Visible but doesn't print"), int(pdf::PDFFormFieldDesign::Visibility::VisibleNoPrint));
    m_visibilityCombo->addItem(tr("Hidden but printable"), int(pdf::PDFFormFieldDesign::Visibility::HiddenPrintable));

    m_readOnlyCheck = new QCheckBox(tr("Read only"), page);
    m_readOnlyCheck->setObjectName("readOnlyCheck");
    m_requiredCheck = new QCheckBox(tr("Required"), page);
    m_requiredCheck->setObjectName("requiredCheck");
    m_noExportCheck = new QCheckBox(tr("Do not export the value"), page);
    m_noExportCheck->setObjectName("noExportCheck");

    const bool isRadio = m_design.type == pdf::PDFFormFieldDesign::Type::RadioButton;
    layout->addRow(isRadio ? tr("Group name:") : tr("Name:"), m_nameEdit);
    layout->addRow(tr("Tooltip:"), m_tooltipEdit);
    layout->addRow(tr("Form field:"), m_visibilityCombo);
    layout->addRow(QString(), m_readOnlyCheck);
    layout->addRow(QString(), m_requiredCheck);
    layout->addRow(QString(), m_noExportCheck);

    QLabel* hint = new QLabel(isRadio ? tr("Radio buttons with the same group name form one choice - only one of them can be selected.")
                                      : tr("Each field has a unique name. The name is used when the form data are exported."), page);
    hint->setWordWrap(true);
    layout->addRow(hint);
    return page;
}

QWidget* FormFieldPropertiesDialog::createAppearancePage()
{
    QWidget* page = new QWidget(this);
    QFormLayout* layout = new QFormLayout(page);

    m_borderColorButton = createColorButton("borderColorButton", true);
    m_backgroundColorButton = createColorButton("backgroundColorButton", true);
    m_textColorButton = createColorButton("textColorButton", false);

    m_borderWidthSpin = new QDoubleSpinBox(page);
    m_borderWidthSpin->setObjectName("borderWidthSpin");
    m_borderWidthSpin->setRange(0.25, 12.0);
    m_borderWidthSpin->setSingleStep(0.5);
    m_borderWidthSpin->setSuffix(tr(" pt"));

    m_borderStyleCombo = new QComboBox(page);
    m_borderStyleCombo->setObjectName("borderStyleCombo");
    m_borderStyleCombo->addItem(tr("Solid"), int(pdf::PDFFormFieldDesign::BorderStyle::Solid));
    m_borderStyleCombo->addItem(tr("Dashed"), int(pdf::PDFFormFieldDesign::BorderStyle::Dashed));
    m_borderStyleCombo->addItem(tr("Beveled"), int(pdf::PDFFormFieldDesign::BorderStyle::Beveled));
    m_borderStyleCombo->addItem(tr("Inset"), int(pdf::PDFFormFieldDesign::BorderStyle::Inset));
    m_borderStyleCombo->addItem(tr("Underline"), int(pdf::PDFFormFieldDesign::BorderStyle::Underline));

    m_fontSizeSpin = new QDoubleSpinBox(page);
    m_fontSizeSpin->setObjectName("fontSizeSpin");
    m_fontSizeSpin->setRange(0.0, 72.0);
    m_fontSizeSpin->setDecimals(1);
    m_fontSizeSpin->setSpecialValueText(tr("Auto"));
    m_fontSizeSpin->setSuffix(tr(" pt"));

    m_alignmentCombo = new QComboBox(page);
    m_alignmentCombo->setObjectName("alignmentCombo");
    m_alignmentCombo->addItem(tr("Left"), 0);
    m_alignmentCombo->addItem(tr("Center"), 1);
    m_alignmentCombo->addItem(tr("Right"), 2);

    m_useAsDefaultCheck = new QCheckBox(tr("Use this appearance for new fields"), page);
    m_useAsDefaultCheck->setObjectName("useAsDefaultCheck");

    layout->addRow(tr("Border color:"), m_borderColorButton);
    layout->addRow(tr("Border width:"), m_borderWidthSpin);
    layout->addRow(tr("Border style:"), m_borderStyleCombo);
    layout->addRow(tr("Fill color:"), m_backgroundColorButton);
    layout->addRow(m_design.type == pdf::PDFFormFieldDesign::Type::CheckBox || m_design.type == pdf::PDFFormFieldDesign::Type::RadioButton ? tr("Mark color:") : tr("Text color:"), m_textColorButton);
    layout->addRow(tr("Font size:"), m_fontSizeSpin);
    layout->addRow(tr("Alignment:"), m_alignmentCombo);
    layout->addRow(QString(), m_useAsDefaultCheck);
    return page;
}

QWidget* FormFieldPropertiesDialog::createOptionsPage()
{
    m_optionsStack = new QStackedWidget(this);
    m_optionsStack->setObjectName("optionsStack");

    // Text field
    {
        QWidget* page = new QWidget(m_optionsStack);
        QFormLayout* layout = new QFormLayout(page);

        m_textValueEdit = new QLineEdit(page);
        m_textValueEdit->setObjectName("textValueEdit");
        m_multilineCheck = new QCheckBox(tr("Multi-line"), page);
        m_multilineCheck->setObjectName("multilineCheck");
        m_passwordCheck = new QCheckBox(tr("Password (characters are hidden)"), page);
        m_passwordCheck->setObjectName("passwordCheck");
        m_scrollCheck = new QCheckBox(tr("Scroll long text"), page);
        m_scrollCheck->setObjectName("scrollCheck");
        m_spellCheck = new QCheckBox(tr("Check spelling"), page);
        m_spellCheck->setObjectName("spellCheck");

        m_limitCheck = new QCheckBox(tr("Limit of characters:"), page);
        m_limitCheck->setObjectName("limitCheck");
        m_maxLengthSpin = new QSpinBox(page);
        m_maxLengthSpin->setObjectName("maxLengthSpin");
        m_maxLengthSpin->setRange(1, 10000);
        m_combCheck = new QCheckBox(tr("Comb of characters (one box for each character)"), page);
        m_combCheck->setObjectName("combCheck");

        m_formatCombo = new QComboBox(page);
        m_formatCombo->setObjectName("formatCombo");
        m_formatCombo->addItem(tr("None"), int(pdf::PDFFormFieldDesign::Format::None));
        m_formatCombo->addItem(tr("Number"), int(pdf::PDFFormFieldDesign::Format::Number));
        m_formatCombo->addItem(tr("Percentage"), int(pdf::PDFFormFieldDesign::Format::Percent));
        m_formatCombo->addItem(tr("Date"), int(pdf::PDFFormFieldDesign::Format::Date));
        m_formatCombo->addItem(tr("Time"), int(pdf::PDFFormFieldDesign::Format::Time));
        m_formatCombo->addItem(tr("Zip Code"), int(pdf::PDFFormFieldDesign::Format::ZipCode));
        m_formatCombo->addItem(tr("Zip Code + 4"), int(pdf::PDFFormFieldDesign::Format::ZipCode4));
        m_formatCombo->addItem(tr("Phone Number"), int(pdf::PDFFormFieldDesign::Format::Phone));
        m_formatCombo->addItem(tr("Social Security Number"), int(pdf::PDFFormFieldDesign::Format::SocialSecurityNumber));

        m_decimalsSpin = new QSpinBox(page);
        m_decimalsSpin->setObjectName("decimalsSpin");
        m_decimalsSpin->setRange(0, 10);
        m_dateFormatCombo = new QComboBox(page);
        m_dateFormatCombo->setObjectName("dateFormatCombo");
        m_dateFormatCombo->setEditable(true);
        m_dateFormatCombo->addItems({ "mm/dd/yyyy", "m/d/yy", "mm/dd/yy", "dd/mm/yyyy", "yyyy-mm-dd", "mmm d, yyyy", "d-mmm-yyyy", "mmmm d, yyyy" });
        m_timeFormatCombo = new QComboBox(page);
        m_timeFormatCombo->setObjectName("timeFormatCombo");
        m_timeFormatCombo->setEditable(true);
        m_timeFormatCombo->addItems({ "HH:MM", "h:MM tt", "HH:MM:ss", "h:MM:ss tt" });

        QHBoxLayout* limitLayout = new QHBoxLayout();
        limitLayout->addWidget(m_limitCheck);
        limitLayout->addWidget(m_maxLengthSpin);
        limitLayout->addStretch();

        layout->addRow(tr("Default value:"), m_textValueEdit);
        layout->addRow(tr("Format:"), m_formatCombo);
        layout->addRow(tr("Decimal places:"), m_decimalsSpin);
        layout->addRow(tr("Date format:"), m_dateFormatCombo);
        layout->addRow(tr("Time format:"), m_timeFormatCombo);
        layout->addRow(QString(), m_multilineCheck);
        layout->addRow(QString(), m_scrollCheck);
        layout->addRow(QString(), m_spellCheck);
        layout->addRow(QString(), m_passwordCheck);
        layout->addRow(limitLayout);
        layout->addRow(QString(), m_combCheck);

        connect(m_formatCombo, &QComboBox::currentIndexChanged, this, &FormFieldPropertiesDialog::updateEnabledState);
        connect(m_limitCheck, &QCheckBox::toggled, this, &FormFieldPropertiesDialog::updateEnabledState);
        connect(m_multilineCheck, &QCheckBox::toggled, this, &FormFieldPropertiesDialog::updateEnabledState);
        connect(m_passwordCheck, &QCheckBox::toggled, this, &FormFieldPropertiesDialog::updateEnabledState);
        m_optionsStack->addWidget(page);
    }

    // Check box and radio button
    {
        QWidget* page = new QWidget(m_optionsStack);
        QFormLayout* layout = new QFormLayout(page);
        m_exportValueEdit = new QLineEdit(page);
        m_exportValueEdit->setObjectName("exportValueEdit");
        m_checkStyleCombo = new QComboBox(page);
        m_checkStyleCombo->setObjectName("checkStyleCombo");
        m_checkStyleCombo->addItem(tr("Check"), int(pdf::PDFFormFieldDesign::CheckStyle::Check));
        m_checkStyleCombo->addItem(tr("Circle"), int(pdf::PDFFormFieldDesign::CheckStyle::Circle));
        m_checkStyleCombo->addItem(tr("Cross"), int(pdf::PDFFormFieldDesign::CheckStyle::Cross));
        m_checkStyleCombo->addItem(tr("Diamond"), int(pdf::PDFFormFieldDesign::CheckStyle::Diamond));
        m_checkStyleCombo->addItem(tr("Square"), int(pdf::PDFFormFieldDesign::CheckStyle::Square));
        m_checkStyleCombo->addItem(tr("Star"), int(pdf::PDFFormFieldDesign::CheckStyle::Star));
        m_checkedCheck = new QCheckBox(tr("Checked by default"), page);
        m_checkedCheck->setObjectName("checkedCheck");
        layout->addRow(m_design.type == pdf::PDFFormFieldDesign::Type::RadioButton ? tr("Button choice:") : tr("Export value:"), m_exportValueEdit);
        layout->addRow(tr("Style:"), m_checkStyleCombo);
        layout->addRow(QString(), m_checkedCheck);
        m_optionsStack->addWidget(page);
    }

    // Dropdown and list box
    {
        QWidget* page = new QWidget(m_optionsStack);
        QVBoxLayout* layout = new QVBoxLayout(page);
        m_itemsTable = new QTableWidget(0, 2, page);
        m_itemsTable->setObjectName("itemsTable");
        m_itemsTable->setHorizontalHeaderLabels({ tr("Item"), tr("Export value") });
        m_itemsTable->horizontalHeader()->setStretchLastSection(true);
        m_itemsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        m_itemsTable->verticalHeader()->setVisible(false);
        m_itemsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_itemsTable->setSelectionMode(QAbstractItemView::SingleSelection);

        QHBoxLayout* buttonsLayout = new QHBoxLayout();
        QPushButton* addButton = new QPushButton(tr("Add"), page);
        addButton->setObjectName("addItemButton");
        QPushButton* removeButton = new QPushButton(tr("Remove"), page);
        removeButton->setObjectName("removeItemButton");
        QPushButton* upButton = new QPushButton(tr("Up"), page);
        upButton->setObjectName("upItemButton");
        QPushButton* downButton = new QPushButton(tr("Down"), page);
        downButton->setObjectName("downItemButton");
        buttonsLayout->addWidget(addButton);
        buttonsLayout->addWidget(removeButton);
        buttonsLayout->addWidget(upButton);
        buttonsLayout->addWidget(downButton);
        buttonsLayout->addStretch();

        m_defaultItemCombo = new QComboBox(page);
        m_defaultItemCombo->setObjectName("defaultItemCombo");
        m_editableCheck = new QCheckBox(tr("Allow user to enter custom text"), page);
        m_editableCheck->setObjectName("editableCheck");
        m_sortCheck = new QCheckBox(tr("Sort items"), page);
        m_sortCheck->setObjectName("sortCheck");
        m_multiSelectCheck = new QCheckBox(tr("Multiple selection"), page);
        m_multiSelectCheck->setObjectName("multiSelectCheck");
        m_commitCheck = new QCheckBox(tr("Commit selected value immediately"), page);
        m_commitCheck->setObjectName("commitCheck");

        QFormLayout* formLayout = new QFormLayout();
        formLayout->addRow(tr("Default item:"), m_defaultItemCombo);

        layout->addWidget(m_itemsTable);
        layout->addLayout(buttonsLayout);
        layout->addLayout(formLayout);
        layout->addWidget(m_editableCheck);
        layout->addWidget(m_sortCheck);
        layout->addWidget(m_multiSelectCheck);
        layout->addWidget(m_commitCheck);

        connect(addButton, &QPushButton::clicked, this, [this]()
        {
            const int row = m_itemsTable->rowCount();
            m_itemsTable->insertRow(row);
            m_itemsTable->setItem(row, 0, new QTableWidgetItem(tr("Item %1").arg(row + 1)));
            m_itemsTable->setItem(row, 1, new QTableWidgetItem());
            m_itemsTable->setCurrentCell(row, 0);
            m_itemsTable->editItem(m_itemsTable->item(row, 0));
            updateDefaultItems();
        });
        connect(removeButton, &QPushButton::clicked, this, [this]()
        {
            const int row = m_itemsTable->currentRow();
            if (row >= 0)
            {
                m_itemsTable->removeRow(row);
                updateDefaultItems();
            }
        });
        auto moveRow = [this](int direction)
        {
            const int row = m_itemsTable->currentRow();
            const int target = row + direction;
            if (row < 0 || target < 0 || target >= m_itemsTable->rowCount())
            {
                return;
            }
            for (int column = 0; column < 2; ++column)
            {
                QTableWidgetItem* item = m_itemsTable->takeItem(row, column);
                QTableWidgetItem* targetItem = m_itemsTable->takeItem(target, column);
                m_itemsTable->setItem(row, column, targetItem);
                m_itemsTable->setItem(target, column, item);
            }
            m_itemsTable->setCurrentCell(target, 0);
            updateDefaultItems();
        };
        connect(upButton, &QPushButton::clicked, this, [moveRow]() { moveRow(-1); });
        connect(downButton, &QPushButton::clicked, this, [moveRow]() { moveRow(1); });
        connect(m_itemsTable, &QTableWidget::itemChanged, this, &FormFieldPropertiesDialog::updateDefaultItems);
        m_optionsStack->addWidget(page);
    }

    // Signature
    {
        QWidget* page = new QWidget(m_optionsStack);
        QVBoxLayout* layout = new QVBoxLayout(page);
        QLabel* label = new QLabel(tr("The field is signed by the Sign Digitally command of the Protect tab. Until then it marks the place of the signature."), page);
        label->setWordWrap(true);
        layout->addWidget(label);
        layout->addStretch();
        m_optionsStack->addWidget(page);
    }

    // Push button
    {
        QWidget* page = new QWidget(m_optionsStack);
        QFormLayout* layout = new QFormLayout(page);
        m_captionEdit = new QLineEdit(page);
        m_captionEdit->setObjectName("captionEdit");
        m_buttonActionCombo = new QComboBox(page);
        m_buttonActionCombo->setObjectName("buttonActionCombo");
        m_buttonActionCombo->addItem(tr("None"), int(pdf::PDFFormFieldDesign::ButtonAction::None));
        m_buttonActionCombo->addItem(tr("Clear the form"), int(pdf::PDFFormFieldDesign::ButtonAction::ResetForm));
        m_buttonActionCombo->addItem(tr("Print the document"), int(pdf::PDFFormFieldDesign::ButtonAction::Print));
        layout->addRow(tr("Caption:"), m_captionEdit);
        layout->addRow(tr("Action:"), m_buttonActionCombo);
        m_optionsStack->addWidget(page);
    }

    return m_optionsStack;
}

void FormFieldPropertiesDialog::updateDefaultItems()
{
    const QString current = m_defaultItemCombo->currentData().toString();
    QSignalBlocker blocker(m_defaultItemCombo);
    m_defaultItemCombo->clear();
    m_defaultItemCombo->addItem(tr("(none)"), QString());
    for (int row = 0; row < m_itemsTable->rowCount(); ++row)
    {
        const QString text = m_itemsTable->item(row, 0) ? m_itemsTable->item(row, 0)->text() : QString();
        const QString exportValue = (m_itemsTable->item(row, 1) && !m_itemsTable->item(row, 1)->text().isEmpty()) ? m_itemsTable->item(row, 1)->text() : text;
        m_defaultItemCombo->addItem(text, exportValue);
    }

    // Value, which is not in the options (typed by the user), is offered too, so it is not
    // lost, when another property is changed
    bool isOptionValue = m_design.value.isEmpty();
    for (int i = 0; i < m_design.options.size() && !isOptionValue; ++i)
    {
        isOptionValue = m_design.getOptionExportValue(i) == m_design.value;
    }
    if (!isOptionValue && m_defaultItemCombo->findData(m_design.value) < 0)
    {
        m_defaultItemCombo->addItem(m_design.value, m_design.value);
    }

    const int index = m_defaultItemCombo->findData(current);
    m_defaultItemCombo->setCurrentIndex(index >= 0 ? index : 0);
}

void FormFieldPropertiesDialog::loadDesign()
{
    const pdf::PDFFormFieldDesign& d = m_design;

    m_nameEdit->setText(d.name);
    m_tooltipEdit->setText(d.tooltip);
    m_visibilityCombo->setCurrentIndex(qMax(0, m_visibilityCombo->findData(int(d.visibility))));
    m_readOnlyCheck->setChecked(d.readOnly);
    m_requiredCheck->setChecked(d.required);
    m_noExportCheck->setChecked(d.noExport);

    setButtonColor(m_borderColorButton, d.borderColor);
    setButtonColor(m_backgroundColorButton, d.backgroundColor);
    setButtonColor(m_textColorButton, d.textColor.isValid() ? d.textColor : QColor(Qt::black));
    m_borderWidthSpin->setValue(qMax(0.25, d.borderWidth));
    m_borderStyleCombo->setCurrentIndex(qMax(0, m_borderStyleCombo->findData(int(d.borderStyle))));
    m_fontSizeSpin->setValue(d.fontSize);
    m_loadedBorderWidth = m_borderWidthSpin->value();
    m_loadedFontSize = m_fontSizeSpin->value();
    m_alignmentCombo->setCurrentIndex(qBound(0, d.alignment, 2));

    m_textValueEdit->setText(d.type == pdf::PDFFormFieldDesign::Type::Text ? d.value : QString());
    m_multilineCheck->setChecked(d.multiline);
    m_passwordCheck->setChecked(d.password);
    m_scrollCheck->setChecked(!d.doNotScroll);
    m_spellCheck->setChecked(!d.doNotSpellCheck);
    m_limitCheck->setChecked(d.maxLength > 0);
    m_maxLengthSpin->setValue(d.maxLength > 0 ? int(d.maxLength) : 10);
    m_combCheck->setChecked(d.comb);
    m_formatCombo->setCurrentIndex(qMax(0, m_formatCombo->findData(int(d.format))));
    m_decimalsSpin->setValue(d.decimals);
    m_dateFormatCombo->setCurrentText(d.dateFormat);
    m_timeFormatCombo->setCurrentText(d.timeFormat);

    m_exportValueEdit->setText(d.exportValue);
    m_checkStyleCombo->setCurrentIndex(qMax(0, m_checkStyleCombo->findData(int(d.checkStyle))));
    m_checkedCheck->setChecked(d.checked);

    m_itemsTable->setRowCount(0);
    for (int i = 0; i < d.options.size(); ++i)
    {
        m_itemsTable->insertRow(i);
        m_itemsTable->setItem(i, 0, new QTableWidgetItem(d.options[i]));
        const QString exportValue = d.getOptionExportValue(i);
        m_itemsTable->setItem(i, 1, new QTableWidgetItem(exportValue != d.options[i] ? exportValue : QString()));
    }
    updateDefaultItems();
    const int defaultIndex = m_defaultItemCombo->findData(d.value);
    m_defaultItemCombo->setCurrentIndex(d.value.isEmpty() || defaultIndex < 0 ? 0 : defaultIndex);
    m_editableCheck->setChecked(d.editable);
    m_sortCheck->setChecked(d.sort);
    m_multiSelectCheck->setChecked(d.multiSelect);
    m_commitCheck->setChecked(d.commitOnSelectionChange);

    m_captionEdit->setText(d.caption);
    m_buttonActionCombo->setCurrentIndex(qMax(0, m_buttonActionCombo->findData(int(d.buttonAction))));

    switch (d.type)
    {
        case pdf::PDFFormFieldDesign::Type::Text:
            m_optionsStack->setCurrentIndex(0);
            break;
        case pdf::PDFFormFieldDesign::Type::CheckBox:
        case pdf::PDFFormFieldDesign::Type::RadioButton:
            m_optionsStack->setCurrentIndex(1);
            break;
        case pdf::PDFFormFieldDesign::Type::ComboBox:
        case pdf::PDFFormFieldDesign::Type::ListBox:
            m_optionsStack->setCurrentIndex(2);
            break;
        case pdf::PDFFormFieldDesign::Type::Signature:
            m_optionsStack->setCurrentIndex(3);
            break;
        case pdf::PDFFormFieldDesign::Type::PushButton:
            m_optionsStack->setCurrentIndex(4);
            break;
    }
}

void FormFieldPropertiesDialog::updateEnabledState()
{
    const bool hasText = m_design.hasText();
    m_fontSizeSpin->setEnabled(hasText);
    m_alignmentCombo->setEnabled(hasText && m_design.type != pdf::PDFFormFieldDesign::Type::ListBox);

    const auto format = pdf::PDFFormFieldDesign::Format(m_formatCombo->currentData().toInt());
    m_decimalsSpin->setEnabled(format == pdf::PDFFormFieldDesign::Format::Number || format == pdf::PDFFormFieldDesign::Format::Percent);
    m_dateFormatCombo->setEnabled(format == pdf::PDFFormFieldDesign::Format::Date);
    m_timeFormatCombo->setEnabled(format == pdf::PDFFormFieldDesign::Format::Time);
    m_maxLengthSpin->setEnabled(m_limitCheck->isChecked());
    m_combCheck->setEnabled(m_limitCheck->isChecked() && !m_multilineCheck->isChecked() && !m_passwordCheck->isChecked());

    const bool isCombo = m_design.type == pdf::PDFFormFieldDesign::Type::ComboBox;
    m_editableCheck->setVisible(isCombo);
    m_multiSelectCheck->setVisible(!isCombo);
}

pdf::PDFFormFieldDesign FormFieldPropertiesDialog::getDesign() const
{
    pdf::PDFFormFieldDesign d = m_design;

    d.name = pdf::PDFFormDesigner::sanitizeName(m_nameEdit->text());
    d.tooltip = m_tooltipEdit->text().trimmed();
    d.visibility = pdf::PDFFormFieldDesign::Visibility(m_visibilityCombo->currentData().toInt());
    d.readOnly = m_readOnlyCheck->isChecked();
    d.required = m_requiredCheck->isChecked();
    d.noExport = m_noExportCheck->isChecked();

    d.borderColor = getButtonColor(m_borderColorButton);
    d.backgroundColor = getButtonColor(m_backgroundColorButton);
    if (d.textColor.isValid() || getButtonColor(m_textColorButton) != QColor(Qt::black))
    {
        d.textColor = getButtonColor(m_textColorButton);
    }
    if (m_borderWidthSpin->value() != m_loadedBorderWidth || (d.borderColor.isValid() && !m_design.borderColor.isValid()))
    {
        d.borderWidth = m_borderWidthSpin->value();
    }
    d.borderStyle = pdf::PDFFormFieldDesign::BorderStyle(m_borderStyleCombo->currentData().toInt());
    if (m_fontSizeSpin->value() != m_loadedFontSize)
    {
        d.fontSize = m_fontSizeSpin->value();
    }
    d.alignment = m_alignmentCombo->currentData().toInt();

    switch (d.type)
    {
        case pdf::PDFFormFieldDesign::Type::Text:
            d.value = m_textValueEdit->text();
            d.multiline = m_multilineCheck->isChecked();
            d.password = m_passwordCheck->isChecked();
            d.doNotScroll = !m_scrollCheck->isChecked();
            d.doNotSpellCheck = !m_spellCheck->isChecked();
            d.maxLength = m_limitCheck->isChecked() ? m_maxLengthSpin->value() : 0;
            d.comb = m_combCheck->isEnabled() && m_combCheck->isChecked();
            d.format = pdf::PDFFormFieldDesign::Format(m_formatCombo->currentData().toInt());
            d.decimals = m_decimalsSpin->value();
            d.dateFormat = m_dateFormatCombo->currentText().trimmed();
            d.timeFormat = m_timeFormatCombo->currentText().trimmed();
            break;

        case pdf::PDFFormFieldDesign::Type::CheckBox:
        case pdf::PDFFormFieldDesign::Type::RadioButton:
            d.exportValue = m_exportValueEdit->text().trimmed();
            d.checkStyle = pdf::PDFFormFieldDesign::CheckStyle(m_checkStyleCombo->currentData().toInt());
            d.checked = m_checkedCheck->isChecked();
            break;

        case pdf::PDFFormFieldDesign::Type::ComboBox:
        case pdf::PDFFormFieldDesign::Type::ListBox:
        {
            d.options.clear();
            d.optionExportValues.clear();
            bool hasExportValues = false;
            for (int row = 0; row < m_itemsTable->rowCount(); ++row)
            {
                const QString text = m_itemsTable->item(row, 0) ? m_itemsTable->item(row, 0)->text() : QString();
                const QString exportValue = m_itemsTable->item(row, 1) ? m_itemsTable->item(row, 1)->text().trimmed() : QString();
                if (text.isEmpty())
                {
                    continue;
                }
                d.options << text;
                d.optionExportValues << exportValue;
                hasExportValues = hasExportValues || !exportValue.isEmpty();
            }
            if (!hasExportValues)
            {
                d.optionExportValues.clear();
            }
            d.value = m_defaultItemCombo->currentData().toString();
            d.editable = m_editableCheck->isChecked();
            d.sort = m_sortCheck->isChecked();
            d.multiSelect = m_multiSelectCheck->isChecked();
            d.commitOnSelectionChange = m_commitCheck->isChecked();
            break;
        }

        case pdf::PDFFormFieldDesign::Type::PushButton:
            d.caption = m_captionEdit->text();
            d.buttonAction = pdf::PDFFormFieldDesign::ButtonAction(m_buttonActionCombo->currentData().toInt());
            break;

        default:
            break;
    }

    return d;
}

bool FormFieldPropertiesDialog::isUseAsDefault() const
{
    return m_useAsDefaultCheck->isChecked();
}

QString FormFieldPropertiesDialog::validate() const
{
    const pdf::PDFFormFieldDesign d = getDesign();
    if (d.name.isEmpty())
    {
        return tr("Enter the name of the field.");
    }

    if (pdf::PDFFormDesigner::isNameUsedByOtherType(m_storage, d.name, d.type, m_widget))
    {
        return tr("Another field has the name '%1'. Each field needs a unique name.").arg(d.name);
    }

    if ((d.type == pdf::PDFFormFieldDesign::Type::CheckBox || d.type == pdf::PDFFormFieldDesign::Type::RadioButton) && d.exportValue.isEmpty())
    {
        return tr("Enter the export value of the button.");
    }

    if (d.type == pdf::PDFFormFieldDesign::Type::RadioButton && (d.exportValue != m_design.exportValue || d.name != m_design.name || !m_widget.isValid()))
    {
        const QString groupName = pdf::PDFFormDesigner::getSiblingFieldName(m_storage, m_widget, d.name);
        QStringList exportValues = pdf::PDFFormDesigner::getRadioGroupExportValues(m_storage, groupName);
        if (m_widget.isValid() && pdf::PDFFormDesigner::getFieldName(m_storage, m_widget) == groupName)
        {
            // The button itself is not a collision
            exportValues.removeOne(m_design.exportValue);
        }
        if (exportValues.contains(d.exportValue))
        {
            return tr("Another button of the group '%1' has the choice '%2'. Each button of a group needs its own choice.").arg(d.name, d.exportValue);
        }
    }

    return QString();
}

void FormFieldPropertiesDialog::accept()
{
    const QString error = validate();
    if (!error.isEmpty())
    {
        QMessageBox::warning(this, tr("Field Properties"), error);
        return;
    }

    QDialog::accept();
}

}   // namespace pdfplugin
