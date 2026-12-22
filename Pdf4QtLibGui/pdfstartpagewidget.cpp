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

#include "pdfstartpagewidget.h"
#include "pdfrecentfilemanager.h"
#include "pdfwidgetutils.h"

#include <QDir>
#include <QLabel>
#include <QEvent>
#include <QAction>
#include <QPainter>
#include <QFileInfo>
#include <QBoxLayout>
#include <QListWidget>
#include <QPushButton>
#include <QApplication>
#include <QSignalBlocker>

#include "pdfdbgheap.h"

namespace pdfviewer
{

QListWidgetItem* PDFFileListDelegate::addFile(QListWidget* listWidget, const QString& fileName, const QString& name)
{
    QListWidgetItem* item = new QListWidgetItem(name, listWidget);
    item->setData(FileNameRole, fileName);
    item->setData(FolderRole, QDir::toNativeSeparators(QFileInfo(fileName).absolutePath()));
    item->setToolTip(QDir::toNativeSeparators(fileName));
    return item;
}

void PDFFileListDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QStyleOptionViewItem itemOption(option);
    initStyleOption(&itemOption, index);

    // Background, selection and hover are drawn by the style
    const QString name = itemOption.text;
    itemOption.text = QString();
    QStyle* style = itemOption.widget ? itemOption.widget->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &itemOption, painter, itemOption.widget);

    const int margin = pdf::PDFWidgetUtils::scaleDPI_x(itemOption.widget, 8);
    const QRect rect = itemOption.rect.adjusted(margin, margin / 2, -margin, -margin / 2);

    const bool isSelected = itemOption.state.testFlag(QStyle::State_Selected);
    const QPalette::ColorGroup colorGroup = itemOption.state.testFlag(QStyle::State_Active) ? QPalette::Active : QPalette::Inactive;
    const QVariant foreground = index.data(Qt::ForegroundRole);
    QColor nameColor = itemOption.palette.color(colorGroup, isSelected ? QPalette::HighlightedText : QPalette::Text);
    if (!isSelected && foreground.isValid())
    {
        nameColor = foreground.value<QBrush>().color();
    }
    QColor folderColor = nameColor;
    folderColor.setAlphaF(0.65f);

    QFont nameFont = itemOption.font;
    nameFont.setBold(true);
    const QFontMetrics nameMetrics(nameFont);
    const QFontMetrics folderMetrics(itemOption.font);
    const QRect nameRect(rect.left(), rect.top(), rect.width(), nameMetrics.height());
    const QRect folderRect(rect.left(), nameRect.bottom() + 1, rect.width(), folderMetrics.height());

    QString nameText = name;
    if (index.data(PinnedRole).toBool())
    {
        nameText = tr("%1 (pinned)").arg(name);
    }

    painter->save();
    painter->setPen(nameColor);
    painter->setFont(nameFont);
    painter->drawText(nameRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, nameMetrics.elidedText(nameText, Qt::ElideMiddle, nameRect.width()));
    painter->setPen(folderColor);
    painter->setFont(itemOption.font);
    painter->drawText(folderRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, folderMetrics.elidedText(index.data(FolderRole).toString(), Qt::ElideMiddle, folderRect.width()));
    painter->restore();
}

QSize PDFFileListDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QFont nameFont = option.font;
    nameFont.setBold(true);

    const int margin = pdf::PDFWidgetUtils::scaleDPI_x(option.widget, 8);
    const int height = QFontMetrics(nameFont).height() + QFontMetrics(option.font).height() + 1 + margin;
    return QSize(qMin(BaseClass::sizeHint(option, index).width(), margin * 20), height);
}

PDFStartPageWidget::PDFStartPageWidget(PDFRecentFileManager* recentFileManager, QWidget* parent) :
    BaseClass(parent),
    m_recentFileManager(recentFileManager)
{
    setObjectName("startPageWidget");
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Base);
    setForegroundRole(QPalette::Text);

    auto scale = [this](int value) { return pdf::PDFWidgetUtils::scaleDPI_x(this, value); };
    auto createTitle = [this](const QString& text, qreal factor)
    {
        QLabel* label = new QLabel(text, this);
        QFont font = label->font();
        font.setBold(true);
        font.setPointSizeF(font.pointSizeF() * factor);
        label->setFont(font);
        return label;
    };

    QLabel* titleLabel = createTitle(tr("Open a PDF to get started"), 1.7);
    QLabel* hintLabel = new QLabel(tr("Choose a command below, or drag files from a folder onto this window. Photos, Word, Excel and CAD (DXF, DWG) files are converted to PDF."), this);
    hintLabel->setWordWrap(true);

    m_commandsLayout = new QHBoxLayout();
    m_commandsLayout->setSpacing(scale(8));
    m_commandsLayout->addStretch(1);

    // Recent files
    m_recentFilesLabel = createTitle(tr("Recent files"), 1.15);
    m_recentFilesList = new QListWidget(this);
    m_recentFilesList->setObjectName("startPageRecentFilesList");
    m_recentFilesList->setItemDelegate(new PDFFileListDelegate(m_recentFilesList));
    m_recentFilesList->setFrameShape(QFrame::NoFrame);
    m_recentFilesList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_recentFilesList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_recentFilesList->setContextMenuPolicy(Qt::CustomContextMenu);
    m_recentFilesList->setMouseTracking(true);
    m_recentFilesList->viewport()->setCursor(Qt::PointingHandCursor);
    connect(m_recentFilesList, &QListWidget::itemClicked, this, &PDFStartPageWidget::onItemActivated);
    connect(m_recentFilesList, &QListWidget::itemActivated, this, &PDFStartPageWidget::onItemActivated);
    connect(m_recentFilesList, &QListWidget::customContextMenuRequested, this, &PDFStartPageWidget::onContextMenuRequested);

    QVBoxLayout* recentLayout = new QVBoxLayout();
    recentLayout->addWidget(m_recentFilesLabel);
    recentLayout->addWidget(m_recentFilesList, 100);
    recentLayout->addStretch(1);

    // Steps of a takeoff
    m_stepsWidget = new QWidget(this);
    m_stepsWidget->setObjectName("startPageStepsWidget");
    m_stepsWidget->setFixedWidth(scale(330));
    QVBoxLayout* stepsLayout = new QVBoxLayout(m_stepsWidget);
    stepsLayout->setContentsMargins(0, 0, 0, 0);
    stepsLayout->addWidget(createTitle(tr("Your first takeoff"), 1.15));
    const QStringList steps =
    {
        tr("<b>1. Set the scale.</b> Measure > Auto Scale reads it from the title blocks. Calibrate sets it from a known length."),
        tr("<b>2. Count the fixtures.</b> Lighting > Count: choose a type and click each fixture, or let Find Similar find them."),
        tr("<b>3. Measure.</b> Measure > Takeoff Items: pick an item, such as conduit or paving, and draw it on the sheet."),
        tr("<b>4. Price it.</b> Measure > Open in Estimator turns the takeoff into an estimate and a quote."),
        tr("<b>Looking for a command?</b> Type what you want to do into the box at the top right of the window.")
    };
    for (const QString& step : steps)
    {
        QLabel* stepLabel = new QLabel(step, m_stepsWidget);
        stepLabel->setTextFormat(Qt::RichText);
        stepLabel->setWordWrap(true);
        stepsLayout->addSpacing(scale(4));
        stepsLayout->addWidget(stepLabel);
    }
    stepsLayout->addStretch(1);

    QHBoxLayout* columnsLayout = new QHBoxLayout();
    columnsLayout->setSpacing(scale(40));
    columnsLayout->addLayout(recentLayout, 1);
    columnsLayout->addWidget(m_stepsWidget);

    QWidget* contentWidget = new QWidget(this);
    contentWidget->setMaximumWidth(scale(980));
    QVBoxLayout* contentLayout = new QVBoxLayout(contentWidget);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(scale(8));
    contentLayout->addWidget(titleLabel);
    contentLayout->addWidget(hintLabel);
    contentLayout->addSpacing(scale(6));
    contentLayout->addLayout(m_commandsLayout);
    contentLayout->addSpacing(scale(16));
    contentLayout->addLayout(columnsLayout, 1);

    QHBoxLayout* mainLayout = new QHBoxLayout(this);
    mainLayout->setContentsMargins(scale(32), scale(28), scale(32), scale(20));
    mainLayout->addStretch(1);
    mainLayout->addWidget(contentWidget, 100);
    mainLayout->addStretch(1);

    parent->installEventFilter(this);
    setGeometry(parent->rect());
    updateRecentFiles();
}

void PDFStartPageWidget::addCommand(QAction* action, const QString& text, bool isDefault)
{
    QPushButton* button = new QPushButton(action->icon(), text, this);
    button->setObjectName(QStringLiteral("startPage_%1").arg(action->objectName()));
    button->setIconSize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(24, 24)));
    button->setMinimumHeight(pdf::PDFWidgetUtils::scaleDPI_y(this, 40));
    button->setToolTip(action->toolTip());
    button->setEnabled(action->isEnabled());
    button->setAutoDefault(false);
    if (isDefault)
    {
        QFont font = button->font();
        font.setBold(true);
        button->setFont(font);
    }
    connect(button, &QPushButton::clicked, action, &QAction::trigger);
    connect(action, &QAction::enabledChanged, button, &QPushButton::setEnabled);

    // Stretch is the last item of the layout
    m_commandsLayout->insertWidget(m_commandsLayout->count() - 1, button);
}

void PDFStartPageWidget::updateRecentFiles()
{
    const QSignalBlocker blocker(m_recentFilesList);
    m_recentFilesList->clear();

    auto addFiles = [this](const QStringList& files, bool pinned)
    {
        for (const QString& fileName : files)
        {
            QListWidgetItem* item = PDFFileListDelegate::addFile(m_recentFilesList, fileName, QFileInfo(fileName).fileName());
            item->setData(PDFFileListDelegate::PinnedRole, pinned);
        }
    };
    addFiles(m_recentFileManager->getPinnedFiles(), true);
    addFiles(m_recentFileManager->getRecentFiles(), false);

    const bool hasFiles = m_recentFilesList->count() > 0;
    m_recentFilesList->setVisible(hasFiles);
    m_recentFilesLabel->setText(hasFiles ? tr("Recent files") : tr("The files you open will be listed here"));
}

void PDFStartPageWidget::showEvent(QShowEvent* event)
{
    BaseClass::showEvent(event);

    // Files could have been opened by another tab or window
    m_isOpenRequested = false;
    m_recentFileManager->load();
    updateRecentFiles();
}

void PDFStartPageWidget::resizeEvent(QResizeEvent* event)
{
    BaseClass::resizeEvent(event);

    // The recent files are more important in a narrow window
    m_stepsWidget->setVisible(width() >= pdf::PDFWidgetUtils::scaleDPI_x(this, 760));
}

bool PDFStartPageWidget::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize)
    {
        setGeometry(parentWidget()->rect());
    }

    return BaseClass::eventFilter(watched, event);
}

void PDFStartPageWidget::onItemActivated(QListWidgetItem* item)
{
    // A click can be reported both as a click and as an activation
    if (!item || m_isOpenRequested)
    {
        return;
    }

    m_isOpenRequested = true;
    const QString fileName = item->data(PDFFileListDelegate::FileNameRole).toString();
    QMetaObject::invokeMethod(this, [this, fileName]()
    {
        m_isOpenRequested = false;
        Q_EMIT fileOpenRequest(fileName);
    }, Qt::QueuedConnection);
}

void PDFStartPageWidget::onContextMenuRequested(const QPoint& position)
{
    if (QListWidgetItem* item = m_recentFilesList->itemAt(position))
    {
        const QString fileName = item->data(PDFFileListDelegate::FileNameRole).toString();
        if (m_recentFileManager->showFileContextMenu(this, fileName, m_recentFilesList->viewport()->mapToGlobal(position)))
        {
            Q_EMIT fileOpenRequest(fileName);
        }
        else
        {
            updateRecentFiles();
        }
    }
}

}   // namespace pdfviewer
