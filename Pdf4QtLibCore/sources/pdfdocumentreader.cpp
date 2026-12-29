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

#include "pdfdocumentreader.h"
#include "pdfconstants.h"
#include "pdfxreftable.h"
#include "pdfexception.h"
#include "pdfparser.h"
#include "pdfstreamfilters.h"
#include "pdfexecutionpolicy.h"

#include <QFile>
#include <QCryptographicHash>

#include "pdfdbgheap.h"

#include <regex>
#include <cctype>
#include <algorithm>
#include <limits>
#include <map>
#include <set>
#include <new>
#include <execution>
#include <functional>

namespace pdf
{

PDFDocumentReader::PDFDocumentReader(PDFProgress* progress, const std::function<QString(bool*)>& getPasswordCallback, bool permissive, bool authorizeOwnerOnly) :
    m_result(Result::OK),
    m_getPasswordCallback(getPasswordCallback),
    m_progress(progress),
    m_permissive(permissive),
    m_authorizeOwnerOnly(authorizeOwnerOnly)
{

}

PDFDocument PDFDocumentReader::readFromFile(const QString& fileName)
{
    QFile file(fileName);

    reset();

    if (file.exists())
    {
        if (file.open(QFile::ReadOnly))
        {
            PDFDocument document = readFromDevice(&file);
            file.close();
            return document;
        }
        else
        {
            m_result = Result::Failed;
            m_errorMessage = tr("File '%1' cannot be opened for reading. %2").arg(fileName, file.errorString());
        }
    }
    else
    {
        m_result = Result::Failed;
        m_errorMessage = tr("File '%1' doesn't exist.").arg(fileName);
    }

    return PDFDocument();
}

PDFDocument PDFDocumentReader::readFromDevice(QIODevice* device)
{
    reset();

    if (device->isOpen())
    {
        if (device->isReadable())
        {
            // Do not close the device, it was not opened by us.
            return readFromBuffer(readAllFromDevice(device));
        }
        else
        {
            m_result = Result::Failed;
            m_errorMessage = tr("Device is not opened for reading.");
        }
    }
    else if (device->open(QIODevice::ReadOnly))
    {
        QByteArray byteArray = readAllFromDevice(device);
        device->close();
        return readFromBuffer(byteArray);
    }
    else
    {
        m_result = Result::Failed;
        m_errorMessage = tr("Can't open device for reading.");
    }

    return PDFDocument();
}

void PDFDocumentReader::checkFooter(const QByteArray& buffer)
{
    if (findFromEnd(PDF_END_OF_FILE_MARK, buffer, PDF_FOOTER_SCAN_LIMIT) == FIND_NOT_FOUND_RESULT)
    {
        QString message = tr("End of file marking was not found.");
        if (m_permissive)
        {
            QMutexLocker lock(&m_mutex);
            m_warnings << message;
        }
        else
        {
            throw PDFException(message);
        }
    }
}

void PDFDocumentReader::checkHeader(const QByteArray& buffer)
{
    // According to PDF Reference 1.7, Appendix H, file header can have two formats:
    //  - %PDF-x.x
    //  - %!PS-Adobe-y.y PDF-x.x
    // We will search for both of these formats.
    std::regex headerRegExp(PDF_FILE_HEADER_REGEXP);
    std::cmatch headerMatch;

    auto itBegin = buffer.cbegin();
    auto itEnd = std::next(buffer.cbegin(), qMin(buffer.size(), PDF_HEADER_SCAN_LIMIT));

    if (std::regex_search(itBegin, itEnd, headerMatch, headerRegExp))
    {
        // Size depends on regular expression, not on the text (if regular expresion is matched)
        Q_ASSERT(headerMatch.size() == 3);
        Q_ASSERT(headerMatch[1].matched != headerMatch[2].matched);

        for (int i : { 1, 2 })
        {
            if (headerMatch[i].matched)
            {
                Q_ASSERT(std::distance(headerMatch[i].first, headerMatch[i].second) == 3);
                m_version = PDFVersion(*headerMatch[i].first - '0', *std::prev(headerMatch[i].second) - '0');
                break;
            }
        }
    }
    else
    {
        throw PDFException(tr("Header of PDF file was not found."));
    }

    // Check, if version is valid
    if (!m_version.isValid())
    {
        throw PDFException(tr("Version of the PDF file is not valid."));
    }
}

PDFInteger PDFDocumentReader::findXrefTableOffset(const QByteArray& buffer)
{
    const int startXRefPosition = findFromEnd(PDF_START_OF_XREF_MARK, buffer, PDF_FOOTER_SCAN_LIMIT);
    if (startXRefPosition == FIND_NOT_FOUND_RESULT)
    {
        throw PDFException(tr("Start of object reference table not found."));
    }

    Q_ASSERT(startXRefPosition + std::strlen(PDF_START_OF_XREF_MARK) < static_cast<size_t>(buffer.size()));
    PDFLexicalAnalyzer analyzer(buffer.constData() + startXRefPosition + std::strlen(PDF_START_OF_XREF_MARK), buffer.constData() + buffer.size());
    const PDFLexicalAnalyzer::Token token = analyzer.fetch();
    if (token.type != PDFLexicalAnalyzer::TokenType::Integer)
    {
        throw PDFException(tr("Start of object reference table not found."));
    }

    const PDFInteger firstXrefTableOffset = token.data.toLongLong();
    return firstXrefTableOffset;
}

PDFObject PDFDocumentReader::getObject(PDFParsingContext* context, PDFInteger offset, PDFObjectReference reference, bool isEndMarkRequired) const
{
    PDFParsingContext::PDFParsingContextGuard guard(context, reference);

    PDFParser parser(m_source, context, PDFParser::AllowStreams);
    parser.seek(offset);

    PDFObject objectNumber = parser.getObject();
    PDFObject generation = parser.getObject();

    if (!objectNumber.isInt() || !generation.isInt())
    {
        throw PDFException(tr("Can't read object at position %1.").arg(offset));
    }

    if (!parser.fetchCommand(PDF_OBJECT_START_MARK))
    {
        throw PDFException(tr("Can't read object at position %1.").arg(offset));
    }

    PDFObject object = parser.getObject();

    if (isEndMarkRequired && !parser.fetchCommand(PDF_OBJECT_END_MARK))
    {
        throw PDFException(tr("Can't read object at position %1.").arg(offset));
    }

    PDFObjectReference scannedReference(objectNumber.getInteger(), generation.getInteger());
    if (scannedReference != reference)
    {
        throw PDFException(tr("Can't read object at position %1.").arg(offset));
    }

    return object;
}

PDFObject PDFDocumentReader::getObjectFromXrefTable(PDFXRefTable* xrefTable, PDFParsingContext* context, PDFObjectReference reference) const
{
    const PDFXRefTable::Entry& entry = xrefTable->getEntry(reference);
    switch (entry.type)
    {
        case PDFXRefTable::EntryType::Free:
            return PDFObject();

        case PDFXRefTable::EntryType::Occupied:
        {
            Q_ASSERT(entry.reference == reference);
            return getObject(context, entry.offset, reference);
        }

        default:
        {
            Q_ASSERT(false);
            break;
        }
    }

    return PDFObject();
}

PDFObject PDFDocumentReader::readDamagedTrailerDictionary() const
{
    PDFObject object = PDFObject::createDictionary(PDFDictionaryBuilder(PDFDictionaryBuilder()));
    PDFParsingContext context([](PDFParsingContext*, PDFObjectReference){ return PDFObject(); });

    int offset = 0;
    while (offset < m_source.size())
    {
        offset = m_source.indexOf(PDF_XREF_TRAILER, offset);

        if (offset == -1)
        {
            break;
        }

        offset += static_cast<int>(std::strlen(PDF_XREF_TRAILER));

        // Try to read trailer dictioanry
        try
        {
            PDFParser parser(m_source, &context, PDFParser::None);
            parser.seek(offset);

            PDFObject trailerDictionaryObject = parser.getObject();
            if (trailerDictionaryObject.isDictionary())
            {
                object = PDFObjectManipulator::merge(object, trailerDictionaryObject, PDFObjectManipulator::RemoveNullObjects);
            }
        }
        catch (const PDFException&)
        {
            // Do nothing...
        }
    }

    return object;
}

PDFDocumentReader::Result PDFDocumentReader::processReferenceTableEntries(PDFXRefTable* xrefTable, const std::vector<PDFXRefTable::Entry>& occupiedEntries, PDFObjectStorage::PDFObjects& objects)
{
    auto objectFetcher = [this, xrefTable](PDFParsingContext* context, PDFObjectReference reference) { return getObjectFromXrefTable(xrefTable, context, reference); };
    std::vector<PDFXRefTable::Entry> failedEntries;
    auto processEntry = [this, &objectFetcher, &objects, &failedEntries](const PDFXRefTable::Entry& entry)
    {
        Q_ASSERT(entry.type == PDFXRefTable::EntryType::Occupied);

        if (m_result == Result::OK)
        {
            try
            {
                PDFParsingContext context(objectFetcher);
                PDFObject object = getObject(&context, entry.offset, entry.reference);

                progressStep();

                QMutexLocker lock(&m_mutex);
                objects[entry.reference.objectNumber] = PDFObjectStorage::Entry(entry.reference.generation, object);
            }
            catch (const PDFException& exception)
            {
                QMutexLocker lock(&m_mutex);

                if (m_permissive)
                {
                    m_isRepaired = true;
                    m_warnings << exception.getMessage();
                    failedEntries.push_back(entry);
                }
                else
                {
                    m_result = Result::Failed;
                    m_errorMessage = exception.getMessage();
                }
            }
        }
    };

    // Now, we are ready to scan all objects
    if (!occupiedEntries.empty())
    {
        progressStart(occupiedEntries.size(), PDFTranslationContext::tr("Reading contents of document..."));
        PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Unknown, occupiedEntries.cbegin(), occupiedEntries.cend(), processEntry);
        progressFinish();
    }

    if (!failedEntries.empty())
    {
        restoreFailedObjects(xrefTable, failedEntries, objects);
    }

    return m_result;
}

void PDFDocumentReader::restoreFailedObjects(PDFXRefTable* xrefTable, const std::vector<PDFXRefTable::Entry>& failedEntries, PDFObjectStorage::PDFObjects& objects)
{
    // The object can be at the right place, only its end mark is missing
    std::set<PDFObjectReference> missingObjects;
    auto objectFetcher = [this, xrefTable](PDFParsingContext* context, PDFObjectReference reference) { return getObjectFromXrefTable(xrefTable, context, reference); };
    for (const PDFXRefTable::Entry& entry : failedEntries)
    {
        PDFObject object;
        try
        {
            PDFParsingContext context(objectFetcher);
            object = getObject(&context, entry.offset, entry.reference, false);
        }
        catch (const PDFException&)
        {
            // Warning about this object is already reported
        }

        if (object.isNull())
        {
            missingObjects.insert(entry.reference);
        }
        else
        {
            objects[entry.reference.objectNumber] = PDFObjectStorage::Entry(entry.reference.generation, qMove(object));
        }
    }

    if (missingObjects.empty())
    {
        return;
    }

    // Otherwise the offset in the reference table is wrong, find the objects in the file
    const std::vector<std::pair<int, int>> offsets = findObjectStartOffsets(missingObjects);
    if (offsets.empty())
    {
        return;
    }

    // Lengths of the streams can be stored in the objects, which have been read
    std::map<PDFObjectReference, PDFObject> restoredObjects;
    for (size_t i = 0; i < objects.size(); ++i)
    {
        if (objects[i].object.isInt())
        {
            restoredObjects[PDFObjectReference(PDFInteger(i), objects[i].generation)] = objects[i].object;
        }
    }

    std::map<PDFObjectReference, int> restoredObjectOffsets;
    if (!restoreObjects(restoredObjects, restoredObjectOffsets, offsets))
    {
        restoreObjects(restoredObjects, restoredObjectOffsets, offsets);
    }

    for (const PDFObjectReference& reference : missingObjects)
    {
        auto it = restoredObjects.find(reference);
        if (it != restoredObjects.end())
        {
            objects[reference.objectNumber] = PDFObjectStorage::Entry(reference.generation, it->second);
        }
    }
}

std::vector<std::pair<int, int>> PDFDocumentReader::findObjectStartOffsets(const std::set<PDFObjectReference>& references) const
{
    std::vector<std::pair<int, int>> offsets;

    // Reads a number before the position, position is moved to the start of the number
    auto readNumberBefore = [this](qsizetype& position) -> PDFInteger
    {
        const qsizetype end = position;
        while (position > 0 && m_source[position - 1] >= '0' && m_source[position - 1] <= '9')
        {
            --position;
        }

        const qsizetype length = end - position;
        return (length > 0 && length <= 10) ? m_source.mid(position, length).toLongLong() : -1;
    };

    auto skipWhitespaceBefore = [this](qsizetype& position)
    {
        while (position > 0 && PDFLexicalAnalyzer::isWhitespace(m_source[position - 1]))
        {
            --position;
        }
    };

    const qsizetype markLength = qsizetype(std::strlen(PDF_OBJECT_START_MARK));
    qsizetype markPosition = m_source.indexOf(PDF_OBJECT_START_MARK);
    while (markPosition != -1)
    {
        qsizetype position = markPosition;
        skipWhitespaceBefore(position);
        const PDFInteger generation = readNumberBefore(position);
        const qsizetype generationPosition = position;
        skipWhitespaceBefore(position);

        if (generation >= 0 && position < generationPosition)
        {
            const PDFInteger objectNumber = readNumberBefore(position);
            if (objectNumber >= 0 && references.count(PDFObjectReference(objectNumber, generation)))
            {
                offsets.emplace_back(int(position), int(m_source.size()));
            }
        }

        markPosition = m_source.indexOf(PDF_OBJECT_START_MARK, markPosition + markLength);
    }

    return offsets;
}

PDFDocumentReader::Result PDFDocumentReader::processSecurityHandler(const PDFObject& trailerDictionaryObject,
                                                                    const std::vector<PDFXRefTable::Entry>& occupiedEntries,
                                                                    PDFObjectStorage::PDFObjects& objects)
{
    const PDFDictionary* trailerDictionary = nullptr;
    if (trailerDictionaryObject.isDictionary())
    {
        trailerDictionary = trailerDictionaryObject.getDictionary();
    }
    else if (trailerDictionaryObject.isStream())
    {
        const PDFStream* stream = trailerDictionaryObject.getStream();
        trailerDictionary = stream->getDictionary();
    }
    else
    {
        throw PDFException(tr("Invalid trailer dictionary."));
    }

    // Read the document ID
    QByteArray id;
    const PDFObject& idArrayObject = trailerDictionary->get("ID");
    if (idArrayObject.isArray())
    {
        const PDFArray* idArray = idArrayObject.getArray();
        if (idArray->getCount() > 0)
        {
            const PDFObject& idArrayItem = idArray->getItem(0);
            if (idArrayItem.isString())
            {
                id = idArrayItem.getString();
            }
        }
    }

    PDFObjectReference encryptObjectReference;
    PDFObject encryptObject = trailerDictionary->get("Encrypt");
    if (encryptObject.isReference())
    {
        encryptObjectReference = encryptObject.getReference();
        if (static_cast<size_t>(encryptObjectReference.objectNumber) < objects.size() && objects[encryptObjectReference.objectNumber].generation == encryptObjectReference.generation)
        {
            encryptObject = objects[encryptObjectReference.objectNumber].object;
        }
    }

    // Read the security handler
    m_securityHandler = PDFSecurityHandler::createSecurityHandler(encryptObject, id);
    PDFSecurityHandler::AuthorizationResult authorizationResult = PDFSecurityHandler::AuthorizationResult::Failed;
    if (m_authorizedSecurityHandler && !m_authorizeOwnerOnly && m_securityHandler->takeAuthorization(*m_authorizedSecurityHandler))
    {
        authorizationResult = m_securityHandler->getAuthorizationResult();
    }
    else
    {
        // Without the callback, nobody can enter the password
        auto cancelPassword = [](bool* ok) { *ok = false; return QString(); };
        authorizationResult = m_securityHandler->authenticate(m_getPasswordCallback ? m_getPasswordCallback : cancelPassword, m_authorizeOwnerOnly);
    }

    if (authorizationResult == PDFSecurityHandler::AuthorizationResult::Cancelled)
    {
        // User cancelled the document reading
        m_result = Result::Cancelled;
        return m_result;
    }

    if (authorizationResult == PDFSecurityHandler::AuthorizationResult::Failed)
    {
        throw PDFException(PDFTranslationContext::tr("Authorization failed. Bad password provided."));
    }

    // Now, decrypt the document, if we are authorized. We must also check, if we have to decrypt the object.
    // According to the PDF specification, following items are ommited from encryption:
    //      1) Values for ID entry in the trailer dictionary
    //      2) Any strings in Encrypt dictionary
    //      3) String/streams in object streams (entire object streams are encrypted)
    //      4) Hexadecimal strings in Content key in signature dictionary
    //
    // Trailer dictionary is not decrypted, because PDF specification provides no algorithm to decrypt it,
    // because it needs object number and generation for generating the decrypt key. So 1) is handled
    // automatically. 2) is handled in the code below. 3) is handled also automatically, because we do not
    // decipher object streams here. 4) must be handled in the security handler.
    if (m_securityHandler->getMode() != EncryptionMode::None)
    {
        auto decryptEntry = [this, encryptObjectReference, &objects](const PDFXRefTable::Entry& entry)
        {
            progressStep();

            if (encryptObjectReference.objectNumber != 0 && encryptObjectReference == entry.reference)
            {
                // 2) - Encrypt dictionary
                return;
            }

            objects[entry.reference.objectNumber].object = m_securityHandler->decryptObject(objects[entry.reference.objectNumber].object, entry.reference);
        };

        progressStart(occupiedEntries.size(), PDFTranslationContext::tr("Decrypting encrypted contents of document..."));
        PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Unknown, occupiedEntries.cbegin(), occupiedEntries.cend(), decryptEntry);
        progressFinish();
    }

    return m_result;
}

std::vector<std::pair<PDFInteger, PDFObject>> PDFDocumentReader::readObjectStream(PDFParsingContext* context,
                                                                                  const PDFObject& object,
                                                                                  PDFObjectReference reference,
                                                                                  const std::function<bool(PDFInteger)>& isObjectNeeded)
{
    const QString invalidStreamMessage = PDFTranslationContext::tr("Object stream %1 is invalid.").arg(reference.objectNumber);

    if (!object.isStream())
    {
        throw PDFException(invalidStreamMessage);
    }

    const PDFStream* objectStream = object.getStream();
    const PDFDictionary* objectStreamDictionary = objectStream->getDictionary();

    const PDFObject& objectStreamType = objectStreamDictionary->get("Type");
    if (!objectStreamType.isName() || objectStreamType.getString() != "ObjStm")
    {
        throw PDFException(invalidStreamMessage);
    }

    const PDFObject& nObject = objectStreamDictionary->get("N");
    const PDFObject& firstObject = objectStreamDictionary->get("First");
    if (!nObject.isInt() || !firstObject.isInt())
    {
        throw PDFException(invalidStreamMessage);
    }

    // Number of objects in object stream dictionary
    const PDFInteger n = nObject.getInteger();
    const PDFInteger first = firstObject.getInteger();

    QByteArray objectStreamData = PDFStreamFilterStorage::getDecodedStream(objectStream, m_securityHandler.data());
    // Every header pair needs at least three bytes (e.g. "1 0").
    // Check before reserve() and before adding offsets from the file.
    if (first < 0 || first > objectStreamData.size() || n < 0 || n > first / 3)
    {
        throw PDFException(invalidStreamMessage);
    }

    PDFParsingContext::PDFParsingContextGuard guard(context, reference);
    PDFParser parser(objectStreamData, context, PDFParser::AllowStreams);

    std::vector<std::pair<PDFInteger, PDFInteger>> objectNumberAndOffset;
    objectNumberAndOffset.reserve(n);
    for (PDFInteger i = 0; i < n; ++i)
    {
        PDFObject currentObjectNumber = parser.getObject();
        PDFObject currentOffset = parser.getObject();

        if (!currentObjectNumber.isInt() || !currentOffset.isInt())
        {
            throw PDFException(invalidStreamMessage);
        }

        const PDFInteger objectNumber = currentObjectNumber.getInteger();
        const PDFInteger relativeOffset = currentOffset.getInteger();
        if (relativeOffset < 0 || relativeOffset >= objectStreamData.size() - first)
        {
            if (!m_permissive)
            {
                throw PDFException(invalidStreamMessage);
            }

            // Only this object is lost
            if (isObjectNeeded(objectNumber))
            {
                addRepairWarning(invalidStreamMessage);
            }
            continue;
        }
        objectNumberAndOffset.emplace_back(objectNumber, relativeOffset + first);
    }

    std::vector<std::pair<PDFInteger, PDFObject>> result;
    result.reserve(objectNumberAndOffset.size());
    for (const std::pair<PDFInteger, PDFInteger>& item : objectNumberAndOffset)
    {
        if (!isObjectNeeded(item.first))
        {
            continue;
        }

        try
        {
            parser.seek(item.second);
            result.emplace_back(item.first, parser.getObject());
        }
        catch (const PDFException& exception)
        {
            if (!m_permissive)
            {
                throw;
            }

            // Only this object is lost
            addRepairWarning(exception.getMessage());
        }
    }

    return result;
}

void PDFDocumentReader::addRepairWarning(const QString& message)
{
    QMutexLocker lock(&m_mutex);
    m_isRepaired = true;
    m_warnings << message;
}

void PDFDocumentReader::processObjectStreams(PDFXRefTable* xrefTable, PDFObjectStorage::PDFObjects& objects)
{
    // Then process object streams
    std::vector<PDFXRefTable::Entry> objectStreamEntries = xrefTable->getObjectStreamEntries();
    std::set<PDFObjectReference> objectStreams;
    for (const PDFXRefTable::Entry& entry : objectStreamEntries)
    {
        Q_ASSERT(entry.type == PDFXRefTable::EntryType::InObjectStream);
        objectStreams.insert(entry.objectStream);
    }

    // Pairs (object number, object stream) of the objects stored in object
    // streams, sorted, so we can quickly check, if object in the object
    // stream is referenced by the reference table.
    std::vector<std::pair<PDFInteger, PDFObjectReference>> objectsInObjectStreams;
    objectsInObjectStreams.reserve(objectStreamEntries.size());
    for (const PDFXRefTable::Entry& entry : objectStreamEntries)
    {
        objectsInObjectStreams.emplace_back(entry.reference.objectNumber, entry.objectStream);
    }
    std::sort(objectsInObjectStreams.begin(), objectsInObjectStreams.end());

    auto objectFetcher = [this, xrefTable](PDFParsingContext* context, PDFObjectReference reference) { return getObjectFromXrefTable(xrefTable, context, reference); };
    auto processObjectStream = [this, &objectFetcher, &objects, &objectsInObjectStreams] (const PDFObjectReference& objectStreamReference)
    {
        if (m_result != Result::OK)
        {
            return;
        }

        try
        {
            if (objectStreamReference.objectNumber < 0 || objectStreamReference.objectNumber >= static_cast<PDFInteger>(objects.size()))
            {
                throw PDFException(PDFTranslationContext::tr("Object stream %1 not found.").arg(objectStreamReference.objectNumber));
            }

            // Invalid files can reference an object that another worker is
            // replacing. Copy under the same lock used for publishing objects,
            // then keep the stream alive for the entire parsing operation.
            PDFObject object;
            {
                QMutexLocker lock(&m_mutex);
                object = objects[objectStreamReference.objectNumber].object;
            }

            // Objects, which are not referenced by the reference table, are silently ignored.
            auto isObjectNeeded = [&objectsInObjectStreams, objectStreamReference](PDFInteger objectNumber)
            {
                return std::binary_search(objectsInObjectStreams.cbegin(), objectsInObjectStreams.cend(), std::make_pair(objectNumber, objectStreamReference));
            };

            PDFParsingContext context(objectFetcher);
            std::vector<std::pair<PDFInteger, PDFObject>> streamObjects = readObjectStream(&context, object, objectStreamReference, isObjectNeeded);

            QMutexLocker lock(&m_mutex);
            for (std::pair<PDFInteger, PDFObject>& streamObject : streamObjects)
            {
                const PDFInteger objectNumber = streamObject.first;
                if (objectNumber <= 0 || objectNumber >= static_cast<PDFInteger>(objects.size()))
                {
                    throw PDFException(PDFTranslationContext::tr("Object stream %1 is invalid.").arg(objectStreamReference.objectNumber));
                }
                objects[objectNumber].object = qMove(streamObject.second);
            }
        }
        catch (const PDFException& exception)
        {
            if (m_permissive)
            {
                // Other object streams can be read
                addRepairWarning(exception.getMessage());
            }
            else
            {
                QMutexLocker lock(&m_mutex);
                m_result = Result::Failed;
                m_errorMessage = exception.getMessage();
            }
        }
    };

    // Now, we are ready to scan all object streams
    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Unknown, objectStreams.cbegin(), objectStreams.cend(), processObjectStream);
}

PDFDocument PDFDocumentReader::readFromBuffer(const QByteArray& buffer)
{
    bool shouldTryPermissiveReading = true;

    try
    {
        m_source = buffer;

        // FOOTER CHECKING
        //  1) Check, if EOF marking is present
        //  2) Find start of cross reference table
        checkFooter(buffer);
        const PDFInteger firstXrefTableOffset = findXrefTableOffset(buffer);

        // HEADER CHECKING
        //  1) Check if header is present
        //  2) Scan header version
        checkHeader(buffer);

        // Now, we are ready to scan xref table
        PDFXRefTable xrefTable;
        xrefTable.readXRefTable(nullptr, buffer, firstXrefTableOffset);

        if (xrefTable.getSize() == 0)
        {
            throw PDFException(tr("Empty xref table."));
        }

        PDFObjectStorage::PDFObjects objects;
        objects.resize(xrefTable.getSize());

        std::vector<PDFXRefTable::Entry> occupiedEntries = xrefTable.getOccupiedEntries();

        // First, process regular objects
        if (processReferenceTableEntries(&xrefTable, occupiedEntries, objects) != Result::OK)
        {
            // Do not proceed further, if document loading failed
            return PDFDocument();
        }

        if (processSecurityHandler(xrefTable.getTrailerDictionary(), occupiedEntries, objects) == Result::Cancelled)
        {
            return PDFDocument();
        }

        // We are past security inicialization. Do not attempt to restore damaged document from
        // this point. After this point, security is decrypted. If something fails here,
        // then document can't be restored (user can't be asked multiple times for password).
        shouldTryPermissiveReading = !m_securityHandler || m_securityHandler->getMode() == EncryptionMode::None;
        processObjectStreams(&xrefTable, objects);

        if (m_permissive && !shouldTryPermissiveReading && m_result == Result::OK)
        {
            // Encrypted document can't be restored later. Page tree, which can be read, is not changed.
            repairPageTree(xrefTable.getTrailerDictionary(), objects);
        }

        if (m_permissive)
        {
            // Not in the strict mode, which is used to read the objects exactly as they are
            // in the file (incremental update writes objects, which differ from the original).
            convertDirectAnnotations(objects);
        }

        PDFObjectStorage storage(std::move(objects), PDFObject(xrefTable.getTrailerDictionary()), qMove(m_securityHandler));
        // Hash of a large file takes a long time (more than a second for hundreds
        // of megabytes), it is computed in the background, so the document can
        // be shown immediately. Only few functions need it.
        // The function object of std::async stays in the shared state as long as the
        // future exists (it is held by the document), so the buffer is moved out of
        // the lambda and released, when the hash is computed. Otherwise, the whole
        // file would be held in the memory together with the document.
        // (init capture, a simple capture of the buffer would be constant and it can't be moved).
        std::shared_future<QByteArray> sourceDataHash = std::async(std::launch::async, [sourceData = buffer]() mutable
        {
            const QByteArray data = std::move(sourceData);
            return hash(data);
        }).share();
        return PDFDocument(std::move(storage), m_version, std::move(sourceDataHash));
    }
    catch (const PDFException &parserException)
    {
        m_result = Result::Failed;
        m_errorMessage = parserException.getMessage();
        m_warnings << m_errorMessage;
    }
    catch (const std::bad_alloc&)
    {
        m_result = Result::Failed;
        m_errorMessage = tr("Not enough memory to read the document.");
        m_warnings << m_errorMessage;
    }

    if (m_result == Result::Failed && m_permissive && shouldTryPermissiveReading)
    {
        return readDamagedDocumentFromBuffer(buffer);
    }

    return PDFDocument();
}

QByteArray PDFDocumentReader::hash(const QByteArray& sourceData)
{
    return QCryptographicHash::hash(sourceData, QCryptographicHash::Sha256);
}

std::vector<std::pair<int, int>> PDFDocumentReader::findObjectByteOffsets(const QByteArray& buffer) const
{
    std::vector<std::pair<int, int>> offsets;
    int lastOffset = 0;
    const int shift = static_cast<int>(std::strlen(PDF_OBJECT_END_MARK));
    while (lastOffset < buffer.size())
    {
        int offset = buffer.indexOf(PDF_OBJECT_END_MARK, lastOffset);

        // Object end mark was not found
        if (offset == -1)
        {
            break;
        }

        offset += shift;

        int startOffset = buffer.indexOf(PDF_OBJECT_START_MARK, lastOffset);
        if (startOffset != -1 && startOffset < offset)
        {
            --startOffset;

            // Skip whitespace between obj and generation number
            while (startOffset >= 0 && PDFLexicalAnalyzer::isWhitespace(buffer[startOffset]))
            {
                --startOffset;
            }

            // Skip generation number
            while (startOffset >= 0 && std::isdigit(buffer[startOffset]))
            {
                --startOffset;
            }

            // Skip whitespace between generation number and object number
            while (startOffset >= 0 && PDFLexicalAnalyzer::isWhitespace(buffer[startOffset]))
            {
                --startOffset;
            }

            // Skip object number
            while (startOffset >= 0 && std::isdigit(buffer[startOffset]))
            {
                --startOffset;
            }

            ++startOffset;

            if (startOffset < offset)
            {
                offsets.emplace_back(startOffset, offset);
            }
        }

        lastOffset = offset;
    }

    return offsets;
}

bool PDFDocumentReader::restoreObjects(std::map<PDFObjectReference, PDFObject>& restoredObjects,
                                       std::map<PDFObjectReference, int>& restoredObjectOffsets,
                                       const std::vector<std::pair<int, int>>& offsets)
{
    QMutex restoredObjectsMutex;
    std::atomic_bool succesfull = true;

    // File with incremental updates contains more versions of an object, the
    // newest one is the last one in the file. Objects are parsed by more threads.
    restoredObjectOffsets.clear();

    auto getObject = [&restoredObjects, &restoredObjectsMutex](PDFParsingContext*, PDFObjectReference reference)
    {
        QMutexLocker lock(&restoredObjectsMutex);

        auto it = restoredObjects.find(reference);
        if (it != restoredObjects.cend())
        {
            return it->second;
        }

        return PDFObject();
    };

    auto processOffsetEntry = [&, this](const std::pair<int, int>& offset)
    {
        PDFParsingContext context(getObject);
        const int startOffset = offset.first;
        const int endOffset = offset.second;

        Q_ASSERT(startOffset >= 0 && startOffset < m_source.size());
        Q_ASSERT(endOffset >= 0 && endOffset <= m_source.size());
        Q_ASSERT(startOffset <= endOffset);

        try
        {
            const char* begin = m_source.constData() + startOffset;
            const char* end = m_source.constData() + endOffset;

            PDFParser parser(begin, end, &context, PDFParser::AllowStreams);
            PDFObject objectNumberObject = parser.getObject();
            PDFObject objectGenerationObject = parser.getObject();
            parser.fetchCommand(PDF_OBJECT_START_MARK);
            PDFObject object = parser.getObject();

            if (objectNumberObject.isInt() && objectGenerationObject.isInt() && !object.isNull())
            {
                PDFObjectReference reference(objectNumberObject.getInteger(), objectGenerationObject.getInteger());
                if (reference.isValid() && reference.objectNumber >= 0 && reference.objectNumber <= PDFXRefTable::MAXIMAL_OBJECT_NUMBER)
                {
                    QMutexLocker lock(&restoredObjectsMutex);
                    auto it = restoredObjectOffsets.find(reference);
                    if (it == restoredObjectOffsets.end() || it->second < startOffset)
                    {
                        restoredObjectOffsets[reference] = startOffset;
                        restoredObjects[reference] = qMove(object);
                    }
                }
            }
        }
        catch (const PDFException&)
        {
            // Do nothing
            succesfull = false;
        }
    };
    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Unknown, offsets.cbegin(), offsets.cend(), processOffsetEntry);
    return succesfull;
}

PDFObject PDFDocumentReader::completeDamagedTrailerDictionary(const PDFObject& trailerDictionaryObject,
                                                              const std::map<PDFObjectReference, PDFObject>& restoredObjects,
                                                              const std::map<PDFObjectReference, int>& restoredObjectOffsets)
{
    // Newest cross-reference stream is the last one in the file
    std::map<int, const PDFDictionary*, std::greater<int>> dictionaries;
    for (const auto& objectItem : restoredObjects)
    {
        if (!objectItem.second.isStream())
        {
            continue;
        }

        const PDFDictionary* dictionary = objectItem.second.getStream()->getDictionary();
        const PDFObject& type = dictionary->get("Type");
        auto it = restoredObjectOffsets.find(objectItem.first);
        if (type.isName() && type.getString() == "XRef" && it != restoredObjectOffsets.end())
        {
            dictionaries[it->second] = dictionary;
        }
    }

    PDFDictionaryBuilder builder(*trailerDictionaryObject.getDictionary());
    for (const auto& dictionaryItem : dictionaries)
    {
        for (const char* key : { "Root", "Encrypt", "Info", "ID" })
        {
            const PDFObject& value = dictionaryItem.second->get(key);
            if (!value.isNull() && !builder.hasKey(key))
            {
                builder.setEntry(PDFInplaceOrMemoryString(key), value);
            }
        }
    }

    return PDFObject::createDictionary(std::move(builder));
}

void PDFDocumentReader::expandDamagedObjectStreams(PDFObjectStorage::PDFObjects& objects, std::vector<int>& objectOffsets, bool isOlderObjectReplaced)
{
    std::vector<std::pair<int, PDFObjectReference>> objectStreams;
    for (size_t i = 0; i < objects.size(); ++i)
    {
        if (objects[i].object.isStream())
        {
            const PDFObject& type = objects[i].object.getStream()->getDictionary()->get("Type");
            if (type.isName() && type.getString() == "ObjStm")
            {
                objectStreams.emplace_back(objectOffsets[i], PDFObjectReference(PDFInteger(i), objects[i].generation));
            }
        }
    }

    // Newer streams are later in the file, their objects replace the older ones
    std::sort(objectStreams.begin(), objectStreams.end());

    std::vector<bool> isFromObjectStream(objects.size(), false);
    for (const std::pair<int, PDFObjectReference>& objectStream : objectStreams)
    {
        const int streamOffset = objectStream.first;
        auto isObjectNeeded = [&](PDFInteger objectNumber)
        {
            if (objectNumber <= 0 || objectNumber > PDFXRefTable::MAXIMAL_OBJECT_NUMBER)
            {
                return false;
            }

            const size_t index = static_cast<size_t>(objectNumber);
            return index >= objects.size() ||
                   objects[index].object.isNull() ||
                   isFromObjectStream[index] ||
                   (isOlderObjectReplaced && objectOffsets[index] < streamOffset);
        };

        try
        {
            const PDFObject object = objects[objectStream.second.objectNumber].object;
            PDFParsingContext context([](PDFParsingContext*, PDFObjectReference) { return PDFObject(); });
            std::vector<std::pair<PDFInteger, PDFObject>> streamObjects = readObjectStream(&context, object, objectStream.second, isObjectNeeded);

            for (std::pair<PDFInteger, PDFObject>& streamObject : streamObjects)
            {
                const size_t index = static_cast<size_t>(streamObject.first);
                if (index >= objects.size())
                {
                    objects.resize(index + 1);
                    objectOffsets.resize(index + 1, -1);
                    isFromObjectStream.resize(index + 1, false);
                }

                objects[index] = PDFObjectStorage::Entry(0, qMove(streamObject.second));
                objectOffsets[index] = streamOffset;
                isFromObjectStream[index] = true;
            }
        }
        catch (const PDFException& exception)
        {
            // Other object streams can be read
            addRepairWarning(exception.getMessage());
        }
    }
}

PDFObject PDFDocumentReader::findDamagedCatalog(const PDFObject& trailerDictionaryObject,
                                                const PDFObjectStorage::PDFObjects& objects,
                                                const std::vector<int>& objectOffsets) const
{
    const PDFObject& root = trailerDictionaryObject.getDictionary()->get("Root");
    if (root.isDictionary())
    {
        return trailerDictionaryObject;
    }

    if (root.isReference())
    {
        const PDFObjectReference reference = root.getReference();
        if (reference.objectNumber >= 0 && reference.objectNumber < PDFInteger(objects.size()) &&
            objects[reference.objectNumber].generation == reference.generation &&
            objects[reference.objectNumber].object.isDictionary())
        {
            return trailerDictionaryObject;
        }
    }

    // Catalog is not found by the trailer dictionary, use the newest one
    PDFObjectReference catalogReference;
    int catalogOffset = -1;
    for (size_t i = 0; i < objects.size(); ++i)
    {
        if (!objects[i].object.isDictionary())
        {
            continue;
        }

        const PDFDictionary* dictionary = objects[i].object.getDictionary();
        if (m_securityHandler->getMode() == EncryptionMode::None &&
            dictionary->hasKey("Filter") && dictionary->hasKey("O") && dictionary->hasKey("U") && dictionary->hasKey("P"))
        {
            // Document is encrypted, but the trailer dictionary with the document id is lost
            return trailerDictionaryObject;
        }

        const PDFObject& type = dictionary->get("Type");
        if (type.isName() && type.getString() == "Catalog" && dictionary->hasKey("Pages") && objectOffsets[i] >= catalogOffset)
        {
            catalogOffset = objectOffsets[i];
            catalogReference = PDFObjectReference(PDFInteger(i), objects[i].generation);
        }
    }

    if (!catalogReference.isValid())
    {
        return trailerDictionaryObject;
    }

    PDFDictionaryBuilder builder(*trailerDictionaryObject.getDictionary());
    builder.setEntry(PDFInplaceOrMemoryString("Root"), PDFObject::createReference(catalogReference));
    return PDFObject::createDictionary(std::move(builder));
}

void PDFDocumentReader::repairPageTree(const PDFObject& trailerDictionaryObject, PDFObjectStorage::PDFObjects& objects)
{
    auto getObject = [&objects](const PDFObject& object) -> PDFObject
    {
        if (!object.isReference())
        {
            return object;
        }

        const PDFObjectReference reference = object.getReference();
        if (reference.objectNumber >= 0 && reference.objectNumber < PDFInteger(objects.size()) &&
            objects[reference.objectNumber].generation == reference.generation)
        {
            return objects[reference.objectNumber].object;
        }

        return PDFObject();
    };

    auto addObject = [&objects](PDFObject object) -> PDFObjectReference
    {
        objects.emplace_back(0, qMove(object));
        return PDFObjectReference(PDFInteger(objects.size() - 1), 0);
    };

    const PDFDictionary* trailerDictionary = trailerDictionaryObject.isStream() ? trailerDictionaryObject.getStream()->getDictionary() : trailerDictionaryObject.getDictionary();
    const PDFObject catalog = getObject(trailerDictionary->get("Root"));
    if (!catalog.isDictionary())
    {
        return;
    }

    const PDFObject root = catalog.getDictionary()->get("Pages");
    if (!root.isReference())
    {
        return;
    }

    struct Node
    {
        PDFObjectReference reference;
        size_t parentIndex = 0;
        PDFInteger pageCount = 0;
    };

    // Nodes of the page tree (without pages), parents are always before their kids
    std::vector<Node> nodes = { Node{ root.getReference(), 0, 0 } };
    std::set<PDFObjectReference> visitedReferences = { root.getReference() };
    bool isChanged = false;

    for (size_t nodeIndex = 0; nodeIndex < nodes.size(); ++nodeIndex)
    {
        const PDFObjectReference nodeReference = nodes[nodeIndex].reference;
        const PDFObject nodeObject = getObject(PDFObject::createReference(nodeReference));
        if (!nodeObject.isDictionary())
        {
            // It can be only the root, kids are checked below
            return;
        }

        const PDFDictionary* nodeDictionary = nodeObject.getDictionary();
        if (PDFPage::getPageTreeNodeType(nodeDictionary, getObject(nodeDictionary->get("Type"))) != "Pages")
        {
            return;
        }

        const PDFObject kids = getObject(nodeDictionary->get("Kids"));
        PDFArrayBuilder kidsBuilder;
        bool isNodeChanged = !kids.isArray();

        const size_t kidsCount = kids.isArray() ? kids.getArray()->getCount() : 0;
        for (size_t i = 0; i < kidsCount; ++i)
        {
            const PDFObject& kid = kids.getArray()->getItem(i);
            const PDFObject kidObject = getObject(kid);

            QByteArray kidType;
            if (kidObject.isDictionary())
            {
                kidType = PDFPage::getPageTreeNodeType(kidObject.getDictionary(), getObject(kidObject.getDictionary()->get("Type")));
            }

            const bool isPage = kidType == "Page";
            const bool isVisited = kid.isReference() && visitedReferences.count(kid.getReference());
            if ((!isPage && kidType != "Pages") || (!isPage && isVisited))
            {
                // Page can't be read, or the same part of the tree is here again
                isNodeChanged = true;
                continue;
            }

            PDFObjectReference kidReference;
            if (kid.isReference() && !isVisited)
            {
                kidReference = kid.getReference();
            }
            else
            {
                // Each page must be an object, which is used only once. Annotations
                // stay on the first of the repeated pages, they belong to one page.
                PDFDictionaryBuilder kidBuilder(*kidObject.getDictionary());
                kidBuilder.setEntry(PDFInplaceOrMemoryString("Parent"), PDFObject::createReference(nodeReference));
                if (isVisited)
                {
                    kidBuilder.removeEntry("Annots");
                }
                kidReference = addObject(PDFObject::createDictionary(std::move(kidBuilder)));
                isNodeChanged = true;
            }

            visitedReferences.insert(kidReference);
            kidsBuilder.appendItem(PDFObject::createReference(kidReference));

            if (isPage)
            {
                ++nodes[nodeIndex].pageCount;
            }
            else
            {
                nodes.push_back(Node{ kidReference, nodeIndex, 0 });
            }
        }

        if (isNodeChanged)
        {
            PDFDictionaryBuilder nodeBuilder(*nodeDictionary);
            nodeBuilder.setEntry(PDFInplaceOrMemoryString("Kids"), PDFObject::createArray(std::move(kidsBuilder)));
            objects[nodeReference.objectNumber].object = PDFObject::createDictionary(std::move(nodeBuilder));
            isChanged = true;
        }
    }

    if (!isChanged)
    {
        return;
    }

    addRepairWarning(PDFTranslationContext::tr("Page tree is damaged, some pages can be missing."));

    for (size_t nodeIndex = nodes.size() - 1; nodeIndex > 0; --nodeIndex)
    {
        nodes[nodes[nodeIndex].parentIndex].pageCount += nodes[nodeIndex].pageCount;
    }

    if (nodes.front().pageCount == 0)
    {
        throw PDFException(PDFTranslationContext::tr("Document has no readable pages."));
    }

    for (const Node& node : nodes)
    {
        PDFObject& nodeObject = objects[node.reference.objectNumber].object;
        const PDFObject count = getObject(nodeObject.getDictionary()->get("Count"));
        if (!count.isInt() || count.getInteger() != node.pageCount)
        {
            PDFDictionaryBuilder nodeBuilder(*nodeObject.getDictionary());
            nodeBuilder.setEntry(PDFInplaceOrMemoryString("Count"), PDFObject::createInteger(node.pageCount));
            nodeObject = PDFObject::createDictionary(std::move(nodeBuilder));
        }
    }
}

void PDFDocumentReader::convertDirectAnnotations(PDFObjectStorage::PDFObjects& objects)
{
    const size_t count = objects.size();
    for (size_t i = 0; i < count; ++i)
    {
        if (!objects[i].object.isDictionary())
        {
            continue;
        }

        const PDFObject pageObject = objects[i].object;
        const PDFDictionary* pageDictionary = pageObject.getDictionary();
        const PDFObject& type = pageDictionary->get("Type");
        if (!type.isNull() && !(type.isName() && type.getString() == "Page"))
        {
            continue;
        }

        // Array of the annotations can be a separate object
        PDFObject annotations = pageDictionary->get("Annots");
        size_t arrayIndex = 0;
        if (annotations.isReference())
        {
            const PDFObjectReference reference = annotations.getReference();
            if (reference.objectNumber <= 0 || reference.objectNumber >= PDFInteger(count) ||
                objects[reference.objectNumber].generation != reference.generation)
            {
                continue;
            }

            arrayIndex = static_cast<size_t>(reference.objectNumber);
            annotations = objects[arrayIndex].object;
        }

        if (!annotations.isArray())
        {
            continue;
        }

        const PDFArray* annotationsArray = annotations.getArray();
        auto isDirectAnnotation = [](const PDFObject& item) { return item.isDictionary() && item.getDictionary()->hasKey("Subtype"); };
        if (std::none_of(annotationsArray->begin(), annotationsArray->end(), isDirectAnnotation))
        {
            continue;
        }

        PDFArrayBuilder builder;
        for (size_t itemIndex = 0; itemIndex < annotationsArray->getCount(); ++itemIndex)
        {
            const PDFObject& item = annotationsArray->getItem(itemIndex);
            if (isDirectAnnotation(item))
            {
                objects.emplace_back(0, item);
                builder.appendItem(PDFObject::createReference(PDFObjectReference(PDFInteger(objects.size() - 1), 0)));
            }
            else
            {
                builder.appendItem(item);
            }
        }

        PDFObject convertedAnnotations = PDFObject::createArray(std::move(builder));
        if (arrayIndex > 0)
        {
            objects[arrayIndex].object = qMove(convertedAnnotations);
        }
        else
        {
            PDFDictionaryBuilder pageBuilder(*pageDictionary);
            pageBuilder.setEntry(PDFInplaceOrMemoryString("Annots"), qMove(convertedAnnotations));
            objects[i].object = PDFObject::createDictionary(std::move(pageBuilder));
        }
    }
}

PDFDocument PDFDocumentReader::readDamagedDocumentFromBuffer(const QByteArray& buffer)
{
    try
    {
        m_result = Result::OK;

        // Try to reconstruct trailer dictionary
        std::map<PDFObjectReference, PDFObject> restoredObjects;
        std::map<PDFObjectReference, int> restoredObjectOffsets;

        PDFObject trailerDictionaryObject = readDamagedTrailerDictionary();
        if (!trailerDictionaryObject.isDictionary())
        {
            throw PDFException(PDFTranslationContext::tr("Trailer dictionary is not valid."));
        }

        // Jakub Melka: Try to parse objects - read offsets of objects. We must probably
        // try second pass, if some streams have referenced objects.
        std::vector<std::pair<int, int>> offsets = findObjectByteOffsets(buffer);
        if (!restoreObjects(restoredObjects, restoredObjectOffsets, offsets))
        {
            restoreObjects(restoredObjects, restoredObjectOffsets, offsets);
        }

        // Files with cross-reference streams have no trailer dictionary, its entries
        // are in the dictionary of the cross-reference stream.
        const bool hasTrailerRoot = trailerDictionaryObject.getDictionary()->hasKey("Root");
        if (!hasTrailerRoot)
        {
            trailerDictionaryObject = completeDamagedTrailerDictionary(trailerDictionaryObject, restoredObjects, restoredObjectOffsets);
        }

        // We will create security handler.
        PDFObjectStorage::PDFObjects objects;
        std::vector<int> objectOffsets;
        std::vector<PDFXRefTable::Entry> occupiedEntries;

        if (!restoredObjects.empty())
        {
            objects.resize(restoredObjects.rbegin()->first.objectNumber + 1);
            objectOffsets.resize(objects.size(), -1);

            for (auto& objectItem : restoredObjects)
            {
                PDFObjectReference reference = objectItem.first;
                PDFObjectStorage::Entry& entry = objects[reference.objectNumber];
                entry.generation = reference.generation;
                entry.object = qMove(objectItem.second);
                objectOffsets[reference.objectNumber] = restoredObjectOffsets[reference];
            }
        }

        // Objects are decrypted by the entries, there is exactly one entry for each object
        for (size_t i = 0; i < objects.size(); ++i)
        {
            if (!objects[i].object.isNull())
            {
                PDFXRefTable::Entry entry;
                entry.reference = PDFObjectReference(PDFInteger(i), objects[i].generation);
                entry.type = PDFXRefTable::EntryType::Occupied;
                occupiedEntries.push_back(entry);
            }
        }

        if (processSecurityHandler(trailerDictionaryObject, occupiedEntries, objects) == Result::Cancelled)
        {
            return PDFDocument();
        }

        expandDamagedObjectStreams(objects, objectOffsets, !hasTrailerRoot);
        trailerDictionaryObject = findDamagedCatalog(trailerDictionaryObject, objects, objectOffsets);
        repairPageTree(trailerDictionaryObject, objects);
        convertDirectAnnotations(objects);

        // Header is not checked, if the error is found before it is read. The version
        // is written into the header of the saved document, so it must be valid.
        if (!m_version.isValid())
        {
            try
            {
                checkHeader(buffer);
            }
            catch (const PDFException&)
            {
                m_version = PDFVersion(1, 7);
            }
        }

        PDFObjectStorage storage(std::move(objects), PDFObject(trailerDictionaryObject), qMove(m_securityHandler));
        m_isRepaired = true;
        return PDFDocument(std::move(storage), m_version, QByteArray());
    }
    catch (const PDFException &parserException)
    {
        m_result = Result::Failed;
        m_warnings << parserException.getMessage();
    }
    catch (const std::bad_alloc&)
    {
        m_result = Result::Failed;
        m_errorMessage = PDFTranslationContext::tr("Not enough memory to read the document.");
        m_warnings << m_errorMessage;
    }

    return PDFDocument();
}

QByteArray PDFDocumentReader::readAllFromDevice(QIODevice* device)
{
    if (!device->isSequential())
    {
        const qint64 remainingSize = device->size() - device->pos();
        if (remainingSize > 0 && remainingSize < std::numeric_limits<qsizetype>::max())
        {
            QByteArray result(qsizetype(remainingSize), Qt::Uninitialized);
            qint64 readSize = 0;
            while (readSize < remainingSize)
            {
                const qint64 currentReadSize = device->read(result.data() + readSize, remainingSize - readSize);
                if (currentReadSize <= 0)
                {
                    break;
                }
                readSize += currentReadSize;
            }

            if (readSize < remainingSize)
            {
                // Device is shorter than its size (or an error occurred), data read so far are returned
                result.truncate(qsizetype(readSize));
            }

            return result;
        }
    }

    return device->readAll();
}

void PDFDocumentReader::reset()
{
    m_result = Result::OK;
    m_isRepaired = false;
    m_errorMessage = QString();
    m_version = PDFVersion();
    m_source = QByteArray();
    m_securityHandler = nullptr;
}

int PDFDocumentReader::findFromEnd(const char* what, const QByteArray& byteArray, int limit)
{
    if (byteArray.isEmpty())
    {
        // Byte array is empty, no value found
        return FIND_NOT_FOUND_RESULT;
    }

    const int size = byteArray.size();
    const int adjustedLimit = qMin(byteArray.size(), limit);
    const int whatLength = static_cast<int>(std::strlen(what));

    if (adjustedLimit < whatLength)
    {
        // Buffer is smaller than scan string
        return FIND_NOT_FOUND_RESULT;
    }

    auto itBegin = std::next(byteArray.cbegin(), size - adjustedLimit);
    auto itEnd = byteArray.cend();
    auto it = std::find_end(itBegin, itEnd, what, std::next(what, whatLength));

    if (it != byteArray.cend())
    {
        return std::distance(byteArray.cbegin(), it);
    }

    return FIND_NOT_FOUND_RESULT;
}

void PDFDocumentReader::progressStart(size_t stepCount, QString text)
{
    if (m_progress)
    {
        ProgressStartupInfo info;
        info.showDialog = !text.isEmpty();
        info.text = qMove(text);

        m_progress->start(stepCount, qMove(info));
    }
}

void PDFDocumentReader::progressStep()
{
    if (m_progress)
    {
        m_progress->step();
    }
}

void PDFDocumentReader::progressFinish()
{
    if (m_progress)
    {
        m_progress->finish();
    }
}

}   // namespace pdf
