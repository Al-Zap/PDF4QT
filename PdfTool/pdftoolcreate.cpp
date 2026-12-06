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


#include "pdftoolcreate.h"
#include "pdfdocumentwriter.h"

#include <QDir>
#include <QFileInfo>
#include <QCommandLineParser>

namespace pdftool
{

static PDFToolCreate s_toolCreateApplication;

QString PDFToolCreate::getStandardString(PDFToolAbstractApplication::StandardString standardString) const
{
    switch (standardString)
    {
        case Command:
            return "create";

        case Name:
            return PDFToolTranslationContext::tr("Create PDF");

        case Description:
            return PDFToolTranslationContext::tr("Create a PDF document from images (JPEG, PNG, TIFF, ...), Office files (Word, Excel, PowerPoint, converted by Microsoft Office or LibreOffice) and PDF files.");

        default:
            Q_ASSERT(false);
            break;
    }

    return QString();
}

PDFToolAbstractApplication::Options PDFToolCreate::getOptionsFlags() const
{
    return ConsoleFormat | Unite;
}

void PDFToolCreate::initializeCommandLineParser(QCommandLineParser* parser)
{
    parser->addPositionalArgument("source", "Images, Office files and PDF files, in the order of the pages.", "file1 [file2, ...]");
    parser->addPositionalArgument("target", "Created PDF document.");
    parser->addOption(QCommandLineOption("create-page-size", "Page size of the images: image (size of the image), letter (default), legal, tabloid, a4, a3, archd.", "size", "letter"));
    parser->addOption(QCommandLineOption("create-orientation", "Orientation of the pages of the images: auto (default, landscape for wide images), portrait, landscape.", "orientation", "auto"));
    parser->addOption(QCommandLineOption("create-shrink-only", "Large images are scaled down to the page, small images keep their size (by default, images are fitted to the page)."));
    parser->addOption(QCommandLineOption("create-margin", "Margins around the images, in millimeters, or in inches with the suffix 'in' (for example 0.25in).", "margin", "0"));
    parser->addOption(QCommandLineOption("create-no-bookmarks", "Do not add a bookmark for each file."));
    parser->addOption(QCommandLineOption("create-office", "Converter of the Office files: auto (default; Microsoft Office on Windows, when installed, otherwise LibreOffice), msoffice, libreoffice.", "converter", "auto"));
    parser->addOption(QCommandLineOption("create-office-timeout", "Time limit of the conversion of one Office file, in seconds (default 300).", "seconds", "300"));
    parser->addOption(QCommandLineOption("create-skip-failed", "Skip the files, which can't be converted (by default, such file fails the document)."));
    parser->addOption(QCommandLineOption("create-overwrite", "Replace the target file, if it exists."));
}

void PDFToolCreate::readOptions(QCommandLineParser* parser, PDFToolCreateOptions& options)
{
    pdf::PDFDocumentCreatorSettings& settings = options.settings;

    const QString pageSize = parser->value("create-page-size").toLower();
    bool pageSizeFound = false;
    for (int i = 0; i < int(pdf::PDFDocumentCreatorSettings::PageSize::PageSizeCount); ++i)
    {
        if (pdf::PDFDocumentCreatorSettings::getPageSizeId(pdf::PDFDocumentCreatorSettings::PageSize(i)) == pageSize)
        {
            settings.pageSize = pdf::PDFDocumentCreatorSettings::PageSize(i);
            pageSizeFound = true;
        }
    }
    if (!pageSizeFound && options.invalidArgument.isEmpty())
    {
        options.invalidArgument = PDFToolTranslationContext::tr("Unknown page size '%1'.").arg(pageSize);
    }

    const QString orientation = parser->value("create-orientation").toLower();
    if (orientation == QLatin1String("auto"))
    {
        settings.orientation = pdf::PDFDocumentCreatorSettings::Orientation::Automatic;
    }
    else if (orientation == QLatin1String("portrait"))
    {
        settings.orientation = pdf::PDFDocumentCreatorSettings::Orientation::Portrait;
    }
    else if (orientation == QLatin1String("landscape"))
    {
        settings.orientation = pdf::PDFDocumentCreatorSettings::Orientation::Landscape;
    }
    else if (options.invalidArgument.isEmpty())
    {
        options.invalidArgument = PDFToolTranslationContext::tr("Unknown orientation '%1'.").arg(orientation);
    }

    settings.placement = parser->isSet("create-shrink-only") ? pdf::PDFDocumentCreatorSettings::ImagePlacement::ShrinkOnly : pdf::PDFDocumentCreatorSettings::ImagePlacement::Fit;

    QString margin = parser->value("create-margin").trimmed().toLower();
    double marginFactor = 1.0;
    if (margin.endsWith(QLatin1String("in")))
    {
        margin.chop(2);
        marginFactor = 25.4;
    }
    else if (margin.endsWith(QLatin1String("mm")))
    {
        margin.chop(2);
    }
    bool marginOk = false;
    const double marginValue = margin.trimmed().toDouble(&marginOk) * marginFactor;
    if (marginOk && marginValue >= 0.0 && marginValue <= 100.0)
    {
        settings.marginMM = marginValue;
    }
    else if (options.invalidArgument.isEmpty())
    {
        options.invalidArgument = PDFToolTranslationContext::tr("Invalid margin '%1'.").arg(parser->value("create-margin"));
    }

    settings.bookmarkEachFile = !parser->isSet("create-no-bookmarks");

    const QString converter = parser->value("create-office").toLower();
    if (converter == QLatin1String("auto"))
    {
        settings.officeConverter = pdf::PDFDocumentCreatorSettings::OfficeConverter::Automatic;
    }
    else if (converter == QLatin1String("msoffice"))
    {
        settings.officeConverter = pdf::PDFDocumentCreatorSettings::OfficeConverter::MicrosoftOffice;
    }
    else if (converter == QLatin1String("libreoffice"))
    {
        settings.officeConverter = pdf::PDFDocumentCreatorSettings::OfficeConverter::LibreOffice;
    }
    else if (options.invalidArgument.isEmpty())
    {
        options.invalidArgument = PDFToolTranslationContext::tr("Unknown converter of the Office files '%1'.").arg(converter);
    }

    bool timeoutOk = false;
    const int timeout = parser->value("create-office-timeout").toInt(&timeoutOk);
    if (timeoutOk && timeout >= 10)
    {
        settings.officeTimeoutSeconds = timeout;
    }
    else if (options.invalidArgument.isEmpty())
    {
        options.invalidArgument = PDFToolTranslationContext::tr("Invalid time limit '%1', enter at least 10 seconds.").arg(parser->value("create-office-timeout"));
    }

    options.skipFailedFiles = parser->isSet("create-skip-failed");
    options.overwrite = parser->isSet("create-overwrite");
}

int PDFToolCreate::execute(const PDFToolOptions& options)
{
    const PDFToolCreateOptions& create = options.create;
    if (!create.invalidArgument.isEmpty())
    {
        PDFConsole::writeError(create.invalidArgument, options.outputCodec);
        return ErrorInvalidArguments;
    }

    if (options.uniteFiles.size() < 2)
    {
        PDFConsole::writeError(PDFToolTranslationContext::tr("At least one source file and the target document must be specified."), options.outputCodec);
        return ErrorInvalidArguments;
    }

    QStringList files = options.uniteFiles;
    const QString targetFile = files.takeLast();

    if (!targetFile.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive))
    {
        PDFConsole::writeError(PDFToolTranslationContext::tr("The target file '%1' must be a PDF file (*.pdf).").arg(targetFile), options.outputCodec);
        return ErrorInvalidArguments;
    }

    if (QFileInfo::exists(targetFile) && !create.overwrite)
    {
        PDFConsole::writeError(PDFToolTranslationContext::tr("Target file '%1' already exists. Use --create-overwrite to replace it.").arg(targetFile), options.outputCodec);
        return ErrorFailedWriteToFile;
    }

    for (const QString& file : files)
    {
        if (!QFileInfo::exists(file))
        {
            PDFConsole::writeError(PDFToolTranslationContext::tr("File '%1' does not exist.").arg(file), options.outputCodec);
            return ErrorInvalidArguments;
        }

        if (QFileInfo(file).absoluteFilePath().compare(QFileInfo(targetFile).absoluteFilePath(), Qt::CaseInsensitive) == 0)
        {
            PDFConsole::writeError(PDFToolTranslationContext::tr("The target file must not be one of the source files."), options.outputCodec);
            return ErrorInvalidArguments;
        }
    }

    pdf::PDFDocumentCreator creator(create.settings);
    pdf::PDFDocumentCreator::Result result = creator.createDocument(files, pdf::PDFDocumentCreator::ProgressCallback(), nullptr, create.skipFailedFiles);

    for (const QString& warning : result.warnings)
    {
        PDFConsole::writeError(warning, options.outputCodec);
    }

    if (!result.isSuccess())
    {
        PDFConsole::writeError(result.errorMessage, options.outputCodec);
        return ErrorDocumentReading;
    }

    pdf::PDFDocumentWriter writer(nullptr);
    pdf::PDFOperationResult writeResult = writer.write(targetFile, &result.document.value(), false);
    if (!writeResult)
    {
        PDFConsole::writeError(PDFToolTranslationContext::tr("Failed to write the document. %1").arg(writeResult.getErrorMessage()), options.outputCodec);
        return ErrorFailedWriteToFile;
    }

    PDFConsole::writeText(PDFToolTranslationContext::tr("%1 page(s) written to '%2'.").arg(result.document->getCatalog()->getPageCount()).arg(QDir::toNativeSeparators(targetFile)), options.outputCodec);
    return ExitSuccess;
}

}   // namespace pdftool
