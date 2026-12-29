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

#include "pdfundoredomanager.h"
#include "pdfdbgheap.h"

namespace pdfviewer
{

PDFUndoRedoManager::PDFUndoRedoManager(QObject* parent) :
    BaseClass(parent)
{

}

PDFUndoRedoManager::~PDFUndoRedoManager()
{

}

void PDFUndoRedoManager::doUndo()
{
    if (!canUndo())
    {
        // Undo operation can't be performed
        return;
    }

    UndoRedoItem item = m_undoSteps.back();
    m_undoSteps.pop_back();
    m_isCurrentSaved = false;
    m_redoSteps.insert(m_redoSteps.begin(), item);
    clampUndoRedoSteps();

    Q_EMIT undoRedoStateChanged();
    Q_EMIT documentChangeRequest(pdf::PDFModifiedDocument(item.oldDocument, nullptr, item.flags));
}

void PDFUndoRedoManager::doRedo()
{
    if (!canRedo())
    {
        // Redo operation can't be performed
        return;
    }

    UndoRedoItem item = m_redoSteps.front();
    m_redoSteps.erase(m_redoSteps.begin());
    m_isCurrentSaved = false;
    m_undoSteps.push_back(item);
    clampUndoRedoSteps();

    Q_EMIT undoRedoStateChanged();
    Q_EMIT documentChangeRequest(pdf::PDFModifiedDocument(item.newDocument, nullptr, item.flags));
}

void PDFUndoRedoManager::clear()
{
    if (canUndo() || canRedo())
    {
        m_undoSteps.clear();
        m_redoSteps.clear();
        Q_EMIT undoRedoStateChanged();
    }
}

void PDFUndoRedoManager::createUndo(pdf::PDFModifiedDocument document, pdf::PDFDocumentPointer oldDocument)
{
    m_undoSteps.emplace_back(oldDocument, document, document.getFlags());
    m_redoSteps.clear();
    m_isCurrentSaved = false;
    clampUndoRedoSteps();
    Q_EMIT undoRedoStateChanged();
}

void PDFUndoRedoManager::setMaximumSteps(size_t undoLimit, size_t redoLimit)
{
    if (m_undoLimit != undoLimit || m_redoLimit != redoLimit)
    {
        m_undoLimit = undoLimit;
        m_redoLimit = redoLimit;
        clampUndoRedoSteps();
        Q_EMIT undoRedoStateChanged();
    }
}

void PDFUndoRedoManager::setMemoryLimit(qint64 memoryLimit)
{
    if (m_memoryLimit != memoryLimit)
    {
        m_memoryLimit = memoryLimit;
        clampUndoRedoSteps();
        Q_EMIT undoRedoStateChanged();
    }
}

qint64 PDFUndoRedoManager::getReplacedDataSize(const pdf::PDFDocument* oldDocument, const pdf::PDFDocument* newDocument)
{
    if (!oldDocument || !newDocument)
    {
        return 0;
    }

    const pdf::PDFObjectStorage::PDFObjects& oldObjects = oldDocument->getStorage().getObjects();
    const pdf::PDFObjectStorage::PDFObjects& newObjects = newDocument->getStorage().getObjects();

    // The array of the objects is copied for each version, unchanged streams are shared
    qint64 size = qint64(oldObjects.size() * sizeof(pdf::PDFObjectStorage::Entry));
    for (size_t i = 0; i < oldObjects.size(); ++i)
    {
        const pdf::PDFObject& oldObject = oldObjects[i].object;
        if (!oldObject.isStream())
        {
            continue;
        }

        const QByteArray* oldData = oldObject.getStream()->getContent();
        const bool isShared = i < newObjects.size() && newObjects[i].object.isStream() && newObjects[i].object.getStream()->getContent()->constData() == oldData->constData();
        if (!isShared)
        {
            size += oldData->size();
        }
    }
    return size;
}

void PDFUndoRedoManager::clampUndoRedoSteps()
{
    if (m_undoSteps.size() > m_undoLimit)
    {
        // We erase from oldest steps to newest
        m_undoSteps.erase(m_undoSteps.begin(), std::next(m_undoSteps.begin(), m_undoSteps.size() - m_undoLimit));
    }

    // The newest steps, which fit into the memory limit, are kept
    qint64 dataSize = 0;
    for (size_t count = 0; count < m_undoSteps.size(); ++count)
    {
        dataSize += m_undoSteps[m_undoSteps.size() - 1 - count].replacedDataSize;
        if (count >= MINIMUM_KEPT_STEPS && dataSize > m_memoryLimit)
        {
            m_undoSteps.erase(m_undoSteps.begin(), std::prev(m_undoSteps.end(), count));
            break;
        }
    }
    if (m_redoSteps.size() > m_redoLimit)
    {
        // Newest steps are erased
        m_redoSteps.resize(m_redoLimit);
    }
}

bool PDFUndoRedoManager::isCurrentSaved() const
{
    return m_isCurrentSaved;
}

void PDFUndoRedoManager::setIsCurrentSaved(bool newIsCurrentSaved)
{
    m_isCurrentSaved = newIsCurrentSaved;
}

}   // namespace pdfviewer
