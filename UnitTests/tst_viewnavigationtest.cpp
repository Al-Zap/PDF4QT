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

#include "pdfviewhistory.h"
#include "pdfgotosheetdialog.h"
#include "pdfcms.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentwriter.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfeditormainwindow.h"
#include "pdfprogramcontroller.h"
#include "pdfprogress.h"
#include "pdfribbon.h"
#include "pdfwidgetannotation.h"

#include <QtTest>
#include <QAction>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QPainter>
#include <QScrollBar>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>

#include <functional>
#include <memory>

/// Previous View / Next View (PDFViewHistory), Go to Sheet (PDFGoToSheetDialog)
/// and Dim Drawing (PDFDrawingDimmer), also in a real PDFEditorMainWindow
class ViewNavigationTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();

    void viewStateIsRestored();
    void viewStateKeepsFitMode();
    void resizeKeepsPlaceOfFitMode();
    void nextPageOfDifferentSizes();
    void rotationKeepsPage();
    void fitFollowsNewPage();
    void historyFollowsJumps();
    void historyIgnoresSmallMoves();
    void historyRestoresZoomOfZoomBox();
    void historyAfterDocumentChange();
    void historyIsLimited();
    void historyByMouseButtons();
    void findSheets();
    void goToSheetDialog();
    void dimmerFadesDrawingOnly();
    void actionsInEditor();

private:
    static pdf::PDFDocument createDocument(int pageCount, const QStringList& labels = QStringList());
    static pdf::PDFDocument createDocumentOfSizes(const std::vector<QSizeF>& sizes);
    static void handleNextModalWidget(std::function<void(QWidget*)> function);

    QTemporaryDir m_directory;
    std::unique_ptr<pdfviewer::PDFEditorMainWindow> m_window;
};

/// Page view without a window
struct ViewNavigationFixture
{
    pdf::PDFDocument document;
    pdf::PDFCMSManager cms{nullptr};
    pdf::PDFProgress progress{nullptr};
    pdf::PDFWidget widget{&cms, pdf::RendererEngine::QPainter, nullptr};

    explicit ViewNavigationFixture(pdf::PDFDocument doc, pdf::PageLayout pageLayout, QSize size) :
        document(std::move(doc))
    {
        widget.resize(size);
        widget.getDrawWidgetProxy()->setProgress(&progress);
        widget.setDocument(pdf::PDFModifiedDocument(&document, nullptr), {});
        widget.getDrawWidgetProxy()->setPageLayout(pageLayout);
        settle();
    }

    ~ViewNavigationFixture()
    {
        widget.setDocument(pdf::PDFModifiedDocument(), {});
    }

    /// The widget is never shown, so its layout must be activated by hand
    void settle()
    {
        for (int i = 0; i < 4; ++i)
        {
            widget.layout()->activate();
            widget.getDrawWidgetProxy()->update();
        }
    }

    pdf::PDFDrawWidgetProxy* proxy() { return widget.getDrawWidgetProxy(); }

    /// Position of the point of the page in the view
    QPointF getDevicePoint(pdf::PDFInteger pageIndex, QPointF pagePoint)
    {
        const pdf::PDFWidgetSnapshot snapshot = proxy()->getSnapshot();
        const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(pageIndex);
        return item ? item->pageToDeviceMatrix.map(pagePoint) : QPointF(-1e6, -1e6);
    }

    QPointF getViewCenter() { return QRectF(widget.getDrawWidget()->getWidget()->rect()).center(); }
};

pdf::PDFDocument ViewNavigationTest::createDocument(int pageCount, const QStringList& labels)
{
    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < pageCount; ++i)
    {
        // 36 x 24 in sheets with a black square and a frame
        pdf::PDFPageContentStreamBuilder contentBuilder(&builder);
        QPainter* painter = contentBuilder.beginNewPage(QRectF(0, 0, 2592, 1728));
        painter->fillRect(QRectF(400, 400, 600, 600), Qt::black);
        painter->setPen(QPen(Qt::black, 6.0));
        painter->drawRect(QRectF(100, 100, 2392, 1528));
        contentBuilder.end(painter);
    }

    if (!labels.isEmpty())
    {
        pdf::PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("PageLabels");
        factory.beginDictionary();
        factory.beginDictionaryItem("Nums");
        factory.beginArray();
        for (int i = 0; i < labels.size(); ++i)
        {
            factory << pdf::PDFInteger(i);
            factory.beginDictionary();
            factory.beginDictionaryItem("P");
            factory << labels[i];
            factory.endDictionaryItem();
            factory.endDictionary();
        }
        factory.endArray();
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(builder.getCatalogReference(), factory.takeObject());
    }

    return builder.build();
}

void ViewNavigationTest::handleNextModalWidget(std::function<void(QWidget*)> function)
{
    QTimer* timer = new QTimer();
    timer->setInterval(20);
    QObject::connect(timer, &QTimer::timeout, timer, [timer, function]()
    {
        if (QWidget* widget = QApplication::activeModalWidget())
        {
            timer->stop();
            timer->deleteLater();
            function(widget);
        }
    });
    timer->start();
}

void ViewNavigationTest::initTestCase()
{
    QVERIFY(m_directory.isValid());
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("PDF4QT-UnitTests");
    QCoreApplication::setApplicationName("PDF4QT View Navigation Test");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_directory.filePath("settings"));
    QSettings().clear();
}

void ViewNavigationTest::cleanupTestCase()
{
    m_window.reset();
    QSettings().clear();
}

void ViewNavigationTest::viewStateIsRestored()
{
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 2592, 1728));
    const pdf::PDFObjectReference rotatedPage = builder.appendPage(QRectF(0, 0, 2592, 1728));
    builder.setPageRotation(rotatedPage, pdf::PageRotation::Rotate90);
    builder.appendPage(QRectF(0, 0, 2592, 1728));

    for (pdf::PageLayout layout : { pdf::PageLayout::OneColumn, pdf::PageLayout::SinglePage })
    {
        ViewNavigationFixture fixture(builder.build(), layout, QSize(1000, 700));
        pdf::PDFDrawWidgetProxy* proxy = fixture.proxy();

        // Without a document there is no place
        QVERIFY(!pdf::PDFDrawWidgetProxy::ViewState().isValid());

        for (pdf::PDFInteger pageIndex : { 0, 1, 2 })
        {
            // A detail of the sheet
            const QRectF detail(1500, 900, 300, 200);
            proxy->zoomToPageRectangle(pageIndex, detail);
            fixture.settle();

            const pdf::PDFDrawWidgetProxy::ViewState state = proxy->getViewState();
            QVERIFY(state.isValid());
            QCOMPARE(state.pageIndex, pageIndex);
            QVERIFY2(QLineF(state.pagePoint, detail.center()).length() < 3.0, qPrintable(QString("page %1: %2 %3").arg(pageIndex).arg(state.pagePoint.x()).arg(state.pagePoint.y())));
            QCOMPARE(state.zoom, proxy->getZoom());

            // Another place and zoom, then back
            const pdf::PDFInteger otherPage = (pageIndex + 1) % 3;
            proxy->zoom(0.3);
            proxy->goToPage(otherPage);
            fixture.settle();
            QVERIFY(proxy->getViewState().pageIndex != pageIndex || !qFuzzyCompare(proxy->getZoom(), state.zoom));

            proxy->setViewState(state);
            fixture.settle();

            QVERIFY(qAbs(proxy->getZoom() - state.zoom) < 1e-9);
            const QPointF center = fixture.getDevicePoint(pageIndex, detail.center());
            QVERIFY2(QLineF(center, fixture.getViewCenter()).length() < 3.0, qPrintable(QString("page %1: %2 %3").arg(pageIndex).arg(center.x()).arg(center.y())));
            QVERIFY(pdf::PDFViewHistory::isSameView(state, proxy->getViewState()));
        }

        // Invalid states do nothing
        const pdf::PDFDrawWidgetProxy::ViewState state = proxy->getViewState();
        pdf::PDFDrawWidgetProxy::ViewState invalidState = state;
        invalidState.pageIndex = 17;
        proxy->setViewState(invalidState);
        proxy->setViewState(pdf::PDFDrawWidgetProxy::ViewState());
        QVERIFY(pdf::PDFViewHistory::isSameView(state, proxy->getViewState()));
    }
}

void ViewNavigationTest::viewStateKeepsFitMode()
{
    ViewNavigationFixture fixture(createDocument(3), pdf::PageLayout::SinglePage, QSize(1000, 700));
    pdf::PDFDrawWidgetProxy* proxy = fixture.proxy();

    proxy->performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
    fixture.settle();
    const pdf::PDFReal fitZoom = proxy->getZoom();
    const pdf::PDFDrawWidgetProxy::ViewState fitState = proxy->getViewState();
    QVERIFY(fitState.zoomMode != 0);

    proxy->zoom(2.0);
    proxy->goToPage(2);
    fixture.settle();
    const pdf::PDFDrawWidgetProxy::ViewState zoomedState = proxy->getViewState();
    QCOMPARE(zoomedState.zoomMode, 0);

    // The fit follows the size of the view again after the return
    proxy->setViewState(fitState);
    fixture.settle();
    QVERIFY(qAbs(proxy->getZoom() - fitZoom) < 1e-6);
    fixture.widget.resize(700, 500);
    fixture.settle();
    QVERIFY(proxy->getZoom() < fitZoom * 0.9);

    // And the zoom of the other place is not a fit
    proxy->setViewState(zoomedState);
    fixture.settle();
    QVERIFY(qAbs(proxy->getZoom() - 2.0) < 1e-9);
    fixture.widget.resize(1000, 700);
    fixture.settle();
    QVERIFY(qAbs(proxy->getZoom() - 2.0) < 1e-9);
}

pdf::PDFDocument ViewNavigationTest::createDocumentOfSizes(const std::vector<QSizeF>& sizes)
{
    pdf::PDFDocumentBuilder builder;
    for (const QSizeF& size : sizes)
    {
        builder.appendPage(QRectF(QPointF(0, 0), size));
    }
    return builder.build();
}

void ViewNavigationTest::resizeKeepsPlaceOfFitMode()
{
    // The zoom follows the width of the view, when a panel is opened next to the drawing.
    // The offsets are in pixels, so another sheet of a longer set was displayed.
    ViewNavigationFixture fixture(createDocument(30), pdf::PageLayout::OneColumn, QSize(1200, 800));
    pdf::PDFDrawWidgetProxy* proxy = fixture.proxy();
    proxy->performOperation(pdf::PDFDrawWidgetProxy::ZoomFitWidth);
    fixture.settle();
    proxy->goToPage(20);
    proxy->scrollByPixels(QPoint(0, -100));
    fixture.settle();

    // Point of the sheet at the top of the view
    auto getTopPoint = [&fixture]()
    {
        const pdf::PDFWidgetSnapshot snapshot = fixture.proxy()->getSnapshot();
        const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(20);
        return item ? item->pageToDeviceMatrix.inverted().map(QPointF(0, 0)).y() : qQNaN();
    };

    const pdf::PDFReal zoom = proxy->getZoom();
    const pdf::PDFReal top = getTopPoint();
    QVERIFY(top > 0.0 && top < 1728.0);

    for (const QSize size : { QSize(700, 800), QSize(1000, 500), QSize(1200, 800) })
    {
        fixture.widget.resize(size);
        fixture.settle();
        QVERIFY2(qAbs(getTopPoint() - top) < 40.0, qPrintable(QString("%1 %2 instead of %3").arg(size.width()).arg(getTopPoint()).arg(top)));
    }
    QVERIFY(qAbs(proxy->getZoom() - zoom) < 1e-9);

    // A zoom chosen by the user is not changed by the size of the view, neither the place
    proxy->zoom(1.0);
    fixture.settle();
    const pdf::PDFReal zoomedTop = getTopPoint();
    fixture.widget.resize(900, 800);
    fixture.settle();
    QVERIFY(qAbs(proxy->getZoom() - 1.0) < 1e-9);
    QVERIFY(qAbs(getTopPoint() - zoomedTop) < 1.0);
}

void ViewNavigationTest::nextPageOfDifferentSizes()
{
    // A letter cover page and large sheets: the step of the scrollbar is the height
    // of the first page, so Page Down stopped in the middle of the sheets.
    const std::vector<QSizeF> sizes = { QSizeF(612, 792), QSizeF(2592, 1728), QSizeF(2592, 1728), QSizeF(612, 792), QSizeF(2592, 1728) };
    ViewNavigationFixture fixture(createDocumentOfSizes(sizes), pdf::PageLayout::OneColumn, QSize(1000, 700));
    fixture.widget.show();
    pdf::PDFDrawWidgetProxy* proxy = fixture.proxy();
    proxy->zoom(0.5);
    proxy->goToPage(0);
    fixture.settle();

    // Position of the top edge of the page in the view, as a part of its height
    auto getTop = [&](pdf::PDFInteger pageIndex)
    {
        const QPointF top = fixture.getDevicePoint(pageIndex, QPointF(0, sizes[pageIndex].height()));
        const QPointF bottom = fixture.getDevicePoint(pageIndex, QPointF(0, 0));
        return -top.y() / (bottom.y() - top.y());
    };

    const pdf::PDFReal firstTop = getTop(0);
    for (pdf::PDFInteger pageIndex = 1; pageIndex < pdf::PDFInteger(sizes.size()); ++pageIndex)
    {
        proxy->performOperation(pdf::PDFDrawWidgetProxy::NavigateNextPage);
        fixture.settle();
        QVERIFY2(qAbs(getTop(pageIndex) - firstTop) < 0.02, qPrintable(QString("page %1: %2").arg(pageIndex).arg(getTop(pageIndex))));
    }

    for (pdf::PDFInteger pageIndex = pdf::PDFInteger(sizes.size()) - 2; pageIndex >= 0; --pageIndex)
    {
        proxy->performOperation(pdf::PDFDrawWidgetProxy::NavigatePreviousPage);
        fixture.settle();
        QVERIFY2(qAbs(getTop(pageIndex) - firstTop) < 0.02, qPrintable(QString("page %1: %2").arg(pageIndex).arg(getTop(pageIndex))));
    }

    // The end of the document is reached from the last page
    proxy->goToPage(4);
    fixture.settle();
    proxy->performOperation(pdf::PDFDrawWidgetProxy::NavigateNextPage);
    fixture.settle();
    QCOMPARE(fixture.widget.getVerticalScrollbar()->value(), fixture.widget.getVerticalScrollbar()->maximum());
}

void ViewNavigationTest::rotationKeepsPage()
{
    ViewNavigationFixture fixture(createDocument(10), pdf::PageLayout::OneColumn, QSize(1000, 700));
    pdf::PDFDrawWidgetProxy* proxy = fixture.proxy();
    const QRectF detail(1500, 900, 300, 200);
    proxy->zoomToPageRectangle(7, detail);
    fixture.settle();
    const pdf::PDFReal zoom = proxy->getZoom();

    for (pdf::PDFDrawWidgetProxy::Operation operation : { pdf::PDFDrawWidgetProxy::RotateRight, pdf::PDFDrawWidgetProxy::RotateRight, pdf::PDFDrawWidgetProxy::RotateLeft })
    {
        proxy->performOperation(operation);
        fixture.settle();
        QVERIFY(qAbs(proxy->getZoom() - zoom) < 1e-9);
        const QPointF center = fixture.getDevicePoint(7, detail.center());
        QVERIFY2(QLineF(center, fixture.getViewCenter()).length() < 4.0, qPrintable(QString("%1 %2").arg(center.x()).arg(center.y())));
    }

    // A fit mode stays on, only its zoom is changed
    proxy->performOperation(pdf::PDFDrawWidgetProxy::ZoomFitWidth);
    fixture.settle();
    const pdf::PDFDrawWidgetProxy::ViewState state = proxy->getViewState();
    proxy->performOperation(pdf::PDFDrawWidgetProxy::RotateRight);
    fixture.settle();
    QCOMPARE(proxy->getViewState().zoomMode, state.zoomMode);
    QCOMPARE(proxy->getViewState().pageIndex, state.pageIndex);
}

void ViewNavigationTest::fitFollowsNewPage()
{
    // Single page layout with the whole page displayed: the next page was displayed
    // by the zoom of the previous page
    const std::vector<QSizeF> sizes = { QSizeF(612, 792), QSizeF(2592, 1728), QSizeF(612, 792) };
    ViewNavigationFixture fixture(createDocumentOfSizes(sizes), pdf::PageLayout::SinglePage, QSize(1000, 700));
    fixture.widget.show();
    pdf::PDFDrawWidgetProxy* proxy = fixture.proxy();
    proxy->performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
    fixture.settle();
    QVERIFY(QTest::qWaitForWindowExposed(&fixture.widget));
    QCoreApplication::processEvents();

    QScrollBar* scrollbar = fixture.widget.getVerticalScrollbar();
    for (const int pageIndex : { 1, 2, 1, 0 })
    {
        // No update and no painting between the change of the page and the check
        scrollbar->setValue(pageIndex);
        const pdf::PDFReal expectedZoom = proxy->getZoomHintForPage(pdf::PDFDrawWidgetProxy::ZoomHint::Fit, pageIndex);
        QVERIFY2(qAbs(proxy->getZoom() - expectedZoom) < 1e-6, qPrintable(QString("page %1: %2 instead of %3").arg(pageIndex).arg(proxy->getZoom()).arg(expectedZoom)));
        QCoreApplication::processEvents();
        fixture.widget.getDrawWidget()->getWidget()->grab();
    }
}

void ViewNavigationTest::historyFollowsJumps()
{
    for (pdf::PageLayout layout : { pdf::PageLayout::OneColumn, pdf::PageLayout::SinglePage })
    {
        ViewNavigationFixture fixture(createDocument(6), layout, QSize(1000, 700));
        pdf::PDFDrawWidgetProxy* proxy = fixture.proxy();
        pdf::PDFViewHistory history(proxy, nullptr);
        QSignalSpy spy(&history, &pdf::PDFViewHistory::historyChanged);

        proxy->performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
        fixture.settle();

        QVERIFY(!history.canGoBack());
        QVERIFY(!history.canGoForward());
        history.goBack();
        history.goForward();
        QCOMPARE(history.getCount(), size_t(0));

        // A jump to another sheet (thumbnail, bookmark, link)
        proxy->goToPage(3);
        fixture.settle();
        QCOMPARE(proxy->getViewState().pageIndex, pdf::PDFInteger(3));
        QVERIFY(history.canGoBack());
        QVERIFY(!history.canGoForward());
        QCOMPARE(history.getCount(), size_t(2));
        QCOMPARE(spy.count(), 1);

        // The user zooms into a detail of the sheet by hand and jumps to the next place
        proxy->zoom(proxy->getZoom() * 3.0, fixture.getDevicePoint(3, QPointF(700, 700)));
        fixture.settle();
        const pdf::PDFDrawWidgetProxy::ViewState detailState = proxy->getViewState();
        proxy->goToPage(5);
        fixture.settle();
        QCOMPARE(history.getCount(), size_t(3));

        // Back returns to the detail as it was left, not to the place of the first jump
        history.goBack();
        fixture.settle();
        QVERIFY(pdf::PDFViewHistory::isSameView(detailState, proxy->getViewState()));
        QVERIFY(history.canGoBack());
        QVERIFY(history.canGoForward());

        history.goBack();
        fixture.settle();
        QCOMPARE(proxy->getViewState().pageIndex, pdf::PDFInteger(0));
        QVERIFY(!history.canGoBack());
        QCOMPARE(history.getCount(), size_t(3));

        // Forward goes through the same places
        history.goForward();
        fixture.settle();
        QVERIFY(pdf::PDFViewHistory::isSameView(detailState, proxy->getViewState()));
        history.goForward();
        fixture.settle();
        QCOMPARE(proxy->getViewState().pageIndex, pdf::PDFInteger(5));
        QVERIFY(!history.canGoForward());

        // A place left by Previous View is remembered as it was left
        history.goBack();
        fixture.settle();
        proxy->zoom(proxy->getZoom() * 1.5, fixture.getDevicePoint(3, QPointF(900, 900)));
        fixture.settle();
        const pdf::PDFDrawWidgetProxy::ViewState movedState = proxy->getViewState();
        history.goBack();
        fixture.settle();
        history.goForward();
        fixture.settle();
        QVERIFY(pdf::PDFViewHistory::isSameView(movedState, proxy->getViewState()));

        // A new jump from the middle of the history forgets the places ahead
        proxy->goToPage(1);
        fixture.settle();
        QVERIFY(!history.canGoForward());
        QCOMPARE(history.getCount(), size_t(3));
        history.goBack();
        fixture.settle();
        QVERIFY(pdf::PDFViewHistory::isSameView(movedState, proxy->getViewState()));

        history.clear();
        QVERIFY(!history.canGoBack());
        QVERIFY(!history.canGoForward());
    }
}

void ViewNavigationTest::historyIgnoresSmallMoves()
{
    ViewNavigationFixture fixture(createDocument(4), pdf::PageLayout::OneColumn, QSize(1000, 700));
    pdf::PDFDrawWidgetProxy* proxy = fixture.proxy();
    pdf::PDFViewHistory history(proxy, nullptr);

    proxy->performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
    fixture.settle();
    proxy->goToPage(0);
    fixture.settle();

    // The displayed page again, scrolling, paging and zooming by hand are not jumps
    proxy->goToPage(0);
    proxy->scrollByPixels(QPoint(0, -300));
    proxy->performOperation(pdf::PDFDrawWidgetProxy::NavigateNextPage);
    proxy->performOperation(pdf::PDFDrawWidgetProxy::ZoomIn);
    fixture.settle();
    QCOMPARE(history.getCount(), size_t(0));
    QVERIFY(!history.canGoBack());

    // A search result in the view (the view does not move)
    const pdf::PDFDrawWidgetProxy::ViewState state = proxy->getViewState();
    proxy->goToPageAndEnsureVisible(state.pageIndex, QRectF(state.pagePoint, QSizeF(10, 10)));
    fixture.settle();
    QCOMPARE(history.getCount(), size_t(0));

    // Same view: zoom and position tolerances
    pdf::PDFDrawWidgetProxy::ViewState other = state;
    QVERIFY(pdf::PDFViewHistory::isSameView(state, other));
    other.pagePoint += QPointF(2.0, 2.0) / state.zoom;
    QVERIFY(pdf::PDFViewHistory::isSameView(state, other));
    other.pagePoint += QPointF(200.0, 0.0) / state.zoom;
    QVERIFY(!pdf::PDFViewHistory::isSameView(state, other));
    other = state;
    other.zoom *= 1.2;
    QVERIFY(!pdf::PDFViewHistory::isSameView(state, other));
    other = state;
    other.pageIndex += 1;
    QVERIFY(!pdf::PDFViewHistory::isSameView(state, other));
    QVERIFY(!pdf::PDFViewHistory::isSameView(state, pdf::PDFDrawWidgetProxy::ViewState()));
    QVERIFY(pdf::PDFViewHistory::isSameView(pdf::PDFDrawWidgetProxy::ViewState(), pdf::PDFDrawWidgetProxy::ViewState()));
}

void ViewNavigationTest::historyRestoresZoomOfZoomBox()
{
    ViewNavigationFixture fixture(createDocument(2), pdf::PageLayout::SinglePage, QSize(1000, 700));
    pdf::PDFDrawWidgetProxy* proxy = fixture.proxy();
    pdf::PDFViewHistory history(proxy, nullptr);

    proxy->performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
    fixture.settle();
    const pdf::PDFReal fitZoom = proxy->getZoom();

    // Zoom box into a detail, Previous View shows the whole sheet again (zoom previous)
    proxy->zoomToPageRectangle(0, QRectF(1800, 300, 240, 120));
    fixture.settle();
    QVERIFY(proxy->getZoom() > fitZoom * 4.0);
    QVERIFY(history.canGoBack());

    history.goBack();
    fixture.settle();
    QVERIFY(qAbs(proxy->getZoom() - fitZoom) < 1e-6);

    history.goForward();
    fixture.settle();
    QVERIFY(proxy->getZoom() > fitZoom * 4.0);
    const QPointF center = fixture.getDevicePoint(0, QRectF(1800, 300, 240, 120).center());
    QVERIFY2(QLineF(center, fixture.getViewCenter()).length() < 3.0, qPrintable(QString("%1 %2 / %3 %4").arg(center.x()).arg(center.y()).arg(fixture.getViewCenter().x()).arg(fixture.getViewCenter().y())));
}

void ViewNavigationTest::historyAfterDocumentChange()
{
    ViewNavigationFixture fixture(createDocument(6), pdf::PageLayout::SinglePage, QSize(1000, 700));
    pdf::PDFDrawWidgetProxy* proxy = fixture.proxy();
    pdf::PDFViewHistory history(proxy, nullptr);

    proxy->goToPage(5);
    proxy->goToPage(2);
    proxy->goToPage(4);
    fixture.settle();
    QCOMPARE(history.getCount(), size_t(4));

    // A markup is added: the places stay
    history.setDocument(pdf::PDFModifiedDocument(&fixture.document, nullptr, pdf::PDFModifiedDocument::Annotation));
    QCOMPARE(history.getCount(), size_t(4));

    // Pages 4 to 6 are deleted (the view is preserved): their places are dropped
    pdf::PDFDocument shortDocument = createDocument(3);
    const pdf::PDFModifiedDocument::ModificationFlags flags(pdf::PDFModifiedDocument::Reset | pdf::PDFModifiedDocument::PreserveUndoRedo | pdf::PDFModifiedDocument::PreserveView);
    fixture.widget.setDocument(pdf::PDFModifiedDocument(&shortDocument, nullptr, flags), {});
    history.setDocument(pdf::PDFModifiedDocument(&shortDocument, nullptr, flags));
    fixture.settle();
    QCOMPARE(history.getCount(), size_t(2));
    QVERIFY(history.canGoBack());
    history.goBack();
    fixture.settle();
    QCOMPARE(proxy->getViewState().pageIndex, pdf::PDFInteger(0));
    history.goForward();
    fixture.settle();
    QCOMPARE(proxy->getViewState().pageIndex, pdf::PDFInteger(2));

    // Another document: nothing to return to
    pdf::PDFDocument otherDocument = createDocument(4);
    fixture.widget.setDocument(pdf::PDFModifiedDocument(&otherDocument, nullptr), {});
    history.setDocument(pdf::PDFModifiedDocument(&otherDocument, nullptr));
    QCOMPARE(history.getCount(), size_t(0));
    QVERIFY(!history.canGoBack());

    proxy->goToPage(3);
    fixture.settle();
    QVERIFY(history.canGoBack());
    history.setDocument(pdf::PDFModifiedDocument());
    QVERIFY(!history.canGoBack());

    fixture.widget.setDocument(pdf::PDFModifiedDocument(&fixture.document, nullptr), {});
}

void ViewNavigationTest::historyIsLimited()
{
    ViewNavigationFixture fixture(createDocument(3), pdf::PageLayout::SinglePage, QSize(1000, 700));
    pdf::PDFDrawWidgetProxy* proxy = fixture.proxy();
    pdf::PDFViewHistory history(proxy, nullptr);

    for (size_t i = 0; i < pdf::PDFViewHistory::MAX_ENTRIES + 20; ++i)
    {
        proxy->goToPage(pdf::PDFInteger((i + 1) % 3));
    }
    fixture.settle();
    QCOMPARE(history.getCount(), pdf::PDFViewHistory::MAX_ENTRIES);

    // All remembered places can be walked back
    size_t steps = 0;
    while (history.canGoBack())
    {
        history.goBack();
        ++steps;
    }
    QCOMPARE(steps, pdf::PDFViewHistory::MAX_ENTRIES - 1);
    QVERIFY(history.canGoForward());
}

void ViewNavigationTest::historyByMouseButtons()
{
    ViewNavigationFixture fixture(createDocument(4), pdf::PageLayout::SinglePage, QSize(1000, 700));
    pdf::PDFDrawWidgetProxy* proxy = fixture.proxy();
    pdf::PDFViewHistory history(proxy, nullptr);

    proxy->goToPage(2);
    fixture.settle();
    QCOMPARE(proxy->getViewState().pageIndex, pdf::PDFInteger(2));

    QWidget* drawWidget = fixture.widget.getDrawWidget()->getWidget();
    auto press = [drawWidget](Qt::MouseButton button)
    {
        const QPoint position(300, 300);
        QMouseEvent event(QEvent::MouseButtonPress, position, drawWidget->mapToGlobal(position), button, button, Qt::NoModifier);
        QApplication::sendEvent(drawWidget, &event);
    };

    press(Qt::BackButton);
    fixture.settle();
    QCOMPARE(proxy->getViewState().pageIndex, pdf::PDFInteger(0));

    press(Qt::ForwardButton);
    fixture.settle();
    QCOMPARE(proxy->getViewState().pageIndex, pdf::PDFInteger(2));

    // Nothing ahead: the button does nothing
    press(Qt::ForwardButton);
    fixture.settle();
    QCOMPARE(proxy->getViewState().pageIndex, pdf::PDFInteger(2));
}

void ViewNavigationTest::findSheets()
{
    const QStringList names = { "G-001 COVER SHEET",
                                "C-101 SITE PLAN",
                                "C-12 GRADING PLAN",
                                "E-101 SITE LIGHTING PLAN",
                                "E-102 SITE LIGHTING PLAN - NORTH",
                                "E-501 LIGHTING DETAILS",
                                "E-601 PANEL SCHEDULES",
                                "Page 8",
                                "LT-1 PHOTOMETRIC PLAN",
                                "12 OLD SHEET",
                                "Page 11",
                                "Page 12" };
    using Pages = std::vector<pdf::PDFInteger>;
    auto find = [&names](const QString& text) { return pdfviewer::PDFGoToSheetDialog::findSheets(names, text); };

    // Nothing typed: all sheets in their order
    QCOMPARE(find(QString()).size(), size_t(names.size()));
    QCOMPARE(find("   ").front(), pdf::PDFInteger(0));

    // Sheet numbers without dashes, dots and case
    QCOMPARE(find("E-101"), Pages({ 3 }));
    QCOMPARE(find("e101"), Pages({ 3 }));
    QCOMPARE(find("e 101").front(), pdf::PDFInteger(3));
    QCOMPARE(find("lt1"), Pages({ 8 }));

    // The start of a sheet number: sheets in their order
    const Pages electrical = find("E-");
    QVERIFY(electrical.size() >= 4);
    QCOMPARE(Pages(electrical.begin(), electrical.begin() + 4), Pages({ 3, 4, 5, 6 }));
    QCOMPARE(find("e-1"), Pages({ 3, 4 }));

    // A number: the sheet of the number first, then the page of the number, then sheet numbers starting with it
    const Pages twelve = find("12");
    QVERIFY(twelve.size() >= 3);
    QCOMPARE(twelve[0], pdf::PDFInteger(9));
    QCOMPARE(twelve[1], pdf::PDFInteger(11));
    QVERIFY(std::find(twelve.begin(), twelve.end(), pdf::PDFInteger(2)) != twelve.end());
    QCOMPARE(find("8").front(), pdf::PDFInteger(7));
    QCOMPARE(find("4").front(), pdf::PDFInteger(3));

    // Words of the name, all of them must be found
    QCOMPARE(find("lighting"), Pages({ 3, 4, 5 }));
    QCOMPARE(find("lighting north"), Pages({ 4 }));
    QCOMPARE(find("site plan"), Pages({ 1, 3, 4 }));
    QCOMPARE(find("LIGHT det"), Pages({ 5 }));
    QCOMPARE(find("photo"), Pages({ 8 }));
    QCOMPARE(find("metric"), Pages({ 8 }));
    QCOMPARE(find("schedules panel"), Pages({ 6 }));

    // Nothing found
    QVERIFY(find("plumbing").empty());
    QVERIFY(find("99").empty());
    QVERIFY(pdfviewer::PDFGoToSheetDialog::findSheets(QStringList(), "a").empty());
}

void ViewNavigationTest::goToSheetDialog()
{
    const QStringList names = { "G-001 COVER SHEET", "C-101 SITE PLAN", "E-101 SITE LIGHTING PLAN", "E-102 SITE LIGHTING PLAN - NORTH", "E-501 LIGHTING DETAILS" };
    pdfviewer::PDFGoToSheetDialog dialog(names, 3, nullptr);

    QLineEdit* edit = dialog.findChild<QLineEdit*>("sheetEdit");
    QTreeWidget* list = dialog.findChild<QTreeWidget*>("sheetList");
    QLabel* statusLabel = dialog.findChild<QLabel*>("statusLabel");
    QVERIFY(edit && list && statusLabel);

    // All sheets with their page numbers, the displayed sheet is selected
    QCOMPARE(list->topLevelItemCount(), 5);
    QCOMPARE(list->topLevelItem(2)->text(0), QString("3"));

    // Sheets with names need no hint; numbered pages can get one
    QLabel* hintLabel = dialog.findChild<QLabel*>("hintLabel");
    QVERIFY(hintLabel);
    QVERIFY(hintLabel->isHidden());
    QVERIFY(pdfviewer::PDFGoToSheetDialog::hasSheetNames(names));
    QVERIFY(!pdfviewer::PDFGoToSheetDialog::hasSheetNames(QStringList{ "Page 1", "Page 2" }));
    QVERIFY(pdfviewer::PDFGoToSheetDialog::hasSheetNames(QStringList{ "Page 1", "E-101" }));
    QVERIFY(!pdfviewer::PDFGoToSheetDialog::hasSheetNames(QStringList()));
    dialog.setHint("Name the sheets");
    QVERIFY(!hintLabel->isHidden());
    QCOMPARE(hintLabel->text(), QString("Name the sheets"));
    dialog.setHint(QString());
    QVERIFY(hintLabel->isHidden());
    QCOMPARE(list->topLevelItem(2)->text(1), QString("E-101 SITE LIGHTING PLAN"));
    QCOMPARE(dialog.getSelectedPage(), pdf::PDFInteger(3));

    // Typing filters the list, the best match is selected
    QTest::keyClicks(edit, "lighting");
    QCOMPARE(list->topLevelItemCount(), 3);
    QCOMPARE(dialog.getSelectedPage(), pdf::PDFInteger(2));
    QVERIFY(statusLabel->text().contains("3"));

    // Arrows walk the list while the text has the focus
    QTest::keyClick(edit, Qt::Key_Down);
    QCOMPARE(dialog.getSelectedPage(), pdf::PDFInteger(3));
    QTest::keyClick(edit, Qt::Key_Down);
    QTest::keyClick(edit, Qt::Key_Down);
    QCOMPARE(dialog.getSelectedPage(), pdf::PDFInteger(4));
    QTest::keyClick(edit, Qt::Key_Up);
    QCOMPARE(dialog.getSelectedPage(), pdf::PDFInteger(3));
    QCOMPARE(edit->text(), QString("lighting"));

    // No match: nothing to go to, Enter keeps the dialog
    edit->setText("plumbing");
    QCOMPARE(list->topLevelItemCount(), 0);
    QCOMPARE(dialog.getSelectedPage(), pdf::PDFInteger(-1));
    QVERIFY(!statusLabel->text().isEmpty());
    dialog.show();
    QTest::keyClick(edit, Qt::Key_Return);
    QVERIFY(dialog.isVisible());
    QCOMPARE(dialog.result(), int(QDialog::Rejected));

    // Enter goes to the best match
    edit->setText("e501");
    QCOMPARE(dialog.getSelectedPage(), pdf::PDFInteger(4));
    QTest::keyClick(edit, Qt::Key_Return);
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QCOMPARE(dialog.getSelectedPage(), pdf::PDFInteger(4));
}

/// Draws a red square as a markup would be drawn over the page
class ViewNavigationTestMarkup : public pdf::IDocumentDrawInterface
{
public:
    virtual void drawPage(QPainter* painter,
                          pdf::PDFInteger pageIndex,
                          const pdf::PDFPrecompiledPage* compiledPage,
                          pdf::PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const pdf::PDFColorConvertor& convertor,
                          QList<pdf::PDFRenderError>& errors) const override
    {
        Q_UNUSED(pageIndex);
        Q_UNUSED(compiledPage);
        Q_UNUSED(layoutGetter);
        Q_UNUSED(convertor);
        Q_UNUSED(errors);
        painter->fillRect(pagePointToDevicePointMatrix.mapRect(QRectF(1400, 500, 400, 400)), Qt::red);
    }
};

void ViewNavigationTest::dimmerFadesDrawingOnly()
{
    ViewNavigationFixture fixture(createDocument(1), pdf::PageLayout::SinglePage, QSize(1000, 700));
    pdf::PDFDrawWidgetProxy* proxy = fixture.proxy();
    proxy->performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
    fixture.settle();

    ViewNavigationTestMarkup markup;
    proxy->registerDrawInterface(&markup);

    pdf::PDFDrawingDimmer dimmer(proxy, nullptr);
    QSignalSpy spy(&dimmer, &pdf::PDFDrawingDimmer::changed);
    QVERIFY(!dimmer.isEnabled());
    QVERIFY(dimmer.getDrawPriority() < 0);
    QVERIFY(dimmer.getDrawPriority() > -100);      // over the overlay of another revision
    QVERIFY(dimmer.getDrawPriority() < markup.getDrawPriority());

    QWidget* drawWidget = fixture.widget.getDrawWidget()->getWidget();
    auto render = [&]()
    {
        QImage image(drawWidget->size(), QImage::Format_RGB32);
        image.fill(Qt::white);
        QPainter painter(&image);
        proxy->draw(&painter, drawWidget->rect());
        painter.end();
        return image;
    };

    // Square of the drawing (black), blank paper and the markup. The page is compiled asynchronously.
    // The y axis of the page content painter goes down, the square is at 400 .. 1000 from the top.
    const QPointF inkPoint(700, 1728 - 700);
    const QPointF paperPoint(2000, 1400);
    const QPointF markupPoint(1600, 700);
    auto pixel = [&](const QImage& image, QPointF pagePoint) { return QColor(image.pixel(fixture.getDevicePoint(0, pagePoint).toPoint())); };

    QImage image;
    QTRY_VERIFY_WITH_TIMEOUT((image = render(), qGray(pixel(image, inkPoint).rgb()) < 20), 10000);
    QVERIFY(qGray(pixel(image, paperPoint).rgb()) > 240);
    QCOMPARE(pixel(image, markupPoint), QColor(Qt::red));

    // Dimmed: the ink of the drawing is gray, the paper stays, the markup keeps its color
    dimmer.setEnabled(true);
    QCOMPARE(spy.count(), 1);
    image = render();
    const int dimmedGray = qGray(pixel(image, inkPoint).rgb());
    QVERIFY2(dimmedGray > 110 && dimmedGray < 180, qPrintable(QString::number(dimmedGray)));
    QVERIFY(qGray(pixel(image, paperPoint).rgb()) > 240);
    QCOMPARE(pixel(image, markupPoint), QColor(Qt::red));

    // Stronger dimming
    dimmer.setStrength(0.8);
    QCOMPARE(spy.count(), 2);
    image = render();
    QVERIFY(qGray(pixel(image, inkPoint).rgb()) > dimmedGray + 30);
    dimmer.setStrength(0.8);
    QCOMPARE(spy.count(), 2);

    // The drawing never disappears completely
    dimmer.setStrength(5.0);
    QVERIFY(dimmer.getStrength() < 1.0);
    image = render();
    QVERIFY(qGray(pixel(image, inkPoint).rgb()) < 250);

    // Prints and exports are not dimmed
    QImage printImage(drawWidget->size(), QImage::Format_RGB32);
    printImage.fill(Qt::white);
    {
        QPainter painter(&printImage);
        proxy->drawPages(&painter, drawWidget->rect(), proxy->getFeatures() | pdf::PDFRenderer::DenyExtraGraphics);
    }
    QVERIFY(qGray(pixel(printImage, inkPoint).rgb()) < 20);

    dimmer.setEnabled(false);
    image = render();
    QVERIFY(qGray(pixel(image, inkPoint).rgb()) < 20);

    proxy->unregisterDrawInterface(&markup);
}

void ViewNavigationTest::actionsInEditor()
{
    const QStringList labels = { "G-001 COVER SHEET", "E-101 SITE LIGHTING PLAN", "E-102 SITE LIGHTING PLAN - NORTH", "E-501 LIGHTING DETAILS" };
    const pdf::PDFDocument document = createDocument(4, labels);
    pdf::PDFDocumentWriter writer(nullptr);
    const QString fileName = m_directory.filePath("plans.pdf");
    QVERIFY(writer.write(fileName, &document, false));

    m_window = std::make_unique<pdfviewer::PDFEditorMainWindow>();
    m_window->resize(1400, 900);
    m_window->show();
    QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));

    QAction* previousAction = m_window->findChild<QAction*>("actionPreviousView");
    QAction* nextAction = m_window->findChild<QAction*>("actionNextView");
    QAction* goToSheetAction = m_window->findChild<QAction*>("actionGoToSheet");
    QAction* dimAction = m_window->findChild<QAction*>("actionDimDrawing");
    QVERIFY(previousAction && nextAction && goToSheetAction && dimAction);
    QVERIFY(!previousAction->icon().isNull() && !nextAction->icon().isNull() && !goToSheetAction->icon().isNull() && !dimAction->icon().isNull());
    QCOMPARE(previousAction->shortcut(), QKeySequence(Qt::ALT | Qt::Key_Left));
    QCOMPARE(nextAction->shortcut(), QKeySequence(Qt::ALT | Qt::Key_Right));
    QCOMPARE(goToSheetAction->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_G));
    QVERIFY(dimAction->isCheckable());

    // Without a document there is nowhere to go
    QVERIFY(!previousAction->isEnabled());
    QVERIFY(!nextAction->isEnabled());
    QVERIFY(!goToSheetAction->isEnabled());

    // The commands are on the View tab
    pdfviewer::PDFRibbonGroup* group = m_window->getRibbon()->getPage("view")->findGroup("navigate");
    QVERIFY(group);
    int buttons = 0;
    for (pdfviewer::PDFRibbonButton* button : group->findChildren<pdfviewer::PDFRibbonButton*>())
    {
        QAction* action = button->getAction();
        buttons += (action == previousAction || action == nextAction || action == goToSheetAction) ? 1 : 0;
    }
    QCOMPARE(buttons, 3);

    pdfviewer::PDFProgramController* controller = m_window->getProgramController();
    controller->openDocument(fileName);
    QTRY_VERIFY_WITH_TIMEOUT(controller->getDocument() != nullptr, 10000);
    QTRY_VERIFY_WITH_TIMEOUT(goToSheetAction->isEnabled(), 10000);
    QVERIFY(!previousAction->isEnabled());
    QVERIFY(!nextAction->isEnabled());

    pdf::PDFWidget* widget = controller->getPdfWidget();
    pdf::PDFDrawWidgetProxy* proxy = widget->getDrawWidgetProxy();
    pdf::PDFViewHistory* history = controller->getViewHistory();
    QVERIFY(history);
    QTRY_VERIFY_WITH_TIMEOUT(proxy->getViewState().isValid(), 10000);
    QCOMPARE(proxy->getViewState().pageIndex, pdf::PDFInteger(0));

    // Go to Sheet: the sheet is typed and Enter goes to it
    handleNextModalWidget([](QWidget* modalWidget)
    {
        pdfviewer::PDFGoToSheetDialog* dialog = qobject_cast<pdfviewer::PDFGoToSheetDialog*>(modalWidget);
        QVERIFY(dialog);
        QLineEdit* edit = dialog->findChild<QLineEdit*>("sheetEdit");
        QTreeWidget* list = dialog->findChild<QTreeWidget*>("sheetList");
        QVERIFY(edit && list);
        QCOMPARE(list->topLevelItemCount(), 4);
        QCOMPARE(list->topLevelItem(1)->text(1), QString("E-101 SITE LIGHTING PLAN"));
        QTest::keyClicks(edit, "e5");
        QCOMPARE(list->topLevelItemCount(), 1);
        QTest::keyClick(edit, Qt::Key_Return);
    });
    goToSheetAction->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(proxy->getViewState().pageIndex, pdf::PDFInteger(3), 5000);

    // Previous View returns to the cover sheet, Next View to the details
    QVERIFY(previousAction->isEnabled());
    QVERIFY(!nextAction->isEnabled());
    previousAction->trigger();
    QCOMPARE(proxy->getViewState().pageIndex, pdf::PDFInteger(0));
    QVERIFY(!previousAction->isEnabled());
    QVERIFY(nextAction->isEnabled());
    nextAction->trigger();
    QCOMPARE(proxy->getViewState().pageIndex, pdf::PDFInteger(3));

    // A cancelled dialog goes nowhere
    handleNextModalWidget([](QWidget* modalWidget)
    {
        pdfviewer::PDFGoToSheetDialog* dialog = qobject_cast<pdfviewer::PDFGoToSheetDialog*>(modalWidget);
        QVERIFY(dialog);
        // The displayed sheet is selected
        QCOMPARE(dialog->getSelectedPage(), pdf::PDFInteger(3));
        dialog->reject();
    });
    goToSheetAction->trigger();
    QCOMPARE(proxy->getViewState().pageIndex, pdf::PDFInteger(3));
    QCOMPARE(history->getCount(), size_t(2));

    // Dim Drawing: remembered for the next start
    pdf::PDFDrawingDimmer* dimmer = controller->getDrawingDimmer();
    QVERIFY(dimmer);
    QVERIFY(dimAction->isEnabled());
    QVERIFY(!dimAction->isChecked());
    QVERIFY(!dimmer->isEnabled());
    dimAction->trigger();
    QVERIFY(dimmer->isEnabled());
    {
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
        QVERIFY(settings.value("View/DimDrawing").toBool());
    }

    // The document opened again starts without places to return to
    controller->closeDocument();
    QVERIFY(!previousAction->isEnabled());
    QVERIFY(!nextAction->isEnabled());
    QVERIFY(!goToSheetAction->isEnabled());
    m_window.reset();

    // A new window is dimmed as the last one was
    m_window = std::make_unique<pdfviewer::PDFEditorMainWindow>();
    QAction* newDimAction = m_window->findChild<QAction*>("actionDimDrawing");
    QVERIFY(newDimAction);
    QVERIFY(newDimAction->isChecked());
    QVERIFY(m_window->getProgramController()->getDrawingDimmer()->isEnabled());
    newDimAction->toggle();     // without a document the command is disabled
    QVERIFY(!m_window->getProgramController()->getDrawingDimmer()->isEnabled());
    m_window.reset();
}

QTEST_MAIN(ViewNavigationTest)

#include "tst_viewnavigationtest.moc"
