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


#include "pdfcreatedocumentdialog.h"
#include "pdfbatchprocessor.h"
#include "pdfdocumentwriter.h"
#include "pdfcadimport.h"
#include "pdfexception.h"
#include "pdfwidgetutils.h"

#include <QDir>
#include <QLabel>
#include <QMimeData>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QSettings>
#include <QFileInfo>
#include <QGroupBox>
#include <QDropEvent>
#include <QListWidget>
#include <QPushButton>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QFileDialog>
#include <QProgressBar>
#include <QJsonDocument>
#include <QDoubleSpinBox>
#include <QFutureWatcher>
#include <QDialogButtonBox>
#include <QtConcurrent/QtConcurrent>

#include <algorithm>
#include <exception>
#include <new>

#include "pdfdbgheap.h"

namespace pdfviewer
{

// -------------------------------------------------------------------------
// PDFDocumentCreatorSettingsWidget
// -------------------------------------------------------------------------

PDFDocumentCreatorSettingsWidget::PDFDocumentCreatorSettingsWidget(QWidget* parent) :
    QWidget(parent)
{
    QFormLayout* layout = new QFormLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    m_pageSizeComboBox = new QComboBox(this);
    m_pageSizeComboBox->setObjectName("pageSizeComboBox");
    for (int i = 0; i < int(pdf::PDFDocumentCreatorSettings::PageSize::PageSizeCount); ++i)
    {
        m_pageSizeComboBox->addItem(pdf::PDFDocumentCreatorSettings::getPageSizeName(pdf::PDFDocumentCreatorSettings::PageSize(i)), i);
    }

    m_orientationComboBox = new QComboBox(this);
    m_orientationComboBox->setObjectName("orientationComboBox");
    m_orientationComboBox->addItem(tr("Automatic (landscape for wide images)"), int(pdf::PDFDocumentCreatorSettings::Orientation::Automatic));
    m_orientationComboBox->addItem(tr("Portrait"), int(pdf::PDFDocumentCreatorSettings::Orientation::Portrait));
    m_orientationComboBox->addItem(tr("Landscape"), int(pdf::PDFDocumentCreatorSettings::Orientation::Landscape));

    m_placementComboBox = new QComboBox(this);
    m_placementComboBox->setObjectName("placementComboBox");
    m_placementComboBox->addItem(tr("Fit the image to the page"), int(pdf::PDFDocumentCreatorSettings::ImagePlacement::Fit));
    m_placementComboBox->addItem(tr("Shrink large images only"), int(pdf::PDFDocumentCreatorSettings::ImagePlacement::ShrinkOnly));

    m_marginSpinBox = new QDoubleSpinBox(this);
    m_marginSpinBox->setObjectName("marginSpinBox");
    m_marginSpinBox->setRange(0.0, 3.0);
    m_marginSpinBox->setDecimals(2);
    m_marginSpinBox->setSingleStep(0.125);
    m_marginSpinBox->setSuffix(tr(" in"));

    m_bookmarkCheckBox = new QCheckBox(tr("Add a bookmark for each file"), this);
    m_bookmarkCheckBox->setObjectName("bookmarkCheckBox");

    m_officeConverterComboBox = new QComboBox(this);
    m_officeConverterComboBox->setObjectName("officeConverterComboBox");
    m_officeConverterComboBox->addItem(tr("Automatic"), int(pdf::PDFDocumentCreatorSettings::OfficeConverter::Automatic));
    m_officeConverterComboBox->addItem(tr("Microsoft Office"), int(pdf::PDFDocumentCreatorSettings::OfficeConverter::MicrosoftOffice));
    m_officeConverterComboBox->addItem(tr("LibreOffice"), int(pdf::PDFDocumentCreatorSettings::OfficeConverter::LibreOffice));

    m_officeConverterLabel = new QLabel(pdf::PDFDocumentCreator::getOfficeConverterDescription(), this);
    m_officeConverterLabel->setObjectName("officeConverterLabel");
    m_officeConverterLabel->setWordWrap(true);

    layout->addRow(tr("Page size:"), m_pageSizeComboBox);
    layout->addRow(tr("Orientation:"), m_orientationComboBox);
    layout->addRow(tr("Image size:"), m_placementComboBox);
    layout->addRow(tr("Margins:"), m_marginSpinBox);
    layout->addRow(QString(), m_bookmarkCheckBox);
    // CAD drawings
    m_cadPaperComboBox = new QComboBox(this);
    m_cadPaperComboBox->setObjectName("cadPaperComboBox");
    m_cadPaperComboBox->addItem(tr("Size of the drawing at the scale"), QSizeF());
    m_cadPaperComboBox->addItem(tr("ARCH D (24 x 36 in)"), QSizeF(36.0, 24.0));
    m_cadPaperComboBox->addItem(tr("ARCH E (36 x 48 in)"), QSizeF(48.0, 36.0));
    m_cadPaperComboBox->addItem(tr("ANSI D (22 x 34 in)"), QSizeF(34.0, 22.0));
    m_cadPaperComboBox->addItem(tr("Tabloid (11 x 17 in)"), QSizeF(17.0, 11.0));
    m_cadPaperComboBox->addItem(tr("A1 (594 x 841 mm)"), QSizeF(841.0 / 25.4, 594.0 / 25.4));
    m_cadPaperComboBox->addItem(tr("A0 (841 x 1189 mm)"), QSizeF(1189.0 / 25.4, 841.0 / 25.4));

    m_cadScaleComboBox = new QComboBox(this);
    m_cadScaleComboBox->setObjectName("cadScaleComboBox");
    m_cadScaleComboBox->setEditable(true);
    m_cadScaleComboBox->addItem(tr("Automatic"));
    for (const char* scale : { "1\" = 10'", "1\" = 20'", "1\" = 30'", "1\" = 40'", "1\" = 50'", "1\" = 60'", "1\" = 100'",
                               "1/8\" = 1'-0\"", "1/4\" = 1'-0\"", "1:100", "1:200", "1:500" })
    {
        m_cadScaleComboBox->addItem(QString::fromLatin1(scale));
    }
    m_cadScaleComboBox->setToolTip(tr("Scale of the model space page, for example 1\" = 20' or 1:100. The layouts of the drawing keep the scales of their viewports."));

    m_cadUnitComboBox = new QComboBox(this);
    m_cadUnitComboBox->setObjectName("cadUnitComboBox");
    m_cadUnitComboBox->addItem(tr("Units of the drawing"), int(pdf::PDFCadUnit::Automatic));
    m_cadUnitComboBox->addItem(tr("Inches"), int(pdf::PDFCadUnit::Inches));
    m_cadUnitComboBox->addItem(tr("Feet"), int(pdf::PDFCadUnit::Feet));
    m_cadUnitComboBox->addItem(tr("Millimeters"), int(pdf::PDFCadUnit::Millimeters));
    m_cadUnitComboBox->addItem(tr("Centimeters"), int(pdf::PDFCadUnit::Centimeters));
    m_cadUnitComboBox->addItem(tr("Meters"), int(pdf::PDFCadUnit::Meters));

    m_cadLayoutsCheckBox = new QCheckBox(tr("A page for each layout (sheet) of the drawing"), this);
    m_cadLayoutsCheckBox->setObjectName("cadLayoutsCheckBox");

    m_cadConverterLabel = new QLabel(pdf::PDFCadImport::getDwgConverterDescription(), this);
    m_cadConverterLabel->setObjectName("cadConverterLabel");
    m_cadConverterLabel->setWordWrap(true);
    m_cadConverterLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

    layout->addRow(tr("Office files:"), m_officeConverterComboBox);
    layout->addRow(QString(), m_officeConverterLabel);
    layout->addRow(tr("CAD paper:"), m_cadPaperComboBox);
    layout->addRow(tr("CAD scale:"), m_cadScaleComboBox);
    layout->addRow(tr("CAD units:"), m_cadUnitComboBox);
    layout->addRow(QString(), m_cadLayoutsCheckBox);
    layout->addRow(QString(), m_cadConverterLabel);

    connect(m_pageSizeComboBox, &QComboBox::currentIndexChanged, this, &PDFDocumentCreatorSettingsWidget::updateUi);

    setSettings(pdf::PDFDocumentCreatorSettings());
}

pdf::PDFDocumentCreatorSettings PDFDocumentCreatorSettingsWidget::getSettings() const
{
    pdf::PDFDocumentCreatorSettings settings;
    settings.pageSize = pdf::PDFDocumentCreatorSettings::PageSize(m_pageSizeComboBox->currentData().toInt());
    settings.orientation = pdf::PDFDocumentCreatorSettings::Orientation(m_orientationComboBox->currentData().toInt());
    settings.placement = pdf::PDFDocumentCreatorSettings::ImagePlacement(m_placementComboBox->currentData().toInt());
    settings.marginMM = m_marginSpinBox->value() * 25.4;
    settings.bookmarkEachFile = m_bookmarkCheckBox->isChecked();
    settings.officeConverter = pdf::PDFDocumentCreatorSettings::OfficeConverter(m_officeConverterComboBox->currentData().toInt());

    const QSizeF paperInches = m_cadPaperComboBox->currentData().toSizeF();
    settings.cad.paperSize = paperInches.isValid() ? paperInches * 72.0 : QSizeF();
    const QString scale = m_cadScaleComboBox->currentText().trimmed();
    settings.cad.scale = pdf::PDFCadImport::parseScale(scale) ? scale : QString();
    settings.cad.unit = pdf::PDFCadUnit(m_cadUnitComboBox->currentData().toInt());
    settings.cad.layouts = m_cadLayoutsCheckBox->isChecked();
    return settings;
}

void PDFDocumentCreatorSettingsWidget::setSettings(const pdf::PDFDocumentCreatorSettings& settings)
{
    m_pageSizeComboBox->setCurrentIndex(qMax(0, m_pageSizeComboBox->findData(int(settings.pageSize))));
    m_orientationComboBox->setCurrentIndex(qMax(0, m_orientationComboBox->findData(int(settings.orientation))));
    m_placementComboBox->setCurrentIndex(qMax(0, m_placementComboBox->findData(int(settings.placement))));
    m_marginSpinBox->setValue(settings.marginMM / 25.4);
    m_bookmarkCheckBox->setChecked(settings.bookmarkEachFile);
    m_officeConverterComboBox->setCurrentIndex(qMax(0, m_officeConverterComboBox->findData(int(settings.officeConverter))));

    int paperIndex = 0;
    for (int i = 0; i < m_cadPaperComboBox->count(); ++i)
    {
        const QSizeF paperInches = m_cadPaperComboBox->itemData(i).toSizeF();
        if (paperInches.isValid() && settings.cad.paperSize.isValid() && std::abs(paperInches.width() * 72.0 - settings.cad.paperSize.width()) < 1.0 &&
            std::abs(paperInches.height() * 72.0 - settings.cad.paperSize.height()) < 1.0)
        {
            paperIndex = i;
        }
    }
    m_cadPaperComboBox->setCurrentIndex(paperIndex);
    if (settings.cad.scale.isEmpty())
    {
        m_cadScaleComboBox->setCurrentIndex(0);
    }
    else
    {
        m_cadScaleComboBox->setCurrentText(settings.cad.scale);
    }
    m_cadUnitComboBox->setCurrentIndex(qMax(0, m_cadUnitComboBox->findData(int(settings.cad.unit))));
    m_cadLayoutsCheckBox->setChecked(settings.cad.layouts);
    updateUi();
}

void PDFDocumentCreatorSettingsWidget::setBookmarkOptionVisible(bool visible)
{
    m_bookmarkCheckBox->setVisible(visible);
}

QString PDFDocumentCreatorSettingsWidget::getCadScaleError() const
{
    const QString scale = m_cadScaleComboBox->currentText().trimmed();
    if (scale.isEmpty() || scale.compare(m_cadScaleComboBox->itemText(0), Qt::CaseInsensitive) == 0 || pdf::PDFCadImport::parseScale(scale))
    {
        return QString();
    }
    return PDFCreateDocumentDialog::tr("The CAD scale '%1' is not understood. Enter a scale such as 1\" = 20' or 1:100, or choose Automatic.").arg(scale);
}

void PDFDocumentCreatorSettingsWidget::updateUi()
{
    // A page of the size of the image has no orientation and no fitting
    const bool hasPaper = pdf::PDFDocumentCreatorSettings::PageSize(m_pageSizeComboBox->currentData().toInt()) != pdf::PDFDocumentCreatorSettings::PageSize::FitImage;
    m_orientationComboBox->setEnabled(hasPaper);
    m_placementComboBox->setEnabled(hasPaper);
}

// -------------------------------------------------------------------------
// PDFDocumentCreatorSettingsDialog
// -------------------------------------------------------------------------

PDFDocumentCreatorSettingsDialog::PDFDocumentCreatorSettingsDialog(const pdf::PDFDocumentCreatorSettings& settings, QWidget* parent) :
    QDialog(parent)
{
    setWindowTitle(tr("Images and Office Files"));
    setObjectName("PDFDocumentCreatorSettingsDialog");

    QVBoxLayout* layout = new QVBoxLayout(this);
    QLabel* label = new QLabel(tr("Images and Office files of the batch are converted into PDF documents first, each file into its own document."), this);
    label->setWordWrap(true);
    layout->addWidget(label);

    m_settingsWidget = new PDFDocumentCreatorSettingsWidget(this);
    m_settingsWidget->setBookmarkOptionVisible(false);
    m_settingsWidget->setSettings(settings);
    layout->addWidget(m_settingsWidget);

    m_errorLabel = new QLabel(this);
    m_errorLabel->setObjectName("errorLabel");
    m_errorLabel->setWordWrap(true);
    m_errorLabel->setStyleSheet(QStringLiteral("color: #c62828;"));
    m_errorLabel->setVisible(false);
    layout->addWidget(m_errorLabel);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    layout->addWidget(buttonBox);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

    setMinimumWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, 460));
}

pdf::PDFDocumentCreatorSettings PDFDocumentCreatorSettingsDialog::getSettings() const
{
    pdf::PDFDocumentCreatorSettings settings = m_settingsWidget->getSettings();
    settings.bookmarkEachFile = true;
    return settings;
}

void PDFDocumentCreatorSettingsDialog::accept()
{
    // The drawings of the whole batch would get the automatic scale
    const QString errorMessage = m_settingsWidget->getCadScaleError();
    m_errorLabel->setText(errorMessage);
    m_errorLabel->setVisible(!errorMessage.isEmpty());
    if (errorMessage.isEmpty())
    {
        QDialog::accept();
    }
}

// -------------------------------------------------------------------------
// PDFCreateDocumentDialog
// -------------------------------------------------------------------------

PDFCreateDocumentDialog::PDFCreateDocumentDialog(QWidget* parent) :
    BaseClass(parent)
{
    setWindowTitle(tr("Create PDF from Files"));
    setObjectName("PDFCreateDocumentDialog");
    setAcceptDrops(true);

    createUi();
    loadSettings();
    updateUi();

    resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(760, 560)));
}

PDFCreateDocumentDialog::~PDFCreateDocumentDialog()
{
    if (m_running)
    {
        m_cancelToken->cancel();
        m_future.waitForFinished();
    }
}

void PDFCreateDocumentDialog::createUi()
{
    QVBoxLayout* mainLayout = new QVBoxLayout(this);
    QHBoxLayout* topLayout = new QHBoxLayout();
    mainLayout->addLayout(topLayout, 1);

    // Files
    QGroupBox* filesGroupBox = new QGroupBox(tr("Files (in the order of the pages)"), this);
    QVBoxLayout* filesLayout = new QVBoxLayout(filesGroupBox);
    m_filesList = new QListWidget(filesGroupBox);
    m_filesList->setObjectName("filesList");
    m_filesList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_filesList->setDragDropMode(QAbstractItemView::InternalMove);
    filesLayout->addWidget(m_filesList, 1);

    QHBoxLayout* filesButtonsLayout = new QHBoxLayout();
    m_addFilesButton = new QPushButton(tr("Add Files..."), filesGroupBox);
    m_addFilesButton->setObjectName("addFilesButton");
    m_removeFilesButton = new QPushButton(tr("Remove"), filesGroupBox);
    m_removeFilesButton->setObjectName("removeFilesButton");
    m_moveUpButton = new QPushButton(tr("Up"), filesGroupBox);
    m_moveUpButton->setObjectName("moveUpButton");
    m_moveDownButton = new QPushButton(tr("Down"), filesGroupBox);
    m_moveDownButton->setObjectName("moveDownButton");
    m_sortButton = new QPushButton(tr("Sort by Name"), filesGroupBox);
    m_sortButton->setObjectName("sortButton");
    filesButtonsLayout->addWidget(m_addFilesButton);
    filesButtonsLayout->addWidget(m_removeFilesButton);
    filesButtonsLayout->addStretch(1);
    filesButtonsLayout->addWidget(m_moveUpButton);
    filesButtonsLayout->addWidget(m_moveDownButton);
    filesButtonsLayout->addWidget(m_sortButton);
    filesLayout->addLayout(filesButtonsLayout);

    QLabel* dropLabel = new QLabel(tr("Drop photos, images (JPEG, PNG, TIFF, ...), Word, Excel, PowerPoint, AutoCAD (DXF, DWG) or PDF files here."), filesGroupBox);
    dropLabel->setWordWrap(true);
    filesLayout->addWidget(dropLabel);
    topLayout->addWidget(filesGroupBox, 3);

    // Settings
    QGroupBox* settingsGroupBox = new QGroupBox(tr("Settings"), this);
    QVBoxLayout* settingsLayout = new QVBoxLayout(settingsGroupBox);
    m_settingsWidget = new PDFDocumentCreatorSettingsWidget(settingsGroupBox);
    settingsLayout->addWidget(m_settingsWidget);
    settingsLayout->addStretch(1);
    topLayout->addWidget(settingsGroupBox, 2);

    // Output
    QGroupBox* outputGroupBox = new QGroupBox(tr("Output"), this);
    QHBoxLayout* outputLayout = new QHBoxLayout(outputGroupBox);
    outputLayout->addWidget(new QLabel(tr("Save as:"), outputGroupBox));
    m_outputFileEdit = new QLineEdit(outputGroupBox);
    m_outputFileEdit->setObjectName("outputFileEdit");
    outputLayout->addWidget(m_outputFileEdit, 1);
    m_browseOutputButton = new QPushButton(tr("Browse..."), outputGroupBox);
    m_browseOutputButton->setObjectName("browseOutputButton");
    outputLayout->addWidget(m_browseOutputButton);
    mainLayout->addWidget(outputGroupBox);

    // Progress
    m_progressBar = new QProgressBar(this);
    m_progressBar->setObjectName("progressBar");
    m_progressBar->setTextVisible(false);
    m_progressBar->setVisible(false);
    mainLayout->addWidget(m_progressBar);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName("statusLabel");
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    mainLayout->addWidget(m_statusLabel);

    m_buttonBox = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    m_createButton = m_buttonBox->addButton(tr("Create PDF"), QDialogButtonBox::AcceptRole);
    m_createButton->setObjectName("createButton");
    m_createButton->setDefault(true);
    mainLayout->addWidget(m_buttonBox);

    connect(m_addFilesButton, &QPushButton::clicked, this, &PDFCreateDocumentDialog::onAddFiles);
    connect(m_removeFilesButton, &QPushButton::clicked, this, &PDFCreateDocumentDialog::onRemoveFiles);
    connect(m_moveUpButton, &QPushButton::clicked, this, &PDFCreateDocumentDialog::onMoveUp);
    connect(m_moveDownButton, &QPushButton::clicked, this, &PDFCreateDocumentDialog::onMoveDown);
    connect(m_sortButton, &QPushButton::clicked, this, &PDFCreateDocumentDialog::onSortByName);
    connect(m_browseOutputButton, &QPushButton::clicked, this, &PDFCreateDocumentDialog::onBrowseOutput);
    connect(m_filesList, &QListWidget::itemSelectionChanged, this, &PDFCreateDocumentDialog::updateUi);
    connect(m_filesList->model(), &QAbstractItemModel::rowsMoved, this, &PDFCreateDocumentDialog::updateSuggestedOutputFile);
    connect(m_outputFileEdit, &QLineEdit::textEdited, this, [this]() { m_outputFileEdited = true; updateUi(); });
    connect(m_createButton, &QPushButton::clicked, this, &PDFCreateDocumentDialog::startCreation);
    connect(m_buttonBox, &QDialogButtonBox::rejected, this, &PDFCreateDocumentDialog::reject);
}

void PDFCreateDocumentDialog::loadSettings()
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("CreateDocument"));
    const QByteArray json = settings.value(QStringLiteral("settings")).toByteArray();
    if (!json.isEmpty())
    {
        m_settingsWidget->setSettings(pdf::PDFDocumentCreatorSettings::fromJson(QJsonDocument::fromJson(json).object()));
    }
    settings.endGroup();
}

void PDFCreateDocumentDialog::saveSettings() const
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("CreateDocument"));
    settings.setValue(QStringLiteral("settings"), QJsonDocument(m_settingsWidget->getSettings().toJson()).toJson(QJsonDocument::Compact));
    settings.endGroup();
}

pdf::PDFDocumentCreatorSettings PDFCreateDocumentDialog::getSettings() const
{
    return m_settingsWidget->getSettings();
}

void PDFCreateDocumentDialog::setSettings(const pdf::PDFDocumentCreatorSettings& settings)
{
    m_settingsWidget->setSettings(settings);
}

void PDFCreateDocumentDialog::addFiles(const QStringList& files)
{
    QStringList existingFiles = getFiles();
    for (const QString& file : files)
    {
        const QFileInfo fileInfo(file);
        const QString path = QDir::cleanPath(fileInfo.absoluteFilePath());
        if (!fileInfo.isFile() || !pdf::PDFDocumentCreator::isSupportedFile(path) || existingFiles.contains(path, Qt::CaseInsensitive))
        {
            continue;
        }

        existingFiles << path;
        QListWidgetItem* item = new QListWidgetItem(fileInfo.fileName(), m_filesList);
        item->setToolTip(QDir::toNativeSeparators(path));
        item->setData(Qt::UserRole, path);
    }

    updateSuggestedOutputFile();
    updateUi();
}

QStringList PDFCreateDocumentDialog::getFiles() const
{
    QStringList files;
    for (int i = 0; i < m_filesList->count(); ++i)
    {
        files << m_filesList->item(i)->data(Qt::UserRole).toString();
    }
    return files;
}

void PDFCreateDocumentDialog::setOutputFile(const QString& fileName)
{
    m_outputFileEdit->setText(QDir::toNativeSeparators(fileName));
    m_outputFileEdited = true;
    updateUi();
}

QString PDFCreateDocumentDialog::getOutputFile() const
{
    return QDir::fromNativeSeparators(m_outputFileEdit->text().trimmed());
}

void PDFCreateDocumentDialog::updateSuggestedOutputFile()
{
    if (m_outputFileEdited)
    {
        return;
    }

    const QStringList files = getFiles();
    if (files.isEmpty())
    {
        m_outputFileEdit->clear();
        return;
    }

    // The new PDF is placed next to the first file, it never replaces an existing file
    const QFileInfo firstFile(files.front());
    const QString suggestedFile = pdf::PDFBatchProcessor::getUniqueFileName(firstFile.absoluteDir().absoluteFilePath(firstFile.completeBaseName() + QStringLiteral(".pdf")));
    m_outputFileEdit->setText(QDir::toNativeSeparators(suggestedFile));
}

void PDFCreateDocumentDialog::updateUi()
{
    const bool hasFiles = m_filesList->count() > 0;
    const bool hasSelection = !m_filesList->selectedItems().isEmpty();

    m_addFilesButton->setEnabled(!m_running);
    m_removeFilesButton->setEnabled(!m_running && hasSelection);
    m_moveUpButton->setEnabled(!m_running && hasSelection);
    m_moveDownButton->setEnabled(!m_running && hasSelection);
    m_sortButton->setEnabled(!m_running && m_filesList->count() > 1);
    m_filesList->setEnabled(!m_running);
    m_settingsWidget->setEnabled(!m_running);
    m_outputFileEdit->setEnabled(!m_running);
    m_browseOutputButton->setEnabled(!m_running);
    m_createButton->setEnabled(!m_running && hasFiles && !getOutputFile().isEmpty());
    m_progressBar->setVisible(m_running);
}

void PDFCreateDocumentDialog::showError(const QString& message)
{
    m_errorMessage = message;
    m_statusLabel->setStyleSheet(QStringLiteral("color: #c00000;"));
    m_statusLabel->setText(message);
}

void PDFCreateDocumentDialog::onAddFiles()
{
    const QStringList files = QFileDialog::getOpenFileNames(this, tr("Add Files"), QString(), pdf::PDFDocumentCreator::getFileDialogFilter(true));
    addFiles(files);
}

void PDFCreateDocumentDialog::onRemoveFiles()
{
    qDeleteAll(m_filesList->selectedItems());
    updateSuggestedOutputFile();
    updateUi();
}

void PDFCreateDocumentDialog::onMoveUp()
{
    for (int row = 1; row < m_filesList->count(); ++row)
    {
        if (m_filesList->item(row)->isSelected() && !m_filesList->item(row - 1)->isSelected())
        {
            QListWidgetItem* item = m_filesList->takeItem(row);
            m_filesList->insertItem(row - 1, item);
            item->setSelected(true);
        }
    }
    updateSuggestedOutputFile();
}

void PDFCreateDocumentDialog::onMoveDown()
{
    for (int row = m_filesList->count() - 2; row >= 0; --row)
    {
        if (m_filesList->item(row)->isSelected() && !m_filesList->item(row + 1)->isSelected())
        {
            QListWidgetItem* item = m_filesList->takeItem(row);
            m_filesList->insertItem(row + 1, item);
            item->setSelected(true);
        }
    }
    updateSuggestedOutputFile();
}

void PDFCreateDocumentDialog::onSortByName()
{
    QStringList files = getFiles();
    std::sort(files.begin(), files.end(), [](const QString& left, const QString& right)
    {
        return pdf::PDFStringUtils::isNaturallyLess(QFileInfo(left).fileName(), QFileInfo(right).fileName());
    });

    m_filesList->clear();
    addFiles(files);
}

void PDFCreateDocumentDialog::onBrowseOutput()
{
    const QString fileName = QFileDialog::getSaveFileName(this, tr("Save PDF As"), getOutputFile(), tr("Portable Document (*.pdf)"));
    if (!fileName.isEmpty())
    {
        setOutputFile(fileName);
        m_confirmedFileName = getOutputFile();
    }
}

bool PDFCreateDocumentDialog::startCreation()
{
    if (m_running)
    {
        return false;
    }

    const QStringList files = getFiles();
    QString outputFile = getOutputFile();
    if (files.isEmpty())
    {
        showError(tr("Add the files of the new PDF document."));
        return false;
    }
    if (outputFile.isEmpty())
    {
        showError(tr("Enter the name of the new PDF file."));
        return false;
    }
    if (QFileInfo(outputFile).suffix().isEmpty())
    {
        outputFile += QStringLiteral(".pdf");
        m_outputFileEdit->setText(QDir::toNativeSeparators(outputFile));
    }

    for (const QString& file : files)
    {
        if (QFileInfo(file).absoluteFilePath().compare(QFileInfo(outputFile).absoluteFilePath(), Qt::CaseInsensitive) == 0)
        {
            showError(tr("The new PDF file would replace the file '%1' of the list.").arg(QFileInfo(file).fileName()));
            return false;
        }
    }

    // A typed CAD scale, which is not understood, is reported (the settings would hold the automatic scale)
    const QString cadScaleError = m_settingsWidget->getCadScaleError();
    if (!cadScaleError.isEmpty() &&
        std::any_of(files.cbegin(), files.cend(), [](const QString& file) { return pdf::PDFDocumentCreator::getFileKind(file) == pdf::PDFDocumentCreator::FileKind::Cad; }))
    {
        showError(cadScaleError);
        return false;
    }

    if (m_outputFileCheck && !m_outputFileCheck(outputFile, outputFile == m_confirmedFileName, this))
    {
        return false;
    }

    saveSettings();

    m_running = true;
    m_errorMessage.clear();
    m_createdFile.clear();
    m_warnings.clear();
    m_statusLabel->setStyleSheet(QString());
    m_statusLabel->setText(tr("Creating the document..."));
    m_progressBar->setRange(0, int(files.size()));
    m_progressBar->setValue(0);
    updateUi();

    m_cancelToken = std::make_shared<pdf::PDFBatchCancelToken>();
    std::shared_ptr<pdf::PDFBatchCancelToken> cancelToken = m_cancelToken;
    const pdf::PDFDocumentCreatorSettings settings = getSettings();
    QPointer<PDFCreateDocumentDialog> dialog(this);

    auto create = [files, outputFile, settings, cancelToken, dialog]() -> CreationResult
    {
        CreationResult result;
        auto progress = [dialog](int index, int count, const QString& fileName)
        {
            if (dialog)
            {
                QMetaObject::invokeMethod(dialog.data(), [dialog, index, count, fileName]() { if (dialog) { dialog->onProgress(index, count, fileName); } }, Qt::QueuedConnection);
            }
        };

        pdf::PDFDocumentCreator creator(settings);
        pdf::PDFDocumentCreator::Result creationResult = creator.createDocument(files, progress, cancelToken.get());
        if (!creationResult.isSuccess())
        {
            result.errorMessage = creationResult.errorMessage;
            result.cancelled = creationResult.cancelled;
            return result;
        }

        if (cancelToken->isOperationCancelled())
        {
            result.cancelled = true;
            return result;
        }

        pdf::PDFDocumentWriter writer(nullptr);
        pdf::PDFOperationResult writeResult = writer.write(outputFile, &creationResult.document.value(), true);
        if (!writeResult)
        {
            result.errorMessage = PDFCreateDocumentDialog::tr("The file '%1' cannot be written. %2").arg(QDir::toNativeSeparators(outputFile), writeResult.getErrorMessage());
            return result;
        }

        result.fileName = outputFile;
        result.warnings = creationResult.warnings;
        result.pageCount = int(creationResult.document->getCatalog()->getPageCount());
        return result;
    };

    // An exception would be thrown again by the result of the future in the event loop
    auto createSafely = [create]() -> CreationResult
    {
        CreationResult result;
        try
        {
            return create();
        }
        catch (const pdf::PDFException& exception)
        {
            result.errorMessage = exception.getMessage();
        }
        catch (const std::bad_alloc&)
        {
            result.errorMessage = PDFCreateDocumentDialog::tr("There is not enough memory to create the document.");
        }
        catch (const std::exception& exception)
        {
            result.errorMessage = PDFCreateDocumentDialog::tr("The document cannot be created. %1").arg(QString::fromLocal8Bit(exception.what()));
        }
        return result;
    };

    m_future = QtConcurrent::run(createSafely);
    QFutureWatcher<CreationResult>* watcher = new QFutureWatcher<CreationResult>(this);
    connect(watcher, &QFutureWatcher<CreationResult>::finished, this, &PDFCreateDocumentDialog::onCreationFinished);
    connect(watcher, &QFutureWatcher<CreationResult>::finished, watcher, &QObject::deleteLater);
    watcher->setFuture(m_future);
    return true;
}

void PDFCreateDocumentDialog::onProgress(int index, int count, const QString& fileName)
{
    if (!m_running)
    {
        return;
    }

    m_progressBar->setValue(index);
    if (index < count)
    {
        m_statusLabel->setText(tr("Converting %1 (%2 of %3)...").arg(fileName).arg(index + 1).arg(count));
    }
    else
    {
        m_statusLabel->setText(tr("Writing the PDF file..."));
    }
}

void PDFCreateDocumentDialog::onCreationFinished()
{
    const CreationResult result = m_future.result();
    m_running = false;
    m_progressBar->setValue(m_progressBar->maximum());
    updateUi();

    if (result.cancelled)
    {
        m_statusLabel->setStyleSheet(QString());
        m_statusLabel->setText(tr("The creation of the document was cancelled."));
        return;
    }

    if (!result.errorMessage.isEmpty())
    {
        showError(result.errorMessage);
        return;
    }

    m_createdFile = result.fileName;
    m_warnings = result.warnings;
    m_statusLabel->setText(tr("%n page(s) written.", nullptr, result.pageCount));
    accept();
}

void PDFCreateDocumentDialog::reject()
{
    if (m_running)
    {
        // The first Cancel stops the creation, the dialog stays open
        m_cancelToken->cancel();
        m_statusLabel->setText(tr("Cancelling..."));
        return;
    }

    BaseClass::reject();
}

void PDFCreateDocumentDialog::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls() && !m_running)
    {
        event->setDropAction(Qt::CopyAction);
        event->accept();
    }
}

void PDFCreateDocumentDialog::dragMoveEvent(QDragMoveEvent* event)
{
    if (event->mimeData()->hasUrls() && !m_running)
    {
        event->setDropAction(Qt::CopyAction);
        event->accept();
    }
}

void PDFCreateDocumentDialog::dropEvent(QDropEvent* event)
{
    if (!event->mimeData()->hasUrls() || m_running)
    {
        return;
    }

    QStringList files;
    for (const QUrl& url : event->mimeData()->urls())
    {
        if (url.isLocalFile())
        {
            files << url.toLocalFile();
        }
    }

    addFiles(files);
    event->acceptProposedAction();
}

}   // namespace pdfviewer
