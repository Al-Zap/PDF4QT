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

#ifndef PDFSEQUENCEDIALOG_H
#define PDFSEQUENCEDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfsequence.h"

#include <QDialog>

class QLabel;
class QSpinBox;
class QCheckBox;
class QComboBox;
class QLineEdit;
class QPushButton;
class QDoubleSpinBox;
class QDialogButtonBox;

namespace pdfviewer
{

/// Editor of a numbered tag (sequence): name, prefix, numbers, suffix and the style
class PDF4QTLIBGUILIBSHARED_EXPORT PDFSequenceDialog : public QDialog
{
    Q_OBJECT

public:
    explicit PDFSequenceDialog(const pdf::PDFSequence& sequence, QWidget* parent);
    virtual ~PDFSequenceDialog() override;

    /// Returns the edited sequence
    pdf::PDFSequence getSequence() const;

    QLabel* getPreviewLabel() const { return m_previewLabel; }

private:
    void updatePreview();
    void setColor(const QColor& color);

    pdf::PDFSequence m_sequence;
    QColor m_color;

    QLineEdit* m_nameEdit = nullptr;
    QLineEdit* m_prefixEdit = nullptr;
    QLineEdit* m_suffixEdit = nullptr;
    QComboBox* m_formatComboBox = nullptr;
    QSpinBox* m_startSpinBox = nullptr;
    QSpinBox* m_stepSpinBox = nullptr;
    QSpinBox* m_digitsSpinBox = nullptr;
    QComboBox* m_scopeComboBox = nullptr;
    QComboBox* m_shapeComboBox = nullptr;
    QDoubleSpinBox* m_fontSizeSpinBox = nullptr;
    QPushButton* m_colorButton = nullptr;
    QCheckBox* m_filledCheckBox = nullptr;
    QLabel* m_previewLabel = nullptr;
    QDialogButtonBox* m_buttonBox = nullptr;
};

}   // namespace pdfviewer

#endif // PDFSEQUENCEDIALOG_H
