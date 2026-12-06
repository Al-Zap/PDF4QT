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

#ifndef PDFMARKUPLAYERSCONTROLLER_H
#define PDFMARKUPLAYERSCONTROLLER_H

#include "pdfviewerglobal.h"
#include "pdfmarkuplayers.h"
#include "pdfmarkupcaption.h"
#include "pdfmarkuplayersdialog.h"
#include "pdfdocument.h"

#include <QObject>

#include <functional>

class QMenu;
class QAction;
class QWidget;

namespace pdf
{
class PDFDocumentBuilder;
}

namespace pdfviewer
{
class PDFProgramController;

/// Commands of the markup layers and of the custom captions in the editor:
/// the ribbon menu Markup Layers (show / hide the layers, current layer of the
/// new markups, move the selected markups to a layer, hide markups, manage the
/// layers), the commands in the context menus of the annotations and of the
/// markups list, and the filter of the modifications of the document, which
/// places new markups on the current layer and updates the captions.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFMarkupLayersController : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFMarkupLayersController(PDFProgramController* programController, QWidget* dialogParent, QObject* parent);
    virtual ~PDFMarkupLayersController() override;

    /// Menu of the markup layers (for the ribbon)
    QMenu* getLayersMenu() const { return m_layersMenu; }

    /// Action, which edits the caption of the selected markups
    QAction* getCaptionAction() const { return m_captionAction; }

    /// Returns the current layer, on which the new markups are placed
    /// (invalid reference = new markups are placed on no layer)
    pdf::PDFObjectReference getCurrentLayer() const;

    /// Sets the current layer of the new markups
    void setCurrentLayer(pdf::PDFObjectReference layer);

    /// Adds the commands for the annotations into the context menu
    void fillContextMenu(QMenu* menu, const std::vector<pdf::PDFObjectReference>& annotations);

    /// Filter of the modifications of the document (see PDFProgramController::setDocumentModifiedFilter):
    /// new markups are placed on the current layer, captions of the markups are updated.
    pdf::PDFModifiedDocument filterModifiedDocument(const pdf::PDFDocument* oldDocument, pdf::PDFModifiedDocument document) const;

    /// Creates a new markup layer and returns it (invalid reference, if it can't be created)
    pdf::PDFObjectReference createLayer(const QString& name);

    /// Asks for the name of a new layer, creates it and moves the annotations onto it
    void createLayerAndMove(const std::vector<pdf::PDFObjectReference>& annotations);

    /// Moves the annotations onto the layer (invalid reference = out of their layers)
    void moveToLayer(const std::vector<pdf::PDFObjectReference>& annotations, pdf::PDFObjectReference layer);

    /// Hides or shows the annotations
    void setHidden(const std::vector<pdf::PDFObjectReference>& annotations, bool hidden);

    /// Shows all hidden markups of the document
    void showAllHiddenMarkups();

    /// Shows or hides the layer in the view (as the Layers panel does)
    void setLayerVisibleInView(pdf::PDFObjectReference layer, bool visible);

    /// Opens the dialog of the markup layers
    void manageLayers();

    /// Applies the edited layers of the dialog of the markup layers
    void applyLayers(const std::vector<PDFMarkupLayersDialog::Layer>& layers);

    /// Opens the dialog of the caption of the annotations
    void editCaption(const std::vector<pdf::PDFObjectReference>& annotations);

    /// Sets the caption template and the edited own fields of the annotations
    /// (an empty template removes the caption)
    void applyCaption(const std::vector<pdf::PDFObjectReference>& annotations, const QString& captionTemplate, const pdf::PDFMarkupCaption::Fields& editedFields);

    /// Creates a document with the new markups placed on the layer and with
    /// the captions updated. Returns false, if nothing was changed.
    static bool applyLayerAndCaptions(const pdf::PDFDocument* oldDocument,
                                      const pdf::PDFDocument* newDocument,
                                      pdf::PDFObjectReference layer,
                                      pdf::PDFDocument& result);

private:
    void updateLayersMenu();
    std::vector<pdf::PDFObjectReference> getSelectedAnnotations() const;
    void modifyDocument(const std::function<void(pdf::PDFDocumentBuilder*)>& modification, bool updateCaptions);

    PDFProgramController* m_programController;
    QWidget* m_dialogParent;
    QMenu* m_layersMenu = nullptr;
    QAction* m_captionAction = nullptr;
    pdf::PDFObjectReference m_currentLayer;
};

}   // namespace pdfviewer

#endif // PDFMARKUPLAYERSCONTROLLER_H
