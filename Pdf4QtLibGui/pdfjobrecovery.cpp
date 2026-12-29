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

#include "pdfjobrecovery.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>

#include "pdfdbgheap.h"

namespace pdfviewer
{

PDFJobRecovery::PDFJobRecovery(QString directory) :
    m_directory(directory.isEmpty() ? getDefaultDirectory() : std::move(directory)),
    m_copyFileName(QDir(m_directory).absoluteFilePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".json")))
{

}

PDFJobRecovery::~PDFJobRecovery() = default;

bool PDFJobRecovery::Item::isJobFileNewer() const
{
    const QFileInfo fileInfo(planSet.getFileName());
    return !planSet.getFileName().isEmpty() && fileInfo.exists() && fileInfo.lastModified() > time;
}

bool PDFJobRecovery::Item::isCopyOf(const pdf::PDFPlanSet& job) const
{
    if (!planSet.getFileName().isEmpty() || !job.getFileName().isEmpty())
    {
        return !planSet.getFileName().isEmpty() && !job.getFileName().isEmpty() && pdf::PDFPlanSet::isSameFile(planSet.getFileName(), job.getFileName());
    }

    // A plan could have been added to the copy or removed from it, one common plan is enough
    return std::any_of(job.getFiles().cbegin(), job.getFiles().cend(), [this](const pdf::PDFPlanSetFile& file) { return planSet.indexOf(file.fileName) >= 0; });
}

QString PDFJobRecovery::getDefaultDirectory()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).absoluteFilePath(QStringLiteral("JobRecovery"));
}

QString PDFJobRecovery::getLockFileName(const QString& copyFileName)
{
    return copyFileName + QStringLiteral(".lock");
}

bool PDFJobRecovery::write(const pdf::PDFPlanSet& planSet, const pdf::PDFPlanSet& savedPlanSet)
{
    if (m_writtenPlanSet && *m_writtenPlanSet == planSet && m_writtenSavedPlanSet == savedPlanSet)
    {
        return true;
    }

    if (!QDir().mkpath(m_directory))
    {
        return false;
    }

    if (!m_lock)
    {
        // The lock of a running window is never stale, regardless of its age
        std::unique_ptr<QLockFile> lock = std::make_unique<QLockFile>(getLockFileName(m_copyFileName));
        lock->setStaleLockTime(0);
        if (!lock->tryLock(0))
        {
            return false;
        }
        m_lock = std::move(lock);
    }

    // Paths of the plans are absolute, the copy is not in the directory of the job
    QJsonObject object;
    object.insert(QStringLiteral("jobFile"), planSet.getFileName());
    object.insert(QStringLiteral("time"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    object.insert(QStringLiteral("job"), planSet.toJson(QString()));
    object.insert(QStringLiteral("savedJob"), savedPlanSet.toJson(QString()));
    const QByteArray data = QJsonDocument(object).toJson(QJsonDocument::Compact);

    QSaveFile file(m_copyFileName);
    if (!file.open(QFile::WriteOnly) || file.write(data) != data.size() || !file.commit())
    {
        return false;
    }

    m_writtenPlanSet = planSet;
    m_writtenSavedPlanSet = savedPlanSet;
    return true;
}

void PDFJobRecovery::remove()
{
    if (m_writtenPlanSet)
    {
        QFile::remove(m_copyFileName);
        m_writtenPlanSet = std::nullopt;
    }

    // Unlock removes the lock file
    m_lock.reset();
}

QStringList PDFJobRecovery::getCopyFileNames() const
{
    QStringList result;
    const QFileInfoList files = QDir(m_directory).entryInfoList(QStringList() << QStringLiteral("*.json"), QDir::Files);
    for (const QFileInfo& fileInfo : files)
    {
        const QString copyFileName = fileInfo.absoluteFilePath();
        if (copyFileName == m_copyFileName)
        {
            continue;
        }

        // The lock of a crashed window is stale and it is removed by tryLock
        QLockFile lock(getLockFileName(copyFileName));
        lock.setStaleLockTime(0);
        if (lock.tryLock(0))
        {
            result << copyFileName;
        }
    }
    return result;
}

std::optional<PDFJobRecovery::Item> PDFJobRecovery::read(const QString& copyFileName)
{
    QFile file(copyFileName);
    if (!file.open(QFile::ReadOnly))
    {
        return std::nullopt;
    }

    const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
    std::optional<pdf::PDFPlanSet> planSet = pdf::PDFPlanSet::fromJson(object.value(QStringLiteral("job")).toObject(), QString(), nullptr);
    std::optional<pdf::PDFPlanSet> savedPlanSet = pdf::PDFPlanSet::fromJson(object.value(QStringLiteral("savedJob")).toObject(), QString(), nullptr);
    if (!planSet || !savedPlanSet)
    {
        return std::nullopt;
    }

    const QString jobFileName = object.value(QStringLiteral("jobFile")).toString();
    planSet->setFileName(jobFileName);
    savedPlanSet->setFileName(jobFileName);

    Item item;
    item.copyFileName = copyFileName;
    item.time = QDateTime::fromString(object.value(QStringLiteral("time")).toString(), Qt::ISODateWithMs).toLocalTime();
    item.planSet = std::move(*planSet);
    item.savedPlanSet = std::move(*savedPlanSet);
    return item;
}

std::vector<PDFJobRecovery::Item> PDFJobRecovery::getItems() const
{
    std::vector<Item> items;
    for (const QString& copyFileName : getCopyFileNames())
    {
        if (std::optional<Item> item = read(copyFileName))
        {
            items.push_back(std::move(*item));
        }
    }

    std::sort(items.begin(), items.end(), [](const Item& l, const Item& r) { return l.time > r.time; });
    return items;
}

void PDFJobRecovery::removeItem(const Item& item)
{
    QFile::remove(item.copyFileName);
}

void PDFJobRecovery::removeOldCopies() const
{
    const QDateTime oldestTime = QDateTime::currentDateTime().addDays(-MAX_AGE_DAYS);
    for (const QString& copyFileName : getCopyFileNames())
    {
        if (QFileInfo(copyFileName).lastModified() < oldestTime)
        {
            QFile::remove(copyFileName);
        }
    }
}

}   // namespace pdfviewer
