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

#ifndef PDFCOMPILER_H
#define PDFCOMPILER_H

#include "pdfglobal.h"
#include "pdfwidgetsglobal.h"
#include "pdfrenderer.h"
#include "pdfpainter.h"
#include "pdftextlayout.h"

#include <QFuture>
#include <QFutureWatcher>
#include <QWaitCondition>

#include <atomic>
#include <memory>
#include <set>

template <class Key, class T>
class QCache;

namespace pdf
{
class PDFDrawWidgetProxy;
class PDFAsynchronousPageCompiler;

/// Cancellation flag of a single page compilation task. It is shared between
/// the compiler and the worker threads, so it must be accessed atomically.
using PDFPageCompilerCancelFlag = std::shared_ptr<std::atomic_bool>;

class PDFAsynchronousPageCompilerWorkerThread : public QThread
{
    Q_OBJECT

public:
    explicit PDFAsynchronousPageCompilerWorkerThread(PDFAsynchronousPageCompiler* parent);

signals:
    void pageCompiled();

protected:
    virtual void run() override;

private:
    PDFAsynchronousPageCompiler* m_compiler;
    QMutex* m_mutex;
    QWaitCondition* m_waitCondition;
};

/// Asynchronous page compiler compiles pages asynchronously, and stores them in the
/// cache. Cache size can be set. This object is designed to cooperate with
/// draw widget proxy.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFAsynchronousPageCompiler : public QObject, public PDFOperationControl
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAsynchronousPageCompiler(PDFDrawWidgetProxy* proxy);
    virtual ~PDFAsynchronousPageCompiler();

    /// Starts the engine. Call this function only if the engine
    /// is stopped.
    void start();

    /// Stops the engine and all underlying asynchronous tasks. Also
    /// clears the cache if needed. Call this function only if engine is active.
    /// Cache is cleared only, if \p clearCache parameter is being set to true.
    /// Set it to false, if "soft" document update occurs (this means change
    /// to the document, which doesn't modify page content in precompiled
    /// pages (graphic content / number of pages change).
    /// \param clearCache Clear cache
    void stop(bool clearCache);

    /// Resets the engine - calls stop and then calls start.
    void reset();

    /// Sets cache limit in bytes. The limit is shared by all page views of the application
    /// (each document opened in a tab has its own one): when the pages of all views together
    /// take more memory, pages of the views, which have been used least recently, are removed.
    /// \param limit Cache limit [bytes]
    void setCacheLimit(qsizetype limit);

    /// Returns the memory consumption estimate of the compiled pages held by this object
    qint64 getMemoryConsumptionEstimate() const;

    enum class State
    {
        Inactive,
        Active,
        Stopping
    };

    /// Returns current state of compiler
    State getState() const { return m_state; }

    /// Returns true, if some pages are being compiled or wait for the compilation
    bool hasPendingTasks();

    /// Return proxy
    PDFDrawWidgetProxy* getProxy() const { return m_proxy; }

    enum class CompileMode
    {
        /// Do not compile the page, just look into the cache
        None,

        /// Compile the page. Compilation is cancelled, when the page is not
        /// displayed in the draw widget anymore (see \p setActivePages).
        Viewport,

        /// Compile the page for a later use (page near the displayed pages). It is
        /// cancelled as in the mode \p Viewport. Page, which is known to be larger
        /// than the whole cache, is not compiled - it is compiled, when it is displayed.
        Prefetch,

        /// Compile the page. Compilation is never cancelled by the changes
        /// of the displayed area. Use this for consumers, which are independent
        /// on the main draw widget viewport (for example page thumbnails).
        Persistent
    };

    /// Tries to retrieve precompiled page from the cache. If page is not found,
    /// then nullptr is returned (no exception is thrown). If \p mode is not
    /// \p CompileMode::None, and page is not found, and compiler is active, then new
    /// asynchronous compile task is performed.
    /// \param pageIndex Index of page
    /// \param mode Compilation mode
    const PDFPrecompiledPage* getCompiledPage(PDFInteger pageIndex, CompileMode mode);

    using PDFPrecompiledPageConstPointer = std::shared_ptr<const PDFPrecompiledPage>;

    /// Returns the compiled page (see \p getCompiledPage), which is held by the returned
    /// pointer, so it stays valid even when it is removed from the cache meanwhile. It is
    /// used by the background rasterization of the pages. Precompiled page is immutable
    /// after it has been compiled, so it can be read by multiple threads, but painter
    /// paths must not be used directly (see PDFPrecompiledPage::drawParallel).
    PDFPrecompiledPageConstPointer getCompiledPageShared(PDFInteger pageIndex, CompileMode mode);

    /// Returns generation of the compiled pages. It changes, whenever the compiled
    /// pages are thrown away because their content has changed (the cache is cleared).
    /// A page compiled again in the same generation (for example, after it has been
    /// removed from the cache to save memory) has the same content, so images derived
    /// from the previous compiled page of the same generation are still valid.
    quint64 getCacheGeneration() const { return m_cacheGeneration; }

    /// Performs smart cache clear. Too old pages are removed from the cache,
    /// but only if these pages are not in active pages. Use this function to
    /// clear cache to avoid huge memory consumption.
    /// \param milisecondsLimit Pages with access time above this limit will be erased
    /// \param activePages Sorted vector of active pages, which should remain in cache
    void smartClearCache(const int milisecondsLimit, const std::vector<PDFInteger>& activePages);

    /// Removes all compiled pages from the memory and cancels the compilation of the pages for
    /// the viewport. It is used, when the page view is hidden for a longer time (another tab is
    /// displayed). Content of the pages is not changed (see \p getCacheGeneration), so images
    /// of the displayed pages are still valid and pages are compiled again, when they are needed.
    void releasePages();

    /// Sets pages, which are currently interesting for the user (visible pages
    /// and prefetched pages). Compilation tasks of all other pages are cancelled,
    /// because their result would be thrown away anyway. Without this, a long
    /// distance jump / fast scrolling in a large document enqueues compilation
    /// of every page which was briefly touched by the viewport, and all of them
    /// are compiled on all cores, even if they are not displayed anymore.
    /// \param activePages Sorted vector of active pages
    void setActivePages(const std::vector<PDFInteger>& activePages);

    /// Sets the pages displayed by the page view. If the page view waits for them (they
    /// are being compiled or rasterized), then only these pages are compiled and the
    /// other pages (prefetched pages, thumbnails) wait, so the displayed pages get the
    /// whole processor. Compiled displayed pages are held by the compiler, so they are
    /// never removed from the cache by compilation of other pages (a page larger than
    /// the whole cache would be removed by any other page). A prefetched page is not
    /// kept, if it doesn't fit into the cache together with the displayed pages.
    /// \param displayedPages Displayed pages (sorted)
    /// \param isWaiting Page view waits for the displayed pages
    void setDisplayedPages(const std::vector<PDFInteger>& displayedPages, bool isWaiting);

    /// Is operation being cancelled? This is the "global" cancellation, i.e.
    /// the whole engine is being stopped. Cancellation of a single page
    /// is handled by \p PDFPageCompilerOperationControl.
    virtual bool isOperationCancelled() const override;

signals:
    void pageImageChanged(bool all, const std::vector<pdf::PDFInteger>& pages);
    void renderingError(pdf::PDFInteger pageIndex, const QList<pdf::PDFRenderError>& errors);

private:
    friend class PDFAsynchronousPageCompilerWorkerThread;
    friend class PDFPageCompilerOperationControl;

    void onPageCompiled();

    using PDFPrecompiledPagePointer = std::shared_ptr<PDFPrecompiledPage>;

    /// Returns compiled page from the cache or from the held displayed pages
    PDFPrecompiledPagePointer findPage(PDFInteger pageIndex) const;

    /// Returns memory consumption estimate of the held displayed pages
    /// \param excludedPageIndex Page, which is not counted
    qint64 getHeldPagesCost(PDFInteger excludedPageIndex) const;

    /// Removes the pages of the other page views, if the pages of all views do not fit into
    /// the limit of the cache together. Views used least recently are the first ones.
    void trimOtherCaches();

    /// Returns true, if the page should not be prefetched, because it is known
    /// that it doesn't fit into the cache together with the displayed pages.
    bool isPrefetchRejected(PDFInteger pageIndex) const;

    struct CompileTask
    {
        CompileTask() = default;
        CompileTask(PDFInteger pageIndex, bool isCancellable, bool isPrefetch) :
            pageIndex(pageIndex),
            isCancellable(isCancellable),
            isPrefetch(isPrefetch),
            cancelFlag(std::make_shared<std::atomic_bool>(false))
        {

        }

        /// Returns true, if this particular task has been cancelled
        bool isCancelled() const { return cancelFlag && cancelFlag->load(std::memory_order_relaxed); }

        /// Cancels this task
        void cancel() const { if (cancelFlag) { cancelFlag->store(true, std::memory_order_relaxed); } }

        PDFInteger pageIndex = 0;
        bool finished = false;

        /// Can this task be cancelled, when the page leaves the viewport? Tasks
        /// created for consumers independent on the viewport (thumbnails) can't.
        bool isCancellable = true;

        /// Is the page compiled only for a later use (nobody waits for it)?
        bool isPrefetch = false;

        PDFPageCompilerCancelFlag cancelFlag;
        PDFPrecompiledPage precompiledPage;
    };

    /// Picks a batch of tasks, which should be compiled now. Tasks are ordered
    /// by their priority (pages nearest to the viewport are compiled first) and
    /// the batch size is limited, so cancellation of no longer needed pages can
    /// take effect between the batches. Mutex must be locked when calling this
    /// function, tasks in the batch are returned as copies.
    std::vector<CompileTask> pickTasksForCompilation();

    /// Maximal number of pages compiled in a single batch. Batch is intentionally
    /// small, so that between two batches we can react to the viewport changes.
    static constexpr size_t MAXIMAL_TASK_BATCH_SIZE = 8;

    /// State is read also by the threads compiling the pages (cancellation)
    std::atomic<State> m_state = State::Inactive;
    QMutex m_mutex;
    QWaitCondition m_waitCondition;
    PDFAsynchronousPageCompilerWorkerThread* m_thread = nullptr;

    PDFDrawWidgetProxy* m_proxy;
    QCache<PDFInteger, PDFPrecompiledPagePointer>* m_cache;

    /// Page compilers of all page views, ordered from the least recently used
    /// one to the most recently used one. Main thread only.
    static std::vector<PDFAsynchronousPageCompiler*> s_compilers;

    /// Generation of the compiled pages, see \p getCacheGeneration
    quint64 m_cacheGeneration = 1;

    /// Compiled pages displayed by the page view. They are held here, so they stay
    /// available even when they are removed from the cache by other pages. Main thread only.
    std::map<PDFInteger, PDFPrecompiledPagePointer> m_heldDisplayedPages;

    /// This task is protected by mutex. Every access to this
    /// variable must be done with locked mutex.
    std::map<PDFInteger, CompileTask> m_tasks;

    /// Currently active (visible / prefetched) pages. Protected by mutex.
    std::vector<PDFInteger> m_activePages;

    /// Memory consumption estimates of the compiled pages (also of the pages, which have
    /// been removed from the cache). Prefetch of a page, which doesn't fit into the cache
    /// together with the displayed pages, is skipped, otherwise it would be compiled
    /// again and again. Main thread only.
    std::map<PDFInteger, qint64> m_compiledPageCosts;

    /// Pages displayed by the page view. Protected by mutex.
    std::vector<PDFInteger> m_displayedPages;

    /// Page view waits for the displayed pages, other pages are not compiled. Protected by mutex.
    bool m_isWaitingForDisplayedPages = false;
};

/// Operation control of a single page compilation. Compilation of a page is
/// cancelled either when the whole engine is being stopped, or when this
/// particular page is not needed anymore.
class PDFPageCompilerOperationControl : public PDFOperationControl
{
public:
    explicit inline PDFPageCompilerOperationControl(const PDFAsynchronousPageCompiler* compiler, PDFPageCompilerCancelFlag cancelFlag) :
        m_compiler(compiler),
        m_cancelFlag(std::move(cancelFlag))
    {

    }

    virtual bool isOperationCancelled() const override
    {
        return (m_cancelFlag && m_cancelFlag->load(std::memory_order_relaxed)) ||
               (m_compiler && m_compiler->isOperationCancelled());
    }

private:
    const PDFAsynchronousPageCompiler* m_compiler;
    PDFPageCompilerCancelFlag m_cancelFlag;
};

class PDF4QTLIBWIDGETSSHARED_EXPORT PDFAsynchronousTextLayoutCompiler : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAsynchronousTextLayoutCompiler(PDFDrawWidgetProxy* proxy);

    /// Starts the engine. Call this function only if the engine
    /// is stopped.
    void start();

    /// Stops the engine and all underlying asynchronous tasks. Also
    /// clears the cache if parameter \p clearCache. Call this function
    /// only if engine is active. Clear cache should be set to false,
    /// only if "soft" document update appears (no text on page is being
    /// changed).
    /// \param clearCache Clear cache
    void stop(bool clearCache);

    /// Resets the engine - calls stop and then calls start.
    void reset();

    enum class State
    {
        Inactive,
        Active,
        Stopping
    };

    /// Creates text layout of the page synchronously. If page index is invalid,
    /// then empty text layout is returned. Compiler must be active to get
    /// valid text layout.
    /// \param pageIndex Page index
    PDFTextLayout createTextLayout(PDFInteger pageIndex);

    /// Returns text layout of the page. If page index is invalid,
    /// then empty text layout is returned.
    /// \param pageIndex Page index
    PDFTextLayout getTextLayout(PDFInteger pageIndex);

    /// Returns getter for text layout of the page. If page index is invalid,
    /// then empty text layout getter is returned.
    /// \param pageIndex Page index
    PDFTextLayoutGetter getTextLayoutLazy(PDFInteger pageIndex);

    /// Select all texts on all pages using \p color color.
    /// \param color Color to be used for text selection
    PDFTextSelection getTextSelectionAll(QColor color) const;

    /// Create text layout for the document. Function is asynchronous,
    /// it returns immediately. After text layout is created, signal
    /// \p textLayoutChanged is emitted.
    void makeTextLayout();

    /// Returns true, if text layout is ready
    bool isTextLayoutReady() const { return m_textLayouts.has_value(); }

    /// Returns true, if text layout of the document is being created
    bool isTextLayoutRunning() const { return m_isRunning; }

    /// Returns true, if the engine is active (a document is set)
    bool isActive() const { return m_state == State::Active; }

    /// Returns text layout storage (if it is ready), or nullptr
    const PDFTextLayoutStorage* getTextLayoutStorage() const { return isTextLayoutReady() ? &m_textLayouts.value() : nullptr; }

signals:
    void textLayoutChanged();

private:
    void onTextLayoutCreated();

    /// Releases what the running compilation of the text layout holds (font cache,
    /// progress). The result is not used.
    void finishTextLayoutCompilation();

    PDFDrawWidgetProxy* m_proxy;
    State m_state = State::Inactive;
    bool m_isRunning;

    /// Text layout was requested (makeTextLayout), but it is not ready. If the
    /// compilation is stopped by a change of the document (an annotation was added
    /// while the text was indexed), it is started again for the new document.
    bool m_isTextLayoutRequested = false;

    /// Cancels the running compilation of the text layout, so the GUI thread doesn't
    /// wait for the text of the whole document, when the document is changed or closed.
    PDFPageCompilerCancelFlag m_textLayoutCancelFlag;
    std::optional<PDFTextLayoutStorage> m_textLayouts;
    QFuture<PDFTextLayoutStorage> m_textLayoutCompileFuture;
    QFutureWatcher<PDFTextLayoutStorage> m_textLayoutCompileFutureWatcher;
    PDFTextLayoutCache m_cache;
};

}   // namespace pdf

#endif // PDFCOMPILER_H
