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

#include "pdftakeofftemplatedialog.h"
#include "pdfwidgetutils.h"

#include <QBoxLayout>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTreeWidget>

#include <functional>
#include <map>

namespace pdfviewer
{

PDFTakeoffTemplatesDialog::PDFTakeoffTemplatesDialog(const pdf::PDFTakeoffItemLibrary& takeoffItems,
                                                     const pdf::PDFEstimateLibrary& priceLibrary,
                                                     const QString& userDirectory,
                                                     QWidget* parent) :
    BaseClass(parent),
    m_takeoffItems(takeoffItems),
    m_priceLibrary(priceLibrary),
    m_userDirectory(userDirectory.isEmpty() ? pdf::PDFTakeoffTemplateManager::getUserTemplateDirectory() : userDirectory),
    m_listWidget(new QListWidget(this)),
    m_descriptionLabel(new QLabel(this)),
    m_contentsTree(new QTreeWidget(this)),
    m_updateCheckBox(new QCheckBox(tr("Update the items, assemblies and prices, which are already in my library"), this)),
    m_loadButton(nullptr),
    m_exportButton(nullptr),
    m_removeButton(nullptr)
{
    setWindowTitle(tr("Takeoff Templates"));

    m_listWidget->setObjectName("takeoffTemplatesList");
    m_descriptionLabel->setObjectName("takeoffTemplateDescription");
    m_descriptionLabel->setWordWrap(true);
    m_descriptionLabel->setTextFormat(Qt::PlainText);
    m_descriptionLabel->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_contentsTree->setObjectName("takeoffTemplateContents");
    m_contentsTree->setHeaderLabels({ tr("Item"), tr("Kind"), tr("Assembly") });
    m_contentsTree->setRootIsDecorated(true);
    m_contentsTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_updateCheckBox->setObjectName("takeoffTemplateUpdateCheckBox");
    m_updateCheckBox->setToolTip(tr("Without it, the items and prices of your library stay as they are and only the missing ones are added"));

    QLabel* listLabel = new QLabel(tr("Starter libraries and your job templates:"), this);

    QWidget* detailsWidget = new QWidget(this);
    QVBoxLayout* detailsLayout = new QVBoxLayout(detailsWidget);
    detailsLayout->setContentsMargins(0, 0, 0, 0);
    detailsLayout->addWidget(m_descriptionLabel);
    detailsLayout->addWidget(m_contentsTree, 1);

    QWidget* listWidget = new QWidget(this);
    QVBoxLayout* listLayout = new QVBoxLayout(listWidget);
    listLayout->setContentsMargins(0, 0, 0, 0);
    listLayout->addWidget(listLabel);
    listLayout->addWidget(m_listWidget, 1);

    QSplitter* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(listWidget);
    splitter->addWidget(detailsWidget);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 2);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_loadButton = buttonBox->addButton(tr("Load into My Library"), QDialogButtonBox::AcceptRole);
    m_loadButton->setObjectName("takeoffTemplateLoadButton");
    m_loadButton->setDefault(true);
    QPushButton* openButton = buttonBox->addButton(tr("Open File..."), QDialogButtonBox::ActionRole);
    openButton->setObjectName("takeoffTemplateOpenButton");
    QPushButton* saveButton = buttonBox->addButton(tr("Save My Library as Template..."), QDialogButtonBox::ActionRole);
    saveButton->setObjectName("takeoffTemplateSaveButton");
    m_exportButton = buttonBox->addButton(tr("Export..."), QDialogButtonBox::ActionRole);
    m_exportButton->setObjectName("takeoffTemplateExportButton");
    m_removeButton = buttonBox->addButton(tr("Remove"), QDialogButtonBox::ActionRole);
    m_removeButton->setObjectName("takeoffTemplateRemoveButton");

    connect(buttonBox, &QDialogButtonBox::accepted, this, &PDFTakeoffTemplatesDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &PDFTakeoffTemplatesDialog::reject);
    connect(openButton, &QPushButton::clicked, this, [this]()
    {
        const QString fileName = QFileDialog::getOpenFileName(this, tr("Open Takeoff Template"), QString(), tr("Takeoff templates (*.%1)").arg(QLatin1String(pdf::PDFTakeoffTemplateManager::FILE_EXTENSION)));
        if (!fileName.isEmpty() && !openTemplateFile(fileName))
        {
            QMessageBox::warning(this, tr("Open Takeoff Template"), tr("The file %1 is not a takeoff template.").arg(QFileInfo(fileName).fileName()));
        }
    });
    connect(saveButton, &QPushButton::clicked, this, &PDFTakeoffTemplatesDialog::saveLibraryAsTemplate);
    connect(m_exportButton, &QPushButton::clicked, this, [this]()
    {
        const int index = getCurrentIndex();
        if (index < 0)
        {
            return;
        }

        const pdf::PDFTakeoffTemplate& takeoffTemplate = m_templates[index];
        const QString suggestedName = QFileInfo(pdf::PDFTakeoffTemplateManager::getUserTemplateFileName(takeoffTemplate.name, m_userDirectory)).fileName();
        const QString fileName = QFileDialog::getSaveFileName(this, tr("Export Takeoff Template"), suggestedName, tr("Takeoff templates (*.%1)").arg(QLatin1String(pdf::PDFTakeoffTemplateManager::FILE_EXTENSION)));
        if (!fileName.isEmpty() && !pdf::PDFTakeoffTemplate::save(takeoffTemplate, fileName))
        {
            QMessageBox::warning(this, tr("Export Takeoff Template"), tr("The file %1 can't be written.").arg(QFileInfo(fileName).fileName()));
        }
    });
    connect(m_removeButton, &QPushButton::clicked, this, [this]()
    {
        const int index = getCurrentIndex();
        if (index >= 0 && QMessageBox::question(this, tr("Remove Takeoff Template"), tr("Remove the template '%1'? Your libraries are not changed.").arg(m_templates[index].name)) == QMessageBox::Yes)
        {
            removeTemplate(index);
        }
    });
    connect(m_listWidget, &QListWidget::currentRowChanged, this, &PDFTakeoffTemplatesDialog::updateDetails);
    connect(m_listWidget, &QListWidget::itemDoubleClicked, this, &PDFTakeoffTemplatesDialog::accept);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addWidget(splitter, 1);
    layout->addWidget(m_updateCheckBox);
    layout->addWidget(buttonBox);

    reloadTemplates();
    setCurrentTemplate(0);

    resize(pdf::PDFWidgetUtils::scaleDPI_x(this, 860), pdf::PDFWidgetUtils::scaleDPI_y(this, 520));
    pdf::PDFWidgetUtils::style(this);
}

PDFTakeoffTemplatesDialog::~PDFTakeoffTemplatesDialog()
{

}

bool PDFTakeoffTemplatesDialog::isUpdate() const
{
    return m_updateCheckBox->isChecked();
}

void PDFTakeoffTemplatesDialog::setCurrentTemplate(int index)
{
    if (index >= 0 && index < m_listWidget->count())
    {
        m_listWidget->setCurrentRow(index);
    }
    updateDetails();
}

bool PDFTakeoffTemplatesDialog::openTemplateFile(const QString& fileName)
{
    bool ok = false;
    pdf::PDFTakeoffTemplate takeoffTemplate = pdf::PDFTakeoffTemplate::load(fileName, &ok);
    if (!ok)
    {
        return false;
    }

    // A file opened again replaces its previous version
    const QString absolutePath = QFileInfo(fileName).absoluteFilePath();
    std::erase_if(m_openedTemplates, [&absolutePath](const pdf::PDFTakeoffTemplate& item) { return QFileInfo(item.fileName).absoluteFilePath() == absolutePath; });
    m_openedTemplates.push_back(std::move(takeoffTemplate));
    reloadTemplates();

    for (int i = 0; i < int(m_templates.size()); ++i)
    {
        if (!m_templates[i].builtIn && QFileInfo(m_templates[i].fileName).absoluteFilePath() == absolutePath)
        {
            setCurrentTemplate(i);
            break;
        }
    }
    return true;
}

bool PDFTakeoffTemplatesDialog::saveLibraryAsTemplate()
{
    if (m_takeoffItems.items.empty() && m_priceLibrary.isEmpty())
    {
        QMessageBox::information(this, tr("Save as Template"), tr("Your libraries have no takeoff items and no assemblies to save."));
        return false;
    }

    PDFSaveTakeoffTemplateDialog dialog(m_takeoffItems, this);
    if (dialog.exec() != QDialog::Accepted)
    {
        return false;
    }

    const QString fileName = pdf::PDFTakeoffTemplateManager::getUserTemplateFileName(dialog.getName(), m_userDirectory);
    if (QFile::exists(fileName) &&
        QMessageBox::question(this, tr("Save as Template"), tr("The template '%1' exists. Replace it?").arg(dialog.getName())) != QMessageBox::Yes)
    {
        return false;
    }

    const pdf::PDFTakeoffTemplate takeoffTemplate = pdf::PDFTakeoffTemplateManager::createTemplate(dialog.getName(), dialog.getDescription(), m_takeoffItems, m_priceLibrary, dialog.getFolders());
    if (!pdf::PDFTakeoffTemplate::save(takeoffTemplate, fileName))
    {
        QMessageBox::warning(this, tr("Save as Template"), tr("The file %1 can't be written.").arg(QFileInfo(fileName).fileName()));
        return false;
    }

    reloadTemplates();
    const QString absolutePath = QFileInfo(fileName).absoluteFilePath();
    for (int i = 0; i < int(m_templates.size()); ++i)
    {
        if (!m_templates[i].builtIn && QFileInfo(m_templates[i].fileName).absoluteFilePath() == absolutePath)
        {
            setCurrentTemplate(i);
            break;
        }
    }
    return true;
}

bool PDFTakeoffTemplatesDialog::removeTemplate(int index)
{
    if (index < 0 || index >= int(m_templates.size()) || m_templates[index].builtIn)
    {
        return false;
    }

    const QString absolutePath = QFileInfo(m_templates[index].fileName).absoluteFilePath();
    const bool isOpened = std::any_of(m_openedTemplates.cbegin(), m_openedTemplates.cend(), [&absolutePath](const pdf::PDFTakeoffTemplate& item) { return QFileInfo(item.fileName).absoluteFilePath() == absolutePath; });
    if (isOpened)
    {
        // A template opened from another file is only taken off the list, its file stays
        std::erase_if(m_openedTemplates, [&absolutePath](const pdf::PDFTakeoffTemplate& item) { return QFileInfo(item.fileName).absoluteFilePath() == absolutePath; });
    }
    else if (!QFile::remove(absolutePath))
    {
        return false;
    }

    reloadTemplates();
    setCurrentTemplate(qMin(index, m_listWidget->count() - 1));
    return true;
}

void PDFTakeoffTemplatesDialog::reloadTemplates()
{
    m_templates = pdf::PDFTakeoffTemplateManager::getBuiltInTemplates();
    pdf::PDFTakeoffTemplates userTemplates = pdf::PDFTakeoffTemplateManager::getUserTemplates(m_userDirectory);
    std::move(userTemplates.begin(), userTemplates.end(), std::back_inserter(m_templates));
    for (const pdf::PDFTakeoffTemplate& openedTemplate : m_openedTemplates)
    {
        // A file of the directory of the user is listed only once
        const QString absolutePath = QFileInfo(openedTemplate.fileName).absoluteFilePath();
        if (std::none_of(m_templates.cbegin(), m_templates.cend(), [&absolutePath](const pdf::PDFTakeoffTemplate& item) { return !item.builtIn && QFileInfo(item.fileName).absoluteFilePath() == absolutePath; }))
        {
            m_templates.push_back(openedTemplate);
        }
    }

    const int currentRow = m_listWidget->currentRow();
    QSignalBlocker blocker(m_listWidget);
    m_listWidget->clear();
    for (const pdf::PDFTakeoffTemplate& takeoffTemplate : m_templates)
    {
        QListWidgetItem* item = new QListWidgetItem(takeoffTemplate.builtIn ? tr("%1 (built-in)").arg(takeoffTemplate.name) : takeoffTemplate.name, m_listWidget);
        item->setToolTip(takeoffTemplate.builtIn ? tr("Shipped with the application") : QDir::toNativeSeparators(takeoffTemplate.fileName));
    }

    if (currentRow >= 0 && currentRow < m_listWidget->count())
    {
        m_listWidget->setCurrentRow(currentRow);
    }
    updateDetails();
}

void PDFTakeoffTemplatesDialog::accept()
{
    const int index = getCurrentIndex();
    if (index < 0)
    {
        return;
    }

    m_selectedTemplate = m_templates[index];
    BaseClass::accept();
}

void PDFTakeoffTemplatesDialog::updateDetails()
{
    const int index = getCurrentIndex();
    m_loadButton->setEnabled(index >= 0);
    m_exportButton->setEnabled(index >= 0);
    m_removeButton->setEnabled(index >= 0 && !m_templates[index].builtIn);
    m_contentsTree->clear();

    if (index < 0)
    {
        m_descriptionLabel->setText(tr("No templates. Save your library as a template, or open a template file."));
        return;
    }

    const pdf::PDFTakeoffTemplate& takeoffTemplate = m_templates[index];
    const pdf::PDFEstimateLibrary& prices = takeoffTemplate.priceLibrary;
    QString text = takeoffTemplate.description;
    if (!text.isEmpty())
    {
        text += QLatin1String("\n\n");
    }
    text += tr("%1 takeoff items, %2 assemblies, %3 cost items, %4 crews.").arg(takeoffTemplate.takeoffItems.items.size()).arg(prices.assemblies.size()).arg(prices.items.size()).arg(prices.crews.size());
    m_descriptionLabel->setText(text);

    // Items in their folders
    std::map<QString, QTreeWidgetItem*> folderItems;
    std::function<QTreeWidgetItem*(const QString&)> getFolderItem = [&](const QString& folder) -> QTreeWidgetItem*
    {
        if (folder.isEmpty())
        {
            return m_contentsTree->invisibleRootItem();
        }

        auto it = folderItems.find(folder);
        if (it != folderItems.end())
        {
            return it->second;
        }

        const int separator = folder.lastIndexOf(QChar('/'));
        QTreeWidgetItem* parentItem = getFolderItem(separator >= 0 ? folder.left(separator) : QString());
        QTreeWidgetItem* folderItem = new QTreeWidgetItem(parentItem, { separator >= 0 ? folder.mid(separator + 1) : folder });
        folderItem->setExpanded(true);
        folderItems[folder] = folderItem;
        return folderItem;
    };

    for (const QString& folder : takeoffTemplate.takeoffItems.getAllFolders())
    {
        for (const pdf::PDFTakeoffItem* item : takeoffTemplate.takeoffItems.getItemsOfFolder(folder))
        {
            const pdf::PDFAssembly* assembly = item->assemblyId.isEmpty() ? nullptr : prices.findAssembly(item->assemblyId);
            QTreeWidgetItem* treeItem = new QTreeWidgetItem(getFolderItem(folder), { item->name, pdf::PDFTakeoffItems::getKindName(item->kind), assembly ? assembly->name : QString() });
            treeItem->setToolTip(0, item->description);
        }
    }
    for (const pdf::PDFTakeoffItem* item : takeoffTemplate.takeoffItems.getItemsOfFolder(QString()))
    {
        const pdf::PDFAssembly* assembly = item->assemblyId.isEmpty() ? nullptr : prices.findAssembly(item->assemblyId);
        new QTreeWidgetItem(m_contentsTree, { item->name, pdf::PDFTakeoffItems::getKindName(item->kind), assembly ? assembly->name : QString() });
    }
    m_contentsTree->expandAll();
}

int PDFTakeoffTemplatesDialog::getCurrentIndex() const
{
    const int row = m_listWidget->currentRow();
    return (row >= 0 && row < int(m_templates.size())) ? row : -1;
}

PDFSaveTakeoffTemplateDialog::PDFSaveTakeoffTemplateDialog(const pdf::PDFTakeoffItemLibrary& takeoffItems, QWidget* parent) :
    BaseClass(parent),
    m_nameEdit(new QLineEdit(this)),
    m_descriptionEdit(new QPlainTextEdit(this)),
    m_foldersTree(new QTreeWidget(this))
{
    setWindowTitle(tr("Save as Template"));

    m_nameEdit->setObjectName("takeoffTemplateNameEdit");
    m_nameEdit->setPlaceholderText(tr("Parking lot lighting job"));
    m_descriptionEdit->setObjectName("takeoffTemplateDescriptionEdit");
    m_descriptionEdit->setMaximumHeight(pdf::PDFWidgetUtils::scaleDPI_y(this, 70));
    m_foldersTree->setObjectName("takeoffTemplateFoldersTree");
    m_foldersTree->setHeaderHidden(true);
    m_foldersTree->setRootIsDecorated(false);

    for (const QString& folder : takeoffItems.getAllFolders())
    {
        QTreeWidgetItem* item = new QTreeWidgetItem(m_foldersTree, { folder });
        item->setData(0, Qt::UserRole, folder);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(0, Qt::Checked);
    }

    // Checking a folder checks its subfolders, unchecking a subfolder unchecks its parents
    connect(m_foldersTree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* changedItem, int)
    {
        const QString changedFolder = changedItem->data(0, Qt::UserRole).toString();
        const Qt::CheckState state = changedItem->checkState(0);
        QSignalBlocker blocker(m_foldersTree);
        for (int i = 0; i < m_foldersTree->topLevelItemCount(); ++i)
        {
            QTreeWidgetItem* item = m_foldersTree->topLevelItem(i);
            const QString folder = item->data(0, Qt::UserRole).toString();
            if (folder.startsWith(changedFolder + QChar('/')))
            {
                item->setCheckState(0, state);
            }
            else if (state == Qt::Unchecked && changedFolder.startsWith(folder + QChar('/')))
            {
                item->setCheckState(0, Qt::Unchecked);
            }
        }
    });

    QFormLayout* formLayout = new QFormLayout();
    formLayout->addRow(tr("Name:"), m_nameEdit);
    formLayout->addRow(tr("Description:"), m_descriptionEdit);

    QLabel* foldersLabel = new QLabel(tr("Folders of the takeoff items in the template, with their assemblies, cost items and crews (all folders save the whole library):"), this);
    foldersLabel->setWordWrap(true);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &PDFSaveTakeoffTemplateDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &PDFSaveTakeoffTemplateDialog::reject);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addLayout(formLayout);
    layout->addWidget(foldersLabel);
    layout->addWidget(m_foldersTree, 1);
    layout->addWidget(buttonBox);

    m_foldersTree->setVisible(m_foldersTree->topLevelItemCount() > 0);
    foldersLabel->setVisible(m_foldersTree->topLevelItemCount() > 0);

    setMinimumWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, 420));
    pdf::PDFWidgetUtils::style(this);
}

PDFSaveTakeoffTemplateDialog::~PDFSaveTakeoffTemplateDialog()
{

}

QString PDFSaveTakeoffTemplateDialog::getName() const
{
    return m_nameEdit->text().simplified();
}

QString PDFSaveTakeoffTemplateDialog::getDescription() const
{
    return m_descriptionEdit->toPlainText().trimmed();
}

QStringList PDFSaveTakeoffTemplateDialog::getFolders() const
{
    QStringList folders;
    bool allChecked = true;
    for (int i = 0; i < m_foldersTree->topLevelItemCount(); ++i)
    {
        QTreeWidgetItem* item = m_foldersTree->topLevelItem(i);
        if (item->checkState(0) != Qt::Checked)
        {
            allChecked = false;
            continue;
        }

        // A subfolder of a checked folder is in the template with its parent
        const QString folder = item->data(0, Qt::UserRole).toString();
        if (std::none_of(folders.cbegin(), folders.cend(), [&folder](const QString& parent) { return folder.startsWith(parent + QChar('/')); }))
        {
            folders << folder;
        }
    }

    return allChecked ? QStringList() : folders;
}

void PDFSaveTakeoffTemplateDialog::setName(const QString& name)
{
    m_nameEdit->setText(name);
}

void PDFSaveTakeoffTemplateDialog::setDescription(const QString& description)
{
    m_descriptionEdit->setPlainText(description);
}

void PDFSaveTakeoffTemplateDialog::setFolders(const QStringList& folders)
{
    QSignalBlocker blocker(m_foldersTree);
    for (int i = 0; i < m_foldersTree->topLevelItemCount(); ++i)
    {
        QTreeWidgetItem* item = m_foldersTree->topLevelItem(i);
        const QString folder = item->data(0, Qt::UserRole).toString();
        const bool checked = folders.isEmpty() || std::any_of(folders.cbegin(), folders.cend(), [&folder](const QString& parent) { return folder == parent || folder.startsWith(parent + QChar('/')); });
        item->setCheckState(0, checked ? Qt::Checked : Qt::Unchecked);
    }
}

void PDFSaveTakeoffTemplateDialog::accept()
{
    if (getName().isEmpty())
    {
        QMessageBox::warning(this, windowTitle(), tr("Enter the name of the template."));
        m_nameEdit->setFocus();
        return;
    }

    if (m_foldersTree->topLevelItemCount() > 0)
    {
        bool anyChecked = false;
        for (int i = 0; i < m_foldersTree->topLevelItemCount(); ++i)
        {
            anyChecked = anyChecked || m_foldersTree->topLevelItem(i)->checkState(0) == Qt::Checked;
        }

        if (!anyChecked)
        {
            QMessageBox::warning(this, windowTitle(), tr("Check at least one folder."));
            return;
        }
    }

    BaseClass::accept();
}

}   // namespace pdfviewer
