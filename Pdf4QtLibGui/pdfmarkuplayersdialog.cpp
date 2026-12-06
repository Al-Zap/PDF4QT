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

#include "pdfmarkuplayersdialog.h"
#include "pdfwidgetutils.h"

#include <QLabel>
#include <QHeaderView>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QDialogButtonBox>

namespace pdfviewer
{

PDFMarkupLayersDialog::PDFMarkupLayersDialog(const std::vector<pdf::PDFMarkupLayers::Layer>& layers, const std::vector<int>& markupCounts, QWidget* parent) :
    BaseClass(parent)
{
    setObjectName("PDFMarkupLayersDialog");
    setWindowTitle(tr("Markup Layers"));

    for (size_t i = 0; i < layers.size(); ++i)
    {
        Layer layer;
        layer.ocg = layers[i].ocg;
        layer.name = layers[i].name;
        layer.visible = layers[i].visible;
        layer.printed = layers[i].printed;
        layer.markupCount = i < markupCounts.size() ? markupCounts[i] : 0;
        m_layers.push_back(layer);
    }

    QVBoxLayout* layout = new QVBoxLayout(this);

    QLabel* label = new QLabel(tr("Markups placed on a layer are shown and hidden together in the Layers panel. "
                                  "Visible sets whether the layer is shown when the document is opened, "
                                  "Print whether its markups are printed."), this);
    label->setWordWrap(true);
    layout->addWidget(label);

    m_table = new QTableWidget(0, ColumnCount, this);
    m_table->setObjectName("layersTable");
    m_table->setHorizontalHeaderLabels({ tr("Layer"), tr("Visible"), tr("Print"), tr("Markups") });
    m_table->verticalHeader()->hide();
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->horizontalHeader()->setSectionResizeMode(ColumnName, QHeaderView::Stretch);
    for (int column : { ColumnVisible, ColumnPrinted, ColumnMarkups })
    {
        m_table->horizontalHeader()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
    }
    layout->addWidget(m_table);

    QHBoxLayout* buttonsLayout = new QHBoxLayout();
    m_newButton = new QPushButton(tr("New Layer"), this);
    m_newButton->setObjectName("newLayerButton");
    m_removeButton = new QPushButton(tr("Remove Layer"), this);
    m_removeButton->setObjectName("removeLayerButton");
    m_removeButton->setToolTip(tr("The markups of the layer are kept, they are moved out of the layer."));
    buttonsLayout->addWidget(m_newButton);
    buttonsLayout->addWidget(m_removeButton);
    buttonsLayout->addStretch(1);
    layout->addLayout(buttonsLayout);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    layout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::accepted, this, &PDFMarkupLayersDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &PDFMarkupLayersDialog::reject);
    connect(m_newButton, &QPushButton::clicked, this, [this]()
    {
        readTable();
        addLayer(getUniqueName(getNames(), tr("Layer")));
        m_table->setCurrentCell(m_table->rowCount() - 1, ColumnName);
        m_table->editItem(m_table->item(m_table->rowCount() - 1, ColumnName));
    });
    connect(m_removeButton, &QPushButton::clicked, this, [this]()
    {
        readTable();
        removeLayer(m_table->currentRow());
    });
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &PDFMarkupLayersDialog::updateButtons);
    connect(m_table, &QTableWidget::itemChanged, this, [this]()
    {
        if (!m_updateInProgress)
        {
            readTable();
        }
    });

    updateTable();
    resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(480, 320)));
}

PDFMarkupLayersDialog::~PDFMarkupLayersDialog()
{

}

std::vector<PDFMarkupLayersDialog::Layer> PDFMarkupLayersDialog::getLayers() const
{
    const_cast<PDFMarkupLayersDialog*>(this)->readTable();
    return m_layers;
}

void PDFMarkupLayersDialog::addLayer(const QString& name)
{
    Layer layer;
    layer.name = name;
    m_layers.push_back(layer);
    updateTable();
}

void PDFMarkupLayersDialog::removeLayer(int row)
{
    // Rows are the layers, which are not removed
    int visibleRow = 0;
    for (Layer& layer : m_layers)
    {
        if (layer.removed)
        {
            continue;
        }

        if (visibleRow++ == row)
        {
            layer.removed = true;
            break;
        }
    }
    updateTable();
}

QString PDFMarkupLayersDialog::getUniqueName(const QStringList& names, const QString& baseName)
{
    for (int i = 1; ; ++i)
    {
        const QString name = QString("%1 %2").arg(baseName).arg(i);
        if (!names.contains(name, Qt::CaseInsensitive))
        {
            return name;
        }
    }
}

void PDFMarkupLayersDialog::updateTable()
{
    m_updateInProgress = true;
    m_table->setRowCount(0);

    for (const Layer& layer : m_layers)
    {
        if (layer.removed)
        {
            continue;
        }

        const int row = m_table->rowCount();
        m_table->insertRow(row);

        QTableWidgetItem* nameItem = new QTableWidgetItem(layer.name);
        m_table->setItem(row, ColumnName, nameItem);

        QTableWidgetItem* visibleItem = new QTableWidgetItem();
        visibleItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        visibleItem->setCheckState(layer.visible ? Qt::Checked : Qt::Unchecked);
        m_table->setItem(row, ColumnVisible, visibleItem);

        QTableWidgetItem* printedItem = new QTableWidgetItem();
        printedItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        printedItem->setCheckState(layer.printed ? Qt::Checked : Qt::Unchecked);
        m_table->setItem(row, ColumnPrinted, printedItem);

        QTableWidgetItem* countItem = new QTableWidgetItem(QString::number(layer.markupCount));
        countItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        countItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_table->setItem(row, ColumnMarkups, countItem);
    }

    m_updateInProgress = false;
    updateButtons();
}

void PDFMarkupLayersDialog::updateButtons()
{
    m_removeButton->setEnabled(m_table->currentRow() >= 0 && m_table->currentRow() < m_table->rowCount());
}

void PDFMarkupLayersDialog::readTable()
{
    int row = 0;
    for (Layer& layer : m_layers)
    {
        if (layer.removed)
        {
            continue;
        }

        if (row >= m_table->rowCount())
        {
            break;
        }

        const QString name = m_table->item(row, ColumnName)->text().trimmed();
        if (!name.isEmpty())
        {
            layer.name = name;
        }
        layer.visible = m_table->item(row, ColumnVisible)->checkState() == Qt::Checked;
        layer.printed = m_table->item(row, ColumnPrinted)->checkState() == Qt::Checked;
        ++row;
    }
}

QStringList PDFMarkupLayersDialog::getNames() const
{
    QStringList names;
    for (const Layer& layer : m_layers)
    {
        if (!layer.removed)
        {
            names << layer.name;
        }
    }
    return names;
}

}   // namespace pdfviewer
