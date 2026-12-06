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

#include "pdfmarkupcaptiondialog.h"
#include "pdfmarkupcolumns.h"
#include "pdfwidgetutils.h"
#include "pdfutils.h"

#include <QMenu>
#include <QLabel>
#include <QComboBox>
#include <QLineEdit>
#include <QSettings>
#include <QHeaderView>
#include <QToolButton>
#include <QPushButton>
#include <QTableWidget>
#include <QFormLayout>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QDialogButtonBox>

namespace pdfviewer
{

PDFMarkupCaptionDialog::PDFMarkupCaptionDialog(const std::vector<pdf::PDFMarkupCaption::Context>& contexts, const QString& captionTemplate, QWidget* parent) :
    BaseClass(parent),
    m_contexts(contexts)
{
    setObjectName("PDFMarkupCaptionDialog");
    setWindowTitle(m_contexts.size() > 1 ? tr("Caption of %1 Markups").arg(m_contexts.size()) : tr("Caption"));

    QVBoxLayout* layout = new QVBoxLayout(this);

    QLabel* label = new QLabel(tr("The caption is the text shown by the markup. Fields in braces are filled from the markup, "
                                  "for example {name} {length} @ {circuit}. Own fields (name, circuit...) are filled in below."), this);
    label->setWordWrap(true);
    layout->addWidget(label);

    QFormLayout* formLayout = new QFormLayout();
    m_presetComboBox = new QComboBox(this);
    m_presetComboBox->setObjectName("presetComboBox");
    formLayout->addRow(tr("Preset:"), m_presetComboBox);

    QHBoxLayout* templateLayout = new QHBoxLayout();
    m_templateEdit = new QLineEdit(this);
    m_templateEdit->setObjectName("templateEdit");
    m_insertFieldButton = new QToolButton(this);
    m_insertFieldButton->setObjectName("insertFieldButton");
    m_insertFieldButton->setText(tr("Insert Field"));
    m_insertFieldButton->setPopupMode(QToolButton::InstantPopup);
    QMenu* fieldsMenu = new QMenu(m_insertFieldButton);
    QStringList fieldNames = QStringList() << QStringLiteral("name") << pdf::PDFMarkupCaption::getStandardFieldNames() << QStringLiteral("circuit");
    for (const QString& field : fieldNames)
    {
        QAction* action = fieldsMenu->addAction(QString("{%1} - %2").arg(field, pdf::PDFMarkupCaption::getFieldDescription(field)));
        connect(action, &QAction::triggered, this, [this, field]() { m_templateEdit->insert(QString("{%1}").arg(field)); m_templateEdit->setFocus(); });
    }

    // Custom columns of the markups list
    const QStringList columnNames = getColumnNames();
    if (!columnNames.isEmpty())
    {
        fieldsMenu->addSeparator();
        for (const QString& columnName : columnNames)
        {
            const QString field = columnName.simplified().toLower();
            QAction* action = fieldsMenu->addAction(tr("{%1} - column of the Markups List").arg(field));
            connect(action, &QAction::triggered, this, [this, field]() { m_templateEdit->insert(QString("{%1}").arg(field)); m_templateEdit->setFocus(); });
        }
    }
    m_insertFieldButton->setMenu(fieldsMenu);
    templateLayout->addWidget(m_templateEdit, 1);
    templateLayout->addWidget(m_insertFieldButton);
    formLayout->addRow(tr("Caption:"), templateLayout);
    layout->addLayout(formLayout);

    m_fieldsTable = new QTableWidget(0, 2, this);
    m_fieldsTable->setObjectName("fieldsTable");
    m_fieldsTable->setHorizontalHeaderLabels({ tr("Own Field"), tr("Value") });
    m_fieldsTable->verticalHeader()->hide();
    m_fieldsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_fieldsTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    layout->addWidget(m_fieldsTable, 1);

    QHBoxLayout* previewLayout = new QHBoxLayout();
    previewLayout->addWidget(new QLabel(tr("Preview:"), this));
    m_previewLabel = new QLabel(this);
    m_previewLabel->setObjectName("previewLabel");
    m_previewLabel->setTextFormat(Qt::PlainText);
    m_previewLabel->setFrameShape(QFrame::StyledPanel);
    m_previewLabel->setMinimumHeight(pdf::PDFWidgetUtils::scaleDPI_y(this, 24));
    previewLayout->addWidget(m_previewLabel, 1);
    layout->addLayout(previewLayout);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_savePresetButton = buttonBox->addButton(tr("Save as Preset"), QDialogButtonBox::ActionRole);
    m_savePresetButton->setObjectName("savePresetButton");
    m_removeButton = buttonBox->addButton(tr("Remove Caption"), QDialogButtonBox::DestructiveRole);
    m_removeButton->setObjectName("removeCaptionButton");
    m_removeButton->setToolTip(tr("The markups keep their current text, it is no longer updated from the fields."));
    layout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::accepted, this, &PDFMarkupCaptionDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &PDFMarkupCaptionDialog::reject);
    connect(m_removeButton, &QPushButton::clicked, this, [this]()
    {
        m_removeCaption = true;
        accept();
    });
    connect(m_savePresetButton, &QPushButton::clicked, this, [this]()
    {
        const QString captionTemplate = getTemplate();
        QStringList presets = getPresets();
        if (!captionTemplate.isEmpty() && !presets.contains(captionTemplate))
        {
            presets.prepend(captionTemplate);
            setPresets(presets);
            updatePresets();
        }
    });
    connect(m_presetComboBox, &QComboBox::activated, this, [this](int index)
    {
        const QString preset = m_presetComboBox->itemData(index).toString();
        if (!preset.isEmpty())
        {
            setTemplate(preset);
        }
    });
    connect(m_templateEdit, &QLineEdit::textChanged, this, [this]()
    {
        updateFields();
        updatePreview();
    });
    connect(m_fieldsTable, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item)
    {
        if (m_updateInProgress || item->column() != 1)
        {
            return;
        }

        const QString field = m_fieldsTable->item(item->row(), 0)->data(Qt::UserRole).toString();
        m_editedFields[field] = item->text();
        updatePreview();
    });

    updatePresets();
    setTemplate(captionTemplate);
    resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(560, 360)));
}

QStringList PDFMarkupCaptionDialog::getColumnNames() const
{
    QStringList names;
    for (const pdf::PDFMarkupCaption::Context& context : m_contexts)
    {
        if (context.item.columns)
        {
            for (const pdf::PDFMarkupColumn& column : *context.item.columns)
            {
                names << column.name;
            }
            break;
        }
    }
    return names;
}

PDFMarkupCaptionDialog::~PDFMarkupCaptionDialog()
{

}

QString PDFMarkupCaptionDialog::getTemplate() const
{
    return m_templateEdit->text().trimmed();
}

void PDFMarkupCaptionDialog::setTemplate(const QString& captionTemplate)
{
    m_templateEdit->setText(captionTemplate);
    updateFields();
    updatePreview();
}

pdf::PDFMarkupCaption::Fields PDFMarkupCaptionDialog::getEditedFields() const
{
    // Only the fields of the current template are changed
    pdf::PDFMarkupCaption::Fields fields;
    const QStringList ownFields = pdf::PDFMarkupCaption::getOwnFieldNames(getTemplate(), getColumnNames());
    for (const auto& [name, value] : m_editedFields)
    {
        if (ownFields.contains(name))
        {
            fields[name] = value;
        }
    }
    return fields;
}

void PDFMarkupCaptionDialog::setFieldValue(const QString& field, const QString& value)
{
    for (int row = 0; row < m_fieldsTable->rowCount(); ++row)
    {
        if (m_fieldsTable->item(row, 0)->data(Qt::UserRole).toString() == field.toLower())
        {
            m_fieldsTable->item(row, 1)->setText(value);
            return;
        }
    }
}

QString PDFMarkupCaptionDialog::getPreview() const
{
    return m_previewLabel->text();
}

QStringList PDFMarkupCaptionDialog::getPresets()
{
    QSettings settings;
    settings.beginGroup("MarkupCaptions");
    QStringList presets = settings.value("Presets").toStringList();
    settings.endGroup();
    presets.removeAll(QString());
    return presets.isEmpty() ? getDefaultPresets() : presets;
}

void PDFMarkupCaptionDialog::setPresets(const QStringList& presets)
{
    QSettings settings;
    settings.beginGroup("MarkupCaptions");
    settings.setValue("Presets", presets);
    settings.endGroup();
}

QStringList PDFMarkupCaptionDialog::getDefaultPresets()
{
    return { QStringLiteral("{measurement}"),
             QStringLiteral("{name} {length}"),
             QStringLiteral("{type}: {length}"),
             QStringLiteral("{name} {length} @ {circuit}"),
             QStringLiteral("{name}: A = {area:0}, P = {perimeter:0}"),
             QStringLiteral("{count} x {type}"),
             QStringLiteral("{type} - {sheet}"),
             QStringLiteral("{name} ({layer})") };
}

QString PDFMarkupCaptionDialog::getLastTemplate()
{
    QSettings settings;
    settings.beginGroup("MarkupCaptions");
    const QString captionTemplate = settings.value("LastTemplate", QStringLiteral("{name} {length}")).toString();
    settings.endGroup();
    return captionTemplate;
}

void PDFMarkupCaptionDialog::setLastTemplate(const QString& captionTemplate)
{
    QSettings settings;
    settings.beginGroup("MarkupCaptions");
    settings.setValue("LastTemplate", captionTemplate);
    settings.endGroup();
}

void PDFMarkupCaptionDialog::updateFields()
{
    const QStringList ownFields = pdf::PDFMarkupCaption::getOwnFieldNames(getTemplate(), getColumnNames());

    QStringList currentFields;
    for (int row = 0; row < m_fieldsTable->rowCount(); ++row)
    {
        currentFields << m_fieldsTable->item(row, 0)->data(Qt::UserRole).toString();
    }

    if (currentFields == ownFields)
    {
        return;
    }

    pdf::PDFTemporaryValueChange<bool> guard(&m_updateInProgress, true);
    m_fieldsTable->setRowCount(0);

    for (const QString& field : ownFields)
    {
        const int row = m_fieldsTable->rowCount();
        m_fieldsTable->insertRow(row);

        QTableWidgetItem* nameItem = new QTableWidgetItem(field);
        nameItem->setData(Qt::UserRole, field);
        nameItem->setFlags(Qt::ItemIsEnabled);
        m_fieldsTable->setItem(row, 0, nameItem);

        // Value of the markups, if they have the same value, otherwise the value
        // is left empty and the values of the markups are kept, unless it is edited
        QString value;
        bool isSame = true;
        for (size_t i = 0; i < m_contexts.size(); ++i)
        {
            auto it = m_contexts[i].fields.find(field);
            const QString contextValue = it != m_contexts[i].fields.cend() ? it->second : QString();
            if (i == 0)
            {
                value = contextValue;
            }
            else if (contextValue != value)
            {
                isSame = false;
            }
        }

        auto editedIt = m_editedFields.find(field);
        QTableWidgetItem* valueItem = new QTableWidgetItem(editedIt != m_editedFields.cend() ? editedIt->second : (isSame ? value : QString()));
        if (!isSame && editedIt == m_editedFields.cend())
        {
            valueItem->setToolTip(tr("The markups have different values, they are kept unless you type a value."));
        }
        m_fieldsTable->setItem(row, 1, valueItem);
    }
}

pdf::PDFMarkupCaption::Context PDFMarkupCaptionDialog::getPreviewContext() const
{
    pdf::PDFMarkupCaption::Context context = m_contexts.empty() ? pdf::PDFMarkupCaption::Context() : m_contexts.front();
    for (const auto& [name, value] : getEditedFields())
    {
        context.fields[name] = value;
    }
    return context;
}

void PDFMarkupCaptionDialog::updatePreview()
{
    m_previewLabel->setText(pdf::PDFMarkupCaption::evaluate(getTemplate(), getPreviewContext()));
}

void PDFMarkupCaptionDialog::updatePresets()
{
    m_presetComboBox->clear();
    m_presetComboBox->addItem(tr("(choose a preset)"), QString());

    const pdf::PDFMarkupCaption::Context context = getPreviewContext();
    for (const QString& preset : getPresets())
    {
        const QString example = pdf::PDFMarkupCaption::evaluate(preset, context);
        m_presetComboBox->addItem(example.isEmpty() ? preset : QString("%1   →   %2").arg(preset, example), preset);
    }
}

}   // namespace pdfviewer
