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

#include "pdftakeoffitemswidget.h"
#include "pdftakeofftemplatedialog.h"
#include "pdfprogramcontroller.h"
#include "pdfdocumentbuilder.h"
#include "pdfestimate.h"
#include "pdfofficeexporter.h"
#include "pdfmarkupslist.h"
#include "pdftakeoffruns.h"
#include "pdfplacemarkuptool.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgetutils.h"
#include "pdfcatalog.h"
#include "pdfutils.h"
#include "pdfpricelist.h"
#include "pdfxlsxwriter.h"

#include <QAction>
#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileSystemWatcher>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QToolButton>
#include <QStyle>
#include <QTableWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>

#include <algorithm>
#include <functional>
#include <set>

namespace pdfviewer
{

/// Helper functions of the panel of the takeoff items
class PDFTakeoffItemsWidgetHelper
{
public:
    PDFTakeoffItemsWidgetHelper() = delete;

    /// Role of the id of the item (empty for a folder)
    static constexpr int ItemIdRole = Qt::UserRole;

    /// Role of the path of the folder
    static constexpr int FolderRole = Qt::UserRole + 1;

    /// Draws the symbol of the item (marker of a count, line of a length, filled square of an area)
    static void drawSymbol(QPainter* painter, const QRectF& rect, const pdf::PDFTakeoffItem& item);

    /// Returns the icon of the item
    static QIcon getIcon(const pdf::PDFTakeoffItem& item);

    /// Returns the preview image of a count marker
    static QImage getMarkerImage(const pdf::PDFTakeoffItem& item);

    /// Returns true, if the item matches the search text
    static bool matches(const pdf::PDFTakeoffItem& item, const QString& text);

    /// Fills the tree by the items of the library in their folders
    /// \param tree Tree
    /// \param library Library
    /// \param searchText Search text (only matching items and their folders are shown)
    /// \param documentItems Items used by the document but missing in the library (own group)
    /// \param estimateLibrary Price library (names of the assemblies), can be nullptr
    static void fillTree(QTreeWidget* tree,
                         const pdf::PDFTakeoffItemLibrary& library,
                         const QString& searchText,
                         const pdf::PDFTakeoffItemList& documentItems,
                         const pdf::PDFEstimateLibrary* estimateLibrary);

    /// Returns the tree item of the takeoff item, or nullptr
    static QTreeWidgetItem* findTreeItem(QTreeWidget* tree, const QString& itemId);

    /// Creates the tree item of the takeoff item
    static QTreeWidgetItem* createTreeItem(const pdf::PDFTakeoffItem& item, const pdf::PDFEstimateLibrary* estimateLibrary);

    /// Formats a quantity for the tree: thousands separated, decimals only for small values ("1,250", "12.5", "0.75")
    /// and for large units of area ("0.0149" acre)
    static QString formatQuantity(pdf::PDFReal value, const QString& unit);

    /// Formats the totals by their units ("727 ft", "120 ft + 15 m")
    static QString formatTotals(const std::map<QString, pdf::PDFReal>& totals);
};

QString PDFTakeoffItemsWidgetHelper::formatQuantity(pdf::PDFReal value, const QString& unit)
{
    const pdf::PDFReal absoluteValue = qAbs(value);
    const int unitDecimals = pdf::PDFMarkupsList::getValueDecimals(unit);
    const int decimals = unitDecimals > 2 ? unitDecimals : (absoluteValue >= 100.0 ? 0 : (absoluteValue >= 10.0 ? 1 : 2));
    QString text = QLocale().toString(value, 'f', decimals);
    const QString decimalPoint = QLocale().decimalPoint();
    if (decimals > 0 && text.contains(decimalPoint))
    {
        while (text.endsWith(QChar('0')))
        {
            text.chop(1);
        }
        if (text.endsWith(decimalPoint))
        {
            text.chop(decimalPoint.size());
        }
    }
    return text;
}

QString PDFTakeoffItemsWidgetHelper::formatTotals(const std::map<QString, pdf::PDFReal>& totals)
{
    QStringList parts;
    for (const auto& [unit, total] : totals)
    {
        parts << (unit.isEmpty() ? formatQuantity(total, unit) : QString("%1 %2").arg(formatQuantity(total, unit), unit));
    }
    return parts.join(QLatin1String(" + "));
}

void PDFTakeoffItemsWidgetHelper::drawSymbol(QPainter* painter, const QRectF& rect, const pdf::PDFTakeoffItem& item)
{
    const QColor color = item.color.isValid() ? item.color : QColor(Qt::red);
    QColor fillColor = color;
    fillColor.setAlphaF(0.35f);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    const qreal penWidth = qMax(1.0, rect.width() / 10.0);
    painter->setPen(QPen(color, penWidth));
    const QRectF r = rect.adjusted(penWidth, penWidth, -penWidth, -penWidth);

    switch (item.kind)
    {
        case pdf::PDFTakeoffItemKind::Count:
        {
            painter->setBrush(fillColor);
            switch (item.shape)
            {
                case pdf::PDFTakeoffMarkerShape::Square:
                    painter->drawRect(r);
                    break;

                case pdf::PDFTakeoffMarkerShape::Diamond:
                    painter->drawPolygon(QPolygonF() << QPointF(r.center().x(), r.top()) << QPointF(r.right(), r.center().y())
                                                     << QPointF(r.center().x(), r.bottom()) << QPointF(r.left(), r.center().y()));
                    break;

                case pdf::PDFTakeoffMarkerShape::Triangle:
                    // The screen has the y axis down, the apex is at the top
                    painter->drawPolygon(QPolygonF() << QPointF(r.left(), r.bottom()) << QPointF(r.right(), r.bottom()) << QPointF(r.center().x(), r.top()));
                    break;

                default:
                    painter->drawEllipse(r);
                    break;
            }
            break;
        }

        case pdf::PDFTakeoffItemKind::Length:
        {
            painter->setPen(QPen(color, qMax(2.0, rect.width() / 6.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->drawPolyline(QPolygonF() << QPointF(r.left(), r.bottom()) << QPointF(r.center().x(), r.top() + r.height() * 0.3) << QPointF(r.right(), r.top()));
            break;
        }

        default:
        {
            painter->setBrush(fillColor);
            painter->drawPolygon(QPolygonF() << r.topLeft() << QPointF(r.right(), r.top() + r.height() * 0.25) << r.bottomRight() << r.bottomLeft());
            break;
        }
    }

    painter->restore();
}

QIcon PDFTakeoffItemsWidgetHelper::getIcon(const pdf::PDFTakeoffItem& item)
{
    QPixmap pixmap(32, 32);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    drawSymbol(&painter, QRectF(2, 2, 28, 28), item);
    painter.end();
    return QIcon(pixmap);
}

QImage PDFTakeoffItemsWidgetHelper::getMarkerImage(const pdf::PDFTakeoffItem& item)
{
    QImage image(64, 64, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    drawSymbol(&painter, QRectF(0, 0, 64, 64), item);
    painter.end();
    return image;
}

bool PDFTakeoffItemsWidgetHelper::matches(const pdf::PDFTakeoffItem& item, const QString& text)
{
    if (text.isEmpty())
    {
        return true;
    }

    return item.getPath().contains(text, Qt::CaseInsensitive) || item.description.contains(text, Qt::CaseInsensitive);
}

QTreeWidgetItem* PDFTakeoffItemsWidgetHelper::createTreeItem(const pdf::PDFTakeoffItem& item, const pdf::PDFEstimateLibrary* estimateLibrary)
{
    QTreeWidgetItem* treeItem = new QTreeWidgetItem();
    treeItem->setText(0, item.name);
    treeItem->setIcon(0, getIcon(item));
    treeItem->setText(1, pdf::PDFTakeoffItems::getKindName(item.kind));
    treeItem->setData(0, ItemIdRole, item.id);
    treeItem->setData(0, FolderRole, item.folder);

    QString assemblyName;
    if (const pdf::PDFAssembly* assembly = estimateLibrary ? estimateLibrary->findAssembly(item.assemblyId) : nullptr)
    {
        assemblyName = assembly->name;
    }

    QStringList toolTip = { item.getPath(), PDFTakeoffItemsWidget::tr("Kind: %1").arg(pdf::PDFTakeoffItems::getKindName(item.kind)) };
    if (!item.description.isEmpty())
    {
        toolTip << item.description;
    }
    toolTip << (assemblyName.isEmpty() ? PDFTakeoffItemsWidget::tr("Priced by the assembly of the same name") : PDFTakeoffItemsWidget::tr("Assembly: %1").arg(assemblyName));
    treeItem->setToolTip(0, toolTip.join(QChar('\n')));
    return treeItem;
}

void PDFTakeoffItemsWidgetHelper::fillTree(QTreeWidget* tree,
                                           const pdf::PDFTakeoffItemLibrary& library,
                                           const QString& searchText,
                                           const pdf::PDFTakeoffItemList& documentItems,
                                           const pdf::PDFEstimateLibrary* estimateLibrary)
{
    // Expanded folders stay expanded
    std::set<QString> collapsedFolders;
    for (QTreeWidgetItemIterator it(tree); *it; ++it)
    {
        if ((*it)->data(0, ItemIdRole).toString().isEmpty() && !(*it)->isExpanded())
        {
            collapsedFolders.insert((*it)->data(0, FolderRole).toString());
        }
    }

    tree->clear();

    const QString text = searchText.trimmed();
    std::map<QString, QTreeWidgetItem*> folderItems;
    auto getFolderItem = [&](const QString& folder) -> QTreeWidgetItem*
    {
        if (folder.isEmpty())
        {
            return nullptr;
        }

        auto it = folderItems.find(folder);
        if (it != folderItems.end())
        {
            return it->second;
        }

        QTreeWidgetItem* treeItem = new QTreeWidgetItem();
        const qsizetype separator = folder.lastIndexOf(QChar('/'));
        treeItem->setText(0, separator >= 0 ? folder.mid(separator + 1) : folder);
        treeItem->setData(0, ItemIdRole, QString());
        treeItem->setData(0, FolderRole, folder);
        treeItem->setIcon(0, QApplication::style()->standardIcon(QStyle::SP_DirIcon));
        QFont font = treeItem->font(0);
        font.setBold(true);
        treeItem->setFont(0, font);
        folderItems[folder] = treeItem;
        return treeItem;
    };

    // Folders in their order (parents before children), then the items
    QStringList folders = library.getAllFolders();
    for (const QString& folder : std::as_const(folders))
    {
        const qsizetype separator = folder.lastIndexOf(QChar('/'));
        QTreeWidgetItem* folderItem = getFolderItem(folder);
        if (QTreeWidgetItem* parent = separator >= 0 ? getFolderItem(folder.left(separator)) : nullptr)
        {
            parent->addChild(folderItem);
        }
        else
        {
            tree->addTopLevelItem(folderItem);
        }
    }

    folders.prepend(QString());
    for (const QString& folder : std::as_const(folders))
    {
        QTreeWidgetItem* folderItem = getFolderItem(folder);
        for (const pdf::PDFTakeoffItem* item : library.getItemsOfFolder(folder))
        {
            if (!matches(*item, text))
            {
                continue;
            }

            QTreeWidgetItem* treeItem = createTreeItem(*item, estimateLibrary);
            if (folderItem)
            {
                folderItem->addChild(treeItem);
            }
            else
            {
                tree->addTopLevelItem(treeItem);
            }
        }
    }

    // Items of the document from another computer (or removed from the library)
    if (!documentItems.empty())
    {
        QTreeWidgetItem* documentItem = new QTreeWidgetItem();
        documentItem->setText(0, PDFTakeoffItemsWidget::tr("In This Document"));
        documentItem->setToolTip(0, PDFTakeoffItemsWidget::tr("Takeoff items used by the markups of the document, which your library does not have"));
        documentItem->setData(0, ItemIdRole, QString());
        documentItem->setData(0, FolderRole, QString());
        QFont font = documentItem->font(0);
        font.setItalic(true);
        documentItem->setFont(0, font);

        for (const pdf::PDFTakeoffItem& item : documentItems)
        {
            if (matches(item, text))
            {
                documentItem->addChild(createTreeItem(item, estimateLibrary));
            }
        }

        if (documentItem->childCount() > 0)
        {
            tree->addTopLevelItem(documentItem);
        }
        else
        {
            delete documentItem;
        }
    }

    // Folders without a matching item are hidden while searching
    if (!text.isEmpty())
    {
        std::function<bool(QTreeWidgetItem*)> hideEmpty = [&](QTreeWidgetItem* treeItem) -> bool
        {
            if (!treeItem->data(0, ItemIdRole).toString().isEmpty())
            {
                return true;
            }

            bool hasItem = false;
            for (int i = 0; i < treeItem->childCount(); ++i)
            {
                hasItem = hideEmpty(treeItem->child(i)) || hasItem;
            }
            treeItem->setHidden(!hasItem);
            return hasItem;
        };

        for (int i = 0; i < tree->topLevelItemCount(); ++i)
        {
            hideEmpty(tree->topLevelItem(i));
        }
    }

    for (QTreeWidgetItemIterator it(tree); *it; ++it)
    {
        if ((*it)->data(0, ItemIdRole).toString().isEmpty())
        {
            (*it)->setExpanded(!text.isEmpty() || !collapsedFolders.count((*it)->data(0, FolderRole).toString()));
        }
    }
}

QTreeWidgetItem* PDFTakeoffItemsWidgetHelper::findTreeItem(QTreeWidget* tree, const QString& itemId)
{
    if (itemId.isEmpty())
    {
        return nullptr;
    }

    for (QTreeWidgetItemIterator it(tree); *it; ++it)
    {
        if ((*it)->data(0, ItemIdRole).toString() == itemId)
        {
            return *it;
        }
    }

    return nullptr;
}

PDFTakeoffItemDialog::PDFTakeoffItemDialog(const pdf::PDFTakeoffItem& item,
                                           const QStringList& folders,
                                           const pdf::PDFEstimateLibrary& estimateLibrary,
                                           bool kindEditable,
                                           QWidget* parent) :
    BaseClass(parent),
    m_item(item),
    m_color(item.color)
{
    setWindowTitle(tr("Takeoff Item"));

    m_nameEdit = new QLineEdit(item.name, this);
    m_nameEdit->setObjectName("nameEdit");
    m_nameEdit->setPlaceholderText(tr("For example SL1, Trench 24 in, Asphalt Patch"));

    m_folderComboBox = new QComboBox(this);
    m_folderComboBox->setObjectName("folderComboBox");
    m_folderComboBox->setEditable(true);
    m_folderComboBox->addItem(QString());
    m_folderComboBox->addItems(folders);
    m_folderComboBox->setCurrentText(item.folder);
    m_folderComboBox->setToolTip(tr("Folder of the item, subfolders are separated by a slash (Site Lighting/Poles)"));

    m_kindComboBox = new QComboBox(this);
    m_kindComboBox->setObjectName("kindComboBox");
    for (int i = 0; i < int(pdf::PDFTakeoffItemKind::LastKind); ++i)
    {
        m_kindComboBox->addItem(pdf::PDFTakeoffItems::getKindName(pdf::PDFTakeoffItemKind(i)), i);
    }
    m_kindComboBox->setCurrentIndex(m_kindComboBox->findData(int(item.kind)));
    m_kindComboBox->setEnabled(kindEditable);
    if (!kindEditable)
    {
        m_kindComboBox->setToolTip(tr("Markups of the document belong to the item, its kind can't be changed"));
    }

    m_colorButton = new QPushButton(this);
    m_colorButton->setObjectName("colorButton");
    connect(m_colorButton, &QPushButton::clicked, this, [this]()
    {
        const QColor color = QColorDialog::getColor(m_color, this, tr("Color of the Takeoff Item"));
        if (color.isValid())
        {
            m_color = color;
            updateColorButton();
        }
    });

    m_lineWidthSpinBox = new QDoubleSpinBox(this);
    m_lineWidthSpinBox->setObjectName("lineWidthSpinBox");
    m_lineWidthSpinBox->setRange(0.25, 20.0);
    m_lineWidthSpinBox->setSingleStep(0.25);
    m_lineWidthSpinBox->setSuffix(tr(" pt"));
    m_lineWidthSpinBox->setValue(item.lineWidth > 0.0 ? item.lineWidth : 1.5);

    m_shapeComboBox = new QComboBox(this);
    m_shapeComboBox->setObjectName("shapeComboBox");
    for (int i = 0; i < int(pdf::PDFTakeoffMarkerShape::LastShape); ++i)
    {
        m_shapeComboBox->addItem(pdf::PDFTakeoffItems::getShapeName(pdf::PDFTakeoffMarkerShape(i)), i);
    }
    m_shapeComboBox->setCurrentIndex(m_shapeComboBox->findData(int(item.shape)));

    m_markerSizeSpinBox = new QDoubleSpinBox(this);
    m_markerSizeSpinBox->setObjectName("markerSizeSpinBox");
    m_markerSizeSpinBox->setRange(2.0, 200.0);
    m_markerSizeSpinBox->setSuffix(tr(" pt"));
    m_markerSizeSpinBox->setValue(item.markerSize);

    m_assemblyComboBox = new QComboBox(this);
    m_assemblyComboBox->setObjectName("assemblyComboBox");
    m_assemblyComboBox->addItem(tr("(Assembly of the same name)"), QString());
    std::vector<const pdf::PDFAssembly*> assemblies;
    for (const pdf::PDFAssembly& assembly : estimateLibrary.assemblies)
    {
        assemblies.push_back(&assembly);
    }
    std::stable_sort(assemblies.begin(), assemblies.end(), [](const pdf::PDFAssembly* left, const pdf::PDFAssembly* right) { return left->name.compare(right->name, Qt::CaseInsensitive) < 0; });
    for (const pdf::PDFAssembly* assembly : assemblies)
    {
        m_assemblyComboBox->addItem(QString("%1 (%2)").arg(assembly->name, pdf::PDFEstimator::getBasisName(assembly->basis)), assembly->id);
    }
    if (!item.assemblyId.isEmpty() && m_assemblyComboBox->findData(item.assemblyId) < 0)
    {
        m_assemblyComboBox->addItem(tr("(Assembly missing in the price library)"), item.assemblyId);
    }
    m_assemblyComboBox->setCurrentIndex(qMax(0, m_assemblyComboBox->findData(item.assemblyId)));
    m_assemblyComboBox->setToolTip(tr("Assembly of the price library, which prices the takeoff of the item in the estimate"));

    m_runCheckBox = new QCheckBox(tr("Conduit / wire run with drops"), this);
    m_runCheckBox->setObjectName("runCheckBox");
    m_runCheckBox->setChecked(item.isRun());
    m_runCheckBox->setToolTip(tr("Each fixture touched by a markup of the item gives a drop. The run has a panel, a circuit, a conduit size, "
                                 "conductors, a drop length, a waste and a homerun; formulas give the conduit, drop and wire lengths."));

    m_descriptionEdit = new QLineEdit(item.description, this);
    m_descriptionEdit->setObjectName("descriptionEdit");

    // Slope, depth and width - quick fields of the properties of the same name
    m_slopeEdit = new QLineEdit(this);
    m_slopeEdit->setObjectName("slopeEdit");
    m_slopeEdit->setPlaceholderText(tr("Flat - or 8%, 15°, 6/12, 3:1"));
    m_slopeEdit->setToolTip(tr("Slope of the measured lines or areas: a percent (8%), an angle (15°), a pitch rise/run (6/12) "
                               "or a ratio of civil drawings (3:1 or 1:12, the larger number is the horizontal run). Lengths are then measured along the slope "
                               "(a trench down a grade, a ramp) and areas are areas of the pitched surface (a roof, an embankment); "
                               "the plan values stay in PlanLength and PlanArea. A markup can have its own slope (Takeoff Inputs)."));

    auto createUnitComboBox = [this](const QString& objectName)
    {
        QComboBox* comboBox = new QComboBox(this);
        comboBox->setObjectName(objectName);
        comboBox->setEditable(true);
        comboBox->addItems({ QStringLiteral("in"), QStringLiteral("ft"), QStringLiteral("yd"), QStringLiteral("cm"), QStringLiteral("m") });
        comboBox->setCurrentText(QStringLiteral("in"));
        return comboBox;
    };

    m_depthEdit = new QLineEdit(this);
    m_depthEdit->setObjectName("depthEdit");
    m_depthEdit->setPlaceholderText(tr("Depth or thickness for a volume"));
    m_depthEdit->setToolTip(tr("Depth of a trench or an excavation, thickness of a slab or of a paving. The takeoff gets the Volume "
                               "(Area x Depth, or Length x Width x Depth) in cubic yards, or in cubic meters for a metric depth."));
    m_depthUnitComboBox = createUnitComboBox("depthUnitComboBox");

    m_widthEdit = new QLineEdit(this);
    m_widthEdit->setObjectName("widthEdit");
    m_widthEdit->setPlaceholderText(tr("Width of a trench or a footing"));
    m_widthUnitComboBox = createUnitComboBox("widthUnitComboBox");

    QHBoxLayout* depthLayout = new QHBoxLayout();
    depthLayout->addWidget(m_depthEdit, 1);
    depthLayout->addWidget(m_depthUnitComboBox);
    QHBoxLayout* widthLayout = new QHBoxLayout();
    widthLayout->addWidget(m_widthEdit, 1);
    widthLayout->addWidget(m_widthUnitComboBox);

    m_slopeVolumeLabel = new QLabel(this);
    m_slopeVolumeLabel->setObjectName("slopeVolumeLabel");
    m_slopeVolumeLabel->setWordWrap(true);

    QFormLayout* formLayout = new QFormLayout();
    formLayout->addRow(tr("Name:"), m_nameEdit);
    formLayout->addRow(tr("Folder:"), m_folderComboBox);
    formLayout->addRow(tr("Kind:"), m_kindComboBox);
    formLayout->addRow(tr("Color:"), m_colorButton);
    formLayout->addRow(tr("Line width:"), m_lineWidthSpinBox);
    formLayout->addRow(tr("Marker shape:"), m_shapeComboBox);
    formLayout->addRow(tr("Marker size:"), m_markerSizeSpinBox);
    formLayout->addRow(tr("Assembly:"), m_assemblyComboBox);
    formLayout->addRow(QString(), m_runCheckBox);
    formLayout->addRow(tr("Slope:"), m_slopeEdit);
    formLayout->addRow(tr("Depth:"), depthLayout);
    formLayout->addRow(tr("Width:"), widthLayout);
    formLayout->addRow(QString(), m_slopeVolumeLabel);
    formLayout->addRow(tr("Description:"), m_descriptionEdit);

    // Properties and formulas
    QGroupBox* propertiesGroupBox = new QGroupBox(tr("Properties and Formulas"), this);
    m_propertiesTable = new QTableWidget(0, 4, propertiesGroupBox);
    m_propertiesTable->setObjectName("propertiesTable");
    m_propertiesTable->setHorizontalHeaderLabels({ tr("Name"), tr("Value or =Formula"), tr("Unit"), tr("Pick List") });
    m_propertiesTable->horizontalHeaderItem(3)->setToolTip(tr("Values, which can be chosen for the property, separated by semicolons (Asphalt; Concrete; Grass). Empty = any value."));
    m_propertiesTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_propertiesTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_propertiesTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_propertiesTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_propertiesTable->verticalHeader()->setVisible(false);
    m_propertiesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_propertiesTable->setMinimumHeight(pdf::PDFWidgetUtils::scaleDPI_y(this, 120));
    for (const pdf::PDFTakeoffProperty& property : item.properties)
    {
        addProperty(property);
    }

    QPushButton* addPropertyButton = new QPushButton(tr("Add"), propertiesGroupBox);
    addPropertyButton->setObjectName("addPropertyButton");
    connect(addPropertyButton, &QPushButton::clicked, this, [this]()
    {
        addProperty(pdf::PDFTakeoffProperty());
        m_propertiesTable->setCurrentCell(m_propertiesTable->rowCount() - 1, 0);
        m_propertiesTable->editItem(m_propertiesTable->item(m_propertiesTable->rowCount() - 1, 0));
    });
    QPushButton* removePropertyButton = new QPushButton(tr("Remove"), propertiesGroupBox);
    removePropertyButton->setObjectName("removePropertyButton");
    connect(removePropertyButton, &QPushButton::clicked, this, [this]()
    {
        const int row = m_propertiesTable->currentRow();
        if (row >= 0)
        {
            m_propertiesTable->removeRow(row);
        }
    });

    QLabel* propertiesHintLabel = new QLabel(tr("Inputs of the item (Depth = 3, Width = 2, Conductors = 3) and formulas starting with = "
                                                "(= [Length] * [Width] * [Depth] / 27). Formulas can use Length, Area, Perimeter, Count, LengthFt, AreaSqFt, "
                                                "Drops (fixtures touched by a run), the other properties and the custom columns; functions Ceil, Floor, Round, Min, Max, If. "
                                                "A markup can have its own values (Takeoff Inputs in its context menu). "
                                                "A pick list (values separated by semicolons) limits the values to a list, the inputs are then chosen from it. "
                                                "The property Labor Factor multiplies the labor (1.25, or names of the labor factors of the price library: Night Work, Hand Dig)."), propertiesGroupBox);
    propertiesHintLabel->setWordWrap(true);

    QHBoxLayout* propertyButtonsLayout = new QHBoxLayout();
    propertyButtonsLayout->addWidget(addPropertyButton);
    propertyButtonsLayout->addWidget(removePropertyButton);
    propertyButtonsLayout->addStretch(1);

    QVBoxLayout* propertiesLayout = new QVBoxLayout(propertiesGroupBox);
    propertiesLayout->addWidget(m_propertiesTable);
    propertiesLayout->addLayout(propertyButtonsLayout);
    propertiesLayout->addWidget(propertiesHintLabel);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &PDFTakeoffItemDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &PDFTakeoffItemDialog::reject);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addLayout(formLayout);
    layout->addWidget(propertiesGroupBox, 1);
    layout->addWidget(buttonBox);

    connect(m_kindComboBox, &QComboBox::currentIndexChanged, this, &PDFTakeoffItemDialog::updateWidgets);
    readQuickFields();
    connect(m_slopeEdit, &QLineEdit::textEdited, this, [this]() { writeQuickField(QString::fromLatin1(pdf::PDFTakeoffSlope::SLOPE_PROPERTY), m_slopeEdit, nullptr); });
    connect(m_depthEdit, &QLineEdit::textEdited, this, [this]() { writeQuickField(QString::fromLatin1(pdf::PDFTakeoffSlope::DEPTH_PROPERTY), m_depthEdit, m_depthUnitComboBox); });
    connect(m_depthUnitComboBox, &QComboBox::currentTextChanged, this, [this]() { writeQuickField(QString::fromLatin1(pdf::PDFTakeoffSlope::DEPTH_PROPERTY), m_depthEdit, m_depthUnitComboBox); });
    connect(m_widthEdit, &QLineEdit::textEdited, this, [this]() { writeQuickField(QString::fromLatin1(pdf::PDFTakeoffSlope::WIDTH_PROPERTY), m_widthEdit, m_widthUnitComboBox); });
    connect(m_widthUnitComboBox, &QComboBox::currentTextChanged, this, [this]() { writeQuickField(QString::fromLatin1(pdf::PDFTakeoffSlope::WIDTH_PROPERTY), m_widthEdit, m_widthUnitComboBox); });
    connect(m_propertiesTable, &QTableWidget::itemChanged, this, &PDFTakeoffItemDialog::readQuickFields);
    connect(m_propertiesTable->model(), &QAbstractItemModel::rowsRemoved, this, &PDFTakeoffItemDialog::readQuickFields);
    connect(m_runCheckBox, &QCheckBox::toggled, this, [this](bool checked)
    {
        // A new run gets the properties of the runs, which it does not have yet
        if (checked)
        {
            pdf::PDFTakeoffPropertyList properties = getProperties();
            const size_t count = properties.size();
            pdf::PDFTakeoffRuns::addMissingRunProperties(properties);
            for (size_t i = count; i < properties.size(); ++i)
            {
                addProperty(properties[i]);
            }
        }
    });
    updateColorButton();
    updateWidgets();

    setMinimumWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, 480));
    pdf::PDFWidgetUtils::style(this);
}

PDFTakeoffItemDialog::~PDFTakeoffItemDialog()
{

}

void PDFTakeoffItemDialog::addProperty(const pdf::PDFTakeoffProperty& property)
{
    const int row = m_propertiesTable->rowCount();
    m_propertiesTable->insertRow(row);
    m_propertiesTable->setItem(row, 0, new QTableWidgetItem(property.name));
    m_propertiesTable->setItem(row, 1, new QTableWidgetItem(property.value));
    m_propertiesTable->setItem(row, 2, new QTableWidgetItem(property.unit));
    m_propertiesTable->setItem(row, 3, new QTableWidgetItem(property.getChoicesText()));
}

pdf::PDFTakeoffPropertyList PDFTakeoffItemDialog::getProperties() const
{
    pdf::PDFTakeoffPropertyList properties;
    for (int row = 0; row < m_propertiesTable->rowCount(); ++row)
    {
        auto text = [this, row](int column) { QTableWidgetItem* item = m_propertiesTable->item(row, column); return item ? item->text().trimmed() : QString(); };

        pdf::PDFTakeoffProperty property;
        property.name = text(0);
        property.value = text(1);
        property.unit = text(2);
        property.choices = pdf::PDFTakeoffProperty::parseChoices(text(3));
        if (property.name.isEmpty() && property.value.isEmpty() && property.unit.isEmpty() && !property.hasChoices())
        {
            continue;
        }
        if (property.hasChoices() && !property.isFormula())
        {
            property.value = property.getChoice(property.value);
        }
        properties.push_back(std::move(property));
    }
    return properties;
}

pdf::PDFTakeoffItem PDFTakeoffItemDialog::getItem() const
{
    pdf::PDFTakeoffItem item = m_item;
    item.name = m_nameEdit->text().trimmed();
    item.folder = pdf::PDFTakeoffItemLibrary::normalizeFolder(m_folderComboBox->currentText());
    item.kind = pdf::PDFTakeoffItemKind(m_kindComboBox->currentData().toInt());
    item.color = m_color;
    item.lineWidth = m_lineWidthSpinBox->value();
    item.shape = pdf::PDFTakeoffMarkerShape(m_shapeComboBox->currentData().toInt());
    item.markerSize = m_markerSizeSpinBox->value();
    item.assemblyId = m_assemblyComboBox->currentData().toString();
    item.description = m_descriptionEdit->text().trimmed();
    item.properties = getProperties();
    item.run = item.kind == pdf::PDFTakeoffItemKind::Length && m_runCheckBox->isChecked();
    return item;
}

void PDFTakeoffItemDialog::accept()
{
    if (m_nameEdit->text().trimmed().isEmpty())
    {
        QMessageBox::warning(this, tr("Takeoff Item"), tr("Enter the name of the item."));
        m_nameEdit->setFocus();
        return;
    }

    const QString error = pdf::PDFTakeoffItems::validateProperties(getProperties());
    if (!error.isEmpty())
    {
        QMessageBox::warning(this, tr("Takeoff Item"), error);
        m_propertiesTable->setFocus();
        return;
    }

    pdf::PDFReal grade = 0.0;
    const QString slope = m_slopeEdit->text().trimmed();
    if (!slope.startsWith(QChar('=')) && !pdf::PDFTakeoffSlope::parseSlope(slope, grade))
    {
        QMessageBox::warning(this, tr("Takeoff Item"), tr("The slope '%1' is not valid. Write it as a percent (8%), an angle (15°), a pitch (6/12) or a ratio horizontal:vertical (3:1).").arg(slope));
        m_slopeEdit->setFocus();
        return;
    }

    BaseClass::accept();
}

PDFTakeoffPickListDelegate::PDFTakeoffPickListDelegate(QObject* parent) :
    BaseClass(parent)
{

}

QWidget* PDFTakeoffPickListDelegate::createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    const QStringList choices = index.data(ChoicesRole).toStringList();
    if (choices.isEmpty())
    {
        return BaseClass::createEditor(parent, option, index);
    }

    QComboBox* comboBox = new QComboBox(parent);
    comboBox->setObjectName("pickListComboBox");
    comboBox->addItem(QString());
    comboBox->addItems(choices);
    return comboBox;
}

void PDFTakeoffPickListDelegate::setEditorData(QWidget* editor, const QModelIndex& index) const
{
    QComboBox* comboBox = qobject_cast<QComboBox*>(editor);
    if (!comboBox || index.data(ChoicesRole).toStringList().isEmpty())
    {
        BaseClass::setEditorData(editor, index);
        return;
    }

    // A text, which is not in the pick list (different values of more markups), stays as the first value
    const QString text = index.data(Qt::EditRole).toString();
    int comboIndex = comboBox->findText(text, Qt::MatchFixedString);
    if (comboIndex < 0)
    {
        comboBox->insertItem(0, text);
        comboIndex = 0;
    }
    comboBox->setCurrentIndex(comboIndex);
}

void PDFTakeoffPickListDelegate::setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const
{
    QComboBox* comboBox = qobject_cast<QComboBox*>(editor);
    if (!comboBox || index.data(ChoicesRole).toStringList().isEmpty())
    {
        BaseClass::setModelData(editor, model, index);
        return;
    }

    model->setData(index, comboBox->currentText(), Qt::EditRole);
}

PDFTakeoffInputsDialog::PDFTakeoffInputsDialog(const QString& itemName,
                                               const pdf::PDFTakeoffPropertyList& properties,
                                               const pdf::PDFTakeoffPropertyList& inputs,
                                               const QStringList& differentNames,
                                               int markupCount,
                                               QWidget* parent) :
    BaseClass(parent),
    m_properties(properties)
{
    setWindowTitle(tr("Takeoff Inputs"));

    QLabel* label = new QLabel(tr("Own values of %n markup(s) of the item %1. An empty value means the value of the item.", nullptr, markupCount).arg(itemName), this);
    label->setWordWrap(true);
    m_label = label;

    m_table = new QTableWidget(int(properties.size()), 4, this);
    m_table->setObjectName("inputsTable");
    m_table->setHorizontalHeaderLabels({ tr("Property"), tr("Value of the Item"), tr("Own Value"), tr("Unit") });
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_table->verticalHeader()->setVisible(false);
    m_table->setItemDelegateForColumn(2, new PDFTakeoffPickListDelegate(m_table));

    for (int row = 0; row < int(properties.size()); ++row)
    {
        const pdf::PDFTakeoffProperty& property = properties[row];
        auto addReadOnly = [this, row](int column, const QString& text)
        {
            QTableWidgetItem* item = new QTableWidgetItem(text);
            item->setFlags(item->flags() & ~Qt::ItemIsEditable);
            m_table->setItem(row, column, item);
        };
        addReadOnly(0, property.name);
        addReadOnly(1, property.value);
        addReadOnly(3, property.unit);

        QString ownValue;
        const QString key = property.name.simplified().toCaseFolded();
        auto it = std::find_if(inputs.cbegin(), inputs.cend(), [&key](const pdf::PDFTakeoffProperty& input) { return input.name.simplified().toCaseFolded() == key; });
        if (it != inputs.cend())
        {
            ownValue = it->value;
        }

        QTableWidgetItem* valueItem = new QTableWidgetItem(ownValue);
        if (property.hasChoices())
        {
            valueItem->setData(PDFTakeoffPickListDelegate::ChoicesRole, property.choices);
            valueItem->setToolTip(tr("Choose from the pick list: %1").arg(property.getChoicesText()));
        }
        if (differentNames.contains(property.name, Qt::CaseInsensitive))
        {
            valueItem->setToolTip(tr("The markups have different own values, they stay unless you enter a value"));
            valueItem->setData(Qt::UserRole, true);
            valueItem->setForeground(palette().placeholderText());
            valueItem->setText(tr("(different)"));
            ownValue = valueItem->text();
        }
        m_table->setItem(row, 2, valueItem);
        m_originalValues << ownValue;
    }

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &PDFTakeoffInputsDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &PDFTakeoffInputsDialog::reject);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addWidget(label);
    layout->addWidget(m_table, 1);
    layout->addWidget(buttonBox);

    setMinimumWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, 480));
    pdf::PDFWidgetUtils::style(this);
}

PDFTakeoffInputsDialog::~PDFTakeoffInputsDialog()
{

}

void PDFTakeoffInputsDialog::setDescription(const QString& text)
{
    m_label->setText(text);
}

pdf::PDFTakeoffPropertyList PDFTakeoffInputsDialog::getChangedInputs() const
{
    pdf::PDFTakeoffPropertyList inputs;
    for (int row = 0; row < m_table->rowCount() && row < int(m_properties.size()); ++row)
    {
        const QString text = m_table->item(row, 2) ? m_table->item(row, 2)->text().trimmed() : QString();
        if (text == m_originalValues.value(row).trimmed())
        {
            continue;
        }

        pdf::PDFTakeoffProperty input;
        input.name = m_properties[row].name;
        input.value = m_properties[row].hasChoices() ? m_properties[row].getChoice(text) : text;
        inputs.push_back(std::move(input));
    }
    return inputs;
}

void PDFTakeoffInputsDialog::accept()
{
    for (const pdf::PDFTakeoffProperty& input : getChangedInputs())
    {
        auto it = std::find_if(m_properties.cbegin(), m_properties.cend(), [&input](const pdf::PDFTakeoffProperty& property) { return property.name == input.name; });
        if (it != m_properties.cend() && !it->isAllowedValue(input.value))
        {
            QMessageBox::warning(this, tr("Takeoff Inputs"), tr("Value '%1' of the property '%2' is not in its pick list (%3).").arg(input.value, input.name, it->getChoicesText()));
            return;
        }

        if (input.isFormula())
        {
            const pdf::PDFExpression expression = pdf::PDFExpression::parse(input.getFormula());
            if (!expression.isValid())
            {
                QMessageBox::warning(this, tr("Takeoff Inputs"), tr("Formula of the property '%1': %2").arg(input.name, expression.getError()));
                return;
            }
        }
        else if (input.name.simplified().compare(QLatin1String(pdf::PDFTakeoffSlope::SLOPE_PROPERTY), Qt::CaseInsensitive) == 0)
        {
            // An own slope, which is not understood, would leave the markup flat without a word
            pdf::PDFReal grade = 0.0;
            if (!pdf::PDFTakeoffSlope::parseSlope(input.value, grade))
            {
                QMessageBox::warning(this, tr("Takeoff Inputs"), tr("The slope '%1' is not valid. Write it as a percent (8%), an angle (15°), a pitch (6/12) or a ratio horizontal:vertical (3:1).").arg(input.value));
                return;
            }
        }
    }

    BaseClass::accept();
}

void PDFTakeoffItemDialog::updateWidgets()
{
    const pdf::PDFTakeoffItemKind kind = pdf::PDFTakeoffItemKind(m_kindComboBox->currentData().toInt());
    const bool isCount = kind == pdf::PDFTakeoffItemKind::Count;
    m_shapeComboBox->setEnabled(isCount);
    m_markerSizeSpinBox->setEnabled(isCount);
    m_lineWidthSpinBox->setEnabled(!isCount);
    m_runCheckBox->setEnabled(kind == pdf::PDFTakeoffItemKind::Length);
    m_slopeEdit->setEnabled(!isCount);
    m_depthEdit->setEnabled(!isCount);
    m_depthUnitComboBox->setEnabled(!isCount);
    m_widthEdit->setEnabled(kind == pdf::PDFTakeoffItemKind::Length);
    m_widthUnitComboBox->setEnabled(kind == pdf::PDFTakeoffItemKind::Length);
    updateSlopeVolumeLabel();
}

int PDFTakeoffItemDialog::findPropertyRow(const QString& propertyName) const
{
    const QString key = propertyName.simplified().toCaseFolded().remove(QChar(' '));
    for (int row = 0; row < m_propertiesTable->rowCount(); ++row)
    {
        QTableWidgetItem* item = m_propertiesTable->item(row, 0);
        if (item && item->text().simplified().toCaseFolded().remove(QChar(' ')) == key)
        {
            return row;
        }
    }
    return -1;
}

void PDFTakeoffItemDialog::writeQuickField(const QString& propertyName, QLineEdit* valueEdit, QComboBox* unitComboBox)
{
    if (m_updatingQuickFields)
    {
        return;
    }

    m_updatingQuickFields = true;
    const QString value = valueEdit->text().trimmed();
    const QString unit = unitComboBox ? unitComboBox->currentText().trimmed() : QString();
    int row = findPropertyRow(propertyName);
    if (value.isEmpty())
    {
        // A cleared field removes the property, unless it has a pick list
        QTableWidgetItem* choicesItem = row >= 0 ? m_propertiesTable->item(row, 3) : nullptr;
        if (row >= 0 && (!choicesItem || choicesItem->text().trimmed().isEmpty()))
        {
            m_propertiesTable->removeRow(row);
        }
        else if (row >= 0)
        {
            m_propertiesTable->item(row, 1)->setText(QString());
        }
    }
    else
    {
        if (row < 0)
        {
            pdf::PDFTakeoffProperty property;
            property.name = propertyName;
            addProperty(property);
            row = m_propertiesTable->rowCount() - 1;
        }
        m_propertiesTable->item(row, 1)->setText(value);
        if (unitComboBox)
        {
            m_propertiesTable->item(row, 2)->setText(unit);
        }
    }
    m_updatingQuickFields = false;
    updateSlopeVolumeLabel();
}

void PDFTakeoffItemDialog::readQuickFields()
{
    if (m_updatingQuickFields)
    {
        return;
    }

    m_updatingQuickFields = true;
    auto read = [this](const char* propertyName, QLineEdit* valueEdit, QComboBox* unitComboBox)
    {
        const int row = findPropertyRow(QString::fromLatin1(propertyName));
        QTableWidgetItem* valueItem = row >= 0 ? m_propertiesTable->item(row, 1) : nullptr;
        QTableWidgetItem* unitItem = row >= 0 ? m_propertiesTable->item(row, 2) : nullptr;
        const QString value = valueItem ? valueItem->text().trimmed() : QString();
        if (valueEdit->text().trimmed() != value)
        {
            valueEdit->setText(value);
        }
        if (unitComboBox && unitItem)
        {
            unitComboBox->setCurrentText(unitItem->text().trimmed());
        }
    };
    read(pdf::PDFTakeoffSlope::SLOPE_PROPERTY, m_slopeEdit, nullptr);
    read(pdf::PDFTakeoffSlope::DEPTH_PROPERTY, m_depthEdit, m_depthUnitComboBox);
    read(pdf::PDFTakeoffSlope::WIDTH_PROPERTY, m_widthEdit, m_widthUnitComboBox);
    m_updatingQuickFields = false;
    updateSlopeVolumeLabel();
}

void PDFTakeoffItemDialog::updateSlopeVolumeLabel()
{
    if (!m_slopeVolumeLabel || !m_kindComboBox)
    {
        return;
    }

    const pdf::PDFTakeoffItemKind kind = pdf::PDFTakeoffItemKind(m_kindComboBox->currentData().toInt());
    QStringList texts;
    if (kind != pdf::PDFTakeoffItemKind::Count)
    {
        const QString slope = m_slopeEdit->text().trimmed();
        pdf::PDFReal grade = 0.0;
        if (!slope.isEmpty() && !slope.startsWith(QChar('=')))
        {
            if (!pdf::PDFTakeoffSlope::parseSlope(slope, grade))
            {
                texts << tr("The slope '%1' is not valid. Write it as 8%, 15°, 6/12 or 3:1.").arg(slope);
            }
            else if (grade > 0.0)
            {
                const QString factor = QString::number(pdf::PDFTakeoffSlope::getSlopeFactor(grade), 'f', 4);
                texts << (kind == pdf::PDFTakeoffItemKind::Area ? tr("Slope %1: areas are multiplied by %2.").arg(pdf::PDFTakeoffSlope::getGradeText(grade), factor)
                                                                : tr("Slope %1: lengths are multiplied by %2.").arg(pdf::PDFTakeoffSlope::getGradeText(grade), factor));
            }
        }

        const pdf::PDFTakeoffPropertyList properties = getProperties();
        const pdf::PDFTakeoffProperty volume = pdf::PDFTakeoffSlope::getVolumeProperty(properties, kind == pdf::PDFTakeoffItemKind::Length, kind == pdf::PDFTakeoffItemKind::Area,
                                                                                         m_depthUnitComboBox->currentText().trimmed() == "m" || m_depthUnitComboBox->currentText().trimmed() == "cm");
        if (!volume.name.isEmpty())
        {
            texts << tr("Volume %1 in %2.").arg(volume.value, volume.unit);
        }
        else if (!m_depthEdit->text().trimmed().isEmpty() && kind == pdf::PDFTakeoffItemKind::Length && m_widthEdit->text().trimmed().isEmpty())
        {
            texts << tr("Enter the width too for the volume of a length.");
        }
        else if (!m_depthEdit->text().trimmed().isEmpty() && std::any_of(properties.cbegin(), properties.cend(), [](const pdf::PDFTakeoffProperty& property) { return property.isFormula() && pdf::PDFTakeoffSlope::isVolumeUnit(property.unit); }))
        {
            texts << tr("The volume is given by the own formula of the item.");
        }
    }
    m_slopeVolumeLabel->setText(texts.join(QChar(' ')));
    m_slopeVolumeLabel->setVisible(!texts.isEmpty());
}

void PDFTakeoffItemDialog::updateColorButton()
{
    QPixmap pixmap(32, 16);
    pixmap.fill(m_color);
    m_colorButton->setIcon(QIcon(pixmap));
    m_colorButton->setText(m_color.name(QColor::HexRgb).toUpper());
}

PDFTakeoffItemPickDialog::PDFTakeoffItemPickDialog(const pdf::PDFTakeoffItemLibrary& library, const QString& selectedItemId, QWidget* parent) :
    BaseClass(parent),
    m_library(library)
{
    setWindowTitle(tr("Change Takeoff Item"));

    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setObjectName("searchEdit");
    m_searchEdit->setPlaceholderText(tr("Search items"));
    m_searchEdit->setClearButtonEnabled(true);

    m_treeWidget = new QTreeWidget(this);
    m_treeWidget->setObjectName("treeWidget");
    m_treeWidget->setHeaderLabels({ tr("Item"), tr("Kind") });
    m_treeWidget->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_treeWidget->header()->setStretchLastSection(false);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_okButton = buttonBox->button(QDialogButtonBox::Ok);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &PDFTakeoffItemPickDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &PDFTakeoffItemPickDialog::reject);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addWidget(new QLabel(tr("Takeoff item of the selected markups:"), this));
    layout->addWidget(m_searchEdit);
    layout->addWidget(m_treeWidget);
    layout->addWidget(buttonBox);

    connect(m_searchEdit, &QLineEdit::textChanged, this, &PDFTakeoffItemPickDialog::updateTree);
    connect(m_treeWidget, &QTreeWidget::currentItemChanged, this, [this]() { m_okButton->setEnabled(!getItemId().isEmpty()); });
    connect(m_treeWidget, &QTreeWidget::itemDoubleClicked, this, [this]()
    {
        if (!getItemId().isEmpty())
        {
            accept();
        }
    });

    updateTree();
    setItemId(selectedItemId);
    m_okButton->setEnabled(!getItemId().isEmpty());

    resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(420, 480)));
    pdf::PDFWidgetUtils::style(this);
}

PDFTakeoffItemPickDialog::~PDFTakeoffItemPickDialog()
{

}

QString PDFTakeoffItemPickDialog::getItemId() const
{
    QTreeWidgetItem* item = m_treeWidget->currentItem();
    return item ? item->data(0, PDFTakeoffItemsWidgetHelper::ItemIdRole).toString() : QString();
}

void PDFTakeoffItemPickDialog::setItemId(const QString& itemId)
{
    QTreeWidgetItem* item = PDFTakeoffItemsWidgetHelper::findTreeItem(m_treeWidget, itemId);
    if (!item && !itemId.isEmpty() && !m_searchEdit->text().isEmpty())
    {
        m_searchEdit->clear();
        item = PDFTakeoffItemsWidgetHelper::findTreeItem(m_treeWidget, itemId);
    }

    if (item)
    {
        m_treeWidget->setCurrentItem(item);
    }
}

void PDFTakeoffItemPickDialog::updateTree()
{
    const QString currentId = getItemId();
    PDFTakeoffItemsWidgetHelper::fillTree(m_treeWidget, m_library, m_searchEdit->text(), { }, nullptr);

    QTreeWidgetItem* item = PDFTakeoffItemsWidgetHelper::findTreeItem(m_treeWidget, currentId);
    if (!item && !m_searchEdit->text().trimmed().isEmpty())
    {
        // The first matching item is chosen while searching
        for (QTreeWidgetItemIterator it(m_treeWidget); *it; ++it)
        {
            if (!(*it)->isHidden() && !(*it)->data(0, PDFTakeoffItemsWidgetHelper::ItemIdRole).toString().isEmpty())
            {
                item = *it;
                break;
            }
        }
    }

    m_treeWidget->setCurrentItem(item);
}

QSize PDFTakeoffItemsWidget::sizeHint() const
{
    return BaseClass::sizeHint().expandedTo(pdf::PDFWidgetUtils::scaleDPI(this, QSize(360, 0)));
}

PDFTakeoffItemsWidget::PDFTakeoffItemsWidget(PDFProgramController* programController,
                                             QWidget* parent,
                                             QString libraryFileName,
                                             QString estimateLibraryFileName) :
    BaseClass(parent),
    m_programController(programController),
    m_libraryFileName(std::move(libraryFileName)),
    m_estimateLibraryFileName(std::move(estimateLibraryFileName))
{
    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setObjectName("takeoffItemsSearchEdit");
    m_searchEdit->setPlaceholderText(tr("Search items"));
    m_searchEdit->setClearButtonEnabled(true);

    m_treeWidget = new QTreeWidget(this);
    m_treeWidget->setObjectName("takeoffItemsTreeWidget");
    m_treeWidget->setHeaderLabels({ tr("Item"), tr("Kind"), tr("Quantity") });
    m_treeWidget->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_treeWidget->header()->setStretchLastSection(false);
    m_treeWidget->setIndentation(pdf::PDFWidgetUtils::scaleDPI_x(this, 12));
    // The panel is narrow and the icon shows the kind of the item, so the place is left to the names.
    // Names of similar items differ at their ends, so they are shortened in the middle.
    m_treeWidget->setColumnHidden(KindColumn, true);
    m_treeWidget->setTextElideMode(Qt::ElideMiddle);
    m_treeWidget->headerItem()->setTextAlignment(QuantityColumn, Qt::AlignRight | Qt::AlignVCenter);
    m_treeWidget->headerItem()->setToolTip(QuantityColumn, tr("Quantity of the item in this document: the count of its markers, "
                                                               "the measured length or area of its markups (with the typical multipliers)"));
    m_treeWidget->setContextMenuPolicy(Qt::CustomContextMenu);
    m_treeWidget->setToolTip(tr("Double click an item to draw it: a count item places a marker by each click, "
                                "a length or an area item starts the measuring tool"));

    m_activeLabel = new QLabel(this);
    m_activeLabel->setObjectName("takeoffActiveItemLabel");
    m_activeLabel->setWordWrap(true);

    m_stopButton = new QToolButton(this);
    m_stopButton->setObjectName("takeoffStopButton");
    m_stopButton->setText(tr("Stop"));
    m_stopButton->setToolTip(tr("Stop drawing the item (Esc)"));
    connect(m_stopButton, &QToolButton::clicked, this, &PDFTakeoffItemsWidget::deactivate);

    auto createButton = [this](const QString& objectName, const QString& text, const QString& toolTip)
    {
        QToolButton* button = new QToolButton(this);
        button->setObjectName(objectName);
        button->setText(text);
        button->setToolTip(toolTip);
        button->setAutoRaise(true);
        return button;
    };

    m_drawButton = createButton("takeoffDrawButton", tr("Draw"), tr("Draw the selected item on the sheet"));
    m_newButton = createButton("takeoffNewButton", tr("New..."), tr("Create a new takeoff item in the selected folder"));
    m_editButton = createButton("takeoffEditButton", tr("Edit..."), tr("Edit the selected item, its markups in the document follow the change"));
    m_removeButton = createButton("takeoffRemoveButton", tr("Remove"), tr("Remove the selected item or folder from the library (markups of the document keep their item)"));
    m_moreButton = createButton("takeoffMoreButton", tr("More"), QString());
    m_moreButton->setPopupMode(QToolButton::InstantPopup);

    m_assignAction = new QAction(QIcon(":/resources/ribbon-takeoff-assign.svg"), tr("Change &Takeoff Item..."), this);
    m_assignAction->setObjectName("actionChangeTakeoffItem");
    m_assignAction->setToolTip(tr("Assign a takeoff item to the selected markups (their name, color and price follow the item)"));
    connect(m_assignAction, &QAction::triggered, this, &PDFTakeoffItemsWidget::changeItemOfSelection);

    QMenu* moreMenu = new QMenu(m_moreButton);
    QAction* newFolderAction = moreMenu->addAction(tr("New Folder..."), this, [this]() { createFolder(getCurrentFolder()); });
    newFolderAction->setObjectName("takeoffNewFolderAction");
    QAction* renameFolderAction = moreMenu->addAction(tr("Rename Folder..."), this, [this]() { renameFolder(getCurrentFolder()); });
    renameFolderAction->setObjectName("takeoffRenameFolderAction");
    moreMenu->addSeparator();
    moreMenu->addAction(m_assignAction);
    QAction* selectMarkupsAction = moreMenu->addAction(tr("Select Markups of Item"), this, [this]() { selectItemMarkups(getCurrentItemId()); });
    selectMarkupsAction->setObjectName("takeoffSelectMarkupsAction");
    QAction* importDocumentAction = moreMenu->addAction(tr("Create Items from Document..."), this, [this]() { importFromDocument(true); });
    importDocumentAction->setObjectName("takeoffImportDocumentAction");
    importDocumentAction->setToolTip(tr("Fixture types, lengths and areas of this document become takeoff items and their markups are linked to them"));
    moreMenu->addSeparator();
    moreMenu->addAction(tr("Import Items..."), this, &PDFTakeoffItemsWidget::importLibrary)->setObjectName("takeoffImportLibraryAction");
    moreMenu->addAction(tr("Export Items..."), this, &PDFTakeoffItemsWidget::exportLibrary)->setObjectName("takeoffExportLibraryAction");
    moreMenu->addAction(tr("Add Example Items"), this, &PDFTakeoffItemsWidget::loadExample)->setObjectName("takeoffExampleAction");
    moreMenu->addSeparator();
    QAction* templatesAction = moreMenu->addAction(tr("Starter Libraries and Templates..."), this, &PDFTakeoffItemsWidget::showTemplates);
    templatesAction->setObjectName("takeoffTemplatesAction");
    templatesAction->setToolTip(tr("Load the site lighting and electrical starter library or one of your job templates into your libraries"));
    QAction* saveTemplateAction = moreMenu->addAction(tr("Save as Template..."), this, &PDFTakeoffItemsWidget::saveAsTemplate);
    saveTemplateAction->setObjectName("takeoffSaveTemplateAction");
    saveTemplateAction->setToolTip(tr("Save the takeoff items of the chosen folders with their assemblies and prices as a job template"));
    m_moreButton->setMenu(moreMenu);

    connect(m_drawButton, &QToolButton::clicked, this, [this]() { activateItem(getCurrentItemId()); });
    connect(m_newButton, &QToolButton::clicked, this, [this]() { newItem(getCurrentFolder()); });
    connect(m_editButton, &QToolButton::clicked, this, [this]() { editItem(getCurrentItemId()); });
    connect(m_removeButton, &QToolButton::clicked, this, [this]()
    {
        const QString itemId = getCurrentItemId();
        if (!itemId.isEmpty())
        {
            removeItem(itemId);
        }
        else if (!getCurrentFolder().isEmpty())
        {
            removeFolder(getCurrentFolder());
        }
    });

    QHBoxLayout* activeLayout = new QHBoxLayout();
    activeLayout->setContentsMargins(0, 0, 0, 0);
    activeLayout->addWidget(m_activeLabel, 1);
    activeLayout->addWidget(m_stopButton);

    // Ways to draw the active length or area item (polygon, rectangle, dynamic fill...)
    m_drawModesWidget = new QWidget(this);
    m_drawModesWidget->setObjectName("takeoffDrawModesWidget");
    QHBoxLayout* drawModesLayout = new QHBoxLayout(m_drawModesWidget);
    drawModesLayout->setContentsMargins(0, 0, 0, 0);
    drawModesLayout->setSpacing(2);
    m_drawModesWidget->setVisible(false);

    // Library without items: the first steps are offered instead of an empty tree
    m_emptyLibraryWidget = new QWidget(this);
    m_emptyLibraryWidget->setObjectName("takeoffEmptyLibraryWidget");
    {
        QVBoxLayout* emptyLayout = new QVBoxLayout(m_emptyLibraryWidget);
        emptyLayout->setContentsMargins(8, 16, 8, 16);
        QLabel* emptyLabel = new QLabel(tr("<b>No takeoff items yet.</b><br>Items are what you count and measure: poles, conduit, trench, paving. "
                                           "Pick one and click on the sheet, the quantities are added up."), m_emptyLibraryWidget);
        emptyLabel->setWordWrap(true);

        // The text is not cut off, when the panel shares its height with another panel
        emptyLabel->setMinimumHeight(5 * emptyLabel->fontMetrics().lineSpacing());
        QPushButton* starterButton = new QPushButton(tr("Load Starter Library..."), m_emptyLibraryWidget);
        starterButton->setObjectName("takeoffEmptyStarterButton");
        starterButton->setToolTip(tr("Site lighting and electrical items with their assemblies and prices, ready to draw"));
        QPushButton* newItemButton = new QPushButton(tr("Create an Item..."), m_emptyLibraryWidget);
        newItemButton->setObjectName("takeoffEmptyNewItemButton");
        QPushButton* exampleButton = new QPushButton(tr("Add Example Items"), m_emptyLibraryWidget);
        exampleButton->setObjectName("takeoffEmptyExampleButton");
        connect(starterButton, &QPushButton::clicked, this, &PDFTakeoffItemsWidget::showTemplates);
        connect(newItemButton, &QPushButton::clicked, this, [this]() { newItem(QString()); });
        connect(exampleButton, &QPushButton::clicked, this, &PDFTakeoffItemsWidget::loadExample);
        emptyLayout->addWidget(emptyLabel);
        emptyLayout->addSpacing(8);
        emptyLayout->addWidget(starterButton);
        emptyLayout->addWidget(newItemButton);
        emptyLayout->addWidget(exampleButton);
        emptyLayout->addStretch(1);
    }
    m_emptyLibraryWidget->setVisible(false);

    QHBoxLayout* buttonsLayout = new QHBoxLayout();
    buttonsLayout->setContentsMargins(0, 0, 0, 0);
    buttonsLayout->addWidget(m_drawButton);
    buttonsLayout->addWidget(m_newButton);
    buttonsLayout->addWidget(m_editButton);
    buttonsLayout->addWidget(m_removeButton);
    buttonsLayout->addStretch(1);
    buttonsLayout->addWidget(m_moreButton);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->addWidget(m_searchEdit);
    layout->addLayout(buttonsLayout);
    layout->addWidget(m_treeWidget, 1);
    layout->addWidget(m_emptyLibraryWidget, 1);
    layout->addLayout(activeLayout);
    layout->addWidget(m_drawModesWidget);

    // Quantities are collected once after a series of changes (each click of a count places a marker)
    m_quantityTimer = new QTimer(this);
    m_quantityTimer->setSingleShot(true);
    m_quantityTimer->setInterval(150);
    connect(m_quantityTimer, &QTimer::timeout, this, &PDFTakeoffItemsWidget::updateQuantities);

    connect(m_searchEdit, &QLineEdit::textChanged, this, &PDFTakeoffItemsWidget::updateTree);
    connect(m_treeWidget, &QTreeWidget::currentItemChanged, this, &PDFTakeoffItemsWidget::updateActions);
    connect(m_treeWidget, &QTreeWidget::itemDoubleClicked, this, &PDFTakeoffItemsWidget::onItemDoubleClicked);
    connect(m_treeWidget, &QTreeWidget::customContextMenuRequested, this, &PDFTakeoffItemsWidget::onTreeContextMenu);

    // Tool placing the markers of the count items
    m_countToolAction = new QAction(tr("Place Takeoff Item"), this);
    m_countToolAction->setObjectName("actionPlaceTakeoffCountItem");
    m_countToolAction->setCheckable(true);
    if (m_programController && m_programController->getPdfWidget())
    {
        m_countTool = new pdf::PDFPlaceMarkupTool(m_programController->getPdfWidget()->getDrawWidgetProxy(), m_programController->getToolManager(), m_countToolAction, this);
        if (m_programController->getToolManager())
        {
            m_programController->getToolManager()->addTool(m_countTool);
        }
        connect(m_countToolAction, &QAction::toggled, this, &PDFTakeoffItemsWidget::onCountToolActionToggled);

        if (pdf::PDFWidgetAnnotationManager* annotationManager = m_programController->getAnnotationManager())
        {
            connect(annotationManager, &pdf::PDFWidgetAnnotationManager::selectionChanged, this, &PDFTakeoffItemsWidget::updateActions);
        }
    }

    reloadLibrary();
    updateTree();
    updateActiveLabel();
    updateActions();

    // Changes of the library in another tab or window are shown here
    QFileSystemWatcher* watcher = new QFileSystemWatcher(this);
    const QString directory = QFileInfo(m_libraryFileName.isEmpty() ? pdf::PDFTakeoffItemLibrary::getDefaultFileName() : m_libraryFileName).absolutePath();
    QDir().mkpath(directory);
    watcher->addPath(directory);
    connect(watcher, &QFileSystemWatcher::directoryChanged, this, &PDFTakeoffItemsWidget::reloadFromFiles);
}

PDFTakeoffItemsWidget::~PDFTakeoffItemsWidget()
{

}

void PDFTakeoffItemsWidget::setDocument(const pdf::PDFModifiedDocument& document)
{
    const bool isNewDocument = m_document != document.getDocument() && (document.hasReset() || !document.getDocument());
    m_document = document.getDocument();

    if (isNewDocument && !document.hasPreserveUndoRedo())
    {
        deactivate();
    }

    updateDocumentItems();
    updateActions();

    // Quantities of the items follow the markups. Collecting the markups of all pages
    // on every edit of a large plan set would slow down the editing while the panel is
    // hidden, so the quantities are collected when it is shown again.
    if (!m_document)
    {
        m_quantityTimer->stop();
        m_quantitiesPending = false;
        if (!m_quantities.empty())
        {
            m_quantities.clear();
            applyQuantities();
        }
    }
    else if (parentWidget() && !isVisible())
    {
        m_quantityTimer->stop();
        m_quantitiesPending = true;
    }
    else
    {
        m_quantityTimer->start();
    }
}

void PDFTakeoffItemsWidget::showEvent(QShowEvent* event)
{
    BaseClass::showEvent(event);

    if (m_quantitiesPending)
    {
        updateQuantities();
    }
}

void PDFTakeoffItemsWidget::updateQuantities()
{
    m_quantityTimer->stop();
    m_quantitiesPending = false;

    std::map<QString, ItemQuantity> quantities;
    for (const pdf::PDFMarkupsListItem& markup : pdf::PDFMarkupsList::collect(m_document))
    {
        if (markup.takeoffItemId.isEmpty())
        {
            continue;
        }

        // Typical multiplier - the markup counts so many times (as in the takeoff summary)
        const int multiplier = std::max(markup.multiplier, 1);
        ItemQuantity& quantity = quantities[markup.takeoffItemId];
        quantity.count += multiplier;
        ++quantity.markupCount;
        quantity.hasMultiplier = quantity.hasMultiplier || multiplier != 1;
        quantity.pages.insert(markup.pageIndex);
        if (markup.hasLength())
        {
            quantity.lengths[markup.lengthUnit] += markup.length * multiplier;
        }
        if (markup.hasArea())
        {
            quantity.areas[markup.areaUnit] += markup.area * multiplier;
        }
    }

    m_quantities = std::move(quantities);
    applyQuantities();
}

const pdf::PDFTakeoffItem* PDFTakeoffItemsWidget::findItem(const QString& itemId) const
{
    if (const pdf::PDFTakeoffItem* item = m_library.findItem(itemId))
    {
        return item;
    }

    auto it = std::find_if(m_documentItems.cbegin(), m_documentItems.cend(), [&itemId](const pdf::PDFTakeoffItem& item) { return item.id == itemId; });
    return it != m_documentItems.cend() ? &*it : nullptr;
}

QString PDFTakeoffItemsWidget::getQuantityText(const QString& itemId) const
{
    auto it = m_quantities.find(itemId);
    if (it == m_quantities.cend())
    {
        return QString();
    }

    const ItemQuantity& quantity = it->second;
    const pdf::PDFTakeoffItem* item = findItem(itemId);
    const pdf::PDFTakeoffItemKind kind = item ? item->kind : pdf::PDFTakeoffItemKind::Count;

    // Markups of a length or an area item without a scale have no measured value, they are counted
    if (kind == pdf::PDFTakeoffItemKind::Length && !quantity.lengths.empty())
    {
        return PDFTakeoffItemsWidgetHelper::formatTotals(quantity.lengths);
    }
    if (kind == pdf::PDFTakeoffItemKind::Area && !quantity.areas.empty())
    {
        return PDFTakeoffItemsWidgetHelper::formatTotals(quantity.areas);
    }
    return QLocale().toString(quantity.count);
}

void PDFTakeoffItemsWidget::applyQuantities()
{
    // Totals of a folder are shown only when all its items with a quantity have the same kind and unit
    struct FolderTotal
    {
        QString unitKey;
        bool isMixed = false;
        pdf::PDFReal total = 0.0;
        QString unit;
    };
    std::map<QTreeWidgetItem*, FolderTotal> folderTotals;

    for (QTreeWidgetItemIterator it(m_treeWidget); *it; ++it)
    {
        QTreeWidgetItem* treeItem = *it;
        const QString itemId = treeItem->data(0, PDFTakeoffItemsWidgetHelper::ItemIdRole).toString();
        treeItem->setTextAlignment(QuantityColumn, Qt::AlignRight | Qt::AlignVCenter);
        if (itemId.isEmpty())
        {
            continue;
        }

        const QString text = getQuantityText(itemId);
        treeItem->setText(QuantityColumn, text);

        auto quantityIt = m_quantities.find(itemId);
        if (quantityIt == m_quantities.cend())
        {
            treeItem->setToolTip(QuantityColumn, tr("No markup of this item in the document"));
            continue;
        }

        const ItemQuantity& quantity = quantityIt->second;
        QStringList toolTip;
        const QString markupsText = quantity.markupCount == 1 ? tr("1 markup") : tr("%1 markups").arg(quantity.markupCount);
        const QString sheetsText = quantity.pages.size() == 1 ? tr("on 1 sheet") : tr("on %1 sheets").arg(quantity.pages.size());
        toolTip << QString("%1 %2").arg(markupsText, sheetsText);
        if (quantity.hasMultiplier)
        {
            toolTip << tr("Count with the typical multipliers: %1").arg(quantity.count);
        }
        if (!quantity.lengths.empty())
        {
            toolTip << tr("Length: %1").arg(PDFTakeoffItemsWidgetHelper::formatTotals(quantity.lengths));
        }
        if (!quantity.areas.empty())
        {
            toolTip << tr("Area: %1").arg(PDFTakeoffItemsWidgetHelper::formatTotals(quantity.areas));
        }
        toolTip << tr("Right click > Select Markups of Item shows them");
        treeItem->setToolTip(QuantityColumn, toolTip.join(QChar('\n')));

        // Folder totals of the same kind and unit
        const pdf::PDFTakeoffItem* item = findItem(itemId);
        const pdf::PDFTakeoffItemKind kind = item ? item->kind : pdf::PDFTakeoffItemKind::Count;
        QString unit;
        pdf::PDFReal value = quantity.count;
        if (kind == pdf::PDFTakeoffItemKind::Length && quantity.lengths.size() == 1)
        {
            unit = quantity.lengths.begin()->first;
            value = quantity.lengths.begin()->second;
        }
        else if (kind == pdf::PDFTakeoffItemKind::Area && quantity.areas.size() == 1)
        {
            unit = quantity.areas.begin()->first;
            value = quantity.areas.begin()->second;
        }
        const bool hasSingleValue = kind == pdf::PDFTakeoffItemKind::Count || !unit.isEmpty();
        const QString unitKey = QString("%1/%2").arg(int(kind)).arg(unit);

        for (QTreeWidgetItem* parent = treeItem->parent(); parent; parent = parent->parent())
        {
            auto [folderIt, isNew] = folderTotals.try_emplace(parent);
            FolderTotal& folderTotal = folderIt->second;
            if (isNew)
            {
                folderTotal.unitKey = unitKey;
                folderTotal.unit = unit;
            }
            folderTotal.isMixed = folderTotal.isMixed || !hasSingleValue || folderTotal.unitKey != unitKey;
            folderTotal.total += value;
        }
    }

    for (QTreeWidgetItemIterator it(m_treeWidget); *it; ++it)
    {
        QTreeWidgetItem* treeItem = *it;
        if (!treeItem->data(0, PDFTakeoffItemsWidgetHelper::ItemIdRole).toString().isEmpty())
        {
            continue;
        }

        auto folderIt = folderTotals.find(treeItem);
        if (folderIt == folderTotals.cend() || folderIt->second.isMixed)
        {
            treeItem->setText(QuantityColumn, QString());
            treeItem->setToolTip(QuantityColumn, folderIt != folderTotals.cend() ? tr("The items of the folder have different kinds or units") : QString());
            continue;
        }

        const FolderTotal& folderTotal = folderIt->second;
        const QString total = PDFTakeoffItemsWidgetHelper::formatQuantity(folderTotal.total, folderTotal.unit);
        treeItem->setText(QuantityColumn, folderTotal.unit.isEmpty() ? total : QString("%1 %2").arg(total, folderTotal.unit));
        treeItem->setToolTip(QuantityColumn, tr("Total of the items of the folder"));
        QFont font = treeItem->font(QuantityColumn);
        font.setBold(true);
        treeItem->setFont(QuantityColumn, font);
    }

    m_treeWidget->resizeColumnToContents(QuantityColumn);
}

void PDFTakeoffItemsWidget::updateDocumentItems()
{
    pdf::PDFTakeoffItemList documentItems;
    for (pdf::PDFTakeoffItem& item : pdf::PDFTakeoffItems::getDocumentItems(m_document))
    {
        if (!m_library.findItem(item.id))
        {
            documentItems.push_back(std::move(item));
        }
    }

    if (documentItems != m_documentItems)
    {
        m_documentItems = std::move(documentItems);
        updateTree();
    }
}

void PDFTakeoffItemsWidget::setMeasureActions(std::vector<QAction*> lengthActions, std::vector<QAction*> areaActions)
{
    for (const std::vector<QAction*>* actions : { &m_lengthActions, &m_areaActions })
    {
        for (QAction* action : *actions)
        {
            disconnect(action, &QAction::toggled, this, &PDFTakeoffItemsWidget::onMeasureActionToggled);
        }
    }

    auto removeNull = [](std::vector<QAction*>& actions) { actions.erase(std::remove(actions.begin(), actions.end(), nullptr), actions.end()); };
    removeNull(lengthActions);
    removeNull(areaActions);
    m_lengthActions = std::move(lengthActions);
    m_areaActions = std::move(areaActions);

    for (const std::vector<QAction*>* actions : { &m_lengthActions, &m_areaActions })
    {
        for (QAction* action : *actions)
        {
            connect(action, &QAction::toggled, this, &PDFTakeoffItemsWidget::onMeasureActionToggled);
        }
    }

    updateDrawModes();
}

const std::vector<QAction*>& PDFTakeoffItemsWidget::getMeasureActions(pdf::PDFTakeoffItemKind kind) const
{
    static const std::vector<QAction*> noActions;
    switch (kind)
    {
        case pdf::PDFTakeoffItemKind::Length:
            return m_lengthActions;
        case pdf::PDFTakeoffItemKind::Area:
            return m_areaActions;
        default:
            return noActions;
    }
}

bool PDFTakeoffItemsWidget::isAnyMeasureActionChecked(pdf::PDFTakeoffItemKind kind) const
{
    const std::vector<QAction*>& actions = getMeasureActions(kind);
    return std::any_of(actions.cbegin(), actions.cend(), [](QAction* action) { return action->isChecked(); });
}

void PDFTakeoffItemsWidget::setLibrary(pdf::PDFTakeoffItemLibrary library)
{
    m_library = std::move(library);
    saveLibrary();

    // Items of the document, which are in the library now, are no longer listed apart
    std::erase_if(m_documentItems, [this](const pdf::PDFTakeoffItem& item) { return m_library.findItem(item.id) != nullptr; });
    updateTree();
    updateActions();
    Q_EMIT libraryChanged();
}

const pdf::PDFTakeoffItem* PDFTakeoffItemsWidget::getActiveItem() const
{
    if (m_activeItemId.isEmpty())
    {
        return nullptr;
    }

    if (const pdf::PDFTakeoffItem* item = m_library.findItem(m_activeItemId))
    {
        return item;
    }

    auto it = std::find_if(m_documentItems.cbegin(), m_documentItems.cend(), [this](const pdf::PDFTakeoffItem& item) { return item.id == m_activeItemId; });
    return it != m_documentItems.cend() ? &*it : nullptr;
}

bool PDFTakeoffItemsWidget::activateItem(const QString& itemId)
{
    const pdf::PDFTakeoffItem* item = m_library.findItem(itemId);
    if (!item)
    {
        auto it = std::find_if(m_documentItems.cbegin(), m_documentItems.cend(), [&itemId](const pdf::PDFTakeoffItem& documentItem) { return documentItem.id == itemId; });
        item = it != m_documentItems.cend() ? &*it : nullptr;
    }

    if (!item || !m_document || !m_programController)
    {
        return false;
    }

    pdf::PDFToolManager* toolManager = m_programController->getToolManager();
    pdf::PDFBoolGuard guard(m_activating);

    switch (item->kind)
    {
        case pdf::PDFTakeoffItemKind::Count:
        {
            if (!m_countTool || !toolManager)
            {
                return false;
            }

            const QString id = item->id;
            auto creator = [this, id](pdf::PDFDocumentBuilder* builder, pdf::PDFObjectReference page, pdf::PDFInteger pageIndex, QPointF center) -> std::vector<pdf::PDFObjectReference>
            {
                const pdf::PDFTakeoffItem* currentItem = m_activeItemId == id ? getActiveItem() : nullptr;
                if (!currentItem)
                {
                    return { };
                }

                int rotation = 0;
                if (const pdf::PDFPage* pdfPage = m_document ? m_document->getCatalog()->getPage(pageIndex) : nullptr)
                {
                    rotation = int(pdf::getPageRotationCombined(pdfPage->getPageRotation(), m_programController->getPdfWidget()->getDrawWidgetProxy()->getPageRotation())) * 90;
                }

                const pdf::PDFObjectReference annotation = pdf::PDFTakeoffItems::createCountMarker(builder, page, center, *currentItem, rotation, pdf::PDFAuthorSettings::getAuthorName());
                return annotation.isValid() ? std::vector<pdf::PDFObjectReference>{ annotation } : std::vector<pdf::PDFObjectReference>();
            };

            const QImage image = PDFTakeoffItemsWidgetHelper::getMarkerImage(*item);
            const QSizeF size(item->markerSize, item->markerSize);
            const QString name = item->name;
            auto previewProvider = [image, size, name](pdf::PDFInteger) -> pdf::PDFPlaceMarkupTool::Preview
            {
                pdf::PDFPlaceMarkupTool::Preview preview;
                preview.name = name;
                preview.image = image;
                preview.size = size;
                return preview;
            };

            m_activeItemId = item->id;
            m_countTool->setRepeatedMarkup(item->name, creator, previewProvider);
            toolManager->setActiveTool(nullptr);
            toolManager->setActiveTool(m_countTool);
            break;
        }

        case pdf::PDFTakeoffItemKind::Length:
        case pdf::PDFTakeoffItemKind::Area:
        {
            const std::vector<QAction*>& actions = getMeasureActions(item->kind);
            QAction* action = !actions.empty() ? actions.front() : nullptr;
            if (!action || !action->isEnabled())
            {
                QMessageBox::information(this, tr("Takeoff Items"), tr("The measuring tools are not available. Turn on the Dimensions plugin in the settings."));
                return false;
            }

            // A tool of the kind already chosen by the user (a rectangle, dynamic fill)
            // stays, otherwise the default tool of the kind starts
            m_activeItemId = item->id;
            if (!isAnyMeasureActionChecked(item->kind))
            {
                action->trigger();
            }
            break;
        }

        default:
            return false;
    }

    updateActiveLabel();
    updateActions();
    Q_EMIT activeItemChanged();
    return true;
}

void PDFTakeoffItemsWidget::deactivate()
{
    if (m_activeItemId.isEmpty())
    {
        return;
    }

    const pdf::PDFTakeoffItem* item = getActiveItem();
    const pdf::PDFTakeoffItemKind kind = item ? item->kind : pdf::PDFTakeoffItemKind::LastKind;
    m_activeItemId.clear();

    {
        // The tool of the item is stopped too
        pdf::PDFBoolGuard guard(m_activating);
        pdf::PDFToolManager* toolManager = m_programController ? m_programController->getToolManager() : nullptr;
        if (kind == pdf::PDFTakeoffItemKind::Count && toolManager && toolManager->getActiveTool() == m_countTool)
        {
            toolManager->setActiveTool(nullptr);
        }
        else
        {
            for (QAction* action : getMeasureActions(kind))
            {
                if (action->isChecked())
                {
                    action->trigger();
                }
            }
        }
    }

    updateActiveLabel();
    updateActions();
    Q_EMIT activeItemChanged();
}

pdf::PDFModifiedDocument PDFTakeoffItemsWidget::filterModifiedDocument(const pdf::PDFDocument* oldDocument, pdf::PDFModifiedDocument document) const
{
    const pdf::PDFTakeoffItem* item = getActiveItem();
    if (!item || item->kind == pdf::PDFTakeoffItemKind::Count || !document.getDocument() || !oldDocument)
    {
        return document;
    }

    pdf::PDFDocumentBuilder builder(document.getDocument());
    if (pdf::PDFTakeoffItems::assignToNewMarkups(&builder, oldDocument, document.getDocument(), *item).empty())
    {
        return document;
    }

    pdf::PDFDocumentPointer pointer(new pdf::PDFDocument(builder.build()));
    return pdf::PDFModifiedDocument(std::move(pointer), document.getOptionalContentActivity(), document.getFlags());
}

int PDFTakeoffItemsWidget::assignItem(const std::vector<pdf::PDFObjectReference>& annotations, const QString& itemId)
{
    const pdf::PDFTakeoffItem* item = m_library.findItem(itemId);
    if (!item)
    {
        auto it = std::find_if(m_documentItems.cbegin(), m_documentItems.cend(), [&itemId](const pdf::PDFTakeoffItem& documentItem) { return documentItem.id == itemId; });
        item = it != m_documentItems.cend() ? &*it : nullptr;
    }

    if (!item || !m_document || annotations.empty())
    {
        return 0;
    }

    const pdf::PDFTakeoffItem itemCopy = *item;
    int count = 0;
    modifyDocument([&](pdf::PDFDocumentBuilder* builder) { count = int(pdf::PDFTakeoffItems::assignItem(builder, m_document, annotations, itemCopy).size()); });
    return count;
}

int PDFTakeoffItemsWidget::clearItem(const std::vector<pdf::PDFObjectReference>& annotations)
{
    if (!m_document || annotations.empty())
    {
        return 0;
    }

    int count = 0;
    modifyDocument([&](pdf::PDFDocumentBuilder* builder) { count = pdf::PDFTakeoffItems::clearItem(builder, m_document, annotations); });
    return count;
}

int PDFTakeoffItemsWidget::setInputs(const std::vector<pdf::PDFObjectReference>& annotations, const pdf::PDFTakeoffPropertyList& inputs)
{
    if (!m_document || annotations.empty() || inputs.empty())
    {
        return 0;
    }

    // The document is not changed, if no markup changes (no empty undo step)
    pdf::PDFDocumentBuilder testBuilder(m_document);
    if (pdf::PDFTakeoffItems::setInputs(&testBuilder, m_document, annotations, inputs) == 0)
    {
        return 0;
    }

    int count = 0;
    modifyDocument([&](pdf::PDFDocumentBuilder* builder) { count = pdf::PDFTakeoffItems::setInputs(builder, m_document, annotations, inputs); });
    return count;
}

bool PDFTakeoffItemsWidget::editInputs(const std::vector<pdf::PDFObjectReference>& annotations)
{
    if (!m_document)
    {
        return false;
    }

    // Markups of the item of the first markup with an item; the properties come from the library, if it has the item
    std::vector<pdf::PDFObjectReference> itemAnnotations;
    std::vector<pdf::PDFTakeoffItemAssignment> assignments;
    for (const pdf::PDFObjectReference& annotation : annotations)
    {
        pdf::PDFTakeoffItemAssignment assignment = pdf::PDFTakeoffItems::getAssignment(m_document, annotation);
        if (!assignment.isValid() || (!assignments.empty() && assignment.id != assignments.front().id))
        {
            continue;
        }
        itemAnnotations.push_back(annotation);
        assignments.push_back(std::move(assignment));
    }

    if (assignments.empty())
    {
        return false;
    }

    pdf::PDFTakeoffPropertyList properties = assignments.front().properties;
    if (const pdf::PDFTakeoffItem* item = m_library.findItem(assignments.front().id))
    {
        properties = item->properties;
    }

    if (properties.empty())
    {
        QMessageBox::information(this, tr("Takeoff Inputs"), tr("The takeoff item %1 has no properties. Add them in the takeoff item (Edit Item).").arg(assignments.front().name));
        return false;
    }

    // Own values shared by all markups, the other ones are shown as different
    auto getInput = [](const pdf::PDFTakeoffItemAssignment& assignment, const QString& name)
    {
        const QString key = name.simplified().toCaseFolded();
        for (const pdf::PDFTakeoffProperty& input : assignment.inputs)
        {
            if (input.name.simplified().toCaseFolded() == key)
            {
                return input.value;
            }
        }
        return QString();
    };

    pdf::PDFTakeoffPropertyList inputs;
    QStringList differentNames;
    for (const pdf::PDFTakeoffProperty& property : properties)
    {
        const QString value = getInput(assignments.front(), property.name);
        const bool same = std::all_of(assignments.cbegin(), assignments.cend(), [&](const pdf::PDFTakeoffItemAssignment& assignment) { return getInput(assignment, property.name) == value; });
        if (!same)
        {
            differentNames << property.name;
        }
        else if (!value.isEmpty())
        {
            pdf::PDFTakeoffProperty input;
            input.name = property.name;
            input.value = value;
            inputs.push_back(std::move(input));
        }
    }

    PDFTakeoffInputsDialog dialog(assignments.front().name, properties, inputs, differentNames, int(itemAnnotations.size()), this);
    if (dialog.exec() != QDialog::Accepted)
    {
        return false;
    }

    const int count = setInputs(itemAnnotations, dialog.getChangedInputs());
    if (count > 0)
    {
        Q_EMIT statusMessageRequested(tr("Takeoff inputs changed in %n markup(s).", nullptr, count), 4000);
    }
    return true;
}

void PDFTakeoffItemsWidget::changeItemOfSelection()
{
    const std::vector<pdf::PDFObjectReference> annotations = getSelectedAnnotations();
    if (!m_document || annotations.empty())
    {
        return;
    }

    if (m_library.items.empty())
    {
        QMessageBox::information(this, tr("Change Takeoff Item"), tr("The library has no takeoff items. Create them in the Takeoff Items panel first."));
        return;
    }

    // The item of the first selected markup is preselected
    QString selectedItemId = getCurrentItemId();
    for (const pdf::PDFObjectReference& annotation : annotations)
    {
        const pdf::PDFTakeoffItemAssignment assignment = pdf::PDFTakeoffItems::getAssignment(m_document, annotation);
        if (assignment.isValid())
        {
            selectedItemId = assignment.id;
            break;
        }
    }

    PDFTakeoffItemPickDialog dialog(m_library, selectedItemId, this);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    const QString itemId = dialog.getItemId();
    const int count = assignItem(annotations, itemId);
    const pdf::PDFTakeoffItem* item = m_library.findItem(itemId);
    if (count == 0 && item)
    {
        QMessageBox::information(this, tr("Change Takeoff Item"), tr("None of the selected markups can be a %1 item (%2).")
                                 .arg(pdf::PDFTakeoffItems::getKindName(item->kind).toLower(), item->name));
    }
    else if (count < int(annotations.size()))
    {
        Q_EMIT statusMessageRequested(tr("Takeoff item %1 assigned to %2 of %3 markups, the others are of another kind.").arg(item ? item->name : QString()).arg(count).arg(annotations.size()), 5000);
    }
}

int PDFTakeoffItemsWidget::importFromDocument(bool ask)
{
    if (!m_document)
    {
        return 0;
    }

    const pdf::PDFMarkupsListItems markups = pdf::PDFMarkupsList::collect(m_document);
    const pdf::PDFEstimateLibrary estimateLibrary = loadEstimateLibrary();
    const pdf::PDFTakeoffItemList newItems = pdf::PDFTakeoffItems::createItemsFromMarkups(markups, m_library, &estimateLibrary, tr("From Document"));
    const pdf::PDFTakeoffItemList documentItems = m_documentItems;

    if (newItems.empty() && documentItems.empty())
    {
        if (ask)
        {
            QMessageBox::information(this, tr("Create Items from Document"), tr("The takeoff of the document has no counts, lengths or areas without a takeoff item."));
        }
        return 0;
    }

    if (ask)
    {
        QStringList names;
        for (const pdf::PDFTakeoffItem& item : newItems)
        {
            names << QString("%1 (%2)").arg(item.name, pdf::PDFTakeoffItems::getKindName(item.kind).toLower());
        }
        for (const pdf::PDFTakeoffItem& item : documentItems)
        {
            names << item.getPath();
        }

        const int shownCount = 20;
        QString list = names.mid(0, shownCount).join(QChar('\n'));
        if (names.size() > shownCount)
        {
            list += QString("\n") + tr("... and %1 more").arg(names.size() - shownCount);
        }

        if (QMessageBox::question(this, tr("Create Items from Document"),
                                  tr("Add %1 takeoff items to the library and link the markups of the document to them?\n\n%2").arg(names.size()).arg(list)) != QMessageBox::Yes)
        {
            return 0;
        }
    }

    pdf::PDFTakeoffItemLibrary library = loadCurrentLibrary();
    int count = library.merge(newItems);
    count += library.merge(documentItems);
    setLibrary(std::move(library));

    if (!newItems.empty())
    {
        modifyDocument([&](pdf::PDFDocumentBuilder* builder)
        {
            for (const pdf::PDFTakeoffItem& item : newItems)
            {
                // Markups keep their own colors, the item has the color of the first one
                pdf::PDFTakeoffItems::assignItem(builder, m_document, pdf::PDFTakeoffItems::findMarkupsOfLabel(markups, item), item, false);
            }
        });
    }

    return count;
}

QString PDFTakeoffItemsWidget::newItem(const QString& folder)
{
    pdf::PDFTakeoffItem item;
    item.id = pdf::PDFEstimateLibrary::createId();
    item.folder = folder;

    // A new item gets another color than the last one
    static const QColor colors[] = { QColor(220, 30, 30), QColor(30, 90, 220), QColor(0, 150, 70), QColor(230, 120, 0), QColor(140, 60, 180), QColor(0, 150, 170) };
    item.color = colors[m_library.items.size() % std::size(colors)];

    PDFTakeoffItemDialog dialog(item, m_library.getAllFolders(), loadEstimateLibrary(), true, this);
    if (dialog.exec() != QDialog::Accepted)
    {
        return QString();
    }

    item = dialog.getItem();
    pdf::PDFTakeoffItemLibrary library = loadCurrentLibrary();
    library.setItem(item);
    setLibrary(std::move(library));
    setCurrentItemId(item.id);
    return item.id;
}

bool PDFTakeoffItemsWidget::editItem(const QString& itemId)
{
    const pdf::PDFTakeoffItem* item = m_library.findItem(itemId);
    if (!item)
    {
        return false;
    }

    // The library can be reloaded from the file while the dialog is open, keep a copy
    const pdf::PDFTakeoffItem originalItem = *item;
    PDFTakeoffItemDialog dialog(originalItem, m_library.getAllFolders(), loadEstimateLibrary(), !isItemUsed(itemId), this);
    if (dialog.exec() != QDialog::Accepted)
    {
        return false;
    }

    const pdf::PDFTakeoffItem newItem = dialog.getItem();
    if (newItem == originalItem)
    {
        return false;
    }

    updateItem(newItem);
    return true;
}

void PDFTakeoffItemsWidget::updateItem(const pdf::PDFTakeoffItem& item)
{
    pdf::PDFTakeoffItemLibrary library = loadCurrentLibrary();
    library.setItem(item);
    setLibrary(std::move(library));
    setCurrentItemId(item.id);

    // Markups of the item get its new name, style and assembly (one step of the undo)
    if (isItemUsed(item.id))
    {
        modifyDocument([&](pdf::PDFDocumentBuilder* builder) { pdf::PDFTakeoffItems::updateItemMarkups(builder, m_document, item); });
    }

    if (m_activeItemId == item.id && item.kind == pdf::PDFTakeoffItemKind::Count)
    {
        // The preview of the marker follows the item
        activateItem(item.id);
    }
}

void PDFTakeoffItemsWidget::removeItem(const QString& itemId)
{
    const pdf::PDFTakeoffItem* item = m_library.findItem(itemId);
    if (!item)
    {
        return;
    }

    if (m_activeItemId == itemId)
    {
        deactivate();
    }

    pdf::PDFTakeoffItemLibrary library = loadCurrentLibrary();
    library.removeItem(itemId);
    setLibrary(std::move(library));

    // The markups of the document keep the item, it is listed among the items of the document
    updateDocumentItems();
}

int PDFTakeoffItemsWidget::selectItemMarkups(const QString& itemId)
{
    pdf::PDFWidgetAnnotationManager* annotationManager = m_programController ? m_programController->getAnnotationManager() : nullptr;
    if (!annotationManager || !m_document || itemId.isEmpty())
    {
        return 0;
    }

    const std::vector<pdf::PDFObjectReference> annotations = pdf::PDFTakeoffItems::getItemAnnotations(m_document, itemId);
    annotationManager->setSelectedAnnotations(annotations);
    Q_EMIT statusMessageRequested(tr("%1 markups of the item selected.").arg(annotations.size()), 4000);
    return int(annotations.size());
}

void PDFTakeoffItemsWidget::fillContextMenu(QMenu* menu, const std::vector<pdf::PDFObjectReference>& annotations)
{
    if (!m_document || annotations.empty())
    {
        return;
    }

    bool hasMarkup = false;
    QString itemId;
    for (const pdf::PDFObjectReference& annotation : annotations)
    {
        hasMarkup = hasMarkup || pdf::PDFMarkupsList::getMarkupKind(&m_document->getStorage(), annotation) != pdf::PDFMarkupKind::Other;
        const pdf::PDFTakeoffItemAssignment assignment = pdf::PDFTakeoffItems::getAssignment(m_document, annotation);
        if (assignment.isValid() && itemId.isEmpty())
        {
            itemId = assignment.id;
        }
    }

    if (!hasMarkup)
    {
        return;
    }

    menu->addSeparator();
    QAction* changeAction = menu->addAction(m_assignAction->icon(), tr("Takeoff Item..."), this, [this, annotations]()
    {
        // The selection is the clicked markups, also when the menu comes from the markups list
        if (pdf::PDFWidgetAnnotationManager* annotationManager = m_programController ? m_programController->getAnnotationManager() : nullptr)
        {
            annotationManager->setSelectedAnnotations(annotations);
        }
        changeItemOfSelection();
    });
    changeAction->setObjectName("contextChangeTakeoffItemAction");
    changeAction->setEnabled(!m_library.items.empty());

    if (!itemId.isEmpty())
    {
        QAction* inputsAction = menu->addAction(tr("Takeoff Inputs..."), this, [this, annotations]() { editInputs(annotations); });
        inputsAction->setObjectName("contextTakeoffInputsAction");

        QAction* removeAction = menu->addAction(tr("Remove from Takeoff Item"), this, [this, annotations]() { clearItem(annotations); });
        removeAction->setObjectName("contextClearTakeoffItemAction");

        if (m_library.findItem(itemId))
        {
            QAction* drawAction = menu->addAction(tr("Draw More of This Item"), this, [this, itemId]() { activateItem(itemId); });
            drawAction->setObjectName("contextDrawTakeoffItemAction");
        }
    }
}

QString PDFTakeoffItemsWidget::getCurrentItemId() const
{
    QTreeWidgetItem* item = m_treeWidget->currentItem();
    return item ? item->data(0, PDFTakeoffItemsWidgetHelper::ItemIdRole).toString() : QString();
}

void PDFTakeoffItemsWidget::setCurrentItemId(const QString& itemId)
{
    if (QTreeWidgetItem* item = PDFTakeoffItemsWidgetHelper::findTreeItem(m_treeWidget, itemId))
    {
        m_treeWidget->setCurrentItem(item);
    }
}

void PDFTakeoffItemsWidget::reloadLibrary()
{
    m_library = pdf::PDFTakeoffItemLibrary::load(m_libraryFileName, &m_isLibraryFileValid);
}

pdf::PDFTakeoffItemLibrary PDFTakeoffItemsWidget::loadCurrentLibrary()
{
    // Each tab of the editor has its own panel, all of them share the file, so a change
    // starts from the current content of the file and never overwrites a change of another tab
    bool ok = false;
    pdf::PDFTakeoffItemLibrary library = pdf::PDFTakeoffItemLibrary::load(m_libraryFileName, &ok);
    if (!ok)
    {
        // A damaged file (edited by hand, cut by a synchronization) is not taken as an empty library
        m_isLibraryFileValid = false;
        return m_library;
    }

    m_isLibraryFileValid = true;
    if (library != m_library)
    {
        m_library = library;
    }
    return library;
}

void PDFTakeoffItemsWidget::reloadFromFiles()
{
    bool ok = false;
    pdf::PDFTakeoffItemLibrary library = pdf::PDFTakeoffItemLibrary::load(m_libraryFileName, &ok);
    m_isLibraryFileValid = ok;
    if (ok && library != m_library)
    {
        m_library = std::move(library);
        std::erase_if(m_documentItems, [this](const pdf::PDFTakeoffItem& item) { return m_library.findItem(item.id) != nullptr; });
        updateDocumentItems();
        updateTree();
        Q_EMIT libraryChanged();
    }
}

void PDFTakeoffItemsWidget::saveLibrary()
{
    const QString fileName = m_libraryFileName.isEmpty() ? pdf::PDFTakeoffItemLibrary::getDefaultFileName() : m_libraryFileName;
    if (!m_isLibraryFileValid && QFile::exists(fileName))
    {
        // Keep the damaged file next to the new one, so the items in it can be restored by hand
        const QString backupFileName = fileName + QStringLiteral(".bak");
        QFile::remove(backupFileName);
        QFile::copy(fileName, backupFileName);
        m_isLibraryFileValid = true;
    }

    if (!pdf::PDFTakeoffItemLibrary::save(m_library, m_libraryFileName))
    {
        QMessageBox::warning(this, tr("Takeoff Items"), tr("The takeoff items can't be saved."));
    }
}

void PDFTakeoffItemsWidget::updateTree()
{
    const QString currentId = getCurrentItemId();
    const QString currentFolder = getCurrentFolder();
    const pdf::PDFEstimateLibrary estimateLibrary = loadEstimateLibrary();

    PDFTakeoffItemsWidgetHelper::fillTree(m_treeWidget, m_library, m_searchEdit->text(), m_documentItems, &estimateLibrary);
    applyQuantities();

    const bool isLibraryEmpty = m_library.items.empty() && m_documentItems.empty() && m_searchEdit->text().isEmpty();
    m_treeWidget->setVisible(!isLibraryEmpty);
    m_emptyLibraryWidget->setVisible(isLibraryEmpty);

    QTreeWidgetItem* current = PDFTakeoffItemsWidgetHelper::findTreeItem(m_treeWidget, currentId);
    if (!current && !currentFolder.isEmpty())
    {
        for (QTreeWidgetItemIterator it(m_treeWidget); *it; ++it)
        {
            if ((*it)->data(0, PDFTakeoffItemsWidgetHelper::ItemIdRole).toString().isEmpty() && (*it)->data(0, PDFTakeoffItemsWidgetHelper::FolderRole).toString() == currentFolder)
            {
                current = *it;
                break;
            }
        }
    }

    if (current)
    {
        m_treeWidget->setCurrentItem(current);
    }

    updateActions();
}

void PDFTakeoffItemsWidget::updateActions()
{
    const QString itemId = getCurrentItemId();
    const bool isLibraryItem = m_library.findItem(itemId) != nullptr;
    const bool hasDocument = m_document != nullptr;

    m_drawButton->setEnabled(hasDocument && !itemId.isEmpty());
    m_editButton->setEnabled(isLibraryItem);
    m_removeButton->setEnabled(isLibraryItem || (itemId.isEmpty() && !getCurrentFolder().isEmpty()));

    pdf::PDFWidgetAnnotationManager* annotationManager = m_programController ? m_programController->getAnnotationManager() : nullptr;
    const bool hasSelection = annotationManager && !annotationManager->getSelectedAnnotations().empty();
    m_assignAction->setEnabled(hasDocument && hasSelection);
}

void PDFTakeoffItemsWidget::updateActiveLabel()
{
    const pdf::PDFTakeoffItem* item = getActiveItem();
    if (!item)
    {
        m_activeLabel->setText(tr("Pick an item, then draw it on the sheet."));
        m_stopButton->setVisible(false);
        updateDrawModes();
        return;
    }

    QString hint;
    switch (item->kind)
    {
        case pdf::PDFTakeoffItemKind::Count:
            hint = tr("each click places a marker");
            break;
        case pdf::PDFTakeoffItemKind::Length:
            hint = tr("measured lengths belong to it");
            break;
        default:
            hint = tr("measured areas belong to it");
            break;
    }

    m_activeLabel->setText(tr("<b>Drawing %1</b> - %2").arg(item->name.toHtmlEscaped(), hint));
    m_stopButton->setVisible(true);
    updateDrawModes();
}

void PDFTakeoffItemsWidget::updateDrawModes()
{
    const pdf::PDFTakeoffItem* item = getActiveItem();
    const std::vector<QAction*>& actions = item ? getMeasureActions(item->kind) : getMeasureActions(pdf::PDFTakeoffItemKind::LastKind);

    // Buttons of the actions of the kind; an action shows its checked state itself
    QLayout* layout = m_drawModesWidget->layout();
    while (QLayoutItem* layoutItem = layout->takeAt(0))
    {
        if (QWidget* widget = layoutItem->widget())
        {
            // The button may be just handling its click
            widget->hide();
            widget->setParent(nullptr);
            widget->deleteLater();
        }
        delete layoutItem;
    }

    if (actions.size() < 2)
    {
        m_drawModesWidget->setVisible(false);
        return;
    }

    QLabel* label = new QLabel(tr("Draw as:"), m_drawModesWidget);
    layout->addWidget(label);
    for (QAction* action : actions)
    {
        QToolButton* button = new QToolButton(m_drawModesWidget);
        button->setObjectName(QString("takeoffDrawMode_%1").arg(action->objectName()));
        button->setDefaultAction(action);
        button->setAutoRaise(true);
        button->setToolButtonStyle(action->icon().isNull() ? Qt::ToolButtonTextOnly : Qt::ToolButtonIconOnly);
        layout->addWidget(button);
    }
    static_cast<QHBoxLayout*>(layout)->addStretch(1);
    m_drawModesWidget->setVisible(true);
}

void PDFTakeoffItemsWidget::onTreeContextMenu(const QPoint& pos)
{
    QTreeWidgetItem* treeItem = m_treeWidget->itemAt(pos);
    if (treeItem)
    {
        m_treeWidget->setCurrentItem(treeItem);
    }

    const QString itemId = getCurrentItemId();
    const QString folder = getCurrentFolder();
    const bool isLibraryItem = m_library.findItem(itemId) != nullptr;

    QMenu menu(this);
    if (!itemId.isEmpty())
    {
        menu.addAction(tr("Draw"), this, [this, itemId]() { activateItem(itemId); })->setEnabled(m_document != nullptr);
        if (isLibraryItem)
        {
            menu.addAction(tr("Edit..."), this, [this, itemId]() { editItem(itemId); });
        }
        menu.addAction(tr("Select Markups of Item"), this, [this, itemId]() { selectItemMarkups(itemId); })->setEnabled(m_document != nullptr);
        menu.addAction(m_assignAction);
        if (isLibraryItem)
        {
            menu.addSeparator();
            menu.addAction(tr("Remove"), this, [this, itemId]() { removeItem(itemId); });
        }
        else
        {
            menu.addAction(tr("Add to Library"), this, [this, itemId]()
            {
                auto it = std::find_if(m_documentItems.cbegin(), m_documentItems.cend(), [&itemId](const pdf::PDFTakeoffItem& item) { return item.id == itemId; });
                if (it != m_documentItems.cend())
                {
                    pdf::PDFTakeoffItemLibrary library = loadCurrentLibrary();
                    library.setItem(*it);
                    setLibrary(std::move(library));
                    setCurrentItemId(itemId);
                }
            });
        }
    }
    else
    {
        menu.addAction(tr("New Item..."), this, [this, folder]() { newItem(folder); });
        menu.addAction(tr("New Folder..."), this, [this, folder]() { createFolder(folder); });
        if (!folder.isEmpty())
        {
            menu.addAction(tr("Rename Folder..."), this, [this, folder]() { renameFolder(folder); });
            menu.addAction(tr("Remove Folder"), this, [this, folder]() { removeFolder(folder); });
        }
    }

    menu.exec(m_treeWidget->viewport()->mapToGlobal(pos));
}

void PDFTakeoffItemsWidget::onItemDoubleClicked(QTreeWidgetItem* item, int column)
{
    Q_UNUSED(column);

    const QString itemId = item ? item->data(0, PDFTakeoffItemsWidgetHelper::ItemIdRole).toString() : QString();
    if (!itemId.isEmpty())
    {
        activateItem(itemId);
    }
}

void PDFTakeoffItemsWidget::onMeasureActionToggled(bool checked)
{
    if (checked || m_activating || m_activeItemId.isEmpty())
    {
        return;
    }

    // The measuring tool of the active item was stopped (Esc, another tool). The item
    // stays active, when the user switched to another way of drawing it (a rectangle
    // area instead of a polygon) - the new action is checked before the old one is
    // unchecked by the tool manager.
    const pdf::PDFTakeoffItem* item = getActiveItem();
    QAction* action = qobject_cast<QAction*>(sender());
    if (item && action)
    {
        const std::vector<QAction*>& actions = getMeasureActions(item->kind);
        if (std::find(actions.cbegin(), actions.cend(), action) != actions.cend() && !isAnyMeasureActionChecked(item->kind))
        {
            deactivate();
        }
    }
}

void PDFTakeoffItemsWidget::onCountToolActionToggled(bool checked)
{
    if (checked || m_activating || m_activeItemId.isEmpty())
    {
        return;
    }

    const pdf::PDFTakeoffItem* item = getActiveItem();
    if (item && item->kind == pdf::PDFTakeoffItemKind::Count)
    {
        deactivate();
    }
}

void PDFTakeoffItemsWidget::createFolder(const QString& parentFolder)
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("New Folder"), parentFolder.isEmpty() ? tr("Name of the folder:") : tr("Name of the folder in %1:").arg(parentFolder),
                                               QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || name.isEmpty())
    {
        return;
    }

    const QString folder = pdf::PDFTakeoffItemLibrary::normalizeFolder(parentFolder.isEmpty() ? name : QString("%1/%2").arg(parentFolder, name));
    pdf::PDFTakeoffItemLibrary library = loadCurrentLibrary();
    if (!library.folders.contains(folder))
    {
        library.folders << folder;
    }
    setLibrary(std::move(library));
}

void PDFTakeoffItemsWidget::renameFolder(const QString& folder)
{
    if (folder.isEmpty())
    {
        return;
    }

    bool ok = false;
    const QString newFolder = QInputDialog::getText(this, tr("Rename Folder"), tr("Folder (subfolders separated by a slash):"), QLineEdit::Normal, folder, &ok).trimmed();
    if (!ok || pdf::PDFTakeoffItemLibrary::normalizeFolder(newFolder).isEmpty())
    {
        return;
    }

    pdf::PDFTakeoffItemLibrary library = loadCurrentLibrary();
    library.renameFolder(folder, newFolder);
    setLibrary(std::move(library));
}

void PDFTakeoffItemsWidget::removeFolder(const QString& folder)
{
    if (folder.isEmpty())
    {
        return;
    }

    int itemCount = 0;
    for (const pdf::PDFTakeoffItem& item : m_library.items)
    {
        if (item.folder == folder || item.folder.startsWith(folder + QChar('/')))
        {
            ++itemCount;
        }
    }

    if (itemCount > 0 && QMessageBox::question(this, tr("Remove Folder"), tr("Remove the folder %1 with its %2 items from the library? Markups of the documents keep their items.").arg(folder).arg(itemCount)) != QMessageBox::Yes)
    {
        return;
    }

    pdf::PDFTakeoffItemLibrary library = loadCurrentLibrary();
    library.removeFolder(folder);
    setLibrary(std::move(library));
}

void PDFTakeoffItemsWidget::importLibrary()
{
    const QString fileName = QFileDialog::getOpenFileName(this, tr("Import Takeoff Items"), QString(),
                                                          tr("Takeoff items and spreadsheets (*.json *.xlsx *.csv *.txt);;Takeoff items (*.json);;Excel workbooks (*.xlsx);;CSV files (*.csv *.txt)"));
    if (fileName.isEmpty())
    {
        return;
    }

    QString message;
    if (!importLibraryFile(fileName, &message))
    {
        QMessageBox::warning(this, tr("Import Takeoff Items"), message);
        return;
    }
    QMessageBox::information(this, tr("Import Takeoff Items"), message);
}

bool PDFTakeoffItemsWidget::importLibraryFile(const QString& fileName, QString* message)
{
    pdf::PDFTakeoffItemLibrary importedLibrary;
    pdf::PDFTakeoffTableInfo tableInfo;
    int skippedRows = 0;
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    if (suffix == QLatin1String("json"))
    {
        QFile file(fileName);
        bool ok = false;
        if (file.open(QFile::ReadOnly))
        {
            importedLibrary = pdf::PDFTakeoffItemLibrary::fromJson(file.readAll(), &ok);
        }

        if (!ok)
        {
            *message = tr("The file %1 is not a file of takeoff items.").arg(QFileInfo(fileName).fileName());
            return false;
        }
    }
    else
    {
        // Spreadsheet: the first sheet with a column of the names of the items
        std::vector<pdf::PDFPriceListSheet> sheets;
        QString errorMessage;
        if (!pdf::PDFPriceListImport::readFile(fileName, sheets, &errorMessage))
        {
            *message = errorMessage.isEmpty() ? tr("The file %1 can't be read.").arg(QFileInfo(fileName).fileName()) : errorMessage;
            return false;
        }

        const pdf::PDFEstimateLibrary estimateLibrary = loadEstimateLibrary();
        for (const pdf::PDFPriceListSheet& sheet : sheets)
        {
            // Formats of the cells: 8% typed into Excel is the number 0.08, 6/12 a date
            tableInfo = pdf::PDFTakeoffTableInfo();
            tableInfo.percentCells = sheet.percentCells;
            tableInfo.dateCells = sheet.dateCells;
            importedLibrary = pdf::PDFTakeoffItemLibrary::fromTable(sheet.rows, &estimateLibrary, &errorMessage, &skippedRows, &tableInfo);
            if (!importedLibrary.items.empty())
            {
                break;
            }
        }

        if (importedLibrary.items.empty())
        {
            *message = tr("No takeoff items were found in %1. %2").arg(QFileInfo(fileName).fileName(), errorMessage);
            return false;
        }
    }

    pdf::PDFTakeoffItemLibrary library = loadCurrentLibrary();
    pdf::PDFTakeoffItemList updatedItems;
    int count = 0;
    int updatedCount = 0;
    if (suffix == QLatin1String("json"))
    {
        count = library.merge(importedLibrary.items);
    }
    else
    {
        // Rows of a spreadsheet update the items of the same folder and name
        // (the table was edited in Excel), other items are added. Only the values
        // the table has are changed.
        for (size_t i = 0; i < importedLibrary.items.size(); ++i)
        {
            const pdf::PDFTakeoffItem& item = importedLibrary.items[i];
            const QString path = item.getPath().toCaseFolded();
            auto it = std::find_if(library.items.cbegin(), library.items.cend(), [&path, &item](const pdf::PDFTakeoffItem& existingItem)
            {
                return existingItem.id == item.id || existingItem.getPath().toCaseFolded() == path;
            });

            if (it == library.items.cend())
            {
                library.setItem(item);
                ++count;
                continue;
            }

            pdf::PDFTakeoffItem updatedItem = *it;
            const pdf::PDFTakeoffTableInfo::ItemFields fields = i < tableInfo.items.size() ? tableInfo.items[i] : pdf::PDFTakeoffTableInfo::ItemFields();
            if (pdf::PDFTakeoffItemLibrary::updateItemFromTable(updatedItem, item, fields, isItemUsed(updatedItem.id), &tableInfo.notes))
            {
                ++updatedCount;
                library.setItem(updatedItem);
                updatedItems.push_back(std::move(updatedItem));
            }
        }
    }

    for (const QString& folder : std::as_const(importedLibrary.folders))
    {
        if (!library.folders.contains(folder))
        {
            library.folders << folder;
        }
    }
    setLibrary(std::move(library));

    // Markups of the updated items get their new names, styles and properties as after
    // Edit Item, so the takeoff follows the library (one step of the undo)
    std::erase_if(updatedItems, [this](const pdf::PDFTakeoffItem& item) { return !isItemUsed(item.id); });
    if (!updatedItems.empty())
    {
        modifyDocument([&](pdf::PDFDocumentBuilder* builder)
        {
            for (const pdf::PDFTakeoffItem& item : updatedItems)
            {
                pdf::PDFTakeoffItems::updateItemMarkups(builder, m_document, item);
            }
        });
    }

    const pdf::PDFTakeoffItem* activeItem = m_library.findItem(m_activeItemId);
    if (activeItem && activeItem->kind == pdf::PDFTakeoffItemKind::Count &&
        std::any_of(updatedItems.cbegin(), updatedItems.cend(), [activeItem](const pdf::PDFTakeoffItem& item) { return item.id == activeItem->id; }))
    {
        // The preview of the marker follows the item
        activateItem(activeItem->id);
    }

    *message = tr("%1 takeoff items imported.").arg(count);
    if (updatedCount > 0)
    {
        *message += QChar(' ') + tr("%1 takeoff items updated.").arg(updatedCount);
    }
    if (skippedRows > 0)
    {
        *message += QChar(' ') + tr("%1 rows without a name or repeating an item were skipped.").arg(skippedRows);
    }

    // What was not imported and why (the first notes, a table can have many rows)
    const qsizetype maximalNoteCount = 8;
    for (qsizetype i = 0; i < tableInfo.notes.size() && i < maximalNoteCount; ++i)
    {
        *message += QChar('\n') + tableInfo.notes[i];
    }
    if (tableInfo.notes.size() > maximalNoteCount)
    {
        *message += QChar('\n') + tr("%1 more values were not imported.").arg(tableInfo.notes.size() - maximalNoteCount);
    }
    return true;
}

void PDFTakeoffItemsWidget::exportLibrary()
{
    QString selectedFilter;
    QString fileName = QFileDialog::getSaveFileName(this, tr("Export Takeoff Items"), tr("takeoff-items.json"),
                                                    tr("Takeoff items (*.json);;Excel workbook (*.xlsx);;CSV file (*.csv)"), &selectedFilter);
    if (fileName.isEmpty())
    {
        return;
    }

    QString errorMessage;
    if (!exportLibraryFile(fileName, &errorMessage))
    {
        QMessageBox::warning(this, tr("Export Takeoff Items"), errorMessage);
    }
}

bool PDFTakeoffItemsWidget::exportLibraryFile(const QString& fileName, QString* errorMessage) const
{
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    bool ok = false;
    if (suffix == QLatin1String("xlsx") || suffix == QLatin1String("csv"))
    {
        const pdf::PDFEstimateLibrary estimateLibrary = loadEstimateLibrary();
        const std::vector<QStringList> table = m_library.toTable(&estimateLibrary);
        if (suffix == QLatin1String("csv"))
        {
            QFile file(fileName);
            if (file.open(QFile::WriteOnly | QFile::Truncate))
            {
                const QByteArray data = QByteArray("\xEF\xBB\xBF") + pdf::PDFMarkupsList::createCsv(table).toUtf8();
                ok = file.write(data) == data.size();
                file.close();
            }
        }
        else
        {
            std::vector<pdf::PDFXlsxWorkbook::Row> rows;
            std::vector<int> columnWidths;
            for (size_t i = 0; i < table.size(); ++i)
            {
                pdf::PDFXlsxWorkbook::Row row;
                for (int column = 0; column < table[i].size(); ++column)
                {
                    const QString& text = table[i][column];
                    if (size_t(column) >= columnWidths.size())
                    {
                        columnWidths.push_back(10);
                    }
                    columnWidths[column] = std::clamp(int(text.size()) + 2, columnWidths[column], 50);

                    // Codes such as 007 or 2E1 stay texts, prices and percents too, because
                    // Excel would return other values of the item, when it is imported
                    bool isNumber = false;
                    double value = text.toDouble(&isNumber);
                    isNumber = isNumber && pdf::PDFTableExport::parseNumber(text, &value, nullptr);
                    if (i == 0)
                    {
                        row.push_back(pdf::PDFXlsxWorkbook::Cell::createText(text, pdf::PDFXlsxWorkbook::StyleBold));
                    }
                    else if (isNumber)
                    {
                        row.push_back(pdf::PDFXlsxWorkbook::Cell::createNumber(value));
                    }
                    else
                    {
                        row.push_back(pdf::PDFXlsxWorkbook::Cell::createText(text));
                    }
                }
                rows.push_back(std::move(row));
            }

            pdf::PDFXlsxWorkbook workbook;
            workbook.addSheet(tr("Takeoff Items"), std::move(rows), std::move(columnWidths), 1);
            QString writeError;
            ok = workbook.writeFile(fileName, false, &writeError);
        }
    }
    else
    {
        ok = pdf::PDFTakeoffItemLibrary::save(m_library, fileName);
    }

    if (!ok && errorMessage)
    {
        *errorMessage = tr("The file %1 can't be written.").arg(QFileInfo(fileName).fileName());
    }
    return ok;
}

void PDFTakeoffItemsWidget::loadExample()
{
    const pdf::PDFEstimateLibrary estimateLibrary = loadEstimateLibrary();
    pdf::PDFTakeoffItemLibrary library = loadCurrentLibrary();
    for (const pdf::PDFTakeoffItem& item : pdf::PDFTakeoffItemLibrary::createExample(&estimateLibrary).items)
    {
        // Examples already in the library are not added again
        const pdf::PDFTakeoffItem* existingItem = library.findItemByName(item.name);
        if (!existingItem || existingItem->kind != item.kind)
        {
            library.setItem(item);
        }
    }
    setLibrary(std::move(library));
}

QString PDFTakeoffItemsWidget::getCurrentFolder() const
{
    QTreeWidgetItem* item = m_treeWidget->currentItem();
    return item ? item->data(0, PDFTakeoffItemsWidgetHelper::FolderRole).toString() : QString();
}

QString PDFTakeoffItemsWidget::getTemplateDirectory() const
{
    if (m_libraryFileName.isEmpty())
    {
        return pdf::PDFTakeoffTemplateManager::getUserTemplateDirectory();
    }

    return QFileInfo(m_libraryFileName).dir().filePath(QStringLiteral("takeoff-templates"));
}

pdf::PDFTakeoffTemplateApplyResult PDFTakeoffItemsWidget::loadTemplate(const pdf::PDFTakeoffTemplate& takeoffTemplate, bool update)
{
    pdf::PDFEstimateLibrary estimateLibrary = loadEstimateLibrary();
    pdf::PDFTakeoffItemLibrary library = loadCurrentLibrary();
    const pdf::PDFTakeoffTemplateApplyResult result = pdf::PDFTakeoffTemplateManager::apply(takeoffTemplate, library, estimateLibrary, update);

    if (!pdf::PDFEstimateLibrary::save(estimateLibrary, m_estimateLibraryFileName))
    {
        QMessageBox::warning(this, tr("Takeoff Templates"), tr("The price library can't be saved, the template has not been loaded."));
        return pdf::PDFTakeoffTemplateApplyResult();
    }

    setLibrary(std::move(library));
    return result;
}

void PDFTakeoffItemsWidget::showTemplates()
{
    PDFTakeoffTemplatesDialog dialog(loadCurrentLibrary(), loadEstimateLibrary(), getTemplateDirectory(), this);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    const pdf::PDFTakeoffTemplateApplyResult result = loadTemplate(dialog.getSelectedTemplate(), dialog.isUpdate());
    QMessageBox::information(this, tr("Takeoff Templates"), tr("Template '%1' has been loaded.\n\n%2").arg(dialog.getSelectedTemplate().name, result.getSummary()));
}

bool PDFTakeoffItemsWidget::saveAsTemplate()
{
    PDFTakeoffTemplatesDialog dialog(loadCurrentLibrary(), loadEstimateLibrary(), getTemplateDirectory(), this);
    return dialog.saveLibraryAsTemplate();
}

pdf::PDFEstimateLibrary PDFTakeoffItemsWidget::loadEstimateLibrary() const
{
    return pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName);
}

void PDFTakeoffItemsWidget::modifyDocument(const std::function<void(pdf::PDFDocumentBuilder*)>& modification)
{
    if (!m_document || !m_programController)
    {
        return;
    }

    pdf::PDFDocumentBuilder builder(m_document);
    modification(&builder);
    pdf::PDFDocumentPointer pointer(new pdf::PDFDocument(builder.build()));
    m_programController->onDocumentModified(pdf::PDFModifiedDocument(std::move(pointer), m_programController->getOptionalContentActivity(), pdf::PDFModifiedDocument::Annotation));
}

std::vector<pdf::PDFObjectReference> PDFTakeoffItemsWidget::getSelectedAnnotations() const
{
    if (pdf::PDFWidgetAnnotationManager* annotationManager = m_programController ? m_programController->getAnnotationManager() : nullptr)
    {
        return annotationManager->getSelectedAnnotations();
    }

    return { };
}

bool PDFTakeoffItemsWidget::isItemUsed(const QString& itemId) const
{
    return !pdf::PDFTakeoffItems::getItemAnnotations(m_document, itemId).empty();
}

}   // namespace pdfviewer
