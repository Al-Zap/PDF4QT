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

#ifndef PDFMARKUPLAYERS_H
#define PDFMARKUPLAYERS_H

#include "pdfglobal.h"
#include "pdfobject.h"

#include <QString>

#include <vector>

namespace pdf
{
class PDFDocument;
class PDFDocumentBuilder;
class PDFObjectStorage;

/// Markup layers - named layers, on which the markups (comments, clouds,
/// measurements, count markers) are placed, so a group of them can be hidden
/// and shown at once (for example the takeoff, the comments of one reviewer or
/// of one discipline). A markup layer is an optional content group of the
/// document marked by the entry PDF4QT_MarkupLayer, and a markup is placed on
/// it by the entry OC of the annotation, so other PDF applications show and
/// hide the markups with the layer too. Markup layers are listed in the layers
/// panel in a group "Markup Layers" of the order of the default configuration.
class PDF4QTLIBCORESHARED_EXPORT PDFMarkupLayers
{
public:
    PDFMarkupLayers() = delete;

    /// Key of the optional content group, which marks a markup layer
    static constexpr const char* MARKUP_LAYER_KEY = "PDF4QT_MarkupLayer";

    /// Label of the group of the markup layers in the order of the layers panel
    static constexpr const char* ORDER_GROUP_LABEL = "Markup Layers";

    /// Markup layer of the document
    struct Layer
    {
        PDFObjectReference ocg;     ///< Optional content group of the layer
        QString name;               ///< Name of the layer
        bool visible = true;        ///< Layer is visible, when the document is opened
        bool printed = true;        ///< Markups of the layer are printed
    };

    /// Returns the markup layers of the document in the order of the layers panel
    /// \param document Document (can be nullptr)
    static std::vector<Layer> getLayers(const PDFDocument* document);

    /// Returns true, if the optional content group is a markup layer
    static bool isMarkupLayer(const PDFObjectStorage* storage, PDFObjectReference ocg);

    /// Returns the name of the layer of the annotation (name of the optional content
    /// group of its entry OC, also of a layer, which is not a markup layer), or an
    /// empty string, if the annotation is not placed on a layer.
    static QString getAnnotationLayerName(const PDFObjectStorage* storage, PDFObjectReference annotation);

    /// Returns the layer of the annotation (entry OC), or an invalid reference
    static PDFObjectReference getAnnotationLayer(const PDFObjectStorage* storage, PDFObjectReference annotation);

    /// Creates a new markup layer. Returns the optional content group of the layer.
    /// \param builder Builder of the document
    /// \param name Name of the layer
    static PDFObjectReference createLayer(PDFDocumentBuilder* builder, const QString& name);

    /// Renames the layer
    static void renameLayer(PDFDocumentBuilder* builder, PDFObjectReference ocg, const QString& name);

    /// Removes the layer. The markups of the layer are not deleted, they are
    /// moved out of the layer (they are always visible).
    static void removeLayer(PDFDocumentBuilder* builder, PDFObjectReference ocg);

    /// Sets, if the layer is visible, when the document is opened (arrays ON and
    /// OFF of the default configuration)
    static void setLayerVisible(PDFDocumentBuilder* builder, PDFObjectReference ocg, bool visible);

    /// Sets, if the markups of the layer are printed (print usage of the layer
    /// applied by the default configuration to printing)
    static void setLayerPrinted(PDFDocumentBuilder* builder, PDFObjectReference ocg, bool printed);

    /// Moves the annotations to the layer (entry OC). Popup windows of the annotations
    /// are moved too. An invalid layer moves the annotations out of their layers.
    static void setAnnotationsLayer(PDFDocumentBuilder* builder, const std::vector<PDFObjectReference>& annotations, PDFObjectReference ocg);

    /// Hides or shows the annotations (flag Hidden). Hidden markups are not
    /// displayed, printed nor selectable, the markups list shows them.
    static void setAnnotationsHidden(PDFDocumentBuilder* builder, const std::vector<PDFObjectReference>& annotations, bool hidden);

    /// Returns true, if the annotation has the flag Hidden
    static bool isAnnotationHidden(const PDFObjectStorage* storage, PDFObjectReference annotation);

    /// Returns the annotations of all pages placed on the layer
    static std::vector<PDFObjectReference> getLayerAnnotations(const PDFDocument* document, PDFObjectReference ocg);

    /// Returns the hidden markups (flag Hidden) of all pages, except of the hidden
    /// replies (review states) and popup windows
    static std::vector<PDFObjectReference> getHiddenMarkups(const PDFDocument* document);

    /// Returns markups of the new document, which are not in the old document and
    /// which are not placed on a layer - new markups to be placed on the current
    /// layer. Links, popup windows, form fields and replies are not returned.
    /// \param oldDocument Document before the modification
    /// \param newDocument Document after the modification
    static std::vector<PDFObjectReference> findNewMarkups(const PDFDocument* oldDocument, const PDFDocument* newDocument);
};

}   // namespace pdf

#endif // PDFMARKUPLAYERS_H
