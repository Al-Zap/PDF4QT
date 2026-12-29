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


#include "pdfrevisionchangesdialog.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdrawspacecontroller.h"
#include "pdfexception.h"
#include "pdfmarkupslist.h"
#include "pdfprogress.h"
#include "pdfutils.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgetutils.h"

#include <QDir>
#include <QFile>
#include <QMenu>
#include <QLabel>
#include <QThread>
#include <QComboBox>
#include <QCheckBox>
#include <QFileInfo>
#include <QSettings>
#include <QTabWidget>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>
#include <QFileDialog>
#include <QMessageBox>
#include <QProgressBar>
#include <QTableWidget>
#include <QDialogButtonBox>

#include <new>

#include "pdfdbgheap.h"

namespace pdfviewer
{

class PDFRevisionChangesDialogHelper
{
public:
    PDFRevisionChangesDialogHelper() = delete;

    static void fillTable(QTableWidget* table, const std::vector<QStringList>& rows, const std::vector<int>& numericColumns, const std::vector<QColor>& rowColors)
    {
        table->clear();
        table->setRowCount(rows.empty() ? 0 : int(rows.size()) - 1);
        table->setColumnCount(rows.empty() ? 0 : int(rows.front().size()));
        if (rows.empty())
        {
            return;
        }

        table->setHorizontalHeaderLabels(rows.front());
        for (size_t i = 1; i < rows.size(); ++i)
        {
            const QStringList& row = rows[i];
            for (int column = 0; column < row.size(); ++column)
            {
                QTableWidgetItem* item = new QTableWidgetItem(row[column]);
                item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
                if (std::find(numericColumns.cbegin(), numericColumns.cend(), column) != numericColumns.cend())
                {
                    item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                }
                if (i - 1 < rowColors.size() && rowColors[i - 1].isValid())
                {
                    item->setForeground(rowColors[i - 1]);
                }
                table->setItem(int(i) - 1, column, item);
            }
        }
        table->resizeColumnsToContents();
    }

    static QColor getStatusColor(pdf::PDFRevisionChangeRow::Status status)
    {
        switch (status)
        {
            case pdf::PDFRevisionChangeRow::Status::Changed:
                return QColor(200, 110, 0);
            case pdf::PDFRevisionChangeRow::Status::Added:
                return QColor(0, 130, 30);
            case pdf::PDFRevisionChangeRow::Status::Removed:
                return QColor(200, 20, 20);
            case pdf::PDFRevisionChangeRow::Status::Unchanged:
                break;
        }
        return QColor();
    }

    static QTableWidget* createTable(const char* name, QWidget* parent)
    {
        QTableWidget* table = new QTableWidget(parent);
        table->setObjectName(name);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setAlternatingRowColors(true);
        table->verticalHeader()->setVisible(false);
        table->horizontalHeader()->setStretchLastSection(false);
        return table;
    }
};

PDFRevisionChangesDialog::PDFRevisionChangesDialog(pdf::PDFDrawWidgetProxy* proxy, const QString& title, QWidget* parent) :
    BaseClass(parent),
    m_proxy(proxy),
    m_title(title)
{
    setWindowTitle(tr("Revision Changes"));
    setObjectName("PDFRevisionChangesDialog");

    QVBoxLayout* mainLayout = new QVBoxLayout(this);

    // Baseline
    QHBoxLayout* baselineLayout = new QHBoxLayout();
    baselineLayout->addWidget(new QLabel(tr("Compare with"), this));
    m_baselineComboBox = new QComboBox(this);
    m_baselineComboBox->setObjectName("baselineComboBox");
    m_baselineComboBox->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_baselineComboBox->setToolTip(tr("Takeoff recorded before the sheets were replaced by a revision, or by Record Takeoff"));
    baselineLayout->addWidget(m_baselineComboBox, 1);
    m_recordButton = new QPushButton(tr("Record Takeoff..."), this);
    m_recordButton->setObjectName("recordButton");
    m_recordButton->setToolTip(tr("Keep the current counts and measurements in the document, so later changes can be compared with them"));
    baselineLayout->addWidget(m_recordButton);
    m_removeButton = new QPushButton(tr("Remove"), this);
    m_removeButton->setObjectName("removeButton");
    m_removeButton->setToolTip(tr("Remove the recorded takeoff from the document"));
    baselineLayout->addWidget(m_removeButton);
    m_otherFileButton = new QPushButton(tr("Other File..."), this);
    m_otherFileButton->setObjectName("otherFileButton");
    m_otherFileButton->setToolTip(tr("Compare with the takeoff of another file (an earlier revision of the plans with its takeoff)"));
    baselineLayout->addWidget(m_otherFileButton);
    mainLayout->addLayout(baselineLayout);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName("summaryLabel");
    m_summaryLabel->setWordWrap(true);
    mainLayout->addWidget(m_summaryLabel);

    m_changedOnlyCheckBox = new QCheckBox(tr("Show only the changed items"), this);
    m_changedOnlyCheckBox->setObjectName("changedOnlyCheckBox");
    mainLayout->addWidget(m_changedOnlyCheckBox);

    // Tables
    m_tabWidget = new QTabWidget(this);
    m_tabWidget->setObjectName("tabWidget");
    m_totalsTable = PDFRevisionChangesDialogHelper::createTable("totalsTable", m_tabWidget);
    m_sheetsTable = PDFRevisionChangesDialogHelper::createTable("sheetsTable", m_tabWidget);
    m_reviewTable = PDFRevisionChangesDialogHelper::createTable("reviewTable", m_tabWidget);
    m_reviewTable->setToolTip(tr("Markups in the areas of the drawings changed by the revision. Double-click shows the markup."));
    m_tabWidget->addTab(m_totalsTable, tr("Items"));
    m_tabWidget->addTab(m_sheetsTable, tr("By Sheet"));
    m_tabWidget->addTab(m_reviewTable, tr("Markups to Review"));
    mainLayout->addWidget(m_tabWidget, 1);

    m_progressBar = new QProgressBar(this);
    m_progressBar->setObjectName("progressBar");
    m_progressBar->setRange(0, 100);
    m_progressBar->setVisible(false);
    mainLayout->addWidget(m_progressBar);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName("statusLabel");
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setVisible(false);
    mainLayout->addWidget(m_statusLabel);

    // Buttons
    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_cloudsButton = buttonBox->addButton(tr("Cloud Changed Areas"), QDialogButtonBox::ActionRole);
    m_cloudsButton->setObjectName("cloudsButton");
    m_cloudsButton->setToolTip(tr("Add a revision cloud around each area of the drawings changed by the revision"));
    m_exportButton = buttonBox->addButton(tr("Change Order Report..."), QDialogButtonBox::ActionRole);
    m_exportButton->setObjectName("exportButton");
    m_exportButton->setToolTip(tr("Write the quantity changes as a PDF report, an Excel workbook or a CSV file"));
    mainLayout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::rejected, this, &PDFRevisionChangesDialog::reject);
    connect(m_baselineComboBox, &QComboBox::currentIndexChanged, this, [this]()
    {
        m_selectedId = m_baselineComboBox->currentData().toString();
        updateComparison();
    });
    connect(m_recordButton, &QPushButton::clicked, this, &PDFRevisionChangesDialog::onRecordClicked);
    connect(m_removeButton, &QPushButton::clicked, this, [this]()
    {
        const pdf::PDFTakeoffBaseline* baseline = getSelectedBaseline();
        if (baseline && QMessageBox::question(this, tr("Remove Takeoff"), tr("Remove the recorded takeoff '%1' from the document?").arg(baseline->name)) == QMessageBox::Yes)
        {
            removeSelectedBaseline();
        }
    });
    connect(m_otherFileButton, &QPushButton::clicked, this, &PDFRevisionChangesDialog::onOtherFileClicked);
    connect(m_changedOnlyCheckBox, &QCheckBox::toggled, this, &PDFRevisionChangesDialog::fillTables);
    connect(m_cloudsButton, &QPushButton::clicked, this, [this]()
    {
        const int count = addChangeClouds();
        showError(QString());
        m_statusLabel->setText(tr("%1 revision clouds added.").arg(count));
        m_statusLabel->setVisible(true);
    });
    connect(m_exportButton, &QPushButton::clicked, this, &PDFRevisionChangesDialog::onExportClicked);
    connect(m_reviewTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) { showReviewMarkup(row); });

    QSettings settings;
    settings.beginGroup("RevisionChanges");
    m_changedOnlyCheckBox->setChecked(settings.value("changedOnly", false).toBool());
    settings.endGroup();

    pdf::PDFWidgetUtils::scaleWidget(this, QSize(900, 560));
    updateUi();
}

PDFRevisionChangesDialog::~PDFRevisionChangesDialog()
{
    if (m_thread)
    {
        m_cancelled = true;
        m_thread->wait();
        delete m_thread;
        m_thread = nullptr;
    }

    QSettings settings;
    settings.beginGroup("RevisionChanges");
    settings.setValue("changedOnly", m_changedOnlyCheckBox->isChecked());
    settings.endGroup();
}

bool PDFRevisionChangesDialog::isOperationCancelled() const
{
    return m_cancelled;
}

void PDFRevisionChangesDialog::setDocument(const pdf::PDFDocument* document)
{
    m_document = document;
    updateBaselines();
}

void PDFRevisionChangesDialog::setEstimateLibrary(const pdf::PDFEstimateLibrary& library)
{
    m_estimateLibrary = library;
    updateComparison();
}

bool PDFRevisionChangesDialog::selectBaseline(const QString& id)
{
    const int index = m_baselineComboBox->findData(id);
    if (index < 0)
    {
        return false;
    }
    m_baselineComboBox->setCurrentIndex(index);
    return true;
}

const pdf::PDFTakeoffBaseline* PDFRevisionChangesDialog::getSelectedBaseline() const
{
    if (m_fileBaseline && m_fileBaseline->id == m_selectedId)
    {
        return &*m_fileBaseline;
    }

    for (const pdf::PDFTakeoffBaseline& baseline : m_baselines)
    {
        if (baseline.id == m_selectedId)
        {
            return &baseline;
        }
    }
    return nullptr;
}

void PDFRevisionChangesDialog::updateBaselines()
{
    m_baselines = pdf::PDFRevisionChanges::getBaselines(m_document);

    // The newest baseline is selected, when nothing was selected yet
    QString selectedId = m_selectedId;
    if (!getSelectedBaseline())
    {
        selectedId = !m_baselines.empty() ? m_baselines.back().id : QString();
    }

    QSignalBlocker blocker(m_baselineComboBox);
    m_baselineComboBox->clear();
    for (auto it = m_baselines.crbegin(); it != m_baselines.crend(); ++it)
    {
        QString text = it->name;
        if (it->created.isValid())
        {
            text = tr("%1 (%2)").arg(it->name, QLocale().toString(it->created, QLocale::ShortFormat));
        }
        m_baselineComboBox->addItem(text, it->id);
    }
    if (m_fileBaseline)
    {
        m_baselineComboBox->addItem(tr("File: %1").arg(m_fileBaseline->name), m_fileBaseline->id);
    }
    if (m_baselineComboBox->count() == 0)
    {
        m_baselineComboBox->addItem(tr("No recorded takeoff"), QString());
    }

    m_baselineComboBox->setCurrentIndex(qMax(0, m_baselineComboBox->findData(selectedId)));
    m_selectedId = m_baselineComboBox->currentData().toString();
    updateComparison();
}

void PDFRevisionChangesDialog::updateComparison()
{
    if (!m_estimateLibrary)
    {
        m_estimateLibrary = pdf::PDFEstimateLibrary::load();
    }

    const pdf::PDFTakeoffBaseline* baseline = getSelectedBaseline();
    const pdf::PDFEstimateLibrary* library = !m_estimateLibrary->assemblies.empty() ? &*m_estimateLibrary : nullptr;
    m_comparison = baseline ? pdf::PDFRevisionChanges::compare(m_document, *baseline, library) : pdf::PDFRevisionComparison();
    fillTables();
    updateUi();
}

void PDFRevisionChangesDialog::fillTables()
{
    const bool changedOnly = m_changedOnlyCheckBox->isChecked();
    const bool priced = m_comparison.priced;

    auto getColors = [changedOnly](const pdf::PDFRevisionChangeRows& rows)
    {
        std::vector<QColor> colors;
        for (const pdf::PDFRevisionChangeRow& row : rows)
        {
            if (!changedOnly || row.isChanged())
            {
                colors.push_back(PDFRevisionChangesDialogHelper::getStatusColor(row.status));
            }
        }
        return colors;
    };

    std::vector<int> numericColumns = { 3, 4, 5 };
    if (priced)
    {
        numericColumns.insert(numericColumns.end(), { 7, 8, 9 });
    }
    PDFRevisionChangesDialogHelper::fillTable(m_totalsTable, pdf::PDFRevisionChanges::createTable(m_comparison.totals, false, priced, changedOnly), numericColumns, getColors(m_comparison.totals));
    PDFRevisionChangesDialogHelper::fillTable(m_sheetsTable, pdf::PDFRevisionChanges::createTable(m_comparison.sheets, true, false, changedOnly), { 4, 5, 6 }, getColors(m_comparison.sheets));
    PDFRevisionChangesDialogHelper::fillTable(m_reviewTable, pdf::PDFRevisionChanges::createReviewTable(m_comparison.reviewMarkups), { }, { });

    m_tabWidget->setTabText(2, tr("Markups to Review (%1)").arg(m_comparison.reviewMarkups.size()));
}

void PDFRevisionChangesDialog::updateUi()
{
    const pdf::PDFTakeoffBaseline* baseline = getSelectedBaseline();
    const bool isStored = baseline && (!m_fileBaseline || baseline != &*m_fileBaseline);
    const bool running = isRunning();

    m_baselineComboBox->setEnabled(!running && baseline);
    m_recordButton->setEnabled(!running && m_document);
    m_removeButton->setEnabled(!running && isStored);
    m_otherFileButton->setEnabled(!running && m_document);
    m_cloudsButton->setEnabled(!running && baseline && baseline->getChangedAreaCount() > 0);
    m_exportButton->setEnabled(!running && baseline);
    m_progressBar->setVisible(running);

    if (!baseline)
    {
        m_summaryLabel->setText(tr("No takeoff to compare with. A takeoff is recorded, when sheets are replaced by a new revision (Replace Sheets), or by Record Takeoff. "
                                   "Update the counts and measurements on the new sheets, then the changes are shown here. Other File compares with the takeoff of another file."));
        return;
    }

    QString summary = tr("%1 of %2 items changed").arg(m_comparison.getChangedCount()).arg(m_comparison.totals.size());
    if (!m_comparison.revision.isEmpty())
    {
        summary += tr(", %1 sheets replaced by %2").arg(m_comparison.changedSheetCount).arg(m_comparison.revision);
    }
    if (m_comparison.changedSheetCount > 0)
    {
        summary += tr(", changed areas of the drawings: %1, markups in them to review: %2").arg(m_comparison.changedAreaCount).arg(m_comparison.reviewMarkups.size());
    }
    if (m_comparison.priced)
    {
        summary += tr(", estimate %1 -> %2 (%3)").arg(pdf::PDFEstimator::formatCurrency(m_comparison.previousTotalCost),
                                                      pdf::PDFEstimator::formatCurrency(m_comparison.currentTotalCost),
                                                      pdf::PDFEstimator::formatCurrency(m_comparison.currentTotalCost - m_comparison.previousTotalCost));
    }
    summary += QStringLiteral(".");
    m_summaryLabel->setText(summary);
}

void PDFRevisionChangesDialog::showError(const QString& errorMessage)
{
    m_errorMessage = errorMessage;
    m_statusLabel->setText(errorMessage);
    m_statusLabel->setStyleSheet(errorMessage.isEmpty() ? QString() : QStringLiteral("color: #c00000;"));
    m_statusLabel->setVisible(!errorMessage.isEmpty());
}

void PDFRevisionChangesDialog::modify(const std::function<void(pdf::PDFDocumentBuilder*)>& function)
{
    if (!m_document)
    {
        return;
    }

    pdf::PDFDocumentModifier modifier(m_document);
    function(modifier.getBuilder());
    modifier.markAnnotationsChanged();
    if (modifier.finalize())
    {
        // The window sets the new document back by setDocument
        Q_EMIT documentModified(pdf::PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    }
}

void PDFRevisionChangesDialog::recordBaseline(const QString& name)
{
    if (!m_document)
    {
        return;
    }

    const pdf::PDFTakeoffBaseline baseline = pdf::PDFRevisionChanges::createBaseline(m_document, name);
    m_selectedId = baseline.id;
    modify([&baseline](pdf::PDFDocumentBuilder* builder) { pdf::PDFRevisionChanges::addBaseline(builder, baseline); });
}

void PDFRevisionChangesDialog::removeSelectedBaseline()
{
    const pdf::PDFTakeoffBaseline* baseline = getSelectedBaseline();
    if (!baseline || (m_fileBaseline && baseline == &*m_fileBaseline))
    {
        return;
    }

    const QString id = baseline->id;
    m_selectedId.clear();
    modify([id](pdf::PDFDocumentBuilder* builder) { pdf::PDFRevisionChanges::removeBaseline(builder, id); });
}

int PDFRevisionChangesDialog::addChangeClouds()
{
    const pdf::PDFTakeoffBaseline* baseline = getSelectedBaseline();
    if (!baseline || !m_document)
    {
        return 0;
    }

    int count = 0;
    const pdf::PDFTakeoffBaseline copy = *baseline;
    modify([this, &copy, &count](pdf::PDFDocumentBuilder* builder) { count = pdf::PDFRevisionChanges::addChangeClouds(builder, m_document, copy, pdf::PDFAuthorSettings::getAuthorName()); });
    return count;
}

void PDFRevisionChangesDialog::onRecordClicked()
{
    bool ok = false;
    const QString defaultName = tr("Takeoff of %1").arg(QLocale().toString(QDateTime::currentDateTime(), QLocale::ShortFormat));
    const QString name = QInputDialog::getText(this, tr("Record Takeoff"), tr("Name of the recorded takeoff:"), QLineEdit::Normal, defaultName, &ok);
    if (ok)
    {
        recordBaseline(name);
    }
}

bool PDFRevisionChangesDialog::compareWithFile(const QString& fileName)
{
    if (isRunning() || !m_document)
    {
        return false;
    }

    pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    pdf::PDFDocument document = reader.readFromFile(fileName);
    if (reader.getReadingResult() != pdf::PDFDocumentReader::Result::OK)
    {
        const QString reason = reader.getReadingResult() == pdf::PDFDocumentReader::Result::Cancelled ? tr("The document is protected by a password.") : reader.getErrorMessage();
        showError(tr("Cannot open document '%1'. %2").arg(QFileInfo(fileName).fileName(), reason));
        return false;
    }

    m_otherDocument = std::move(document);
    m_otherFileName = fileName;
    m_cancelled = false;
    m_threadError.clear();
    showError(QString());
    m_statusLabel->setText(tr("Comparing the sheets with '%1'...").arg(QFileInfo(fileName).fileName()));
    m_statusLabel->setVisible(true);

    m_progress = new pdf::PDFProgress(this);
    connect(m_progress, &pdf::PDFProgress::progressStep, m_progressBar, &QProgressBar::setValue, Qt::QueuedConnection);
    m_progressBar->setValue(0);

    // The document of the window can change while the thread runs, the thread uses its own copy
    auto currentDocument = std::make_shared<pdf::PDFDocument>(*m_document);
    const QString name = QFileInfo(fileName).fileName();
    m_thread = QThread::create([this, currentDocument, name]()
    {
        // An exception must not leave the thread, it would end the application
        try
        {
            m_threadBaseline = pdf::PDFRevisionChanges::createBaseline(&*m_otherDocument, currentDocument.get(), name, true, this, m_progress);
        }
        catch (const std::bad_alloc&)
        {
            m_threadError = tr("Not enough memory to compare the sheets.");
        }
        catch (const pdf::PDFException& exception)
        {
            m_threadError = exception.getMessage();
        }
        catch (const std::exception& exception)
        {
            m_threadError = tr("The sheets can't be compared. %1").arg(QString::fromLocal8Bit(exception.what()));
        }
    });
    connect(m_thread, &QThread::finished, this, &PDFRevisionChangesDialog::onThreadFinished, Qt::QueuedConnection);
    m_thread->start();
    updateUi();
    return true;
}

void PDFRevisionChangesDialog::onThreadFinished()
{
    if (!m_thread)
    {
        return;
    }

    m_thread->wait();
    delete m_thread;
    m_thread = nullptr;
    delete m_progress;
    m_progress = nullptr;
    m_otherDocument.reset();
    m_statusLabel->setVisible(false);

    if (m_closeAfterCancel)
    {
        BaseClass::reject();
        return;
    }

    if (m_cancelled)
    {
        showError(tr("The comparison was cancelled."));
    }
    else if (!m_threadError.isEmpty())
    {
        showError(m_threadError);
    }
    else
    {
        m_fileBaseline = std::move(m_threadBaseline);
        m_selectedId = m_fileBaseline->id;
    }

    m_threadBaseline = pdf::PDFTakeoffBaseline();
    updateBaselines();
    Q_EMIT comparisonFinished();
}

void PDFRevisionChangesDialog::onOtherFileClicked()
{
    QSettings settings;
    settings.beginGroup("RevisionChanges");
    const QString directory = settings.value("directory").toString();
    settings.endGroup();

    const QString fileName = QFileDialog::getOpenFileName(this, tr("Open File with the Earlier Takeoff"), directory, tr("Portable Document (*.pdf);;All files (*.*)"));
    if (!fileName.isEmpty() && compareWithFile(fileName))
    {
        settings.beginGroup("RevisionChanges");
        settings.setValue("directory", QFileInfo(fileName).absolutePath());
        settings.endGroup();
    }
}

bool PDFRevisionChangesDialog::exportFile(const QString& fileName, QString* errorMessage) const
{
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    if (suffix == QLatin1String("pdf"))
    {
        return pdf::PDFRevisionChanges::writePdfReport(fileName, m_title, m_comparison, errorMessage);
    }

    if (suffix == QLatin1String("xlsx"))
    {
        return pdf::PDFRevisionChanges::createWorkbook(m_comparison, m_title).writeFile(fileName, false, errorMessage);
    }

    QFile file(fileName);
    if (!file.open(QFile::WriteOnly | QFile::Truncate))
    {
        if (errorMessage)
        {
            *errorMessage = tr("Can't write the file '%1': %2").arg(fileName, file.errorString());
        }
        return false;
    }

    // UTF-8 with the byte order mark, so the spreadsheets read the characters right
    file.write("\xEF\xBB\xBF");
    file.write(pdf::PDFRevisionChanges::createCsv(m_comparison).toUtf8());
    return true;
}

void PDFRevisionChangesDialog::onExportClicked()
{
    QSettings settings;
    settings.beginGroup("RevisionChanges");
    const QString directory = settings.value("exportDirectory").toString();
    settings.endGroup();

    QString selectedFilter;
    const QString defaultName = QDir(directory).filePath(tr("Change Order.pdf"));
    const QString fileName = QFileDialog::getSaveFileName(this, tr("Change Order Report"), defaultName,
                                                          tr("PDF report (*.pdf);;Excel workbook (*.xlsx);;CSV file (*.csv)"), &selectedFilter);
    if (fileName.isEmpty())
    {
        return;
    }

    // The file dialog has asked about replacing an existing file
    if (m_outputFileCheck && !m_outputFileCheck(fileName, true, this))
    {
        return;
    }

    QString errorMessage;
    if (!exportFile(fileName, &errorMessage))
    {
        showError(errorMessage);
        return;
    }

    showError(QString());
    m_statusLabel->setText(tr("Report written to '%1'.").arg(QDir::toNativeSeparators(fileName)));
    m_statusLabel->setVisible(true);

    settings.beginGroup("RevisionChanges");
    settings.setValue("exportDirectory", QFileInfo(fileName).absolutePath());
    settings.endGroup();
}

void PDFRevisionChangesDialog::showReviewMarkup(int row)
{
    if (row < 0 || row >= int(m_comparison.reviewMarkups.size()) || !m_proxy)
    {
        return;
    }

    const pdf::PDFMarkupsListItem& item = m_comparison.reviewMarkups[size_t(row)].item;
    const QRectF rectangle = m_comparison.reviewMarkups[size_t(row)].changedArea.united(item.rectangle.normalized());

    // The markup with the changed area and some of its surroundings (a count marker
    // is a few pixels large, when the whole sheet is displayed)
    const qreal margin = qMax<qreal>(72.0, 2.0 * qMax(rectangle.width(), rectangle.height()));
    m_proxy->zoomToPageRectangle(item.pageIndex, rectangle.adjusted(-margin, -margin, margin, margin));
    if (pdf::PDFWidgetAnnotationManager* annotationManager = m_proxy->getAnnotationManager())
    {
        annotationManager->setSelectedAnnotations({ item.annotation });
    }
}

void PDFRevisionChangesDialog::reject()
{
    if (isRunning())
    {
        m_cancelled = true;
        m_closeAfterCancel = true;
        m_statusLabel->setText(tr("Cancelling..."));
        return;
    }

    BaseClass::reject();
}

}   // namespace pdfviewer
