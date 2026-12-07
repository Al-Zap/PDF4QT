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

#include "pdfrevisionoverlaywidget.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdocumentreader.h"
#include "pdfcolorconvertor.h"
#include "pdfwidgetutils.h"

#include <QDir>
#include <QLabel>
#include <QSlider>
#include <QPainter>
#include <QSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QFileInfo>
#include <QLineEdit>
#include <QSettings>
#include <QBoxLayout>
#include <QPaintEngine>
#include <QToolButton>
#include <QFileDialog>
#include <QMessageBox>
#include <QColorDialog>
#include <QInputDialog>
#include <QApplication>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrent>

#include <cmath>

#include "pdfdbgheap.h"

namespace pdfviewer
{

PDFRevisionOverlayWidget::PDFRevisionOverlayWidget(pdf::PDFWidget* pdfWidget, QWidget* parent) :
    BaseClass(parent),
    m_pdfWidget(pdfWidget),
    m_proxy(pdfWidget->getDrawWidgetProxy()),
    m_titleLabel(nullptr),
    m_openButton(nullptr),
    m_oldPageSpinBox(nullptr),
    m_oldColorButton(nullptr),
    m_newColorButton(nullptr),
    m_newRevisionColoredCheckBox(nullptr),
    m_opacitySlider(nullptr),
    m_alignmentComboBox(nullptr),
    m_statusLabel(nullptr),
    m_closeButton(nullptr)
{
    setObjectName("revisionOverlayWidget");

    QHBoxLayout* layout = new QHBoxLayout(this);
    const int margin = pdf::PDFWidgetUtils::scaleDPI_x(this, 4);
    layout->setContentsMargins(margin, margin / 2, margin, margin / 2);

    m_titleLabel = new QLabel(this);
    m_titleLabel->setObjectName("revisionOverlayTitleLabel");
    m_titleLabel->setTextFormat(Qt::PlainText);
    m_titleLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_titleLabel->setMinimumWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, 80));

    m_openButton = new QToolButton(this);
    m_openButton->setObjectName("revisionOverlayOpenButton");
    m_openButton->setText(tr("Open..."));
    m_openButton->setToolTip(tr("Choose the file of the old revision"));
    m_openButton->setAutoRaise(true);

    m_oldPageSpinBox = new QSpinBox(this);
    m_oldPageSpinBox->setObjectName("revisionOverlayOldPageSpinBox");
    m_oldPageSpinBox->setSpecialValueText(tr("Auto"));
    m_oldPageSpinBox->setPrefix(tr("Old page "));
    m_oldPageSpinBox->setToolTip(tr("Page of the old revision shown over the current page. Auto takes the page with the same sheet number (page label), otherwise the page with the same number."));
    m_oldPageSpinBox->setMinimum(0);

    m_oldColorButton = new QToolButton(this);
    m_oldColorButton->setObjectName("revisionOverlayOldColorButton");
    m_oldColorButton->setText(tr("Old"));
    m_oldColorButton->setToolTip(tr("Color of the old revision (drawing, which was removed)"));
    m_oldColorButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_oldColorButton->setAutoRaise(true);

    m_newColorButton = new QToolButton(this);
    m_newColorButton->setObjectName("revisionOverlayNewColorButton");
    m_newColorButton->setText(tr("New"));
    m_newColorButton->setToolTip(tr("Color of the current revision (drawing, which was added)"));
    m_newColorButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_newColorButton->setAutoRaise(true);

    m_newRevisionColoredCheckBox = new QCheckBox(tr("Color current"), this);
    m_newRevisionColoredCheckBox->setObjectName("revisionOverlayNewColoredCheckBox");
    m_newRevisionColoredCheckBox->setToolTip(tr("Draw the current revision in its color, otherwise it keeps its own colors. Drawing in both revisions is dark."));

    QLabel* opacityLabel = new QLabel(tr("Opacity"), this);
    m_opacitySlider = new QSlider(Qt::Horizontal, this);
    m_opacitySlider->setObjectName("revisionOverlayOpacitySlider");
    m_opacitySlider->setRange(0, 100);
    m_opacitySlider->setToolTip(tr("Opacity of the old revision"));
    m_opacitySlider->setMaximumWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, 100));
    m_opacitySlider->setMinimumWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, 50));

    m_alignmentComboBox = new QComboBox(this);
    m_alignmentComboBox->setObjectName("revisionOverlayAlignmentComboBox");
    m_alignmentComboBox->setToolTip(tr("Alignment of the old revision to the current page"));
    m_alignmentComboBox->addItem(tr("Align automatically"), int(pdf::PDFVisualCompareSettings::Alignment::Automatic));
    m_alignmentComboBox->addItem(tr("Align corners"), int(pdf::PDFVisualCompareSettings::Alignment::PageOrigin));
    m_alignmentComboBox->addItem(tr("Align centers"), int(pdf::PDFVisualCompareSettings::Alignment::PageCenter));

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName("revisionOverlayStatusLabel");
    m_statusLabel->setTextFormat(Qt::PlainText);
    m_statusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_statusLabel->setMinimumWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, 80));

    m_closeButton = new QToolButton(this);
    m_closeButton->setObjectName("revisionOverlayCloseButton");
    m_closeButton->setText(QStringLiteral("✕"));
    m_closeButton->setToolTip(tr("Turn the overlay off"));
    m_closeButton->setAutoRaise(true);

    layout->addWidget(m_titleLabel, 2);
    layout->addWidget(m_openButton);
    layout->addWidget(m_oldPageSpinBox);
    layout->addWidget(m_oldColorButton);
    layout->addWidget(m_newColorButton);
    layout->addWidget(m_newRevisionColoredCheckBox);
    layout->addWidget(opacityLabel);
    layout->addWidget(m_opacitySlider);
    layout->addWidget(m_alignmentComboBox);
    layout->addWidget(m_statusLabel, 3);
    layout->addWidget(m_closeButton);

    loadSettings();
    updateUi();

    connect(m_openButton, &QToolButton::clicked, this, &PDFRevisionOverlayWidget::chooseFile);
    connect(m_closeButton, &QToolButton::clicked, this, &PDFRevisionOverlayWidget::closeRequested);
    connect(m_oldPageSpinBox, &QSpinBox::valueChanged, this, &PDFRevisionOverlayWidget::onOldPageSpinBoxChanged);
    connect(m_oldColorButton, &QToolButton::clicked, this, [this]()
    {
        QColor color = QColorDialog::getColor(m_settings.oldColor, this, tr("Color of the Old Revision"));
        if (color.isValid())
        {
            setOldColor(color);
        }
    });
    connect(m_newColorButton, &QToolButton::clicked, this, [this]()
    {
        QColor color = QColorDialog::getColor(m_settings.newColor, this, tr("Color of the Current Revision"));
        if (color.isValid())
        {
            setNewColor(color);
        }
    });
    connect(m_newRevisionColoredCheckBox, &QCheckBox::toggled, this, [this](bool checked) { if (!m_updatingUi) { setNewRevisionColored(checked); } });
    connect(m_opacitySlider, &QSlider::valueChanged, this, [this](int value) { if (!m_updatingUi) { setOpacity(value / 100.0); } });
    connect(m_alignmentComboBox, &QComboBox::currentIndexChanged, this, [this](int index)
    {
        if (!m_updatingUi && index >= 0)
        {
            setAlignment(pdf::PDFVisualCompareSettings::Alignment(m_alignmentComboBox->itemData(index).toInt()));
        }
    });
    connect(m_proxy, &pdf::PDFDrawWidgetProxy::drawSpaceChanged, this, &PDFRevisionOverlayWidget::onCurrentPageChanged);
}

PDFRevisionOverlayWidget::~PDFRevisionOverlayWidget()
{
    setOverlayActive(false);

    // Running jobs hold their own references of the documents and of the overlay,
    // they only stop as soon as possible, their results are thrown away.
    if (m_overlay)
    {
        m_overlay->cancel();
    }
}

void PDFRevisionOverlayWidget::setDocument(const pdf::PDFModifiedDocument& document)
{
    pdf::PDFDocumentPointer pointer = document;
    if (!pointer && document.getDocument())
    {
        // The pages are rendered in worker threads, which must hold the document. Each
        // version of a document is immutable, a copy of the version is the same document.
        pointer.reset(new pdf::PDFDocument(*document.getDocument()));
    }

    const bool contentChanged = document.hasReset() || document.hasPageContentsChanged() || !pointer || !m_newDocument;
    m_newDocument = pointer;
    m_newLabels = pdf::PDFRevisionOverlay::getPageLabels(m_newDocument.data());

    if (contentChanged)
    {
        resetPages(document.hasReset() && !document.hasPreserveView());
    }
    else
    {
        // Annotations or form fields have been changed, the alignments are still valid,
        // only the further jobs need the current version of the document
        recreateOverlay();
    }

    updateUi();
}

bool PDFRevisionOverlayWidget::openFile(const QString& fileName, QString* errorMessage)
{
    auto queryPassword = [this, &fileName](bool* ok) -> QString
    {
        return QInputDialog::getText(this, tr("Encrypted Document"), tr("Enter password to access document '%1'").arg(QFileInfo(fileName).fileName()), QLineEdit::Password, QString(), ok);
    };

    pdf::PDFDocumentReader reader(nullptr, queryPassword, true, false);
    pdf::PDFDocument document = reader.readFromFile(fileName);

    if (reader.getReadingResult() != pdf::PDFDocumentReader::Result::OK)
    {
        if (errorMessage)
        {
            *errorMessage = reader.getReadingResult() == pdf::PDFDocumentReader::Result::Cancelled ? QString() : reader.getErrorMessage();
        }
        return false;
    }

    setOldDocument(pdf::PDFDocumentPointer(new pdf::PDFDocument(std::move(document))), fileName);
    return true;
}

void PDFRevisionOverlayWidget::setOldDocument(pdf::PDFDocumentPointer document, const QString& fileName)
{
    m_oldDocument = std::move(document);
    m_oldFileName = fileName;
    m_oldLabels = pdf::PDFRevisionOverlay::getPageLabels(m_oldDocument.data());
    resetPages(true);
    updateUi();
}

bool PDFRevisionOverlayWidget::chooseFile()
{
    QString directory = QSettings().value("RevisionOverlay/directory").toString();
    if (!m_oldFileName.isEmpty())
    {
        directory = QFileInfo(m_oldFileName).absolutePath();
    }
    else if (directory.isEmpty() && !m_documentFileName.isEmpty())
    {
        directory = QFileInfo(m_documentFileName).absolutePath();
    }

    const QString fileName = QFileDialog::getOpenFileName(this, tr("Overlay Revision"), directory, tr("PDF document (*.pdf)"));
    if (fileName.isEmpty())
    {
        return false;
    }

    QSettings().setValue("RevisionOverlay/directory", QFileInfo(fileName).absolutePath());

    QString errorMessage;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool opened = openFile(fileName, &errorMessage);
    QApplication::restoreOverrideCursor();

    if (!opened && !errorMessage.isEmpty())
    {
        QMessageBox::critical(this, tr("Overlay Revision"), tr("Document '%1' cannot be opened: %2").arg(QFileInfo(fileName).fileName(), errorMessage));
    }

    return opened;
}

void PDFRevisionOverlayWidget::setOverlayActive(bool active)
{
    if (m_active == active)
    {
        return;
    }

    m_active = active;
    if (m_active)
    {
        m_proxy->registerDrawInterface(this);
    }
    else
    {
        m_proxy->unregisterDrawInterface(this);
    }

    updateUi();
    requestRepaint();
    Q_EMIT overlayChanged();
}

void PDFRevisionOverlayWidget::setOldColor(QColor color)
{
    if (m_settings.oldColor == color)
    {
        return;
    }

    m_settings.oldColor = color;
    for (auto& item : m_pages)
    {
        item.second.tintedImage = QImage();
        item.second.alphaImage = QImage();
    }

    saveSettings();
    updateUi();
    requestRepaint();
}

void PDFRevisionOverlayWidget::setNewColor(QColor color)
{
    if (m_settings.newColor == color)
    {
        return;
    }

    m_settings.newColor = color;
    saveSettings();
    updateUi();
    requestRepaint();
}

void PDFRevisionOverlayWidget::setOpacity(pdf::PDFReal opacity)
{
    opacity = qBound(0.0, opacity, 1.0);
    if (qFuzzyCompare(m_opacity, opacity))
    {
        return;
    }

    m_opacity = opacity;
    saveSettings();
    updateUi();
    requestRepaint();
}

void PDFRevisionOverlayWidget::setNewRevisionColored(bool colored)
{
    if (m_newRevisionColored == colored)
    {
        return;
    }

    m_newRevisionColored = colored;
    saveSettings();
    updateUi();
    requestRepaint();
}

void PDFRevisionOverlayWidget::setAlignment(pdf::PDFVisualCompareSettings::Alignment alignment)
{
    if (m_settings.alignment == alignment)
    {
        return;
    }

    m_settings.alignment = alignment;
    saveSettings();
    resetPages(false);
    updateUi();
}

void PDFRevisionOverlayWidget::setOldPage(pdf::PDFInteger newPageIndex, pdf::PDFInteger oldPageIndex)
{
    if (oldPageIndex < 0)
    {
        m_oldPageOverrides.erase(newPageIndex);
    }
    else
    {
        m_oldPageOverrides[newPageIndex] = oldPageIndex;
    }

    m_pages.erase(newPageIndex);
    updateUi();
    requestRepaint();
}

PDFRevisionOverlayWidget::PageState PDFRevisionOverlayWidget::getPageState(pdf::PDFInteger newPageIndex) const
{
    PageState state;

    auto it = m_pages.find(newPageIndex);
    if (it != m_pages.cend())
    {
        const PageEntry& entry = it->second;
        state.oldPageIndex = entry.oldPageIndex;
        state.aligned = entry.aligned;
        state.pending = entry.alignmentPending || entry.renderPending;
        state.shiftMM = entry.shiftMM;
        state.resolution = entry.inkImage.isNull() ? 0.0 : entry.resolution;
        state.errorMessage = entry.errorMessage;
    }
    else if (m_oldDocument && m_newDocument)
    {
        auto overrideIt = m_oldPageOverrides.find(newPageIndex);
        state.oldPageIndex = overrideIt != m_oldPageOverrides.cend() ? overrideIt->second : pdf::PDFRevisionOverlay::findOldPage(m_oldLabels, m_newLabels, newPageIndex);
    }

    return state;
}

void PDFRevisionOverlayWidget::requestPage(pdf::PDFInteger newPageIndex)
{
    if (!m_oldDocument || !m_newDocument || newPageIndex < 0 || newPageIndex >= pdf::PDFInteger(m_newLabels.size()))
    {
        return;
    }

    PageEntry& entry = getEntry(newPageIndex);
    if (entry.oldPageIndex >= 0 && !entry.aligned && !entry.alignmentPending && entry.errorMessage.isEmpty())
    {
        startAlignment(newPageIndex, entry);
    }
}

QString PDFRevisionOverlayWidget::getStatusText() const
{
    if (!m_oldDocument)
    {
        return tr("Open the old revision");
    }

    const pdf::PDFInteger pageIndex = getCurrentPageIndex();
    if (pageIndex < 0)
    {
        return QString();
    }

    const PageState state = getPageState(pageIndex);
    if (state.oldPageIndex < 0)
    {
        return tr("Page %1 is not in the old revision").arg(pageIndex + 1);
    }

    QString oldPage = tr("old page %1").arg(state.oldPageIndex + 1);
    if (state.oldPageIndex < pdf::PDFInteger(m_oldLabels.size()) && !m_oldLabels[size_t(state.oldPageIndex)].isEmpty())
    {
        oldPage = tr("old sheet %1 (page %2)").arg(m_oldLabels[size_t(state.oldPageIndex)]).arg(state.oldPageIndex + 1);
    }

    if (!state.errorMessage.isEmpty())
    {
        return tr("Overlay of %1 failed: %2").arg(oldPage, state.errorMessage);
    }

    if (!state.aligned)
    {
        return tr("Aligning %1...").arg(oldPage);
    }

    const QLocale locale;
    const QPointF shift = state.shiftMM;
    QStringList parts;
    if (qAbs(shift.x()) >= 0.05)
    {
        parts << (shift.x() > 0 ? tr("%1 mm right") : tr("%1 mm left")).arg(locale.toString(qAbs(shift.x()), 'f', 1));
    }
    if (qAbs(shift.y()) >= 0.05)
    {
        parts << (shift.y() > 0 ? tr("%1 mm down") : tr("%1 mm up")).arg(locale.toString(qAbs(shift.y()), 'f', 1));
    }

    if (parts.isEmpty())
    {
        return tr("Showing %1, not shifted").arg(oldPage);
    }

    return tr("Showing %1, shifted %2").arg(oldPage, parts.join(tr(", ")));
}

void PDFRevisionOverlayWidget::drawPage(QPainter* painter,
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

    if (!m_active || !m_oldDocument || !m_newDocument || pageIndex < 0 || pageIndex >= pdf::PDFInteger(m_newLabels.size()))
    {
        return;
    }

    const pdf::PDFPage* page = m_newDocument->getCatalog()->getPage(size_t(pageIndex));
    if (!page)
    {
        return;
    }

    PageEntry& entry = getEntry(pageIndex);
    entry.lastUse = ++m_useCounter;

    const bool darkPaper = convertor.convert(QColor(Qt::white), true, false).lightness() < 128;
    const bool blendModes = painter->paintEngine() && painter->paintEngine()->hasFeature(QPaintEngine::BlendModes);
    const QRectF cropBox = page->getCropBox().isValid() ? page->getCropBox() : page->getMediaBox();

    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter->setRenderHint(QPainter::Antialiasing, true);

    // Ink of the current revision gets its color: the screen composition makes
    // the black ink colored and keeps the white paper (the multiplication on the
    // dark paper, where the ink is light)
    if (m_newRevisionColored && blendModes)
    {
        painter->save();
        painter->setCompositionMode(darkPaper ? QPainter::CompositionMode_Multiply : QPainter::CompositionMode_Screen);
        painter->setPen(Qt::NoPen);
        painter->setBrush(m_settings.newColor);
        painter->drawPolygon(pagePointToDevicePointMatrix.map(QPolygonF(cropBox)));
        painter->restore();
    }

    if (entry.oldPageIndex < 0)
    {
        return;
    }

    if (!entry.aligned)
    {
        if (!entry.alignmentPending && entry.errorMessage.isEmpty())
        {
            startAlignment(pageIndex, entry);
        }
        return;
    }

    // Resolution of the view in device pixels per inch
    const qreal devicePixelRatio = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
    const pdf::PDFReal viewResolution = std::sqrt(qAbs(pagePointToDevicePointMatrix.determinant())) * 72.0 * devicePixelRatio;
    const pdf::PDFReal resolution = pdf::PDFRevisionOverlay::getImageResolution(viewResolution, pdf::PDFVisualCompare::getPageSize(m_oldDocument.data(), entry.oldPageIndex), MAXIMAL_IMAGE_PIXELS);
    // The image is rendered again, when it is too small for the zoom, or much larger
    // than the view (a reduced image would lose the thin lines)
    const bool isImageTooSmall = resolution > entry.resolution * 1.01;
    const bool isImageTooLarge = entry.resolution > resolution * 2.5;
    if ((entry.inkImage.isNull() || isImageTooSmall || isImageTooLarge) && !entry.renderPending)
    {
        startRendering(pageIndex, entry, resolution);
    }

    if (entry.inkImage.isNull() || m_opacity <= 0.0)
    {
        return;
    }

    const QTransform imageToDevice = entry.imageToOldPage * entry.oldPageToNewPage * pagePointToDevicePointMatrix;

    painter->save();
    painter->setWorldTransform(imageToDevice, true);
    painter->setOpacity(m_opacity);
    if (blendModes)
    {
        if (entry.tintedImage.isNull() || entry.tintedForDarkPaper != darkPaper)
        {
            entry.tintedImage = pdf::PDFRevisionOverlay::createTintedImage(entry.inkImage, m_settings.oldColor, darkPaper);
            entry.tintedForDarkPaper = darkPaper;
        }

        painter->setCompositionMode(darkPaper ? QPainter::CompositionMode_Screen : QPainter::CompositionMode_Multiply);
        painter->drawImage(QPointF(0.0, 0.0), entry.tintedImage);
    }
    else
    {
        // Paint engine without the blend modes: the ink is drawn as a translucent color
        if (entry.alphaImage.isNull())
        {
            QImage alphaImage(entry.inkImage.size(), QImage::Format_ARGB32_Premultiplied);
            alphaImage.fill(m_settings.oldColor);
            alphaImage.setAlphaChannel(entry.inkImage);
            entry.alphaImage = std::move(alphaImage);
        }
        painter->drawImage(QPointF(0.0, 0.0), entry.alphaImage);
    }
    painter->restore();
}

int PDFRevisionOverlayWidget::getDrawPriority() const
{
    return -100;
}

void PDFRevisionOverlayWidget::loadSettings()
{
    QSettings settings;
    settings.beginGroup("RevisionOverlay");
    const pdf::PDFRevisionOverlaySettings defaultSettings;
    m_settings.oldColor = settings.value("oldColor", defaultSettings.oldColor).value<QColor>();
    m_settings.newColor = settings.value("newColor", defaultSettings.newColor).value<QColor>();
    m_settings.alignment = pdf::PDFVisualCompareSettings::Alignment(qBound(0, settings.value("alignment", int(defaultSettings.alignment)).toInt(), int(pdf::PDFVisualCompareSettings::Alignment::Automatic)));
    m_opacity = qBound(0.0, settings.value("opacity", 1.0).toDouble(), 1.0);
    m_newRevisionColored = settings.value("colorCurrent", true).toBool();
    settings.endGroup();

    if (!m_settings.oldColor.isValid())
    {
        m_settings.oldColor = defaultSettings.oldColor;
    }
    if (!m_settings.newColor.isValid())
    {
        m_settings.newColor = defaultSettings.newColor;
    }
}

void PDFRevisionOverlayWidget::saveSettings() const
{
    QSettings settings;
    settings.beginGroup("RevisionOverlay");
    settings.setValue("oldColor", m_settings.oldColor);
    settings.setValue("newColor", m_settings.newColor);
    settings.setValue("alignment", int(m_settings.alignment));
    settings.setValue("opacity", m_opacity);
    settings.setValue("colorCurrent", m_newRevisionColored);
    settings.endGroup();
}

void PDFRevisionOverlayWidget::updateUi()
{
    pdf::PDFBoolGuard guard(m_updatingUi);

    if (m_oldDocument)
    {
        const QString fileName = QFileInfo(m_oldFileName).fileName();
        m_titleLabel->setText(tr("Overlay: %1").arg(!fileName.isEmpty() ? fileName : tr("old revision")));
        m_titleLabel->setToolTip(QDir::toNativeSeparators(m_oldFileName));
    }
    else
    {
        m_titleLabel->setText(tr("Overlay: no revision"));
        m_titleLabel->setToolTip(QString());
    }

    const int oldPageCount = m_oldDocument ? int(m_oldDocument->getCatalog()->getPageCount()) : 0;
    m_oldPageSpinBox->setMaximum(oldPageCount);
    m_oldPageSpinBox->setEnabled(m_oldDocument && m_newDocument);

    const pdf::PDFInteger currentPageIndex = getCurrentPageIndex();
    auto overrideIt = m_oldPageOverrides.find(currentPageIndex);
    m_oldPageSpinBox->setValue(overrideIt != m_oldPageOverrides.cend() ? int(overrideIt->second + 1) : 0);

    updateColorButton(m_oldColorButton, m_settings.oldColor);
    updateColorButton(m_newColorButton, m_settings.newColor);
    m_newRevisionColoredCheckBox->setChecked(m_newRevisionColored);
    m_opacitySlider->setValue(qRound(m_opacity * 100.0));
    m_alignmentComboBox->setCurrentIndex(m_alignmentComboBox->findData(int(m_settings.alignment)));

    const QString status = getStatusText();
    m_statusLabel->setText(status);
    m_statusLabel->setToolTip(status);
}

void PDFRevisionOverlayWidget::updateColorButton(QToolButton* button, QColor color)
{
    const int size = pdf::PDFWidgetUtils::scaleDPI_x(this, 12);
    QPixmap pixmap(size, size);
    pixmap.fill(color);
    button->setIcon(QIcon(pixmap));
}

void PDFRevisionOverlayWidget::onCurrentPageChanged()
{
    if (isVisible() || m_active)
    {
        updateUi();
    }
}

void PDFRevisionOverlayWidget::onOldPageSpinBoxChanged(int value)
{
    if (m_updatingUi)
    {
        return;
    }

    const pdf::PDFInteger pageIndex = getCurrentPageIndex();
    if (pageIndex >= 0)
    {
        setOldPage(pageIndex, value - 1);
    }
}

void PDFRevisionOverlayWidget::onJobFinished(const JobResult& result)
{
    if (result.generation != m_generation)
    {
        return;
    }

    auto it = m_pages.find(result.newPageIndex);
    if (it == m_pages.end())
    {
        return;
    }

    PageEntry& entry = it->second;
    if (result.isAlignment)
    {
        entry.alignmentPending = false;
        entry.aligned = result.alignment.isValid();
        entry.errorMessage = result.alignment.errorMessage;
        entry.oldPageToNewPage = result.alignment.oldPageToNewPage;
        entry.shiftMM = result.alignment.shiftMM;

        if (entry.aligned && !result.inkImage.isNull() && result.resolution > entry.resolution)
        {
            entry.inkImage = result.inkImage;
            entry.tintedImage = QImage();
            entry.alphaImage = QImage();
            entry.imageToOldPage = result.imageToOldPage;
            entry.resolution = result.resolution;
        }
    }
    else
    {
        entry.renderPending = false;
        if (!result.inkImage.isNull())
        {
            entry.inkImage = result.inkImage;
            entry.tintedImage = QImage();
            entry.alphaImage = QImage();
            entry.imageToOldPage = result.imageToOldPage;
            entry.resolution = result.resolution;
        }
        else if (result.inkImage.isNull() && entry.inkImage.isNull())
        {
            // The page can't be rendered at this resolution, the overlay is not
            // rendered again for each repaint
            entry.errorMessage = result.errorMessage;
            entry.aligned = false;
        }
    }

    releaseImages(result.newPageIndex);
    updateUi();
    requestRepaint();
    Q_EMIT overlayChanged();
}

void PDFRevisionOverlayWidget::resetPages(bool clearOldPages)
{
    ++m_generation;
    m_pages.clear();
    if (clearOldPages)
    {
        m_oldPageOverrides.clear();
    }

    if (m_overlay)
    {
        m_overlay->cancel();
        m_overlay.reset();
    }

    recreateOverlay();
    requestRepaint();
}

void PDFRevisionOverlayWidget::recreateOverlay()
{
    if (m_oldDocument && m_newDocument)
    {
        m_overlay = std::make_shared<pdf::PDFRevisionOverlay>(m_oldDocument.data(), m_newDocument.data(), m_settings);
    }
    else
    {
        m_overlay.reset();
    }
}

void PDFRevisionOverlayWidget::requestRepaint()
{
    Q_EMIT m_proxy->repaintNeeded();
}

void PDFRevisionOverlayWidget::releaseImages(pdf::PDFInteger keptPageIndex)
{
    qint64 memory = 0;
    for (const auto& item : m_pages)
    {
        memory += item.second.getMemory();
    }

    while (memory > MAXIMAL_IMAGE_MEMORY)
    {
        PageEntry* oldestEntry = nullptr;
        for (auto& item : m_pages)
        {
            if (item.first != keptPageIndex && item.second.getMemory() > 0 && (!oldestEntry || item.second.lastUse < oldestEntry->lastUse))
            {
                oldestEntry = &item.second;
            }
        }

        if (!oldestEntry)
        {
            break;
        }

        memory -= oldestEntry->getMemory();
        oldestEntry->inkImage = QImage();
        oldestEntry->tintedImage = QImage();
        oldestEntry->alphaImage = QImage();
        oldestEntry->resolution = 0.0;
    }
}

pdf::PDFInteger PDFRevisionOverlayWidget::getCurrentPageIndex() const
{
    if (!m_newDocument || !m_pdfWidget->getDrawWidget())
    {
        return -1;
    }

    const std::vector<pdf::PDFInteger> currentPages = m_pdfWidget->getDrawWidget()->getCurrentPages();
    return !currentPages.empty() ? currentPages.front() : -1;
}

PDFRevisionOverlayWidget::PageEntry& PDFRevisionOverlayWidget::getEntry(pdf::PDFInteger newPageIndex) const
{
    auto it = m_pages.find(newPageIndex);
    if (it == m_pages.end())
    {
        PageEntry entry;
        auto overrideIt = m_oldPageOverrides.find(newPageIndex);
        entry.oldPageIndex = overrideIt != m_oldPageOverrides.cend() ? overrideIt->second : pdf::PDFRevisionOverlay::findOldPage(m_oldLabels, m_newLabels, newPageIndex);
        if (m_oldDocument && entry.oldPageIndex >= pdf::PDFInteger(m_oldDocument->getCatalog()->getPageCount()))
        {
            entry.oldPageIndex = -1;
        }
        it = m_pages.emplace(newPageIndex, std::move(entry)).first;
    }

    return it->second;
}

void PDFRevisionOverlayWidget::startAlignment(pdf::PDFInteger newPageIndex, PageEntry& entry) const
{
    if (!m_overlay)
    {
        return;
    }

    entry.alignmentPending = true;

    std::shared_ptr<pdf::PDFRevisionOverlay> overlay = m_overlay;
    pdf::PDFDocumentPointer oldDocument = m_oldDocument;
    pdf::PDFDocumentPointer newDocument = m_newDocument;
    const quint64 generation = m_generation;
    const pdf::PDFInteger oldPageIndex = entry.oldPageIndex;

    startJob([overlay, oldDocument, newDocument, generation, oldPageIndex, newPageIndex]()
    {
        JobResult result;
        result.generation = generation;
        result.newPageIndex = newPageIndex;
        result.isAlignment = true;
        result.alignment = overlay->align(oldPageIndex, newPageIndex);
        result.inkImage = pdf::PDFRevisionOverlay::createInkImage(result.alignment.oldImage);
        result.imageToOldPage = result.alignment.oldImageToOldPage;
        result.resolution = overlay->getSettings().alignmentResolution;
        result.alignment.oldImage = QImage();
        return result;
    });
}

void PDFRevisionOverlayWidget::startRendering(pdf::PDFInteger newPageIndex, PageEntry& entry, pdf::PDFReal resolution) const
{
    if (!m_overlay)
    {
        return;
    }

    entry.renderPending = true;

    std::shared_ptr<pdf::PDFRevisionOverlay> overlay = m_overlay;
    pdf::PDFDocumentPointer oldDocument = m_oldDocument;
    pdf::PDFDocumentPointer newDocument = m_newDocument;
    const quint64 generation = m_generation;
    const pdf::PDFInteger oldPageIndex = entry.oldPageIndex;

    startJob([overlay, oldDocument, newDocument, generation, oldPageIndex, newPageIndex, resolution]()
    {
        JobResult result;
        result.generation = generation;
        result.newPageIndex = newPageIndex;
        result.resolution = resolution;
        result.inkImage = pdf::PDFRevisionOverlay::createInkImage(overlay->renderOldPage(oldPageIndex, resolution, &result.imageToOldPage, &result.errorMessage));
        return result;
    });
}

void PDFRevisionOverlayWidget::startJob(std::function<JobResult(void)> job) const
{
    PDFRevisionOverlayWidget* self = const_cast<PDFRevisionOverlayWidget*>(this);
    QFutureWatcher<JobResult>* watcher = new QFutureWatcher<JobResult>(self);
    connect(watcher, &QFutureWatcher<JobResult>::finished, self, [self, watcher]()
    {
        self->onJobFinished(watcher->result());
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run(std::move(job)));
}

}   // namespace pdfviewer
