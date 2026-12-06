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

#ifndef PDFFLATTENDIALOG_H
#define PDFFLATTENDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfannotationflattener.h"

#include <QDialog>

#include <vector>

class QCheckBox;
class QDialogButtonBox;

namespace pdfviewer
{

/// Dialog of the command Save Flattened Copy: the user chooses, which markups
/// (comments, drawings, stamps, clouds, measurements, fixture count markers) and
/// whether the form fields are burned into the pages of the copy. Kinds without
/// any markup in the document are disabled. The choice is remembered.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFFlattenDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    /// Creates the dialog for a document with the counts of its markups
    /// (PDFAnnotationFlattener::countMarkups) and \p formWidgetCount widgets
    /// of the form fields (0, if it has no form).
    explicit PDFFlattenDialog(const pdf::PDFAnnotationFlattener::KindCounts& counts, int formWidgetCount, QWidget* parent);
    virtual ~PDFFlattenDialog() override;

    /// Kinds of the markups to be flattened (only the enabled kinds)
    pdf::PDFAnnotationFlattener::Kinds getKinds() const;

    /// Sets the checked kinds (kinds without markups stay unchecked)
    void setKinds(pdf::PDFAnnotationFlattener::Kinds kinds);

    /// Returns true, if the form fields are flattened
    bool isFlattenFormsChecked() const;

    virtual void accept() override;

private:
    void updateUi();
    void loadSettings();
    void saveSettings() const;

    std::vector<std::pair<QCheckBox*, pdf::PDFAnnotationFlattener::Kind>> m_kindCheckBoxes;
    QCheckBox* m_formsCheckBox = nullptr;
    QDialogButtonBox* m_buttonBox = nullptr;
};

}   // namespace pdfviewer

#endif // PDFFLATTENDIALOG_H
