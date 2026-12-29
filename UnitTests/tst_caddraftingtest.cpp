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
#include "pdfcadinterface.h"
#include "pdfcommandline.h"
#include "pdfdraftingsettings.h"
#include "pdfmodifytool.h"
#include "pdftrimtool.h"
#include "pdfadvancedtools.h"
#include "pdfwidgetannotation.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentwriter.h"
#include "pdfannotation.h"
#include "pdfsnapper.h"
#include "pdfribbon.h"
#include "pdfconstants.h"
#include "pdfmarkuplayers.h"
#include "pdfmarkuplayerscontroller.h"
#include "pdfoptionalcontent.h"

#include <QtTest>
#include <QAbstractButton>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QSignalSpy>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>

#include <memory>

/// Drawing as in a CAD application: drafting settings (object snap, ortho, polar),
/// window and crossing selection, Move / Copy / Rotate / Mirror / Scale by a base
/// point and the command line in a real editor window
class CadDraftingTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();

    void draftingSettings();
    void draftingSettingsPersistence();
    void snapKinds();
    void perpendicularSnap();
    void modifyTransforms();
    void oldDefaultShortcutsReplaced();
    void commandNames();
    void commandLineKeys();
    void commandLineRepeatsLastCommand();
    void commandLineSwitchesOff();
    void clickDropsTypedName();
    void commandLineHidden();
    void statusBarSwitches();
    void modifyGroupOfRibbon();
    void windowAndCrossingSelection();
    void transformSelection();
    void moveByTwoPoints();
    void moveByTypedDistance();
    void moveByClickWithTypedDistance();
    void moveWithOrtho();
    void copyRepeats();
    void rotateByTypedAngle();
    void mirrorMakesCopy();
    void scaleByTypedFactor();
    void selectionAfterCommand();
    void eraseCommand();
    void markupLineTypedLength();
    void markupLineTypedAngle();
    void markupLineOrtho();
    void markupPolylinePolar();
    void markupLineClickWithTypedLength();
    void commandTypedWhileDrawing();
    void circleByCenterAndRadius();
    void trimByClicks();
    void trimExtendAndDelete();
    void trimByFence();
    void trimToChosenEdges();
    void trimKeysWithoutCommandLine();
    void trimLockedAndRefused();
    void panOnlyMovesSheet();
    void panKeyboard();
    void panStaysActive();
    void panContinuesAfterZoomBox();
    void slipOfMouseChangesNothing();
    void firstPressOnlySelects();
    void hiddenCurrentLayerIsShown();

private:
    pdfviewer::PDFProgramController* controller() const { return m_window->getProgramController(); }
    pdf::PDFWidget* widget() const { return m_window->findChild<pdf::PDFWidget*>(); }
    QWidget* page() const { return widget()->getDrawWidget()->getWidget(); }
    pdf::PDFWidgetAnnotationManager* annotationManager() const { return widget()->getDrawWidgetProxy()->getAnnotationManager(); }
    pdfviewer::PDFCommandLine* commandLine() const { return m_window->getCadInterface()->getCommandLine(); }
    pdf::PDFDraftingSettings* drafting() const { return pdf::PDFDraftingSettings::getInstance(); }
    QAction* command(const QString& name) const;
    pdf::PDFModifyTool* activeModifyTool() const;
    pdf::PDFCreateLineTypeTool* activeLineTool() const;
    QSettings settings() const;

    /// Returns the rectangles of the circle annotations of the first page
    std::vector<QRectF> circles() const;

    /// Returns the vertices of the polyline annotations of the first page
    std::vector<std::vector<QPointF>> polylines() const;

    QPoint device(QPointF pagePoint) const;
    void move(QPointF pagePoint, Qt::KeyboardModifiers modifiers = Qt::NoModifier);
    void click(QPointF pagePoint, Qt::KeyboardModifiers modifiers = Qt::NoModifier);
    void drag(QPointF from, QPointF to, Qt::KeyboardModifiers modifiers);
    void key(int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier);
    void keys(const QString& text);

    /// Opens the original document again
    void openDocument();

    /// Opens the document with the markups to be trimmed
    void openTrimDocument();
    void openFile(const QString& fileName, size_t lineCount);
    pdf::PDFTrimTool* activeTrimTool() const;

    /// Returns the lines of the line annotations of the first page
    std::vector<QLineF> lines() const;

    /// Returns the reference of the line annotation of the first page (the first one)
    pdf::PDFObjectReference lineReference() const;
    pdf::PDFObjectReference squareReference() const;

    /// Starts the command with the line annotation selected
    void startWithLine(const QString& actionName);

    /// Sends a mouse event to the page
    void mouse(QEvent::Type type, QPoint position, Qt::MouseButton button, Qt::MouseButtons buttons);

    static bool isNear(QPointF point, QPointF expected, pdf::PDFReal tolerance = 1.5);

    QTemporaryDir m_directory;
    QString m_fileName;
    QString m_trimFileName;
    QTimer m_answerTimer;
    std::unique_ptr<pdfviewer::PDFEditorMainWindow> m_window;
};

void CadDraftingTest::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("PDF4QT-UnitTests");
    QCoreApplication::setApplicationName("PDF4QT CAD Drafting Test");
    QVERIFY(m_directory.isValid());

    // Recovery copies of a stopped run of the test are not offered by the window
    QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/Recovery")).removeRecursively();

    // Questions of the window (unsaved changes of the previous test) are answered by No
    m_answerTimer.setInterval(50);
    connect(&m_answerTimer, &QTimer::timeout, this, []()
    {
        if (QMessageBox* messageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
        {
            if (QAbstractButton* button = messageBox->button(QMessageBox::Discard))
            {
                button->click();
            }
            else
            {
                messageBox->reject();
            }
        }
    });
    m_answerTimer.start();

    // Shortcuts of a user of an older version: the old single keys are stored
    {
        QSettings oldSettings = settings();
        oldSettings.clear();
        oldSettings.setValue("Actions/actionCreateCloudRectangle", "C");
        oldSettings.setValue("Actions/actionCreateEllipse", "E");
        oldSettings.setValue("Actions/actionCreatePolyline", "P");
        oldSettings.setValue("Actions/actionMeasureLastUsed", "M");
        oldSettings.setValue("Actions/actionFindNext", "F3");
        oldSettings.setValue("Actions/actionCreateStraightLine", "Ctrl+Alt+L");
        oldSettings.sync();
    }

    // Page 600 x 500 (y goes up) with a horizontal and a vertical line of the drawing
    // crossing at 300, 100; a line markup 100, 300 - 200, 300 and a rectangle 350, 300, 80 x 50
    const QByteArray content =
        "1 w 0 G\n"
        "100 100 m 500 100 l S\n"
        "300 50 m 300 250 l S\n";

    pdf::PDFDocumentBuilder builder;
    pdf::PDFDictionaryBuilder contentDictionary;
    contentDictionary.addEntry(pdf::PDFInplaceOrMemoryString(pdf::PDF_STREAM_DICT_LENGTH), pdf::PDFObject::createInteger(content.size()));
    const pdf::PDFObjectReference contentReference = builder.addObject(pdf::PDFObject::createStream(pdf::PDFStream(std::move(contentDictionary), QByteArray(content))));
    const pdf::PDFObjectReference pageReference = builder.appendPage(QRectF(0, 0, 600, 500));
    pdf::PDFDictionaryBuilder pageUpdate;
    pageUpdate.addEntry(pdf::PDFInplaceOrMemoryString("Contents"), pdf::PDFObject::createReference(contentReference));
    builder.mergeTo(pageReference, pdf::PDFObject::createDictionary(std::move(pageUpdate)));

    const pdf::PDFObjectReference line = builder.createAnnotationLine(pageReference, QRectF(95, 295, 110, 10), QPointF(100, 300), QPointF(200, 300), 2.0, Qt::red, Qt::blue,
                                                                      "Author", "Line", "Line", pdf::AnnotationLineEnding::None, pdf::AnnotationLineEnding::None);
    const pdf::PDFObjectReference square = builder.createAnnotationSquare(pageReference, QRectF(350, 300, 80, 50), 2.0, QColor(), Qt::darkGreen, "Author", "Rectangle", "Rectangle");
    builder.updateAnnotationAppearanceStreams(line);
    builder.updateAnnotationAppearanceStreams(square);
    pdf::PDFDocument document = builder.build();

    m_fileName = m_directory.filePath("plan.pdf");
    pdf::PDFDocumentWriter writer(nullptr);
    QVERIFY(writer.write(m_fileName, &document, false));

    // The same drawing with the markups to be trimmed: a horizontal line crossed by two
    // vertical ones, a line under it, which crosses nothing, a line over the vertical line
    // of the drawing, a locked line, a rectangle crossed by a line and a cloud
    pdf::PDFDocumentBuilder trimBuilder(&document);
    trimBuilder.removeAnnotation(pageReference, line);
    trimBuilder.removeAnnotation(pageReference, square);
    auto addLine = [&](QPointF from, QPointF to)
    {
        const pdf::PDFObjectReference reference = trimBuilder.createAnnotationLine(pageReference, QRectF(from, to).normalized().adjusted(-5, -5, 5, 5), from, to, 2.0, QColor(), Qt::blue,
                                                                                   "Author", "Line", "Line", pdf::AnnotationLineEnding::None, pdf::AnnotationLineEnding::None);
        trimBuilder.updateAnnotationAppearanceStreams(reference);
        return reference;
    };
    addLine(QPointF(60, 400), QPointF(260, 400));
    addLine(QPointF(120, 350), QPointF(120, 450));
    addLine(QPointF(200, 350), QPointF(200, 450));
    addLine(QPointF(60, 300), QPointF(160, 300));
    addLine(QPointF(240, 200), QPointF(380, 200));
    const pdf::PDFObjectReference lockedLine = addLine(QPointF(60, 250), QPointF(160, 250));
    pdf::PDFDictionaryBuilder lockedUpdate;
    lockedUpdate.addEntry(pdf::PDFInplaceOrMemoryString("F"), pdf::PDFObject::createInteger(pdf::PDFAnnotation::Print | pdf::PDFAnnotation::Locked));
    trimBuilder.mergeTo(lockedLine, pdf::PDFObject::createDictionary(std::move(lockedUpdate)));
    addLine(QPointF(450, 320), QPointF(450, 460));
    trimBuilder.updateAnnotationAppearanceStreams(trimBuilder.createAnnotationSquare(pageReference, QRectF(400, 350, 100, 80), 2.0, QColor(), Qt::darkGreen, "Author", "Rectangle", "Rectangle"));
    const pdf::PDFObjectReference cloud = trimBuilder.createAnnotationPolygon(pageReference, QPolygonF() << QPointF(450, 200) << QPointF(550, 200) << QPointF(550, 280) << QPointF(450, 280), 1.0, QColor(), Qt::red, "Author", "Cloud", "");
    pdf::PDFDictionaryBuilder cloudUpdate;
    cloudUpdate.addEntry(pdf::PDFInplaceOrMemoryString("IT"), pdf::PDFObject::createName("PolygonCloud"));
    trimBuilder.mergeTo(cloud, pdf::PDFObject::createDictionary(std::move(cloudUpdate)));
    trimBuilder.updateAnnotationAppearanceStreams(cloud);

    pdf::PDFDocument trimDocument = trimBuilder.build();
    m_trimFileName = m_directory.filePath("trim.pdf");
    QVERIFY(writer.write(m_trimFileName, &trimDocument, false));
}

void CadDraftingTest::cleanupTestCase()
{
    m_answerTimer.stop();
    m_window.reset();
    settings().clear();
}

void CadDraftingTest::init()
{
    if (!m_window)
    {
        m_window = std::make_unique<pdfviewer::PDFEditorMainWindow>();
        m_window->resize(1400, 1000);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));

        // Shortcuts of the window work only in the active window
        m_window->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
    }

    // A failed test does not leave the command line hidden for the next ones
    if (QAction* commandLineAction = command("actionCadCommandLine"); commandLineAction && !commandLineAction->isChecked())
    {
        commandLineAction->trigger();
    }

    drafting()->reset();
    openDocument();
}

QSettings CadDraftingTest::settings() const
{
    return QSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
}

QAction* CadDraftingTest::command(const QString& name) const
{
    for (QAction* action : m_window->getActionManager()->getActions())
    {
        if (action && action->objectName() == name)
        {
            return action;
        }
    }

    return nullptr;
}

pdf::PDFModifyTool* CadDraftingTest::activeModifyTool() const
{
    return qobject_cast<pdf::PDFModifyTool*>(controller()->getToolManager()->getActiveTool());
}

pdf::PDFTrimTool* CadDraftingTest::activeTrimTool() const
{
    return qobject_cast<pdf::PDFTrimTool*>(controller()->getToolManager()->getActiveTool());
}

void CadDraftingTest::openDocument()
{
    openFile(m_fileName, 1);
    QVERIFY(isNear(lines().front().p1(), QPointF(100, 300), 0.01));
}

void CadDraftingTest::openTrimDocument()
{
    openFile(m_trimFileName, 7);
}

void CadDraftingTest::openFile(const QString& fileName, size_t lineCount)
{
    // The tool and the typed text of the previous test are dropped
    if (pdf::PDFWidgetTool* tool = controller()->getToolManager()->getActiveTool())
    {
        tool->setActive(false);
    }
    commandLine()->setText(QString());

    // Each test starts with the original document, the changes are not saved
    controller()->openDocument(fileName);
    QTRY_VERIFY_WITH_TIMEOUT(controller()->getDocument() != nullptr, 10000);
    QTRY_VERIFY_WITH_TIMEOUT(controller()->getOriginalFileName() == fileName && lines().size() == lineCount, 10000);

    // The tools need the compiled page
    QTRY_VERIFY_WITH_TIMEOUT(!widget()->getDrawWidgetProxy()->getSnapshot().items.empty() &&
                             widget()->getDrawWidgetProxy()->getSnapshot().items.front().compiledPage != nullptr, 10000);

    page()->setFocus();
    QCoreApplication::processEvents();
}

QPoint CadDraftingTest::device(QPointF pagePoint) const
{
    const pdf::PDFWidgetSnapshot snapshot = widget()->getDrawWidgetProxy()->getSnapshot();
    const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(0);
    return item ? item->pageToDeviceMatrix.map(pagePoint).toPoint() : QPoint();
}

void CadDraftingTest::move(QPointF pagePoint, Qt::KeyboardModifiers modifiers)
{
    QWidget* target = page();
    const QPoint position = device(pagePoint);
    QMouseEvent moveEvent(QEvent::MouseMove, position, target->mapToGlobal(position), Qt::NoButton, Qt::NoButton, modifiers);
    QCoreApplication::sendEvent(target, &moveEvent);
}

void CadDraftingTest::click(QPointF pagePoint, Qt::KeyboardModifiers modifiers)
{
    QWidget* target = page();
    const QPoint position = device(pagePoint);

    move(pagePoint, modifiers);
    QMouseEvent press(QEvent::MouseButtonPress, position, target->mapToGlobal(position), Qt::LeftButton, Qt::LeftButton, modifiers);
    QCoreApplication::sendEvent(target, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, position, target->mapToGlobal(position), Qt::LeftButton, Qt::NoButton, modifiers);
    QCoreApplication::sendEvent(target, &release);
}

void CadDraftingTest::drag(QPointF from, QPointF to, Qt::KeyboardModifiers modifiers)
{
    QWidget* target = page();
    const QPoint start = device(from);
    const QPoint end = device(to);
    const QPoint middle = (start + end) / 2;

    QMouseEvent press(QEvent::MouseButtonPress, start, target->mapToGlobal(start), Qt::LeftButton, Qt::LeftButton, modifiers);
    QCoreApplication::sendEvent(target, &press);
    QMouseEvent moveMiddle(QEvent::MouseMove, middle, target->mapToGlobal(middle), Qt::NoButton, Qt::LeftButton, modifiers);
    QCoreApplication::sendEvent(target, &moveMiddle);
    QMouseEvent moveEnd(QEvent::MouseMove, end, target->mapToGlobal(end), Qt::NoButton, Qt::LeftButton, modifiers);
    QCoreApplication::sendEvent(target, &moveEnd);
    QMouseEvent release(QEvent::MouseButtonRelease, end, target->mapToGlobal(end), Qt::LeftButton, Qt::NoButton, modifiers);
    QCoreApplication::sendEvent(target, &release);
}

void CadDraftingTest::key(int key, Qt::KeyboardModifiers modifiers)
{
    // The offscreen platform activates every window, which is shown (the style window
    // of a markup tool too, although it is shown without activation), and the
    // shortcuts of the editor work only in the active window
    if (!m_window->isActiveWindow())
    {
        m_window->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
    }

    // As a real key: the shortcut override goes to the page first, then the shortcuts of the window
    QTest::keyClick(page(), Qt::Key(key), modifiers);
    QCoreApplication::processEvents();
}

void CadDraftingTest::keys(const QString& text)
{
    QTest::keyClicks(page(), text);
    QCoreApplication::processEvents();
}

std::vector<QLineF> CadDraftingTest::lines() const
{
    std::vector<QLineF> result;
    const pdf::PDFDocument* document = controller()->getDocument();
    if (!document || document->getCatalog()->getPageCount() == 0)
    {
        return result;
    }

    const pdf::PDFPage* documentPage = document->getCatalog()->getPage(0);
    for (const pdf::PDFObjectReference reference : documentPage->getAnnotations())
    {
        pdf::PDFAnnotationPtr annotation = pdf::PDFAnnotation::parse(&document->getStorage(), reference);
        if (auto line = annotation.dynamicCast<pdf::PDFLineAnnotation>())
        {
            result.push_back(line->getLine());
        }
    }

    return result;
}

pdf::PDFObjectReference CadDraftingTest::lineReference() const
{
    const pdf::PDFDocument* document = controller()->getDocument();
    for (const pdf::PDFObjectReference reference : document->getCatalog()->getPage(0)->getAnnotations())
    {
        pdf::PDFAnnotationPtr annotation = pdf::PDFAnnotation::parse(&document->getStorage(), reference);
        if (annotation && annotation->getType() == pdf::AnnotationType::Line)
        {
            return reference;
        }
    }

    return pdf::PDFObjectReference();
}

pdf::PDFObjectReference CadDraftingTest::squareReference() const
{
    const pdf::PDFDocument* document = controller()->getDocument();
    for (const pdf::PDFObjectReference reference : document->getCatalog()->getPage(0)->getAnnotations())
    {
        pdf::PDFAnnotationPtr annotation = pdf::PDFAnnotation::parse(&document->getStorage(), reference);
        if (annotation && annotation->getType() == pdf::AnnotationType::Square)
        {
            return reference;
        }
    }

    return pdf::PDFObjectReference();
}

void CadDraftingTest::startWithLine(const QString& actionName)
{
    annotationManager()->selectAnnotation(lineReference(), true);
    QVERIFY(annotationManager()->hasSelection());

    QAction* action = command(actionName);
    QVERIFY(action);
    QVERIFY(action->isEnabled());
    action->trigger();
    QVERIFY(action->isChecked());
    QVERIFY(activeModifyTool());
    QCOMPARE(activeModifyTool()->getStage(), pdf::PDFModifyTool::Stage::BasePoint);
}

bool CadDraftingTest::isNear(QPointF point, QPointF expected, pdf::PDFReal tolerance)
{
    return QLineF(point, expected).length() <= tolerance;
}

void CadDraftingTest::draftingSettings()
{
    pdf::PDFDraftingSettings* draftingSettings = drafting();
    QVERIFY(draftingSettings->isObjectSnapEnabled());
    QVERIFY(!draftingSettings->isOrthoEnabled());
    QVERIFY(!draftingSettings->isPolarEnabled());
    QCOMPARE(draftingSettings->getSnapModes(), pdf::PDFDraftingSettings::SnapModes(pdf::PDFDraftingSettings::SnapAll));
    QCOMPARE(draftingSettings->getPolarAngle(), 45.0);

    // Nothing is switched on: the point is not constrained
    QVERIFY(!draftingSettings->constrain(QPointF(10, 10), QPointF(50, 20), 5.0).isValid());

    QSignalSpy spy(draftingSettings, &pdf::PDFDraftingSettings::changed);
    draftingSettings->setOrthoEnabled(true);
    QCOMPARE(spy.count(), 1);
    draftingSettings->setOrthoEnabled(true);
    QCOMPARE(spy.count(), 1);

    // Ortho: the nearer of the horizontal and the vertical line through the last point
    pdf::PDFDraftingSettings::Constraint constraint = draftingSettings->constrain(QPointF(10, 10), QPointF(50, 20), 5.0);
    QCOMPARE(constraint.type, pdf::PDFDraftingSettings::ConstraintType::Ortho);
    QCOMPARE(constraint.point, QPointF(50, 10));
    constraint = draftingSettings->constrain(QPointF(10, 10), QPointF(5, -70), 5.0);
    QCOMPARE(constraint.point, QPointF(10, -70));

    // Polar tracking switches the ortho mode off and the other way round
    draftingSettings->setPolarEnabled(true);
    QVERIFY(!draftingSettings->isOrthoEnabled());
    QVERIFY(draftingSettings->isPolarEnabled());

    // 45 degrees: a point near the diagonal is caught, a point far from each direction is free
    constraint = draftingSettings->constrain(QPointF(0, 0), QPointF(100, 97), 5.0);
    QCOMPARE(constraint.type, pdf::PDFDraftingSettings::ConstraintType::Polar);
    QVERIFY2(qAbs(constraint.point.x() - constraint.point.y()) < 1e-9, "the point lies on the diagonal");
    QVERIFY(qAbs(constraint.angle - 45.0) < 1e-9);
    QVERIFY(!draftingSettings->constrain(QPointF(0, 0), QPointF(100, 40), 5.0).isValid());

    draftingSettings->setPolarAngle(30.0);
    constraint = draftingSettings->constrain(QPointF(0, 0), QPointF(100, 57), 5.0);
    QVERIFY(constraint.isValid());
    QVERIFY2(qAbs(constraint.angle - 30.0) < 1e-9, qPrintable(QString::number(constraint.angle)));

    draftingSettings->setOrthoEnabled(true);
    QVERIFY(!draftingSettings->isPolarEnabled());

    // Snap modes
    draftingSettings->setSnapMode(pdf::PDFDraftingSettings::SnapNearest, false);
    QVERIFY(!draftingSettings->getSnapModes().testFlag(pdf::PDFDraftingSettings::SnapNearest));
    QVERIFY(draftingSettings->getSnapModes().testFlag(pdf::PDFDraftingSettings::SnapEndpoint));
    QCOMPARE(pdf::PDFDraftingSettings::getAllSnapModes().size(), size_t(5));
    for (const pdf::PDFDraftingSettings::SnapMode mode : pdf::PDFDraftingSettings::getAllSnapModes())
    {
        QVERIFY(!pdf::PDFDraftingSettings::getSnapModeName(mode).isEmpty());
    }

    draftingSettings->reset();
    QVERIFY(!draftingSettings->isOrthoEnabled());
    QCOMPARE(draftingSettings->getPolarAngle(), 45.0);
}

void CadDraftingTest::draftingSettingsPersistence()
{
    pdf::PDFDraftingSettings* draftingSettings = drafting();
    draftingSettings->setObjectSnapEnabled(false);
    draftingSettings->setPolarAngle(15.0);
    draftingSettings->setPolarEnabled(true);
    draftingSettings->setSnapModes(pdf::PDFDraftingSettings::SnapEndpoint | pdf::PDFDraftingSettings::SnapMidpoint);

    // The window writes the settings, when they change
    {
        QSettings stored = settings();
        QVERIFY(stored.childGroups().contains("Drafting"));
    }

    const QString fileName = m_directory.filePath("drafting.ini");
    {
        QSettings file(fileName, QSettings::IniFormat);
        draftingSettings->writeSettings(file);
    }

    draftingSettings->reset();
    QVERIFY(draftingSettings->isObjectSnapEnabled());

    {
        QSettings file(fileName, QSettings::IniFormat);
        draftingSettings->readSettings(file);
    }

    QVERIFY(!draftingSettings->isObjectSnapEnabled());
    QVERIFY(draftingSettings->isPolarEnabled());
    QVERIFY(!draftingSettings->isOrthoEnabled());
    QCOMPARE(draftingSettings->getPolarAngle(), 15.0);
    QCOMPARE(draftingSettings->getSnapModes(), pdf::PDFDraftingSettings::SnapModes(pdf::PDFDraftingSettings::SnapEndpoint | pdf::PDFDraftingSettings::SnapMidpoint));
}

void CadDraftingTest::snapKinds()
{
    using Index = pdf::PDFPageGeometrySnapIndex;

    Index index;
    index.addSegment(QPointF(0, 0), QPointF(100, 0), true, true, true);
    index.addSegment(QPointF(50, -50), QPointF(50, 50), true, true, true);
    index.build();

    // All kinds: the end point wins near the end, the intersection in the middle
    QCOMPARE(index.find(QPointF(98, 1), 5.0, Index::AllKinds, nullptr).kind, Index::Kind::Endpoint);
    QCOMPARE(index.find(QPointF(51, 1), 5.0, Index::AllKinds, nullptr).kind, Index::Kind::Intersection);

    // Only the chosen kinds are searched
    Index::Result result = index.find(QPointF(98, 1), 5.0, Index::NearestFlag, nullptr);
    QCOMPARE(result.kind, Index::Kind::Nearest);
    QCOMPARE(result.point, QPointF(98, 0));

    result = index.find(QPointF(51, 1), 5.0, Index::MidpointFlag, nullptr);
    QCOMPARE(result.kind, Index::Kind::Midpoint);
    QCOMPARE(result.point, QPointF(50, 0));

    QVERIFY(!index.find(QPointF(98, 1), 5.0, Index::IntersectionFlag, nullptr).isValid());
    QVERIFY(!index.find(QPointF(98, 1), 5.0, Index::Kinds(), nullptr).isValid());

    // The search of all kinds is the search without the kinds
    QCOMPARE(index.find(QPointF(20, 2), 5.0).kind, index.find(QPointF(20, 2), 5.0, Index::AllKinds, nullptr).kind);
}

void CadDraftingTest::perpendicularSnap()
{
    using Index = pdf::PDFPageGeometrySnapIndex;

    Index index;
    index.addSegment(QPointF(0, 0), QPointF(200, 0), true, true, true);
    index.build();

    // The line from 70, 80 meets the segment at the right angle at 70, 0
    const QPointF referencePoint(70, 80);
    Index::Result result = index.find(QPointF(73, 2), 6.0, Index::PerpendicularFlag | Index::NearestFlag, &referencePoint);
    QCOMPARE(result.kind, Index::Kind::Perpendicular);
    QVERIFY2(isNear(result.point, QPointF(70, 0), 1e-6), qPrintable(QString("%1, %2").arg(result.point.x()).arg(result.point.y())));

    // The cursor is far from the foot of the perpendicular: only the nearest point
    result = index.find(QPointF(120, 2), 6.0, Index::PerpendicularFlag | Index::NearestFlag, &referencePoint);
    QCOMPARE(result.kind, Index::Kind::Nearest);

    // Without the last point there is no perpendicular
    result = index.find(QPointF(73, 2), 6.0, Index::PerpendicularFlag, nullptr);
    QVERIFY(!result.isValid());
}

void CadDraftingTest::modifyTransforms()
{
    using Tool = pdf::PDFModifyTool;

    QCOMPARE(Tool::createTranslation(QPointF(10, 20), QPointF(40, 60)).map(QPointF(1, 1)), QPointF(31, 41));

    // A positive angle turns counterclockwise in the coordinates of the page
    QVERIFY(isNear(Tool::createRotation(QPointF(100, 100), 90.0).map(QPointF(200, 100)), QPointF(100, 200), 1e-9));
    QVERIFY(isNear(Tool::createRotation(QPointF(100, 100), -90.0).map(QPointF(200, 100)), QPointF(100, 0), 1e-9));

    // Mirror by a vertical and by a diagonal line
    QVERIFY(isNear(Tool::createMirror(QPointF(50, 0), QPointF(50, 10)).map(QPointF(20, 7)), QPointF(80, 7), 1e-9));
    QVERIFY(isNear(Tool::createMirror(QPointF(0, 0), QPointF(10, 10)).map(QPointF(30, 0)), QPointF(0, 30), 1e-9));

    QVERIFY(isNear(Tool::createScaling(QPointF(10, 10), 3.0).map(QPointF(20, 30)), QPointF(40, 70), 1e-9));

    // Angle as the user sees it on the screen
    QVERIFY(qAbs(Tool::getScreenAngle(QPointF(0, 0), QPointF(10, 10), pdf::PageRotation::None) - 45.0) < 1e-9);
}

void CadDraftingTest::oldDefaultShortcutsReplaced()
{
    // The stored old single keys (see initTestCase) are replaced by the new defaults once,
    // a shortcut chosen by the user is kept
    QVERIFY(command("actionCreateCloudRectangle")->shortcut().isEmpty());
    QVERIFY(command("actionCreateEllipse")->shortcut().isEmpty());
    QCOMPARE(command("actionCreateCircle")->shortcut(), QKeySequence(Qt::Key_C));
    QVERIFY(command("actionCreatePolyline")->shortcut().isEmpty());
    QCOMPARE(command("actionMeasureLastUsed")->shortcut(), QKeySequence(Qt::Key_D));
    QCOMPARE(command("actionFindNext")->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_F3));
    QCOMPARE(command("actionCreateStraightLine")->shortcut(), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_L));

    QCOMPARE(command("actionCadMove")->shortcut(), QKeySequence(Qt::Key_M));
    QCOMPARE(command("actionCadObjectSnap")->shortcut(), QKeySequence(Qt::Key_F3));
    QCOMPARE(command("actionCadOrtho")->shortcut(), QKeySequence(Qt::Key_F8));
    QCOMPARE(command("actionCadPolar")->shortcut(), QKeySequence(Qt::Key_F10));

    QCOMPARE(settings().value("Drafting/shortcutScheme").toInt(), 1);
    QVERIFY(settings().value("Actions/actionCreateEllipse").toString().isEmpty());
    QVERIFY(!pdfviewer::PDFCadInterface::getChangedShortcuts().empty());

    // No single key is used by two commands
    QHash<QString, QString> usedShortcuts;
    for (QAction* action : m_window->findChildren<QAction*>())
    {
        if (!action || action->shortcutContext() != Qt::WindowShortcut)
        {
            continue;
        }

        for (const QKeySequence& shortcut : action->shortcuts())
        {
            const QString text = shortcut.toString();
            if (text.size() != 1 && !text.startsWith(QLatin1Char('F')))
            {
                continue;
            }

            QVERIFY2(!usedShortcuts.contains(text), qPrintable(QString("Shortcut %1 is used by '%2' and '%3'").arg(text, usedShortcuts.value(text), action->objectName())));
            usedShortcuts.insert(text, action->objectName());
        }
    }
}

void CadDraftingTest::commandNames()
{
    using CommandLine = pdfviewer::PDFCommandLine;

    QCOMPARE(CommandLine::getAlias("actionCadMove"), QString("M"));
    QCOMPARE(CommandLine::getAlias("actionCadCopy"), QString("CO"));
    QCOMPARE(CommandLine::getAlias("actionCreateStraightLine"), QString("L"));
    QCOMPARE(CommandLine::getAlias("actionCreatePolyline"), QString("PL"));
    QVERIFY(CommandLine::getAlias("actionNoSuchCommand").isEmpty());

    // Every name of the table runs a command of the editor (plugins included)
    for (const CommandLine::Alias& alias : CommandLine::getAliases())
    {
        QVERIFY2(command(QString::fromLatin1(alias.actionName)), alias.actionName);
    }

    QCOMPARE(commandLine()->findCommand("L"), command("actionCreateStraightLine"));
    QCOMPARE(commandLine()->findCommand("l"), command("actionCreateStraightLine"));
    QCOMPARE(commandLine()->findCommand("PL"), command("actionCreatePolyline"));
    QCOMPARE(commandLine()->findCommand("C"), command("actionCreateCircle"));
    QCOMPARE(commandLine()->findCommand("EL"), command("actionCreateEllipse"));
    QCOMPARE(commandLine()->findCommand("REC"), command("actionCreateRectangle"));
    QCOMPARE(commandLine()->findCommand("M"), command("actionCadMove"));
    QCOMPARE(commandLine()->findCommand("CO"), command("actionCadCopy"));
    QCOMPARE(commandLine()->findCommand("RO"), command("actionCadRotate"));
    QCOMPARE(commandLine()->findCommand("MI"), command("actionCadMirror"));
    QCOMPARE(commandLine()->findCommand("SC"), command("actionCadScale"));
    QCOMPARE(commandLine()->findCommand("TR"), command("actionCadTrim"));
    QCOMPARE(commandLine()->findCommand("E"), command("actionCadErase"));
    QCOMPARE(commandLine()->findCommand("Z"), command("actionZoomBox"));

    // A command, which can't be used now, is not run: Offset needs a selected markup
    QVERIFY(!commandLine()->findCommand("O"));
    annotationManager()->selectAnnotation(lineReference(), true);
    QTRY_VERIFY(command("dimensiontool_OffsetAction")->isEnabled());
    QCOMPARE(commandLine()->findCommand("O"), command("dimensiontool_OffsetAction"));
    QCOMPARE(CommandLine::getAlias("dimensiontool_RoundCornersAction"), QString("F"));
    annotationManager()->clearSelection();

    // A key of a command without a name in the table: its single key shortcut
    QCOMPARE(commandLine()->findCommand("H"), command("actionHandTool"));
    QCOMPARE(commandLine()->findCommand("V"), command("actionSelectText"));

    // A part of a name runs nothing, but the commands are offered
    QVERIFY(!commandLine()->findCommand("RECT"));
    QVERIFY(!commandLine()->findCommand("QQ"));
    const std::vector<CommandLine::Suggestion> suggestions = commandLine()->getSuggestions("R");
    QVERIFY(suggestions.size() >= 3);
    bool hasRotate = false;
    bool hasRectangle = false;
    for (const CommandLine::Suggestion& suggestion : suggestions)
    {
        QVERIFY(suggestion.action);
        QVERIFY(suggestion.alias.startsWith(QLatin1Char('R')));
        hasRotate = hasRotate || suggestion.action == command("actionCadRotate");
        hasRectangle = hasRectangle || suggestion.action == command("actionCreateRectangle");
    }
    QVERIFY(hasRotate);
    QVERIFY(hasRectangle);

    // The name is in the tooltip of the command
    QVERIFY2(command("actionCadMove")->toolTip().contains("Command line: M"), qPrintable(command("actionCadMove")->toolTip()));
    QVERIFY(command("actionCreatePolyline")->toolTip().contains("Command line: PL"));
}

void CadDraftingTest::commandLineKeys()
{
    QVERIFY(commandLine()->isVisible());
    QVERIFY(commandLine()->isCaptureEnabled());
    QAction* lineAction = command("actionCreatePolyline");

    // Keys typed in the page are collected, nothing starts before Enter
    keys("pl");
    QCOMPARE(commandLine()->getText(), QString("PL"));
    QVERIFY(!lineAction->isChecked());
    QVERIFY(!controller()->getToolManager()->getActiveTool());
    QVERIFY2(commandLine()->getHintText().contains("Polyline", Qt::CaseInsensitive), qPrintable(commandLine()->getHintText()));

    key(Qt::Key_Backspace);
    QCOMPARE(commandLine()->getText(), QString("P"));
    keys("l");

    key(Qt::Key_Return);
    QVERIFY(commandLine()->getText().isEmpty());
    QVERIFY(lineAction->isChecked());
    QCOMPARE(commandLine()->getLastCommand(), lineAction);

    // Esc of the page stops the tool
    key(Qt::Key_Escape);
    QTRY_VERIFY(!lineAction->isChecked());

    // Space runs the command as Enter, Esc drops the typed text
    keys("rec");
    key(Qt::Key_Escape);
    QVERIFY(commandLine()->getText().isEmpty());
    QVERIFY(!command("actionCreateRectangle")->isChecked());

    keys("rec");
    key(Qt::Key_Space);
    QVERIFY(command("actionCreateRectangle")->isChecked());
    key(Qt::Key_Escape);
    QTRY_VERIFY(!command("actionCreateRectangle")->isChecked());

    // An unknown name runs nothing and stays to be corrected
    keys("qq");
    key(Qt::Key_Return);
    QCOMPARE(commandLine()->getText(), QString("QQ"));
    QVERIFY(!controller()->getToolManager()->getActiveTool());
    key(Qt::Key_Escape);

    // A name typed into the box itself
    QLineEdit* edit = commandLine()->findChild<QLineEdit*>("cadCommandLineEdit");
    QVERIFY(edit);
    edit->setFocus();
    QTest::keyClicks(edit, "l");
    QTest::keyClick(edit, Qt::Key_Return);
    QVERIFY(command("actionCreateStraightLine")->isChecked());
    QTRY_VERIFY(page()->hasFocus());
    key(Qt::Key_Escape);
    QTRY_VERIFY(!command("actionCreateStraightLine")->isChecked());
}

void CadDraftingTest::commandLineRepeatsLastCommand()
{
    QAction* rectangleAction = command("actionCreateRectangle");

    // A tool started from the ribbon is the last command
    rectangleAction->trigger();
    QVERIFY(rectangleAction->isChecked());
    QCOMPARE(commandLine()->getLastCommand(), rectangleAction);

    key(Qt::Key_Escape);
    QTRY_VERIFY(!rectangleAction->isChecked());

    key(Qt::Key_Return);
    QVERIFY(rectangleAction->isChecked());
    key(Qt::Key_Escape);
    QTRY_VERIFY(!rectangleAction->isChecked());

    key(Qt::Key_Space);
    QVERIFY(rectangleAction->isChecked());
    key(Qt::Key_Escape);
    QTRY_VERIFY(!rectangleAction->isChecked());

    // The switches of the status bar are not repeated
    command("actionCadOrtho")->trigger();
    QVERIFY(drafting()->isOrthoEnabled());
    QCOMPARE(commandLine()->getLastCommand(), rectangleAction);
}

void CadDraftingTest::commandLineSwitchesOff()
{
    // A switch, which is not a tool, is switched off by the command line too
    QAction* dimDrawing = command("actionDimDrawing");
    QVERIFY(dimDrawing);
    const bool wasChecked = dimDrawing->isChecked();
    dimDrawing->setChecked(false);

    commandLine()->setLastCommand(dimDrawing);
    QVERIFY(commandLine()->repeatLastCommand());
    QVERIFY(dimDrawing->isChecked());
    QVERIFY(commandLine()->repeatLastCommand());
    QVERIFY(!dimDrawing->isChecked());

    // It does so while a tool is running, the tool is not stopped
    QAction* rectangleAction = command("actionCreateRectangle");
    QVERIFY(commandLine()->executeText("REC"));
    QVERIFY(rectangleAction->isChecked());
    commandLine()->setLastCommand(dimDrawing);
    QVERIFY(commandLine()->repeatLastCommand());
    QVERIFY(dimDrawing->isChecked());
    QVERIFY(commandLine()->repeatLastCommand());
    QVERIFY(!dimDrawing->isChecked());
    QVERIFY(rectangleAction->isChecked());

    // A running tool is started again, not stopped
    QVERIFY(commandLine()->executeText("REC"));
    QVERIFY(rectangleAction->isChecked());
    QVERIFY(controller()->getToolManager()->getActiveTool());

    key(Qt::Key_Escape);
    QTRY_VERIFY(!rectangleAction->isChecked());
    dimDrawing->setChecked(wasChecked);
}

void CadDraftingTest::clickDropsTypedName()
{
    // A forgotten letter must not take the keys typed after a click
    keys("p");
    QCOMPARE(commandLine()->getText(), QString("P"));
    click(QPointF(550, 450));
    QVERIFY(commandLine()->getText().isEmpty());

    // Other buttons of the mouse move the view, the name stays
    keys("p");
    QTest::mouseClick(page(), Qt::MiddleButton);
    QCOMPARE(commandLine()->getText(), QString("P"));
    key(Qt::Key_Escape);
    QVERIFY(commandLine()->getText().isEmpty());
}

void CadDraftingTest::commandLineHidden()
{
    QAction* commandLineAction = command("actionCadCommandLine");
    QVERIFY(commandLineAction);
    QVERIFY(commandLineAction->isChecked());
    QToolBar* bar = m_window->getCadInterface()->getCommandLineBar();
    QVERIFY(bar->isVisible());

    commandLineAction->trigger();
    QVERIFY(!bar->isVisible());
    QVERIFY(!commandLine()->isCaptureEnabled());
    QCOMPARE(settings().value("Drafting/commandLine").toBool(), false);

    // Without the command line a single key starts its command at once
    key(Qt::Key_R);
    QVERIFY(command("actionCreateRectangle")->isChecked());
    key(Qt::Key_Escape);
    QTRY_VERIFY(!command("actionCreateRectangle")->isChecked());

    commandLineAction->trigger();
    QVERIFY(bar->isVisible());
    QVERIFY(commandLine()->isCaptureEnabled());
    QCOMPARE(settings().value("Drafting/commandLine").toBool(), true);
}

void CadDraftingTest::statusBarSwitches()
{
    QToolButton* snapButton = m_window->statusBar()->findChild<QToolButton*>("cadObjectSnapButton");
    QToolButton* orthoButton = m_window->statusBar()->findChild<QToolButton*>("cadOrthoButton");
    QToolButton* polarButton = m_window->statusBar()->findChild<QToolButton*>("cadPolarButton");
    QVERIFY(snapButton && orthoButton && polarButton);
    QVERIFY(snapButton->isVisible());
    QCOMPARE(snapButton->text(), QString("OSNAP"));
    QCOMPARE(orthoButton->text(), QString("ORTHO"));
    QCOMPARE(polarButton->text(), QString("POLAR"));
    QVERIFY(snapButton->isChecked());
    QVERIFY(!orthoButton->isChecked());

    // The keys of AutoCAD
    key(Qt::Key_F8);
    QVERIFY(drafting()->isOrthoEnabled());
    QVERIFY(orthoButton->isChecked());
    QCOMPARE(orthoButton->text(), QString("ORTHO"));

    key(Qt::Key_F10);
    QVERIFY(drafting()->isPolarEnabled());
    QVERIFY(!drafting()->isOrthoEnabled());
    QVERIFY(polarButton->isChecked());
    QVERIFY(!orthoButton->isChecked());

    key(Qt::Key_F3);
    QVERIFY(!drafting()->isObjectSnapEnabled());
    QVERIFY(!snapButton->isChecked());
    key(Qt::Key_F3);
    QVERIFY(drafting()->isObjectSnapEnabled());

    orthoButton->click();
    QVERIFY(drafting()->isOrthoEnabled());
    QVERIFY(!polarButton->isChecked());

    // Snap modes and polar angles of the menus
    QVERIFY(snapButton->menu());
    QCOMPARE(snapButton->menu()->actions().size(), 5);
    QAction* nearestAction = snapButton->menu()->actions().last();
    QVERIFY(nearestAction->isChecked());
    nearestAction->trigger();
    QVERIFY(!drafting()->getSnapModes().testFlag(pdf::PDFDraftingSettings::SnapNearest));
    QVERIFY(!nearestAction->isChecked());

    QVERIFY(polarButton->menu());
    QAction* angleAction = nullptr;
    for (QAction* action : polarButton->menu()->actions())
    {
        if (qFuzzyCompare(action->data().toDouble(), 30.0))
        {
            angleAction = action;
        }
    }
    QVERIFY(angleAction);
    angleAction->trigger();
    QCOMPARE(drafting()->getPolarAngle(), 30.0);
    QVERIFY(drafting()->isPolarEnabled());
    QVERIFY(angleAction->isChecked());

    // Typed names of the switches
    drafting()->reset();
    keys("ortho");
    key(Qt::Key_Return);
    QVERIFY(drafting()->isOrthoEnabled());
}

void CadDraftingTest::modifyGroupOfRibbon()
{
    pdfviewer::PDFRibbonPage* homePage = m_window->getRibbon()->getPage("home");
    QVERIFY(homePage);
    pdfviewer::PDFRibbonGroup* group = homePage->findGroup("modify");
    QVERIFY(group);

    QStringList names;
    for (pdfviewer::PDFRibbonButton* button : group->findChildren<pdfviewer::PDFRibbonButton*>())
    {
        // Rotate, Mirror and Scale share a button, the other two are in its list
        QList<QAction*> actions;
        if (button->getAction())
        {
            actions << button->getAction();
        }
        if (button->menu())
        {
            actions << button->menu()->actions();
        }

        for (QAction* action : actions)
        {
            if (action->isSeparator() || action->objectName().isEmpty())
            {
                continue;
            }

            names << action->objectName();
            QVERIFY2(!action->icon().isNull(), qPrintable(action->objectName()));
            QVERIFY2(action->toolTip().size() > 30, qPrintable(action->objectName()));
        }
    }

    for (const char* name : { "actionCadMove", "actionCadCopy", "actionCadRotate", "actionCadMirror", "actionCadScale", "actionCadErase", "actionCadTrim", "actionCadTrimEdges" })
    {
        QVERIFY2(names.contains(QString::fromLatin1(name)), name);
    }

    // The group has one Erase and the commands of the plugin, when it is loaded
    QCOMPARE(names.count(QString("actionCadErase")), 1);
    QVERIFY(!names.contains(QString("actionDeleteAnnotation")));
}

void CadDraftingTest::windowAndCrossingSelection()
{
    using Manager = pdf::PDFWidgetAnnotationManager;
    QVERIFY(!Manager::isCrossingRubberBand(QPoint(10, 10), QPoint(50, 30)));
    QVERIFY(Manager::isCrossingRubberBand(QPoint(50, 10), QPoint(10, 30)));

    Manager* manager = annotationManager();
    manager->clearSelection();

    // Window (dragged to the right): only the markups, which are whole inside. The band
    // covers a half of the line and of the rectangle.
    drag(QPointF(150, 420), QPointF(390, 250), Qt::ControlModifier);
    QVERIFY(manager->getSelectedAnnotations().empty());

    // The whole line is inside
    drag(QPointF(80, 420), QPointF(220, 250), Qt::ControlModifier);
    QCOMPARE(manager->getSelectedAnnotations(), std::vector<pdf::PDFObjectReference>({ lineReference() }));
    manager->clearSelection();

    // Crossing (dragged to the left): everything the band touches
    drag(QPointF(390, 250), QPointF(150, 420), Qt::ControlModifier);
    std::vector<pdf::PDFObjectReference> selection = manager->getSelectedAnnotations();
    QCOMPARE(selection.size(), size_t(2));
    QVERIFY(std::find(selection.cbegin(), selection.cend(), lineReference()) != selection.cend());
    QVERIFY(std::find(selection.cbegin(), selection.cend(), squareReference()) != selection.cend());
    manager->clearSelection();

    // A crossing band in the empty middle of the rectangle touches no side of it,
    // but the band lies in the shape
    drag(QPointF(400, 335), QPointF(380, 315), Qt::ControlModifier);
    QCOMPARE(manager->getSelectedAnnotations(), std::vector<pdf::PDFObjectReference>({ squareReference() }));
    manager->clearSelection();

    // A crossing band next to the line, which does not touch it
    drag(QPointF(260, 330), QPointF(220, 280), Qt::ControlModifier);
    QVERIFY(manager->getSelectedAnnotations().empty());
}

void CadDraftingTest::transformSelection()
{
    pdf::PDFWidgetAnnotationManager* manager = annotationManager();
    manager->selectAnnotation(lineReference(), true);

    QCOMPARE(manager->getTransformableSelectionPages(), std::vector<pdf::PDFInteger>({ 0 }));
    const QRectF rectangle = manager->getTransformableSelectionRectangle(0);
    QVERIFY(rectangle.contains(QPointF(150, 300)));

    QVERIFY(manager->transformSelection(0, QTransform::fromTranslate(30, -40), false));
    QTRY_COMPARE(lines().size(), size_t(1));
    QVERIFY(isNear(lines().front().p1(), QPointF(130, 260), 0.01));
    QVERIFY(isNear(lines().front().p2(), QPointF(230, 260), 0.01));

    // The moved markup stays selected, a copy is a new markup
    QVERIFY(manager->hasSelection());
    QVERIFY(manager->transformSelection(0, QTransform::fromTranslate(0, 100), true));
    QTRY_COMPARE(lines().size(), size_t(2));
    QVERIFY(isNear(lines().at(0).p1(), QPointF(130, 260), 0.01));
    QVERIFY(isNear(lines().at(1).p1(), QPointF(130, 360), 0.01));

    // One step of the undo for each change
    QAction* undoAction = command("actionUndo");
    QVERIFY(undoAction->isEnabled());
    undoAction->trigger();
    QTRY_COMPARE(lines().size(), size_t(1));
    undoAction->trigger();
    QTRY_VERIFY(isNear(lines().front().p1(), QPointF(100, 300), 0.01));

    // Nothing is selected: nothing to transform
    manager->clearSelection();
    QVERIFY(manager->getTransformableSelectionPages().empty());
    QVERIFY(!manager->transformSelection(0, QTransform::fromTranslate(10, 10), false));
}

void CadDraftingTest::moveByTwoPoints()
{
    startWithLine("actionCadMove");
    QVERIFY2(m_window->statusBar()->currentMessage().contains("base point", Qt::CaseInsensitive), qPrintable(m_window->statusBar()->currentMessage()));

    // The base point snaps to the end of the line, the second point is free
    click(QPointF(101, 301));
    QCOMPARE(activeModifyTool()->getStage(), pdf::PDFModifyTool::Stage::TargetPoint);
    click(QPointF(160, 400));

    QTRY_VERIFY(isNear(lines().front().p1(), QPointF(160, 400)));
    QVERIFY(isNear(lines().front().p2(), QPointF(260, 400)));
    QCOMPARE(lines().size(), size_t(1));

    // The command ends, Enter repeats it with the markup still selected
    QTRY_VERIFY(!command("actionCadMove")->isChecked());
    QVERIFY(annotationManager()->hasSelection());
    key(Qt::Key_Return);
    QVERIFY(command("actionCadMove")->isChecked());
    QCOMPARE(activeModifyTool()->getStage(), pdf::PDFModifyTool::Stage::BasePoint);

    // Esc stops it
    key(Qt::Key_Escape);
    QTRY_VERIFY(!command("actionCadMove")->isChecked());
}

void CadDraftingTest::moveByTypedDistance()
{
    startWithLine("actionCadMove");
    click(QPointF(100, 300));

    // The direction is shown by the mouse, the distance is typed. The sheet has
    // no scale, so 1.5 is 1.5 inches of the paper = 108 points.
    move(QPointF(100, 380));
    keys("1.5");
    QVERIFY2(activeModifyTool()->getTypedText().contains("1.5"), qPrintable(activeModifyTool()->getTypedText()));
    QVERIFY(commandLine()->getText().isEmpty());
    key(Qt::Key_Return);

    QTRY_VERIFY2(isNear(lines().front().p1(), QPointF(100, 408), 1.0), qPrintable(QString("%1, %2").arg(lines().front().p1().x()).arg(lines().front().p1().y())));
    QVERIFY(isNear(lines().front().p2(), QPointF(200, 408), 1.0));
    QVERIFY(qAbs(QLineF(lines().front().p1(), QPointF(100, 300)).length() - 108.0) < 0.01);
    QTRY_VERIFY(!command("actionCadMove")->isChecked());
}

void CadDraftingTest::moveByClickWithTypedDistance()
{
    startWithLine("actionCadMove");
    click(QPointF(100, 300));

    // A click with a typed distance places the markup at the distance in the direction
    // of the click, as the preview shows it - not at the clicked point
    keys("1");
    click(QPointF(100, 420));
    QTRY_VERIFY2(isNear(lines().front().p1(), QPointF(100, 372), 1.0), qPrintable(QString("%1, %2").arg(lines().front().p1().x()).arg(lines().front().p1().y())));
    QCOMPARE(lines().size(), size_t(1));
    QTRY_VERIFY(!command("actionCadMove")->isChecked());
}

void CadDraftingTest::moveWithOrtho()
{
    drafting()->setOrthoEnabled(true);

    startWithLine("actionCadMove");
    click(QPointF(100, 300));

    // The second point is nearer to the vertical line going through the base point
    click(QPointF(140, 410));
    QTRY_VERIFY2(isNear(lines().front().p1(), QPointF(100, 410)), qPrintable(QString("%1, %2").arg(lines().front().p1().x()).arg(lines().front().p1().y())));
    QVERIFY(isNear(lines().front().p2(), QPointF(200, 410)));
}

void CadDraftingTest::copyRepeats()
{
    startWithLine("actionCadCopy");
    click(QPointF(100, 300));

    click(QPointF(100, 360));
    QTRY_COMPARE(lines().size(), size_t(2));
    QVERIFY(command("actionCadCopy")->isChecked());

    // Each next click makes a copy from the same base point
    click(QPointF(100, 420));
    QTRY_COMPARE(lines().size(), size_t(3));
    QVERIFY(command("actionCadCopy")->isChecked());
    QVERIFY2(m_window->statusBar()->currentMessage().contains("2 copy(ies)"), qPrintable(m_window->statusBar()->currentMessage()));

    key(Qt::Key_Return);
    QTRY_VERIFY(!command("actionCadCopy")->isChecked());

    const std::vector<QLineF> copies = lines();
    QVERIFY(isNear(copies.at(0).p1(), QPointF(100, 300), 0.01));
    QVERIFY(isNear(copies.at(1).p1(), QPointF(100, 360)));
    QVERIFY(isNear(copies.at(2).p1(), QPointF(100, 420)));
    QVERIFY(isNear(copies.at(2).p2(), QPointF(200, 420)));
}

void CadDraftingTest::rotateByTypedAngle()
{
    startWithLine("actionCadRotate");
    click(QPointF(100, 300));

    keys("90");
    key(Qt::Key_Return);

    // Counterclockwise as the user sees it
    QTRY_VERIFY2(isNear(lines().front().p2(), QPointF(100, 400), 0.5), qPrintable(QString("%1, %2").arg(lines().front().p2().x()).arg(lines().front().p2().y())));
    QVERIFY(isNear(lines().front().p1(), QPointF(100, 300), 0.5));
    QTRY_VERIFY(!command("actionCadRotate")->isChecked());
}

void CadDraftingTest::mirrorMakesCopy()
{
    startWithLine("actionCadMirror");

    // Mirror line x = 250
    click(QPointF(250, 380));
    click(QPointF(250, 440));

    QTRY_COMPARE(lines().size(), size_t(2));
    const std::vector<QLineF> mirrored = lines();
    QVERIFY(isNear(mirrored.at(0).p1(), QPointF(100, 300), 0.01));

    // The mirrored copy lies between 300 and 400 (its ends can be written in either order)
    const QLineF copy = mirrored.at(1);
    const bool isMirrored = (isNear(copy.p1(), QPointF(400, 300), 2.5) && isNear(copy.p2(), QPointF(300, 300), 2.5)) ||
                            (isNear(copy.p1(), QPointF(300, 300), 2.5) && isNear(copy.p2(), QPointF(400, 300), 2.5));
    QVERIFY2(isMirrored, qPrintable(QString("%1, %2 - %3, %4").arg(copy.p1().x()).arg(copy.p1().y()).arg(copy.p2().x()).arg(copy.p2().y())));
}

void CadDraftingTest::scaleByTypedFactor()
{
    startWithLine("actionCadScale");
    click(QPointF(100, 300));

    keys("1/2");
    key(Qt::Key_Return);

    QTRY_VERIFY2(isNear(lines().front().p2(), QPointF(150, 300), 0.5), qPrintable(QString("%1, %2").arg(lines().front().p2().x()).arg(lines().front().p2().y())));
    QVERIFY(isNear(lines().front().p1(), QPointF(100, 300), 0.5));
}

void CadDraftingTest::selectionAfterCommand()
{
    // Nothing is selected: the command asks for the markups first
    annotationManager()->clearSelection();
    keys("m");
    key(Qt::Key_Return);
    QVERIFY(command("actionCadMove")->isChecked());
    QVERIFY(activeModifyTool());
    QCOMPARE(activeModifyTool()->getStage(), pdf::PDFModifyTool::Stage::SelectMarkups);
    QVERIFY2(m_window->statusBar()->currentMessage().contains("Select", Qt::CaseInsensitive), qPrintable(m_window->statusBar()->currentMessage()));

    // A crossing band dragged without a modifier key, then Enter
    drag(QPointF(390, 250), QPointF(150, 420), Qt::NoModifier);
    QCOMPARE(annotationManager()->getSelectedAnnotations().size(), size_t(2));
    key(Qt::Key_Return);
    QCOMPARE(activeModifyTool()->getStage(), pdf::PDFModifyTool::Stage::BasePoint);

    click(QPointF(100, 300));
    click(QPointF(100, 240));
    QTRY_VERIFY(isNear(lines().front().p1(), QPointF(100, 240)));

    // The rectangle was moved with the line
    const pdf::PDFDocument* document = controller()->getDocument();
    pdf::PDFAnnotationPtr square = pdf::PDFAnnotation::parse(&document->getStorage(), squareReference());
    QVERIFY(square);
    QVERIFY2(qAbs(square->getRectangle().center().y() - 265.0) < 2.5, qPrintable(QString::number(square->getRectangle().center().y())));

    // Enter with an empty selection leaves the command
    QTRY_VERIFY(!command("actionCadMove")->isChecked());
    annotationManager()->clearSelection();
    command("actionCadMove")->trigger();
    QCOMPARE(activeModifyTool()->getStage(), pdf::PDFModifyTool::Stage::SelectMarkups);
    key(Qt::Key_Escape);
    QTRY_VERIFY(!command("actionCadMove")->isChecked());
    QVERIFY(!annotationManager()->isSelectionModeEnabled());
}

void CadDraftingTest::eraseCommand()
{
    annotationManager()->selectAnnotation(lineReference(), true);
    keys("e");
    key(Qt::Key_Return);
    QTRY_VERIFY(lines().empty());
    QVERIFY(squareReference().isValid());

    // One step of the undo
    command("actionUndo")->trigger();
    QTRY_COMPARE(lines().size(), size_t(1));
}

pdf::PDFCreateLineTypeTool* CadDraftingTest::activeLineTool() const
{
    return qobject_cast<pdf::PDFCreateLineTypeTool*>(controller()->getToolManager()->getActiveTool());
}

std::vector<std::vector<QPointF>> CadDraftingTest::polylines() const
{
    std::vector<std::vector<QPointF>> result;
    const pdf::PDFDocument* document = controller()->getDocument();
    if (!document || document->getCatalog()->getPageCount() == 0)
    {
        return result;
    }

    for (const pdf::PDFObjectReference reference : document->getCatalog()->getPage(0)->getAnnotations())
    {
        pdf::PDFAnnotationPtr annotation = pdf::PDFAnnotation::parse(&document->getStorage(), reference);
        if (annotation && annotation->getType() == pdf::AnnotationType::Polyline)
        {
            result.push_back(annotation.dynamicCast<pdf::PDFPolygonalGeometryAnnotation>()->getVertices());
        }
    }

    return result;
}

void CadDraftingTest::markupLineTypedLength()
{
    // The markup Line of the Draw group: the first point by a click, the second
    // one by a typed length in the direction of the cursor
    command("actionCreateStraightLine")->trigger();
    QVERIFY(activeLineTool());

    click(QPointF(120, 420));
    QCOMPARE(activeLineTool()->getPickedPoints().size(), size_t(1));

    // Length and angle of the segment follow the cursor (the sheet has no scale,
    // so the length is a length on the paper)
    move(QPointF(264, 420));
    const QString cursorText = activeLineTool()->getCursorText();
    QVERIFY2(cursorText.contains(" in  <  " + QLocale().toString(0.0, 'f', 1)), qPrintable(cursorText));
    QVERIFY2(cursorText.startsWith(QLocale().toString(2.0, 'f', 1)), qPrintable(cursorText));

    move(QPointF(300, 420));
    keys("3");
    QVERIFY(activeLineTool());
    QCOMPARE(activeLineTool()->getLengthEntry().getLengthText(), QString("3"));

    // The digits are not typed into the command line, Backspace corrects the length
    QVERIFY(commandLine()->getText().isEmpty());
    key(Qt::Key_Backspace);
    QCOMPARE(activeLineTool()->getPickedPoints().size(), size_t(1));
    QVERIFY(activeLineTool()->getLengthEntry().isEmpty());

    keys("2");
    QVERIFY2(activeLineTool()->getCursorText().contains("Length: 2"), qPrintable(activeLineTool()->getCursorText()));
    key(Qt::Key_Return);

    QTRY_COMPARE(lines().size(), size_t(2));
    const QLineF line = lines().back();
    // The clicked point is a pixel of the screen, the typed length is exact
    QVERIFY2(isNear(line.p1(), QPointF(120, 420), 1.0), qPrintable(QString("%1, %2").arg(line.p1().x()).arg(line.p1().y())));
    QVERIFY2(isNear(line.p2() - line.p1(), QPointF(144, 0), 0.01), qPrintable(QString("%1, %2").arg(line.p2().x()).arg(line.p2().y())));
}

void CadDraftingTest::markupLineTypedAngle()
{
    command("actionCreateStraightLine")->trigger();
    click(QPointF(120, 400));
    move(QPointF(300, 380));

    // Length, Tab, angle counterclockwise from the right direction of the screen
    keys("1");
    key(Qt::Key_Tab);
    keys("90");
    QVERIFY(activeLineTool());
    QCOMPARE(activeLineTool()->getLengthEntry().getAngleText(), QString("90"));
    key(Qt::Key_Return);

    QTRY_COMPARE(lines().size(), size_t(2));
    const QLineF line = lines().back();
    QVERIFY(isNear(line.p1(), QPointF(120, 400), 1.0));
    QVERIFY2(isNear(line.p2() - line.p1(), QPointF(0, 72), 0.01), qPrintable(QString("%1, %2").arg(line.p2().x()).arg(line.p2().y())));
}

void CadDraftingTest::markupLineOrtho()
{
    // F8 while the line is being drawn
    command("actionCreateStraightLine")->trigger();
    click(QPointF(120, 420));
    QVERIFY(!drafting()->isOrthoEnabled());
    key(Qt::Key_F8);
    QVERIFY(drafting()->isOrthoEnabled());
    QVERIFY(activeLineTool());
    QCOMPARE(activeLineTool()->getPickedPoints().size(), size_t(1));

    click(QPointF(260, 440));

    QTRY_COMPARE(lines().size(), size_t(2));
    const QLineF line = lines().back();
    QVERIFY(isNear(line.p1(), QPointF(120, 420), 1.0));
    QVERIFY2(isNear(line.p2(), QPointF(260, 420), 1.0), qPrintable(QString("%1, %2").arg(line.p2().x()).arg(line.p2().y())));
    QCOMPARE(line.p2().y(), line.p1().y());
}

void CadDraftingTest::markupPolylinePolar()
{
    drafting()->setPolarAngle(45.0);
    drafting()->setPolarEnabled(true);

    command("actionCreatePolyline")->trigger();
    QVERIFY(activeLineTool());
    click(QPointF(120, 400));

    // Near the direction of 45 degrees: the point is put onto it
    click(QPointF(180, 462));

    // A typed length goes on in the tracked direction of the cursor
    move(QPointF(250, 461));
    keys("1");
    key(Qt::Key_Return);
    QVERIFY(activeLineTool());
    QCOMPARE(activeLineTool()->getPickedPoints().size(), size_t(3));

    // Enter without a typed length finishes the polyline
    key(Qt::Key_Return);
    QTRY_COMPARE(polylines().size(), size_t(1));

    const std::vector<QPointF> vertices = polylines().front();
    QCOMPARE(vertices.size(), size_t(3));
    QVERIFY(isNear(vertices[0], QPointF(120, 400), 1.0));
    QVERIFY2(qAbs((vertices[1].x() - vertices[0].x()) - (vertices[1].y() - vertices[0].y())) < 0.01, qPrintable(QString("%1, %2").arg(vertices[1].x()).arg(vertices[1].y())));
    QVERIFY(isNear(vertices[1], QPointF(181, 461), 2.0));
    QVERIFY2(qAbs(vertices[2].y() - vertices[1].y()) < 0.01, qPrintable(QString("%1, %2").arg(vertices[2].x()).arg(vertices[2].y())));
    QVERIFY2(qAbs(vertices[2].x() - vertices[1].x() - 72.0) < 0.01, qPrintable(QString("%1, %2").arg(vertices[2].x()).arg(vertices[2].y())));
}

void CadDraftingTest::markupLineClickWithTypedLength()
{
    // A click with a typed length gives the direction only
    command("actionCreateStraightLine")->trigger();
    click(QPointF(120, 420));
    move(QPointF(200, 420));
    keys("0.5");
    click(QPointF(120, 300 + 180));

    QTRY_COMPARE(lines().size(), size_t(2));
    const QLineF line = lines().back();
    QVERIFY(isNear(line.p1(), QPointF(120, 420), 1.0));
    QVERIFY2(isNear(line.p2(), QPointF(120, 456), 1.5), qPrintable(QString("%1, %2").arg(line.p2().x()).arg(line.p2().y())));
    QVERIFY(qAbs(line.length() - 36.0) < 0.01);

    // Esc drops the typed length first, then the line, then the tool
    command("actionCreateStraightLine")->trigger();
    QVERIFY(activeLineTool());
    click(QPointF(320, 420));
    keys("7");
    key(Qt::Key_Escape);
    QVERIFY(activeLineTool());
    QVERIFY(activeLineTool()->getLengthEntry().isEmpty());
    QCOMPARE(activeLineTool()->getPickedPoints().size(), size_t(1));
    key(Qt::Key_Escape);
    QVERIFY(activeLineTool());
    QVERIFY(activeLineTool()->getPickedPoints().empty());
    key(Qt::Key_Escape);
    QTRY_VERIFY(!activeLineTool());
    QCOMPARE(lines().size(), size_t(2));
}

void CadDraftingTest::commandTypedWhileDrawing()
{
    // A name typed while a shape is being drawn starts its command: Enter belongs
    // to the typed name, it does not finish the polyline
    command("actionCreatePolyline")->trigger();
    click(QPointF(120, 400));
    click(QPointF(200, 400));
    click(QPointF(200, 440));

    keys("l");
    QCOMPARE(commandLine()->getText(), QString("L"));
    key(Qt::Key_Return);

    QTRY_VERIFY(command("actionCreateStraightLine")->isChecked());
    QVERIFY(!command("actionCreatePolyline")->isChecked());
    QVERIFY(commandLine()->getText().isEmpty());
    QVERIFY(polylines().empty());

    // The page has the keyboard, so the line can be drawn right away
    QVERIFY(page()->hasFocus());
    click(QPointF(120, 420));
    move(QPointF(300, 420));
    keys("1");
    key(Qt::Key_Return);
    QTRY_COMPARE(lines().size(), size_t(2));
    QVERIFY(isNear(lines().back().p2() - lines().back().p1(), QPointF(72, 0), 0.01));
}

std::vector<QRectF> CadDraftingTest::circles() const
{
    std::vector<QRectF> result;
    const pdf::PDFDocument* document = controller()->getDocument();
    if (!document || document->getCatalog()->getPageCount() == 0)
    {
        return result;
    }

    for (const pdf::PDFObjectReference reference : document->getCatalog()->getPage(0)->getAnnotations())
    {
        pdf::PDFAnnotationPtr annotation = pdf::PDFAnnotation::parse(&document->getStorage(), reference);
        if (annotation && annotation->getType() == pdf::AnnotationType::Circle)
        {
            result.push_back(annotation->getRectangle());
        }
    }

    return result;
}

void CadDraftingTest::circleByCenterAndRadius()
{
    // C + Enter is the Circle of a CAD program: center, then the typed radius
    keys("c");
    key(Qt::Key_Return);
    QAction* circleAction = command("actionCreateCircle");
    QVERIFY(circleAction);
    QTRY_VERIFY(circleAction->isChecked());

    pdf::PDFCreateCircleTool* tool = qobject_cast<pdf::PDFCreateCircleTool*>(controller()->getToolManager()->getActiveTool());
    QVERIFY(tool);
    QVERIFY(!tool->hasCenter());

    click(QPointF(150, 420));
    QVERIFY(tool->hasCenter());

    // The radius follows the cursor
    move(QPointF(186, 420));
    QVERIFY2(tool->getCursorText().startsWith("Radius: " + QLocale().toString(0.5, 'f', 1)), qPrintable(tool->getCursorText()));

    keys("1");
    QCOMPARE(tool->getLengthEntry().getLengthText(), QString("1"));
    QVERIFY(commandLine()->getText().isEmpty());
    key(Qt::Key_Return);

    QTRY_COMPARE(circles().size(), size_t(1));
    QRectF circle = circles().front();
    QVERIFY2(isNear(circle.center(), QPointF(150, 420), 1.0), qPrintable(QString("%1, %2").arg(circle.center().x()).arg(circle.center().y())));
    QVERIFY2(qAbs(circle.width() - 144.0) < 4.0 && qAbs(circle.height() - 144.0) < 4.0, qPrintable(QString("%1 x %2").arg(circle.width()).arg(circle.height())));
    QTRY_VERIFY(!circleAction->isChecked());

    // Two clicks: the center snaps to the crossing of the lines of the drawing
    // at 300, 100, the second point to the middle of the vertical line at 300, 150
    circleAction->trigger();

    // The lines of the drawing are known, when the page with the new circle is compiled again
    QTRY_VERIFY(widget()->getDrawWidgetProxy()->getSnapshot().getPageSnapshot(0) &&
                widget()->getDrawWidgetProxy()->getSnapshot().getPageSnapshot(0)->compiledPage);
    move(QPointF(280, 120));
    click(QPointF(302, 98));
    click(QPointF(300, 160));

    QTRY_COMPARE(circles().size(), size_t(2));
    circle = circles().back();
    QVERIFY2(isNear(circle.center(), QPointF(300, 100), 0.01), qPrintable(QString("%1, %2").arg(circle.center().x()).arg(circle.center().y())));
    QVERIFY2(qAbs(circle.width() - 100.0) < 0.01, qPrintable(QString("%1 x %2").arg(circle.width()).arg(circle.height())));

    // Esc forgets the center and keeps the command
    circleAction->trigger();
    click(QPointF(450, 420));
    QVERIFY(qobject_cast<pdf::PDFCreateCircleTool*>(controller()->getToolManager()->getActiveTool())->hasCenter());
    key(Qt::Key_Escape);
    QVERIFY(circleAction->isChecked());
    QVERIFY(!qobject_cast<pdf::PDFCreateCircleTool*>(controller()->getToolManager()->getActiveTool())->hasCenter());
    key(Qt::Key_Escape);
    QTRY_VERIFY(!circleAction->isChecked());
    QCOMPARE(circles().size(), size_t(2));

    // One step of the undo for each circle
    command("actionUndo")->trigger();
    QTRY_COMPARE(circles().size(), size_t(1));
}

void CadDraftingTest::trimByClicks()
{
    openTrimDocument();

    // TR + Enter is the Trim of a CAD program, all markups are the cutting edges
    keys("tr");
    key(Qt::Key_Return);
    QTRY_VERIFY(command("actionCadTrim")->isChecked());
    QVERIFY(activeTrimTool());
    QCOMPARE(activeTrimTool()->getStage(), pdf::PDFTrimTool::Stage::Trim);
    QVERIFY2(m_window->statusBar()->currentMessage().contains("click the piece to remove"), qPrintable(m_window->statusBar()->currentMessage()));

    // The piece under the cursor is shown before the click
    move(QPointF(230, 400));
    QCOMPARE(activeTrimTool()->getPreview().size(), size_t(1));
    QCOMPARE(activeTrimTool()->getPreview().front().operation, pdf::PDFTrimTool::Operation::Trim);
    move(QPointF(30, 30));
    QVERIFY(activeTrimTool()->getPreview().empty());
    QVERIFY(!page()->grab().isNull());

    // End of the line behind the second vertical line
    click(QPointF(230, 400));
    QTRY_VERIFY(isNear(lines().front().p2(), QPointF(200, 400), 0.01));
    QCOMPARE(lines().size(), size_t(7));
    QVERIFY2(m_window->statusBar()->currentMessage().contains("trimmed"), qPrintable(m_window->statusBar()->currentMessage()));

    // The command goes on: the line between the first vertical line and its new end
    QVERIFY(command("actionCadTrim")->isChecked());
    click(QPointF(160, 400));
    QTRY_VERIFY(isNear(lines().front().p2(), QPointF(120, 400), 0.01));

    // The top side of the rectangle, which becomes a polyline
    click(QPointF(498, 390));
    QTRY_COMPARE(polylines().size(), size_t(1));
    QVERIFY(qAbs(polylines().front().front().x() - 450.0) < 0.01);
    QVERIFY(qAbs(polylines().front().back().x() - 450.0) < 0.01);

    // Each click is one step of the undo, the command stays active
    command("actionUndo")->trigger();
    QTRY_VERIFY(polylines().empty());
    command("actionUndo")->trigger();
    QTRY_VERIFY(isNear(lines().front().p2(), QPointF(200, 400), 0.01));
    command("actionUndo")->trigger();
    QTRY_VERIFY(isNear(lines().front().p2(), QPointF(260, 400), 0.01));

    // The middle of the line: two lines are left
    if (!command("actionCadTrim")->isChecked())
    {
        command("actionCadTrim")->trigger();
    }
    click(QPointF(160, 400));
    QTRY_COMPARE(lines().size(), size_t(8));
    QVERIFY(isNear(lines().front().p2(), QPointF(120, 400), 0.01));
    QVERIFY(isNear(lines().back().p1(), QPointF(200, 400), 0.01));
    QVERIFY(isNear(lines().back().p2(), QPointF(260, 400), 0.01));

    key(Qt::Key_Return);
    QTRY_VERIFY(!command("actionCadTrim")->isChecked());
}

void CadDraftingTest::trimExtendAndDelete()
{
    openTrimDocument();
    command("actionCadTrim")->trigger();

    // Shift + click extends the nearer end to the next edge: from 260 to the cloud or to
    // the line, whichever comes first (the rectangle at 400)
    move(QPointF(250, 400), Qt::ShiftModifier);
    QCOMPARE(activeTrimTool()->getPreview().size(), size_t(1));
    QCOMPARE(activeTrimTool()->getPreview().front().operation, pdf::PDFTrimTool::Operation::Extend);
    click(QPointF(250, 400), Qt::ShiftModifier);
    QTRY_VERIFY2(qAbs(lines().front().p2().x() - 400.0) < 3.0, qPrintable(QString::number(lines().front().p2().x())));
    QVERIFY(isNear(lines().front().p1(), QPointF(60, 400), 0.01));

    // Nothing is in the direction of the other end
    click(QPointF(70, 400), Qt::ShiftModifier);
    QVERIFY2(m_window->statusBar()->currentMessage().contains("no edge"), qPrintable(m_window->statusBar()->currentMessage()));

    // A line, which crosses nothing, is deleted, and the preview says so
    move(QPointF(100, 300));
    QCOMPARE(activeTrimTool()->getPreview().size(), size_t(1));
    QCOMPARE(activeTrimTool()->getPreview().front().operation, pdf::PDFTrimTool::Operation::Remove);
    click(QPointF(100, 300));
    QTRY_COMPARE(lines().size(), size_t(6));
    QVERIFY2(m_window->statusBar()->currentMessage().contains("removed"), qPrintable(m_window->statusBar()->currentMessage()));

    key(Qt::Key_Escape);
    QTRY_VERIFY(!command("actionCadTrim")->isChecked());
}

void CadDraftingTest::trimByFence()
{
    openTrimDocument();
    command("actionCadTrim")->trigger();

    // Dragged over the lower ends of both vertical lines
    drag(QPointF(100, 370), QPointF(220, 370), Qt::NoModifier);
    QTRY_VERIFY(isNear(lines().at(1).p1(), QPointF(120, 400), 0.01));
    QVERIFY(isNear(lines().at(1).p2(), QPointF(120, 450), 0.01));
    QVERIFY(isNear(lines().at(2).p1(), QPointF(200, 400), 0.01));

    // One step of the undo
    command("actionUndo")->trigger();
    QTRY_VERIFY(isNear(lines().at(1).p1(), QPointF(120, 350), 0.01));
    QVERIFY(isNear(lines().at(2).p1(), QPointF(200, 350), 0.01));

    // Two clicks at empty places are a fence too, Esc drops the first one
    if (!command("actionCadTrim")->isChecked())
    {
        command("actionCadTrim")->trigger();
    }
    click(QPointF(100, 430));
    key(Qt::Key_Escape);
    QVERIFY(command("actionCadTrim")->isChecked());
    click(QPointF(100, 430));
    move(QPointF(220, 430));
    QCOMPARE(activeTrimTool()->getPreview().size(), size_t(2));
    QVERIFY(!page()->grab().isNull());
    click(QPointF(220, 430));
    QTRY_VERIFY(isNear(lines().at(1).p2(), QPointF(120, 400), 0.01));
    QVERIFY(isNear(lines().at(2).p2(), QPointF(200, 400), 0.01));
}

void CadDraftingTest::trimToChosenEdges()
{
    openTrimDocument();

    // TR, Enter, T, Enter chooses the edges: here the vertical line of the drawing
    keys("tr");
    key(Qt::Key_Return);
    QTRY_VERIFY(command("actionCadTrim")->isChecked());
    keys("t");
    QCOMPARE(commandLine()->getText(), QString("T"));
    key(Qt::Key_Return);
    QTRY_VERIFY(activeTrimTool());
    QTRY_COMPARE(activeTrimTool()->getStage(), pdf::PDFTrimTool::Stage::SelectEdges);
    QTRY_VERIFY(widget()->getDrawWidgetProxy()->getSnapshot().getPageSnapshot(0) &&
                widget()->getDrawWidgetProxy()->getSnapshot().getPageSnapshot(0)->compiledPage);

    click(QPointF(300, 230));
    QVERIFY2(m_window->statusBar()->currentMessage().contains("1 cutting edge(s)"), qPrintable(m_window->statusBar()->currentMessage()));

    // The second click takes the edge back
    click(QPointF(300, 230));
    QVERIFY2(m_window->statusBar()->currentMessage().contains("0 cutting edge(s)"), qPrintable(m_window->statusBar()->currentMessage()));
    click(QPointF(300, 230));
    QVERIFY(!page()->grab().isNull());
    key(Qt::Key_Return);
    QCOMPARE(activeTrimTool()->getStage(), pdf::PDFTrimTool::Stage::Trim);
    QCOMPARE(activeTrimTool()->getChosenEdgeCount(), size_t(1));

    // Only the chosen edge trims: the markups crossing each other are left alone
    click(QPointF(230, 400));
    QVERIFY2(m_window->statusBar()->currentMessage().contains("do not cross"), qPrintable(m_window->statusBar()->currentMessage()));
    QVERIFY(isNear(lines().front().p2(), QPointF(260, 400), 0.01));

    click(QPointF(350, 200));
    QTRY_VERIFY(isNear(lines().at(4).p2(), QPointF(300, 200), 0.05));

    // Esc in the choice of the edges keeps the edges and the command
    command("actionCadTrimEdges")->trigger();
    QCOMPARE(activeTrimTool()->getStage(), pdf::PDFTrimTool::Stage::SelectEdges);
    key(Qt::Key_Escape);
    QCOMPARE(activeTrimTool()->getStage(), pdf::PDFTrimTool::Stage::Trim);
    QCOMPARE(activeTrimTool()->getChosenEdgeCount(), size_t(1));

    // Started again, all markups are the edges
    key(Qt::Key_Escape);
    QTRY_VERIFY(!command("actionCadTrim")->isChecked());
    command("actionCadTrim")->trigger();
    QCOMPARE(activeTrimTool()->getChosenEdgeCount(), size_t(0));
}

void CadDraftingTest::trimKeysWithoutCommandLine()
{
    openTrimDocument();
    command("actionCadCommandLine")->trigger();
    QVERIFY(!commandLine()->isCaptureEnabled());

    // T is the text box, during Trim it chooses the edges
    command("actionCadTrim")->trigger();
    key(Qt::Key_T);
    QVERIFY(command("actionCadTrim")->isChecked());
    QCOMPARE(activeTrimTool()->getStage(), pdf::PDFTrimTool::Stage::SelectEdges);
    click(QPointF(120, 430));
    key(Qt::Key_Return);
    QCOMPARE(activeTrimTool()->getChosenEdgeCount(), size_t(1));
    click(QPointF(230, 400));
    QTRY_VERIFY(isNear(lines().front().p2(), QPointF(120, 400), 0.01));
    key(Qt::Key_Return);
    QTRY_VERIFY(!command("actionCadTrim")->isChecked());
    command("actionCadCommandLine")->trigger();
}

void CadDraftingTest::trimLockedAndRefused()
{
    openTrimDocument();
    command("actionCadTrim")->trigger();

    click(QPointF(100, 250));
    QVERIFY2(m_window->statusBar()->currentMessage().contains("locked"), qPrintable(m_window->statusBar()->currentMessage()));
    click(QPointF(500, 200));
    QVERIFY2(m_window->statusBar()->currentMessage().contains("cloud"), qPrintable(m_window->statusBar()->currentMessage()));
    QCOMPARE(lines().size(), size_t(7));

    // A fence goes over a locked line without a change
    drag(QPointF(100, 260), QPointF(100, 240), Qt::NoModifier);
    QCOMPARE(lines().size(), size_t(7));
    QVERIFY(isNear(lines().at(5).p2(), QPointF(160, 250), 0.01));
}

void CadDraftingTest::mouse(QEvent::Type type, QPoint position, Qt::MouseButton button, Qt::MouseButtons buttons)
{
    QWidget* target = page();
    QMouseEvent event(type, position, target->mapToGlobal(position), button, buttons, Qt::NoModifier);
    QCoreApplication::sendEvent(target, &event);
}

void CadDraftingTest::panOnlyMovesSheet()
{
    QAction* panAction = command("actionHandTool");
    QAction* selectAction = command("actionSelectTool");
    QVERIFY(panAction);
    QVERIFY(selectAction);
    QVERIFY(panAction->isEnabled());
    QVERIFY(selectAction->isChecked());
    QVERIFY(!panAction->isChecked());

    // The sheet is larger than the window, so it can be moved
    widget()->getDrawWidgetProxy()->zoomToPageRectangle(0, QRectF(110, 250, 160, 110));
    QCoreApplication::processEvents();

    // Select: an arrow over the blank paper, a click selects the markup under the cursor
    move(QPointF(250, 350));
    QCOMPARE(page()->cursor().shape(), Qt::ArrowCursor);
    click(QPointF(150, 300));
    QVERIFY(annotationManager()->isAnnotationSelected(lineReference()));
    annotationManager()->clearSelection();

    // The cursor stays over the line, when Pan is started
    move(QPointF(150, 300));
    panAction->trigger();
    QVERIFY(panAction->isChecked());
    QVERIFY(!selectAction->isChecked());
    QCOMPARE(page()->cursor().shape(), Qt::OpenHandCursor);
    QVERIFY2(m_window->statusBar()->currentMessage().startsWith("Pan:"), qPrintable(m_window->statusBar()->currentMessage()));

    // A click selects nothing, the hand and the tooltip do not follow the markup
    click(QPointF(150, 300));
    QVERIFY(!annotationManager()->hasSelection());
    QCOMPARE(page()->cursor().shape(), Qt::OpenHandCursor);
    QVERIFY(page()->toolTip().isEmpty());

    // Dragging of the markup moves the sheet by the same distance, the markup stays at its place
    const pdf::PDFDocument* document = controller()->getDocument();
    QPoint start = device(QPointF(150, 300));
    mouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    QCOMPARE(page()->cursor().shape(), Qt::ClosedHandCursor);
    mouse(QEvent::MouseMove, start + QPoint(-20, 10), Qt::NoButton, Qt::LeftButton);
    mouse(QEvent::MouseMove, start + QPoint(-60, 40), Qt::NoButton, Qt::LeftButton);
    mouse(QEvent::MouseButtonRelease, start + QPoint(-60, 40), Qt::LeftButton, Qt::NoButton);
    QCOMPARE(page()->cursor().shape(), Qt::OpenHandCursor);
    QPoint moved = device(QPointF(150, 300)) - start;
    QVERIFY2((moved - QPoint(-60, 40)).manhattanLength() <= 2, qPrintable(QString("%1, %2").arg(moved.x()).arg(moved.y())));
    QCOMPARE(controller()->getDocument(), document);
    QVERIFY(!annotationManager()->hasSelection());

    // The second of two quick drags arrives as a double click
    start = device(QPointF(150, 300));
    mouse(QEvent::MouseButtonDblClick, start, Qt::LeftButton, Qt::LeftButton);
    mouse(QEvent::MouseMove, start + QPoint(40, 0), Qt::NoButton, Qt::LeftButton);
    mouse(QEvent::MouseButtonRelease, start + QPoint(40, 0), Qt::LeftButton, Qt::NoButton);
    moved = device(QPointF(150, 300)) - start;
    QVERIFY2((moved - QPoint(40, 0)).manhattanLength() <= 2, qPrintable(QString("%1, %2").arg(moved.x()).arg(moved.y())));
    QCOMPARE(controller()->getDocument(), document);

    // Markups selected before Pan stay selected, but their points can't be dragged
    annotationManager()->selectAnnotation(lineReference(), true);
    drag(QPointF(200, 300), QPointF(230, 330), Qt::NoModifier);
    drag(QPointF(150, 300), QPointF(170, 340), Qt::NoModifier);
    QCOMPARE(controller()->getDocument(), document);
    QVERIFY(annotationManager()->isAnnotationSelected(lineReference()));

    // The right button opens no menu of the markup
    start = device(QPointF(150, 300));
    mouse(QEvent::MouseButtonPress, start, Qt::RightButton, Qt::RightButton);
    mouse(QEvent::MouseButtonRelease, start, Qt::RightButton, Qt::NoButton);
    QVERIFY(!QApplication::activePopupWidget());

    // Select works with the markups again
    selectAction->trigger();
    QVERIFY(selectAction->isChecked());
    QVERIFY(!panAction->isChecked());
    annotationManager()->clearSelection();
    click(QPointF(150, 300));
    QVERIFY(annotationManager()->isAnnotationSelected(lineReference()));
    drag(QPointF(200, 300), QPointF(230, 330), Qt::ControlModifier);
    QTRY_VERIFY(controller()->getDocument() != document);
    QVERIFY(isNear(lines().front().p2(), QPointF(230, 330)));
}

void CadDraftingTest::panKeyboard()
{
    const pdf::PDFDocument* document = controller()->getDocument();
    QAction* panAction = command("actionHandTool");

    // A markup under the cursor is not deleted by the Delete key in Pan
    move(QPointF(150, 300));
    panAction->trigger();
    key(Qt::Key_Delete);
    QCOMPARE(controller()->getDocument(), document);
    QCOMPARE(lines().size(), size_t(1));

    // The arrows do not nudge the selection
    annotationManager()->selectAnnotation(lineReference(), true);
    key(Qt::Key_Left);
    key(Qt::Key_Down);
    QCOMPARE(controller()->getDocument(), document);

    // The selection can be still deleted
    key(Qt::Key_Delete);
    QTRY_COMPARE(lines().size(), size_t(0));
    QVERIFY(panAction->isChecked());

    // Esc returns to Select
    key(Qt::Key_Escape);
    QVERIFY(!panAction->isChecked());
    QVERIFY(command("actionSelectTool")->isChecked());

    // P typed on the page, Enter repeats the last command, which is not Pan
    command("actionCreateStraightLine")->trigger();
    panAction->trigger();
    QVERIFY(panAction->isChecked());
    key(Qt::Key_Return);
    QTRY_VERIFY(command("actionCreateStraightLine")->isChecked());
    QVERIFY(!panAction->isChecked());
    key(Qt::Key_Escape);
    keys("P");
    key(Qt::Key_Return);
    QTRY_VERIFY(panAction->isChecked());
}

void CadDraftingTest::panStaysActive()
{
    QAction* panAction = command("actionHandTool");
    panAction->trigger();
    QVERIFY(panAction->isChecked());

    // The second click on the button does not end the mode
    panAction->trigger();
    QVERIFY(panAction->isChecked());
    QVERIFY(controller()->getToolManager()->isPanActive());

    // Changes of the document, undo and redo keep it (a drag would move a markup otherwise)
    annotationManager()->selectAnnotation(lineReference(), true);
    key(Qt::Key_Delete);
    QTRY_COMPARE(lines().size(), size_t(0));
    QVERIFY(controller()->getToolManager()->isPanActive());
    command("actionUndo")->trigger();
    QTRY_COMPARE(lines().size(), size_t(1));
    QVERIFY(controller()->getToolManager()->isPanActive());
    QVERIFY(panAction->isChecked());

    // Another tool ends it
    command("actionCreateStraightLine")->trigger();
    QVERIFY(!controller()->getToolManager()->isPanActive());
    QVERIFY(!panAction->isChecked());
    key(Qt::Key_Escape);
    QVERIFY(command("actionSelectTool")->isChecked());
}

void CadDraftingTest::panContinuesAfterZoomBox()
{
    QAction* panAction = command("actionHandTool");
    QAction* zoomBoxAction = command("actionZoomBox");
    QAction* selectAction = command("actionSelectTool");

    // Zoom Box started in Pan returns to Pan, also when it is cancelled
    panAction->trigger();
    zoomBoxAction->trigger();
    QVERIFY(zoomBoxAction->isChecked());
    QVERIFY(!panAction->isChecked());
    widget()->getDrawWidgetProxy()->zoomToPageRectangle(0, QRectF(0, 0, 600, 500));
    move(QPointF(60, 200));
    drag(QPointF(60, 200), QPointF(360, 400), Qt::NoModifier);
    QTRY_VERIFY(panAction->isChecked());
    QVERIFY(!zoomBoxAction->isChecked());
    zoomBoxAction->trigger();
    key(Qt::Key_Escape);
    QVERIFY(panAction->isChecked());

    // Select and other tools started from Zoom Box do not
    zoomBoxAction->trigger();
    selectAction->trigger();
    QVERIFY(selectAction->isChecked());
    QVERIFY(!panAction->isChecked());
    panAction->trigger();
    zoomBoxAction->trigger();
    command("actionCreateStraightLine")->trigger();
    QVERIFY(command("actionCreateStraightLine")->isChecked());
    QVERIFY(!panAction->isChecked());
    key(Qt::Key_Escape);
    QVERIFY(selectAction->isChecked());

    // Find started in Pan returns to Pan
    panAction->trigger();
    controller()->getToolManager()->getFindTextTool()->setActive(true);
    QVERIFY(!panAction->isChecked());
    controller()->getToolManager()->getFindTextTool()->setActive(false);
    QVERIFY(panAction->isChecked());
    selectAction->trigger();

    // Zoom Box started in Select returns to Select
    zoomBoxAction->trigger();
    key(Qt::Key_Escape);
    QVERIFY(selectAction->isChecked());
}

void CadDraftingTest::firstPressOnlySelects()
{
    const pdf::PDFDocument* document = controller()->getDocument();
    const QPoint start = device(QPointF(390, 325));

    // The press and drag over a markup, which is not selected, selects it and moves nothing
    annotationManager()->clearSelection();
    mouse(QEvent::MouseMove, start, Qt::NoButton, Qt::NoButton);
    QVERIFY(page()->cursor().shape() != Qt::SizeAllCursor);
    mouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    QVERIFY(annotationManager()->isAnnotationSelected(squareReference()));
    std::unique_ptr<QMimeData> data(annotationManager()->createAnnotationDragData());
    QVERIFY(!data);
    mouse(QEvent::MouseMove, start + QPoint(60, 40), Qt::NoButton, Qt::LeftButton);
    mouse(QEvent::MouseButtonRelease, start + QPoint(60, 40), Qt::LeftButton, Qt::NoButton);
    QCOMPARE(controller()->getDocument(), document);
    QCOMPARE(device(QPointF(390, 325)), start);
    QVERIFY(annotationManager()->isAnnotationSelected(squareReference()));

    // The selected markup can be dragged by the next press. The drag and drop itself
    // can't run on the offscreen platform.
    mouse(QEvent::MouseMove, start, Qt::NoButton, Qt::NoButton);
    QCOMPARE(page()->cursor().shape(), Qt::SizeAllCursor);
    mouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    data.reset(annotationManager()->createAnnotationDragData());
    QVERIFY(data);
    QVERIFY(annotationManager()->handleAnnotationDrop(data.get(), start + QPoint(60, 40), Qt::MoveAction, false));
    mouse(QEvent::MouseButtonRelease, start + QPoint(60, 40), Qt::LeftButton, Qt::NoButton);
    QTRY_VERIFY(controller()->getDocument() != document);
}

void CadDraftingTest::slipOfMouseChangesNothing()
{
    const pdf::PDFDocument* document = controller()->getDocument();

    // The end point of the line: a click with a slip of the mouse does not change the line
    annotationManager()->selectAnnotation(lineReference(), true);
    QPoint start = device(QPointF(200, 300));
    mouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    mouse(QEvent::MouseMove, start + QPoint(2, 1), Qt::NoButton, Qt::LeftButton);
    mouse(QEvent::MouseMove, start + QPoint(4, 3), Qt::NoButton, Qt::LeftButton);
    mouse(QEvent::MouseButtonRelease, start + QPoint(4, 3), Qt::LeftButton, Qt::NoButton);
    QCOMPARE(controller()->getDocument(), document);

    // A handle of the frame of the rectangle
    annotationManager()->selectAnnotation(squareReference(), true);
    start = device(QPointF(430, 350));
    mouse(QEvent::MouseMove, start, Qt::NoButton, Qt::NoButton);
    QCOMPARE(page()->cursor().shape(), Qt::SizeBDiagCursor);
    mouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    mouse(QEvent::MouseMove, start + QPoint(4, -3), Qt::NoButton, Qt::LeftButton);
    mouse(QEvent::MouseButtonRelease, start + QPoint(4, -3), Qt::LeftButton, Qt::NoButton);
    QCOMPARE(controller()->getDocument(), document);

    // The whole markup
    start = device(QPointF(390, 325));
    mouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    mouse(QEvent::MouseMove, start + QPoint(4, 3), Qt::NoButton, Qt::LeftButton);
    mouse(QEvent::MouseButtonRelease, start + QPoint(4, 3), Qt::LeftButton, Qt::NoButton);
    QCOMPARE(controller()->getDocument(), document);

    // A real drag changes the point, also when it ends near to its original place
    // (Ctrl switches the snapping off)
    annotationManager()->selectAnnotation(lineReference(), true);
    start = device(QPointF(200, 300));
    const QPoint end = start + QPoint(4, 0);
    QWidget* target = page();
    mouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    mouse(QEvent::MouseMove, start + QPoint(40, 0), Qt::NoButton, Qt::LeftButton);
    QMouseEvent back(QEvent::MouseMove, end, target->mapToGlobal(end), Qt::NoButton, Qt::LeftButton, Qt::ControlModifier);
    QCoreApplication::sendEvent(target, &back);
    mouse(QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton);
    QTRY_VERIFY(controller()->getDocument() != document);
    QVERIFY(lines().front().p2().x() > 200.5);
    QVERIFY(lines().front().p2().x() < 210.0);
}

void CadDraftingTest::hiddenCurrentLayerIsShown()
{
    pdf::PDFObjectReference layer;
    pdf::PDFDocumentModifier modifier(controller()->getDocument());
    modifier.markReset();
    layer = pdf::PDFMarkupLayers::createLayer(modifier.getBuilder(), "Takeoff");
    QVERIFY(modifier.finalize());
    Q_EMIT annotationManager()->documentModified(pdf::PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));

    pdfviewer::PDFMarkupLayersController* layers = m_window->findChild<pdfviewer::PDFMarkupLayersController*>();
    QVERIFY(layers);
    layers->setCurrentLayer(layer);
    QCOMPARE(layers->getCurrentLayer(), layer);
    controller()->getOptionalContentActivity()->setState(layer, pdf::OCState::OFF);

    // A markup drawn on the hidden layer would disappear, so the layer is shown
    command("actionCreateStraightLine")->trigger();
    click(QPointF(120, 420));
    click(QPointF(300, 420));
    QTRY_COMPARE(lines().size(), size_t(2));
    QCOMPARE(controller()->getOptionalContentActivity()->getState(layer), pdf::OCState::ON);
    layers->setCurrentLayer(pdf::PDFObjectReference());
}

QTEST_MAIN(CadDraftingTest)

#include "tst_caddraftingtest.moc"
