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

#include "pdftoolunite.h"
#include "pdfdocumentmanipulator.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfexception.h"

#include <QFileInfo>

#include <vector>

namespace pdftool
{

static PDFToolUnite s_toolUniteApplication;

QString PDFToolUnite::getStandardString(PDFToolAbstractApplication::StandardString standardString) const
{
    switch (standardString)
    {
        case Command:
            return "unite";

        case Name:
            return PDFToolTranslationContext::tr("Merge documents");

        case Description:
            return PDFToolTranslationContext::tr("Merge multiple documents to a single document.");

        default:
            Q_ASSERT(false);
            break;
    }

    return QString();
}

int PDFToolUnite::execute(const PDFToolOptions& options)
{
    if (options.uniteFiles.size() < 3)
    {
        PDFConsole::writeError(PDFToolTranslationContext::tr("At least two documents and target (merged) document must be specified."), options.outputCodec);
        return ErrorInvalidArguments;
    }

    QStringList files = options.uniteFiles;
    QString targetFile = files.back();
    files.pop_back();

    if (QFileInfo::exists(targetFile))
    {
        PDFConsole::writeError(PDFToolTranslationContext::tr("Target file '%1' already exists. Document merging not performed.").arg(targetFile), options.outputCodec);
        return ErrorFailedWriteToFile;
    }

    try
    {
        std::vector<pdf::PDFDocument> documents;
        documents.reserve(size_t(files.size()));
        for (const QString& fileName : files)
        {
            pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, options.permissiveReading, false);
            pdf::PDFDocument document = reader.readFromFile(fileName);
            if (reader.getReadingResult() != pdf::PDFDocumentReader::Result::OK)
            {
                PDFConsole::writeError(PDFToolTranslationContext::tr("Cannot open document '%1'.").arg(fileName), options.outputCodec);
                return ErrorDocumentReading;
            }

            if (!document.getStorage().getSecurityHandler()->isAllowed(pdf::PDFSecurityHandler::Permission::Assemble))
            {
                PDFConsole::writeError(PDFToolTranslationContext::tr("Document doesn't allow to assemble pages."), options.outputCodec);
                return ErrorPermissions;
            }

            documents.push_back(std::move(document));
        }

        // Pages, form fields, layers, named destinations, attached files, bookmarks
        // and page labels of all documents are kept.
        pdf::PDFDocumentManipulator manipulator;
        manipulator.setOutlineMode(pdf::PDFDocumentManipulator::OutlineMode::Merge);
        pdf::PDFDocumentManipulator::AssembledPages pages;
        for (size_t i = 0; i < documents.size(); ++i)
        {
            manipulator.addDocument(int(i), &documents[i]);
            const pdf::PDFDocumentManipulator::AssembledPages documentPages = pdf::PDFDocumentManipulator::createAllDocumentPages(int(i), &documents[i]);
            pages.insert(pages.end(), documentPages.cbegin(), documentPages.cend());
        }

        const pdf::PDFOperationResult assembleResult = manipulator.assemble(pages);
        if (!assembleResult)
        {
            PDFConsole::writeError(assembleResult.getErrorMessage(), options.outputCodec);
            return ErrorUnknown;
        }
        const pdf::PDFDocument mergedDocument = manipulator.takeAssembledDocument();

        pdf::PDFDocumentWriter writer(nullptr);
        pdf::PDFOperationResult result = writer.write(targetFile, &mergedDocument, false);
        if (!result)
        {
            PDFConsole::writeError(result.getErrorMessage(), options.outputCodec);
            return ErrorFailedWriteToFile;
        }
    }
    catch (const pdf::PDFException &exception)
    {
        PDFConsole::writeError(exception.getMessage(), options.outputCodec);
        return ErrorUnknown;
    }

    return ExitSuccess;
}

PDFToolAbstractApplication::Options PDFToolUnite::getOptionsFlags() const
{
    return ConsoleFormat | Unite;
}

}   // namespace pdftool
