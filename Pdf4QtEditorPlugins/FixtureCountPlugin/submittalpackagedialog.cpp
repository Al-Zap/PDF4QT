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

#include "submittalpackagedialog.h"

#include "pdfdocumentwriter.h"
#include "pdfwidgetutils.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QDirIterator>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProgressDialog>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QApplication>
#include <QDir>
#include <QRegularExpression>

#include <set>

namespace pdfplugin
{

SubmittalPackageDialog::SubmittalPackageDialog(const pdf::PDFSubmittalItems& items, const QString& defaultDirectory, QWidget* parent) :
    QDialog(parent),
    m_defaultDirectory(defaultDirectory),
    m_saveDirectory(defaultDirectory)
{
    setWindowTitle(tr("Submittal Package"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    QHBoxLayout* topLayout = new QHBoxLayout();

    // Project
    QGroupBox* projectGroup = new QGroupBox(tr("Project"), this);
    QFormLayout* projectLayout = new QFormLayout(projectGroup);
    m_titleEdit = new QLineEdit(projectGroup);
    m_titleEdit->setObjectName("titleEdit");
    m_projectNameEdit = new QLineEdit(projectGroup);
    m_projectNameEdit->setObjectName("projectNameEdit");
    m_projectNumberEdit = new QLineEdit(projectGroup);
    m_projectNumberEdit->setObjectName("projectNumberEdit");
    m_submittedToEdit = new QLineEdit(projectGroup);
    m_submittedToEdit->setObjectName("submittedToEdit");
    m_submittedByEdit = new QLineEdit(projectGroup);
    m_submittedByEdit->setObjectName("submittedByEdit");
    m_dateEdit = new QDateEdit(QDate::currentDate(), projectGroup);
    m_dateEdit->setObjectName("dateEdit");
    m_dateEdit->setCalendarPopup(true);
    m_notesEdit = new QPlainTextEdit(projectGroup);
    m_notesEdit->setObjectName("notesEdit");
    m_notesEdit->setTabChangesFocus(true);
    m_notesEdit->setMaximumHeight(pdf::PDFWidgetUtils::scaleDPI_y(this, 70));
    m_notesEdit->setPlaceholderText(tr("Written on the cover page"));
    projectLayout->addRow(tr("Title:"), m_titleEdit);
    projectLayout->addRow(tr("Project name:"), m_projectNameEdit);
    projectLayout->addRow(tr("Project number:"), m_projectNumberEdit);
    projectLayout->addRow(tr("Submitted to:"), m_submittedToEdit);
    projectLayout->addRow(tr("Submitted by:"), m_submittedByEdit);
    projectLayout->addRow(tr("Date:"), m_dateEdit);
    projectLayout->addRow(tr("Notes:"), m_notesEdit);
    topLayout->addWidget(projectGroup, 1);

    // Pages and stamps
    QGroupBox* optionsGroup = new QGroupBox(tr("Pages and Stamps"), this);
    QGridLayout* optionsLayout = new QGridLayout(optionsGroup);
    m_coverPageCheckBox = new QCheckBox(tr("Cover page with the contents"), optionsGroup);
    m_coverPageCheckBox->setObjectName("coverPageCheckBox");
    m_listMissingCheckBox = new QCheckBox(tr("List types without cut sheets on the cover"), optionsGroup);
    m_listMissingCheckBox->setObjectName("listMissingCheckBox");
    m_stampTypeCheckBox = new QCheckBox(tr("Stamp the type:"), optionsGroup);
    m_stampTypeCheckBox->setObjectName("stampTypeCheckBox");
    m_typeStampTextEdit = new QLineEdit(optionsGroup);
    m_typeStampTextEdit->setObjectName("typeStampTextEdit");
    m_typeStampTextEdit->setToolTip(tr("{type} is replaced by the type, {description} by its description"));
    m_typeStampPositionComboBox = new QComboBox(optionsGroup);
    m_typeStampPositionComboBox->setObjectName("typeStampPositionComboBox");
    m_stampProjectCheckBox = new QCheckBox(tr("Stamp the project name"), optionsGroup);
    m_stampProjectCheckBox->setObjectName("stampProjectCheckBox");
    m_projectStampPositionComboBox = new QComboBox(optionsGroup);
    m_projectStampPositionComboBox->setObjectName("projectStampPositionComboBox");
    m_pageNumbersCheckBox = new QCheckBox(tr("Page numbers (Page 1 of N)"), optionsGroup);
    m_pageNumbersCheckBox->setObjectName("pageNumbersCheckBox");
    m_pageNumberPositionComboBox = new QComboBox(optionsGroup);
    m_pageNumberPositionComboBox->setObjectName("pageNumberPositionComboBox");
    m_bookmarksCheckBox = new QCheckBox(tr("Bookmarks of the types"), optionsGroup);
    m_bookmarksCheckBox->setObjectName("bookmarksCheckBox");
    fillPositions(m_typeStampPositionComboBox);
    fillPositions(m_projectStampPositionComboBox);
    fillPositions(m_pageNumberPositionComboBox);

    optionsLayout->addWidget(m_coverPageCheckBox, 0, 0, 1, 3);
    optionsLayout->addWidget(m_listMissingCheckBox, 1, 0, 1, 3);
    optionsLayout->addWidget(m_stampTypeCheckBox, 2, 0);
    optionsLayout->addWidget(m_typeStampTextEdit, 2, 1);
    optionsLayout->addWidget(m_typeStampPositionComboBox, 2, 2);
    optionsLayout->addWidget(m_stampProjectCheckBox, 3, 0, 1, 2);
    optionsLayout->addWidget(m_projectStampPositionComboBox, 3, 2);
    optionsLayout->addWidget(m_pageNumbersCheckBox, 4, 0, 1, 2);
    optionsLayout->addWidget(m_pageNumberPositionComboBox, 4, 2);
    optionsLayout->addWidget(m_bookmarksCheckBox, 5, 0, 1, 3);
    optionsLayout->setRowStretch(6, 1);
    topLayout->addWidget(optionsGroup, 1);
    layout->addLayout(topLayout);

    // Fixture types and their cut sheets
    QGroupBox* itemsGroup = new QGroupBox(tr("Fixture Types and Cut Sheets"), this);
    QVBoxLayout* itemsLayout = new QVBoxLayout(itemsGroup);
    m_itemsTable = new QTableWidget(0, 3, itemsGroup);
    m_itemsTable->setObjectName("itemsTable");
    m_itemsTable->setHorizontalHeaderLabels({ tr("Type"), tr("Description"), tr("Cut Sheets (PDF)") });
    m_itemsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_itemsTable->horizontalHeader()->setStretchLastSection(true);
    m_itemsTable->setColumnWidth(0, pdf::PDFWidgetUtils::scaleDPI_x(this, 70));
    m_itemsTable->setColumnWidth(1, pdf::PDFWidgetUtils::scaleDPI_x(this, 300));
    m_itemsTable->setMinimumSize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(760, 220)));
    m_itemsTable->setToolTip(tr("Double click the cut sheets of a type to attach its PDF files"));
    itemsLayout->addWidget(m_itemsTable, 1);

    QHBoxLayout* itemButtonsLayout = new QHBoxLayout();
    QPushButton* findButton = new QPushButton(tr("Find Cut Sheets in Folder..."), itemsGroup);
    findButton->setObjectName("findButton");
    findButton->setToolTip(tr("Attach the PDF files of a folder, whose names contain the type (\"A1 Lithonia DSX.pdf\", \"Type A1.pdf\"), to the types without cut sheets"));
    QPushButton* attachButton = new QPushButton(tr("Attach Files..."), itemsGroup);
    attachButton->setObjectName("attachButton");
    QPushButton* clearButton = new QPushButton(tr("Clear Files"), itemsGroup);
    clearButton->setObjectName("clearButton");
    QPushButton* addButton = new QPushButton(tr("Add Type"), itemsGroup);
    addButton->setObjectName("addButton");
    QPushButton* removeButton = new QPushButton(tr("Remove"), itemsGroup);
    removeButton->setObjectName("removeButton");
    QPushButton* upButton = new QPushButton(tr("Move Up"), itemsGroup);
    upButton->setObjectName("upButton");
    QPushButton* downButton = new QPushButton(tr("Move Down"), itemsGroup);
    downButton->setObjectName("downButton");
    itemButtonsLayout->addWidget(findButton);
    itemButtonsLayout->addWidget(attachButton);
    itemButtonsLayout->addWidget(clearButton);
    itemButtonsLayout->addStretch(1);
    itemButtonsLayout->addWidget(addButton);
    itemButtonsLayout->addWidget(removeButton);
    itemButtonsLayout->addWidget(upButton);
    itemButtonsLayout->addWidget(downButton);
    itemsLayout->addLayout(itemButtonsLayout);

    m_itemsLabel = new QLabel(itemsGroup);
    m_itemsLabel->setObjectName("itemsLabel");
    m_itemsLabel->setWordWrap(true);
    itemsLayout->addWidget(m_itemsLabel);
    layout->addWidget(itemsGroup, 1);

    m_resultEdit = new QPlainTextEdit(this);
    m_resultEdit->setObjectName("resultEdit");
    m_resultEdit->setReadOnly(true);
    m_resultEdit->setMaximumHeight(pdf::PDFWidgetUtils::scaleDPI_y(this, 70));
    m_resultEdit->setVisible(false);
    layout->addWidget(m_resultEdit);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_buildButton = buttonBox->addButton(tr("Build Package..."), QDialogButtonBox::ActionRole);
    m_buildButton->setObjectName("buildButton");
    m_buildButton->setDefault(true);
    m_openButton = buttonBox->addButton(tr("Open Package"), QDialogButtonBox::ActionRole);
    m_openButton->setObjectName("openButton");
    m_openButton->setEnabled(false);
    layout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_buildButton, &QPushButton::clicked, this, &SubmittalPackageDialog::onBuild);
    connect(m_openButton, &QPushButton::clicked, this, &SubmittalPackageDialog::onOpen);
    connect(findButton, &QPushButton::clicked, this, &SubmittalPackageDialog::onFindInFolder);
    connect(attachButton, &QPushButton::clicked, this, &SubmittalPackageDialog::onAttachFiles);
    connect(clearButton, &QPushButton::clicked, this, &SubmittalPackageDialog::onClearFiles);
    connect(addButton, &QPushButton::clicked, this, &SubmittalPackageDialog::onAddRow);
    connect(removeButton, &QPushButton::clicked, this, &SubmittalPackageDialog::onRemoveRows);
    connect(upButton, &QPushButton::clicked, this, [this]() { onMoveRows(-1); });
    connect(downButton, &QPushButton::clicked, this, [this]() { onMoveRows(+1); });
    connect(m_itemsTable, &QTableWidget::itemChanged, this, &SubmittalPackageDialog::updateUi);
    connect(m_itemsTable, &QTableWidget::cellDoubleClicked, this, [this](int, int column)
    {
        if (column == 2)
        {
            onAttachFiles();
        }
    });
    connect(m_stampTypeCheckBox, &QCheckBox::toggled, this, &SubmittalPackageDialog::updateUi);
    connect(m_stampProjectCheckBox, &QCheckBox::toggled, this, &SubmittalPackageDialog::updateUi);
    connect(m_pageNumbersCheckBox, &QCheckBox::toggled, this, &SubmittalPackageDialog::updateUi);
    connect(m_coverPageCheckBox, &QCheckBox::toggled, this, &SubmittalPackageDialog::updateUi);

    loadSettings();
    setItems(items);
    pdf::PDFWidgetUtils::style(this);
}

SubmittalPackageDialog::~SubmittalPackageDialog()
{
    saveSettings();
}

pdf::PDFSubmittalItems SubmittalPackageDialog::createItems(const FixtureTypes& types)
{
    pdf::PDFSubmittalItems items;
    for (const FixtureType& type : types)
    {
        if (type.isValid())
        {
            pdf::PDFSubmittalItem item;
            item.type = type.name;
            item.description = type.description;
            items.push_back(std::move(item));
        }
    }
    return items;
}

pdf::PDFSubmittalItems SubmittalPackageDialog::getItems() const
{
    pdf::PDFSubmittalItems items;
    for (int row = 0; row < m_itemsTable->rowCount(); ++row)
    {
        pdf::PDFSubmittalItem item;
        item.type = m_itemsTable->item(row, 0) ? m_itemsTable->item(row, 0)->text().simplified() : QString();
        item.description = m_itemsTable->item(row, 1) ? m_itemsTable->item(row, 1)->text().simplified() : QString();
        item.files = getFiles(row);
        if (!item.type.isEmpty() || !item.files.isEmpty())
        {
            items.push_back(std::move(item));
        }
    }
    return items;
}

void SubmittalPackageDialog::setItems(const pdf::PDFSubmittalItems& items)
{
    QSignalBlocker blocker(m_itemsTable);
    m_itemsTable->setRowCount(int(items.size()));
    for (int row = 0; row < int(items.size()); ++row)
    {
        m_itemsTable->setItem(row, 0, new QTableWidgetItem(items[row].type));
        m_itemsTable->setItem(row, 1, new QTableWidgetItem(items[row].description));
        setFilesCell(row, items[row].files);
    }
    blocker.unblock();
    updateUi();
}

pdf::PDFSubmittalSettings SubmittalPackageDialog::getSettings() const
{
    pdf::PDFSubmittalSettings settings;
    if (!m_titleEdit->text().trimmed().isEmpty())
    {
        settings.title = m_titleEdit->text().simplified();
    }
    settings.projectName = m_projectNameEdit->text().simplified();
    settings.projectNumber = m_projectNumberEdit->text().simplified();
    settings.submittedTo = m_submittedToEdit->text().simplified();
    settings.submittedBy = m_submittedByEdit->text().simplified();
    settings.date = m_dateEdit->date();
    settings.notes = m_notesEdit->toPlainText().trimmed();
    settings.coverPage = m_coverPageCheckBox->isChecked();
    settings.listMissingItems = m_listMissingCheckBox->isChecked();
    settings.stampType = m_stampTypeCheckBox->isChecked();
    if (!m_typeStampTextEdit->text().trimmed().isEmpty())
    {
        settings.typeStampText = m_typeStampTextEdit->text().trimmed();
    }
    settings.typeStampPosition = pdf::PDFHeaderFooterSettings::Position(m_typeStampPositionComboBox->currentData().toInt());
    settings.stampProject = m_stampProjectCheckBox->isChecked();
    settings.projectStampPosition = pdf::PDFHeaderFooterSettings::Position(m_projectStampPositionComboBox->currentData().toInt());
    settings.pageNumbers = m_pageNumbersCheckBox->isChecked();
    settings.pageNumberPosition = pdf::PDFHeaderFooterSettings::Position(m_pageNumberPositionComboBox->currentData().toInt());
    settings.bookmarks = m_bookmarksCheckBox->isChecked();
    return settings;
}

void SubmittalPackageDialog::setProjectName(const QString& projectName)
{
    if (m_projectNameEdit->text().trimmed().isEmpty())
    {
        m_projectNameEdit->setText(projectName);
    }
}

void SubmittalPackageDialog::attachFiles(int row, const QStringList& files)
{
    if (row < 0 || row >= m_itemsTable->rowCount())
    {
        return;
    }

    QStringList newFiles = getFiles(row);
    for (const QString& file : files)
    {
        if (!newFiles.contains(file))
        {
            newFiles << file;
        }
    }
    setFilesCell(row, newFiles);
    updateUi();
}

int SubmittalPackageDialog::findCutSheets(const QString& directory)
{
    QStringList files;
    QDirIterator iterator(directory, { QStringLiteral("*.pdf"), QStringLiteral("*.PDF") }, QDir::Files, QDirIterator::Subdirectories);
    while (iterator.hasNext())
    {
        files << iterator.next();
    }
    files.removeDuplicates();

    QStringList types;
    for (int row = 0; row < m_itemsTable->rowCount(); ++row)
    {
        types << (m_itemsTable->item(row, 0) ? m_itemsTable->item(row, 0)->text() : QString());
    }

    int count = 0;
    for (int row = 0; row < m_itemsTable->rowCount(); ++row)
    {
        const QString& type = types[row];
        if (type.trimmed().isEmpty() || !getFiles(row).isEmpty())
        {
            continue;
        }

        const QStringList typeFiles = pdf::PDFSubmittalPackage::findFiles(type, files, types);
        if (!typeFiles.isEmpty())
        {
            setFilesCell(row, typeFiles);
            ++count;
        }
    }

    updateUi();
    return count;
}

bool SubmittalPackageDialog::buildPackage(const QString& fileName)
{
    m_resultEdit->setVisible(true);
    m_openButton->setEnabled(false);

    // Never write over a file of the package
    const pdf::PDFSubmittalItems items = getItems();
    const QString canonicalTarget = QFileInfo(fileName).absoluteFilePath();
    for (const pdf::PDFSubmittalItem& item : items)
    {
        for (const QString& file : item.files)
        {
            if (QFileInfo(file).absoluteFilePath().compare(canonicalTarget, Qt::CaseInsensitive) == 0)
            {
                m_resultEdit->setPlainText(tr("The package can't be saved over its own cut sheet %1. Choose another file.").arg(QFileInfo(file).fileName()));
                return false;
            }
        }
    }

    QProgressDialog progressDialog(tr("Reading the cut sheets..."), tr("Cancel"), 0, 1, this);
    progressDialog.setWindowModality(Qt::WindowModal);
    progressDialog.setMinimumDuration(500);
    auto progress = [&progressDialog](int index, int count, const QString& file)
    {
        progressDialog.setMaximum(qMax(count, 1));
        progressDialog.setValue(index);
        if (!file.isEmpty())
        {
            progressDialog.setLabelText(tr("Reading %1...").arg(QFileInfo(file).fileName()));
        }
        QCoreApplication::processEvents();
        return !progressDialog.wasCanceled();
    };

    QApplication::setOverrideCursor(Qt::WaitCursor);
    m_lastResult = pdf::PDFSubmittalPackage::build(getSettings(), items, progress);

    QString errorMessage = m_lastResult.errorMessage;
    if (m_lastResult.isSuccess())
    {
        pdf::PDFDocumentWriter writer(nullptr);
        pdf::PDFOperationResult writeResult = writer.write(fileName, m_lastResult.document.data(), true);
        if (!writeResult)
        {
            errorMessage = tr("The package could not be saved: %1").arg(writeResult.getErrorMessage());
        }
    }
    QApplication::restoreOverrideCursor();
    progressDialog.reset();

    QStringList lines;
    if (!errorMessage.isEmpty())
    {
        lines << errorMessage;
    }
    else
    {
        m_packageFileName = fileName;
        m_openButton->setEnabled(true);
        const int typeCount = int(std::count_if(m_lastResult.entries.cbegin(), m_lastResult.entries.cend(), [](const auto& entry) { return entry.pageCount > 0; }));
        lines << tr("Saved %1: %2 pages, %3 types with cut sheets.").arg(QDir::toNativeSeparators(fileName)).arg(m_lastResult.document->getCatalog()->getPageCount()).arg(typeCount);
    }
    lines << m_lastResult.warnings;
    m_resultEdit->setPlainText(lines.join(QChar('\n')));
    saveSettings();
    return errorMessage.isEmpty();
}

void SubmittalPackageDialog::onAddRow()
{
    const int row = m_itemsTable->rowCount();
    QSignalBlocker blocker(m_itemsTable);
    m_itemsTable->insertRow(row);
    m_itemsTable->setItem(row, 0, new QTableWidgetItem());
    m_itemsTable->setItem(row, 1, new QTableWidgetItem());
    setFilesCell(row, QStringList());
    blocker.unblock();
    m_itemsTable->setCurrentCell(row, 0);
    m_itemsTable->editItem(m_itemsTable->item(row, 0));
    updateUi();
}

void SubmittalPackageDialog::onRemoveRows()
{
    std::set<int> rows;
    for (const QModelIndex& index : m_itemsTable->selectionModel()->selectedRows())
    {
        rows.insert(index.row());
    }
    for (auto it = rows.rbegin(); it != rows.rend(); ++it)
    {
        m_itemsTable->removeRow(*it);
    }
    updateUi();
}

void SubmittalPackageDialog::onMoveRows(int direction)
{
    const int row = getCurrentRow();
    const int target = row + direction;
    if (row < 0 || target < 0 || target >= m_itemsTable->rowCount())
    {
        return;
    }

    pdf::PDFSubmittalItems items;
    for (int i = 0; i < m_itemsTable->rowCount(); ++i)
    {
        pdf::PDFSubmittalItem item;
        item.type = m_itemsTable->item(i, 0) ? m_itemsTable->item(i, 0)->text() : QString();
        item.description = m_itemsTable->item(i, 1) ? m_itemsTable->item(i, 1)->text() : QString();
        item.files = getFiles(i);
        items.push_back(std::move(item));
    }
    std::swap(items[row], items[target]);
    setItems(items);
    m_itemsTable->selectRow(target);
}

void SubmittalPackageDialog::onAttachFiles()
{
    const int row = getCurrentRow();
    if (row < 0)
    {
        return;
    }

    const QString type = m_itemsTable->item(row, 0) ? m_itemsTable->item(row, 0)->text() : QString();
    const QStringList files = QFileDialog::getOpenFileNames(this, tr("Cut Sheets of Type %1").arg(type), m_defaultDirectory, tr("Portable Document (*.pdf);;All files (*.*)"));
    if (!files.isEmpty())
    {
        m_defaultDirectory = QFileInfo(files.front()).absolutePath();
        attachFiles(row, files);
    }
}

void SubmittalPackageDialog::onClearFiles()
{
    for (const QModelIndex& index : m_itemsTable->selectionModel()->selectedRows())
    {
        setFilesCell(index.row(), QStringList());
    }
    updateUi();
}

void SubmittalPackageDialog::onFindInFolder()
{
    const QString directory = QFileDialog::getExistingDirectory(this, tr("Folder of the Cut Sheets"), m_defaultDirectory);
    if (directory.isEmpty())
    {
        return;
    }

    m_defaultDirectory = directory;
    const int count = findCutSheets(directory);
    m_resultEdit->setVisible(true);
    m_resultEdit->setPlainText(tr("Cut sheets were found for %n type(s) in %1.", nullptr, count).arg(QDir::toNativeSeparators(directory)));
}

void SubmittalPackageDialog::onBuild()
{
    const pdf::PDFSubmittalSettings settings = getSettings();
    QString baseName = settings.projectName.isEmpty() ? tr("Submittal") : tr("%1 - Submittal").arg(settings.projectName);
    static const QRegularExpression invalidCharacters(QStringLiteral("[\\\\/:*?\"<>|]"));
    baseName.replace(invalidCharacters, QStringLiteral("_"));

    // The package goes next to the plan (not into the folder of the cut sheets)
    QString directory = m_packageFileName.isEmpty() ? m_saveDirectory : QFileInfo(m_packageFileName).absolutePath();
    if (directory.isEmpty())
    {
        directory = m_defaultDirectory;
    }
    const QString fileName = QFileDialog::getSaveFileName(this, tr("Save Submittal Package"), QDir(directory).filePath(baseName + QStringLiteral(".pdf")), tr("Portable Document (*.pdf)"));
    if (!fileName.isEmpty() && (!m_outputFileCheck || m_outputFileCheck(fileName, this)))
    {
        buildPackage(fileName);
    }
}

void SubmittalPackageDialog::onOpen()
{
    if (m_openFunction && !m_packageFileName.isEmpty())
    {
        m_openFunction(m_packageFileName);
        accept();
    }
}

void SubmittalPackageDialog::updateUi()
{
    m_typeStampTextEdit->setEnabled(m_stampTypeCheckBox->isChecked());
    m_typeStampPositionComboBox->setEnabled(m_stampTypeCheckBox->isChecked());
    m_projectStampPositionComboBox->setEnabled(m_stampProjectCheckBox->isChecked());
    m_pageNumberPositionComboBox->setEnabled(m_pageNumbersCheckBox->isChecked());
    m_listMissingCheckBox->setEnabled(m_coverPageCheckBox->isChecked());

    const pdf::PDFSubmittalItems items = getItems();
    const int withFiles = int(std::count_if(items.cbegin(), items.cend(), [](const pdf::PDFSubmittalItem& item) { return !item.files.isEmpty(); }));
    QString text = tr("%n type(s), ", nullptr, int(items.size())) + tr("%n with cut sheets.", nullptr, withFiles);
    if (items.empty())
    {
        text = tr("No fixture types. Read the fixture schedule of the plan (Read Fixture Schedule, then Submittal Package), or add the types here.");
    }
    else if (withFiles < int(items.size()))
    {
        text += QChar(' ') + tr("Attach the PDF files of each type, or find them in a folder by the type in the file name.");
    }
    m_itemsLabel->setText(text);
    m_buildButton->setEnabled(withFiles > 0);
}

void SubmittalPackageDialog::loadSettings()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("SubmittalPackage");
    const pdf::PDFSubmittalSettings defaults;
    m_titleEdit->setText(settings.value("title", defaults.title).toString());
    m_submittedByEdit->setText(settings.value("submittedBy", QString()).toString());
    m_coverPageCheckBox->setChecked(settings.value("coverPage", defaults.coverPage).toBool());
    m_listMissingCheckBox->setChecked(settings.value("listMissing", defaults.listMissingItems).toBool());
    m_stampTypeCheckBox->setChecked(settings.value("stampType", defaults.stampType).toBool());
    m_typeStampTextEdit->setText(settings.value("typeStampText", defaults.typeStampText).toString());
    m_stampProjectCheckBox->setChecked(settings.value("stampProject", defaults.stampProject).toBool());
    m_pageNumbersCheckBox->setChecked(settings.value("pageNumbers", defaults.pageNumbers).toBool());
    m_bookmarksCheckBox->setChecked(settings.value("bookmarks", defaults.bookmarks).toBool());

    auto setPosition = [&settings](QComboBox* comboBox, const char* key, int defaultValue)
    {
        const int index = comboBox->findData(settings.value(key, defaultValue).toInt());
        comboBox->setCurrentIndex(index >= 0 ? index : comboBox->findData(defaultValue));
    };
    setPosition(m_typeStampPositionComboBox, "typeStampPosition", defaults.typeStampPosition);
    setPosition(m_projectStampPositionComboBox, "projectStampPosition", defaults.projectStampPosition);
    setPosition(m_pageNumberPositionComboBox, "pageNumberPosition", defaults.pageNumberPosition);

    const QString directory = settings.value("cutSheetDirectory", QString()).toString();
    if (m_defaultDirectory.isEmpty() && !directory.isEmpty())
    {
        m_defaultDirectory = directory;
    }
}

void SubmittalPackageDialog::saveSettings() const
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("SubmittalPackage");
    settings.setValue("title", m_titleEdit->text());
    settings.setValue("submittedBy", m_submittedByEdit->text());
    settings.setValue("coverPage", m_coverPageCheckBox->isChecked());
    settings.setValue("listMissing", m_listMissingCheckBox->isChecked());
    settings.setValue("stampType", m_stampTypeCheckBox->isChecked());
    settings.setValue("typeStampText", m_typeStampTextEdit->text());
    settings.setValue("stampProject", m_stampProjectCheckBox->isChecked());
    settings.setValue("pageNumbers", m_pageNumbersCheckBox->isChecked());
    settings.setValue("bookmarks", m_bookmarksCheckBox->isChecked());
    settings.setValue("typeStampPosition", m_typeStampPositionComboBox->currentData().toInt());
    settings.setValue("projectStampPosition", m_projectStampPositionComboBox->currentData().toInt());
    settings.setValue("pageNumberPosition", m_pageNumberPositionComboBox->currentData().toInt());
    settings.setValue("cutSheetDirectory", m_defaultDirectory);
}

void SubmittalPackageDialog::setFilesCell(int row, const QStringList& files)
{
    QStringList names;
    for (const QString& file : files)
    {
        names << QFileInfo(file).fileName();
    }

    QTableWidgetItem* item = new QTableWidgetItem(files.isEmpty() ? tr("(none)") : names.join(QStringLiteral(", ")));
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    item->setData(Qt::UserRole, files);
    QStringList nativeFiles;
    for (const QString& file : files)
    {
        nativeFiles << QDir::toNativeSeparators(file);
    }
    item->setToolTip(files.isEmpty() ? tr("Double click to attach the PDF files of the type") : nativeFiles.join(QChar('\n')));
    if (files.isEmpty())
    {
        item->setForeground(QColor(160, 0, 0));
    }

    QSignalBlocker blocker(m_itemsTable);
    m_itemsTable->setItem(row, 2, item);
}

QStringList SubmittalPackageDialog::getFiles(int row) const
{
    const QTableWidgetItem* item = m_itemsTable->item(row, 2);
    return item ? item->data(Qt::UserRole).toStringList() : QStringList();
}

int SubmittalPackageDialog::getCurrentRow() const
{
    const QModelIndexList rows = m_itemsTable->selectionModel()->selectedRows();
    if (!rows.isEmpty())
    {
        return rows.front().row();
    }
    return m_itemsTable->currentRow();
}

void SubmittalPackageDialog::fillPositions(QComboBox* comboBox)
{
    comboBox->addItem(tr("Top left"), int(pdf::PDFHeaderFooterSettings::HeaderLeft));
    comboBox->addItem(tr("Top center"), int(pdf::PDFHeaderFooterSettings::HeaderCenter));
    comboBox->addItem(tr("Top right"), int(pdf::PDFHeaderFooterSettings::HeaderRight));
    comboBox->addItem(tr("Bottom left"), int(pdf::PDFHeaderFooterSettings::FooterLeft));
    comboBox->addItem(tr("Bottom center"), int(pdf::PDFHeaderFooterSettings::FooterCenter));
    comboBox->addItem(tr("Bottom right"), int(pdf::PDFHeaderFooterSettings::FooterRight));
}

}   // namespace pdfplugin
