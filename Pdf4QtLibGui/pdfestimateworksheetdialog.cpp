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

#include "pdfestimateworksheetdialog.h"
#include "pdfpricelist.h"
#include "pdfaccountingexportdialog.h"
#include "pdfwidgetutils.h"
#include "pdfspaces.h"

#include <QDate>
#include <QAction>
#include <QSettings>
#include <QKeySequence>
#include <QAbstractSpinBox>
#include <QDir>
#include <QClipboard>
#include <QApplication>
#include <QMenu>
#include <QLabel>
#include <QTimer>
#include <QLocale>
#include <QSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QListWidget>
#include <QTextEdit>
#include <QTreeView>
#include <QTabWidget>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QScrollBar>
#include <QToolTip>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <QInputDialog>
#include <QTableWidget>
#include <QDoubleSpinBox>
#include <QDialogButtonBox>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QStyledItemDelegate>
#include <QRegularExpression>

#include <map>
#include <cmath>
#include <functional>

namespace pdfviewer
{

/// Editors of the cells of the worksheet: categories and alternates are picked from a list
class PDFEstimateWorksheetDelegate : public QStyledItemDelegate
{
public:
    using GetAlternates = std::function<QStringList()>;

    explicit PDFEstimateWorksheetDelegate(GetAlternates getAlternates, QObject* parent) :
        QStyledItemDelegate(parent),
        m_getAlternates(std::move(getAlternates))
    {

    }

    virtual QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStringList choices;
        if (index.column() == PDFEstimateWorksheetDialog::CategoryColumn)
        {
            for (int i = 0; i < int(pdf::PDFCostCategory::LastCategory); ++i)
            {
                choices << pdf::PDFEstimator::getCategoryName(pdf::PDFCostCategory(i));
            }
        }
        else if (index.column() == PDFEstimateWorksheetDialog::AlternateColumn)
        {
            choices = m_getAlternates();
        }

        if (choices.isEmpty())
        {
            return QStyledItemDelegate::createEditor(parent, option, index);
        }

        QComboBox* comboBox = new QComboBox(parent);
        comboBox->addItems(choices);
        return comboBox;
    }

    virtual void setEditorData(QWidget* editor, const QModelIndex& index) const override
    {
        if (QComboBox* comboBox = qobject_cast<QComboBox*>(editor))
        {
            comboBox->setCurrentIndex(qMax(0, comboBox->findText(index.data(Qt::DisplayRole).toString())));
            return;
        }
        QStyledItemDelegate::setEditorData(editor, index);
    }

    virtual void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override
    {
        if (QComboBox* comboBox = qobject_cast<QComboBox*>(editor))
        {
            model->setData(index, comboBox->currentText(), Qt::EditRole);
            return;
        }
        QStyledItemDelegate::setModelData(editor, model, index);
    }

private:
    GetAlternates m_getAlternates;
};

PDFEstimateWorksheetDialog::PDFEstimateWorksheetDialog(pdf::PDFEstimate estimate,
                                                       pdf::PDFEstimateWorksheet worksheet,
                                                       pdf::PDFEstimateLibrary library,
                                                       QWidget* parent) :
    BaseClass(parent),
    m_estimate(std::move(estimate)),
    m_worksheet(std::move(worksheet)),
    m_library(std::move(library))
{
    setObjectName("estimateWorksheetDialog");
    setWindowTitle(tr("Job Details"));

    QTabWidget* tabWidget = new QTabWidget(this);
    tabWidget->setObjectName("worksheetTabWidget");
    createWorksheetPage(tabWidget);
    createMarkupsPage(tabWidget);
    createJobPage(tabWidget);
    createSummaryPage(tabWidget);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &PDFEstimateWorksheetDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &PDFEstimateWorksheetDialog::reject);

    // The undo waits for the text typed in a cell, which is applied after the cell is left
    m_undoButton = new QPushButton(tr("Undo"), this);
    m_undoButton->setObjectName("worksheetUndoButton");
    m_undoButton->setAutoDefault(false);
    m_undoButton->setToolTip(tr("Undo the last change of the lines, rates or alternates (Ctrl+Z in the worksheet)"));
    connect(m_undoButton, &QPushButton::clicked, this, [this]() { QTimer::singleShot(0, this, &PDFEstimateWorksheetDialog::undo); });
    m_redoButton = new QPushButton(tr("Redo"), this);
    m_redoButton->setObjectName("worksheetRedoButton");
    m_redoButton->setAutoDefault(false);
    m_redoButton->setToolTip(tr("Do the undone change again (Ctrl+Y in the worksheet)"));
    connect(m_redoButton, &QPushButton::clicked, this, [this]() { QTimer::singleShot(0, this, &PDFEstimateWorksheetDialog::redo); });

    // The keys work on the worksheet only, the texts of the job have their own undo
    auto addUndoAction = [this](const QList<QKeySequence>& shortcuts, QPushButton* button)
    {
        QAction* action = new QAction(button->text(), m_view);
        action->setShortcuts(shortcuts);
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        connect(action, &QAction::triggered, button, &QPushButton::click);
        m_view->addAction(action);
    };
    addUndoAction({ QKeySequence(Qt::CTRL | Qt::Key_Z) }, m_undoButton);
    addUndoAction({ QKeySequence(Qt::CTRL | Qt::Key_Y), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z) }, m_redoButton);

    QHBoxLayout* buttonsLayout = new QHBoxLayout();
    buttonsLayout->addWidget(m_undoButton);
    buttonsLayout->addWidget(m_redoButton);
    buttonsLayout->addWidget(buttonBox, 1);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addWidget(tabWidget, 1);
    layout->addLayout(buttonsLayout);

    // The mouse wheel over a rate must not change the bid
    for (QAbstractSpinBox* spinBox : findChildren<QAbstractSpinBox*>())
    {
        pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(spinBox);
    }
    pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(m_groupingComboBox);

    m_worksheet.makeAlternateNamesUnique();
    loadRates();
    recalculate();
    resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(1100, 640)));
    const QByteArray geometry = QSettings().value("JobDetails/geometry").toByteArray();
    if (!geometry.isEmpty())
    {
        restoreGeometry(geometry);
    }

    // Changes of the job details are compared with the worksheet as it was opened
    m_originalWorksheet = getWorksheet();
}

PDFEstimateWorksheetDialog::~PDFEstimateWorksheetDialog()
{

}

void PDFEstimateWorksheetDialog::createWorksheetPage(QTabWidget* tabWidget)
{
    QWidget* page = new QWidget(tabWidget);

    m_groupingComboBox = new QComboBox(page);
    m_groupingComboBox->setObjectName("worksheetGroupingComboBox");
    for (int i = 0; i < int(pdf::PDFWorksheetGrouping::LastGrouping); ++i)
    {
        m_groupingComboBox->addItem(pdf::PDFEstimateWorksheet::getGroupingName(pdf::PDFWorksheetGrouping(i)), i);
    }
    connect(m_groupingComboBox, &QComboBox::currentIndexChanged, this, [this](int index) { setGrouping(pdf::PDFWorksheetGrouping(m_groupingComboBox->itemData(index).toInt())); });

    QPushButton* addLineButton = new QPushButton(tr("Add Line"), page);
    addLineButton->setObjectName("worksheetAddLineButton");
    addLineButton->setToolTip(tr("Add a line, which is not on the plan (permit, lift rental, mobilization, testing...)"));
    connect(addLineButton, &QPushButton::clicked, this, &PDFEstimateWorksheetDialog::onAddLine);

    QPushButton* addFromLibraryButton = new QPushButton(tr("Add from Library..."), page);
    addFromLibraryButton->setObjectName("worksheetAddFromLibraryButton");
    addFromLibraryButton->setToolTip(tr("Add a line of a cost item of the price library"));
    connect(addFromLibraryButton, &QPushButton::clicked, this, &PDFEstimateWorksheetDialog::onAddFromLibrary);

    QPushButton* removeLineButton = new QPushButton(tr("Remove Line"), page);
    removeLineButton->setObjectName("worksheetRemoveLineButton");
    removeLineButton->setToolTip(tr("Remove the selected lines, which are not on the plan (lines of the takeoff can be excluded by their check box)"));
    connect(removeLineButton, &QPushButton::clicked, this, &PDFEstimateWorksheetDialog::onRemoveLine);

    QPushButton* resetButton = new QPushButton(tr("Reset Changes"), page);
    resetButton->setObjectName("worksheetResetButton");
    resetButton->setToolTip(tr("Return the selected lines of the takeoff to the quantities and prices of the takeoff and of the price library"));
    connect(resetButton, &QPushButton::clicked, this, &PDFEstimateWorksheetDialog::onResetRows);

    QHBoxLayout* toolbarLayout = new QHBoxLayout();
    toolbarLayout->addWidget(new QLabel(tr("Group by:"), page));
    toolbarLayout->addWidget(m_groupingComboBox);
    toolbarLayout->addSpacing(pdf::PDFWidgetUtils::scaleDPI_x(this, 16));
    toolbarLayout->addWidget(addLineButton);
    toolbarLayout->addWidget(addFromLibraryButton);
    toolbarLayout->addWidget(removeLineButton);
    toolbarLayout->addWidget(resetButton);
    toolbarLayout->addStretch(1);

    m_model = new QStandardItemModel(this);
    m_view = new QTreeView(page);
    m_view->setObjectName("worksheetView");
    m_view->setModel(m_model);
    m_view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_view->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_view->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed);
    m_view->setAlternatingRowColors(true);
    m_view->setContextMenuPolicy(Qt::CustomContextMenu);
    m_view->setItemDelegate(new PDFEstimateWorksheetDelegate([this]()
    {
        QStringList names;
        names << tr("Base Bid");
        for (const pdf::PDFWorksheetAlternate& alternate : m_worksheet.alternates)
        {
            names << alternate.name;
        }
        return names;
    }, m_view));
    connect(m_model, &QStandardItemModel::itemChanged, this, &PDFEstimateWorksheetDialog::onItemChanged);
    connect(m_view, &QTreeView::customContextMenuRequested, this, &PDFEstimateWorksheetDialog::onContextMenu);
    connect(m_view, &QTreeView::collapsed, this, [this](const QModelIndex& index) { if (!m_updating) { m_collapsedGroups.insert(index.data(Qt::UserRole + 2).toString()); } });
    connect(m_view, &QTreeView::expanded, this, [this](const QModelIndex& index) { if (!m_updating) { m_collapsedGroups.erase(index.data(Qt::UserRole + 2).toString()); } });

    m_totalLabel = new QLabel(page);
    m_totalLabel->setObjectName("worksheetTotalLabel");
    m_totalLabel->setWordWrap(true);

    // What was wrong with the last typed value
    m_messageLabel = new QLabel(page);
    m_messageLabel->setObjectName("worksheetMessageLabel");
    m_messageLabel->setWordWrap(true);
    m_messageLabel->setTextFormat(Qt::PlainText);
    QPalette messagePalette = m_messageLabel->palette();
    messagePalette.setColor(QPalette::WindowText, QColor(198, 40, 40));
    m_messageLabel->setPalette(messagePalette);
    m_messageLabel->hide();

    QVBoxLayout* layout = new QVBoxLayout(page);
    layout->addLayout(toolbarLayout);
    layout->addWidget(m_view, 1);
    layout->addWidget(m_messageLabel);
    layout->addWidget(m_totalLabel);

    tabWidget->addTab(page, tr("Worksheet"));
}

void PDFEstimateWorksheetDialog::createMarkupsPage(QTabWidget* tabWidget)
{
    QWidget* page = new QWidget(tabWidget);

    auto createSpinBox = [this, page](const QString& objectName)
    {
        QDoubleSpinBox* spinBox = new QDoubleSpinBox(page);
        spinBox->setObjectName(objectName);
        spinBox->setRange(0.0, 1000.0);
        spinBox->setDecimals(2);
        spinBox->setSuffix(QStringLiteral(" %"));
        connect(spinBox, &QDoubleSpinBox::valueChanged, this, [this, spinBox]() { if (!m_updating) { m_undoSource = spinBox; saveRates(); recalculate(); m_undoSource = nullptr; } });
        return spinBox;
    };

    QFormLayout* ratesLayout = new QFormLayout();
    for (size_t i = 0; i < m_categoryMarkupSpinBoxes.size(); ++i)
    {
        m_categoryMarkupSpinBoxes[i] = createSpinBox(QString("worksheetMarkup_%1").arg(pdf::PDFEstimator::getCategoryKey(pdf::PDFCostCategory(i))));
        ratesLayout->addRow(tr("Markup on %1:").arg(pdf::PDFEstimator::getCategoryName(pdf::PDFCostCategory(i))), m_categoryMarkupSpinBoxes[i]);
    }
    m_taxSpinBox = createSpinBox("worksheetTaxSpinBox");
    m_taxSpinBox->setDecimals(3);   // as in the price library, e.g. 8.875 %
    m_overheadSpinBox = createSpinBox("worksheetOverheadSpinBox");
    m_overheadSpinBox->setDecimals(3);
    m_contingencySpinBox = createSpinBox("worksheetContingencySpinBox");
    m_bondSpinBox = createSpinBox("worksheetBondSpinBox");
    ratesLayout->addRow(tr("Sales tax on material:"), m_taxSpinBox);
    ratesLayout->addRow(tr("Overhead and profit:"), m_overheadSpinBox);
    ratesLayout->addRow(tr("Contingency:"), m_contingencySpinBox);
    ratesLayout->addRow(tr("Bond:"), m_bondSpinBox);

    // Small job rules of the price library: extra mobilizations are the choice of the job
    const pdf::PDFSmallJobRules& rules = m_library.smallJobRules;
    m_mobilizationsSpinBox = new QSpinBox(page);
    m_mobilizationsSpinBox->setObjectName("worksheetMobilizationsSpinBox");
    m_mobilizationsSpinBox->setRange(0, 1000);
    m_mobilizationsSpinBox->setEnabled(rules.mobilizationCharge > 0.0);
    m_mobilizationsSpinBox->setToolTip(rules.mobilizationCharge > 0.0 ? tr("Each extra mobilization adds %1 (small job rules of the price library)").arg(pdf::PDFEstimator::formatCurrency(rules.mobilizationCharge))
                                                                      : tr("Set the charge of an extra mobilization in the price library (Quote && Small Jobs)"));
    connect(m_mobilizationsSpinBox, &QSpinBox::valueChanged, this, [this](int value) { if (!m_updating) { m_undoSource = m_mobilizationsSpinBox; m_worksheet.extraMobilizations = value; recalculate(); m_undoSource = nullptr; } });
    ratesLayout->addRow(tr("Extra mobilizations:"), m_mobilizationsSpinBox);

    QLabel* ratesNote = new QLabel(tr("Order of the bid: cost + markups of the categories + tax on the material = subtotal; overhead and profit on the subtotal; "
                                      "contingency on the subtotal with the overhead and profit; bond on all of it. Tax and overhead start from the price library."), page);
    ratesNote->setWordWrap(true);

    m_alternatesTable = new QTableWidget(0, 4, page);
    m_alternatesTable->setObjectName("worksheetAlternatesTable");
    m_alternatesTable->setHorizontalHeaderLabels(QStringList() << tr("Alternate") << tr("Add / Deduct") << tr("Accepted") << tr("Option"));
    m_alternatesTable->horizontalHeaderItem(3)->setToolTip(tr("Option of the quote: priced separately and never added into the total of the bid"));
    m_alternatesTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_alternatesTable->verticalHeader()->hide();
    connect(m_alternatesTable, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item)
    {
        if (m_updating || item->row() >= int(m_worksheet.alternates.size()))
        {
            return;
        }

        pdf::PDFWorksheetAlternate& alternate = m_worksheet.alternates[item->row()];
        if (item->column() == 0 && !item->text().trimmed().isEmpty())
        {
            alternate.name = m_worksheet.getUniqueAlternateName(item->text().trimmed(), alternate.id);
            QTimer::singleShot(0, this, &PDFEstimateWorksheetDialog::updateAlternates);
        }
        else if (item->column() == 2)
        {
            alternate.accepted = item->checkState() == Qt::Checked;
        }
        else if (item->column() == 3)
        {
            alternate.option = item->checkState() == Qt::Checked;
            QTimer::singleShot(0, this, &PDFEstimateWorksheetDialog::updateAlternates);
        }
        QTimer::singleShot(0, this, &PDFEstimateWorksheetDialog::recalculate);
    });

    QPushButton* addAlternateButton = new QPushButton(tr("Add Alternate"), page);
    addAlternateButton->setObjectName("worksheetAddAlternateButton");
    connect(addAlternateButton, &QPushButton::clicked, this, [this]()
    {
        addAlternate(getNewAlternateName(tr("Alternate %1")), false);
        m_alternatesTable->editItem(m_alternatesTable->item(m_alternatesTable->rowCount() - 1, 0));
    });
    QPushButton* addOptionButton = new QPushButton(tr("Add Option"), page);
    addOptionButton->setObjectName("worksheetAddOptionButton");
    addOptionButton->setToolTip(tr("An option of the quote is priced separately and never added into the total of the bid"));
    connect(addOptionButton, &QPushButton::clicked, this, [this]()
    {
        addAlternate(getNewAlternateName(tr("Option %1")), false, true);
        m_alternatesTable->editItem(m_alternatesTable->item(m_alternatesTable->rowCount() - 1, 0));
    });
    QPushButton* removeAlternateButton = new QPushButton(tr("Remove Alternate"), page);
    removeAlternateButton->setObjectName("worksheetRemoveAlternateButton");
    removeAlternateButton->setToolTip(tr("Remove the selected alternate, its lines go back to the base bid"));
    connect(removeAlternateButton, &QPushButton::clicked, this, [this]()
    {
        const int row = m_alternatesTable->currentRow();
        if (row >= 0 && row < int(m_worksheet.alternates.size()))
        {
            m_worksheet.removeAlternate(m_worksheet.alternates[row].id);
            recalculate();
        }
    });

    QHBoxLayout* alternateButtonsLayout = new QHBoxLayout();
    alternateButtonsLayout->addWidget(addAlternateButton);
    alternateButtonsLayout->addWidget(addOptionButton);
    alternateButtonsLayout->addWidget(removeAlternateButton);
    alternateButtonsLayout->addStretch(1);

    QLabel* alternatesNote = new QLabel(tr("Put lines into an alternate in the Alternate column of the worksheet. Accepted alternates are in the bid total, options never are."), page);
    alternatesNote->setWordWrap(true);

    QVBoxLayout* leftLayout = new QVBoxLayout();
    leftLayout->addLayout(ratesLayout);
    leftLayout->addWidget(ratesNote);
    leftLayout->addStretch(1);

    QVBoxLayout* rightLayout = new QVBoxLayout();
    rightLayout->addWidget(new QLabel(tr("Alternates"), page));
    rightLayout->addWidget(m_alternatesTable, 1);
    rightLayout->addLayout(alternateButtonsLayout);
    rightLayout->addWidget(alternatesNote);

    QHBoxLayout* layout = new QHBoxLayout(page);
    layout->addLayout(leftLayout, 1);
    layout->addLayout(rightLayout, 1);

    tabWidget->addTab(page, tr("Markups && Alternates"));
}

void PDFEstimateWorksheetDialog::createJobPage(QTabWidget* tabWidget)
{
    QWidget* page = new QWidget(tabWidget);
    const pdf::PDFWorksheetJob& job = m_worksheet.job;

    auto createLineEdit = [this, page](const QString& objectName, const QString& text)
    {
        QLineEdit* edit = new QLineEdit(text, page);
        edit->setObjectName(objectName);
        connect(edit, &QLineEdit::textChanged, this, &PDFEstimateWorksheetDialog::saveJob);
        return edit;
    };
    auto createTextEdit = [this, page](const QString& objectName, const QString& text, int lines)
    {
        QTextEdit* edit = new QTextEdit(page);
        edit->setObjectName(objectName);
        edit->setAcceptRichText(false);
        edit->setPlainText(text);
        edit->setFixedHeight(edit->fontMetrics().lineSpacing() * lines + pdf::PDFWidgetUtils::scaleDPI_y(this, 12));
        connect(edit, &QTextEdit::textChanged, this, &PDFEstimateWorksheetDialog::saveJob);
        return edit;
    };

    m_projectNameEdit = createLineEdit("worksheetProjectNameEdit", job.projectName);
    m_projectAddressEdit = createLineEdit("worksheetProjectAddressEdit", job.projectAddress);
    m_clientEdit = createLineEdit("worksheetClientEdit", job.client);
    m_clientAddressEdit = createTextEdit("worksheetClientAddressEdit", job.clientAddress, 2);
    m_attentionEdit = createLineEdit("worksheetAttentionEdit", job.attention);
    m_companyEdit = createLineEdit("worksheetCompanyEdit", job.company);
    m_companyAddressEdit = createTextEdit("worksheetCompanyAddressEdit", job.companyAddress, 2);
    m_estimatorEdit = createLineEdit("worksheetEstimatorEdit", job.estimator);
    m_bidDateEdit = createLineEdit("worksheetBidDateEdit", job.bidDate);
    m_bidDateEdit->setPlaceholderText(tr("e.g. %1 - also the due date in the bid log").arg(QDate::currentDate().addDays(14).toString(QStringLiteral("M/d/yyyy"))));
    m_scopeEdit = createTextEdit("worksheetScopeEdit", job.scope, 4);
    m_inclusionsEdit = createTextEdit("worksheetInclusionsEdit", job.inclusions, 4);
    m_exclusionsEdit = createTextEdit("worksheetExclusionsEdit", job.exclusions, 4);
    m_validitySpinBox = new QSpinBox(page);
    m_validitySpinBox->setObjectName("worksheetValiditySpinBox");
    m_validitySpinBox->setRange(0, 3650);
    m_validitySpinBox->setSuffix(tr(" days"));
    m_validitySpinBox->setValue(job.validityDays);
    connect(m_validitySpinBox, &QSpinBox::valueChanged, this, &PDFEstimateWorksheetDialog::saveJob);
    m_itemizedCheckBox = new QCheckBox(tr("Show the costs by category in the proposal"), page);
    m_itemizedCheckBox->setObjectName("worksheetItemizedCheckBox");
    m_itemizedCheckBox->setToolTip(tr("Prices by category. Sales tax, overhead and profit and contingency are spread into them, only the bond has its own line."));
    m_itemizedCheckBox->setChecked(job.itemizedProposal);
    connect(m_itemizedCheckBox, &QCheckBox::toggled, this, &PDFEstimateWorksheetDialog::saveJob);
    m_lumpSumCheckBox = new QCheckBox(tr("Lump sum quote (scope with quantities, no prices, exclusions at $0.00)"), page);
    m_lumpSumCheckBox->setObjectName("worksheetLumpSumCheckBox");
    m_lumpSumCheckBox->setChecked(job.lumpSumQuote);
    connect(m_lumpSumCheckBox, &QCheckBox::toggled, this, &PDFEstimateWorksheetDialog::saveJob);
    m_drawingsEdit = createLineEdit("worksheetDrawingsEdit", job.drawings);
    m_drawingsEdit->setPlaceholderText(tr("Sheet numbers of the drawings, e.g. E-101 to E-104"));
    m_revisionEdit = createLineEdit("worksheetRevisionEdit", job.revision);
    m_revisionEdit->setPlaceholderText(tr("Revision or date of the drawings"));
    m_introEdit = createTextEdit("worksheetIntroEdit", job.intro, 3);
    m_assumptionsEdit = createTextEdit("worksheetAssumptionsEdit", job.assumptions, 4);
    m_termsEdit = createTextEdit("worksheetTermsEdit", job.terms, 3);
    m_addendaEdit = createTextEdit("worksheetAddendaEdit", job.addenda, 2);
    m_addendaEdit->setPlaceholderText(tr("Addenda of the bid, one per line"));
    m_addendaReviewedCheckBox = new QCheckBox(tr("Addenda reviewed and in the quote"), page);
    m_addendaReviewedCheckBox->setObjectName("worksheetAddendaReviewedCheckBox");
    m_addendaReviewedCheckBox->setChecked(job.addendaReviewed);
    connect(m_addendaReviewedCheckBox, &QCheckBox::toggled, this, &PDFEstimateWorksheetDialog::saveJob);
    m_openQuestionsEdit = createTextEdit("worksheetOpenQuestionsEdit", job.openQuestions, 2);
    m_openQuestionsEdit->setPlaceholderText(tr("Questions to the customer or the engineer, one per line"));

    // Empty texts get the standard wording of the price library in the quote
    const pdf::PDFQuoteWording& wording = m_library.quoteWording;
    const std::pair<QTextEdit*, QString> standardTexts[] = { { m_introEdit, wording.intro }, { m_scopeEdit, wording.scope }, { m_inclusionsEdit, wording.inclusions },
                                                             { m_exclusionsEdit, wording.exclusions }, { m_assumptionsEdit, wording.assumptions }, { m_termsEdit, wording.terms } };
    for (const auto& [edit, text] : standardTexts)
    {
        if (!text.isEmpty())
        {
            edit->setPlaceholderText(tr("Standard wording of the price library:\n%1").arg(text));
        }
    }
    QPushButton* standardWordingButton = new QPushButton(tr("Insert Standard Wording"), page);
    standardWordingButton->setObjectName("worksheetStandardWordingButton");
    standardWordingButton->setToolTip(tr("Copies the standard wording of the price library into the empty texts, so it can be changed for this job. "
                                         "Empty texts get the standard wording in the quote anyway."));
    standardWordingButton->setEnabled(!wording.isEmpty());
    connect(standardWordingButton, &QPushButton::clicked, this, &PDFEstimateWorksheetDialog::insertStandardWording);

    QFormLayout* leftLayout = new QFormLayout();
    leftLayout->addRow(tr("Project:"), m_projectNameEdit);
    leftLayout->addRow(tr("Project address:"), m_projectAddressEdit);
    leftLayout->addRow(tr("Client:"), m_clientEdit);
    leftLayout->addRow(tr("Client address:"), m_clientAddressEdit);
    leftLayout->addRow(tr("Attention:"), m_attentionEdit);
    leftLayout->addRow(tr("Your company:"), m_companyEdit);
    leftLayout->addRow(tr("Company address:"), m_companyAddressEdit);
    leftLayout->addRow(tr("Estimator:"), m_estimatorEdit);
    leftLayout->addRow(tr("Bid date:"), m_bidDateEdit);

    QFormLayout* rightLayout = new QFormLayout();
    leftLayout->addRow(tr("Drawings:"), m_drawingsEdit);
    leftLayout->addRow(tr("Revision:"), m_revisionEdit);
    leftLayout->addRow(tr("Introduction:"), m_introEdit);
    leftLayout->addRow(tr("Addenda:"), m_addendaEdit);
    leftLayout->addRow(QString(), m_addendaReviewedCheckBox);
    leftLayout->addRow(tr("Open questions:"), m_openQuestionsEdit);

    rightLayout->addRow(tr("Scope of work:"), m_scopeEdit);
    rightLayout->addRow(tr("Inclusions (one per line):"), m_inclusionsEdit);
    rightLayout->addRow(tr("Exclusions (one per line):"), m_exclusionsEdit);
    rightLayout->addRow(tr("Assumptions (one per line):"), m_assumptionsEdit);
    rightLayout->addRow(tr("Terms and conditions:"), m_termsEdit);
    rightLayout->addRow(tr("Proposal valid for:"), m_validitySpinBox);
    rightLayout->addRow(QString(), m_lumpSumCheckBox);
    rightLayout->addRow(QString(), m_itemizedCheckBox);
    rightLayout->addRow(QString(), standardWordingButton);

    QHBoxLayout* layout = new QHBoxLayout(page);
    layout->addLayout(leftLayout, 1);
    layout->addLayout(rightLayout, 1);

    tabWidget->addTab(page, tr("Job && Proposal"));
}

void PDFEstimateWorksheetDialog::createSummaryPage(QTabWidget* tabWidget)
{
    QWidget* page = new QWidget(tabWidget);

    m_summaryTable = new QTableWidget(0, 2, page);
    m_summaryTable->setObjectName("worksheetSummaryTable");
    m_summaryTable->setHorizontalHeaderLabels(QStringList() << tr("Bid Summary") << tr("Amount"));
    m_summaryTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_summaryTable->verticalHeader()->hide();
    m_summaryTable->verticalHeader()->setDefaultSectionSize(pdf::PDFWidgetUtils::scaleDPI_y(this, 22));
    m_summaryTable->setEditTriggers(QAbstractItemView::NoEditTriggers);

    QPushButton* exportXlsxButton = new QPushButton(tr("Export to Excel..."), page);
    exportXlsxButton->setObjectName("worksheetExportXlsxButton");
    exportXlsxButton->setToolTip(tr("Workbook with the lines of the bid and the bid summary with formulas"));
    connect(exportXlsxButton, &QPushButton::clicked, this, &PDFEstimateWorksheetDialog::onExportXlsx);

    QPushButton* proposalButton = new QPushButton(tr("Proposal Letter (PDF)..."), page);
    proposalButton->setObjectName("worksheetProposalButton");
    proposalButton->setToolTip(tr("Proposal letter with the base bid, the alternates, the inclusions and the exclusions"));
    connect(proposalButton, &QPushButton::clicked, this, &PDFEstimateWorksheetDialog::onExportProposal);

    QPushButton* accountingButton = new QPushButton(tr("Export to Accounting..."), page);
    accountingButton->setObjectName("worksheetAccountingButton");
    accountingButton->setToolTip(tr("The bid as an estimate of QuickBooks Desktop (IIF), QuickBooks Online (CSV) or Buildertrend (CSV)"));
    connect(accountingButton, &QPushButton::clicked, this, [this]()
    {
        if (!m_result.unreadFiles.isEmpty())
        {
            QMessageBox::warning(this, tr("Export to Accounting"), pdf::PDFEstimator::getUnreadFilesError(m_result.unreadFiles));
            return;
        }

        PDFAccountingExportDialog dialog(m_result, getQuoteJob(), this);
        dialog.setDefaultFileName(getDefaultExportFileName(QString()));
        dialog.exec();
    });

    QPushButton* checkButton = new QPushButton(tr("Check Before Sending"), page);
    checkButton->setObjectName("worksheetCheckQuoteButton");
    checkButton->setToolTip(tr("Checks the quote: placeholder and missing prices, sheets not in the set, addenda, open questions, drawings and revision, "
                               "not-to-exceed quantities, poles, bases and heads, and the price per base against your past quotes"));
    connect(checkButton, &QPushButton::clicked, this, [this]()
    {
        const pdf::PDFQuoteCheckIssues issues = checkQuote();
        if (issues.empty())
        {
            QMessageBox::information(this, tr("Check Before Sending"), tr("No problems found."));
        }
        else
        {
            QMessageBox::warning(this, tr("Check Before Sending"), pdf::PDFQuoteCheck::getText(issues));
        }
    });

    QPushButton* quoteTextButton = new QPushButton(tr("Copy Quote Text"), page);
    quoteTextButton->setObjectName("worksheetCopyQuoteTextButton");
    quoteTextButton->setToolTip(tr("Copies the quote as lines of a description and an amount (tab separated) to paste into an estimate of QuickBooks: "
                                   "the lump sum, the scope, options and alternates (not added into the total), inclusions, exclusions at $0.00 and the assumptions"));
    connect(quoteTextButton, &QPushButton::clicked, this, [this, quoteTextButton]()
    {
        if (!m_result.isFinalQuoteAllowed())
        {
            QMessageBox::warning(this, tr("Copy Quote Text"), m_result.getFinalQuoteError());
            return;
        }

        // The text goes to the customer as the proposal does, so it is checked as well
        const pdf::PDFQuoteCheckIssues issues = checkQuote();
        if (!issues.empty() &&
            QMessageBox::question(this, tr("Copy Quote Text"), tr("%1\n\nCopy the quote text anyway?").arg(pdf::PDFQuoteCheck::getText(issues))) != QMessageBox::Yes)
        {
            return;
        }

        QGuiApplication::clipboard()->setText(getQuoteText());
        QToolTip::showText(quoteTextButton->mapToGlobal(QPoint(0, quoteTextButton->height())),
                           tr("The quote text is in the clipboard - paste it into the estimate of QuickBooks."), quoteTextButton);
    });

    QHBoxLayout* buttonsLayout = new QHBoxLayout();
    buttonsLayout->addWidget(exportXlsxButton);
    buttonsLayout->addWidget(proposalButton);
    buttonsLayout->addWidget(accountingButton);
    buttonsLayout->addWidget(quoteTextButton);
    buttonsLayout->addWidget(checkButton);
    buttonsLayout->addStretch(1);

    QVBoxLayout* layout = new QVBoxLayout(page);
    layout->addWidget(m_summaryTable, 1);
    layout->addLayout(buttonsLayout);

    tabWidget->addTab(page, tr("Bid Summary"));
}

pdf::PDFEstimateWorksheet PDFEstimateWorksheetDialog::getWorksheet() const
{
    pdf::PDFEstimateWorksheet worksheet = m_worksheet;
    worksheet.removeEmptyOverrides();
    return worksheet;
}

void PDFEstimateWorksheetDialog::setEstimate(pdf::PDFEstimate estimate)
{
    m_pendingEstimate = std::move(estimate);
    applyPendingEstimate();
}

void PDFEstimateWorksheetDialog::applyPendingEstimate()
{
    if (!m_pendingEstimate)
    {
        return;
    }

    // Rows of the view are created again, so a cell must not be edited and no menu or
    // dialog can work with the old rows
    const QWidget* focusWidget = QApplication::focusWidget();
    const QWidget* modalWidget = QApplication::activeModalWidget();
    if ((focusWidget && m_view->viewport()->isAncestorOf(focusWidget)) || QApplication::activePopupWidget() || (modalWidget && modalWidget != this))
    {
        QTimer::singleShot(250, this, &PDFEstimateWorksheetDialog::applyPendingEstimate);
        return;
    }

    m_estimate = std::move(*m_pendingEstimate);
    m_pendingEstimate.reset();
    recalculate();
}

bool PDFEstimateWorksheetDialog::isModified() const
{
    return !(getWorksheet() == m_originalWorksheet);
}

void PDFEstimateWorksheetDialog::reject()
{
    // Escape, Cancel and the close button of the window would drop all the work silently
    if (isModified())
    {
        const QMessageBox::StandardButton button = QMessageBox::question(this, windowTitle(), tr("The job details have been changed. Do you want to keep the changes?"),
                                                                         QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
        if (button == QMessageBox::Save)
        {
            accept();
            return;
        }
        if (button != QMessageBox::Discard)
        {
            return;
        }
    }

    BaseClass::reject();
}

void PDFEstimateWorksheetDialog::done(int result)
{
    QSettings().setValue("JobDetails/geometry", saveGeometry());
    BaseClass::done(result);
}

void PDFEstimateWorksheetDialog::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
    {
        if (event->modifiers().testFlag(Qt::ControlModifier))
        {
            accept();
            return;
        }

        // Enter confirms a typed value or a row of the worksheet. It closes the dialog
        // only from a button, otherwise the dialog would close in the middle of the work.
        if (!qobject_cast<QAbstractButton*>(focusWidget()) || qobject_cast<QCheckBox*>(focusWidget()))
        {
            event->accept();
            return;
        }
    }

    BaseClass::keyPressEvent(event);
}

void PDFEstimateWorksheetDialog::setGrouping(pdf::PDFWorksheetGrouping grouping)
{
    if (m_grouping != grouping)
    {
        m_grouping = grouping;
        m_collapsedGroups.clear();
        const int index = m_groupingComboBox->findData(int(grouping));
        if (index != m_groupingComboBox->currentIndex())
        {
            QSignalBlocker blocker(m_groupingComboBox);
            m_groupingComboBox->setCurrentIndex(index);
        }
        updateView();
    }
}

QString PDFEstimateWorksheetDialog::addExtraLine(pdf::PDFWorksheetExtraLine line)
{
    if (line.id.isEmpty())
    {
        line.id = pdf::PDFEstimateLibrary::createId();
    }
    const QString id = line.id;
    m_worksheet.extraLines.push_back(std::move(line));
    recalculate();
    return id;
}

QString PDFEstimateWorksheetDialog::addLibraryItem(const QString& itemId)
{
    const pdf::PDFCostItem* item = m_library.findItem(itemId);
    if (!item)
    {
        return QString();
    }

    pdf::PDFWorksheetExtraLine line;
    line.description = item->name;
    line.category = item->category;
    line.unit = item->unit;
    line.unitCost = item->getPrice(m_library.pricing, m_library.markupPercent);
    line.placeholder = item->placeholder;
    line.quantity = 1.0;
    line.id = pdf::PDFEstimateLibrary::createId();
    const QString id = line.id;

    // Labor unit of the item, as the lines of the takeoff have it. An all-in sell price
    // includes the labor.
    const bool isLaborInSellPrice = m_library.pricing == pdf::PDFEstimatePricing::Sell && item->hasSellPrice();
    if (item->laborHours > 0.0 && !isLaborInSellPrice)
    {
        const pdf::PDFLaborCrew* crew = m_library.getItemCrew(*item);
        pdf::PDFWorksheetExtraLine laborLine;
        laborLine.id = pdf::PDFEstimateLibrary::createId();
        laborLine.laborOfLineId = id;
        laborLine.laborPerUnit = item->laborHours * m_library.getWholeJobLaborMultiplier();
        laborLine.description = crew ? crew->name : tr("Labor (no crew)");
        laborLine.category = pdf::PDFCostCategory::Labor;
        laborLine.quantity = line.quantity * laborLine.laborPerUnit;
        laborLine.unit = tr("hr");
        laborLine.unitCost = crew ? m_library.getCrewRate(*crew) : 0.0;
        laborLine.placeholder = crew && crew->placeholder;
        laborLine.note = tr("Labor of %1").arg(item->name);
        m_worksheet.extraLines.push_back(std::move(line));
        m_worksheet.extraLines.push_back(std::move(laborLine));
        recalculate();
        return id;
    }

    return addExtraLine(std::move(line));
}

void PDFEstimateWorksheetDialog::removeExtraLine(const QString& id)
{
    m_worksheet.removeExtraLine(id);
    recalculate();
}

const pdf::PDFWorksheetRow* PDFEstimateWorksheetDialog::getRow(int rowIndex) const
{
    return (rowIndex >= 0 && rowIndex < int(m_result.rows.size())) ? &m_result.rows[rowIndex] : nullptr;
}

void PDFEstimateWorksheetDialog::setQuantity(int rowIndex, pdf::PDFReal quantity)
{
    const pdf::PDFWorksheetRow* row = getRow(rowIndex);
    if (!row || !row->priced)
    {
        return;
    }

    if (row->isExtraLine())
    {
        m_worksheet.setExtraLineQuantity(row->extraLineId, quantity);
    }
    else
    {
        // Labor follows the changed quantity of its item, so its hours of the takeoff can be a change too
        const bool isTakeoff = std::isnan(quantity) || qFuzzyCompare(1.0 + quantity, 1.0 + row->defaultQuantity);
        pdf::PDFWorksheetOverride& lineOverride = m_worksheet.getOverride(row->key);
        lineOverride.quantity = isTakeoff ? qQNaN() : quantity;

        // The check of the quote warns, when the plan is changed later
        lineOverride.takeoffQuantity = isTakeoff ? qQNaN() : row->takeoffQuantity;
        m_worksheet.removeEmptyOverrides();
    }
    recalculate();
}

void PDFEstimateWorksheetDialog::setUnitCost(int rowIndex, pdf::PDFReal unitCost)
{
    const pdf::PDFWorksheetRow* row = getRow(rowIndex);
    if (!row || !row->priced)
    {
        return;
    }

    if (row->isExtraLine())
    {
        if (pdf::PDFWorksheetExtraLine* line = m_worksheet.findExtraLine(row->extraLineId); line && std::isfinite(unitCost))
        {
            line->unitCost = unitCost;
            line->placeholder = false;
        }
    }
    else
    {
        const bool isLibrary = std::isnan(unitCost) || qFuzzyCompare(1.0 + unitCost, 1.0 + row->libraryUnitCost);
        m_worksheet.getOverride(row->key).unitCost = isLibrary ? qQNaN() : unitCost;
        m_worksheet.removeEmptyOverrides();
    }
    recalculate();
}

void PDFEstimateWorksheetDialog::setExcluded(int rowIndex, bool excluded)
{
    const pdf::PDFWorksheetRow* row = getRow(rowIndex);
    if (!row || row->isExtraLine())
    {
        return;
    }

    m_worksheet.setLineState(m_estimate, { rowIndex }, excluded, std::nullopt, std::nullopt);
    recalculate();
}

void PDFEstimateWorksheetDialog::setPhase(int rowIndex, const QString& phase)
{
    const pdf::PDFWorksheetRow* row = getRow(rowIndex);
    if (!row)
    {
        return;
    }

    m_worksheet.setLineState(m_estimate, { rowIndex }, std::nullopt, phase.trimmed(), std::nullopt);
    recalculate();
}

void PDFEstimateWorksheetDialog::setAlternate(int rowIndex, const QString& alternateId)
{
    const pdf::PDFWorksheetRow* row = getRow(rowIndex);
    if (!row)
    {
        return;
    }

    const QString id = m_worksheet.findAlternate(alternateId) ? alternateId : QString();
    m_worksheet.setLineState(m_estimate, { rowIndex }, std::nullopt, std::nullopt, id);
    recalculate();
}

void PDFEstimateWorksheetDialog::resetRow(int rowIndex)
{
    const pdf::PDFWorksheetRow* row = getRow(rowIndex);
    if (row && !row->isExtraLine())
    {
        m_worksheet.removeOverrides(QStringList() << row->key);
        recalculate();
    }
}

void PDFEstimateWorksheetDialog::setNotToExceed(const QString& label, pdf::PDFReal quantity)
{
    if (label.isEmpty())
    {
        return;
    }

    if (std::isfinite(quantity) && quantity > 0.0)
    {
        m_worksheet.notToExceed[label] = quantity;
    }
    else
    {
        m_worksheet.notToExceed.erase(label);
    }
    recalculate();
}

QString PDFEstimateWorksheetDialog::getNewAlternateName(const QString& pattern) const
{
    // The number of a removed alternate can be in the middle
    int number = int(m_worksheet.alternates.size()) + 1;
    while (m_worksheet.getUniqueAlternateName(pattern.arg(number)) != pattern.arg(number))
    {
        ++number;
    }
    return pattern.arg(number);
}

QString PDFEstimateWorksheetDialog::addAlternate(const QString& name, bool deduct, bool option)
{
    pdf::PDFWorksheetAlternate alternate;
    alternate.id = pdf::PDFEstimateLibrary::createId();
    alternate.name = m_worksheet.getUniqueAlternateName(name);
    alternate.deduct = deduct;
    alternate.option = option;
    m_worksheet.alternates.push_back(alternate);
    recalculate();
    return alternate.id;
}

QModelIndex PDFEstimateWorksheetDialog::findIndex(int rowIndex, int column) const
{
    for (int groupRow = 0; groupRow < m_model->rowCount(); ++groupRow)
    {
        const QModelIndex groupIndex = m_model->index(groupRow, 0);
        for (int row = 0; row < m_model->rowCount(groupIndex); ++row)
        {
            const QModelIndex index = m_model->index(row, column, groupIndex);
            if (index.data(RowIndexRole).toInt() == rowIndex)
            {
                return index;
            }
        }
    }

    return QModelIndex();
}

bool PDFEstimateWorksheetDialog::selectRow(int estimateLineIndex, const QString& extraLineId, const QString& rowKey)
{
    for (size_t i = 0; i < m_result.rows.size(); ++i)
    {
        const pdf::PDFWorksheetRow& row = m_result.rows[i];
        const bool isFound = (estimateLineIndex >= 0 && row.estimateLineIndex == estimateLineIndex) ||
                             (!extraLineId.isEmpty() && row.extraLineId == extraLineId) ||
                             (!rowKey.isEmpty() && row.estimateLineIndex < 0 && row.key == rowKey);
        if (!isFound)
        {
            continue;
        }

        const QModelIndex index = findIndex(int(i), QuantityColumn);
        if (!index.isValid())
        {
            return false;
        }

        m_view->expand(index.parent());
        m_view->setCurrentIndex(index);
        m_view->scrollTo(index, QAbstractItemView::PositionAtCenter);
        m_view->setFocus();
        return true;
    }

    return false;
}

bool PDFEstimateWorksheetDialog::exportXlsx(const QString& fileName, QString* errorMessage) const
{
    return pdf::PDFEstimateWorksheet::writeXlsx(fileName, m_result, m_worksheet.job, errorMessage);
}

bool PDFEstimateWorksheetDialog::exportProposal(const QString& fileName, QString* errorMessage, bool draft) const
{
    return pdf::PDFEstimateWorksheet::writeProposal(fileName, m_result, getQuoteJob(), QDate::currentDate(), errorMessage, draft);
}

void PDFEstimateWorksheetDialog::recalculate()
{
    m_result = m_worksheet.calculate(m_estimate);
    updateView();
    updateAlternates();
    updateSummary();
    m_messageLabel->hide();
    addUndoState();
}

void PDFEstimateWorksheetDialog::addUndoState()
{
    pdf::PDFEstimateWorksheet state = m_worksheet;
    state.job = pdf::PDFWorksheetJob();
    if (m_undoStates.empty())
    {
        m_undoStates.push_back(std::move(state));
    }
    else if (!(m_undoStates[m_undoIndex] == state))
    {
        if (m_undoSource && m_undoSource == m_lastUndoSource && !canRedo() && canUndo())
        {
            // Steps of one spin box are one change
            m_undoStates[m_undoIndex] = std::move(state);
        }
        else
        {
            m_undoStates.resize(m_undoIndex + 1);
            m_undoStates.push_back(std::move(state));
            if (m_undoStates.size() > MAX_UNDO_STEPS + 1)
            {
                m_undoStates.erase(m_undoStates.begin());
            }
            m_undoIndex = m_undoStates.size() - 1;
        }
        m_lastUndoSource = m_undoSource;
    }
    updateUndoButtons();
}

void PDFEstimateWorksheetDialog::restoreUndoState(size_t index)
{
    // The texts of the job typed meanwhile stay
    pdf::PDFWorksheetJob job = m_worksheet.job;
    m_undoIndex = index;
    m_lastUndoSource = nullptr;
    m_worksheet = m_undoStates[index];
    m_worksheet.job = std::move(job);
    loadRates();
    recalculate();
}

void PDFEstimateWorksheetDialog::updateUndoButtons()
{
    m_undoButton->setEnabled(canUndo());
    m_redoButton->setEnabled(canRedo());
}

void PDFEstimateWorksheetDialog::undo()
{
    if (canUndo())
    {
        restoreUndoState(m_undoIndex - 1);
    }
}

void PDFEstimateWorksheetDialog::redo()
{
    if (canRedo())
    {
        restoreUndoState(m_undoIndex + 1);
    }
}

void PDFEstimateWorksheetDialog::showInvalidNumber(const QString& text)
{
    // The old value is shown again in the cell
    recalculate();
    m_messageLabel->setText(tr("'%1' is not a number, so the old value was kept. Type a number such as 12, 12.5 or 1,250.").arg(text.trimmed()));
    m_messageLabel->show();
}

QString PDFEstimateWorksheetDialog::getAlternateName(const QString& id) const
{
    const pdf::PDFWorksheetAlternate* alternate = m_worksheet.findAlternate(id);
    return alternate ? alternate->name : tr("Base Bid");
}

QString PDFEstimateWorksheetDialog::getAlternateId(const QString& name) const
{
    for (const pdf::PDFWorksheetAlternate& alternate : m_worksheet.alternates)
    {
        if (alternate.name == name)
        {
            return alternate.id;
        }
    }
    return QString();
}

bool PDFEstimateWorksheetDialog::parseNumber(const QString& text, pdf::PDFReal& value)
{
    const QLocale locale;
    QString number = text;
    number.remove(locale.currencySymbol());
    number.remove(QLatin1Char('$'));

    // Spaces and apostrophes only group the digits
    static const QRegularExpression groupingExpression(QStringLiteral("[\\s\\p{Zs}'\\x{2019}]"));
    number.remove(groupingExpression);

    // Quantities are shown with a decimal point in all locales, so a single point is always decimal.
    // A single comma is decimal only in the locales using it. When both are used, the last one is decimal.
    const qsizetype pointCount = number.count(QLatin1Char('.'));
    const qsizetype commaCount = number.count(QLatin1Char(','));
    QChar decimalSeparator = QLatin1Char('.');
    if (pointCount > 0 && commaCount > 0)
    {
        decimalSeparator = number.lastIndexOf(QLatin1Char(',')) > number.lastIndexOf(QLatin1Char('.')) ? QLatin1Char(',') : QLatin1Char('.');
    }
    else if (pointCount > 1 || (commaCount == 1 && locale.decimalPoint() == QLatin1String(",")))
    {
        decimalSeparator = QLatin1Char(',');
    }

    // Groups of the thousands must have three digits, "1,5" is not 15
    static const QRegularExpression pointExpression(QStringLiteral("^[+-]?(\\d*|\\d{1,3}(,\\d{3})+)(\\.\\d*)?$"));
    static const QRegularExpression commaExpression(QStringLiteral("^[+-]?(\\d*|\\d{1,3}(\\.\\d{3})+)(,\\d*)?$"));
    const bool isPoint = decimalSeparator == QLatin1Char('.');
    if (!(isPoint ? pointExpression : commaExpression).match(number).hasMatch())
    {
        return false;
    }
    number.remove(isPoint ? QLatin1Char(',') : QLatin1Char('.'));
    number.replace(QLatin1Char(','), QLatin1Char('.'));

    bool ok = false;
    value = QLocale::c().toDouble(number, &ok);
    return ok && std::isfinite(value);
}

void PDFEstimateWorksheetDialog::updateView()
{
    m_updating = true;

    // Groups in the order of their first rows
    std::vector<QString> groupNames;
    std::map<QString, std::vector<int>> groups;
    for (size_t i = 0; i < m_result.rows.size(); ++i)
    {
        const QString name = pdf::PDFEstimateWorksheet::getGroupName(m_result, m_result.rows[i], m_grouping);
        if (!groups.count(name))
        {
            groupNames.push_back(name);
        }
        groups[name].push_back(int(i));
    }

    const QModelIndex currentIndex = m_view->currentIndex();
    const int currentRow = currentIndex.data(RowIndexRole).isValid() ? currentIndex.data(RowIndexRole).toInt() : -1;
    const int currentColumn = currentIndex.column();

    // The view is filled again after each change, the user stays at the place of the change
    const int verticalPosition = m_view->verticalScrollBar()->value();
    const int horizontalPosition = m_view->horizontalScrollBar()->value();

    m_model->clear();
    m_model->setHorizontalHeaderLabels(QStringList() << tr("Description") << tr("Category") << tr("Quantity") << tr("Unit") << tr("Unit Cost")
                                                     << tr("Total") << tr("Phase") << tr("Alternate") << tr("Note"));

    const QColor unpricedColor(230, 81, 0);
    const QColor excludedColor(140, 140, 140);
    const QColor changedColor(25, 118, 210);

    for (const QString& groupName : groupNames)
    {
        QList<QStandardItem*> groupRow;
        pdf::PDFReal groupTotal = 0.0;
        for (int rowIndex : groups[groupName])
        {
            const pdf::PDFWorksheetRow& row = m_result.rows[rowIndex];
            if (!row.isInBid())
            {
                continue;
            }

            // Options and alternates, which are not accepted, are not in the total of the bid,
            // their costs are shown when the lines are grouped by the alternates
            const pdf::PDFWorksheetAlternate* alternate = row.alternateId.isEmpty() ? nullptr : m_worksheet.findAlternate(row.alternateId);
            if (!alternate || alternate->isInTotal() || m_grouping == pdf::PDFWorksheetGrouping::Alternate)
            {
                groupTotal += alternate && alternate->deduct ? -row.total : row.total;
            }
        }

        for (int column = 0; column < ColumnCount; ++column)
        {
            QStandardItem* cell = new QStandardItem();
            cell->setEditable(false);
            cell->setData(-1, RowIndexRole);
            cell->setData(groupName, Qt::UserRole + 2);
            QFont font = cell->font();
            font.setBold(true);
            cell->setFont(font);
            if (column == DescriptionColumn)
            {
                cell->setText(QString("%1 (%2)").arg(groupName).arg(groups[groupName].size()));
            }
            else if (column == TotalColumn)
            {
                cell->setText(pdf::PDFEstimator::formatCurrency(groupTotal));
                cell->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            }
            groupRow << cell;
        }

        for (int rowIndex : groups[groupName])
        {
            const pdf::PDFWorksheetRow& row = m_result.rows[rowIndex];
            QList<QStandardItem*> cells;
            for (int column = 0; column < ColumnCount; ++column)
            {
                QStandardItem* cell = new QStandardItem();
                cell->setData(rowIndex, RowIndexRole);
                cell->setEditable(false);
                switch (column)
                {
                    case DescriptionColumn:
                        cell->setText(row.description);
                        cell->setEditable(row.isExtraLine());
                        if (!row.isExtraLine())
                        {
                            cell->setCheckable(true);
                            cell->setCheckState(row.excluded ? Qt::Unchecked : Qt::Checked);
                            cell->setToolTip(row.priced ? tr("Takeoff: %1 - uncheck to leave the line out of the bid").arg(row.takeoffLabel)
                                                        : tr("Takeoff '%1' has no price - add an assembly in the price library, or uncheck to leave it out").arg(row.takeoffLabel));
                        }
                        else
                        {
                            cell->setToolTip(tr("Line not on the plan"));
                        }
                        break;
                    case CategoryColumn:
                        cell->setText(row.priced ? pdf::PDFEstimator::getCategoryName(row.category) : tr("Not Priced"));
                        cell->setEditable(row.isExtraLine());
                        break;
                    case QuantityColumn:
                        cell->setText(pdf::PDFMarkupsList::formatValue(row.quantity));
                        cell->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                        cell->setEditable(row.priced);
                        if (row.quantityOverridden)
                        {
                            cell->setForeground(changedColor);
                            cell->setToolTip(tr("Changed in this job, takeoff: %1 %2").arg(pdf::PDFMarkupsList::formatValue(row.takeoffQuantity), row.unit));
                        }
                        break;
                    case UnitColumn:
                        cell->setText(row.unit);
                        cell->setEditable(row.isExtraLine());
                        break;
                    case UnitCostColumn:
                        cell->setText(row.priced ? pdf::PDFPriceListImport::formatUnitCost(row.unitCost) : QString());
                        cell->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                        cell->setEditable(row.priced);
                        if (row.unitCostOverridden)
                        {
                            cell->setForeground(changedColor);
                            cell->setToolTip(tr("Changed in this job, price library: %1").arg(pdf::PDFPriceListImport::formatUnitCost(row.libraryUnitCost)));
                        }
                        break;
                    case TotalColumn:
                        cell->setText(row.priced ? pdf::PDFEstimator::formatCurrency(row.total) : QString());
                        cell->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                        break;
                    case PhaseColumn:
                        cell->setText(row.phase);
                        cell->setEditable(true);
                        break;
                    case AlternateColumn:
                        cell->setText(row.alternateId.isEmpty() ? QString() : getAlternateName(row.alternateId));
                        cell->setEditable(!m_worksheet.alternates.empty() && !row.rule); // the small job rules belong to the whole job
                        break;
                    case NoteColumn:
                        cell->setText(row.note);
                        cell->setEditable(true);
                        break;
                    default:
                        break;
                }

                if (!row.priced && !row.excluded)
                {
                    cell->setForeground(unpricedColor);
                }
                else if (row.excluded)
                {
                    cell->setForeground(excludedColor);
                }
                cells << cell;
            }
            groupRow.front()->appendRow(cells);
        }

        m_model->appendRow(groupRow);
        const QModelIndex groupIndex = m_model->indexFromItem(groupRow.front());
        m_view->setExpanded(groupIndex, !m_collapsedGroups.count(groupName));
    }

    for (int column = 0; column < ColumnCount; ++column)
    {
        m_view->resizeColumnToContents(column);
    }

    if (currentRow >= 0)
    {
        const QModelIndex index = findIndex(currentRow, qMax(0, currentColumn));
        if (index.isValid())
        {
            m_view->setCurrentIndex(index);
        }
    }

    // The rows are laid out by the resized columns, so the scroll bars have their ranges
    m_view->verticalScrollBar()->setValue(verticalPosition);
    m_view->horizontalScrollBar()->setValue(horizontalPosition);

    QString text = tr("Base bid: %1").arg(pdf::PDFEstimator::formatCurrency(m_result.base.total));
    if (!m_result.alternates.empty())
    {
        text += QStringLiteral("    ") + tr("With accepted alternates: %1").arg(pdf::PDFEstimator::formatCurrency(m_result.total));
    }
    if (m_result.base.laborHours > 0.0)
    {
        text += QStringLiteral("    ") + tr("Labor: %1 hr").arg(pdf::PDFMarkupsList::formatValue(m_result.base.laborHours));
    }
    if (m_result.unpricedCount > 0)
    {
        text += QStringLiteral("    ") + tr("%n takeoff item(s) without a price", nullptr, m_result.unpricedCount);
    }
    if (!m_result.staleOverrides.isEmpty())
    {
        text += QStringLiteral("    ") + tr("%n change(s) of lines no longer in the takeoff are kept", nullptr, int(m_result.staleOverrides.size()));
    }
    m_totalLabel->setText(text);

    m_updating = false;
}

void PDFEstimateWorksheetDialog::updateAlternates()
{
    m_updating = true;
    m_alternatesTable->setRowCount(int(m_worksheet.alternates.size()));
    for (int i = 0; i < int(m_worksheet.alternates.size()); ++i)
    {
        const pdf::PDFWorksheetAlternate& alternate = m_worksheet.alternates[i];
        m_alternatesTable->setItem(i, 0, new QTableWidgetItem(alternate.name));

        QComboBox* kindComboBox = qobject_cast<QComboBox*>(m_alternatesTable->cellWidget(i, 1));
        if (!kindComboBox)
        {
            kindComboBox = new QComboBox(m_alternatesTable);
            kindComboBox->addItem(tr("Add"));
            kindComboBox->addItem(tr("Deduct"));
            connect(kindComboBox, &QComboBox::currentIndexChanged, this, [this, kindComboBox](int index)
            {
                for (int row = 0; row < m_alternatesTable->rowCount(); ++row)
                {
                    if (m_alternatesTable->cellWidget(row, 1) == kindComboBox && row < int(m_worksheet.alternates.size()) && !m_updating)
                    {
                        m_worksheet.alternates[row].deduct = index == 1;
                        QTimer::singleShot(0, this, &PDFEstimateWorksheetDialog::recalculate);
                    }
                }
            });
            pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(kindComboBox);
            m_alternatesTable->setCellWidget(i, 1, kindComboBox);
        }
        kindComboBox->setCurrentIndex(alternate.deduct ? 1 : 0);

        QTableWidgetItem* acceptedItem = new QTableWidgetItem();
        acceptedItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        acceptedItem->setCheckState(alternate.accepted ? Qt::Checked : Qt::Unchecked);
        if (alternate.option)
        {
            // An option is never in the total of the bid
            acceptedItem->setFlags(Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            acceptedItem->setToolTip(tr("Options are never added into the total"));
        }
        m_alternatesTable->setItem(i, 2, acceptedItem);

        QTableWidgetItem* optionItem = new QTableWidgetItem();
        optionItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        optionItem->setCheckState(alternate.option ? Qt::Checked : Qt::Unchecked);
        m_alternatesTable->setItem(i, 3, optionItem);
    }
    m_updating = false;
}

void PDFEstimateWorksheetDialog::updateSummary()
{
    const std::vector<QStringList> table = pdf::PDFEstimateWorksheet::createSummaryTable(m_result);
    m_summaryTable->setRowCount(int(table.size()));
    for (int i = 0; i < int(table.size()); ++i)
    {
        const bool bold = table[i].value(2) == QLatin1String("total");
        for (int column = 0; column < 2; ++column)
        {
            QTableWidgetItem* item = new QTableWidgetItem(table[i].value(column));
            if (column == 1)
            {
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            }
            QFont font = item->font();
            font.setBold(bold);
            item->setFont(font);
            m_summaryTable->setItem(i, column, item);
        }
    }
}

void PDFEstimateWorksheetDialog::loadRates()
{
    m_updating = true;
    for (size_t i = 0; i < m_categoryMarkupSpinBoxes.size(); ++i)
    {
        m_categoryMarkupSpinBoxes[i]->setValue(m_worksheet.categoryMarkupPercents[i]);
    }
    m_taxSpinBox->setValue(std::isnan(m_worksheet.materialTaxPercent) ? m_estimate.materialTaxPercent : m_worksheet.materialTaxPercent);
    m_overheadSpinBox->setValue(std::isnan(m_worksheet.overheadProfitPercent) ? m_estimate.markupPercent : m_worksheet.overheadProfitPercent);
    m_contingencySpinBox->setValue(m_worksheet.contingencyPercent);
    m_bondSpinBox->setValue(m_worksheet.bondPercent);
    m_mobilizationsSpinBox->setValue(m_worksheet.extraMobilizations);
    m_updating = false;
}

void PDFEstimateWorksheetDialog::saveRates()
{
    for (size_t i = 0; i < m_categoryMarkupSpinBoxes.size(); ++i)
    {
        m_worksheet.categoryMarkupPercents[i] = m_categoryMarkupSpinBoxes[i]->value();
    }

    // Tax and overhead equal to the price library follow the price library. The spin box
    // shows the rate rounded to its decimals, the rounding is not a change by the user.
    auto getRate = [](const QDoubleSpinBox* spinBox, pdf::PDFReal libraryRate)
    {
        const pdf::PDFReal value = spinBox->value();
        const pdf::PDFReal tolerance = 0.5 * std::pow(10.0, -spinBox->decimals()) + 1e-9;
        return qAbs(value - libraryRate) <= tolerance ? qQNaN() : value;
    };
    m_worksheet.materialTaxPercent = getRate(m_taxSpinBox, m_estimate.materialTaxPercent);
    m_worksheet.overheadProfitPercent = getRate(m_overheadSpinBox, m_estimate.markupPercent);
    m_worksheet.contingencyPercent = m_contingencySpinBox->value();
    m_worksheet.bondPercent = m_bondSpinBox->value();
}

void PDFEstimateWorksheetDialog::saveJob()
{
    pdf::PDFWorksheetJob& job = m_worksheet.job;
    job.projectName = m_projectNameEdit->text();
    job.projectAddress = m_projectAddressEdit->text();
    job.client = m_clientEdit->text();
    job.clientAddress = m_clientAddressEdit->toPlainText();
    job.attention = m_attentionEdit->text();
    job.company = m_companyEdit->text();
    job.companyAddress = m_companyAddressEdit->toPlainText();
    job.estimator = m_estimatorEdit->text();
    job.bidDate = m_bidDateEdit->text();
    job.scope = m_scopeEdit->toPlainText();
    job.inclusions = m_inclusionsEdit->toPlainText();
    job.exclusions = m_exclusionsEdit->toPlainText();
    job.validityDays = m_validitySpinBox->value();
    job.itemizedProposal = m_itemizedCheckBox->isChecked();
    if (m_termsEdit)
    {
        job.lumpSumQuote = m_lumpSumCheckBox->isChecked();
        job.drawings = m_drawingsEdit->text();
        job.revision = m_revisionEdit->text();
        job.intro = m_introEdit->toPlainText();
        job.assumptions = m_assumptionsEdit->toPlainText();
        job.terms = m_termsEdit->toPlainText();
    }
    if (m_openQuestionsEdit)
    {
        job.addenda = m_addendaEdit->toPlainText();
        job.addendaReviewed = m_addendaReviewedCheckBox->isChecked();
        job.openQuestions = m_openQuestionsEdit->toPlainText();
    }
    if (m_itemizedCheckBox)
    {
        m_itemizedCheckBox->setEnabled(!job.lumpSumQuote);
    }
}

void PDFEstimateWorksheetDialog::insertStandardWording()
{
    const pdf::PDFQuoteWording& wording = m_library.quoteWording;
    const std::pair<QTextEdit*, QString> standardTexts[] = { { m_introEdit, wording.intro }, { m_scopeEdit, wording.scope }, { m_inclusionsEdit, wording.inclusions },
                                                             { m_exclusionsEdit, wording.exclusions }, { m_assumptionsEdit, wording.assumptions }, { m_termsEdit, wording.terms } };
    for (const auto& [edit, text] : standardTexts)
    {
        if (edit->toPlainText().trimmed().isEmpty() && !text.isEmpty())
        {
            edit->setPlainText(text);
        }
    }
    saveJob();
}

pdf::PDFWorksheetJob PDFEstimateWorksheetDialog::getQuoteJob() const
{
    return m_worksheet.job.withWording(m_library.quoteWording);
}

pdf::PDFQuoteCheckIssues PDFEstimateWorksheetDialog::checkQuote() const
{
    return pdf::PDFQuoteCheck::check(m_result, getQuoteJob(), m_checkInputs);
}

void PDFEstimateWorksheetDialog::recordSentQuote(const QDate& date)
{
    pdf::PDFQuoteHistory history = pdf::PDFQuoteHistory::load();
    history.add(pdf::PDFQuoteCheck::createHistoryEntry(m_result, getQuoteJob(), m_checkInputs.poleCounts, date));
    pdf::PDFQuoteHistory::save(history);
    m_checkInputs.history = std::move(history);
}

QString PDFEstimateWorksheetDialog::getQuoteText() const
{
    return pdf::PDFEstimateWorksheet::createQuoteText(m_result, getQuoteJob());
}

QString PDFEstimateWorksheetDialog::getOriginalNote(const pdf::PDFWorksheetRow& row) const
{
    if (row.estimateLineIndex >= 0 && size_t(row.estimateLineIndex) < m_estimate.lines.size())
    {
        return m_estimate.lines[row.estimateLineIndex].note;
    }
    return QString();
}

void PDFEstimateWorksheetDialog::onItemChanged(QStandardItem* item)
{
    if (m_updating)
    {
        return;
    }

    const int rowIndex = item->data(RowIndexRole).toInt();
    if (!getRow(rowIndex))
    {
        return;
    }

    // The model is rebuilt after the change, so the change is applied later
    const int column = item->column();
    const QString text = item->text();
    const bool checked = item->checkState() == Qt::Checked;
    QTimer::singleShot(0, this, [this, rowIndex, column, text, checked]()
    {
        const pdf::PDFWorksheetRow* row = getRow(rowIndex);
        if (!row)
        {
            return;
        }

        pdf::PDFWorksheetExtraLine* line = row->isExtraLine() ? m_worksheet.findExtraLine(row->extraLineId) : nullptr;
        pdf::PDFReal value = 0.0;
        switch (column)
        {
            case DescriptionColumn:
                if (line)
                {
                    line->description = text.trimmed();
                    recalculate();
                }
                else if (checked == row->excluded)
                {
                    setExcluded(rowIndex, !checked);
                }
                break;
            case CategoryColumn:
                if (line)
                {
                    for (int i = 0; i < int(pdf::PDFCostCategory::LastCategory); ++i)
                    {
                        if (pdf::PDFEstimator::getCategoryName(pdf::PDFCostCategory(i)) == text)
                        {
                            line->category = pdf::PDFCostCategory(i);
                        }
                    }
                }
                recalculate();
                break;
            case QuantityColumn:
                if (text.trimmed().isEmpty())
                {
                    setQuantity(rowIndex, qQNaN());
                }
                else if (parseNumber(text, value))
                {
                    setQuantity(rowIndex, value);
                }
                else
                {
                    showInvalidNumber(text);
                }
                break;
            case UnitColumn:
                if (line)
                {
                    line->unit = text.trimmed();
                }
                recalculate();
                break;
            case UnitCostColumn:
                if (text.trimmed().isEmpty())
                {
                    setUnitCost(rowIndex, qQNaN());
                }
                else if (parseNumber(text, value))
                {
                    setUnitCost(rowIndex, value);
                }
                else
                {
                    showInvalidNumber(text);
                }
                break;
            case PhaseColumn:
                setPhase(rowIndex, text);
                break;
            case AlternateColumn:
                setAlternate(rowIndex, getAlternateId(text));
                break;
            case NoteColumn:
                if (line)
                {
                    line->note = text.trimmed();
                }
                else
                {
                    m_worksheet.getOverride(row->key).note = text.trimmed() == getOriginalNote(*row) ? QString() : text.trimmed();
                    m_worksheet.removeEmptyOverrides();
                }
                recalculate();
                break;
            default:
                recalculate();
                break;
        }
    });
}

std::vector<int> PDFEstimateWorksheetDialog::getSelectedRows() const
{
    std::vector<int> rows;
    for (const QModelIndex& index : m_view->selectionModel()->selectedRows())
    {
        const int rowIndex = index.data(RowIndexRole).toInt();
        if (rowIndex >= 0)
        {
            rows.push_back(rowIndex);
        }
        else
        {
            // A group means all of its rows
            for (int i = 0; i < m_model->rowCount(index); ++i)
            {
                rows.push_back(m_model->index(i, 0, index).data(RowIndexRole).toInt());
            }
        }
    }
    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
    return rows;
}

void PDFEstimateWorksheetDialog::onAddLine()
{
    pdf::PDFWorksheetExtraLine line;
    line.description = tr("New line");
    line.unit = tr("ea");

    // The line goes to the phase / alternate of the current row
    // (without a current row the role is not valid, which would read as the first row)
    const QVariant currentRow = m_view->currentIndex().data(RowIndexRole);
    const pdf::PDFWorksheetRow* current = getRow(currentRow.isValid() ? currentRow.toInt() : -1);
    if (current)
    {
        line.phase = current->phase;
        line.alternateId = current->alternateId;
        line.space = current->space;
    }

    const QString id = addExtraLine(std::move(line));
    for (size_t i = 0; i < m_result.rows.size(); ++i)
    {
        if (m_result.rows[i].extraLineId == id)
        {
            const QModelIndex index = findIndex(int(i), DescriptionColumn);
            m_view->setCurrentIndex(index);
            m_view->edit(index);
            break;
        }
    }
}

void PDFEstimateWorksheetDialog::onAddFromLibrary()
{
    if (m_library.items.empty())
    {
        QMessageBox::information(this, tr("Add from Library"), tr("The price library has no cost items yet. Add a line with Add Line and type its price, or fill the price library first."));
        return;
    }

    // List of the cost items with a filter, the library has tens to hundreds of them
    QDialog dialog(this);
    dialog.setObjectName("worksheetLibraryItemDialog");
    dialog.setWindowTitle(tr("Add from Library"));
    QVBoxLayout* layout = new QVBoxLayout(&dialog);

    QLineEdit* filterEdit = new QLineEdit(&dialog);
    filterEdit->setObjectName("worksheetLibraryFilterEdit");
    filterEdit->setPlaceholderText(tr("Search the cost items"));
    filterEdit->setClearButtonEnabled(true);
    layout->addWidget(filterEdit);

    QListWidget* listWidget = new QListWidget(&dialog);
    listWidget->setObjectName("worksheetLibraryItemList");
    std::vector<const pdf::PDFCostItem*> items;
    for (const pdf::PDFCostItem& item : m_library.items)
    {
        items.push_back(&item);
    }
    std::stable_sort(items.begin(), items.end(), [](const pdf::PDFCostItem* left, const pdf::PDFCostItem* right) { return left->name.compare(right->name, Qt::CaseInsensitive) < 0; });
    for (const pdf::PDFCostItem* item : items)
    {
        const QString text = QString("%1 (%2 / %3)").arg(item->name, pdf::PDFEstimator::formatCurrency(item->getPrice(m_library.pricing, m_library.markupPercent)), item->unit);
        QListWidgetItem* listItem = new QListWidgetItem(text, listWidget);
        listItem->setData(Qt::UserRole, item->id);
        listItem->setData(Qt::UserRole + 1, QString("%1 %2 %3").arg(item->name, item->catalogNumber, item->supplier));
    }
    listWidget->setCurrentRow(0);
    layout->addWidget(listWidget);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttonBox->button(QDialogButtonBox::Ok)->setText(tr("Add"));
    layout->addWidget(buttonBox);
    connect(buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(listWidget, &QListWidget::itemDoubleClicked, &dialog, &QDialog::accept);
    connect(filterEdit, &QLineEdit::textChanged, &dialog, [listWidget, buttonBox](const QString& text)
    {
        // All words of the filter must be in the name, the catalog number or the supplier
        const QStringList words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        int firstVisible = -1;
        for (int i = 0; i < listWidget->count(); ++i)
        {
            QListWidgetItem* listItem = listWidget->item(i);
            const QString itemText = listItem->data(Qt::UserRole + 1).toString();
            const bool isVisible = std::all_of(words.cbegin(), words.cend(), [&itemText](const QString& word) { return itemText.contains(word, Qt::CaseInsensitive); });
            listItem->setHidden(!isVisible);
            if (isVisible && firstVisible < 0)
            {
                firstVisible = i;
            }
        }

        if (!listWidget->currentItem() || listWidget->currentItem()->isHidden())
        {
            listWidget->setCurrentRow(firstVisible);
        }
        buttonBox->button(QDialogButtonBox::Ok)->setEnabled(firstVisible >= 0);
    });
    dialog.resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(460, 420)));
    filterEdit->setFocus();

    if (dialog.exec() != QDialog::Accepted || !listWidget->currentItem() || listWidget->currentItem()->isHidden())
    {
        return;
    }

    // The new line is shown with the cursor in its quantity
    const QString id = addLibraryItem(listWidget->currentItem()->data(Qt::UserRole).toString());
    if (!id.isEmpty())
    {
        selectRow(-1, id);
    }
}

void PDFEstimateWorksheetDialog::onRemoveLine()
{
    bool removed = false;
    for (int rowIndex : getSelectedRows())
    {
        const pdf::PDFWorksheetRow* row = getRow(rowIndex);
        if (row && row->isExtraLine())
        {
            m_worksheet.removeExtraLine(row->extraLineId);
            removed = true;
        }
    }

    if (removed)
    {
        recalculate();
    }
    else
    {
        QMessageBox::information(this, tr("Remove Line"), tr("Only lines, which are not on the plan, can be removed. Uncheck a line of the takeoff to leave it out of the bid."));
    }
}

void PDFEstimateWorksheetDialog::onResetRows()
{
    QStringList keys;
    const std::vector<int> selectedRows = getSelectedRows();
    for (int rowIndex : selectedRows)
    {
        const pdf::PDFWorksheetRow* row = getRow(rowIndex);
        if (row && !row->isExtraLine())
        {
            keys << row->key;
        }
    }

    if (keys.isEmpty())
    {
        if (!selectedRows.empty() || m_result.staleOverrides.isEmpty())
        {
            QMessageBox::information(this, tr("Reset Changes"), tr("Select the lines of the takeoff, whose changes should be removed."));
            return;
        }

        // Nothing selected - changes of lines no longer in the takeoff are removed. The line can
        // be only temporarily missing (renamed item, removed markup), so the user has to know it.
        if (QMessageBox::question(this, tr("Reset Changes"),
                                  tr("No line is selected. Remove the %n change(s) of lines, which are no longer in the takeoff?", nullptr, int(m_result.staleOverrides.size()))) != QMessageBox::Yes)
        {
            return;
        }
        keys = m_result.staleOverrides;
    }

    m_worksheet.removeOverrides(keys);
    recalculate();
}

void PDFEstimateWorksheetDialog::onContextMenu(const QPoint& point)
{
    const std::vector<int> rows = getSelectedRows();
    QMenu menu(this);
    menu.addAction(tr("Add Line"), this, &PDFEstimateWorksheetDialog::onAddLine);
    if (!rows.empty())
    {
        menu.addAction(tr("Reset Changes"), this, &PDFEstimateWorksheetDialog::onResetRows);
        menu.addAction(tr("Remove Line"), this, &PDFEstimateWorksheetDialog::onRemoveLine);
        menu.addSeparator();
        menu.addAction(tr("Set Phase..."), this, [this, rows]()
        {
            bool ok = false;
            const QString phase = QInputDialog::getText(this, tr("Set Phase"), tr("Phase of the selected lines:"), QLineEdit::Normal, QString(), &ok);
            if (ok)
            {
                m_worksheet.setLineState(m_estimate, rows, std::nullopt, phase.trimmed(), std::nullopt);
                recalculate();
            }
        });

        // Not-to-exceed quantity of the takeoff label of the first selected row
        const pdf::PDFWorksheetRow& firstRow = m_result.rows[rows.front()];
        auto scopeLine = std::find_if(m_result.scopeLines.cbegin(), m_result.scopeLines.cend(), [&firstRow](const pdf::PDFWorksheetScopeLine& line) { return line.label == firstRow.takeoffLabel; });
        if (scopeLine != m_result.scopeLines.cend())
        {
            const pdf::PDFWorksheetScopeLine line = *scopeLine;
            menu.addAction(tr("Not to Exceed for %1...").arg(pdf::PDFWidgetUtils::getMenuText(line.label)), this, [this, line]()
            {
                bool ok = false;
                const double quantity = QInputDialog::getDouble(this, tr("Not to Exceed"),
                                                                tr("The quote of %1 includes up to (%2 %3 on the plan, 0 = no limit):").arg(line.label, pdf::PDFMarkupsList::formatValue(line.quantity), line.unit),
                                                                line.hasNotToExceed() ? line.notToExceed : std::ceil(line.quantity), 0.0, 1e9, 1, &ok);
                if (ok)
                {
                    setNotToExceed(line.label, quantity);
                }
            });
        }

        QMenu* alternateMenu = menu.addMenu(tr("Move to"));
        auto addAlternateAction = [this, alternateMenu, rows](const QString& name, const QString& id)
        {
            alternateMenu->addAction(pdf::PDFWidgetUtils::getMenuText(name), this, [this, rows, id]()
            {
                m_worksheet.setLineState(m_estimate, rows, std::nullopt, std::nullopt, id);
                recalculate();
            });
        };
        addAlternateAction(tr("Base Bid"), QString());
        for (const pdf::PDFWorksheetAlternate& alternate : m_worksheet.alternates)
        {
            addAlternateAction(alternate.name, alternate.id);
        }
        alternateMenu->addSeparator();
        alternateMenu->addAction(tr("New Alternate..."), this, [this, rows]()
        {
            bool ok = false;
            const QString name = QInputDialog::getText(this, tr("New Alternate"), tr("Name of the alternate:"), QLineEdit::Normal, getNewAlternateName(tr("Alternate %1")), &ok);
            if (!ok || name.trimmed().isEmpty())
            {
                return;
            }
            const QString id = addAlternate(name.trimmed(), false);
            m_worksheet.setLineState(m_estimate, rows, std::nullopt, std::nullopt, id);
            recalculate();
        });
    }
    menu.exec(m_view->viewport()->mapToGlobal(point));
}

QString PDFEstimateWorksheetDialog::getDefaultExportFileName(const QString& suffix) const
{
    const QString directory = m_exportDirectory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) : m_exportDirectory;
    QString baseName = getWorksheet().job.projectName.trimmed();
    baseName.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|\\x{0}-\\x{1F}]")), QStringLiteral("_"));
    return QDir(directory).filePath((baseName.isEmpty() ? tr("Estimate") : baseName) + suffix);
}

void PDFEstimateWorksheetDialog::onExportXlsx()
{
    const QString fileName = pdf::PDFWidgetUtils::getSaveFileName(this, tr("Export Worksheet to Excel"), getDefaultExportFileName(tr(" Bid") + QStringLiteral(".xlsx")), tr("Excel Workbook (*.xlsx)"), { QStringLiteral("xlsx") });
    if (fileName.isEmpty())
    {
        return;
    }

    QString errorMessage;
    if (!exportXlsx(fileName, &errorMessage))
    {
        QMessageBox::critical(this, tr("Export Worksheet to Excel"), errorMessage);
        return;
    }

    pdf::PDFWidgetUtils::showWrittenFile(this, tr("Export Worksheet to Excel"), fileName);
}

void PDFEstimateWorksheetDialog::onExportProposal()
{
    bool draft = false;
    if (!m_result.isFinalQuoteAllowed())
    {
        if (QMessageBox::question(this, tr("Proposal Letter"), tr("%1\n\nWrite a draft marked as not for sending?").arg(m_result.getFinalQuoteError())) != QMessageBox::Yes)
        {
            return;
        }
        draft = true;
    }
    else
    {
        // Check of the quote before it is sent
        const pdf::PDFQuoteCheckIssues issues = checkQuote();
        if (!issues.empty() &&
            QMessageBox::question(this, tr("Proposal Letter"), tr("%1\n\nWrite the proposal anyway?").arg(pdf::PDFQuoteCheck::getText(issues))) != QMessageBox::Yes)
        {
            return;
        }
    }

    const QString fileName = pdf::PDFWidgetUtils::getSaveFileName(this, tr("Proposal Letter"), getDefaultExportFileName(tr(" Proposal") + QStringLiteral(".pdf")), tr("Portable Document Format (*.pdf)"), { QStringLiteral("pdf") });
    if (fileName.isEmpty())
    {
        return;
    }

    QString errorMessage;
    if (!exportProposal(fileName, &errorMessage, draft))
    {
        QMessageBox::critical(this, tr("Proposal Letter"), errorMessage);
        return;
    }

    if (!draft)
    {
        recordSentQuote(QDate::currentDate());
    }

    pdf::PDFWidgetUtils::showWrittenFile(this, draft ? tr("Draft of the Proposal Letter") : tr("Proposal Letter"), fileName);
}

}   // namespace pdfviewer
