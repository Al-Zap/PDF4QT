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

#include "pdflinkedworkbook.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfmarkupslist.h"
#include "pdfutils.h"

#include <QDir>
#include <QFileInfo>

namespace pdf
{

PDFLinkedWorkbookSettings PDFLinkedWorkbook::getLink(const PDFDocument* document, const QString& documentFileName)
{
    PDFLinkedWorkbookSettings settings;
    if (!document)
    {
        return settings;
    }

    const PDFObjectStorage* storage = &document->getStorage();
    const PDFDictionary* trailerDictionary = storage->getDictionaryFromObject(storage->getTrailerDictionary());
    const PDFDictionary* catalogDictionary = trailerDictionary ? storage->getDictionaryFromObject(trailerDictionary->get("Root")) : nullptr;
    const PDFDictionary* linkDictionary = catalogDictionary ? storage->getDictionaryFromObject(catalogDictionary->get(LINK_KEY)) : nullptr;
    if (!linkDictionary)
    {
        return settings;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    const QString relativeFileName = loader.readTextStringFromDictionary(linkDictionary, "F", QString());
    const QString absoluteFileName = loader.readTextStringFromDictionary(linkDictionary, "FA", QString());
    settings.updateOnSave = loader.readBooleanFromDictionary(linkDictionary, "Auto", true);

    // The path is data of the document, which can come from somebody else: other computers
    // than the one of the document are not contacted, until the user confirms the workbook.
    auto fileExists = [&documentFileName](const QString& fileName)
    {
        if (PDFSysUtils::isNetworkPath(fileName) &&
            PDFSysUtils::getNetworkPathServer(fileName) != PDFSysUtils::getNetworkPathServer(documentFileName))
        {
            return false;
        }
        return QFileInfo::exists(fileName);
    };

    QString resolvedFileName;
    if (!relativeFileName.isEmpty() && !documentFileName.isEmpty())
    {
        resolvedFileName = QDir::cleanPath(QFileInfo(documentFileName).absoluteDir().absoluteFilePath(relativeFileName));
    }

    if (!resolvedFileName.isEmpty() && (fileExists(resolvedFileName) || absoluteFileName.isEmpty() || !fileExists(absoluteFileName)))
    {
        // The workbook next to the document wins (the folder of the job was
        // moved or copied); when neither exists, it is created next to the document.
        settings.fileName = resolvedFileName;
    }
    else if (!absoluteFileName.isEmpty())
    {
        settings.fileName = QDir::cleanPath(absoluteFileName);
    }
    else if (!relativeFileName.isEmpty() && QFileInfo(relativeFileName).isAbsolute())
    {
        settings.fileName = QDir::cleanPath(relativeFileName);
    }

    return settings;
}

void PDFLinkedWorkbook::setLink(PDFDocumentBuilder* builder, const PDFLinkedWorkbookSettings& settings, const QString& documentFileName)
{
    const PDFObjectReference catalogReference = builder->getCatalogReference();
    const PDFObjectStorage* storage = builder->getStorage();
    const PDFDictionary* catalogDictionary = storage->getDictionaryFromObject(storage->getObject(catalogReference));
    if (!catalogDictionary)
    {
        return;
    }

    PDFDictionaryBuilder catalogBuilder(*catalogDictionary);
    if (!settings.isValid())
    {
        catalogBuilder.removeEntry(LINK_KEY);
    }
    else
    {
        const QString absoluteFileName = QDir::cleanPath(QFileInfo(settings.fileName).absoluteFilePath());

        PDFObjectFactory factory;
        factory.beginDictionary();
        if (!documentFileName.isEmpty())
        {
            factory.beginDictionaryItem("F");
            factory << QFileInfo(documentFileName).absoluteDir().relativeFilePath(absoluteFileName);
            factory.endDictionaryItem();
        }
        factory.beginDictionaryItem("FA");
        factory << absoluteFileName;
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Auto");
        factory << settings.updateOnSave;
        factory.endDictionaryItem();
        factory.endDictionary();
        catalogBuilder.setEntry(PDFInplaceOrMemoryString(LINK_KEY), factory.takeObject());
    }

    builder->setObject(catalogReference, PDFObject::createDictionary(std::move(catalogBuilder)));
}

PDFXlsxWorkbook PDFLinkedWorkbook::createWorkbook(const PDFDocument* document, const QString& documentFileName)
{
    QString title = document ? document->getInfo()->title.trimmed() : QString();
    if (title.isEmpty() && !documentFileName.isEmpty())
    {
        title = QFileInfo(documentFileName).completeBaseName();
    }

    return PDFMarkupsList::createTakeoffWorkbook(PDFMarkupsList::collect(document), title);
}

bool PDFLinkedWorkbook::write(const PDFDocument* document,
                              const QString& documentFileName,
                              const QString& workbookFileName,
                              QString* errorMessage,
                              bool* created)
{
    if (workbookFileName.isEmpty())
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("No workbook is linked to the document.");
        }
        return false;
    }

    const bool exists = QFileInfo::exists(workbookFileName);
    const PDFXlsxWorkbook workbook = createWorkbook(document, documentFileName);
    if (!workbook.writeFile(workbookFileName, exists, errorMessage))
    {
        return false;
    }

    if (created)
    {
        *created = !exists;
    }
    return true;
}

}   // namespace pdf
