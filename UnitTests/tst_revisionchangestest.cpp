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


#include "pdfrevisionchanges.h"
#include "pdfrevisionchangesdialog.h"
#include "pdfsheetreplace.h"
#include "pdftakeoffitems.h"
#include "pdfestimate.h"
#include "pdfmarkupslist.h"
#include "pdfeditormainwindow.h"
#include "pdfprogramcontroller.h"
#include "pdfribbon.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfannotation.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"

#include <QtTest>
#include <QBuffer>
#include <QPainter>
#include <QAction>
#include <QLabel>
#include <QCheckBox>
#include <QComboBox>
#include <QPushButton>
#include <QTableWidget>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QRandomGenerator>

#include <memory>

using namespace pdf;

/// Tests of the quantity changes between revisions (PDFRevisionChanges), of the
/// baseline recorded by Replace Sheets, of the change order report and of the
/// Revision Changes dialog
class RevisionChangesTest : public QObject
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
    void initTestCase();
    void cleanupTestCase();
    void quantities();
    void compareRows();
    void renamedItem();
    void itemAssignedAfterBaseline();
    void baselineStorage();
    void replaceRecordsBaseline();
    void replaceWithoutBaseline();
    void changedAreasFollowNextReplacement();
    void reviewMarkups();
    void changeClouds();
    void pricing();
    void pricingOfSameLabels();
    void pricingByMarkups();
    void reports();
    void otherFile();
    void dialog();
    void ribbonAction();
    void screenshot();

private:
    /// Position of the square added to the drawing of the revision (painter coordinates, y down)
    static constexpr qreal SQUARE_X = 300.0;
    static constexpr qreal SQUARE_Y = 300.0;
    static constexpr qreal SQUARE_SIZE = 60.0;
    static constexpr qreal PAGE_HEIGHT = 792.0;

    static void drawPlan(QPainter* painter, QPointF shift, bool square);
    static PDFDocument createDrawing(int pageCount, QPointF shift, bool square);
    static PDFDocument addLabels(const PDFDocument& document, const QStringList& labels);
    static PDFDocument writeAndRead(const PDFDocument& document);
    static PDFTakeoffItem createItem(const QString& name, PDFTakeoffItemKind kind);
    static PDFObject createMeasure(PDFReal factor);
    static PDFObjectReference addLength(PDFDocumentBuilder& builder, PDFObjectReference page, QPointF start, PDFReal length, const QString& subject, PDFReal factor = 1.0 / 72.0);
    static PDFObjectReference getPage(const PDFDocument& document, PDFInteger pageIndex);
    static PDFDocument addMarkers(const PDFDocument& document, PDFInteger pageIndex, const PDFTakeoffItem& item, const std::vector<QPointF>& centers);
    static PDFEstimateLibrary createPriceLibrary();
    static PDFRevisionQuantity createQuantity(const QString& sheet, const QString& label, PDFMarkupKind kind, PDFReal value, const QString& itemId = QString());
    static const PDFRevisionChangeRow* findRow(const PDFRevisionChangeRows& rows, const QString& label, const QString& sheet = QString());
    static QString writeDocument(const QString& fileName, const PDFDocument& document);

    /// Square of the revision in the page coordinates
    static QRectF getSquareRect(QPointF shift);

    template<typename T>
    static T* child(QWidget* widget, const char* name)
    {
        T* result = widget->findChild<T*>(name);
        Q_ASSERT(result);
        return result;
    }

    QTemporaryDir m_directory;
    PDFTakeoffItem m_pole;
    std::unique_ptr<pdfviewer::PDFEditorMainWindow> m_window;
};

void RevisionChangesTest::initTestCase()
{
    QVERIFY(m_directory.isValid());
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("PDF4QT-UnitTests");
    QCoreApplication::setApplicationName("PDF4QT Revision Changes Test");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_directory.filePath("settings"));
    QSettings().clear();
    QFile::remove(PDFEstimateLibrary::getDefaultFileName());
    QFile::remove(PDFTakeoffItemLibrary::getDefaultFileName());

    m_pole = createItem("Pole A", PDFTakeoffItemKind::Count);
}

void RevisionChangesTest::cleanupTestCase()
{
    m_window.reset();
    QSettings().clear();
}

void RevisionChangesTest::drawPlan(QPainter* painter, QPointF shift, bool square)
{
    painter->save();
    painter->translate(shift);
    QRandomGenerator generator(7);
    painter->setPen(QPen(Qt::black, 1.5));
    painter->setBrush(Qt::NoBrush);
    const qreal width = 1224.0 - 120.0;
    const qreal height = 792.0 - 120.0;
    for (int i = 0; i < 160; ++i)
    {
        const QPointF start(40.0 + generator.bounded(width), 40.0 + generator.bounded(height));
        const QPointF end = start + QPointF(generator.bounded(80.0) - 40.0, generator.bounded(80.0) - 40.0);
        painter->drawLine(start, end);
    }
    painter->drawRect(QRectF(30, 30, width + 20, height + 20));
    if (square)
    {
        painter->fillRect(QRectF(SQUARE_X, SQUARE_Y, SQUARE_SIZE, SQUARE_SIZE), Qt::black);
    }
    painter->restore();
}

PDFDocument RevisionChangesTest::createDrawing(int pageCount, QPointF shift, bool square)
{
    PDFDocumentBuilder builder;
    for (int i = 0; i < pageCount; ++i)
    {
        PDFPageContentStreamBuilder contentBuilder(&builder);
        QPainter* painter = contentBuilder.beginNewPage(QRectF(0, 0, 1224, PAGE_HEIGHT));
        // The square is on the first sheet only
        drawPlan(painter, shift, square && i == 0);
        contentBuilder.end(painter);
    }
    return builder.build();
}

PDFDocument RevisionChangesTest::addLabels(const PDFDocument& document, const QStringList& labels)
{
    PDFDocumentBuilder builder(&document);
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("PageLabels");
    factory.beginDictionary();
    factory.beginDictionaryItem("Nums");
    factory.beginArray();
    for (int i = 0; i < labels.size(); ++i)
    {
        factory << PDFInteger(i);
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
    return builder.build();
}

PDFDocument RevisionChangesTest::writeAndRead(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QBuffer::ReadWrite);
    PDFDocumentWriter writer(nullptr);
    const PDFOperationResult result = writer.write(&buffer, &document);
    if (!result)
    {
        return PDFDocument();
    }
    buffer.close();

    PDFDocumentReader reader(nullptr, [](bool*) { return QString(); }, true, false);
    return reader.readFromBuffer(buffer.data());
}

QString RevisionChangesTest::writeDocument(const QString& fileName, const PDFDocument& document)
{
    PDFDocumentWriter writer(nullptr);
    const PDFOperationResult result = writer.write(fileName, &document, false);
    return result ? fileName : QString();
}

PDFTakeoffItem RevisionChangesTest::createItem(const QString& name, PDFTakeoffItemKind kind)
{
    PDFTakeoffItem item;
    item.id = PDFEstimateLibrary::createId();
    item.name = name;
    item.kind = kind;
    item.color = QColor(0, 128, 255);
    return item;
}

PDFObject RevisionChangesTest::createMeasure(PDFReal factor)
{
    auto createFormat = [](PDFObjectFactory& factory, const char* unit, PDFReal conversion)
    {
        factory.beginArray();
        factory.beginDictionary();
        factory.beginDictionaryItem("Type");
        factory << WrapName("NumberFormat");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("U");
        factory << QString::fromLatin1(unit);
        factory.endDictionaryItem();
        factory.beginDictionaryItem("C");
        factory << conversion;
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endArray();
    };

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << WrapName("Measure");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subtype");
    factory << WrapName("RL");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("R");
    factory << QString("1 in = 1 ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("X");
    createFormat(factory, "ft", factor);
    factory.endDictionaryItem();
    factory.beginDictionaryItem("D");
    createFormat(factory, "ft", 1.0);
    factory.endDictionaryItem();
    factory.beginDictionaryItem("A");
    createFormat(factory, "sq ft", 1.0);
    factory.endDictionaryItem();
    factory.endDictionary();
    return factory.takeObject();
}

PDFObjectReference RevisionChangesTest::addLength(PDFDocumentBuilder& builder, PDFObjectReference page, QPointF start, PDFReal length, const QString& subject, PDFReal factor)
{
    // Polyline of four points (three points would be an angle), one point is 1/72 ft
    const QPolygonF polyline({ start, start + QPointF(length * 0.5, 0.0), start + QPointF(length * 0.5, 0.0) + QPointF(0.0, 0.0001), start + QPointF(length, 0.0001) });
    const PDFObjectReference annotation = builder.createAnnotationPolygon(page, polyline, 1.0, QColor(), Qt::blue, "Alice", subject, QString());

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Subtype");
    factory << WrapName("PolyLine");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("IT");
    factory << WrapName("PolyLineDimension");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Measure");
    factory << createMeasure(factor);
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(annotation, factory.takeObject());
    return annotation;
}

PDFObjectReference RevisionChangesTest::getPage(const PDFDocument& document, PDFInteger pageIndex)
{
    return document.getCatalog()->getPage(pageIndex)->getPageReference();
}

PDFDocument RevisionChangesTest::addMarkers(const PDFDocument& document, PDFInteger pageIndex, const PDFTakeoffItem& item, const std::vector<QPointF>& centers)
{
    PDFDocumentBuilder builder(&document);
    for (const QPointF& center : centers)
    {
        PDFTakeoffItems::createCountMarker(&builder, getPage(document, pageIndex), center, item, 0, "Alice");
    }
    return builder.build();
}

PDFRevisionQuantity RevisionChangesTest::createQuantity(const QString& sheet, const QString& label, PDFMarkupKind kind, PDFReal value, const QString& itemId)
{
    PDFRevisionQuantity quantity;
    quantity.sheet = sheet;
    quantity.label = label;
    quantity.kind = kind;
    quantity.takeoffItemId = itemId;
    switch (kind)
    {
        case PDFMarkupKind::Length:
            quantity.count = 1;
            quantity.length = value;
            quantity.lengthUnit = "ft";
            quantity.hasLength = true;
            break;
        case PDFMarkupKind::Area:
            quantity.count = 1;
            quantity.area = value;
            quantity.areaUnit = "sq ft";
            quantity.hasArea = true;
            break;
        default:
            quantity.count = int(value);
            break;
    }
    return quantity;
}

const PDFRevisionChangeRow* RevisionChangesTest::findRow(const PDFRevisionChangeRows& rows, const QString& label, const QString& sheet)
{
    auto it = std::find_if(rows.cbegin(), rows.cend(), [&](const PDFRevisionChangeRow& row) { return row.label == label && row.sheet == sheet; });
    return it != rows.cend() ? &*it : nullptr;
}

QRectF RevisionChangesTest::getSquareRect(QPointF shift)
{
    return QRectF(SQUARE_X + shift.x(), PAGE_HEIGHT - (SQUARE_Y + shift.y() + SQUARE_SIZE), SQUARE_SIZE, SQUARE_SIZE);
}

void RevisionChangesTest::quantities()
{
    PDFDocument document = addLabels(createDrawing(2, QPointF(), false), { "E-101", "E-102" });
    document = addMarkers(document, 0, m_pole, { QPointF(100, 100), QPointF(200, 100) });
    document = addMarkers(document, 1, m_pole, { QPointF(100, 100) });

    PDFDocumentBuilder builder(&document);
    addLength(builder, getPage(document, 0), QPointF(100, 500), 144.0, "Trench");
    // A note is not a takeoff
    builder.createAnnotationText(getPage(document, 0), QRectF(600, 500, 24, 24), TextAnnotationIcon::Comment, "Alice", "Note", "Check", false);
    document = builder.build();

    const PDFRevisionQuantities quantities = PDFRevisionChanges::getQuantities(&document, PDFMarkupsList::collect(&document));
    QCOMPARE(quantities.size(), size_t(3));

    QCOMPARE(quantities[0].sheet, QString("E-101"));
    QCOMPARE(quantities[0].label, QString("Pole A"));
    QCOMPARE(quantities[0].kind, PDFMarkupKind::Count);
    QCOMPARE(quantities[0].count, 2);
    QCOMPARE(quantities[0].getQuantity(), 2.0);
    QCOMPARE(quantities[0].getUnit(), QString("ea"));
    QCOMPARE(quantities[0].takeoffItemId, m_pole.id);
    QCOMPARE(quantities[0].page, getPage(document, 0));

    QCOMPARE(quantities[1].label, QString("Trench"));
    QCOMPARE(quantities[1].kind, PDFMarkupKind::Length);
    QVERIFY(qAbs(quantities[1].getQuantity() - 2.0) < 0.01);
    QCOMPARE(quantities[1].getUnit(), QString("ft"));

    QCOMPARE(quantities[2].sheet, QString("E-102"));
    QCOMPARE(quantities[2].count, 1);

    // Rejected markups are not priced, so they are not in the quantities
    PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    auto it = std::find_if(items.begin(), items.end(), [](const PDFMarkupsListItem& item) { return item.kind == PDFMarkupKind::Count; });
    QVERIFY(it != items.end());
    it->status = PDFMarkupStatus::Rejected;
    const PDFRevisionQuantities accepted = PDFRevisionChanges::getQuantities(&document, items);
    QCOMPARE(accepted.size(), size_t(3));
    QCOMPARE(accepted[0].count, 1);
}

void RevisionChangesTest::compareRows()
{
    const PDFRevisionQuantities previous = {
        createQuantity("E-101", "Pole A", PDFMarkupKind::Count, 10),
        createQuantity("E-102", "Pole A", PDFMarkupKind::Count, 4),
        createQuantity("E-101", "Trench", PDFMarkupKind::Length, 100.0),
        createQuantity("E-102", "Box", PDFMarkupKind::Count, 3),
        createQuantity("E-101", "Paving", PDFMarkupKind::Area, 500.0),
    };
    const PDFRevisionQuantities current = {
        createQuantity("E-101", "pole a", PDFMarkupKind::Count, 11),
        createQuantity("E-102", "Pole A", PDFMarkupKind::Count, 5),
        createQuantity("E-101", "Trench", PDFMarkupKind::Length, 200.0),
        createQuantity("E-102", "Trench", PDFMarkupKind::Length, 120.0),
        createQuantity("E-102", "Handhole", PDFMarkupKind::Count, 2),
        createQuantity("E-101", "Paving", PDFMarkupKind::Area, 500.0),
    };

    // Totals of the document: "pole type A: 14 -> 16, trench +220 ft"
    const PDFRevisionChangeRows totals = PDFRevisionChanges::compare(previous, current, false);
    QCOMPARE(totals.size(), size_t(5));
    const PDFRevisionChangeRow* pole = findRow(totals, "Pole A");
    QVERIFY(pole);
    QCOMPARE(pole->previousQuantity, 14.0);
    QCOMPARE(pole->currentQuantity, 16.0);
    QCOMPARE(pole->getDifference(), 2.0);
    QCOMPARE(pole->status, PDFRevisionChangeRow::Status::Changed);
    QCOMPARE(pole->unit, QString("ea"));

    const PDFRevisionChangeRow* trench = findRow(totals, "Trench");
    QVERIFY(trench);
    QCOMPARE(trench->getDifference(), 220.0);
    QCOMPARE(trench->unit, QString("ft"));
    QCOMPARE(PDFRevisionChanges::formatDifference(trench->getDifference()), QString("+220"));

    QCOMPARE(findRow(totals, "Box")->status, PDFRevisionChangeRow::Status::Removed);
    QCOMPARE(findRow(totals, "Box")->getDifference(), -3.0);
    QCOMPARE(findRow(totals, "Handhole")->status, PDFRevisionChangeRow::Status::Added);
    QCOMPARE(findRow(totals, "Paving")->status, PDFRevisionChangeRow::Status::Unchanged);

    // Counts first, then lengths, then areas
    QCOMPARE(totals.front().kind, PDFMarkupKind::Count);
    QCOMPARE(totals.back().kind, PDFMarkupKind::Area);

    // Rows of the sheets, ordered by the sheets
    const PDFRevisionChangeRows sheets = PDFRevisionChanges::compare(previous, current, true, { "E-102", "E-101" });
    QCOMPARE(sheets.front().sheet, QString("E-102"));
    // The current label of the sheet
    QCOMPARE(findRow(sheets, "pole a", "E-101")->getDifference(), 1.0);
    QCOMPARE(findRow(sheets, "Trench", "E-102")->status, PDFRevisionChangeRow::Status::Added);
    QCOMPARE(findRow(sheets, "Trench", "E-101")->getDifference(), 100.0);

    // Tables
    const std::vector<QStringList> table = PDFRevisionChanges::createTable(totals, false, false, true);
    QCOMPARE(table.size(), size_t(5));
    QCOMPARE(table.front().size(), 7);
    const std::vector<QStringList> sheetTable = PDFRevisionChanges::createTable(sheets, true, true, false);
    QCOMPARE(sheetTable.front().size(), 11);
    QCOMPARE(sheetTable.size(), sheets.size() + 1);
}

void RevisionChangesTest::renamedItem()
{
    // Rows of a takeoff item are paired by the item, a renamed item is the same row
    const PDFRevisionQuantities previous = { createQuantity("E-101", "SL1", PDFMarkupKind::Count, 3, "item-1") };
    const PDFRevisionQuantities current = { createQuantity("E-101", "SL-1 Pole", PDFMarkupKind::Count, 4, "item-1"),
                                            createQuantity("E-101", "SL1", PDFMarkupKind::Count, 1) };
    const PDFRevisionChangeRows rows = PDFRevisionChanges::compare(previous, current, false);
    QCOMPARE(rows.size(), size_t(2));
    const PDFRevisionChangeRow* item = findRow(rows, "SL-1 Pole");
    QVERIFY(item);
    QCOMPARE(item->previousQuantity, 3.0);
    QCOMPARE(item->currentQuantity, 4.0);
    QCOMPARE(findRow(rows, "SL1")->status, PDFRevisionChangeRow::Status::Added);
}

void RevisionChangesTest::itemAssignedAfterBaseline()
{
    // Markups got their takeoff item after the baseline: the same row, not a removed and an added one
    const PDFRevisionQuantities plain = { createQuantity("E-101", "LT-1", PDFMarkupKind::Count, 40) };
    const PDFRevisionQuantities assigned = { createQuantity("E-101", "LT-1", PDFMarkupKind::Count, 42, "item-1") };
    for (const bool bySheet : { false, true })
    {
        const PDFRevisionChangeRows rows = PDFRevisionChanges::compare(plain, assigned, bySheet);
        QCOMPARE(rows.size(), size_t(1));
        QCOMPARE(rows.front().status, PDFRevisionChangeRow::Status::Changed);
        QCOMPARE(rows.front().getDifference(), 2.0);
        QCOMPARE(rows.front().takeoffItemId, QString("item-1"));

        // The item was removed from the markups
        const PDFRevisionChangeRows removedRows = PDFRevisionChanges::compare(assigned, plain, bySheet);
        QCOMPARE(removedRows.size(), size_t(1));
        QCOMPARE(removedRows.front().getDifference(), -2.0);
    }

    // Only some of the markups have the item
    const PDFRevisionQuantities partial = { createQuantity("E-101", "LT-1", PDFMarkupKind::Count, 30, "item-1"),
                                            createQuantity("E-101", "LT-1", PDFMarkupKind::Count, 10) };
    const PDFRevisionChangeRows partialRows = PDFRevisionChanges::compare(plain, partial, false);
    QCOMPARE(partialRows.size(), size_t(1));
    QVERIFY(!partialRows.front().isChanged());

    // Two items of the same label: it is not known, to which one the markups belong
    const PDFRevisionQuantities ambiguous = { createQuantity("E-101", "LT-1", PDFMarkupKind::Count, 30, "item-1"),
                                              createQuantity("E-101", "LT-1", PDFMarkupKind::Count, 10, "item-2") };
    QCOMPARE(PDFRevisionChanges::compare(plain, ambiguous, false).size(), size_t(3));
}

void RevisionChangesTest::baselineStorage()
{
    PDFDocument document = addLabels(createDrawing(1, QPointF(), false), { "E-101" });
    document = addMarkers(document, 0, m_pole, { QPointF(100, 100), QPointF(200, 100) });
    QVERIFY(PDFRevisionChanges::getBaselines(&document).empty());

    PDFTakeoffBaseline baseline = PDFRevisionChanges::createBaseline(&document, "Bid set");
    QVERIFY(!baseline.id.isEmpty());
    QCOMPARE(baseline.name, QString("Bid set"));
    QCOMPARE(baseline.quantities.size(), size_t(1));
    baseline.revision = "Rev 2.pdf";
    PDFRevisionChangedSheet sheet;
    sheet.page = getPage(document, 0);
    sheet.sheet = "E-101";
    sheet.revisionSheet = "E-101";
    sheet.changedAreas = { QRectF(10, 20, 30, 40), QRectF(100, 100, 5, 5) };
    baseline.sheets.push_back(sheet);

    // JSON round trip
    bool ok = false;
    const PDFTakeoffBaseline copy = PDFTakeoffBaseline::fromJson(baseline.toJson(), &ok);
    QVERIFY(ok);
    QCOMPARE(copy.id, baseline.id);
    QCOMPARE(copy.revision, QString("Rev 2.pdf"));
    QCOMPARE(copy.quantities.size(), size_t(1));
    QCOMPARE(copy.quantities.front().count, 2);
    QCOMPARE(copy.quantities.front().takeoffItemId, m_pole.id);
    QCOMPARE(copy.quantities.front().page, getPage(document, 0));
    QCOMPARE(copy.sheets.size(), size_t(1));
    QCOMPARE(copy.sheets.front().changedAreas.size(), size_t(2));
    QCOMPARE(copy.sheets.front().changedAreas.front(), QRectF(10, 20, 30, 40));
    QCOMPARE(copy.getChangedAreaCount(), 2);
    PDFTakeoffBaseline::fromJson("garbage", &ok);
    QVERIFY(!ok);

    // Stored in the document, written and read back
    PDFDocumentBuilder builder(&document);
    PDFRevisionChanges::addBaseline(&builder, baseline);
    const PDFTakeoffBaseline second = PDFRevisionChanges::createBaseline(&document, QString());
    QVERIFY(!second.name.isEmpty());
    PDFRevisionChanges::addBaseline(&builder, second);
    document = writeAndRead(builder.build());

    PDFTakeoffBaselines baselines = PDFRevisionChanges::getBaselines(&document);
    QCOMPARE(baselines.size(), size_t(2));
    QCOMPARE(baselines[0].id, baseline.id);
    QCOMPARE(baselines[0].sheets.front().changedAreas.size(), size_t(2));
    QCOMPARE(baselines[1].id, second.id);
    QVERIFY(baselines[0].reference.isValid());

    // Removal of one baseline keeps the other
    PDFDocumentBuilder removeBuilder(&document);
    QVERIFY(PDFRevisionChanges::removeBaseline(&removeBuilder, baseline.id));
    QVERIFY(!PDFRevisionChanges::removeBaseline(&removeBuilder, "unknown"));
    document = removeBuilder.build();
    baselines = PDFRevisionChanges::getBaselines(&document);
    QCOMPARE(baselines.size(), size_t(1));
    QCOMPARE(baselines[0].id, second.id);
}

void RevisionChangesTest::replaceRecordsBaseline()
{
    const QPointF shift(36.0, 18.0);
    PDFDocument document = addLabels(createDrawing(2, QPointF(), false), { "E-101", "E-102" });
    document = addMarkers(document, 0, m_pole, { QPointF(100, 100), QPointF(200, 100) });
    const PDFDocument revision = addLabels(createDrawing(2, shift, true), { "E-101", "E-102" });

    PDFSheetReplaceSettings settings;
    settings.revisionName = "Rev 3.pdf";
    PDFSheetReplace sheetReplace(&document, &revision, settings);
    const PDFSheetReplaceResult result = sheetReplace.replace(PDFSheetReplace::createPairs(&document, &revision));
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    QCOMPARE(result.getReplacedCount(), 2);
    QVERIFY(!result.baselineId.isEmpty());

    // The added square is the only change, the shift of the drawing is not
    QCOMPARE(result.pages[0].changedAreas.size(), size_t(1));
    QVERIFY(result.pages[1].changedAreas.empty());
    const QRectF area = result.pages[0].changedAreas.front();
    const QRectF square = getSquareRect(shift);
    QVERIFY2(area.contains(square.adjusted(1, 1, -1, -1)), qPrintable(QString("%1 %2 %3 %4").arg(area.left()).arg(area.top()).arg(area.width()).arg(area.height())));
    QVERIFY(area.width() < SQUARE_SIZE + 10.0 && area.height() < SQUARE_SIZE + 10.0);
    QCOMPARE(result.getChangedAreaCount(), 1);

    // Baseline is the takeoff before the replacement
    const PDFTakeoffBaselines baselines = PDFRevisionChanges::getBaselines(result.document.data());
    QCOMPARE(baselines.size(), size_t(1));
    const PDFTakeoffBaseline& baseline = baselines.front();
    QCOMPARE(baseline.id, result.baselineId);
    QCOMPARE(baseline.revision, QString("Rev 3.pdf"));
    QVERIFY(baseline.name.contains("Rev 3.pdf"));
    QCOMPARE(baseline.quantities.size(), size_t(1));
    QCOMPARE(baseline.quantities.front().count, 2);
    QCOMPARE(baseline.sheets.size(), size_t(2));
    QCOMPARE(baseline.sheets[0].page, getPage(document, 0));
    QCOMPARE(baseline.sheets[0].sheet, QString("E-101"));
    QCOMPARE(baseline.sheets[0].changedAreas.size(), size_t(1));

    // The estimator counts the poles on the new sheet: one more
    const PDFDocument updated = addMarkers(*result.document, 0, m_pole, { QPointF(900, 200) });
    const PDFRevisionComparison comparison = PDFRevisionChanges::compare(&updated, baseline, nullptr);
    QCOMPARE(comparison.totals.size(), size_t(1));
    QCOMPARE(comparison.totals.front().previousQuantity, 2.0);
    QCOMPARE(comparison.totals.front().currentQuantity, 3.0);
    QCOMPARE(comparison.getChangedCount(), 1);
    QCOMPARE(comparison.changedSheetCount, 2);
    QCOMPARE(comparison.changedAreaCount, 1);
    QVERIFY(!comparison.priced);
}

void RevisionChangesTest::replaceWithoutBaseline()
{
    const PDFDocument document = createDrawing(1, QPointF(), false);
    const PDFDocument revision = createDrawing(1, QPointF(), true);

    PDFSheetReplaceSettings settings;
    settings.recordBaseline = false;
    PDFSheetReplace sheetReplace(&document, &revision, settings);
    const PDFSheetReplaceResult result = sheetReplace.replace(PDFSheetReplace::createPairs(&document, &revision));
    QVERIFY(result.isSuccess());
    QVERIFY(result.baselineId.isEmpty());
    QVERIFY(result.pages.front().changedAreas.empty());
    QVERIFY(PDFRevisionChanges::getBaselines(result.document.data()).empty());

    // Replacement with the given shifts records the takeoff without the areas
    PDFSheetReplace sheetReplaceShifts(&document, &revision, PDFSheetReplaceSettings());
    const PDFSheetReplaceResult shiftResult = sheetReplaceShifts.replace(PDFSheetReplace::createPairs(&document, &revision), { QPointF() });
    QVERIFY(shiftResult.isSuccess());
    const PDFTakeoffBaselines baselines = PDFRevisionChanges::getBaselines(shiftResult.document.data());
    QCOMPARE(baselines.size(), size_t(1));
    QCOMPARE(baselines.front().getChangedAreaCount(), 0);
}

void RevisionChangesTest::changedAreasFollowNextReplacement()
{
    // The first revision adds the square, the second one shifts the whole drawing
    const QPointF shift(36.0, 18.0);
    const PDFDocument document = createDrawing(1, QPointF(), false);
    const PDFDocument firstRevision = createDrawing(1, QPointF(), true);
    const PDFDocument secondRevision = createDrawing(1, shift, true);

    PDFSheetReplaceSettings settings;
    const PDFSheetReplaceResult firstResult = PDFSheetReplace(&document, &firstRevision, settings).replace({ PDFSheetReplacePair{ 0, 0 } });
    QVERIFY(firstResult.isSuccess());
    for (const bool recordBaseline : { true, false })
    {
        settings.recordBaseline = recordBaseline;
        const PDFSheetReplaceResult result = PDFSheetReplace(firstResult.document.data(), &secondRevision, settings).replace({ PDFSheetReplacePair{ 0, 0 } });
        QVERIFY(result.isSuccess());

        // The area of the first baseline is still around the square
        const PDFTakeoffBaselines baselines = PDFRevisionChanges::getBaselines(result.document.data());
        QCOMPARE(baselines.size(), size_t(recordBaseline ? 2 : 1));
        QCOMPARE(baselines.front().id, firstResult.baselineId);
        QCOMPARE(baselines.front().getChangedAreaCount(), 1);
        const QRectF area = baselines.front().sheets.front().changedAreas.front();
        QVERIFY(area.contains(getSquareRect(shift).adjusted(1, 1, -1, -1)));
        QVERIFY(area.width() < SQUARE_SIZE + 10.0 && area.height() < SQUARE_SIZE + 10.0);
    }
}

void RevisionChangesTest::reviewMarkups()
{
    PDFDocument document = addLabels(createDrawing(2, QPointF(), false), { "E-101", "E-102" });
    const QRectF square = getSquareRect(QPointF());
    document = addMarkers(document, 0, m_pole, { square.center(), QPointF(900, 200) });
    // The same place on the other sheet is not changed
    document = addMarkers(document, 1, m_pole, { square.center() });
    PDFDocumentBuilder builder(&document);
    // A trench crossing the changed area and a note just next to it (inside of the margin)
    const PDFObjectReference trench = addLength(builder, getPage(document, 0), QPointF(200, square.center().y()), 400.0, "Trench");
    builder.createAnnotationText(getPage(document, 0), QRectF(square.right() + 2, square.top(), 12, 12), TextAnnotationIcon::Comment, "Alice", "Note", "Check", false);
    document = builder.build();

    PDFRevisionChangedSheet sheet;
    sheet.page = getPage(document, 0);
    sheet.sheet = "E-101";
    sheet.changedAreas = { square };

    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    const PDFRevisionReviewMarkups markups = PDFRevisionChanges::findReviewMarkups(&document, items, { sheet });
    QCOMPARE(markups.size(), size_t(3));
    for (const PDFRevisionReviewMarkup& markup : markups)
    {
        QCOMPARE(markup.item.pageIndex, PDFInteger(0));
        QCOMPARE(markup.changedArea, square);
    }
    QVERIFY(std::any_of(markups.cbegin(), markups.cend(), [trench](const PDFRevisionReviewMarkup& markup) { return markup.item.annotation == trench; }));

    // Without the margin, the note is outside
    QCOMPARE(PDFRevisionChanges::findReviewMarkups(&document, items, { sheet }, 0.0).size(), size_t(2));

    const std::vector<QStringList> table = PDFRevisionChanges::createReviewTable(markups);
    QCOMPARE(table.size(), size_t(4));
    QCOMPARE(table[1][0], QString("E-101"));
}

void RevisionChangesTest::changeClouds()
{
    PDFDocument document = addLabels(createDrawing(1, QPointF(), false), { "E-101" });
    const QRectF square = getSquareRect(QPointF());
    document = addMarkers(document, 0, m_pole, { square.center() });

    PDFTakeoffBaseline baseline = PDFRevisionChanges::createBaseline(&document, "Before Rev 2");
    baseline.revision = "Rev 2.pdf";
    PDFRevisionChangedSheet sheet;
    sheet.page = getPage(document, 0);
    sheet.changedAreas = { square, QRectF(800, 100, 4, 4) };
    baseline.sheets.push_back(sheet);

    PDFDocumentBuilder builder(&document);
    QCOMPARE(PDFRevisionChanges::addChangeClouds(&builder, &document, baseline, "Alice"), 2);
    document = writeAndRead(builder.build());
    QCOMPARE(document.getCatalog()->getPage(0)->getAnnotations().size(), size_t(3));

    PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    int clouds = 0;
    for (const PDFMarkupsListItem& item : items)
    {
        if (item.kind == PDFMarkupKind::Cloud)
        {
            ++clouds;
            QCOMPARE(item.subject, PDFRevisionChanges::getCloudSubject());
            QVERIFY(item.contents.contains("Rev 2.pdf"));
            // Small changes get a cloud of a visible size
            QVERIFY(item.rectangle.width() >= 24.0);
        }
    }
    QCOMPARE(clouds, 2);

    // Clouds are not markups to review, the marker is
    const PDFRevisionReviewMarkups markups = PDFRevisionChanges::findReviewMarkups(&document, items, baseline.sheets);
    QCOMPARE(markups.size(), size_t(1));
    QCOMPARE(markups.front().item.kind, PDFMarkupKind::Count);

    // Clouds added again replace the clouds of the baseline, other clouds stay
    PDFTakeoffBaseline other = baseline;
    other.id = "other";
    other.sheets.front().changedAreas.resize(1);
    PDFDocumentBuilder againBuilder(&document);
    QCOMPARE(PDFRevisionChanges::addChangeClouds(&againBuilder, &document, baseline, "Alice"), 2);
    document = againBuilder.build();
    QCOMPARE(document.getCatalog()->getPage(0)->getAnnotations().size(), size_t(3));
    PDFDocumentBuilder otherBuilder(&document);
    QCOMPARE(PDFRevisionChanges::addChangeClouds(&otherBuilder, &document, other, "Alice"), 1);
    document = otherBuilder.build();
    QCOMPARE(document.getCatalog()->getPage(0)->getAnnotations().size(), size_t(4));

    PDFDocumentBuilder removeBuilder(&document);
    QCOMPARE(PDFRevisionChanges::removeChangeClouds(&removeBuilder, &document, baseline.id), 2);
    document = removeBuilder.build();
    QCOMPARE(document.getCatalog()->getPage(0)->getAnnotations().size(), size_t(2));
}

PDFEstimateLibrary RevisionChangesTest::createPriceLibrary()
{
    PDFEstimateLibrary library;
    PDFCostItem pole;
    pole.id = "pole";
    pole.name = "Pole";
    pole.unit = "ea";
    pole.unitCost = 1000.0;
    library.items.push_back(pole);
    PDFCostItem trenchItem;
    trenchItem.id = "trench";
    trenchItem.name = "Trench";
    trenchItem.unit = "ft";
    trenchItem.unitCost = 10.0;
    library.items.push_back(trenchItem);

    PDFAssembly poleAssembly;
    poleAssembly.id = "a-pole";
    poleAssembly.name = "Pole A";
    poleAssembly.basis = PDFAssemblyBasis::Count;
    poleAssembly.components.push_back(PDFAssemblyComponent{ "pole", 1.0 });
    library.assemblies.push_back(poleAssembly);
    PDFAssembly trenchAssembly;
    trenchAssembly.id = "a-trench";
    trenchAssembly.name = "Trench";
    trenchAssembly.basis = PDFAssemblyBasis::Length;
    trenchAssembly.unit = "ft";
    trenchAssembly.components.push_back(PDFAssemblyComponent{ "trench", 1.0 });
    library.assemblies.push_back(trenchAssembly);
    return library;
}

void RevisionChangesTest::pricing()
{
    const PDFEstimateLibrary library = createPriceLibrary();
    const PDFRevisionQuantities previous = { createQuantity("E-101", "Pole A", PDFMarkupKind::Count, 14),
                                             createQuantity("E-101", "Trench", PDFMarkupKind::Length, 100.0),
                                             createQuantity("E-101", "Box", PDFMarkupKind::Count, 2) };
    const PDFRevisionQuantities current = { createQuantity("E-101", "Pole A", PDFMarkupKind::Count, 16),
                                            createQuantity("E-101", "Trench", PDFMarkupKind::Length, 320.0),
                                            createQuantity("E-101", "Box", PDFMarkupKind::Count, 2) };

    PDFRevisionComparison comparison;
    comparison.totals = PDFRevisionChanges::compare(previous, current, false);
    PDFRevisionChanges::priceRows(comparison, previous, current, library);
    QVERIFY(comparison.priced);

    const PDFRevisionChangeRow* poleRow = findRow(comparison.totals, "Pole A");
    QCOMPARE(poleRow->previousCost, 14000.0);
    QCOMPARE(poleRow->currentCost, 16000.0);
    QCOMPARE(poleRow->getCostDifference(), 2000.0);
    QCOMPARE(findRow(comparison.totals, "Trench")->getCostDifference(), 2200.0);

    // No assembly, no price
    const PDFRevisionChangeRow* boxRow = findRow(comparison.totals, "Box");
    QVERIFY(!boxRow->isPriced());
    QCOMPARE(comparison.currentTotalCost - comparison.previousTotalCost, 4200.0);

    const std::vector<QStringList> table = PDFRevisionChanges::createTable(comparison.totals, false, true, false);
    QCOMPARE(table.front().size(), 10);
    QCOMPARE(table[1][0], QString("Box"));
    QVERIFY(table[1][9].isEmpty());
    QCOMPARE(table[2][0], QString("Pole A"));
    QVERIFY(!table[2][9].isEmpty());
}

void RevisionChangesTest::pricingOfSameLabels()
{
    // One label in two units and two takeoff items of the same label are different rows,
    // each of them has only its own cost
    const PDFEstimateLibrary library = createPriceLibrary();
    PDFRevisionQuantity metricTrench = createQuantity("E-102", "Trench", PDFMarkupKind::Length, 100.0);
    metricTrench.lengthUnit = "m";
    const PDFRevisionQuantities previous = { createQuantity("E-101", "Trench", PDFMarkupKind::Length, 100.0),
                                             createQuantity("E-101", "Pole A", PDFMarkupKind::Count, 2, "item-1") };
    const PDFRevisionQuantities current = { createQuantity("E-101", "Trench", PDFMarkupKind::Length, 100.0),
                                            metricTrench,
                                            createQuantity("E-101", "Pole A", PDFMarkupKind::Count, 2, "item-1"),
                                            createQuantity("E-101", "Pole A", PDFMarkupKind::Count, 3, "item-2") };

    PDFRevisionComparison comparison;
    comparison.totals = PDFRevisionChanges::compare(previous, current, false);
    PDFRevisionChanges::priceRows(comparison, previous, current, library);
    QCOMPARE(comparison.totals.size(), size_t(4));

    PDFReal previousCost = 0.0;
    PDFReal currentCost = 0.0;
    for (const PDFRevisionChangeRow& row : comparison.totals)
    {
        previousCost += std::isnan(row.previousCost) ? 0.0 : row.previousCost;
        currentCost += std::isnan(row.currentCost) ? 0.0 : row.currentCost;
        if (row.unit == "ft")
        {
            QCOMPARE(row.currentCost, 1000.0);
        }
        if (row.takeoffItemId == "item-1")
        {
            QCOMPARE(row.currentCost, 2000.0);
            QCOMPARE(row.getCostDifference(), 0.0);
        }
        if (row.takeoffItemId == "item-2")
        {
            QCOMPARE(row.currentCost, 3000.0);
        }
    }
    QVERIFY(qAbs(previousCost - comparison.previousTotalCost) < 0.01);
    QVERIFY(qAbs(currentCost - comparison.currentTotalCost) < 0.01);

    // Costs of a row, whose markups got the takeoff item after the baseline
    const PDFRevisionQuantities plain = { createQuantity("E-101", "Pole A", PDFMarkupKind::Count, 14) };
    const PDFRevisionQuantities assigned = { createQuantity("E-101", "Pole A", PDFMarkupKind::Count, 16, "item-1") };
    comparison.totals = PDFRevisionChanges::compare(plain, assigned, false);
    PDFRevisionChanges::priceRows(comparison, plain, assigned, library);
    QCOMPARE(comparison.totals.size(), size_t(1));
    QCOMPARE(comparison.totals.front().previousCost, 14000.0);
    QCOMPARE(comparison.totals.front().currentCost, 16000.0);
}

void RevisionChangesTest::pricingByMarkups()
{
    // Assembly with components calculated by formulas: concrete of the base is a property
    // of the takeoff item, the couplings of a run are rounded up for each run
    PDFTakeoffItem pole = createItem("Pole B", PDFTakeoffItemKind::Count);
    pole.properties = { PDFTakeoffProperty{ "Concrete", "0.5", "CY" } };

    PDFEstimateLibrary library;
    library.items = { PDFCostItem{ "pole", "Pole", PDFCostCategory::Material, "ea", 1000.0 },
                      PDFCostItem{ "concrete", "Concrete", PDFCostCategory::Material, "CY", 200.0 },
                      PDFCostItem{ "coupling", "Coupling", PDFCostCategory::Material, "ea", 10.0 } };
    PDFAssembly poleAssembly{ "a-pole", "Pole B", PDFAssemblyBasis::Count, QString(), { { "pole", 1.0 }, { "concrete", 1.0 } } };
    poleAssembly.components[1].formula = "[Concrete]";
    PDFAssembly conduitAssembly{ "a-conduit", "Conduit", PDFAssemblyBasis::Length, "ft", { { "coupling", 1.0 } } };
    conduitAssembly.components[0].formula = "Ceil(Qty / 10)";
    library.assemblies = { poleAssembly, conduitAssembly };

    // Baseline: two poles and a run of 12 ft
    PDFDocument document = addLabels(createDrawing(1, QPointF(), false), { "E-101" });
    document = addMarkers(document, 0, pole, { QPointF(100, 100), QPointF(200, 100) });
    {
        PDFDocumentBuilder builder(&document);
        addLength(builder, getPage(document, 0), QPointF(100, 500), 12.0 * 72.0, "Conduit");
        document = builder.build();
    }
    const PDFEstimate baselineEstimate = PDFEstimator::calculate(library, PDFMarkupsList::collect(&document));
    QCOMPARE(baselineEstimate.formulaErrorCount, 0);
    QCOMPARE(baselineEstimate.unpricedCount, 0);
    QVERIFY(qAbs(baselineEstimate.total - (2 * 1100.0 + 2 * 10.0)) < 1e-6);
    const PDFTakeoffBaseline baseline = PDFRevisionChanges::createBaseline(&document, "Bid set");

    // Now: three poles and one more run of 12 ft (2 + 2 couplings, not Ceil(24 / 10) = 3)
    document = addMarkers(document, 0, pole, { QPointF(300, 100) });
    {
        PDFDocumentBuilder builder(&document);
        addLength(builder, getPage(document, 0), QPointF(100, 600), 12.0 * 72.0, "Conduit");
        document = builder.build();
    }
    const PDFEstimate estimate = PDFEstimator::calculate(library, PDFMarkupsList::collect(&document));
    QCOMPARE(estimate.formulaErrorCount, 0);
    QVERIFY(qAbs(estimate.total - (3 * 1100.0 + 4 * 10.0)) < 1e-6);

    // The costs of the comparison are the costs of the estimate
    auto verifyComparison = [&](const PDFRevisionComparison& comparison)
    {
        QVERIFY(comparison.priced);
        QVERIFY2(qAbs(comparison.currentTotalCost - estimate.total) < 1e-6, qPrintable(QString::number(comparison.currentTotalCost)));
        QVERIFY2(qAbs(comparison.previousTotalCost - baselineEstimate.total) < 1e-6, qPrintable(QString::number(comparison.previousTotalCost)));
        const PDFRevisionChangeRow* poleRow = findRow(comparison.totals, "Pole B");
        QVERIFY(poleRow && poleRow->isPriced());
        QVERIFY(qAbs(poleRow->previousCost - 2200.0) < 1e-6);
        QVERIFY(qAbs(poleRow->currentCost - 3300.0) < 1e-6);
        const PDFRevisionChangeRow* conduitRow = findRow(comparison.totals, "Conduit");
        QVERIFY(conduitRow && conduitRow->isPriced());
        QVERIFY(qAbs(conduitRow->previousCost - 20.0) < 1e-6);
        QVERIFY(qAbs(conduitRow->currentCost - 40.0) < 1e-6);
    };
    verifyComparison(PDFRevisionChanges::compare(&document, baseline, &library));
    if (QTest::currentTestFailed())
    {
        return;
    }

    // The baseline keeps the values, by which its markups are priced, in the document
    bool ok = false;
    const PDFTakeoffBaseline copy = PDFTakeoffBaseline::fromJson(baseline.toJson(), &ok);
    QVERIFY(ok);
    QCOMPARE(copy.quantities.size(), baseline.quantities.size());
    QCOMPARE(copy.quantities.front().markups.size(), size_t(2));
    QCOMPARE(copy.quantities.front().markups.front().takeoffProperties, pole.properties);
    verifyComparison(PDFRevisionChanges::compare(&document, copy, &library));
    if (QTest::currentTestFailed())
    {
        return;
    }
    {
        PDFDocumentBuilder builder(&document);
        PDFRevisionChanges::addBaseline(&builder, baseline);
        const PDFDocument stored = writeAndRead(builder.build());
        const PDFTakeoffBaselines baselines = PDFRevisionChanges::getBaselines(&stored);
        QCOMPARE(baselines.size(), size_t(1));
        verifyComparison(PDFRevisionChanges::compare(&stored, baselines.front(), &library));
        if (QTest::currentTestFailed())
        {
            return;
        }
    }

    // A baseline of an older version has only the totals of its rows, which are priced without the markups
    PDFTakeoffBaseline oldBaseline = baseline;
    for (PDFRevisionQuantity& quantity : oldBaseline.quantities)
    {
        quantity.markups.clear();
    }
    const PDFRevisionComparison oldComparison = PDFRevisionChanges::compare(&document, oldBaseline, &library);
    QVERIFY(qAbs(oldComparison.currentTotalCost - estimate.total) < 1e-6);
    QVERIFY(qAbs(findRow(oldComparison.totals, "Conduit")->previousCost - 20.0) < 1e-6);

    // A cost, which went down, is a number in the CSV file (not a text protected against formulas)
    PDFRevisionComparison decrease;
    decrease.totals = PDFRevisionChanges::compare(PDFRevisionChanges::getQuantities(&document, PDFMarkupsList::collect(&document)), baseline.quantities, false);
    PDFRevisionChanges::priceRows(decrease, PDFRevisionChanges::getQuantities(&document, PDFMarkupsList::collect(&document)), baseline.quantities, library);
    const QString costChange = PDFEstimator::formatCurrency(-1100.0);
    QVERIFY(qAbs(findRow(decrease.totals, "Pole B")->getCostDifference() + 1100.0) < 1e-6);
    const QString csv = PDFRevisionChanges::createCsv(decrease);
    QVERIFY2(csv.contains(costChange), qPrintable(csv));
    if (costChange.startsWith(QChar('-')))
    {
        QVERIFY2(!csv.contains("'-"), qPrintable(csv));
    }
}

void RevisionChangesTest::reports()
{
    PDFRevisionComparison comparison;
    comparison.baselineName = "Before Rev 3";
    comparison.baselineDate = QDateTime::currentDateTime();
    comparison.revision = "Rev 3.pdf";
    comparison.changedSheetCount = 2;
    comparison.changedAreaCount = 1;
    const PDFRevisionQuantities previous = { createQuantity("E-101", "Pole A", PDFMarkupKind::Count, 14),
                                             createQuantity("E-101", "=Trench", PDFMarkupKind::Length, 100.0),
                                             createQuantity("E-101", "Paving", PDFMarkupKind::Area, 50.0) };
    const PDFRevisionQuantities current = { createQuantity("E-101", "Pole A", PDFMarkupKind::Count, 16),
                                            createQuantity("E-101", "=Trench", PDFMarkupKind::Length, 320.0),
                                            createQuantity("E-101", "Paving", PDFMarkupKind::Area, 50.0) };
    comparison.totals = PDFRevisionChanges::compare(previous, current, false);
    comparison.sheets = PDFRevisionChanges::compare(previous, current, true);
    PDFRevisionReviewMarkup markup;
    markup.item.sheet = "E-101";
    markup.item.kind = PDFMarkupKind::Count;
    markup.item.subject = "Pole A";
    markup.item.contents = "Moved?";
    comparison.reviewMarkups.push_back(markup);

    // CSV: formulas are escaped, changes are plain numbers
    const QString csv = PDFRevisionChanges::createCsv(comparison);
    QVERIFY(csv.contains("Before Rev 3"));
    QVERIFY(csv.contains("Pole A,Count,ea,14,16,2,Changed"));
    QVERIFY(csv.contains("E-101,'=Trench,Length,ft,100,320,220,Changed"));
    QVERIFY(csv.contains("'=Trench"));
    QVERIFY(csv.contains("Moved?"));

    // Excel: three sheets, the change is a formula
    const PDFXlsxWorkbook workbook = PDFRevisionChanges::createWorkbook(comparison, "Plans.pdf");
    QCOMPARE(workbook.getSheets().size(), size_t(3));
    QCOMPARE(workbook.getSheets()[0].name, QString("Change Summary"));
    bool hasFormula = false;
    for (const PDFXlsxWorkbook::Row& row : workbook.getSheets()[0].rows)
    {
        for (const PDFXlsxWorkbook::Cell& cell : row)
        {
            if (cell.type == PDFXlsxWorkbook::Cell::Type::Formula)
            {
                hasFormula = true;
                QVERIFY(cell.text.contains("-"));
            }
        }
    }
    QVERIFY(hasFormula);
    QVERIFY(!workbook.create().isEmpty());

    // PDF report
    const QString fileName = m_directory.filePath("change-order.pdf");
    QString errorMessage;
    QVERIFY2(PDFRevisionChanges::writePdfReport(fileName, "Plans.pdf", comparison, &errorMessage), qPrintable(errorMessage));
    PDFDocumentReader reader(nullptr, [](bool*) { return QString(); }, true, false);
    const PDFDocument report = reader.readFromFile(fileName);
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);
    QVERIFY(report.getCatalog()->getPageCount() >= 1);

    QVERIFY(!PDFRevisionChanges::writePdfReport(m_directory.filePath("missing/dir/report.pdf"), "Plans.pdf", comparison, &errorMessage));
    QVERIFY(!errorMessage.isEmpty());
}

void RevisionChangesTest::otherFile()
{
    // Earlier takeoff in another file, the current plans have an added square on E-101
    PDFDocument previous = addLabels(createDrawing(2, QPointF(), false), { "E-101", "E-102" });
    previous = addMarkers(previous, 0, m_pole, { QPointF(100, 100) });
    PDFDocument current = addLabels(createDrawing(2, QPointF(), true), { "E-102", "E-101" });
    current = addMarkers(current, 1, m_pole, { QPointF(100, 100), getSquareRect(QPointF()).center() });

    const PDFTakeoffBaseline baseline = PDFRevisionChanges::createBaseline(&previous, &current, "Bid.pdf", true);
    QCOMPARE(baseline.name, QString("Bid.pdf"));
    QCOMPARE(baseline.quantities.size(), size_t(1));
    QCOMPARE(baseline.sheets.size(), size_t(2));

    // Sheets are paired by their names: E-101 is the second page of the current plans,
    // but the square is drawn on the first page, so both sheets changed
    int changedAreas = 0;
    for (const PDFRevisionChangedSheet& sheet : baseline.sheets)
    {
        changedAreas += int(sheet.changedAreas.size());
        QVERIFY(sheet.page == getPage(current, 0) || sheet.page == getPage(current, 1));
    }
    QCOMPARE(changedAreas, 1);

    const PDFRevisionComparison comparison = PDFRevisionChanges::compare(&current, baseline, nullptr);
    QCOMPARE(comparison.totals.size(), size_t(1));
    QCOMPARE(comparison.totals.front().getDifference(), 1.0);

    // Without the comparison of the drawings
    const PDFTakeoffBaseline quantitiesOnly = PDFRevisionChanges::createBaseline(&previous, &current, "Bid.pdf", false);
    QVERIFY(quantitiesOnly.sheets.empty());

    // Sheets of AutoCAD named by the drawing file and the layout: the drawing of the
    // revision has another date in its name, the sheets are compared under the new names
    for (const bool findChangedAreas : { true, false })
    {
        PDFDocument previousCad = addLabels(createDrawing(1, QPointF(), false), { "[1] Site Lighting 2025-7-21-Layout1" });
        previousCad = addMarkers(previousCad, 0, m_pole, { QPointF(100, 100) });
        PDFDocument currentCad = addLabels(createDrawing(1, QPointF(), true), { "[1] Site Lighting 2025-9-3-Layout1" });
        currentCad = addMarkers(currentCad, 0, m_pole, { QPointF(100, 100), getSquareRect(QPointF()).center() });

        const PDFTakeoffBaseline cadBaseline = PDFRevisionChanges::createBaseline(&previousCad, &currentCad, "Bid.pdf", findChangedAreas);
        QCOMPARE(cadBaseline.sheets.size(), size_t(findChangedAreas ? 1 : 0));
        const PDFRevisionComparison cadComparison = PDFRevisionChanges::compare(&currentCad, cadBaseline, nullptr);
        QCOMPARE(cadComparison.sheets.size(), size_t(1));
        QCOMPARE(cadComparison.sheets.front().sheet, QString("Site Lighting 2025-9-3-Layout1"));
        QCOMPARE(cadComparison.sheets.front().status, PDFRevisionChangeRow::Status::Changed);
        QCOMPARE(cadComparison.sheets.front().getDifference(), 1.0);
    }
}

void RevisionChangesTest::dialog()
{
    PDFDocument document = addLabels(createDrawing(1, QPointF(), false), { "E-101" });
    document = addMarkers(document, 0, m_pole, { QPointF(100, 100), QPointF(200, 100) });
    auto current = std::make_shared<PDFDocument>(document);

    pdfviewer::PDFRevisionChangesDialog dialog(nullptr, "Plans.pdf", nullptr);
    connect(&dialog, &pdfviewer::PDFRevisionChangesDialog::documentModified, &dialog, [&](PDFModifiedDocument modified)
    {
        current = std::make_shared<PDFDocument>(*modified.getDocument());
        dialog.setDocument(current.get());
    });
    dialog.setEstimateLibrary(PDFEstimateLibrary());
    dialog.setDocument(current.get());
    dialog.show();

    // No takeoff recorded yet
    QVERIFY(!dialog.getSelectedBaseline());
    QVERIFY(!child<QPushButton>(&dialog, "exportButton")->isEnabled());
    QVERIFY(!child<QPushButton>(&dialog, "removeButton")->isEnabled());
    QVERIFY(child<QLabel>(&dialog, "summaryLabel")->text().contains("Replace Sheets"));

    // Recorded takeoff is selected
    dialog.recordBaseline("Bid set");
    QCOMPARE(dialog.getBaselines().size(), size_t(1));
    QVERIFY(dialog.getSelectedBaseline());
    QCOMPARE(dialog.getSelectedBaseline()->name, QString("Bid set"));
    QCOMPARE(dialog.getComparison().getChangedCount(), 0);
    QVERIFY(child<QPushButton>(&dialog, "removeButton")->isEnabled());
    QVERIFY(!child<QPushButton>(&dialog, "cloudsButton")->isEnabled());

    // A marker more: the table shows the change
    current = std::make_shared<PDFDocument>(addMarkers(*current, 0, m_pole, { QPointF(300, 100) }));
    dialog.setDocument(current.get());
    QCOMPARE(dialog.getComparison().getChangedCount(), 1);
    QTableWidget* totalsTable = child<QTableWidget>(&dialog, "totalsTable");
    QCOMPARE(totalsTable->rowCount(), 1);
    QCOMPARE(totalsTable->item(0, 0)->text(), QString("Pole A"));
    QCOMPARE(totalsTable->item(0, 3)->text(), QString("2"));
    QCOMPARE(totalsTable->item(0, 4)->text(), QString("3"));
    QCOMPARE(totalsTable->item(0, 5)->text(), QString("+1"));
    QVERIFY(child<QLabel>(&dialog, "summaryLabel")->text().contains("1 of 1 items changed"));

    // Only the changed items
    dialog.recordBaseline("Second");
    QCOMPARE(dialog.getBaselines().size(), size_t(2));
    QCOMPARE(dialog.getSelectedBaseline()->name, QString("Second"));
    QCOMPARE(totalsTable->rowCount(), 1);
    child<QCheckBox>(&dialog, "changedOnlyCheckBox")->setChecked(true);
    QCOMPARE(totalsTable->rowCount(), 0);
    QVERIFY(dialog.selectBaseline(dialog.getBaselines().front().id));
    QCOMPARE(totalsTable->rowCount(), 1);
    child<QCheckBox>(&dialog, "changedOnlyCheckBox")->setChecked(false);

    // Exports
    QString errorMessage;
    for (const QString& name : { QString("report.pdf"), QString("report.xlsx"), QString("report.csv") })
    {
        const QString fileName = m_directory.filePath(name);
        QVERIFY2(dialog.exportFile(fileName, &errorMessage), qPrintable(errorMessage));
        QVERIFY(QFileInfo(fileName).size() > 0);
    }

    // Comparison with another file
    PDFDocument other = addLabels(createDrawing(1, QPointF(), true), { "E-101" });
    other = addMarkers(other, 0, m_pole, { QPointF(100, 100) });
    const QString otherFileName = writeDocument(m_directory.filePath("bid.pdf"), other);
    QVERIFY(!otherFileName.isEmpty());
    QSignalSpy finishedSpy(&dialog, &pdfviewer::PDFRevisionChangesDialog::comparisonFinished);
    QVERIFY(dialog.compareWithFile(otherFileName));
    QVERIFY(dialog.isRunning());
    QVERIFY(finishedSpy.wait(30000));
    QVERIFY(!dialog.isRunning());
    QCOMPARE(dialog.getSelectedBaseline()->name, QString("bid.pdf"));
    QCOMPARE(dialog.getComparison().totals.front().previousQuantity, 1.0);
    QCOMPARE(dialog.getComparison().totals.front().currentQuantity, 3.0);
    QCOMPARE(dialog.getComparison().changedAreaCount, 1);
    QVERIFY(!child<QPushButton>(&dialog, "removeButton")->isEnabled());
    QVERIFY(child<QPushButton>(&dialog, "cloudsButton")->isEnabled());
    QVERIFY(!dialog.compareWithFile(m_directory.filePath("missing.pdf")));
    QVERIFY(!dialog.getErrorMessage().isEmpty());

    // Clouds of the changed areas
    QCOMPARE(dialog.addChangeClouds(), 1);
    QCOMPARE(current->getCatalog()->getPage(0)->getAnnotations().size(), size_t(4));

    // Removal of a stored takeoff
    QVERIFY(dialog.selectBaseline(dialog.getBaselines().back().id));
    dialog.removeSelectedBaseline();
    QCOMPARE(dialog.getBaselines().size(), size_t(1));
}

void RevisionChangesTest::ribbonAction()
{
    QSettings().clear();
    const QPointF shift(36.0, 18.0);
    PDFDocument document = addLabels(createDrawing(1, QPointF(), false), { "E-101" });
    document = addMarkers(document, 0, m_pole, { QPointF(100, 100) });
    const PDFDocument revision = addLabels(createDrawing(1, shift, true), { "E-101" });

    PDFSheetReplaceSettings settings;
    settings.revisionName = "Rev 2.pdf";
    PDFSheetReplace sheetReplace(&document, &revision, settings);
    const PDFSheetReplaceResult result = sheetReplace.replace(PDFSheetReplace::createPairs(&document, &revision));
    QVERIFY(result.isSuccess());
    const PDFDocument updated = addMarkers(*result.document, 0, m_pole, { getSquareRect(shift).center() });
    const QString fileName = writeDocument(m_directory.filePath("replaced.pdf"), updated);
    QVERIFY(!fileName.isEmpty());

    m_window = std::make_unique<pdfviewer::PDFEditorMainWindow>();
    m_window->resize(1400, 900);
    m_window->show();
    QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));

    QAction* action = m_window->findChild<QAction*>("actionRevisionChanges");
    QVERIFY(action);
    QVERIFY(!action->isEnabled());
    QVERIFY(!action->icon().isNull());

    pdfviewer::PDFRibbonGroup* compareGroup = m_window->getRibbon()->getPage("comment")->findGroup("compare");
    QVERIFY(compareGroup);
    bool isInGroup = false;
    for (pdfviewer::PDFRibbonButton* button : compareGroup->findChildren<pdfviewer::PDFRibbonButton*>())
    {
        isInGroup = isInGroup || button->getAction() == action;
    }
    QVERIFY(isInGroup);

    pdfviewer::PDFProgramController* controller = m_window->getProgramController();
    controller->openDocument(fileName);
    QTRY_VERIFY_WITH_TIMEOUT(controller->getDocument() != nullptr, 10000);
    QVERIFY(action->isEnabled());

    action->trigger();
    pdfviewer::PDFRevisionChangesDialog* dialog = m_window->findChild<pdfviewer::PDFRevisionChangesDialog*>();
    QVERIFY(dialog);
    QVERIFY(dialog->isVisible());
    QVERIFY(dialog->getSelectedBaseline());
    QCOMPARE(dialog->getComparison().totals.front().getDifference(), 1.0);
    QCOMPARE(dialog->getComparison().reviewMarkups.size(), size_t(1));
    QCOMPARE(child<QTableWidget>(dialog, "reviewTable")->rowCount(), 1);

    // The second trigger shows the same dialog
    action->trigger();
    QCOMPARE(m_window->findChildren<pdfviewer::PDFRevisionChangesDialog*>().size(), qsizetype(1));

    // Markup to review is shown and selected in the view, the view zooms to its place
    pdf::PDFDrawWidgetProxy* proxy = controller->getPdfWidget()->getDrawWidgetProxy();
    proxy->zoom(proxy->getZoomHint(pdf::PDFDrawWidgetProxy::ZoomHint::Fit));
    const pdf::PDFReal fitZoom = proxy->getZoom();
    dialog->showReviewMarkup(0);
    QVERIFY2(proxy->getZoom() > 1.5 * fitZoom, qPrintable(QString("%1 %2").arg(fitZoom).arg(proxy->getZoom())));

    // Clouds go through the undo stack of the window and the dialog follows the document
    QCOMPARE(dialog->addChangeClouds(), 1);
    QTRY_COMPARE_WITH_TIMEOUT(controller->getDocument()->getCatalog()->getPage(0)->getAnnotations().size(), size_t(3), 5000);
    QAction* undoAction = m_window->findChild<QAction*>("actionUndo");
    QVERIFY(undoAction);
    QTRY_VERIFY_WITH_TIMEOUT(undoAction->isEnabled(), 10000);
    undoAction->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(controller->getDocument()->getCatalog()->getPage(0)->getAnnotations().size(), size_t(2), 5000);
    QCOMPARE(dialog->getComparison().reviewMarkups.size(), size_t(1));

    dialog->close();
    QTRY_VERIFY(m_window->findChildren<pdfviewer::PDFRevisionChangesDialog*>().isEmpty());
}

void RevisionChangesTest::screenshot()
{
    // Picture of the dialog for the documentation, PDF4QT_REVISION_CHANGES_SCREENSHOT=<file.png>
    const QString screenshotFileName = qEnvironmentVariable("PDF4QT_REVISION_CHANGES_SCREENSHOT");
    if (screenshotFileName.isEmpty())
    {
        QSKIP("PDF4QT_REVISION_CHANGES_SCREENSHOT is not set");
    }

    const QPointF shift(36.0, 18.0);
    const PDFTakeoffItem trench = createItem("Trench 24 in", PDFTakeoffItemKind::Length);
    const PDFTakeoffItem handhole = createItem("Handhole", PDFTakeoffItemKind::Count);
    PDFDocument document = addLabels(createDrawing(3, QPointF(), false), { "E-101", "E-102", "E-103" });
    document = addMarkers(document, 0, m_pole, { QPointF(100, 100), QPointF(200, 100), QPointF(300, 100), QPointF(400, 100) });
    document = addMarkers(document, 1, m_pole, { QPointF(100, 100), QPointF(200, 100), QPointF(300, 100) });
    document = addMarkers(document, 2, handhole, { QPointF(100, 100), QPointF(200, 100) });
    PDFDocumentBuilder builder(&document);
    // One point is 1 ft
    addLength(builder, getPage(document, 0), QPointF(100, 600), 300.0, "Trench 24 in", 1.0);
    addLength(builder, getPage(document, 1), QPointF(100, 600), 200.0, "Trench 24 in", 1.0);
    document = builder.build();
    const PDFDocument revision = addLabels(createDrawing(3, shift, true), { "E-101", "E-102", "E-103" });

    PDFSheetReplaceSettings settings;
    settings.revisionName = "Site Lighting Rev 3.pdf";
    PDFSheetReplace sheetReplace(&document, &revision, settings);
    const PDFSheetReplaceResult result = sheetReplace.replace(PDFSheetReplace::createPairs(&document, &revision));
    QVERIFY(result.isSuccess());

    // Takeoff updated on the new sheets
    const QRectF square = getSquareRect(shift);
    PDFDocument updated = addMarkers(*result.document, 0, m_pole, { square.center(), QPointF(square.right() - 8, square.top() + 8) });
    updated = addMarkers(updated, 2, handhole, { QPointF(300, 100) });
    PDFDocumentBuilder updateBuilder(&updated);
    addLength(updateBuilder, getPage(updated, 0), QPointF(square.left(), square.center().y()), 220.0, "Trench 24 in", 1.0);
    updated = updateBuilder.build();

    PDFEstimateLibrary library;
    library.items = { PDFCostItem{ "pole", "Pole 25 ft with base", PDFCostCategory::Material, "ea", 3850.0 },
                      PDFCostItem{ "trench", "Trench 24 in", PDFCostCategory::Subcontract, "ft", 14.5 },
                      PDFCostItem{ "hh", "Handhole 13x24", PDFCostCategory::Material, "ea", 420.0 } };
    PDFAssembly poleAssembly{ "a-pole", "Pole A", PDFAssemblyBasis::Count, QString(), { PDFAssemblyComponent{ "pole", 1.0 } }, QString() };
    PDFAssembly trenchAssembly{ "a-trench", "Trench 24 in", PDFAssemblyBasis::Length, "ft", { PDFAssemblyComponent{ "trench", 1.0 } }, QString() };
    PDFAssembly handholeAssembly{ "a-hh", "Handhole", PDFAssemblyBasis::Count, QString(), { PDFAssemblyComponent{ "hh", 1.0 } }, QString() };
    library.assemblies = { poleAssembly, trenchAssembly, handholeAssembly };

    pdfviewer::PDFRevisionChangesDialog dialog(nullptr, "Site Lighting.pdf", nullptr);
    dialog.setEstimateLibrary(library);
    dialog.setDocument(&updated);
    dialog.resize(1000, 520);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QVERIFY(dialog.grab().save(screenshotFileName));

    const QString reportFileName = qEnvironmentVariable("PDF4QT_REVISION_CHANGES_REPORT");
    if (!reportFileName.isEmpty())
    {
        QString errorMessage;
        QVERIFY(dialog.exportFile(reportFileName, &errorMessage));
    }
}

QTEST_MAIN(RevisionChangesTest)

#include "tst_revisionchangestest.moc"
