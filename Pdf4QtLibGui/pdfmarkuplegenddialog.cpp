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


#include "pdfmarkuplegenddialog.h"
#include "pdfwidgetutils.h"

#include <QLabel>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QGroupBox>
#include <QSettings>
#include <QFormLayout>
#include <QListWidget>
#include <QVBoxLayout>
#include <QJsonDocument>
#include <QDialogButtonBox>
#include <QPushButton>

namespace pdfviewer
{

PDFMarkupLegendDialog::PDFMarkupLegendDialog(const pdf::PDFMarkupColumns& columns, const pdf::PDFMarkupLegendSettings& settings, bool isNewLegend, QWidget* parent) :
    BaseClass(parent),
    m_columns(columns)
{
    setWindowTitle(isNewLegend ? tr("Markup Legend") : tr("Legend Settings"));
    setObjectName("markupLegendDialog");

    QVBoxLayout* layout = new QVBoxLayout(this);

    QLabel* descriptionLabel = new QLabel(tr("A table of the markups by their subject with a symbol, the count, the length and the area. "
                                             "It is rewritten after each change of the markups."), this);
    descriptionLabel->setWordWrap(true);
    layout->addWidget(descriptionLabel);

    QFormLayout* formLayout = new QFormLayout();
    m_scopeComboBox = new QComboBox(this);
    m_scopeComboBox->setObjectName("scopeComboBox");
    m_scopeComboBox->addItem(tr("Markups of this sheet"), int(pdf::PDFMarkupLegendScope::Sheet));
    m_scopeComboBox->addItem(tr("Markups of all sheets"), int(pdf::PDFMarkupLegendScope::Document));
    formLayout->addRow(tr("Lists:"), m_scopeComboBox);

    m_titleEdit = new QLineEdit(this);
    m_titleEdit->setObjectName("titleEdit");
    m_titleEdit->setPlaceholderText(tr("Automatic (MARKUP LEGEND - sheet name)"));
    formLayout->addRow(tr("Title:"), m_titleEdit);
    layout->addLayout(formLayout);

    m_takeoffOnlyCheckBox = new QCheckBox(tr("Only counts, lengths and areas (leave out comments, clouds and drawings)"), this);
    m_takeoffOnlyCheckBox->setObjectName("takeoffOnlyCheckBox");
    layout->addWidget(m_takeoffOnlyCheckBox);

    QGroupBox* columnsGroupBox = new QGroupBox(tr("Columns"), this);
    QVBoxLayout* columnsLayout = new QVBoxLayout(columnsGroupBox);
    m_kindCheckBox = new QCheckBox(tr("Kind"), columnsGroupBox);
    m_kindCheckBox->setObjectName("kindCheckBox");
    m_countCheckBox = new QCheckBox(tr("Count"), columnsGroupBox);
    m_countCheckBox->setObjectName("countCheckBox");
    m_lengthCheckBox = new QCheckBox(tr("Length (when a row has a length)"), columnsGroupBox);
    m_lengthCheckBox->setObjectName("lengthCheckBox");
    m_areaCheckBox = new QCheckBox(tr("Area (when a row has an area)"), columnsGroupBox);
    m_areaCheckBox->setObjectName("areaCheckBox");
    columnsLayout->addWidget(m_kindCheckBox);
    columnsLayout->addWidget(m_countCheckBox);
    columnsLayout->addWidget(m_lengthCheckBox);
    columnsLayout->addWidget(m_areaCheckBox);

    m_columnsListWidget = new QListWidget(columnsGroupBox);
    m_columnsListWidget->setObjectName("columnsListWidget");
    for (const pdf::PDFMarkupColumn& column : m_columns)
    {
        QListWidgetItem* item = new QListWidgetItem(column.unit.isEmpty() ? column.name : QString("%1 (%2)").arg(column.name, column.unit), m_columnsListWidget);
        item->setData(Qt::UserRole, column.id);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Unchecked);
    }
    if (m_columns.empty())
    {
        QLabel* noColumnsLabel = new QLabel(tr("Custom columns of the markups list are listed here, when the document has them."), columnsGroupBox);
        noColumnsLabel->setWordWrap(true);
        columnsLayout->addWidget(noColumnsLabel);
        m_columnsListWidget->hide();
    }
    else
    {
        columnsLayout->addWidget(new QLabel(tr("Custom columns (totals of the rows):"), columnsGroupBox));
        m_columnsListWidget->setMaximumHeight(pdf::PDFWidgetUtils::scaleDPI_y(this, 120));
    }
    columnsLayout->addWidget(m_columnsListWidget);
    layout->addWidget(columnsGroupBox);

    m_totalCheckBox = new QCheckBox(tr("Total row"), this);
    m_totalCheckBox->setObjectName("totalCheckBox");
    layout->addWidget(m_totalCheckBox);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttonBox->button(QDialogButtonBox::Ok)->setText(isNewLegend ? tr("Place") : tr("Apply"));
    connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttonBox);

    setSettings(settings);
    setMinimumWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, 420));
    pdf::PDFWidgetUtils::style(this);
}

PDFMarkupLegendDialog::~PDFMarkupLegendDialog()
{

}

pdf::PDFMarkupLegendSettings PDFMarkupLegendDialog::getSettings() const
{
    pdf::PDFMarkupLegendSettings settings;
    settings.scope = pdf::PDFMarkupLegendScope(m_scopeComboBox->currentData().toInt());
    settings.takeoffOnly = m_takeoffOnlyCheckBox->isChecked();
    settings.showKind = m_kindCheckBox->isChecked();
    settings.showCount = m_countCheckBox->isChecked();
    settings.showLength = m_lengthCheckBox->isChecked();
    settings.showArea = m_areaCheckBox->isChecked();
    settings.showTotal = m_totalCheckBox->isChecked();
    settings.title = m_titleEdit->text().trimmed();

    for (int i = 0; i < m_columnsListWidget->count(); ++i)
    {
        const QListWidgetItem* item = m_columnsListWidget->item(i);
        if (item->checkState() == Qt::Checked)
        {
            settings.columnIds << item->data(Qt::UserRole).toString();
        }
    }

    return settings;
}

void PDFMarkupLegendDialog::setSettings(const pdf::PDFMarkupLegendSettings& settings)
{
    m_scopeComboBox->setCurrentIndex(qMax(m_scopeComboBox->findData(int(settings.scope)), 0));
    m_takeoffOnlyCheckBox->setChecked(settings.takeoffOnly);
    m_kindCheckBox->setChecked(settings.showKind);
    m_countCheckBox->setChecked(settings.showCount);
    m_lengthCheckBox->setChecked(settings.showLength);
    m_areaCheckBox->setChecked(settings.showArea);
    m_totalCheckBox->setChecked(settings.showTotal);
    m_titleEdit->setText(settings.title);

    for (int i = 0; i < m_columnsListWidget->count(); ++i)
    {
        QListWidgetItem* item = m_columnsListWidget->item(i);
        item->setCheckState(settings.columnIds.contains(item->data(Qt::UserRole).toString()) ? Qt::Checked : Qt::Unchecked);
    }
}

pdf::PDFMarkupLegendSettings PDFMarkupLegendDialog::loadSettings()
{
    QSettings settings;
    settings.beginGroup("MarkupLegend");
    const QJsonDocument document = QJsonDocument::fromJson(settings.value("settings").toByteArray());
    settings.endGroup();

    pdf::PDFMarkupLegendSettings result = pdf::PDFMarkupLegendSettings::fromJson(document.object());
    result.title.clear();   // The title belongs to a single legend
    return result;
}

void PDFMarkupLegendDialog::saveSettings(const pdf::PDFMarkupLegendSettings& settings)
{
    QSettings storedSettings;
    storedSettings.beginGroup("MarkupLegend");
    storedSettings.setValue("settings", QJsonDocument(settings.toJson()).toJson(QJsonDocument::Compact));
    storedSettings.endGroup();
}

}   // namespace pdfviewer
