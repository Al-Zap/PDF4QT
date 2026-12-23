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

#include "pdflinkedworkbookdialog.h"
#include "pdfprogramcontroller.h"
#include "pdfdocumentbuilder.h"
#include "pdfwidgetutils.h"

#include <QAction>
#include <QCheckBox>
#include <QClipboard>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace pdfviewer
{

/// Workbooks confirmed by the user, stored in the settings of the application
class PDFLinkedWorkbookControllerHelper
{
public:
    PDFLinkedWorkbookControllerHelper() = delete;

    static constexpr const char* SETTINGS_KEY = "LinkedWorkbook/Confirmed";
    static constexpr int MAXIMAL_CONFIRMED_COUNT = 500;

    static QString getKey(const QString& documentFileName, const QString& workbookFileName)
    {
        // The character | can't be a part of a file name on Windows
        return QDir::cleanPath(documentFileName) + QChar('|') + QDir::cleanPath(workbookFileName);
    }

    static QStringList getConfirmed()
    {
        const QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
        return settings.value(QLatin1String(SETTINGS_KEY)).toStringList();
    }
};

PDFLinkedWorkbookDialog::PDFLinkedWorkbookDialog(const pdf::PDFLinkedWorkbookSettings& settings,
                                                 const QString& suggestedFileName,
                                                 const pdf::PDFXlsxWorkbook& workbook,
                                                 QWidget* parent) :
    BaseClass(parent)
{
    setWindowTitle(tr("Linked Workbook"));
    setObjectName("PDFLinkedWorkbookDialog");

    QVBoxLayout* layout = new QVBoxLayout(this);

    QLabel* descriptionLabel = new QLabel(tr("The takeoff of this document is written into the Excel workbook: the sheets Takeoff Summary, "
                                             "All Markups and a sheet for each sheet of the plan set. Your own sheets (bid, pricing) are kept. "
                                             "Use the named cells in their formulas, for example =%1*450 - the names stay valid, when items "
                                             "are added or removed, and an item removed from the takeoff becomes 0.")
                                          .arg(workbook.getDefinedNames().empty() ? QStringLiteral("LT_1_Count") : workbook.getDefinedNames().front().name), this);
    descriptionLabel->setWordWrap(true);
    layout->addWidget(descriptionLabel);

    QGridLayout* fileLayout = new QGridLayout();
    fileLayout->addWidget(new QLabel(tr("Workbook:"), this), 0, 0);
    m_fileNameEdit = new QLineEdit(this);
    m_fileNameEdit->setObjectName("fileNameEdit");
    m_fileNameEdit->setText(QDir::toNativeSeparators(settings.isValid() ? settings.fileName : suggestedFileName));
    fileLayout->addWidget(m_fileNameEdit, 0, 1);
    QPushButton* browseButton = new QPushButton(tr("Browse..."), this);
    browseButton->setObjectName("browseButton");
    fileLayout->addWidget(browseButton, 0, 2);
    layout->addLayout(fileLayout);

    m_updateOnSaveCheckBox = new QCheckBox(tr("Update the workbook each time the document is saved"), this);
    m_updateOnSaveCheckBox->setObjectName("updateOnSaveCheckBox");
    m_updateOnSaveCheckBox->setChecked(!settings.isValid() || settings.updateOnSave);
    layout->addWidget(m_updateOnSaveCheckBox);

    m_namesTable = new QTableWidget(this);
    m_namesTable->setObjectName("namesTable");
    m_namesTable->setColumnCount(5);
    m_namesTable->setHorizontalHeaderLabels({ tr("Named Cell"), tr("Item"), tr("Quantity"), tr("Total"), tr("Unit") });
    m_namesTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_namesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_namesTable->verticalHeader()->hide();
    m_namesTable->horizontalHeader()->setStretchLastSection(true);

    const std::vector<pdf::PDFXlsxWorkbook::DefinedName>& definedNames = workbook.getDefinedNames();
    m_namesTable->setRowCount(int(definedNames.size()));
    for (int i = 0; i < int(definedNames.size()); ++i)
    {
        const pdf::PDFXlsxWorkbook::DefinedName& definedName = definedNames[i];
        auto getCell = [&workbook, &definedName](int column) -> const pdf::PDFXlsxWorkbook::Cell*
        {
            for (const pdf::PDFXlsxWorkbook::Sheet& sheet : workbook.getSheets())
            {
                if (sheet.name == definedName.sheet && definedName.row < int(sheet.rows.size()) && column < int(sheet.rows[definedName.row].size()))
                {
                    return &sheet.rows[definedName.row][column];
                }
            }
            return nullptr;
        };
        auto getText = [&getCell](int column)
        {
            const pdf::PDFXlsxWorkbook::Cell* cell = getCell(column);
            return cell ? cell->text : QString();
        };

        QString total;
        if (const pdf::PDFXlsxWorkbook::Cell* cell = getCell(definedName.column))
        {
            total = (cell->style == pdf::PDFXlsxWorkbook::StyleInteger) ? QLocale().toString(qRound64(cell->value)) : QLocale().toString(cell->value, 'f', 2);
        }

        m_namesTable->setItem(i, 0, new QTableWidgetItem(definedName.name));
        m_namesTable->setItem(i, 1, new QTableWidgetItem(getText(0)));
        m_namesTable->setItem(i, 2, new QTableWidgetItem(getText(2)));
        QTableWidgetItem* totalItem = new QTableWidgetItem(total);
        totalItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_namesTable->setItem(i, 3, totalItem);
        m_namesTable->setItem(i, 4, new QTableWidgetItem(getText(3)));
    }
    m_namesTable->resizeColumnsToContents();
    layout->addWidget(m_namesTable, 1);

    if (definedNames.empty())
    {
        QLabel* emptyLabel = new QLabel(tr("The document has no takeoff markups yet. The named cells appear, when items are counted or measured."), this);
        emptyLabel->setWordWrap(true);
        layout->addWidget(emptyLabel);
    }

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttonBox->button(QDialogButtonBox::Ok)->setText(tr("Link and Update"));
    m_copyNameButton = buttonBox->addButton(tr("Copy Name"), QDialogButtonBox::ActionRole);
    m_copyNameButton->setObjectName("copyNameButton");
    m_openButton = buttonBox->addButton(tr("Open Workbook"), QDialogButtonBox::ActionRole);
    m_openButton->setObjectName("openButton");
    m_unlinkButton = buttonBox->addButton(tr("Unlink"), QDialogButtonBox::DestructiveRole);
    m_unlinkButton->setObjectName("unlinkButton");
    m_unlinkButton->setEnabled(settings.isValid());
    layout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::accepted, this, &PDFLinkedWorkbookDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &PDFLinkedWorkbookDialog::reject);
    connect(browseButton, &QPushButton::clicked, this, &PDFLinkedWorkbookDialog::onBrowse);
    connect(m_copyNameButton, &QPushButton::clicked, this, &PDFLinkedWorkbookDialog::onCopyName);
    connect(m_openButton, &QPushButton::clicked, this, &PDFLinkedWorkbookDialog::onOpenWorkbook);
    connect(m_unlinkButton, &QPushButton::clicked, this, [this]() { done(Unlinked); });
    connect(m_fileNameEdit, &QLineEdit::textChanged, this, &PDFLinkedWorkbookDialog::updateButtons);
    connect(m_namesTable, &QTableWidget::itemSelectionChanged, this, &PDFLinkedWorkbookDialog::updateButtons);
    connect(m_namesTable, &QTableWidget::itemDoubleClicked, this, &PDFLinkedWorkbookDialog::onCopyName);

    updateButtons();
    pdf::PDFWidgetUtils::scaleWidget(this, QSize(640, 480));
    pdf::PDFWidgetUtils::style(this);
}

PDFLinkedWorkbookDialog::~PDFLinkedWorkbookDialog()
{

}

pdf::PDFLinkedWorkbookSettings PDFLinkedWorkbookDialog::getSettings() const
{
    pdf::PDFLinkedWorkbookSettings settings;
    QString fileName = m_fileNameEdit->text().trimmed();
    if (!fileName.isEmpty())
    {
        if (!fileName.endsWith(QStringLiteral(".xlsx"), Qt::CaseInsensitive))
        {
            fileName += QStringLiteral(".xlsx");
        }
        settings.fileName = QDir::cleanPath(QDir::fromNativeSeparators(fileName));
    }
    settings.updateOnSave = m_updateOnSaveCheckBox->isChecked();
    return settings;
}

QStringList PDFLinkedWorkbookDialog::getNames() const
{
    QStringList names;
    for (int i = 0; i < m_namesTable->rowCount(); ++i)
    {
        names << m_namesTable->item(i, 0)->text();
    }
    return names;
}

void PDFLinkedWorkbookDialog::accept()
{
    const pdf::PDFLinkedWorkbookSettings settings = getSettings();
    if (!settings.isValid() || !QFileInfo(settings.fileName).isAbsolute())
    {
        QMessageBox::warning(this, tr("Linked Workbook"), tr("Choose the file of the workbook (full path)."));
        return;
    }

    BaseClass::accept();
}

void PDFLinkedWorkbookDialog::onBrowse()
{
    const QString fileName = QFileDialog::getSaveFileName(this, tr("Linked Workbook"), m_fileNameEdit->text(), tr("Excel workbooks (*.xlsx)"),
                                                          nullptr, QFileDialog::DontConfirmOverwrite);
    if (!fileName.isEmpty())
    {
        m_fileNameEdit->setText(QDir::toNativeSeparators(fileName));
    }
}

void PDFLinkedWorkbookDialog::onCopyName()
{
    const int row = m_namesTable->currentRow();
    if (row >= 0 && m_namesTable->item(row, 0))
    {
        QGuiApplication::clipboard()->setText(m_namesTable->item(row, 0)->text());
    }
}

void PDFLinkedWorkbookDialog::onOpenWorkbook()
{
    const QString fileName = getSettings().fileName;
    if (QFileInfo::exists(fileName))
    {
        QDesktopServices::openUrl(QUrl::fromLocalFile(fileName));
    }
}

void PDFLinkedWorkbookDialog::updateButtons()
{
    m_copyNameButton->setEnabled(m_namesTable->currentRow() >= 0);
    m_openButton->setEnabled(QFileInfo::exists(getSettings().fileName));
}

PDFLinkedWorkbookController::PDFLinkedWorkbookController(PDFProgramController* programController, QWidget* dialogParent, QObject* parent) :
    BaseClass(parent),
    m_programController(programController),
    m_dialogParent(dialogParent)
{
    m_linkAction = new QAction(QIcon(QStringLiteral(":/resources/ribbon-export-excel.svg")), tr("Linked &Workbook..."), this);
    m_linkAction->setObjectName("actionLinkedWorkbook");
    m_linkAction->setToolTip(tr("Link an Excel workbook to the document: its takeoff sheets are rewritten with a named cell for each item "
                                "each time the document is saved, your own sheets and formulas are kept"));
    connect(m_linkAction, &QAction::triggered, this, &PDFLinkedWorkbookController::showDialog);

    m_updateAction = new QAction(QIcon(QStringLiteral(":/resources/ribbon-export-excel.svg")), tr("&Update Workbook"), this);
    m_updateAction->setObjectName("actionUpdateLinkedWorkbook");
    m_updateAction->setToolTip(tr("Write the takeoff into the linked Excel workbook now"));
    connect(m_updateAction, &QAction::triggered, this, &PDFLinkedWorkbookController::onUpdateTriggered);

    connect(m_programController, &PDFProgramController::documentSaved, this, &PDFLinkedWorkbookController::onDocumentSaved);
    connect(m_programController, &PDFProgramController::documentChanged, this, &PDFLinkedWorkbookController::updateActions);
    updateActions();
}

PDFLinkedWorkbookController::~PDFLinkedWorkbookController()
{

}

pdf::PDFLinkedWorkbookSettings PDFLinkedWorkbookController::getLink() const
{
    return pdf::PDFLinkedWorkbook::getLink(m_programController->getDocument(), m_programController->getOriginalFileName());
}

void PDFLinkedWorkbookController::setLink(const pdf::PDFLinkedWorkbookSettings& settings)
{
    const pdf::PDFDocument* document = m_programController->getDocument();
    if (!document)
    {
        return;
    }

    // The user has chosen the workbook, so there is nothing to ask when the document is saved
    const QString documentFileName = m_programController->getOriginalFileName();
    m_unsavedDocumentWorkbook = documentFileName.isEmpty() ? settings.fileName : QString();
    if (settings.isValid() && !documentFileName.isEmpty())
    {
        setWorkbookConfirmed(documentFileName, settings.fileName);
    }

    pdf::PDFDocumentModifier modifier(document);
    pdf::PDFLinkedWorkbook::setLink(modifier.getBuilder(), settings, documentFileName);
    modifier.markAnnotationsChanged();
    if (modifier.finalize())
    {
        m_programController->onDocumentModified(pdf::PDFModifiedDocument(modifier.getDocument(), m_programController->getOptionalContentActivity(), modifier.getFlags()));
    }
    updateActions();
}

bool PDFLinkedWorkbookController::isWorkbookConfirmed(const QString& documentFileName, const QString& workbookFileName)
{
    return PDFLinkedWorkbookControllerHelper::getConfirmed().contains(PDFLinkedWorkbookControllerHelper::getKey(documentFileName, workbookFileName));
}

void PDFLinkedWorkbookController::setWorkbookConfirmed(const QString& documentFileName, const QString& workbookFileName)
{
    const QString key = PDFLinkedWorkbookControllerHelper::getKey(documentFileName, workbookFileName);
    QStringList confirmed = PDFLinkedWorkbookControllerHelper::getConfirmed();
    if (confirmed.contains(key))
    {
        return;
    }

    confirmed << key;
    while (confirmed.size() > PDFLinkedWorkbookControllerHelper::MAXIMAL_CONFIRMED_COUNT)
    {
        confirmed.removeFirst();
    }

    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.setValue(QLatin1String(PDFLinkedWorkbookControllerHelper::SETTINGS_KEY), confirmed);
}

bool PDFLinkedWorkbookController::confirmWorkbook(const QString& documentFileName, const QString& workbookFileName)
{
    if (isWorkbookConfirmed(documentFileName, workbookFileName))
    {
        return true;
    }

    bool isConfirmed = !m_unsavedDocumentWorkbook.isEmpty() && QDir::cleanPath(m_unsavedDocumentWorkbook) == QDir::cleanPath(workbookFileName);
    if (!isConfirmed && m_confirmationHandler)
    {
        isConfirmed = m_confirmationHandler(workbookFileName);
    }
    else if (!isConfirmed)
    {
        QMessageBox messageBox(QMessageBox::Question, tr("Linked Workbook"),
                               tr("This document is linked to an Excel workbook, and you have not used this document with it on this computer yet:\n\n%1\n\n"
                                  "Write the takeoff of this document into the workbook now and each time it is saved?").arg(QDir::toNativeSeparators(workbookFileName)),
                               QMessageBox::Yes | QMessageBox::No, m_dialogParent);
        messageBox.setTextFormat(Qt::PlainText);
        messageBox.setInformativeText(tr("Choose No if the document is a copy, or if it comes from somebody else. Use Linked Workbook on the Measure tab to choose another workbook."));
        messageBox.setDefaultButton(QMessageBox::No);
        isConfirmed = messageBox.exec() == QMessageBox::Yes;
    }

    if (isConfirmed)
    {
        setWorkbookConfirmed(documentFileName, workbookFileName);
    }
    return isConfirmed;
}

bool PDFLinkedWorkbookController::updateWorkbook(QString* errorMessage)
{
    const pdf::PDFLinkedWorkbookSettings settings = getLink();
    return pdf::PDFLinkedWorkbook::write(m_programController->getDocument(), m_programController->getOriginalFileName(), settings.fileName, errorMessage);
}

void PDFLinkedWorkbookController::showDialog()
{
    const pdf::PDFDocument* document = m_programController->getDocument();
    if (!document)
    {
        return;
    }

    const QString documentFileName = m_programController->getOriginalFileName();
    const pdf::PDFLinkedWorkbookSettings settings = getLink();

    QString suggestedFileName;
    if (!documentFileName.isEmpty())
    {
        const QFileInfo fileInfo(documentFileName);
        suggestedFileName = fileInfo.absoluteDir().absoluteFilePath(tr("%1 Takeoff.xlsx").arg(fileInfo.completeBaseName()));
    }

    PDFLinkedWorkbookDialog dialog(settings, suggestedFileName, pdf::PDFLinkedWorkbook::createWorkbook(document, documentFileName), m_dialogParent);
    const int result = dialog.exec();
    if (result == PDFLinkedWorkbookDialog::Unlinked)
    {
        setLink(pdf::PDFLinkedWorkbookSettings());
        Q_EMIT statusMessageRequested(tr("The workbook is no longer linked to the document, the workbook itself is kept."), 5000);
        return;
    }

    if (result != QDialog::Accepted)
    {
        return;
    }

    const pdf::PDFLinkedWorkbookSettings newSettings = dialog.getSettings();
    if (!(newSettings == settings))
    {
        setLink(newSettings);
    }
    else if (!documentFileName.isEmpty())
    {
        setWorkbookConfirmed(documentFileName, newSettings.fileName);
    }
    m_refusedWorkbooks.removeAll(PDFLinkedWorkbookControllerHelper::getKey(documentFileName, newSettings.fileName));

    QString errorMessage;
    const bool updated = pdf::PDFLinkedWorkbook::write(m_programController->getDocument(), documentFileName, newSettings.fileName, &errorMessage);
    reportUpdate(updated, newSettings.fileName, errorMessage);
}

void PDFLinkedWorkbookController::onDocumentSaved(QString fileName)
{
    const pdf::PDFDocument* document = m_programController->getDocument();
    const pdf::PDFLinkedWorkbookSettings settings = pdf::PDFLinkedWorkbook::getLink(document, fileName);
    if (!settings.isValid() || !settings.updateOnSave)
    {
        return;
    }

    const QString key = PDFLinkedWorkbookControllerHelper::getKey(fileName, settings.fileName);
    if (m_refusedWorkbooks.contains(key))
    {
        return;
    }

    if (!confirmWorkbook(fileName, settings.fileName))
    {
        // Do not ask again each time the document is saved
        m_refusedWorkbooks << key;
        Q_EMIT statusMessageRequested(tr("The linked workbook %1 was not updated.").arg(QFileInfo(settings.fileName).fileName()), 5000);
        return;
    }

    QString errorMessage;
    const bool updated = pdf::PDFLinkedWorkbook::write(document, fileName, settings.fileName, &errorMessage);
    reportUpdate(updated, settings.fileName, errorMessage);
}

void PDFLinkedWorkbookController::onUpdateTriggered()
{
    const pdf::PDFLinkedWorkbookSettings settings = getLink();
    if (!settings.isValid())
    {
        showDialog();
        return;
    }

    const QString documentFileName = m_programController->getOriginalFileName();
    if (!confirmWorkbook(documentFileName, settings.fileName))
    {
        return;
    }
    m_refusedWorkbooks.removeAll(PDFLinkedWorkbookControllerHelper::getKey(documentFileName, settings.fileName));

    QString errorMessage;
    const bool updated = updateWorkbook(&errorMessage);
    reportUpdate(updated, settings.fileName, errorMessage);
}

void PDFLinkedWorkbookController::updateActions()
{
    const bool hasDocument = m_programController->getDocument() != nullptr;
    m_linkAction->setEnabled(hasDocument);
    m_updateAction->setEnabled(hasDocument);
}

void PDFLinkedWorkbookController::reportUpdate(bool updated, const QString& workbookFileName, const QString& errorMessage)
{
    const QString name = QFileInfo(workbookFileName).fileName();
    if (updated)
    {
        Q_EMIT statusMessageRequested(tr("Linked workbook %1 updated.").arg(name), 5000);
        return;
    }

    const QString message = tr("The linked workbook %1 was not updated: %2\nIf the workbook is open in Excel, close it and use Update Workbook.").arg(name, errorMessage);
    Q_EMIT statusMessageRequested(message.section(QChar('\n'), 0, 0), 10000);
    if (m_showErrors)
    {
        QMessageBox::warning(m_dialogParent, tr("Linked Workbook"), message);
    }
}

}   // namespace pdfviewer
