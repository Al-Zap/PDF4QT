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

#include "pdfreportdialog.h"
#include "pdfwidgetutils.h"
#include "pdfmarkupcolumns.h"

#include <QFile>
#include <QDir>
#include <QLabel>
#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QSettings>
#include <QSplitter>
#include <QTabWidget>
#include <QFormLayout>
#include <QHeaderView>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QTableWidget>
#include <QImageReader>
#include <QPlainTextEdit>
#include <QStandardPaths>
#include <QDialogButtonBox>

namespace pdfviewer
{

PDFReportDialog::PDFReportDialog(pdf::PDFMarkupsListItems markups,
                                 pdf::PDFEstimateLibrary estimateLibrary,
                                 QString documentTitle,
                                 QString libraryFileName,
                                 QWidget* parent) :
    BaseClass(parent),
    m_markups(std::move(markups)),
    m_estimateLibrary(std::move(estimateLibrary)),
    m_documentTitle(std::move(documentTitle)),
    m_libraryFileName(std::move(libraryFileName))
{
    setObjectName("reportDialog");
    setWindowTitle(tr("Takeoff Reports"));

    m_library = pdf::PDFReportTemplateLibrary::load(m_libraryFileName);
    if (m_library.job.name.isEmpty() && !m_documentTitle.isEmpty())
    {
        m_library.job.name = m_documentTitle;
    }

    // Templates
    m_templateList = new QListWidget(this);
    m_templateList->setObjectName("reportTemplatesList");
    QPushButton* newButton = new QPushButton(tr("New"), this);
    newButton->setObjectName("reportNewTemplateButton");
    QPushButton* duplicateButton = new QPushButton(tr("Duplicate"), this);
    duplicateButton->setObjectName("reportDuplicateTemplateButton");
    QPushButton* removeButton = new QPushButton(tr("Delete"), this);
    removeButton->setObjectName("reportRemoveTemplateButton");
    QPushButton* restoreButton = new QPushButton(tr("Restore Built-in"), this);
    restoreButton->setObjectName("reportRestoreTemplatesButton");
    restoreButton->setToolTip(tr("Add the built-in templates, which have been deleted"));

    QWidget* templatesWidget = new QWidget(this);
    QVBoxLayout* templatesLayout = new QVBoxLayout(templatesWidget);
    templatesLayout->setContentsMargins(0, 0, 0, 0);
    templatesLayout->addWidget(new QLabel(tr("Templates"), templatesWidget));
    templatesLayout->addWidget(m_templateList, 1);
    QGridLayout* templateButtonsLayout = new QGridLayout();
    templateButtonsLayout->addWidget(newButton, 0, 0);
    templateButtonsLayout->addWidget(duplicateButton, 0, 1);
    templateButtonsLayout->addWidget(removeButton, 1, 0);
    templateButtonsLayout->addWidget(restoreButton, 1, 1);
    templatesLayout->addLayout(templateButtonsLayout);

    // Page of the template
    m_tabWidget = new QTabWidget(this);
    m_tabWidget->setObjectName("reportTabWidget");

    QWidget* templatePage = new QWidget(m_tabWidget);
    m_nameEdit = new QLineEdit(templatePage);
    m_nameEdit->setObjectName("reportNameEdit");
    m_titleEdit = new QLineEdit(templatePage);
    m_titleEdit->setObjectName("reportTitleEdit");
    m_titleEdit->setPlaceholderText(tr("Name of the template"));
    m_kindCombo = new QComboBox(templatePage);
    m_kindCombo->setObjectName("reportKindCombo");
    for (int i = 0; i < int(pdf::PDFReportKind::LastKind); ++i)
    {
        m_kindCombo->addItem(pdf::PDFReportGenerator::getKindName(pdf::PDFReportKind(i)), i);
    }
    m_groupingCombo = new QComboBox(templatePage);
    m_groupingCombo->setObjectName("reportGroupingCombo");
    m_propertyCombo = new QComboBox(templatePage);
    m_propertyCombo->setObjectName("reportPropertyCombo");
    m_propertyCombo->setEditable(true);
    m_propertyCombo->setToolTip(tr("Property of the takeoff items or custom column of the markups list, whose values form the groups (Phase, Building, Area...)"));

    // Another kind resets the columns of the template, the wheel must not do it by chance
    for (QComboBox* comboBox : { m_kindCombo, m_groupingCombo, m_propertyCombo })
    {
        pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(comboBox);
    }

    // Names of the properties and of the custom columns of the markups
    QStringList propertyNames;
    for (const pdf::PDFMarkupsListItem& item : m_markups)
    {
        for (const pdf::PDFTakeoffPropertyList* properties : { &item.takeoffProperties, &item.takeoffInputs })
        {
            for (const pdf::PDFTakeoffProperty& property : *properties)
            {
                if (!property.isFormula() && !propertyNames.contains(property.name, Qt::CaseInsensitive))
                {
                    propertyNames << property.name;
                }
            }
        }
        if (item.columns)
        {
            for (const pdf::PDFMarkupColumn& column : *item.columns)
            {
                if (!propertyNames.contains(column.name, Qt::CaseInsensitive))
                {
                    propertyNames << column.name;
                }
            }
        }
    }
    if (!propertyNames.contains(tr("Phase"), Qt::CaseInsensitive))
    {
        propertyNames.prepend(tr("Phase"));
    }
    m_propertyCombo->addItems(propertyNames);

    m_subtotalsCheckBox = new QCheckBox(tr("Subtotals of the groups"), templatePage);
    m_subtotalsCheckBox->setObjectName("reportSubtotalsCheckBox");
    m_landscapeCheckBox = new QCheckBox(tr("Landscape pages (PDF)"), templatePage);
    m_landscapeCheckBox->setObjectName("reportLandscapeCheckBox");

    m_columnsList = new QListWidget(templatePage);
    m_columnsList->setObjectName("reportColumnsList");
    m_columnsList->setDragDropMode(QAbstractItemView::InternalMove);
    m_columnsList->setToolTip(tr("Check the columns of the report, drag them to change their order"));
    QPushButton* upButton = new QPushButton(tr("Up"), templatePage);
    upButton->setObjectName("reportColumnUpButton");
    QPushButton* downButton = new QPushButton(tr("Down"), templatePage);
    downButton->setObjectName("reportColumnDownButton");

    QFormLayout* templateForm = new QFormLayout();
    templateForm->addRow(tr("Name:"), m_nameEdit);
    templateForm->addRow(tr("Report title:"), m_titleEdit);
    templateForm->addRow(tr("Report:"), m_kindCombo);
    templateForm->addRow(tr("Group by:"), m_groupingCombo);
    templateForm->addRow(tr("Property:"), m_propertyCombo);
    templateForm->addRow(QString(), m_subtotalsCheckBox);
    templateForm->addRow(QString(), m_landscapeCheckBox);

    QHBoxLayout* columnButtonsLayout = new QHBoxLayout();
    columnButtonsLayout->addWidget(upButton);
    columnButtonsLayout->addWidget(downButton);
    columnButtonsLayout->addStretch(1);

    QVBoxLayout* columnsLayout = new QVBoxLayout();
    columnsLayout->addWidget(new QLabel(tr("Columns:"), templatePage));
    columnsLayout->addWidget(m_columnsList, 1);
    columnsLayout->addLayout(columnButtonsLayout);

    QHBoxLayout* templatePageLayout = new QHBoxLayout(templatePage);
    templatePageLayout->addLayout(templateForm, 3);
    templatePageLayout->addLayout(columnsLayout, 2);
    m_tabWidget->addTab(templatePage, tr("Template"));

    // Page of the company and of the job
    QWidget* headerPage = new QWidget(m_tabWidget);
    m_companyNameEdit = new QLineEdit(headerPage);
    m_companyNameEdit->setObjectName("reportCompanyNameEdit");
    m_companyAddressEdit = new QPlainTextEdit(headerPage);
    m_companyAddressEdit->setObjectName("reportCompanyAddressEdit");
    m_companyAddressEdit->setTabChangesFocus(true);
    m_companyAddressEdit->setFixedHeight(fontMetrics().lineSpacing() * 4);
    m_logoLabel = new QLabel(headerPage);
    m_logoLabel->setObjectName("reportLogoLabel");
    m_logoLabel->setMinimumHeight(fontMetrics().lineSpacing() * 3);
    QPushButton* chooseLogoButton = new QPushButton(tr("Choose Logo..."), headerPage);
    chooseLogoButton->setObjectName("reportChooseLogoButton");
    m_removeLogoButton = new QPushButton(tr("Remove Logo"), headerPage);
    m_removeLogoButton->setObjectName("reportRemoveLogoButton");

    QHBoxLayout* logoLayout = new QHBoxLayout();
    logoLayout->addWidget(m_logoLabel, 1);
    logoLayout->addWidget(chooseLogoButton);
    logoLayout->addWidget(m_removeLogoButton);

    QFormLayout* companyForm = new QFormLayout();
    companyForm->addRow(tr("Company:"), m_companyNameEdit);
    companyForm->addRow(tr("Address:"), m_companyAddressEdit);
    companyForm->addRow(tr("Logo:"), logoLayout);

    m_jobNameEdit = new QLineEdit(headerPage);
    m_jobNameEdit->setObjectName("reportJobNameEdit");
    m_jobNumberEdit = new QLineEdit(headerPage);
    m_jobNumberEdit->setObjectName("reportJobNumberEdit");
    m_clientEdit = new QLineEdit(headerPage);
    m_clientEdit->setObjectName("reportClientEdit");
    m_locationEdit = new QLineEdit(headerPage);
    m_locationEdit->setObjectName("reportLocationEdit");
    m_preparedByEdit = new QLineEdit(headerPage);
    m_preparedByEdit->setObjectName("reportPreparedByEdit");
    m_notesEdit = new QPlainTextEdit(headerPage);
    m_notesEdit->setObjectName("reportNotesEdit");
    m_notesEdit->setTabChangesFocus(true);
    m_notesEdit->setFixedHeight(fontMetrics().lineSpacing() * 3);

    QFormLayout* jobForm = new QFormLayout();
    jobForm->addRow(tr("Job:"), m_jobNameEdit);
    jobForm->addRow(tr("Job No.:"), m_jobNumberEdit);
    jobForm->addRow(tr("Client:"), m_clientEdit);
    jobForm->addRow(tr("Location:"), m_locationEdit);
    jobForm->addRow(tr("Prepared by:"), m_preparedByEdit);
    jobForm->addRow(tr("Notes:"), m_notesEdit);

    QHBoxLayout* headerPageLayout = new QHBoxLayout(headerPage);
    headerPageLayout->addLayout(companyForm, 1);
    headerPageLayout->addLayout(jobForm, 1);
    m_tabWidget->addTab(headerPage, tr("Company and Job"));

    // Preview
    m_previewLabel = new QLabel(this);
    m_previewLabel->setObjectName("reportPreviewLabel");
    m_previewTable = new QTableWidget(this);
    m_previewTable->setObjectName("reportPreviewTable");
    m_previewTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_previewTable->verticalHeader()->hide();
    m_previewTable->setWordWrap(false);
    m_previewTable->verticalHeader()->setDefaultSectionSize(fontMetrics().lineSpacing() + pdf::PDFWidgetUtils::scaleDPI_y(this, 6));

    QWidget* previewWidget = new QWidget(this);
    QVBoxLayout* previewLayout = new QVBoxLayout(previewWidget);
    previewLayout->setContentsMargins(0, 0, 0, 0);
    m_noticeLabel = new QLabel(this);
    m_noticeLabel->setObjectName("reportNoticeLabel");
    m_noticeLabel->setWordWrap(true);
    m_noticeLabel->hide();
    previewLayout->addWidget(m_noticeLabel);
    previewLayout->addWidget(m_previewLabel);
    previewLayout->addWidget(m_previewTable, 1);

    QWidget* rightWidget = new QWidget(this);
    QVBoxLayout* rightLayout = new QVBoxLayout(rightWidget);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    QSplitter* verticalSplitter = new QSplitter(Qt::Vertical, rightWidget);
    verticalSplitter->addWidget(m_tabWidget);
    verticalSplitter->addWidget(previewWidget);
    verticalSplitter->setStretchFactor(1, 1);
    rightLayout->addWidget(verticalSplitter);

    QSplitter* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(templatesWidget);
    splitter->addWidget(rightWidget);
    splitter->setStretchFactor(1, 1);

    // Buttons
    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton* pdfButton = buttonBox->addButton(tr("Export PDF..."), QDialogButtonBox::ActionRole);
    pdfButton->setObjectName("reportExportPdfButton");
    QPushButton* excelButton = buttonBox->addButton(tr("Export Excel..."), QDialogButtonBox::ActionRole);
    excelButton->setObjectName("reportExportExcelButton");
    QPushButton* csvButton = buttonBox->addButton(tr("Export CSV..."), QDialogButtonBox::ActionRole);
    csvButton->setObjectName("reportExportCsvButton");

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addWidget(splitter, 1);
    layout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::rejected, this, &PDFReportDialog::reject);
    connect(pdfButton, &QPushButton::clicked, this, [this]() { onExport(QStringLiteral(".pdf"), tr("PDF files (*.pdf)")); });
    connect(excelButton, &QPushButton::clicked, this, [this]() { onExport(QStringLiteral(".xlsx"), tr("Excel workbooks (*.xlsx)")); });
    connect(csvButton, &QPushButton::clicked, this, [this]() { onExport(QStringLiteral(".csv"), tr("CSV files (*.csv)")); });
    connect(newButton, &QPushButton::clicked, this, &PDFReportDialog::addTemplate);
    connect(duplicateButton, &QPushButton::clicked, this, &PDFReportDialog::duplicateTemplate);
    connect(removeButton, &QPushButton::clicked, this, &PDFReportDialog::removeTemplate);
    connect(restoreButton, &QPushButton::clicked, this, &PDFReportDialog::restoreBuiltInTemplates);
    connect(m_templateList, &QListWidget::currentRowChanged, this, &PDFReportDialog::loadTemplate);
    connect(m_nameEdit, &QLineEdit::textEdited, this, &PDFReportDialog::onTemplateEdited);
    connect(m_titleEdit, &QLineEdit::textEdited, this, &PDFReportDialog::onTemplateEdited);
    connect(m_kindCombo, &QComboBox::currentIndexChanged, this, &PDFReportDialog::onKindChanged);
    connect(m_groupingCombo, &QComboBox::currentIndexChanged, this, &PDFReportDialog::onTemplateEdited);
    connect(m_propertyCombo, &QComboBox::currentTextChanged, this, &PDFReportDialog::onTemplateEdited);
    connect(m_subtotalsCheckBox, &QCheckBox::toggled, this, &PDFReportDialog::onTemplateEdited);
    connect(m_landscapeCheckBox, &QCheckBox::toggled, this, &PDFReportDialog::onTemplateEdited);
    connect(m_columnsList, &QListWidget::itemChanged, this, &PDFReportDialog::onColumnsEdited);
    connect(m_columnsList->model(), &QAbstractItemModel::rowsMoved, this, &PDFReportDialog::onColumnsEdited);
    connect(upButton, &QPushButton::clicked, this, [this]() { onMoveColumn(-1); });
    connect(downButton, &QPushButton::clicked, this, [this]() { onMoveColumn(1); });
    connect(chooseLogoButton, &QPushButton::clicked, this, &PDFReportDialog::onChooseLogo);
    connect(m_removeLogoButton, &QPushButton::clicked, this, [this]() { setLogo(QByteArray()); });
    for (QLineEdit* edit : { m_companyNameEdit, m_jobNameEdit, m_jobNumberEdit, m_clientEdit, m_locationEdit, m_preparedByEdit })
    {
        connect(edit, &QLineEdit::textEdited, this, &PDFReportDialog::onHeaderEdited);
    }
    connect(m_companyAddressEdit, &QPlainTextEdit::textChanged, this, &PDFReportDialog::onHeaderEdited);
    connect(m_notesEdit, &QPlainTextEdit::textChanged, this, &PDFReportDialog::onHeaderEdited);

    // Company and job
    m_updating = true;
    m_companyNameEdit->setText(m_library.company.name);
    m_companyAddressEdit->setPlainText(m_library.company.address);
    m_jobNameEdit->setText(m_library.job.name);
    m_jobNumberEdit->setText(m_library.job.number);
    m_clientEdit->setText(m_library.job.client);
    m_locationEdit->setText(m_library.job.location);
    m_preparedByEdit->setText(m_library.job.preparedBy);
    m_notesEdit->setPlainText(m_library.job.notes);
    m_updating = false;
    updateLogo();

    updateTemplateList();
    m_templateList->setCurrentRow(m_library.templates.empty() ? -1 : 0);
    loadTemplate();

    resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(1000, 700)));
    splitter->setSizes({ pdf::PDFWidgetUtils::scaleDPI_x(this, 220), pdf::PDFWidgetUtils::scaleDPI_x(this, 780) });
}

PDFReportDialog::~PDFReportDialog()
{
    saveLibrary();
}

const pdf::PDFReportTemplate* PDFReportDialog::getCurrentTemplate() const
{
    const int row = m_templateList->currentRow();
    return row >= 0 && row < int(m_library.templates.size()) ? &m_library.templates[row] : nullptr;
}

pdf::PDFReportTemplate* PDFReportDialog::getCurrentTemplateForEdit()
{
    const int row = m_templateList->currentRow();
    return row >= 0 && row < int(m_library.templates.size()) ? &m_library.templates[row] : nullptr;
}

void PDFReportDialog::selectTemplate(const QString& id)
{
    for (size_t i = 0; i < m_library.templates.size(); ++i)
    {
        if (m_library.templates[i].id == id)
        {
            m_templateList->setCurrentRow(int(i));
            return;
        }
    }
}

QString PDFReportDialog::addTemplate()
{
    pdf::PDFReportTemplate reportTemplate;
    reportTemplate.id = pdf::PDFEstimateLibrary::createId();
    reportTemplate.name = tr("New Report");
    reportTemplate.kind = pdf::PDFReportKind::Quantities;
    reportTemplate.grouping = pdf::PDFReportGrouping::Sheet;
    reportTemplate.columns = pdf::PDFReportGenerator::getDefaultColumns(reportTemplate.kind);
    reportTemplate.landscape = false;
    m_library.templates.push_back(reportTemplate);

    updateTemplateList();
    selectTemplate(reportTemplate.id);
    m_nameEdit->setFocus();
    m_nameEdit->selectAll();
    return reportTemplate.id;
}

QString PDFReportDialog::duplicateTemplate()
{
    const pdf::PDFReportTemplate* current = getCurrentTemplate();
    if (!current)
    {
        return QString();
    }

    pdf::PDFReportTemplate reportTemplate = *current;
    reportTemplate.id = pdf::PDFEstimateLibrary::createId();
    reportTemplate.name = tr("%1 (copy)").arg(current->name);
    m_library.templates.insert(m_library.templates.begin() + m_templateList->currentRow() + 1, reportTemplate);

    updateTemplateList();
    selectTemplate(reportTemplate.id);
    return reportTemplate.id;
}

void PDFReportDialog::removeTemplate()
{
    const int row = m_templateList->currentRow();
    if (row < 0 || row >= int(m_library.templates.size()))
    {
        return;
    }

    m_library.templates.erase(m_library.templates.begin() + row);
    updateTemplateList();
    m_templateList->setCurrentRow(qMin(row, int(m_library.templates.size()) - 1));
    loadTemplate();
}

void PDFReportDialog::restoreBuiltInTemplates()
{
    for (const pdf::PDFReportTemplate& reportTemplate : pdf::PDFReportTemplateLibrary::createBuiltInTemplates())
    {
        if (!m_library.findTemplate(reportTemplate.id))
        {
            m_library.templates.push_back(reportTemplate);
        }
    }

    const pdf::PDFReportTemplate* current = getCurrentTemplate();
    const QString currentId = current ? current->id : QString();
    updateTemplateList();
    selectTemplate(currentId);
    if (!getCurrentTemplate() && !m_library.templates.empty())
    {
        m_templateList->setCurrentRow(0);
    }
}

pdf::PDFReport PDFReportDialog::createReport() const
{
    const pdf::PDFReportTemplate* reportTemplate = getCurrentTemplate();
    if (!reportTemplate)
    {
        return pdf::PDFReport();
    }

    pdf::PDFReport report = pdf::PDFReportGenerator::create(*reportTemplate, m_library.company, m_library.job, m_markups, m_estimateLibrary, m_documentTitle);
    if (!m_notice.isEmpty() && (!m_noticeEstimateOnly || reportTemplate->kind == pdf::PDFReportKind::Estimate))
    {
        report.notes << m_notice;
    }
    return report;
}

void PDFReportDialog::setNotice(const QString& notice, bool estimateOnly)
{
    m_notice = notice;
    m_noticeEstimateOnly = estimateOnly;
    m_noticeLabel->setText(notice);
    m_noticeLabel->setVisible(!notice.isEmpty());
    updatePreview();
}

bool PDFReportDialog::exportReport(const QString& fileName, QString* errorMessage)
{
    if (!getCurrentTemplate())
    {
        if (errorMessage)
        {
            *errorMessage = tr("Select a template of the report.");
        }
        return false;
    }

    saveLibrary();
    return pdf::PDFReportGenerator::writeFile(fileName, createReport(), errorMessage);
}

void PDFReportDialog::setLogo(const QByteArray& data)
{
    m_library.company.logo = data;
    updateLogo();
    updatePreview();
}

bool PDFReportDialog::saveLibrary()
{
    return pdf::PDFReportTemplateLibrary::save(m_library, m_libraryFileName);
}

void PDFReportDialog::updateTemplateList()
{
    const bool updating = m_updating;
    m_updating = true;
    QSignalBlocker blocker(m_templateList);
    const int row = m_templateList->currentRow();
    m_templateList->clear();
    for (const pdf::PDFReportTemplate& reportTemplate : m_library.templates)
    {
        QListWidgetItem* item = new QListWidgetItem(reportTemplate.name, m_templateList);
        item->setToolTip(pdf::PDFReportGenerator::getKindName(reportTemplate.kind));
    }
    m_templateList->setCurrentRow(qMin(row, m_templateList->count() - 1));
    m_updating = updating;
}

void PDFReportDialog::loadTemplate()
{
    const pdf::PDFReportTemplate* reportTemplate = getCurrentTemplate();
    m_tabWidget->widget(0)->setEnabled(reportTemplate != nullptr);

    m_updating = true;
    if (reportTemplate)
    {
        m_nameEdit->setText(reportTemplate->name);
        m_titleEdit->setText(reportTemplate->title);
        m_kindCombo->setCurrentIndex(m_kindCombo->findData(int(reportTemplate->kind)));
        updateGroupings();
        m_propertyCombo->setCurrentText(reportTemplate->groupProperty);
        m_subtotalsCheckBox->setChecked(reportTemplate->subtotals);
        m_landscapeCheckBox->setChecked(reportTemplate->landscape);
    }
    m_updating = false;

    updateColumnsList();
    updatePreview();
}

void PDFReportDialog::updateGroupings()
{
    const pdf::PDFReportTemplate* reportTemplate = getCurrentTemplate();
    const bool updating = m_updating;
    m_updating = true;
    m_groupingCombo->clear();
    if (reportTemplate)
    {
        for (pdf::PDFReportGrouping grouping : pdf::PDFReportGenerator::getAvailableGroupings(reportTemplate->kind))
        {
            m_groupingCombo->addItem(pdf::PDFReportGenerator::getGroupingName(grouping), int(grouping));
        }
        m_groupingCombo->setCurrentIndex(qMax(0, m_groupingCombo->findData(int(reportTemplate->grouping))));
        m_propertyCombo->setEnabled(reportTemplate->grouping == pdf::PDFReportGrouping::Property);
        m_subtotalsCheckBox->setEnabled(reportTemplate->grouping != pdf::PDFReportGrouping::None);
    }
    m_updating = updating;
}

void PDFReportDialog::updateColumnsList()
{
    const bool updating = m_updating;
    m_updating = true;
    m_columnsList->clear();

    if (const pdf::PDFReportTemplate* reportTemplate = getCurrentTemplate())
    {
        const std::vector<pdf::PDFReportColumn> columns = pdf::PDFReportGenerator::getAvailableColumns(reportTemplate->kind);
        const QStringList shownColumns = reportTemplate->columns.isEmpty() ? pdf::PDFReportGenerator::getDefaultColumns(reportTemplate->kind) : reportTemplate->columns;

        auto addColumn = [this](const pdf::PDFReportColumn& column, bool checked)
        {
            QListWidgetItem* item = new QListWidgetItem(column.title, m_columnsList);
            item->setData(Qt::UserRole, column.id);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable | Qt::ItemIsDragEnabled);
            item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
        };

        // Shown columns in their order, then the others
        for (const QString& id : shownColumns)
        {
            auto it = std::find_if(columns.cbegin(), columns.cend(), [&id](const pdf::PDFReportColumn& column) { return column.id == id; });
            if (it != columns.cend())
            {
                addColumn(*it, true);
            }
        }
        for (const pdf::PDFReportColumn& column : columns)
        {
            if (!shownColumns.contains(column.id))
            {
                addColumn(column, false);
            }
        }
    }

    m_updating = updating;
}

void PDFReportDialog::onTemplateEdited()
{
    pdf::PDFReportTemplate* reportTemplate = getCurrentTemplateForEdit();
    if (m_updating || !reportTemplate)
    {
        return;
    }

    reportTemplate->name = m_nameEdit->text().trimmed().isEmpty() ? tr("Report") : m_nameEdit->text().trimmed();
    reportTemplate->title = m_titleEdit->text().trimmed();
    reportTemplate->grouping = pdf::PDFReportGrouping(m_groupingCombo->currentData().toInt());
    reportTemplate->groupProperty = m_propertyCombo->currentText().trimmed();
    reportTemplate->subtotals = m_subtotalsCheckBox->isChecked();
    reportTemplate->landscape = m_landscapeCheckBox->isChecked();

    m_propertyCombo->setEnabled(reportTemplate->grouping == pdf::PDFReportGrouping::Property);
    m_subtotalsCheckBox->setEnabled(reportTemplate->grouping != pdf::PDFReportGrouping::None);
    if (QListWidgetItem* item = m_templateList->currentItem())
    {
        item->setText(reportTemplate->name);
    }
    updatePreview();
}

void PDFReportDialog::onKindChanged()
{
    pdf::PDFReportTemplate* reportTemplate = getCurrentTemplateForEdit();
    if (m_updating || !reportTemplate)
    {
        return;
    }

    const pdf::PDFReportKind kind = pdf::PDFReportKind(m_kindCombo->currentData().toInt());
    if (kind == reportTemplate->kind)
    {
        return;
    }

    // Columns of the other kind are different
    reportTemplate->kind = kind;
    reportTemplate->columns = pdf::PDFReportGenerator::getDefaultColumns(kind);
    const std::vector<pdf::PDFReportGrouping> groupings = pdf::PDFReportGenerator::getAvailableGroupings(kind);
    if (std::find(groupings.cbegin(), groupings.cend(), reportTemplate->grouping) == groupings.cend())
    {
        reportTemplate->grouping = pdf::PDFReportGrouping::None;
    }

    updateGroupings();
    updateColumnsList();
    updatePreview();
}

void PDFReportDialog::onColumnsEdited()
{
    pdf::PDFReportTemplate* reportTemplate = getCurrentTemplateForEdit();
    if (m_updating || !reportTemplate)
    {
        return;
    }

    QStringList columns;
    for (int i = 0; i < m_columnsList->count(); ++i)
    {
        const QListWidgetItem* item = m_columnsList->item(i);
        if (item->checkState() == Qt::Checked)
        {
            columns << item->data(Qt::UserRole).toString();
        }
    }
    reportTemplate->columns = columns;
    updatePreview();
}

void PDFReportDialog::onMoveColumn(int delta)
{
    const int row = m_columnsList->currentRow();
    const int newRow = row + delta;
    if (row < 0 || newRow < 0 || newRow >= m_columnsList->count())
    {
        return;
    }

    {
        QSignalBlocker blocker(m_columnsList);
        QListWidgetItem* item = m_columnsList->takeItem(row);
        m_columnsList->insertItem(newRow, item);
        m_columnsList->setCurrentRow(newRow);
    }
    onColumnsEdited();
}

void PDFReportDialog::onHeaderEdited()
{
    if (m_updating)
    {
        return;
    }

    m_library.company.name = m_companyNameEdit->text().trimmed();
    m_library.company.address = m_companyAddressEdit->toPlainText().trimmed();
    m_library.job.name = m_jobNameEdit->text().trimmed();
    m_library.job.number = m_jobNumberEdit->text().trimmed();
    m_library.job.client = m_clientEdit->text().trimmed();
    m_library.job.location = m_locationEdit->text().trimmed();
    m_library.job.preparedBy = m_preparedByEdit->text().trimmed();
    m_library.job.notes = m_notesEdit->toPlainText().trimmed();
}

void PDFReportDialog::updateLogo()
{
    QImage logo;
    if (!m_library.company.logo.isEmpty())
    {
        logo = QImage::fromData(m_library.company.logo);
    }

    if (logo.isNull())
    {
        m_logoLabel->setPixmap(QPixmap());
        m_logoLabel->setText(tr("No logo"));
    }
    else
    {
        const int height = m_logoLabel->minimumHeight();
        m_logoLabel->setPixmap(QPixmap::fromImage(logo.scaled(height * 4, height, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    }
    m_removeLogoButton->setEnabled(!logo.isNull());
}

void PDFReportDialog::onChooseLogo()
{
    const QString fileName = QFileDialog::getOpenFileName(this, tr("Choose Logo"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation), tr("Images (*.png *.jpg *.jpeg *.bmp *.gif)"));
    if (fileName.isEmpty())
    {
        return;
    }

    QImageReader reader(fileName);
    reader.setAutoTransform(true);
    QImage image = reader.read();
    if (image.isNull())
    {
        QMessageBox::critical(this, tr("Choose Logo"), tr("Can't read the image '%1': %2").arg(fileName, reader.errorString()));
        return;
    }

    // The logo is printed at most 2.5 x 0.8 in, 600 px is enough for 300 ppi
    if (image.width() > 900 || image.height() > 300)
    {
        image = image.scaled(900, 300, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }

    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    setLogo(data);
}

void PDFReportDialog::onExport(const QString& suffix, const QString& filter)
{
    const pdf::PDFReportTemplate* reportTemplate = getCurrentTemplate();
    if (!reportTemplate)
    {
        return;
    }

    QSettings settings;
    settings.beginGroup("ReportDialog");
    QString directory = settings.value("directory", QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).toString();

    QString baseName = m_library.job.name.isEmpty() ? reportTemplate->getTitle() : QString("%1 - %2").arg(m_library.job.name, reportTemplate->getTitle());
    for (QChar character : QStringLiteral("\\/:*?\"<>|"))
    {
        baseName.replace(character, QChar('_'));
    }

    const QString fileName = pdf::PDFWidgetUtils::getSaveFileName(this, tr("Export Report"), QDir(directory).filePath(baseName + suffix), filter, { suffix.mid(1) });
    if (fileName.isEmpty())
    {
        return;
    }
    settings.setValue("directory", QFileInfo(fileName).absolutePath());

    QString errorMessage;
    if (!exportReport(fileName, &errorMessage))
    {
        QMessageBox::critical(this, tr("Export Report"), errorMessage);
        return;
    }

    pdf::PDFWidgetUtils::showWrittenFile(this, tr("Export Report"), fileName);
}

void PDFReportDialog::updatePreview()
{
    m_previewTable->clear();
    m_previewTable->setRowCount(0);
    m_previewTable->setColumnCount(0);

    if (!getCurrentTemplate())
    {
        m_previewLabel->setText(tr("Preview"));
        return;
    }

    const pdf::PDFReport report = createReport();
    const std::vector<QStringList> table = pdf::PDFReportGenerator::createTable(report);
    m_previewLabel->setText(tr("Preview - %1 rows of %2 markups").arg(report.getRowCount()).arg(m_markups.size()));

    m_previewTable->setColumnCount(int(report.columns.size()));
    m_previewTable->setHorizontalHeaderLabels(table.front());
    m_previewTable->setRowCount(int(table.size()) - 1);

    // Rows of the groups, subtotals and totals are bold (rows of a single text
    // are groups and notes, rows after the data are totals)
    QFont boldFont = m_previewTable->font();
    boldFont.setBold(true);
    int row = 0;
    auto setRow = [&](const QStringList& texts, bool bold)
    {
        for (int column = 0; column < texts.size() && column < int(report.columns.size()); ++column)
        {
            QTableWidgetItem* item = new QTableWidgetItem(texts[column]);
            if (report.columns[column].isNumeric())
            {
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            }
            if (bold)
            {
                item->setFont(boldFont);
            }
            m_previewTable->setItem(row, column, item);
        }
        ++row;
    };

    size_t index = 1;
    for (const pdf::PDFReportGroup& group : report.groups)
    {
        if (report.isGrouped())
        {
            setRow(table[index++], true);
            m_previewTable->setSpan(row - 1, 0, 1, qMax(1, int(report.columns.size())));
        }
        for (size_t i = 0; i < group.rows.size(); ++i)
        {
            setRow(table[index++], false);
        }
        if (report.isGrouped() && report.subtotals && report.hasTotals())
        {
            setRow(table[index++], true);
        }
    }
    while (index < table.size())
    {
        setRow(table[index++], true);
    }

    m_previewTable->resizeColumnsToContents();
}

}   // namespace pdfviewer
