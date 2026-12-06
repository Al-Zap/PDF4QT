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

#ifndef PDFMARKUPCAPTIONDIALOG_H
#define PDFMARKUPCAPTIONDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfmarkupcaption.h"

#include <QDialog>

class QLabel;
class QComboBox;
class QLineEdit;
class QToolButton;
class QPushButton;
class QTableWidget;

namespace pdfviewer
{

/// Dialog of the custom caption of the markups: template of the caption with
/// the fields ({name} {length} @ {circuit}), presets of the templates, values of
/// the own fields of the markups and a preview of the caption. The dialog does
/// not change the document, the caller applies the template and the fields.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFMarkupCaptionDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    /// \param contexts Contexts of the markups, whose caption is edited
    /// \param captionTemplate Initial template
    /// \param parent Parent widget
    explicit PDFMarkupCaptionDialog(const std::vector<pdf::PDFMarkupCaption::Context>& contexts, const QString& captionTemplate, QWidget* parent);
    virtual ~PDFMarkupCaptionDialog() override;

    /// Returns the template of the caption
    QString getTemplate() const;

    /// Sets the template of the caption
    void setTemplate(const QString& captionTemplate);

    /// Returns values of the own fields edited by the user (other fields of the
    /// markups are kept). An empty value removes the field.
    pdf::PDFMarkupCaption::Fields getEditedFields() const;

    /// Sets the value of the own field (the field must be in the template)
    void setFieldValue(const QString& field, const QString& value);

    /// Returns true, if the user chose to remove the caption
    bool isRemoveCaption() const { return m_removeCaption; }

    /// Returns the caption of the first markup with the current template and fields
    QString getPreview() const;

    /// Returns the presets of the templates (saved ones, or the default ones)
    static QStringList getPresets();

    /// Saves the presets of the templates
    static void setPresets(const QStringList& presets);

    /// Returns the default presets
    static QStringList getDefaultPresets();

    /// Returns the last used template
    static QString getLastTemplate();

    /// Saves the last used template
    static void setLastTemplate(const QString& captionTemplate);

    QLineEdit* getTemplateEdit() const { return m_templateEdit; }
    QComboBox* getPresetComboBox() const { return m_presetComboBox; }
    QTableWidget* getFieldsTable() const { return m_fieldsTable; }
    QLabel* getPreviewLabel() const { return m_previewLabel; }
    QPushButton* getRemoveButton() const { return m_removeButton; }
    QPushButton* getSavePresetButton() const { return m_savePresetButton; }

private:
    void updateFields();
    void updatePreview();
    void updatePresets();
    pdf::PDFMarkupCaption::Context getPreviewContext() const;
    QStringList getColumnNames() const;

    std::vector<pdf::PDFMarkupCaption::Context> m_contexts;
    QComboBox* m_presetComboBox = nullptr;
    QLineEdit* m_templateEdit = nullptr;
    QToolButton* m_insertFieldButton = nullptr;
    QTableWidget* m_fieldsTable = nullptr;
    QLabel* m_previewLabel = nullptr;
    QPushButton* m_removeButton = nullptr;
    QPushButton* m_savePresetButton = nullptr;
    pdf::PDFMarkupCaption::Fields m_editedFields;
    bool m_removeCaption = false;
    bool m_updateInProgress = false;
};

}   // namespace pdfviewer

#endif // PDFMARKUPCAPTIONDIALOG_H
