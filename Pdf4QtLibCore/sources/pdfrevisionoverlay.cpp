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

#include "pdfrevisionoverlay.h"
#include "pdfoperationcontrol.h"
#include "pdfnumbertreeloader.h"
#include "pdfcatalog.h"
#include "pdfrenderer.h"
#include "pdfexception.h"

#include <QHash>

#include <cmath>
#include <iterator>

#include "pdfdbgheap.h"

namespace pdf
{

class PDFRevisionOverlay::OperationControl : public PDFOperationControl
{
public:
    virtual bool isOperationCancelled() const override { return m_cancelled.load(std::memory_order_relaxed); }
    void cancel() { m_cancelled.store(true, std::memory_order_relaxed); }

private:
    std::atomic_bool m_cancelled = false;
};

PDFRevisionOverlay::PDFRevisionOverlay(const PDFDocument* oldDocument,
                                       const PDFDocument* newDocument,
                                       const PDFRevisionOverlaySettings& settings) :
    m_oldDocument(oldDocument),
    m_newDocument(newDocument),
    m_settings(settings),
    m_operationControl(std::make_unique<OperationControl>())
{
    m_settings.alignmentResolution = qBound(10.0, m_settings.alignmentResolution, 600.0);

    PDFVisualCompareSettings compareSettings;
    compareSettings.resolution = m_settings.alignmentResolution;
    compareSettings.alignment = m_settings.alignment;
    compareSettings.maximumShiftMM = m_settings.maximumShiftMM;
    m_compare = std::make_unique<PDFVisualCompare>(oldDocument, newDocument, compareSettings);
    m_compare->setOperationControl(m_operationControl.get());
}

PDFRevisionOverlay::~PDFRevisionOverlay() = default;

void PDFRevisionOverlay::cancel()
{
    m_operationControl->cancel();
}

bool PDFRevisionOverlay::isCancelled() const
{
    return m_operationControl->isOperationCancelled();
}

PDFRevisionOverlay::Alignment PDFRevisionOverlay::align(PDFInteger oldPageIndex, PDFInteger newPageIndex) const
{
    Alignment alignment;
    alignment.oldPageIndex = oldPageIndex;
    alignment.newPageIndex = newPageIndex;

    if (!m_oldDocument || oldPageIndex < 0 || oldPageIndex >= PDFInteger(m_oldDocument->getCatalog()->getPageCount()))
    {
        alignment.errorMessage = PDFTranslationContext::tr("The old revision has no page %1.").arg(oldPageIndex + 1);
        return alignment;
    }

    if (!m_newDocument || newPageIndex < 0 || newPageIndex >= PDFInteger(m_newDocument->getCatalog()->getPageCount()))
    {
        alignment.errorMessage = PDFTranslationContext::tr("The document has no page %1.").arg(newPageIndex + 1);
        return alignment;
    }

    QString errorMessage;
    QImage oldImage = m_compare->renderPage(m_oldDocument, oldPageIndex, 1.0, &errorMessage);
    QImage newImage;

    // The new page is needed only for the automatic alignment and the centers
    // of the pages, its size is known without the rendering.
    const PDFReal factor = m_settings.alignmentResolution / 72.0;
    QSizeF newImageSize = PDFVisualCompare::getPageSize(m_newDocument, newPageIndex) * factor;
    newImageSize = QSizeF(qMax(1, qRound(newImageSize.width())), qMax(1, qRound(newImageSize.height())));

    if (errorMessage.isEmpty() && m_settings.alignment == PDFVisualCompareSettings::Alignment::Automatic)
    {
        newImage = m_compare->renderPage(m_newDocument, newPageIndex, 1.0, &errorMessage);
    }

    if (isCancelled())
    {
        alignment.errorMessage = PDFTranslationContext::tr("The overlay has been cancelled.");
        return alignment;
    }

    if (!errorMessage.isEmpty() || oldImage.isNull())
    {
        alignment.errorMessage = !errorMessage.isEmpty() ? errorMessage : PDFTranslationContext::tr("Page %1 of the old revision can't be rendered.").arg(oldPageIndex + 1);
        return alignment;
    }

    // Pixel (x, y) of the old image corresponds to the pixel (x + dx, y + dy) of the new image
    QPointF offset;
    switch (m_settings.alignment)
    {
        case PDFVisualCompareSettings::Alignment::PageOrigin:
            break;

        case PDFVisualCompareSettings::Alignment::PageCenter:
            offset = QPointF((newImageSize.width() - oldImage.width()) * 0.5, (newImageSize.height() - oldImage.height()) * 0.5);
            break;

        case PDFVisualCompareSettings::Alignment::Automatic:
        {
            PDFVisualCompareSettings compareSettings;
            compareSettings.resolution = m_settings.alignmentResolution;
            compareSettings.maximumShiftMM = m_settings.maximumShiftMM;
            offset = PDFVisualCompare::findOffset(oldImage, newImage, compareSettings);
            break;
        }
    }

    const QTransform oldPageToOldImage = getPageToImageMatrix(m_oldDocument, oldPageIndex, oldImage.size());
    const QTransform newPageToNewImage = getPageToImageMatrix(m_newDocument, newPageIndex, newImageSize.toSize());

    alignment.oldPageToNewPage = oldPageToOldImage * QTransform::fromTranslate(offset.x(), offset.y()) * newPageToNewImage.inverted();
    alignment.shiftMM = offset * (25.4 / m_settings.alignmentResolution);
    alignment.oldImageToOldPage = oldPageToOldImage.inverted();
    alignment.oldImage = std::move(oldImage);
    return alignment;
}

QImage PDFRevisionOverlay::renderOldPage(PDFInteger oldPageIndex, PDFReal resolution, QTransform* imageToPage, QString* errorMessage) const
{
    if (!m_oldDocument || oldPageIndex < 0 || oldPageIndex >= PDFInteger(m_oldDocument->getCatalog()->getPageCount()))
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("The old revision has no page %1.").arg(oldPageIndex + 1);
        }
        return QImage();
    }

    QImage image = m_compare->renderPage(m_oldDocument, oldPageIndex, resolution / m_settings.alignmentResolution, errorMessage);
    if (isCancelled())
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("The overlay has been cancelled.");
        }
        return QImage();
    }

    if (!image.isNull() && imageToPage)
    {
        *imageToPage = getPageToImageMatrix(m_oldDocument, oldPageIndex, image.size()).inverted();
    }

    return image;
}

std::vector<QString> PDFRevisionOverlay::getPageLabels(const PDFDocument* document)
{
    std::vector<QString> result;
    if (!document)
    {
        return result;
    }

    const PDFInteger pageCount = PDFInteger(document->getCatalog()->getPageCount());
    result.resize(size_t(pageCount));

    const PDFDictionary* trailer = document->getTrailerDictionary();
    const PDFDictionary* catalogDictionary = trailer ? document->getDictionaryFromObject(trailer->get("Root")) : nullptr;
    if (!catalogDictionary || !catalogDictionary->hasKey("PageLabels"))
    {
        return result;
    }

    std::vector<PDFPageLabel> labels;
    try
    {
        labels = PDFNumberTreeLoader<PDFPageLabel>::parse(&document->getStorage(), catalogDictionary->get("PageLabels"));
    }
    catch (const PDFException&)
    {
        return result;
    }

    std::sort(labels.begin(), labels.end());

    size_t labelIndex = 0;
    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        while (labelIndex + 1 < labels.size() && labels[labelIndex + 1].getPageIndex() <= pageIndex)
        {
            ++labelIndex;
        }

        if (labelIndex < labels.size() && labels[labelIndex].getPageIndex() <= pageIndex)
        {
            const PDFPageLabel& label = labels[labelIndex];
            const PDFInteger number = label.getPageStartNumber() + (pageIndex - label.getPageIndex());
            result[size_t(pageIndex)] = (label.getPrefix() + PDFPageLabel::formatPageNumber(label.getNumberingStyle(), number)).simplified();
        }
    }

    return result;
}

PDFInteger PDFRevisionOverlay::findOldPage(const std::vector<QString>& oldLabels, const std::vector<QString>& newLabels, PDFInteger newPageIndex)
{
    if (newPageIndex < 0 || newPageIndex >= PDFInteger(newLabels.size()))
    {
        return -1;
    }

    auto normalize = [](const QString& text)
    {
        QString result = text.toCaseFolded();
        result.remove(QChar(' '));
        return result;
    };

    const QString label = normalize(newLabels[size_t(newPageIndex)]);
    if (!label.isEmpty())
    {
        PDFInteger foundIndex = -1;
        int foundCount = 0;
        for (size_t i = 0; i < oldLabels.size(); ++i)
        {
            if (normalize(oldLabels[i]) == label)
            {
                foundIndex = PDFInteger(i);
                ++foundCount;
            }
        }

        if (foundCount == 1)
        {
            return foundIndex;
        }
    }

    return newPageIndex < PDFInteger(oldLabels.size()) ? newPageIndex : -1;
}

QImage PDFRevisionOverlay::createInkImage(const QImage& image)
{
    if (image.isNull())
    {
        return QImage();
    }

    const QImage rgb = image.convertToFormat(QImage::Format_RGB32);
    QImage ink(rgb.size(), QImage::Format_Grayscale8);
    if (ink.isNull())
    {
        return QImage();
    }

    for (int y = 0; y < rgb.height(); ++y)
    {
        const QRgb* source = reinterpret_cast<const QRgb*>(rgb.constScanLine(y));
        uchar* target = ink.scanLine(y);
        for (int x = 0; x < rgb.width(); ++x)
        {
            target[x] = uchar(255 - qGray(source[x]));
        }
    }

    return ink;
}

QImage PDFRevisionOverlay::createTintedImage(const QImage& inkImage, QColor color, bool darkPaper)
{
    if (inkImage.isNull())
    {
        return QImage();
    }

    Q_ASSERT(inkImage.format() == QImage::Format_Grayscale8);

    // Color of each darkness of the ink, the paper (darkness 0) is white on the
    // light paper and black on the dark paper, the black ink has the color
    QRgb colors[256];
    const int paper = darkPaper ? 0 : 255;
    const int red = color.red();
    const int green = color.green();
    const int blue = color.blue();
    for (int i = 0; i < 256; ++i)
    {
        auto mix = [paper, i](int value) { return (paper * (255 - i) + value * i + 127) / 255; };
        colors[i] = qRgb(mix(red), mix(green), mix(blue));
    }

    QImage tinted(inkImage.size(), QImage::Format_RGB32);
    if (tinted.isNull())
    {
        return QImage();
    }

    for (int y = 0; y < inkImage.height(); ++y)
    {
        const uchar* source = inkImage.constScanLine(y);
        QRgb* target = reinterpret_cast<QRgb*>(tinted.scanLine(y));
        for (int x = 0; x < inkImage.width(); ++x)
        {
            target[x] = colors[source[x]];
        }
    }

    return tinted;
}

QTransform PDFRevisionOverlay::getPageToImageMatrix(const PDFDocument* document, PDFInteger pageIndex, QSize imageSize)
{
    const PDFPage* page = document ? document->getCatalog()->getPage(size_t(pageIndex)) : nullptr;
    if (!page)
    {
        return QTransform();
    }

    const QRectF cropBox = page->getCropBox().isValid() ? page->getCropBox() : page->getMediaBox();
    const PageRotation rotation = page->getPageRotation();
    const QRectF rotatedBox = PDFPage::getRotatedBox(cropBox, rotation);
    return PDFRenderer::createMediaBoxToDevicePointMatrix(rotatedBox, QRectF(QPointF(0.0, 0.0), QSizeF(imageSize)), rotation);
}

PDFReal PDFRevisionOverlay::getImageResolution(PDFReal viewResolution, QSizeF pageSizePoints, qint64 maximalPixelCount)
{
    static constexpr PDFReal levels[] = { 25.0, 50.0, 75.0, 100.0, 150.0, 200.0, 300.0, 400.0, 600.0 };

    PDFReal resolution = levels[std::size(levels) - 1];
    for (PDFReal level : levels)
    {
        if (level >= viewResolution * 0.95)
        {
            resolution = level;
            break;
        }
    }

    const PDFReal areaSquareInches = pageSizePoints.width() * pageSizePoints.height() / (72.0 * 72.0);
    if (areaSquareInches > 0.0 && maximalPixelCount > 0)
    {
        const PDFReal maximalResolution = std::sqrt(PDFReal(maximalPixelCount) / areaSquareInches);
        resolution = qMin(resolution, std::floor(maximalResolution));
    }

    return qMax(resolution, 10.0);
}

}   // namespace pdf
