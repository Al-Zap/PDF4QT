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

#ifndef FIXTURESIMILARSEARCH_H
#define FIXTURESIMILARSEARCH_H

#include "fixturesymbolfinder.h"

#include "pdfcms.h"
#include "pdfdocument.h"
#include "pdfmeshqualitysettings.h"
#include "pdfoptionalcontent.h"
#include "pdfrenderer.h"

#include <QObject>
#include <QPointF>
#include <QRectF>

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <vector>

class QThread;

namespace pdf
{
class PDFPrecompiledPage;
}

namespace pdfplugin
{

/// Search of the symbols similar to a sample symbol on one sheet or on all sheets
/// of the set. The sample is prepared once on its sheet, then the sheets are
/// compiled and searched one after another in a worker thread, so the editor
/// does not freeze. The search reports its progress and it can be cancelled.
/// The worker uses its own copy of the document and its own caches, so the
/// document of the editor can change meanwhile.
class FixtureSimilarSearch : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit FixtureSimilarSearch(QObject* parent);
    virtual ~FixtureSimilarSearch() override;

    /// Everything the search needs, independent of the editor
    struct Job
    {
        /// Own copy of the document (the document is immutable, the copy shares its objects)
        std::shared_ptr<const pdf::PDFDocument> document;

        /// Page of the sample and the rectangle around the sample in its page coordinates
        pdf::PDFInteger samplePageIndex = -1;
        QRectF sampleRect;

        /// More samples on the page of the sample (several fixture types counted
        /// at once, or more symbols of one type, for example one clean and one
        /// crossed by a line). Samples with the same tag (or all samples without
        /// a tag) form one group, whose symbols are found by any of its samples.
        std::vector<QRectF> additionalSampleRects;

        /// Compiled page of the sample in its real colors, if it is available
        /// (the displayed page), otherwise the page is compiled by the search
        std::shared_ptr<const pdf::PDFPrecompiledPage> sampleCompiledPage;

        /// Searched pages in the order of the search (usually the sample page first)
        std::vector<pdf::PDFInteger> pageIndices;

        pdf::PDFRenderer::Features features = pdf::PDFRenderer::getDefaultFeatures();
        pdf::PDFCMSPointer cms;
        pdf::PDFMeshQualitySettings meshQualitySettings;

        /// States of the layers set by the user (layers switched off are not searched)
        std::map<pdf::PDFObjectReference, pdf::OCState> optionalContentStates;

        FixtureSymbolFinder::Settings settings;

        /// Only the symbols with the tag of the sample are found, when the sample
        /// has a tag (\ref FixtureTag), symbols with another tag are skipped
        bool matchTag = true;
    };

    /// Symbols found on one page
    struct PageResult
    {
        pdf::PDFInteger pageIndex = -1;

        /// Centers of the found symbols in the page coordinates
        std::vector<QPointF> centers;

        /// Group of the samples (index into \ref Result::groupTags), which found
        /// the symbol, for each center
        std::vector<int> groups;

        /// Number of the similar symbols skipped, because they have another tag
        /// (and no sample of another group found them)
        int otherTagCount = 0;
    };

    struct Result
    {
        /// Results of the searched pages in the order of the search (a cancelled
        /// search contains only the pages searched completely)
        std::vector<PageResult> pages;

        /// There is a symbol in the sample rectangle
        bool isSampleValid = false;

        /// Tag of the sample (empty, if the sample has no tag or the tags are not matched)
        QString sampleTag;

        /// Tags of the groups of the samples (an empty tag for the group of the
        /// samples without a tag), the first group has the first valid sample
        std::vector<QString> groupTags;

        /// Number of the samples without a symbol (they were not used)
        int invalidSampleCount = 0;

        /// The search was cancelled
        bool isCancelled = false;

        /// Number of the pages to search
        int pageCount = 0;

        /// Time of the search in milliseconds
        qint64 time = 0;
    };

    /// Progress callback: number of the searched pages, number of all pages
    using ProgressCallback = std::function<void(int, int)>;

    /// Runs the search in the calling thread
    /// \param job Job
    /// \param control Cancellation (can be nullptr)
    /// \param progress Progress callback (can be empty), called before each page and at the end
    static Result run(const Job& job, const pdf::PDFOperationControl* control, const ProgressCallback& progress);

    /// Starts the search in a worker thread. Returns false, if another search is running.
    bool start(Job job);

    /// Cancels the running search (\ref finished is emitted, when the worker stops)
    void cancel();

    /// Cancels the running search and waits, until the worker stops
    void cancelAndWait();

    /// Returns true, if a search is running
    bool isRunning() const { return m_thread != nullptr; }

    /// Returns the result of the last finished search
    const Result& getResult() const { return m_result; }

signals:
    /// Progress of the running search: searched pages, all pages
    void progressChanged(int searchedPages, int pageCount);

    /// The search has finished (also when it was cancelled), see \ref getResult
    void finished();

private:
    class OperationControl;

    /// Threshold of the similarity of the symbols with the tag of the sample
    /// (symbols without a tag need the threshold of the settings)
    static constexpr double TAGGED_SYMBOL_THRESHOLD = 0.7;

    void onThreadFinished();

    QThread* m_thread;
    std::shared_ptr<OperationControl> m_control;
    std::shared_ptr<Result> m_threadResult;
    Result m_result;
};

}   // namespace pdfplugin

#endif // FIXTURESIMILARSEARCH_H
