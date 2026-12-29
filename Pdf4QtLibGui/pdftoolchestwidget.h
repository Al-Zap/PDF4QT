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


#ifndef PDFTOOLCHESTWIDGET_H
#define PDFTOOLCHESTWIDGET_H

#include "pdfviewerglobal.h"
#include "pdfcustomstamp.h"
#include "pdftoolchest.h"
#include "pdfsequence.h"
#include "pdfestimate.h"
#include "pdfdocument.h"

#include <QWidget>

#include <functional>

class QLabel;
class QListWidget;
class QToolButton;
class QListWidgetItem;
class QFileSystemWatcher;

namespace pdf
{
class PDFToolManager;
class PDFDrawWidgetProxy;
class PDFPlaceMarkupTool;
}

namespace pdfviewer
{

/// Tool chest: custom stamps, numbered tags and markups saved by the user. A click
/// on an item starts the placing of the item on the page.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFToolChestWidget : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// Creates the tool chest
    /// \param proxy Proxy of the draw widget
    /// \param toolManager Tool manager (the placing tool is added to it)
    /// \param parent Parent widget
    /// \param toolChestFileName File of the tool chest (empty means the default file of the user)
    /// \param stampsFileName File of the custom stamps (empty means the default file of the user)
    /// \param estimateLibraryFileName File of the price library (empty means the default file of the user)
    /// \param sequencesFileName File of the numbered tags (empty means the default file of the user)
    explicit PDFToolChestWidget(pdf::PDFDrawWidgetProxy* proxy,
                                pdf::PDFToolManager* toolManager,
                                QWidget* parent,
                                QString toolChestFileName = QString(),
                                QString stampsFileName = QString(),
                                QString estimateLibraryFileName = QString(),
                                QString sequencesFileName = QString());
    virtual ~PDFToolChestWidget() override;

    void setDocument(const pdf::PDFModifiedDocument& document);

    const pdf::PDFCustomStamps& getStamps() const { return m_stamps; }
    const pdf::PDFToolChestItems& getItems() const { return m_items; }
    const pdf::PDFEstimateLibrary& getEstimateLibrary() const { return m_estimateLibrary; }
    const pdf::PDFSequences& getSequences() const { return m_sequences; }

    /// Replaces the numbered tags and saves them
    void setSequences(pdf::PDFSequences sequences);

    /// Starts the placing of the numbered tag: each click places the next number,
    /// until the tool is stopped. Returns false, if it can't be placed.
    bool activateSequence(int index);

    /// Shows the editor of the numbered tag (index -1 creates a new one).
    /// Returns true, if the tag was changed or added.
    bool editSequence(int index);

    /// Removes the numbered tag from the tool chest (tags in the documents stay)
    void removeSequence(int index);

    /// Renumbers the tags of the sequence in the document (without gaps and
    /// duplicates). Returns the count of the changed tags.
    int renumberSequence(int index);

    /// Returns the label of the next tag of the sequence on the page of the document
    QString getNextLabel(int index, pdf::PDFInteger pageIndex) const;

    /// Replaces the price library (cost items and assemblies) and saves it
    bool setEstimateLibrary(pdf::PDFEstimateLibrary library);

    /// Shows the editor of the price library, the assembly is selected.
    /// Returns true, if the library was changed.
    bool editEstimateLibrary(const QString& assemblyId = QString());

    /// Replaces the custom stamps and saves them
    void setStamps(pdf::PDFCustomStamps stamps);

    /// Saves the annotations of the document as a new item of the tool chest
    /// \param annotations Annotations
    /// \param name Name (empty means a name created from the annotations)
    /// \returns true, if the item has been added
    bool addMarkups(const std::vector<pdf::PDFObjectReference>& annotations, const QString& name = QString());

    /// Saves the selected annotations as a new item of the tool chest
    bool addSelectedMarkups();

    /// Renames the item of the tool chest
    void renameItem(int index, const QString& name);

    /// Removes the item of the tool chest
    void removeItem(int index);

    /// Moves the item of the tool chest up (-1) or down (+1)
    void moveItem(int index, int direction);

    /// Adds the items of the file - a tool chest (JSON) or a Bluebeam tool set
    /// (.btx). Returns the number of the added items, or -1, if the file is
    /// neither of them. Tools of a tool set, which can't be read, are listed
    /// by \ref getLastSkippedTools.
    int importItems(const QString& fileName);

    /// Names of the tools of the last imported Bluebeam tool set, which could not be read
    const QStringList& getLastSkippedTools() const { return m_lastSkippedTools; }

    /// Writes the items of the tool chest to the file
    bool exportItems(const QString& fileName) const;

    /// Starts the placing of the custom stamp. Returns false, if it can't be placed.
    bool activateStamp(int index);

    /// Starts the placing of the item of the tool chest. Returns false, if it can't be placed.
    bool activateItem(int index);

    /// Returns the measure dictionary of the scale at the point of the page, or a null
    /// object, if the sheet has no scale
    using MeasureProvider = std::function<pdf::PDFObject(pdf::PDFInteger pageIndex, QPointF point)>;

    /// Sets the scales of the sheets. Measurements placed from the tool chest are
    /// measured by the scale of the sheet, not by the scale, with which they were saved.
    void setMeasureProvider(MeasureProvider measureProvider) { m_measureProvider = std::move(measureProvider); }

    /// Shows the editor of the custom stamps. Returns true, if the stamps were changed.
    bool editStamps();

    /// Returns true, if markups can be placed into the document (document is open
    /// and its security handler allows it)
    bool canModifyDocument() const;

    /// Returns the actions of the custom stamps (placing of the stamp), the
    /// actions are owned by the parent
    QList<QAction*> createStampActions(QObject* parent);

    pdf::PDFPlaceMarkupTool* getPlaceTool() const { return m_placeTool; }
    QListWidget* getStampsListWidget() const { return m_stampsListWidget; }
    QListWidget* getItemsListWidget() const { return m_itemsListWidget; }
    QListWidget* getSequencesListWidget() const { return m_sequencesListWidget; }
    QToolButton* getAddButton() const { return m_addButton; }
    QListWidget* getAssembliesListWidget() const { return m_assembliesListWidget; }

    /// Shows the assemblies of the price library (on by default). The editor turns
    /// it off, the prices are kept by the estimator application.
    void setEstimatingEnabled(bool enabled);
    bool isEstimatingEnabled() const { return m_estimatingEnabled; }

signals:
    void stampsChanged();
    void estimateLibraryChanged();
    void statusMessageRequested(QString message, int timeout);

private:
    QString getToolChestFileName() const;
    QString getStampsFileName() const;
    QString getEstimateLibraryFileName() const;
    QString getSequencesFileName() const;
    void reloadSequences();
    void updateSequencesList();
    void updateSequencesText();
    const pdf::PDFSequence* findSequence(const QString& id) const;
    void onSequenceClicked(QListWidgetItem* item);
    void onSequencesContextMenuRequested(const QPoint& pos);
    void onMarkupPlaced();
    void reloadEstimateLibrary();
    void updateAssembliesList();
    void reloadFromFiles();
    void reloadItems();
    int reloadAndFindItem(int index);
    int findItem(const QString& id) const;
    void updateStampsList();
    void updateItemsList();
    void updateButtons();
    void saveItems();
    void onStampClicked(QListWidgetItem* item);
    void onItemClicked(QListWidgetItem* item);
    void onItemsContextMenuRequested(const QPoint& pos);
    void onRenameClicked();
    void onRemoveClicked();
    void onImportClicked();
    void onImportBluebeamClicked();
    void importWithMessages(const QString& fileName);
    void onExportClicked();
    QImage renderStampPreview(const pdf::PDFCustomStamp& stamp, pdf::PDFReal scale) const;

    pdf::PDFDrawWidgetProxy* m_proxy;
    pdf::PDFToolManager* m_toolManager;
    pdf::PDFPlaceMarkupTool* m_placeTool;
    const pdf::PDFDocument* m_document = nullptr;
    QString m_toolChestFileName;
    QString m_stampsFileName;
    QString m_estimateLibraryFileName;
    QString m_sequencesFileName;
    QString m_activeSequenceId;
    MeasureProvider m_measureProvider;
    pdf::PDFSequences m_sequences;
    pdf::PDFEstimateLibrary m_estimateLibrary;
    pdf::PDFCustomStamps m_stamps;
    pdf::PDFToolChestItems m_items;
    QStringList m_lastSkippedTools;

    QListWidget* m_stampsListWidget = nullptr;
    QListWidget* m_sequencesListWidget = nullptr;
    QToolButton* m_newSequenceButton = nullptr;
    QToolButton* m_editSequenceButton = nullptr;
    QListWidget* m_itemsListWidget = nullptr;
    QToolButton* m_addButton = nullptr;
    QToolButton* m_renameButton = nullptr;
    QToolButton* m_removeButton = nullptr;
    QToolButton* m_moreButton = nullptr;
    QToolButton* m_stampsButton = nullptr;
    QToolButton* m_estimateLibraryButton = nullptr;
    QListWidget* m_assembliesListWidget = nullptr;
    QLabel* m_assembliesLabel = nullptr;
    bool m_estimatingEnabled = true;
    QLabel* m_hintLabel = nullptr;
    QFileSystemWatcher* m_fileSystemWatcher = nullptr;
};

}   // namespace pdfviewer

#endif // PDFTOOLCHESTWIDGET_H
