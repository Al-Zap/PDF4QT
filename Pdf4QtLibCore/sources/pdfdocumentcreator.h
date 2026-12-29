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


#ifndef PDFDOCUMENTCREATOR_H
#define PDFDOCUMENTCREATOR_H

#include "pdfglobal.h"
#include "pdfdocument.h"
#include "pdfoperationcontrol.h"
#include "pdfutils.h"
#include "pdfcadimport.h"

#include <QSizeF>
#include <QJsonObject>
#include <QStringList>
#include <QCoreApplication>

#include <functional>
#include <optional>

namespace pdf
{
class PDFDocumentBuilder;

/// Settings of the creation of a PDF document from images and Office files
struct PDF4QTLIBCORESHARED_EXPORT PDFDocumentCreatorSettings
{
    enum class PageSize
    {
        FitImage,       ///< The page has the size of the image (resolution of the image file, 150 ppi when unknown)
        Letter,         ///< 8.5 x 11 in
        Legal,          ///< 8.5 x 14 in
        Tabloid,        ///< 11 x 17 in
        A4,             ///< 210 x 297 mm
        A3,             ///< 297 x 420 mm
        ArchD,          ///< 24 x 36 in
        PageSizeCount
    };

    enum class Orientation
    {
        Automatic,      ///< Landscape pages for images wider than tall
        Portrait,
        Landscape
    };

    enum class ImagePlacement
    {
        Fit,            ///< The image is scaled to fill the page (inside of the margins)
        ShrinkOnly      ///< Large images are scaled down, small images keep their size
    };

    enum class OfficeConverter
    {
        Automatic,          ///< Microsoft Office (Windows), when installed, LibreOffice otherwise
        MicrosoftOffice,    ///< Installed Microsoft Office (Windows only)
        LibreOffice         ///< LibreOffice (soffice --convert-to pdf)
    };

    PageSize pageSize = PageSize::Letter;
    Orientation orientation = Orientation::Automatic;
    ImagePlacement placement = ImagePlacement::Fit;

    /// Margins around the images, in millimeters
    PDFReal marginMM = 0.0;

    /// A bookmark for each file of a document made from more files
    bool bookmarkEachFile = true;

    OfficeConverter officeConverter = OfficeConverter::Automatic;

    /// Time limit of the conversion of one Office file, in seconds
    int officeTimeoutSeconds = 300;

    /// Settings of the CAD drawings (DXF, DWG)
    PDFCadImportSettings cad;

    /// Returns the size of the paper (portrait) in points, invalid size for FitImage
    static QSizeF getPaperSize(PageSize pageSize);

    /// Returns the translated name of the page size
    static QString getPageSizeName(PageSize pageSize);

    /// Returns the identifier of the page size in the JSON ("letter", "a4", ...)
    static QString getPageSizeId(PageSize pageSize);

    QJsonObject toJson() const;
    static PDFDocumentCreatorSettings fromJson(const QJsonObject& object);

    bool operator==(const PDFDocumentCreatorSettings&) const = default;
};

/// Creates PDF documents from images (JPEG, PNG, TIFF, BMP, GIF, WebP, ...) and from
/// Office files (Word, Excel, PowerPoint, OpenDocument). Each image is placed on its own
/// page (every page of a multi-page TIFF), JPEG files are embedded without a new
/// compression (the original data, rotated by the EXIF orientation by the page content),
/// other images are compressed losslessly. Office files are converted by the installed
/// Microsoft Office (Windows, through its automation by PowerShell) or by LibreOffice
/// (soffice --headless --convert-to pdf), whichever is available - there is no
/// converter of its own. The files are joined in their order into one document.
class PDF4QTLIBCORESHARED_EXPORT PDFDocumentCreator
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFDocumentCreator)

public:
    explicit PDFDocumentCreator(PDFDocumentCreatorSettings settings);

    enum class FileKind
    {
        Unsupported,
        Pdf,
        Image,
        Word,
        Excel,
        PowerPoint,
        Cad         ///< AutoCAD drawings (DXF, DWG)
    };

    struct Result
    {
        /// Created document (empty, if the creation failed)
        std::optional<PDFDocument> document;

        /// Reason of the failure (translated)
        QString errorMessage;

        /// Files, which could not be converted, and other warnings
        QStringList warnings;

        bool cancelled = false;

        bool isSuccess() const { return document.has_value(); }
    };

    /// Progress: index of the processed file, count of the files, file name
    using ProgressCallback = std::function<void(int index, int count, const QString& fileName)>;

    /// Creates a document from the files (images, Office files and PDF files, which are
    /// joined as they are). A file, which can't be converted, fails the whole document,
    /// unless \p skipFailedFiles is set (then it is reported in the warnings).
    Result createDocument(const QStringList& files,
                          const ProgressCallback& progress = ProgressCallback(),
                          const PDFOperationControl* operationControl = nullptr,
                          bool skipFailedFiles = false) const;

    /// Creates a document of the images of one image file (multi-page TIFF gives more pages).
    /// Pages of a multi-page file, which can't be read, are left out and reported in \p warnings.
    PDFOperationResult createImageDocument(const QString& fileName, PDFDocument* document, QStringList* warnings = nullptr) const;

    /// Converts an Office file into a PDF document
    PDFOperationResult createOfficeDocument(const QString& fileName, PDFDocument* document, const PDFOperationControl* operationControl) const;

    /// Creates a document of a CAD drawing (DXF; DWG by the ODA File Converter)
    PDFOperationResult createCadDocument(const QString& fileName, PDFDocument* document, QStringList* warnings, const PDFOperationControl* operationControl) const;

    /// Returns the extensions (lower case, without the dot) of the CAD drawings
    static QStringList getCadExtensions();

    /// Returns the kind of the file (by its extension)
    static FileKind getFileKind(const QString& fileName);

    /// Returns true, if the file is an image or an Office file
    static bool isConvertibleFile(const QString& fileName);

    /// Returns true, if the file is a PDF file or a convertible file
    static bool isSupportedFile(const QString& fileName);

    /// Returns the extensions (lower case, without the dot) of the images
    static QStringList getImageExtensions();

    /// Returns the extensions (lower case, without the dot) of the Office files
    static QStringList getOfficeExtensions();

    /// Raises the limit of the memory of an image read by QImageReader (it is common for the whole
    /// application). The default 256 MB, counted with 32 bits per pixel also for black and white
    /// images, refuses a scan of a 24 x 36 in sheet at 300 DPI.
    static void raiseImageAllocationLimit();

    /// Returns the filter of the file dialogs: all supported files, PDF, images, Office files, all files
    static QString getFileDialogFilter(bool includePdf);

    /// Returns true, if Microsoft Office can convert files of the kind (Windows only)
    static bool isMicrosoftOfficeAvailable(FileKind kind);

    /// Returns the path of the LibreOffice program (soffice), empty if it was not found.
    /// The environment variable PDF4QT_LIBREOFFICE overrides the search.
    static QString findLibreOffice();

    /// Returns a translated description of the converters of the Office files, which
    /// are available, or what has to be installed
    static QString getOfficeConverterDescription();

    /// Places an image of the size \p imageSize (points) on a page by the settings,
    /// \p pageRect receives the page (media box), \p imageRect the rectangle of the image
    static void layoutImage(const PDFDocumentCreatorSettings& settings, QSizeF imageSize, QRectF* pageRect, QRectF* imageRect);

private:
    PDFOperationResult convertByMicrosoftOffice(const QString& fileName, FileKind kind, const QString& outputFile, const PDFOperationControl* operationControl) const;
    PDFOperationResult convertByLibreOffice(const QString& fileName, const QString& outputDirectory, const PDFOperationControl* operationControl) const;

    PDFDocumentCreatorSettings m_settings;
};

}   // namespace pdf

#endif // PDFDOCUMENTCREATOR_H
