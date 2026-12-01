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

#ifndef PDFEXECUTIONPOLICY_H
#define PDFEXECUTIONPOLICY_H

#include "pdfglobal.h"

#include <QMutex>
#include <QScopeGuard>
#include <QSemaphore>
#include <QThreadPool>

#include <atomic>
#include <execution>
#include <exception>
#include <limits>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace pdf
{
struct PDFExecutionPolicyHolder;

/// Defines thread execution policy based on settings and actual number of page content
/// streams being processed. It can regulate number of threads executed at each
/// point, where execution policy is used.
class PDF4QTLIBCORESHARED_EXPORT PDFExecutionPolicy
{
public:

    enum class Scope
    {
        Page,       ///< Used, when we are processing page objects
        Content,    ///< Used, when we are processing objects from page content streams
        Unknown     ///< Unknown scope, usually tries to parallelize
    };

    enum class Strategy
    {
        SingleThreaded,
        PageMultithreaded,
        AlwaysMultithreaded
    };

    /// Sets multithreading strategy
    /// \param strategy Strategy
    static void setStrategy(Strategy strategy);

    /// Determines, if we should parallelize for scope
    /// \param scope Scope for which we want to determine execution policy
    static bool isParallelizing(Scope scope);

    /// Calls the function for each item of the range, in the threads of the thread pool
    /// of the scope, if the scope is parallelized. The calling thread processes the items
    /// too, and it never waits for a task, which has not been started by the thread pool:
    /// such a task is taken back from the queue. So the function never waits for a free
    /// thread of the pool, even if all the threads are occupied - by the caller itself
    /// (nested call of this function from a thread of the pool) or by tasks, which wait
    /// for the caller (the reader of the tokens of a large content stream waits for the
    /// processor of the content, which converts the colors of an image by this function).
    /// Exceptions of the function are rethrown, when all items are processed.
    template<typename ForwardIt, typename UnaryFunction>
    static void execute(Scope scope, ForwardIt first, ForwardIt last, UnaryFunction f)
    {
        if (!isParallelizing(scope))
        {
            std::for_each(first, last, f);
            return;
        }

        const auto distance = std::distance(first, last);
        if (distance < 0 || distance > std::numeric_limits<int>::max())
        {
            throw std::length_error("Too many tasks for the execution policy.");
        }
        const int count = static_cast<int>(distance);
        if (count == 0)
        {
            return;
        }

        int bucketSize = 1;

        // For page scope, we do not divide the tasks into buckets, i.e.
        // each bucket will have size 1. But if we are in a content scope,
        // then we are processing smaller task, so we divide the work
        // into buckets of appropriate size.
        if (scope != Scope::Page)
        {
            const int buckets = 8 * qBound(1, QThread::idealThreadCount(), std::numeric_limits<int>::max() / 8);
            bucketSize = qMax(1, count / buckets);
        }

        const int bucketCount = (count - 1) / bucketSize + 1;
        std::vector<ForwardIt> bucketStarts;
        bucketStarts.reserve(size_t(bucketCount) + 1);
        for (int i = 0; i < bucketCount; ++i)
        {
            bucketStarts.push_back(first);
            std::advance(first, qMin(bucketSize, count - i * bucketSize));
        }
        Q_ASSERT(first == last);
        bucketStarts.push_back(first);

        // Exceptions must reach the calling thread only after every worker has
        // stopped using the callable and the other data on this stack.
        QMutex exceptionMutex;
        std::exception_ptr exception;
        std::atomic<int> nextBucket(0);

        auto processBuckets = [&]()
        {
            for (int bucket = nextBucket.fetch_add(1, std::memory_order_relaxed); bucket < bucketCount;
                 bucket = nextBucket.fetch_add(1, std::memory_order_relaxed))
            {
                for (auto it = bucketStarts[bucket]; it != bucketStarts[bucket + 1]; ++it)
                {
                    try
                    {
                        f(*it);
                    }
                    catch (...)
                    {
                        QMutexLocker lock(&exceptionMutex);
                        if (!exception)
                        {
                            exception = std::current_exception();
                        }
                    }
                }
            }
        };

        {
            QThreadPool* pool = getThreadPool(scope);
            QSemaphore semaphore(0);
            std::vector<std::unique_ptr<QRunnable>> helpers;

            // Helpers, which have not been started yet, are taken back from the queue,
            // the started ones are waited for (they use the data on this stack).
            auto waitGuard = qScopeGuard([&]()
            {
                int startedCount = 0;
                for (const std::unique_ptr<QRunnable>& helper : helpers)
                {
                    if (!pool->tryTake(helper.get()))
                    {
                        ++startedCount;
                    }
                }
                semaphore.acquire(startedCount);
            });

            const int helperCount = qMin(bucketCount - 1, qMax(1, pool->maxThreadCount()));
            helpers.reserve(helperCount);
            for (int i = 0; i < helperCount; ++i)
            {
                std::unique_ptr<QRunnable> helper(QRunnable::create([&semaphore, &processBuckets]()
                {
                    QSemaphoreReleaser semaphoreReleaser(&semaphore, 1);
                    processBuckets();
                }));
                helper->setAutoDelete(false);
                pool->start(helper.get());
                helpers.push_back(std::move(helper));
            }

            processBuckets();
        }

        if (exception)
        {
            std::rethrow_exception(exception);
        }
    }

    template<typename ForwardIt, typename Comparator>
    static void sort(Scope scope, ForwardIt first, ForwardIt last, Comparator f)
    {
        Q_UNUSED(scope);

        // We always sort by single thread
        std::sort(std::execution::seq, first, last, f);
    }

    /// Tries to run a task in a free thread of the thread pool of the scope. The task
    /// is not queued: if the strategy is single threaded, or no thread is free just
    /// now, then false is returned, the task is not run (and it is not deleted), and
    /// the caller does the work itself. So a task, on which the caller waits, can
    /// never wait for a thread occupied by the caller. Unlike the function execute,
    /// a single task is run also for the content scope, when only the pages are
    /// processed in parallel (number of the threads of the pool is still the limit).
    /// \param scope Scope
    /// \param runnable Task
    static bool tryStart(Scope scope, QRunnable* runnable);

    /// Returns number of active threads for given scope
    static int getActiveThreadCount(Scope scope);

    /// Returns maximal number of threads for given scope
    static int getMaxThreadCount(Scope scope);

    /// Sets maximal number of threads for given scope
    static void setMaxThreadCount(Scope scope, int count);

    /// Returns ideal thread count for given scope
    static int getIdealThreadCount(Scope scope);

    /// Returns number of currently processed content streams
    static int getContentStreamCount();

    /// Starts processing content stream
    static void startProcessingContentStream();

    /// Ends processing content stream
    static void endProcessingContentStream();

    /// Finalize multithreading - must be called at the end of program
    static void finalize();

private:
    friend struct PDFExecutionPolicyHolder;

    /// Returns thread pool based on scope
    static QThreadPool* getThreadPool(Scope scope);

    explicit PDFExecutionPolicy();

    std::atomic<int> m_contentStreamsCount;
    std::atomic<Strategy> m_strategy;
};

}   // namespace pdf

#endif // PDFEXECUTIONPOLICY_H
