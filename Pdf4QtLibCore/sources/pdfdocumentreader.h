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

#ifndef PDFDOCUMENTREADER_H
#define PDFDOCUMENTREADER_H

#include "pdfglobal.h"
#include "pdfdocument.h"
#include "pdfprogress.h"
#include "pdfxreftable.h"

#include <QMutex>
#include <QIODevice>

#include <map>
#include <set>

namespace pdf
{
class PDFXRefTable;
class PDFParsingContext;

/// This class is a reader of PDF document from various devices (file, io device,
/// byte buffer). This class doesn't throw exceptions, to check errors, use
/// appropriate functions.
class PDF4QTLIBCORESHARED_EXPORT PDFDocumentReader
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFDocumentReader)

public:
    explicit PDFDocumentReader(PDFProgress* progress, const std::function<QString(bool*)>& getPasswordCallback, bool permissive, bool authorizeOwnerOnly);

    constexpr inline PDFDocumentReader(const PDFDocumentReader&) = delete;
    constexpr inline PDFDocumentReader(PDFDocumentReader&&) = delete;
    constexpr inline PDFDocumentReader& operator=(const PDFDocumentReader&) = delete;
    constexpr inline PDFDocumentReader& operator=(PDFDocumentReader&&) = delete;

    enum class Result
    {
        OK,         ///< Document was successfully loaded
        Failed,     ///< Error occured during document reading
        Cancelled   ///< User cancelled document reading
    };

    /// Reads a PDF document from the specified file. If file doesn't exist,
    /// cannot be opened or contain invalid pdf, empty PDF file is returned.
    /// No exception is thrown.
    PDFDocument readFromFile(const QString& fileName);

    /// Reads a PDF document from the specified device. If device is not opened
    /// for reading, then function tries it to open for reading. If it is opened,
    /// but not for reading, empty PDF document is returned. This also occurs
    /// when incorrect PDF is read. No exception is thrown.
    PDFDocument readFromDevice(QIODevice* device);

    /// Reads a PDF document from the specified buffer (byte array). If incorrect
    /// PDF is read, then empty PDF document is returned. No exception is thrown.
    PDFDocument readFromBuffer(const QByteArray& buffer);

    /// Sets an authorized security handler. If the document has the same encryption, then the
    /// authorization of this handler is used and the user is not asked for the password. It
    /// is used to read data, which were created from a document, which is already opened.
    /// \param securityHandler Authorized security handler (can be nullptr), it must exist
    ///        until the document is read
    void setAuthorizedSecurityHandler(const PDFSecurityHandler* securityHandler) { m_authorizedSecurityHandler = securityHandler; }

    /// Returns security handler of the document, which could not be read (for example, because
    /// the password is not known). Handler of the read document is in the storage of the document.
    const PDFSecurityHandler* getUnauthorizedSecurityHandler() const { return m_securityHandler.data(); }

    /// Returns result code for reading document from the device
    Result getReadingResult() const { return m_result; }

    /// Returns error message, if document reading was unsuccessfull
    const QString& getErrorMessage() const { return m_errorMessage; }

    /// Get source data of the document
    const QByteArray& getSource() const { return m_source; }

    /// Returns warning messages
    const QStringList& getWarnings() const { return m_warnings; }

    /// Returns true, if the document was damaged and it was reconstructed from the
    /// objects found in the file, or some objects can't be read. Some content of the
    /// original file can be missing, so it should not be overwritten silently.
    bool isRepaired() const { return m_isRepaired; }

    static QByteArray hash(const QByteArray& sourceData);

private:
    static constexpr const int FIND_NOT_FOUND_RESULT = -1;

    /// Resets the internal state and prepares it for new reading cycle
    void reset();

    /// Reads all remaining data of the device. Data of a device of a known size
    /// (a file) are read into a buffer of the exact size - the buffer created
    /// by QIODevice::readAll for a 300 MB file has a capacity of 512 MB.
    /// \param device Device opened for reading
    static QByteArray readAllFromDevice(QIODevice* device);

    /// Find a last string in the byte array, scan only \p limit bytes. If string
    /// is not found, then FIND_NOT_FOUND_RESULT is returned, if it is found, then
    /// it position from the beginning of byte array is returned.
    /// \param what String to be found
    /// \param byteArray Byte array to be scanned from the end
    /// \param limit Scan up to this value bytes from the end
    /// \returns Position of string, or FIND_NOT_FOUND_RESULT
    int findFromEnd(const char* what, const QByteArray& byteArray, int limit);

    void checkFooter(const QByteArray& buffer);
    void checkHeader(const QByteArray& buffer);
    PDFInteger findXrefTableOffset(const QByteArray& buffer);
    Result processReferenceTableEntries(PDFXRefTable* xrefTable, const std::vector<PDFXRefTable::Entry>& occupiedEntries, PDFObjectStorage::PDFObjects& objects);
    Result processSecurityHandler(const PDFObject& trailerDictionaryObject, const std::vector<PDFXRefTable::Entry>& occupiedEntries, PDFObjectStorage::PDFObjects& objects);
    void processObjectStreams(PDFXRefTable* xrefTable, PDFObjectStorage::PDFObjects& objects);

    /// Reads objects from the object stream, returns pairs of the object number and the object.
    /// Throws exception, if the stream is invalid. Objects, which can't be read, are only
    /// left out in the permissive mode.
    /// \param context Context
    /// \param object Object stream (decrypted)
    /// \param reference Reference to the object stream
    /// \param isObjectNeeded Function deciding by the object number, if the object is read
    std::vector<std::pair<PDFInteger, PDFObject>> readObjectStream(PDFParsingContext* context,
                                                                   const PDFObject& object,
                                                                   PDFObjectReference reference,
                                                                   const std::function<bool(PDFInteger)>& isObjectNeeded);

    /// Adds a warning about a content of the file, which can't be read or which had
    /// to be repaired. Can be called from more threads.
    /// \param message Message
    void addRepairWarning(const QString& message);

    /// This function fetches object from the buffer from the specified offset.
    /// Can throw exception, returns a pair of scanned reference and object content.
    /// \param context Context
    /// \param offset Offset
    /// \param reference Reference to parsed object
    /// \param isEndMarkRequired Throw exception, if the end mark of the object is missing
    PDFObject getObject(PDFParsingContext* context, PDFInteger offset, PDFObjectReference reference, bool isEndMarkRequired = true) const;

    /// Tries to restore objects, which can't be read at the offset from the reference table
    /// (missing end mark of the object, wrong offset). Other objects are not changed.
    /// \param xrefTable Reference table
    /// \param failedEntries Entries of the objects, which can't be read
    /// \param objects Objects of the document
    void restoreFailedObjects(PDFXRefTable* xrefTable, const std::vector<PDFXRefTable::Entry>& failedEntries, PDFObjectStorage::PDFObjects& objects);

    /// Finds starts of the given objects in the whole file. Returns pairs of the start
    /// offset and the offset of the end of the file.
    /// \param references References to the objects
    std::vector<std::pair<int, int>> findObjectStartOffsets(const std::set<PDFObjectReference>& references) const;

    /// Tries to restore objects from object list. This function can be used in multiple pass, because
    /// for example streams, can have length defined in referred object. If such is the case, then
    /// second pass is needed. Returns true, if all object were correctly read.
    /// \param restoredObjects Map of restored objects
    /// \param[out] restoredObjectOffsets Offsets of the restored objects
    /// \param offsets Offsets, from which are objects being read
    bool restoreObjects(std::map<PDFObjectReference, PDFObject>& restoredObjects,
                        std::map<PDFObjectReference, int>& restoredObjectOffsets,
                        const std::vector<std::pair<int, int>>& offsets);

    /// Fetch object from reference table
    PDFObject getObjectFromXrefTable(PDFXRefTable* xrefTable, PDFParsingContext* context, PDFObjectReference reference) const;

    /// Tries to read damaged trailer dictionary
    PDFObject readDamagedTrailerDictionary() const;

    /// Fills missing entries of the damaged trailer dictionary (catalog, encryption, document
    /// information and id) from the dictionaries of the restored cross-reference streams.
    /// \param trailerDictionaryObject Trailer dictionary
    /// \param restoredObjects Restored objects
    /// \param restoredObjectOffsets Offsets of the restored objects
    static PDFObject completeDamagedTrailerDictionary(const PDFObject& trailerDictionaryObject,
                                                      const std::map<PDFObjectReference, PDFObject>& restoredObjects,
                                                      const std::map<PDFObjectReference, int>& restoredObjectOffsets);

    /// Reads objects of all object streams of the damaged document (without the reference table)
    /// \param objects Objects of the document (decrypted)
    /// \param objectOffsets Offsets of the objects in the file (offset of the object stream for objects in it)
    /// \param isOlderObjectReplaced Replace also objects stored directly in the file before the object stream
    void expandDamagedObjectStreams(PDFObjectStorage::PDFObjects& objects, std::vector<int>& objectOffsets, bool isOlderObjectReplaced);

    /// Returns trailer dictionary referencing the newest catalog found in the objects, if
    /// the catalog is not found by the original trailer dictionary. Otherwise the original
    /// trailer dictionary is returned.
    /// \param trailerDictionaryObject Trailer dictionary
    /// \param objects Objects of the document
    /// \param objectOffsets Offsets of the objects in the file
    PDFObject findDamagedCatalog(const PDFObject& trailerDictionaryObject,
                                 const PDFObjectStorage::PDFObjects& objects,
                                 const std::vector<int>& objectOffsets) const;

    /// Repairs damaged page tree, so it can be read: kids, which can't be read, are removed,
    /// kids written directly in the array are turned into objects and repeated pages are
    /// copied. Page tree, which can be read, is not changed. Throws exception, if no page is left.
    /// \param trailerDictionaryObject Trailer dictionary
    /// \param objects Objects of the document (decrypted)
    void repairPageTree(const PDFObject& trailerDictionaryObject, PDFObjectStorage::PDFObjects& objects);

    /// Turns annotations written directly in the arrays of the annotations of the pages into
    /// objects, because annotations of a page are identified by their references.
    /// \param objects Objects of the document (decrypted)
    static void convertDirectAnnotations(PDFObjectStorage::PDFObjects& objects);

    /// Attempts to read a damaged PDF document from the specified buffer (byte array). If incorrect
    /// PDF is read, then empty PDF document is returned. No exception is thrown.
    PDFDocument readDamagedDocumentFromBuffer(const QByteArray& buffer);

    /// This function is used, when damaged pdf document is being restored. It returns
    /// array of hints, where objects should appear. It constists of pair of start offset,
    /// and end offset. Start offset is always a valid index to the buffer, end offset
    /// can be one index after the buffers end (it is end iterator).
    /// \param buffer Buffer
    std::vector<std::pair<int, int>> findObjectByteOffsets(const QByteArray& buffer) const;

    void progressStart(size_t stepCount, QString text);
    void progressStep();
    void progressFinish();

    /// Mutex for access to variables of this reader from more threads
    /// (providing thread safety)
    QMutex m_mutex;

    /// Result of document reading from the device
    std::atomic<Result> m_result;

    /// In case if error occurs, it is stored here
    QString m_errorMessage;

    /// Version of the scanned file
    PDFVersion m_version;

    /// Callback to obtain password from the user
    std::function<QString(bool*)> m_getPasswordCallback;

    /// Progress indicator
    PDFProgress* m_progress;

    /// Raw document data (byte array containing source data for created document)
    QByteArray m_source;

    /// Security handler
    PDFSecurityHandlerPointer m_securityHandler;

    /// Handler, whose authorization is used for a document of the same encryption
    const PDFSecurityHandler* m_authorizedSecurityHandler = nullptr;

    /// Be permissive when reading, tolerate errors and try to fix broken document
    bool m_permissive;

    /// Authorize as owner only (if owner authorization fails, then whole document
    /// reading fails)
    bool m_authorizeOwnerOnly;

    /// Warnings
    QStringList m_warnings;

    /// Document was damaged, some content can be missing
    bool m_isRepaired = false;
};

}   // namespace pdf

#endif // PDFDOCUMENTREADER_H
