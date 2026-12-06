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

#include "pdfsequencedialog.h"
#include "pdfwidgetutils.h"

#include <QLabel>
#include <QPainter>
#include <QSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QBoxLayout>
#include <QFormLayout>
#include <QPushButton>
#include <QColorDialog>
#include <QDoubleSpinBox>
#include <QDialogButtonBox>

namespace pdfviewer
{

PDFSequenceDialog::PDFSequenceDialog(const pdf::PDFSequence& sequence, QWidget* parent) :
    QDialog(parent),
    m_sequence(sequence),
    m_color(sequence.color)
{
    setWindowTitle(tr("Numbered Tag"));

    m_nameEdit = new QLineEdit(sequence.name, this);
    m_nameEdit->setObjectName("nameEdit");
    m_nameEdit->setPlaceholderText(tr("Pole Tag"));

    m_prefixEdit = new QLineEdit(sequence.prefix, this);
    m_prefixEdit->setObjectName("prefixEdit");
    m_prefixEdit->setToolTip(tr("Text before the number, for example P for the poles (P1, P2, P3)"));

    m_suffixEdit = new QLineEdit(sequence.suffix, this);
    m_suffixEdit->setObjectName("suffixEdit");
    m_suffixEdit->setToolTip(tr("Text after the number"));

    m_formatComboBox = new QComboBox(this);
    m_formatComboBox->setObjectName("formatComboBox");
    m_formatComboBox->addItem(tr("1, 2, 3"), int(pdf::PDFSequence::NumberFormat::Decimal));
    m_formatComboBox->addItem(tr("A, B, C"), int(pdf::PDFSequence::NumberFormat::UpperLetters));
    m_formatComboBox->addItem(tr("a, b, c"), int(pdf::PDFSequence::NumberFormat::LowerLetters));
    m_formatComboBox->setCurrentIndex(m_formatComboBox->findData(int(sequence.format)));

    m_startSpinBox = new QSpinBox(this);
    m_startSpinBox->setObjectName("startSpinBox");
    m_startSpinBox->setRange(0, 999999);
    m_startSpinBox->setValue(int(qBound(pdf::PDFInteger(0), sequence.start, pdf::PDFInteger(999999))));
    m_startSpinBox->setToolTip(tr("Number of the first tag. When the document already has tags of this kind, the next tag gets the highest number plus the step."));

    m_stepSpinBox = new QSpinBox(this);
    m_stepSpinBox->setObjectName("stepSpinBox");
    m_stepSpinBox->setRange(1, 1000);
    m_stepSpinBox->setValue(int(qBound(pdf::PDFInteger(1), sequence.step, pdf::PDFInteger(1000))));

    m_digitsSpinBox = new QSpinBox(this);
    m_digitsSpinBox->setObjectName("digitsSpinBox");
    m_digitsSpinBox->setRange(1, 9);
    m_digitsSpinBox->setValue(sequence.digits);
    m_digitsSpinBox->setToolTip(tr("Minimal count of digits, 2 gives P01, P02, ..."));

    m_scopeComboBox = new QComboBox(this);
    m_scopeComboBox->setObjectName("scopeComboBox");
    m_scopeComboBox->addItem(tr("Continue over the whole document"), int(pdf::PDFSequence::Scope::Document));
    m_scopeComboBox->addItem(tr("Start again on each sheet"), int(pdf::PDFSequence::Scope::Page));
    m_scopeComboBox->setCurrentIndex(m_scopeComboBox->findData(int(sequence.scope)));

    m_shapeComboBox = new QComboBox(this);
    m_shapeComboBox->setObjectName("shapeComboBox");
    m_shapeComboBox->addItem(tr("Circle"), int(pdf::PDFSequence::Shape::Circle));
    m_shapeComboBox->addItem(tr("Box"), int(pdf::PDFSequence::Shape::Box));
    m_shapeComboBox->addItem(tr("Rounded box"), int(pdf::PDFSequence::Shape::RoundedBox));
    m_shapeComboBox->addItem(tr("Hexagon"), int(pdf::PDFSequence::Shape::Hexagon));
    m_shapeComboBox->addItem(tr("Diamond"), int(pdf::PDFSequence::Shape::Diamond));
    m_shapeComboBox->addItem(tr("Text only"), int(pdf::PDFSequence::Shape::None));
    m_shapeComboBox->setCurrentIndex(m_shapeComboBox->findData(int(sequence.shape)));

    m_fontSizeSpinBox = new QDoubleSpinBox(this);
    m_fontSizeSpinBox->setObjectName("fontSizeSpinBox");
    m_fontSizeSpinBox->setRange(4.0, 72.0);
    m_fontSizeSpinBox->setDecimals(1);
    m_fontSizeSpinBox->setSuffix(tr(" pt"));
    m_fontSizeSpinBox->setValue(sequence.fontSize);

    m_colorButton = new QPushButton(this);
    m_colorButton->setObjectName("colorButton");

    m_filledCheckBox = new QCheckBox(tr("White background (hides the lines below the tag)"), this);
    m_filledCheckBox->setObjectName("filledCheckBox");
    m_filledCheckBox->setChecked(sequence.filled);

    m_previewLabel = new QLabel(this);
    m_previewLabel->setObjectName("previewLabel");
    m_previewLabel->setAlignment(Qt::AlignCenter);
    m_previewLabel->setMinimumHeight(pdf::PDFWidgetUtils::scaleDPI_y(this, 72));
    m_previewLabel->setAutoFillBackground(true);
    QPalette previewPalette = m_previewLabel->palette();
    previewPalette.setColor(QPalette::Window, QColor(236, 236, 236));
    m_previewLabel->setPalette(previewPalette);

    QFormLayout* formLayout = new QFormLayout();
    formLayout->addRow(tr("Name"), m_nameEdit);
    formLayout->addRow(tr("Prefix"), m_prefixEdit);
    formLayout->addRow(tr("Numbers"), m_formatComboBox);
    formLayout->addRow(tr("Start at"), m_startSpinBox);
    formLayout->addRow(tr("Step"), m_stepSpinBox);
    formLayout->addRow(tr("Digits"), m_digitsSpinBox);
    formLayout->addRow(tr("Suffix"), m_suffixEdit);
    formLayout->addRow(tr("Numbering"), m_scopeComboBox);
    formLayout->addRow(tr("Shape"), m_shapeComboBox);
    formLayout->addRow(tr("Text size"), m_fontSizeSpinBox);
    formLayout->addRow(tr("Color"), m_colorButton);
    formLayout->addRow(QString(), m_filledCheckBox);

    m_buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addLayout(formLayout);
    layout->addWidget(m_previewLabel);
    layout->addWidget(m_buttonBox);

    connect(m_buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_colorButton, &QPushButton::clicked, this, [this]()
    {
        const QColor color = QColorDialog::getColor(m_color, this, tr("Tag Color"));
        if (color.isValid())
        {
            setColor(color);
        }
    });

    for (QLineEdit* edit : { m_nameEdit, m_prefixEdit, m_suffixEdit })
    {
        connect(edit, &QLineEdit::textChanged, this, &PDFSequenceDialog::updatePreview);
    }
    for (QComboBox* comboBox : { m_formatComboBox, m_scopeComboBox, m_shapeComboBox })
    {
        connect(comboBox, &QComboBox::currentIndexChanged, this, &PDFSequenceDialog::updatePreview);
    }
    for (QSpinBox* spinBox : { m_startSpinBox, m_stepSpinBox, m_digitsSpinBox })
    {
        connect(spinBox, &QSpinBox::valueChanged, this, &PDFSequenceDialog::updatePreview);
    }
    connect(m_fontSizeSpinBox, &QDoubleSpinBox::valueChanged, this, &PDFSequenceDialog::updatePreview);
    connect(m_filledCheckBox, &QCheckBox::toggled, this, &PDFSequenceDialog::updatePreview);

    setColor(m_color);
    setMinimumWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, 420));
}

PDFSequenceDialog::~PDFSequenceDialog() = default;

pdf::PDFSequence PDFSequenceDialog::getSequence() const
{
    pdf::PDFSequence sequence = m_sequence;
    sequence.name = m_nameEdit->text().trimmed();
    sequence.prefix = m_prefixEdit->text();
    sequence.suffix = m_suffixEdit->text();
    sequence.format = pdf::PDFSequence::NumberFormat(m_formatComboBox->currentData().toInt());
    sequence.start = m_startSpinBox->value();
    sequence.step = m_stepSpinBox->value();
    sequence.digits = m_digitsSpinBox->value();
    sequence.scope = pdf::PDFSequence::Scope(m_scopeComboBox->currentData().toInt());
    sequence.shape = pdf::PDFSequence::Shape(m_shapeComboBox->currentData().toInt());
    sequence.fontSize = m_fontSizeSpinBox->value();
    sequence.color = m_color;
    sequence.filled = m_filledCheckBox->isChecked();
    return sequence;
}

void PDFSequenceDialog::setColor(const QColor& color)
{
    m_color = color;

    QPixmap colorPixmap(m_colorButton->iconSize());
    colorPixmap.fill(color);
    m_colorButton->setIcon(QIcon(colorPixmap));
    m_colorButton->setText(color.name().toUpper());
    updatePreview();
}

void PDFSequenceDialog::updatePreview()
{
    const pdf::PDFSequence sequence = getSequence();
    m_buttonBox->button(QDialogButtonBox::Ok)->setEnabled(!sequence.name.isEmpty());
    m_digitsSpinBox->setEnabled(sequence.format == pdf::PDFSequence::NumberFormat::Decimal);

    // First three tags side by side, at twice the size on the page, large tags
    // are made smaller to fit the preview
    const qreal devicePixelRatio = devicePixelRatioF();
    const QSizeF lastSize = pdf::PDFSequenceLibrary::getSize(sequence, pdf::PDFSequenceLibrary::getLabel(sequence, sequence.start + 2 * qMax<pdf::PDFInteger>(1, sequence.step)));
    const pdf::PDFReal availableWidth = qMax(m_previewLabel->width(), pdf::PDFWidgetUtils::scaleDPI_x(this, 380)) - 3 * 12;
    const pdf::PDFReal availableHeight = m_previewLabel->minimumHeight() - 8;
    const pdf::PDFReal fitScale = qMin(availableWidth / qMax(3.0 * lastSize.width(), 1.0), availableHeight / qMax(lastSize.height(), 1.0));
    const pdf::PDFReal scale = qMin(2.0, fitScale) * devicePixelRatio;
    std::vector<QImage> images;
    int width = 0;
    int height = 0;
    const int spacing = qRound(12 * devicePixelRatio);
    for (int i = 0; i < 3; ++i)
    {
        images.push_back(pdf::PDFSequenceLibrary::renderPreview(sequence, pdf::PDFSequenceLibrary::getLabel(sequence, sequence.start + i * qMax<pdf::PDFInteger>(1, sequence.step)), scale));
        width += images.back().width() + (i > 0 ? spacing : 0);
        height = qMax(height, images.back().height());
    }

    QPixmap pixmap(qMax(width, 1), qMax(height, 1));
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    int x = 0;
    for (const QImage& image : images)
    {
        painter.drawImage(x, (height - image.height()) / 2, image);
        x += image.width() + spacing;
    }
    painter.end();
    pixmap.setDevicePixelRatio(devicePixelRatio);
    m_previewLabel->setPixmap(pixmap);
}

}   // namespace pdfviewer
