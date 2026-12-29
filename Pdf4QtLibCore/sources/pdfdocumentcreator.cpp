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


#include "pdfdocumentcreator.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentmanipulator.h"
#include "pdfstreamfilters.h"

#include <QDir>
#include <QFile>
#include <QUrl>
#include <QImage>
#include <QProcess>
#include <QSettings>
#include <QFileInfo>
#include <QTransform>
#include <QImageReader>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QStandardPaths>

#include <deque>
#include <cmath>

namespace pdf
{

/// Helper functions of the creation of the documents
class PDFDocumentCreatorHelper
{
public:
    PDFDocumentCreatorHelper() = delete;

    /// Header of a JPEG file, which can be embedded without a new compression
    struct JpegInfo
    {
        bool valid = false;
        int width = 0;
        int height = 0;
        int components = 0;
        PDFReal dpiX = 0.0;
        PDFReal dpiY = 0.0;
    };

    static JpegInfo parseJpeg(const QByteArray& data);

    /// Image XObject of a decoded image (lossless, Flate)
    static PDFObjectReference createImageObject(PDFDocumentBuilder* builder, const QImage& image);

    /// Image XObject of the JPEG data (DCTDecode, data as they are)
    static PDFObjectReference createJpegObject(PDFDocumentBuilder* builder, const QByteArray& data, const JpegInfo& info);

    /// Adds a page with the image, \p imageToPage maps the unit square of the image onto the page
    static void addImagePage(PDFDocumentBuilder* builder, const QRectF& pageRect, PDFObjectReference image, const QTransform& imageToPage);

    static PDFObjectReference createStream(PDFDocumentBuilder* builder, PDFDictionaryBuilder dictionary, const QByteArray& data, bool compress);
    static PDFDictionaryBuilder createImageDictionary(int width, int height, const char* colorSpace, int bitsPerComponent);
    static QByteArray getSamples(const QImage& image, int bytesPerLine);
    static QString formatNumber(PDFReal value);

    /// Transformation of the image space of a PDF image (unit square, first row at the top)
    /// onto the rectangle on the page, the image is transformed by \p transformation (EXIF orientation)
    static QTransform getImageToPageTransform(const QRectF& imageRect, QImageIOHandler::Transformations transformation);

    /// Runs the program, waits for its end (cancellation and time limit)
    static PDFOperationResult runProcess(const QString& program, const QStringList& arguments, int timeoutSeconds, const PDFOperationControl* operationControl);

    static QString getPowerShellScript();
};

PDFDocumentCreatorHelper::JpegInfo PDFDocumentCreatorHelper::parseJpeg(const QByteArray& data)
{
    JpegInfo info;
    const int size = int(data.size());
    const unsigned char* bytes = reinterpret_cast<const unsigned char*>(data.constData());

    if (size < 4 || bytes[0] != 0xFF || bytes[1] != 0xD8)
    {
        return info;
    }

    bool hasFrame = false;
    int position = 2;
    while (position + 4 <= size)
    {
        if (bytes[position] != 0xFF)
        {
            return info;
        }

        // Fill bytes
        while (position < size && bytes[position] == 0xFF)
        {
            ++position;
        }

        if (position >= size)
        {
            return info;
        }

        const unsigned char marker = bytes[position++];
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD8))
        {
            continue;
        }

        if (marker == 0xD9 || marker == 0xDA)
        {
            // End of image or start of the scan, the frame must be already known
            break;
        }

        if (position + 2 > size)
        {
            return info;
        }

        const int length = (bytes[position] << 8) | bytes[position + 1];
        if (length < 2 || position + length > size)
        {
            return info;
        }

        const unsigned char* segment = bytes + position + 2;
        const int segmentLength = length - 2;

        switch (marker)
        {
            case 0xE0:
            {
                // JFIF: units, horizontal and vertical density
                if (segmentLength >= 12 && std::memcmp(segment, "JFIF\0", 5) == 0)
                {
                    const int units = segment[7];
                    const int densityX = (segment[8] << 8) | segment[9];
                    const int densityY = (segment[10] << 8) | segment[11];
                    if (densityX > 1 && densityY > 1 && (units == 1 || units == 2))
                    {
                        const PDFReal factor = units == 1 ? 1.0 : 2.54;
                        info.dpiX = densityX * factor;
                        info.dpiY = densityY * factor;
                    }
                }
                break;
            }

            case 0xC0:
            case 0xC1:
            case 0xC2:
            {
                // Baseline, extended sequential and progressive Huffman coded frames
                if (segmentLength < 6 || segment[0] != 8)
                {
                    return info;
                }

                info.height = (segment[1] << 8) | segment[2];
                info.width = (segment[3] << 8) | segment[4];
                info.components = segment[5];
                hasFrame = true;
                break;
            }

            case 0xC3:
            case 0xC5:
            case 0xC6:
            case 0xC7:
            case 0xC9:
            case 0xCA:
            case 0xCB:
            case 0xCD:
            case 0xCE:
            case 0xCF:
                // Lossless, hierarchical and arithmetic coded frames are decoded and compressed again
                return info;

            default:
                break;
        }

        position += length;
    }

    // CMYK files are decoded: viewers do not agree on the inversion of the CMYK data of Adobe
    info.valid = hasFrame && info.width > 0 && info.height > 0 && (info.components == 1 || info.components == 3);
    return info;
}

PDFObjectReference PDFDocumentCreatorHelper::createStream(PDFDocumentBuilder* builder, PDFDictionaryBuilder dictionary, const QByteArray& data, bool compress)
{
    QByteArray content = data;
    if (compress)
    {
        content = PDFFlateDecodeFilter::compress(data);
        dictionary.setEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createName("FlateDecode"));
    }

    return builder->addObject(PDFObject::createStream(PDFStream(std::move(dictionary), std::move(content))));
}

PDFDictionaryBuilder PDFDocumentCreatorHelper::createImageDictionary(int width, int height, const char* colorSpace, int bitsPerComponent)
{
    PDFDictionaryBuilder dictionary;
    dictionary.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
    dictionary.setEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Image"));
    dictionary.setEntry(PDFInplaceOrMemoryString("Width"), PDFObject::createInteger(width));
    dictionary.setEntry(PDFInplaceOrMemoryString("Height"), PDFObject::createInteger(height));
    dictionary.setEntry(PDFInplaceOrMemoryString("ColorSpace"), PDFObject::createName(colorSpace));
    dictionary.setEntry(PDFInplaceOrMemoryString("BitsPerComponent"), PDFObject::createInteger(bitsPerComponent));
    return dictionary;
}

QByteArray PDFDocumentCreatorHelper::getSamples(const QImage& image, int bytesPerLine)
{
    QByteArray samples;
    samples.reserve(qsizetype(bytesPerLine) * image.height());
    for (int y = 0; y < image.height(); ++y)
    {
        samples.append(reinterpret_cast<const char*>(image.constScanLine(y)), bytesPerLine);
    }
    return samples;
}

PDFObjectReference PDFDocumentCreatorHelper::createImageObject(PDFDocumentBuilder* builder, const QImage& image)
{
    const int width = image.width();
    const int height = image.height();

    // Bitonal images (fax and scanned TIFF files) keep one bit per pixel
    if (image.format() == QImage::Format_Mono || image.format() == QImage::Format_MonoLSB)
    {
        const QImage monoImage = image.convertToFormat(QImage::Format_Mono);
        const QList<QRgb> colorTable = monoImage.colorTable();

        // Images of two other colors, or with a transparent color, are written as color images below
        constexpr QRgb black = 0xFF000000;
        constexpr QRgb white = 0xFFFFFFFF;
        if (colorTable == QList<QRgb>({ black, white }) || colorTable == QList<QRgb>({ white, black }))
        {
            PDFDictionaryBuilder dictionary = createImageDictionary(width, height, "DeviceGray", 1);
            if (colorTable[0] == white)
            {
                // Bit 0 is white, the samples are inverted by the decode array
                PDFArrayBuilder decode;
                decode.appendItem(PDFObject::createInteger(1));
                decode.appendItem(PDFObject::createInteger(0));
                dictionary.setEntry(PDFInplaceOrMemoryString("Decode"), PDFObject::createArray(std::move(decode)));
            }
            return createStream(builder, std::move(dictionary), getSamples(monoImage, (width + 7) / 8), true);
        }
    }

    const bool hasAlpha = image.hasAlphaChannel();
    PDFDictionaryBuilder dictionary;
    QByteArray samples;

    if (!hasAlpha && image.isGrayscale())
    {
        const QImage grayImage = image.convertToFormat(QImage::Format_Grayscale8);
        dictionary = createImageDictionary(width, height, "DeviceGray", 8);
        samples = getSamples(grayImage, width);
    }
    else
    {
        const QImage rgbImage = image.convertToFormat(QImage::Format_RGB888);
        dictionary = createImageDictionary(width, height, "DeviceRGB", 8);
        samples = getSamples(rgbImage, width * 3);
    }

    if (hasAlpha)
    {
        const QImage alphaImage = image.convertToFormat(QImage::Format_ARGB32).convertToFormat(QImage::Format_Alpha8);
        const PDFObjectReference softMask = createStream(builder, createImageDictionary(width, height, "DeviceGray", 8), getSamples(alphaImage, width), true);
        dictionary.setEntry(PDFInplaceOrMemoryString("SMask"), PDFObject::createReference(softMask));
    }

    return createStream(builder, std::move(dictionary), samples, true);
}

PDFObjectReference PDFDocumentCreatorHelper::createJpegObject(PDFDocumentBuilder* builder, const QByteArray& data, const JpegInfo& info)
{
    PDFDictionaryBuilder dictionary = createImageDictionary(info.width, info.height, info.components == 1 ? "DeviceGray" : "DeviceRGB", 8);
    dictionary.setEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createName("DCTDecode"));
    return createStream(builder, std::move(dictionary), data, false);
}

QString PDFDocumentCreatorHelper::formatNumber(PDFReal value)
{
    if (std::abs(value) < 1e-9)
    {
        return QStringLiteral("0");
    }

    QString text = QString::number(value, 'f', 4);
    while (text.endsWith(QChar('0')))
    {
        text.chop(1);
    }
    if (text.endsWith(QChar('.')))
    {
        text.chop(1);
    }
    return text;
}

QTransform PDFDocumentCreatorHelper::getImageToPageTransform(const QRectF& imageRect, QImageIOHandler::Transformations transformation)
{
    // Image space of PDF (a, b) -> normalized image coordinates (u, v), v going down
    QTransform matrix(1.0, 0.0, 0.0, -1.0, 0.0, 1.0);

    // Qt applies the mirroring and the flipping first, then the rotation by 90 degrees clockwise
    if (transformation.testFlag(QImageIOHandler::TransformationMirror))
    {
        matrix = matrix * QTransform(-1.0, 0.0, 0.0, 1.0, 1.0, 0.0);
    }
    if (transformation.testFlag(QImageIOHandler::TransformationFlip))
    {
        matrix = matrix * QTransform(1.0, 0.0, 0.0, -1.0, 0.0, 1.0);
    }
    if (transformation.testFlag(QImageIOHandler::TransformationRotate90))
    {
        // (u, v) -> (1 - v, u)
        matrix = matrix * QTransform(0.0, 1.0, -1.0, 0.0, 1.0, 0.0);
    }

    // Normalized displayed image (v going down) -> page (y going up)
    matrix = matrix * QTransform(imageRect.width(), 0.0, 0.0, -imageRect.height(), imageRect.left(), imageRect.top() + imageRect.height());
    return matrix;
}

void PDFDocumentCreatorHelper::addImagePage(PDFDocumentBuilder* builder, const QRectF& pageRect, PDFObjectReference image, const QTransform& imageToPage)
{
    const PDFObjectReference page = builder->appendPage(pageRect);

    const QString content = QStringLiteral("q %1 %2 %3 %4 %5 %6 cm /Im0 Do Q\n").arg(formatNumber(imageToPage.m11()), formatNumber(imageToPage.m12()),
                                                                                  formatNumber(imageToPage.m21()), formatNumber(imageToPage.m22()),
                                                                                  formatNumber(imageToPage.dx()), formatNumber(imageToPage.dy()));
    const PDFObjectReference contentStream = createStream(builder, PDFDictionaryBuilder(), content.toLatin1(), true);

    PDFDictionaryBuilder xobjects;
    xobjects.setEntry(PDFInplaceOrMemoryString("Im0"), PDFObject::createReference(image));

    PDFDictionaryBuilder resources;
    resources.setEntry(PDFInplaceOrMemoryString("XObject"), PDFObject::createDictionary(std::move(xobjects)));

    PDFDictionaryBuilder pageDictionary;
    pageDictionary.setEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createReference(contentStream));
    pageDictionary.setEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createDictionary(std::move(resources)));
    builder->mergeTo(page, PDFObject::createDictionary(std::move(pageDictionary)));
}

PDFOperationResult PDFDocumentCreatorHelper::runProcess(const QString& program, const QStringList& arguments, int timeoutSeconds, const PDFOperationControl* operationControl)
{
    QProcess process;
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.start(program, arguments, QIODevice::ReadOnly);
    if (!process.waitForStarted(30000))
    {
        return PDFDocumentCreator::tr("The program '%1' cannot be started. %2").arg(QDir::toNativeSeparators(program), process.errorString());
    }
    process.closeWriteChannel();

    QElapsedTimer timer;
    timer.start();
    while (!process.waitForFinished(250))
    {
        if (process.state() == QProcess::NotRunning)
        {
            break;
        }

        if (operationControl && operationControl->isOperationCancelled())
        {
            process.kill();
            process.waitForFinished(5000);
            return PDFDocumentCreator::tr("The conversion was cancelled.");
        }

        if (timeoutSeconds > 0 && timer.elapsed() > qint64(timeoutSeconds) * 1000)
        {
            process.kill();
            process.waitForFinished(5000);
            return PDFDocumentCreator::tr("The conversion did not finish in %1 seconds.").arg(timeoutSeconds);
        }
    }

    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
    {
        QString message = QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
        if (message.isEmpty())
        {
            message = QString::fromLocal8Bit(process.readAllStandardOutput()).trimmed();
        }
        if (message.isEmpty())
        {
            message = PDFDocumentCreator::tr("The program ended with the code %1.").arg(process.exitCode());
        }
        return message;
    }

    return true;
}

QString PDFDocumentCreatorHelper::getPowerShellScript()
{
    // Automation of the installed Microsoft Office. Word and Excel get their own hidden
    // instance, PowerPoint is a single instance application - the application is closed
    // only, if it has no other open document (documents of the user are never closed).
    // Macros are disabled, the files are opened read only, a dummy password makes
    // protected files fail instead of waiting for the password.
    return QStringLiteral(R"PS(param([string]$InputFile, [string]$OutputFile, [string]$Kind)
$ErrorActionPreference = 'Stop'
$app = $null
$missing = [Type]::Missing
$password = 'pdf4qt-no-password'
try {
    switch ($Kind) {
        'word' {
            $app = New-Object -ComObject Word.Application
            $app.Visible = $false
            $app.DisplayAlerts = 0
            $app.AutomationSecurity = 3
            $doc = $app.Documents.Open($InputFile, $false, $true, $false, $password)
            try { $doc.ExportAsFixedFormat($OutputFile, 17, $false, 0, 0, 1, 1, 0, $true, $true, 1) } finally { $doc.Close(0) }
        }
        'excel' {
            $app = New-Object -ComObject Excel.Application
            $app.Visible = $false
            $app.DisplayAlerts = $false
            $app.AutomationSecurity = 3
            $book = $app.Workbooks.Open($InputFile, 0, $true, $missing, $password)
            try { $book.ExportAsFixedFormat(0, $OutputFile, 0, $true, $false) } finally { $book.Close($false) }
        }
        'powerpoint' {
            $app = New-Object -ComObject PowerPoint.Application
            $app.AutomationSecurity = 3
            $presentation = $app.Presentations.Open($InputFile, -1, 0, 0)
            try { $presentation.SaveAs($OutputFile, 32) } finally { $presentation.Close() }
        }
        default { throw "Unknown kind $Kind" }
    }
    exit 0
}
catch {
    [Console]::Error.WriteLine($_.Exception.Message)
    exit 1
}
finally {
    if ($app -ne $null) {
        try {
            $open = 0
            switch ($Kind) {
                'word' { $open = $app.Documents.Count }
                'excel' { $open = $app.Workbooks.Count }
                'powerpoint' { $open = $app.Presentations.Count }
            }
            if ($open -eq 0) { $app.Quit() }
        } catch { }
        [System.Runtime.InteropServices.Marshal]::ReleaseComObject($app) | Out-Null
    }
}
)PS");
}

// PDFDocumentCreatorSettings

QSizeF PDFDocumentCreatorSettings::getPaperSize(PageSize pageSize)
{
    constexpr PDFReal inch = 72.0;
    constexpr PDFReal mm = 72.0 / 25.4;

    switch (pageSize)
    {
        case PageSize::Letter:
            return QSizeF(8.5 * inch, 11.0 * inch);
        case PageSize::Legal:
            return QSizeF(8.5 * inch, 14.0 * inch);
        case PageSize::Tabloid:
            return QSizeF(11.0 * inch, 17.0 * inch);
        case PageSize::A4:
            return QSizeF(210.0 * mm, 297.0 * mm);
        case PageSize::A3:
            return QSizeF(297.0 * mm, 420.0 * mm);
        case PageSize::ArchD:
            return QSizeF(24.0 * inch, 36.0 * inch);
        default:
            return QSizeF();
    }
}

QString PDFDocumentCreatorSettings::getPageSizeName(PageSize pageSize)
{
    switch (pageSize)
    {
        case PageSize::FitImage:
            return PDFDocumentCreator::tr("Same as the image");
        case PageSize::Letter:
            return PDFDocumentCreator::tr("Letter (8.5 x 11 in)");
        case PageSize::Legal:
            return PDFDocumentCreator::tr("Legal (8.5 x 14 in)");
        case PageSize::Tabloid:
            return PDFDocumentCreator::tr("Tabloid (11 x 17 in)");
        case PageSize::A4:
            return PDFDocumentCreator::tr("A4 (210 x 297 mm)");
        case PageSize::A3:
            return PDFDocumentCreator::tr("A3 (297 x 420 mm)");
        case PageSize::ArchD:
            return PDFDocumentCreator::tr("ARCH D (24 x 36 in)");
        default:
            return QString();
    }
}

QString PDFDocumentCreatorSettings::getPageSizeId(PageSize pageSize)
{
    switch (pageSize)
    {
        case PageSize::FitImage:
            return QStringLiteral("image");
        case PageSize::Letter:
            return QStringLiteral("letter");
        case PageSize::Legal:
            return QStringLiteral("legal");
        case PageSize::Tabloid:
            return QStringLiteral("tabloid");
        case PageSize::A4:
            return QStringLiteral("a4");
        case PageSize::A3:
            return QStringLiteral("a3");
        case PageSize::ArchD:
            return QStringLiteral("archd");
        default:
            return QString();
    }
}

QJsonObject PDFDocumentCreatorSettings::toJson() const
{
    QJsonObject object;
    object[QStringLiteral("pageSize")] = getPageSizeId(pageSize);

    switch (orientation)
    {
        case Orientation::Automatic:
            object[QStringLiteral("orientation")] = QStringLiteral("auto");
            break;
        case Orientation::Portrait:
            object[QStringLiteral("orientation")] = QStringLiteral("portrait");
            break;
        case Orientation::Landscape:
            object[QStringLiteral("orientation")] = QStringLiteral("landscape");
            break;
    }

    object[QStringLiteral("placement")] = placement == ImagePlacement::Fit ? QStringLiteral("fit") : QStringLiteral("shrink");
    object[QStringLiteral("marginMM")] = marginMM;
    object[QStringLiteral("bookmarkEachFile")] = bookmarkEachFile;

    switch (officeConverter)
    {
        case OfficeConverter::Automatic:
            object[QStringLiteral("officeConverter")] = QStringLiteral("auto");
            break;
        case OfficeConverter::MicrosoftOffice:
            object[QStringLiteral("officeConverter")] = QStringLiteral("msoffice");
            break;
        case OfficeConverter::LibreOffice:
            object[QStringLiteral("officeConverter")] = QStringLiteral("libreoffice");
            break;
    }

    object[QStringLiteral("officeTimeoutSeconds")] = officeTimeoutSeconds;
    object[QStringLiteral("cadScale")] = cad.scale;
    object[QStringLiteral("cadPaperWidth")] = cad.paperSize.isValid() ? cad.paperSize.width() / 72.0 : 0.0;
    object[QStringLiteral("cadPaperHeight")] = cad.paperSize.isValid() ? cad.paperSize.height() / 72.0 : 0.0;
    object[QStringLiteral("cadUnit")] = int(cad.unit);
    object[QStringLiteral("cadLayouts")] = cad.layouts;
    return object;
}

PDFDocumentCreatorSettings PDFDocumentCreatorSettings::fromJson(const QJsonObject& object)
{
    PDFDocumentCreatorSettings settings;

    const QString pageSizeId = object.value(QStringLiteral("pageSize")).toString();
    for (int i = 0; i < int(PageSize::PageSizeCount); ++i)
    {
        if (getPageSizeId(PageSize(i)) == pageSizeId)
        {
            settings.pageSize = PageSize(i);
        }
    }

    const QString orientation = object.value(QStringLiteral("orientation")).toString();
    if (orientation == QLatin1String("portrait"))
    {
        settings.orientation = Orientation::Portrait;
    }
    else if (orientation == QLatin1String("landscape"))
    {
        settings.orientation = Orientation::Landscape;
    }

    if (object.value(QStringLiteral("placement")).toString() == QLatin1String("shrink"))
    {
        settings.placement = ImagePlacement::ShrinkOnly;
    }

    settings.marginMM = qBound(0.0, object.value(QStringLiteral("marginMM")).toDouble(settings.marginMM), 100.0);
    settings.bookmarkEachFile = object.value(QStringLiteral("bookmarkEachFile")).toBool(settings.bookmarkEachFile);

    const QString converter = object.value(QStringLiteral("officeConverter")).toString();
    if (converter == QLatin1String("msoffice"))
    {
        settings.officeConverter = OfficeConverter::MicrosoftOffice;
    }
    else if (converter == QLatin1String("libreoffice"))
    {
        settings.officeConverter = OfficeConverter::LibreOffice;
    }

    settings.officeTimeoutSeconds = qBound(10, object.value(QStringLiteral("officeTimeoutSeconds")).toInt(settings.officeTimeoutSeconds), 3600);

    settings.cad.scale = object.value(QStringLiteral("cadScale")).toString(settings.cad.scale);
    if (object.contains(QStringLiteral("cadPaperWidth")))
    {
        const PDFReal width = object.value(QStringLiteral("cadPaperWidth")).toDouble();
        const PDFReal height = object.value(QStringLiteral("cadPaperHeight")).toDouble();
        settings.cad.paperSize = width > 0.0 && height > 0.0 ? QSizeF(qMin(width, 200.0) * 72.0, qMin(height, 200.0) * 72.0) : QSizeF();
    }
    settings.cad.unit = PDFCadUnit(qBound(0, object.value(QStringLiteral("cadUnit")).toInt(int(settings.cad.unit)), int(PDFCadUnit::Meters)));
    settings.cad.layouts = object.value(QStringLiteral("cadLayouts")).toBool(settings.cad.layouts);
    return settings;
}

// PDFDocumentCreator

PDFDocumentCreator::PDFDocumentCreator(PDFDocumentCreatorSettings settings) :
    m_settings(std::move(settings))
{

}

QStringList PDFDocumentCreator::getImageExtensions()
{
    static const QStringList candidates = { "jpg", "jpeg", "jpe", "jfif", "png", "tif", "tiff", "bmp", "gif", "webp" };
    const QList<QByteArray> formats = QImageReader::supportedImageFormats();

    QStringList extensions;
    for (const QString& extension : candidates)
    {
        if (formats.contains(extension.toLatin1()) || ((extension == QLatin1String("jpe") || extension == QLatin1String("jfif")) && formats.contains("jpeg")))
        {
            extensions << extension;
        }
    }
    return extensions;
}

QStringList PDFDocumentCreator::getCadExtensions()
{
    return { "dxf", "dwg" };
}

PDFOperationResult PDFDocumentCreator::createCadDocument(const QString& fileName, PDFDocument* document, QStringList* warnings, const PDFOperationControl* operationControl) const
{
    QString dxfFileName = fileName;
    QTemporaryDir temporaryDirectory;

    if (QFileInfo(fileName).suffix().compare(QLatin1String("dwg"), Qt::CaseInsensitive) == 0)
    {
        // DWG drawings are converted into DXF by the ODA File Converter
        const QString converter = PDFCadImport::findDwgConverter();
        if (converter.isEmpty())
        {
            return tr("The drawing '%1' can't be opened. %2 Alternatively, save the drawing as a DXF file in the CAD program.").arg(QDir::toNativeSeparators(fileName), PDFCadImport::getDwgConverterDescription());
        }
        if (!temporaryDirectory.isValid())
        {
            return tr("A temporary directory for the conversion can't be created.");
        }

        const QString inputDirectory = temporaryDirectory.filePath(QStringLiteral("in"));
        const QString outputDirectory = temporaryDirectory.filePath(QStringLiteral("out"));
        QDir().mkpath(inputDirectory);
        QDir().mkpath(outputDirectory);
        const QString copiedFile = QDir(inputDirectory).filePath(QStringLiteral("drawing.dwg"));
        if (!QFile::copy(fileName, copiedFile))
        {
            return tr("The drawing '%1' can't be read.").arg(QDir::toNativeSeparators(fileName));
        }

        const PDFOperationResult conversion = PDFDocumentCreatorHelper::runProcess(converter,
                                                                                  { QDir::toNativeSeparators(inputDirectory), QDir::toNativeSeparators(outputDirectory),
                                                                                    QStringLiteral("ACAD2018"), QStringLiteral("DXF"), QStringLiteral("0"), QStringLiteral("1"),
                                                                                    QStringLiteral("drawing.dwg") },
                                                                                  m_settings.officeTimeoutSeconds, operationControl);
        if (!conversion)
        {
            return tr("The drawing '%1' can't be converted. %2").arg(QDir::toNativeSeparators(fileName), conversion.getErrorMessage());
        }

        dxfFileName = QDir(outputDirectory).filePath(QStringLiteral("drawing.dxf"));
        if (!QFileInfo::exists(dxfFileName))
        {
            return tr("The ODA File Converter did not convert the drawing '%1'.").arg(QDir::toNativeSeparators(fileName));
        }
    }

    QFile file(dxfFileName);
    if (!file.open(QFile::ReadOnly))
    {
        return tr("The file '%1' cannot be opened. %2").arg(QDir::toNativeSeparators(fileName), file.errorString());
    }
    const QByteArray data = file.readAll();
    file.close();

    const PDFOperationResult result = PDFCadImport::importDxf(data, QFileInfo(fileName).completeBaseName(), m_settings.cad, document, warnings, operationControl);
    if (!result)
    {
        return tr("The drawing '%1' can't be opened. %2").arg(QDir::toNativeSeparators(fileName), result.getErrorMessage());
    }
    return true;
}

QStringList PDFDocumentCreator::getOfficeExtensions()
{
    return { "doc", "docx", "docm", "dot", "dotx", "rtf", "odt",
             "xls", "xlsx", "xlsm", "xlsb", "csv", "ods",
             "ppt", "pptx", "pptm", "pps", "ppsx", "odp" };
}

PDFDocumentCreator::FileKind PDFDocumentCreator::getFileKind(const QString& fileName)
{
    const QString extension = QFileInfo(fileName).suffix().toLower();
    if (extension == QLatin1String("pdf"))
    {
        return FileKind::Pdf;
    }

    if (getImageExtensions().contains(extension))
    {
        return FileKind::Image;
    }

    if (getCadExtensions().contains(extension))
    {
        return FileKind::Cad;
    }

    static const QStringList wordExtensions = { "doc", "docx", "docm", "dot", "dotx", "rtf", "odt" };
    static const QStringList excelExtensions = { "xls", "xlsx", "xlsm", "xlsb", "csv", "ods" };
    static const QStringList powerPointExtensions = { "ppt", "pptx", "pptm", "pps", "ppsx", "odp" };

    if (wordExtensions.contains(extension))
    {
        return FileKind::Word;
    }
    if (excelExtensions.contains(extension))
    {
        return FileKind::Excel;
    }
    if (powerPointExtensions.contains(extension))
    {
        return FileKind::PowerPoint;
    }

    return FileKind::Unsupported;
}

bool PDFDocumentCreator::isConvertibleFile(const QString& fileName)
{
    const FileKind kind = getFileKind(fileName);
    return kind != FileKind::Unsupported && kind != FileKind::Pdf;
}

bool PDFDocumentCreator::isSupportedFile(const QString& fileName)
{
    return getFileKind(fileName) != FileKind::Unsupported;
}

QString PDFDocumentCreator::getFileDialogFilter(bool includePdf)
{
    auto patterns = [](const QStringList& extensions)
    {
        QStringList result;
        for (const QString& extension : extensions)
        {
            result << QStringLiteral("*.") + extension;
        }
        return result.join(QChar(' '));
    };

    const QStringList images = getImageExtensions();
    const QStringList office = getOfficeExtensions();
    const QStringList cad = getCadExtensions();

    QStringList all = images + office + cad;
    if (includePdf)
    {
        all.prepend(QStringLiteral("pdf"));
    }

    QStringList filters;
    filters << tr("All supported files (%1)").arg(patterns(all));
    if (includePdf)
    {
        filters << tr("PDF documents (*.pdf)");
    }
    filters << tr("Images (%1)").arg(patterns(images));
    filters << tr("Office files (%1)").arg(patterns(office));
    filters << tr("CAD drawings (%1)").arg(patterns(cad));
    filters << tr("All files (*.*)");
    return filters.join(QStringLiteral(";;"));
}

bool PDFDocumentCreator::isMicrosoftOfficeAvailable(FileKind kind)
{
#ifdef Q_OS_WIN
    QString progId;
    switch (kind)
    {
        case FileKind::Word:
            progId = QStringLiteral("Word.Application");
            break;
        case FileKind::Excel:
            progId = QStringLiteral("Excel.Application");
            break;
        case FileKind::PowerPoint:
            progId = QStringLiteral("PowerPoint.Application");
            break;
        default:
            return false;
    }

    QSettings settings(QStringLiteral("HKEY_CLASSES_ROOT\\") + progId, QSettings::NativeFormat);
    return settings.childGroups().contains(QStringLiteral("CLSID"), Qt::CaseInsensitive);
#else
    Q_UNUSED(kind);
    return false;
#endif
}

QString PDFDocumentCreator::findLibreOffice()
{
    const QString environment = qEnvironmentVariable("PDF4QT_LIBREOFFICE");
    if (!environment.isEmpty())
    {
        return QFileInfo(environment).isExecutable() ? environment : QString();
    }

    for (const QString& name : { QStringLiteral("soffice"), QStringLiteral("libreoffice") })
    {
        const QString path = QStandardPaths::findExecutable(name);
        if (!path.isEmpty())
        {
            return path;
        }
    }

    QStringList candidates;
#if defined(Q_OS_WIN)
    for (const char* variable : { "ProgramFiles", "ProgramW6432", "ProgramFiles(x86)" })
    {
        const QString directory = qEnvironmentVariable(variable);
        if (!directory.isEmpty())
        {
            candidates << QDir(directory).absoluteFilePath(QStringLiteral("LibreOffice/program/soffice.exe"));
        }
    }
#elif defined(Q_OS_MACOS)
    candidates << QStringLiteral("/Applications/LibreOffice.app/Contents/MacOS/soffice");
#else
    candidates << QStringLiteral("/usr/lib/libreoffice/program/soffice") << QStringLiteral("/usr/lib64/libreoffice/program/soffice") << QStringLiteral("/snap/bin/libreoffice");
    const QStringList optDirectories = QDir(QStringLiteral("/opt")).entryList(QStringList(QStringLiteral("libreoffice*")), QDir::Dirs, QDir::Name | QDir::Reversed);
    for (const QString& directory : optDirectories)
    {
        candidates << QStringLiteral("/opt/%1/program/soffice").arg(directory);
    }
#endif

    for (const QString& candidate : candidates)
    {
        if (QFileInfo(candidate).isExecutable())
        {
            return candidate;
        }
    }

    return QString();
}

QString PDFDocumentCreator::getOfficeConverterDescription()
{
    const bool hasMicrosoftOffice = isMicrosoftOfficeAvailable(FileKind::Word) || isMicrosoftOfficeAvailable(FileKind::Excel) || isMicrosoftOfficeAvailable(FileKind::PowerPoint);
    const QString libreOffice = findLibreOffice();

    if (hasMicrosoftOffice && !libreOffice.isEmpty())
    {
        return tr("Office files are converted by Microsoft Office (LibreOffice is used for OpenDocument files).");
    }
    if (hasMicrosoftOffice)
    {
        return tr("Office files are converted by Microsoft Office.");
    }
    if (!libreOffice.isEmpty())
    {
        return tr("Office files are converted by LibreOffice (%1).").arg(QDir::toNativeSeparators(libreOffice));
    }

    return tr("To convert Word, Excel and PowerPoint files, install Microsoft Office or the free LibreOffice (www.libreoffice.org).");
}

void PDFDocumentCreator::layoutImage(const PDFDocumentCreatorSettings& settings, QSizeF imageSize, QRectF* pageRect, QRectF* imageRect)
{
    constexpr PDFReal maximalPageSize = 14400.0; // 200 inches, the limit of the page size without UserUnit
    constexpr PDFReal minimalPageSize = 3.0;

    const PDFReal margin = qMax(settings.marginMM, 0.0) * 72.0 / 25.4;
    QSizeF paper = PDFDocumentCreatorSettings::getPaperSize(settings.pageSize);

    if (!paper.isValid())
    {
        // Page of the size of the image
        QSizeF size = imageSize;
        const PDFReal largestSide = qMax(size.width(), size.height()) + 2.0 * margin;
        if (largestSide > maximalPageSize)
        {
            size *= (maximalPageSize - 2.0 * margin) / qMax(size.width(), size.height());
        }

        size.setWidth(qMax(size.width(), minimalPageSize));
        size.setHeight(qMax(size.height(), minimalPageSize));
        *pageRect = QRectF(0.0, 0.0, size.width() + 2.0 * margin, size.height() + 2.0 * margin);
        *imageRect = QRectF(margin, margin, size.width(), size.height());
        return;
    }

    bool landscape = false;
    switch (settings.orientation)
    {
        case PDFDocumentCreatorSettings::Orientation::Automatic:
            landscape = imageSize.width() > imageSize.height();
            break;
        case PDFDocumentCreatorSettings::Orientation::Portrait:
            landscape = false;
            break;
        case PDFDocumentCreatorSettings::Orientation::Landscape:
            landscape = true;
            break;
    }

    if (landscape)
    {
        paper.transpose();
    }

    *pageRect = QRectF(QPointF(0.0, 0.0), paper);

    QRectF contentRect = pageRect->adjusted(margin, margin, -margin, -margin);
    if (!contentRect.isValid() || contentRect.width() < minimalPageSize || contentRect.height() < minimalPageSize)
    {
        contentRect = *pageRect;
    }

    PDFReal scale = qMin(contentRect.width() / imageSize.width(), contentRect.height() / imageSize.height());
    if (settings.placement == PDFDocumentCreatorSettings::ImagePlacement::ShrinkOnly)
    {
        scale = qMin(scale, 1.0);
    }

    const QSizeF size = imageSize * scale;
    *imageRect = QRectF(contentRect.center() - QPointF(size.width() * 0.5, size.height() * 0.5), size);
}

void PDFDocumentCreator::raiseImageAllocationLimit()
{
    // 36 x 48 in at 600 DPI needs 2.4 GB. Zero means no limit.
    constexpr int limitMB = 4096;
    const int currentLimitMB = QImageReader::allocationLimit();
    if (currentLimitMB > 0 && currentLimitMB < limitMB)
    {
        QImageReader::setAllocationLimit(limitMB);
    }
}

PDFOperationResult PDFDocumentCreator::createImageDocument(const QString& fileName, PDFDocument* document, QStringList* warnings) const
{
    constexpr PDFReal defaultDpi = 150.0;

    try
    {
        PDFDocumentBuilder builder;
        int pageCount = 0;

        QFile file(fileName);
        if (!file.open(QFile::ReadOnly))
        {
            return tr("The file '%1' cannot be opened. %2").arg(QDir::toNativeSeparators(fileName), file.errorString());
        }

        const QByteArray data = file.readAll();
        file.close();

        // JPEG files are embedded as they are, the EXIF orientation is applied by the page content
        const PDFDocumentCreatorHelper::JpegInfo jpegInfo = PDFDocumentCreatorHelper::parseJpeg(data);
        if (jpegInfo.valid)
        {
            QImageReader reader(fileName);
            const QImageIOHandler::Transformations transformation = reader.transformation();

            const PDFReal dpiX = jpegInfo.dpiX > 0.0 ? jpegInfo.dpiX : defaultDpi;
            const PDFReal dpiY = jpegInfo.dpiY > 0.0 ? jpegInfo.dpiY : defaultDpi;
            QSizeF imageSize(jpegInfo.width * 72.0 / dpiX, jpegInfo.height * 72.0 / dpiY);
            if (transformation.testFlag(QImageIOHandler::TransformationRotate90))
            {
                imageSize.transpose();
            }

            QRectF pageRect;
            QRectF imageRect;
            layoutImage(m_settings, imageSize, &pageRect, &imageRect);

            const PDFObjectReference image = PDFDocumentCreatorHelper::createJpegObject(&builder, data, jpegInfo);
            PDFDocumentCreatorHelper::addImagePage(&builder, pageRect, image, PDFDocumentCreatorHelper::getImageToPageTransform(imageRect, transformation));
            ++pageCount;
        }
        else
        {
            raiseImageAllocationLimit();
            QImageReader reader(fileName);
            reader.setAutoTransform(true);

            if (!reader.canRead())
            {
                return tr("The file '%1' is not an image, which can be read. %2").arg(QDir::toNativeSeparators(fileName), reader.errorString());
            }

            // Every page of a TIFF file, only the first frame of an animation
            const bool isMultiPage = reader.format() == "tiff" && reader.imageCount() > 1;
            const int imageCount = isMultiPage ? reader.imageCount() : 1;
            QStringList unreadablePages;

            for (int i = 0; i < imageCount; ++i)
            {
                if (i > 0 && !reader.jumpToImage(i))
                {
                    unreadablePages << QString::number(i + 1);
                    continue;
                }

                const QImage image = reader.read();
                if (image.isNull())
                {
                    if (i == 0)
                    {
                        return tr("The image '%1' cannot be read. %2").arg(QDir::toNativeSeparators(fileName), reader.errorString());
                    }
                    // The reader can't go on after a failure, the file is opened again for the next pages
                    unreadablePages << QString::number(i + 1);
                    reader.setFileName(fileName);
                    continue;
                }

                const PDFReal dpiX = image.dotsPerMeterX() > 0 ? image.dotsPerMeterX() * 0.0254 : defaultDpi;
                const PDFReal dpiY = image.dotsPerMeterY() > 0 ? image.dotsPerMeterY() * 0.0254 : defaultDpi;
                const QSizeF imageSize(image.width() * 72.0 / dpiX, image.height() * 72.0 / dpiY);

                QRectF pageRect;
                QRectF imageRect;
                layoutImage(m_settings, imageSize, &pageRect, &imageRect);

                const PDFObjectReference imageReference = PDFDocumentCreatorHelper::createImageObject(&builder, image);
                PDFDocumentCreatorHelper::addImagePage(&builder, pageRect, imageReference, PDFDocumentCreatorHelper::getImageToPageTransform(imageRect, QImageIOHandler::TransformationNone));
                ++pageCount;
            }

            if (!unreadablePages.isEmpty() && warnings)
            {
                *warnings << tr("Pages of the image '%1', which cannot be read and are missing in the document: %2.").arg(QDir::toNativeSeparators(fileName), unreadablePages.join(QStringLiteral(", ")));
            }
        }

        if (pageCount == 0)
        {
            return tr("The image '%1' has no pages.").arg(QDir::toNativeSeparators(fileName));
        }

        builder.setDocumentTitle(QFileInfo(fileName).completeBaseName());
        *document = builder.build();
        return true;
    }
    catch (const PDFException& exception)
    {
        return exception.getMessage();
    }
}

PDFOperationResult PDFDocumentCreator::convertByMicrosoftOffice(const QString& fileName, FileKind kind, const QString& outputFile, const PDFOperationControl* operationControl) const
{
    QString kindName;
    switch (kind)
    {
        case FileKind::Word:
            kindName = QStringLiteral("word");
            break;
        case FileKind::Excel:
            kindName = QStringLiteral("excel");
            break;
        case FileKind::PowerPoint:
            kindName = QStringLiteral("powerpoint");
            break;
        default:
            return tr("The file is not an Office file.");
    }

    const QString scriptFile = QFileInfo(outputFile).absoluteDir().absoluteFilePath(QStringLiteral("pdf4qt-convert.ps1"));
    QFile script(scriptFile);
    if (!script.open(QFile::WriteOnly | QFile::Truncate))
    {
        return tr("The conversion script cannot be written. %1").arg(script.errorString());
    }
    script.write("\xEF\xBB\xBF");
    script.write(PDFDocumentCreatorHelper::getPowerShellScript().toUtf8());
    script.close();

    const QStringList arguments = { QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
                                    QStringLiteral("-File"), QDir::toNativeSeparators(scriptFile),
                                    QStringLiteral("-InputFile"), QDir::toNativeSeparators(fileName),
                                    QStringLiteral("-OutputFile"), QDir::toNativeSeparators(outputFile),
                                    QStringLiteral("-Kind"), kindName };
    return PDFDocumentCreatorHelper::runProcess(QStringLiteral("powershell.exe"), arguments, m_settings.officeTimeoutSeconds, operationControl);
}

PDFOperationResult PDFDocumentCreator::convertByLibreOffice(const QString& fileName, const QString& outputDirectory, const PDFOperationControl* operationControl) const
{
    const QString program = findLibreOffice();
    if (program.isEmpty())
    {
        return tr("LibreOffice was not found.");
    }

    // Own profile, so a running LibreOffice of the user does not take over the conversion. The URL must be
    // encoded: LibreOffice waits forever on a profile path with spaces (temporary directory "PDF4QT Editor-...")
    const QString profile = QUrl::fromLocalFile(QDir(outputDirectory).absoluteFilePath(QStringLiteral("profile"))).toString(QUrl::FullyEncoded);
    const QStringList arguments = { QStringLiteral("-env:UserInstallation=") + profile,
                                    QStringLiteral("--headless"), QStringLiteral("--norestore"), QStringLiteral("--nologo"),
                                    QStringLiteral("--nolockcheck"), QStringLiteral("--nodefault"),
                                    QStringLiteral("--convert-to"), QStringLiteral("pdf"),
                                    QStringLiteral("--outdir"), QDir::toNativeSeparators(outputDirectory),
                                    QDir::toNativeSeparators(fileName) };
    return PDFDocumentCreatorHelper::runProcess(program, arguments, m_settings.officeTimeoutSeconds, operationControl);
}

PDFOperationResult PDFDocumentCreator::createOfficeDocument(const QString& fileName, PDFDocument* document, const PDFOperationControl* operationControl) const
{
    const FileKind kind = getFileKind(fileName);
    if (kind != FileKind::Word && kind != FileKind::Excel && kind != FileKind::PowerPoint)
    {
        return tr("The file '%1' is not an Office file.").arg(QDir::toNativeSeparators(fileName));
    }

    if (!QFileInfo(fileName).isReadable())
    {
        return tr("The file '%1' cannot be read.").arg(QDir::toNativeSeparators(fileName));
    }

    const QString extension = QFileInfo(fileName).suffix().toLower();
    const bool isOpenDocument = extension.startsWith(QLatin1String("od"));
    const bool hasMicrosoftOffice = isMicrosoftOfficeAvailable(kind);
    const bool hasLibreOffice = !findLibreOffice().isEmpty();

    bool useMicrosoftOffice = false;
    switch (m_settings.officeConverter)
    {
        case PDFDocumentCreatorSettings::OfficeConverter::Automatic:
            useMicrosoftOffice = hasMicrosoftOffice && !(isOpenDocument && hasLibreOffice);
            if (!hasMicrosoftOffice && !hasLibreOffice)
            {
                return tr("The file '%1' cannot be converted. Install Microsoft Office or the free LibreOffice (www.libreoffice.org) to convert Word, Excel and PowerPoint files.").arg(QDir::toNativeSeparators(fileName));
            }
            break;

        case PDFDocumentCreatorSettings::OfficeConverter::MicrosoftOffice:
            if (!hasMicrosoftOffice)
            {
                return tr("Microsoft Office is not installed, the file '%1' cannot be converted.").arg(QDir::toNativeSeparators(fileName));
            }
            useMicrosoftOffice = true;
            break;

        case PDFDocumentCreatorSettings::OfficeConverter::LibreOffice:
            if (!hasLibreOffice)
            {
                return tr("LibreOffice is not installed, the file '%1' cannot be converted.").arg(QDir::toNativeSeparators(fileName));
            }
            break;
    }

    QTemporaryDir temporaryDirectory;
    if (!temporaryDirectory.isValid())
    {
        return tr("A temporary folder cannot be created. %1").arg(temporaryDirectory.errorString());
    }

    // The converters work with a copy of the file (a file opened by the user is not locked,
    // names with unusual characters are no problem for the command lines)
    const QString sourceFile = temporaryDirectory.filePath(QStringLiteral("source.") + extension);
    if (!QFile::copy(fileName, sourceFile))
    {
        return tr("The file '%1' cannot be copied into a temporary folder.").arg(QDir::toNativeSeparators(fileName));
    }

    const QString outputFile = temporaryDirectory.filePath(QStringLiteral("source.pdf"));
    PDFOperationResult result = useMicrosoftOffice ? convertByMicrosoftOffice(sourceFile, kind, outputFile, operationControl)
                                                   : convertByLibreOffice(sourceFile, temporaryDirectory.path(), operationControl);
    const QString converterName = useMicrosoftOffice ? tr("Microsoft Office") : tr("LibreOffice");
    if (!result)
    {
        return tr("%1 could not convert the file '%2'. %3").arg(converterName, QDir::toNativeSeparators(fileName), result.getErrorMessage());
    }

    if (!QFileInfo::exists(outputFile))
    {
        return tr("%1 did not create a PDF file of '%2'.").arg(converterName, QDir::toNativeSeparators(fileName));
    }

    PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    PDFDocument convertedDocument = reader.readFromFile(outputFile);
    if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
    {
        return tr("The PDF file created by %1 cannot be read. %2").arg(converterName, reader.getErrorMessage());
    }

    if (convertedDocument.getCatalog()->getPageCount() == 0)
    {
        return tr("The file '%1' has no pages to print.").arg(QDir::toNativeSeparators(fileName));
    }

    try
    {
        // The title is the name of the file (it is used by the bookmarks of the files)
        PDFDocumentBuilder builder(&convertedDocument);
        builder.setDocumentTitle(QFileInfo(fileName).completeBaseName());
        *document = builder.build();
    }
    catch (const PDFException& exception)
    {
        return exception.getMessage();
    }

    return true;
}

PDFDocumentCreator::Result PDFDocumentCreator::createDocument(const QStringList& files,
                                                              const ProgressCallback& progress,
                                                              const PDFOperationControl* operationControl,
                                                              bool skipFailedFiles) const
{
    Result result;

    if (files.isEmpty())
    {
        result.errorMessage = tr("No files were selected.");
        return result;
    }

    auto isCancelled = [operationControl]() { return operationControl && operationControl->isOperationCancelled(); };

    // Documents must not move in the memory, the manipulator holds pointers to them
    std::deque<PDFDocument> documents;
    const int fileCount = int(files.size());

    for (int i = 0; i < fileCount; ++i)
    {
        const QString& fileName = files[i];

        if (isCancelled())
        {
            result.cancelled = true;
            result.errorMessage = tr("The creation of the document was cancelled.");
            return result;
        }

        if (progress)
        {
            progress(i, fileCount, QFileInfo(fileName).fileName());
        }

        PDFDocument document;
        PDFOperationResult fileResult(true);

        switch (getFileKind(fileName))
        {
            case FileKind::Pdf:
            {
                PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
                document = reader.readFromFile(fileName);
                if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
                {
                    fileResult = tr("The document '%1' cannot be read. %2").arg(QDir::toNativeSeparators(fileName), reader.getErrorMessage());
                }
                else if (document.getInfo()->title.isEmpty() || (fileCount > 1 && m_settings.bookmarkEachFile))
                {
                    // The bookmark of the file is its title, and titles of the PDF files are often
                    // names of the templates ("Microsoft Word - Document1", "Layout1")
                    PDFDocumentBuilder builder(&document);
                    builder.setDocumentTitle(QFileInfo(fileName).completeBaseName());
                    document = builder.build();
                }
                break;
            }

            case FileKind::Image:
                fileResult = createImageDocument(fileName, &document, &result.warnings);
                break;

            case FileKind::Word:
            case FileKind::Excel:
            case FileKind::PowerPoint:
                fileResult = createOfficeDocument(fileName, &document, operationControl);
                break;

            case FileKind::Cad:
            {
                QStringList warnings;
                fileResult = createCadDocument(fileName, &document, &warnings, operationControl);
                for (const QString& warning : warnings)
                {
                    // More drawings can be converted at once
                    result.warnings << (fileCount > 1 ? tr("%1: %2").arg(QFileInfo(fileName).fileName(), warning) : warning);
                }
                break;
            }

            case FileKind::Unsupported:
                fileResult = tr("The file '%1' has an unsupported type.").arg(QDir::toNativeSeparators(fileName));
                break;
        }

        if (isCancelled())
        {
            result.cancelled = true;
            result.errorMessage = tr("The creation of the document was cancelled.");
            return result;
        }

        if (!fileResult)
        {
            if (!skipFailedFiles)
            {
                result.errorMessage = fileResult.getErrorMessage();
                return result;
            }

            result.warnings << fileResult.getErrorMessage();
            continue;
        }

        documents.push_back(std::move(document));
    }

    if (documents.empty())
    {
        result.errorMessage = tr("None of the files could be converted.");
        return result;
    }

    if (progress)
    {
        progress(fileCount, fileCount, QString());
    }

    if (documents.size() == 1)
    {
        result.document = std::move(documents.front());
        return result;
    }

    PDFDocumentManipulator manipulator;
    manipulator.setOutlineMode(m_settings.bookmarkEachFile ? PDFDocumentManipulator::OutlineMode::Join : PDFDocumentManipulator::OutlineMode::Merge);

    PDFDocumentManipulator::AssembledPages pages;
    for (size_t i = 0; i < documents.size(); ++i)
    {
        manipulator.addDocument(int(i), &documents[i]);
        PDFDocumentManipulator::AssembledPages documentPages = PDFDocumentManipulator::createAllDocumentPages(int(i), &documents[i]);
        pages.insert(pages.end(), documentPages.cbegin(), documentPages.cend());
    }

    PDFOperationResult assembleResult = manipulator.assemble(pages);
    if (!assembleResult)
    {
        result.errorMessage = assembleResult.getErrorMessage();
        return result;
    }

    result.document = manipulator.takeAssembledDocument();
    return result;
}

}   // namespace pdf
