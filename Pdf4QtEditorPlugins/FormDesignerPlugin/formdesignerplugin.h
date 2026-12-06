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

#ifndef FORMDESIGNERPLUGIN_H
#define FORMDESIGNERPLUGIN_H

#include "pdfplugin.h"
#include "pdfformdesigner.h"

#include <QObject>

namespace pdfplugin
{
class FormDesignerController;
class FormDesignerTool;

/// Creates and edits form fields: text fields, check boxes, radio buttons,
/// dropdowns, list boxes, signature fields and buttons are drawn on the page,
/// selected, moved, resized, aligned, copied and removed, their properties are
/// edited in a dialog. Fields of a flat form can be detected automatically.
class FormDesignerPlugin : public pdf::PDFPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "PDF4QT.FormDesignerPlugin" FILE "FormDesignerPlugin.json")

private:
    using BaseClass = pdf::PDFPlugin;

public:
    Q_INVOKABLE FormDesignerPlugin();

    virtual void setWidget(pdf::PDFWidget* widget) override;
    virtual void setDocument(const pdf::PDFModifiedDocument& document) override;
    virtual std::vector<QAction*> getActions() const override;
    virtual QString getPluginMenuName() const override;

    FormDesignerController* getController() const { return m_controller; }
    FormDesignerTool* getTool(std::optional<pdf::PDFFormFieldDesign::Type> type) const;

    /// Detects fields of the pages and creates them. Returns the number of created fields.
    int detectFields(const std::vector<pdf::PDFInteger>& pageIndices);

    /// Opens the properties dialog of the widget
    void editProperties(pdf::PDFObjectReference widget);

private:
    void updateActions();
    void onDetectFieldsTriggered();
    void onRemoveAllFieldsTriggered();
    void onContextMenuRequested(QPoint globalPosition);

    QAction* createAction(const QString& objectName, const QString& text, const QString& icon, const QString& toolTip);

    FormDesignerController* m_controller = nullptr;
    std::vector<FormDesignerTool*> m_tools;

    QAction* m_selectFieldsAction = nullptr;
    QAction* m_textFieldAction = nullptr;
    QAction* m_checkBoxAction = nullptr;
    QAction* m_radioButtonAction = nullptr;
    QAction* m_dropdownAction = nullptr;
    QAction* m_listBoxAction = nullptr;
    QAction* m_signatureAction = nullptr;
    QAction* m_buttonAction = nullptr;
    QAction* m_detectFieldsAction = nullptr;
    QAction* m_propertiesAction = nullptr;
    QAction* m_duplicateAction = nullptr;
    QAction* m_deleteAction = nullptr;
    QAction* m_alignLeftAction = nullptr;
    QAction* m_alignRightAction = nullptr;
    QAction* m_alignTopAction = nullptr;
    QAction* m_alignBottomAction = nullptr;
    QAction* m_centerHorizontallyAction = nullptr;
    QAction* m_centerVerticallyAction = nullptr;
    QAction* m_matchWidthAction = nullptr;
    QAction* m_matchHeightAction = nullptr;
    QAction* m_matchSizeAction = nullptr;
    QAction* m_removeAllFieldsAction = nullptr;
};

}   // namespace pdfplugin

#endif // FORMDESIGNERPLUGIN_H
