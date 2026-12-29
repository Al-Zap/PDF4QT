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

#include "pdflastviewkeeper.h"
#include "pdfdrawwidget.h"
#include "pdfdocument.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QSettings>
#include <QWidget>

#include <algorithm>
#include <array>
#include <vector>

#include "pdfdbgheap.h"

namespace pdfviewer
{

class PDFLastViewKeeperHelper
{
public:
    PDFLastViewKeeperHelper() = delete;

    static constexpr const char* GROUP = "LastOpenedDocumentViews";

    /// Older versions stored only the page
    static constexpr const char* GROUP_PAGES = "LastOpenedDocumentPages";

    static QSettings createSettings()
    {
        return QSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    }

    /// Key of the document in the settings. It is a hash, because slashes
    /// of a path would create groups of the settings.
    static QString getKey(const QString& fileName)
    {
        QString path = QDir::cleanPath(QFileInfo(fileName).absoluteFilePath());
#ifdef Q_OS_WIN
        path = path.toLower();
#endif
        return QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha1).toHex());
    }

    static bool isSame(const pdf::PDFDrawWidgetProxy::ViewState& left, const pdf::PDFDrawWidgetProxy::ViewState& right)
    {
        return left.pageIndex == right.pageIndex && left.pagePoint == right.pagePoint && left.zoom == right.zoom && left.zoomMode == right.zoomMode;
    }
};

PDFLastViewKeeper::PDFLastViewKeeper(pdf::PDFDrawWidgetProxy* proxy, QObject* parent) :
    BaseClass(parent),
    m_proxy(proxy)
{
    Q_ASSERT(proxy);
}

bool PDFLastViewKeeper::restoreView(const QString& fileName)
{
    clear();

    if (!m_proxy || !m_proxy->getDocument() || fileName.isEmpty())
    {
        return false;
    }

    const pdf::PDFInteger pageCount = pdf::PDFInteger(m_proxy->getDocument()->getCatalog()->getPageCount());

    if (std::optional<ViewState> state = readView(fileName))
    {
        if (state->pageIndex >= pageCount)
        {
            // The file has fewer sheets than before
            return false;
        }
        m_restoredState = *state;
    }
    else
    {
        QSettings settings = PDFLastViewKeeperHelper::createSettings();
        settings.beginGroup(PDFLastViewKeeperHelper::GROUP_PAGES);
        bool isValid = false;
        const int pageIndex = settings.value(QFileInfo(fileName).absoluteFilePath()).toInt(&isValid);
        settings.endGroup();

        if (!isValid || pageIndex < 0 || pageIndex >= pageCount)
        {
            return false;
        }

        m_proxy->goToPage(pageIndex);
        m_restoredState = m_proxy->getViewState();
        if (!m_restoredState.isValid())
        {
            return true;
        }
    }

    // The filter is installed again, because the widget can be replaced by another renderer
    m_proxy->getWidget()->getDrawWidget()->getWidget()->installEventFilter(this);
    showRestoredView();
    return true;
}

void PDFLastViewKeeper::storeView(const QString& fileName)
{
    if (!m_proxy || !m_proxy->getDocument() || fileName.isEmpty())
    {
        return;
    }

    // A place, which was only restored, is stored as it was. The view of a tab, which
    // was not shown yet, has not its size, and rounding would move the place a little.
    const ViewState state = isRestoredViewShown() ? m_restoredState : m_proxy->getViewState();
    if (!state.isValid() || (m_storedFileName == fileName && PDFLastViewKeeperHelper::isSame(m_storedState, state)))
    {
        return;
    }

    writeView(fileName, state);
    m_storedFileName = fileName;
    m_storedState = state;
}

void PDFLastViewKeeper::clear()
{
    m_restoredState = ViewState();
    m_storedFileName.clear();
    m_storedState = ViewState();
}

std::optional<PDFLastViewKeeper::ViewState> PDFLastViewKeeper::readView(const QString& fileName)
{
    QSettings settings = PDFLastViewKeeperHelper::createSettings();
    settings.beginGroup(PDFLastViewKeeperHelper::GROUP);
    const QStringList values = settings.value(PDFLastViewKeeperHelper::getKey(fileName)).toStringList();
    settings.endGroup();

    // Time, page, point of the page, zoom, zoom mode
    if (values.size() != 6)
    {
        return std::nullopt;
    }

    std::array<bool, 5> isValid = { };
    ViewState state;
    state.pageIndex = values[1].toLongLong(&isValid[0]);
    state.pagePoint.setX(values[2].toDouble(&isValid[1]));
    state.pagePoint.setY(values[3].toDouble(&isValid[2]));
    state.zoom = values[4].toDouble(&isValid[3]);
    state.zoomMode = values[5].toInt(&isValid[4]);

    const bool isEachValid = std::all_of(isValid.cbegin(), isValid.cend(), [](bool value) { return value; });
    if (!isEachValid || !state.isValid() || !qIsFinite(state.pagePoint.x()) || !qIsFinite(state.pagePoint.y()) || !qIsFinite(state.zoom) || state.zoom <= 0.0)
    {
        return std::nullopt;
    }

    return state;
}

void PDFLastViewKeeper::writeView(const QString& fileName, const ViewState& state)
{
    QSettings settings = PDFLastViewKeeperHelper::createSettings();

    settings.beginGroup(PDFLastViewKeeperHelper::GROUP_PAGES);
    settings.remove(QFileInfo(fileName).absoluteFilePath());
    settings.endGroup();

    settings.beginGroup(PDFLastViewKeeperHelper::GROUP);
    const QStringList values = { QString::number(QDateTime::currentMSecsSinceEpoch()),
                                 QString::number(state.pageIndex),
                                 QString::number(state.pagePoint.x(), 'g', 17),
                                 QString::number(state.pagePoint.y(), 'g', 17),
                                 QString::number(state.zoom, 'g', 17),
                                 QString::number(state.zoomMode) };
    settings.setValue(PDFLastViewKeeperHelper::getKey(fileName), values);

    // Documents, which were not opened for the longest time, are forgotten
    const QStringList keys = settings.childKeys();
    if (keys.size() > MAXIMUM_DOCUMENTS)
    {
        std::vector<std::pair<qint64, QString>> documents;
        documents.reserve(size_t(keys.size()));
        for (const QString& key : keys)
        {
            documents.emplace_back(settings.value(key).toStringList().value(0).toLongLong(), key);
        }
        std::sort(documents.begin(), documents.end());
        documents.resize(documents.size() - size_t(MAXIMUM_DOCUMENTS));
        for (const auto& document : documents)
        {
            settings.remove(document.second);
        }
    }
    settings.endGroup();
}

bool PDFLastViewKeeper::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Resize && !m_isShowingRestoredView && isRestoredViewShown())
    {
        // The widget has its new size already, but the view is not updated yet
        pdf::PDFBoolGuard guard(m_isShowingRestoredView);
        m_proxy->update();
        showRestoredView();
    }

    return BaseClass::eventFilter(watched, event);
}

void PDFLastViewKeeper::showRestoredView()
{
    pdf::PDFBoolGuard guard(m_isShowingRestoredView);
    m_proxy->setViewState(m_restoredState);
    m_restoredPosition = m_proxy->getViewPosition();
}

bool PDFLastViewKeeper::isRestoredViewShown() const
{
    return m_proxy && m_proxy->getDocument() && m_restoredState.isValid() && m_proxy->getViewPosition() == m_restoredPosition;
}

}   // namespace pdfviewer
