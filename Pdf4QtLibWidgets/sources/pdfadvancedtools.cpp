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

#include "pdfadvancedtools.h"
#include "pdfdocumentbuilder.h"
#include "pdfdrawwidget.h"
#include "pdfutils.h"
#include "pdfcompiler.h"
#include "pdfwidgetformmanager.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgetutils.h"
#include "pdfcatalog.h"
#include "pdfannotationmanipulator.h"
#include "pdflengthentry.h"
#include "insertpagenumbersdialog.h"

#include <QActionGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QFormLayout>
#include <QInputDialog>
#include <QColorDialog>
#include <QKeyEvent>
#include <QPushButton>
#include <QTextEdit>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QVector2D>
#include <QVBoxLayout>
#include <QApplication>
#include <QSettings>
#include <QSpinBox>
#include <QToolButton>
#include <QHBoxLayout>
#include <QTextLayout>
#include <QFile>
#include <QDateTime>
#include <QtMath>

#include <limits>
#include <algorithm>
#include <array>
#include <tuple>
#include <cmath>

#include "pdfdbgheap.h"

namespace pdf
{

/// Opacity of the fill of the created shape annotations. Fully opaque fill would
/// hide the content of the page below the annotation.
static constexpr float SHAPE_FILL_OPACITY = 0.2f;

/// Default style of the shape annotations (line, polyline, polygon, rectangle,
/// ellipse), which is used until the user selects his own style.
static PDFAnnotationStyle getDefaultShapeStyle()
{
    PDFAnnotationStyle style;
    style.strokeColor = Qt::red;
    style.fillColor = Qt::yellow;
    style.penWidth = 1.0;
    return style;
}

/// Converts the fill color of the style to the color used for the created
/// annotation. Invalid fill color means, that the shape is not filled at all -
/// in that case an invalid color is returned, too. It must not be replaced by a
/// transparent color, because the interior color of an annotation is written
/// without the alpha channel - a transparent black would be stored as an opaque
/// black fill (see PDFObjectFactory::operator<<(WrapAnnotationColor)), while a
/// missing interior color means 'not filled at all'.
static QColor getAnnotationFillColor(const PDFAnnotationStyle& style)
{
    QColor color = style.fillColor;

    if (!color.isValid())
    {
        return QColor();
    }

    color.setAlphaF(SHAPE_FILL_OPACITY);
    return color;
}

/// Returns the brush, which is used to preview the fill of the created annotation.
/// Annotation, which is not filled, is previewed using a fully transparent brush.
static QBrush getAnnotationFillBrush(const PDFAnnotationStyle& style)
{
    const QColor color = getAnnotationFillColor(style);
    return QBrush(color.isValid() ? color : QColor(Qt::transparent), Qt::SolidPattern);
}

/// Functions of the text box tool: the size of a text box of a text
/// (the same layout of the text as in PDFFreeTextAnnotation::draw)
/// and the style of the text boxes remembered for the next time.
class PDFCreateFreeTextToolHelper
{
public:
    PDFCreateFreeTextToolHelper() = delete;

    static constexpr int MINIMAL_FONT_SIZE = 4;
    static constexpr int MAXIMAL_FONT_SIZE = 144;

    /// Returns the style of the text box used the last time
    static PDFFreeTextStyle loadStyle()
    {
        PDFFreeTextStyle style;
        const QString styleId = PDFAnnotationStyleSettings::STYLE_TEXT_BOX;

        const QString fontFamily = PDFAnnotationStyleSettings::getValue(styleId, QStringLiteral("fontFamily"), QString()).toString();
        if (!fontFamily.isEmpty())
        {
            style.fontFamily = fontFamily;
        }

        bool ok = false;
        const int fontSize = PDFAnnotationStyleSettings::getValue(styleId, QStringLiteral("fontSize"), QVariant()).toInt(&ok);
        if (ok)
        {
            style.fontSize = qBound(MINIMAL_FONT_SIZE, fontSize, MAXIMAL_FONT_SIZE);
        }

        const QColor textColor(PDFAnnotationStyleSettings::getValue(styleId, QStringLiteral("textColor"), QString()).toString());
        if (textColor.isValid())
        {
            style.textColor = textColor;
        }

        const QString alignment = PDFAnnotationStyleSettings::getValue(styleId, QStringLiteral("alignment"), QString()).toString();
        if (alignment == QLatin1String("center"))
        {
            style.textAlignment = TextAlignment(Qt::AlignTop | Qt::AlignHCenter);
        }
        else if (alignment == QLatin1String("right"))
        {
            style.textAlignment = TextAlignment(Qt::AlignTop | Qt::AlignRight);
        }
        else
        {
            style.textAlignment = TextAlignment(Qt::AlignTop | Qt::AlignLeft);
        }

        return style;
    }

    static void saveStyle(const PDFFreeTextStyle& style)
    {
        const QString styleId = PDFAnnotationStyleSettings::STYLE_TEXT_BOX;
        PDFAnnotationStyleSettings::setValue(styleId, QStringLiteral("fontFamily"), style.fontFamily);
        PDFAnnotationStyleSettings::setValue(styleId, QStringLiteral("fontSize"), qRound(style.fontSize));
        PDFAnnotationStyleSettings::setValue(styleId, QStringLiteral("textColor"), style.textColor.name(QColor::HexRgb));

        const Qt::Alignment alignment = getHorizontalAlignment(style);
        PDFAnnotationStyleSettings::setValue(styleId, QStringLiteral("alignment"), alignment == Qt::AlignHCenter ? QStringLiteral("center")
                                                                                 : alignment == Qt::AlignRight ? QStringLiteral("right")
                                                                                                               : QStringLiteral("left"));
    }

    static Qt::Alignment getHorizontalAlignment(const PDFFreeTextStyle& style)
    {
        const Qt::Alignment alignment = Qt::Alignment(style.textAlignment) & Qt::AlignHorizontal_Mask;
        if (alignment.testFlag(Qt::AlignHCenter))
        {
            return Qt::AlignHCenter;
        }
        if (alignment.testFlag(Qt::AlignRight))
        {
            return Qt::AlignRight;
        }
        return Qt::AlignLeft;
    }

    /// Returns the font, by which the text of the text box is drawn
    /// in the units of the page (see PDFFreeTextAnnotation::draw)
    static QFont createFont(const PDFFreeTextStyle& style)
    {
        QFont font(style.fontFamily);
        font.setPixelSize(qMax(int(style.fontSize), 1));
        return font;
    }

    static QTextOption createTextOption(const PDFFreeTextStyle& style)
    {
        QTextOption option(Qt::AlignTop | getHorizontalAlignment(style));
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        option.setUseDesignMetrics(true);
        return option;
    }

    /// Returns the size of the text drawn by the style in the units of the page
    /// \param style Style
    /// \param text Text
    /// \param wrapWidth Width, in which the text is wrapped (zero or less, if it is not wrapped)
    static QSizeF getTextSize(const PDFFreeTextStyle& style, const QString& text, PDFReal wrapWidth)
    {
        // The lines are laid out as QPainter::drawText lays them out
        QString layoutText = text.isEmpty() ? QStringLiteral(" ") : text;
        layoutText.replace(QLatin1Char('\n'), QChar::LineSeparator);

        const QFont font = createFont(style);
        const PDFReal leading = QFontMetricsF(font).leading();
        const PDFReal lineWidth = wrapWidth > 0.0 ? wrapWidth : 1.0e6;

        QTextLayout layout(layoutText, font);
        layout.setTextOption(createTextOption(style));
        layout.beginLayout();

        PDFReal width = 0.0;
        PDFReal height = -leading;
        while (true)
        {
            QTextLine line = layout.createLine();
            if (!line.isValid())
            {
                break;
            }

            line.setLineWidth(lineWidth);
            height = std::ceil(height + leading);
            line.setPosition(QPointF(0.0, height));
            height += line.ascent() + line.descent();
            width = qMax(width, line.naturalTextWidth());
        }

        layout.endLayout();
        return QSizeF(width, qMax(height, 0.0));
    }

    /// Returns the smallest width of a dragged text box
    static PDFReal getMinimalBoxWidth(const PDFFreeTextStyle& style)
    {
        return 2.0 * PDFCreateFreeTextTool::TEXT_MARGIN + qMax(int(style.fontSize), 1);
    }

    /// Returns the size of the text box of a text, as it is displayed.
    /// \param style Style
    /// \param text Text of the box
    /// \param draggedSize Size of the box dragged by the user: its width is kept and the
    ///        text is wrapped in it, the box is as high as the text at least. An invalid
    ///        size means a box placed by a click, which has the size of its text.
    static QSizeF getBoxSize(const PDFFreeTextStyle& style, const QString& text, QSizeF draggedSize)
    {
        const PDFReal margin = PDFCreateFreeTextTool::TEXT_MARGIN;

        if (draggedSize.isValid())
        {
            const PDFReal width = qMax(draggedSize.width(), getMinimalBoxWidth(style));
            const QSizeF textSize = getTextSize(style, text, width - 2.0 * margin);
            return QSizeF(width, qMax(draggedSize.height(), std::ceil(textSize.height() + 2.0 * margin)));
        }

        // One more unit of the width, so the longest line is not wrapped because of rounding
        const QSizeF textSize = getTextSize(style, text, 0.0);
        return QSizeF(std::ceil(textSize.width() + 1.0 + 2.0 * margin), std::ceil(textSize.height() + 2.0 * margin));
    }

    /// Returns the size of the rectangle on the page, as it is displayed
    static QSizeF getDisplayedSize(const QRectF& pageRectangle, PageRotation rotation)
    {
        const bool isTransposed = rotation == PageRotation::Rotate90 || rotation == PageRotation::Rotate270;
        return isTransposed ? pageRectangle.size().transposed() : pageRectangle.size();
    }

    /// Draws the text of a text box into the box, as PDFFreeTextAnnotation::draw
    /// draws it (the painter draws in the coordinates of the page)
    static void drawText(QPainter* painter, const QRectF& pageRectangle, PageRotation rotation, const PDFFreeTextStyle& style, const QString& text)
    {
        const QSizeF size = getDisplayedSize(pageRectangle, rotation);
        const PDFReal margin = PDFFreeTextAnnotation::getEffectiveTextMargin(PDFCreateFreeTextTool::TEXT_MARGIN, size);

        painter->save();
        painter->setFont(createFont(style));
        painter->translate(PDFPage::getDisplayedTopLeft(pageRectangle, rotation));
        if (rotation != PageRotation::None)
        {
            painter->setWorldTransform(PDFPage::getUprightMatrix(rotation), true);
        }
        painter->scale(1.0, -1.0);
        painter->drawText(QRectF(margin, margin, size.width() - 2.0 * margin, size.height() - 2.0 * margin), text, createTextOption(style));
        painter->restore();
    }
};

/// Functions shared by the tools drawing the shapes
class PDFCreateShapeToolHelper
{
public:
    PDFCreateShapeToolHelper() = delete;

    /// Returns the corner of a square with the opposite corner in the reference
    /// point, the longer side of the rectangle to the point is taken for both sides
    static QPointF getSquareCorner(const QPointF& referencePoint, const QPointF& point)
    {
        const QPointF vector = point - referencePoint;
        const PDFReal side = qMax(qAbs(vector.x()), qAbs(vector.y()));
        return referencePoint + QPointF(vector.x() < 0.0 ? -side : side, vector.y() < 0.0 ? -side : side);
    }

    /// Returns true, if the two points are identical (regardless of the zoom of the view)
    static bool isSamePagePoint(const QPointF& point1, const QPointF& point2)
    {
        return QLineF(point1, point2).length() < 1.0e-3;
    }

    /// Returns true, if the two points of the page are at the same place of the screen
    /// (points less than two pixels apart can't be told apart)
    static bool isSamePlace(PDFDrawWidgetProxy* proxy, PDFInteger pageIndex, const QPointF& point1, const QPointF& point2)
    {
        if (point1 == point2)
        {
            return true;
        }

        const PDFWidgetSnapshot snapshot = proxy->getSnapshot();
        const PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(pageIndex);
        if (!item)
        {
            return false;
        }

        return QLineF(item->pageToDeviceMatrix.map(point1), item->pageToDeviceMatrix.map(point2)).length() < 2.0;
    }

    /// Draws a text next to the cursor (length and angle of the segment being drawn,
    /// the typed length). The label stays inside of the view.
    static void drawCursorText(QPainter* painter, QRect rect, const QWidget* widget, QPoint cursor, const QString& text)
    {
        if (text.isEmpty())
        {
            return;
        }

        painter->save();
        painter->setClipRect(rect);
        painter->setRenderHint(QPainter::Antialiasing, true);

        QFont font = painter->font();
        font.setPointSizeF(qMax(font.pointSizeF() - 1.0, 7.0));
        painter->setFont(font);

        const QFontMetrics fontMetrics(font);
        const int margin = PDFWidgetUtils::scaleDPI_x(widget, 3);
        QRect textRect = fontMetrics.boundingRect(QRect(), Qt::AlignLeft, text).adjusted(-margin, -margin, margin, margin);
        textRect.moveTopLeft(cursor + QPoint(6 * margin, 8 * margin));

        if (textRect.right() > rect.right())
        {
            textRect.moveRight(cursor.x() - 6 * margin);
        }
        if (textRect.bottom() > rect.bottom())
        {
            textRect.moveBottom(cursor.y() - 8 * margin);
        }

        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(255, 255, 255, 235));
        painter->drawRoundedRect(textRect, margin, margin);
        painter->setPen(QColor(Qt::black));
        painter->drawText(textRect.adjusted(margin, margin, -margin, -margin), Qt::AlignLeft | Qt::AlignVCenter, text);

        painter->restore();
    }
};

PDFCreateStickyNoteTool::PDFCreateStickyNoteTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QActionGroup* actionGroup, QObject* parent) :
    BaseClass(proxy, parent),
    m_toolManager(toolManager),
    m_actionGroup(actionGroup),
    m_pickTool(nullptr),
    m_icon(pdf::TextAnnotationIcon::Comment)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Points, this);
    m_pickTool->setSnapToAnnotations(true);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::pointPicked, this, &PDFCreateStickyNoteTool::onPointPicked);
    connect(m_actionGroup, &QActionGroup::triggered, this, &PDFCreateStickyNoteTool::onActionTriggered);

    updateActions();
}

void PDFCreateStickyNoteTool::updateActions()
{
    BaseClass::updateActions();

    if (m_actionGroup)
    {
        const bool isEnabled = getDocument() && getDocument()->getStorage().getSecurityHandler()->isAllowed(PDFSecurityHandler::Permission::ModifyInteractiveItems);
        m_actionGroup->setEnabled(isEnabled);

        if (!isActive() && m_actionGroup->checkedAction())
        {
            m_actionGroup->checkedAction()->setChecked(false);
        }
    }
}

void PDFCreateStickyNoteTool::onActionTriggered(QAction* action)
{
    setActive(action && action->isChecked());

    if (action)
    {
        m_icon = static_cast<TextAnnotationIcon>(action->data().toInt());
    }
}

void PDFCreateStickyNoteTool::onPointPicked(PDFInteger pageIndex, QPointF pagePoint)
{
    bool ok = false;
    QString text = QInputDialog::getText(getProxy()->getWidget(), tr("Sticky note"), tr("Enter text to be displayed in the sticky note"), QLineEdit::Normal, QString(), &ok);

    // The document can be changed (read again from the disk), while the dialog is shown
    const bool isPageValid = getDocument() && pageIndex >= 0 && pageIndex < PDFInteger(getDocument()->getCatalog()->getPageCount());
    if (ok && !text.isEmpty() && isPageValid)
    {
        PDFDocumentModifier modifier(getDocument());

        QString author = PDFAuthorSettings::getAuthorName();
        PDFObjectReference page = getDocument()->getCatalog()->getPage(pageIndex)->getPageReference();
        modifier.getBuilder()->createAnnotationText(page, QRectF(pagePoint, QSizeF(0, 0)), m_icon, author, QString(), text, false);
        modifier.markAnnotationsChanged();

        if (modifier.finalize())
        {
            Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
        }

        setActive(false);
    }
    else
    {
        m_pickTool->resetTool();
    }
}

PDFCreateHyperlinkTool::PDFCreateHyperlinkTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_toolManager(toolManager),
    m_pickTool(nullptr)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Rectangles, this);
    m_pickTool->setSnapToAnnotations(true);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::rectanglePicked, this, &PDFCreateHyperlinkTool::onRectanglePicked);

    updateActions();
}

LinkHighlightMode PDFCreateHyperlinkTool::getHighlightMode() const
{
    return m_highlightMode;
}

void PDFCreateHyperlinkTool::setHighlightMode(const LinkHighlightMode& highlightMode)
{
    m_highlightMode = highlightMode;
}

void PDFCreateHyperlinkTool::onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle)
{
    if (pageRectangle.isEmpty())
    {
        // Two clicks at one place, such a link could not be clicked
        return;
    }

    bool ok = false;
    QString url = QInputDialog::getText(getProxy()->getWidget(), tr("Hyperlink"), tr("Enter url address of the hyperlink"), QLineEdit::Normal, QString(), &ok);

    // The document can be changed (read again from the disk), while the dialog is shown
    const bool isPageValid = getDocument() && pageIndex >= 0 && pageIndex < PDFInteger(getDocument()->getCatalog()->getPageCount());
    if (ok && !url.isEmpty() && isPageValid)
    {
        PDFDocumentModifier modifier(getDocument());

        PDFObjectReference page = getDocument()->getCatalog()->getPage(pageIndex)->getPageReference();
        modifier.getBuilder()->createAnnotationLink(page, pageRectangle, url, m_highlightMode);
        modifier.markAnnotationsChanged();

        if (modifier.finalize())
        {
            Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
        }

        setActive(false);
    }
}

PDFCreateInDocumentHyperlinkTool::PDFCreateInDocumentHyperlinkTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QActionGroup* actionGroup, QObject* parent) :
    BaseClass(proxy, parent),
    m_toolManager(toolManager),
    m_actionGroup(actionGroup),
    m_pickTool(nullptr)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Rectangles, this);
    m_pickTool->setSnapToAnnotations(true);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::rectanglePicked, this, &PDFCreateInDocumentHyperlinkTool::onLinkRectanglePicked);
    connect(m_actionGroup, &QActionGroup::triggered, this, &PDFCreateInDocumentHyperlinkTool::onActionTriggered);

    updateActions();
}

LinkHighlightMode PDFCreateInDocumentHyperlinkTool::getHighlightMode() const
{
    return m_highlightMode;
}

void PDFCreateInDocumentHyperlinkTool::setHighlightMode(const LinkHighlightMode& highlightMode)
{
    m_highlightMode = highlightMode;
}

void PDFCreateInDocumentHyperlinkTool::updateActions()
{
    BaseClass::updateActions();

    if (m_actionGroup)
    {
        const bool isEnabled = getDocument() && getDocument()->getStorage().getSecurityHandler()->isAllowed(PDFSecurityHandler::Permission::ModifyInteractiveItems);
        m_actionGroup->setEnabled(isEnabled);

        if (!isActive() && m_actionGroup->checkedAction())
        {
            m_actionGroup->checkedAction()->setChecked(false);
        }
    }
}

void PDFCreateInDocumentHyperlinkTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (active)
    {
        resetPendingLink();
        Q_EMIT messageDisplayRequest(tr("Drag a rectangle on the place, which opens the link when it is clicked. Esc stops the tool."), 15000);
    }
    else
    {
        if (!m_isPickingTarget)
        {
            resetPendingLink();
        }
        m_pickTool->resetTool();
    }
}

void PDFCreateInDocumentHyperlinkTool::onActionTriggered(QAction* action)
{
    if (action)
    {
        m_destinationType = static_cast<DestinationType>(action->data().toInt());
        m_inheritZoom = action->property("inheritZoom").toBool();
    }

    setActive(action && action->isChecked());
}

void PDFCreateInDocumentHyperlinkTool::onLinkRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle)
{
    if (pageRectangle.isEmpty())
    {
        m_pickTool->resetTool();
        return;
    }

    m_linkPageIndex = pageIndex;
    m_linkRectangle = pageRectangle;

    if (isRectangleDestination())
    {
        Q_EMIT messageDisplayRequest(tr("Now go to the target page and drag a rectangle around the place, which the link shows. Esc stops the tool."), 15000);
        m_isPickingTarget = true;
        m_toolManager->pickRectangle([this](PDFInteger targetPageIndex, QRectF targetRectangle) { onTargetRectanglePicked(targetPageIndex, targetRectangle); });
    }
    else
    {
        Q_EMIT messageDisplayRequest(tr("Now click the page, which the link shows. Esc stops the tool."), 15000);
        m_isPickingTarget = true;
        m_toolManager->pickPage([this](PDFInteger targetPageIndex) { onTargetPagePicked(targetPageIndex); });
    }
}

void PDFCreateInDocumentHyperlinkTool::onTargetPagePicked(PDFInteger pageIndex)
{
    createLinkAnnotation(createDestination(pageIndex, QRectF()));
}

void PDFCreateInDocumentHyperlinkTool::onTargetRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle)
{
    if (pageRectangle.isEmpty())
    {
        resetPendingLink();
        updateActions();
        return;
    }

    createLinkAnnotation(createDestination(pageIndex, pageRectangle));
}

void PDFCreateInDocumentHyperlinkTool::createLinkAnnotation(const PDFDestination& destination)
{
    if (m_linkPageIndex < 0 || m_linkRectangle.isEmpty() || !destination.isValid())
    {
        return;
    }

    PDFDocumentModifier modifier(getDocument());

    PDFObjectReference page = getDocument()->getCatalog()->getPage(m_linkPageIndex)->getPageReference();
    PDFObjectReference action = modifier.getBuilder()->createActionGoTo(destination);
    modifier.getBuilder()->createAnnotationLink(page, m_linkRectangle, action, m_highlightMode);
    modifier.markAnnotationsChanged();

    if (modifier.finalize())
    {
        Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    }

    resetPendingLink();
    setActive(false);
    updateActions();
}

PDFDestination PDFCreateInDocumentHyperlinkTool::createDestination(PDFInteger pageIndex, QRectF pageRectangle) const
{
    PDFDestination destination;
    destination.setDestinationType(m_destinationType);
    destination.setPageIndex(pageIndex);
    destination.setPageReference(getDocument()->getCatalog()->getPage(pageIndex)->getPageReference());
    destination.setZoom(m_inheritZoom ? std::numeric_limits<PDFReal>::quiet_NaN() : getProxy()->getZoom());

    if (!pageRectangle.isEmpty())
    {
        destination.setLeft(pageRectangle.left());
        destination.setRight(pageRectangle.right());
        destination.setTop(pageRectangle.bottom());
        destination.setBottom(pageRectangle.top());
    }

    return destination;
}

bool PDFCreateInDocumentHyperlinkTool::isRectangleDestination() const
{
    switch (m_destinationType)
    {
        case DestinationType::FitR:
        case DestinationType::XYZ:
            return true;

        case DestinationType::Fit:
        case DestinationType::FitH:
        case DestinationType::FitV:
        case DestinationType::FitB:
        case DestinationType::FitBH:
        case DestinationType::FitBV:
        case DestinationType::Invalid:
        case DestinationType::Named:
            break;
    }

    return false;
}

void PDFCreateInDocumentHyperlinkTool::resetPendingLink()
{
    m_isPickingTarget = false;
    m_linkPageIndex = -1;
    m_linkRectangle = QRectF();
}

PDFCreateFreeTextTool::PDFCreateFreeTextTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_toolManager(toolManager),
    m_pickTool(nullptr),
    m_style(PDFCreateFreeTextToolHelper::loadStyle())
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Rectangles, this);
    m_pickTool->setSnapToAnnotations(true);

    // The outline of the text box is drawn by this tool
    m_pickTool->setDrawSelectionRectangle(false);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::rectanglePicked, this, &PDFCreateFreeTextTool::onRectanglePicked);
    connect(proxy, &PDFDrawWidgetProxy::drawSpaceChanged, this, &PDFCreateFreeTextTool::updateEditorGeometry);

    // A click places the text box at the clicked point (the box has
    // the size of its text), a drag picks the width of the box
    updateClickRectangleSize();
    updateActions();
}

PDFCreateFreeTextTool::~PDFCreateFreeTextTool()
{
    closeEditor();
}

void PDFCreateFreeTextTool::setStyle(const PDFFreeTextStyle& style)
{
    m_style = style;
    PDFCreateFreeTextToolHelper::saveStyle(m_style);
    updateClickRectangleSize();
    updateStyleWidgets();
    updateEditorGeometry();
    Q_EMIT getProxy()->repaintNeeded();
}

void PDFCreateFreeTextTool::setActiveImpl(bool active)
{
    if (!active)
    {
        // The text being typed is written, when the tool is switched off
        commitText();
    }

    BaseClass::setActiveImpl(active);
    m_isMouseOverWidget = false;

    if (active)
    {
        Q_EMIT messageDisplayRequest(tr("Click where the text box starts, or drag its width, then type the text. Ctrl + Enter or a click elsewhere writes it, Esc drops it."), 25000);
    }
}

void PDFCreateFreeTextTool::updateClickRectangleSize()
{
    m_pickTool->setClickRectangleSize(PDFCreateFreeTextToolHelper::getBoxSize(m_style, tr("Text"), QSizeF()));
}

void PDFCreateFreeTextTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    // The outline of the text box follows the cursor
    m_isMouseOverWidget = true;
    BaseClass::mouseMoveEvent(widget, event);
}

void PDFCreateFreeTextTool::mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event)
{
    // The second press of two quick clicks is a click like any other one
    // (it must not open the comment of the markup below the cursor)
    mousePressEvent(widget, event);
}

bool PDFCreateFreeTextTool::cancelPendingInput()
{
    if (m_editor)
    {
        cancelText();
        return true;
    }

    if (!m_pickTool->getPickedPoints().empty())
    {
        m_pickTool->resetTool();
        return true;
    }

    return false;
}

QRectF PDFCreateFreeTextTool::getTextBoxRectangle() const
{
    const PDFDocument* document = getDocument();
    if (!m_editor || !document || m_pageIndex < 0 || m_pageIndex >= PDFInteger(document->getCatalog()->getPageCount()))
    {
        return QRectF();
    }

    // An empty box has the size of the placeholder text, so there is a place to type into
    QString text = m_editor->toPlainText();
    if (text.isEmpty())
    {
        text = tr("Text");
    }

    const PageRotation rotation = document->getCatalog()->getPage(m_pageIndex)->getPageRotation();
    return PDFPage::getUprightRectangle(m_topLeft, PDFCreateFreeTextToolHelper::getBoxSize(m_style, text, m_draggedSize), rotation);
}

QRectF PDFCreateFreeTextTool::getPreviewRectangle(PDFInteger* pageIndex) const
{
    if (pageIndex)
    {
        *pageIndex = -1;
    }

    const PDFDocument* document = getDocument();
    if (m_editor || !document || !isActive())
    {
        return QRectF();
    }

    const QPointF snappedPoint = m_pickTool->getSnappedPoint();
    const std::vector<QPointF>& points = m_pickTool->getPickedPoints();

    QPointF topLeft;
    QSizeF draggedSize;
    PDFInteger previewPageIndex = -1;
    PageRotation rotation = PageRotation::None;

    if (points.empty())
    {
        // Nothing is picked yet, the box of a click follows the cursor
        if (!m_isMouseOverWidget)
        {
            return QRectF();
        }

        previewPageIndex = getProxy()->getPageUnderPoint(snappedPoint.toPoint(), &topLeft);
        if (previewPageIndex < 0 || previewPageIndex >= PDFInteger(document->getCatalog()->getPageCount()))
        {
            return QRectF();
        }

        rotation = document->getCatalog()->getPage(previewPageIndex)->getPageRotation();
    }
    else
    {
        previewPageIndex = m_pickTool->getPageIndex();
        const PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
        const PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(previewPageIndex);
        if (!item || previewPageIndex < 0 || previewPageIndex >= PDFInteger(document->getCatalog()->getPageCount()))
        {
            return QRectF();
        }

        rotation = document->getCatalog()->getPage(previewPageIndex)->getPageRotation();
        topLeft = points.front();

        // The box is being dragged, when the mouse is far enough from the pressed point
        const QPointF pressedPoint = item->pageToDeviceMatrix.map(points.front());
        if ((snappedPoint - pressedPoint).manhattanLength() >= QApplication::startDragDistance())
        {
            const QRectF draggedRectangle = QRectF(points.front(), item->pageToDeviceMatrix.inverted().map(snappedPoint)).normalized();
            topLeft = PDFPage::getDisplayedTopLeft(draggedRectangle, rotation);

            const QSizeF size = PDFCreateFreeTextToolHelper::getDisplayedSize(draggedRectangle, rotation);
            if (size.width() >= PDFCreateFreeTextToolHelper::getMinimalBoxWidth(m_style))
            {
                draggedSize = size;
            }
        }
    }

    if (pageIndex)
    {
        *pageIndex = previewPageIndex;
    }

    return PDFPage::getUprightRectangle(topLeft, PDFCreateFreeTextToolHelper::getBoxSize(m_style, tr("Text"), draggedSize), rotation);
}

void PDFCreateFreeTextTool::drawPage(QPainter* painter,
                                     PDFInteger pageIndex,
                                     const PDFPrecompiledPage* compiledPage,
                                     PDFTextLayoutGetter& layoutGetter,
                                     const QTransform& pagePointToDevicePointMatrix,
                                     const PDFColorConvertor& convertor,
                                     QList<PDFRenderError>& errors) const
{
    BaseClass::drawPage(painter, pageIndex, compiledPage, layoutGetter, pagePointToDevicePointMatrix, convertor, errors);

    const PDFDocument* document = getDocument();
    if (!document || pageIndex < 0 || pageIndex >= PDFInteger(document->getCatalog()->getPageCount()))
    {
        return;
    }

    // The text box being typed: its outline is drawn here, its text is shown
    // by the editor. Otherwise the outline of the box, which a click or the
    // drag in progress would create, with a sample of the text.
    QRectF rectangle;
    bool isSampleTextDrawn = false;

    if (m_editor)
    {
        if (pageIndex == m_pageIndex)
        {
            rectangle = getTextBoxRectangle();
        }
    }
    else
    {
        PDFInteger previewPageIndex = -1;
        const QRectF previewRectangle = getPreviewRectangle(&previewPageIndex);
        if (previewPageIndex == pageIndex)
        {
            rectangle = previewRectangle;
            isSampleTextDrawn = true;
        }
    }

    if (!rectangle.isValid())
    {
        return;
    }

    painter->setWorldTransform(QTransform(pagePointToDevicePointMatrix), true);

    // Jakub Melka: see the comment in PDFCreateLineTypeTool::drawPage
    PDFColorConvertor annotationConvertor = convertor;
    PDFRenderer::applyFeaturesToAnnotationColorConvertor(getProxy()->getFeatures(), annotationConvertor);

    // The border of a new text box is a black line of the width 1
    QPen pen = annotationConvertor.convert(QPen(QColor(Qt::black)), false, false);
    pen.setWidthF(1.0);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);
    painter->setRenderHint(QPainter::Antialiasing);
    painter->drawRect(rectangle);

    if (isSampleTextDrawn)
    {
        const PageRotation rotation = document->getCatalog()->getPage(pageIndex)->getPageRotation();
        painter->setOpacity(0.45);
        painter->setPen(annotationConvertor.convert(m_style.textColor.isValid() ? m_style.textColor : QColor(Qt::black), false, true));
        PDFCreateFreeTextToolHelper::drawText(painter, rectangle, rotation, m_style, tr("Text"));
    }
}

void PDFCreateFreeTextTool::onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle)
{
    const PDFDocument* document = getDocument();
    if (!document || pageIndex < 0 || pageIndex >= PDFInteger(document->getCatalog()->getPageCount()))
    {
        return;
    }

    // A box dragged narrower than a character is taken as a click
    const PageRotation rotation = document->getCatalog()->getPage(pageIndex)->getPageRotation();
    const QSizeF size = PDFCreateFreeTextToolHelper::getDisplayedSize(pageRectangle, rotation);
    const bool isClicked = m_pickTool->isClickRectangle() || size.width() < PDFCreateFreeTextToolHelper::getMinimalBoxWidth(m_style);

    beginText(pageIndex, pageRectangle, isClicked);
}

bool PDFCreateFreeTextTool::beginText(PDFInteger pageIndex, const QRectF& pageRectangle, bool isClicked)
{
    if (m_editor)
    {
        // The text box typed before is written, which can stop the tool
        commitText();

        if (!isActive())
        {
            return false;
        }
    }

    const PDFDocument* document = getDocument();
    if (!document || pageIndex < 0 || pageIndex >= PDFInteger(document->getCatalog()->getPageCount()))
    {
        return false;
    }

    const PageRotation rotation = document->getCatalog()->getPage(pageIndex)->getPageRotation();
    const QRectF rectangle = pageRectangle.normalized();

    m_pageIndex = pageIndex;
    m_topLeft = PDFPage::getDisplayedTopLeft(rectangle, rotation);
    m_draggedSize = isClicked ? QSizeF() : PDFCreateFreeTextToolHelper::getDisplayedSize(rectangle, rotation);

    QWidget* drawWidget = getProxy()->getWidget()->getDrawWidget()->getWidget();

    // The text is typed directly into the box on the page
    QPlainTextEdit* editor = new QPlainTextEdit(drawWidget);
    m_editor = editor;
    editor->setObjectName("pdfTextBoxEdit");
    editor->setFrameShape(QFrame::NoFrame);
    editor->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    editor->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    editor->setLineWrapMode(isClicked ? QPlainTextEdit::NoWrap : QPlainTextEdit::WidgetWidth);
    editor->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    editor->setTabChangesFocus(true);
    editor->setPlaceholderText(tr("Text"));
    editor->document()->setDocumentMargin(0);
    editor->document()->setUseDesignMetrics(true);
    editor->setStyleSheet("QPlainTextEdit { background: transparent; border: none; }");
    editor->viewport()->setAutoFillBackground(false);

    // Bar with the style of the text, next to the box
    QFrame* styleBar = new QFrame(drawWidget);
    m_styleBar = styleBar;
    styleBar->setObjectName("pdfTextBoxStyleBar");
    styleBar->setFrameShape(QFrame::StyledPanel);
    styleBar->setAutoFillBackground(true);

    QHBoxLayout* layout = new QHBoxLayout(styleBar);
    layout->setContentsMargins(4, 3, 4, 3);
    layout->setSpacing(3);

    QFontComboBox* fontComboBox = new QFontComboBox(styleBar);
    fontComboBox->setObjectName("pdfTextBoxFont");
    fontComboBox->setFocusPolicy(Qt::ClickFocus);
    fontComboBox->setMaximumWidth(PDFWidgetUtils::scaleDPI_x(drawWidget, 170));
    fontComboBox->setToolTip(tr("Font of the text"));
    layout->addWidget(fontComboBox);

    QSpinBox* sizeSpinBox = new QSpinBox(styleBar);
    sizeSpinBox->setObjectName("pdfTextBoxSize");
    sizeSpinBox->setFocusPolicy(Qt::ClickFocus);
    sizeSpinBox->setRange(PDFCreateFreeTextToolHelper::MINIMAL_FONT_SIZE, PDFCreateFreeTextToolHelper::MAXIMAL_FONT_SIZE);
    sizeSpinBox->setSuffix(tr(" pt"));
    sizeSpinBox->setToolTip(tr("Size of the text"));
    layout->addWidget(sizeSpinBox);

    auto createButton = [styleBar, layout](const char* name, const QString& iconPath, const QString& text, const QString& toolTip, bool checkable)
    {
        QToolButton* button = new QToolButton(styleBar);
        button->setObjectName(name);
        if (!iconPath.isEmpty() && QFile::exists(iconPath))
        {
            button->setIcon(QIcon(iconPath));
        }
        else
        {
            button->setText(text);
        }
        button->setToolTip(toolTip);
        button->setCheckable(checkable);
        button->setAutoRaise(true);
        button->setFocusPolicy(Qt::NoFocus);
        layout->addWidget(button);
        return button;
    };

    QToolButton* colorButton = createButton("pdfTextBoxColor", QString(), tr("Color"), tr("Color of the text"), false);
    connect(colorButton, &QToolButton::clicked, this, [this]()
    {
        QColor color;
        {
            // The dialog takes the focus, the text is not written because of it
            PDFTemporaryValueChange guard(&m_isCommitting, true);
            color = QColorDialog::getColor(m_style.textColor, m_styleBar, tr("Color of the Text"));
        }

        if (color.isValid() && m_editor)
        {
            PDFFreeTextStyle style = m_style;
            style.textColor = color;
            setStyle(style);
        }

        if (m_editor)
        {
            m_editor->setFocus();
        }
    });

    const std::array<std::tuple<const char*, const char*, QString, QString, Qt::Alignment>, 3> alignments = {
        std::make_tuple("pdfTextBoxAlignLeft", ":/resources/pce-align-left.svg", tr("L"), tr("Align the lines to the left"), Qt::Alignment(Qt::AlignLeft)),
        std::make_tuple("pdfTextBoxAlignCenter", ":/resources/pce-align-h-center.svg", tr("C"), tr("Center the lines"), Qt::Alignment(Qt::AlignHCenter)),
        std::make_tuple("pdfTextBoxAlignRight", ":/resources/pce-align-right.svg", tr("R"), tr("Align the lines to the right"), Qt::Alignment(Qt::AlignRight))
    };

    for (const auto& [name, iconPath, text, toolTip, alignment] : alignments)
    {
        QToolButton* button = createButton(name, QString::fromLatin1(iconPath), text, toolTip, true);
        const Qt::Alignment buttonAlignment = alignment;
        connect(button, &QToolButton::clicked, this, [this, buttonAlignment]()
        {
            PDFFreeTextStyle style = m_style;
            style.textAlignment = TextAlignment(Qt::AlignTop | buttonAlignment);
            setStyle(style);
        });
    }

    QCheckBox* keepCheckBox = new QCheckBox(tr("Keep drawing"), styleBar);
    keepCheckBox->setObjectName("pdfTextBoxKeep");
    keepCheckBox->setFocusPolicy(Qt::NoFocus);
    keepCheckBox->setToolTip(tr("The tool stays on after the text box is written, so you can place more of them in a row. Esc stops the tool."));
    keepCheckBox->setChecked(PDFAnnotationStyleSettings::isToolKeptActive());
    connect(keepCheckBox, &QCheckBox::toggled, this, [](bool checked) { PDFAnnotationStyleSettings::setToolKeptActive(checked); });
    layout->addWidget(keepCheckBox);

    updateStyleWidgets();

    connect(fontComboBox, &QFontComboBox::currentFontChanged, this, &PDFCreateFreeTextTool::onStyleEdited);
    connect(sizeSpinBox, &QSpinBox::valueChanged, this, &PDFCreateFreeTextTool::onStyleEdited);
    connect(fontComboBox, &QFontComboBox::activated, this, [this]()
    {
        // A font was chosen in the list, the typing goes on
        if (m_editor)
        {
            m_editor->setFocus();
        }
    });
    connect(editor, &QPlainTextEdit::textChanged, this, [this]()
    {
        updateEditorGeometry();
        Q_EMIT getProxy()->repaintNeeded();
    });

    editor->installEventFilter(this);
    styleBar->installEventFilter(this);
    for (QWidget* child : styleBar->findChildren<QWidget*>())
    {
        child->installEventFilter(this);
    }

    styleBar->adjustSize();
    updateEditorGeometry();
    setPendingInputEditor(editor, styleBar);
    editor->setFocus(Qt::MouseFocusReason);

    Q_EMIT getProxy()->repaintNeeded();
    return true;
}

void PDFCreateFreeTextTool::updateStyleWidgets()
{
    if (!m_styleBar)
    {
        return;
    }

    PDFTemporaryValueChange guard(&m_isUpdatingWidgets, true);

    if (QFontComboBox* fontComboBox = m_styleBar->findChild<QFontComboBox*>("pdfTextBoxFont"))
    {
        fontComboBox->setCurrentFont(QFont(m_style.fontFamily));
    }

    if (QSpinBox* sizeSpinBox = m_styleBar->findChild<QSpinBox*>("pdfTextBoxSize"))
    {
        sizeSpinBox->setValue(qRound(m_style.fontSize));
    }

    if (QToolButton* colorButton = m_styleBar->findChild<QToolButton*>("pdfTextBoxColor"))
    {
        QPixmap pixmap(16, 16);
        pixmap.fill(m_style.textColor.isValid() ? m_style.textColor : QColor(Qt::black));
        colorButton->setIcon(QIcon(pixmap));
    }

    const Qt::Alignment alignment = PDFCreateFreeTextToolHelper::getHorizontalAlignment(m_style);
    const std::array<std::pair<const char*, Qt::Alignment>, 3> buttons = {
        std::make_pair("pdfTextBoxAlignLeft", Qt::Alignment(Qt::AlignLeft)),
        std::make_pair("pdfTextBoxAlignCenter", Qt::Alignment(Qt::AlignHCenter)),
        std::make_pair("pdfTextBoxAlignRight", Qt::Alignment(Qt::AlignRight))
    };
    for (const auto& [name, buttonAlignment] : buttons)
    {
        if (QToolButton* button = m_styleBar->findChild<QToolButton*>(name))
        {
            button->setChecked(alignment == buttonAlignment);
        }
    }
}

void PDFCreateFreeTextTool::onStyleEdited()
{
    if (!m_styleBar || m_isUpdatingWidgets)
    {
        return;
    }

    PDFFreeTextStyle style = m_style;

    // The family is changed only by the user, so the default font stays, when
    // it is not installed (the combo box shows another font instead of it)
    const QFontComboBox* fontComboBox = m_styleBar->findChild<QFontComboBox*>("pdfTextBoxFont");
    if (fontComboBox && sender() == fontComboBox)
    {
        style.fontFamily = fontComboBox->currentFont().family();
    }

    if (const QSpinBox* sizeSpinBox = m_styleBar->findChild<QSpinBox*>("pdfTextBoxSize"))
    {
        style.fontSize = sizeSpinBox->value();
    }

    setStyle(style);
}

void PDFCreateFreeTextTool::updateEditorGeometry()
{
    if (!m_editor || !m_styleBar)
    {
        return;
    }

    const PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
    const PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(m_pageIndex);
    const QRectF pageRectangle = getTextBoxRectangle();
    if (!item || !pageRectangle.isValid())
    {
        // The page is not displayed now, the text waits for it
        m_editor->hide();
        m_styleBar->hide();
        return;
    }

    const QTransform& matrix = item->pageToDeviceMatrix;
    const PDFReal scale = QLineF(matrix.map(QPointF(0, 0)), matrix.map(QPointF(0, 1))).length();
    const QRectF deviceRectangle = matrix.mapRect(pageRectangle);

    // The font of the page at the zoom of the view
    QFont font = PDFCreateFreeTextToolHelper::createFont(m_style);
    const PDFReal pixelSize = qBound(2.0, font.pixelSize() * scale, 2000.0);
    font.setHintingPreference(QFont::PreferNoHinting);
    font.setPointSizeF(pixelSize * 72.0 / qMax(m_editor->logicalDpiY(), 1));
    if (m_editor->font() != font)
    {
        m_editor->setFont(font);
    }

    QPalette palette = m_editor->palette();
    palette.setColor(QPalette::Base, QColor(255, 255, 255, 0));
    palette.setColor(QPalette::Text, m_style.textColor.isValid() ? m_style.textColor : QColor(Qt::black));
    if (m_editor->palette() != palette)
    {
        m_editor->setPalette(palette);
    }

    QTextOption option = m_editor->document()->defaultTextOption();
    const Qt::Alignment alignment = PDFCreateFreeTextToolHelper::getHorizontalAlignment(m_style);
    if (option.alignment() != alignment)
    {
        option.setAlignment(alignment);
        m_editor->document()->setDefaultTextOption(option);
    }

    // The editor covers the place of the text in the box. A few pixels are
    // added, so the text is not scrolled because of the cursor behind it.
    const PDFReal margin = PDFFreeTextAnnotation::getEffectiveTextMargin(TEXT_MARGIN, deviceRectangle.size() / qMax(scale, 1.0e-6)) * scale;
    QRect geometry = deviceRectangle.adjusted(margin, margin, -margin, -margin).toAlignedRect();
    geometry.setWidth(qMax(geometry.width(), 4) + (m_draggedSize.isValid() ? 0 : 2));
    geometry.setHeight(qMax(geometry.height(), 4) + 2);
    m_editor->setGeometry(geometry);
    m_editor->show();
    m_editor->horizontalScrollBar()->setValue(0);
    m_editor->verticalScrollBar()->setValue(0);

    // The bar is above the box, or below it at the top of the view
    const QRect boxGeometry = deviceRectangle.toAlignedRect();
    const QSize barSize = m_styleBar->sizeHint();
    const int gap = PDFWidgetUtils::scaleDPI_y(m_styleBar, 8);
    int x = boxGeometry.left();
    int y = boxGeometry.top() - barSize.height() - gap;
    if (y < 0)
    {
        y = boxGeometry.bottom() + gap;
    }
    if (QWidget* parentWidget = m_styleBar->parentWidget())
    {
        x = qBound(0, x, qMax(parentWidget->width() - barSize.width(), 0));
        y = qBound(0, y, qMax(parentWidget->height() - barSize.height(), 0));
    }
    m_styleBar->setGeometry(QRect(QPoint(x, y), barSize));
    m_styleBar->show();
    m_styleBar->raise();
}

bool PDFCreateFreeTextTool::eventFilter(QObject* watched, QEvent* event)
{
    QWidget* watchedWidget = qobject_cast<QWidget*>(watched);
    const bool isEditor = watchedWidget && m_editor && watchedWidget == m_editor;
    const bool isStyleBar = watchedWidget && m_styleBar && (watchedWidget == m_styleBar || m_styleBar->isAncestorOf(watchedWidget));

    if (isEditor || isStyleBar)
    {
        switch (event->type())
        {
            case QEvent::KeyPress:
            {
                QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);
                const bool isEnter = keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter;

                if (isEditor && keyEvent->key() == Qt::Key_Escape)
                {
                    // The box is dropped, the tool stays for another one
                    cancelText();
                    return true;
                }

                if (isEditor && isEnter && keyEvent->modifiers().testFlag(Qt::ControlModifier))
                {
                    commitText();
                    return true;
                }

                if (isStyleBar && (keyEvent->key() == Qt::Key_Escape || isEnter))
                {
                    // Back to the text
                    if (m_editor)
                    {
                        m_editor->setFocus();
                    }
                    return true;
                }
                break;
            }

            case QEvent::ShortcutOverride:
            {
                // Keys typed into the editor must not trigger the shortcuts of the main window
                acceptEditorShortcutOverride(static_cast<QKeyEvent*>(event));
                return false;
            }

            case QEvent::FocusOut:
            {
                QFocusEvent* focusEvent = static_cast<QFocusEvent*>(event);
                const bool isPopup = focusEvent->reason() == Qt::PopupFocusReason || focusEvent->reason() == Qt::ActiveWindowFocusReason;
                if (!isPopup && !m_isCommitting)
                {
                    // The focus went elsewhere - the text is written (later, the change of the focus is in progress)
                    QMetaObject::invokeMethod(this, [this]()
                    {
                        QWidget* focusWidget = QApplication::focusWidget();
                        const bool hasFocus = focusWidget && ((m_editor && focusWidget == m_editor) ||
                                                              (m_styleBar && (focusWidget == m_styleBar || m_styleBar->isAncestorOf(focusWidget))));
                        const bool hasPopup = QApplication::activePopupWidget() || QApplication::activeModalWidget();
                        if (m_editor && !hasFocus && !hasPopup && !m_isCommitting)
                        {
                            commitText();
                        }
                    }, Qt::QueuedConnection);
                }
                break;
            }

            default:
                break;
        }
    }

    return BaseClass::eventFilter(watched, event);
}

void PDFCreateFreeTextTool::closeEditor()
{
    setPendingInputEditor(nullptr);

    QPlainTextEdit* editor = m_editor;
    QWidget* styleBar = m_styleBar;
    m_editor = nullptr;
    m_styleBar = nullptr;
    m_pageIndex = -1;
    m_draggedSize = QSizeF();

    const bool hadFocus = editor && QApplication::focusWidget() && (QApplication::focusWidget() == editor || (styleBar && styleBar->isAncestorOf(QApplication::focusWidget())));

    for (QWidget* widget : { static_cast<QWidget*>(editor), styleBar })
    {
        if (widget)
        {
            widget->removeEventFilter(this);
            for (QWidget* child : widget->findChildren<QWidget*>())
            {
                child->removeEventFilter(this);
            }
            widget->hide();
            widget->deleteLater();
        }
    }

    if (hadFocus)
    {
        // Keys go to the page again (Esc stops the tool, typed lengths...)
        getProxy()->getWidget()->getDrawWidget()->getWidget()->setFocus();
    }
}

void PDFCreateFreeTextTool::cancelText()
{
    if (!m_editor)
    {
        return;
    }

    PDFTemporaryValueChange guard(&m_isCommitting, true);
    closeEditor();
    m_pickTool->resetTool();
    Q_EMIT getProxy()->repaintNeeded();
}

void PDFCreateFreeTextTool::commitText()
{
    if (!m_editor || m_isCommitting)
    {
        return;
    }

    PDFTemporaryValueChange guard(&m_isCommitting, true);

    QString text = m_editor->toPlainText();

    // Empty lines at the end are not wanted
    while (text.endsWith(QLatin1Char('\n')))
    {
        text.chop(1);
    }

    const PDFDocument* document = getDocument();
    const PDFInteger pageIndex = m_pageIndex;
    const bool isValid = !text.trimmed().isEmpty() && document && pageIndex >= 0 && pageIndex < PDFInteger(document->getCatalog()->getPageCount());

    QRectF rectangle;
    if (isValid)
    {
        const PageRotation rotation = document->getCatalog()->getPage(pageIndex)->getPageRotation();
        rectangle = PDFPage::getUprightRectangle(m_topLeft, PDFCreateFreeTextToolHelper::getBoxSize(m_style, text, m_draggedSize), rotation);
    }

    closeEditor();
    m_pickTool->resetTool();
    Q_EMIT getProxy()->repaintNeeded();

    if (!isValid)
    {
        // Nothing was typed, the tool waits for another box
        return;
    }

    PDFDocumentModifier modifier(document);
    PDFDocumentBuilder* builder = modifier.getBuilder();

    const PDFObjectReference page = document->getCatalog()->getPage(pageIndex)->getPageReference();
    const PDFObjectReference annotation = builder->createAnnotationFreeText(page, rectangle, PDFAuthorSettings::getAuthorName(), QString(), text, m_style, false);

    // The text does not touch the border of the box
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem(PDFFreeTextAnnotation::TEXT_MARGIN_KEY);
    factory << TEXT_MARGIN;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->mergeTo(annotation, factory.takeObject());
    builder->updateAnnotationAppearanceStreams(annotation);
    modifier.markAnnotationsChanged();

    if (modifier.finalize())
    {
        Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    }

    finishMarkup(this, getProxy(), annotation);
}

PDFCreateTypewriterTool::PDFCreateTypewriterTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_toolManager(toolManager)
{
    setCursor(Qt::IBeamCursor);

    // Typed text is placed by widget coordinates, so it must be finished,
    // when the view is scrolled or zoomed.
    connect(proxy, &PDFDrawWidgetProxy::drawSpaceChanged, this, &PDFCreateTypewriterTool::commitText);

    updateActions();
}

PDFCreateTypewriterTool::~PDFCreateTypewriterTool()
{
    delete m_editor;
}

void PDFCreateTypewriterTool::setActiveImpl(bool active)
{
    if (!active)
    {
        commitText();
    }

    BaseClass::setActiveImpl(active);
}

void PDFCreateTypewriterTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    if (!m_editor && event->key() == Qt::Key_Escape)
    {
        // No text is typed, Escape finishes the tool
        setActive(false);
        event->accept();
        return;
    }

    event->ignore();
}

void PDFCreateTypewriterTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() != Qt::LeftButton)
    {
        event->ignore();
        return;
    }

    commitText();
    beginText(event->pos());
    event->accept();
}

void PDFCreateTypewriterTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    event->accept();
}

void PDFCreateTypewriterTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    event->ignore();
}

bool PDFCreateTypewriterTool::beginText(QPoint widgetPoint)
{
    commitText();

    QPointF pagePoint;
    const PDFInteger pageIndex = getProxy()->getPageUnderPoint(widgetPoint, &pagePoint);
    const PDFDocument* document = getDocument();
    if (!document || pageIndex < 0 || pageIndex >= PDFInteger(document->getCatalog()->getPageCount()))
    {
        return false;
    }

    QWidget* drawWidget = getProxy()->getWidget()->getDrawWidget()->getWidget();

    // Scale between page points and widget pixels - measured by the distance
    // on the page between two widget points (works for rotated pages too).
    QPointF pagePoint2;
    getProxy()->getPageUnderPoint(widgetPoint + QPoint(100, 0), &pagePoint2);
    const PDFReal distance = QLineF(pagePoint, pagePoint2).length();
    m_pixelsPerPoint = distance > 0.0 ? 100.0 / distance : 1.0;

    m_pageIndex = pageIndex;
    m_pagePoint = pagePoint;

    m_editor = new QPlainTextEdit(drawWidget);
    m_editor->setFrameShape(QFrame::NoFrame);
    m_editor->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_editor->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_editor->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_editor->setTabChangesFocus(true);
    m_editor->document()->setDocumentMargin(0);

    QFont font(m_style.fontFamily);
    font.setStyleHint(QFont::Helvetica);
    font.setPixelSize(qMax(1, qRound(m_style.fontSize * m_pixelsPerPoint)));
    m_editor->setFont(font);

    QPalette palette = m_editor->palette();
    palette.setColor(QPalette::Base, QColor(255, 255, 255, 0));
    palette.setColor(QPalette::Text, m_style.textColor);
    m_editor->setPalette(palette);
    m_editor->setStyleSheet("QPlainTextEdit { background: transparent; border: 1px dashed #4a90d9; }");

    m_editor->installEventFilter(this);
    connect(m_editor, &QPlainTextEdit::textChanged, this, &PDFCreateTypewriterTool::updateEditorGeometry);

    m_editor->move(widgetPoint);
    updateEditorGeometry();
    m_editor->show();
    setPendingInputEditor(m_editor);
    m_editor->setFocus();
    return true;
}

void PDFCreateTypewriterTool::updateEditorGeometry()
{
    if (!m_editor)
    {
        return;
    }

    QFontMetrics metrics(m_editor->font());
    int width = metrics.horizontalAdvance(QStringLiteral("MM"));
    const QStringList lines = m_editor->toPlainText().split('\n');
    for (const QString& line : lines)
    {
        width = qMax(width, metrics.horizontalAdvance(line) + metrics.horizontalAdvance(QStringLiteral("MM")));
    }
    const int height = metrics.lineSpacing() * qMax<int>(1, lines.size()) + 4;
    m_editor->resize(width + 4, height);
}

bool PDFCreateTypewriterTool::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_editor)
    {
        if (event->type() == QEvent::KeyPress)
        {
            QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);
            if (keyEvent->key() == Qt::Key_Escape ||
                ((keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter) && keyEvent->modifiers().testFlag(Qt::ControlModifier)))
            {
                QMetaObject::invokeMethod(this, &PDFCreateTypewriterTool::commitText, Qt::QueuedConnection);
                return true;
            }
        }
        else if (event->type() == QEvent::FocusOut)
        {
            // Focus moved elsewhere (other window, menu, ...) - finish the text.
            // Popup of the context menu of the editor doesn't finish it.
            QFocusEvent* focusEvent = static_cast<QFocusEvent*>(event);
            if (focusEvent->reason() != Qt::PopupFocusReason)
            {
                QMetaObject::invokeMethod(this, &PDFCreateTypewriterTool::commitText, Qt::QueuedConnection);
            }
        }
    }

    return BaseClass::eventFilter(watched, event);
}

void PDFCreateTypewriterTool::cancelText()
{
    setPendingInputEditor(nullptr);

    if (m_editor)
    {
        QPlainTextEdit* editor = m_editor;
        m_editor = nullptr;
        editor->removeEventFilter(this);
        editor->hide();
        editor->deleteLater();
    }

    m_pageIndex = -1;
}

void PDFCreateTypewriterTool::commitText()
{
    if (!m_editor)
    {
        return;
    }

    QString text = m_editor->toPlainText();
    const PDFInteger pageIndex = m_pageIndex;
    const QPointF pagePoint = m_pagePoint;
    cancelText();

    // Trailing empty lines are not wanted
    while (text.endsWith('\n'))
    {
        text.chop(1);
    }

    const PDFDocument* document = getDocument();
    if (text.trimmed().isEmpty() || !document || pageIndex < 0 || pageIndex >= PDFInteger(document->getCatalog()->getPageCount()))
    {
        return;
    }

    PDFDocumentModifier modifier(document);
    PDFDocumentBuilder* builder = modifier.getBuilder();

    const PDFReal padding = 1.0;
    const PDFObjectReference page = document->getCatalog()->getPage(pageIndex)->getPageReference();

    // Top left corner of the text is at the clicked point, rectangle
    // is expanded to fit the contents, as it is displayed on the page.
    QFont font(m_style.fontFamily);
    font.setPixelSize(qMax(int(std::ceil(m_style.fontSize)), 1));
    QFontMetricsF metrics(font);
    PDFReal textWidth = 0.0;
    const QStringList lines = text.split('\n');
    for (const QString& line : lines)
    {
        textWidth = qMax(textWidth, metrics.horizontalAdvance(line));
    }
    const PDFReal width = textWidth + 2.0 * padding + 1.0;
    const PDFReal height = metrics.lineSpacing() * lines.size() + 2.0 * padding;
    const PageRotation pageRotation = document->getCatalog()->getPage(pageIndex)->getPageRotation();
    const QPointF topLeft = pagePoint + PDFPage::getUprightMatrix(pageRotation).map(QPointF(-padding, padding));
    const QRectF rectangle = PDFPage::getUprightRectangle(topLeft, QSizeF(width, height), pageRotation);

    const PDFObjectReference annotation = builder->createAnnotationFreeText(page, rectangle, PDFAuthorSettings::getAuthorName(), tr("Typewriter"), text, m_style, false, padding);

    // Typewriter text has no border (and no background)
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("IT");
    factory << WrapName("FreeTextTypeWriter");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("BS");
    factory.beginDictionary();
    factory.beginDictionaryItem("W");
    factory << PDFInteger(0);
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Border");
    factory << std::vector<PDFInteger>{ 0, 0, 0 };
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->mergeTo(annotation, factory.takeObject());
    builder->updateAnnotationAppearanceStreams(annotation);

    modifier.markAnnotationsChanged();
    if (modifier.finalize())
    {
        Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    }
}

PDFCreateAnnotationTool::PDFCreateAnnotationTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent)
{

}

bool PDFCreateAnnotationTool::finishMarkup(PDFWidgetTool* tool, PDFDrawWidgetProxy* proxy, PDFObjectReference annotation)
{
    if (PDFAnnotationStyleSettings::isToolKeptActive())
    {
        // The user draws more markups in a row
        return true;
    }

    tool->setActive(false);

    // The new markup is selected, so it can be moved, resized or removed right away
    PDFWidgetAnnotationManager* annotationManager = proxy ? proxy->getAnnotationManager() : nullptr;
    if (annotationManager && annotation.isValid())
    {
        annotationManager->selectAnnotation(annotation, true);
    }

    return false;
}

void PDFCreateAnnotationTool::updateActions()
{
    if (QAction* action = getAction())
    {
        const bool isEnabled = getDocument() && getDocument()->getStorage().getSecurityHandler()->isAllowed(PDFSecurityHandler::Permission::ModifyInteractiveItems);
        action->setChecked(isActive());
        action->setEnabled(isEnabled);
    }
}

PDFCreateLineTypeTool::PDFCreateLineTypeTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, PDFCreateLineTypeTool::Type type, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_toolManager(toolManager),
    m_pickTool(nullptr),
    m_styleManager(nullptr),
    m_type(type)
{
    PDFPickTool::Mode mode = (type != Type::Rectangle && type != Type::CloudRectangle) ? PDFPickTool::Mode::Points : PDFPickTool::Mode::Rectangles;
    m_pickTool = new PDFPickTool(proxy, mode, this);
    m_pickTool->setSnapToAnnotations(true);

    // The points snap to the lines of the drawing as in a CAD program (ends, middles,
    // crossings... of the object snap, switched by F3), ortho and polar tracking
    // of the drafting settings (F8, F10) keep the lines straight
    m_pickTool->setSnapToPageGeometry(true);
    m_pickTool->setDraftingAidsEnabled(mode == PDFPickTool::Mode::Points);
    addTool(m_pickTool);

    // Without a scale of the sheet, a typed length is a length on the paper
    m_lengthEntry.setScaleProvider([](PDFInteger, const QPointF&)
    {
        PDFLengthEntry::Scale scale;
        scale.unitsPerPagePoint = 1.0 / 72.0;
        scale.unit = QStringLiteral("in");
        return scale;
    });

    connect(m_pickTool, &PDFPickTool::pointPicked, this, &PDFCreateLineTypeTool::onPointPicked);
    connect(m_pickTool, &PDFPickTool::rectanglePicked, this, &PDFCreateLineTypeTool::onRectanglePicked);
    m_pickTool->setDrawSelectionRectangle(false);

    // Revision clouds and arrows have their own style, so the usual red outline
    // of a revision cloud is not changed by the fill of the other shapes.
    QString styleId = PDFAnnotationStyleSettings::STYLE_SHAPE;
    PDFAnnotationStyleWidget::StyleItems styleFeatures = PDFAnnotationStyleWidget::StrokeColor | PDFAnnotationStyleWidget::FillColor | PDFAnnotationStyleWidget::PenWidth | PDFAnnotationStyleWidget::KeepTool;
    if (isCloudType())
    {
        styleId = PDFAnnotationStyleSettings::STYLE_CLOUD;
    }
    else if (m_type == Type::Arrow)
    {
        styleId = PDFAnnotationStyleSettings::STYLE_ARROW;
        styleFeatures = PDFAnnotationStyleWidget::StrokeColor | PDFAnnotationStyleWidget::PenWidth | PDFAnnotationStyleWidget::KeepTool;
    }

    m_styleManager = new PDFAnnotationStyleManager(this, styleFeatures, getDefaultStyle(m_type), styleId);
    connect(m_styleManager, &PDFAnnotationStyleManager::styleChanged, this, &PDFCreateLineTypeTool::onStyleChanged);

    updateActions();
}

void PDFCreateLineTypeTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);
    m_isAngleLocked = false;
    m_lengthEntry.clear();

    if (active)
    {
        Q_EMIT messageDisplayRequest(getHelpText(), 25000);
        m_styleManager->showStyleWindow(getProxy()->getWidget());
    }
    else
    {
        m_styleManager->closeStyleWindow();
    }
}

QString PDFCreateLineTypeTool::getHelpText() const
{
    switch (m_type)
    {
        case Type::Line:
            return tr("Click the start and the end of the line, or drag it. After the start a length can be typed (Tab for an angle, Enter places the end). Shift keeps the angle at steps of 45 degrees, F8 draws straight, Esc stops.");

        case Type::Arrow:
            return tr("Click the start of the arrow, then the point it shows to, or drag it. After the start a length can be typed (Tab for an angle). Shift keeps the angle at steps of 45 degrees, F8 draws straight, Esc stops.");

        case Type::PolyLine:
            return tr("Click the points of the line, double click or press Enter to finish. A length can be typed for the next point (Tab for an angle, Enter places it). Shift locks the angle, F8 draws straight, Backspace removes a point, Esc drops the line.");

        case Type::Polygon:
        case Type::CloudPolygon:
            return tr("Click the corners, double click or press Enter to finish. A length can be typed for the next corner (Tab for an angle, Enter places it). Shift locks the angle, F8 draws straight, Backspace removes a corner, Esc drops the shape.");

        case Type::Rectangle:
        case Type::CloudRectangle:
            return tr("Drag a rectangle, or click two opposite corners. Shift draws a square, Esc stops the tool.");
    }

    return QString();
}

void PDFCreateLineTypeTool::onStyleChanged(const PDFAnnotationStyle& style)
{
    Q_UNUSED(style);
    Q_EMIT getProxy()->repaintNeeded();
}

bool PDFCreateLineTypeTool::isMultiPointType() const
{
    return m_type == Type::PolyLine || m_type == Type::Polygon || m_type == Type::CloudPolygon;
}

bool PDFCreateLineTypeTool::isRectangleType() const
{
    return m_type == Type::Rectangle || m_type == Type::CloudRectangle;
}

bool PDFCreateLineTypeTool::isSamePlace(const QPointF& point1, const QPointF& point2) const
{
    return PDFCreateShapeToolHelper::isSamePlace(getProxy(), m_pickTool->getPageIndex(), point1, point2);
}

std::vector<QPointF> PDFCreateLineTypeTool::getShapePoints() const
{
    std::vector<QPointF> points = m_pickTool->getPickedPoints();

    // A point clicked twice is dropped, when it is picked. Here only identical points are dropped:
    // the shape can be finished in a view zoomed out, where its small corners are at one pixel.
    points.erase(std::unique(points.begin(), points.end(), &PDFCreateShapeToolHelper::isSamePagePoint), points.end());

    const bool isPolygon = m_type == Type::Polygon || m_type == Type::CloudPolygon;
    if (isPolygon && points.size() > 1 && isSamePlace(points.front(), points.back()) && QLineF(points.front(), points.back()).length() < 2.0)
    {
        // The shape closed by a click on its first corner
        points.pop_back();
    }

    return points;
}

QPointF PDFCreateLineTypeTool::getConstrainedPoint(const QPointF& referencePoint, const QPointF& point, bool isAngleLocked) const
{
    if (isRectangleType())
    {
        if (!isAngleLocked)
        {
            return point;
        }

        return PDFCreateShapeToolHelper::getSquareCorner(referencePoint, point);
    }

    if (!m_lengthEntry.isEmpty())
    {
        // A typed length gives the distance, a typed angle the direction
        return m_lengthEntry.getNextPoint(m_pickTool->getPageIndex(), referencePoint, point, getScreenRotation(), isAngleLocked);
    }

    if (isAngleLocked)
    {
        return PDFLengthEntry::lockAngle(referencePoint, point, getScreenRotation());
    }

    return point;
}

PageRotation PDFCreateLineTypeTool::getScreenRotation() const
{
    PageRotation rotation = getProxy()->getPageRotation();
    const PDFDocument* document = getDocument();
    const PDFInteger pageIndex = m_pickTool->getPageIndex();
    if (document && pageIndex >= 0 && pageIndex < PDFInteger(document->getCatalog()->getPageCount()))
    {
        rotation = getPageRotationCombined(document->getCatalog()->getPage(pageIndex)->getPageRotation(), rotation);
    }

    return rotation;
}

void PDFCreateLineTypeTool::setLengthScaleProvider(PDFLengthEntry::ScaleProvider scaleProvider)
{
    m_lengthEntry.setScaleProvider(std::move(scaleProvider));
}

const std::vector<QPointF>& PDFCreateLineTypeTool::getPickedPoints() const
{
    return m_pickTool->getPickedPoints();
}

bool PDFCreateLineTypeTool::isLengthEntryType() const
{
    return !isRectangleType();
}

bool PDFCreateLineTypeTool::isLengthEntryKey(const QKeyEvent* event) const
{
    // A length can be typed only after the first point is picked
    return isLengthEntryType() && !m_pickTool->getPickedPoints().empty() && m_lengthEntry.isKeyUsed(event);
}

bool PDFCreateLineTypeTool::getCursorPoint(QPointF& point) const
{
    const std::vector<QPointF>& points = m_pickTool->getPickedPoints();
    const PDFInteger pageIndex = m_pickTool->getPageIndex();
    if (points.empty() || pageIndex < 0)
    {
        return false;
    }

    QPointF cursorPagePoint;
    if (!m_pickTool->getCursorPagePoint(pageIndex, cursorPagePoint))
    {
        return false;
    }

    point = getConstrainedPoint(points.back(), cursorPagePoint, m_isAngleLocked);
    return true;
}

bool PDFCreateLineTypeTool::placeTypedPoint()
{
    const std::vector<QPointF>& points = m_pickTool->getPickedPoints();
    const PDFInteger pageIndex = m_pickTool->getPageIndex();
    if (points.empty() || pageIndex < 0)
    {
        return false;
    }

    const QPointF previousPoint = points.back();
    if (!m_lengthEntry.isValid(pageIndex, previousPoint))
    {
        Q_EMIT messageDisplayRequest(tr("'%1' is not a length.").arg(m_lengthEntry.getLengthText()), 4000);
        return false;
    }

    // Without a typed angle, the point lies in the direction of the cursor
    QPointF point = previousPoint + QPointF(1.0, 0.0);
    if (!getCursorPoint(point))
    {
        point = m_lengthEntry.getNextPoint(pageIndex, previousPoint, point, getScreenRotation(), m_isAngleLocked);
    }

    // The point is placed as it is, a Shift of the last click does not turn it
    m_lengthEntry.clear();
    m_isTypedPointPlaced = true;
    m_pickTool->pickPoint(pageIndex, point);
    m_isTypedPointPlaced = false;
    Q_EMIT getProxy()->repaintNeeded();
    return true;
}

QString PDFCreateLineTypeTool::getCursorText() const
{
    if (!isLengthEntryType())
    {
        return QString();
    }

    const std::vector<QPointF>& points = m_pickTool->getPickedPoints();
    const PDFInteger pageIndex = m_pickTool->getPageIndex();
    QPointF cursorPoint;
    if (!getCursorPoint(cursorPoint))
    {
        return QString();
    }

    QStringList lines;

    // Length and angle of the segment to the cursor, as they are seen on the screen
    const QPointF pageVector = cursorPoint - points.back();
    const QPointF screenVector = PDFLengthEntry::mapPageToScreen(pageVector, getScreenRotation());
    const PDFReal pageLength = std::hypot(pageVector.x(), pageVector.y());
    if (pageLength > 0.0)
    {
        PDFReal degrees = qRadiansToDegrees(std::atan2(-screenVector.y(), screenVector.x()));
        if (degrees < -0.05)
        {
            degrees += 360.0;
        }
        degrees = qAbs(degrees);

        const PDFLengthEntry::Scale scale = m_lengthEntry.getScale(pageIndex, points.back());
        const QLocale locale;
        if (scale.isValid())
        {
            lines << tr("%1 %2  <  %3°").arg(locale.toString(pageLength * scale.unitsPerPagePoint, 'f', 2), scale.unit, locale.toString(degrees, 'f', 1));
        }
        else
        {
            lines << tr("<  %1°").arg(locale.toString(degrees, 'f', 1));
        }
    }

    if (!m_lengthEntry.isEmpty())
    {
        QString text = m_lengthEntry.getText();
        if (!m_lengthEntry.isValid(pageIndex, points.back()))
        {
            text += tr("  (not a length)");
        }
        lines << text;
    }

    return lines.join(QChar('\n'));
}

void PDFCreateLineTypeTool::updateAngleLock(Qt::KeyboardModifiers modifiers)
{
    const bool isAngleLocked = modifiers.testFlag(Qt::ShiftModifier);

    if (m_isAngleLocked != isAngleLocked)
    {
        m_isAngleLocked = isAngleLocked;
        Q_EMIT getProxy()->repaintNeeded();
    }
}

void PDFCreateLineTypeTool::onPointPicked(PDFInteger pageIndex, QPointF pagePoint)
{
    Q_UNUSED(pagePoint);

    const bool isAngleLocked = m_pickTool->getLastPickModifiers().testFlag(Qt::ShiftModifier);
    const size_t count = m_pickTool->getPickedPoints().size();

    if (count >= 2 && m_isTypedPointPlaced)
    {
        // The point placed by a typed length is final (also a length, which is short on the screen)
        if (PDFCreateShapeToolHelper::isSamePagePoint(m_pickTool->getPickedPoints()[count - 2], m_pickTool->getPickedPoints().back()))
        {
            m_pickTool->removeLastPickedPoint();
            return;
        }
    }
    else if (count >= 2)
    {
        // The picked point is moved the same way as its preview was (a click
        // with a typed length places the point at the length in its direction)
        const QPointF referencePoint = m_pickTool->getPickedPoints()[count - 2];
        const bool isLengthTyped = isLengthEntryType() && !m_lengthEntry.isEmpty();
        if (isLengthTyped && !m_lengthEntry.isValid(pageIndex, referencePoint))
        {
            // The typed text stays, so it can be corrected
            Q_EMIT messageDisplayRequest(tr("'%1' is not a length.").arg(m_lengthEntry.getLengthText()), 4000);
            m_pickTool->removeLastPickedPoint();
            return;
        }

        const QPointF point = getConstrainedPoint(referencePoint, m_pickTool->getPickedPoints().back(), isAngleLocked);
        m_lengthEntry.clear();
        if (point != m_pickTool->getPickedPoints().back())
        {
            m_pickTool->replaceLastPickedPoint(point);
        }

        if (isLengthTyped ? PDFCreateShapeToolHelper::isSamePagePoint(referencePoint, point) : isSamePlace(referencePoint, point))
        {
            // The same place clicked twice is no line and no rectangle, the click is forgotten
            m_pickTool->removeLastPickedPoint();
            return;
        }
    }
    else
    {
        // Nothing typed for the last shape (also the angle field chosen by Tab) belongs to this one
        m_lengthEntry.clear();
    }

    if ((m_type == Type::Line || m_type == Type::Arrow) && m_pickTool->getPickedPoints().size() == 2)
    {
        finishDefinition();
    }
}

void PDFCreateLineTypeTool::onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle)
{
    m_rectPageIndex = pageIndex;
    m_rectOnPage = pageRectangle;

    finishDefinition();
}

bool PDFCreateLineTypeTool::finishMultiPointShape()
{
    if (!isMultiPointType())
    {
        return false;
    }

    const size_t minimalCount = (m_type == Type::PolyLine) ? 2 : 3;
    if (getShapePoints().size() < minimalCount)
    {
        if (m_type == Type::PolyLine)
        {
            Q_EMIT messageDisplayRequest(tr("The line needs two points at least. Click the next point, Esc drops the line."), 8000);
        }
        else
        {
            Q_EMIT messageDisplayRequest(tr("The shape needs three corners at least. Click the next corner, Esc drops the shape."), 8000);
        }
        return false;
    }

    finishDefinition();
    return true;
}

void PDFCreateLineTypeTool::finishModification(PDFDocumentModifier& modifier, PDFObjectReference annotation)
{
    modifier.markAnnotationsChanged();

    // The points of the finished shape are not drawn any more
    m_pickTool->resetTool();

    if (modifier.finalize())
    {
        Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    }

    finishMarkup(this, getProxy(), annotation);
}

void PDFCreateLineTypeTool::finishDefinition()
{
    const PDFDocument* document = getDocument();
    const PDFInteger pageIndex = isRectangleType() ? m_rectPageIndex : m_pickTool->getPageIndex();
    if (!document || pageIndex < 0 || pageIndex >= PDFInteger(document->getCatalog()->getPageCount()))
    {
        return;
    }

    const std::vector<QPointF> points = getShapePoints();

    const PDFAnnotationStyle& style = m_styleManager->getStyle();
    const PDFReal penWidth = style.penWidth;
    const QColor strokeColor = style.strokeColor;
    const QColor fillColor = getAnnotationFillColor(style);

    const QString author = PDFAuthorSettings::getAuthorName();
    const PDFObjectReference page = document->getCatalog()->getPage(pageIndex)->getPageReference();

    switch (m_type)
    {
        case Type::Line:
        case Type::Arrow:
        {
            if (points.size() >= 2)
            {
                PDFDocumentModifier modifier(document);

                // Arrow head is filled by the stroke color
                const AnnotationLineEnding endLineEnding = (m_type == Type::Arrow) ? AnnotationLineEnding::ClosedArrow : AnnotationLineEnding::None;
                const QColor lineFillColor = (m_type == Type::Arrow) ? strokeColor : fillColor;

                const PDFObjectReference annotation = modifier.getBuilder()->createAnnotationLine(page, QRectF(), points.front(), points.back(), penWidth, lineFillColor, strokeColor, author, QString(), QString(), AnnotationLineEnding::None, endLineEnding);
                finishModification(modifier, annotation);
            }
            break;
        }

        case Type::PolyLine:
        {
            if (points.size() >= 2)
            {
                PDFDocumentModifier modifier(document);

                QPolygonF polygon;
                for (const QPointF& point : points)
                {
                    polygon << point;
                }

                const PDFObjectReference annotation = modifier.getBuilder()->createAnnotationPolyline(page, polygon, penWidth, fillColor, strokeColor, author, QString(), QString(), AnnotationLineEnding::None, AnnotationLineEnding::None);
                finishModification(modifier, annotation);
            }
            break;
        }

        case Type::Polygon:
        case Type::CloudPolygon:
        {
            if (points.size() >= 3)
            {
                QPolygonF polygon;
                for (const QPointF& point : points)
                {
                    polygon << point;
                }

                createPolygonAnnotation(polygon, pageIndex, penWidth, strokeColor, fillColor);
            }
            break;
        }

        case Type::Rectangle:
        case Type::CloudRectangle:
        {
            const QRectF rectangle = m_rectOnPage.normalized();
            if (rectangle.isEmpty() || isSamePlace(rectangle.topLeft(), rectangle.bottomRight()))
            {
                // Two clicks at one place are no rectangle
                break;
            }

            if (m_type == Type::Rectangle)
            {
                // A plain rectangle is stored as a square annotation, which is the way,
                // how other PDF editors store rectangles (they are listed as rectangles).
                PDFDocumentModifier modifier(document);

                const PDFObjectReference annotation = modifier.getBuilder()->createAnnotationSquare(page, rectangle, penWidth, fillColor, strokeColor, author, QString(), QString());
                if (fillColor.isValid())
                {
                    modifier.getBuilder()->setAnnotationFillOpacity(annotation, fillColor.alphaF());
                }
                modifier.getBuilder()->updateAnnotationAppearanceStreams(annotation);
                finishModification(modifier, annotation);
            }
            else
            {
                QPolygonF polygon;
                polygon << rectangle.topLeft();
                polygon << rectangle.topRight();
                polygon << rectangle.bottomRight();
                polygon << rectangle.bottomLeft();

                createPolygonAnnotation(polygon, pageIndex, penWidth, strokeColor, fillColor);
            }
            break;
        }

        default:
            Q_ASSERT(false);
            break;
    }
}

void PDFCreateLineTypeTool::createPolygonAnnotation(QPolygonF polygon, PDFInteger pageIndex, PDFReal penWidth, QColor strokeColor, QColor fillColor)
{
    if (!polygon.isClosed())
    {
        polygon << polygon.front();
    }

    PDFDocumentModifier modifier(getDocument());

    QString author = PDFAuthorSettings::getAuthorName();
    PDFObjectReference page = getDocument()->getCatalog()->getPage(pageIndex)->getPageReference();
    PDFObjectReference annotation = modifier.getBuilder()->createAnnotationPolygon(page, polygon, penWidth, fillColor, strokeColor, author, QString(), QString());
    if (fillColor.isValid())
    {
        modifier.getBuilder()->setAnnotationFillOpacity(annotation, fillColor.alphaF());
    }
    if (isCloudType())
    {
        // Revision cloud is a polygon annotation with the cloudy border effect and the intent
        // PolygonCloud, which is the way, how other PDF editors store revision clouds.
        modifier.getBuilder()->setAnnotationCloudyBorder(annotation, CLOUD_INTENSITY);
    }
    modifier.getBuilder()->updateAnnotationAppearanceStreams(annotation);
    finishModification(modifier, annotation);
}

PDFAnnotationStyle PDFCreateLineTypeTool::getDefaultStyle(Type type)
{
    switch (type)
    {
        case Type::CloudRectangle:
        case Type::CloudPolygon:
        case Type::Arrow:
        {
            PDFAnnotationStyle style;
            style.strokeColor = Qt::red;
            style.fillColor = QColor();
            style.penWidth = 1.5;
            return style;
        }

        default:
            return getDefaultShapeStyle();
    }
}

bool PDFCreateLineTypeTool::isCloudType() const
{
    return m_type == Type::CloudRectangle || m_type == Type::CloudPolygon;
}

QColor PDFCreateLineTypeTool::getFillColor() const
{
    return m_styleManager->getStyle().fillColor;
}

void PDFCreateLineTypeTool::setFillColor(const QColor& fillColor)
{
    PDFAnnotationStyle style = m_styleManager->getStyle();
    style.fillColor = fillColor;
    m_styleManager->setStyle(style);
}

QColor PDFCreateLineTypeTool::getStrokeColor() const
{
    return m_styleManager->getStyle().strokeColor;
}

void PDFCreateLineTypeTool::setStrokeColor(const QColor& strokeColor)
{
    PDFAnnotationStyle style = m_styleManager->getStyle();
    style.strokeColor = strokeColor;
    m_styleManager->setStyle(style);
}

PDFReal PDFCreateLineTypeTool::getPenWidth() const
{
    return m_styleManager->getStyle().penWidth;
}

void PDFCreateLineTypeTool::setPenWidth(PDFReal penWidth)
{
    PDFAnnotationStyle style = m_styleManager->getStyle();
    style.penWidth = penWidth;
    m_styleManager->setStyle(style);
}

void PDFCreateLineTypeTool::shortcutOverrideEvent(QWidget* widget, QKeyEvent* event)
{
    // Keys of the typed length must not trigger the shortcuts
    if (isLengthEntryKey(event))
    {
        event->accept();
        return;
    }

    BaseClass::shortcutOverrideEvent(widget, event);
}

void PDFCreateLineTypeTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    if (event->key() == Qt::Key_Shift)
    {
        updateAngleLock(event->modifiers() | Qt::ShiftModifier);
    }

    // Typed length and angle of the next point (Enter places the point,
    // Esc clears the typed text, Backspace removes the last character)
    if (isLengthEntryKey(event))
    {
        if (m_lengthEntry.keyPressEvent(event) == PDFLengthEntry::KeyResult::Commit)
        {
            placeTypedPoint();
        }

        event->accept();
        Q_EMIT getProxy()->repaintNeeded();
        return;
    }

    event->ignore();

    switch (event->key())
    {
        case Qt::Key_Enter:
        case Qt::Key_Return:
        {
            if (isMultiPointType())
            {
                // With too few points the reason is shown and the drawing goes on
                finishMultiPointShape();
                event->accept();
            }
            break;
        }

        case Qt::Key_Backspace:
        {
            if (!m_pickTool->getPickedPoints().empty())
            {
                m_pickTool->removeLastPickedPoint();
                event->accept();
            }
            break;
        }

        default:
            break;
    }

    if (!event->isAccepted())
    {
        BaseClass::keyPressEvent(widget, event);
    }
}

void PDFCreateLineTypeTool::keyReleaseEvent(QWidget* widget, QKeyEvent* event)
{
    if (event->key() == Qt::Key_Shift)
    {
        updateAngleLock(event->modifiers() & ~Qt::ShiftModifier);
    }

    event->ignore();

    const bool isEnter = event->key() == Qt::Key_Enter || event->key() == Qt::Key_Return;
    if ((isEnter && isMultiPointType()) || event->key() == Qt::Key_Backspace)
    {
        event->accept();
    }

    if (!event->isAccepted())
    {
        BaseClass::keyReleaseEvent(widget, event);
    }
}

void PDFCreateLineTypeTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    updateAngleLock(event->modifiers());

    if (event->button() == Qt::RightButton)
    {
        // The right button ends the picking, the typed length too
        m_lengthEntry.clear();
    }

    if (event->button() == Qt::RightButton && isMultiPointType() && getShapePoints().size() >= ((m_type == Type::PolyLine) ? 2u : 3u))
    {
        // The right button finishes the shape, so the clicked points are not lost
        // (the shape is dropped by it only, when it has too few points)
        finishMultiPointShape();
        event->accept();
        return;
    }

    BaseClass::mousePressEvent(widget, event);
}

void PDFCreateLineTypeTool::mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event)
{
    // The first click of the double click has already picked the last point
    if (event->button() == Qt::LeftButton && isMultiPointType() && !m_pickTool->getPickedPoints().empty())
    {
        finishMultiPointShape();
        event->accept();
        return;
    }

    // The second press of two quick clicks is a click like any other one
    // (it must not open the comment of the markup below the cursor)
    mousePressEvent(widget, event);
}

void PDFCreateLineTypeTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    updateAngleLock(event->modifiers());
    BaseClass::mouseMoveEvent(widget, event);
}

bool PDFCreateLineTypeTool::cancelPendingInput()
{
    if (m_pickTool->getPickedPoints().empty())
    {
        return false;
    }

    if (!m_lengthEntry.isEmpty())
    {
        // Escape drops the typed length first, the picked points stay
        m_lengthEntry.clear();
        Q_EMIT getProxy()->repaintNeeded();
        return true;
    }

    // Escape drops the shape being drawn, the tool stays
    m_pickTool->resetTool();
    Q_EMIT getProxy()->repaintNeeded();
    return true;
}

void PDFCreateLineTypeTool::drawPostRendering(QPainter* painter, QRect rect) const
{
    BaseClass::drawPostRendering(painter, rect);

    // Length and angle of the segment being drawn, and the typed length
    PDFCreateShapeToolHelper::drawCursorText(painter, rect, getProxy()->getWidget(), m_pickTool->getSnappedPoint().toPoint(), getCursorText());
}

void PDFCreateLineTypeTool::drawPage(QPainter* painter,
                                     PDFInteger pageIndex,
                                     const PDFPrecompiledPage* compiledPage,
                                     PDFTextLayoutGetter& layoutGetter,
                                     const QTransform& pagePointToDevicePointMatrix,
                                     const PDFColorConvertor& convertor,
                                     QList<PDFRenderError>& errors) const
{
    Q_UNUSED(pageIndex);
    Q_UNUSED(compiledPage);
    Q_UNUSED(layoutGetter);
    Q_UNUSED(errors);

    BaseClass::drawPage(painter, pageIndex, compiledPage, layoutGetter, pagePointToDevicePointMatrix, convertor, errors);

    if (pageIndex != m_pickTool->getPageIndex())
    {
        return;
    }

    const std::vector<QPointF>& points = m_pickTool->getPickedPoints();
    if (points.empty())
    {
        return;
    }

    // The point under the cursor, moved as the picked point will be moved
    const QPointF snappedPoint = m_pickTool->getSnappedPoint();
    const QPointF mousePoint = getConstrainedPoint(points.back(), pagePointToDevicePointMatrix.inverted().map(snappedPoint), m_isAngleLocked);

    painter->setWorldTransform(QTransform(pagePointToDevicePointMatrix), true);

    // Jakub Melka: the preview must be color adjusted exactly the same way as the created
    // annotation will be, otherwise it would change its color right after it is created
    PDFColorConvertor annotationConvertor = convertor;
    PDFRenderer::applyFeaturesToAnnotationColorConvertor(getProxy()->getFeatures(), annotationConvertor);

    const PDFAnnotationStyle& style = m_styleManager->getStyle();
    QPen pen = annotationConvertor.convert(QPen(style.strokeColor), false, false);
    QBrush brush = annotationConvertor.convert(getAnnotationFillBrush(style), false, false);
    pen.setWidthF(style.penWidth);
    const QColor penColor = pen.color();
    painter->setPen(qMove(pen));
    painter->setBrush(qMove(brush));
    painter->setRenderHint(QPainter::Antialiasing);

    switch (m_type)
    {
        case Type::Line:
        case Type::PolyLine:
        {
            for (size_t i = 1; i < points.size(); ++i)
            {
                painter->drawLine(points[i - 1], points[i]);
            }
            painter->drawLine(points.back(), mousePoint);
            break;
        }

        case Type::Arrow:
        {
            // The arrow with its head, as PDFAnnotation::drawLine draws it
            const QLineF line(points.front(), mousePoint);
            const PDFReal length = line.length();
            if (length > 0.0)
            {
                const PDFReal headHalfSize = qMin(style.penWidth * 5.0, length * 0.5) * 0.5;
                const PDFReal headLength = headHalfSize / qTan(qDegreesToRadians(30.0));
                const QPointF direction = (line.p2() - line.p1()) / length;
                const QPointF normal(-direction.y(), direction.x());
                const QPointF headBase = line.p2() - direction * headLength;

                painter->drawLine(line.p1(), headBase);

                QPolygonF head;
                head << line.p2() << headBase + normal * headHalfSize << headBase - normal * headHalfSize;
                painter->setBrush(QBrush(penColor));
                painter->drawPolygon(head);
            }
            break;
        }

        case Type::Polygon:
        {
            QPainterPath path;
            path.moveTo(points.front());
            for (size_t i = 1; i < points.size(); ++i)
            {
                path.lineTo(points[i]);
            }
            path.lineTo(mousePoint);
            path.closeSubpath();

            painter->drawPath(path);
            break;
        }

        case Type::CloudPolygon:
        {
            QPolygonF polygon;
            for (const QPointF& point : points)
            {
                polygon << point;
            }
            polygon << mousePoint;

            painter->drawPath(PDFAnnotationBorderEffect::createCloudyPath(polygon, CLOUD_INTENSITY));
            break;
        }

        case Type::CloudRectangle:
        {
            const QRectF rect = QRectF(points.front(), mousePoint).normalized();
            painter->drawPath(PDFAnnotationBorderEffect::createCloudyPath(QPolygonF(rect), CLOUD_INTENSITY));
            break;
        }

        case Type::Rectangle:
        {
            painter->drawRect(QRectF(points.front(), mousePoint).normalized());
            break;
        }

        default:
            Q_ASSERT(false);
            break;
    }
}

PDFCreateEllipseTool::PDFCreateEllipseTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_toolManager(toolManager),
    m_pickTool(nullptr),
    m_styleManager(nullptr)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Rectangles, this);
    m_pickTool->setSnapToAnnotations(true);
    m_pickTool->setDrawSelectionRectangle(false);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::pointPicked, this, &PDFCreateEllipseTool::onPointPicked);
    connect(m_pickTool, &PDFPickTool::rectanglePicked, this, &PDFCreateEllipseTool::onRectanglePicked);

    m_styleManager = new PDFAnnotationStyleManager(this,
                                                   PDFAnnotationStyleWidget::StrokeColor | PDFAnnotationStyleWidget::FillColor | PDFAnnotationStyleWidget::PenWidth | PDFAnnotationStyleWidget::KeepTool,
                                                   getDefaultShapeStyle(),
                                                   PDFAnnotationStyleSettings::STYLE_SHAPE);
    connect(m_styleManager, &PDFAnnotationStyleManager::styleChanged, this, &PDFCreateEllipseTool::onStyleChanged);

    updateActions();
}

void PDFCreateEllipseTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);
    m_isCircleLocked = false;

    if (active)
    {
        Q_EMIT messageDisplayRequest(tr("Drag an ellipse, or click two opposite corners of its box. Shift draws a circle, Esc stops the tool."), 25000);
        m_styleManager->showStyleWindow(getProxy()->getWidget());
    }
    else
    {
        m_styleManager->closeStyleWindow();
    }
}

void PDFCreateEllipseTool::updateCircleLock(Qt::KeyboardModifiers modifiers)
{
    const bool isCircleLocked = modifiers.testFlag(Qt::ShiftModifier);

    if (m_isCircleLocked != isCircleLocked)
    {
        m_isCircleLocked = isCircleLocked;
        Q_EMIT getProxy()->repaintNeeded();
    }
}

void PDFCreateEllipseTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    if (event->key() == Qt::Key_Shift)
    {
        updateCircleLock(event->modifiers() | Qt::ShiftModifier);
    }

    if (event->key() == Qt::Key_Backspace && !m_pickTool->getPickedPoints().empty())
    {
        // The picked corner is forgotten
        m_pickTool->removeLastPickedPoint();
        event->accept();
        return;
    }

    BaseClass::keyPressEvent(widget, event);
}

void PDFCreateEllipseTool::keyReleaseEvent(QWidget* widget, QKeyEvent* event)
{
    if (event->key() == Qt::Key_Shift)
    {
        updateCircleLock(event->modifiers() & ~Qt::ShiftModifier);
    }

    BaseClass::keyReleaseEvent(widget, event);
}

void PDFCreateEllipseTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    updateCircleLock(event->modifiers());
    BaseClass::mousePressEvent(widget, event);
}

void PDFCreateEllipseTool::mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event)
{
    // The second press of two quick clicks is a click like any other one
    mousePressEvent(widget, event);
}

void PDFCreateEllipseTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    updateCircleLock(event->modifiers());
    BaseClass::mouseMoveEvent(widget, event);
}

bool PDFCreateEllipseTool::cancelPendingInput()
{
    if (m_pickTool->getPickedPoints().empty())
    {
        return false;
    }

    // Escape drops the ellipse being drawn, the tool stays
    m_pickTool->resetTool();
    Q_EMIT getProxy()->repaintNeeded();
    return true;
}

void PDFCreateEllipseTool::onPointPicked(PDFInteger pageIndex, QPointF pagePoint)
{
    Q_UNUSED(pageIndex);

    // Shift - the second corner is moved, so the box is a square (the ellipse is a circle)
    const std::vector<QPointF>& points = m_pickTool->getPickedPoints();
    if (points.size() != 2)
    {
        return;
    }

    if (PDFCreateShapeToolHelper::isSamePlace(getProxy(), m_pickTool->getPageIndex(), points.front(), pagePoint))
    {
        // The same place clicked twice is no ellipse, the click is forgotten
        m_pickTool->removeLastPickedPoint();
        return;
    }

    if (m_pickTool->getLastPickModifiers().testFlag(Qt::ShiftModifier))
    {
        m_pickTool->replaceLastPickedPoint(PDFCreateShapeToolHelper::getSquareCorner(points.front(), pagePoint));
    }
}

void PDFCreateEllipseTool::onStyleChanged(const PDFAnnotationStyle& style)
{
    Q_UNUSED(style);
    Q_EMIT getProxy()->repaintNeeded();
}

PDFReal PDFCreateEllipseTool::getPenWidth() const
{
    return m_styleManager->getStyle().penWidth;
}

void PDFCreateEllipseTool::setPenWidth(PDFReal penWidth)
{
    PDFAnnotationStyle style = m_styleManager->getStyle();
    style.penWidth = penWidth;
    m_styleManager->setStyle(style);
}

QColor PDFCreateEllipseTool::getStrokeColor() const
{
    return m_styleManager->getStyle().strokeColor;
}

void PDFCreateEllipseTool::setStrokeColor(const QColor& strokeColor)
{
    PDFAnnotationStyle style = m_styleManager->getStyle();
    style.strokeColor = strokeColor;
    m_styleManager->setStyle(style);
}

QColor PDFCreateEllipseTool::getFillColor() const
{
    return m_styleManager->getStyle().fillColor;
}

void PDFCreateEllipseTool::setFillColor(const QColor& fillColor)
{
    PDFAnnotationStyle style = m_styleManager->getStyle();
    style.fillColor = fillColor;
    m_styleManager->setStyle(style);
}

void PDFCreateEllipseTool::drawPage(QPainter* painter,
                                    PDFInteger pageIndex,
                                    const PDFPrecompiledPage* compiledPage,
                                    PDFTextLayoutGetter& layoutGetter,
                                    const QTransform& pagePointToDevicePointMatrix,
                                    const PDFColorConvertor& convertor,
                                    QList<PDFRenderError>& errors) const
{
    BaseClass::drawPage(painter, pageIndex, compiledPage, layoutGetter, pagePointToDevicePointMatrix, convertor, errors);

    if (pageIndex != m_pickTool->getPageIndex())
    {
        return;
    }

    const std::vector<QPointF>& points = m_pickTool->getPickedPoints();
    if (points.empty())
    {
        return;
    }

    QPointF mousePoint = pagePointToDevicePointMatrix.inverted().map(m_pickTool->getSnappedPoint());
    if (m_isCircleLocked)
    {
        mousePoint = PDFCreateShapeToolHelper::getSquareCorner(points.front(), mousePoint);
    }

    painter->setWorldTransform(QTransform(pagePointToDevicePointMatrix), true);

    // Jakub Melka: see the comment in PDFCreateLineTypeTool::drawPage
    PDFColorConvertor annotationConvertor = convertor;
    PDFRenderer::applyFeaturesToAnnotationColorConvertor(getProxy()->getFeatures(), annotationConvertor);

    const PDFAnnotationStyle& style = m_styleManager->getStyle();
    QPen pen = annotationConvertor.convert(QPen(style.strokeColor), false, false);
    QBrush brush = annotationConvertor.convert(getAnnotationFillBrush(style), false, false);
    pen.setWidthF(style.penWidth);
    painter->setPen(qMove(pen));
    painter->setBrush(qMove(brush));
    painter->setRenderHint(QPainter::Antialiasing);

    QPointF point = points.front();
    qreal xMin = qMin(point.x(), mousePoint.x());
    qreal xMax = qMax(point.x(), mousePoint.x());
    qreal yMin = qMin(point.y(), mousePoint.y());
    qreal yMax = qMax(point.y(), mousePoint.y());
    qreal width = xMax - xMin;
    qreal height = yMax - yMin;

    if (!qFuzzyIsNull(width) && !qFuzzyIsNull(height))
    {
        QRectF rect(xMin, yMin, width, height);
        painter->drawEllipse(rect);
    }
}

void PDFCreateEllipseTool::onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle)
{
    // Two clicks at one place are no ellipse
    if (pageRectangle.isEmpty() || qMax(pageRectangle.width(), pageRectangle.height()) < 0.5)
    {
        return;
    }

    PDFDocumentModifier modifier(getDocument());

    QString author = PDFAuthorSettings::getAuthorName();
    PDFObjectReference page = getDocument()->getCatalog()->getPage(pageIndex)->getPageReference();
    const PDFAnnotationStyle& style = m_styleManager->getStyle();
    const QColor fillColor = getAnnotationFillColor(style);
    PDFObjectReference annotation = modifier.getBuilder()->createAnnotationCircle(page, pageRectangle, style.penWidth, fillColor, style.strokeColor, author, QString(), QString());
    if (fillColor.isValid())
    {
        modifier.getBuilder()->setAnnotationFillOpacity(annotation, fillColor.alphaF());
    }
    modifier.getBuilder()->updateAnnotationAppearanceStreams(annotation);
    modifier.markAnnotationsChanged();

    if (modifier.finalize())
    {
        Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    }

    finishMarkup(this, getProxy(), annotation);
}

PDFCreateCircleTool::PDFCreateCircleTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_toolManager(toolManager),
    m_pickTool(nullptr),
    m_styleManager(nullptr)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Points, this);
    m_pickTool->setSnapToAnnotations(true);
    m_pickTool->setSnapToPageGeometry(true);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::pointPicked, this, &PDFCreateCircleTool::onPointPicked);

    // The radius has no direction; without a scale of the sheet it is a length on the paper
    m_lengthEntry.setAngleEnabled(false);
    m_lengthEntry.setScaleProvider([](PDFInteger, const QPointF&)
    {
        PDFLengthEntry::Scale scale;
        scale.unitsPerPagePoint = 1.0 / 72.0;
        scale.unit = QStringLiteral("in");
        return scale;
    });

    m_styleManager = new PDFAnnotationStyleManager(this,
                                                   PDFAnnotationStyleWidget::StrokeColor | PDFAnnotationStyleWidget::FillColor | PDFAnnotationStyleWidget::PenWidth | PDFAnnotationStyleWidget::KeepTool,
                                                   getDefaultShapeStyle(),
                                                   PDFAnnotationStyleSettings::STYLE_SHAPE);
    connect(m_styleManager, &PDFAnnotationStyleManager::styleChanged, this, &PDFCreateCircleTool::onStyleChanged);

    updateActions();
}

void PDFCreateCircleTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);
    m_lengthEntry.clear();

    if (active)
    {
        Q_EMIT messageDisplayRequest(tr("Click the center of the circle, then a point of the circle, or type the radius and press Enter. The circle can be also dragged from its center. Esc stops."), 25000);
        m_styleManager->showStyleWindow(getProxy()->getWidget());
    }
    else
    {
        m_styleManager->closeStyleWindow();
    }
}

void PDFCreateCircleTool::setLengthScaleProvider(PDFLengthEntry::ScaleProvider scaleProvider)
{
    m_lengthEntry.setScaleProvider(std::move(scaleProvider));
}

bool PDFCreateCircleTool::hasCenter() const
{
    return !m_pickTool->getPickedPoints().empty();
}

bool PDFCreateCircleTool::isLengthEntryKey(const QKeyEvent* event) const
{
    // The radius can be typed only after the center is picked
    return hasCenter() && m_lengthEntry.isKeyUsed(event);
}

bool PDFCreateCircleTool::getRadius(PDFReal& radius) const
{
    const std::vector<QPointF>& points = m_pickTool->getPickedPoints();
    const PDFInteger pageIndex = m_pickTool->getPageIndex();
    if (points.empty() || pageIndex < 0)
    {
        return false;
    }

    const QPointF center = points.front();
    if (!m_lengthEntry.isEmpty())
    {
        if (!m_lengthEntry.isValid(pageIndex, center))
        {
            return false;
        }

        // The entry gives a point at the typed distance from the center
        const QPointF point = m_lengthEntry.getNextPoint(pageIndex, center, center + QPointF(1.0, 0.0), PageRotation::None, false);
        radius = QLineF(center, point).length();
        return radius > 0.0;
    }

    QPointF cursorPagePoint;
    PDFInteger cursorPageIndex = -1;
    if (!m_pickTool->getSnappedPagePoint(cursorPageIndex, cursorPagePoint) || cursorPageIndex != pageIndex)
    {
        return false;
    }

    radius = QLineF(center, cursorPagePoint).length();
    return radius > 0.0;
}

QString PDFCreateCircleTool::getCursorText() const
{
    if (!hasCenter())
    {
        return QString();
    }

    const PDFInteger pageIndex = m_pickTool->getPageIndex();
    const QPointF center = m_pickTool->getPickedPoints().front();

    QStringList lines;

    PDFReal radius = 0.0;
    const PDFLengthEntry::Scale scale = m_lengthEntry.getScale(pageIndex, center);
    if (getRadius(radius) && scale.isValid())
    {
        lines << tr("Radius: %1 %2").arg(QLocale().toString(radius * scale.unitsPerPagePoint, 'f', 2), scale.unit);
    }

    if (!m_lengthEntry.isEmpty())
    {
        QString text = tr("Typed: %1_").arg(m_lengthEntry.getLengthText());
        if (!m_lengthEntry.isValid(pageIndex, center))
        {
            text += tr("  (not a length)");
        }
        lines << text;
    }

    return lines.join(QChar('\n'));
}

void PDFCreateCircleTool::shortcutOverrideEvent(QWidget* widget, QKeyEvent* event)
{
    // Keys of the typed radius must not trigger the shortcuts
    if (isLengthEntryKey(event))
    {
        event->accept();
        return;
    }

    BaseClass::shortcutOverrideEvent(widget, event);
}

void PDFCreateCircleTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    if (isLengthEntryKey(event))
    {
        if (m_lengthEntry.keyPressEvent(event) == PDFLengthEntry::KeyResult::Commit)
        {
            PDFReal radius = 0.0;
            if (getRadius(radius))
            {
                const PDFInteger pageIndex = m_pickTool->getPageIndex();
                const QPointF center = m_pickTool->getPickedPoints().front();
                m_lengthEntry.clear();
                createCircle(pageIndex, center, radius);
            }
            else
            {
                Q_EMIT messageDisplayRequest(tr("'%1' is not a length.").arg(m_lengthEntry.getLengthText()), 4000);
            }
        }

        event->accept();
        Q_EMIT getProxy()->repaintNeeded();
        return;
    }

    if (event->key() == Qt::Key_Backspace && hasCenter())
    {
        // The picked center is forgotten
        m_pickTool->removeLastPickedPoint();
        event->accept();
        return;
    }

    BaseClass::keyPressEvent(widget, event);
}

void PDFCreateCircleTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    if (event->button() == Qt::RightButton)
    {
        // The right button ends the picking, the typed radius too
        m_lengthEntry.clear();
    }

    BaseClass::mousePressEvent(widget, event);
}

void PDFCreateCircleTool::mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event)
{
    // The second press of two quick clicks is a click like any other one
    mousePressEvent(widget, event);
}

bool PDFCreateCircleTool::cancelPendingInput()
{
    if (!hasCenter())
    {
        return false;
    }

    if (!m_lengthEntry.isEmpty())
    {
        // Escape drops the typed radius first, the center stays
        m_lengthEntry.clear();
        Q_EMIT getProxy()->repaintNeeded();
        return true;
    }

    // Escape drops the circle being drawn, the tool stays
    m_pickTool->resetTool();
    Q_EMIT getProxy()->repaintNeeded();
    return true;
}

void PDFCreateCircleTool::onPointPicked(PDFInteger pageIndex, QPointF pagePoint)
{
    const std::vector<QPointF>& points = m_pickTool->getPickedPoints();
    if (points.size() != 2)
    {
        return;
    }

    const QPointF center = points.front();

    // A click with a typed radius draws the circle of the typed radius
    PDFReal radius = QLineF(center, pagePoint).length();
    if (!m_lengthEntry.isEmpty())
    {
        m_pickTool->removeLastPickedPoint();
        const bool hasRadius = getRadius(radius);
        m_lengthEntry.clear();
        if (!hasRadius)
        {
            return;
        }
    }
    else if (PDFCreateShapeToolHelper::isSamePlace(getProxy(), m_pickTool->getPageIndex(), center, pagePoint))
    {
        // The same place clicked twice is no circle, the click is forgotten
        m_pickTool->removeLastPickedPoint();
        return;
    }

    createCircle(pageIndex, center, radius);
}

void PDFCreateCircleTool::onStyleChanged(const PDFAnnotationStyle& style)
{
    Q_UNUSED(style);
    Q_EMIT getProxy()->repaintNeeded();
}

void PDFCreateCircleTool::createCircle(PDFInteger pageIndex, const QPointF& center, PDFReal radius)
{
    const PDFDocument* document = getDocument();
    if (!document || pageIndex < 0 || pageIndex >= PDFInteger(document->getCatalog()->getPageCount()) || radius < 0.25)
    {
        m_pickTool->resetTool();
        return;
    }

    PDFDocumentModifier modifier(document);

    const QString author = PDFAuthorSettings::getAuthorName();
    const PDFObjectReference page = document->getCatalog()->getPage(pageIndex)->getPageReference();
    const PDFAnnotationStyle& style = m_styleManager->getStyle();
    const QColor fillColor = getAnnotationFillColor(style);
    const QRectF rectangle(center.x() - radius, center.y() - radius, 2.0 * radius, 2.0 * radius);
    PDFObjectReference annotation = modifier.getBuilder()->createAnnotationCircle(page, rectangle, style.penWidth, fillColor, style.strokeColor, author, QString(), QString());
    if (fillColor.isValid())
    {
        modifier.getBuilder()->setAnnotationFillOpacity(annotation, fillColor.alphaF());
    }
    modifier.getBuilder()->updateAnnotationAppearanceStreams(annotation);
    modifier.markAnnotationsChanged();

    // The points of the finished circle are not drawn any more
    m_pickTool->resetTool();

    if (modifier.finalize())
    {
        Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    }

    finishMarkup(this, getProxy(), annotation);
}

void PDFCreateCircleTool::drawPage(QPainter* painter,
                                   PDFInteger pageIndex,
                                   const PDFPrecompiledPage* compiledPage,
                                   PDFTextLayoutGetter& layoutGetter,
                                   const QTransform& pagePointToDevicePointMatrix,
                                   const PDFColorConvertor& convertor,
                                   QList<PDFRenderError>& errors) const
{
    BaseClass::drawPage(painter, pageIndex, compiledPage, layoutGetter, pagePointToDevicePointMatrix, convertor, errors);

    if (pageIndex != m_pickTool->getPageIndex() || !hasCenter())
    {
        return;
    }

    PDFReal radius = 0.0;
    if (!getRadius(radius))
    {
        return;
    }

    const QPointF center = m_pickTool->getPickedPoints().front();

    painter->setWorldTransform(QTransform(pagePointToDevicePointMatrix), true);

    // Jakub Melka: see the comment in PDFCreateLineTypeTool::drawPage
    PDFColorConvertor annotationConvertor = convertor;
    PDFRenderer::applyFeaturesToAnnotationColorConvertor(getProxy()->getFeatures(), annotationConvertor);

    const PDFAnnotationStyle& style = m_styleManager->getStyle();
    QPen pen = annotationConvertor.convert(QPen(style.strokeColor), false, false);
    QBrush brush = annotationConvertor.convert(getAnnotationFillBrush(style), false, false);
    pen.setWidthF(style.penWidth);
    painter->setPen(pen);
    painter->setBrush(qMove(brush));
    painter->setRenderHint(QPainter::Antialiasing);
    painter->drawEllipse(center, radius, radius);

    // The radius as a thin line from the center
    QPointF cursorPagePoint;
    PDFInteger cursorPageIndex = -1;
    if (m_pickTool->getSnappedPagePoint(cursorPageIndex, cursorPagePoint) && cursorPageIndex == pageIndex)
    {
        const QLineF line(center, cursorPagePoint);
        if (line.length() > 0.0)
        {
            pen.setWidthF(0.0);
            pen.setStyle(Qt::DashLine);
            painter->setPen(pen);
            painter->drawLine(center, center + (cursorPagePoint - center) * (radius / line.length()));
        }
    }
}

void PDFCreateCircleTool::drawPostRendering(QPainter* painter, QRect rect) const
{
    BaseClass::drawPostRendering(painter, rect);
    PDFCreateShapeToolHelper::drawCursorText(painter, rect, getProxy()->getWidget(), m_pickTool->getSnappedPoint().toPoint(), getCursorText());
}

PDFCreateFreehandCurveTool::PDFCreateFreehandCurveTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_toolManager(toolManager),
    m_styleManager(nullptr),
    m_pageIndex(-1)
{
    PDFAnnotationStyle defaultStyle;
    defaultStyle.strokeColor = Qt::red;
    defaultStyle.fillColor = QColor();
    defaultStyle.penWidth = 1.0;

    m_styleManager = new PDFAnnotationStyleManager(this,
                                                   PDFAnnotationStyleWidget::StrokeColor | PDFAnnotationStyleWidget::PenWidth,
                                                   defaultStyle,
                                                   PDFAnnotationStyleSettings::STYLE_FREEHAND);
    connect(m_styleManager, &PDFAnnotationStyleManager::styleChanged, this, [this]() { Q_EMIT getProxy()->repaintNeeded(); });
}

void PDFCreateFreehandCurveTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    resetTool();
    m_lastAnnotation = PDFObjectReference();
    m_lastPageIndex = -1;
    m_lastStrokeTime = 0;

    if (active)
    {
        m_styleManager->showStyleWindow(getProxy()->getWidget());
        Q_EMIT messageDisplayRequest(tr("Hold the mouse button and draw, as many strokes as you need. Esc stops the tool."), 25000);
    }
    else
    {
        m_styleManager->closeStyleWindow();
    }
}

bool PDFCreateFreehandCurveTool::cancelPendingInput()
{
    if (m_pickedPoints.empty())
    {
        return false;
    }

    // Escape drops the stroke being drawn, the tool stays
    resetTool();
    Q_EMIT getProxy()->repaintNeeded();
    return true;
}

bool PDFCreateFreehandCurveTool::canJoinLastStroke(PDFInteger pageIndex) const
{
    const PDFDocument* document = getDocument();
    if (!document || !m_lastAnnotation.isValid() || pageIndex != m_lastPageIndex || m_lastStyle != m_styleManager->getStyle())
    {
        return false;
    }

    if (m_strokeStartTime - m_lastStrokeTime > STROKE_JOIN_TIME || m_strokeStartTime < m_lastStrokeTime)
    {
        return false;
    }

    // The ink can be removed or changed meanwhile (undo, another tool)
    const PDFObjectStorage& storage = document->getStorage();
    const PDFDictionary* dictionary = storage.getDictionaryFromObject(storage.getObject(m_lastAnnotation));
    if (!dictionary)
    {
        return false;
    }

    PDFDocumentDataLoaderDecorator loader(&storage);
    return loader.readNameFromDictionary(dictionary, "Subtype") == "Ink";
}

bool PDFCreateFreehandCurveTool::createStroke(const QPolygonF& stroke, PDFInteger pageIndex)
{
    const PDFDocument* document = getDocument();
    if (!document || stroke.size() < 2 || pageIndex < 0 || pageIndex >= PDFInteger(document->getCatalog()->getPageCount()))
    {
        return false;
    }

    PDFDocumentModifier modifier(document);
    PDFDocumentBuilder* builder = modifier.getBuilder();
    const PDFAnnotationStyle style = m_styleManager->getStyle();

    // A stroke drawn right after the previous one belongs to the same
    // drawing (a letter, a check mark), it is added to its ink annotation
    PDFObjectReference annotation;
    if (canJoinLastStroke(pageIndex) && PDFAnnotationManipulator::addPart(builder, m_lastAnnotation, stroke))
    {
        annotation = m_lastAnnotation;
    }
    else
    {
        // Freehand drawing is stored as an ink annotation, as in other PDF editors
        const PDFObjectReference page = document->getCatalog()->getPage(pageIndex)->getPageReference();
        annotation = builder->createAnnotationInk(page, stroke, style.penWidth, style.strokeColor, PDFAuthorSettings::getAuthorName(), QString(), QString());
        builder->updateAnnotationAppearanceStreams(annotation);
    }

    modifier.markAnnotationsChanged();

    if (!modifier.finalize())
    {
        return false;
    }

    m_lastAnnotation = annotation;
    m_lastPageIndex = pageIndex;
    m_lastStyle = style;

    Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));

    m_lastStrokeTime = QDateTime::currentMSecsSinceEpoch();
    return true;
}

void PDFCreateFreehandCurveTool::drawPage(QPainter* painter,
                                          PDFInteger pageIndex,
                                          const PDFPrecompiledPage* compiledPage,
                                          PDFTextLayoutGetter& layoutGetter,
                                          const QTransform& pagePointToDevicePointMatrix,
                                          const PDFColorConvertor& convertor,
                                          QList<PDFRenderError>& errors) const
{
    BaseClass::drawPage(painter, pageIndex, compiledPage, layoutGetter, pagePointToDevicePointMatrix, convertor, errors);

    if (pageIndex != m_pageIndex || m_pickedPoints.empty())
    {
        return;
    }

    painter->setWorldTransform(QTransform(pagePointToDevicePointMatrix), true);

    // Jakub Melka: see the comment in PDFCreateLineTypeTool::drawPage
    PDFColorConvertor annotationConvertor = convertor;
    PDFRenderer::applyFeaturesToAnnotationColorConvertor(getProxy()->getFeatures(), annotationConvertor);

    const PDFAnnotationStyle& style = m_styleManager->getStyle();
    QPen pen = annotationConvertor.convert(QPen(style.strokeColor), false, false);
    pen.setWidthF(style.penWidth);
    painter->setPen(qMove(pen));
    painter->setRenderHint(QPainter::Antialiasing);

    for (size_t i = 1; i < m_pickedPoints.size(); ++i)
    {
        painter->drawLine(m_pickedPoints[i - 1], m_pickedPoints[i]);
    }
}

void PDFCreateFreehandCurveTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() == Qt::MiddleButton)
    {
        // The middle button is left to the view, so the page can be dragged
        event->ignore();
        return;
    }

    event->accept();

    if (event->button() == Qt::LeftButton)
    {
        resetTool();

        // Try to perform pick point
        QPointF pagePoint;
        PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);
        if (pageIndex != -1)
        {
            m_pageIndex = pageIndex;
            m_pickedPoints.push_back(pagePoint);
            m_pressPosition = event->pos();
            m_isStrokeMoved = false;
            m_strokeStartTime = QDateTime::currentMSecsSinceEpoch();
        }
    }
    else if (event->button() == Qt::RightButton)
    {
        resetTool();
    }

    Q_EMIT getProxy()->repaintNeeded();
}

void PDFCreateFreehandCurveTool::mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event)
{
    // A stroke started right after the previous one at nearly the same
    // place (a second dot, the next line of a letter) is a stroke too
    mousePressEvent(widget, event);
}

void PDFCreateFreehandCurveTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() == Qt::MiddleButton)
    {
        event->ignore();
        return;
    }

    event->accept();

    if (event->button() == Qt::LeftButton)
    {
        // Try to perform pick point
        QPointF pagePoint;
        PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);
        if (m_pageIndex != -1 && pageIndex == m_pageIndex && m_pickedPoints.back() != pagePoint)
        {
            m_pickedPoints.push_back(pagePoint);
        }

        // A click without a move of the mouse draws nothing
        const bool isStroke = m_pageIndex != -1 && m_isStrokeMoved && m_pickedPoints.size() >= 2;
        const PDFInteger strokePageIndex = m_pageIndex;

        QPolygonF stroke;
        if (isStroke)
        {
            for (const QPointF& point : m_pickedPoints)
            {
                stroke << point;
            }
        }

        resetTool();

        if (isStroke)
        {
            createStroke(stroke, strokePageIndex);
        }
    }

    Q_EMIT getProxy()->repaintNeeded();
}

void PDFCreateFreehandCurveTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->buttons().testFlag(Qt::MiddleButton))
    {
        event->ignore();
        return;
    }

    event->accept();

    if (event->buttons() & Qt::LeftButton && m_pageIndex != -1)
    {
        // Try to add point to the path
        QPointF pagePoint;
        PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);
        if (pageIndex == m_pageIndex && m_pickedPoints.back() != pagePoint)
        {
            m_pickedPoints.push_back(pagePoint);
        }

        if ((event->pos() - m_pressPosition).manhattanLength() >= 3)
        {
            m_isStrokeMoved = true;
        }

        Q_EMIT getProxy()->repaintNeeded();
    }
}

PDFReal PDFCreateFreehandCurveTool::getPenWidth() const
{
    return m_styleManager->getStyle().penWidth;
}

void PDFCreateFreehandCurveTool::setPenWidth(const PDFReal& penWidth)
{
    PDFAnnotationStyle style = m_styleManager->getStyle();
    style.penWidth = penWidth;
    m_styleManager->setStyle(style);
}

QColor PDFCreateFreehandCurveTool::getStrokeColor() const
{
    return m_styleManager->getStyle().strokeColor;
}

void PDFCreateFreehandCurveTool::setStrokeColor(const QColor& strokeColor)
{
    PDFAnnotationStyle style = m_styleManager->getStyle();
    style.strokeColor = strokeColor;
    m_styleManager->setStyle(style);
}

void PDFCreateFreehandCurveTool::resetTool()
{
    m_pageIndex = -1;
    m_pickedPoints.clear();
}

PDFCreateStampTool::PDFCreateStampTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QActionGroup* actionGroup, QObject* parent) :
    BaseClass(proxy, parent),
    m_pageIndex(-1),
    m_toolManager(toolManager),
    m_actionGroup(actionGroup),
    m_pickTool(nullptr)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Points, this);
    m_pickTool->setSnapToAnnotations(true);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::pointPicked, this, &PDFCreateStampTool::onPointPicked);
    connect(m_actionGroup, &QActionGroup::triggered, this, &PDFCreateStampTool::onActionTriggered);

    m_stampAnnotation.setStrokingOpacity(0.5);
    m_stampAnnotation.setFillingOpacity(0.5);

    updateActions();
}

void PDFCreateStampTool::drawPage(QPainter* painter,
                                  PDFInteger pageIndex,
                                  const PDFPrecompiledPage* compiledPage,
                                  PDFTextLayoutGetter& layoutGetter,
                                  const QTransform& pagePointToDevicePointMatrix,
                                  const PDFColorConvertor& convertor,
                                  QList<PDFRenderError>& errors) const
{
    Q_UNUSED(compiledPage);
    Q_UNUSED(layoutGetter);
    Q_UNUSED(pagePointToDevicePointMatrix);
    Q_UNUSED(errors);

    if (pageIndex != m_pageIndex)
    {
        return;
    }

    const PDFPage* page = getDocument()->getCatalog()->getPage(pageIndex);
    QRectF rectangle = m_stampAnnotation.getRectangle();
    QTransform matrix = getProxy()->getAnnotationManager()->prepareTransformations(pagePointToDevicePointMatrix, painter->device(), m_stampAnnotation.getFlags(), page, rectangle);
    painter->setWorldTransform(QTransform(matrix), true);

    AnnotationDrawParameters parameters;
    parameters.painter = painter;
    parameters.annotation = const_cast<PDFStampAnnotation*>(&m_stampAnnotation);
    parameters.key.first = PDFAppeareanceStreams::Appearance::Normal;
    parameters.colorConvertor = convertor;
    parameters.pageRotation = page->getPageRotation();
    PDFRenderer::applyFeaturesToAnnotationColorConvertor(getProxy()->getFeatures(), parameters.colorConvertor);

    m_stampAnnotation.draw(parameters);
}

void PDFCreateStampTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    BaseClass::mouseMoveEvent(widget, event);

    // Try to add point to the path
    QPointF pagePoint;
    m_pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);
    if (m_pageIndex != -1)
    {
        m_stampAnnotation.setRectangle(QRectF(pagePoint, QSizeF(0, 0)));
    }
}

void PDFCreateStampTool::updateActions()
{
    BaseClass::updateActions();

    if (m_actionGroup)
    {
        const bool isEnabled = getDocument() && getDocument()->getStorage().getSecurityHandler()->isAllowed(PDFSecurityHandler::Permission::ModifyInteractiveItems);
        m_actionGroup->setEnabled(isEnabled);

        if (!isActive() && m_actionGroup->checkedAction())
        {
            m_actionGroup->checkedAction()->setChecked(false);
        }
    }
}

void PDFCreateStampTool::onActionTriggered(QAction* action)
{
    setActive(action && action->isChecked());

    if (action)
    {
        m_stampAnnotation.setStamp(static_cast<Stamp>(action->data().toInt()));
    }
}

void PDFCreateStampTool::onPointPicked(PDFInteger pageIndex, QPointF pagePoint)
{
    PDFDocumentModifier modifier(getDocument());

    QString author = PDFAuthorSettings::getAuthorName();
    PDFObjectReference page = getDocument()->getCatalog()->getPage(pageIndex)->getPageReference();
    const PDFObjectReference annotation = modifier.getBuilder()->createAnnotationStamp(page, QRectF(pagePoint, QSizeF(0, 0)), m_stampAnnotation.getStamp(), author, QString(), QString());
    modifier.markAnnotationsChanged();

    // The picked point is forgotten, the next click places the next stamp
    m_pickTool->resetTool();

    if (modifier.finalize())
    {
        Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    }

    PDFCreateAnnotationTool::finishMarkup(this, getProxy(), annotation);
}

void PDFCreateStampTool::mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event)
{
    // The second press of two quick clicks is a click like any other one
    mousePressEvent(widget, event);
}

PDFCreateHighlightTextTool::PDFCreateHighlightTextTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QActionGroup* actionGroup, QObject* parent) :
    BaseClass(proxy, parent),
    m_toolManager(toolManager),
    m_actionGroup(actionGroup),
    m_styleManager(nullptr),
    m_type(AnnotationType::Highlight),
    m_isCursorOverText(false)
{
    connect(m_actionGroup, &QActionGroup::triggered, this, &PDFCreateHighlightTextTool::onActionTriggered);

    PDFAnnotationStyle defaultStyle;
    defaultStyle.strokeColor = getDefaultColor();
    defaultStyle.fillColor = QColor();

    m_styleManager = new PDFAnnotationStyleManager(this, PDFAnnotationStyleWidget::StrokeColor, defaultStyle, getStyleId());
    connect(m_styleManager, &PDFAnnotationStyleManager::styleChanged, this, &PDFCreateHighlightTextTool::onStyleChanged);
    m_color = m_styleManager->getStyle().strokeColor;

    updateActions();
}

void PDFCreateHighlightTextTool::drawPage(QPainter* painter,
                                          PDFInteger pageIndex,
                                          const PDFPrecompiledPage* compiledPage,
                                          PDFTextLayoutGetter& layoutGetter,
                                          const QTransform& pagePointToDevicePointMatrix,
                                          const PDFColorConvertor& convertor,
                                          QList<PDFRenderError>& errors) const
{
    Q_UNUSED(compiledPage);
    Q_UNUSED(errors);

    // Jakub Melka: the selection is a preview of the highlight annotation, which will be
    // created from it, so it is color adjusted only when annotations are color adjusted
    PDFColorConvertor annotationConvertor = convertor;
    PDFRenderer::applyFeaturesToAnnotationColorConvertor(getProxy()->getFeatures(), annotationConvertor);

    pdf::PDFTextSelectionPainter textSelectionPainter(&m_textSelection);
    textSelectionPainter.draw(painter, pageIndex, layoutGetter, pagePointToDevicePointMatrix, annotationConvertor);
}

void PDFCreateHighlightTextTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() == Qt::LeftButton)
    {
        QPointF pagePoint;
        const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);
        if (pageIndex != -1)
        {
            m_selectionInfo.pageIndex = pageIndex;
            m_selectionInfo.selectionStartPoint = pagePoint;
            event->accept();
        }
        else
        {
            m_selectionInfo = SelectionInfo();
        }

        setSelection(pdf::PDFTextSelection());
        updateCursor();
    }
}

void PDFCreateHighlightTextTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() == Qt::LeftButton)
    {
        if (m_selectionInfo.pageIndex != -1)
        {
            QPointF pagePoint;
            const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);

            if (m_selectionInfo.pageIndex == pageIndex)
            {
                // Jakub Melka: handle the selection
                PDFTextLayoutGetter textLayoutGetter = getProxy()->getTextLayoutCompiler()->getTextLayoutLazy(pageIndex);
                PDFTextLayout textLayout = textLayoutGetter;
                setSelection(textLayout.createTextSelection(pageIndex, m_selectionInfo.selectionStartPoint, pagePoint, m_color));

                QPolygonF quadrilaterals;
                PDFTextSelectionPainter textSelectionPainter(&m_textSelection);
                QPainterPath path = textSelectionPainter.prepareGeometry(pageIndex, textLayoutGetter, QTransform(), &quadrilaterals);

                if (!path.isEmpty())
                {
                    PDFDocumentModifier modifier(getDocument());

                    PDFObjectReference page = getDocument()->getCatalog()->getPage(pageIndex)->getPageReference();
                    PDFObjectReference annotationReference;
                    switch (m_type)
                    {
                        case AnnotationType::Highlight:
                            annotationReference = modifier.getBuilder()->createAnnotationHighlight(page, quadrilaterals, m_color);
                            // Highlight is blended with the text (blend mode Multiply), so it is
                            // not made transparent, otherwise it is hardly visible.
                            modifier.getBuilder()->updateAnnotationAppearanceStreams(annotationReference);
                            break;

                        case AnnotationType::Underline:
                            annotationReference = modifier.getBuilder()->createAnnotationUnderline(page, quadrilaterals, m_color);
                            break;

                        case AnnotationType::Squiggly:
                            annotationReference = modifier.getBuilder()->createAnnotationSquiggly(page, quadrilaterals, m_color);
                            break;

                        case AnnotationType::StrikeOut:
                            annotationReference = modifier.getBuilder()->createAnnotationStrikeout(page, quadrilaterals, m_color);
                            break;

                        default:
                            Q_ASSERT(false);
                            break;
                    }

                    if (annotationReference.isValid())
                    {
                        modifier.getBuilder()->setAnnotationTitle(annotationReference, PDFAuthorSettings::getAuthorName());
                    }

                    modifier.markAnnotationsChanged();

                    if (modifier.finalize())
                    {
                        Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
                    }
                }
            }

            setSelection(pdf::PDFTextSelection());

            m_selectionInfo = SelectionInfo();
            event->accept();
            updateCursor();
        }
    }
}

void PDFCreateHighlightTextTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    QPointF pagePoint;
    const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);
    PDFTextLayout textLayout = getProxy()->getTextLayoutCompiler()->getTextLayoutLazy(pageIndex);
    m_isCursorOverText = textLayout.isHoveringOverTextBlock(pagePoint);

    if (m_selectionInfo.pageIndex != -1)
    {
        if (m_selectionInfo.pageIndex == pageIndex)
        {
            // Jakub Melka: handle the selection
            setSelection(textLayout.createTextSelection(pageIndex, m_selectionInfo.selectionStartPoint, pagePoint, m_color));
        }
        else
        {
            setSelection(pdf::PDFTextSelection());
        }

        event->accept();
    }

    updateCursor();
}

void PDFCreateHighlightTextTool::updateActions()
{
    BaseClass::updateActions();

    if (m_actionGroup)
    {
        const bool isEnabled = getDocument() && getDocument()->getStorage().getSecurityHandler()->isAllowed(PDFSecurityHandler::Permission::ModifyInteractiveItems);
        m_actionGroup->setEnabled(isEnabled);

        if (!isActive() && m_actionGroup->checkedAction())
        {
            m_actionGroup->checkedAction()->setChecked(false);
        }
    }
}

void PDFCreateHighlightTextTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (!active)
    {
        // Just clear the text selection
        setSelection(PDFTextSelection());

        m_styleManager->closeStyleWindow();
    }
    else
    {
        // Layouts are cached on demand. Annotating a page must not start
        // indexing every page of a potentially large document.
        m_styleManager->showStyleWindow(getProxy()->getWidget());

        Q_EMIT messageDisplayRequest(tr("Drag over the text to mark it. Esc stops the tool."), 15000);
    }
}

void PDFCreateHighlightTextTool::onActionTriggered(QAction* action)
{
    if (action)
    {
        AnnotationType type = static_cast<AnnotationType>(action->data().toInt());

        if (m_type != type)
        {
            m_type = type;

            // Each kind of the text markup has its own persisted style, so the color
            // selected by the user for the highlight is not lost, when he switches
            // to the underline and back.
            PDFAnnotationStyle defaultStyle;
            defaultStyle.strokeColor = getDefaultColor();
            defaultStyle.fillColor = QColor();
            m_styleManager->setStyleId(getStyleId(), defaultStyle);
        }
    }

    setActive(action && action->isChecked());
}

void PDFCreateHighlightTextTool::onStyleChanged(const PDFAnnotationStyle& style)
{
    m_color = style.strokeColor;

    if (!m_textSelection.isEmpty())
    {
        // Recreate the selection, so it is drawn using the new color
        setSelection(PDFTextSelection());
    }

    Q_EMIT getProxy()->repaintNeeded();
}

QString PDFCreateHighlightTextTool::getStyleId() const
{
    switch (m_type)
    {
        case AnnotationType::Highlight:
            return PDFAnnotationStyleSettings::STYLE_HIGHLIGHT;

        case AnnotationType::Underline:
            return PDFAnnotationStyleSettings::STYLE_UNDERLINE;

        case AnnotationType::Squiggly:
            return PDFAnnotationStyleSettings::STYLE_SQUIGGLY;

        case AnnotationType::StrikeOut:
            return PDFAnnotationStyleSettings::STYLE_STRIKEOUT;

        default:
            Q_ASSERT(false);
            break;
    }

    return PDFAnnotationStyleSettings::STYLE_HIGHLIGHT;
}

QColor PDFCreateHighlightTextTool::getDefaultColor() const
{
    switch (m_type)
    {
        case AnnotationType::Highlight:
            return QColor(Qt::yellow);

        case AnnotationType::Underline:
            return QColor(Qt::black);

        case AnnotationType::Squiggly:
        case AnnotationType::StrikeOut:
            return QColor(Qt::red);

        default:
            Q_ASSERT(false);
            break;
    }

    return QColor(Qt::yellow);
}

void PDFCreateHighlightTextTool::updateCursor()
{
    if (isActive())
    {
        if (m_isCursorOverText)
        {
            setCursor(QCursor(Qt::IBeamCursor));
        }
        else
        {
            setCursor(QCursor(Qt::ArrowCursor));
        }
    }
}

void PDFCreateHighlightTextTool::setSelection(PDFTextSelection&& textSelection)
{
    if (m_textSelection != textSelection)
    {
        m_textSelection = qMove(textSelection);
        Q_EMIT getProxy()->repaintNeeded();
    }
}

PDFCreateRedactRectangleTool::PDFCreateRedactRectangleTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_toolManager(toolManager),
    m_pickTool(nullptr),
    m_styleManager(nullptr),
    m_color(getRedactColor())
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Rectangles, this);
    m_pickTool->setSnapToAnnotations(true);
    m_pickTool->setSelectionRectangleColor(m_color, true);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::rectanglePicked, this, &PDFCreateRedactRectangleTool::onRectanglePicked);

    PDFAnnotationStyle defaultStyle;
    defaultStyle.strokeColor = m_color;
    defaultStyle.fillColor = QColor();

    m_styleManager = new PDFAnnotationStyleManager(this, PDFAnnotationStyleWidget::StrokeColor, defaultStyle, PDFAnnotationStyleSettings::STYLE_REDACT);
    connect(m_styleManager, &PDFAnnotationStyleManager::styleChanged, this, &PDFCreateRedactRectangleTool::onStyleChanged);

    updateActions();
}

QColor PDFCreateRedactRectangleTool::getRedactColor()
{
    // Jakub Melka: the redaction color was originally stored in a separate group
    // of the settings. Value stored by the older versions of the application is
    // used as a default value, so the choice of the user is not lost.
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("RedactTool");
    QColor legacyColor = settings.value("redactColor", QColor(Qt::black)).value<QColor>();
    settings.endGroup();

    if (!legacyColor.isValid())
    {
        legacyColor = QColor(Qt::black);
    }

    PDFAnnotationStyle defaultStyle;
    defaultStyle.strokeColor = legacyColor;
    defaultStyle.fillColor = QColor();

    const QColor color = PDFAnnotationStyleSettings::getStyle(PDFAnnotationStyleSettings::STYLE_REDACT, defaultStyle).strokeColor;
    return color.isValid() ? color : QColor(Qt::black);
}

void PDFCreateRedactRectangleTool::setRedactColor(const QColor& color)
{
    PDFAnnotationStyle style = PDFAnnotationStyleSettings::getStyle(PDFAnnotationStyleSettings::STYLE_REDACT, PDFAnnotationStyle());
    style.strokeColor = color;
    style.fillColor = QColor();
    PDFAnnotationStyleSettings::setStyle(PDFAnnotationStyleSettings::STYLE_REDACT, style);
}

void PDFCreateRedactRectangleTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (!active)
    {
        m_styleManager->closeStyleWindow();
    }
    else
    {
        // Jakub Melka: the style window is shown first, because showing it reloads
        // the style, which can be changed by the other redaction tool meanwhile.
        m_styleManager->showStyleWindow(getProxy()->getWidget());
        m_color = m_styleManager->getStyle().strokeColor;
        m_pickTool->setSelectionRectangleColor(m_color, true);
    }
}

void PDFCreateRedactRectangleTool::onStyleChanged(const PDFAnnotationStyle& style)
{
    m_color = style.strokeColor;
    m_pickTool->setSelectionRectangleColor(m_color, true);
    Q_EMIT getProxy()->repaintNeeded();
}

void PDFCreateRedactRectangleTool::onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle)
{
    if (pageRectangle.isEmpty())
    {
        return;
    }

    PDFDocumentModifier modifier(getDocument());

    PDFObjectReference page = getDocument()->getCatalog()->getPage(pageIndex)->getPageReference();
    // Jakub Melka: the border color is the same as the fill color, so the redaction
    // marker is displayed as a solid area without a differently colored border
    PDFObjectReference annotation = modifier.getBuilder()->createAnnotationRedact(page, pageRectangle, m_color, m_color);
    modifier.getBuilder()->updateAnnotationAppearanceStreams(annotation);
    modifier.markAnnotationsChanged();

    if (modifier.finalize())
    {
        Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    }
}

PDFCreateInsertPageNumbersTool::PDFCreateInsertPageNumbersTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_toolManager(toolManager),
    m_pickTool(nullptr)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Rectangles, this);
    m_pickTool->setSnapToAnnotations(true);
    m_pickTool->setSelectionRectangleColor(Qt::black);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::rectanglePicked, this, &PDFCreateInsertPageNumbersTool::onRectanglePicked);

    updateActions();
}

void PDFCreateInsertPageNumbersTool::onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle)
{
    if (pageRectangle.isEmpty() || !getDocument())
    {
        return;
    }

    const PDFPage* referencePage = getDocument()->getCatalog()->getPage(pageIndex);
    const QRectF referenceMediaBox = referencePage->getMediaBox();

    // Anchor the picked rectangle to its nearest media box corner, so the same
    // relative position (and rectangle size) can be reproduced on pages whose
    // media box differs in size from the reference page.
    const bool anchorLeft = std::abs(pageRectangle.center().x() - referenceMediaBox.left()) <= std::abs(referenceMediaBox.right() - pageRectangle.center().x());
    const bool anchorTop = std::abs(pageRectangle.center().y() - referenceMediaBox.top()) <= std::abs(referenceMediaBox.bottom() - pageRectangle.center().y());

    const PDFReal offsetX = anchorLeft ? (pageRectangle.left() - referenceMediaBox.left()) : (referenceMediaBox.right() - pageRectangle.right());
    const PDFReal offsetY = anchorTop ? (pageRectangle.top() - referenceMediaBox.top()) : (referenceMediaBox.bottom() - pageRectangle.bottom());
    const PDFReal width = pageRectangle.width();
    const PDFReal height = pageRectangle.height();

    std::vector<PDFInteger> visiblePages;
    if (IDrawWidget* drawWidget = getProxy()->getWidget()->getDrawWidget())
    {
        visiblePages = drawWidget->getCurrentPages();
    }

    InsertPageNumbersDialog dialog(getDocument()->getCatalog()->getPageCount(), visiblePages, getProxy()->getWidget());
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    std::vector<PDFInteger> selectedPages = dialog.getSelectedPages();
    std::sort(selectedPages.begin(), selectedPages.end());

    const PDFPageLabel::NumberingStyle numberingStyle = dialog.getNumberingStyle();
    const QString formatPattern = dialog.getFormatPattern();
    const int startNumber = dialog.getStartNumber();
    const QFont font = dialog.getFont();
    const QColor color = dialog.getColor();
    const Qt::Alignment alignment = dialog.getAlignment();
    const QString totalPagesText = QString::number(getDocument()->getCatalog()->getPageCount());

    PDFDocumentModifier modifier(getDocument());

    for (size_t i = 0; i < selectedPages.size(); ++i)
    {
        const PDFInteger targetPageIndex = selectedPages[i] - 1;
        const PDFPage* targetPage = getDocument()->getCatalog()->getPage(targetPageIndex);
        const QRectF targetMediaBox = targetPage->getMediaBox();

        const PDFReal x = anchorLeft ? (targetMediaBox.left() + offsetX) : (targetMediaBox.right() - offsetX - width);
        const PDFReal y = anchorTop ? (targetMediaBox.top() + offsetY) : (targetMediaBox.bottom() - offsetY - height);

        QRectF targetRect;
        targetRect.setLeft(x);
        targetRect.setTop(y);
        targetRect.setWidth(width);
        targetRect.setHeight(height);

        const QString numberText = PDFPageLabel::formatPageNumber(numberingStyle, startNumber + PDFInteger(i));
        const QString labelText = QString(formatPattern).arg(numberText).arg(totalPagesText);

        PDFPageContentStreamBuilder contentStreamBuilder(modifier.getBuilder(), PDFContentStreamBuilder::CoordinateSystem::PDF, PDFPageContentStreamBuilder::Mode::PlaceAfter);
        QPainter* painter = contentStreamBuilder.begin(targetPage->getPageReference());
        if (painter)
        {
            painter->setFont(font);
            painter->setPen(QPen(color));

            // CoordinateSystem::PDF flips the painter's y-axis to match PDF space;
            // counteract it locally around the text, otherwise glyphs draw mirrored.
            painter->save();
            painter->translate(targetRect.center());
            painter->scale(1.0, -1.0);
            QRectF localRect(-targetRect.width() * 0.5, -targetRect.height() * 0.5, targetRect.width(), targetRect.height());
            painter->drawText(localRect, int(alignment), labelText);
            painter->restore();

            contentStreamBuilder.end(painter);
            modifier.markPageContentsChanged();
        }
    }

    if (modifier.finalize())
    {
        Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    }

    // Deactivate the tool after stamping, so an accidental extra rectangle pick
    // does not stamp the already numbered document a second time.
    setActive(false);
}

PDFDeleteAnnotationTool::PDFDeleteAnnotationTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_toolManager(toolManager),
    m_selectionPageIndex(-1),
    m_currentPageIndex(-1),
    m_isCursorOverAnnotation(false)
{
    updateActions();
}

void PDFDeleteAnnotationTool::drawPage(QPainter* painter,
                                       PDFInteger pageIndex,
                                       const PDFPrecompiledPage* compiledPage,
                                       PDFTextLayoutGetter& layoutGetter,
                                       const QTransform& pagePointToDevicePointMatrix,
                                       const PDFColorConvertor& convertor,
                                       QList<PDFRenderError>& errors) const
{
    Q_UNUSED(compiledPage);
    Q_UNUSED(layoutGetter);
    Q_UNUSED(errors);

    const std::vector<AnnotationInfo> markedAnnotations = getMarkedAnnotations();

    painter->save();
    painter->setWorldTransform(QTransform(pagePointToDevicePointMatrix), true);
    painter->setRenderHint(QPainter::Antialiasing);

    // Mark the annotations, which will be deleted
    // Jakub Melka: these are just UI markers, not a preview of an annotation,
    // so the colors are adjusted always (the same way as the selection
    // rectangle of the pick tool, see PDFPickTool::getAdjustedSelectionRectangleColor).
    QColor markColor = convertor.convert(QColor(Qt::red), false, true);
    QPen markPen(markColor);
    markPen.setWidthF(0.0);
    markPen.setCosmetic(true);

    QColor fillColor = markColor;
    fillColor.setAlphaF(0.2f);

    painter->setPen(markPen);
    painter->setBrush(QBrush(fillColor));

    for (const AnnotationInfo& annotationInfo : markedAnnotations)
    {
        if (annotationInfo.pageIndex == pageIndex)
        {
            painter->drawRect(annotationInfo.rectangle);
        }
    }

    // Draw the selection rectangle
    const QRectF selectionRectangle = getSelectionRectangle();
    if (selectionRectangle.isValid() && m_selectionPageIndex == pageIndex)
    {
        QPen selectionPen(convertor.convert(QColor(Qt::blue), false, true));
        selectionPen.setCosmetic(true);
        selectionPen.setStyle(Qt::DashLine);
        painter->setPen(selectionPen);
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(selectionRectangle);
    }

    painter->restore();
}

void PDFDeleteAnnotationTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() == Qt::LeftButton)
    {
        QPointF pagePoint;
        const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);

        if (pageIndex != -1)
        {
            m_selectionPageIndex = pageIndex;
            m_selectionStartPoint = pagePoint;
            m_selectionStartPosition = event->pos();
            m_currentPageIndex = pageIndex;
            m_currentPagePoint = pagePoint;
            m_currentPosition = event->pos();
            event->accept();
        }
        else
        {
            resetTool();
        }

        Q_EMIT getProxy()->repaintNeeded();
    }
}

void PDFDeleteAnnotationTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() == Qt::LeftButton && m_selectionPageIndex != -1)
    {
        QPointF pagePoint;
        const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);

        if (pageIndex == m_selectionPageIndex)
        {
            m_currentPagePoint = pagePoint;
            m_currentPosition = event->pos();
            deleteAnnotations(getMarkedAnnotations());
        }

        resetTool();
        event->accept();
        updateCursor();
        Q_EMIT getProxy()->repaintNeeded();
    }
}

void PDFDeleteAnnotationTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    QPointF pagePoint;
    const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);

    m_currentPageIndex = pageIndex;
    m_currentPagePoint = pagePoint;
    m_currentPosition = event->pos();

    const std::vector<AnnotationInfo> markedAnnotations = getMarkedAnnotations();
    m_isCursorOverAnnotation = !markedAnnotations.empty();

    if (m_selectionPageIndex != -1)
    {
        event->accept();
    }

    updateCursor();
    Q_EMIT getProxy()->repaintNeeded();
}

void PDFDeleteAnnotationTool::updateActions()
{
    BaseClass::updateActions();

    if (QAction* action = getAction())
    {
        const bool isEnabled = getDocument() && getDocument()->getStorage().getSecurityHandler()->isAllowed(PDFSecurityHandler::Permission::ModifyInteractiveItems);
        action->setChecked(isActive());
        action->setEnabled(isEnabled);
    }
}

void PDFDeleteAnnotationTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (active)
    {
        Q_EMIT messageDisplayRequest(tr("Click on an annotation to delete it. Drag a rectangle to delete all annotations inside it."), 15000);
    }
    else
    {
        resetTool();
    }

    updateCursor();
}

std::vector<PDFDeleteAnnotationTool::AnnotationInfo> PDFDeleteAnnotationTool::getDeletableAnnotations(PDFInteger pageIndex) const
{
    std::vector<AnnotationInfo> result;

    const PDFDocument* document = getDocument();
    PDFWidget* widget = getProxy()->getWidget();

    if (pageIndex == -1 || !document || !widget)
    {
        return result;
    }

    PDFWidgetAnnotationManager* annotationManager = widget->getAnnotationManager();
    if (!annotationManager)
    {
        return result;
    }

    const PDFPage* page = document->getCatalog()->getPage(pageIndex);
    if (!page)
    {
        return result;
    }

    const PDFAnnotationManager::PageAnnotations& pageAnnotations = annotationManager->getPageAnnotations(pageIndex);
    for (const PDFAnnotationManager::PageAnnotation& pageAnnotation : pageAnnotations.annotations)
    {
        const PDFAnnotation* annotation = pageAnnotation.annotation.get();

        // Popup annotations and replies are not deleted directly - they are
        // deleted together with the annotation, which owns them.
        if (!annotation || annotation->isReplyTo() || annotation->getType() == AnnotationType::Popup)
        {
            continue;
        }

        // Use the same permissions and visibility checks as the Delete shortcut.
        if (!annotationManager->canDeleteAnnotation(pageAnnotation))
        {
            continue;
        }

        AnnotationInfo annotationInfo;
        annotationInfo.pageIndex = pageIndex;
        annotationInfo.pageReference = page->getPageReference();
        annotationInfo.annotationReference = annotation->getSelfReference();
        annotationInfo.rectangle = annotation->getRectangle().normalized();

        if (annotationInfo.annotationReference.isValid() && annotationInfo.rectangle.isValid())
        {
            result.push_back(annotationInfo);
        }
    }

    return result;
}

std::vector<PDFDeleteAnnotationTool::AnnotationInfo> PDFDeleteAnnotationTool::getMarkedAnnotations() const
{
    std::vector<AnnotationInfo> result;

    const PDFInteger pageIndex = (m_selectionPageIndex != -1) ? m_selectionPageIndex : m_currentPageIndex;
    if (pageIndex == -1)
    {
        return result;
    }

    const QRectF selectionRectangle = getSelectionRectangle();

    for (const AnnotationInfo& annotationInfo : getDeletableAnnotations(pageIndex))
    {
        const bool isMarked = selectionRectangle.isValid() ? selectionRectangle.intersects(annotationInfo.rectangle)
                                                           : annotationInfo.rectangle.contains(m_currentPagePoint);

        if (isMarked)
        {
            result.push_back(annotationInfo);
        }
    }

    if (!selectionRectangle.isValid() && result.size() > 1)
    {
        // A click deletes one annotation - the one, which a click selects (otherwise the top
        // one), not everything, whose rectangle is under the cursor (a fixture inside of a
        // measured area would be deleted with the area)
        const PDFObjectReference annotation = getProxy()->getWidget()->getAnnotationManager()->getAnnotationAt(m_currentPosition);
        auto it = std::find_if(result.begin(), result.end(), [annotation](const AnnotationInfo& annotationInfo) { return annotationInfo.annotationReference == annotation; });
        const AnnotationInfo clickedAnnotation = it != result.end() ? *it : result.back();
        result = { clickedAnnotation };
    }

    return result;
}

void PDFDeleteAnnotationTool::deleteAnnotations(const std::vector<AnnotationInfo>& annotations)
{
    if (annotations.empty())
    {
        return;
    }

    PDFDocumentModifier modifier(getDocument());
    modifier.markAnnotationsChanged();

    for (const AnnotationInfo& annotationInfo : annotations)
    {
        modifier.getBuilder()->removeAnnotation(annotationInfo.pageReference, annotationInfo.annotationReference);
    }

    if (modifier.finalize())
    {
        Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    }
}

QRectF PDFDeleteAnnotationTool::getSelectionRectangle() const
{
    if (m_selectionPageIndex == -1 || m_currentPageIndex != m_selectionPageIndex)
    {
        return QRectF();
    }

    const QRectF rectangle = QRectF(m_selectionStartPoint, m_currentPagePoint).normalized();

    // A very small rectangle means, that the user just clicked on an annotation.
    // In that case we do not use the rectangle selection at all, because a click
    // must delete the annotation under the cursor, even if the annotation is
    // larger than the (almost empty) rectangle. It is decided on the screen, because
    // a pixel is many points of the page in a zoomed out view.
    if ((m_currentPosition - m_selectionStartPosition).manhattanLength() < QApplication::startDragDistance())
    {
        return QRectF();
    }

    return rectangle;
}

void PDFDeleteAnnotationTool::resetTool()
{
    m_selectionPageIndex = -1;
    m_selectionStartPoint = QPointF();
    m_currentPageIndex = -1;
    m_currentPagePoint = QPointF();
    m_isCursorOverAnnotation = false;
}

void PDFDeleteAnnotationTool::updateCursor()
{
    if (isActive())
    {
        setCursor(QCursor(m_isCursorOverAnnotation ? Qt::PointingHandCursor : Qt::ArrowCursor));
    }
}

PDFCreateRedactTextTool::PDFCreateRedactTextTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_toolManager(toolManager),
    m_styleManager(nullptr),
    m_color(PDFCreateRedactRectangleTool::getRedactColor()),
    m_isCursorOverText(false)
{
    PDFAnnotationStyle defaultStyle;
    defaultStyle.strokeColor = m_color;
    defaultStyle.fillColor = QColor();

    // Jakub Melka: both redaction tools share the same style, so the user doesn't
    // have to set the redaction color twice.
    m_styleManager = new PDFAnnotationStyleManager(this, PDFAnnotationStyleWidget::StrokeColor, defaultStyle, PDFAnnotationStyleSettings::STYLE_REDACT);
    connect(m_styleManager, &PDFAnnotationStyleManager::styleChanged, this, &PDFCreateRedactTextTool::onStyleChanged);

    updateActions();
}

void PDFCreateRedactTextTool::drawPage(QPainter* painter,
                                       PDFInteger pageIndex,
                                       const PDFPrecompiledPage* compiledPage,
                                       PDFTextLayoutGetter& layoutGetter,
                                       const QTransform& pagePointToDevicePointMatrix,
                                       const PDFColorConvertor& convertor,
                                       QList<PDFRenderError>& errors) const
{
    Q_UNUSED(compiledPage);
    Q_UNUSED(errors);

    // Jakub Melka: the selection is a preview of the redaction annotation, which will be
    // created from it, so it is color adjusted only when annotations are color adjusted
    PDFColorConvertor annotationConvertor = convertor;
    PDFRenderer::applyFeaturesToAnnotationColorConvertor(getProxy()->getFeatures(), annotationConvertor);

    pdf::PDFTextSelectionPainter textSelectionPainter(&m_textSelection);
    textSelectionPainter.draw(painter, pageIndex, layoutGetter, pagePointToDevicePointMatrix, annotationConvertor);
}

void PDFCreateRedactTextTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() == Qt::LeftButton)
    {
        QPointF pagePoint;
        const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);
        if (pageIndex != -1)
        {
            m_selectionInfo.pageIndex = pageIndex;
            m_selectionInfo.selectionStartPoint = pagePoint;
            event->accept();
        }
        else
        {
            m_selectionInfo = SelectionInfo();
        }

        setSelection(pdf::PDFTextSelection());
        updateCursor();
    }
}

void PDFCreateRedactTextTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() == Qt::LeftButton)
    {
        if (m_selectionInfo.pageIndex != -1)
        {
            QPointF pagePoint;
            const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);

            if (m_selectionInfo.pageIndex == pageIndex)
            {
                // Jakub Melka: handle the selection
                PDFTextLayoutGetter textLayoutGetter = getProxy()->getTextLayoutCompiler()->getTextLayoutLazy(pageIndex);
                PDFTextLayout textLayout = textLayoutGetter;
                setSelection(textLayout.createTextSelection(pageIndex, m_selectionInfo.selectionStartPoint, pagePoint, m_color));

                QPolygonF quadrilaterals;
                PDFTextSelectionPainter textSelectionPainter(&m_textSelection);
                QPainterPath path = textSelectionPainter.prepareGeometry(pageIndex, textLayoutGetter, QTransform(), &quadrilaterals);

                if (!path.isEmpty())
                {
                    PDFDocumentModifier modifier(getDocument());

                    PDFObjectReference page = getDocument()->getCatalog()->getPage(pageIndex)->getPageReference();
                    // Jakub Melka: the border color is the same as the fill color, so the redaction
                    // marker is displayed as a solid area without a differently colored border
                    modifier.getBuilder()->createAnnotationRedact(page, quadrilaterals, m_color, m_color);
                    modifier.markAnnotationsChanged();

                    if (modifier.finalize())
                    {
                        Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
                    }
                }
            }

            setSelection(pdf::PDFTextSelection());

            m_selectionInfo = SelectionInfo();
            event->accept();
            updateCursor();
        }
    }
}

void PDFCreateRedactTextTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    QPointF pagePoint;
    const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);
    PDFTextLayout textLayout = getProxy()->getTextLayoutCompiler()->getTextLayoutLazy(pageIndex);
    m_isCursorOverText = textLayout.isHoveringOverTextBlock(pagePoint);

    if (m_selectionInfo.pageIndex != -1)
    {
        if (m_selectionInfo.pageIndex == pageIndex)
        {
            // Jakub Melka: handle the selection
            setSelection(textLayout.createTextSelection(pageIndex, m_selectionInfo.selectionStartPoint, pagePoint, m_color));
        }
        else
        {
            setSelection(pdf::PDFTextSelection());
        }

        event->accept();
    }

    updateCursor();
}

void PDFCreateRedactTextTool::updateActions()
{
    if (QAction* action = getAction())
    {
        const bool isEnabled = getDocument() && getDocument()->getStorage().getSecurityHandler()->isAllowed(PDFSecurityHandler::Permission::ModifyInteractiveItems);
        action->setChecked(isActive());
        action->setEnabled(isEnabled);
    }
}

void PDFCreateRedactTextTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (!active)
    {
        // Just clear the text selection
        setSelection(PDFTextSelection());

        m_styleManager->closeStyleWindow();
    }
    else
    {
        // Layouts are cached on demand, just as for text highlighting.
        m_styleManager->showStyleWindow(getProxy()->getWidget());
        m_color = m_styleManager->getStyle().strokeColor;
    }
}

void PDFCreateRedactTextTool::onStyleChanged(const PDFAnnotationStyle& style)
{
    m_color = style.strokeColor;

    if (!m_textSelection.isEmpty())
    {
        setSelection(PDFTextSelection());
    }

    Q_EMIT getProxy()->repaintNeeded();
}

void PDFCreateRedactTextTool::updateCursor()
{
    if (isActive())
    {
        if (m_isCursorOverText)
        {
            setCursor(QCursor(Qt::IBeamCursor));
        }
        else
        {
            setCursor(QCursor(Qt::ArrowCursor));
        }
    }
}

void PDFCreateRedactTextTool::setSelection(PDFTextSelection&& textSelection)
{
    if (m_textSelection != textSelection)
    {
        m_textSelection = qMove(textSelection);
        getProxy()->repaintNeeded();
    }
}

} // namespace pdf
