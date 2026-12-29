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

#ifndef PDFJOBRECOVERY_H
#define PDFJOBRECOVERY_H

#include "pdfviewerglobal.h"
#include "pdfplanset.h"

#include <QString>
#include <QDateTime>

#include <memory>
#include <optional>
#include <vector>

class QLockFile;

namespace pdfviewer
{

/// Recovery copies of the jobs with unsaved changes of the estimator. The copy is written
/// periodically, while the job has unsaved changes, and it is removed, when the job is
/// saved or its changes are discarded. If the application crashes, the copy remains and it
/// is offered to the user, when the application is started again or the job is opened again.
///
/// The copy holds the job with its changes and also the job, as it was in its file before
/// them, so the changes saved into the file by another program in the meantime are merged,
/// not undone (see pdf::PDFPlanSet::merge). Jobs, which were never saved, are recovered too.
///
/// Each window has one copy, whose lock file it holds. Copies of other running windows are
/// not offered. The operating system releases the lock of a crashed window.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFJobRecovery
{
public:
    /// Creates the recovery
    /// \param directory Directory of the copies, if empty, then the default directory is used
    explicit PDFJobRecovery(QString directory = QString());

    /// Releases the lock, the copy stays (it is removed only by \p remove)
    ~PDFJobRecovery();

    PDFJobRecovery(const PDFJobRecovery&) = delete;
    PDFJobRecovery& operator=(const PDFJobRecovery&) = delete;

    /// Copies older than this are removed
    static constexpr int MAX_AGE_DAYS = 30;

    struct PDF4QTLIBGUILIBSHARED_EXPORT Item
    {
        QString copyFileName;           ///< File of the recovery copy
        QDateTime time;                 ///< Time, when the copy was written
        pdf::PDFPlanSet planSet;        ///< Job with the unsaved changes (without a file name, if it was never saved)
        pdf::PDFPlanSet savedPlanSet;   ///< Job without the unsaved changes, as it was in its file

        /// Returns true, if the job file was saved after the copy had been written
        bool isJobFileNewer() const;

        /// Returns true, if it is a copy of the job (the same job file, or the same PDF
        /// files of a job, which was never saved)
        bool isCopyOf(const pdf::PDFPlanSet& job) const;
    };

    /// Returns the default directory of the copies (in the application data)
    static QString getDefaultDirectory();

    /// Writes the copy of this window. Nothing is written, if the job is the same as in
    /// the copy. Returns false, if the copy can't be written.
    /// \param planSet Job with the unsaved changes
    /// \param savedPlanSet Job without the unsaved changes
    bool write(const pdf::PDFPlanSet& planSet, const pdf::PDFPlanSet& savedPlanSet);

    /// Removes the copy of this window
    void remove();

    /// Returns true, if this window has a copy
    bool hasCopy() const { return m_writtenPlanSet.has_value(); }

    /// Returns the copies left by the crashed windows, the newest first. Copies, which
    /// can't be read, are skipped.
    std::vector<Item> getItems() const;

    /// Removes the copy left by a crashed window
    static void removeItem(const Item& item);

    /// Removes the copies left by the crashed windows, which are too old
    void removeOldCopies() const;

private:
    /// Returns the files of the copies, which do not belong to a running window
    QStringList getCopyFileNames() const;

    static QString getLockFileName(const QString& copyFileName);
    static std::optional<Item> read(const QString& copyFileName);

    QString m_directory;
    QString m_copyFileName;
    std::unique_ptr<QLockFile> m_lock;
    std::optional<pdf::PDFPlanSet> m_writtenPlanSet;
    pdf::PDFPlanSet m_writtenSavedPlanSet;
};

}   // namespace pdfviewer

#endif // PDFJOBRECOVERY_H
