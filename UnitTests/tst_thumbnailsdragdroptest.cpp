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

#include "pdfdocumentbuilder.h"
#include "pdfdrawwidget.h"
#include "pdfitemmodels.h"
#include "pdfcms.h"
#include "pdfdrawspacecontroller.h"

#include "pdfpageorganizerui.h"
#include "pdfthumbnailslistview.h"

#include <QtTest>
#include <QMimeData>
#include <QItemSelectionModel>
#include <QAction>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTimer>

#include <functional>
#include <memory>
#include <vector>

using namespace pdf;

/// Drag and drop of the page thumbnails (the strip of the pages in the sidebar): every drop is passed
/// to the model, which requests the move of the pages, the page organizing creates the new document. QListView handles a drop of its own items by
/// itself and never passed a drop next to one of the dragged pages to the model. The offscreen platform
/// can't run a real drag (QDrag::exec does nothing there), so the drag events are sent to the viewport.
class ThumbnailsDragDropTest : public QObject
{
    Q_OBJECT

public:
    static void initMain()
    {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        {
            qputenv("QT_QPA_PLATFORM", "offscreen");
        }
    }

private slots:
    void dragPages_data();
    void dragPages();
    void viewFollowsMovedPages();
    void insertPositionDialog();
    void extractChecksFile();

private:
    /// Where the dragged thumbnails are dropped
    enum class DropPlace
    {
        Center,     ///< Center of the thumbnail
        TopEdge,    ///< Top edge of the thumbnail
        BottomEdge, ///< Bottom edge of the thumbnail
        GapAbove,   ///< Space between the thumbnail and the thumbnail above it
        BelowAll    ///< Empty space below the last thumbnail
    };
};

/// The thumbnails of a document of 6 pages (page i has the width 100 + 10 i) are shown in a narrow view - one
/// thumbnail in a line, configured like the thumbnails of the sidebar, the page organizing moves the pages.
struct ThumbnailsFixture
{
    PDFDocument document;
    PDFCMSManager cms{ nullptr };
    PDFWidget widget{ &cms, RendererEngine::QPainter, nullptr };
    PDFThumbnailsItemModel model{ widget.getDrawWidgetProxy(), nullptr };
    std::unique_ptr<pdfviewer::PDFThumbnailsListView> view;
    std::unique_ptr<pdfviewer::PDFPageOrganizerUI> organizer;

    /// Documents created by the page organizing, as the original page indices in their order
    std::vector<std::vector<int>> results;

    explicit ThumbnailsFixture()
    {
        PDFDocumentBuilder builder;
        for (int i = 0; i < 6; ++i)
        {
            builder.appendPage(QRectF(0, 0, 100 + 10 * i, 200));
        }
        document = builder.build();

        widget.resize(400, 400);
        widget.setDocument(PDFModifiedDocument(&document, nullptr), {});
        model.setThumbnailsSize(60);
        model.setExtraItemSizeHint(4, 20);
        model.setDocument(PDFModifiedDocument(&document, nullptr));

        // The same order as in the form of the sidebar (the movement changes the drops of the viewport)
        view.reset(new pdfviewer::PDFThumbnailsListView(nullptr));
        view->setMovement(QListView::Static);
        view->setResizeMode(QListView::Adjust);
        view->setViewMode(QListView::IconMode);
        view->setSpacing(10);
        view->setModel(&model);

        organizer.reset(new pdfviewer::PDFPageOrganizerUI(widget.getDrawWidgetProxy(), view.get(), &model, nullptr));
        organizer->setDocument(PDFModifiedDocument(&document, nullptr));

        view->resize(90, 900);
        view->show();

        QObject::connect(organizer.get(), &pdfviewer::PDFPageOrganizerUI::documentModified, organizer.get(), [this](PDFModifiedDocument modified)
        {
            std::vector<int> pages;
            for (size_t i = 0; i < modified.getDocument()->getCatalog()->getPageCount(); ++i)
            {
                pages.push_back((qRound(modified.getDocument()->getCatalog()->getPage(i)->getMediaBox().width()) - 100) / 10);
            }
            results.push_back(std::move(pages));
        });
    }

    ~ThumbnailsFixture()
    {
        organizer.reset();
        view.reset();
        model.setDocument(PDFModifiedDocument());
        widget.setDocument(PDFModifiedDocument(), {});
    }

    QRect rect(int row) const
    {
        return view->visualRect(model.index(row, 0, QModelIndex()));
    }

    /// Selects the pages and drags them over the viewport to the given point, where they are dropped.
    /// Returns false, if the view refuses the drag.
    bool drag(const std::vector<PDFInteger>& pages, QPoint dropPoint)
    {
        QWidget* viewport = view->viewport();
        QModelIndexList indexes;
        view->selectionModel()->clearSelection();
        for (const PDFInteger page : pages)
        {
            const QModelIndex index = model.index(int(page), 0, QModelIndex());
            view->selectionModel()->select(index, QItemSelectionModel::Select);
            indexes << index;
        }

        std::unique_ptr<QMimeData> mimeData(model.mimeData(indexes));
        const Qt::DropActions actions = Qt::MoveAction | Qt::CopyAction;

        // Qt 6.12 deprecates the constructors of the drag events taking QPoint, older versions don't have the others
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
        using EventPoint = QPointF;
#else
        using EventPoint = QPoint;
#endif

        QDragEnterEvent enterEvent(EventPoint(rect(int(pages.front())).center()), actions, mimeData.get(), Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(viewport, &enterEvent);
        if (!enterEvent.isAccepted())
        {
            return false;
        }

        QDragMoveEvent moveEvent(EventPoint(dropPoint), actions, mimeData.get(), Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(viewport, &moveEvent);
        if (!moveEvent.isAccepted())
        {
            return false;
        }

        QDropEvent dropEvent(QPointF(dropPoint), actions, mimeData.get(), Qt::LeftButton, Qt::NoModifier);
        dropEvent.setDropAction(Qt::MoveAction);
        QApplication::sendEvent(viewport, &dropEvent);

        // The document is changed by the receiver of the request, the view must not remove the rows
        return !dropEvent.isAccepted();
    }
};

void ThumbnailsDragDropTest::dragPages_data()
{
    QTest::addColumn<QList<int>>("pages");
    QTest::addColumn<int>("target");
    QTest::addColumn<int>("place");
    QTest::addColumn<int>("insertPosition");

    // Pages dropped next to the first dragged page (the other pages join it)
    QTest::newRow("next to the first dragged page") << QList<int>{ 0, 2 } << 0 << int(DropPlace::BottomEdge) << 1;
    QTest::newRow("before the first dragged page") << QList<int>{ 1, 4 } << 1 << int(DropPlace::TopEdge) << 1;
    QTest::newRow("after the last dragged page") << QList<int>{ 1, 4 } << 4 << int(DropPlace::BottomEdge) << 5;
    QTest::newRow("onto the first dragged page") << QList<int>{ 0, 2 } << 0 << int(DropPlace::Center) << 0;
    QTest::newRow("onto a dragged page in the middle") << QList<int>{ 1, 3, 5 } << 3 << int(DropPlace::Center) << 3;
    QTest::newRow("gap next to the dragged page") << QList<int>{ 2, 4 } << 3 << int(DropPlace::GapAbove) << 3;

    // Ordinary drops
    QTest::newRow("onto a page below") << QList<int>{ 0 } << 3 << int(DropPlace::Center) << 4;
    QTest::newRow("onto a page above") << QList<int>{ 4 } << 1 << int(DropPlace::Center) << 1;
    QTest::newRow("gap between pages") << QList<int>{ 5 } << 2 << int(DropPlace::GapAbove) << 2;
    QTest::newRow("below all pages") << QList<int>{ 1 } << 5 << int(DropPlace::BelowAll) << 6;
}

void ThumbnailsDragDropTest::dragPages()
{
    QFETCH(QList<int>, pages);
    const std::vector<PDFInteger> draggedPages(pages.cbegin(), pages.cend());
    QFETCH(int, target);
    QFETCH(int, place);
    QFETCH(int, insertPosition);

    ThumbnailsFixture fixture;
    QVERIFY(QTest::qWaitForWindowExposed(fixture.view.get()));

    // One thumbnail in a line, with the space between the lines
    const QRect targetRect = fixture.rect(target);
    QVERIFY(targetRect.isValid());
    QVERIFY(fixture.rect(1).top() > fixture.rect(0).bottom() + 4);
    QCOMPARE(fixture.rect(1).left(), fixture.rect(0).left());

    QPoint dropPoint = targetRect.center();
    switch (DropPlace(place))
    {
        case DropPlace::Center:
            break;
        case DropPlace::TopEdge:
            dropPoint.setY(targetRect.top() + 1);
            break;
        case DropPlace::BottomEdge:
            dropPoint.setY(targetRect.bottom() - 1);
            break;
        case DropPlace::GapAbove:
            dropPoint.setY((fixture.rect(target - 1).bottom() + targetRect.top()) / 2);
            QVERIFY(!fixture.view->indexAt(dropPoint).isValid());
            break;
        case DropPlace::BelowAll:
            dropPoint.setY(targetRect.bottom() + 30);
            QVERIFY(fixture.view->viewport()->rect().contains(dropPoint));
            QVERIFY(!fixture.view->indexAt(dropPoint).isValid());
            break;
    }

    QVERIFY(fixture.drag(draggedPages, dropPoint));

    // The thumbnails are not removed by the view, the move is done by changing the document
    QCOMPARE(fixture.model.rowCount(QModelIndex()), 6);

    // Expected order: the dragged pages are inserted before the page at the insert position
    std::vector<int> expected;
    for (int i = 0; i < 6; ++i)
    {
        if (!pages.contains(i))
        {
            expected.push_back(i);
        }
    }
    const qsizetype movedBefore = std::count_if(pages.cbegin(), pages.cend(), [insertPosition](int page) { return page < insertPosition; });
    expected.insert(expected.begin() + (insertPosition - movedBefore), pages.cbegin(), pages.cend());

    QTRY_COMPARE(fixture.results.size(), size_t(1));
    QVERIFY(fixture.results.front() == expected);
}

void ThumbnailsDragDropTest::viewFollowsMovedPages()
{
    ThumbnailsFixture fixture;
    PDFDocumentPointer current;
    QObject::connect(fixture.organizer.get(), &pdfviewer::PDFPageOrganizerUI::documentModified, fixture.organizer.get(), [&](PDFModifiedDocument modified)
    {
        current = modified;
        fixture.widget.setDocument(modified, {});
        fixture.model.setDocument(modified);
        fixture.organizer->setDocument(modified);
    });

    PDFDrawWidgetProxy* proxy = fixture.widget.getDrawWidgetProxy();
    auto getVisiblePages = [proxy]()
    {
        std::vector<PDFInteger> pages;
        for (const PDFWidgetSnapshot::SnapshotItem& item : proxy->getSnapshot().items)
        {
            pages.push_back(item.pageIndex);
        }
        return pages;
    };

    proxy->goToPage(5);
    std::vector<PDFInteger> visiblePages = getVisiblePages();
    QVERIFY(std::find(visiblePages.cbegin(), visiblePages.cend(), PDFInteger(0)) == visiblePages.cend());

    // The last page moved to the beginning is shown, the view does not stay at the end
    fixture.organizer->movePages({ 5 }, 0);
    QVERIFY(current);
    visiblePages = getVisiblePages();
    QVERIFY(std::find(visiblePages.cbegin(), visiblePages.cend(), PDFInteger(0)) != visiblePages.cend());

    fixture.organizer->setDocument(PDFModifiedDocument());
    fixture.model.setDocument(PDFModifiedDocument());
    fixture.widget.setDocument(PDFModifiedDocument(), {});
}

void ThumbnailsDragDropTest::extractChecksFile()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString fileName = QDir(directory.path()).filePath("extracted.pdf");

    ThumbnailsFixture fixture;
    fixture.organizer->setFileNameProvider([&directory]() { return QDir(directory.path()).filePath("plan.pdf"); });

    QStringList checkedFiles;
    bool isAllowed = false;
    fixture.organizer->setOutputFileCheck([&](const QString& checkedFileName, bool isReplaceConfirmed, QWidget*)
    {
        checkedFiles << QFileInfo(checkedFileName).fileName();
        return isReplaceConfirmed && isAllowed;
    });

    // The dialog starts in the folder of the document
    QString startDirectory;
    auto extract = [&]()
    {
        QTimer::singleShot(0, this, [&]()
        {
            QFileDialog* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if (!dialog)
            {
                return;
            }
            startDirectory = dialog->directory().canonicalPath();
            if (QLineEdit* fileNameEdit = dialog->findChild<QLineEdit*>(QStringLiteral("fileNameEdit")))
            {
                fileNameEdit->setText(fileName);
            }
            QMetaObject::invokeMethod(dialog, "accept", Qt::QueuedConnection);
        });
        fixture.organizer->getActions()[pdfviewer::PDFPageOrganizerUI::Extract]->trigger();
    };

    // The file refused by the check (the open document) is not written
    extract();
    QCOMPARE(startDirectory, QDir(directory.path()).canonicalPath());
    QCOMPARE(checkedFiles, QStringList("extracted.pdf"));
    QVERIFY(!QFile::exists(fileName));

    isAllowed = true;
    extract();
    QCOMPARE(checkedFiles.size(), 2);
    QVERIFY(QFile::exists(fileName));
}

void ThumbnailsDragDropTest::insertPositionDialog()
{
    // The dialog is answered by a timer, it returns the page, before which the pages go
    auto answer = [](std::function<void(QDialog*)> action)
    {
        QTimer::singleShot(0, [action]()
        {
            QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog)
            {
                return;
            }
            action(dialog);
        });
    };

    // After the offered page by default
    answer([](QDialog* dialog)
    {
        QCOMPARE(dialog->findChild<QSpinBox*>("insertPositionPage")->value(), 3);
        QVERIFY(dialog->findChild<QRadioButton*>("insertPositionAfter")->isChecked());
        dialog->accept();
    });
    QCOMPARE(pdfviewer::PDFPageOrganizerUI::askInsertPosition(nullptr, 6, 2), PDFInteger(3));

    // Before page 5
    answer([](QDialog* dialog)
    {
        dialog->findChild<QRadioButton*>("insertPositionBefore")->setChecked(true);
        dialog->findChild<QSpinBox*>("insertPositionPage")->setValue(5);
        dialog->accept();
    });
    QCOMPARE(pdfviewer::PDFPageOrganizerUI::askInsertPosition(nullptr, 6, 2), PDFInteger(4));

    // First and last
    answer([](QDialog* dialog)
    {
        dialog->findChild<QPushButton*>("insertPositionFirst")->click();
        dialog->accept();
    });
    QCOMPARE(pdfviewer::PDFPageOrganizerUI::askInsertPosition(nullptr, 6, 2), PDFInteger(0));
    answer([](QDialog* dialog)
    {
        dialog->findChild<QPushButton*>("insertPositionLast")->click();
        dialog->accept();
    });
    QCOMPARE(pdfviewer::PDFPageOrganizerUI::askInsertPosition(nullptr, 6, 2), PDFInteger(6));

    // Cancelled
    answer([](QDialog* dialog) { dialog->reject(); });
    QCOMPARE(pdfviewer::PDFPageOrganizerUI::askInsertPosition(nullptr, 6, 2), PDFInteger(-1));

    // An empty document needs no question
    QCOMPARE(pdfviewer::PDFPageOrganizerUI::askInsertPosition(nullptr, 0, 0), PDFInteger(0));
}

QTEST_MAIN(ThumbnailsDragDropTest)

#include "tst_thumbnailsdragdroptest.moc"
