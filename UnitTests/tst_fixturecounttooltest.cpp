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

#include "pdfeditormainwindow.h"
#include "pdfprogramcontroller.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentwriter.h"
#include "pdfribbon.h"
#include "pdfconstants.h"
#include "fixturecount.h"

#include <QtTest>
#include <QTemporaryDir>
#include <QMessageBox>
#include <QAbstractButton>
#include <QElapsedTimer>
#include <QTimer>

#include <memory>

/// Count tool of the FixtureCount plugin in a real editor window: every click
/// counts a fixture at the point of the press, also quick clicks (which Qt
/// delivers as double clicks) and clicks, during which the hand moves the mouse
class FixtureCountToolTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();

    void clicksCountEachFixture();
    void clickWithSmallMovementCounts();
    void dragPansAndCountsNothing();
    void quickClicksCountBothFixtures();
    void doubleClickOnMarkerOpensNoWindow();
    void realDocument();

private:
    pdfviewer::PDFProgramController* controller() const { return m_window->getProgramController(); }
    pdf::PDFWidget* widget() const { return m_window->findChild<pdf::PDFWidget*>(); }
    QWidget* target() const { return widget()->getDrawWidget()->getWidget(); }
    QAction* action() const;

    QPoint device(QPointF pagePoint, pdf::PDFInteger pageIndex = 0) const;
    void send(QEvent::Type type, QPoint position, Qt::MouseButton button, Qt::MouseButtons buttons);
    void click(QPoint position);
    void doubleClick(QPoint position);

    /// Opens the document and activates the count tool
    void openDocument(const QString& fileName);

    pdfplugin::FixtureCountData data() const { return pdfplugin::FixtureCountData::scan(controller()->getDocument()); }
    void verifyMarkerAt(QPointF pagePoint) const;

    QTemporaryDir m_directory;
    QString m_fileName;
    std::unique_ptr<pdfviewer::PDFEditorMainWindow> m_window;

    /// Windows opened by the tested clicks (popups, dialogs), closed by a timer
    QStringList m_openedWindows;
    QTimer m_windowTimer;
};

void FixtureCountToolTest::initTestCase()
{
    QVERIFY(m_directory.isValid());

    // Settings of the test, with one fixture type
    QCoreApplication::setOrganizationName("PDF4QT-UnitTests");
    QCoreApplication::setApplicationName("PDF4QT Fixture Count Tool Test");
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_directory.filePath("settings"));
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, m_directory.filePath("settings"));
    {
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
        settings.clear();
        settings.beginGroup("FixtureCountPlugin");
        settings.setValue("markerSize", 12.0);
        settings.beginWriteArray("types", 1);
        settings.setArrayIndex(0);
        settings.setValue("name", "A");
        settings.setValue("description", "Pole A");
        settings.setValue("color", "#ff0000");
        settings.setValue("shape", pdfplugin::FixtureType::getShapeKey(pdfplugin::FixtureMarkerShape::Circle));
        settings.endArray();
        settings.endGroup();
    }

    // Plan with a few poles (small circles)
    const QByteArray content =
        "1 w 0 G\n"
        "95 100 10 10 re S 195 100 10 10 re S 295 100 10 10 re S 395 100 10 10 re S\n"
        "50 300 m 550 300 l S\n";

    pdf::PDFDocumentBuilder builder;
    pdf::PDFDictionaryBuilder contentDictionary;
    contentDictionary.addEntry(pdf::PDFInplaceOrMemoryString(pdf::PDF_STREAM_DICT_LENGTH), pdf::PDFObject::createInteger(content.size()));
    const pdf::PDFObjectReference contentReference = builder.addObject(pdf::PDFObject::createStream(pdf::PDFStream(std::move(contentDictionary), QByteArray(content))));
    const pdf::PDFObjectReference pageReference = builder.appendPage(QRectF(0, 0, 600, 500));
    pdf::PDFDictionaryBuilder pageUpdate;
    pageUpdate.addEntry(pdf::PDFInplaceOrMemoryString("Contents"), pdf::PDFObject::createReference(contentReference));
    builder.mergeTo(pageReference, pdf::PDFObject::createDictionary(std::move(pageUpdate)));
    pdf::PDFDocument document = builder.build();

    m_fileName = m_directory.filePath("plan.pdf");
    pdf::PDFDocumentWriter writer(nullptr);
    QVERIFY(writer.write(m_fileName, &document, false));

    // A window opened by a click (the comment window of a marker is a popup
    // run by exec) is recorded and closed, so the test never waits for it
    m_windowTimer.setInterval(20);
    connect(&m_windowTimer, &QTimer::timeout, this, [this]()
    {
        QWidget* window = QApplication::activePopupWidget();
        if (!window)
        {
            window = QApplication::activeModalWidget();
        }

        if (window)
        {
            m_openedWindows << QString::fromLatin1(window->metaObject()->className());
            if (QMessageBox* messageBox = qobject_cast<QMessageBox*>(window))
            {
                if (QAbstractButton* button = messageBox->button(QMessageBox::Discard))
                {
                    button->click();
                    return;
                }
            }
            window->close();
        }
    });
    m_windowTimer.start();
}

void FixtureCountToolTest::cleanupTestCase()
{
    m_windowTimer.stop();
    m_window.reset();
}

void FixtureCountToolTest::init()
{
    if (!m_window)
    {
        m_window = std::make_unique<pdfviewer::PDFEditorMainWindow>();
        m_window->resize(1400, 1000);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
    }

    openDocument(m_fileName);
    m_openedWindows.clear();
}

void FixtureCountToolTest::openDocument(const QString& fileName)
{
    // Each test starts with the original document, the changes of the previous
    // test are not saved (the question is answered by No by the timer)
    controller()->openDocument(fileName);
    QTRY_VERIFY_WITH_TIMEOUT(controller()->getDocument() != nullptr, 60000);
    QTRY_VERIFY_WITH_TIMEOUT(data().getMarkers().empty(), 10000);

    QVERIFY(action());
    QVERIFY(action()->isEnabled());
    if (!action()->isChecked())
    {
        action()->trigger();
    }
    QVERIFY(action()->isChecked());
    QTRY_VERIFY_WITH_TIMEOUT(!widget()->getDrawWidgetProxy()->getSnapshot().items.empty(), 10000);
}

QAction* FixtureCountToolTest::action() const
{
    // Actions of the plugins belong to the plugins, they are found by the buttons of the ribbon
    for (pdfviewer::PDFRibbonButton* button : m_window->findChildren<pdfviewer::PDFRibbonButton*>())
    {
        if (button->getAction() && button->getAction()->objectName() == QLatin1String("fixturecount_CountAction"))
        {
            return button->getAction();
        }
    }

    return nullptr;
}

QPoint FixtureCountToolTest::device(QPointF pagePoint, pdf::PDFInteger pageIndex) const
{
    const pdf::PDFWidgetSnapshot snapshot = widget()->getDrawWidgetProxy()->getSnapshot();
    const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(pageIndex);
    return item ? item->pageToDeviceMatrix.map(pagePoint).toPoint() : QPoint(-1, -1);
}

void FixtureCountToolTest::send(QEvent::Type type, QPoint position, Qt::MouseButton button, Qt::MouseButtons buttons)
{
    QMouseEvent event(type, position, target()->mapToGlobal(position), button, buttons, Qt::NoModifier);
    QCoreApplication::sendEvent(target(), &event);
}

void FixtureCountToolTest::click(QPoint position)
{
    send(QEvent::MouseMove, position, Qt::NoButton, Qt::NoButton);
    send(QEvent::MouseButtonPress, position, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, position, Qt::LeftButton, Qt::NoButton);
}

void FixtureCountToolTest::doubleClick(QPoint position)
{
    // The second click of a quick pair: Qt sends a double click instead of the press
    send(QEvent::MouseMove, position, Qt::NoButton, Qt::NoButton);
    send(QEvent::MouseButtonDblClick, position, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, position, Qt::LeftButton, Qt::NoButton);
}

void FixtureCountToolTest::verifyMarkerAt(QPointF pagePoint) const
{
    // The clicks are at whole pixels, so the tolerance is at least two pixels
    // of the view (a pixel may be larger than a point when the page is fitted
    // into a smaller screen)
    qreal tolerance = 1.5;
    const pdf::PDFWidgetSnapshot snapshot = widget()->getDrawWidgetProxy()->getSnapshot();
    if (const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(0))
    {
        const QPointF origin = item->pageToDeviceMatrix.map(QPointF(0, 0));
        const qreal pixelsPerPoint = QLineF(origin, item->pageToDeviceMatrix.map(QPointF(1, 0))).length();
        if (pixelsPerPoint > 0.0)
        {
            tolerance = qMax(tolerance, 2.0 / pixelsPerPoint);
        }
    }

    const pdfplugin::FixtureCountData countData = data();
    for (const pdfplugin::FixtureMarker& marker : countData.getMarkers())
    {
        if (QLineF(marker.getCenter(), pagePoint).length() < tolerance)
        {
            return;
        }
    }

    QString markers;
    for (const pdfplugin::FixtureMarker& marker : countData.getMarkers())
    {
        markers += QString(" (%1, %2)").arg(marker.getCenter().x()).arg(marker.getCenter().y());
    }
    QFAIL(qPrintable(QString("No marker at %1, %2 within %3, markers:%4").arg(pagePoint.x()).arg(pagePoint.y()).arg(tolerance).arg(markers)));
}

void FixtureCountToolTest::clicksCountEachFixture()
{
    const QList<QPointF> poles = { QPointF(100, 105), QPointF(200, 105), QPointF(300, 105), QPointF(400, 105) };
    for (const QPointF& pole : poles)
    {
        click(device(pole));
    }

    QCOMPARE(data().getCount("A"), 4);
    for (const QPointF& pole : poles)
    {
        verifyMarkerAt(pole);
    }
    QVERIFY2(m_openedWindows.isEmpty(), qPrintable(m_openedWindows.join(", ")));
}

void FixtureCountToolTest::clickWithSmallMovementCounts()
{
    // A hand moves the mouse a few pixels during the click: the fixture is
    // counted at the point of the press and the view does not move
    const QPoint position = device(QPointF(200, 105));
    const QPoint moved = position + QPoint(5, 3);
    send(QEvent::MouseMove, position, Qt::NoButton, Qt::NoButton);
    send(QEvent::MouseButtonPress, position, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseMove, position + QPoint(2, 1), Qt::NoButton, Qt::LeftButton);
    send(QEvent::MouseMove, moved, Qt::NoButton, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, moved, Qt::LeftButton, Qt::NoButton);

    QCOMPARE(data().getCount("A"), 1);
    QCOMPARE(device(QPointF(200, 105)), position);
    verifyMarkerAt(QPointF(200, 105));
}

void FixtureCountToolTest::dragPansAndCountsNothing()
{
    const QPoint position = device(QPointF(300, 200));
    send(QEvent::MouseMove, position, Qt::NoButton, Qt::NoButton);
    send(QEvent::MouseButtonPress, position, Qt::LeftButton, Qt::LeftButton);
    for (int i = 1; i <= 8; ++i)
    {
        send(QEvent::MouseMove, position + QPoint(5 * i, 5 * i), Qt::NoButton, Qt::LeftButton);
    }
    send(QEvent::MouseButtonRelease, position + QPoint(40, 40), Qt::LeftButton, Qt::NoButton);

    QCOMPARE(data().getCount("A"), 0);
}

void FixtureCountToolTest::quickClicksCountBothFixtures()
{
    // Two poles clicked quickly one after the other: the second click arrives
    // as a double click (in a real window only when both clicks are a few pixels
    // apart, e.g. two poles of a zoomed out sheet)
    click(device(QPointF(300, 105)));
    doubleClick(device(QPointF(400, 105)));
    QTest::qWait(100);

    QCOMPARE(data().getCount("A"), 2);
    verifyMarkerAt(QPointF(300, 105));
    verifyMarkerAt(QPointF(400, 105));
    QVERIFY2(m_openedWindows.isEmpty(), qPrintable(m_openedWindows.join(", ")));
}

void FixtureCountToolTest::doubleClickOnMarkerOpensNoWindow()
{
    // A pole clicked twice quickly is counted once, and the comment window of
    // the marker is not opened (it was a popup, which swallowed the next click,
    // also a click into the ribbon)
    click(device(QPointF(100, 105)));
    doubleClick(device(QPointF(100, 105)));
    QTest::qWait(100);

    QCOMPARE(data().getCount("A"), 1);
    QVERIFY2(m_openedWindows.isEmpty(), qPrintable(m_openedWindows.join(", ")));
    QVERIFY(!QApplication::activePopupWidget());

    // The next click counts the next fixture
    click(device(QPointF(200, 105)));
    QCOMPARE(data().getCount("A"), 2);
}

void FixtureCountToolTest::realDocument()
{
    const QString fileName = qEnvironmentVariable("PDF4QT_FIXTURE_COUNT_TOOL_TEST_FILE");
    if (fileName.isEmpty())
    {
        QSKIP("PDF4QT_FIXTURE_COUNT_TOOL_TEST_FILE is not set");
    }

    QElapsedTimer openTimer;
    openTimer.start();
    openDocument(fileName);
    qInfo().noquote() << QString("Opened in %1 ms").arg(openTimer.elapsed());

    const pdf::PDFWidgetSnapshot snapshot = widget()->getDrawWidgetProxy()->getSnapshot();
    QVERIFY(!snapshot.items.empty());
    const pdf::PDFInteger pageIndex = snapshot.items.front().pageIndex;
    const QRect area = target()->rect();

    // Clicks on a grid of the visible part of the first displayed page
    int clicks = 0;
    for (int row = 1; row <= 3; ++row)
    {
        for (int column = 1; column <= 4; ++column)
        {
            const QPoint position(area.width() * column / 5, area.height() * row / 4);
            if (widget()->getDrawWidgetProxy()->getPageUnderPoint(position, nullptr) != pageIndex)
            {
                continue;
            }

            QElapsedTimer timer;
            timer.start();
            click(position);
            ++clicks;
            qInfo().noquote() << QString("Click %1 at %2, %3: %4 ms").arg(clicks).arg(position.x()).arg(position.y()).arg(timer.elapsed());
        }
    }

    QCOMPARE(data().getCount("A"), clicks);
    QVERIFY2(m_openedWindows.isEmpty(), qPrintable(m_openedWindows.join(", ")));
}

QTEST_MAIN(FixtureCountToolTest)

#include "tst_fixturecounttooltest.moc"
