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

#include "pdfsheetreplacedialog.h"
#include "pdfdocumentreader.h"
#include "pdfexception.h"
#include "pdfmarkupslist.h"
#include "pdfprogress.h"
#include "pdfwidgetutils.h"

#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
#include <QCheckBox>
#include <QPushButton>
#include <QProgressBar>
#include <QGroupBox>
#include <QFormLayout>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QDialogButtonBox>
#include <QTableWidget>
#include <QHeaderView>
#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <QThread>
#include <QDir>

#include <cmath>
#include <new>

namespace pdfviewer
{

PDFSheetReplaceDialog::PDFSheetReplaceDialog(const pdf::PDFDocument* document, pdf::PDFInteger currentPageIndex, QWidget* parent) :
    BaseClass(parent),
    m_document(document),
    m_currentPageIndex(currentPageIndex)
{
    setWindowTitle(tr("Replace Sheets"));
    setObjectName("PDFSheetReplaceDialog");

    QVBoxLayout* mainLayout = new QVBoxLayout(this);

    QLabel* introLabel = new QLabel(tr("Replace sheets by a new revision and keep the work done on them. Markups, counts, "
                                       "measurements, scales and scale regions stay on the sheets and move with the drawing, "
                                       "when the new revision is shifted on the paper. The change can be undone."), this);
    introLabel->setWordWrap(true);
    mainLayout->addWidget(introLabel);

    // Revision
    QGroupBox* revisionGroupBox = new QGroupBox(tr("New revision"), this);
    QHBoxLayout* revisionLayout = new QHBoxLayout(revisionGroupBox);
    m_fileEdit = new QLineEdit(revisionGroupBox);
    m_fileEdit->setObjectName("fileEdit");
    m_fileEdit->setReadOnly(true);
    m_fileEdit->setPlaceholderText(tr("Choose the PDF file of the new revision"));
    m_browseButton = new QPushButton(tr("Browse..."), revisionGroupBox);
    m_browseButton->setObjectName("browseButton");
    revisionLayout->addWidget(m_fileEdit, 1);
    revisionLayout->addWidget(m_browseButton);
    mainLayout->addWidget(revisionGroupBox);

    // Sheets
    QGroupBox* sheetsGroupBox = new QGroupBox(tr("Sheets"), this);
    QVBoxLayout* sheetsLayout = new QVBoxLayout(sheetsGroupBox);
    m_table = new QTableWidget(sheetsGroupBox);
    m_table->setObjectName("sheetsTable");
    m_table->setColumnCount(3);
    m_table->setHorizontalHeaderLabels({ tr("Sheet"), tr("Replace with"), tr("Markups") });
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    m_table->setMinimumHeight(pdf::PDFWidgetUtils::scaleDPI_y(this, 200));
    sheetsLayout->addWidget(m_table, 1);

    QHBoxLayout* pairLayout = new QHBoxLayout();
    m_pairByNamesButton = new QPushButton(tr("Match by Sheet Names"), sheetsGroupBox);
    m_pairByNamesButton->setObjectName("pairByNamesButton");
    m_pairByNamesButton->setToolTip(tr("Sheets with the same sheet number (page label or bookmark) are paired, the others in their order"));
    m_pairByOrderButton = new QPushButton(tr("Match by Order"), sheetsGroupBox);
    m_pairByOrderButton->setObjectName("pairByOrderButton");
    m_pairByOrderButton->setToolTip(tr("The first sheet is replaced by the first sheet of the revision, the second by the second, ..."));
    m_keepAllButton = new QPushButton(tr("Keep All"), sheetsGroupBox);
    m_keepAllButton->setObjectName("keepAllButton");
    m_keepAllButton->setToolTip(tr("No sheet is replaced, choose the sheets one by one"));
    pairLayout->addWidget(m_pairByNamesButton);
    pairLayout->addWidget(m_pairByOrderButton);
    pairLayout->addWidget(m_keepAllButton);
    pairLayout->addStretch(1);
    sheetsLayout->addLayout(pairLayout);
    mainLayout->addWidget(sheetsGroupBox, 1);

    // Settings
    QGroupBox* settingsGroupBox = new QGroupBox(tr("Settings"), this);
    QFormLayout* settingsLayout = new QFormLayout(settingsGroupBox);
    m_alignmentComboBox = new QComboBox(settingsGroupBox);
    m_alignmentComboBox->setObjectName("alignmentComboBox");
    m_alignmentComboBox->addItem(tr("Automatic (find the shift of the drawing)"), int(pdf::PDFVisualCompareSettings::Alignment::Automatic));
    m_alignmentComboBox->addItem(tr("Top left corners"), int(pdf::PDFVisualCompareSettings::Alignment::PageOrigin));
    m_alignmentComboBox->addItem(tr("Page centers"), int(pdf::PDFVisualCompareSettings::Alignment::PageCenter));
    settingsLayout->addRow(tr("Alignment"), m_alignmentComboBox);
    m_moveMarkupsCheckBox = new QCheckBox(tr("Move the markups with the drawing"), settingsGroupBox);
    m_moveMarkupsCheckBox->setObjectName("moveMarkupsCheckBox");
    settingsLayout->addRow(QString(), m_moveMarkupsCheckBox);
    m_keepScaleRegionsCheckBox = new QCheckBox(tr("Keep the scale regions drawn on the sheets"), settingsGroupBox);
    m_keepScaleRegionsCheckBox->setObjectName("keepScaleRegionsCheckBox");
    settingsLayout->addRow(QString(), m_keepScaleRegionsCheckBox);
    m_recordBaselineCheckBox = new QCheckBox(tr("Record the takeoff and the changed areas for Revision Changes"), settingsGroupBox);
    m_recordBaselineCheckBox->setObjectName("recordBaselineCheckBox");
    m_recordBaselineCheckBox->setToolTip(tr("The counts and measurements before the replacement are kept in the document, so Revision Changes can report the quantities, which changed, and the markups in the changed areas of the drawings"));
    settingsLayout->addRow(QString(), m_recordBaselineCheckBox);
    mainLayout->addWidget(settingsGroupBox);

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

    m_buttonBox = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    m_replaceButton = m_buttonBox->addButton(tr("Replace"), QDialogButtonBox::AcceptRole);
    m_replaceButton->setObjectName("replaceButton");
    mainLayout->addWidget(m_buttonBox);

    connect(m_browseButton, &QPushButton::clicked, this, &PDFSheetReplaceDialog::browse);
    connect(m_pairByNamesButton, &QPushButton::clicked, this, &PDFSheetReplaceDialog::pairByNames);
    connect(m_pairByOrderButton, &QPushButton::clicked, this, &PDFSheetReplaceDialog::pairByOrder);
    connect(m_keepAllButton, &QPushButton::clicked, this, [this]()
    {
        for (int row = 0; row < m_table->rowCount(); ++row)
        {
            setRevisionPage(row, -1);
        }
    });
    connect(m_buttonBox, &QDialogButtonBox::accepted, this, &PDFSheetReplaceDialog::startReplace);
    connect(m_buttonBox, &QDialogButtonBox::rejected, this, &PDFSheetReplaceDialog::reject);

    loadSettings();
    fillTable();
    updateUi();

    pdf::PDFWidgetUtils::scaleWidget(this, QSize(760, 640));
    pdf::PDFWidgetUtils::style(this);
}

PDFSheetReplaceDialog::~PDFSheetReplaceDialog()
{
    if (m_thread)
    {
        m_cancelled = true;
        m_thread->wait();
        delete m_thread;
        m_thread = nullptr;
    }
}

bool PDFSheetReplaceDialog::isOperationCancelled() const
{
    return m_cancelled;
}

pdf::PDFSheetReplaceSettings PDFSheetReplaceDialog::getSettings() const
{
    pdf::PDFSheetReplaceSettings settings;
    settings.alignment = static_cast<pdf::PDFVisualCompareSettings::Alignment>(m_alignmentComboBox->currentData().toInt());
    settings.moveMarkups = m_moveMarkupsCheckBox->isChecked();
    settings.keepScaleRegions = m_keepScaleRegionsCheckBox->isChecked();
    settings.recordBaseline = m_recordBaselineCheckBox->isChecked();
    settings.revisionName = QFileInfo(m_revisionFileName).fileName();
    return settings;
}

QComboBox* PDFSheetReplaceDialog::getRevisionComboBox(int row) const
{
    return qobject_cast<QComboBox*>(m_table->cellWidget(row, 1));
}

pdf::PDFSheetReplacePairs PDFSheetReplaceDialog::getPairs() const
{
    pdf::PDFSheetReplacePairs pairs;
    for (int row = 0; row < m_table->rowCount(); ++row)
    {
        QComboBox* comboBox = getRevisionComboBox(row);
        const pdf::PDFInteger revisionPageIndex = comboBox ? comboBox->currentData().toLongLong() : -1;
        if (revisionPageIndex >= 0)
        {
            pairs.push_back(pdf::PDFSheetReplacePair{ row, revisionPageIndex });
        }
    }
    return pairs;
}

void PDFSheetReplaceDialog::setRevisionPage(pdf::PDFInteger pageIndex, pdf::PDFInteger revisionPageIndex)
{
    if (QComboBox* comboBox = getRevisionComboBox(int(pageIndex)))
    {
        comboBox->setCurrentIndex(qMax(0, comboBox->findData(qlonglong(revisionPageIndex))));
    }
}

void PDFSheetReplaceDialog::pairByNames()
{
    if (!m_revision)
    {
        return;
    }

    for (int row = 0; row < m_table->rowCount(); ++row)
    {
        setRevisionPage(row, -1);
    }
    for (const pdf::PDFSheetReplacePair& pair : pdf::PDFSheetReplace::createPairs(m_document, &*m_revision))
    {
        setRevisionPage(pair.pageIndex, pair.revisionPageIndex);
    }
    updateUi();
}

void PDFSheetReplaceDialog::pairByOrder()
{
    if (!m_revision)
    {
        return;
    }

    const pdf::PDFInteger revisionPageCount = pdf::PDFInteger(m_revision->getCatalog()->getPageCount());
    for (int row = 0; row < m_table->rowCount(); ++row)
    {
        setRevisionPage(row, row < revisionPageCount ? row : -1);
    }
    updateUi();
}

bool PDFSheetReplaceDialog::setRevisionFileName(const QString& fileName)
{
    pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    pdf::PDFDocument document = reader.readFromFile(fileName);
    if (reader.getReadingResult() != pdf::PDFDocumentReader::Result::OK)
    {
        const QString reason = reader.getReadingResult() == pdf::PDFDocumentReader::Result::Cancelled ? tr("The document is protected by a password.") : reader.getErrorMessage();
        showError(tr("Cannot open document '%1'. %2").arg(QFileInfo(fileName).fileName(), reason));
        return false;
    }

    if (document.getCatalog()->getPageCount() == 0)
    {
        showError(tr("Document '%1' has no pages.").arg(QFileInfo(fileName).fileName()));
        return false;
    }

    m_revision = std::move(document);
    m_revisionFileName = fileName;
    m_fileEdit->setText(QDir::toNativeSeparators(fileName));
    showError(QString());
    fillTable();
    pairByNames();
    return true;
}

void PDFSheetReplaceDialog::browse()
{
    QSettings settings;
    settings.beginGroup("SheetReplace");
    QString directory = settings.value("directory").toString();
    settings.endGroup();

    if (directory.isEmpty() && !m_documentFileName.isEmpty())
    {
        directory = QFileInfo(m_documentFileName).absolutePath();
    }

    const QString fileName = QFileDialog::getOpenFileName(this, tr("Open New Revision"), directory, tr("Portable Document (*.pdf);;All files (*.*)"));
    if (!fileName.isEmpty() && setRevisionFileName(fileName))
    {
        settings.beginGroup("SheetReplace");
        settings.setValue("directory", QFileInfo(fileName).absolutePath());
        settings.endGroup();
    }
}

void PDFSheetReplaceDialog::fillTable()
{
    const QStringList names = pdf::PDFMarkupsList::getSheetNames(m_document);
    const QStringList revisionNames = m_revision ? pdf::PDFMarkupsList::getSheetNames(&*m_revision) : QStringList();
    const pdf::PDFCatalog* catalog = m_document->getCatalog();

    // Old combo boxes are deleted later, they must not be found by their names
    for (int row = 0; row < m_table->rowCount(); ++row)
    {
        if (QWidget* widget = m_table->cellWidget(row, 1))
        {
            widget->setObjectName(QString());
        }
    }
    m_table->setRowCount(0);
    m_table->setRowCount(names.size());
    for (int row = 0; row < names.size(); ++row)
    {
        QString sheetText = names[row];
        if (sheetText != tr("Page %1").arg(row + 1))
        {
            sheetText = tr("%1 (page %2)").arg(sheetText).arg(row + 1);
        }
        QTableWidgetItem* sheetItem = new QTableWidgetItem(sheetText);
        sheetItem->setFlags(Qt::ItemIsEnabled);
        m_table->setItem(row, 0, sheetItem);

        QComboBox* comboBox = new QComboBox(m_table);
        comboBox->setObjectName(QString("revisionComboBox%1").arg(row));
        comboBox->addItem(tr("Keep this sheet"), qlonglong(-1));
        for (int revisionRow = 0; revisionRow < revisionNames.size(); ++revisionRow)
        {
            QString revisionText = revisionNames[revisionRow];
            if (revisionText != tr("Page %1").arg(revisionRow + 1))
            {
                revisionText = tr("%1 (page %2)").arg(revisionText).arg(revisionRow + 1);
            }
            comboBox->addItem(revisionText, qlonglong(revisionRow));
        }
        connect(comboBox, &QComboBox::currentIndexChanged, this, &PDFSheetReplaceDialog::updateUi);
        pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(comboBox);
        m_table->setCellWidget(row, 1, comboBox);

        const pdf::PDFPage* page = catalog->getPage(row);
        int markupCount = 0;
        for (const pdf::PDFObjectReference& annotation : page->getAnnotations())
        {
            const pdf::PDFDictionary* dictionary = m_document->getDictionaryFromObject(pdf::PDFObject::createReference(annotation));
            pdf::PDFDocumentDataLoaderDecorator loader(m_document);
            const QByteArray subtype = dictionary ? loader.readNameFromDictionary(dictionary, "Subtype") : QByteArray();
            if (!subtype.isEmpty() && subtype != "Popup" && subtype != "Link" && subtype != "Widget" &&
                !pdf::PDFSheetReplace::isDrawingAnnotation(&m_document->getStorage(), dictionary))
            {
                ++markupCount;
            }
        }
        QTableWidgetItem* markupsItem = new QTableWidgetItem(QString::number(markupCount));
        markupsItem->setFlags(Qt::ItemIsEnabled);
        markupsItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_table->setItem(row, 2, markupsItem);
    }

    if (m_currentPageIndex >= 0 && m_currentPageIndex < m_table->rowCount())
    {
        m_table->scrollToItem(m_table->item(int(m_currentPageIndex), 0));
    }
}

void PDFSheetReplaceDialog::updateUi()
{
    const bool running = isRunning();
    const bool hasRevision = m_revision.has_value();
    m_browseButton->setEnabled(!running);
    m_table->setEnabled(!running && hasRevision);
    m_pairByNamesButton->setEnabled(!running && hasRevision);
    m_pairByOrderButton->setEnabled(!running && hasRevision);
    m_keepAllButton->setEnabled(!running && hasRevision);
    m_alignmentComboBox->setEnabled(!running);
    m_moveMarkupsCheckBox->setEnabled(!running);
    m_keepScaleRegionsCheckBox->setEnabled(!running);
    m_progressBar->setVisible(running);

    const size_t count = (hasRevision && !running) ? getPairs().size() : 0;
    m_replaceButton->setEnabled(count > 0);
    m_replaceButton->setText(count > 0 ? tr("Replace %1 Sheets").arg(count) : tr("Replace"));
}

void PDFSheetReplaceDialog::showError(const QString& errorMessage)
{
    m_errorMessage = errorMessage;
    m_statusLabel->setText(errorMessage);
    m_statusLabel->setStyleSheet(errorMessage.isEmpty() ? QString() : QStringLiteral("color: #c00000;"));
    m_statusLabel->setVisible(!errorMessage.isEmpty());
}

void PDFSheetReplaceDialog::loadSettings()
{
    const pdf::PDFSheetReplaceSettings defaults;
    QSettings settings;
    settings.beginGroup("SheetReplace");
    m_alignmentComboBox->setCurrentIndex(qMax(0, m_alignmentComboBox->findData(settings.value("alignment", int(defaults.alignment)).toInt())));
    m_moveMarkupsCheckBox->setChecked(settings.value("moveMarkups", defaults.moveMarkups).toBool());
    m_keepScaleRegionsCheckBox->setChecked(settings.value("keepScaleRegions", defaults.keepScaleRegions).toBool());
    m_recordBaselineCheckBox->setChecked(settings.value("recordBaseline", defaults.recordBaseline).toBool());
    settings.endGroup();
}

void PDFSheetReplaceDialog::saveSettings()
{
    const pdf::PDFSheetReplaceSettings current = getSettings();
    QSettings settings;
    settings.beginGroup("SheetReplace");
    settings.setValue("alignment", int(current.alignment));
    settings.setValue("moveMarkups", current.moveMarkups);
    settings.setValue("keepScaleRegions", current.keepScaleRegions);
    settings.setValue("recordBaseline", current.recordBaseline);
    settings.endGroup();
}

void PDFSheetReplaceDialog::startReplace()
{
    if (isRunning() || !m_revision)
    {
        return;
    }

    const pdf::PDFSheetReplacePairs pairs = getPairs();
    if (pairs.empty())
    {
        showError(tr("Choose the sheets to replace."));
        return;
    }

    const pdf::PDFSheetReplaceSettings settings = getSettings();
    m_cancelled = false;
    m_result = pdf::PDFSheetReplaceResult();

    m_progress = new pdf::PDFProgress(this);
    connect(m_progress, &pdf::PDFProgress::progressStep, m_progressBar, &QProgressBar::setValue, Qt::QueuedConnection);
    m_progressBar->setValue(0);
    m_statusLabel->setStyleSheet(QString());
    m_statusLabel->setText(tr("Aligning and replacing %1 sheets...").arg(pairs.size()));
    m_statusLabel->setVisible(true);

    m_thread = QThread::create([this, settings, pairs]()
    {
        // An exception must not leave the thread, it would end the application
        try
        {
            pdf::PDFSheetReplace sheetReplace(m_document, &*m_revision, settings);
            sheetReplace.setOperationControl(this);
            sheetReplace.setProgress(m_progress);
            m_result = sheetReplace.replace(pairs);
        }
        catch (const std::bad_alloc&)
        {
            m_result.errorMessage = tr("Not enough memory to compare the sheets.");
        }
        catch (const pdf::PDFException& exception)
        {
            m_result.errorMessage = exception.getMessage();
        }
        catch (const std::exception& exception)
        {
            m_result.errorMessage = tr("The sheets can't be compared. %1").arg(QString::fromLocal8Bit(exception.what()));
        }
    });
    connect(m_thread, &QThread::finished, this, &PDFSheetReplaceDialog::onThreadFinished, Qt::QueuedConnection);
    m_thread->start();
    updateUi();
}

void PDFSheetReplaceDialog::onThreadFinished()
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
    updateUi();

    if (m_closeAfterCancel)
    {
        Q_EMIT replaceFinished();
        BaseClass::reject();
        return;
    }

    if (m_result.cancelled)
    {
        showError(tr("The replacement was cancelled."));
        Q_EMIT replaceFinished();
        return;
    }

    if (!m_result.isSuccess())
    {
        showError(m_result.errorMessage);
        Q_EMIT replaceFinished();
        return;
    }

    saveSettings();
    Q_EMIT replaceFinished();
    accept();
}

QString PDFSheetReplaceDialog::getResultSummary() const
{
    const int replaced = m_result.getReplacedCount();
    int moved = 0;
    int notAligned = 0;
    pdf::PDFReal largestShift = 0.0;
    for (const pdf::PDFSheetReplacePageResult& page : m_result.pages)
    {
        if (page.isSuccess())
        {
            moved += page.movedMarkupCount;
            notAligned += page.alignmentError.isEmpty() ? 0 : 1;
            largestShift = qMax(largestShift, std::hypot(page.shiftMM.x(), page.shiftMM.y()));
        }
    }

    QString summary = tr("%n sheet(s) replaced", nullptr, replaced) + tr(", %n markup(s) kept", nullptr, m_result.getKeptMarkupCount());
    if (moved > 0)
    {
        summary += tr(", %n moved with the drawing", nullptr, moved) + tr(" (largest shift %1 mm)").arg(QString::number(largestShift, 'f', 1));
    }
    summary += QStringLiteral(".");
    if (notAligned > 0)
    {
        summary += QStringLiteral(" ") + tr("%n sheet(s) could not be aligned and were placed at the page corner.", nullptr, notAligned);
    }
    if (!m_result.baselineId.isEmpty())
    {
        summary += QStringLiteral(" ") + tr("%n changed area(s) found. Update the takeoff on the new sheets, then Revision Changes shows what changed.", nullptr, m_result.getChangedAreaCount());
    }
    return summary;
}

void PDFSheetReplaceDialog::reject()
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
