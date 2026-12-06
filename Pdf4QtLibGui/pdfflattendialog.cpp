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

#include "pdfflattendialog.h"
#include "pdfwidgetutils.h"

#include <QLabel>
#include <QCheckBox>
#include <QGroupBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QDialogButtonBox>
#include <QSettings>

#include "pdfdbgheap.h"

namespace pdfviewer
{

PDFFlattenDialog::PDFFlattenDialog(const pdf::PDFAnnotationFlattener::KindCounts& counts, int formWidgetCount, QWidget* parent) :
    BaseClass(parent, Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint)
{
    setWindowTitle(tr("Save Flattened Copy"));
    setObjectName("PDFFlattenDialog");

    QVBoxLayout* layout = new QVBoxLayout(this);

    QLabel* introLabel = new QLabel(tr("The checked items are burned into the pages of the copy, so they can't be moved, changed or deleted. "
                                       "The opened document is not changed."), this);
    introLabel->setObjectName("introLabel");
    introLabel->setWordWrap(true);
    layout->addWidget(introLabel);

    QGroupBox* markupsGroupBox = new QGroupBox(tr("Markups"), this);
    QVBoxLayout* markupsLayout = new QVBoxLayout(markupsGroupBox);
    for (pdf::PDFAnnotationFlattener::Kind kind : pdf::PDFAnnotationFlattener::getKinds())
    {
        const int count = counts[pdf::PDFAnnotationFlattener::getKindIndex(kind)];
        QCheckBox* checkBox = new QCheckBox(tr("%1 (%2)").arg(pdf::PDFAnnotationFlattener::getKindName(kind)).arg(count), markupsGroupBox);
        checkBox->setToolTip(pdf::PDFAnnotationFlattener::getKindDescription(kind));
        checkBox->setObjectName(QStringLiteral("flattenCheckBox_") + pdf::PDFAnnotationFlattener::getKindId(kind));
        checkBox->setEnabled(count > 0);
        connect(checkBox, &QCheckBox::toggled, this, &PDFFlattenDialog::updateUi);
        markupsLayout->addWidget(checkBox);
        m_kindCheckBoxes.emplace_back(checkBox, kind);
    }

    QHBoxLayout* selectLayout = new QHBoxLayout();
    QPushButton* selectAllButton = new QPushButton(tr("Select All"), markupsGroupBox);
    selectAllButton->setObjectName("selectAllButton");
    QPushButton* selectNoneButton = new QPushButton(tr("Select None"), markupsGroupBox);
    selectNoneButton->setObjectName("selectNoneButton");
    connect(selectAllButton, &QPushButton::clicked, this, [this]() { setKinds(pdf::PDFAnnotationFlattener::AllKinds); });
    connect(selectNoneButton, &QPushButton::clicked, this, [this]() { setKinds(pdf::PDFAnnotationFlattener::None); });
    selectLayout->addWidget(selectAllButton);
    selectLayout->addWidget(selectNoneButton);
    selectLayout->addStretch(1);
    markupsLayout->addLayout(selectLayout);
    layout->addWidget(markupsGroupBox);

    QGroupBox* formsGroupBox = new QGroupBox(tr("Forms"), this);
    QVBoxLayout* formsLayout = new QVBoxLayout(formsGroupBox);
    m_formsCheckBox = new QCheckBox(tr("Form fields (%1)").arg(formWidgetCount), formsGroupBox);
    m_formsCheckBox->setObjectName("flattenFormsCheckBox");
    m_formsCheckBox->setEnabled(formWidgetCount > 0);
    connect(m_formsCheckBox, &QCheckBox::toggled, this, &PDFFlattenDialog::updateUi);
    formsLayout->addWidget(m_formsCheckBox);
    layout->addWidget(formsGroupBox);

    QLabel* keptLabel = new QLabel(tr("Links are always kept. Texts of the notes and the replies are removed together with the flattened markups."), this);
    keptLabel->setObjectName("keptLabel");
    keptLabel->setWordWrap(true);
    layout->addWidget(keptLabel);

    m_buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_buttonBox->setObjectName("buttonBox");
    m_buttonBox->button(QDialogButtonBox::Ok)->setText(tr("Save..."));
    connect(m_buttonBox, &QDialogButtonBox::accepted, this, &PDFFlattenDialog::accept);
    connect(m_buttonBox, &QDialogButtonBox::rejected, this, &PDFFlattenDialog::reject);
    layout->addStretch(1);
    layout->addWidget(m_buttonBox);

    loadSettings();
    updateUi();

    setMinimumWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, 460));
    pdf::PDFWidgetUtils::style(this);
}

PDFFlattenDialog::~PDFFlattenDialog()
{

}

pdf::PDFAnnotationFlattener::Kinds PDFFlattenDialog::getKinds() const
{
    pdf::PDFAnnotationFlattener::Kinds kinds = pdf::PDFAnnotationFlattener::None;
    for (const auto& item : m_kindCheckBoxes)
    {
        if (item.first->isEnabled() && item.first->isChecked())
        {
            kinds |= item.second;
        }
    }
    return kinds;
}

void PDFFlattenDialog::setKinds(pdf::PDFAnnotationFlattener::Kinds kinds)
{
    for (const auto& item : m_kindCheckBoxes)
    {
        item.first->setChecked(item.first->isEnabled() && kinds.testFlag(item.second));
    }
}

bool PDFFlattenDialog::isFlattenFormsChecked() const
{
    return m_formsCheckBox->isEnabled() && m_formsCheckBox->isChecked();
}

void PDFFlattenDialog::accept()
{
    if (getKinds() == pdf::PDFAnnotationFlattener::None && !isFlattenFormsChecked())
    {
        return;
    }

    saveSettings();
    BaseClass::accept();
}

void PDFFlattenDialog::updateUi()
{
    m_buttonBox->button(QDialogButtonBox::Ok)->setEnabled(getKinds() != pdf::PDFAnnotationFlattener::None || isFlattenFormsChecked());
}

void PDFFlattenDialog::loadSettings()
{
    QSettings settings;
    settings.beginGroup("FlattenDialog");
    const QStringList ids = settings.value("markups", pdf::PDFAnnotationFlattener::toIds(pdf::PDFAnnotationFlattener::AllKinds)).toStringList();
    setKinds(pdf::PDFAnnotationFlattener::fromIds(ids));
    m_formsCheckBox->setChecked(m_formsCheckBox->isEnabled() && settings.value("forms", true).toBool());
    settings.endGroup();
}

void PDFFlattenDialog::saveSettings() const
{
    // Only the enabled check boxes are the choice of the user, the disabled
    // ones keep the earlier choice
    pdf::PDFAnnotationFlattener::Kinds kinds = pdf::PDFAnnotationFlattener::None;
    QSettings settings;
    settings.beginGroup("FlattenDialog");
    const pdf::PDFAnnotationFlattener::Kinds previousKinds = pdf::PDFAnnotationFlattener::fromIds(settings.value("markups", pdf::PDFAnnotationFlattener::toIds(pdf::PDFAnnotationFlattener::AllKinds)).toStringList());
    for (const auto& item : m_kindCheckBoxes)
    {
        const bool isChecked = item.first->isEnabled() ? item.first->isChecked() : previousKinds.testFlag(item.second);
        if (isChecked)
        {
            kinds |= item.second;
        }
    }
    settings.setValue("markups", pdf::PDFAnnotationFlattener::toIds(kinds));
    if (m_formsCheckBox->isEnabled())
    {
        settings.setValue("forms", m_formsCheckBox->isChecked());
    }
    settings.endGroup();
}

}   // namespace pdfviewer
