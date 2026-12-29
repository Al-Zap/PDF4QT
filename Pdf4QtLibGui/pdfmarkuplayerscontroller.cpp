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

#include "pdfmarkuplayerscontroller.h"
#include "pdfmarkupcaptiondialog.h"
#include "pdfmarkuplegend.h"
#include "pdfprogramcontroller.h"
#include "pdfdocumentbuilder.h"
#include "pdfoptionalcontent.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgetutils.h"

#include <QMenu>
#include <QAction>
#include <QInputDialog>
#include <QActionGroup>

namespace pdfviewer
{

PDFMarkupLayersController::PDFMarkupLayersController(PDFProgramController* programController, QWidget* dialogParent, QObject* parent) :
    BaseClass(parent),
    m_programController(programController),
    m_dialogParent(dialogParent)
{
    m_layersMenu = new QMenu(tr("Markup Layers"), dialogParent);
    m_layersMenu->setObjectName("markupLayersMenu");
    connect(m_layersMenu, &QMenu::aboutToShow, this, &PDFMarkupLayersController::updateLayersMenu);

    m_captionAction = new QAction(QIcon(QStringLiteral(":/resources/ribbon-caption.svg")), tr("Caption..."), this);
    m_captionAction->setObjectName("actionMarkupCaption");
    m_captionAction->setToolTip(tr("Caption of the selected measurements and markups built from fields, for example {name} {length} @ {circuit}"));
    connect(m_captionAction, &QAction::triggered, this, [this]() { editCaption(getSelectedAnnotations()); });

    // Menu is filled, when it is shown, but it must have an item, so the ribbon
    // button opens it
    updateLayersMenu();
}

PDFMarkupLayersController::~PDFMarkupLayersController()
{

}

pdf::PDFObjectReference PDFMarkupLayersController::getCurrentLayer() const
{
    // The current layer must exist in the document (it can be removed, undone...)
    const pdf::PDFDocument* document = m_programController->getDocument();
    for (const pdf::PDFMarkupLayers::Layer& layer : pdf::PDFMarkupLayers::getLayers(document))
    {
        if (layer.ocg == m_currentLayer)
        {
            return m_currentLayer;
        }
    }

    return pdf::PDFObjectReference();
}

void PDFMarkupLayersController::setCurrentLayer(pdf::PDFObjectReference layer)
{
    m_currentLayer = layer;
}

void PDFMarkupLayersController::fillContextMenu(QMenu* menu, const std::vector<pdf::PDFObjectReference>& annotations)
{
    const pdf::PDFDocument* document = m_programController->getDocument();
    if (!document || annotations.empty())
    {
        return;
    }

    const pdf::PDFObjectStorage* storage = &document->getStorage();
    const std::vector<pdf::PDFMarkupLayers::Layer> layers = pdf::PDFMarkupLayers::getLayers(document);

    // Layer of the annotations (if they are all on the same layer)
    pdf::PDFObjectReference commonLayer = pdf::PDFMarkupLayers::getAnnotationLayer(storage, annotations.front());
    bool allHidden = true;
    for (const pdf::PDFObjectReference& annotation : annotations)
    {
        if (pdf::PDFMarkupLayers::getAnnotationLayer(storage, annotation) != commonLayer)
        {
            commonLayer = pdf::PDFObjectReference();
        }
        if (!pdf::PDFMarkupLayers::isAnnotationHidden(storage, annotation))
        {
            allHidden = false;
        }
    }

    menu->addSeparator();
    QMenu* layerMenu = menu->addMenu(tr("Markup Layer"));
    layerMenu->setObjectName("contextMarkupLayerMenu");

    QAction* noLayerAction = layerMenu->addAction(tr("No Layer"));
    noLayerAction->setCheckable(true);
    noLayerAction->setChecked(!commonLayer.isValid());
    connect(noLayerAction, &QAction::triggered, this, [this, annotations]() { moveToLayer(annotations, pdf::PDFObjectReference()); });

    for (const pdf::PDFMarkupLayers::Layer& layer : layers)
    {
        QAction* layerAction = layerMenu->addAction(pdf::PDFWidgetUtils::getMenuText(layer.name));
        layerAction->setCheckable(true);
        layerAction->setChecked(layer.ocg == commonLayer);
        const pdf::PDFObjectReference ocg = layer.ocg;
        connect(layerAction, &QAction::triggered, this, [this, annotations, ocg]() { moveToLayer(annotations, ocg); });
    }

    layerMenu->addSeparator();
    QAction* newLayerAction = layerMenu->addAction(tr("New Layer..."));
    connect(newLayerAction, &QAction::triggered, this, [this, annotations]() { createLayerAndMove(annotations); });

    QAction* hideAction = menu->addAction(allHidden ? tr("Show Markup") : tr("Hide Markup"));
    hideAction->setObjectName("contextHideMarkupAction");
    connect(hideAction, &QAction::triggered, this, [this, annotations, allHidden]() { setHidden(annotations, !allHidden); });

    QAction* captionAction = menu->addAction(QIcon(QStringLiteral(":/resources/ribbon-caption.svg")), tr("Caption..."));
    captionAction->setObjectName("contextCaptionAction");
    connect(captionAction, &QAction::triggered, this, [this, annotations]() { editCaption(annotations); });
}

pdf::PDFModifiedDocument PDFMarkupLayersController::filterModifiedDocument(const pdf::PDFDocument* oldDocument, pdf::PDFModifiedDocument document) const
{
    if (!document || document.hasReset() || !document.hasFlag(pdf::PDFModifiedDocument::Annotation))
    {
        return document;
    }

    // A new markup on a layer, which is not displayed, would disappear at once
    const pdf::PDFObjectReference layer = getCurrentLayer();
    pdf::PDFOptionalContentActivity* activity = m_programController->getOptionalContentActivity();
    if (layer.isValid() && activity && activity->getState(layer) == pdf::OCState::OFF && !pdf::PDFMarkupLayers::findNewMarkups(oldDocument, document).empty())
    {
        activity->setState(layer, pdf::OCState::ON);
    }

    pdf::PDFDocument result;
    if (!applyLayerAndCaptions(oldDocument, document, layer, result))
    {
        return document;
    }

    pdf::PDFDocumentPointer pointer(new pdf::PDFDocument(std::move(result)));
    return pdf::PDFModifiedDocument(std::move(pointer), document.getOptionalContentActivity(), document.getFlags());
}

bool PDFMarkupLayersController::applyLayerAndCaptions(const pdf::PDFDocument* oldDocument,
                                                      const pdf::PDFDocument* newDocument,
                                                      pdf::PDFObjectReference layer,
                                                      pdf::PDFDocument& result)
{
    if (!newDocument)
    {
        return false;
    }

    bool changed = false;
    pdf::PDFDocument document = *newDocument;

    if (layer.isValid())
    {
        const std::vector<pdf::PDFObjectReference> newMarkups = pdf::PDFMarkupLayers::findNewMarkups(oldDocument, newDocument);
        if (!newMarkups.empty())
        {
            pdf::PDFDocumentBuilder builder(&document);
            pdf::PDFMarkupLayers::setAnnotationsLayer(&builder, newMarkups, layer);
            document = builder.build();
            changed = true;
        }
    }

    if (pdf::PDFMarkupCaption::hasCaptions(&document))
    {
        pdf::PDFDocumentBuilder builder(&document);
        if (!pdf::PDFMarkupCaption::updateCaptions(&builder, &document).empty())
        {
            document = builder.build();
            changed = true;
        }
    }

    // Legends list the markups, they follow each change of the markups
    if (pdf::PDFMarkupLegend::hasLegends(&document))
    {
        pdf::PDFDocumentBuilder builder(&document);
        if (pdf::PDFMarkupLegend::updateLegends(&builder, &document) > 0)
        {
            document = builder.build();
            changed = true;
        }
    }

    if (changed)
    {
        result = std::move(document);
    }

    return changed;
}

pdf::PDFObjectReference PDFMarkupLayersController::createLayer(const QString& name)
{
    if (!m_programController->getDocument() || name.trimmed().isEmpty())
    {
        return pdf::PDFObjectReference();
    }

    pdf::PDFObjectReference layer;
    modifyDocument([&](pdf::PDFDocumentBuilder* builder) { layer = pdf::PDFMarkupLayers::createLayer(builder, name.trimmed()); }, true);
    return layer;
}

void PDFMarkupLayersController::createLayerAndMove(const std::vector<pdf::PDFObjectReference>& annotations)
{
    const pdf::PDFDocument* document = m_programController->getDocument();
    if (!document)
    {
        return;
    }

    QStringList names;
    for (const pdf::PDFMarkupLayers::Layer& layer : pdf::PDFMarkupLayers::getLayers(document))
    {
        names << layer.name;
    }

    bool ok = false;
    const QString name = QInputDialog::getText(m_dialogParent, tr("New Markup Layer"), tr("Name of the layer:"), QLineEdit::Normal,
                                               PDFMarkupLayersDialog::getUniqueName(names, tr("Layer")), &ok).trimmed();
    if (!ok || name.isEmpty())
    {
        return;
    }

    modifyDocument([&](pdf::PDFDocumentBuilder* builder)
    {
        const pdf::PDFObjectReference layer = pdf::PDFMarkupLayers::createLayer(builder, name);
        pdf::PDFMarkupLayers::setAnnotationsLayer(builder, annotations, layer);
    }, true);
}

void PDFMarkupLayersController::moveToLayer(const std::vector<pdf::PDFObjectReference>& annotations, pdf::PDFObjectReference layer)
{
    if (annotations.empty())
    {
        return;
    }

    modifyDocument([&](pdf::PDFDocumentBuilder* builder) { pdf::PDFMarkupLayers::setAnnotationsLayer(builder, annotations, layer); }, true);
}

void PDFMarkupLayersController::setHidden(const std::vector<pdf::PDFObjectReference>& annotations, bool hidden)
{
    if (annotations.empty())
    {
        return;
    }

    if (hidden)
    {
        if (pdf::PDFWidgetAnnotationManager* annotationManager = m_programController->getAnnotationManager())
        {
            annotationManager->clearSelection();
        }
    }

    modifyDocument([&](pdf::PDFDocumentBuilder* builder) { pdf::PDFMarkupLayers::setAnnotationsHidden(builder, annotations, hidden); }, false);
}

void PDFMarkupLayersController::showAllHiddenMarkups()
{
    setHidden(pdf::PDFMarkupLayers::getHiddenMarkups(m_programController->getDocument()), false);
}

void PDFMarkupLayersController::setLayerVisibleInView(pdf::PDFObjectReference layer, bool visible)
{
    if (pdf::PDFOptionalContentActivity* activity = m_programController->getOptionalContentActivity())
    {
        activity->setState(layer, visible ? pdf::OCState::ON : pdf::OCState::OFF);
    }
}

void PDFMarkupLayersController::manageLayers()
{
    const pdf::PDFDocument* document = m_programController->getDocument();
    if (!document)
    {
        return;
    }

    const std::vector<pdf::PDFMarkupLayers::Layer> layers = pdf::PDFMarkupLayers::getLayers(document);
    std::vector<int> counts;
    for (const pdf::PDFMarkupLayers::Layer& layer : layers)
    {
        counts.push_back(int(pdf::PDFMarkupLayers::getLayerAnnotations(document, layer.ocg).size()));
    }

    PDFMarkupLayersDialog dialog(layers, counts, m_dialogParent);
    if (dialog.exec() == QDialog::Accepted)
    {
        applyLayers(dialog.getLayers());
    }
}

void PDFMarkupLayersController::applyLayers(const std::vector<PDFMarkupLayersDialog::Layer>& layers)
{
    const pdf::PDFDocument* document = m_programController->getDocument();
    if (!document)
    {
        return;
    }

    const std::vector<pdf::PDFMarkupLayers::Layer> oldLayers = pdf::PDFMarkupLayers::getLayers(document);
    auto findOldLayer = [&oldLayers](pdf::PDFObjectReference ocg) -> const pdf::PDFMarkupLayers::Layer*
    {
        for (const pdf::PDFMarkupLayers::Layer& layer : oldLayers)
        {
            if (layer.ocg == ocg)
            {
                return &layer;
            }
        }
        return nullptr;
    };

    // Is anything changed?
    bool changed = false;
    for (const PDFMarkupLayersDialog::Layer& layer : layers)
    {
        const pdf::PDFMarkupLayers::Layer* oldLayer = findOldLayer(layer.ocg);
        if (!oldLayer)
        {
            changed = changed || !layer.removed;
            continue;
        }

        changed = changed || layer.removed || oldLayer->name != layer.name || oldLayer->visible != layer.visible || oldLayer->printed != layer.printed;
    }

    if (!changed)
    {
        return;
    }

    std::vector<std::pair<pdf::PDFObjectReference, bool>> visibilityChanges;
    modifyDocument([&](pdf::PDFDocumentBuilder* builder)
    {
        for (const PDFMarkupLayersDialog::Layer& layer : layers)
        {
            const pdf::PDFMarkupLayers::Layer* oldLayer = findOldLayer(layer.ocg);
            if (!oldLayer)
            {
                if (layer.removed)
                {
                    continue;
                }

                const pdf::PDFObjectReference ocg = pdf::PDFMarkupLayers::createLayer(builder, layer.name);
                if (!layer.visible)
                {
                    pdf::PDFMarkupLayers::setLayerVisible(builder, ocg, false);
                    visibilityChanges.emplace_back(ocg, false);
                }
                if (!layer.printed)
                {
                    pdf::PDFMarkupLayers::setLayerPrinted(builder, ocg, false);
                }
                continue;
            }

            if (layer.removed)
            {
                pdf::PDFMarkupLayers::removeLayer(builder, layer.ocg);
                continue;
            }

            if (oldLayer->name != layer.name)
            {
                pdf::PDFMarkupLayers::renameLayer(builder, layer.ocg, layer.name);
            }
            if (oldLayer->visible != layer.visible)
            {
                pdf::PDFMarkupLayers::setLayerVisible(builder, layer.ocg, layer.visible);
                visibilityChanges.emplace_back(layer.ocg, layer.visible);
            }
            if (oldLayer->printed != layer.printed)
            {
                pdf::PDFMarkupLayers::setLayerPrinted(builder, layer.ocg, layer.printed);
            }
        }
    }, true);

    // Visibility is applied also to the view, so the user sees the result
    for (const auto& [ocg, visible] : visibilityChanges)
    {
        setLayerVisibleInView(ocg, visible);
    }
}

void PDFMarkupLayersController::editCaption(const std::vector<pdf::PDFObjectReference>& annotations)
{
    const pdf::PDFDocument* document = m_programController->getDocument();
    if (!document || annotations.empty())
    {
        return;
    }

    // Template of the markup, or the last used template
    QString captionTemplate;
    for (const pdf::PDFObjectReference& annotation : annotations)
    {
        captionTemplate = pdf::PDFMarkupCaption::getTemplate(&document->getStorage(), annotation);
        if (!captionTemplate.isEmpty())
        {
            break;
        }
    }
    if (captionTemplate.isEmpty())
    {
        captionTemplate = PDFMarkupCaptionDialog::getLastTemplate();
    }

    PDFMarkupCaptionDialog dialog(pdf::PDFMarkupCaption::createContexts(document, annotations), captionTemplate, m_dialogParent);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    if (dialog.isRemoveCaption())
    {
        applyCaption(annotations, QString(), { });
        return;
    }

    PDFMarkupCaptionDialog::setLastTemplate(dialog.getTemplate());
    applyCaption(annotations, dialog.getTemplate(), dialog.getEditedFields());
}

void PDFMarkupLayersController::applyCaption(const std::vector<pdf::PDFObjectReference>& annotations, const QString& captionTemplate, const pdf::PDFMarkupCaption::Fields& editedFields)
{
    const pdf::PDFDocument* document = m_programController->getDocument();
    if (!document || annotations.empty())
    {
        return;
    }

    modifyDocument([&](pdf::PDFDocumentBuilder* builder)
    {
        for (const pdf::PDFObjectReference& annotation : annotations)
        {
            pdf::PDFMarkupCaption::Fields fields = pdf::PDFMarkupCaption::getFields(builder->getStorage(), annotation);
            for (const auto& [name, value] : editedFields)
            {
                fields[name] = value;
            }
            pdf::PDFMarkupCaption::setCaption(builder, annotation, captionTemplate, fields);
        }
    }, true);
}

void PDFMarkupLayersController::updateLayersMenu()
{
    m_layersMenu->clear();

    const pdf::PDFDocument* document = m_programController->getDocument();
    const std::vector<pdf::PDFMarkupLayers::Layer> layers = pdf::PDFMarkupLayers::getLayers(document);
    const pdf::PDFOptionalContentActivity* activity = m_programController->getOptionalContentActivity();
    const std::vector<pdf::PDFObjectReference> selectedAnnotations = getSelectedAnnotations();

    // Layers shown / hidden in the view
    for (const pdf::PDFMarkupLayers::Layer& layer : layers)
    {
        QAction* action = m_layersMenu->addAction(pdf::PDFWidgetUtils::getMenuText(layer.name));
        action->setCheckable(true);
        action->setChecked(!activity || activity->getState(layer.ocg) != pdf::OCState::OFF);
        action->setToolTip(tr("Show or hide the markups of the layer"));
        const pdf::PDFObjectReference ocg = layer.ocg;
        connect(action, &QAction::toggled, this, [this, ocg](bool checked) { setLayerVisibleInView(ocg, checked); });
    }

    if (!layers.empty())
    {
        m_layersMenu->addSeparator();
    }

    // Current layer of the new markups
    QMenu* currentMenu = m_layersMenu->addMenu(tr("New Markups On"));
    currentMenu->setObjectName("currentMarkupLayerMenu");
    currentMenu->setEnabled(document);
    QActionGroup* currentGroup = new QActionGroup(currentMenu);
    const pdf::PDFObjectReference currentLayer = getCurrentLayer();

    QAction* noCurrentLayerAction = currentMenu->addAction(tr("No Layer"));
    noCurrentLayerAction->setCheckable(true);
    noCurrentLayerAction->setChecked(!currentLayer.isValid());
    currentGroup->addAction(noCurrentLayerAction);
    connect(noCurrentLayerAction, &QAction::triggered, this, [this]() { setCurrentLayer(pdf::PDFObjectReference()); });

    for (const pdf::PDFMarkupLayers::Layer& layer : layers)
    {
        QAction* action = currentMenu->addAction(pdf::PDFWidgetUtils::getMenuText(layer.name));
        action->setCheckable(true);
        action->setChecked(layer.ocg == currentLayer);
        currentGroup->addAction(action);
        const pdf::PDFObjectReference ocg = layer.ocg;
        connect(action, &QAction::triggered, this, [this, ocg]() { setCurrentLayer(ocg); });
    }

    // Move the selected markups
    QMenu* moveMenu = m_layersMenu->addMenu(tr("Move Selected Markups To"));
    moveMenu->setObjectName("moveToMarkupLayerMenu");
    moveMenu->setEnabled(document && !selectedAnnotations.empty());
    moveMenu->addAction(tr("No Layer"), this, [this]() { moveToLayer(getSelectedAnnotations(), pdf::PDFObjectReference()); });
    for (const pdf::PDFMarkupLayers::Layer& layer : layers)
    {
        const pdf::PDFObjectReference ocg = layer.ocg;
        moveMenu->addAction(pdf::PDFWidgetUtils::getMenuText(layer.name), this, [this, ocg]() { moveToLayer(getSelectedAnnotations(), ocg); });
    }
    moveMenu->addSeparator();
    moveMenu->addAction(tr("New Layer..."), this, [this]() { createLayerAndMove(getSelectedAnnotations()); });

    m_layersMenu->addSeparator();

    QAction* hideAction = m_layersMenu->addAction(tr("Hide Selected Markups"), this, [this]() { setHidden(getSelectedAnnotations(), true); });
    hideAction->setEnabled(document && !selectedAnnotations.empty());

    const size_t hiddenCount = pdf::PDFMarkupLayers::getHiddenMarkups(document).size();
    QAction* showAction = m_layersMenu->addAction(hiddenCount > 0 ? tr("Show Hidden Markups (%1)").arg(hiddenCount) : tr("Show Hidden Markups"), this, &PDFMarkupLayersController::showAllHiddenMarkups);
    showAction->setEnabled(hiddenCount > 0);

    m_layersMenu->addSeparator();
    QAction* manageAction = m_layersMenu->addAction(tr("Manage Markup Layers..."), this, &PDFMarkupLayersController::manageLayers);
    manageAction->setObjectName("actionManageMarkupLayers");
    manageAction->setToolTip(tr("Add, rename, hide and remove the layers of the markups"));
    manageAction->setEnabled(document);
}

std::vector<pdf::PDFObjectReference> PDFMarkupLayersController::getSelectedAnnotations() const
{
    if (pdf::PDFWidgetAnnotationManager* annotationManager = m_programController->getAnnotationManager())
    {
        return annotationManager->getSelectedAnnotations();
    }

    return { };
}

void PDFMarkupLayersController::modifyDocument(const std::function<void(pdf::PDFDocumentBuilder*)>& modification, bool updateCaptions)
{
    const pdf::PDFDocument* document = m_programController->getDocument();
    if (!document)
    {
        return;
    }

    pdf::PDFDocumentBuilder builder(document);
    modification(&builder);
    pdf::PDFDocument modifiedDocument = builder.build();

    // Captions show the layer and other data, they are updated together with
    // the modification (the filter of the program controller updates them too,
    // but this way the modification and the captions are one step of undo)
    if (updateCaptions && pdf::PDFMarkupCaption::hasCaptions(&modifiedDocument))
    {
        pdf::PDFDocumentBuilder captionBuilder(&modifiedDocument);
        if (!pdf::PDFMarkupCaption::updateCaptions(&captionBuilder, &modifiedDocument).empty())
        {
            modifiedDocument = captionBuilder.build();
        }
    }

    pdf::PDFDocumentPointer pointer(new pdf::PDFDocument(std::move(modifiedDocument)));
    m_programController->onDocumentModified(pdf::PDFModifiedDocument(std::move(pointer), m_programController->getOptionalContentActivity(), pdf::PDFModifiedDocument::Annotation));
}

}   // namespace pdfviewer
