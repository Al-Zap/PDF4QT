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

#include "fixturesimilarsearch.h"

#include "pdfcatalog.h"
#include "pdfconstants.h"
#include "pdffont.h"
#include "pdfoperationcontrol.h"
#include "pdfpainter.h"
#include "pdftextlayoutgenerator.h"

#include "fixturetag.h"

#include <QElapsedTimer>
#include <QLineF>
#include <QPointer>
#include <QThread>

#include <algorithm>
#include <utility>

namespace pdfplugin
{

/// Cancellation of the search, shared by the search and its worker thread
class FixtureSimilarSearch::OperationControl : public pdf::PDFOperationControl
{
public:
    virtual bool isOperationCancelled() const override { return m_cancelled.load(); }
    void cancel() { m_cancelled.store(true); }

private:
    std::atomic_bool m_cancelled = false;
};

FixtureSimilarSearch::FixtureSimilarSearch(QObject* parent) :
    BaseClass(parent),
    m_thread(nullptr)
{

}

FixtureSimilarSearch::~FixtureSimilarSearch()
{
    // No signal is emitted from the destructor, the receivers can be destroyed already
    if (m_thread)
    {
        cancel();
        m_thread->wait();
        delete m_thread;
        m_thread = nullptr;
    }
}

FixtureSimilarSearch::Result FixtureSimilarSearch::run(const Job& job, const pdf::PDFOperationControl* control, const ProgressCallback& progress)
{
    QElapsedTimer timer;
    timer.start();

    Result result;
    result.pageCount = int(job.pageIndices.size());

    const pdf::PDFDocument* document = job.document.get();
    if (!document)
    {
        return result;
    }

    const pdf::PDFCatalog* catalog = document->getCatalog();
    auto isValidPage = [catalog](pdf::PDFInteger pageIndex) { return pageIndex >= 0 && size_t(pageIndex) < catalog->getPageCount(); };
    if (!isValidPage(job.samplePageIndex))
    {
        return result;
    }

    auto reportProgress = [&](int searchedPages)
    {
        if (progress)
        {
            progress(searchedPages, result.pageCount);
        }
    };
    reportProgress(0);

    // Own caches of the worker (the caches of the editor belong to its current document)
    pdf::PDFFontCache fontCache(pdf::DEFAULT_FONT_CACHE_LIMIT, pdf::DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    pdf::PDFICCProfileCache iccProfileCache;
    pdf::PDFOptionalContentActivity optionalContentActivity(document, pdf::OCUsage::View, nullptr);
    for (const auto& [ocg, state] : job.optionalContentStates)
    {
        optionalContentActivity.setState(ocg, state, false);
    }
    pdf::PDFModifiedDocument modifiedDocument(const_cast<pdf::PDFDocument*>(document), &optionalContentActivity);
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);

    pdf::PDFCMSPointer cms = job.cms;
    if (!cms)
    {
        cms.reset(new pdf::PDFCMSGeneric());
    }

    pdf::PDFRenderer renderer(document, &fontCache, &iccProfileCache, cms.data(), &optionalContentActivity, job.features, job.meshQualitySettings);

    // Only the sample page is kept, other pages are released after the search
    std::shared_ptr<const pdf::PDFPrecompiledPage> sampleCompiledPage = job.sampleCompiledPage;
    if (!sampleCompiledPage || !sampleCompiledPage->isValid())
    {
        auto compiledPage = std::make_shared<pdf::PDFPrecompiledPage>();
        renderer.compile(compiledPage.get(), size_t(job.samplePageIndex));
        sampleCompiledPage = std::move(compiledPage);
    }

    // Tags of the symbols (the text next to them) are read only when needed,
    // the text of the sample page is read once
    auto getTags = [&](pdf::PDFInteger pageIndex)
    {
        pdf::PDFTextLayoutGenerator generator(job.features, catalog->getPage(pageIndex), document, &fontCache, &iccProfileCache, cms.data(),
                                              &optionalContentActivity, QTransform(), job.meshQualitySettings);
        generator.processContents();
        const pdf::PDFTextLayout layout = generator.createTextLayout();
        return FixtureTag::getTags(layout);
    };

    // Samples, their tags and their groups (samples with the same tag, or all
    // samples without a tag, find the symbols of one group)
    struct SampleInfo
    {
        FixtureSymbolFinder::Sample sample;
        FixtureSymbolFinder::Settings settings;
        QString tag;
        pdf::PDFReal radius = 0.0;
        int group = -1;
    };

    std::vector<QRectF> sampleRects = { job.sampleRect };
    sampleRects.insert(sampleRects.end(), job.additionalSampleRects.cbegin(), job.additionalSampleRects.cend());

    FixtureTag::Tags sampleTags;
    if (job.matchTag)
    {
        sampleTags = getTags(job.samplePageIndex);
    }

    const pdf::PDFPage* samplePage = catalog->getPage(job.samplePageIndex);
    std::vector<SampleInfo> samples;
    pdf::PDFReal minimalRadius = 0.0;
    for (const QRectF& sampleRect : sampleRects)
    {
        if (pdf::PDFOperationControl::isOperationCancelled(control))
        {
            break;
        }

        SampleInfo info;
        info.radius = 0.5 * qMax(sampleRect.width(), sampleRect.height());
        info.tag = job.matchTag ? FixtureTag::findTag(sampleTags, sampleRect.center(), info.radius) : QString();

        // A symbol with the tag of the sample is a fixture of its type, even if a line
        // covers a larger part of it, so such symbols are confirmed by a lower threshold
        info.settings = job.settings;
        if (!info.tag.isEmpty())
        {
            info.settings.threshold = std::min(info.settings.threshold, TAGGED_SYMBOL_THRESHOLD);
        }

        info.sample = FixtureSymbolFinder::prepareSample(*sampleCompiledPage, samplePage, sampleRect, job.features, info.settings, control);
        if (!info.sample.isValid())
        {
            ++result.invalidSampleCount;
            continue;
        }

        auto groupIt = std::find_if(result.groupTags.cbegin(), result.groupTags.cend(), [&info](const QString& tag) { return tag.isEmpty() ? info.tag.isEmpty() : FixtureTag::isSameTag(tag, info.tag); });
        info.group = int(std::distance(result.groupTags.cbegin(), groupIt));
        if (groupIt == result.groupTags.cend())
        {
            result.groupTags.push_back(info.tag);
        }

        minimalRadius = samples.empty() ? info.radius : std::min(minimalRadius, info.radius);
        samples.push_back(std::move(info));
    }

    result.isSampleValid = !samples.empty();
    result.sampleTag = result.isSampleValid ? samples.front().tag : QString();
    if (!result.isSampleValid)
    {
        result.isCancelled = pdf::PDFOperationControl::isOperationCancelled(control);
        result.time = timer.elapsed();
        return result;
    }

    // A symbol found by more samples is found once (centers closer than a half
    // of the smallest sample are the same symbol)
    const bool hasTags = std::any_of(samples.cbegin(), samples.cend(), [](const SampleInfo& info) { return !info.tag.isEmpty(); });
    const pdf::PDFReal duplicateDistance = minimalRadius;
    auto findNear = [duplicateDistance](const std::vector<QPointF>& points, const QPointF& point)
    {
        return std::find_if(points.cbegin(), points.cend(), [&](const QPointF& other) { return QLineF(point, other).length() < duplicateDistance; });
    };
    auto isNear = [&findNear](const std::vector<QPointF>& points, const QPointF& point)
    {
        return findNear(points, point) != points.cend();
    };

    for (size_t i = 0; i < job.pageIndices.size(); ++i)
    {
        if (pdf::PDFOperationControl::isOperationCancelled(control))
        {
            break;
        }

        const pdf::PDFInteger pageIndex = job.pageIndices[i];
        reportProgress(int(i));

        if (!isValidPage(pageIndex))
        {
            continue;
        }

        const pdf::PDFPage* page = catalog->getPage(pageIndex);
        pdf::PDFPrecompiledPage ownCompiledPage;
        const pdf::PDFPrecompiledPage* compiledPage = sampleCompiledPage.get();
        if (pageIndex != job.samplePageIndex)
        {
            renderer.compile(&ownCompiledPage, size_t(pageIndex));
            compiledPage = &ownCompiledPage;
        }

        if (pdf::PDFOperationControl::isOperationCancelled(control))
        {
            break;
        }

        PageResult pageResult;
        pageResult.pageIndex = pageIndex;

        // Tags are read once for the page, when a sample has a tag
        FixtureTag::Tags pageTags;
        bool arePageTagsRead = false;
        std::vector<QPointF> otherTagCenters;

        // Quality of the match of each found symbol: the tag of the sample stands
        // next to the symbol, then the similarity
        std::vector<std::pair<bool, double>> qualities;

        for (const SampleInfo& info : samples)
        {
            if (pdf::PDFOperationControl::isOperationCancelled(control))
            {
                break;
            }

            const std::vector<FixtureSymbolFinder::Match> matches = FixtureSymbolFinder::findOnPage(info.sample, *compiledPage, page, job.features, info.settings, control);

            // Symbols of other fixture types drawn by the same symbol are told apart by their tags
            if (!info.tag.isEmpty() && !matches.empty() && !arePageTagsRead && !pdf::PDFOperationControl::isOperationCancelled(control))
            {
                pageTags = (pageIndex == job.samplePageIndex) ? sampleTags : getTags(pageIndex);
                arePageTagsRead = true;
            }

            for (const FixtureSymbolFinder::Match& match : matches)
            {
                const bool isSimilar = FixtureSymbolFinder::isSimilar(match, job.settings.threshold);
                bool isTagConfirmed = false;
                if (!info.tag.isEmpty())
                {
                    const QString tag = FixtureTag::findTag(pageTags, match.center, info.radius * match.scale);
                    const bool isSameTag = FixtureTag::isSameTag(tag, info.tag);
                    if (!tag.isEmpty() && !isSameTag)
                    {
                        if (isSimilar && !isNear(otherTagCenters, match.center))
                        {
                            otherTagCenters.push_back(match.center);
                        }
                        continue;
                    }

                    if (!isSimilar && !isSameTag)
                    {
                        continue;
                    }
                    isTagConfirmed = isSameTag;
                }

                const std::pair<bool, double> quality(isTagConfirmed, match.score);
                auto nearIt = findNear(pageResult.centers, match.center);
                if (nearIt == pageResult.centers.cend())
                {
                    pageResult.centers.push_back(match.center);
                    pageResult.groups.push_back(info.group);
                    qualities.push_back(quality);
                    continue;
                }

                // A symbol found by the samples of more types belongs to the type, which it
                // matches better, not to the sample, which was drawn first
                const size_t index = size_t(std::distance(pageResult.centers.cbegin(), nearIt));
                if (quality > qualities[index])
                {
                    pageResult.groups[index] = info.group;
                    qualities[index] = quality;
                }
            }
        }

        // Look-alikes with another tag, which no other sample has found
        if (hasTags)
        {
            pageResult.otherTagCount = int(std::count_if(otherTagCenters.cbegin(), otherTagCenters.cend(), [&](const QPointF& center) { return !isNear(pageResult.centers, center); }));
        }

        // A page interrupted by the cancellation is incomplete, it is not reported
        if (pdf::PDFOperationControl::isOperationCancelled(control))
        {
            break;
        }

        result.pages.push_back(std::move(pageResult));

        // Fonts of the searched sheets are not needed for the next sheets
        fontCache.shrink();
    }

    result.isCancelled = pdf::PDFOperationControl::isOperationCancelled(control);
    reportProgress(int(result.pages.size()));
    result.time = timer.elapsed();
    return result;
}

bool FixtureSimilarSearch::start(Job job)
{
    if (m_thread)
    {
        return false;
    }

    m_control = std::make_shared<OperationControl>();
    m_threadResult = std::make_shared<Result>();

    // The worker holds its own references, so it does not touch this object,
    // except by the queued progress notifications (dropped, if this object is gone)
    std::shared_ptr<OperationControl> control = m_control;
    std::shared_ptr<Result> threadResult = m_threadResult;
    QPointer<FixtureSimilarSearch> self(this);
    m_thread = QThread::create([job = std::move(job), control, threadResult, self]()
    {
        auto progress = [self](int searchedPages, int pageCount)
        {
            QMetaObject::invokeMethod(self.data(), [self, searchedPages, pageCount]()
            {
                if (self && self->isRunning())
                {
                    Q_EMIT self->progressChanged(searchedPages, pageCount);
                }
            }, Qt::QueuedConnection);
        };
        *threadResult = run(job, control.get(), progress);
    });
    m_thread->setObjectName("FixtureSimilarSearch");
    connect(m_thread, &QThread::finished, this, &FixtureSimilarSearch::onThreadFinished, Qt::QueuedConnection);
    m_thread->start(QThread::LowPriority);
    return true;
}

void FixtureSimilarSearch::cancel()
{
    if (m_control)
    {
        m_control->cancel();
    }
}

void FixtureSimilarSearch::cancelAndWait()
{
    if (m_thread)
    {
        cancel();
        m_thread->wait();
        onThreadFinished();
    }
}

void FixtureSimilarSearch::onThreadFinished()
{
    if (!m_thread)
    {
        return;
    }

    m_thread->wait();
    m_thread->deleteLater();
    m_thread = nullptr;
    m_control.reset();
    m_result = m_threadResult ? std::move(*m_threadResult) : Result();
    m_threadResult.reset();
    Q_EMIT finished();
}

}   // namespace pdfplugin
