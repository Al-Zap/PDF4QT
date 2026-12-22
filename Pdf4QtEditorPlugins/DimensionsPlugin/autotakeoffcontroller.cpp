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

#include "autotakeoffcontroller.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdflongoperation.h"
#include "pdfmarkupslist.h"
#include "pdfwidgetutils.h"

#include <QAction>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMainWindow>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QTreeWidget>
#include <QUuid>
#include <QVBoxLayout>

#include <set>

namespace pdfplugin
{

class AutoTakeoffControllerHelper
{
public:
    AutoTakeoffControllerHelper() = delete;

    /// Data roles of the rows of the list
    enum Role
    {
        ProposalRole = Qt::UserRole,    ///< Index of the proposal (top level rows)
        PieceRole,                      ///< Index of the piece (child rows)
        ItemIdRole,                     ///< Id of the takeoff item, empty = new item (top level rows)
        NewItemNameRole                 ///< Name of the new item (top level rows)
    };

    static QSettings createSettings()
    {
        return QSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    }

    static pdf::PDFTakeoffItemKind getItemKind(const pdf::PDFAutoTakeoffProposal& proposal)
    {
        return proposal.kind == pdf::PDFAutoTakeoffKind::Area ? pdf::PDFTakeoffItemKind::Area : pdf::PDFTakeoffItemKind::Length;
    }

    static QIcon createColorIcon(const QColor& color, bool isArea)
    {
        QPixmap pixmap(16, 16);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        if (isArea)
        {
            painter.setPen(QPen(Qt::darkGray, 1.0));
            painter.setBrush(color);
            painter.drawRect(QRectF(2.5, 2.5, 11, 11));
        }
        else
        {
            painter.setPen(QPen(color, 3.0, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(QPointF(2, 13), QPointF(14, 3));
        }
        return QIcon(pixmap);
    }

    /// Color of a new takeoff item: the color of the drawing, unless it is gray,
    /// which would not be seen on the drawing
    static QColor getItemColor(const pdf::PDFAutoTakeoffProposal& proposal, size_t index)
    {
        const QColor hsl = proposal.color.toHsl();
        if (proposal.color.isValid() && hsl.hslSaturationF() >= 0.35 && hsl.lightnessF() > 0.2 && hsl.lightnessF() < 0.8)
        {
            return proposal.color;
        }

        static const QColor colors[] = { QColor(0, 114, 189), QColor(217, 83, 25), QColor(119, 172, 48), QColor(126, 47, 142),
                                         QColor(0, 160, 160), QColor(237, 177, 32), QColor(162, 20, 47) };
        return colors[index % std::size(colors)];
    }

    static QRectF getBoundingRect(const std::vector<pdf::PDFAutoTakeoffPiece>& pieces)
    {
        QRectF rect;
        for (const pdf::PDFAutoTakeoffPiece& piece : pieces)
        {
            rect = rect.isNull() ? piece.getBoundingRect() : rect.united(piece.getBoundingRect());
        }
        return rect;
    }

    static AutoTakeoffController::Highlight createHighlight(const pdf::PDFAutoTakeoffProposal& proposal, const pdf::PDFAutoTakeoffPiece& piece, bool isSelected)
    {
        AutoTakeoffController::Highlight highlight;
        highlight.isSelected = isSelected;
        if (proposal.kind == pdf::PDFAutoTakeoffKind::Area)
        {
            QPainterPath path;
            path.setFillRule(Qt::OddEvenFill);
            path.addPolygon(QPolygonF(piece.points.cbegin(), piece.points.cend()));
            path.closeSubpath();
            for (const std::vector<QPointF>& hole : piece.holes)
            {
                path.addPolygon(QPolygonF(hole.cbegin(), hole.cend()));
                path.closeSubpath();
            }
            highlight.areas.push_back(path);
        }
        else
        {
            QPolygonF polyline(piece.points.cbegin(), piece.points.cend());
            if (piece.isClosed && !piece.points.empty())
            {
                polyline << piece.points.front();
            }
            highlight.runs.push_back(polyline);
        }
        return highlight;
    }
};

AutoTakeoffDialog::AutoTakeoffDialog(AutoTakeoffController* controller, QWidget* parent) :
    BaseClass(parent, Qt::Dialog | Qt::WindowCloseButtonHint | Qt::WindowTitleHint | Qt::WindowMaximizeButtonHint),
    m_controller(controller),
    m_scopeComboBox(new QComboBox(this)),
    m_runsCheckBox(new QCheckBox(tr("Runs"), this)),
    m_areasCheckBox(new QCheckBox(tr("Areas"), this)),
    m_minimalLengthSpinBox(new QDoubleSpinBox(this)),
    m_minimalAreaSpinBox(new QDoubleSpinBox(this)),
    m_findButton(new QPushButton(tr("&Find"), this)),
    m_scaleLabel(new QLabel(this)),
    m_noteLabel(new QLabel(this)),
    m_treeWidget(new QTreeWidget(this)),
    m_itemComboBox(new QComboBox(this)),
    m_newItemNameEdit(new QLineEdit(this)),
    m_summaryLabel(new QLabel(this)),
    m_createButton(new QPushButton(tr("&Create Markups"), this))
{
    setWindowTitle(tr("Auto Takeoff"));
    setObjectName("AutoTakeoffDialog");

    m_scopeComboBox->setObjectName("scopeComboBox");
    m_runsCheckBox->setObjectName("runsCheckBox");
    m_areasCheckBox->setObjectName("areasCheckBox");
    m_minimalLengthSpinBox->setObjectName("minimalLengthSpinBox");
    m_minimalAreaSpinBox->setObjectName("minimalAreaSpinBox");
    m_findButton->setObjectName("findButton");
    m_scaleLabel->setObjectName("scaleLabel");
    m_noteLabel->setObjectName("noteLabel");
    m_treeWidget->setObjectName("proposalsTreeWidget");
    m_itemComboBox->setObjectName("itemComboBox");
    m_newItemNameEdit->setObjectName("newItemNameEdit");
    m_summaryLabel->setObjectName("summaryLabel");
    m_createButton->setObjectName("createButton");

    QVBoxLayout* layout = new QVBoxLayout(this);

    QLabel* introLabel = new QLabel(tr("Finds runs (conduit, trench, curb, utility lines) and areas (paving, concrete, hatches) of the drawing "
                                       "by their layers, colors, line widths, dashes and hatches. Check what to keep, pick a takeoff item "
                                       "for each line of the list and create the measured markups."), this);
    introLabel->setWordWrap(true);
    layout->addWidget(introLabel);

    QGroupBox* searchGroupBox = new QGroupBox(tr("Search"), this);
    QFormLayout* searchLayout = new QFormLayout(searchGroupBox);
    m_scopeComboBox->addItem(tr("This sheet"));
    m_scopeComboBox->addItem(tr("All sheets"));
    QHBoxLayout* scopeLayout = new QHBoxLayout();
    scopeLayout->addWidget(m_scopeComboBox, 1);
    scopeLayout->addWidget(m_runsCheckBox);
    scopeLayout->addWidget(m_areasCheckBox);
    scopeLayout->addWidget(m_findButton);
    searchLayout->addRow(tr("Find on:"), scopeLayout);

    m_minimalLengthSpinBox->setRange(0.0, 100000.0);
    m_minimalLengthSpinBox->setDecimals(1);
    m_minimalAreaSpinBox->setRange(0.0, 10000000.0);
    m_minimalAreaSpinBox->setDecimals(1);
    QHBoxLayout* limitsLayout = new QHBoxLayout();
    limitsLayout->addWidget(new QLabel(tr("Shortest run:"), this));
    limitsLayout->addWidget(m_minimalLengthSpinBox, 1);
    limitsLayout->addWidget(new QLabel(tr("Smallest area:"), this));
    limitsLayout->addWidget(m_minimalAreaSpinBox, 1);
    searchLayout->addRow(limitsLayout);
    layout->addWidget(searchGroupBox);

    m_scaleLabel->setWordWrap(true);
    m_scaleLabel->setVisible(false);
    layout->addWidget(m_scaleLabel);
    m_noteLabel->setWordWrap(true);
    m_noteLabel->setVisible(false);
    layout->addWidget(m_noteLabel);

    m_treeWidget->setColumnCount(ColumnCount);
    m_treeWidget->setHeaderLabels({ tr("Proposal"), tr("Sheet"), tr("Count"), tr("Quantity"), tr("Takeoff Item") });
    m_treeWidget->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_treeWidget->setUniformRowHeights(true);
    m_treeWidget->header()->setSectionResizeMode(ProposalColumn, QHeaderView::Stretch);
    m_treeWidget->header()->setStretchLastSection(false);
    m_treeWidget->setMinimumHeight(pdf::PDFWidgetUtils::scaleDPI_y(this, 240));
    layout->addWidget(m_treeWidget, 1);

    QHBoxLayout* itemLayout = new QHBoxLayout();
    itemLayout->addWidget(new QLabel(tr("Takeoff item:"), this));
    itemLayout->addWidget(m_itemComboBox, 2);
    m_newItemNameEdit->setPlaceholderText(tr("Name of the new item"));
    itemLayout->addWidget(m_newItemNameEdit, 1);
    layout->addLayout(itemLayout);

    m_summaryLabel->setWordWrap(true);
    layout->addWidget(m_summaryLabel);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttonBox->addButton(m_createButton, QDialogButtonBox::ActionRole);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &AutoTakeoffDialog::close);
    layout->addWidget(buttonBox);

    connect(m_findButton, &QPushButton::clicked, this, &AutoTakeoffDialog::find);
    connect(m_createButton, &QPushButton::clicked, this, &AutoTakeoffDialog::createMarkups);
    connect(m_treeWidget, &QTreeWidget::itemSelectionChanged, this, [this]()
    {
        updateItemEditor();
        updateHighlight();
    });
    connect(m_treeWidget, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem*, int column)
    {
        if (!m_isUpdating && column == ProposalColumn)
        {
            updateSummary();
            updateHighlight();
        }
    });
    connect(m_itemComboBox, &QComboBox::currentIndexChanged, this, &AutoTakeoffDialog::onItemComboBoxChanged);
    connect(m_newItemNameEdit, &QLineEdit::textEdited, this, &AutoTakeoffDialog::onNewItemNameEdited);

    const AutoTakeoffController::ScaleInfo scale = m_controller->getScale(m_controller->getCurrentPageIndex(), QPointF());
    m_minimalLengthSpinBox->setSuffix(QStringLiteral(" ") + scale.lengthSymbol);
    m_minimalAreaSpinBox->setSuffix(QStringLiteral(" ") + scale.areaSymbol);
    m_minimalLengthSpinBox->setToolTip(tr("Shorter runs are left out (symbols, text drawn by lines)"));
    m_minimalAreaSpinBox->setToolTip(tr("Smaller areas are left out (symbols, arrow heads)"));

    loadSettings();
    updateItemEditor();
    updateSummary();

    resize(pdf::PDFWidgetUtils::scaleDPI_x(this, 760), pdf::PDFWidgetUtils::scaleDPI_y(this, 560));
}

AutoTakeoffDialog::~AutoTakeoffDialog()
{
    saveSettings();
}

void AutoTakeoffDialog::closeEvent(QCloseEvent* event)
{
    m_controller->setHighlight({ });
    BaseClass::closeEvent(event);
}

void AutoTakeoffDialog::loadSettings()
{
    QSettings settings = AutoTakeoffControllerHelper::createSettings();
    settings.beginGroup("AutoTakeoff");
    m_scopeComboBox->setCurrentIndex(qBound(0, settings.value("scope", 0).toInt(), 1));
    m_runsCheckBox->setChecked(settings.value("runs", true).toBool());
    m_areasCheckBox->setChecked(settings.value("areas", true).toBool());
    m_minimalLengthSpinBox->setValue(settings.value("minimalLength", 5.0).toDouble());
    m_minimalAreaSpinBox->setValue(settings.value("minimalArea", 50.0).toDouble());
    settings.endGroup();
}

void AutoTakeoffDialog::saveSettings() const
{
    QSettings settings = AutoTakeoffControllerHelper::createSettings();
    settings.beginGroup("AutoTakeoff");
    settings.setValue("scope", m_scopeComboBox->currentIndex());
    settings.setValue("runs", m_runsCheckBox->isChecked());
    settings.setValue("areas", m_areasCheckBox->isChecked());
    settings.setValue("minimalLength", m_minimalLengthSpinBox->value());
    settings.setValue("minimalArea", m_minimalAreaSpinBox->value());
    settings.endGroup();
}

void AutoTakeoffDialog::find()
{
    const pdf::PDFDocument* document = m_controller->getDocument();
    if (!document)
    {
        return;
    }

    saveSettings();

    std::vector<pdf::PDFInteger> pages;
    if (m_scopeComboBox->currentIndex() == 0)
    {
        const pdf::PDFInteger pageIndex = m_controller->getCurrentPageIndex();
        if (pageIndex >= 0)
        {
            pages.push_back(pageIndex);
        }
    }
    else
    {
        for (size_t i = 0; i < document->getCatalog()->getPageCount(); ++i)
        {
            pages.push_back(pdf::PDFInteger(i));
        }
    }

    bool isCancelled = false;
    pdf::PDFAutoTakeoffProposals proposals = m_controller->findProposals(pages, m_minimalLengthSpinBox->value(), m_minimalAreaSpinBox->value(),
                                                                         m_runsCheckBox->isChecked(), m_areasCheckBox->isChecked(), &isCancelled);
    if (!isCancelled)
    {
        setProposals(std::move(proposals));
    }
}

QString AutoTakeoffDialog::getQuantityText(const pdf::PDFAutoTakeoffProposal& proposal, pdf::PDFReal value, const QPointF& point) const
{
    const AutoTakeoffController::ScaleInfo scale = m_controller->getScale(proposal.pageIndex, point);
    const QString symbol = proposal.kind == pdf::PDFAutoTakeoffKind::Area ? scale.areaSymbol : scale.lengthSymbol;
    return QStringLiteral("%1 %2").arg(QLocale().toString(getRealValue(proposal, value, point), 'f', 1), symbol);
}

pdf::PDFReal AutoTakeoffDialog::getRealValue(const pdf::PDFAutoTakeoffProposal& proposal, pdf::PDFReal value, const QPointF& point) const
{
    const AutoTakeoffController::ScaleInfo scale = m_controller->getScale(proposal.pageIndex, point);
    return value * (proposal.kind == pdf::PDFAutoTakeoffKind::Area ? scale.areaPerPageUnit : scale.realPerPageUnit);
}

void AutoTakeoffDialog::setProposals(pdf::PDFAutoTakeoffProposals proposals)
{
    using Helper = AutoTakeoffControllerHelper;

    m_proposals = std::move(proposals);

    const QSignalBlocker blocker(m_treeWidget);
    m_isUpdating = true;
    m_treeWidget->clear();

    const QStringList sheetNames = m_controller->getSheetNames();
    const pdf::PDFTakeoffItemLibrary& library = m_controller->getLibrary();
    std::set<pdf::PDFInteger> uncalibratedPages;
    int secondLineCount = 0;
    int measuredCount = 0;

    for (int i = 0; i < int(m_proposals.size()); ++i)
    {
        const pdf::PDFAutoTakeoffProposal& proposal = m_proposals[i];
        const bool isArea = proposal.kind == pdf::PDFAutoTakeoffKind::Area;
        const pdf::PDFTakeoffItemKind itemKind = Helper::getItemKind(proposal);

        // Item used last time for proposals drawn the same way, an item of the
        // suggested name, or a new item of the suggested name
        QString itemId = AutoTakeoffController::getRememberedItem(proposal.getKey());
        const pdf::PDFTakeoffItem* item = library.findItem(itemId);
        const bool isRemembered = item && item->kind == itemKind;
        if (!isRemembered)
        {
            item = library.findItemByName(proposal.getSuggestedName());
            itemId = (item && item->kind == itemKind) ? item->id : QString();
        }

        QTreeWidgetItem* proposalItem = new QTreeWidgetItem(m_treeWidget);
        proposalItem->setText(ProposalColumn, (isArea ? tr("Area: %1") : tr("Run: %1")).arg(proposal.getDescription()));
        QString toolTip = proposal.isSuggested ? tr("%1\nThe layer suggests a takeoff.").arg(proposal.getDescription()) : proposal.getDescription();
        if (const int count = proposal.getSecondLineCount(); count > 0)
        {
            toolTip += QStringLiteral("\n") + tr("%n run(s) are the second line of a double line, they are not checked.", "", count);
            secondLineCount += count;
        }
        if (const int count = proposal.getMeasuredCount(); count > 0)
        {
            toolTip += QStringLiteral("\n") + tr("%n piece(s) are measured by a markup already, they are not checked.", "", count);
            measuredCount += count;
        }
        proposalItem->setToolTip(ProposalColumn, toolTip);
        proposalItem->setIcon(ProposalColumn, Helper::createColorIcon(proposal.color, isArea));
        proposalItem->setText(SheetColumn, proposal.pageIndex < sheetNames.size() ? sheetNames[proposal.pageIndex] : QString::number(proposal.pageIndex + 1));
        proposalItem->setText(CountColumn, QLocale().toString(qlonglong(proposal.pieces.size())));
        proposalItem->setTextAlignment(CountColumn, Qt::AlignRight | Qt::AlignVCenter);
        proposalItem->setTextAlignment(QuantityColumn, Qt::AlignRight | Qt::AlignVCenter);
        proposalItem->setData(ProposalColumn, Helper::ProposalRole, i);
        proposalItem->setData(ProposalColumn, Helper::ItemIdRole, itemId);
        proposalItem->setData(ProposalColumn, Helper::NewItemNameRole, proposal.getSuggestedName());
        proposalItem->setFlags(proposalItem->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsAutoTristate);

        pdf::PDFReal total = 0.0;
        for (int j = 0; j < int(proposal.pieces.size()); ++j)
        {
            const pdf::PDFAutoTakeoffPiece& piece = proposal.pieces[j];
            const QPointF point = piece.points.empty() ? QPointF() : piece.points.front();
            total += getRealValue(proposal, piece.value, point);

            QTreeWidgetItem* pieceItem = new QTreeWidgetItem(proposalItem);
            QString text = (isArea ? tr("Area %1") : tr("Run %1")).arg(j + 1);
            if (!piece.holes.empty())
            {
                text = tr("%1 (%2 cutouts)").arg(text).arg(piece.holes.size());
            }
            if (piece.isClosed && !isArea)
            {
                text = tr("%1 (closed)").arg(text);
            }
            if (piece.isMeasured)
            {
                text = tr("%1 (already measured)").arg(text);
            }
            else if (piece.isSecondLine)
            {
                text = tr("%1 (second line of a double line)").arg(text);
            }
            pieceItem->setText(ProposalColumn, text);
            pieceItem->setText(QuantityColumn, getQuantityText(proposal, piece.value, point));
            pieceItem->setTextAlignment(QuantityColumn, Qt::AlignRight | Qt::AlignVCenter);
            pieceItem->setData(ProposalColumn, Helper::PieceRole, j);
            pieceItem->setFlags(pieceItem->flags() | Qt::ItemIsUserCheckable);
            pieceItem->setCheckState(ProposalColumn, Qt::Unchecked);
        }

        const AutoTakeoffController::ScaleInfo scale = m_controller->getScale(proposal.pageIndex, QPointF());
        if (!scale.isCalibrated)
        {
            uncalibratedPages.insert(proposal.pageIndex);
        }

        proposalItem->setText(QuantityColumn, QStringLiteral("%1 %2").arg(QLocale().toString(total, 'f', 1), isArea ? scale.areaSymbol : scale.lengthSymbol));

        // Proposals of a layer, which suggests a takeoff, and proposals drawn as
        // the proposals the user accepted before, are checked - without the pieces,
        // which would be taken twice (measured by a markup already, for example
        // by the markups created before Find was pressed again, and the second
        // line of a double line)
        const bool isChecked = proposal.isSuggested || isRemembered;
        proposalItem->setCheckState(ProposalColumn, isChecked ? Qt::Checked : Qt::Unchecked);
        for (int j = 0; j < proposalItem->childCount(); ++j)
        {
            const pdf::PDFAutoTakeoffPiece& piece = proposal.pieces[j];
            proposalItem->child(j)->setCheckState(ProposalColumn, (isChecked && !piece.isMeasured && !piece.isSecondLine) ? Qt::Checked : Qt::Unchecked);
        }

        updateItemText(proposalItem);
    }

    // The sheet is shown only for the proposals of more sheets
    std::set<pdf::PDFInteger> pages;
    for (const pdf::PDFAutoTakeoffProposal& proposal : m_proposals)
    {
        pages.insert(proposal.pageIndex);
    }
    m_treeWidget->setColumnHidden(SheetColumn, pages.size() < 2);

    for (int column = SheetColumn; column < ColumnCount; ++column)
    {
        m_treeWidget->resizeColumnToContents(column);
    }
    m_treeWidget->setColumnWidth(SheetColumn, qMin(m_treeWidget->columnWidth(SheetColumn), pdf::PDFWidgetUtils::scaleDPI_x(this, 140)));

    if (!uncalibratedPages.empty())
    {
        QStringList pages;
        for (pdf::PDFInteger pageIndex : uncalibratedPages)
        {
            pages << (pageIndex < sheetNames.size() && !sheetNames[pageIndex].isEmpty() ? sheetNames[pageIndex] : QString::number(pageIndex + 1));
        }
        m_scaleLabel->setText(tr("<b>No scale is set for %1.</b> The quantities use the default scale - set the scale first (Measure > Scale), "
                                 "then find again.").arg(pages.join(QStringLiteral(", ")).toHtmlEscaped()));
    }
    m_scaleLabel->setVisible(!uncalibratedPages.empty());

    QStringList notes;
    if (measuredCount > 0)
    {
        notes << tr("%n piece(s) are measured by a markup already.", "", measuredCount);
    }
    if (secondLineCount > 0)
    {
        notes << tr("%n run(s) are the second line of a double line (two faces of a curb or of a trench).", "", secondLineCount);
    }
    if (!notes.isEmpty())
    {
        notes << tr("They are listed, but not checked, so nothing is taken twice.");
    }
    m_noteLabel->setText(notes.join(QLatin1Char(' ')));
    m_noteLabel->setVisible(!notes.isEmpty());

    m_isUpdating = false;
    updateItemEditor();
    updateSummary();
    updateHighlight();

    if (m_proposals.empty())
    {
        m_summaryLabel->setText(tr("Nothing was found. The drawing may be a scanned image, or its lines may be too short - lower the shortest run."));
    }
}

void AutoTakeoffDialog::updateItemText(QTreeWidgetItem* item)
{
    const QString itemId = item->data(ProposalColumn, AutoTakeoffControllerHelper::ItemIdRole).toString();
    if (const pdf::PDFTakeoffItem* takeoffItem = m_controller->getLibrary().findItem(itemId))
    {
        item->setText(ItemColumn, takeoffItem->getPath());
    }
    else
    {
        item->setText(ItemColumn, tr("New: %1").arg(item->data(ProposalColumn, AutoTakeoffControllerHelper::NewItemNameRole).toString()));
    }
}

std::vector<QTreeWidgetItem*> AutoTakeoffDialog::getSelectedProposalItems() const
{
    std::vector<QTreeWidgetItem*> result;
    for (QTreeWidgetItem* item : m_treeWidget->selectedItems())
    {
        QTreeWidgetItem* proposalItem = item->parent() ? item->parent() : item;
        if (std::find(result.cbegin(), result.cend(), proposalItem) == result.cend())
        {
            result.push_back(proposalItem);
        }
    }
    return result;
}

void AutoTakeoffDialog::updateItemEditor()
{
    using Helper = AutoTakeoffControllerHelper;

    const std::vector<QTreeWidgetItem*> items = getSelectedProposalItems();
    const QSignalBlocker blocker(m_itemComboBox);
    m_itemComboBox->clear();

    // Items of the kind of the first selected proposal (runs are lengths, areas are areas)
    bool isEnabled = !items.empty();
    pdf::PDFTakeoffItemKind kind = pdf::PDFTakeoffItemKind::LastKind;
    for (QTreeWidgetItem* item : items)
    {
        const pdf::PDFTakeoffItemKind itemKind = Helper::getItemKind(m_proposals[item->data(ProposalColumn, Helper::ProposalRole).toInt()]);
        if (kind == pdf::PDFTakeoffItemKind::LastKind)
        {
            kind = itemKind;
        }
        isEnabled = isEnabled && kind == itemKind;
    }

    m_itemComboBox->setEnabled(isEnabled);
    m_newItemNameEdit->setEnabled(isEnabled);
    if (!isEnabled)
    {
        m_newItemNameEdit->clear();
        m_itemComboBox->setToolTip(items.empty() ? tr("Select a line of the list") : tr("Select runs or areas only"));
        return;
    }

    m_itemComboBox->setToolTip(QString());
    m_itemComboBox->addItem(tr("(New item)"), QString());
    const pdf::PDFTakeoffItemLibrary& library = m_controller->getLibrary();
    QStringList folders = library.getAllFolders();
    folders << QString();
    for (const QString& folder : folders)
    {
        for (const pdf::PDFTakeoffItem* item : library.getItemsOfFolder(folder))
        {
            if (item->kind == kind)
            {
                m_itemComboBox->addItem(item->getPath(), item->id);
            }
        }
    }

    const QString itemId = items.front()->data(ProposalColumn, Helper::ItemIdRole).toString();
    const int index = m_itemComboBox->findData(itemId);
    m_itemComboBox->setCurrentIndex(qMax(index, 0));
    m_newItemNameEdit->setText(items.front()->data(ProposalColumn, Helper::NewItemNameRole).toString());
    m_newItemNameEdit->setVisible(m_itemComboBox->currentIndex() == 0);
}

void AutoTakeoffDialog::onItemComboBoxChanged()
{
    const QString itemId = m_itemComboBox->currentData().toString();
    for (QTreeWidgetItem* item : getSelectedProposalItems())
    {
        item->setData(ProposalColumn, AutoTakeoffControllerHelper::ItemIdRole, itemId);
        if (itemId.isEmpty())
        {
            item->setData(ProposalColumn, AutoTakeoffControllerHelper::NewItemNameRole, m_newItemNameEdit->text());
        }
        updateItemText(item);
    }
    m_newItemNameEdit->setVisible(m_itemComboBox->currentIndex() == 0);
}

void AutoTakeoffDialog::onNewItemNameEdited(const QString& text)
{
    for (QTreeWidgetItem* item : getSelectedProposalItems())
    {
        if (item->data(ProposalColumn, AutoTakeoffControllerHelper::ItemIdRole).toString().isEmpty())
        {
            item->setData(ProposalColumn, AutoTakeoffControllerHelper::NewItemNameRole, text);
            updateItemText(item);
        }
    }
}

void AutoTakeoffDialog::updateSummary()
{
    using Helper = AutoTakeoffControllerHelper;

    int runCount = 0;
    int areaCount = 0;
    std::map<QString, pdf::PDFReal> runTotals;
    std::map<QString, pdf::PDFReal> areaTotals;

    for (int i = 0; i < m_treeWidget->topLevelItemCount(); ++i)
    {
        QTreeWidgetItem* proposalItem = m_treeWidget->topLevelItem(i);
        const pdf::PDFAutoTakeoffProposal& proposal = m_proposals[proposalItem->data(ProposalColumn, Helper::ProposalRole).toInt()];
        for (int j = 0; j < proposalItem->childCount(); ++j)
        {
            QTreeWidgetItem* pieceItem = proposalItem->child(j);
            if (pieceItem->checkState(ProposalColumn) != Qt::Checked)
            {
                continue;
            }

            const pdf::PDFAutoTakeoffPiece& piece = proposal.pieces[pieceItem->data(ProposalColumn, Helper::PieceRole).toInt()];
            const QPointF point = piece.points.empty() ? QPointF() : piece.points.front();
            const AutoTakeoffController::ScaleInfo scale = m_controller->getScale(proposal.pageIndex, point);
            if (proposal.kind == pdf::PDFAutoTakeoffKind::Area)
            {
                ++areaCount;
                areaTotals[scale.areaSymbol] += piece.value * scale.areaPerPageUnit;
            }
            else
            {
                ++runCount;
                runTotals[scale.lengthSymbol] += piece.value * scale.realPerPageUnit;
            }
        }
    }

    auto formatTotals = [](const std::map<QString, pdf::PDFReal>& totals)
    {
        QStringList texts;
        for (const auto& [symbol, value] : totals)
        {
            texts << QStringLiteral("%1 %2").arg(QLocale().toString(value, 'f', 1), symbol);
        }
        return texts.join(QStringLiteral(" + "));
    };

    QStringList parts;
    if (runCount > 0)
    {
        parts << tr("%1 runs, %2").arg(runCount).arg(formatTotals(runTotals));
    }
    if (areaCount > 0)
    {
        parts << tr("%1 areas, %2").arg(areaCount).arg(formatTotals(areaTotals));
    }

    m_summaryLabel->setText(parts.isEmpty() ? tr("Nothing is checked.") : tr("Checked: %1").arg(parts.join(QStringLiteral("; "))));
    m_createButton->setEnabled(runCount + areaCount > 0);
}

void AutoTakeoffDialog::updateHighlight()
{
    using Helper = AutoTakeoffControllerHelper;

    std::map<pdf::PDFInteger, std::vector<AutoTakeoffController::Highlight>> highlight;
    QRectF selectedRect;
    pdf::PDFInteger selectedPage = -1;

    for (int i = 0; i < m_treeWidget->topLevelItemCount(); ++i)
    {
        QTreeWidgetItem* proposalItem = m_treeWidget->topLevelItem(i);
        const pdf::PDFAutoTakeoffProposal& proposal = m_proposals[proposalItem->data(ProposalColumn, Helper::ProposalRole).toInt()];
        for (int j = 0; j < proposalItem->childCount(); ++j)
        {
            QTreeWidgetItem* pieceItem = proposalItem->child(j);
            const bool isSelected = pieceItem->isSelected() || proposalItem->isSelected();
            if (!isSelected && pieceItem->checkState(ProposalColumn) != Qt::Checked)
            {
                continue;
            }

            const pdf::PDFAutoTakeoffPiece& piece = proposal.pieces[pieceItem->data(ProposalColumn, Helper::PieceRole).toInt()];
            highlight[proposal.pageIndex].push_back(Helper::createHighlight(proposal, piece, isSelected));

            if (isSelected && (selectedPage < 0 || selectedPage == proposal.pageIndex))
            {
                selectedPage = proposal.pageIndex;
                selectedRect = selectedRect.isNull() ? piece.getBoundingRect() : selectedRect.united(piece.getBoundingRect());
            }
        }
    }

    m_controller->setHighlight(std::move(highlight));

    if (selectedPage >= 0 && !m_isUpdating)
    {
        // Some space around the selected pieces, at least an inch
        const pdf::PDFReal margin = qMax(72.0, 0.15 * qMax(selectedRect.width(), selectedRect.height()));
        m_controller->showRectangle(selectedPage, selectedRect.adjusted(-margin, -margin, margin, margin));
    }
}

int AutoTakeoffDialog::createMarkups()
{
    using Helper = AutoTakeoffControllerHelper;

    pdf::PDFTakeoffItemLibrary& library = m_controller->getLibrary();
    std::vector<AutoTakeoffController::Markup> markups;
    std::vector<QTreeWidgetItem*> createdPieces;
    std::map<std::pair<QString, pdf::PDFTakeoffItemKind>, QString> newItems;
    bool isLibraryChanged = false;

    for (int i = 0; i < m_treeWidget->topLevelItemCount(); ++i)
    {
        QTreeWidgetItem* proposalItem = m_treeWidget->topLevelItem(i);
        const pdf::PDFAutoTakeoffProposal& proposal = m_proposals[proposalItem->data(ProposalColumn, Helper::ProposalRole).toInt()];
        const pdf::PDFTakeoffItemKind kind = Helper::getItemKind(proposal);

        std::vector<QTreeWidgetItem*> checkedPieces;
        for (int j = 0; j < proposalItem->childCount(); ++j)
        {
            if (proposalItem->child(j)->checkState(ProposalColumn) == Qt::Checked)
            {
                checkedPieces.push_back(proposalItem->child(j));
            }
        }

        if (checkedPieces.empty())
        {
            continue;
        }

        // Takeoff item: chosen one, or a new item (one item for all proposals of the same new name)
        QString itemId = proposalItem->data(ProposalColumn, Helper::ItemIdRole).toString();
        const pdf::PDFTakeoffItem* item = library.findItem(itemId);
        if (!item || item->kind != kind)
        {
            QString name = proposalItem->data(ProposalColumn, Helper::NewItemNameRole).toString().trimmed();
            if (name.isEmpty())
            {
                name = proposal.getSuggestedName();
            }

            auto it = newItems.find(std::make_pair(name.toLower(), kind));
            if (it != newItems.cend())
            {
                itemId = it->second;
            }
            else if (const pdf::PDFTakeoffItem* existingItem = library.findItemByName(name); existingItem && existingItem->kind == kind)
            {
                itemId = existingItem->id;
            }
            else
            {
                pdf::PDFTakeoffItem newItem;
                newItem.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                newItem.name = name;
                newItem.folder = tr("Auto Takeoff");
                newItem.kind = kind;
                newItem.color = Helper::getItemColor(proposal, library.items.size());
                newItem.description = tr("Created by Auto Takeoff from: %1").arg(proposal.getDescription());
                library.setItem(newItem);
                itemId = newItem.id;
                isLibraryChanged = true;
            }
            newItems[std::make_pair(name.toLower(), kind)] = itemId;
        }

        AutoTakeoffController::rememberItem(proposal.getKey(), itemId);

        for (QTreeWidgetItem* pieceItem : checkedPieces)
        {
            const pdf::PDFAutoTakeoffPiece& piece = proposal.pieces[pieceItem->data(ProposalColumn, Helper::PieceRole).toInt()];

            AutoTakeoffController::Markup markup;
            markup.pageIndex = proposal.pageIndex;
            markup.isArea = proposal.kind == pdf::PDFAutoTakeoffKind::Area;
            markup.itemId = itemId;
            markup.points = pdf::PDFAutoTakeoff::simplify(piece.points, AutoTakeoffController::SIMPLIFY_TOLERANCE);
            if (piece.isClosed && !markup.isArea && !markup.points.empty())
            {
                markup.points.push_back(markup.points.front());
            }
            for (const std::vector<QPointF>& hole : piece.holes)
            {
                markup.holes.push_back(pdf::PDFAutoTakeoff::simplify(hole, AutoTakeoffController::SIMPLIFY_TOLERANCE));
            }

            if (markup.points.size() >= (markup.isArea ? 3 : 2))
            {
                markups.push_back(std::move(markup));
                createdPieces.push_back(pieceItem);
            }
        }
    }

    if (markups.empty())
    {
        return 0;
    }

    if (isLibraryChanged && !m_controller->saveLibrary())
    {
        m_controller->showStatusMessage(tr("The new takeoff items cannot be saved into the library."));
    }

    const std::vector<pdf::PDFObjectReference> created = m_controller->createMarkups(markups, library);
    if (created.empty())
    {
        m_summaryLabel->setText(tr("The markups cannot be created (the document may not allow changes)."));
        return 0;
    }

    // Created pieces are removed from the list, so they are not created twice
    {
        m_isUpdating = true;
        const QSignalBlocker blocker(m_treeWidget);
        for (QTreeWidgetItem* pieceItem : createdPieces)
        {
            QTreeWidgetItem* proposalItem = pieceItem->parent();
            delete pieceItem;
            if (proposalItem->childCount() == 0)
            {
                delete proposalItem;
            }
            else
            {
                proposalItem->setText(CountColumn, QLocale().toString(proposalItem->childCount()));
            }
        }
        m_isUpdating = false;
    }

    updateItemEditor();
    updateSummary();
    updateHighlight();

    const QString message = tr("Created %1 markups. They are in the markups list and in the takeoff summary, Undo removes them.").arg(created.size());
    m_summaryLabel->setText(message);
    m_controller->showStatusMessage(message);
    return int(created.size());
}

AutoTakeoffController::AutoTakeoffController(pdf::PDFWidget* widget,
                                             ScaleFunction scaleFunction,
                                             CreateFunction createFunction,
                                             CurrentPageFunction currentPageFunction,
                                             QObject* parent) :
    BaseClass(parent),
    m_widget(widget),
    m_scaleFunction(std::move(scaleFunction)),
    m_createFunction(std::move(createFunction)),
    m_currentPageFunction(std::move(currentPageFunction)),
    m_action(new QAction(QIcon(":/pdfplugins/dimensiontool/auto-takeoff.svg"), tr("&Auto Takeoff..."), this))
{
    m_action->setObjectName("dimensiontool_AutoTakeoffAction");
    m_action->setToolTip(tr("First pass of the takeoff: finds runs (conduit, trench, curb, utility lines) and areas (paving, concrete, hatches) "
                            "of the drawing by their layers, colors, line widths, dashes and hatches. You review them before they become "
                            "measured markups of your takeoff items."));
    connect(m_action, &QAction::triggered, this, &AutoTakeoffController::showDialog);

    widget->getDrawWidgetProxy()->registerDrawInterface(this);
    updateAction();
}

AutoTakeoffController::~AutoTakeoffController()
{
    if (m_dialog)
    {
        delete m_dialog;
    }

    if (m_widget)
    {
        m_widget->getDrawWidgetProxy()->unregisterDrawInterface(this);
    }
}

void AutoTakeoffController::setDocument(const pdf::PDFModifiedDocument& document)
{
    const bool isOtherDocument = m_document != document.getDocument() && (document.hasReset() || !document.getDocument());
    m_document = document.getDocument();

    if (m_dialog && (!m_document || (isOtherDocument && !document.hasFlag(pdf::PDFModifiedDocument::Annotation))))
    {
        // Proposals of another document are not valid
        m_dialog->setProposals({ });
    }

    updateAction();
}

void AutoTakeoffController::updateAction()
{
    m_action->setEnabled(m_document != nullptr);
}

AutoTakeoffDialog* AutoTakeoffController::showDialog()
{
    if (!m_document)
    {
        return nullptr;
    }

    loadLibrary();

    if (!m_dialog)
    {
        m_dialog = new AutoTakeoffDialog(this, m_widget ? m_widget->window() : nullptr);
        m_dialog->setAttribute(Qt::WA_DeleteOnClose, false);
    }

    m_dialog->show();
    m_dialog->raise();
    m_dialog->activateWindow();
    return m_dialog;
}

pdf::PDFAutoTakeoffProposals AutoTakeoffController::findProposals(const std::vector<pdf::PDFInteger>& pages,
                                                                  pdf::PDFReal minimalLength,
                                                                  pdf::PDFReal minimalArea,
                                                                  bool findRuns,
                                                                  bool findAreas,
                                                                  bool* isCancelled)
{
    pdf::PDFAutoTakeoffProposals proposals;
    if (isCancelled)
    {
        *isCancelled = false;
    }

    if (!m_document || pages.empty())
    {
        return proposals;
    }

    // Limits converted to the page units by the scale of each sheet (read here,
    // in the thread of the window)
    std::vector<pdf::PDFAutoTakeoffSettings> settings;
    for (pdf::PDFInteger pageIndex : pages)
    {
        const pdf::PDFPage* page = m_document->getCatalog()->getPage(size_t(pageIndex));
        const ScaleInfo scale = getScale(pageIndex, page ? page->getMediaBox().center() : QPointF());

        pdf::PDFAutoTakeoffSettings pageSettings;
        pageSettings.findRuns = findRuns;
        pageSettings.findAreas = findAreas;
        if (scale.realPerPageUnit > 0.0)
        {
            pageSettings.minimalRunLength = qMax(1.0, minimalLength / scale.realPerPageUnit);
        }
        if (scale.areaPerPageUnit > 0.0)
        {
            pageSettings.minimalArea = qMax(4.0, minimalArea / scale.areaPerPageUnit);
        }
        settings.push_back(pageSettings);
    }

    const pdf::PDFDocument* document = m_document;
    pdf::PDFLongOperation operation(m_widget, tr("Auto Takeoff"), tr("Reading the lines and the hatches of the drawing..."));
    operation.setMaximum(qint64(pages.size()));
    const bool isFinished = operation.run([&]()
    {
        for (size_t i = 0; i < pages.size() && !operation.isOperationCancelled(); ++i)
        {
            pdf::PDFAutoTakeoffProposals pageProposals = pdf::PDFAutoTakeoff::findProposals(document, pages[i], settings[i], &operation);
            std::move(pageProposals.begin(), pageProposals.end(), std::back_inserter(proposals));
            operation.step();
        }
    });

    if (!isFinished)
    {
        if (isCancelled)
        {
            *isCancelled = true;
        }
        return { };
    }

    // Pieces measured already (by the markups created before Find was pressed again)
    pdf::PDFAutoTakeoff::markMeasuredPieces(proposals, m_document);

    return proposals;
}

std::vector<pdf::PDFObjectReference> AutoTakeoffController::createMarkups(const std::vector<Markup>& markups, const pdf::PDFTakeoffItemLibrary& library)
{
    return m_createFunction ? m_createFunction(markups, library) : std::vector<pdf::PDFObjectReference>();
}

AutoTakeoffController::ScaleInfo AutoTakeoffController::getScale(pdf::PDFInteger pageIndex, const QPointF& point) const
{
    return m_scaleFunction ? m_scaleFunction(pageIndex, point) : ScaleInfo();
}

pdf::PDFInteger AutoTakeoffController::getCurrentPageIndex() const
{
    return m_currentPageFunction ? m_currentPageFunction() : 0;
}

QStringList AutoTakeoffController::getSheetNames() const
{
    return m_document ? pdf::PDFMarkupsList::getSheetNames(m_document) : QStringList();
}

void AutoTakeoffController::loadLibrary()
{
    m_library = pdf::PDFTakeoffItemLibrary::load();
}

bool AutoTakeoffController::saveLibrary()
{
    // Items of the library changed by the Takeoff Items panel meanwhile are kept
    pdf::PDFTakeoffItemLibrary library = pdf::PDFTakeoffItemLibrary::load();
    library.merge(m_library.items);
    for (const QString& folder : m_library.folders)
    {
        if (!library.folders.contains(folder))
        {
            library.folders << folder;
        }
    }

    const bool isSaved = pdf::PDFTakeoffItemLibrary::save(library);
    m_library = std::move(library);
    return isSaved;
}

QString AutoTakeoffController::getRememberedItem(const QString& key)
{
    QSettings settings = AutoTakeoffControllerHelper::createSettings();
    settings.beginGroup("AutoTakeoff");
    const QVariantMap items = settings.value("items").toMap();
    settings.endGroup();
    return items.value(key).toString();
}

void AutoTakeoffController::rememberItem(const QString& key, const QString& itemId)
{
    QSettings settings = AutoTakeoffControllerHelper::createSettings();
    settings.beginGroup("AutoTakeoff");
    QVariantMap items = settings.value("items").toMap();
    items[key] = itemId;
    settings.setValue("items", items);
    settings.endGroup();
}

void AutoTakeoffController::setHighlight(std::map<pdf::PDFInteger, std::vector<Highlight>> highlight)
{
    m_highlight = std::move(highlight);
    if (m_widget)
    {
        Q_EMIT m_widget->getDrawWidgetProxy()->repaintNeeded();
    }
}

void AutoTakeoffController::showRectangle(pdf::PDFInteger pageIndex, const QRectF& rectangle)
{
    if (m_widget && m_document && pageIndex >= 0 && size_t(pageIndex) < m_document->getCatalog()->getPageCount())
    {
        m_widget->getDrawWidgetProxy()->zoomToPageRectangle(pageIndex, rectangle);
    }
}

void AutoTakeoffController::showStatusMessage(const QString& text)
{
    if (QMainWindow* mainWindow = m_widget ? qobject_cast<QMainWindow*>(m_widget->window()) : nullptr)
    {
        mainWindow->statusBar()->showMessage(text, 8000);
    }
}

void AutoTakeoffController::drawPage(QPainter* painter,
                                     pdf::PDFInteger pageIndex,
                                     const pdf::PDFPrecompiledPage* compiledPage,
                                     pdf::PDFTextLayoutGetter& layoutGetter,
                                     const QTransform& pagePointToDevicePointMatrix,
                                     const pdf::PDFColorConvertor& convertor,
                                     QList<pdf::PDFRenderError>& errors) const
{
    Q_UNUSED(compiledPage);
    Q_UNUSED(layoutGetter);
    Q_UNUSED(errors);

    auto it = m_highlight.find(pageIndex);
    if (it == m_highlight.cend())
    {
        return;
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setTransform(pagePointToDevicePointMatrix, true);

    // Checked pieces in green, the selected ones in orange and stronger
    const QColor checkedColor = convertor.convert(QColor(0, 160, 80), false, true);
    const QColor selectedColor = convertor.convert(QColor(240, 110, 0), false, true);
    const pdf::PDFReal lineWidth = qMax(2.0, pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 2.0));

    for (bool isSelectedPass : { false, true })
    {
        for (const Highlight& highlight : it->second)
        {
            if (highlight.isSelected != isSelectedPass)
            {
                continue;
            }

            QColor color = highlight.isSelected ? selectedColor : checkedColor;
            QPen pen(color);
            pen.setCosmetic(true);
            pen.setWidthF(highlight.isSelected ? lineWidth * 2.0 : lineWidth);
            pen.setCapStyle(Qt::RoundCap);
            pen.setJoinStyle(Qt::RoundJoin);
            painter->setPen(pen);

            color.setAlphaF(highlight.isSelected ? 0.45 : 0.3);
            painter->setBrush(color);
            for (const QPainterPath& area : highlight.areas)
            {
                painter->drawPath(area);
            }

            painter->setBrush(Qt::NoBrush);
            for (const QPolygonF& run : highlight.runs)
            {
                painter->drawPolyline(run);
            }
        }
    }

    painter->restore();
}

}   // namespace pdfplugin
