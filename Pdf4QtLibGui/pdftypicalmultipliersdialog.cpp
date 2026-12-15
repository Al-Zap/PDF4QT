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

#include "pdftypicalmultipliersdialog.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfmarkupslist.h"
#include "pdfspaces.h"
#include "pdftakeoffitems.h"
#include "pdfwidgetutils.h"

#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <tuple>

namespace pdfviewer
{

PDFTypicalMultipliersDialog::PDFTypicalMultipliersDialog(const pdf::PDFDocument* document, QWidget* parent) :
    BaseClass(parent)
{
    setWindowTitle(tr("Typical Multipliers"));
    setObjectName("PDFTypicalMultipliersDialog");

    QVBoxLayout* layout = new QVBoxLayout(this);

    QLabel* descriptionLabel = new QLabel(tr("A typical is drawn once and built several times (Building A x4). The quantities of the markups "
                                             "on a sheet, in a space or of a takeoff item are multiplied in the takeoff summary, the estimate "
                                             "and the exports. Multipliers of the sheet, the space and the item are multiplied together."), this);
    descriptionLabel->setWordWrap(true);
    layout->addWidget(descriptionLabel);

    m_treeWidget = new QTreeWidget(this);
    m_treeWidget->setObjectName("multipliersTreeWidget");
    m_treeWidget->setColumnCount(2);
    m_treeWidget->setHeaderLabels({ tr("Sheet, Space or Takeoff Item"), tr("Multiplier") });
    m_treeWidget->setRootIsDecorated(true);
    m_treeWidget->setSelectionMode(QAbstractItemView::NoSelection);
    m_treeWidget->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_treeWidget->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_treeWidget->header()->setStretchLastSection(false);
    layout->addWidget(m_treeWidget, 1);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName("summaryLabel");
    m_summaryLabel->setWordWrap(true);
    layout->addWidget(m_summaryLabel);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    QPushButton* resetButton = buttonBox->addButton(tr("Reset All"), QDialogButtonBox::ResetRole);
    resetButton->setObjectName("resetAllButton");
    connect(resetButton, &QPushButton::clicked, this, &PDFTypicalMultipliersDialog::resetAll);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &PDFTypicalMultipliersDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &PDFTypicalMultipliersDialog::reject);
    layout->addWidget(buttonBox);

    if (document)
    {
        const pdf::PDFSpaceList spaces = pdf::PDFSpaces::collect(document);
        const pdf::PDFTypicalMultipliers multipliers = pdf::PDFTypicalMultipliers::read(document, &spaces);

        // Sheets
        const QStringList sheetNames = pdf::PDFMarkupsList::getSheetNames(document);
        QTreeWidgetItem* sheetsGroup = addGroup(tr("Sheets"));
        for (qsizetype pageIndex = 0; pageIndex < sheetNames.size(); ++pageIndex)
        {
            addRow(sheetsGroup, Target::Sheet, QString::number(pageIndex), sheetNames[pageIndex], multipliers.getSheetMultiplier(pageIndex));
        }

        // Spaces
        const QStringList spaceNames = pdf::PDFSpaces::getSpaceNames(spaces);
        if (!spaceNames.isEmpty())
        {
            QTreeWidgetItem* spacesGroup = addGroup(tr("Spaces"));
            for (const QString& name : spaceNames)
            {
                addRow(spacesGroup, Target::Space, name, name, multipliers.getSpaceMultiplier(name));
            }
        }

        // Takeoff items used by the markups, and the items with a multiplier,
        // whose markups were removed (so their multiplier can be reset)
        std::vector<std::tuple<QString, QString, QString>> items;      // id, path, name
        for (const pdf::PDFTakeoffItem& item : pdf::PDFTakeoffItems::getDocumentItems(document))
        {
            items.emplace_back(item.id, item.getPath(), item.name);
        }
        for (const pdf::PDFTypicalMultipliers::ItemMultiplier& item : multipliers.getItemMultipliers())
        {
            if (std::none_of(items.cbegin(), items.cend(), [&item](const auto& other) { return std::get<0>(other) == item.id; }))
            {
                items.emplace_back(item.id, item.name.isEmpty() ? item.id : item.name, item.name);
            }
        }
        std::sort(items.begin(), items.end(), [](const auto& left, const auto& right) { return pdf::PDFSpaces::compareNames(std::get<1>(left), std::get<1>(right)) < 0; });

        if (!items.empty())
        {
            QTreeWidgetItem* itemsGroup = addGroup(tr("Takeoff Items"));
            for (const auto& [id, path, name] : items)
            {
                addRow(itemsGroup, Target::Item, id, path, multipliers.getItemMultiplier(id));
                m_rows.back().itemName = name;
            }
        }
    }

    m_treeWidget->expandAll();
    updateSummary();

    setMinimumSize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(480, 420)));
    pdf::PDFWidgetUtils::style(this);
}

PDFTypicalMultipliersDialog::~PDFTypicalMultipliersDialog()
{

}

QTreeWidgetItem* PDFTypicalMultipliersDialog::addGroup(const QString& title)
{
    QTreeWidgetItem* group = new QTreeWidgetItem(m_treeWidget, QStringList() << title);
    QFont font = group->font(0);
    font.setBold(true);
    group->setFont(0, font);
    group->setFlags(Qt::ItemIsEnabled);
    return group;
}

void PDFTypicalMultipliersDialog::addRow(QTreeWidgetItem* group, Target target, const QString& key, const QString& name, int multiplier)
{
    QTreeWidgetItem* item = new QTreeWidgetItem(group, QStringList() << name);
    item->setFlags(Qt::ItemIsEnabled);
    item->setToolTip(0, name);

    QSpinBox* spinBox = new QSpinBox(m_treeWidget);
    spinBox->setRange(1, pdf::PDFTypicalMultipliers::MAX_MULTIPLIER);
    spinBox->setPrefix(tr("x"));
    spinBox->setValue(multiplier);
    spinBox->setAccelerated(true);
    connect(spinBox, &QSpinBox::valueChanged, this, &PDFTypicalMultipliersDialog::updateSummary);
    m_treeWidget->setItemWidget(item, 1, spinBox);

    m_rows.push_back(Row{ target, key, name, QString(), spinBox });
}

void PDFTypicalMultipliersDialog::updateSummary()
{
    QStringList texts;
    for (const Row& row : m_rows)
    {
        if (row.spinBox->value() != 1)
        {
            texts << QString("%1 %2").arg(row.name, pdf::PDFTypicalMultipliers::formatMultiplier(row.spinBox->value()));
        }
    }

    m_summaryLabel->setText(texts.isEmpty() ? tr("No typical multipliers - every markup counts once.")
                                            : tr("Multiplied: %1").arg(texts.join(QStringLiteral(", "))));
}

void PDFTypicalMultipliersDialog::resetAll()
{
    for (const Row& row : m_rows)
    {
        row.spinBox->setValue(1);
    }
}

pdf::PDFTypicalMultipliers PDFTypicalMultipliersDialog::getMultipliers() const
{
    pdf::PDFTypicalMultipliers multipliers;
    for (const Row& row : m_rows)
    {
        const int value = row.spinBox->value();
        switch (row.target)
        {
            case Target::Sheet:
                multipliers.setSheet(row.key.toLongLong(), value);
                break;
            case Target::Space:
                multipliers.setSpace(row.key, value);
                break;
            case Target::Item:
                multipliers.setItem(row.key, row.itemName, value);
                break;
        }
    }
    return multipliers;
}

QSpinBox* PDFTypicalMultipliersDialog::getSpinBox(Target target, const QString& key) const
{
    for (const Row& row : m_rows)
    {
        if (row.target == target && row.key == key)
        {
            return row.spinBox;
        }
    }
    return nullptr;
}

pdf::PDFDocumentPointer PDFTypicalMultipliersDialog::apply(const pdf::PDFDocument* document, const pdf::PDFTypicalMultipliers& multipliers)
{
    if (!document)
    {
        return pdf::PDFDocumentPointer();
    }

    pdf::PDFDocumentModifier modifier(document);
    if (!pdf::PDFTypicalMultipliers::write(modifier.getBuilder(), document, multipliers))
    {
        return pdf::PDFDocumentPointer();
    }

    modifier.markAnnotationsChanged();
    if (!modifier.finalize())
    {
        return pdf::PDFDocumentPointer();
    }
    return modifier.getDocument();
}

}   // namespace pdfviewer
