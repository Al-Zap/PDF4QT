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


#include "pdfestimatorwindow.h"
#include "pdfstartpagewidget.h"
#include "pdfpolecountsdialog.h"
#include "pdfplansetwidget.h"
#include "pdflongoperation.h"
#include "pdfmarkupslistwidget.h"
#include "pdfestimatelibrarydialog.h"
#include "pdfestimateworksheetdialog.h"
#include "pdfreportdialog.h"
#include "pdfpricetakeoffdialog.h"
#include "pdfrequestforquotedialog.h"
#include "pdfbidlogdialog.h"
#include "pdfaccountingexportdialog.h"
#include "pdfbidlog.h"
#include "pdfpricelist.h"
#include "pdftakeofftemplate.h"
#include "pdftakeoffitems.h"
#include "pdfsettings.h"
#include "pdfwidgetutils.h"

#include <QDir>
#include <QMenu>
#include <QFrame>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QTimer>
#include <QAction>
#include <QMenuBar>
#include <QToolBar>
#include <QProcess>
#include <QSettings>
#include <QFileInfo>
#include <QStatusBar>
#include <QTreeView>
#include <QLineEdit>
#include <QCheckBox>
#include <QPainter>
#include <QPainterPath>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QSortFilterProxyModel>
#include <QTabWidget>
#include <QHeaderView>
#include <QToolButton>
#include <QBoxLayout>
#include <QCloseEvent>
#include <QFileDialog>
#include <QMessageBox>
#include <QApplication>
#include <QStandardPaths>
#include <QStandardItemModel>
#include <QFileSystemWatcher>
#include <QListWidget>
#include <QMimeData>
#include <QPushButton>
#include <QDropEvent>
#include <QDragEnterEvent>
#include <QUrl>
#include <QKeyEvent>
#include <QScrollBar>

#include <algorithm>
#include <cmath>
#include <functional>
#include <set>

namespace pdfviewer
{

class PDFEstimatorLauncherHelper
{
public:
    PDFEstimatorLauncherHelper() = delete;

    static PDFEstimatorLauncher::StartFunction& getStartFunction()
    {
        static PDFEstimatorLauncher::StartFunction function;
        return function;
    }
};

/// Parts of the estimate tree and of the steps of the estimator window
class PDFEstimatorWindowHelper
{
public:
    PDFEstimatorWindowHelper() = delete;

    enum Column
    {
        ColumnItem,
        ColumnQuantity,
        ColumnUnit,
        ColumnUnitPrice,
        ColumnTotal,
        ColumnCategory,
        ColumnNote,
        ColumnCount
    };

    /// Kind of the row of the estimate tree
    enum RowKind
    {
        RowSpace,       ///< Space with its subtotal
        RowTakeoff,     ///< Takeoff row with the cost lines below it
        RowLine,        ///< Cost line
        RowJobGroup,    ///< Group of the lines of the job details, which are not on the plan
        RowJobLine      ///< Line of the job details, which is not on the plan (also of a small job rule)
    };

    static constexpr int RowKindRole = Qt::UserRole + 1;
    static constexpr int RowKeyRole = Qt::UserRole + 2;
    static constexpr int UnpricedRole = Qt::UserRole + 3;
    static constexpr int ExtraLineIdRole = Qt::UserRole + 4;    ///< Id of the line added in the job details
    static constexpr int BidRowKeyRole = Qt::UserRole + 5;      ///< Key of the row of the bid of a line of the job details

    static QColor getAttentionColor() { return QColor(230, 81, 0); }
    static QColor getDoneColor() { return QColor(46, 125, 50); }
    static QColor getNextColor() { return QColor(21, 101, 192); }
    static QColor getChangedColor() { return QColor(25, 118, 210); }
    static QColor getExcludedColor() { return QColor(140, 140, 140); }

    /// Returns true, if the row of the bid differs from the line of the estimate
    static bool isChangedInJob(const pdf::PDFWorksheetRow& row)
    {
        return row.excluded || row.quantityOverridden || row.unitCostOverridden || !row.alternateId.isEmpty();
    }

    /// Returns true, if the lines belong to one takeoff row
    static bool isSameTakeoffRow(const pdf::PDFEstimateLine& left, const pdf::PDFEstimateLine& right)
    {
        return left.space == right.space && left.takeoffLabel == right.takeoffLabel && left.kind == right.kind &&
               left.takeoffUnit == right.takeoffUnit && left.assemblyId == right.assemblyId;
    }

    /// Cells of a row of the tree (the first one carries the roles)
    static QList<QStandardItem*> createRow(const QStringList& texts, int lineIndex, RowKind kind, const QString& key)
    {
        QList<QStandardItem*> row;
        for (int column = 0; column < ColumnCount; ++column)
        {
            QStandardItem* cell = new QStandardItem(texts.value(column));
            cell->setEditable(false);
            cell->setData(lineIndex, PDFMarkupsListWidget::EstimateLineIndexRole);
            cell->setData(int(kind), RowKindRole);
            cell->setData(key, RowKeyRole);
            if (column == ColumnQuantity || column == ColumnUnitPrice || column == ColumnTotal)
            {
                cell->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            }
            row << cell;
        }
        return row;
    }

    static void setRowBold(const QList<QStandardItem*>& row)
    {
        for (QStandardItem* cell : row)
        {
            QFont font = cell->font();
            font.setBold(true);
            cell->setFont(font);
        }
    }

    static void setRowColor(const QList<QStandardItem*>& row, const QColor& color)
    {
        for (QStandardItem* cell : row)
        {
            cell->setForeground(color);
        }
    }

    static void setRowToolTip(const QList<QStandardItem*>& row, const QString& toolTip)
    {
        for (QStandardItem* cell : row)
        {
            cell->setToolTip(toolTip);
        }
    }

    /// Icon of a step: a check mark of a done step, an exclamation mark of a step
    /// with a problem, otherwise the number of the step (filled for the next step)
    static QIcon createStepIcon(const QWidget* widget, PDFEstimatorMainWindow::StepState state, int number, bool isNext)
    {
        const int size = pdf::PDFWidgetUtils::scaleDPI_x(widget, 28);
        const qreal ratio = widget->devicePixelRatioF();
        QPixmap pixmap(QSize(size, size) * ratio);
        pixmap.setDevicePixelRatio(ratio);
        pixmap.fill(Qt::transparent);

        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF circle(1.5, 1.5, size - 3.0, size - 3.0);
        const QColor textColor = widget->palette().color(QPalette::Disabled, QPalette::WindowText);

        switch (state)
        {
            case PDFEstimatorMainWindow::StepState::Done:
            {
                painter.setPen(Qt::NoPen);
                painter.setBrush(getDoneColor());
                painter.drawEllipse(circle);
                QPainterPath path;
                path.moveTo(size * 0.28, size * 0.52);
                path.lineTo(size * 0.44, size * 0.67);
                path.lineTo(size * 0.72, size * 0.35);
                painter.setBrush(Qt::NoBrush);
                painter.setPen(QPen(Qt::white, size * 0.1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter.drawPath(path);
                break;
            }

            case PDFEstimatorMainWindow::StepState::Attention:
            {
                painter.setPen(Qt::NoPen);
                painter.setBrush(getAttentionColor());
                painter.drawEllipse(circle);
                painter.setPen(QPen(Qt::white, size * 0.11, Qt::SolidLine, Qt::RoundCap));
                painter.drawLine(QPointF(size * 0.5, size * 0.26), QPointF(size * 0.5, size * 0.56));
                painter.drawPoint(QPointF(size * 0.5, size * 0.74));
                break;
            }

            default:
            {
                const bool isFilled = isNext && state != PDFEstimatorMainWindow::StepState::Disabled;
                painter.setPen(QPen(isFilled ? getNextColor() : textColor, 1.5));
                painter.setBrush(isFilled ? QBrush(getNextColor()) : QBrush(Qt::NoBrush));
                painter.drawEllipse(circle);
                QFont font = widget->font();
                font.setBold(true);
                font.setPixelSize(int(size * 0.5));
                painter.setFont(font);
                painter.setPen(isFilled ? QColor(Qt::white) : textColor);
                painter.drawText(circle, Qt::AlignCenter, QString::number(number));
                break;
            }
        }

        return QIcon(pixmap);
    }

    /// Row of the summary: a name and an amount
    static QString createSummaryRow(const QString& name, const QString& value, bool bold = false, const QString& color = QString())
    {
        QString nameHtml = name.toHtmlEscaped();
        QString valueHtml = value.toHtmlEscaped();
        if (bold)
        {
            nameHtml = QStringLiteral("<b>%1</b>").arg(nameHtml);
            valueHtml = QStringLiteral("<b>%1</b>").arg(valueHtml);
        }
        const QString style = color.isEmpty() ? QString() : QStringLiteral(" style=\"color:%1\"").arg(color);
        return QStringLiteral("<tr%1><td>%2</td><td align=\"right\">&nbsp;&nbsp;%3</td></tr>").arg(style, nameHtml, valueHtml);
    }
};

QString PDFEstimatorLauncher::getProgramPath(const QString& program)
{
    return QDir(QCoreApplication::applicationDirPath()).filePath(program);
}

bool PDFEstimatorLauncher::startProgram(const QString& program, const QStringList& fileNames, QString* errorMessage)
{
    QStringList arguments;
    const QString settingsPath = pdf::PDFSettings::getSettingsPath();
    if (!settingsPath.isEmpty())
    {
        arguments << QString("--config=%1").arg(settingsPath);
    }
    for (const QString& fileName : fileNames)
    {
        arguments << QDir::toNativeSeparators(QFileInfo(fileName).absoluteFilePath());
    }

    const QString programPath = getProgramPath(program);
    if (const StartFunction& function = PDFEstimatorLauncherHelper::getStartFunction())
    {
        return function(programPath, arguments);
    }

#if defined(Q_OS_WIN)
    const QString executablePath = programPath + QStringLiteral(".exe");
#else
    const QString executablePath = programPath;
#endif

    if (!QFileInfo::exists(executablePath))
    {
        if (errorMessage)
        {
            *errorMessage = QApplication::translate("PDFEstimatorLauncher", "The program '%1' is not installed next to this program.").arg(QDir::toNativeSeparators(executablePath));
        }
        return false;
    }

    if (!QProcess::startDetached(executablePath, arguments, QFileInfo(executablePath).absolutePath()))
    {
        if (errorMessage)
        {
            *errorMessage = QApplication::translate("PDFEstimatorLauncher", "The program '%1' can't be started.").arg(QDir::toNativeSeparators(executablePath));
        }
        return false;
    }

    return true;
}

bool PDFEstimatorLauncher::startEstimator(const QStringList& fileNames, QString* errorMessage)
{
    return startProgram(QString::fromLatin1(ESTIMATOR_PROGRAM), fileNames, errorMessage);
}

bool PDFEstimatorLauncher::startEditor(const QStringList& fileNames, QString* errorMessage)
{
    return startProgram(QString::fromLatin1(EDITOR_PROGRAM), fileNames, errorMessage);
}

void PDFEstimatorLauncher::setStartFunction(StartFunction function)
{
    PDFEstimatorLauncherHelper::getStartFunction() = std::move(function);
}

PDFEstimatorMainWindow::PDFEstimatorMainWindow(QWidget* parent) :
    BaseClass(parent),
    m_planSetWidget(new PDFPlanSetWidget(nullptr, this)),
    m_tabWidget(new QTabWidget(this)),
    m_estimateView(new QTreeView(this)),
    m_estimateProxyModel(new QSortFilterProxyModel(this)),
    m_filterEdit(new QLineEdit(this)),
    m_detailsCheckBox(new QCheckBox(tr("Show cost lines"), this)),
    m_estimateModel(new QStandardItemModel(this)),
    m_totalLabel(new QLabel(this)),
    m_guideFrame(new QFrame(this)),
    m_guideLabel(new QLabel(m_guideFrame)),
    m_loadStarterButton(new QPushButton(tr("Load Starter Library"), m_guideFrame)),
    m_importPriceListButton(new QPushButton(tr("Import Price List..."), m_guideFrame)),
    m_priceRowsButton(new QPushButton(tr("Price Takeoff Rows..."), m_guideFrame)),
    m_confirmPricesButton(new QPushButton(tr("Confirm Prices..."), m_guideFrame)),
    m_guidePriceLibraryButton(new QPushButton(tr("Price Library..."), m_guideFrame)),
    m_restoreLibraryButton(new QPushButton(tr("Restore the Last Backup"), m_guideFrame)),
    m_guideEditorButton(new QPushButton(tr("Open in Editor"), m_guideFrame)),
    m_fileSystemWatcher(new QFileSystemWatcher(this)),
    m_reloadTimer(new QTimer(this)),
    m_priceLibraryTimer(new QTimer(this))
{
    setObjectName("PDFEstimatorMainWindow");
    setAttribute(Qt::WA_DeleteOnClose, false);
    setAcceptDrops(true);

    m_planSetWidget->setObjectName("estimatorPlanSetWidget");
    m_tabWidget->setObjectName("estimatorTabWidget");

    m_estimateView->setObjectName("estimatorEstimateView");
    m_estimateProxyModel->setSourceModel(m_estimateModel);
    m_estimateProxyModel->setRecursiveFilteringEnabled(true);
    m_estimateProxyModel->setAutoAcceptChildRows(true);
    m_estimateProxyModel->setFilterCaseSensitivity(Qt::CaseInsensitive);
    m_estimateProxyModel->setFilterKeyColumn(-1);
    m_estimateView->setModel(m_estimateProxyModel);
    m_estimateView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_estimateView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_estimateView->setSelectionMode(QAbstractItemView::SingleSelection);
    m_estimateView->setWordWrap(false);
    m_estimateView->setUniformRowHeights(true);
    m_estimateView->setAlternatingRowColors(true);
    m_estimateView->setExpandsOnDoubleClick(false);
    m_estimateView->setContextMenuPolicy(Qt::CustomContextMenu);
    m_estimateView->header()->setStretchLastSection(true);

    m_filterEdit->setObjectName("estimatorFilterEdit");
    m_filterEdit->setPlaceholderText(tr("Find in the estimate (item, material, category...)"));
    m_filterEdit->setClearButtonEnabled(true);
    m_detailsCheckBox->setObjectName("estimatorDetailsCheckBox");
    m_detailsCheckBox->setToolTip(tr("Shows the material, labor and equipment lines below each takeoff item. A single item is opened by the arrow in front of it."));

    m_totalLabel->setObjectName("estimatorTotalLabel");
    m_totalLabel->setWordWrap(true);
    m_totalLabel->setMinimumWidth(1);

    // Start page shown instead of the empty estimate: open a job, recent jobs
    m_startWidget = new QWidget(this);
    m_startWidget->setObjectName("estimatorStartWidget");
    {
        QVBoxLayout* startLayout = new QVBoxLayout(m_startWidget);
        QLabel* startLabel = new QLabel(tr("<h2>Start an estimate</h2>"
                                           "<p>Open the PDF plan with the takeoff (counted and measured in PDF4QT Editor) or a job of several plans. "
                                           "You can also drop PDF files onto this window - several files become one job.</p>"
                                           "<p>The steps at the top lead you to the quote: <b>1 Plans</b> - the takeoff is read from the plans, "
                                           "<b>2 Prices</b> - every takeoff item gets a price, <b>3 Job Details</b> - extra lines, markups and the texts of this job, "
                                           "<b>4 Check</b> - what to look at before sending, <b>5 Quote</b> - the proposal and the exports. "
                                           "The step to do next is blue, a step with a problem is orange.</p>"), m_startWidget);
        startLabel->setWordWrap(true);
        QPushButton* openButton = new QPushButton(tr("Open Job or PDF..."), m_startWidget);
        openButton->setObjectName("estimatorStartOpenButton");
        connect(openButton, &QPushButton::clicked, this, &PDFEstimatorMainWindow::onOpenTriggered);

        m_recentJobsList = new QListWidget(m_startWidget);
        m_recentJobsList->setObjectName("estimatorRecentJobsList");
        m_recentJobsList->setItemDelegate(new PDFFileListDelegate(m_recentJobsList));
        m_recentJobsList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_recentJobsList->setMouseTracking(true);
        m_recentJobsList->viewport()->setCursor(Qt::PointingHandCursor);
        connect(m_recentJobsList, &QListWidget::itemClicked, this, [this](QListWidgetItem* item)
        {
            // The list is cleared by the opened job, so the job is opened after the click is processed.
            // Some styles activate the item by the same click.
            const QString fileName = item->data(PDFFileListDelegate::FileNameRole).toString();
            QMetaObject::invokeMethod(this, [this, fileName]()
            {
                if (m_planSetWidget->getPlanSet().isEmpty())
                {
                    openRecentFile(fileName);
                }
            }, Qt::QueuedConnection);
        });
        connect(m_recentJobsList, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) { openRecentFile(item->data(PDFFileListDelegate::FileNameRole).toString()); });

        QHBoxLayout* openLayout = new QHBoxLayout();
        openLayout->addWidget(openButton);
        openLayout->addStretch(1);
        startLayout->addWidget(startLabel);
        startLayout->addLayout(openLayout);
        startLayout->addSpacing(pdf::PDFWidgetUtils::scaleDPI_y(this, 8));
        // Bids of the bid log, which are due soon
        m_bidsDueLabel = new QLabel(m_startWidget);
        m_bidsDueLabel->setObjectName("estimatorBidsDueLabel");
        m_bidsDueLabel->setWordWrap(true);
        m_bidsDueLabel->setTextFormat(Qt::RichText);
        m_bidsDueLabel->hide();
        connect(m_bidsDueLabel, &QLabel::linkActivated, this, [this](const QString&) { showBidLog(); });
        startLayout->addWidget(m_bidsDueLabel);
        startLayout->addWidget(new QLabel(tr("<b>Recent jobs</b>"), m_startWidget));
        startLayout->addWidget(m_recentJobsList, 1);
    }


    // Guide of a new user: an empty price library or takeoff rows without a price give a $0 estimate
    m_guideFrame->setObjectName("estimatorGuideFrame");
    m_guideFrame->setFrameShape(QFrame::StyledPanel);
    m_guideFrame->setAutoFillBackground(true);
    QPalette guidePalette = m_guideFrame->palette();
    guidePalette.setColor(QPalette::Window, guidePalette.color(QPalette::ToolTipBase));
    guidePalette.setColor(QPalette::WindowText, guidePalette.color(QPalette::ToolTipText));
    m_guideFrame->setPalette(guidePalette);
    m_guideLabel->setObjectName("estimatorGuideLabel");
    m_guideLabel->setWordWrap(true);
    m_guideLabel->setTextFormat(Qt::RichText);
    m_guideLabel->setMinimumWidth(1);
    m_loadStarterButton->setObjectName("estimatorLoadStarterButton");
    m_loadStarterButton->setToolTip(tr("Poles, fixtures, conduit and wire, trenching, bores, handholes, panels and restoration "
                                       "with typical material prices and labor hours - adjust them to your prices later"));
    m_importPriceListButton->setObjectName("estimatorImportPriceListButton");
    m_priceRowsButton->setObjectName("estimatorPriceRowsButton");
    m_confirmPricesButton->setObjectName("estimatorConfirmPricesButton");
    m_guidePriceLibraryButton->setObjectName("estimatorGuidePriceLibraryButton");
    QHBoxLayout* guideButtonsLayout = new QHBoxLayout();
    m_restoreLibraryButton->setObjectName("estimatorRestoreLibraryButton");
    m_restoreLibraryButton->setToolTip(tr("The price library before its last change is used again, the damaged file is kept under another name"));
    m_guideEditorButton->setObjectName("estimatorGuideEditorButton");
    m_guideEditorButton->setToolTip(tr("Open the plans of the job in PDF4QT Editor to count and measure the takeoff"));
    guideButtonsLayout->addWidget(m_guideEditorButton);
    guideButtonsLayout->addWidget(m_restoreLibraryButton);
    guideButtonsLayout->addWidget(m_loadStarterButton);
    guideButtonsLayout->addWidget(m_priceRowsButton);
    guideButtonsLayout->addWidget(m_confirmPricesButton);
    guideButtonsLayout->addWidget(m_importPriceListButton);
    guideButtonsLayout->addWidget(m_guidePriceLibraryButton);
    guideButtonsLayout->addStretch();
    QVBoxLayout* guideLayout = new QVBoxLayout(m_guideFrame);
    guideLayout->addWidget(m_guideLabel);
    guideLayout->addLayout(guideButtonsLayout);
    m_guideFrame->hide();
    connect(m_guideEditorButton, &QPushButton::clicked, this, &PDFEstimatorMainWindow::openInEditor);
    connect(m_restoreLibraryButton, &QPushButton::clicked, this, &PDFEstimatorMainWindow::restorePriceLibrary);
    connect(m_loadStarterButton, &QPushButton::clicked, this, &PDFEstimatorMainWindow::loadStarterLibrary);
    connect(m_importPriceListButton, &QPushButton::clicked, this, &PDFEstimatorMainWindow::importPriceList);
    connect(m_priceRowsButton, &QPushButton::clicked, this, &PDFEstimatorMainWindow::priceTakeoffRows);
    connect(m_confirmPricesButton, &QPushButton::clicked, this, &PDFEstimatorMainWindow::confirmPrices);
    connect(m_guidePriceLibraryButton, &QPushButton::clicked, this, [this]() { editPriceLibrary(); });

    // Totals of the estimate and the bid next to the estimate
    m_summaryFrame = new QFrame(this);
    m_summaryFrame->setObjectName("estimatorSummaryFrame");
    m_summaryFrame->setFrameShape(QFrame::StyledPanel);
    m_summaryLabel = new QLabel(m_summaryFrame);
    m_summaryLabel->setObjectName("estimatorSummaryLabel");
    m_summaryLabel->setTextFormat(Qt::RichText);
    m_summaryLabel->setWordWrap(true);
    m_summaryLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_summaryLabel->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::LinksAccessibleByMouse);
    {
        QVBoxLayout* summaryLayout = new QVBoxLayout(m_summaryFrame);
        summaryLayout->addWidget(m_summaryLabel);
        summaryLayout->addStretch(1);
    }
    m_summaryFrame->setFixedWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, 290));
    connect(m_summaryLabel, &QLabel::linkActivated, this, [this](const QString& link)
    {
        if (link == QLatin1String("worksheet"))
        {
            activateStep(Step::JobDetails);
        }
        else if (link == QLatin1String("check"))
        {
            activateStep(Step::Check);
        }
        else if (link == QLatin1String("prices"))
        {
            activateStep(Step::Prices);
        }
        else if (link == QLatin1String("placeholders"))
        {
            fixPrices();
        }
        else if (link == QLatin1String("confirm"))
        {
            confirmPrices();
        }
    });

    // Estimate: filter above the tree of the takeoff rows, the summary on the right
    m_estimateWidget = new QWidget(this);
    m_estimateWidget->setObjectName("estimatorEstimateWidget");
    {
        QHBoxLayout* filterLayout = new QHBoxLayout();
        filterLayout->addWidget(m_filterEdit, 1);
        filterLayout->addWidget(m_detailsCheckBox);
        QVBoxLayout* treeLayout = new QVBoxLayout();
        treeLayout->addLayout(filterLayout);
        treeLayout->addWidget(m_estimateView, 1);
        QHBoxLayout* layout = new QHBoxLayout(m_estimateWidget);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->addLayout(treeLayout, 1);
        layout->addWidget(m_summaryFrame);
    }

    QWidget* estimatePage = new QWidget(m_tabWidget);
    QVBoxLayout* estimateLayout = new QVBoxLayout(estimatePage);
    estimateLayout->addWidget(m_guideFrame);
    estimateLayout->addWidget(m_startWidget, 1);
    estimateLayout->addWidget(m_estimateWidget, 1);
    estimateLayout->addWidget(m_totalLabel);
    m_tabWidget->addTab(estimatePage, tr("Estimate"));
    m_tabWidget->addTab(m_planSetWidget, tr("Job and Takeoff"));
    m_tabWidget->setTabToolTip(0, tr("The priced takeoff of the job"));
    m_tabWidget->setTabToolTip(1, tr("PDF files of the job, their sheets, markups and counts, and the takeoff items and values of this job"));

    QWidget* centralWidget = new QWidget(this);
    QVBoxLayout* centralLayout = new QVBoxLayout(centralWidget);
    centralLayout->setContentsMargins(0, 0, 0, 0);
    centralLayout->setSpacing(0);
    m_stepBar = createStepBar();
    centralLayout->addWidget(m_stepBar);
    centralLayout->addWidget(m_tabWidget, 1);
    setCentralWidget(centralWidget);

    m_reloadTimer->setSingleShot(true);
    m_reloadTimer->setInterval(1000);
    m_priceLibraryTimer->setSingleShot(true);
    m_priceLibraryTimer->setInterval(500);

    createActions();

    connect(m_planSetWidget, &PDFPlanSetWidget::contentChanged, this, &PDFEstimatorMainWindow::onContentChanged);
    connect(m_planSetWidget, &PDFPlanSetWidget::titleChanged, this, &PDFEstimatorMainWindow::updateTitle);
    connect(m_planSetWidget, &PDFPlanSetWidget::undoChanged, this, &PDFEstimatorMainWindow::updateUndoActions);
    connect(m_planSetWidget, &PDFPlanSetWidget::openFileRequested, this, [this](QString fileName, pdf::PDFInteger)
    {
        QString errorMessage;
        if (!PDFEstimatorLauncher::startEditor({ fileName }, &errorMessage))
        {
            QMessageBox::critical(this, tr("Open in Editor"), errorMessage);
        }
    });
    connect(m_estimateView, &QTreeView::doubleClicked, this, &PDFEstimatorMainWindow::onEstimateActivated);
    m_estimateView->installEventFilter(this);
    connect(m_estimateView, &QTreeView::customContextMenuRequested, this, &PDFEstimatorMainWindow::onEstimateContextMenu);
    connect(m_filterEdit, &QLineEdit::textChanged, this, [this](const QString& text)
    {
        m_estimateProxyModel->setFilterFixedString(text.trimmed());
        if (!text.trimmed().isEmpty())
        {
            // The found lines are shown
            m_estimateView->expandAll();
        }
        else
        {
            setDetailsVisible(m_detailsCheckBox->isChecked());
        }
    });
    connect(m_detailsCheckBox, &QCheckBox::toggled, this, &PDFEstimatorMainWindow::setDetailsVisible);
    connect(m_fileSystemWatcher, &QFileSystemWatcher::fileChanged, this, &PDFEstimatorMainWindow::onFileChanged);
    connect(m_fileSystemWatcher, &QFileSystemWatcher::directoryChanged, this, &PDFEstimatorMainWindow::onFileChanged);
    auto onPlanChanged = [this](const QString& fileName)
    {
        // The job file is written by this program too, that is no news
        if (!pdf::PDFPlanSet::isSameFile(fileName, m_planSetWidget->getPlanSet().getFileName()))
        {
            m_plansChanged = true;
        }
    };
    connect(m_fileSystemWatcher, &QFileSystemWatcher::fileChanged, this, onPlanChanged);
    connect(m_fileSystemWatcher, &QFileSystemWatcher::directoryChanged, this, onPlanChanged);
    connect(m_reloadTimer, &QTimer::timeout, this, [this]()
    {
        if (m_plansChanged)
        {
            m_plansChanged = false;
            startReadingMessage();
        }
    });
    connect(m_reloadTimer, &QTimer::timeout, this, &PDFEstimatorMainWindow::reloadJob);
    connect(m_priceLibraryTimer, &QTimer::timeout, this, [this]()
    {
        // The file was replaced by the saving, so it is watched again
        updateWatchedFiles();
        updateEstimate();
        m_planSetWidget->updateJobView();
    });

    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    restoreGeometry(settings.value("Estimator/Geometry").toByteArray());
    if (!settings.contains("Estimator/Geometry"))
    {
        resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(1200, 800)));
    }
    m_detailsCheckBox->setChecked(settings.value("Estimator/ShowCostLines", false).toBool());

    updateEstimate();
    updateTitle();
}

PDFEstimatorMainWindow::~PDFEstimatorMainWindow()
{

}

void PDFEstimatorMainWindow::createActions()
{
    QMenu* fileMenu = menuBar()->addMenu(tr("&File"));
    fileMenu->setToolTipsVisible(true);
    QAction* newAction = fileMenu->addAction(tr("&New Job..."), this, &PDFEstimatorMainWindow::onNewJobTriggered);
    newAction->setObjectName("actionEstimatorNew");
    newAction->setShortcut(QKeySequence::New);
    newAction->setToolTip(tr("Pick the PDF plans of a new job"));
    QAction* openAction = fileMenu->addAction(tr("&Open..."), this, &PDFEstimatorMainWindow::onOpenTriggered);
    openAction->setObjectName("actionEstimatorOpen");
    openAction->setShortcut(QKeySequence::Open);
    openAction->setToolTip(tr("Open a job (plan set) or a PDF file with the takeoff"));
    auto save = [this](bool saveAs)
    {
        if (saveJob(saveAs))
        {
            statusBar()->showMessage(tr("The job was saved into %1.").arg(QDir::toNativeSeparators(m_planSetWidget->getPlanSet().getFileName())), 10000);
        }
    };
    QAction* saveAction = fileMenu->addAction(tr("&Save Job"), this, [save]() { save(false); });
    saveAction->setObjectName("actionEstimatorSave");
    saveAction->setShortcut(QKeySequence::Save);
    saveAction->setToolTip(tr("Save the job (files, takeoff items, job values and the job details) into the set file"));
    QAction* saveAsAction = fileMenu->addAction(tr("Save Job &As..."), this, [save]() { save(true); });
    saveAsAction->setObjectName("actionEstimatorSaveAs");
    saveAsAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S));
    QAction* closeAction = fileMenu->addAction(tr("&Close Job"), this, [this]() { closeJob(); });
    closeAction->setObjectName("actionEstimatorClose");
    closeAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_W));
    closeAction->setToolTip(tr("Close the job and go back to the start page with the recent jobs and the bids due"));
    m_recentFilesMenu = fileMenu->addMenu(tr("Open &Recent"));
    m_recentFilesMenu->setObjectName("menuEstimatorRecentFiles");
    connect(m_recentFilesMenu, &QMenu::aboutToShow, this, &PDFEstimatorMainWindow::updateRecentFilesMenu);
    QAction* bidLogAction = fileMenu->addAction(tr("&Bid Log..."), this, &PDFEstimatorMainWindow::showBidLog);
    bidLogAction->setObjectName("actionEstimatorBidLog");
    bidLogAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_L));
    bidLogAction->setToolTip(tr("All jobs with their due dates and the amounts of their bids: what is due, what was sent, what was won and lost"));
    fileMenu->addSeparator();
    QAction* reloadAction = fileMenu->addAction(tr("&Reload Takeoff"), this, [this]()
    {
        startReadingMessage();
        reloadJob();
    });
    reloadAction->setObjectName("actionEstimatorReload");
    reloadAction->setShortcut(QKeySequence::Refresh);
    reloadAction->setToolTip(tr("Read the takeoff of the PDF files again (files saved by the editor are read again automatically)"));
    QAction* editorAction = fileMenu->addAction(tr("Open in &Editor"), this, &PDFEstimatorMainWindow::openInEditor);
    editorAction->setObjectName("actionEstimatorOpenInEditor");
    editorAction->setToolTip(tr("Open the PDF files of the job in PDF4QT Editor to draw and measure the takeoff"));
    fileMenu->addSeparator();
    fileMenu->addAction(tr("E&xit"), this, &QWidget::close)->setShortcut(QKeySequence::Quit);

    QMenu* editMenu = menuBar()->addMenu(tr("E&dit"));
    editMenu->setObjectName("menuEstimatorEdit");
    editMenu->setToolTipsVisible(true);
    m_undoAction = editMenu->addAction(tr("&Undo"), this, &PDFEstimatorMainWindow::undo);
    m_undoAction->setObjectName("actionEstimatorUndo");
    m_undoAction->setShortcut(QKeySequence::Undo);
    m_redoAction = editMenu->addAction(tr("&Redo"), this, &PDFEstimatorMainWindow::redo);
    m_redoAction->setObjectName("actionEstimatorRedo");
    m_redoAction->setShortcuts({ QKeySequence(Qt::CTRL | Qt::Key_Y), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z) });
    editMenu->addSeparator();
    QAction* findAction = editMenu->addAction(tr("&Find in the Estimate"), this, [this]()
    {
        m_tabWidget->setCurrentIndex(0);
        m_filterEdit->setFocus(Qt::ShortcutFocusReason);
        m_filterEdit->selectAll();
    });
    findAction->setObjectName("actionEstimatorFind");
    findAction->setShortcut(QKeySequence::Find);

    QMenu* estimateMenu = menuBar()->addMenu(tr("&Estimate"));
    estimateMenu->setToolTipsVisible(true);
    QAction* priceLibraryAction = estimateMenu->addAction(tr("&Price Library..."), this, [this]() { editPriceLibrary(); });
    priceLibraryAction->setObjectName("actionEstimatorPriceLibrary");
    priceLibraryAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_B));
    priceLibraryAction->setToolTip(tr("Cost items (material, labor, equipment), assemblies, crews and labor factors; import of the price lists of the suppliers"));
    QAction* starterAction = estimateMenu->addAction(tr("Load &Starter Library"), this, &PDFEstimatorMainWindow::loadStarterLibrary);
    starterAction->setObjectName("actionEstimatorLoadStarter");
    starterAction->setToolTip(m_loadStarterButton->toolTip());
    QAction* priceRowsAction = estimateMenu->addAction(tr("Price &Takeoff Rows..."), this, &PDFEstimatorMainWindow::priceTakeoffRows);
    priceRowsAction->setObjectName("actionEstimatorPriceRows");
    priceRowsAction->setToolTip(tr("Pick the assemblies pricing the takeoff rows, which have no price"));
    QAction* requestForQuoteAction = estimateMenu->addAction(tr("Request for Quote to &Suppliers..."), this, &PDFEstimatorMainWindow::requestQuotes);
    requestForQuoteAction->setObjectName("actionEstimatorRequestForQuote");
    requestForQuoteAction->setToolTip(tr("Material of the bid with the catalog numbers and quantities to send to a supplier for prices - as a PDF letter, an Excel file to fill in, or an e-mail"));
    estimateMenu->addAction(tr("P&oles, Bases and Heads..."), this, &PDFEstimatorMainWindow::showPoleCounts)->setObjectName("actionEstimatorPoleCounts");
    estimateMenu->addAction(tr("&Circuits and Wire Sizes..."), this, &PDFEstimatorMainWindow::showCircuitSizes)->setObjectName("actionEstimatorCircuitSizes");
    QAction* worksheetAction = estimateMenu->addAction(tr("&Job Details..."), m_planSetWidget, &PDFPlanSetWidget::onEditWorksheetTriggered);
    worksheetAction->setObjectName("actionEstimatorWorksheet");
    worksheetAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_J));
    worksheetAction->setToolTip(tr("Everything special about this job: lines not on the plan, quantities and prices of this job, alternates, markups, bond, contingency and the bid"));
    QAction* reportsAction = estimateMenu->addAction(tr("&Reports..."), this, &PDFEstimatorMainWindow::showReports);
    reportsAction->setObjectName("actionEstimatorReports");
    reportsAction->setToolTip(tr("Reports from templates - material list, labor summary, quantities by sheet, space or phase, estimate - as PDF or Excel"));
    estimateMenu->addSeparator();
    estimateMenu->addAction(tr("Estimate to E&xcel..."), this, [this]() { onExportEstimateTriggered(true); })->setObjectName("actionEstimatorExportXlsx");
    estimateMenu->addAction(tr("Estimate to CS&V..."), this, [this]() { onExportEstimateTriggered(false); })->setObjectName("actionEstimatorExportCsv");
    estimateMenu->addSeparator();
    estimateMenu->addAction(tr("&Bid to Excel..."), m_planSetWidget, &PDFPlanSetWidget::onExportBidXlsxTriggered)->setObjectName("actionEstimatorBidXlsx");
    estimateMenu->addAction(tr("Propos&al (PDF)..."), m_planSetWidget, &PDFPlanSetWidget::onExportProposalTriggered)->setObjectName("actionEstimatorProposal");
    QAction* quoteTextAction = estimateMenu->addAction(tr("Copy &Quote Text for QuickBooks"), this, &PDFEstimatorMainWindow::copyQuoteText);
    quoteTextAction->setObjectName("actionEstimatorCopyQuoteText");
    quoteTextAction->setToolTip(tr("Copies the quote as lines of a description and an amount to paste into an estimate of QuickBooks"));
    QAction* accountingAction = estimateMenu->addAction(tr("Export to Accoun&ting..."), this, &PDFEstimatorMainWindow::exportToAccounting);
    accountingAction->setObjectName("actionEstimatorAccounting");
    accountingAction->setToolTip(tr("The bid as an estimate of QuickBooks Desktop (IIF), QuickBooks Online (CSV) or Buildertrend (CSV)"));
    estimateMenu->addSeparator();
    QAction* checkAction = estimateMenu->addAction(tr("Chec&k Quote Before Sending..."), this, &PDFEstimatorMainWindow::showQuoteCheck);
    checkAction->setObjectName("actionEstimatorCheckQuote");
    checkAction->setToolTip(tr("What to look at before the quote goes out: missing and placeholder prices, missing sheets, addenda, open questions, poles and bases"));

    // Menu of the last step: everything, what leaves the program
    m_quoteMenu = new QMenu(this);
    m_quoteMenu->setObjectName("menuEstimatorQuote");
    m_quoteMenu->setToolTipsVisible(true);
    for (const char* name : { "actionEstimatorProposal", "actionEstimatorCopyQuoteText", "actionEstimatorAccounting", "actionEstimatorBidXlsx" })
    {
        m_quoteMenu->addAction(findChild<QAction*>(name));
    }
    m_quoteMenu->addSeparator();
    for (const char* name : { "actionEstimatorExportXlsx", "actionEstimatorExportCsv", "actionEstimatorReports" })
    {
        m_quoteMenu->addAction(findChild<QAction*>(name));
    }

    QToolBar* toolBar = addToolBar(tr("Estimate"));
    toolBar->setObjectName("estimatorToolBar");
    toolBar->setToolButtonStyle(Qt::ToolButtonTextOnly);
    toolBar->setMovable(false);
    toolBar->addAction(openAction);
    toolBar->addAction(saveAction);
    toolBar->addAction(m_undoAction);
    toolBar->addAction(m_redoAction);
    toolBar->addAction(reloadAction);
    toolBar->addSeparator();
    toolBar->addAction(priceLibraryAction);
    toolBar->addAction(worksheetAction);
    toolBar->addAction(reportsAction);

    QToolButton* exportButton = new QToolButton(toolBar);
    exportButton->setObjectName("estimatorExportButton");
    exportButton->setText(tr("Export"));
    exportButton->setPopupMode(QToolButton::InstantPopup);
    QMenu* exportMenu = new QMenu(exportButton);
    for (QAction* action : estimateMenu->actions())
    {
        if (action->objectName().startsWith(QLatin1String("actionEstimatorExport")) ||
            action->objectName() == QLatin1String("actionEstimatorBidXlsx") ||
            action->objectName() == QLatin1String("actionEstimatorProposal"))
        {
            exportMenu->addAction(action);
        }
    }
    exportButton->setMenu(exportMenu);
    toolBar->addWidget(exportButton);
    toolBar->addSeparator();
    toolBar->addAction(editorAction);

    // The bar has its place from the start, so the window does not jump by the first message
    statusBar();

    updateUndoActions();
}

void PDFEstimatorMainWindow::updateActions()
{
    // Without a job there is nothing to save, to price or to send
    const bool hasJob = !m_planSetWidget->getPlanSet().isEmpty();
    for (const char* name : { "actionEstimatorSave", "actionEstimatorSaveAs", "actionEstimatorReload", "actionEstimatorOpenInEditor",
                              "actionEstimatorFind", "actionEstimatorPriceRows", "actionEstimatorRequestForQuote", "actionEstimatorPoleCounts",
                              "actionEstimatorCircuitSizes", "actionEstimatorWorksheet", "actionEstimatorReports", "actionEstimatorExportXlsx",
                              "actionEstimatorExportCsv", "actionEstimatorBidXlsx", "actionEstimatorProposal", "actionEstimatorCopyQuoteText",
                              "actionEstimatorCheckQuote" })
    {
        if (QAction* action = findChild<QAction*>(QLatin1String(name)))
        {
            action->setEnabled(hasJob);
        }
    }
    if (QToolButton* exportButton = findChild<QToolButton*>("estimatorExportButton"))
    {
        exportButton->setEnabled(hasJob);
    }
    if (QAction* closeAction = findChild<QAction*>("actionEstimatorClose"))
    {
        // A job, whose plans were removed, can still have its job details
        closeAction->setEnabled(hasJob || m_planSetWidget->isModified() || !m_planSetWidget->getPlanSet().getFileName().isEmpty());
    }
}

void PDFEstimatorMainWindow::updateUndoActions()
{
    if (!m_undoAction || !m_redoAction)
    {
        return;
    }

    m_undoAction->setEnabled(m_planSetWidget->canUndo());
    m_undoAction->setText(m_planSetWidget->canUndo() ? tr("&Undo %1").arg(m_planSetWidget->getUndoText()) : tr("&Undo"));
    m_undoAction->setIconText(tr("Undo"));
    m_undoAction->setToolTip(m_planSetWidget->canUndo() ? tr("Undo the last change of the job: %1 (Ctrl+Z)").arg(m_planSetWidget->getUndoText()) : tr("Nothing to undo in the job"));
    m_redoAction->setEnabled(m_planSetWidget->canRedo());
    m_redoAction->setText(m_planSetWidget->canRedo() ? tr("&Redo %1").arg(m_planSetWidget->getRedoText()) : tr("&Redo"));
    m_redoAction->setIconText(tr("Redo"));
    m_redoAction->setToolTip(m_planSetWidget->canRedo() ? tr("Do the undone change of the job again: %1 (Ctrl+Y)").arg(m_planSetWidget->getRedoText()) : tr("Nothing to redo in the job"));
}

void PDFEstimatorMainWindow::undo()
{
    if (m_planSetWidget->canUndo())
    {
        const QString text = m_planSetWidget->getUndoText();
        m_planSetWidget->undo();
        statusBar()->showMessage(tr("Undone: %1").arg(text), 10000);
    }
}

void PDFEstimatorMainWindow::redo()
{
    if (m_planSetWidget->canRedo())
    {
        const QString text = m_planSetWidget->getRedoText();
        m_planSetWidget->redo();
        statusBar()->showMessage(tr("Done again: %1").arg(text), 10000);
    }
}

void PDFEstimatorMainWindow::onNewJobTriggered()
{
    const QStringList fileNames = QFileDialog::getOpenFileNames(this, tr("Plans of the New Job"), getOpenDirectory(), tr("PDF files (*.pdf)"));
    if (!fileNames.isEmpty())
    {
        createJob(fileNames);
    }
}

bool PDFEstimatorMainWindow::createJob(const QStringList& pdfFileNames)
{
    pdf::PDFPlanSet planSet;
    for (const QString& fileName : pdfFileNames)
    {
        const QFileInfo fileInfo(fileName);
        if (fileInfo.exists())
        {
            planSet.addFile(fileInfo.absoluteFilePath());
        }
    }

    if (planSet.isEmpty() || !askToSaveChanges())
    {
        return false;
    }

    // The list of more plans is a work, which would be lost, a single plan is only opened
    m_importWorksheetsPending = true;
    m_bidLogPending = false;
    m_planSetWidget->setPlanSet(planSet, planSet.getFileCount() < 2);
    return true;
}

bool PDFEstimatorMainWindow::closeJob()
{
    if (!askToSaveChanges())
    {
        return false;
    }

    m_importWorksheetsPending = false;
    m_bidLogPending = false;
    m_planSetWidget->setPlanSet(pdf::PDFPlanSet());
    m_tabWidget->setCurrentIndex(0);
    statusBar()->clearMessage();
    return true;
}

void PDFEstimatorMainWindow::dropFiles(const QStringList& fileNames)
{
    const bool isPlansOnly = std::none_of(fileNames.cbegin(), fileNames.cend(), [](const QString& fileName) { return QFileInfo(fileName).suffix().compare(pdf::PDFPlanSet::getFileSuffix(), Qt::CaseInsensitive) == 0; });
    if (fileNames.isEmpty() || !isPlansOnly || m_planSetWidget->getPlanSet().isEmpty())
    {
        openFiles(fileNames);
        return;
    }

    QMessageBox messageBox(QMessageBox::Question, tr("Dropped Plans"),
                           fileNames.size() == 1 ? tr("Add '%1' to the job '%2'?").arg(QFileInfo(fileNames.front()).fileName(), m_planSetWidget->getPlanSet().getDisplayName())
                                                 : tr("Add %n plan(s) to the job '%1'?", nullptr, int(fileNames.size())).arg(m_planSetWidget->getPlanSet().getDisplayName()),
                           QMessageBox::Cancel, this);
    messageBox.setObjectName("estimatorDropMessageBox");
    QPushButton* addButton = messageBox.addButton(tr("Add to This Job"), QMessageBox::AcceptRole);
    QPushButton* openButton = messageBox.addButton(tr("Open as Another Job"), QMessageBox::ActionRole);
    messageBox.setDefaultButton(addButton);
    messageBox.exec();

    if (messageBox.clickedButton() == addButton)
    {
        const int count = m_planSetWidget->addFiles(fileNames);
        statusBar()->showMessage(count > 0 ? tr("%n plan(s) added to the job.", nullptr, count) : tr("The plans are in the job already."), 10000);
    }
    else if (messageBox.clickedButton() == openButton)
    {
        openFiles(fileNames);
    }
}

void PDFEstimatorMainWindow::startReadingMessage()
{
    if (!m_readingMessagePending)
    {
        m_readingMessagePending = true;
        m_totalBeforeReading = m_bidResult.total;
    }
    statusBar()->showMessage(tr("Reading the takeoff of the plans again..."));
}

bool PDFEstimatorMainWindow::openFile(const QString& fileName)
{
    const QFileInfo fileInfo(fileName);
    if (!fileInfo.exists())
    {
        QMessageBox::critical(this, tr("Open"), tr("The file '%1' does not exist.").arg(QDir::toNativeSeparators(fileName)));
        return false;
    }

    if (!askToSaveChanges())
    {
        return false;
    }

    m_importWorksheetsPending = false;
    m_bidLogPending = false;
    if (fileInfo.suffix().compare(pdf::PDFPlanSet::getFileSuffix(), Qt::CaseInsensitive) == 0)
    {
        const bool isOpened = m_planSetWidget->openPlanSet(fileInfo.absoluteFilePath());
        if (isOpened)
        {
            addRecentFile(fileInfo.absoluteFilePath());
        }
        return isOpened;
    }

    bool isCancelled = false;
    const QString jobFileName = chooseJobFile({ fileInfo.absoluteFilePath() }, isCancelled);
    if (isCancelled)
    {
        return false;
    }
    if (!jobFileName.isEmpty())
    {
        const bool isOpened = m_planSetWidget->openPlanSet(jobFileName);
        if (isOpened)
        {
            addRecentFile(jobFileName);
        }
        return isOpened;
    }

    // A new job of the file, the estimate worksheet stored in the file is taken
    pdf::PDFPlanSet planSet;
    planSet.addFile(fileInfo.absoluteFilePath());
    m_importWorksheetsPending = true;
    m_bidLogPending = false;
    m_planSetWidget->setPlanSet(planSet);
    addRecentFile(fileInfo.absoluteFilePath());
    return true;
}

bool PDFEstimatorMainWindow::openFiles(const QStringList& fileNames)
{
    if (fileNames.isEmpty())
    {
        return false;
    }

    if (fileNames.size() == 1)
    {
        return openFile(fileNames.front());
    }

    // A job among the files is opened, the PDF files become a new job
    for (const QString& fileName : fileNames)
    {
        if (QFileInfo(fileName).suffix().compare(pdf::PDFPlanSet::getFileSuffix(), Qt::CaseInsensitive) == 0)
        {
            return openFile(fileName);
        }
    }

    if (!askToSaveChanges())
    {
        return false;
    }

    pdf::PDFPlanSet planSet;
    for (const QString& fileName : fileNames)
    {
        const QFileInfo fileInfo(fileName);
        if (fileInfo.exists() && fileInfo.suffix().compare(QLatin1String("pdf"), Qt::CaseInsensitive) == 0)
        {
            planSet.addFile(fileInfo.absoluteFilePath());
        }
    }

    if (planSet.isEmpty())
    {
        return false;
    }

    // The job of these files, if there is one
    QStringList pdfFileNames;
    for (const pdf::PDFPlanSetFile& file : planSet.getFiles())
    {
        pdfFileNames << file.fileName;
    }
    bool isCancelled = false;
    const QString jobFileName = chooseJobFile(pdfFileNames, isCancelled);
    if (isCancelled)
    {
        return false;
    }
    if (!jobFileName.isEmpty())
    {
        m_importWorksheetsPending = false;
        m_bidLogPending = false;
        const bool isOpened = m_planSetWidget->openPlanSet(jobFileName);
        if (isOpened)
        {
            addRecentFile(jobFileName);
        }
        return isOpened;
    }

    // The list of more plans is a work, which would be lost, a single plan is only opened
    m_importWorksheetsPending = true;
    m_bidLogPending = false;
    m_planSetWidget->setPlanSet(planSet, planSet.getFileCount() < 2);
    return true;
}

QStringList PDFEstimatorMainWindow::getRecentFiles() const
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    return settings.value("Estimator/RecentFiles").toStringList();
}

QString PDFEstimatorMainWindow::getOpenDirectory() const
{
    for (const QString& fileName : getRecentFiles())
    {
        const QFileInfo fileInfo(fileName);
        if (fileInfo.absoluteDir().exists())
        {
            return fileInfo.absolutePath();
        }
    }

    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
}

void PDFEstimatorMainWindow::addRecentFile(const QString& fileName)
{
    const QString absoluteFileName = QFileInfo(fileName).absoluteFilePath();
    QStringList files = getRecentFiles();
    files.erase(std::remove_if(files.begin(), files.end(), [&absoluteFileName](const QString& file) { return pdf::PDFPlanSet::isSameFile(file, absoluteFileName); }), files.end());
    files.prepend(absoluteFileName);
    while (files.size() > MAX_RECENT_FILES)
    {
        files.removeLast();
    }

    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.setValue("Estimator/RecentFiles", files);
    updateStartPage();
}

void PDFEstimatorMainWindow::openRecentFile(const QString& fileName)
{
    if (!QFileInfo::exists(fileName))
    {
        QMessageBox::warning(this, tr("Open Recent"), tr("The file '%1' no longer exists, it is removed from the recent jobs.").arg(QDir::toNativeSeparators(fileName)));
        QStringList files = getRecentFiles();
        files.removeAll(fileName);
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
        settings.setValue("Estimator/RecentFiles", files);
        updateStartPage();
        return;
    }

    openFile(fileName);
}

void PDFEstimatorMainWindow::updateRecentFilesMenu()
{
    m_recentFilesMenu->clear();
    const QStringList files = getRecentFiles();
    int index = 1;
    for (const QString& fileName : files)
    {
        // An ampersand of the name is not a shortcut of the menu
        const QString name = QFileInfo(fileName).fileName().replace(QLatin1Char('&'), QStringLiteral("&&"));
        const QString text = index < 10 ? QString("&%1 %2").arg(index).arg(name) : name;
        QAction* action = m_recentFilesMenu->addAction(text, this, [this, fileName]() { openRecentFile(fileName); });
        action->setToolTip(QDir::toNativeSeparators(fileName));
        action->setStatusTip(QDir::toNativeSeparators(fileName));
        ++index;
    }

    if (files.isEmpty())
    {
        m_recentFilesMenu->addAction(tr("(No recent jobs)"))->setEnabled(false);
    }
}

void PDFEstimatorMainWindow::updateStartPage()
{
    const bool isEmpty = m_planSetWidget->getPlanSet().isEmpty();
    m_startWidget->setVisible(isEmpty);
    m_estimateWidget->setVisible(!isEmpty);

    // The start page, the guide and the summary tell, what the line of the total did
    m_totalLabel->hide();

    if (isEmpty)
    {
        updateBidsDue();
    }

    m_recentJobsList->clear();
    for (const QString& fileName : getRecentFiles())
    {
        const QFileInfo fileInfo(fileName);
        const bool isJob = fileInfo.suffix().compare(pdf::PDFPlanSet::getFileSuffix(), Qt::CaseInsensitive) == 0;
        QListWidgetItem* item = PDFFileListDelegate::addFile(m_recentJobsList, fileName, fileInfo.completeBaseName());
        item->setToolTip(isJob ? tr("Job: %1").arg(QDir::toNativeSeparators(fileName)) : tr("PDF plan: %1").arg(QDir::toNativeSeparators(fileName)));
        if (!fileInfo.exists())
        {
            item->setForeground(m_recentJobsList->palette().brush(QPalette::Disabled, QPalette::Text));
        }
    }
}

QStringList PDFEstimatorMainWindow::getDroppedFiles(const QMimeData* mimeData)
{
    QStringList files;
    if (!mimeData || !mimeData->hasUrls())
    {
        return files;
    }

    for (const QUrl& url : mimeData->urls())
    {
        const QString fileName = url.toLocalFile();
        const QString suffix = QFileInfo(fileName).suffix();
        if (!fileName.isEmpty() &&
            (suffix.compare(QLatin1String("pdf"), Qt::CaseInsensitive) == 0 || suffix.compare(pdf::PDFPlanSet::getFileSuffix(), Qt::CaseInsensitive) == 0))
        {
            files << fileName;
        }
    }

    return files;
}

void PDFEstimatorMainWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (!getDroppedFiles(event->mimeData()).isEmpty())
    {
        event->acceptProposedAction();
    }
}

void PDFEstimatorMainWindow::dropEvent(QDropEvent* event)
{
    const QStringList files = getDroppedFiles(event->mimeData());
    if (!files.isEmpty())
    {
        event->acceptProposedAction();

        // The drop is finished first, the opening may ask questions
        QTimer::singleShot(0, this, [this, files]() { dropFiles(files); });
    }
}

QString PDFEstimatorMainWindow::findJobFile(const QString& pdfFileName)
{
    const QStringList jobFileNames = findJobFiles({ pdfFileName });
    return jobFileNames.isEmpty() ? QString() : jobFileNames.front();
}

QString PDFEstimatorMainWindow::chooseJobFile(const QStringList& pdfFileNames, bool& isCancelled)
{
    isCancelled = false;
    const QStringList jobFileNames = findJobFiles(pdfFileNames);
    if (jobFileNames.size() < 2)
    {
        return jobFileNames.isEmpty() ? QString() : jobFileNames.front();
    }

    QDialog dialog(this);
    dialog.setObjectName("estimatorChooseJobDialog");
    dialog.setWindowTitle(tr("Open Job"));

    QLabel* label = new QLabel(tr("%n plan(s) are in more than one job. Which one do you want to open?", nullptr, int(pdfFileNames.size())), &dialog);
    label->setWordWrap(true);
    QListWidget* list = new QListWidget(&dialog);
    list->setObjectName("estimatorChooseJobList");
    for (const QString& jobFileName : jobFileNames)
    {
        const QFileInfo jobInfo(jobFileName);
        QListWidgetItem* item = new QListWidgetItem(tr("%1 - saved %2").arg(jobInfo.completeBaseName(), QLocale().toString(jobInfo.lastModified(), QLocale::ShortFormat)), list);
        item->setData(Qt::UserRole, jobFileName);
        item->setToolTip(QDir::toNativeSeparators(jobFileName));
    }
    new QListWidgetItem(tr("New job"), list);
    list->setCurrentRow(0);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Open | QDialogButtonBox::Cancel, &dialog);
    connect(buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(list, &QListWidget::itemActivated, &dialog, &QDialog::accept);

    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    layout->addWidget(label);
    layout->addWidget(list, 1);
    layout->addWidget(buttonBox);
    dialog.resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(420, 240)));

    if (dialog.exec() != QDialog::Accepted || !list->currentItem())
    {
        isCancelled = true;
        return QString();
    }

    return list->currentItem()->data(Qt::UserRole).toString();
}

QStringList PDFEstimatorMainWindow::findJobFiles(const QStringList& pdfFileNames)
{
    if (pdfFileNames.isEmpty())
    {
        return QStringList();
    }

    const QFileInfo fileInfo(pdfFileNames.front());
    const QDir directory = fileInfo.absoluteDir();
    const QString suffix = pdf::PDFPlanSet::getFileSuffix();

    QStringList candidates;
    const QString sameName = directory.filePath(fileInfo.completeBaseName() + QStringLiteral(".") + suffix);
    if (QFileInfo::exists(sameName))
    {
        candidates << sameName;
    }
    for (const QString& entry : directory.entryList({ QStringLiteral("*.") + suffix }, QDir::Files, QDir::Name))
    {
        const QString candidate = directory.filePath(entry);
        if (!pdf::PDFPlanSet::isSameFile(candidate, sameName))
        {
            candidates << candidate;
        }
    }

    QStringList result;
    for (const QString& candidate : candidates)
    {
        const std::optional<pdf::PDFPlanSet> planSet = pdf::PDFPlanSet::load(candidate, nullptr);
        if (planSet && std::all_of(pdfFileNames.cbegin(), pdfFileNames.cend(), [&planSet](const QString& pdfFileName) { return planSet->indexOf(QFileInfo(pdfFileName).absoluteFilePath()) >= 0; }))
        {
            result << candidate;
        }
    }

    return result;
}

bool PDFEstimatorMainWindow::saveJob(bool saveAs)
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    if (planSet.isEmpty())
    {
        QMessageBox::information(this, tr("Save Job"), tr("Open a PDF file with the takeoff or a plan set first."));
        return false;
    }

    QString fileName = planSet.getFileName();
    if (saveAs || fileName.isEmpty())
    {
        QString defaultFileName = fileName;
        if (defaultFileName.isEmpty())
        {
            const QFileInfo firstFile(planSet.getFiles().front().fileName);
            defaultFileName = firstFile.dir().filePath(firstFile.completeBaseName() + QStringLiteral(".") + pdf::PDFPlanSet::getFileSuffix());

            // A new job does not offer to replace another job of the same plan
            for (int i = 2; QFileInfo::exists(defaultFileName); ++i)
            {
                defaultFileName = firstFile.dir().filePath(QStringLiteral("%1 (%2).%3").arg(firstFile.completeBaseName()).arg(i).arg(pdf::PDFPlanSet::getFileSuffix()));
            }
        }

        fileName = QFileDialog::getSaveFileName(this, tr("Save Job"), defaultFileName, tr("Jobs (plan sets) (*.%1)").arg(pdf::PDFPlanSet::getFileSuffix()));
        fileName = PDFPlanSetWidget::completeSetFileName(this, tr("Save Job"), fileName);
        if (fileName.isEmpty())
        {
            return false;
        }
    }

    QString errorMessage;
    if (!m_planSetWidget->savePlanSet(fileName, &errorMessage))
    {
        QMessageBox::critical(this, tr("Save Job"), errorMessage);
        return false;
    }

    addRecentFile(fileName);

    // The bid log follows the saved jobs; a log, which can't be written, does not stop the work
    recordJobInBidLog();

    return true;
}

bool PDFEstimatorMainWindow::recordJobInBidLog()
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    if (planSet.isEmpty() || planSet.getFileName().isEmpty())
    {
        return false;
    }

    bool ok = false;
    pdf::PDFBidLog log = pdf::PDFBidLog::load(m_bidLogFileName, &ok);
    if (!ok)
    {
        return false;
    }

    const pdf::PDFWorksheetJob job = m_planSetWidget->getJob().worksheet.job;
    const pdf::PDFWorksheetResult bid = m_planSetWidget->calculateBid();
    const QString project = job.projectName.trimmed().isEmpty() ? planSet.getDisplayName() : job.projectName.trimmed();

    // The total without the takeoff of some plans is wrong, the log keeps the last one
    m_bidLogPending = !bid.unreadFiles.isEmpty();
    const pdf::PDFReal amount = m_bidLogPending ? qQNaN() : bid.total;
    if (!log.recordJob(planSet.getFileName(), project, job.client, pdf::PDFBidLog::parseDate(job.bidDate, QDate::currentDate()), amount, QDate::currentDate()))
    {
        return true;
    }

    const bool isSaved = pdf::PDFBidLog::save(log, m_bidLogFileName);
    updateBidsDue();
    return isSaved;
}

void PDFEstimatorMainWindow::setBidLogFileName(const QString& fileName)
{
    m_bidLogFileName = fileName;
    updateBidsDue();
}

void PDFEstimatorMainWindow::showBidLog()
{
    bool ok = false;
    const pdf::PDFBidLog log = pdf::PDFBidLog::load(m_bidLogFileName, &ok);
    if (!ok)
    {
        const QString fileName = m_bidLogFileName.isEmpty() ? pdf::PDFBidLog::getDefaultFileName() : m_bidLogFileName;
        QMessageBox::critical(this, tr("Bid Log"), tr("The bid log '%1' can't be read. It is not changed, so nothing in it is lost.").arg(QDir::toNativeSeparators(fileName)));
        return;
    }

    PDFBidLogDialog dialog(log, this);
    const int result = dialog.exec();

    // Jobs saved meanwhile in another window are kept
    bool isSaved = true;
    if (dialog.isModified())
    {
        const pdf::PDFBidLog currentLog = pdf::PDFBidLog::load(m_bidLogFileName, &isSaved);
        isSaved = isSaved && pdf::PDFBidLog::save(pdf::PDFBidLog::merge(dialog.getOriginalLog(), dialog.getLog(), currentLog), m_bidLogFileName);
    }
    if (!isSaved)
    {
        const QString fileName = m_bidLogFileName.isEmpty() ? pdf::PDFBidLog::getDefaultFileName() : m_bidLogFileName;
        QMessageBox::critical(this, tr("Bid Log"), tr("Can't write the file '%1'.").arg(QDir::toNativeSeparators(fileName)));
    }
    updateBidsDue();

    if (result == QDialog::Accepted && !dialog.getJobFileToOpen().isEmpty())
    {
        openFile(dialog.getJobFileToOpen());
    }
}

void PDFEstimatorMainWindow::updateBidsDue()
{
    if (!m_bidsDueLabel)
    {
        return;
    }

    const pdf::PDFBidLog log = pdf::PDFBidLog::load(m_bidLogFileName);
    const QDate today = QDate::currentDate();
    const std::vector<const pdf::PDFBidLogEntry*> dueSoon = log.getDueSoon(today);

    QStringList bids;
    for (const pdf::PDFBidLogEntry* entry : dueSoon)
    {
        int days = 0;
        entry->getDaysToDue(today, days);
        const QString text = tr("%1 - %2").arg(entry->project.toHtmlEscaped(), pdf::PDFBidLog::getDueText(*entry, today).toHtmlEscaped());
        bids << (days < 0 ? QStringLiteral("<span style=\"color: #c00000;\">%1</span>").arg(text) : text);
    }

    if (log.entries.empty())
    {
        m_bidsDueLabel->hide();
        return;
    }

    const QString link = QStringLiteral("<a href=\"bidlog\">%1</a>").arg(tr("Bid Log").toHtmlEscaped());
    if (bids.isEmpty())
    {
        m_bidsDueLabel->setText(tr("No bid is due in the next %1 days. %2").arg(pdf::PDFBidLog::DUE_SOON_DAYS).arg(link));
    }
    else
    {
        m_bidsDueLabel->setText(tr("<b>Bids due:</b> %1. %2").arg(bids.join(QStringLiteral("; ")), link));
    }
    m_bidsDueLabel->show();
}

void PDFEstimatorMainWindow::startJobRecovery(const QString& directory)
{
    m_jobRecovery = std::make_unique<PDFJobRecovery>(directory);
    m_jobRecovery->removeOldCopies();

    // Also the job details, which are being typed in the open dialog, are written
    if (!m_jobRecoveryTimer)
    {
        m_jobRecoveryTimer = new QTimer(this);
        m_jobRecoveryTimer->setInterval(10 * 1000);
        connect(m_jobRecoveryTimer, &QTimer::timeout, this, &PDFEstimatorMainWindow::updateJobRecovery);
    }
    m_jobRecoveryTimer->start();
}

void PDFEstimatorMainWindow::updateJobRecovery()
{
    if (!m_jobRecovery)
    {
        return;
    }

    if (m_planSetWidget->hasUnsavedWork())
    {
        // A copy, which can't be written, does not stop the work, it is written again later
        m_jobRecovery->write(m_planSetWidget->getPlanSetWithOpenJobDetails(), m_planSetWidget->getSavedPlanSet());
    }
    else
    {
        m_jobRecovery->remove();
    }
}

void PDFEstimatorMainWindow::offerJobRecovery()
{
    // The work being done is not replaced
    if (!m_jobRecovery || m_isOfferingRecovery || m_planSetWidget->hasUnsavedChangesOfUser())
    {
        return;
    }

    m_isOfferingRecovery = true;
    const pdf::PDFPlanSet job = m_planSetWidget->getPlanSet();
    for (const PDFJobRecovery::Item& item : m_jobRecovery->getItems())
    {
        if (!job.isEmpty() && !item.isCopyOf(job))
        {
            continue;
        }

        QString message = tr("The Estimator closed unexpectedly while the job '%1' had unsaved changes. A recovered copy from %2 is available.")
                              .arg(item.planSet.getDisplayName(), QLocale::system().toString(item.time, QLocale::ShortFormat));
        if (!item.planSet.getFileName().isEmpty() && !QFileInfo::exists(item.planSet.getFileName()))
        {
            message += QStringLiteral("\n\n") + tr("The job file '%1' does not exist any more, so the recovered job must be saved under a name.").arg(QDir::toNativeSeparators(item.planSet.getFileName()));
        }
        else if (item.isJobFileNewer())
        {
            message += QStringLiteral("\n\n") + tr("The job file was saved again after this copy (%1). Both changes are kept, but where the same value was changed in both, the recovered one is used.")
                                                    .arg(QLocale::system().toString(QFileInfo(item.planSet.getFileName()).lastModified(), QLocale::ShortFormat));
        }

        QMessageBox messageBox(QMessageBox::Question, tr("Recover Unsaved Changes"), message, QMessageBox::NoButton, this);
        QPushButton* restoreButton = messageBox.addButton(tr("Restore Changes"), QMessageBox::AcceptRole);
        QPushButton* laterButton = messageBox.addButton(tr("Later"), QMessageBox::RejectRole);
        QPushButton* discardButton = messageBox.addButton(tr("Discard"), QMessageBox::DestructiveRole);
        messageBox.setDefaultButton(restoreButton);
        messageBox.setEscapeButton(laterButton);
        messageBox.exec();

        if (messageBox.clickedButton() == discardButton)
        {
            PDFJobRecovery::removeItem(item);
        }
        else if (messageBox.clickedButton() == restoreButton)
        {
            // The window holds one job, the other copies are offered next time
            restoreJob(item);
            break;
        }
    }
    m_isOfferingRecovery = false;
}

void PDFEstimatorMainWindow::restoreJob(const PDFJobRecovery::Item& item)
{
    pdf::PDFPlanSet planSet = item.planSet;
    pdf::PDFPlanSet savedPlanSet = item.savedPlanSet;
    if (!planSet.getFileName().isEmpty() && !QFileInfo::exists(planSet.getFileName()))
    {
        // The job file was moved or removed, the user chooses the name
        planSet.setFileName(QString());
        savedPlanSet.setFileName(QString());
    }

    m_importWorksheetsPending = false;
    m_bidLogPending = false;
    m_planSetWidget->restorePlanSet(planSet, savedPlanSet);

    // The old copy is removed only when this window has its own one
    updateJobRecovery();
    if (m_jobRecovery && m_jobRecovery->hasCopy())
    {
        PDFJobRecovery::removeItem(item);
    }
    statusBar()->showMessage(tr("Unsaved changes were restored. Save the job to keep them."), 10000);
}

bool PDFEstimatorMainWindow::askToSaveChanges()
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    if (!m_planSetWidget->isModified())
    {
        return true;
    }

    if (planSet.isEmpty())
    {
        // A job without plans is not saved, but the last plan could have been removed by mistake
        if (planSet.getJob() == pdf::PDFPlanSetJob())
        {
            return true;
        }
        return QMessageBox::question(this, tr("Close Job"),
                                     tr("All plans were removed from the job '%1'. Its job details and job values will be lost. Close it anyway?\n\nCancel and use Undo to get the plans back.").arg(planSet.getDisplayName()),
                                     QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Discard;
    }

    const QMessageBox::StandardButton button = QMessageBox::question(this, tr("Save Job"),
                                                                     (planSet.getFileName().isEmpty() ? tr("The new job '%1' has not been saved yet. Do you want to save it?")
                                                                                                      : tr("The job '%1' has been changed. Do you want to save it?")).arg(planSet.getDisplayName()),
                                                                     QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    switch (button)
    {
        case QMessageBox::Save:
            return saveJob(false);

        case QMessageBox::Discard:
            return true;

        default:
            return false;
    }
}

void PDFEstimatorMainWindow::updateEstimate()
{
    m_estimate = m_planSetWidget->calculateEstimate();
    m_unconfirmedPrices = m_planSetWidget->getUnconfirmedPrices(m_estimate);

    // The bid: the estimate with the changes of the job details
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    m_bidResult = planSet.getJob().worksheet.calculate(m_estimate);
    fillEstimateTree();

    m_bidEstimate = createBidEstimate(m_estimate, planSet.getJob().worksheet);

    // Check of the quote, as the proposal does it
    m_checkIssues.clear();
    if (!planSet.isEmpty())
    {
        const pdf::PDFWorksheetJob job = planSet.getJob().worksheet.job.withWording(pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName).quoteWording);
        m_checkIssues = pdf::PDFQuoteCheck::check(m_bidResult, job, m_planSetWidget->getQuoteCheckInputs());
    }

    updateTotal();
    updateSummary();
    updateSteps();
    updateStartPage();
}

pdf::PDFEstimate PDFEstimatorMainWindow::createBidEstimate(const pdf::PDFEstimate& estimate, const pdf::PDFEstimateWorksheet& worksheet)
{
    pdf::PDFEstimate result = estimate;
    result.lines.clear();
    result.unpricedCount = 0;
    result.formulaErrorCount = 0;
    result.placeholderCount = 0;

    for (const pdf::PDFWorksheetRow& row : worksheet.calculate(estimate).rows)
    {
        if (row.excluded || row.estimateLineIndex < 0 || size_t(row.estimateLineIndex) >= estimate.lines.size())
        {
            continue;
        }

        const pdf::PDFEstimateLine& line = estimate.lines[row.estimateLineIndex];
        result.lines.push_back(line);
        if (line.formulaErrorCount > 0)
        {
            result.formulaErrorCount += row.quantityOverridden ? 0 : 1;
        }
        else if (!line.priced)
        {
            ++result.unpricedCount;
        }
        if (row.placeholder)
        {
            ++result.placeholderCount;
        }
    }

    return result;
}

void PDFEstimatorMainWindow::fillEstimateTree()
{
    using Helper = PDFEstimatorWindowHelper;

    // Rows opened by the user stay open
    std::set<QString> expandedKeys;
    std::set<QString> collapsedKeys;
    const bool hadRows = m_estimateModel->rowCount() > 0;
    std::function<void(const QModelIndex&)> collectExpanded = [&](const QModelIndex& parent)
    {
        for (int row = 0; row < m_estimateProxyModel->rowCount(parent); ++row)
        {
            const QModelIndex index = m_estimateProxyModel->index(row, 0, parent);
            if (m_estimateProxyModel->rowCount(index) > 0)
            {
                (m_estimateView->isExpanded(index) ? expandedKeys : collapsedKeys).insert(index.data(Helper::RowKeyRole).toString());
                collectExpanded(index);
            }
        }
    };
    collectExpanded(QModelIndex());

    // The selected row and the place in the list stay, when the estimate is computed again
    const QString currentKey = m_estimateView->currentIndex().siblingAtColumn(0).data(Helper::RowKeyRole).toString();
    const int verticalPosition = m_estimateView->verticalScrollBar()->value();

    m_estimateModel->clear();
    m_estimateModel->setHorizontalHeaderLabels({ tr("Item"), tr("Quantity"), tr("Unit"), tr("Unit Price"), tr("Total"), tr("Category"), tr("Priced By / Note") });

    // Rows of the bid of the lines of the estimate: what the job details changed
    std::vector<const pdf::PDFWorksheetRow*> bidRows(m_estimate.lines.size(), nullptr);
    for (const pdf::PDFWorksheetRow& row : m_bidResult.rows)
    {
        if (row.estimateLineIndex >= 0 && size_t(row.estimateLineIndex) < bidRows.size())
        {
            bidRows[row.estimateLineIndex] = &row;
        }
    }
    auto getAlternateName = [this](const QString& alternateId)
    {
        for (const pdf::PDFWorksheetResult::AlternateTotal& alternate : m_bidResult.alternates)
        {
            if (alternate.alternate.id == alternateId)
            {
                return alternate.alternate.name;
            }
        }
        return QString();
    };

    const QColor attentionColor = Helper::getAttentionColor();
    const QColor changedColor = Helper::getChangedColor();
    const QColor excludedColor = Helper::getExcludedColor();
    const bool hasSpaces = std::any_of(m_estimate.lines.cbegin(), m_estimate.lines.cend(), [](const pdf::PDFEstimateLine& line) { return !line.space.isEmpty(); });
    QStandardItem* spaceItem = nullptr;
    QString currentSpace;

    size_t i = 0;
    while (i < m_estimate.lines.size())
    {
        const pdf::PDFEstimateLine& first = m_estimate.lines[i];
        size_t end = i + 1;
        while (end < m_estimate.lines.size() && Helper::isSameTakeoffRow(first, m_estimate.lines[end]))
        {
            ++end;
        }

        QStandardItem* parent = m_estimateModel->invisibleRootItem();
        if (hasSpaces)
        {
            if (!spaceItem || currentSpace != first.space)
            {
                currentSpace = first.space;
                pdf::PDFReal subtotal = 0.0;
                for (const auto& spaceSubtotal : m_estimate.spaceSubtotals)
                {
                    if (spaceSubtotal.first == currentSpace)
                    {
                        subtotal = spaceSubtotal.second;
                        break;
                    }
                }

                QStringList texts;
                texts << (currentSpace.isEmpty() ? tr("(Outside of the spaces)") : currentSpace) << QString() << QString() << QString() << pdf::PDFEstimator::formatCurrency(subtotal);
                QList<QStandardItem*> row = Helper::createRow(texts, -1, Helper::RowSpace, QStringLiteral("space/") + currentSpace);
                Helper::setRowBold(row);
                m_estimateModel->appendRow(row);
                spaceItem = row.front();
            }
            parent = spaceItem;
        }

        pdf::PDFReal total = 0.0;
        bool isPriced = false;
        bool hasPlaceholder = false;
        int formulaErrorCount = 0;
        int bidRowCount = 0;
        int excludedCount = 0;
        int changedCount = 0;
        QStringList notes;
        for (size_t j = i; j < end; ++j)
        {
            const pdf::PDFEstimateLine& line = m_estimate.lines[j];
            total += line.total;
            isPriced = isPriced || line.priced;
            hasPlaceholder = hasPlaceholder || line.placeholder;
            formulaErrorCount += line.formulaErrorCount;
            if (const pdf::PDFWorksheetRow* bidRow = bidRows[j])
            {
                ++bidRowCount;
                excludedCount += bidRow->excluded ? 1 : 0;
                changedCount += Helper::isChangedInJob(*bidRow) ? 1 : 0;
            }
            if (!line.priced && !line.note.isEmpty() && !notes.contains(line.note))
            {
                notes << line.note;
            }
        }

        const QString key = QStringLiteral("row/%1/%2/%3/%4").arg(first.space, first.takeoffLabel, first.takeoffUnit, first.assemblyId);
        QStringList texts;
        texts << first.takeoffLabel << pdf::PDFMarkupsList::formatValue(first.takeoffQuantity) << first.takeoffUnit;
        if (isPriced)
        {
            texts << (first.takeoffQuantity > 0.0 ? pdf::PDFEstimator::formatCurrency(total / first.takeoffQuantity) : QString());
            texts << pdf::PDFEstimator::formatCurrency(total) << QString();
            QString note = first.assemblyName;
            if (hasPlaceholder)
            {
                note = tr("%1 - placeholder prices").arg(note);
            }
            if (formulaErrorCount > 0)
            {
                note = tr("%1 - formula error").arg(note);
            }
            texts << note;
        }
        else
        {
            texts << QString() << tr("No price") << QString() << (notes.isEmpty() ? tr("Double-click to pick a price") : tr("%1 - double-click to fix it").arg(notes.join(QStringLiteral("; "))));
        }

        // The whole takeoff row left out of the bid in the job details
        const bool isExcluded = bidRowCount > 0 && excludedCount == bidRowCount;
        if (isExcluded)
        {
            texts[Helper::ColumnNote] = tr("Not in the bid - excluded in the job details");
        }
        else if (changedCount > 0)
        {
            texts[Helper::ColumnNote] = tr("%1 - changed in the job details").arg(texts[Helper::ColumnNote]);
        }

        QList<QStandardItem*> takeoffRow = Helper::createRow(texts, int(i), Helper::RowTakeoff, key);
        takeoffRow.front()->setData(!isPriced, Helper::UnpricedRole);
        if (isExcluded)
        {
            Helper::setRowColor(takeoffRow, excludedColor);
            Helper::setRowToolTip(takeoffRow, tr("'%1' is left out of the bid of this job by its check box in the job details. The estimate of the price library still lists it.").arg(first.takeoffLabel));
        }
        else if (!isPriced)
        {
            Helper::setRowColor(takeoffRow, attentionColor);
            Helper::setRowToolTip(takeoffRow, first.assemblyId.isEmpty() ? tr("'%1' has no price: no assembly of the price library has its name. Double-click to pick the assembly pricing it.").arg(first.takeoffLabel)
                                                                        : tr("The assembly '%1' can't price '%2'. Double-click to edit the assembly.").arg(first.assemblyName, first.takeoffLabel));
        }
        else
        {
            if (hasPlaceholder || formulaErrorCount > 0)
            {
                takeoffRow[Helper::ColumnNote]->setForeground(attentionColor);
            }
            else if (changedCount > 0)
            {
                takeoffRow[Helper::ColumnNote]->setForeground(changedColor);
            }
            Helper::setRowToolTip(takeoffRow, changedCount > 0 ? tr("Priced by the assembly '%1'. The job details change it for this job - open the row to see the changed lines.").arg(first.assemblyName)
                                                               : tr("Priced by the assembly '%1'. Open the row to see its material, labor and equipment; double-click to edit the assembly.").arg(first.assemblyName));
        }
        if (hasSpaces)
        {
            // Rows of a space are not bold, the space is
        }
        else
        {
            QFont font = takeoffRow.front()->font();
            font.setBold(true);
            takeoffRow.front()->setFont(font);
        }
        parent->appendRow(takeoffRow);

        for (size_t j = i; j < end; ++j)
        {
            const pdf::PDFEstimateLine& line = m_estimate.lines[j];
            if (!line.priced && line.itemName.isEmpty())
            {
                continue;
            }

            QStringList lineTexts;
            lineTexts << line.itemName << pdf::PDFMarkupsList::formatValue(line.quantity) << line.unit;
            lineTexts << (line.priced ? pdf::PDFPriceListImport::formatUnitCost(line.unitCost) : QString());
            lineTexts << (line.priced ? pdf::PDFEstimator::formatCurrency(line.total) : tr("No price"));
            lineTexts << pdf::PDFEstimator::getCategoryName(line.category);
            QString note = line.note;
            if (line.placeholder)
            {
                note = note.isEmpty() ? tr("Placeholder price") : tr("Placeholder price - %1").arg(note);
            }

            // What the job details do with the line in the bid
            const pdf::PDFWorksheetRow* bidRow = bidRows[j];
            const bool isLineExcluded = bidRow && bidRow->excluded;
            const bool isLineChanged = bidRow && !bidRow->excluded && (bidRow->quantityOverridden || bidRow->unitCostOverridden);
            QStringList jobNotes;
            if (isLineExcluded)
            {
                jobNotes << tr("Not in the bid - excluded in the job details");
            }
            else if (isLineChanged)
            {
                jobNotes << tr("In the bid: %1 %2 at %3 = %4").arg(pdf::PDFMarkupsList::formatValue(bidRow->quantity), bidRow->unit,
                                                                 pdf::PDFPriceListImport::formatUnitCost(bidRow->unitCost), pdf::PDFEstimator::formatCurrency(bidRow->total));
            }
            if (bidRow && !bidRow->excluded && !bidRow->alternateId.isEmpty())
            {
                jobNotes << tr("Alternate '%1'").arg(getAlternateName(bidRow->alternateId));
            }
            if (!jobNotes.isEmpty())
            {
                note = note.isEmpty() ? jobNotes.join(QStringLiteral("; ")) : QStringLiteral("%1; %2").arg(jobNotes.join(QStringLiteral("; ")), note);
            }
            lineTexts << note;

            QList<QStandardItem*> lineRow = Helper::createRow(lineTexts, int(j), Helper::RowLine, QStringLiteral("%1/line/%2/%3").arg(key, line.itemId, line.crewId));
            if (isLineExcluded)
            {
                Helper::setRowColor(lineRow, excludedColor);
                Helper::setRowToolTip(lineRow, tr("The line is left out of the bid of this job by its check box in the job details."));
            }
            else if (!line.priced || line.formulaErrorCount > 0)
            {
                Helper::setRowColor(lineRow, attentionColor);
            }
            else if (isLineChanged)
            {
                lineRow[Helper::ColumnNote]->setForeground(changedColor);
                Helper::setRowToolTip(lineRow, tr("The quantity or the price of the line is changed for this job in the job details. The row shows the takeoff and the price library, the note shows the bid."));
            }
            else if (line.placeholder)
            {
                lineRow[Helper::ColumnUnitPrice]->setForeground(attentionColor);
                lineRow[Helper::ColumnNote]->setForeground(attentionColor);
                Helper::setRowToolTip(lineRow, tr("The price of '%1' is a placeholder - enter the real price in the price library (double-click).").arg(line.itemName));
            }
            else if (!line.formula.isEmpty())
            {
                Helper::setRowToolTip(lineRow, tr("Quantity = %1 for each markup. Double-click to edit the assembly '%2'.").arg(line.formula, line.assemblyName));
            }
            takeoffRow.front()->appendRow(lineRow);
        }

        i = end;
    }

    // Lines of the bid, which are not in the takeoff: lines added in the job details
    // and the lines of the small job rules of the price library
    QStandardItem* jobGroupItem = nullptr;
    pdf::PDFReal jobGroupTotal = 0.0;
    for (const pdf::PDFWorksheetRow& row : m_bidResult.rows)
    {
        if (row.estimateLineIndex >= 0 || (!row.isExtraLine() && !row.rule))
        {
            continue;
        }

        if (!jobGroupItem)
        {
            QList<QStandardItem*> groupRow = Helper::createRow({ tr("Lines of this job (not on the plan)") }, -1, Helper::RowJobGroup, QStringLiteral("job"));
            Helper::setRowBold(groupRow);
            Helper::setRowToolTip(groupRow, tr("Lines added in the job details and the small job rules of the price library (crew-days, travel, minimum charge). "
                                               "They are in the bid, not in the estimate of the takeoff. Double-click to open the job details."));
            m_estimateModel->appendRow(groupRow);
            jobGroupItem = groupRow.front();
        }

        QStringList lineTexts;
        lineTexts << row.description << pdf::PDFMarkupsList::formatValue(row.quantity) << row.unit << pdf::PDFPriceListImport::formatUnitCost(row.unitCost)
                  << pdf::PDFEstimator::formatCurrency(row.total) << pdf::PDFEstimator::getCategoryName(row.category);
        QStringList jobNotes;
        if (row.excluded)
        {
            jobNotes << tr("Not in the bid - excluded in the job details");
        }
        else if (!row.alternateId.isEmpty())
        {
            jobNotes << tr("Alternate '%1'").arg(getAlternateName(row.alternateId));
            const auto it = std::find_if(m_bidResult.alternates.cbegin(), m_bidResult.alternates.cend(), [&row](const pdf::PDFWorksheetResult::AlternateTotal& alternate) { return alternate.alternate.id == row.alternateId; });
            if (it != m_bidResult.alternates.cend() && it->alternate.isInTotal())
            {
                // An accepted alternate is in the bid
                jobGroupTotal += it->alternate.deduct ? -row.total : row.total;
            }
        }
        else
        {
            jobGroupTotal += row.total;
        }
        if (row.placeholder)
        {
            jobNotes << tr("Placeholder price");
        }
        if (!row.note.isEmpty())
        {
            jobNotes << row.note;
        }
        lineTexts << jobNotes.join(QStringLiteral("; "));

        QList<QStandardItem*> lineRow = Helper::createRow(lineTexts, -1, Helper::RowJobLine, QStringLiteral("job/") + (row.isExtraLine() ? row.extraLineId : row.key));
        lineRow.front()->setData(row.extraLineId, Helper::ExtraLineIdRole);
        lineRow.front()->setData(row.key, Helper::BidRowKeyRole);
        if (row.excluded)
        {
            Helper::setRowColor(lineRow, excludedColor);
        }
        else if (row.placeholder)
        {
            lineRow[Helper::ColumnUnitPrice]->setForeground(attentionColor);
            lineRow[Helper::ColumnNote]->setForeground(attentionColor);
        }
        Helper::setRowToolTip(lineRow, row.rule ? tr("Line of the small job rules of the price library (Price Library, Quote & Small Jobs). Double-click to open the job details.")
                                                : tr("Line added in the job details. Double-click to change it there."));
        jobGroupItem->appendRow(lineRow);
    }
    if (jobGroupItem)
    {
        m_estimateModel->item(jobGroupItem->row(), Helper::ColumnTotal)->setText(pdf::PDFEstimator::formatCurrency(jobGroupTotal));
    }

    // Spaces are open, takeoff rows as the user has them (or by the check box)
    const bool showDetails = m_detailsCheckBox->isChecked() || !m_filterEdit->text().trimmed().isEmpty();
    std::function<void(const QModelIndex&)> restoreExpanded = [&](const QModelIndex& parent)
    {
        for (int row = 0; row < m_estimateProxyModel->rowCount(parent); ++row)
        {
            const QModelIndex index = m_estimateProxyModel->index(row, 0, parent);
            if (m_estimateProxyModel->rowCount(index) == 0)
            {
                continue;
            }

            const QString rowKey = index.data(Helper::RowKeyRole).toString();
            const int rowKind = index.data(Helper::RowKindRole).toInt();
            bool isExpanded = rowKind == Helper::RowSpace || rowKind == Helper::RowJobGroup || showDetails;
            if (hadRows && expandedKeys.count(rowKey))
            {
                isExpanded = true;
            }
            else if (hadRows && collapsedKeys.count(rowKey))
            {
                isExpanded = false;
            }
            m_estimateView->setExpanded(index, isExpanded);
            restoreExpanded(index);
        }
    };
    restoreExpanded(QModelIndex());

    m_estimateView->expandAll();
    for (int column = 0; column < Helper::ColumnNote; ++column)
    {
        m_estimateView->resizeColumnToContents(column);

        if (column != Helper::ColumnItem)
        {
            // The numbers are aligned to the right, they would touch the next column
            m_estimateView->setColumnWidth(column, m_estimateView->columnWidth(column) + pdf::PDFWidgetUtils::scaleDPI_x(this, 10));
        }
    }
    m_estimateView->collapseAll();
    restoreExpanded(QModelIndex());

    // The names of the cost lines can be long, but the last column (what prices the row and what
    // is wrong with it) needs its place too
    int otherColumnsWidth = pdf::PDFWidgetUtils::scaleDPI_x(this, 230);
    for (int column = Helper::ColumnItem + 1; column < Helper::ColumnNote; ++column)
    {
        otherColumnsWidth += m_estimateView->columnWidth(column);
    }
    const int maxItemWidth = std::clamp(m_estimateView->viewport()->width() - otherColumnsWidth, pdf::PDFWidgetUtils::scaleDPI_x(this, 180), pdf::PDFWidgetUtils::scaleDPI_x(this, 420));
    m_estimateView->setColumnWidth(Helper::ColumnItem, std::min(m_estimateView->columnWidth(Helper::ColumnItem) + pdf::PDFWidgetUtils::scaleDPI_x(this, 12), maxItemWidth));

    // The row the user worked with is selected again at its place
    if (hadRows && !currentKey.isEmpty())
    {
        std::function<QModelIndex(const QModelIndex&)> findRow = [&](const QModelIndex& parent)
        {
            for (int row = 0; row < m_estimateProxyModel->rowCount(parent); ++row)
            {
                const QModelIndex index = m_estimateProxyModel->index(row, 0, parent);
                if (index.data(Helper::RowKeyRole).toString() == currentKey)
                {
                    return index;
                }
                const QModelIndex childIndex = findRow(index);
                if (childIndex.isValid())
                {
                    return childIndex;
                }
            }
            return QModelIndex();
        };

        const QModelIndex currentIndex = findRow(QModelIndex());
        if (currentIndex.isValid())
        {
            m_estimateView->setCurrentIndex(currentIndex);
        }
    }
    if (hadRows)
    {
        m_estimateView->verticalScrollBar()->setValue(verticalPosition);
    }
}

void PDFEstimatorMainWindow::setDetailsVisible(bool visible)
{
    using Helper = PDFEstimatorWindowHelper;

    if (m_detailsCheckBox->isChecked() != visible)
    {
        m_detailsCheckBox->setChecked(visible);
        return;
    }

    std::function<void(const QModelIndex&)> expand = [&](const QModelIndex& parent)
    {
        for (int row = 0; row < m_estimateProxyModel->rowCount(parent); ++row)
        {
            const QModelIndex index = m_estimateProxyModel->index(row, 0, parent);
            // The spaces and the lines of the job, which are not on the plan, stay open
            const int rowKind = index.data(Helper::RowKindRole).toInt();
            const bool isGroup = rowKind == Helper::RowSpace || rowKind == Helper::RowJobGroup;
            m_estimateView->setExpanded(index, isGroup || visible);
            expand(index);
        }
    };
    expand(QModelIndex());

    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.setValue("Estimator/ShowCostLines", visible);
}

void PDFEstimatorMainWindow::onEstimateActivated(const QModelIndex& index)
{
    using Helper = PDFEstimatorWindowHelper;

    const QModelIndex first = index.siblingAtColumn(0);
    const int rowKind = first.data(Helper::RowKindRole).toInt();
    if (rowKind == Helper::RowJobGroup || rowKind == Helper::RowJobLine)
    {
        // Lines, which are not on the plan, are changed in the job details
        m_planSetWidget->editWorksheet(-1, first.data(Helper::ExtraLineIdRole).toString(), first.data(Helper::BidRowKeyRole).toString());
        return;
    }

    const int lineIndex = first.data(PDFMarkupsListWidget::EstimateLineIndexRole).toInt();
    if (lineIndex < 0 || size_t(lineIndex) >= m_estimate.lines.size())
    {
        return;
    }

    // The estimate is computed again by the edit, so the line is copied
    const pdf::PDFEstimateLine line = m_estimate.lines[lineIndex];
    if (!line.priced && line.assemblyId.isEmpty() && !pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName).isEmpty() &&
        rowKind == Helper::RowTakeoff)
    {
        // A row without an assembly: the user picks one of the price library
        priceTakeoffRows();
        return;
    }

    // A cost line with a placeholder price asks for its real price
    editPriceLibrary(&line, rowKind == Helper::RowLine && line.priced && line.placeholder);
}

bool PDFEstimatorMainWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_estimateView && event->type() == QEvent::KeyPress)
    {
        // Enter does the same as a double-click
        const QKeyEvent* keyEvent = static_cast<const QKeyEvent*>(event);
        if ((keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter) && m_estimateView->currentIndex().isValid())
        {
            onEstimateActivated(m_estimateView->currentIndex());
            return true;
        }
    }

    return BaseClass::eventFilter(watched, event);
}

void PDFEstimatorMainWindow::onEstimateContextMenu(const QPoint& point)
{
    using Helper = PDFEstimatorWindowHelper;

    const QModelIndex index = m_estimateView->indexAt(point).siblingAtColumn(0);
    const int lineIndex = index.isValid() ? index.data(PDFMarkupsListWidget::EstimateLineIndexRole).toInt() : -1;
    const bool hasLine = lineIndex >= 0 && size_t(lineIndex) < m_estimate.lines.size();
    const int rowKind = index.isValid() ? index.data(Helper::RowKindRole).toInt() : -1;

    QMenu menu(this);
    menu.setObjectName("menuEstimatorEstimateContext");
    if (rowKind == Helper::RowJobGroup || rowKind == Helper::RowJobLine)
    {
        menu.addAction(tr("Change in the Job Details..."), this, [this, index]() { onEstimateActivated(index); });
        menu.addSeparator();
    }
    else if (hasLine)
    {
        const pdf::PDFEstimateLine line = m_estimate.lines[lineIndex];
        if (!line.priced && line.assemblyId.isEmpty())
        {
            menu.addAction(tr("Pick a Price for '%1'...").arg(pdf::PDFWidgetUtils::getMenuText(line.takeoffLabel)), this, &PDFEstimatorMainWindow::priceTakeoffRows);
            menu.addAction(tr("Create an Assembly for '%1'...").arg(pdf::PDFWidgetUtils::getMenuText(line.takeoffLabel)), this, [this, line]() { editPriceLibrary(&line); });
        }
        else
        {
            if (canPickOtherAssembly(line))
            {
                menu.addAction(tr("Price '%1' by Another Assembly...").arg(pdf::PDFWidgetUtils::getMenuText(line.takeoffLabel)), this, [this, line]() { pickOtherAssembly(line); })
                    ->setToolTip(tr("Use it when a wrong assembly was picked for this takeoff row"));
            }
            menu.addAction(tr("Edit Assembly '%1'...").arg(pdf::PDFWidgetUtils::getMenuText(line.assemblyName)), this, [this, line]() { editPriceLibrary(&line); });
        }
        if (line.priced && rowKind == Helper::RowLine && !line.itemId.isEmpty() && !line.itemId.startsWith(QLatin1String(pdf::PDFEstimator::LABOR_LINE_PREFIX)))
        {
            menu.addAction(tr("Change the Price of '%1' in the Price Library...").arg(pdf::PDFWidgetUtils::getMenuText(line.itemName)), this, [this, line]() { editPriceLibrary(&line, true); });
        }
        menu.addAction(tr("Change Quantity or Price for This Job..."), this, [this, lineIndex]() { m_planSetWidget->editWorksheet(lineIndex); })
            ->setToolTip(tr("Job Details change this job only, the price library stays as it is"));
        menu.addSeparator();
    }
    menu.addAction(tr("Open All Rows"), this, [this]() { setDetailsVisible(true); });
    menu.addAction(tr("Close All Rows"), this, [this]() { setDetailsVisible(false); });
    menu.setToolTipsVisible(true);
    menu.exec(m_estimateView->viewport()->mapToGlobal(point));
}

QWidget* PDFEstimatorMainWindow::createStepBar()
{
    QFrame* bar = new QFrame(this);
    bar->setObjectName("estimatorStepBar");
    bar->setFrameShape(QFrame::NoFrame);
    bar->setAutoFillBackground(true);
    QPalette barPalette = bar->palette();
    barPalette.setColor(QPalette::Window, barPalette.color(QPalette::Base));
    bar->setPalette(barPalette);

    QHBoxLayout* layout = new QHBoxLayout(bar);
    const int margin = pdf::PDFWidgetUtils::scaleDPI_x(this, 6);
    layout->setContentsMargins(margin, margin / 2, margin, margin / 2);
    layout->setSpacing(0);

    const std::array<const char*, size_t(Step::Count)> objectNames = { "estimatorStepPlans", "estimatorStepPrices", "estimatorStepJobDetails", "estimatorStepCheck", "estimatorStepQuote" };
    const int iconSize = pdf::PDFWidgetUtils::scaleDPI_x(this, 28);
    for (size_t i = 0; i < size_t(Step::Count); ++i)
    {
        if (i > 0)
        {
            QLabel* arrow = new QLabel(QString(QChar(0x203A)), bar);
            QFont arrowFont = arrow->font();
            arrowFont.setPointSizeF(arrowFont.pointSizeF() * 1.6);
            arrow->setFont(arrowFont);
            arrow->setEnabled(false);
            layout->addWidget(arrow);
        }

        QToolButton* button = new QToolButton(bar);
        button->setObjectName(objectNames[i]);
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setAutoRaise(true);
        button->setIconSize(QSize(iconSize, iconSize));
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        button->setMinimumWidth(1);
        const Step step = Step(i);
        connect(button, &QToolButton::clicked, this, [this, step]() { activateStep(step); });
        layout->addWidget(button, 1);
        m_stepButtons[i] = button;
    }

    m_stepButtons[size_t(Step::Plans)]->setToolTip(tr("The PDF files of the job and their takeoff, counted and measured in PDF4QT Editor"));
    m_stepButtons[size_t(Step::Prices)]->setToolTip(tr("Every takeoff item needs an assembly of the price library with real prices"));
    m_stepButtons[size_t(Step::JobDetails)]->setToolTip(tr("Everything special about this job: lines not on the plan, quantities and prices of this job, alternates and options, "
                                                           "markups, bond and contingency, and the texts of the proposal"));
    m_stepButtons[size_t(Step::Check)]->setToolTip(tr("What to look at before the quote goes out"));
    m_stepButtons[size_t(Step::Quote)]->setToolTip(tr("Proposal as a PDF file, the quote text for QuickBooks, a file for the accounting program, the bid and the estimate in Excel, reports"));
    return bar;
}

PDFEstimatorMainWindow::Step PDFEstimatorMainWindow::getNextStep() const
{
    for (Step step : { Step::Plans, Step::Prices, Step::JobDetails, Step::Check })
    {
        if (m_stepInfos[size_t(step)].state != StepState::Done)
        {
            return step;
        }
    }
    return Step::Quote;
}

void PDFEstimatorMainWindow::updateSteps()
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    const bool isEmpty = planSet.isEmpty();
    const bool libraryEmpty = pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName).isEmpty();
    const int markupCount = int(m_planSetWidget->getMarkups().size());

    // Plans
    StepInfo& plans = m_stepInfos[size_t(Step::Plans)];
    if (isEmpty)
    {
        plans = { StepState::ToDo, tr("Open the plans") };
    }
    else if (m_planSetWidget->isRefreshing())
    {
        plans = { StepState::ToDo, tr("Reading the plans...") };
    }
    else if (!m_estimate.unreadFiles.isEmpty())
    {
        plans = { StepState::Attention, tr("%1 of %2 file(s) can't be read").arg(m_estimate.unreadFiles.size()).arg(planSet.getFileCount()) };
    }
    else if (markupCount == 0)
    {
        plans = { StepState::Attention, tr("No takeoff in the plans yet") };
    }
    else
    {
        plans = { StepState::Done, tr("%1, %2").arg(tr("%n file(s)", nullptr, int(planSet.getFileCount())), tr("%n markup(s)", nullptr, markupCount)) };
    }

    // Prices
    StepInfo& prices = m_stepInfos[size_t(Step::Prices)];
    if (!pdf::PDFEstimateLibrary::getFileError(m_estimateLibraryFileName).isEmpty())
    {
        prices = { StepState::Attention, tr("The price library can't be read") };
    }
    else if (libraryEmpty)
    {
        prices = { StepState::Attention, tr("The price library is empty") };
    }
    else if (isEmpty || plans.state != StepState::Done)
    {
        prices = { StepState::ToDo, tr("Price library") };
    }
    else if (m_bidEstimate.unpricedCount > 0)
    {
        prices = { StepState::Attention, tr("%n item(s) without a price", nullptr, m_bidEstimate.unpricedCount) };
    }
    else if (m_bidEstimate.formulaErrorCount > 0)
    {
        prices = { StepState::Attention, tr("%n formula error(s)", nullptr, m_bidEstimate.formulaErrorCount) };
    }
    else if (!m_unconfirmedPrices.empty())
    {
        prices = { StepState::Attention, tr("%n price(s) to confirm", nullptr, int(m_unconfirmedPrices.size())) };
    }
    else if (m_bidEstimate.placeholderCount > 0)
    {
        prices = { StepState::Attention, tr("%n placeholder price(s)", nullptr, m_bidEstimate.placeholderCount) };
    }
    else
    {
        prices = { StepState::Done, tr("Everything has a price") };
    }

    // Job details
    StepInfo& details = m_stepInfos[size_t(Step::JobDetails)];
    const pdf::PDFEstimateWorksheet worksheet = planSet.getJob().worksheet;
    if (isEmpty)
    {
        details = { StepState::Disabled, tr("Lines, markups, proposal texts") };
    }
    else if (worksheet.isEmpty())
    {
        details = { StepState::ToDo, tr("Add lines, markups and texts") };
    }
    else
    {
        // The quote needs to know the job and who gets it
        const QString bid = pdf::PDFEstimator::formatCurrency(worksheet.calculate(m_estimate).total);
        if (worksheet.job.projectName.trimmed().isEmpty())
        {
            details = { StepState::ToDo, tr("Bid %1, no project name yet").arg(bid) };
        }
        else if (worksheet.job.client.trimmed().isEmpty())
        {
            details = { StepState::ToDo, tr("Bid %1, no client yet").arg(bid) };
        }
        else
        {
            details = { StepState::Done, tr("Bid %1").arg(bid) };
        }
    }

    // Check
    StepInfo& check = m_stepInfos[size_t(Step::Check)];
    const int errorCount = int(std::count_if(m_checkIssues.cbegin(), m_checkIssues.cend(), [](const pdf::PDFQuoteCheckIssue& issue) { return issue.severity == pdf::PDFQuoteCheckIssue::Severity::Error; }));
    const int warningCount = int(m_checkIssues.size()) - errorCount;
    if (isEmpty)
    {
        check = { StepState::Disabled, tr("Before sending") };
    }
    else if (m_planSetWidget->isRefreshing())
    {
        check = { StepState::ToDo, tr("Reading the plans...") };
    }
    else if (errorCount > 0)
    {
        check = { StepState::Attention, tr("%n problem(s) to solve", nullptr, errorCount) };
    }
    else if (warningCount > 0)
    {
        check = { StepState::Attention, tr("%n thing(s) to look at", nullptr, warningCount) };
    }
    else
    {
        check = { StepState::Done, tr("Ready to send") };
    }

    // Quote
    m_stepInfos[size_t(Step::Quote)] = { isEmpty ? StepState::Disabled : StepState::ToDo, tr("Proposal, QuickBooks, Excel") };

    const std::array<QString, size_t(Step::Count)> names = { tr("Plans"), tr("Prices"), tr("Job Details"), tr("Check"), tr("Quote") };
    const Step nextStep = getNextStep();
    for (size_t i = 0; i < size_t(Step::Count); ++i)
    {
        const StepInfo& info = m_stepInfos[i];
        const bool isNext = Step(i) == nextStep && info.state != StepState::Disabled;
        QToolButton* button = m_stepButtons[i];
        button->setText(QStringLiteral(" %1\n %2").arg(names[i], info.text));
        button->setIcon(PDFEstimatorWindowHelper::createStepIcon(this, info.state, int(i) + 1, isNext));
        button->setEnabled(info.state != StepState::Disabled);
        QFont font = this->font();
        font.setBold(isNext);
        button->setFont(font);
    }

    updateActions();
}

void PDFEstimatorMainWindow::activateStep(Step step)
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    switch (step)
    {
        case Step::Plans:
        {
            if (planSet.isEmpty())
            {
                onOpenTriggered();
            }
            else
            {
                m_tabWidget->setCurrentWidget(m_planSetWidget);
            }
            break;
        }

        case Step::Prices:
        {
            m_tabWidget->setCurrentIndex(0);
            if (!pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName).isEmpty() && !PDFPriceTakeoffDialog::getUnpricedRows(m_bidEstimate).empty())
            {
                priceTakeoffRows();
            }
            else if (m_bidEstimate.formulaErrorCount == 0 && !m_unconfirmedPrices.empty())
            {
                confirmPrices();
            }
            else
            {
                fixPrices();
            }
            break;
        }

        case Step::JobDetails:
        {
            if (!planSet.isEmpty())
            {
                m_planSetWidget->onEditWorksheetTriggered();
            }
            break;
        }

        case Step::Check:
        {
            if (!planSet.isEmpty())
            {
                showQuoteCheck();
            }
            break;
        }

        case Step::Quote:
        {
            if (!planSet.isEmpty())
            {
                QToolButton* button = m_stepButtons[size_t(Step::Quote)];
                m_quoteMenu->popup(button->mapToGlobal(QPoint(0, button->height())));
            }
            break;
        }

        default:
            break;
    }
}

void PDFEstimatorMainWindow::showQuoteCheck()
{
    if (m_planSetWidget->getPlanSet().isEmpty())
    {
        QMessageBox::information(this, tr("Check Quote"), tr("Open a PDF file with the takeoff or a job first."));
        return;
    }

    QDialog dialog(this);
    dialog.setObjectName("estimatorQuoteCheckDialog");
    dialog.setWindowTitle(tr("Check Quote Before Sending"));

    const int errorCount = int(std::count_if(m_checkIssues.cbegin(), m_checkIssues.cend(), [](const pdf::PDFQuoteCheckIssue& issue) { return issue.severity == pdf::PDFQuoteCheckIssue::Severity::Error; }));
    QLabel* label = new QLabel(&dialog);
    label->setObjectName("estimatorQuoteCheckLabel");
    label->setWordWrap(true);
    if (m_checkIssues.empty())
    {
        label->setText(tr("<b>No problems found.</b> The quote is ready to send."));
    }
    else if (errorCount > 0)
    {
        label->setText(tr("<b>The quote is not ready.</b> Solve the problems marked in red; look at the others before you send the quote."));
    }
    else
    {
        label->setText(tr("<b>Look at these before you send the quote.</b> None of them stops the proposal."));
    }

    QListWidget* list = new QListWidget(&dialog);
    list->setObjectName("estimatorQuoteCheckList");
    list->setWordWrap(true);
    list->setSelectionMode(QAbstractItemView::NoSelection);
    list->setFocusPolicy(Qt::NoFocus);
    list->setVisible(!m_checkIssues.empty());
    for (const pdf::PDFQuoteCheckIssue& issue : m_checkIssues)
    {
        const bool isError = issue.severity == pdf::PDFQuoteCheckIssue::Severity::Error;
        QListWidgetItem* item = new QListWidgetItem(style()->standardIcon(isError ? QStyle::SP_MessageBoxCritical : QStyle::SP_MessageBoxWarning), issue.message, list);
        if (isError)
        {
            item->setForeground(QColor(198, 40, 40));
        }
    }

    // What solves the problems
    enum class Action { None, Prices, Worksheet, Plans, Proposal };
    Action action = Action::None;
    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    auto addButton = [&](const QString& text, const char* objectName, const QString& toolTip, Action buttonAction)
    {
        QPushButton* button = buttonBox->addButton(text, QDialogButtonBox::ActionRole);
        button->setObjectName(objectName);
        button->setToolTip(toolTip);
        connect(button, &QPushButton::clicked, &dialog, [&action, &dialog, buttonAction]() { action = buttonAction; dialog.accept(); });
    };
    if (m_bidEstimate.unpricedCount > 0 || m_bidEstimate.placeholderCount > 0 || !m_unconfirmedPrices.empty())
    {
        addButton(tr("Fix Prices..."), "estimatorQuoteCheckPricesButton", tr("Pick the assemblies of the items without a price, confirm the prices remembered from earlier jobs, or enter the real prices in the price library"), Action::Prices);
    }
    addButton(tr("Job Details..."), "estimatorQuoteCheckWorksheetButton", tr("Addenda, open questions, drawings and revision, not-to-exceed quantities and excluded lines are in the job details"), Action::Worksheet);
    addButton(tr("Plans and Takeoff"), "estimatorQuoteCheckPlansButton", tr("Sheets, markups and counts of the job"), Action::Plans);
    addButton(tr("Write Proposal..."), "estimatorQuoteCheckProposalButton", tr("Proposal as a PDF file"), Action::Proposal);
    connect(buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    layout->addWidget(label);
    layout->addWidget(list, 1);
    layout->addWidget(buttonBox);
    dialog.resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(640, m_checkIssues.empty() ? 140 : 360)));

    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    switch (action)
    {
        case Action::Prices:
            activateStep(Step::Prices);
            break;

        case Action::Worksheet:
            activateStep(Step::JobDetails);
            break;

        case Action::Plans:
            activateStep(Step::Plans);
            break;

        case Action::Proposal:
            m_planSetWidget->onExportProposalTriggered();
            break;

        default:
            break;
    }
}

bool PDFEstimatorMainWindow::copyQuoteText()
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    if (planSet.isEmpty())
    {
        QMessageBox::information(this, tr("Copy Quote Text"), tr("Open a PDF file with the takeoff or a job first."));
        return false;
    }

    const pdf::PDFWorksheetResult bid = planSet.getJob().worksheet.calculate(m_estimate);
    if (!bid.isFinalQuoteAllowed())
    {
        QMessageBox::warning(this, tr("Copy Quote Text"), bid.getFinalQuoteError());
        return false;
    }

    // The text goes to the customer as the proposal does, so it is checked as well
    if (!m_checkIssues.empty() &&
        QMessageBox::question(this, tr("Copy Quote Text"), tr("%1\n\nCopy the quote text anyway?").arg(pdf::PDFQuoteCheck::getText(m_checkIssues))) != QMessageBox::Yes)
    {
        return false;
    }

    const pdf::PDFWorksheetJob job = planSet.getJob().worksheet.job.withWording(pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName).quoteWording);
    QGuiApplication::clipboard()->setText(pdf::PDFEstimateWorksheet::createQuoteText(bid, job));
    statusBar()->showMessage(tr("The quote text is in the clipboard - paste it into the estimate of QuickBooks."), 10000);
    return true;
}

void PDFEstimatorMainWindow::exportToAccounting()
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    if (planSet.isEmpty())
    {
        QMessageBox::information(this, tr("Export to Accounting"), tr("Open a PDF file with the takeoff or a job first."));
        return;
    }

    const pdf::PDFWorksheetResult bid = planSet.getJob().worksheet.calculate(m_estimate);
    if (!bid.unreadFiles.isEmpty())
    {
        QMessageBox::warning(this, tr("Export to Accounting"), pdf::PDFEstimator::getUnreadFilesError(bid.unreadFiles));
        return;
    }

    const pdf::PDFWorksheetJob job = planSet.getJob().worksheet.job.withWording(pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName).quoteWording);
    PDFAccountingExportDialog dialog(bid, job, this);
    dialog.setDefaultFileName(getDefaultExportFileName(QString()));
    dialog.exec();
}

void PDFEstimatorMainWindow::updateSummary()
{
    using Helper = PDFEstimatorWindowHelper;

    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    if (planSet.isEmpty())
    {
        m_summaryLabel->clear();
        return;
    }

    const QString attention = Helper::getAttentionColor().name();
    QString html = QStringLiteral("<h3>%1</h3><table width=\"100%\" cellspacing=\"0\" cellpadding=\"2\">").arg(tr("Estimate").toHtmlEscaped());
    for (size_t i = 0; i < m_estimate.categoryTotals.size(); ++i)
    {
        if (m_estimate.categoryTotals[i] != 0.0)
        {
            html += Helper::createSummaryRow(pdf::PDFEstimator::getCategoryName(pdf::PDFCostCategory(i)), pdf::PDFEstimator::formatCurrency(m_estimate.categoryTotals[i]));
        }
    }
    html += Helper::createSummaryRow(tr("Subtotal"), pdf::PDFEstimator::formatCurrency(m_estimate.subtotal), true);
    html += Helper::createSummaryRow(tr("Sales tax on material (%1 %)").arg(pdf::PDFMarkupsList::formatValue(m_estimate.materialTaxPercent)), pdf::PDFEstimator::formatCurrency(m_estimate.tax));
    html += Helper::createSummaryRow(tr("Overhead and profit (%1 %)").arg(pdf::PDFMarkupsList::formatValue(m_estimate.markupPercent)), pdf::PDFEstimator::formatCurrency(m_estimate.markup));
    html += QStringLiteral("</table><hr/><table width=\"100%\" cellspacing=\"0\" cellpadding=\"2\">");
    html += Helper::createSummaryRow(tr("Total"), pdf::PDFEstimator::formatCurrency(m_estimate.total), true);
    if (m_estimate.laborHours > 0.0)
    {
        html += Helper::createSummaryRow(tr("Labor"), tr("%1 hr").arg(pdf::PDFMarkupsList::formatValue(m_estimate.laborHours)));
    }
    html += QStringLiteral("</table>");

    const pdf::PDFEstimateWorksheet worksheet = planSet.getJob().worksheet;
    const bool hasRuleLines = std::any_of(m_bidResult.rows.cbegin(), m_bidResult.rows.cend(), [](const pdf::PDFWorksheetRow& row) { return row.rule && row.isInBid(); });
    if (!worksheet.isEmpty() || hasRuleLines)
    {
        QString bidText = tr("The estimate with the changes of the <a href=\"worksheet\">job details</a>: extra lines, quantities and prices of this job, markups, bond and contingency.");
        if (hasRuleLines)
        {
            // The rules change the bid of a job without any job details
            bidText += QStringLiteral(" ") + tr("The small job rules of the price library (crew-days, travel, minimum charge) are in it too, see the lines of this job below the estimate.");
        }
        html += QStringLiteral("<h3>%1</h3><p style=\"font-size:x-large\"><b>%2</b></p><p>%3</p>")
                .arg(tr("Bid of this job").toHtmlEscaped(), pdf::PDFEstimator::formatCurrency(m_bidResult.total).toHtmlEscaped(), bidText);
    }
    else
    {
        html += QStringLiteral("<p>%1</p>").arg(tr("The bid is the estimate, until you change it in the <a href=\"worksheet\">job details</a>: extra lines, markups, alternates, bond and contingency."));
    }

    // What needs attention
    QStringList warnings;
    if (!m_estimate.unreadFiles.isEmpty())
    {
        warnings << (m_planSetWidget->isRefreshing() ? tr("The plans are being read...") : pdf::PDFEstimator::getUnreadFilesError(m_estimate.unreadFiles).toHtmlEscaped());
    }

    if (m_bidEstimate.unpricedCount > 0)
    {
        warnings << tr("%n takeoff item(s) without a price - <a href=\"prices\">pick their prices</a>", nullptr, m_bidEstimate.unpricedCount);
    }
    if (!m_unconfirmedPrices.empty())
    {
        warnings << tr("%n price(s) used as on an earlier job - <a href=\"confirm\">confirm them for this job</a>", nullptr, int(m_unconfirmedPrices.size()));
    }
    if (m_bidEstimate.formulaErrorCount > 0)
    {
        warnings << tr("%n formula error(s) - see the orange lines", nullptr, m_bidEstimate.formulaErrorCount);
    }
    if (m_bidEstimate.placeholderCount > 0)
    {
        warnings << tr("%n line(s) priced by placeholder prices - no final quote until they are <a href=\"placeholders\">replaced</a>", nullptr, m_bidEstimate.placeholderCount);
    }
    if (m_estimate.rejectedCount > 0)
    {
        warnings << tr("%n rejected markup(s) are not priced", nullptr, m_estimate.rejectedCount);
    }
    if (!m_checkIssues.empty())
    {
        warnings << tr("<a href=\"check\">%n thing(s) to check</a> before sending", nullptr, int(m_checkIssues.size()));
    }
    if (!warnings.isEmpty())
    {
        html += QStringLiteral("<h3>%1</h3>").arg(tr("Needs attention").toHtmlEscaped());
        for (const QString& warning : warnings)
        {
            html += QStringLiteral("<p style=\"color:%1\">%2</p>").arg(attention, warning);
        }
    }

    m_summaryLabel->setText(html);
}

void PDFEstimatorMainWindow::updateTotal()
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    QString text;
    if (planSet.isEmpty())
    {
        text = tr("Open a PDF file with the takeoff (drawn and measured in PDF4QT Editor) or a job, which lists the PDF files of the plan set.");
    }
    else if (pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName).isEmpty())
    {
        text = tr("The price library is empty, the estimate can't be priced.");
    }
    else
    {
        text = tr("Total: %1").arg(pdf::PDFEstimator::formatCurrency(m_estimate.total));
        if (!m_estimate.unreadFiles.isEmpty() && !m_planSetWidget->isRefreshing())
        {
            text += QStringLiteral("    ") + tr("Without the takeoff of %n plan file(s), which can't be read", nullptr, int(m_estimate.unreadFiles.size()));
        }

        if (m_estimate.laborHours > 0.0)
        {
            text += QStringLiteral("    ") + tr("Labor: %1 hr").arg(pdf::PDFMarkupsList::formatValue(m_estimate.laborHours));
        }
        if (m_bidEstimate.unpricedCount > 0)
        {
            text += QStringLiteral("    ") + tr("%n takeoff item(s) without a price - double-click to add an assembly", nullptr, m_bidEstimate.unpricedCount);
        }
        if (m_bidEstimate.formulaErrorCount > 0)
        {
            text += QStringLiteral("    ") + tr("%n formula error(s) - see the lines marked with the error", nullptr, m_bidEstimate.formulaErrorCount);
        }
        if (m_bidEstimate.placeholderCount > 0)
        {
            text += QStringLiteral("    ") + tr("%n line(s) priced by placeholder prices - no final quote until they are replaced", nullptr, m_bidEstimate.placeholderCount);
        }

        // The small job rules of the price library change the bid of a job without any job details
        const pdf::PDFEstimateWorksheet worksheet = planSet.getJob().worksheet;
        const bool hasRuleLines = std::any_of(m_bidResult.rows.cbegin(), m_bidResult.rows.cend(), [](const pdf::PDFWorksheetRow& row) { return row.rule && row.isInBid(); });
        if (!worksheet.isEmpty() || hasRuleLines)
        {
            text += QStringLiteral("    ") + tr("Bid: %1").arg(pdf::PDFEstimator::formatCurrency(m_bidResult.total));
        }
    }
    m_totalLabel->setText(text);
    updateGuide();
}

void PDFEstimatorMainWindow::updateGuide()
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    const bool libraryEmpty = pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName).isEmpty();
    const std::vector<PDFPriceTakeoffDialog::Row> unpricedRows = PDFPriceTakeoffDialog::getUnpricedRows(m_bidEstimate);

    const QString libraryError = pdf::PDFEstimateLibrary::getFileError(m_estimateLibraryFileName);

    // Plans, which are read and have nothing counted or measured in them
    const bool isTakeoffMissing = !planSet.isEmpty() && !m_planSetWidget->isRefreshing() && m_estimate.unreadFiles.isEmpty() && m_planSetWidget->getMarkups().empty();
    m_guideEditorButton->setVisible(false);
    if (isTakeoffMissing && libraryError.isEmpty())
    {
        m_guideLabel->setText(tr("<b>These plans have no takeoff yet, so there is nothing to price.</b> Open them in PDF4QT Editor, set the scale, count the fixtures "
                                 "and poles, measure the trenches and conduit, and save. The estimate follows each saving by itself."));
        for (QPushButton* button : { m_restoreLibraryButton, m_guidePriceLibraryButton, m_loadStarterButton, m_importPriceListButton, m_priceRowsButton, m_confirmPricesButton })
        {
            button->setVisible(false);
        }
        m_guideEditorButton->setVisible(true);
        m_guideEditorButton->setDefault(true);
        m_guideFrame->show();
        return;
    }

    if (planSet.isEmpty() || (!libraryEmpty && unpricedRows.empty() && m_unconfirmedPrices.empty()))
    {
        m_guideFrame->hide();
        return;
    }

    // List of the takeoff labels, long lists are cut
    auto getLabelsText = [](const QStringList& allLabels)
    {
        constexpr int MAX_LABELS = 5;
        const QString labelsText = allLabels.mid(0, MAX_LABELS).join(QStringLiteral(", ")).toHtmlEscaped();
        const int otherCount = int(allLabels.size()) - MAX_LABELS;
        return otherCount > 0 ? tr("%1 and %n more", nullptr, otherCount).arg(labelsText) : labelsText;
    };

    QString text;
    if (pdf::PDFEstimateLibrary::isChosenLibraryMissing(m_estimateLibraryFileName))
    {
        text = tr("<b>%1</b> The estimate has no prices until the file is available again. Connect the drive or the folder, "
                  "or click Price Library to show where the file is now.").arg(libraryError.toHtmlEscaped());
    }
    else if (!libraryError.isEmpty())
    {
        text = tr("<b>%1</b> Nothing is written into the file, so your prices are not lost. Put back an older version of the file "
                  "(OneDrive keeps the version history of its files) or restore the last backup of the program.").arg(libraryError.toHtmlEscaped());
    }
    else if (libraryEmpty)
    {
        text = tr("<b>The estimate is $0, because your price library is empty.</b> The takeoff is read, but nothing has a price yet. "
                  "Load the site lighting and electrical starter library (poles, fixtures, conduit and wire, trenching, bores, handholes, "
                  "panels and restoration with typical material prices and labor hours) and change the prices to yours later, "
                  "or import the price list of your supplier.");
    }
    else if (unpricedRows.empty())
    {
        QStringList labels;
        for (const pdf::PDFEstimateLine& line : m_unconfirmedPrices)
        {
            labels << line.takeoffLabel.trimmed();
        }
        text = tr("<b>%n price(s) come from an earlier job:</b> %1. The same name can be another fixture on this job, so check them once. "
                  "The answer is kept with this job.", nullptr, int(m_unconfirmedPrices.size())).arg(getLabelsText(labels));
    }
    else
    {
        QStringList labels;
        for (const PDFPriceTakeoffDialog::Row& row : unpricedRows)
        {
            labels << row.label;
        }
        text = tr("<b>%n takeoff row(s) have no price:</b> %1. No assembly of the price library has this name. "
                  "Pick the assembly that prices each row - the price library remembers it for the next jobs.", nullptr, int(unpricedRows.size()))
               .arg(getLabelsText(labels));
    }

    m_guideLabel->setText(text);
    m_restoreLibraryButton->setVisible(!libraryError.isEmpty() && pdf::PDFEstimateLibrary::hasBackup(m_estimateLibraryFileName));
    m_guidePriceLibraryButton->setVisible(libraryError.isEmpty() || pdf::PDFEstimateLibrary::isChosenLibraryMissing(m_estimateLibraryFileName));
    m_loadStarterButton->setVisible(libraryEmpty && libraryError.isEmpty());
    m_importPriceListButton->setVisible(libraryEmpty && libraryError.isEmpty());
    m_priceRowsButton->setVisible(!libraryEmpty && !unpricedRows.empty());
    m_confirmPricesButton->setVisible(!libraryEmpty && unpricedRows.empty() && !m_unconfirmedPrices.empty());
    m_confirmPricesButton->setDefault(!libraryEmpty && unpricedRows.empty());
    m_loadStarterButton->setDefault(libraryEmpty);
    m_priceRowsButton->setDefault(!libraryEmpty);
    m_guideFrame->show();
}

void PDFEstimatorMainWindow::setPriceLibrary(const pdf::PDFEstimateLibrary& library)
{
    if (!pdf::PDFEstimateLibrary::save(library, m_estimateLibraryFileName))
    {
        QMessageBox::critical(this, tr("Price Library"), tr("Can't write the file '%1'.").arg(QDir::toNativeSeparators(getEstimateLibraryFileName())));
    }

    updateWatchedFiles();
    updateEstimate();
    m_planSetWidget->updateJobView();
}

bool PDFEstimatorMainWindow::checkPriceLibraryFile()
{
    if (pdf::PDFEstimateLibrary::getFileError(m_estimateLibraryFileName).isEmpty())
    {
        return true;
    }

    if (!PDFEstimateLibraryDialog::checkLibraryFile(this, m_estimateLibraryFileName, tr("Put back an older version of the file, or restore the last backup of the program (button above the estimate).")))
    {
        return false;
    }

    // Another file of the price library was chosen
    updateWatchedFiles();
    updateEstimate();
    m_planSetWidget->updateJobView();
    return true;
}

void PDFEstimatorMainWindow::restorePriceLibrary()
{
    if (!pdf::PDFEstimateLibrary::restoreBackup(m_estimateLibraryFileName))
    {
        QMessageBox::critical(this, tr("Price Library"), tr("The backup of the price library can't be restored."));
        return;
    }

    updateEstimate();
    m_planSetWidget->updateJobView();
    statusBar()->showMessage(tr("The price library has been restored from its last backup - check the prices changed most recently."), 15000);
}

bool PDFEstimatorMainWindow::loadStarterLibrary()
{
    if (!checkPriceLibraryFile())
    {
        return false;
    }

    const pdf::PDFTakeoffTemplates templates = pdf::PDFTakeoffTemplateManager::getBuiltInTemplates();
    if (templates.empty())
    {
        return false;
    }

    const pdf::PDFTakeoffTemplate& starter = templates.front();
    pdf::PDFEstimateLibrary library = pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName);
    bool isTakeoffItemsRead = false;
    pdf::PDFTakeoffItemLibrary takeoffItems = pdf::PDFTakeoffItemLibrary::load(m_takeoffItemLibraryFileName, &isTakeoffItemsRead);
    if (!isTakeoffItemsRead)
    {
        // A damaged file is not replaced by the starter items only
        QMessageBox::critical(this, tr("Load Starter Library"), tr("The takeoff items can't be read, the starter library has not been loaded. The file is probably damaged - put back an older version of it."));
        return false;
    }

    const pdf::PDFTakeoffTemplateApplyResult result = pdf::PDFTakeoffTemplateManager::apply(starter, takeoffItems, library, false);

    // The takeoff items are written first, so a failure leaves the price library as it was
    if (!pdf::PDFTakeoffItemLibrary::save(takeoffItems, m_takeoffItemLibraryFileName) ||
        !pdf::PDFEstimateLibrary::save(library, m_estimateLibraryFileName))
    {
        QMessageBox::critical(this, tr("Load Starter Library"), tr("The libraries can't be written, the starter library has not been loaded."));
        return false;
    }

    updateEstimate();
    m_planSetWidget->updateJobView();
    statusBar()->showMessage(tr("%1 loaded: %2").arg(starter.name, result.getSummary().split(QLatin1Char('\n'), Qt::SkipEmptyParts).join(QStringLiteral("; "))), 15000);
    return true;
}

void PDFEstimatorMainWindow::priceTakeoffRows()
{
    if (!checkPriceLibraryFile())
    {
        return;
    }

    const std::vector<PDFPriceTakeoffDialog::Row> rows = PDFPriceTakeoffDialog::getUnpricedRows(m_bidEstimate);
    if (rows.empty())
    {
        QMessageBox::information(this, tr("Price Takeoff Rows"), tr("Every takeoff row of the estimate has an assembly."));
        return;
    }

    const pdf::PDFEstimateLibrary library = m_planSetWidget->getJobPriceLibrary();
    PDFPriceTakeoffDialog dialog(library, rows, this,
                                 [this](const pdf::PDFEstimateLibrary& changedLibrary) { return m_planSetWidget->calculateEstimate(changedLibrary); });
    if (dialog.exec() == QDialog::Accepted && dialog.getPricedRowCount() > 0)
    {
        std::vector<PickedAssembly> pickedAssemblies;
        for (int row = 0; row < int(rows.size()); ++row)
        {
            if (const pdf::PDFAssembly* assembly = library.findAssembly(dialog.getAssembly(row)))
            {
                pickedAssemblies.push_back({ rows[row].label, assembly->basis, assembly->id });
            }
        }
        setPickedAssemblies(pickedAssemblies);
    }
}

void PDFEstimatorMainWindow::setPickedAssemblies(const std::vector<PickedAssembly>& pickedAssemblies)
{
    // The price library offers the assembly picked last in the next job, a label without
    // a price in this job stays as it was picked for the other jobs
    const pdf::PDFEstimateLibrary oldLibrary = pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName);
    pdf::PDFEstimateLibrary library = oldLibrary;
    pdf::PDFPlanSetJob job = m_planSetWidget->getJob();
    for (const PickedAssembly& pickedAssembly : pickedAssemblies)
    {
        job.setLabelAssembly(pickedAssembly.label, pickedAssembly.basis, pickedAssembly.assemblyId);
        if (!pickedAssembly.assemblyId.isEmpty())
        {
            library.setAliasAssembly(pickedAssembly.label, pickedAssembly.basis, pickedAssembly.assemblyId);
        }
    }

    m_planSetWidget->setJob(job);
    if (!(library == oldLibrary))
    {
        setPriceLibrary(library);
    }
}

bool PDFEstimatorMainWindow::pickAssemblies(const std::vector<pdf::PDFEstimateLine>& lines, const QString& title, const QString& hint, const QString& buttonText)
{
    // The labels are taken from their assemblies, so only the assemblies picked in the dialog price them
    const pdf::PDFEstimateLibrary jobLibrary = m_planSetWidget->getJobPriceLibrary();
    pdf::PDFEstimateLibrary library = jobLibrary;
    std::vector<PDFPriceTakeoffDialog::Row> rows;
    std::vector<PickedAssembly> pickedAssemblies;
    for (const pdf::PDFEstimateLine& line : lines)
    {
        if (const pdf::PDFAssembly* assembly = jobLibrary.findAssembly(line.assemblyId))
        {
            library.setAliasAssembly(line.takeoffLabel, assembly->basis, QString());
            rows.push_back(PDFPriceTakeoffDialog::getRow(m_estimate, line));
            pickedAssemblies.push_back({ line.takeoffLabel, assembly->basis, assembly->id });
        }
    }
    if (rows.empty())
    {
        return false;
    }

    PDFPriceTakeoffDialog dialog(library, rows, this,
                                 [this](const pdf::PDFEstimateLibrary& changedLibrary) { return m_planSetWidget->calculateEstimate(changedLibrary); });
    dialog.setWindowTitle(title);
    dialog.setTexts(hint, buttonText);
    for (int row = 0; row < int(rows.size()); ++row)
    {
        dialog.setAssembly(row, pickedAssemblies[row].assemblyId);
    }
    if (dialog.exec() != QDialog::Accepted)
    {
        return false;
    }

    for (int row = 0; row < int(rows.size()); ++row)
    {
        pickedAssemblies[row].assemblyId = dialog.getAssembly(row);
    }
    setPickedAssemblies(pickedAssemblies);
    return true;
}

void PDFEstimatorMainWindow::confirmPrices()
{
    if (!checkPriceLibraryFile() || m_unconfirmedPrices.empty())
    {
        return;
    }

    // The estimate is computed again by the change, so the lines are copied
    const std::vector<pdf::PDFEstimateLine> lines = m_unconfirmedPrices;
    if (pickAssemblies(lines, tr("Confirm Prices"),
                       tr("These names were priced on an earlier job, and the price library remembers how. The same name can be another fixture on this job. "
                          "Check each row and pick another assembly where it differs. The answer is kept with this job, other jobs with confirmed prices do not change."),
                       tr("Confirm")))
    {
        statusBar()->showMessage(tr("The prices are confirmed for this job."), 10000);
    }
}

void PDFEstimatorMainWindow::fixPrices()
{
    // The price library is opened at the first line, which needs a better price
    const std::vector<pdf::PDFEstimateLine>& lines = m_bidEstimate.lines;
    auto it = std::find_if(lines.cbegin(), lines.cend(), [](const pdf::PDFEstimateLine& line) { return line.formulaErrorCount > 0; });
    const bool isFormulaError = it != lines.cend();
    if (!isFormulaError)
    {
        it = std::find_if(lines.cbegin(), lines.cend(), [](const pdf::PDFEstimateLine& line) { return line.priced && line.placeholder; });
    }

    if (it != lines.cend())
    {
        const pdf::PDFEstimateLine line = *it;
        editPriceLibrary(&line, !isFormulaError);
    }
    else
    {
        editPriceLibrary();
    }
}

bool PDFEstimatorMainWindow::canPickOtherAssembly(const pdf::PDFEstimateLine& line) const
{
    const pdf::PDFEstimateLibrary library = m_planSetWidget->getJobPriceLibrary();
    const pdf::PDFAssembly* assembly = library.findAssembly(line.assemblyId);
    return assembly && assembly->hasAlias(line.takeoffLabel);
}

void PDFEstimatorMainWindow::pickOtherAssembly(const pdf::PDFEstimateLine& line)
{
    if (!checkPriceLibraryFile() || !canPickOtherAssembly(line))
    {
        return;
    }

    pickAssemblies({ line }, tr("Price by Another Assembly"),
                   tr("'%1' is priced by '%2'. Pick the assembly that should price it on this job. The price library remembers the choice "
                      "and offers it when the next job has a row of the same name.").arg(line.takeoffLabel, line.assemblyName), tr("Change"));
}

pdf::PDFRequestForQuoteLines PDFEstimatorMainWindow::getRequestForQuoteLines() const
{
    const pdf::PDFEstimateLibrary library = m_planSetWidget->getJobPriceLibrary();
    const pdf::PDFEstimate estimate = m_planSetWidget->calculateEstimate(library);
    const pdf::PDFWorksheetResult bid = m_planSetWidget->getJob().worksheet.calculate(estimate);
    return pdf::PDFRequestForQuote::createLines(bid, estimate, library);
}

QString PDFEstimatorMainWindow::getMissingMaterialNotice() const
{
    QStringList notices;
    if (!m_bidEstimate.unreadFiles.isEmpty())
    {
        notices << pdf::PDFEstimator::getUnreadFilesError(m_bidEstimate.unreadFiles);
    }
    if (m_bidEstimate.unpricedCount > 0)
    {
        notices << tr("%n takeoff row(s) have no price yet, their material is not in the list.", nullptr, m_bidEstimate.unpricedCount);
    }

    QStringList items;
    for (const pdf::PDFEstimateLine& line : m_bidEstimate.lines)
    {
        if (line.priced && line.formulaErrorCount > 0 && !items.contains(line.itemName))
        {
            items << line.itemName;
        }
    }
    if (!items.isEmpty())
    {
        notices << tr("The quantity is too small, because a formula could not be computed for some markups: %1").arg(items.join(QStringLiteral(", ")));
    }
    return notices.join(QLatin1Char('\n'));
}

void PDFEstimatorMainWindow::requestQuotes()
{
    if (!checkPriceLibraryFile())
    {
        return;
    }

    const pdf::PDFRequestForQuoteLines lines = getRequestForQuoteLines();
    if (lines.empty())
    {
        QMessageBox::information(this, tr("Request for Quote"), tr("The bid has no material yet. Material comes from the takeoff rows priced by assemblies with material cost items, and from the material lines of the job details."));
        return;
    }

    // Header of the request from the job details
    const pdf::PDFWorksheetJob job = m_planSetWidget->getJob().worksheet.job;
    pdf::PDFRequestForQuoteSettings settings;
    settings.projectName = job.projectName.trimmed().isEmpty() ? m_planSetWidget->getPlanSet().getDisplayName() : job.projectName.trimmed();
    settings.projectAddress = job.projectAddress;
    settings.company = job.company;
    settings.companyAddress = job.companyAddress;
    settings.contact = job.estimator;
    settings.requestDate = QDate::currentDate();

    // The prices are needed before the bid goes out
    const QDate bidDate = pdf::PDFBidLog::parseDate(job.bidDate, QDate::currentDate());
    if (bidDate.isValid() && bidDate > QDate::currentDate())
    {
        settings.dueDate = bidDate.addDays(-1);
    }

    PDFRequestForQuoteDialog dialog(lines, settings, this);
    dialog.setDefaultFileName(getDefaultExportFileName(QString()));
    dialog.setNotice(getMissingMaterialNotice());
    dialog.exec();
}

void PDFEstimatorMainWindow::importPriceList()
{
    if (!checkPriceLibraryFile())
    {
        return;
    }

    PDFEstimateLibraryDialog dialog(pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName), this);
    QMetaObject::invokeMethod(&dialog, &PDFEstimateLibraryDialog::startPriceListImport, Qt::QueuedConnection);
    if (dialog.exec() == QDialog::Accepted)
    {
        setPriceLibrary(dialog.getLibraryToSave(m_estimateLibraryFileName));
    }
}

void PDFEstimatorMainWindow::editPriceLibrary(const pdf::PDFEstimateLine* line, bool showPrice)
{
    if (!checkPriceLibraryFile())
    {
        return;
    }

    PDFEstimateLibraryDialog dialog(pdf::PDFEstimateLibrary::load(m_estimateLibraryFileName), this);
    if (line)
    {
        dialog.showEstimateLine(*line, showPrice);
    }

    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    setPriceLibrary(dialog.getLibraryToSave(m_estimateLibraryFileName));
}

void PDFEstimatorMainWindow::showPoleCounts()
{
    const pdf::PDFEstimateLibrary library = m_planSetWidget->getJobPriceLibrary();
    PDFPoleCountsDialog dialog(pdf::PDFPoleCounts::calculate(m_planSetWidget->getPricedMarkups(library)), this);
    dialog.exec();
}

void PDFEstimatorMainWindow::showCircuitSizes()
{
    const pdf::PDFEstimateLibrary library = m_planSetWidget->getJobPriceLibrary();
    PDFCircuitSizingDialog dialog(pdf::PDFVoltageDrop::sizeCircuits(m_planSetWidget->getPricedMarkups(library), library.wireSizing), library.wireSizing, this);
    dialog.exec();
}

void PDFEstimatorMainWindow::showReports()
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    if (!m_estimate.unreadFiles.isEmpty())
    {
        QMessageBox::warning(this, tr("Reports"), pdf::PDFEstimator::getUnreadFilesError(m_estimate.unreadFiles));
    }

    const pdf::PDFEstimateLibrary library = m_planSetWidget->getJobPriceLibrary();
    PDFReportDialog dialog(m_planSetWidget->getPricedMarkups(library), library, planSet.isEmpty() ? QString() : planSet.getDisplayName(), m_reportLibraryFileName, this);

    // The reports are made from the takeoff and the price library only
    const pdf::PDFEstimateWorksheet worksheet = planSet.getJob().worksheet;
    const bool hasChangedLines = !worksheet.extraLines.empty() || !worksheet.overrides.empty();
    if (hasChangedLines || std::abs(worksheet.calculate(m_estimate).total - m_estimate.total) > 0.0051)
    {
        dialog.setNotice(tr("Made from the takeoff and the price library. The changes in the job details (added and excluded lines, quantities and prices of the job, markups, bond) are not included."), !hasChangedLines);
    }
    dialog.exec();
}

bool PDFEstimatorMainWindow::exportEstimate(const QString& fileName, QString* errorMessage) const
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    return pdf::PDFEstimator::writeFile(fileName, m_estimate, planSet.isEmpty() ? QString() : planSet.getDisplayName(), errorMessage);
}

void PDFEstimatorMainWindow::openInEditor()
{
    QStringList fileNames;
    for (const pdf::PDFPlanSetFile& file : m_planSetWidget->getPlanSet().getFiles())
    {
        fileNames << file.fileName;
    }

    if (fileNames.isEmpty())
    {
        QMessageBox::information(this, tr("Open in Editor"), tr("The job has no PDF files."));
        return;
    }

    QString errorMessage;
    if (!PDFEstimatorLauncher::startEditor(fileNames, &errorMessage))
    {
        QMessageBox::critical(this, tr("Open in Editor"), errorMessage);
    }
}

void PDFEstimatorMainWindow::setEstimateLibraryFileName(const QString& fileName)
{
    m_estimateLibraryFileName = fileName;
    m_planSetWidget->setEstimateLibraryFileName(fileName);
    updateWatchedFiles();
    updateEstimate();
}

void PDFEstimatorMainWindow::setTakeoffItemLibraryFileName(const QString& fileName)
{
    m_takeoffItemLibraryFileName = fileName;
    m_planSetWidget->setTakeoffItemLibraryFileName(fileName);
}

QString PDFEstimatorMainWindow::getEstimateLibraryFileName() const
{
    return m_estimateLibraryFileName.isEmpty() ? pdf::PDFEstimateLibrary::getDefaultFileName() : m_estimateLibraryFileName;
}

void PDFEstimatorMainWindow::closeEvent(QCloseEvent* event)
{
    if (pdf::PDFLongOperation::isAnyRunning() || !askToSaveChanges())
    {
        event->ignore();
        return;
    }

    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.setValue("Estimator/Geometry", saveGeometry());

    // The changes were saved or discarded by the user
    if (m_jobRecovery)
    {
        m_jobRecoveryTimer->stop();
        m_jobRecovery->remove();
        m_jobRecovery.reset();
    }
    BaseClass::closeEvent(event);
}

void PDFEstimatorMainWindow::onOpenTriggered()
{
    const QString filter = tr("Jobs and PDF files (*.%1 *.pdf);;Jobs (plan sets) (*.%1);;PDF files (*.pdf)").arg(pdf::PDFPlanSet::getFileSuffix());
    const QString fileName = QFileDialog::getOpenFileName(this, tr("Open"), getOpenDirectory(), filter);
    if (!fileName.isEmpty())
    {
        openFile(fileName);
    }
}

void PDFEstimatorMainWindow::onExportEstimateTriggered(bool excel)
{
    const QString suffix = excel ? QStringLiteral(".xlsx") : QStringLiteral(".csv");
    const QString filter = excel ? tr("Excel workbooks (*.xlsx)") : tr("CSV files (*.csv)");
    const QString fileName = pdf::PDFWidgetUtils::getSaveFileName(this, tr("Export Estimate"), getDefaultExportFileName(tr(" Estimate") + suffix), filter, { suffix.mid(1) });
    if (fileName.isEmpty())
    {
        return;
    }

    QString errorMessage;
    if (!exportEstimate(fileName, &errorMessage))
    {
        QMessageBox::critical(this, tr("Export Estimate"), errorMessage);
        return;
    }

    pdf::PDFWidgetUtils::showWrittenFile(this, tr("Export Estimate"), fileName);
}

void PDFEstimatorMainWindow::onContentChanged()
{
    const pdf::PDFPlanSetFileContents& contents = m_planSetWidget->getContents();
    const bool isRead = !m_planSetWidget->isRefreshing() && std::all_of(contents.cbegin(), contents.cend(), [](const pdf::PDFPlanSetFileContent& content) { return content.isValid(); });
    if (m_importWorksheetsPending && isRead)
    {
        // The worksheet of a single file (stored in the file by older versions) becomes the worksheet of the new job
        m_importWorksheetsPending = false;
        if (m_planSetWidget->getJob().worksheet.isEmpty())
        {
            // It is a part of the opening, not a change, which could be undone
            m_planSetWidget->importFileWorksheets();
            m_planSetWidget->clearUndo();
        }
    }

    updateEstimate();

    if (m_readingMessagePending && !m_planSetWidget->isRefreshing())
    {
        // The amounts are changed by the editor, the user is told by how much
        m_readingMessagePending = false;
        const QString total = pdf::PDFEstimator::formatCurrency(m_bidResult.total);
        const QString oldTotal = pdf::PDFEstimator::formatCurrency(m_totalBeforeReading);
        statusBar()->showMessage(total == oldTotal ? tr("The takeoff was read again, the bid stays %1.").arg(total)
                                                   : tr("The takeoff was read again, the bid is %1 (it was %2).").arg(total, oldTotal), 30000);
    }
    updateWatchedFiles();
    updateTitle();

    if (m_bidLogPending && !m_planSetWidget->isModified() && m_estimate.unreadFiles.isEmpty())
    {
        recordJobInBidLog();
    }

    // A file saved during its reading is read once more
    checkFilesOnDisk();
}

void PDFEstimatorMainWindow::changeEvent(QEvent* event)
{
    BaseClass::changeEvent(event);

    // The user comes back from the editor. The notification about a saved plan can be lost
    // on network drives and in synchronized folders, the quote must not have old quantities.
    if (event->type() == QEvent::ActivationChange && isActiveWindow())
    {
        checkFilesOnDisk();
    }
}

void PDFEstimatorMainWindow::checkFilesOnDisk()
{
    if (!m_reloadTimer->isActive() && m_planSetWidget && m_planSetWidget->hasFilesChangedOnDisk())
    {
        m_plansChanged = true;
        m_reloadTimer->start();
    }
}

void PDFEstimatorMainWindow::onFileChanged(const QString& fileName)
{
    m_changedFiles.insert(fileName);

    if (QDir::cleanPath(fileName) == QDir::cleanPath(getEstimateLibraryFileName()))
    {
        // Prices changed by the editor or by another user of a shared price library
        m_priceLibraryTimer->start();
        return;
    }

    if (QDir::cleanPath(fileName) == QFileInfo(getEstimateLibraryFileName()).absolutePath())
    {
        // A missing price library can be back in its folder
        m_priceLibraryTimer->start();
    }

    // The editor saves the file (often by writing a new file and renaming it),
    // the file is read again, when the saving is over
    m_reloadTimer->start();
}

void PDFEstimatorMainWindow::reloadJob()
{
    updateWatchedFiles();

    // Plans and takeoff items, which the editor saved into the job, are taken over. The
    // files are read again also without them.
    if (!m_planSetWidget->mergeSavedChanges())
    {
        m_planSetWidget->refresh();
    }
}

void PDFEstimatorMainWindow::updateWatchedFiles()
{
    QStringList files;
    const QString jobFileName = m_planSetWidget->getPlanSet().getFileName();
    if (!jobFileName.isEmpty() && QFileInfo::exists(jobFileName))
    {
        files << jobFileName;
    }

    for (const pdf::PDFPlanSetFile& file : m_planSetWidget->getPlanSet().getFiles())
    {
        const QFileInfo fileInfo(file.fileName);
        const QString directory = fileInfo.absolutePath();
        if (fileInfo.exists())
        {
            files << file.fileName;
        }
        else if (QFileInfo::exists(directory) && !files.contains(directory))
        {
            // A missing file is read, when it is put back
            files << directory;
        }
    }

    const QString priceLibraryFileName = getEstimateLibraryFileName();
    if (QFileInfo::exists(priceLibraryFileName))
    {
        files << priceLibraryFileName;
    }
    else if (const QString directory = QFileInfo(priceLibraryFileName).absolutePath(); pdf::PDFEstimateLibrary::isChosenLibraryMissing(m_estimateLibraryFileName) && QFileInfo::exists(directory) && !files.contains(directory))
    {
        // The price library is read, when it is put back
        files << directory;
    }

    // Files watched already are left alone, a change just made to them would be lost. A
    // changed file could have been replaced by a new one, which is watched from now on.
    QStringList removedFiles;
    for (const QString& watchedFile : m_fileSystemWatcher->files() + m_fileSystemWatcher->directories())
    {
        if (!files.contains(watchedFile) || m_changedFiles.count(watchedFile))
        {
            removedFiles << watchedFile;
        }
        else
        {
            files.removeAll(watchedFile);
        }
    }
    m_changedFiles.clear();

    if (!removedFiles.isEmpty())
    {
        m_fileSystemWatcher->removePaths(removedFiles);
    }
    if (!files.isEmpty())
    {
        m_fileSystemWatcher->addPaths(files);
    }
}

void PDFEstimatorMainWindow::updateTitle()
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    QString title = planSet.isEmpty() ? tr("No Job") : planSet.getDisplayName();
    if (m_planSetWidget->isModified())
    {
        title += QStringLiteral("*");
    }
    setWindowTitle(title);

    if (m_jobRecovery)
    {
        // The copy of a saved or a closed job is not needed any more
        if (!m_planSetWidget->hasUnsavedWork())
        {
            m_jobRecovery->remove();
        }

        // Another job was opened, its copy left by a crash is offered
        QString job = planSet.getFileName();
        if (job.isEmpty())
        {
            for (const pdf::PDFPlanSetFile& file : planSet.getFiles())
            {
                job += file.fileName + QStringLiteral("\n");
            }
        }
        if (m_recoveryOfferedJob != job)
        {
            m_recoveryOfferedJob = job;
            if (!job.isEmpty() && !m_planSetWidget->hasUnsavedChangesOfUser())
            {
                QTimer::singleShot(0, this, &PDFEstimatorMainWindow::offerJobRecovery);
            }
        }
    }
}

QString PDFEstimatorMainWindow::getDefaultExportFileName(const QString& suffix) const
{
    const pdf::PDFPlanSet& planSet = m_planSetWidget->getPlanSet();
    if (planSet.isEmpty())
    {
        return QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(tr("Job") + suffix);
    }

    const QFileInfo firstFile(planSet.getFileName().isEmpty() ? planSet.getFiles().front().fileName : planSet.getFileName());
    return firstFile.dir().filePath(planSet.getDisplayName() + suffix);
}

}   // namespace pdfviewer
