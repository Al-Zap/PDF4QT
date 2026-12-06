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

#include "pdfsheetstitchpickdialog.h"
#include "pdfwidgetutils.h"

#include <QLabel>
#include <QComboBox>
#include <QListWidget>
#include <QPushButton>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QDialogButtonBox>
#include <QGraphicsScene>
#include <QGraphicsPixmapItem>
#include <QGraphicsLineItem>
#include <QWheelEvent>
#include <QMouseEvent>
#include <QScrollBar>
#include <QApplication>
#include <QPen>

#include "pdfdbgheap.h"

namespace pdfviewer
{

PDFSheetStitchPickView::PDFSheetStitchPickView(QWidget* parent) :
    BaseClass(parent),
    m_pixmapItem(nullptr),
    m_lineItem(nullptr),
    m_isFitted(true)
{
    setScene(new QGraphicsScene(this));
    setDragMode(QGraphicsView::ScrollHandDrag);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setRenderHint(QPainter::SmoothPixmapTransform);
    setBackgroundBrush(Qt::lightGray);

    m_pixmapItem = scene()->addPixmap(QPixmap());
    QPen pen(QColor(220, 0, 0, 200));
    pen.setWidth(4);
    pen.setCosmetic(true);
    m_lineItem = scene()->addLine(QLineF(), pen);
    m_lineItem->setVisible(false);
}

void PDFSheetStitchPickView::setPage(const QImage& image, const QTransform& pageToImage)
{
    m_pageToImage = pageToImage;
    m_pixmapItem->setPixmap(QPixmap::fromImage(image));
    scene()->setSceneRect(QRectF(QPointF(0, 0), QSizeF(image.size())));
    m_lineItem->setVisible(false);
    resetTransform();
    fitInView(scene()->sceneRect(), Qt::KeepAspectRatio);
    m_isFitted = true;
}

void PDFSheetStitchPickView::setLine(const std::optional<QLineF>& line)
{
    if (line)
    {
        m_lineItem->setLine(m_pageToImage.map(*line));
    }
    m_lineItem->setVisible(line.has_value());
}

pdf::PDFReal PDFSheetStitchPickView::getPixelSize() const
{
    // View pixel -> image pixel -> page coordinates
    const QTransform viewToPage = transform().inverted() * m_pageToImage.inverted();
    return QLineF(viewToPage.map(QPointF(0, 0)), viewToPage.map(QPointF(1, 0))).length();
}

void PDFSheetStitchPickView::zoom(pdf::PDFReal factor, QPoint position)
{
    const QPointF scenePosition = mapToScene(position);
    scale(factor, factor);
    const QPointF delta = mapFromScene(scenePosition) - position;
    horizontalScrollBar()->setValue(horizontalScrollBar()->value() + qRound(delta.x()));
    verticalScrollBar()->setValue(verticalScrollBar()->value() + qRound(delta.y()));
    m_isFitted = false;
}

void PDFSheetStitchPickView::wheelEvent(QWheelEvent* event)
{
    const pdf::PDFReal factor = event->angleDelta().y() > 0 ? 1.25 : 0.8;
    zoom(factor, event->position().toPoint());
    event->accept();
}

void PDFSheetStitchPickView::mousePressEvent(QMouseEvent* event)
{
    m_pressPosition = event->position().toPoint();
    BaseClass::mousePressEvent(event);
}

void PDFSheetStitchPickView::mouseReleaseEvent(QMouseEvent* event)
{
    BaseClass::mouseReleaseEvent(event);
    if (event->button() == Qt::LeftButton && (event->position().toPoint() - m_pressPosition).manhattanLength() <= QApplication::startDragDistance())
    {
        const QPointF imagePoint = mapToScene(event->position().toPoint());
        Q_EMIT pointPicked(m_pageToImage.inverted().map(imagePoint));
    }
}

void PDFSheetStitchPickView::resizeEvent(QResizeEvent* event)
{
    BaseClass::resizeEvent(event);
    if (m_isFitted)
    {
        fitInView(scene()->sceneRect(), Qt::KeepAspectRatio);
    }
}

PDFSheetStitchPickDialog::PDFSheetStitchPickDialog(const QStringList& sheetNames,
                                                   Provider provider,
                                                   const std::vector<pdf::PDFSheetStitch::LineJoin>& joins,
                                                   pdf::PDFInteger pageA,
                                                   pdf::PDFInteger pageB,
                                                   QWidget* parent) :
    QDialog(parent),
    m_sheetNames(sheetNames),
    m_provider(std::move(provider)),
    m_joins(joins),
    m_joinsList(nullptr),
    m_addButton(nullptr),
    m_removeButton(nullptr)
{
    setWindowTitle(tr("Pick Matchlines"));
    setObjectName("sheetStitchPickDialog");

    QVBoxLayout* layout = new QVBoxLayout(this);
    QLabel* introLabel = new QLabel(tr("Choose a sheet on each side and click the matchline in both sheets (the same line of the site). "
                                       "Zoom by the mouse wheel, move the sheet by dragging. Add Join joins the sheets by the picked lines; "
                                       "it replaces the join found from the matchline notes of the same sheets."), this);
    introLabel->setWordWrap(true);
    layout->addWidget(introLabel);

    QGridLayout* sidesLayout = new QGridLayout();
    for (int side = 0; side < 2; ++side)
    {
        Side& currentSide = m_sides[side];
        currentSide.comboBox = new QComboBox(this);
        currentSide.comboBox->setObjectName(side == 0 ? "sheetComboBoxA" : "sheetComboBoxB");
        for (int i = 0; i < m_sheetNames.size(); ++i)
        {
            currentSide.comboBox->addItem(getSheetName(i), QVariant::fromValue<qlonglong>(i));
        }
        currentSide.view = new PDFSheetStitchPickView(this);
        currentSide.view->setObjectName(side == 0 ? "sheetViewA" : "sheetViewB");
        currentSide.view->setMinimumSize(320, 320);
        currentSide.label = new QLabel(this);
        currentSide.label->setObjectName(side == 0 ? "lineLabelA" : "lineLabelB");

        sidesLayout->addWidget(currentSide.comboBox, 0, side);
        sidesLayout->addWidget(currentSide.view, 1, side);
        sidesLayout->addWidget(currentSide.label, 2, side);

        connect(currentSide.comboBox, &QComboBox::currentIndexChanged, this, [this, side]() { showPage(side); });
        connect(currentSide.view, &PDFSheetStitchPickView::pointPicked, this, [this, side](QPointF point) { pickLine(side, point); });
    }
    sidesLayout->setRowStretch(1, 1);
    layout->addLayout(sidesLayout, 1);

    QHBoxLayout* joinsLayout = new QHBoxLayout();
    m_joinsList = new QListWidget(this);
    m_joinsList->setObjectName("joinsList");
    m_joinsList->setMaximumHeight(110);
    QVBoxLayout* buttonsLayout = new QVBoxLayout();
    m_addButton = new QPushButton(tr("Add Join"), this);
    m_addButton->setObjectName("addJoinButton");
    m_removeButton = new QPushButton(tr("Remove"), this);
    m_removeButton->setObjectName("removeJoinButton");
    buttonsLayout->addWidget(m_addButton);
    buttonsLayout->addWidget(m_removeButton);
    buttonsLayout->addStretch(1);
    joinsLayout->addWidget(m_joinsList, 1);
    joinsLayout->addLayout(buttonsLayout);
    layout->addLayout(joinsLayout);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttonBox);

    connect(m_addButton, &QPushButton::clicked, this, &PDFSheetStitchPickDialog::addJoin);
    connect(m_removeButton, &QPushButton::clicked, this, [this]()
    {
        const int row = m_joinsList->currentRow();
        if (row >= 0 && row < int(m_joins.size()))
        {
            m_joins.erase(std::next(m_joins.begin(), row));
            updateJoins();
        }
    });
    connect(m_joinsList, &QListWidget::currentRowChanged, this, &PDFSheetStitchPickDialog::updateButtons);

    const int pageCount = int(m_sheetNames.size());
    m_sides[0].comboBox->setCurrentIndex(qBound(0, int(pageA), pageCount - 1));
    m_sides[1].comboBox->setCurrentIndex(qBound(0, int(pageB), pageCount - 1));
    showPage(0);
    showPage(1);
    updateJoins();

    resize(1100, 720);
    pdf::PDFWidgetUtils::scaleWidget(this, QSize(1100, 720));
}

pdf::PDFInteger PDFSheetStitchPickDialog::getPage(int side) const
{
    return m_sides[side].comboBox->currentIndex() >= 0 ? m_sides[side].comboBox->currentData().toLongLong() : -1;
}

QString PDFSheetStitchPickDialog::getSheetName(pdf::PDFInteger pageIndex) const
{
    return pageIndex >= 0 && pageIndex < m_sheetNames.size() && !m_sheetNames[pageIndex].isEmpty() ? m_sheetNames[pageIndex] : tr("Page %1").arg(pageIndex + 1);
}

void PDFSheetStitchPickDialog::showPage(int side)
{
    Side& currentSide = m_sides[side];
    currentSide.line.reset();

    const pdf::PDFInteger pageIndex = getPage(side);
    if (pageIndex >= 0 && m_provider.renderPage)
    {
        QTransform pageToImage;
        const QImage image = m_provider.renderPage(pageIndex, 3000, &pageToImage);
        currentSide.view->setPage(image, pageToImage);
    }
    currentSide.view->setLine(std::nullopt);
    currentSide.label->setText(tr("Click the matchline."));
    updateButtons();
}

void PDFSheetStitchPickDialog::pickLine(int side, QPointF pagePoint)
{
    Side& currentSide = m_sides[side];
    const pdf::PDFInteger pageIndex = getPage(side);
    if (pageIndex < 0 || !m_provider.findLine)
    {
        return;
    }

    // A click within 8 pixels of the view (at least 2 points) picks the line
    const pdf::PDFReal tolerance = qMax(2.0, 8.0 * currentSide.view->getPixelSize());
    currentSide.line = m_provider.findLine(pageIndex, pagePoint, tolerance);
    currentSide.view->setLine(currentSide.line);
    currentSide.label->setText(currentSide.line ? tr("Line picked, length %1 in.").arg(currentSide.line->length() / 72.0, 0, 'f', 1)
                                                : tr("No line at the click, click the matchline."));
    updateButtons();
}

void PDFSheetStitchPickDialog::addJoin()
{
    const pdf::PDFInteger pageA = getPage(0);
    const pdf::PDFInteger pageB = getPage(1);
    if (!m_sides[0].line || !m_sides[1].line || pageA < 0 || pageB < 0 || pageA == pageB)
    {
        return;
    }

    // A join of the same sheets is replaced
    std::erase_if(m_joins, [pageA, pageB](const pdf::PDFSheetStitch::LineJoin& join)
    {
        return (join.pageA == pageA && join.pageB == pageB) || (join.pageA == pageB && join.pageB == pageA);
    });
    m_joins.push_back(pdf::PDFSheetStitch::LineJoin{ pageA, *m_sides[0].line, pageB, *m_sides[1].line });
    updateJoins();
}

void PDFSheetStitchPickDialog::updateJoins()
{
    m_joinsList->clear();
    for (const pdf::PDFSheetStitch::LineJoin& join : m_joins)
    {
        m_joinsList->addItem(tr("%1 joined to %2").arg(getSheetName(join.pageA), getSheetName(join.pageB)));
    }
    updateButtons();
}

void PDFSheetStitchPickDialog::updateButtons()
{
    m_addButton->setEnabled(m_sides[0].line && m_sides[1].line && getPage(0) != getPage(1));
    m_removeButton->setEnabled(m_joinsList->currentRow() >= 0);
}

}   // namespace pdfviewer
