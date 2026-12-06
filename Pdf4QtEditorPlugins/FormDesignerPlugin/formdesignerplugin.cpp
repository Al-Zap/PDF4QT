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

#include "formdesignerplugin.h"
#include "formdesignertool.h"
#include "formfieldpropertiesdialog.h"

#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdocumentbuilder.h"
#include "pdfformfielddetector.h"
#include "pdfselectpagesdialog.h"
#include "pdfcms.h"
#include "pdffont.h"

#include <QAction>
#include <QApplication>
#include <QMenu>
#include <QMessageBox>

namespace pdfplugin
{

FormDesignerPlugin::FormDesignerPlugin() :
    pdf::PDFPlugin(nullptr)
{

}

QAction* FormDesignerPlugin::createAction(const QString& objectName, const QString& text, const QString& icon, const QString& toolTip)
{
    QAction* action = new QAction(QIcon(QString(":/pdfplugins/formdesignerplugin/%1.svg").arg(icon)), text, this);
    action->setObjectName(objectName);
    action->setToolTip(toolTip);
    return action;
}

void FormDesignerPlugin::setWidget(pdf::PDFWidget* widget)
{
    Q_ASSERT(!m_widget);

    BaseClass::setWidget(widget);

    pdf::PDFToolManager* toolManager = widget->getToolManager();
    m_controller = new FormDesignerController(toolManager, this);

    m_selectFieldsAction = createAction("formdesigner_SelectFieldsAction", tr("Select &Fields"), "select-fields", tr("Select, move, resize and edit the form fields"));
    m_textFieldAction = createAction("formdesigner_TextFieldAction", tr("&Text Field"), "text-field", tr("Draw a text field"));
    m_checkBoxAction = createAction("formdesigner_CheckBoxAction", tr("&Check Box"), "check-box", tr("Draw a check box"));
    m_radioButtonAction = createAction("formdesigner_RadioButtonAction", tr("&Radio Button"), "radio-button", tr("Draw a radio button. Select a radio button first to add a button to its group."));
    m_dropdownAction = createAction("formdesigner_DropdownAction", tr("&Dropdown"), "dropdown", tr("Draw a dropdown list"));
    m_listBoxAction = createAction("formdesigner_ListBoxAction", tr("&List Box"), "list-box", tr("Draw a list box"));
    m_signatureAction = createAction("formdesigner_SignatureAction", tr("&Signature Field"), "signature-field", tr("Draw a field for a digital signature"));
    m_buttonAction = createAction("formdesigner_ButtonAction", tr("&Button"), "button", tr("Draw a button, which clears or prints the form"));
    m_detectFieldsAction = createAction("formdesigner_DetectFieldsAction", tr("D&etect Fields..."), "detect-fields", tr("Find the boxes, lines and labels of a flat form and create fillable fields there"));
    m_propertiesAction = createAction("formdesigner_PropertiesAction", tr("Field &Properties..."), "field-properties", tr("Edit the name and the properties of the selected field"));
    m_duplicateAction = createAction("formdesigner_DuplicateAction", tr("D&uplicate Fields"), "duplicate-fields", tr("Create copies of the selected fields"));
    m_deleteAction = createAction("formdesigner_DeleteAction", tr("Dele&te Fields"), "delete-fields", tr("Remove the selected fields"));
    m_alignLeftAction = createAction("formdesigner_AlignLeftAction", tr("Align Left"), "align-left", tr("Align the left edges of the selected fields to the first selected field"));
    m_alignRightAction = createAction("formdesigner_AlignRightAction", tr("Align Right"), "align-right", tr("Align the right edges of the selected fields to the first selected field"));
    m_alignTopAction = createAction("formdesigner_AlignTopAction", tr("Align Top"), "align-top", tr("Align the top edges of the selected fields to the first selected field"));
    m_alignBottomAction = createAction("formdesigner_AlignBottomAction", tr("Align Bottom"), "align-bottom", tr("Align the bottom edges of the selected fields to the first selected field"));
    m_centerHorizontallyAction = createAction("formdesigner_CenterHorizontallyAction", tr("Center Horizontally"), "center-horizontally", tr("Center the selected fields horizontally on the first selected field"));
    m_centerVerticallyAction = createAction("formdesigner_CenterVerticallyAction", tr("Center Vertically"), "center-vertically", tr("Center the selected fields vertically on the first selected field"));
    m_matchWidthAction = createAction("formdesigner_MatchWidthAction", tr("Match Width"), "match-width", tr("Give the selected fields the width of the first selected field"));
    m_matchHeightAction = createAction("formdesigner_MatchHeightAction", tr("Match Height"), "match-height", tr("Give the selected fields the height of the first selected field"));
    m_matchSizeAction = createAction("formdesigner_MatchSizeAction", tr("Match Size"), "match-size", tr("Give the selected fields the size of the first selected field"));
    m_removeAllFieldsAction = createAction("formdesigner_RemoveAllFieldsAction", tr("Remove All Fields..."), "remove-all-fields", tr("Remove all form fields of the document"));

    m_duplicateAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_D));
    m_duplicateAction->setShortcutContext(Qt::WidgetShortcut);

    // Tools
    const std::vector<std::pair<QAction*, std::optional<pdf::PDFFormFieldDesign::Type>>> tools = {
        { m_selectFieldsAction, std::nullopt },
        { m_textFieldAction, pdf::PDFFormFieldDesign::Type::Text },
        { m_checkBoxAction, pdf::PDFFormFieldDesign::Type::CheckBox },
        { m_radioButtonAction, pdf::PDFFormFieldDesign::Type::RadioButton },
        { m_dropdownAction, pdf::PDFFormFieldDesign::Type::ComboBox },
        { m_listBoxAction, pdf::PDFFormFieldDesign::Type::ListBox },
        { m_signatureAction, pdf::PDFFormFieldDesign::Type::Signature },
        { m_buttonAction, pdf::PDFFormFieldDesign::Type::PushButton }
    };

    for (const auto& [action, type] : tools)
    {
        action->setCheckable(true);
        FormDesignerTool* tool = new FormDesignerTool(widget->getDrawWidgetProxy(), toolManager, action, type, m_controller, this);
        toolManager->addTool(tool);
        m_tools.push_back(tool);
    }

    for (FormDesignerTool* tool : m_tools)
    {
        tool->setSelectTool(m_tools.front());
    }

    connect(m_detectFieldsAction, &QAction::triggered, this, &FormDesignerPlugin::onDetectFieldsTriggered);
    connect(m_removeAllFieldsAction, &QAction::triggered, this, &FormDesignerPlugin::onRemoveAllFieldsTriggered);
    connect(m_propertiesAction, &QAction::triggered, this, [this]()
    {
        if (!m_controller->getSelection().empty())
        {
            editProperties(m_controller->getSelection().front());
        }
    });
    connect(m_duplicateAction, &QAction::triggered, this, [this]() { m_controller->duplicateSelection(QPointF(10.0, -10.0)); });
    connect(m_deleteAction, &QAction::triggered, this, [this]() { m_controller->deleteSelection(); });
    connect(m_alignLeftAction, &QAction::triggered, this, [this]() { m_controller->alignSelection(FormDesignerController::Alignment::Left); });
    connect(m_alignRightAction, &QAction::triggered, this, [this]() { m_controller->alignSelection(FormDesignerController::Alignment::Right); });
    connect(m_alignTopAction, &QAction::triggered, this, [this]() { m_controller->alignSelection(FormDesignerController::Alignment::Top); });
    connect(m_alignBottomAction, &QAction::triggered, this, [this]() { m_controller->alignSelection(FormDesignerController::Alignment::Bottom); });
    connect(m_centerHorizontallyAction, &QAction::triggered, this, [this]() { m_controller->alignSelection(FormDesignerController::Alignment::CenterHorizontally); });
    connect(m_centerVerticallyAction, &QAction::triggered, this, [this]() { m_controller->alignSelection(FormDesignerController::Alignment::CenterVertically); });
    connect(m_matchWidthAction, &QAction::triggered, this, [this]() { m_controller->matchSelectionSize(FormDesignerController::SizeMatch::Width); });
    connect(m_matchHeightAction, &QAction::triggered, this, [this]() { m_controller->matchSelectionSize(FormDesignerController::SizeMatch::Height); });
    connect(m_matchSizeAction, &QAction::triggered, this, [this]() { m_controller->matchSelectionSize(FormDesignerController::SizeMatch::Both); });

    connect(m_controller, &FormDesignerController::selectionChanged, this, &FormDesignerPlugin::updateActions);
    connect(m_controller, &FormDesignerController::propertiesRequested, this, &FormDesignerPlugin::editProperties, Qt::QueuedConnection);
    connect(m_controller, &FormDesignerController::contextMenuRequested, this, &FormDesignerPlugin::onContextMenuRequested);

    updateActions();
}

void FormDesignerPlugin::setDocument(const pdf::PDFModifiedDocument& document)
{
    BaseClass::setDocument(document);

    if (m_controller)
    {
        m_controller->setDocument(document);
    }
    updateActions();
}

std::vector<QAction*> FormDesignerPlugin::getActions() const
{
    return { m_selectFieldsAction, m_textFieldAction, m_checkBoxAction, m_radioButtonAction, m_dropdownAction, m_listBoxAction,
             m_signatureAction, m_buttonAction, m_detectFieldsAction, m_propertiesAction, m_duplicateAction, m_deleteAction,
             m_alignLeftAction, m_alignRightAction, m_alignTopAction, m_alignBottomAction, m_centerHorizontallyAction, m_centerVerticallyAction,
             m_matchWidthAction, m_matchHeightAction, m_matchSizeAction, m_removeAllFieldsAction };
}

QString FormDesignerPlugin::getPluginMenuName() const
{
    return tr("Prepare &Form");
}

FormDesignerTool* FormDesignerPlugin::getTool(std::optional<pdf::PDFFormFieldDesign::Type> type) const
{
    for (FormDesignerTool* tool : m_tools)
    {
        if (tool->getCreateType() == type)
        {
            return tool;
        }
    }
    return nullptr;
}

void FormDesignerPlugin::updateActions()
{
    if (!m_controller)
    {
        return;
    }

    const bool canModify = m_controller->isModificationAllowed();
    const size_t selected = m_controller->getSelection().size();

    m_detectFieldsAction->setEnabled(canModify);
    m_removeAllFieldsAction->setEnabled(canModify);
    m_propertiesAction->setEnabled(canModify && selected > 0);
    m_duplicateAction->setEnabled(canModify && selected > 0);
    m_deleteAction->setEnabled(canModify && selected > 0);

    for (QAction* action : { m_alignLeftAction, m_alignRightAction, m_alignTopAction, m_alignBottomAction, m_centerHorizontallyAction,
                             m_centerVerticallyAction, m_matchWidthAction, m_matchHeightAction, m_matchSizeAction })
    {
        action->setEnabled(canModify && selected > 1);
    }
}

void FormDesignerPlugin::editProperties(pdf::PDFObjectReference widget)
{
    if (!m_document || !m_controller->isModificationAllowed())
    {
        return;
    }

    std::optional<pdf::PDFFormFieldDesign> design = pdf::PDFFormDesigner::readField(m_document, widget);
    if (!design)
    {
        return;
    }

    FormFieldPropertiesDialog dialog(&m_document->getStorage(), widget, *design, m_widget);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    const pdf::PDFFormFieldDesign newDesign = dialog.getDesign();
    if (dialog.isUseAsDefault())
    {
        m_controller->setDefaultDesign(newDesign);
    }

    if (newDesign != *design && !m_controller->updateField(widget, newDesign))
    {
        QMessageBox::warning(m_widget, tr("Field Properties"), tr("The properties of the field can't be changed."));
    }
}

int FormDesignerPlugin::detectFields(const std::vector<pdf::PDFInteger>& pageIndices)
{
    if (!m_document)
    {
        return 0;
    }

    pdf::PDFDrawWidgetProxy* proxy = m_widget->getDrawWidgetProxy();
    pdf::PDFCMSPointer cms = m_widget->getCMSManager()->getCurrentCMS();
    pdf::PDFFontCacheShrinkGuard guard(proxy->getFontCache(), this);

    std::vector<pdf::PDFFormFieldDesign> designs;
    for (pdf::PDFInteger pageIndex : pageIndices)
    {
        std::vector<pdf::PDFFormFieldDesign> pageDesigns = pdf::PDFFormFieldDetector::detect(m_document, pageIndex, proxy->getFontCache(), proxy->getIccProfileCache(),
                                                                                             cms.data(), proxy->getOptionalContentActivity(), proxy->getMeshQualitySettings());
        designs.insert(designs.end(), pageDesigns.begin(), pageDesigns.end());
    }

    if (designs.empty())
    {
        return 0;
    }

    return int(m_controller->createFields(designs).size());
}

void FormDesignerPlugin::onDetectFieldsTriggered()
{
    if (!m_document)
    {
        return;
    }

    std::vector<pdf::PDFInteger> pageIndices;
    const pdf::PDFInteger pageCount = m_document->getCatalog()->getPageCount();
    if (pageCount > 1)
    {
        pdf::PDFSelectPagesDialog dialog(tr("Detect Fields"), tr("Pages, where fields are detected"), pageCount, m_widget->getDrawWidget()->getCurrentPages(), m_widget);
        if (dialog.exec() != QDialog::Accepted)
        {
            return;
        }

        for (pdf::PDFInteger page : dialog.getSelectedPages())
        {
            pageIndices.push_back(page - 1);
        }
    }
    else
    {
        pageIndices.push_back(0);
    }

    QApplication::setOverrideCursor(Qt::WaitCursor);
    const int count = detectFields(pageIndices);
    QApplication::restoreOverrideCursor();

    if (count == 0)
    {
        QMessageBox::information(m_widget, tr("Detect Fields"), tr("No places for new fields were found. Draw the fields with the tools of the Prepare Form group."));
        return;
    }

    m_widget->getToolManager()->setActiveTool(getTool(std::nullopt));
    QMessageBox::information(m_widget, tr("Detect Fields"), tr("%n field(s) were created and selected. Check them on the page: double-click a field to rename it or to change its type of value, press Delete to remove it.", nullptr, count));
}

void FormDesignerPlugin::onRemoveAllFieldsTriggered()
{
    if (!m_document)
    {
        return;
    }

    std::vector<pdf::PDFObjectReference> widgets;
    for (size_t pageIndex = 0; pageIndex < m_document->getCatalog()->getPageCount(); ++pageIndex)
    {
        std::vector<pdf::PDFObjectReference> pageWidgets = pdf::PDFFormDesigner::getWidgets(m_document, pdf::PDFInteger(pageIndex));
        widgets.insert(widgets.end(), pageWidgets.begin(), pageWidgets.end());
    }

    if (widgets.empty())
    {
        QMessageBox::information(m_widget, tr("Remove All Fields"), tr("The document has no form fields."));
        return;
    }

    if (QMessageBox::question(m_widget, tr("Remove All Fields"), tr("Remove all %n form field(s) of the document? Values filled in the fields are removed too.", nullptr, int(widgets.size()))) != QMessageBox::Yes)
    {
        return;
    }

    m_controller->setSelection(widgets);
    m_controller->deleteSelection();
}

void FormDesignerPlugin::onContextMenuRequested(QPoint globalPosition)
{
    QMenu menu(m_widget);
    menu.addAction(m_propertiesAction);
    menu.addAction(m_duplicateAction);
    menu.addAction(m_deleteAction);
    menu.addSeparator();

    QMenu* alignMenu = menu.addMenu(tr("Align"));
    alignMenu->addAction(m_alignLeftAction);
    alignMenu->addAction(m_alignRightAction);
    alignMenu->addAction(m_alignTopAction);
    alignMenu->addAction(m_alignBottomAction);
    alignMenu->addAction(m_centerHorizontallyAction);
    alignMenu->addAction(m_centerVerticallyAction);
    alignMenu->setEnabled(m_controller->getSelection().size() > 1);

    QMenu* sizeMenu = menu.addMenu(tr("Size"));
    sizeMenu->addAction(m_matchWidthAction);
    sizeMenu->addAction(m_matchHeightAction);
    sizeMenu->addAction(m_matchSizeAction);
    sizeMenu->setEnabled(m_controller->getSelection().size() > 1);

    menu.exec(globalPosition);
}

}   // namespace pdfplugin
