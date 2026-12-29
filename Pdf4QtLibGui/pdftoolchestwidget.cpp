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


#include "pdftoolchestwidget.h"
#include "pdfbluebeam.h"
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfcustomstampdialog.h"
#include "pdfsequencedialog.h"
#include "pdfdocumentbuilder.h"
#include "pdfestimatelibrarydialog.h"
#include "pdfplacemarkuptool.h"
#include "pdfdrawspacecontroller.h"
#include "pdfwidgetannotation.h"
#include "pdfsecurityhandler.h"
#include "pdfwidgetutils.h"
#include "pdfcatalog.h"
#include "pdfutils.h"

#include <QMenu>
#include <QLabel>
#include <QAction>
#include <QPainter>
#include <QBoxLayout>
#include <QFileDialog>
#include <QListWidget>
#include <QMessageBox>
#include <QToolButton>
#include <QInputDialog>
#include <QFileSystemWatcher>
#include <QFileInfo>
#include <QDir>

namespace pdfviewer
{

/// Size of the thumbnails of the items of the tool chest
static constexpr int THUMBNAIL_WIDTH = 72;
static constexpr int THUMBNAIL_HEIGHT = 48;

PDFToolChestWidget::PDFToolChestWidget(pdf::PDFDrawWidgetProxy* proxy,
                                       pdf::PDFToolManager* toolManager,
                                       QWidget* parent,
                                       QString toolChestFileName,
                                       QString stampsFileName,
                                       QString estimateLibraryFileName,
                                       QString sequencesFileName) :
    BaseClass(parent),
    m_proxy(proxy),
    m_toolManager(toolManager),
    m_placeTool(nullptr),
    m_toolChestFileName(std::move(toolChestFileName)),
    m_stampsFileName(std::move(stampsFileName)),
    m_estimateLibraryFileName(std::move(estimateLibraryFileName)),
    m_sequencesFileName(std::move(sequencesFileName))
{
    m_placeTool = new pdf::PDFPlaceMarkupTool(proxy, toolManager, nullptr, this);
    if (m_toolManager)
    {
        m_toolManager->addTool(m_placeTool);
    }

    const QSize iconSize = pdf::PDFWidgetUtils::scaleDPI(this, QSize(THUMBNAIL_WIDTH, THUMBNAIL_HEIGHT));

    QLabel* stampsLabel = new QLabel(tr("Custom Stamps"), this);
    QFont boldFont = stampsLabel->font();
    boldFont.setBold(true);
    stampsLabel->setFont(boldFont);

    m_stampsButton = new QToolButton(this);
    m_stampsButton->setObjectName("customStampsButton");
    m_stampsButton->setText(tr("Edit..."));
    m_stampsButton->setToolTip(tr("Create and edit the custom stamps (title, text with the date and the author, company, logo)"));
    m_stampsButton->setAutoRaise(true);

    m_stampsListWidget = new QListWidget(this);
    m_stampsListWidget->setObjectName("stampsListWidget");
    m_stampsListWidget->setIconSize(iconSize);

    QLabel* sequencesLabel = new QLabel(tr("Numbered Tags"), this);
    sequencesLabel->setFont(boldFont);

    m_newSequenceButton = new QToolButton(this);
    m_newSequenceButton->setObjectName("newSequenceButton");
    m_newSequenceButton->setText(tr("New..."));
    m_newSequenceButton->setToolTip(tr("Create a numbered tag (P1, P2, P3 for the poles, C1, C2 for the circuits, ...)"));
    m_newSequenceButton->setAutoRaise(true);

    m_editSequenceButton = new QToolButton(this);
    m_editSequenceButton->setObjectName("editSequenceButton");
    m_editSequenceButton->setText(tr("Edit..."));
    m_editSequenceButton->setToolTip(tr("Edit the prefix, the numbers and the style of the selected numbered tag"));
    m_editSequenceButton->setAutoRaise(true);

    m_sequencesListWidget = new QListWidget(this);
    m_sequencesListWidget->setObjectName("sequencesListWidget");
    m_sequencesListWidget->setIconSize(iconSize);
    m_sequencesListWidget->setContextMenuPolicy(Qt::CustomContextMenu);
    m_sequencesListWidget->setSelectionMode(QAbstractItemView::SingleSelection);

    QLabel* itemsLabel = new QLabel(tr("Saved Markups"), this);
    itemsLabel->setFont(boldFont);

    m_addButton = new QToolButton(this);
    m_addButton->setObjectName("addToToolChestButton");
    m_addButton->setText(tr("Add Selected"));
    m_addButton->setToolTip(tr("Save the selected markups (with their style, text and appearance) to the tool chest"));
    m_addButton->setAutoRaise(true);
    m_renameButton = new QToolButton(this);
    m_renameButton->setText(tr("Rename"));
    m_renameButton->setAutoRaise(true);
    m_removeButton = new QToolButton(this);
    m_removeButton->setText(tr("Delete"));
    m_removeButton->setAutoRaise(true);
    m_moreButton = new QToolButton(this);
    m_moreButton->setText(tr("More"));
    m_moreButton->setAutoRaise(true);
    m_moreButton->setPopupMode(QToolButton::InstantPopup);
    QMenu* moreMenu = new QMenu(m_moreButton);
    moreMenu->addAction(tr("Move Up"), this, [this]() { moveItem(m_itemsListWidget->currentRow(), -1); });
    moreMenu->addAction(tr("Move Down"), this, [this]() { moveItem(m_itemsListWidget->currentRow(), +1); });
    moreMenu->addSeparator();
    moreMenu->addAction(tr("Import Tool Chest..."), this, &PDFToolChestWidget::onImportClicked);
    moreMenu->addAction(tr("Import Bluebeam Tool Set..."), this, &PDFToolChestWidget::onImportBluebeamClicked);
    moreMenu->addAction(tr("Export Tool Chest..."), this, &PDFToolChestWidget::onExportClicked);
    m_moreButton->setMenu(moreMenu);

    m_itemsListWidget = new QListWidget(this);
    m_itemsListWidget->setObjectName("toolChestListWidget");
    m_itemsListWidget->setIconSize(iconSize);
    m_itemsListWidget->setContextMenuPolicy(Qt::CustomContextMenu);
    m_itemsListWidget->setSelectionMode(QAbstractItemView::SingleSelection);

    m_assembliesLabel = new QLabel(tr("Assemblies and Prices"), this);
    m_assembliesLabel->setFont(boldFont);

    m_estimateLibraryButton = new QToolButton(this);
    m_estimateLibraryButton->setObjectName("estimateLibraryButton");
    m_estimateLibraryButton->setText(tr("Edit..."));
    m_estimateLibraryButton->setToolTip(tr("Edit the cost items (material, labor, equipment) and the assemblies, which price the takeoff in the estimate of the markups list"));
    m_estimateLibraryButton->setAutoRaise(true);

    m_assembliesListWidget = new QListWidget(this);
    m_assembliesListWidget->setObjectName("assembliesListWidget");
    m_assembliesListWidget->setToolTip(tr("Assemblies price the fixture types and the measurements with the same name. Double-click to edit."));

    m_hintLabel = new QLabel(tr("Select markups on the page and click Add Selected to keep them for later. Click an item, then click on the page to place it (hold Shift to place more copies)."), this);
    m_hintLabel->setWordWrap(true);
    QPalette hintPalette = m_hintLabel->palette();
    hintPalette.setColor(QPalette::WindowText, hintPalette.color(QPalette::Disabled, QPalette::WindowText));
    m_hintLabel->setPalette(hintPalette);

    QHBoxLayout* stampsHeaderLayout = new QHBoxLayout();
    stampsHeaderLayout->addWidget(stampsLabel);
    stampsHeaderLayout->addStretch();
    stampsHeaderLayout->addWidget(m_stampsButton);

    QHBoxLayout* sequencesHeaderLayout = new QHBoxLayout();
    sequencesHeaderLayout->addWidget(sequencesLabel);
    sequencesHeaderLayout->addStretch();
    sequencesHeaderLayout->addWidget(m_newSequenceButton);
    sequencesHeaderLayout->addWidget(m_editSequenceButton);

    QHBoxLayout* itemsHeaderLayout = new QHBoxLayout();
    itemsHeaderLayout->addWidget(itemsLabel);
    itemsHeaderLayout->addStretch();

    QHBoxLayout* itemsButtonsLayout = new QHBoxLayout();
    itemsButtonsLayout->addWidget(m_addButton);
    itemsButtonsLayout->addWidget(m_renameButton);
    itemsButtonsLayout->addWidget(m_removeButton);
    itemsButtonsLayout->addStretch();
    itemsButtonsLayout->addWidget(m_moreButton);

    QHBoxLayout* assembliesHeaderLayout = new QHBoxLayout();
    assembliesHeaderLayout->addWidget(m_assembliesLabel);
    assembliesHeaderLayout->addStretch();
    assembliesHeaderLayout->addWidget(m_estimateLibraryButton);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addLayout(stampsHeaderLayout);
    layout->addWidget(m_stampsListWidget, 2);
    layout->addLayout(sequencesHeaderLayout);
    layout->addWidget(m_sequencesListWidget, 2);
    layout->addLayout(itemsHeaderLayout);
    layout->addLayout(itemsButtonsLayout);
    layout->addWidget(m_itemsListWidget, 3);
    layout->addLayout(assembliesHeaderLayout);
    layout->addWidget(m_assembliesListWidget, 2);
    layout->addWidget(m_hintLabel);

    connect(m_stampsButton, &QToolButton::clicked, this, &PDFToolChestWidget::editStamps);
    connect(m_estimateLibraryButton, &QToolButton::clicked, this, [this]() { editEstimateLibrary(); });
    connect(m_assembliesListWidget, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) { editEstimateLibrary(item->data(Qt::UserRole).toString()); });
    connect(m_addButton, &QToolButton::clicked, this, &PDFToolChestWidget::addSelectedMarkups);
    connect(m_renameButton, &QToolButton::clicked, this, &PDFToolChestWidget::onRenameClicked);
    connect(m_removeButton, &QToolButton::clicked, this, &PDFToolChestWidget::onRemoveClicked);
    connect(m_stampsListWidget, &QListWidget::itemClicked, this, &PDFToolChestWidget::onStampClicked);
    connect(m_sequencesListWidget, &QListWidget::itemClicked, this, &PDFToolChestWidget::onSequenceClicked);
    connect(m_sequencesListWidget, &QListWidget::customContextMenuRequested, this, &PDFToolChestWidget::onSequencesContextMenuRequested);
    connect(m_sequencesListWidget, &QListWidget::currentRowChanged, this, &PDFToolChestWidget::updateButtons);
    connect(m_newSequenceButton, &QToolButton::clicked, this, [this]() { editSequence(-1); });
    connect(m_editSequenceButton, &QToolButton::clicked, this, [this]() { editSequence(m_sequencesListWidget->currentRow()); });
    connect(m_placeTool, &pdf::PDFPlaceMarkupTool::markupPlaced, this, &PDFToolChestWidget::onMarkupPlaced);
    connect(m_itemsListWidget, &QListWidget::itemClicked, this, &PDFToolChestWidget::onItemClicked);
    connect(m_itemsListWidget, &QListWidget::currentRowChanged, this, &PDFToolChestWidget::updateButtons);
    connect(m_itemsListWidget, &QListWidget::customContextMenuRequested, this, &PDFToolChestWidget::onItemsContextMenuRequested);

    if (pdf::PDFWidgetAnnotationManager* annotationManager = m_proxy ? m_proxy->getAnnotationManager() : nullptr)
    {
        connect(annotationManager, &pdf::PDFWidgetAnnotationManager::selectionChanged, this, &PDFToolChestWidget::updateButtons);
    }

    m_stamps = pdf::PDFCustomStampLibrary::load(m_stampsFileName);
    m_items = pdf::PDFToolChest::load(m_toolChestFileName);
    m_sequences = pdf::PDFSequenceLibrary::load(m_sequencesFileName);
    updateStampsList();
    updateSequencesList();
    updateItemsList();
    m_estimateLibrary = pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName);
    updateAssembliesList();

    // Each tab of the editor has its own tool chest panel, all of them share the files.
    // Changes made in another tab (or another editor window) are shown here, and each
    // change starts from the current content of the file, so a change of another panel
    // is never overwritten by an old copy.
    m_fileSystemWatcher = new QFileSystemWatcher(this);
    for (const QString& fileName : { getToolChestFileName(), getStampsFileName(), getEstimateLibraryFileName(), getSequencesFileName() })
    {
        const QString directory = QFileInfo(fileName).absolutePath();
        QDir().mkpath(directory);
        if (!m_fileSystemWatcher->directories().contains(directory))
        {
            m_fileSystemWatcher->addPath(directory);
        }
    }
    connect(m_fileSystemWatcher, &QFileSystemWatcher::directoryChanged, this, &PDFToolChestWidget::reloadFromFiles);
}

QString PDFToolChestWidget::getToolChestFileName() const
{
    return m_toolChestFileName.isEmpty() ? pdf::PDFToolChest::getDefaultFileName() : m_toolChestFileName;
}

QString PDFToolChestWidget::getStampsFileName() const
{
    return m_stampsFileName.isEmpty() ? pdf::PDFCustomStampLibrary::getDefaultFileName() : m_stampsFileName;
}

QString PDFToolChestWidget::getEstimateLibraryFileName() const
{
    return m_estimateLibraryFileName.isEmpty() ? pdf::PDFEstimateLibrary::getDefaultFileName() : m_estimateLibraryFileName;
}

QString PDFToolChestWidget::getSequencesFileName() const
{
    return m_sequencesFileName.isEmpty() ? pdf::PDFSequenceLibrary::getDefaultFileName() : m_sequencesFileName;
}

void PDFToolChestWidget::reloadSequences()
{
    pdf::PDFSequences sequences = pdf::PDFSequenceLibrary::load(m_sequencesFileName);
    if (sequences != m_sequences)
    {
        m_sequences = std::move(sequences);
        updateSequencesList();
        if (!m_activeSequenceId.isEmpty() && m_placeTool->isActive())
        {
            m_placeTool->updatePreview();
        }
    }
}

const pdf::PDFSequence* PDFToolChestWidget::findSequence(const QString& id) const
{
    auto it = std::find_if(m_sequences.cbegin(), m_sequences.cend(), [&id](const pdf::PDFSequence& sequence) { return sequence.id == id; });
    return it != m_sequences.cend() ? &*it : nullptr;
}

void PDFToolChestWidget::setSequences(pdf::PDFSequences sequences)
{
    m_sequences = std::move(sequences);
    if (!pdf::PDFSequenceLibrary::save(m_sequences, m_sequencesFileName))
    {
        Q_EMIT m_placeTool->messageDisplayRequest(tr("The numbered tags can't be saved."), 5000);
    }
    updateSequencesList();

    if (!m_activeSequenceId.isEmpty() && m_placeTool->isActive())
    {
        if (findSequence(m_activeSequenceId))
        {
            m_placeTool->updatePreview();
        }
        else if (m_toolManager)
        {
            m_toolManager->setActiveTool(nullptr);
        }
    }
}

QString PDFToolChestWidget::getNextLabel(int index, pdf::PDFInteger pageIndex) const
{
    if (index < 0 || size_t(index) >= m_sequences.size())
    {
        return QString();
    }

    const pdf::PDFSequence& sequence = m_sequences[index];
    return pdf::PDFSequenceLibrary::getLabel(sequence, pdf::PDFSequenceLibrary::getNextNumber(m_document, sequence, pageIndex));
}

bool PDFToolChestWidget::activateSequence(int index)
{
    if (index < 0 || size_t(index) >= m_sequences.size() || !canModifyDocument() || !m_toolManager)
    {
        return false;
    }

    // The sequence is looked up at each click, so a change of its style or of its
    // numbers is used immediately. The next number is found from the tags of the
    // document, so an undo or a deleted tag is taken into account.
    const QString id = m_sequences[index].id;
    auto creator = [this, id](pdf::PDFDocumentBuilder* builder, pdf::PDFObjectReference page, pdf::PDFInteger pageIndex, QPointF center) -> std::vector<pdf::PDFObjectReference>
    {
        const pdf::PDFSequence* sequence = findSequence(id);
        if (!sequence)
        {
            return { };
        }

        int rotation = 0;
        if (const pdf::PDFPage* pdfPage = m_document ? m_document->getCatalog()->getPage(pageIndex) : nullptr)
        {
            rotation = int(pdf::getPageRotationCombined(pdfPage->getPageRotation(), m_proxy ? m_proxy->getPageRotation() : pdf::PageRotation::None)) * 90;
        }

        const pdf::PDFInteger number = pdf::PDFSequenceLibrary::getNextNumber(m_document, *sequence, pageIndex);
        const pdf::PDFObjectReference annotation = pdf::PDFSequenceLibrary::createAnnotation(builder, page, center, *sequence, number, pdf::PDFAuthorSettings::getAuthorName(), rotation);
        return annotation.isValid() ? std::vector<pdf::PDFObjectReference>{ annotation } : std::vector<pdf::PDFObjectReference>();
    };

    auto previewProvider = [this, id](pdf::PDFInteger pageIndex) -> pdf::PDFPlaceMarkupTool::Preview
    {
        pdf::PDFPlaceMarkupTool::Preview preview;
        if (const pdf::PDFSequence* sequence = findSequence(id))
        {
            const QString label = pdf::PDFSequenceLibrary::getLabel(*sequence, pdf::PDFSequenceLibrary::getNextNumber(m_document, *sequence, pageIndex));
            preview.name = label;
            preview.image = pdf::PDFSequenceLibrary::renderPreview(*sequence, label, 4.0);
            preview.size = pdf::PDFSequenceLibrary::getSize(*sequence, label);
        }
        return preview;
    };

    m_activeSequenceId = id;
    m_placeTool->setRepeatedMarkup(m_sequences[index].name, creator, previewProvider);
    m_toolManager->setActiveTool(nullptr);
    m_toolManager->setActiveTool(m_placeTool);
    return true;
}

bool PDFToolChestWidget::editSequence(int index)
{
    reloadSequences();

    const bool isNew = index < 0 || size_t(index) >= m_sequences.size();
    pdf::PDFSequence sequence;
    if (isNew)
    {
        sequence.id = pdf::PDFSequenceLibrary::createId();
        sequence.name = tr("Tag");
        sequence.prefix = QStringLiteral("T");
    }
    else
    {
        sequence = m_sequences[index];
    }

    PDFSequenceDialog dialog(sequence, this);
    if (dialog.exec() != QDialog::Accepted)
    {
        return false;
    }

    const pdf::PDFSequence editedSequence = dialog.getSequence();
    if (!editedSequence.isValid() || (!isNew && editedSequence == sequence))
    {
        return false;
    }

    // The list can be read again from the file, while the dialog is shown
    pdf::PDFSequences sequences = m_sequences;
    auto it = std::find_if(sequences.cbegin(), sequences.cend(), [&sequence](const pdf::PDFSequence& item) { return item.id == sequence.id; });
    index = it != sequences.cend() ? int(std::distance(sequences.cbegin(), it)) : -1;
    if (index < 0)
    {
        sequences.push_back(editedSequence);
        index = int(sequences.size()) - 1;
    }
    else
    {
        sequences[index] = editedSequence;
    }

    setSequences(std::move(sequences));
    m_sequencesListWidget->setCurrentRow(index);
    return true;
}

void PDFToolChestWidget::removeSequence(int index)
{
    if (index < 0 || size_t(index) >= m_sequences.size())
    {
        return;
    }

    const QString id = m_sequences[index].id;
    reloadSequences();
    auto it = std::find_if(m_sequences.begin(), m_sequences.end(), [&id](const pdf::PDFSequence& sequence) { return sequence.id == id; });
    if (it == m_sequences.end())
    {
        return;
    }

    pdf::PDFSequences sequences = m_sequences;
    sequences.erase(std::next(sequences.begin(), std::distance(m_sequences.begin(), it)));
    setSequences(std::move(sequences));
}

int PDFToolChestWidget::renumberSequence(int index)
{
    if (index < 0 || size_t(index) >= m_sequences.size() || !canModifyDocument() || !m_toolManager)
    {
        return 0;
    }

    pdf::PDFDocumentModifier modifier(m_document);
    const int count = pdf::PDFSequenceLibrary::renumber(modifier.getBuilder(), m_sequences[index]);
    if (count > 0)
    {
        modifier.markAnnotationsChanged();
        if (modifier.finalize())
        {
            Q_EMIT m_toolManager->documentModified(pdf::PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
        }
    }

    return count;
}

void PDFToolChestWidget::updateSequencesList()
{
    const QSize iconSize = m_sequencesListWidget->iconSize() * devicePixelRatioF();
    const int row = m_sequencesListWidget->currentRow();

    QSignalBlocker blocker(m_sequencesListWidget);
    m_sequencesListWidget->clear();
    for (const pdf::PDFSequence& sequence : m_sequences)
    {
        // Icon shows the first tag at the size of the page at 100 % zoom (but at most the icon size)
        const QImage preview = pdf::PDFSequenceLibrary::renderPreview(sequence, pdf::PDFSequenceLibrary::getLabel(sequence, sequence.start), 2.0 * devicePixelRatioF());
        const QImage image = (preview.width() > iconSize.width() || preview.height() > iconSize.height()) ? preview.scaled(iconSize, Qt::KeepAspectRatio, Qt::SmoothTransformation) : preview;
        QPixmap pixmap(iconSize);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.drawImage((iconSize.width() - image.width()) / 2, (iconSize.height() - image.height()) / 2, image);
        painter.end();
        pixmap.setDevicePixelRatio(devicePixelRatioF());

        QListWidgetItem* item = new QListWidgetItem(QIcon(pixmap), sequence.name);
        item->setData(Qt::UserRole, sequence.id);
        m_sequencesListWidget->addItem(item);
    }
    m_sequencesListWidget->setCurrentRow(qMin(row, m_sequencesListWidget->count() - 1));

    updateSequencesText();
    updateButtons();
}

void PDFToolChestWidget::updateSequencesText()
{
    for (int i = 0; i < m_sequencesListWidget->count() && size_t(i) < m_sequences.size(); ++i)
    {
        const pdf::PDFSequence& sequence = m_sequences[i];
        QListWidgetItem* item = m_sequencesListWidget->item(i);

        QString text = sequence.name;
        if (sequence.scope == pdf::PDFSequence::Scope::Page)
        {
            text = tr("%1 - %2... on each sheet").arg(sequence.name, pdf::PDFSequenceLibrary::getLabel(sequence, sequence.start));
        }
        else if (m_document)
        {
            text = tr("%1 - next %2").arg(sequence.name, getNextLabel(i, 0));
        }
        item->setText(text);
        item->setToolTip(tr("Click, then click on the page for each tag - every click places the next number. Press Esc to stop. Right-click to edit or renumber."));
    }
}

void PDFToolChestWidget::onSequenceClicked(QListWidgetItem* item)
{
    if (!activateSequence(m_sequencesListWidget->row(item)) && !canModifyDocument())
    {
        Q_EMIT m_placeTool->messageDisplayRequest(tr("Open a document, into which markups can be added, to place the tags."), 5000);
    }
}

void PDFToolChestWidget::onSequencesContextMenuRequested(const QPoint& pos)
{
    const int row = m_sequencesListWidget->row(m_sequencesListWidget->itemAt(pos));

    QMenu menu(this);
    if (row >= 0)
    {
        m_sequencesListWidget->setCurrentRow(row);
        menu.addAction(tr("Place"), this, [this, row]() { activateSequence(row); })->setEnabled(canModifyDocument());
        menu.addAction(tr("Edit..."), this, [this, row]() { editSequence(row); });
        menu.addAction(tr("Renumber Tags in Document"), this, [this, row]()
        {
            const int count = renumberSequence(row);
            Q_EMIT m_placeTool->messageDisplayRequest(tr("%n tag(s) renumbered.", nullptr, count), 5000);
        })->setEnabled(canModifyDocument());
        menu.addSeparator();
        menu.addAction(tr("Delete"), this, [this, row]()
        {
            if (QMessageBox::question(this, tr("Delete"), tr("Delete the numbered tag '%1' from the tool chest? Tags placed in documents stay.").arg(m_sequences[row].name)) == QMessageBox::Yes)
            {
                removeSequence(row);
            }
        });
        menu.addSeparator();
    }
    menu.addAction(tr("New Numbered Tag..."), this, [this]() { editSequence(-1); });
    menu.exec(m_sequencesListWidget->viewport()->mapToGlobal(pos));
}

void PDFToolChestWidget::onMarkupPlaced()
{
    if (m_activeSequenceId.isEmpty() || !m_placeTool->isRepeated())
    {
        return;
    }

    const pdf::PDFSequence* sequence = findSequence(m_activeSequenceId);
    if (sequence && sequence->scope == pdf::PDFSequence::Scope::Document)
    {
        const QString label = pdf::PDFSequenceLibrary::getLabel(*sequence, pdf::PDFSequenceLibrary::getNextNumber(m_document, *sequence, 0));
        Q_EMIT m_placeTool->messageDisplayRequest(tr("Next tag: %1. Click to place it, press Esc to stop.").arg(label), 10000);
    }
}

void PDFToolChestWidget::reloadEstimateLibrary()
{
    pdf::PDFEstimateLibrary library = pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName);
    if (library != m_estimateLibrary)
    {
        m_estimateLibrary = std::move(library);
        updateAssembliesList();
        Q_EMIT estimateLibraryChanged();
    }
}

void PDFToolChestWidget::setEstimatingEnabled(bool enabled)
{
    m_estimatingEnabled = enabled;
    m_assembliesLabel->setVisible(enabled);
    m_estimateLibraryButton->setVisible(enabled);
    m_assembliesListWidget->setVisible(enabled);
}

void PDFToolChestWidget::updateAssembliesList()
{
    m_assembliesListWidget->clear();

    for (const pdf::PDFAssembly& assembly : m_estimateLibrary.assemblies)
    {
        QListWidgetItem* item = new QListWidgetItem(tr("%1 - %2").arg(assembly.name, pdf::PDFEstimator::formatUnitPrice(m_estimateLibrary, assembly)), m_assembliesListWidget);
        item->setData(Qt::UserRole, assembly.id);

        QStringList toolTip;
        for (const pdf::PDFAssemblyComponent& component : assembly.components)
        {
            if (const pdf::PDFCostItem* costItem = m_estimateLibrary.findItem(component.itemId))
            {
                toolTip << tr("%1 %2 %3 x %4").arg(pdf::PDFMarkupsList::formatValue(component.quantity), costItem->unit, costItem->name, pdf::PDFEstimator::formatCurrency(costItem->unitCost));
            }
        }
        const pdf::PDFReal laborHours = m_estimateLibrary.getLaborHours(assembly);
        if (laborHours > 0.0)
        {
            toolTip << tr("Labor: %1 hr per %2").arg(pdf::PDFMarkupsList::formatValue(laborHours), pdf::PDFEstimator::getAssemblyUnit(assembly));
        }
        item->setToolTip(toolTip.join(QChar('\n')));
    }

    if (m_estimateLibrary.assemblies.empty())
    {
        QListWidgetItem* item = new QListWidgetItem(tr("No assemblies yet - click Edit to add your prices"), m_assembliesListWidget);
        item->setFlags(Qt::NoItemFlags);
    }
}

bool PDFToolChestWidget::setEstimateLibrary(pdf::PDFEstimateLibrary library)
{
    m_estimateLibrary = std::move(library);
    const bool saved = pdf::PDFEstimateLibrary::save(m_estimateLibrary, m_estimateLibraryFileName);
    updateAssembliesList();
    Q_EMIT estimateLibraryChanged();
    return saved;
}

bool PDFToolChestWidget::editEstimateLibrary(const QString& assemblyId)
{
    const QString libraryError = pdf::PDFEstimateLibrary::getFileError(m_estimateLibraryFileName);
    if (!libraryError.isEmpty())
    {
        // An empty library would be edited and written over the prices of the user
        QMessageBox::critical(this, tr("Price Library"), libraryError);
        return false;
    }

    // Start from the current content of the file (it can be changed in another window)
    reloadEstimateLibrary();

    PDFEstimateLibraryDialog dialog(m_estimateLibrary, this);
    if (!assemblyId.isEmpty())
    {
        dialog.selectAssembly(assemblyId);
    }

    if (dialog.exec() != QDialog::Accepted || dialog.getLibrary() == m_estimateLibrary)
    {
        return false;
    }

    if (!setEstimateLibrary(dialog.getLibrary()))
    {
        QMessageBox::critical(this, tr("Price Library"), tr("Can't write the file '%1'.").arg(QDir::toNativeSeparators(getEstimateLibraryFileName())));
    }
    return true;
}

void PDFToolChestWidget::reloadFromFiles()
{
    reloadEstimateLibrary();
    reloadSequences();

    pdf::PDFCustomStamps stamps = pdf::PDFCustomStampLibrary::load(m_stampsFileName);
    if (stamps != m_stamps)
    {
        m_stamps = std::move(stamps);
        updateStampsList();
        Q_EMIT stampsChanged();
    }

    reloadItems();
}

void PDFToolChestWidget::reloadItems()
{
    pdf::PDFToolChestItems items = pdf::PDFToolChest::load(m_toolChestFileName);
    if (pdf::PDFToolChest::toJson(items) != pdf::PDFToolChest::toJson(m_items))
    {
        const int row = m_itemsListWidget->currentRow();
        const QString currentId = (row >= 0 && size_t(row) < m_items.size()) ? m_items[row].id : QString();
        m_items = std::move(items);
        updateItemsList();

        auto it = std::find_if(m_items.begin(), m_items.end(), [&currentId](const pdf::PDFToolChestItem& item) { return item.id == currentId; });
        m_itemsListWidget->setCurrentRow(it != m_items.end() ? int(std::distance(m_items.begin(), it)) : -1);
    }
}

int PDFToolChestWidget::reloadAndFindItem(int index)
{
    if (index < 0 || size_t(index) >= m_items.size())
    {
        return -1;
    }

    const QString id = m_items[index].id;
    reloadItems();
    return findItem(id);
}

int PDFToolChestWidget::findItem(const QString& id) const
{
    auto it = std::find_if(m_items.cbegin(), m_items.cend(), [&id](const pdf::PDFToolChestItem& item) { return item.id == id; });
    return it != m_items.cend() ? int(std::distance(m_items.cbegin(), it)) : -1;
}

PDFToolChestWidget::~PDFToolChestWidget() = default;

void PDFToolChestWidget::setDocument(const pdf::PDFModifiedDocument& document)
{
    m_document = document.getDocument();
    updateSequencesText();
    updateButtons();

    // Next number of the tag being placed depends on the tags of the document
    if (!m_activeSequenceId.isEmpty() && m_placeTool->isRepeated())
    {
        m_placeTool->updatePreview();
    }
}

void PDFToolChestWidget::setStamps(pdf::PDFCustomStamps stamps)
{
    m_stamps = std::move(stamps);
    if (!pdf::PDFCustomStampLibrary::save(m_stamps, m_stampsFileName))
    {
        Q_EMIT m_placeTool->messageDisplayRequest(tr("The stamps can't be saved."), 5000);
    }
    updateStampsList();
    Q_EMIT stampsChanged();
}

bool PDFToolChestWidget::addMarkups(const std::vector<pdf::PDFObjectReference>& annotations, const QString& name)
{
    pdf::PDFToolChestItem item = pdf::PDFToolChest::createItem(m_document, annotations, name);
    if (!item.isValid())
    {
        return false;
    }

    reloadItems();
    m_items.push_back(std::move(item));
    saveItems();
    updateItemsList();
    m_itemsListWidget->setCurrentRow(int(m_items.size()) - 1);
    return true;
}

bool PDFToolChestWidget::addSelectedMarkups()
{
    pdf::PDFWidgetAnnotationManager* annotationManager = m_proxy ? m_proxy->getAnnotationManager() : nullptr;
    const std::vector<pdf::PDFObjectReference> annotations = annotationManager ? annotationManager->getSelectedAnnotations() : std::vector<pdf::PDFObjectReference>();
    if (annotations.empty())
    {
        Q_EMIT m_placeTool->messageDisplayRequest(tr("Select the markups to save in the tool chest first."), 5000);
        return false;
    }

    if (!addMarkups(annotations))
    {
        Q_EMIT m_placeTool->messageDisplayRequest(tr("The selected markups can't be saved in the tool chest."), 5000);
        return false;
    }

    Q_EMIT m_placeTool->messageDisplayRequest(tr("'%1' has been saved in the tool chest.").arg(m_items.back().name), 5000);
    return true;
}

void PDFToolChestWidget::renameItem(int index, const QString& name)
{
    if (name.trimmed().isEmpty())
    {
        return;
    }

    index = reloadAndFindItem(index);
    if (index < 0)
    {
        return;
    }

    m_items[index].name = name.trimmed();
    saveItems();
    updateItemsList();
    m_itemsListWidget->setCurrentRow(index);
}

void PDFToolChestWidget::removeItem(int index)
{
    index = reloadAndFindItem(index);
    if (index < 0)
    {
        return;
    }

    m_items.erase(std::next(m_items.begin(), index));
    saveItems();
    updateItemsList();
    m_itemsListWidget->setCurrentRow(qMin(index, int(m_items.size()) - 1));
}

void PDFToolChestWidget::moveItem(int index, int direction)
{
    index = reloadAndFindItem(index);
    const int newIndex = index + direction;
    if (index < 0 || newIndex < 0 || size_t(index) >= m_items.size() || size_t(newIndex) >= m_items.size())
    {
        return;
    }

    std::swap(m_items[index], m_items[newIndex]);
    saveItems();
    updateItemsList();
    m_itemsListWidget->setCurrentRow(newIndex);
}

int PDFToolChestWidget::importItems(const QString& fileName)
{
    QFile file(fileName);
    if (!file.open(QFile::ReadOnly))
    {
        return -1;
    }

    m_lastSkippedTools.clear();
    const QByteArray data = file.readAll();

    bool ok = false;
    pdf::PDFToolChestItems items;
    if (pdf::PDFBluebeam::isToolSet(data))
    {
        pdf::PDFBluebeam::ToolSet toolSet = pdf::PDFBluebeam::readToolSet(data, &ok);
        items = std::move(toolSet.items);
        m_lastSkippedTools = toolSet.skippedTools;
    }
    else
    {
        items = pdf::PDFToolChest::fromJson(data, &ok);
    }

    if (!ok)
    {
        return -1;
    }

    reloadItems();
    int count = 0;
    for (pdf::PDFToolChestItem& item : items)
    {
        // Items, which are already in the tool chest, are not added again
        auto it = std::find_if(m_items.begin(), m_items.end(), [&item](const pdf::PDFToolChestItem& existingItem) { return existingItem.id == item.id; });
        if (it == m_items.end())
        {
            m_items.push_back(std::move(item));
            ++count;
        }
    }

    saveItems();
    updateItemsList();
    return count;
}

bool PDFToolChestWidget::exportItems(const QString& fileName) const
{
    return pdf::PDFToolChest::save(m_items, fileName);
}

QImage PDFToolChestWidget::renderStampPreview(const pdf::PDFCustomStamp& stamp, pdf::PDFReal scale) const
{
    return pdf::PDFCustomStampLibrary::renderPreview(stamp, pdf::PDFAuthorSettings::getAuthorName(), QDateTime::currentDateTime(), scale);
}

bool PDFToolChestWidget::activateStamp(int index)
{
    if (index < 0 || size_t(index) >= m_stamps.size() || !canModifyDocument() || !m_toolManager)
    {
        return false;
    }

    const pdf::PDFCustomStamp stamp = m_stamps[index];
    const QSizeF size = pdf::PDFCustomStampLibrary::getSize(stamp, pdf::PDFAuthorSettings::getAuthorName(), QDateTime::currentDateTime());
    auto creator = [this, stamp](pdf::PDFDocumentBuilder* builder, pdf::PDFObjectReference page, pdf::PDFInteger pageIndex, QPointF center) -> std::vector<pdf::PDFObjectReference>
    {
        int rotation = 0;
        if (const pdf::PDFPage* pdfPage = m_document ? m_document->getCatalog()->getPage(pageIndex) : nullptr)
        {
            rotation = int(pdf::getPageRotationCombined(pdfPage->getPageRotation(), m_proxy ? m_proxy->getPageRotation() : pdf::PageRotation::None)) * 90;
        }

        const pdf::PDFObjectReference annotation = pdf::PDFCustomStampLibrary::createAnnotation(builder, page, center, stamp, pdf::PDFAuthorSettings::getAuthorName(), QDateTime::currentDateTime(), rotation);
        return annotation.isValid() ? std::vector<pdf::PDFObjectReference>{ annotation } : std::vector<pdf::PDFObjectReference>();
    };

    m_activeSequenceId.clear();
    m_placeTool->setMarkup(stamp.name, creator, renderStampPreview(stamp, 2.0), size, true);
    m_toolManager->setActiveTool(nullptr);
    m_toolManager->setActiveTool(m_placeTool);
    return true;
}

bool PDFToolChestWidget::activateItem(int index)
{
    if (index < 0 || size_t(index) >= m_items.size() || !canModifyDocument() || !m_toolManager)
    {
        return false;
    }

    const pdf::PDFToolChestItem item = m_items[index];
    const QRectF boundingRectangle = pdf::PDFToolChest::getBoundingRectangle(item);
    if (!boundingRectangle.isValid())
    {
        return false;
    }

    auto creator = [this, item](pdf::PDFDocumentBuilder* builder, pdf::PDFObjectReference page, pdf::PDFInteger pageIndex, QPointF center) -> std::vector<pdf::PDFObjectReference>
    {
        const std::vector<pdf::PDFObjectReference> annotations = pdf::PDFToolChest::placeItem(builder, page, center, item, pdf::PDFAuthorSettings::getAuthorName());

        bool isScaleMissing = false;
        for (const pdf::PDFObjectReference& reference : annotations)
        {
            const pdf::PDFAnnotationPtr annotation = pdf::PDFAnnotation::parse(builder->getStorage(), reference);
            if (pdf::PDFAnnotationManipulator::isScaledMeasurement(annotation.data()))
            {
                const pdf::PDFObject measure = m_measureProvider ? m_measureProvider(pageIndex, annotation->getRectangle().center()) : pdf::PDFObject();
                isScaleMissing = !pdf::PDFAnnotationManipulator::setMeasure(builder, reference, measure) || isScaleMissing;
            }
        }

        if (isScaleMissing)
        {
            Q_EMIT statusMessageRequested(tr("This sheet has no scale. '%1' is measured by the scale, with which it was saved to the tool chest.").arg(item.name), 15000);
        }
        return annotations;
    };

    // Preview at 2 pixels per point, but not larger than 1500 pixels
    const pdf::PDFReal maximalSize = qMax(boundingRectangle.width(), boundingRectangle.height());
    const pdf::PDFReal scale = qMin(2.0, 1500.0 / qMax(maximalSize, 1.0));
    const QSize previewSize = (boundingRectangle.size() * scale).toSize().expandedTo(QSize(1, 1));

    // The preview has a margin around the annotations (see PDFToolChest::renderItem)
    const pdf::PDFReal margin = qMax(2.0, maximalSize * 0.04);
    const QSizeF size = boundingRectangle.size() + QSizeF(2.0 * margin, 2.0 * margin);

    m_activeSequenceId.clear();
    m_placeTool->setMarkup(item.name, creator, pdf::PDFToolChest::renderItem(item, previewSize), size);
    m_toolManager->setActiveTool(nullptr);
    m_toolManager->setActiveTool(m_placeTool);
    return true;
}

bool PDFToolChestWidget::editStamps()
{
    reloadFromFiles();
    PDFCustomStampDialog dialog(m_stamps, this);
    dialog.setCurrentIndex(m_stampsListWidget->currentRow() >= 0 ? m_stampsListWidget->currentRow() : (m_stamps.empty() ? -1 : 0));
    if (dialog.exec() != QDialog::Accepted || dialog.getStamps() == m_stamps)
    {
        return false;
    }

    setStamps(dialog.getStamps());
    return true;
}

bool PDFToolChestWidget::canModifyDocument() const
{
    return m_document && m_document->getStorage().getSecurityHandler()->isAllowed(pdf::PDFSecurityHandler::Permission::ModifyInteractiveItems);
}

QList<QAction*> PDFToolChestWidget::createStampActions(QObject* parent)
{
    QList<QAction*> actions;
    const QSize iconSize(64, 32);
    for (int i = 0; i < int(m_stamps.size()); ++i)
    {
        const pdf::PDFCustomStamp& stamp = m_stamps[i];
        const QImage image = renderStampPreview(stamp, 1.0).scaled(iconSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QAction* action = new QAction(QIcon(QPixmap::fromImage(image)), stamp.name, parent);
        action->setObjectName(QStringLiteral("actionCustomStamp_%1").arg(stamp.id));
        action->setEnabled(canModifyDocument());
        connect(action, &QAction::triggered, this, [this, i]() { activateStamp(i); });
        actions.push_back(action);
    }
    return actions;
}

void PDFToolChestWidget::updateStampsList()
{
    const QSize iconSize = m_stampsListWidget->iconSize() * devicePixelRatioF();

    m_stampsListWidget->clear();
    for (const pdf::PDFCustomStamp& stamp : m_stamps)
    {
        const QImage image = renderStampPreview(stamp, 2.0).scaled(iconSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QPixmap pixmap(iconSize);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.drawImage((iconSize.width() - image.width()) / 2, (iconSize.height() - image.height()) / 2, image);
        painter.end();
        pixmap.setDevicePixelRatio(devicePixelRatioF());

        QListWidgetItem* item = new QListWidgetItem(QIcon(pixmap), stamp.name);
        item->setToolTip(tr("Click, then click on the page to place the stamp '%1'").arg(stamp.name));
        m_stampsListWidget->addItem(item);
    }

    updateButtons();
}

void PDFToolChestWidget::updateItemsList()
{
    const QSize iconSize = m_itemsListWidget->iconSize() * devicePixelRatioF();
    const int row = m_itemsListWidget->currentRow();

    QSignalBlocker blocker(m_itemsListWidget);
    m_itemsListWidget->clear();
    for (const pdf::PDFToolChestItem& toolChestItem : m_items)
    {
        const QImage image = pdf::PDFToolChest::renderItem(toolChestItem, iconSize);
        QPixmap pixmap(iconSize);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.drawImage((iconSize.width() - image.width()) / 2, (iconSize.height() - image.height()) / 2, image);
        painter.end();
        pixmap.setDevicePixelRatio(devicePixelRatioF());

        QListWidgetItem* item = new QListWidgetItem(QIcon(pixmap), toolChestItem.name);
        item->setToolTip(tr("Click, then click on the page to place '%1'").arg(toolChestItem.name));
        m_itemsListWidget->addItem(item);
    }
    m_itemsListWidget->setCurrentRow(qMin(row, m_itemsListWidget->count() - 1));

    updateButtons();
}

void PDFToolChestWidget::updateButtons()
{
    pdf::PDFWidgetAnnotationManager* annotationManager = m_proxy ? m_proxy->getAnnotationManager() : nullptr;
    const bool hasSelection = annotationManager && !annotationManager->getSelectedAnnotations().empty();
    const bool hasCurrentItem = m_itemsListWidget->currentRow() >= 0;

    m_addButton->setEnabled(m_document && hasSelection);
    m_renameButton->setEnabled(hasCurrentItem);
    m_removeButton->setEnabled(hasCurrentItem);
    m_editSequenceButton->setEnabled(m_sequencesListWidget->currentRow() >= 0);
    m_hintLabel->setVisible(m_items.empty());
}

void PDFToolChestWidget::saveItems()
{
    if (!pdf::PDFToolChest::save(m_items, m_toolChestFileName))
    {
        Q_EMIT m_placeTool->messageDisplayRequest(tr("The tool chest can't be saved."), 5000);
    }
}

void PDFToolChestWidget::onStampClicked(QListWidgetItem* item)
{
    if (!activateStamp(m_stampsListWidget->row(item)) && !canModifyDocument())
    {
        Q_EMIT m_placeTool->messageDisplayRequest(tr("Open a document, into which markups can be added, to place the stamp."), 5000);
    }
}

void PDFToolChestWidget::onItemClicked(QListWidgetItem* item)
{
    if (!activateItem(m_itemsListWidget->row(item)) && !canModifyDocument())
    {
        Q_EMIT m_placeTool->messageDisplayRequest(tr("Open a document, into which markups can be added, to place the markup."), 5000);
    }
}

void PDFToolChestWidget::onItemsContextMenuRequested(const QPoint& pos)
{
    const int row = m_itemsListWidget->row(m_itemsListWidget->itemAt(pos));

    QMenu menu(this);
    if (row >= 0)
    {
        m_itemsListWidget->setCurrentRow(row);
        menu.addAction(tr("Place"), this, [this, row]() { activateItem(row); })->setEnabled(canModifyDocument());
        menu.addAction(tr("Rename..."), this, &PDFToolChestWidget::onRenameClicked);
        menu.addAction(tr("Move Up"), this, [this, row]() { moveItem(row, -1); })->setEnabled(row > 0);
        menu.addAction(tr("Move Down"), this, [this, row]() { moveItem(row, +1); })->setEnabled(row + 1 < int(m_items.size()));
        menu.addSeparator();
        menu.addAction(tr("Delete"), this, &PDFToolChestWidget::onRemoveClicked);
        menu.addSeparator();
    }
    menu.addAction(tr("Add Selected Markups"), this, &PDFToolChestWidget::addSelectedMarkups)->setEnabled(m_addButton->isEnabled());
    menu.exec(m_itemsListWidget->viewport()->mapToGlobal(pos));
}

void PDFToolChestWidget::onRenameClicked()
{
    const int row = m_itemsListWidget->currentRow();
    if (row < 0 || size_t(row) >= m_items.size())
    {
        return;
    }

    bool ok = false;
    const QString id = m_items[row].id;
    const QString name = QInputDialog::getText(this, tr("Rename"), tr("Name"), QLineEdit::Normal, m_items[row].name, &ok);
    if (ok)
    {
        // The list can be read again from the file, while the dialog is shown
        renameItem(findItem(id), name);
    }
}

void PDFToolChestWidget::onRemoveClicked()
{
    const int row = m_itemsListWidget->currentRow();
    if (row < 0 || size_t(row) >= m_items.size())
    {
        return;
    }

    const QString id = m_items[row].id;
    if (QMessageBox::question(this, tr("Delete"), tr("Delete '%1' from the tool chest?").arg(m_items[row].name)) == QMessageBox::Yes)
    {
        removeItem(findItem(id));
    }
}

void PDFToolChestWidget::onImportClicked()
{
    const QString fileName = QFileDialog::getOpenFileName(this, tr("Import Tool Chest"), QString(), tr("Tool chests (*.json *.btx);;Tool chest (*.json);;Bluebeam tool set (*.btx)"));
    importWithMessages(fileName);
}

void PDFToolChestWidget::onImportBluebeamClicked()
{
    const QString fileName = QFileDialog::getOpenFileName(this, tr("Import Bluebeam Tool Set"), QString(), tr("Bluebeam tool set (*.btx)"));
    importWithMessages(fileName);
}

void PDFToolChestWidget::importWithMessages(const QString& fileName)
{
    if (fileName.isEmpty())
    {
        return;
    }

    const int count = importItems(fileName);
    if (count < 0)
    {
        QMessageBox::critical(this, tr("Error"), tr("The file '%1' is neither a tool chest nor a Bluebeam tool set.").arg(fileName));
        return;
    }

    if (!m_lastSkippedTools.isEmpty())
    {
        const int maximumNames = 10;
        QStringList names = m_lastSkippedTools.mid(0, maximumNames);
        if (m_lastSkippedTools.size() > maximumNames)
        {
            names << tr("... and %1 more").arg(m_lastSkippedTools.size() - maximumNames);
        }
        QMessageBox::warning(this, tr("Import Bluebeam Tool Set"), tr("%1 tools were added to the tool chest. These tools could not be read:\n\n%2").arg(count).arg(names.join(QChar('\n'))));
    }
}

void PDFToolChestWidget::onExportClicked()
{
    const QString fileName = QFileDialog::getSaveFileName(this, tr("Export Tool Chest"), QStringLiteral("toolchest.json"), tr("Tool chest (*.json)"));
    if (!fileName.isEmpty() && !exportItems(fileName))
    {
        QMessageBox::critical(this, tr("Error"), tr("The file '%1' can't be written.").arg(fileName));
    }
}

}   // namespace pdfviewer
