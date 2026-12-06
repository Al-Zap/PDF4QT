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

#ifndef PDFMARKUPLAYERSDIALOG_H
#define PDFMARKUPLAYERSDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfmarkuplayers.h"

#include <QDialog>

class QTableWidget;
class QPushButton;

namespace pdfviewer
{

/// Dialog, in which the markup layers of the document are managed - created,
/// renamed, removed, and their visibility (when the document is opened) and
/// printing set. The dialog does not change the document, the caller applies
/// the edited layers (\p getLayers).
class PDF4QTLIBGUILIBSHARED_EXPORT PDFMarkupLayersDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    /// Edited layer
    struct Layer
    {
        pdf::PDFObjectReference ocg;    ///< Layer of the document, invalid for a new layer
        QString name;
        bool visible = true;
        bool printed = true;
        bool removed = false;
        int markupCount = 0;            ///< Count of the markups on the layer
    };

    /// \param layers Layers of the document
    /// \param markupCounts Count of the markups of each layer (parallel to \p layers)
    /// \param parent Parent widget
    explicit PDFMarkupLayersDialog(const std::vector<pdf::PDFMarkupLayers::Layer>& layers, const std::vector<int>& markupCounts, QWidget* parent);
    virtual ~PDFMarkupLayersDialog() override;

    /// Returns the edited layers (also the removed ones, with the flag removed)
    std::vector<Layer> getLayers() const;

    /// Adds a new layer with the name (used by the button New Layer)
    void addLayer(const QString& name);

    /// Marks the layer of the row as removed
    void removeLayer(int row);

    QTableWidget* getTable() const { return m_table; }
    QPushButton* getNewButton() const { return m_newButton; }
    QPushButton* getRemoveButton() const { return m_removeButton; }

    /// Returns a name of a new layer, which is not used yet ("Layer 1", "Layer 2"...)
    static QString getUniqueName(const QStringList& names, const QString& baseName);

private:
    void updateTable();
    void updateButtons();
    void readTable();
    QStringList getNames() const;

    enum Column
    {
        ColumnName,
        ColumnVisible,
        ColumnPrinted,
        ColumnMarkups,
        ColumnCount
    };

    std::vector<Layer> m_layers;
    QTableWidget* m_table = nullptr;
    QPushButton* m_newButton = nullptr;
    QPushButton* m_removeButton = nullptr;
    bool m_updateInProgress = false;
};

}   // namespace pdfviewer

#endif // PDFMARKUPLAYERSDIALOG_H
