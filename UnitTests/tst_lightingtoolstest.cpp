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


#include "countlegend.h"
#include "fixtureschedule.h"
#include "fixtureschedulecheck.h"
#include "fixturetag.h"
#include "footcandlestats.h"
#include "lightingcodecheck.h"
#include "fixturecountassistant.h"
#include "lightingdialogs.h"
#include "lightingshapetool.h"
#include "lightingtable.h"
#include "lightingtext.h"
#include "lightingtools.h"
#include "submittalpackagedialog.h"
#include "wiretakeoff.h"

#include "pdfannotation.h"
#include "pdfcms.h"
#include "pdfconstants.h"
#include "pdfdocumentbuilder.h"
#include "pdfmarkupslist.h"
#include "pdfannotationmanipulator.h"
#include "pdftakeoffitems.h"
#include "pdftakeoffruns.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdffont.h"
#include "pdfoptionalcontent.h"
#include "pdfprogress.h"
#include "pdfrenderer.h"
#include "pdftextlayoutgenerator.h"
#include "pdfwidgettool.h"

#include "pdfspaces.h"
#include "pdfmeasure.h"

#include <QtTest>
#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>

#include <array>
#include <cmath>
#include <limits>
#include <functional>

using namespace pdf;
using namespace pdfplugin;

class LightingToolsTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void tableSize();
    void tableRotations();
    void tableContentStream();
    void tableAnnotationIsDrawn();
    void tableOnRotatedPageIsUpright();
    void tableScanAndUpdate();
    void tableSavedAndReopened();

    void legendTable();
    void legendsFollowTheCount();

    void parseFootcandleValues();
    void footcandleStatistics();
    void footcandleValuesFromText();
    void assistantTools();
    void footcandleValuesOfRotatedText();
    void footcandleTable();

    void codeCheckCriteria();
    void codeCheckSummaryTable();
    void codeCheckSummaryTableFromText();
    void codeCheckTable();

    void scheduleTable();
    void scheduleTypes();
    void scheduleWithoutHeader();
    void scheduleCheckColumnsAndKeys();
    void scheduleCheckCompare();
    void scheduleCheckWithoutCount();

    void wireScale();
    void wireRunsAndTotals();
    void wireTakeoffTable();
    void wireScaleOfTheDrawing();
    void takeoffTablesFollowTheRuns();

    void tablePositionNextToArea();

    void shapeToolArea();
    void shapeToolPolygonAndPolyline();
    void shapeToolPoint();

    void placeLegendByClick();
    void footcandleToolPlacesTable();
    void codeCheckToolReadsTable();
    void codeCheckToolOfCalculationPoints();
    void scheduleToolCreatesTypes();
    void scheduleToolOpensSubmittalPackage();
    void scheduleCheckTool();
    void wireRunToolCreatesRun();
    void wireRunToolDropsOfSharedFixture();
    void spaceToolCreatesSpace();

    void footcandleDialog();
    void codeCheckDialog();
    void codeCheckRealDocument();
    void scheduleDialog();
    void scheduleCheckRealDocument();
    void wireRunDialog();
    void wireTakeoffDialog();

private:
    /// Creates a PDF file with a single page with the given content stream,
    /// the font /F1 is Helvetica
    static QByteArray createPdf(const QByteArray& content, QSizeF size = QSizeF(1224, 792), int rotate = 0, const QByteArray& extraPageEntries = QByteArray());
    static PDFDocument readPdf(const QByteArray& data);
    static QByteArray write(const PDFDocument& document);
    static PDFTextLayout createTextLayout(const PDFDocument& document, PDFInteger pageIndex);
    static QImage renderPage(const PDFDocument& document, PDFInteger pageIndex);
    static PDFDocument modify(const PDFDocument& document, const std::function<void(PDFDocumentBuilder*)>& function);
    static FixtureType type(const QString& name, FixtureMarkerShape shape, QColor color, const QString& description = QString());
    static QString contents(const PDFDocument& document, PDFObjectReference annotation);
    static QPolygonF rect(qreal x, qreal y, qreal width, qreal height);

    /// Accepts the next modal dialog by the given function (called from a timer)
    static void handleNextDialog(const std::function<void(QDialog*)>& function);

    QTemporaryDir m_settingsDirectory;
};

/// Widget with the lighting tools and a document. Modified documents emitted
/// by the tools are applied the same way as the application does it.
struct LightingFixture
{
    PDFDocumentPointer document;
    PDFCMSManager cms{ nullptr };
    PDFProgress progress{ nullptr };
    PDFWidget widget{ &cms, RendererEngine::QPainter, nullptr };
    std::array<QAction, 10> actions;
    PDFToolManager tools{ widget.getDrawWidgetProxy(),
        { &actions[0], &actions[1], &actions[2], &actions[3], &actions[4], &actions[5],
          &actions[6], &actions[7], &actions[8], &actions[9] }, nullptr, &widget };
    LightingTools lighting{ nullptr };
    FixtureTypes types;
    FixtureTypes importedTypes;
    int modificationCount = 0;

    explicit LightingFixture(PDFDocument initialDocument) :
        document(new PDFDocument(std::move(initialDocument)))
    {
        widget.resize(800, 800);
        widget.getDrawWidget()->getWidget()->resize(800, 800);
        widget.setToolManager(&tools);
        widget.getDrawWidgetProxy()->setProgress(&progress);
        lighting.initialize(&widget, nullptr);
        lighting.setTypesProvider([this]() { return types; });
        apply(PDFModifiedDocument(document, nullptr));

        QObject::connect(&tools, &PDFToolManager::documentModified, &tools, [this](PDFModifiedDocument modified)
        {
            ++modificationCount;
            document = modified;
            apply(PDFModifiedDocument(document, nullptr, modified.getFlags()));
        });
        QObject::connect(&lighting, &LightingTools::typesImported, &lighting, [this](const FixtureTypes& imported) { importedTypes = imported; });
    }

    ~LightingFixture()
    {
        tools.setActiveTool(nullptr);
        lighting.setDocument(nullptr);
        tools.setDocument(PDFModifiedDocument());
        widget.setDocument(PDFModifiedDocument(), {});
        widget.setToolManager(nullptr);
    }

    void apply(PDFModifiedDocument modified)
    {
        widget.setDocument(modified, {});
        tools.setDocument(modified);
        lighting.setDocument(modified);
    }

    QAction* action(const char* name) const
    {
        for (QAction* item : lighting.getActions())
        {
            if (item->objectName() == QLatin1String(name))
            {
                return item;
            }
        }
        return nullptr;
    }

    LightingShapeTool* activeTool() const
    {
        return qobject_cast<LightingShapeTool*>(tools.getActiveTool());
    }

    QPoint device(const QPointF& pagePoint) const
    {
        const PDFWidgetSnapshot snapshot = widget.getDrawWidgetProxy()->getSnapshot();
        const QTransform matrix = snapshot.items.empty() ? QTransform() : snapshot.items.front().pageToDeviceMatrix;
        return matrix.map(pagePoint).toPoint();
    }

    void mouse(PDFWidgetTool* tool, QEvent::Type type, QPoint position, Qt::MouseButton button = Qt::LeftButton)
    {
        const Qt::MouseButtons buttons = (type == QEvent::MouseButtonRelease) ? Qt::NoButton : Qt::MouseButtons(button);
        QMouseEvent event(type, position, widget.mapToGlobal(position), type == QEvent::MouseMove ? Qt::NoButton : button, buttons, Qt::NoModifier);
        event.ignore();
        switch (type)
        {
            case QEvent::MouseButtonPress:
                tool->mousePressEvent(&widget, &event);
                break;
            case QEvent::MouseButtonRelease:
                tool->mouseReleaseEvent(&widget, &event);
                break;
            case QEvent::MouseButtonDblClick:
                tool->mouseDoubleClickEvent(&widget, &event);
                break;
            default:
                tool->mouseMoveEvent(&widget, &event);
                break;
        }
    }

    void click(PDFWidgetTool* tool, const QPointF& pagePoint)
    {
        const QPoint position = device(pagePoint);
        mouse(tool, QEvent::MouseMove, position, Qt::NoButton);
        mouse(tool, QEvent::MouseButtonPress, position);
        mouse(tool, QEvent::MouseButtonRelease, position);
    }

    void drag(PDFWidgetTool* tool, const QPointF& from, const QPointF& to)
    {
        mouse(tool, QEvent::MouseButtonPress, device(from));
        mouse(tool, QEvent::MouseMove, device((from + to) * 0.5), Qt::LeftButton);
        mouse(tool, QEvent::MouseMove, device(to), Qt::LeftButton);
        mouse(tool, QEvent::MouseButtonRelease, device(to));
    }

    void key(PDFWidgetTool* tool, int key)
    {
        QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier);
        event.ignore();
        tool->keyPressEvent(&widget, &event);
    }
};

void LightingToolsTest::initTestCase()
{
    QVERIFY(m_settingsDirectory.isValid());
    QCoreApplication::setOrganizationName("PDF4QT-Tests");
    QCoreApplication::setApplicationName("LightingTools");
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDirectory.path());

    // Wire runs use the run item of the takeoff library of the user, which starts empty
    QFile::remove(PDFTakeoffItemLibrary::getDefaultFileName());
}

QByteArray LightingToolsTest::createPdf(const QByteArray& content, QSizeF size, int rotate, const QByteArray& extraPageEntries)
{
    std::vector<QByteArray> objects;
    objects.push_back("<< /Type /Catalog /Pages 2 0 R >>");
    objects.push_back("<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
    objects.push_back("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + QByteArray::number(size.width()) + " " + QByteArray::number(size.height()) + "]"
                      " /Rotate " + QByteArray::number(rotate) + " /Resources << /Font << /F1 5 0 R >> >> /Contents 4 0 R " + extraPageEntries + " >>");
    objects.push_back("<< /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "\nendstream");
    objects.push_back("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>");

    QByteArray data = "%PDF-1.7\n";
    std::vector<qsizetype> offsets;
    for (size_t i = 0; i < objects.size(); ++i)
    {
        offsets.push_back(data.size());
        data += QByteArray::number(qulonglong(i + 1)) + " 0 obj\n" + objects[i] + "\nendobj\n";
    }

    const qsizetype xrefOffset = data.size();
    data += "xref\n0 " + QByteArray::number(qulonglong(objects.size() + 1)) + "\n0000000000 65535 f \n";
    for (qsizetype offset : offsets)
    {
        data += QByteArray::number(qlonglong(offset)).rightJustified(10, '0') + " 00000 n \n";
    }
    data += "trailer\n<< /Size " + QByteArray::number(qulonglong(objects.size() + 1)) + " /Root 1 0 R >>\nstartxref\n" + QByteArray::number(qlonglong(xrefOffset)) + "\n%%EOF\n";
    return data;
}

PDFDocument LightingToolsTest::readPdf(const QByteArray& data)
{
    PDFDocumentReader reader(nullptr, nullptr, false, false);
    PDFDocument document = reader.readFromBuffer(data);
    if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
    {
        qWarning() << "PDF not read:" << reader.getErrorMessage();
    }
    return document;
}

QByteArray LightingToolsTest::write(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    PDFDocumentWriter writer(nullptr);
    writer.write(&buffer, &document);
    buffer.close();
    return buffer.data();
}

PDFTextLayout LightingToolsTest::createTextLayout(const PDFDocument& document, PDFInteger pageIndex)
{
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    PDFOptionalContentActivity optionalContentActivity(&document, OCUsage::View, nullptr);
    fontCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &optionalContentActivity));
    iccProfileCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &optionalContentActivity));
    PDFCMSManager cmsManager(nullptr);
    cmsManager.setDocument(&document);
    PDFCMSPointer cms = cmsManager.getCurrentCMS();

    PDFTextLayoutGenerator generator(PDFRenderer::getDefaultFeatures(), document.getCatalog()->getPage(pageIndex), &document, &fontCache, &iccProfileCache,
                                     cms.data(), &optionalContentActivity, QTransform(), PDFMeshQualitySettings());
    generator.processContents();
    return generator.createTextLayout();
}

QImage LightingToolsTest::renderPage(const PDFDocument& document, PDFInteger pageIndex)
{
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    PDFOptionalContentActivity optionalContentActivity(&document, OCUsage::View, nullptr);
    fontCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &optionalContentActivity));
    iccProfileCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &optionalContentActivity));
    PDFCMSManager cmsManager(nullptr);
    cmsManager.setDocument(&document);
    PDFCMSPointer cms = cmsManager.getCurrentCMS();
    PDFRenderer renderer(&document, &fontCache, &iccProfileCache, cms.data(), &optionalContentActivity, PDFRenderer::getDefaultFeatures(), PDFMeshQualitySettings());

    const PDFPage* page = document.getCatalog()->getPage(pageIndex);
    const QSize size = page->getRotatedMediaBox().size().toSize();
    QImage image(size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);

    QPainter painter(&image);
    renderer.render(&painter, QRectF(QPointF(0, 0), size), pageIndex);

    // The tables are annotations, they are drawn by the annotation manager
    PDFAnnotationManager annotationManager(&fontCache, &iccProfileCache, &cmsManager, &optionalContentActivity, PDFMeshQualitySettings(),
                                           PDFRenderer::getDefaultFeatures(), PDFAnnotationManager::Target::View, nullptr);
    annotationManager.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &optionalContentActivity));
    PDFTextLayoutGetter layoutGetter(nullptr, pageIndex);
    QList<PDFRenderError> errors;
    const QTransform matrix = PDFRenderer::createPagePointToDevicePointMatrix(page, QRectF(QPointF(0, 0), size));
    annotationManager.drawPage(&painter, pageIndex, nullptr, layoutGetter, matrix, PDFColorConvertor(), errors);
    painter.end();
    return image;
}

PDFDocument LightingToolsTest::modify(const PDFDocument& document, const std::function<void(PDFDocumentBuilder*)>& function)
{
    PDFDocumentModifier modifier(&document);
    function(modifier.getBuilder());
    modifier.markAnnotationsChanged();
    if (!modifier.finalize())
    {
        return document;
    }
    return *modifier.getDocument();
}

FixtureType LightingToolsTest::type(const QString& name, FixtureMarkerShape shape, QColor color, const QString& description)
{
    FixtureType result;
    result.name = name;
    result.shape = shape;
    result.color = color;
    result.description = description;
    return result;
}

QString LightingToolsTest::contents(const PDFDocument& document, PDFObjectReference annotation)
{
    PDFDocumentDataLoaderDecorator loader(&document);
    const PDFDictionary* dictionary = document.getDictionaryFromObject(document.getObjectByReference(annotation));
    return dictionary ? loader.readTextStringFromDictionary(dictionary, "Contents", QString()) : QString();
}

QPolygonF LightingToolsTest::rect(qreal x, qreal y, qreal width, qreal height)
{
    return QPolygonF(QRectF(x, y, width, height)).mid(0, 4);
}

void LightingToolsTest::handleNextDialog(const std::function<void(QDialog*)>& function)
{
    QTimer::singleShot(0, [function]()
    {
        QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog)
        {
            // The dialog is not shown yet
            handleNextDialog(function);
            return;
        }
        function(dialog);
    });
}

void LightingToolsTest::tableSize()
{
    LightingTable table;
    QCOMPARE(table.getColumnCount(), 0);

    // Empty table has a minimal size
    QSizeF size = LightingTableWriter::getTableSize(table, 10.0);
    QVERIFY(size.width() > 0.0 && size.height() > 0.0);

    LightingTableRow header;
    header.bold = true;
    header.cells << "Type" << "Description" << "Qty";
    LightingTableRow row;
    row.cells << "A1" << "2x4 LED troffer" << "12";
    table.rows = { header, row };
    QCOMPARE(table.getColumnCount(), 3);

    const QSizeF withoutTitle = LightingTableWriter::getTableSize(table, 10.0);
    QCOMPARE(withoutTitle.height(), 2 * 16.0);

    table.title = "FIXTURE COUNT";
    const QSizeF withTitle = LightingTableWriter::getTableSize(table, 10.0);
    QCOMPARE(withTitle.height(), 3 * 16.0);
    QCOMPARE(withTitle.width(), withoutTitle.width());

    // A long title widens the table
    table.title = "FIXTURE COUNT OF A VERY LONG SHEET NAME THAT IS WIDER THAN ALL COLUMNS";
    QVERIFY(LightingTableWriter::getTableSize(table, 10.0).width() > withoutTitle.width());

    // Symbol column adds a column, the size grows with the font
    table.title.clear();
    table.hasSymbolColumn = true;
    QCOMPARE(LightingTableWriter::getTableSize(table, 10.0).width(), withoutTitle.width() + 16.0);
    QCOMPARE(LightingTableWriter::getTableSize(table, 20.0).height(), 2 * 32.0);

    // Font size follows the size of the sheet
    QCOMPARE(LightingTableWriter::getDefaultFontSize(QSizeF(612, 792)), 8.0);
    QCOMPARE(LightingTableWriter::getDefaultFontSize(QSizeF(2592, 1728)), 12.0);
    QCOMPARE(LightingTableWriter::getDefaultFontSize(QSizeF(100000, 100000)), 24.0);
}

void LightingToolsTest::tableRotations()
{
    const QSizeF size(100, 40);
    const QPointF topLeft(500, 300);

    for (PageRotation rotation : { PageRotation::None, PageRotation::Rotate90, PageRotation::Rotate180, PageRotation::Rotate270 })
    {
        const QRectF annotationRect = LightingTableWriter::getAnnotationRect(topLeft, size, rotation);
        QCOMPARE(LightingTableWriter::getTopLeft(annotationRect, rotation), topLeft);

        // The rectangle is the box of the table rotated with the page
        const bool isQuarterTurn = rotation == PageRotation::Rotate90 || rotation == PageRotation::Rotate270;
        QCOMPARE(annotationRect.size(), isQuarterTurn ? size.transposed() : size);

        // The matrix maps the upright top left corner onto the corner of the rectangle
        const QTransform matrix = LightingTableWriter::getRotationMatrix(rotation);
        const QRectF box = matrix.mapRect(QRectF(QPointF(0, 0), size));
        QCOMPARE(matrix.map(QPointF(0, size.height())) - box.topLeft() + annotationRect.topLeft(), topLeft);
    }

    // Without rotation the table hangs down from the top left corner (y axis points up)
    QCOMPARE(LightingTableWriter::getAnnotationRect(topLeft, size, PageRotation::None), QRectF(500, 260, 100, 40));

    // Page displayed rotated by 90 degrees clockwise: the reading direction is up the page
    const QTransform matrix = LightingTableWriter::getRotationMatrix(PageRotation::Rotate90);
    QCOMPARE(matrix.map(QPointF(1, 0)), QPointF(0, 1));
    QCOMPARE(matrix.map(QPointF(0, 1)), QPointF(-1, 0));
}

void LightingToolsTest::tableContentStream()
{
    LightingTable table;
    table.title = "TITLE (1)";
    table.hasSymbolColumn = true;
    LightingTableRow header;
    header.bold = true;
    header.cells << "Type" << "Qty";
    LightingTableRow row1;
    row1.cells << "A1" << "12";
    row1.symbol = type("A1", FixtureMarkerShape::Circle, Qt::red);
    LightingTableRow row2;
    row2.cells << QString::fromUtf8("B\xE2\x80\x94\xE6\xBC\xA2") << "3";
    row2.symbol = type("B2", FixtureMarkerShape::Triangle, Qt::blue);
    table.rows = { header, row1, row2 };

    const QByteArray stream = LightingTableWriter::createContentStream(table, 10.0);
    QVERIFY(stream.startsWith("q\n"));
    QVERIFY(stream.endsWith("Q\n"));
    QVERIFY(stream.contains("/PDF4QT_HelvB 10 Tf"));
    QVERIFY(stream.contains("/PDF4QT_Helv 10 Tf"));

    // Texts are hex strings in WinAnsiEncoding (parentheses need no escaping,
    // characters outside of the encoding are replaced)
    QVERIFY(stream.contains("<" + QByteArray("TITLE (1)").toHex() + "> Tj"));
    QVERIFY(stream.contains("<" + QByteArray("A1").toHex() + "> Tj"));
    QVERIFY(stream.contains("<42973f> Tj"));

    // Circle by Bezier curves, triangle by lines, the interior is lighter than the outline
    QVERIFY(stream.contains(" c\n"));
    QVERIFY(stream.contains("1 0 0 RG"));
    QVERIFY(stream.contains("0 0 1 RG"));
    QVERIFY(stream.contains("1 0.65 0.65 rg"));

    QCOMPARE(LightingTableWriter::getText(table), QString("TITLE (1)\nType\tQty\nA1\t12\n") + row2.cells.join('\t'));
}

void LightingToolsTest::tableAnnotationIsDrawn()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 400, 300));
    builder.build();

    LightingTable table;
    table.title = "CALCULATION SUMMARY";
    LightingTableRow row;
    row.cells << "Avg" << "2.5";
    table.rows = { row };

    const PDFObjectReference annotation = LightingTableWriter::createTable(&builder, page, PageRotation::None, QPointF(50, 250), table,
                                                                           LightingTableKind::FootcandleStats, LightingLegendScope::Sheet, 12.0);
    QVERIFY(annotation.isValid());
    const PDFDocument document = builder.build();

    const PDFDictionary* dictionary = document.getDictionaryFromObject(document.getObjectByReference(annotation));
    QVERIFY(dictionary);
    PDFDocumentDataLoaderDecorator loader(&document);
    QCOMPARE(loader.readNameFromDictionary(dictionary, "Subtype"), QByteArray("Stamp"));
    QCOMPARE(loader.readNameFromDictionary(dictionary, LightingTableWriter::TABLE_KIND_KEY), QByteArray("FootcandleStats"));
    QCOMPARE(loader.readIntegerFromDictionary(dictionary, "F", 0), PDFInteger(4));
    QCOMPARE(contents(document, annotation), QString("CALCULATION SUMMARY\nAvg\t2.5"));

    const QSizeF size = LightingTableWriter::getTableSize(table, 12.0);
    const QRectF annotationRect = loader.readRectangle(dictionary->get("Rect"), QRectF()).normalized();
    QCOMPARE(annotationRect, QRectF(50, 250 - size.height(), size.width(), size.height()));

    // The table is drawn: dark frame and text inside of the rectangle, nothing outside
    const QImage image = renderPage(document, 0);
    const QRect deviceRect(qRound(annotationRect.left()), qRound(300 - annotationRect.bottom()), qRound(annotationRect.width()), qRound(annotationRect.height()));
    int darkInside = 0;
    int darkOutside = 0;
    for (int y = 0; y < image.height(); ++y)
    {
        for (int x = 0; x < image.width(); ++x)
        {
            if (qGray(image.pixel(x, y)) < 128)
            {
                (deviceRect.adjusted(-2, -2, 2, 2).contains(x, y) ? darkInside : darkOutside) += 1;
            }
        }
    }
    QVERIFY(darkInside > 100);
    QCOMPARE(darkOutside, 0);

    // Header row of the title is gray
    const QRgb titleBackground = image.pixel(deviceRect.right() - 3, deviceRect.top() + 4);
    QVERIFY(qGray(titleBackground) > 180 && qGray(titleBackground) < 240);
}

void LightingToolsTest::tableOnRotatedPageIsUpright()
{
    // Page displayed rotated by 90 degrees: the long side of the table must be horizontal on the screen
    PDFDocument document = readPdf(createPdf(QByteArray(), QSizeF(300, 500), 90));
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));

    LightingTable table;
    LightingTableRow row;
    row.cells << "A LONG TEXT OF THE TABLE";
    table.rows = { row };
    const QSizeF size = LightingTableWriter::getTableSize(table, 10.0);
    QVERIFY(size.width() > 3 * size.height());

    PDFObjectReference annotation;
    document = modify(document, [&](PDFDocumentBuilder* builder)
    {
        const PDFPage* page = document.getCatalog()->getPage(0);
        annotation = LightingTableWriter::createTable(builder, page->getPageReference(), page->getPageRotation(), QPointF(100, 100), table,
                                                      LightingTableKind::WireTakeoff, LightingLegendScope::Sheet, 10.0);
    });

    const QImage image = renderPage(document, 0);
    QCOMPARE(image.size(), QSize(500, 300));

    QRect darkBox;
    for (int y = 0; y < image.height(); ++y)
    {
        for (int x = 0; x < image.width(); ++x)
        {
            if (qGray(image.pixel(x, y)) < 128)
            {
                darkBox = darkBox.united(QRect(x, y, 1, 1));
            }
        }
    }

    QVERIFY(!darkBox.isEmpty());
    QVERIFY(darkBox.width() > 3 * darkBox.height());

    // The upright top left corner is at the picked point: the page point (100, 100)
    // is displayed at (100, 100) of the image rotated by 90 degrees
    QVERIFY(qAbs(darkBox.left() - 100) <= 2);
    QVERIFY(qAbs(darkBox.top() - 100) <= 2);
}

void LightingToolsTest::tableScanAndUpdate()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page1 = builder.appendPage(QRectF(0, 0, 612, 792));
    const PDFObjectReference page2 = builder.appendPage(QRectF(0, 0, 612, 792));
    builder.build();

    LightingTable small;
    LightingTableRow row;
    row.cells << "A" << "1";
    small.rows = { row };

    const PDFObjectReference legend = LightingTableWriter::createTable(&builder, page1, PageRotation::None, QPointF(10, 700), small,
                                                                       LightingTableKind::Legend, LightingLegendScope::Document, 9.0);
    const PDFObjectReference takeoff = LightingTableWriter::createTable(&builder, page2, PageRotation::None, QPointF(20, 600), small,
                                                                        LightingTableKind::WireTakeoff, LightingLegendScope::Sheet, 9.0);
    builder.createAnnotationSquare(page1, QRectF(100, 100, 50, 50), 1.0, Qt::red, Qt::red, "author", "subject", "contents");
    PDFDocument document = builder.build();

    QVERIFY(LightingTableWriter::scan(nullptr).empty());
    const LightingTableAnnotations all = LightingTableWriter::scan(&document);
    QCOMPARE(all.size(), size_t(2));
    QCOMPARE(all[0].annotation, legend);
    QCOMPARE(all[0].pageIndex, PDFInteger(0));
    QCOMPARE(all[0].kind, LightingTableKind::Legend);
    QCOMPARE(all[0].scope, LightingLegendScope::Document);
    QCOMPARE(all[0].fontSize, 9.0);
    QCOMPARE(all[1].annotation, takeoff);
    QCOMPARE(all[1].pageIndex, PDFInteger(1));
    QCOMPARE(all[1].kind, LightingTableKind::WireTakeoff);

    const LightingTableAnnotations legends = LightingTableWriter::scan(&document, LightingTableKind::Legend);
    QCOMPARE(legends.size(), size_t(1));
    QVERIFY(LightingTableWriter::scan(&document, LightingTableKind::FootcandleStats).empty());

    // The table was moved by the user, the update keeps its new top left corner
    document = modify(document, [&](PDFDocumentBuilder* modifyBuilder)
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Rect");
        factory << legends.front().rect.translated(100, -50);
        factory.endDictionaryItem();
        factory.endDictionary();
        modifyBuilder->mergeTo(legend, factory.takeObject());
    });

    LightingTable larger = small;
    larger.title = "NEW TITLE";
    LightingTableRow row2;
    row2.cells << "B" << "22";
    larger.rows.push_back(row2);

    const LightingTableAnnotation moved = LightingTableWriter::scan(&document, LightingTableKind::Legend).front();
    document = modify(document, [&](PDFDocumentBuilder* modifyBuilder)
    {
        QVERIFY(LightingTableWriter::updateTable(modifyBuilder, &document, moved, larger));

        LightingTableAnnotation invalid = moved;
        invalid.pageIndex = 7;
        QVERIFY(!LightingTableWriter::updateTable(modifyBuilder, &document, invalid, larger));
    });

    const LightingTableAnnotation updated = LightingTableWriter::scan(&document, LightingTableKind::Legend).front();
    QCOMPARE(updated.annotation, legend);
    QCOMPARE(updated.scope, LightingLegendScope::Document);
    QCOMPARE(updated.fontSize, 9.0);
    QCOMPARE(LightingTableWriter::getTopLeft(updated.rect, PageRotation::None), QPointF(110, 650));
    QCOMPARE(updated.rect.size(), LightingTableWriter::getTableSize(larger, 9.0));
    QCOMPARE(contents(document, legend), QString("NEW TITLE\nA\t1\nB\t22"));

    // Kinds have persistent keys
    for (LightingTableKind kind : { LightingTableKind::Legend, LightingTableKind::FootcandleStats, LightingTableKind::WireTakeoff })
    {
        QCOMPARE(LightingTableWriter::getKindFromKey(LightingTableWriter::getKindKey(kind)), kind);
    }
    QCOMPARE(LightingTableWriter::getKindFromKey("Unknown"), LightingTableKind::Invalid);
    QVERIFY(LightingTableWriter::getKindKey(LightingTableKind::Invalid).isEmpty());
}

void LightingToolsTest::tableSavedAndReopened()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 612, 792));
    builder.build();

    LightingTable table;
    table.title = "FIXTURE COUNT";
    table.hasSymbolColumn = true;
    LightingTableRow row;
    row.cells << "A1" << "5";
    row.symbol = type("A1", FixtureMarkerShape::Square, Qt::red);
    table.rows = { row };
    LightingTableWriter::createTable(&builder, page, PageRotation::None, QPointF(10, 700), table, LightingTableKind::Legend, LightingLegendScope::Sheet, 8.0);

    const PDFDocument reopened = readPdf(write(builder.build()));
    const LightingTableAnnotations tables = LightingTableWriter::scan(&reopened);
    QCOMPARE(tables.size(), size_t(1));
    QCOMPARE(tables.front().kind, LightingTableKind::Legend);
    QCOMPARE(tables.front().scope, LightingLegendScope::Sheet);
    QCOMPARE(contents(reopened, tables.front().annotation), QString("FIXTURE COUNT\nA1\t5"));

    // The appearance survives the round trip: red symbol is drawn
    const QImage image = renderPage(reopened, 0);
    bool hasRed = false;
    for (int y = 792 - 700; y < 792 - 700 + 40 && !hasRed; ++y)
    {
        for (int x = 10; x < 40; ++x)
        {
            const QColor color = image.pixelColor(x, y);
            if (color.red() > 200 && color.green() < 80 && color.blue() < 80)
            {
                hasRed = true;
                break;
            }
        }
    }
    QVERIFY(hasRed);
}

void LightingToolsTest::legendTable()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page1 = builder.appendPage(QRectF(0, 0, 2592, 1728));
    const PDFObjectReference page2 = builder.appendPage(QRectF(0, 0, 2592, 1728));
    builder.build();

    const FixtureType a1 = type("A1", FixtureMarkerShape::Circle, Qt::red, "Area light");
    const FixtureType b2 = type("B2", FixtureMarkerShape::Square, Qt::blue, "Wall pack");
    const FixtureType c3 = type("C3", FixtureMarkerShape::Diamond, Qt::green, "Bollard");
    for (int i = 0; i < 4; ++i)
    {
        FixtureCountEditor::createMarker(&builder, page1, QPointF(100 + 40 * i, 100), 12.0, a1);
    }
    FixtureCountEditor::createMarker(&builder, page2, QPointF(100, 300), 12.0, a1);
    FixtureCountEditor::createMarker(&builder, page2, QPointF(200, 300), 12.0, b2);
    const PDFDocument document = builder.build();
    const FixtureCountData data = FixtureCountData::scan(&document);

    // Types of the count in their order, the type without fixtures (C3) is left out;
    // the remembered color of a type differs, the symbol of the document is used
    FixtureType rememberedB2 = b2;
    rememberedB2.color = Qt::yellow;
    rememberedB2.description.clear();
    const LightingTable sheetLegend = CountLegend::createTable({ c3, rememberedB2, a1 }, data, LightingLegendScope::Sheet, 1, "E-102 Site Plan");
    QVERIFY(sheetLegend.hasSymbolColumn);
    QCOMPARE(sheetLegend.title, QString("FIXTURE COUNT - E-102 SITE PLAN"));
    QCOMPARE(sheetLegend.rows.size(), size_t(4));
    QVERIFY(sheetLegend.rows[0].bold);
    QCOMPARE(sheetLegend.rows[0].cells, (QStringList{ "Type", "Description", "Qty" }));
    QCOMPARE(sheetLegend.rows[1].cells, (QStringList{ "B2", "Wall pack", "1" }));
    QCOMPARE(sheetLegend.rows[1].symbol.color, QColor(Qt::blue));
    QCOMPARE(sheetLegend.rows[1].symbol.shape, FixtureMarkerShape::Square);
    QCOMPARE(sheetLegend.rows[2].cells, (QStringList{ "A1", "Area light", "1" }));
    QCOMPARE(sheetLegend.rows[3].cells, (QStringList{ "Total", "", "2" }));
    QVERIFY(sheetLegend.rows[3].bold);
    QVERIFY(!sheetLegend.rows[3].symbol.isValid());

    // Whole set, types of the document missing in the list are appended
    const LightingTable setLegend = CountLegend::createTable({ b2 }, data, LightingLegendScope::Document, 0, "E-101");
    QCOMPARE(setLegend.title, QString("FIXTURE COUNT - ALL SHEETS"));
    QCOMPARE(setLegend.rows.size(), size_t(4));
    QCOMPARE(setLegend.rows[1].cells, (QStringList{ "B2", "Wall pack", "1" }));
    QCOMPARE(setLegend.rows[2].cells, (QStringList{ "A1", "Area light", "5" }));
    QCOMPARE(setLegend.rows[3].cells, (QStringList{ "Total", "", "6" }));

    // Sheet without fixtures, sheet without a name
    const LightingTable empty = CountLegend::createTable({ a1 }, FixtureCountData(), LightingLegendScope::Sheet, 0, QString());
    QCOMPARE(empty.title, QString("FIXTURE COUNT"));
    QCOMPARE(empty.rows.size(), size_t(2));
    QCOMPARE(empty.rows[1].cells, (QStringList{ "Total", "", "0" }));
}

void LightingToolsTest::legendsFollowTheCount()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page1 = builder.appendPage(QRectF(0, 0, 2592, 1728));
    const PDFObjectReference page2 = builder.appendPage(QRectF(0, 0, 2592, 1728));
    builder.build();

    const FixtureType a1 = type("A1", FixtureMarkerShape::Circle, Qt::red, "Area light");
    FixtureCountEditor::createMarker(&builder, page1, QPointF(100, 100), 12.0, a1);
    PDFDocument document = builder.build();

    // Legends: whole set on the first sheet, the second sheet on the second sheet
    document = modify(document, [&](PDFDocumentBuilder* modifyBuilder)
    {
        const FixtureCountData data = FixtureCountData::scan(&document);
        LightingTableWriter::createTable(modifyBuilder, page1, PageRotation::None, QPointF(2000, 1700),
                                         CountLegend::createTable({ a1 }, data, LightingLegendScope::Document, 0, "Page 1"),
                                         LightingTableKind::Legend, LightingLegendScope::Document, 12.0);
        LightingTableWriter::createTable(modifyBuilder, page2, PageRotation::None, QPointF(2000, 1700),
                                         CountLegend::createTable({ a1 }, data, LightingLegendScope::Sheet, 1, "Page 2"),
                                         LightingTableKind::Legend, LightingLegendScope::Sheet, 12.0);
    });

    LightingTableAnnotations legends = LightingTableWriter::scan(&document, LightingTableKind::Legend);
    QCOMPARE(legends.size(), size_t(2));
    QCOMPARE(contents(document, legends[0].annotation), QString("FIXTURE COUNT - ALL SHEETS\nType\tDescription\tQty\nA1\tArea light\t1\nTotal\t\t1"));
    QCOMPARE(contents(document, legends[1].annotation), QString("FIXTURE COUNT - PAGE 2\nType\tDescription\tQty\nTotal\t\t0"));

    // Fixtures are counted on the second sheet, the legends are rewritten in the same modification
    const FixtureType b2 = type("B2", FixtureMarkerShape::Triangle, Qt::blue, "Wall pack");
    int updated = 0;
    document = modify(document, [&](PDFDocumentBuilder* modifyBuilder)
    {
        FixtureCountEditor::createMarker(modifyBuilder, page2, QPointF(300, 300), 12.0, a1);
        FixtureCountEditor::createMarker(modifyBuilder, page2, QPointF(400, 300), 12.0, b2);
        FixtureCountEditor::createMarker(modifyBuilder, page2, QPointF(500, 300), 12.0, b2);
        updated = LightingTools::updateTables(modifyBuilder, { a1, b2 }, WireTakeoffSettings());
    });

    QCOMPARE(updated, 2);
    legends = LightingTableWriter::scan(&document, LightingTableKind::Legend);
    QCOMPARE(contents(document, legends[0].annotation), QString("FIXTURE COUNT - ALL SHEETS\nType\tDescription\tQty\nA1\tArea light\t2\nB2\tWall pack\t2\nTotal\t\t4"));
    QCOMPARE(contents(document, legends[1].annotation), QString("FIXTURE COUNT - PAGE 2\nType\tDescription\tQty\nA1\tArea light\t1\nB2\tWall pack\t2\nTotal\t\t3"));

    // The legend grew by the new rows, its top left corner stays
    QCOMPARE(LightingTableWriter::getTopLeft(legends[1].rect, PageRotation::None), QPointF(2000, 1700));

    // The legend function of the count legend does the same
    document = modify(document, [&](PDFDocumentBuilder* modifyBuilder)
    {
        FixtureCountEditor::removeMarker(modifyBuilder, &document, FixtureCountData::scan(&document).getMarkersOfType("B2").front());
        QCOMPARE(CountLegend::updateLegends(modifyBuilder, { a1, b2 }), 2);
    });
    legends = LightingTableWriter::scan(&document, LightingTableKind::Legend);
    QCOMPARE(contents(document, legends[1].annotation), QString("FIXTURE COUNT - PAGE 2\nType\tDescription\tQty\nA1\tArea light\t1\nB2\tWall pack\t1\nTotal\t\t2"));

    // Tables showing the same text are not written again (each count click updates them),
    // a changed table replaces its appearance stream in the same object (no unused streams)
    auto getAppearance = [&document](PDFObjectReference annotation)
    {
        const PDFDictionary* dictionary = document.getDictionaryFromObject(document.getObjectByReference(annotation));
        const PDFDictionary* appearance = document.getDictionaryFromObject(dictionary->get("AP"));
        return appearance->get("N").getReference();
    };
    const PDFObjectReference appearanceBefore = getAppearance(legends[1].annotation);
    document = modify(document, [&](PDFDocumentBuilder* modifyBuilder)
    {
        QCOMPARE(LightingTools::updateTables(modifyBuilder, { a1, b2 }, WireTakeoffSettings()), 0);
    });
    document = modify(document, [&](PDFDocumentBuilder* modifyBuilder)
    {
        FixtureCountEditor::createMarker(modifyBuilder, page2, QPointF(600, 300), 12.0, b2);
        QCOMPARE(LightingTools::updateTables(modifyBuilder, { a1, b2 }, WireTakeoffSettings()), 2);
    });
    legends = LightingTableWriter::scan(&document, LightingTableKind::Legend);
    QCOMPARE(contents(document, legends[1].annotation), QString("FIXTURE COUNT - PAGE 2\nType\tDescription\tQty\nA1\tArea light\t1\nB2\tWall pack\t2\nTotal\t\t3"));
    QCOMPARE(getAppearance(legends[1].annotation), appearanceBefore);

    // A legend copied to the other sheet shares the appearance stream only until it is written
    PDFObjectReference copy;
    document = modify(document, [&](PDFDocumentBuilder* modifyBuilder)
    {
        copy = PDFAnnotationManipulator::copyAnnotation(modifyBuilder, legends[1].annotation, page1);
    });
    QCOMPARE(getAppearance(copy), appearanceBefore);
    document = modify(document, [&](PDFDocumentBuilder* modifyBuilder)
    {
        LightingTools::updateTables(modifyBuilder, { a1, b2 }, WireTakeoffSettings());
    });
    QCOMPARE(contents(document, copy), QString("FIXTURE COUNT - PAGE 1\nType\tDescription\tQty\nA1\tArea light\t1\nTotal\t\t1"));
    QCOMPARE(getAppearance(legends[1].annotation), appearanceBefore);
    QVERIFY(getAppearance(copy) != appearanceBefore);

    // Document without tables is not changed
    PDFDocumentBuilder emptyBuilder;
    emptyBuilder.appendPage(QRectF(0, 0, 100, 100));
    QCOMPARE(LightingTools::updateTables(&emptyBuilder, { a1 }, WireTakeoffSettings()), 0);
    QCOMPARE(CountLegend::updateLegends(&emptyBuilder, { a1 }), 0);
}

void LightingToolsTest::parseFootcandleValues()
{
    PDFReal value = -1.0;
    int decimals = -1;

    QVERIFY(FootcandleGrid::parseValue("2.4", &value, &decimals));
    QCOMPARE(value, 2.4);
    QCOMPARE(decimals, 1);
    QVERIFY(FootcandleGrid::parseValue("+0.65", &value, &decimals));
    QCOMPARE(value, 0.65);
    QCOMPARE(decimals, 2);
    QVERIFY(FootcandleGrid::parseValue(".5", &value, &decimals));
    QCOMPARE(value, 0.5);
    QCOMPARE(decimals, 1);
    QVERIFY(FootcandleGrid::parseValue("12", &value, &decimals));
    QCOMPARE(value, 12.0);
    QCOMPARE(decimals, 0);
    QVERIFY(FootcandleGrid::parseValue("0.0", &value, &decimals));
    QCOMPARE(value, 0.0);
    QVERIFY(FootcandleGrid::parseValue(" 3. ", &value, &decimals));
    QCOMPARE(value, 3.0);
    QVERIFY(FootcandleGrid::parseValue("7", nullptr, nullptr));

    // Labels, mounting heights, fixture tags, negative values are not calculation points
    for (const char* text : { "", "A1", "25'", "MH=25", "-1.0", "1.2.3", "1,5", "fc", "+", ".", "2.4fc", "1e5" })
    {
        QVERIFY2(!FootcandleGrid::parseValue(text, &value, &decimals), text);
    }
}

void LightingToolsTest::footcandleStatistics()
{
    auto values = [](std::initializer_list<std::pair<PDFReal, int>> list)
    {
        FootcandleValues result;
        for (const auto& item : list)
        {
            result.push_back(FootcandleValue{ item.first, QPointF(), item.second });
        }
        return result;
    };

    FootcandleStatistics statistics = FootcandleStatistics::compute(values({ { 1.0, 1 }, { 2.0, 1 }, { 3.0, 1 }, { 6.0, 1 } }), false);
    QVERIFY(statistics.isValid());
    QVERIFY(statistics.hasRatios());
    QCOMPARE(statistics.count, 4);
    QCOMPARE(statistics.average, 3.0);
    QCOMPARE(statistics.maximum, 6.0);
    QCOMPARE(statistics.minimum, 1.0);
    QCOMPARE(statistics.getAverageToMinimum(), 3.0);
    QCOMPARE(statistics.getMaximumToMinimum(), 6.0);
    QCOMPARE(statistics.decimals, 1);

    // Zero minimum: the ratios are not defined, unless the zeros are left out
    const FootcandleValues withZeros = values({ { 0.0, 1 }, { 0.5, 2 }, { 1.5, 2 } });
    statistics = FootcandleStatistics::compute(withZeros, false);
    QCOMPARE(statistics.count, 3);
    QCOMPARE(statistics.minimum, 0.0);
    QVERIFY(!statistics.hasRatios());
    QCOMPARE(statistics.getAverageToMinimum(), 0.0);
    QCOMPARE(statistics.decimals, 2);

    statistics = FootcandleStatistics::compute(withZeros, true);
    QCOMPARE(statistics.count, 2);
    QCOMPARE(statistics.average, 1.0);
    QCOMPARE(statistics.minimum, 0.5);
    QCOMPARE(statistics.getMaximumToMinimum(), 3.0);

    // Whole numbers are displayed with one decimal, more than two decimals with two
    QCOMPARE(FootcandleStatistics::compute(values({ { 4.0, 0 } }), false).decimals, 1);
    QCOMPARE(FootcandleStatistics::compute(values({ { 4.125, 3 } }), false).decimals, 2);

    // Nothing to compute
    QVERIFY(!FootcandleStatistics::compute(FootcandleValues(), false).isValid());
    QVERIFY(!FootcandleStatistics::compute(values({ { 0.0, 1 } }), true).isValid());
    QVERIFY(!FootcandleStatistics().hasRatios());

    QCOMPARE(FootcandleGrid::formatRatio(3.24, true), QString("3.2:1"));
    QCOMPARE(FootcandleGrid::formatRatio(3.26, true), QString("3.3:1"));
    QCOMPARE(FootcandleGrid::formatRatio(10.0, true), QString("10.0:1"));
    QCOMPARE(FootcandleGrid::formatRatio(3.0, false), QString("N/A"));
    QCOMPARE(FootcandleGrid::formatRatio(std::numeric_limits<PDFReal>::infinity(), true), QString("N/A"));
}

void LightingToolsTest::assistantTools()
{
    // Tools of the AI assistant: calculation points, a statistics table and the code check
    QByteArray content;
    content += "BT /F1 8 Tf 100 500 Td (0.5   1.2   2.4   3.6) Tj ET\n";
    content += "BT /F1 8 Tf 100 480 Td (0.0) Tj ET\n";
    content += "BT /F1 8 Tf 130 480 Td (1.1) Tj ET\n";
    content += "BT /F1 10 Tf 600 400 Td (Calculation Summary) Tj ET\n";
    content += "BT /F1 8 Tf 600 385 Td (Label) Tj ET\n";
    content += "BT /F1 8 Tf 720 385 Td (Avg) Tj ET\n";
    content += "BT /F1 8 Tf 760 385 Td (Max) Tj ET\n";
    content += "BT /F1 8 Tf 800 385 Td (Min) Tj ET\n";
    content += "BT /F1 8 Tf 600 372 Td (Parking Lot) Tj ET\n";
    content += "BT /F1 8 Tf 720 372 Td (2.16) Tj ET\n";
    content += "BT /F1 8 Tf 760 372 Td (5.9) Tj ET\n";
    content += "BT /F1 8 Tf 800 372 Td (0.3) Tj ET\n";
    const PDFDocument document = readPdf(createPdf(content));
    pdf::PDFAssistantToolContext context(&document, "photometric.pdf");

    pdf::PDFAssistantTools tools = FixtureCountAssistantTools::createTools();
    QStringList names;
    for (const pdf::PDFAssistantTool& tool : tools)
    {
        names << tool.name;
        QVERIFY(!tool.mainThread);
        QCOMPARE(tool.inputSchema.value("type").toString(), QString("object"));
    }
    QCOMPARE(names, QStringList({ "get_fixture_counts", "read_calculation_points", "read_table", "check_lighting_code" }));

    // Region of the grid in the fractions of the displayed page (1224 x 792 points)
    const QRectF gridRect = context.toView(0, QRectF(90, 470, 150, 45));
    pdf::PDFAssistantToolResult result = FixtureCountAssistantTools::readCalculationPoints(context, QJsonObject{ { "page", 1 },
        { "region", QJsonArray{ gridRect.left(), gridRect.top(), gridRect.right(), gridRect.bottom() } } });
    QVERIFY2(!result.error, qPrintable(result.text));
    QVERIFY2(result.text.contains("Values found: 6, used: 5 (zeros left out)"), qPrintable(result.text));
    QVERIFY(result.text.contains("Maximum: 3.6"));
    QVERIFY(result.text.contains("Minimum: 0.5"));
    QVERIFY(result.text.contains("Max:Min: 7.20"));
    QVERIFY(result.activity.contains("5 calculation points"));

    result = FixtureCountAssistantTools::readCalculationPoints(context, QJsonObject{ { "page", 1 }, { "ignore_zeros", false },
        { "region", QJsonArray{ gridRect.left(), gridRect.top(), gridRect.right(), gridRect.bottom() } } });
    QVERIFY(result.text.contains("used: 6"));
    QVERIFY(result.text.contains("not defined"));
    QVERIFY(FixtureCountAssistantTools::readCalculationPoints(context, QJsonObject{ { "page", 2 } }).error);

    // Statistics table
    const QRectF tableRect = context.toView(0, QRectF(590, 360, 260, 55));
    result = FixtureCountAssistantTools::readTable(context, QJsonObject{ { "page", 1 },
        { "region", QJsonArray{ tableRect.left(), tableRect.top(), tableRect.right(), tableRect.bottom() } } });
    QVERIFY2(!result.error, qPrintable(result.text));
    QVERIFY2(result.text.contains("Parking Lot | 2.16 | 5.9 | 0.3"), qPrintable(result.text));
    QVERIFY(result.text.contains("Statistics areas parsed"));
    QVERIFY(result.text.contains("Parking Lot | fc | 2.16 | 5.90 | 0.30 | 7.20 | 19.67"));

    // Code check with targets and with a preset
    const QJsonArray areas{ QJsonObject{ { "label", "Parking Lot" }, { "average", 2.16 }, { "maximum", 5.9 }, { "minimum", 0.3 } },
                            QJsonObject{ { "label", "Walkway" }, { "average", "1.0" }, { "maximum", 2.0 }, { "minimum", 0.5 } },
                            QJsonObject{ { "label", "Drive" }, { "average", 1.5 } } };
    result = FixtureCountAssistantTools::checkLightingCode(context, QJsonObject{ { "areas", areas },
        { "targets", QJsonObject{ { "name", "Township" }, { "min_average", 1.0 }, { "max_avg_to_min", 4.0 } } } });
    QVERIFY2(!result.error, qPrintable(result.text));
    QVERIFY2(result.text.contains("Parking Lot | FAIL"), qPrintable(result.text));
    QVERIFY(result.text.contains("Walkway | PASS"));
    QVERIFY(result.text.contains("Passed: 1, failed: 1, missing values: 1"));

    result = FixtureCountAssistantTools::checkLightingCode(context, QJsonObject{ { "areas", areas }, { "preset", "IES RP-20 parking, basic" } });
    QVERIFY2(!result.error, qPrintable(result.text));
    QVERIFY(result.text.contains("Parking Lot | PASS"));

    // Lux targets are converted to the footcandles of the area
    result = FixtureCountAssistantTools::checkLightingCode(context, QJsonObject{ { "areas", QJsonArray{ areas[0] } },
        { "targets", QJsonObject{ { "unit", "lux" }, { "min_average", 20.0 } } } });
    QVERIFY(result.text.contains("Parking Lot | PASS"));

    QVERIFY(FixtureCountAssistantTools::checkLightingCode(context, QJsonObject{ { "areas", areas } }).error);
    QVERIFY(FixtureCountAssistantTools::checkLightingCode(context, QJsonObject{ { "areas", areas }, { "preset", "nonsense" } }).error);
    QVERIFY(FixtureCountAssistantTools::checkLightingCode(context, QJsonObject{ { "preset", "IES RP-20 parking, basic" } }).error);

    // Fixture count of a document without markers and with markers
    result = FixtureCountAssistantTools::getFixtureCounts(context, QJsonObject());
    QVERIFY(!result.error);
    QVERIFY(result.text.contains("no fixture count markers"));

    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 1224, 792));
    builder.build();
    const FixtureType typeA = type("A1", FixtureMarkerShape::Circle, Qt::red, "Pole light");
    FixtureCountEditor::createMarker(&builder, page, QPointF(300, 300), 10.0, typeA);
    FixtureCountEditor::createMarker(&builder, page, QPointF(400, 300), 10.0, typeA);
    const PDFDocument counted = builder.build();
    pdf::PDFAssistantToolContext countedContext(&counted, QString());
    result = FixtureCountAssistantTools::getFixtureCounts(countedContext, QJsonObject());
    QVERIFY2(result.text.contains("Fixture count markers: 2 in total."), qPrintable(result.text));
    QVERIFY(result.text.contains("A1 | Pole light"));
}

void LightingToolsTest::footcandleValuesFromText()
{
    // Grid of calculation points as AGi32 writes it: rows of values, some rows
    // as a single string with spaces, some as separate strings, some placed
    // with gaps by TJ; a label, a mounting height and a fixture tag are near
    QByteArray content;
    content += "BT /F1 8 Tf 100 500 Td (0.5   1.2   2.4   3.6) Tj ET\n";
    content += "BT /F1 8 Tf 100 480 Td (0.0) Tj ET\n";
    content += "BT /F1 8 Tf 130 480 Td (1.1) Tj ET\n";
    content += "BT /F1 8 Tf 160 480 Td (+2.6) Tj ET\n";
    content += "BT /F1 8 Tf 190 480 Td (4.0) Tj ET\n";
    content += "BT /F1 8 Tf 100 460 Td [(0.7) -2500 (1.5) -2500 (2.9) -2500 (5.2)] TJ ET\n";
    content += "BT /F1 8 Tf 100 440 Td (MH 25') Tj ET\n";
    content += "BT /F1 8 Tf 160 440 Td (A1) Tj ET\n";
    content += "BT /F1 8 Tf 400 500 Td (9.9) Tj ET\n";
    const PDFDocument document = readPdf(createPdf(content));
    const PDFTextLayout layout = createTextLayout(document, 0);

    FootcandleValues values = FootcandleGrid::collectValues(layout, rect(90, 450, 150, 60));
    QCOMPARE(values.size(), size_t(12));

    std::vector<PDFReal> numbers;
    for (const FootcandleValue& value : values)
    {
        numbers.push_back(value.value);
        QVERIFY(QRectF(90, 450, 150, 60).contains(value.position));
    }
    std::sort(numbers.begin(), numbers.end());
    QCOMPARE(numbers, (std::vector<PDFReal>{ 0.0, 0.5, 0.7, 1.1, 1.2, 1.5, 2.4, 2.6, 2.9, 3.6, 4.0, 5.2 }));

    const FootcandleStatistics statistics = FootcandleStatistics::compute(values, true);
    QCOMPARE(statistics.count, 11);
    QCOMPARE(statistics.maximum, 5.2);
    QCOMPARE(statistics.minimum, 0.5);
    QVERIFY(qAbs(statistics.average - 25.7 / 11.0) < 1e-9);

    // Polygon: the left triangle of the grid holds only some values
    QPolygonF triangle;
    triangle << QPointF(90, 520) << QPointF(150, 520) << QPointF(90, 440);
    values = FootcandleGrid::collectValues(layout, triangle);
    numbers.clear();
    for (const FootcandleValue& value : values)
    {
        numbers.push_back(value.value);
    }
    std::sort(numbers.begin(), numbers.end());
    QCOMPARE(numbers, (std::vector<PDFReal>{ 0.0, 0.5, 0.7, 1.2 }));

    // Area without values
    QVERIFY(FootcandleGrid::collectValues(layout, rect(600, 100, 50, 50)).empty());

    // Tokens of the text: words separated by large gaps
    const pdfplugin::LightingTextTokens tokens = LightingText::getTokens(layout, rect(90, 435, 150, 15), 1.2, false);
    QCOMPARE(tokens.size(), size_t(2));
    QCOMPARE(tokens[0].text, QString("MH 25'"));
    QCOMPARE(tokens[1].text, QString("A1"));
}

void LightingToolsTest::footcandleValuesOfRotatedText()
{
    // Site plan on a sheet rotated by 90 degrees, the values are written rotated (reading up the page)
    QByteArray content;
    content += "BT /F1 8 Tf 0 1 -1 0 300 100 Tm (1.0   2.0   3.0) Tj ET\n";
    content += "BT /F1 8 Tf 0 1 -1 0 320 100 Tm (4.0   5.0   6.0) Tj ET\n";
    const PDFDocument document = readPdf(createPdf(content, QSizeF(792, 1224), 90));
    const PDFTextLayout layout = createTextLayout(document, 0);

    const FootcandleValues values = FootcandleGrid::collectValues(layout, rect(250, 80, 100, 150));
    QCOMPARE(values.size(), size_t(6));
    const FootcandleStatistics statistics = FootcandleStatistics::compute(values, false);
    QCOMPARE(statistics.average, 3.5);
    QCOMPARE(statistics.maximum, 6.0);
    QCOMPARE(statistics.minimum, 1.0);

    // Centers of the values lie left of the baseline (above the rotated text)
    for (const FootcandleValue& value : values)
    {
        QVERIFY(value.position.x() < 320.0);
        QVERIFY(value.position.x() > 290.0);
    }
}

void LightingToolsTest::footcandleTable()
{
    FootcandleStatistics statistics;
    statistics.count = 48;
    statistics.average = 2.345;
    statistics.maximum = 6.1;
    statistics.minimum = 0.5;
    statistics.decimals = 1;

    LightingTable table = FootcandleGrid::createTable(statistics, "Parking Lot", "fc");
    QCOMPARE(table.title, QString("CALCULATION SUMMARY"));
    QCOMPARE(table.rows.size(), size_t(2));
    QCOMPARE(table.rows[0].cells, (QStringList{ "Area", "Avg (fc)", "Max (fc)", "Min (fc)", "Avg:Min", "Max:Min", "Points" }));
    QCOMPARE(table.rows[1].cells, (QStringList{ "Parking Lot", "2.3", "6.1", "0.5", "4.7:1", "12.2:1", "48" }));

    statistics.minimum = 0.0;
    table = FootcandleGrid::createTable(statistics, QString(), "lx");
    QCOMPARE(table.rows[0].cells[1], QString("Avg (lx)"));
    QCOMPARE(table.rows[1].cells, (QStringList{ "Selected Area", "2.3", "6.1", "0.0", "N/A", "N/A", "48" }));
}

void LightingToolsTest::codeCheckCriteria()
{
    LightingCriteria criteria;
    criteria.name = "Township";
    QVERIFY(!criteria.hasLimits());
    criteria.setLimit(LightingCriterion::MinimumAverage, 1.0);
    criteria.setLimit(LightingCriterion::MinimumMinimum, 0.2);
    criteria.setLimit(LightingCriterion::MaximumAverageToMinimum, 4.0);
    criteria.setLimit(LightingCriterion::MaximumMaximumToMinimum, 20.0);
    QVERIFY(criteria.hasLimits());

    // Passing area: a ratio equal to the limit passes
    LightingCalcArea area;
    area.label = "Parking";
    area.average = 2.0;
    area.maximum = 9.0;
    area.minimum = 0.5;
    LightingAreaCheck check = LightingCodeCheck::check(area, criteria);
    QCOMPARE(check.items.size(), size_t(4));
    QCOMPARE(check.getStatus(), LightingCheckStatus::Pass);
    QCOMPARE(LightingCodeCheck::formatResult(check, "fc"), QString("PASS"));

    // Ratio of the table wins over the computed ratio
    area.averageToMinimum = 5.0;
    check = LightingCodeCheck::check(area, criteria);
    QCOMPARE(check.getStatus(), LightingCheckStatus::Fail);
    QCOMPARE(LightingCodeCheck::formatResult(check, "fc"), QString("FAIL: Avg:Min 5.0:1 > 4.0:1"));
    area.averageToMinimum = std::numeric_limits<PDFReal>::quiet_NaN();

    // Low average and low minimum
    area.average = 0.8;
    area.minimum = 0.1;
    check = LightingCodeCheck::check(area, criteria);
    QCOMPARE(check.getStatus(), LightingCheckStatus::Fail);
    QCOMPARE(LightingCodeCheck::formatResult(check, "fc"), QString("FAIL: Avg 0.80 < 1.0 fc, Min 0.10 < 0.2 fc, Avg:Min 8.0:1 > 4.0:1, Max:Min 90.0:1 > 20.0:1"));

    // Zero minimum: the ratios are infinite, they fail
    area.minimum = 0.0;
    QCOMPARE(area.getAverageToMinimum(), std::numeric_limits<PDFReal>::infinity());
    check = LightingCodeCheck::check(area, criteria);
    QCOMPARE(check.items[2].status, LightingCheckStatus::Fail);
    QCOMPARE(LightingCodeCheck::formatRatio(area.getMaximumToMinimum()), QString("Min 0"));

    // Missing values can't be checked
    LightingCalcArea onlyAverage;
    onlyAverage.average = 1.5;
    check = LightingCodeCheck::check(onlyAverage, criteria);
    QCOMPARE(check.getStatus(), LightingCheckStatus::Missing);
    QCOMPARE(check.items[0].status, LightingCheckStatus::Pass);
    QCOMPARE(LightingCodeCheck::formatResult(check, "fc"), QString("CHECK: Min missing, Avg:Min missing, Max:Min missing"));

    // No limits
    QCOMPARE(LightingCodeCheck::check(onlyAverage, LightingCriteria()).getStatus(), LightingCheckStatus::Missing);
    QCOMPARE(LightingCodeCheck::formatResult(LightingCodeCheck::check(onlyAverage, LightingCriteria()), "fc"), QString("No targets"));

    // Area in lux against the limits in footcandles: 21.5 lx is 2.0 fc
    LightingCalcArea luxArea;
    luxArea.unit = "lx";
    luxArea.average = 21.5;
    luxArea.maximum = 100.0;
    luxArea.minimum = 10.0;
    LightingCriteria lux;
    lux.setLimit(LightingCriterion::MinimumAverage, 2.0);
    check = LightingCodeCheck::check(luxArea, lux);
    QCOMPARE(check.getStatus(), LightingCheckStatus::Fail);
    QVERIFY(qAbs(check.items[0].actual - 21.5 / LightingCodeCheck::LUX_PER_FOOTCANDLE) < 1e-9);
    luxArea.average = 21.6;
    QCOMPARE(LightingCodeCheck::check(luxArea, lux).getStatus(), LightingCheckStatus::Pass);
    lux.unit = "lx";
    lux.setLimit(LightingCriterion::MinimumAverage, 22.0);
    QCOMPARE(LightingCodeCheck::check(luxArea, lux).getStatus(), LightingCheckStatus::Fail);
    QCOMPARE(LightingCodeCheck::convertIlluminance(1.0, "fc", "lx"), LightingCodeCheck::LUX_PER_FOOTCANDLE);

    // Maximum (light trespass) and maximum average
    LightingCriteria trespass;
    trespass.setLimit(LightingCriterion::MaximumMaximum, 0.5);
    trespass.setLimit(LightingCriterion::MaximumAverage, 0.3);
    LightingCalcArea propertyLine;
    propertyLine.average = 0.1;
    propertyLine.maximum = 0.6;
    propertyLine.minimum = 0.0;
    check = LightingCodeCheck::check(propertyLine, trespass);
    QCOMPARE(check.items.size(), size_t(2));
    QCOMPARE(check.items[0].criterion, LightingCriterion::MaximumAverage);
    QCOMPARE(check.items[0].status, LightingCheckStatus::Pass);
    QCOMPARE(check.items[1].status, LightingCheckStatus::Fail);

    // Presets and JSON
    const LightingCriteriaList presets = LightingCodeCheck::getPresets();
    QVERIFY(presets.size() >= 4);
    for (const LightingCriteria& preset : presets)
    {
        QVERIFY(!preset.name.isEmpty());
        QVERIFY(preset.hasLimits());
        QCOMPARE(preset.unit, QString("fc"));
    }
    QCOMPARE(presets.front().getLimit(LightingCriterion::MinimumMinimum), 0.2);
    QCOMPARE(presets.front().getLimit(LightingCriterion::MaximumMaximumToMinimum), 20.0);

    const LightingCriteriaList list = { criteria, lux };
    QCOMPARE(LightingCodeCheck::fromJson(LightingCodeCheck::toJson(list)).size(), size_t(1)); // lux has no name
    QCOMPARE(LightingCodeCheck::fromJson(LightingCodeCheck::toJson(list)).front(), criteria);
    lux.name = "Lux";
    QCOMPARE(LightingCriteria::fromJson(lux.toJson()), lux);

    QJsonObject invalid;
    invalid["name"] = "Invalid";
    invalid["unit"] = "cd";
    invalid["minAverage"] = -1.0;
    invalid["maxMaxToMin"] = "x";
    const LightingCriteria invalidCriteria = LightingCriteria::fromJson(invalid);
    QCOMPARE(invalidCriteria.unit, QString("fc"));
    QVERIFY(!invalidCriteria.hasLimits());

    QCOMPARE(LightingCodeCheck::formatRequirement(LightingCriterion::MinimumAverage, 1.0, "fc"), QString("Avg at least 1.0 fc"));
    QCOMPARE(LightingCodeCheck::formatRequirement(LightingCriterion::MaximumMaximumToMinimum, 20.0, "fc"), QString("Max:Min at most 20.0:1"));

    // Limits are not rounded (0.25 fc was written as 0.3 fc, 0.05 fc as 0.1 fc), a ratio
    // slightly over the limit does not look equal to it
    QCOMPARE(LightingCodeCheck::formatRequirement(LightingCriterion::MinimumMinimum, 0.25, "fc"), QString("Min at least 0.25 fc"));
    QCOMPARE(LightingCodeCheck::formatRequirement(LightingCriterion::MaximumMaximum, 0.05, "fc"), QString("Max at most 0.05 fc"));
    {
        LightingCalcArea area;
        area.average = 1.01;
        area.maximum = 0.06;
        area.minimum = 0.25;
        LightingCriteria limits;
        limits.setLimit(LightingCriterion::MaximumMaximum, 0.05);
        limits.setLimit(LightingCriterion::MaximumAverageToMinimum, 4.0);
        QCOMPARE(LightingCodeCheck::formatResult(LightingCodeCheck::check(area, limits), "fc"), QString("FAIL: Max 0.06 > 0.05 fc, Avg:Min 4.04:1 > 4.0:1"));
        QCOMPARE(LightingCodeCheck::createTable({ area }, limits).rows[1].cells[2], QString("max 0.05"));
    }
}

void LightingToolsTest::codeCheckSummaryTable()
{
    // Values of the cells
    PDFReal value = 0.0;
    int decimals = 0;
    QString unit;
    QVERIFY(LightingCodeCheck::parseValue("2.7 fc", &value, &decimals, &unit));
    QCOMPARE(value, 2.7);
    QCOMPARE(decimals, 1);
    QCOMPARE(unit, QString("fc"));
    QVERIFY(LightingCodeCheck::parseValue("12.8:1", &value, &decimals, &unit));
    QCOMPARE(value, 12.8);
    QVERIFY(unit.isEmpty());
    QVERIFY(LightingCodeCheck::parseValue("4", &value, &decimals, &unit));
    QCOMPARE(value, 4.0);
    QCOMPARE(decimals, 0);
    QVERIFY(LightingCodeCheck::parseValue(".25", &value, &decimals, &unit));
    QCOMPARE(value, 0.25);
    QCOMPARE(decimals, 2);
    QVERIFY(LightingCodeCheck::parseValue("54 Lux", &value, &decimals, &unit));
    QCOMPARE(unit, QString("lx"));
    QVERIFY(!LightingCodeCheck::parseValue("N.A.", &value, &decimals, &unit));
    QVERIFY(!LightingCodeCheck::parseValue("", &value, &decimals, &unit));
    QVERIFY(!LightingCodeCheck::parseValue(".", &value, &decimals, &unit));
    QVERIFY(!LightingCodeCheck::parseValue("Parking", &value, &decimals, &unit));

    // AGi32 summary with the ratios and the units (Yeatman), title above the header
    const FixtureScheduleTable agi = {
        { "Calculation Summary" },
        { "Label", "CalcType", "Units", "Avg", "Max", "Min", "Avg/Min", "Max/Min", "LVRatio", "Grid Z" },
        { "Loop A and Road F", "Illuminance", "Fc", "1.18", "3.4", "0.3", "4", "11", "N.A.", "0" },
        { "Moxley Entrance", "Illuminance", "Fc", "2.00", "9.7", "0.4", "5", "24", "N.A.", "0" },
    };
    LightingCalcAreas areas = LightingCodeCheck::readSummaryTable(agi);
    QCOMPARE(areas.size(), size_t(2));
    QCOMPARE(areas[0].label, QString("Loop A and Road F"));
    QCOMPARE(areas[0].average, 1.18);
    QCOMPARE(areas[0].maximum, 3.4);
    QCOMPARE(areas[0].minimum, 0.3);
    QCOMPARE(areas[0].averageToMinimum, 4.0);
    QCOMPARE(areas[0].maximumToMinimum, 11.0);
    QCOMPARE(areas[0].unit, QString("fc"));
    QCOMPARE(areas[0].decimals, 2);
    QCOMPARE(areas[1].getMaximumToMinimum(), 24.0);

    // Visual statistics: values with units, ratios in another order (Millersville)
    const FixtureScheduleTable visual = {
        { "STATISTICS" },
        { "Description", "Symbol", "Avg", "Max", "Min", "Max/Min", "Avg/Min" },
        { "Parking Area", "", "2.7 fc", "6.4 fc", "0.5 fc", "12.8:1", "5.4:1" },
    };
    areas = LightingCodeCheck::readSummaryTable(visual);
    QCOMPARE(areas.size(), size_t(1));
    QCOMPARE(areas[0].label, QString("Parking Area"));
    QCOMPARE(areas[0].average, 2.7);
    QCOMPARE(areas[0].maximumToMinimum, 12.8);
    QCOMPARE(areas[0].averageToMinimum, 5.4);
    QCOMPARE(areas[0].decimals, 1);

    // Summary without the ratios, row of the total points without values (Rohers Quarry);
    // header "Illuminance" is not the minimum
    const FixtureScheduleTable noRatios = {
        { "Label", "Illuminance (lux)", "Avg", "Max", "Min" },
        { "Total Points", "", "N.A.", "N.A.", "N.A." },
        { "Walkway", "", "2.17", "4.8", "0.3" },
        { "Parking", "", "2.16", "5.9", "0.3" },
        { "", "", "", "", "" },
    };
    areas = LightingCodeCheck::readSummaryTable(noRatios);
    QCOMPARE(areas.size(), size_t(2));
    QCOMPARE(areas[0].label, QString("Walkway"));
    QCOMPARE(areas[0].unit, QString("lx"));
    QVERIFY(std::isnan(areas[0].averageToMinimum));
    QVERIFY(qAbs(areas[0].getAverageToMinimum() - 2.17 / 0.3) < 1e-9);
    QVERIFY(qAbs(areas[1].getMaximumToMinimum() - 5.9 / 0.3) < 1e-9);

    // Ratios written the other way round (uniformity Min/Avg 0.2 is 5:1, which must not pass 4:1)
    const FixtureScheduleTable inverted = {
        { "Label", "Avg", "Max", "Min", "Min/Avg", "Min:Max", "Units" },
        { "Lot", "1.0", "5.0", "0.2", "0.2", "0.04", "Fc" },
        { "Drive", "1.0", "5.0", "0.0", "0.00", "0.00", "Fc" },
    };
    areas = LightingCodeCheck::readSummaryTable(inverted);
    QCOMPARE(areas.size(), size_t(2));
    QCOMPARE(areas[0].getAverageToMinimum(), 5.0);
    QCOMPARE(areas[0].getMaximumToMinimum(), 25.0);
    QVERIFY(std::isinf(areas[1].getAverageToMinimum()));
    LightingCriteria uniformity;
    uniformity.setLimit(LightingCriterion::MaximumAverageToMinimum, 4.0);
    QCOMPARE(LightingCodeCheck::check(areas[0], uniformity).getStatus(), LightingCheckStatus::Fail);
    QCOMPARE(LightingCodeCheck::check(areas[1], uniformity).getStatus(), LightingCheckStatus::Fail);

    // Label taken from the first other column, missing label
    const FixtureScheduleTable unlabeled = {
        { "Zone Name", "Average", "Maximum", "Minimum" },
        { "", "1.0", "2.0", "0.5" },
    };
    areas = LightingCodeCheck::readSummaryTable(unlabeled);
    QCOMPARE(areas.size(), size_t(1));
    QCOMPARE(areas[0].label, QString("Area 1"));
    QCOMPARE(areas[0].getAverageToMinimum(), 2.0);

    // Not a summary table (fixture schedule, footcandle grid)
    QVERIFY(LightingCodeCheck::readSummaryTable({ { "TYPE", "DESCRIPTION", "VOLTS" }, { "SA", "LED", "277" } }).empty());
    QVERIFY(LightingCodeCheck::readSummaryTable({ { "0.1", "0.2", "0.3" }, { "1.0", "2.0", "3.0" } }).empty());
    QVERIFY(LightingCodeCheck::readSummaryTable({ }).empty());
}

void LightingToolsTest::codeCheckSummaryTableFromText()
{
    // Statistics table of a plan written by the lighting software, read by the box
    QByteArray content;
    content += "BT /F1 10 Tf 600 400 Td (Calculation Summary) Tj ET\n";
    content += "BT /F1 8 Tf 600 385 Td (Label) Tj ET\n";
    content += "BT /F1 8 Tf 720 385 Td (Avg) Tj ET\n";
    content += "BT /F1 8 Tf 760 385 Td (Max) Tj ET\n";
    content += "BT /F1 8 Tf 800 385 Td (Min) Tj ET\n";
    content += "BT /F1 8 Tf 840 385 Td (Avg/Min) Tj ET\n";
    content += "BT /F1 8 Tf 890 385 Td (Max/Min) Tj ET\n";
    content += "BT /F1 8 Tf 600 372 Td (Parking Lot) Tj ET\n";
    content += "BT /F1 8 Tf 720 372 Td (2.16) Tj ET\n";
    content += "BT /F1 8 Tf 760 372 Td (5.9) Tj ET\n";
    content += "BT /F1 8 Tf 800 372 Td (0.3) Tj ET\n";
    content += "BT /F1 8 Tf 840 372 Td (7.20) Tj ET\n";
    content += "BT /F1 8 Tf 890 372 Td (19.67) Tj ET\n";
    content += "BT /F1 8 Tf 600 359 Td (Walkway) Tj ET\n";
    content += "BT /F1 8 Tf 720 359 Td (1.03) Tj ET\n";
    content += "BT /F1 8 Tf 760 359 Td (2.6) Tj ET\n";
    content += "BT /F1 8 Tf 800 359 Td (0.3) Tj ET\n";
    content += "BT /F1 8 Tf 840 359 Td (3.43) Tj ET\n";
    content += "BT /F1 8 Tf 890 359 Td (8.67) Tj ET\n";
    content += "BT /F1 8 Tf 100 500 Td (1.0   2.0   3.0) Tj ET\n";
    const PDFDocument document = readPdf(createPdf(content));
    const PDFTextLayout layout = createTextLayout(document, 0);

    const LightingCalcAreas areas = LightingCodeCheck::readSummaryTable(FixtureSchedule::readTable(layout, rect(590, 350, 360, 65)));
    QCOMPARE(areas.size(), size_t(2));
    QCOMPARE(areas[0].label, QString("Parking Lot"));
    QCOMPARE(areas[0].average, 2.16);
    QCOMPARE(areas[0].maximum, 5.9);
    QCOMPARE(areas[0].minimum, 0.3);
    QCOMPARE(areas[0].averageToMinimum, 7.2);
    QCOMPARE(areas[0].maximumToMinimum, 19.67);
    QCOMPARE(areas[1].label, QString("Walkway"));
    QCOMPARE(areas[1].averageToMinimum, 3.43);

    // The grid of the calculation points is not a summary table
    QVERIFY(LightingCodeCheck::readSummaryTable(FixtureSchedule::readTable(layout, rect(90, 490, 200, 30))).empty());
}

void LightingToolsTest::codeCheckTable()
{
    LightingCriteria criteria;
    criteria.name = "Township";
    criteria.setLimit(LightingCriterion::MinimumAverage, 1.0);
    criteria.setLimit(LightingCriterion::MaximumAverage, 5.0);
    criteria.setLimit(LightingCriterion::MaximumAverageToMinimum, 4.0);
    criteria.setLimit(LightingCriterion::MaximumMaximumToMinimum, 20.0);

    LightingCalcArea parking;
    parking.label = "Parking";
    parking.average = 2.0;
    parking.maximum = 6.0;
    parking.minimum = 0.5;
    LightingCalcArea drive;
    drive.label = "Drive";
    drive.average = 1.2;
    drive.maximum = 9.6;
    drive.minimum = 0.2;
    LightingCalcArea typed;
    typed.label = "Typed";
    typed.average = 1.5;
    LightingCalcArea lux;
    lux.label = "Lux";
    lux.unit = "lx";
    lux.decimals = 1;
    lux.average = 21.5;
    lux.maximum = 43.0;
    lux.minimum = 10.8;

    const LightingTable table = LightingCodeCheck::createTable({ parking, drive, typed, lux }, criteria);
    QCOMPARE(LightingTableWriter::getText(table),
             QString("LIGHTING CODE CHECK - Township\n"
                     "Area\tAvg (fc)\tMax (fc)\tMin (fc)\tAvg:Min\tMax:Min\tResult\n"
                     "Required\tmin 1.0, max 5.0\t\t\tmax 4.0:1\tmax 20.0:1\t\n"
                     "Parking\t2.0\t6.0\t0.5\t4.0:1\t12.0:1\tPASS\n"
                     "Drive\t1.2\t9.6\t0.2\t6.0:1\t48.0:1\tFAIL (Avg:Min, Max:Min)\n"
                     "Typed\t1.5\t-\t-\t-\t-\tCHECK (Avg:Min, Max:Min)\n"
                     "Lux\t2.0\t4.0\t1.0\t2.0:1\t4.0:1\tPASS"));
    QCOMPARE(table.rows[2].cellColors.back(), LightingCodeCheck::getPassColor());
    QCOMPARE(table.rows[3].cellColors.back(), LightingCodeCheck::getFailColor());
    QCOMPARE(table.rows[4].cellColors.back(), LightingCodeCheck::getMissingColor());
    QVERIFY(!table.rows[2].cellColors.front().isValid());
    QVERIFY(table.rows[0].cellColors.empty());

    // Results are drawn in their colors, the rest in black
    const QByteArray stream = LightingTableWriter::createContentStream(table, 10.0);
    QVERIFY(stream.contains("0 0.502 0 rg"));
    QVERIFY(stream.contains("0.784 0 0 rg"));
    QVERIFY(stream.indexOf("0 g", stream.indexOf("0 0.502 0 rg")) > 0);

    // Table without a name of the targets, without targets
    const LightingTable custom = LightingCodeCheck::createTable({ parking }, LightingCriteria());
    QCOMPARE(custom.title, QString("LIGHTING CODE CHECK"));
    QCOMPARE(custom.rows.back().cells.back(), QString("No targets"));

    // The table is recorded as a code check table and the drawing shows the colors
    const PDFDocument document = readPdf(createPdf(QByteArray(), QSizeF(800, 600)));
    const PDFPage* page = document.getCatalog()->getPage(0);
    const PDFDocument withTable = modify(document, [&](PDFDocumentBuilder* builder)
    {
        LightingTableWriter::createTable(builder, page->getPageReference(), page->getPageRotation(), QPointF(50, 550), table,
                                         LightingTableKind::CodeCheck, LightingLegendScope::Sheet, 12.0);
    });
    const LightingTableAnnotations tables = LightingTableWriter::scan(&withTable, LightingTableKind::CodeCheck);
    QCOMPARE(tables.size(), size_t(1));
    QCOMPARE(LightingTableWriter::getKindFromKey("CodeCheck"), LightingTableKind::CodeCheck);
    QVERIFY(LightingTableWriter::scan(&withTable, LightingTableKind::FootcandleStats).empty());

    const QImage image = renderPage(withTable, 0);
    int green = 0;
    int red = 0;
    for (int y = 0; y < image.height(); ++y)
    {
        for (int x = 0; x < image.width(); ++x)
        {
            const QColor color = image.pixelColor(x, y);
            green += (color.green() > 80 && color.red() < 60 && color.blue() < 60) ? 1 : 0;
            red += (color.red() > 120 && color.green() < 60 && color.blue() < 60) ? 1 : 0;
        }
    }
    QVERIFY(green > 10);
    QVERIFY(red > 10);

    // Tables of the code check are not rewritten with the count
    PDFDocumentModifier modifier(&withTable);
    QCOMPARE(LightingTools::updateTables(modifier.getBuilder(), FixtureTypes(), WireTakeoffSettings()), 0);
}

void LightingToolsTest::scheduleTable()
{
    // Luminaire schedule: title spanning the columns, header, rows, a description
    // wrapped onto the next line; text outside of the box is not read
    QByteArray content;
    content += "BT /F1 10 Tf 100 700 Td (LUMINAIRE SCHEDULE - SITE LIGHTING AND BUILDING MOUNTED) Tj ET\n";
    content += "BT /F1 8 Tf 100 680 Td (TYPE) Tj ET\n";
    content += "BT /F1 8 Tf 150 680 Td (DESCRIPTION) Tj ET\n";
    content += "BT /F1 8 Tf 350 680 Td (VOLTS) Tj ET\n";
    content += "BT /F1 8 Tf 400 680 Td (WATTS) Tj ET\n";
    content += "BT /F1 8 Tf 100 665 Td (SA) Tj ET\n";
    content += "BT /F1 8 Tf 150 665 Td (LED AREA LIGHT TYPE IV) Tj ET\n";
    content += "BT /F1 8 Tf 350 665 Td (277) Tj ET\n";
    content += "BT /F1 8 Tf 400 665 Td (150) Tj ET\n";
    content += "BT /F1 8 Tf 150 655 Td (ON 25' POLE) Tj ET\n";
    content += "BT /F1 8 Tf 100 640 Td (WP) Tj ET\n";
    content += "BT /F1 8 Tf 150 640 Td (LED WALL PACK) Tj ET\n";
    content += "BT /F1 8 Tf 350 640 Td (120) Tj ET\n";
    content += "BT /F1 8 Tf 400 640 Td (40) Tj ET\n";
    content += "BT /F1 8 Tf 100 300 Td (GENERAL NOTES) Tj ET\n";
    const PDFDocument document = readPdf(createPdf(content));
    const PDFTextLayout layout = createTextLayout(document, 0);

    const FixtureScheduleTable table = FixtureSchedule::readTable(layout, rect(90, 630, 500, 85));
    QCOMPARE(table.size(), size_t(5));
    QCOMPARE(table[0].size(), qsizetype(4));
    QCOMPARE(table[0][0], QString("LUMINAIRE SCHEDULE - SITE LIGHTING AND BUILDING MOUNTED"));
    QCOMPARE(table[1], (QStringList{ "TYPE", "DESCRIPTION", "VOLTS", "WATTS" }));
    QCOMPARE(table[2], (QStringList{ "SA", "LED AREA LIGHT TYPE IV", "277", "150" }));
    QCOMPARE(table[3], (QStringList{ "", "ON 25' POLE", "", "" }));
    QCOMPARE(table[4], (QStringList{ "WP", "LED WALL PACK", "120", "40" }));

    const int headerRow = FixtureSchedule::findHeaderRow(table);
    QCOMPARE(headerRow, 1);
    QCOMPARE(FixtureSchedule::findTypeColumn(table, headerRow), 0);
    QCOMPARE(FixtureSchedule::findDescriptionColumn(table, headerRow, 0), 1);

    const FixtureScheduleTable joined = FixtureSchedule::joinWrappedRows(table, headerRow, 0);
    QCOMPARE(joined.size(), size_t(4));
    QCOMPARE(joined[2], (QStringList{ "SA", "LED AREA LIGHT TYPE IV ON 25' POLE", "277", "150" }));
    QCOMPARE(joined[3], (QStringList{ "WP", "LED WALL PACK", "120", "40" }));

    // CSV export of the schedule
    const QString csv = FixtureCountReport::createCsv(joined, QChar(','));
    QVERIFY(csv.contains("SA,LED AREA LIGHT TYPE IV ON 25' POLE,277,150"));

    // Nothing in the box
    QVERIFY(FixtureSchedule::readTable(layout, rect(600, 100, 50, 50)).empty());
}

void LightingToolsTest::scheduleTypes()
{
    const FixtureScheduleTable table = {
        { "LUMINAIRE SCHEDULE", "", "" },
        { "MARK", "MANUFACTURER", "CATALOG NUMBER" },
        { "A1", "Lithonia", "DSX1 LED P5 40K T4M" },
        { "", "", "ON 25' POLE" },
        { "B2", "Lithonia", "WPX2 LED 40K" },
        { "A1", "Duplicate", "Skipped" },
        { "THIS IS NOT A FIXTURE TYPE", "", "" },
        { "C3", "Cooper", "" },
        { "", "", "" }
    };

    const int headerRow = FixtureSchedule::findHeaderRow(table);
    QCOMPARE(headerRow, 1);
    const int typeColumn = FixtureSchedule::findTypeColumn(table, headerRow);
    QCOMPARE(typeColumn, 0);
    QCOMPARE(FixtureSchedule::findDescriptionColumn(table, headerRow, typeColumn), 2);

    const FixtureScheduleTable joined = FixtureSchedule::joinWrappedRows(table, headerRow, typeColumn);
    QCOMPARE(joined.size(), size_t(7));
    QCOMPARE(joined[2][2], QString("DSX1 LED P5 40K T4M ON 25' POLE"));

    // C3 already exists, A1 is a duplicate, the long text is not a type
    const FixtureType existing = type("c3", FixtureMarkerShape::Circle, Qt::red);
    const FixtureTypes types = FixtureSchedule::createTypes(joined, headerRow, typeColumn, 2, { existing });
    QCOMPARE(types.size(), size_t(2));
    QCOMPARE(types[0].name, QString("A1"));
    QCOMPARE(types[0].description, QString("DSX1 LED P5 40K T4M ON 25' POLE"));
    QCOMPARE(types[1].name, QString("B2"));
    QCOMPARE(types[1].description, QString("WPX2 LED 40K"));

    // Default symbols follow the existing types, so they differ from them
    QCOMPARE(types[0].color, FixtureType::createDefaultType(1).color);
    QCOMPARE(types[1].shape, FixtureType::createDefaultType(2).shape);

    // Without a description column, with an invalid type column
    QVERIFY(FixtureSchedule::createTypes(joined, headerRow, typeColumn, -1, {}).front().description.isEmpty());
    QVERIFY(FixtureSchedule::createTypes(joined, headerRow, 9, -1, {}).empty());
}

void LightingToolsTest::scheduleWithoutHeader()
{
    const FixtureScheduleTable table = {
        { "A", "Pole light with a long description", "1" },
        { "B", "Wall pack", "2" }
    };

    QCOMPARE(FixtureSchedule::findHeaderRow(table), -1);
    QCOMPARE(FixtureSchedule::findTypeColumn(table, -1), 0);
    QCOMPARE(FixtureSchedule::findDescriptionColumn(table, -1, 0), 1);
    QCOMPARE(FixtureSchedule::joinWrappedRows(table, -1, 0).size(), size_t(2));

    const FixtureTypes types = FixtureSchedule::createTypes(table, -1, 0, 1, {});
    QCOMPARE(types.size(), size_t(2));
    QCOMPARE(types[0].name, QString("A"));

    QCOMPARE(FixtureSchedule::findDescriptionColumn(FixtureScheduleTable(), -1, 0), -1);
}

void LightingToolsTest::scheduleCheckColumnsAndKeys()
{
    const FixtureScheduleTable table = {
        { "LUMINAIRE SCHEDULE" },
        { "TYPE", "DESCRIPTION", "QTY.", "MOUNTING" },
        { "SA-1", "AREA LIGHT", "12 EA", "POLE" },
        { "SA-2", "AREA LIGHT", "", "POLE" },
        { "sa1", "DUPLICATE", "3", "POLE" },
        { "WP", "WALL PACK", "(4)", "WALL" },
    };

    QCOMPARE(FixtureScheduleCheck::findQuantityColumn(table, 1, 0), 2);
    QCOMPARE(FixtureScheduleCheck::findQuantityColumn(table, -1, 0), -1);
    QCOMPARE(FixtureScheduleCheck::findQuantityColumn({ { "MARK", "COUNT" } }, 0, 0), 1);
    QCOMPARE(FixtureScheduleCheck::findQuantityColumn({ { "MARK", "DESCRIPTION" } }, 0, 0), -1);

    // Schedule of a photometric program (AGi32): Symbol is a picture, Label the catalog number, Tag the type
    const FixtureScheduleTable photometricTable = {
        { "Symbol", "Qty", "Label", "MH", "Tag" },
        { "", "14", "PRV-XL-C100-D-UNV-T4-BZ", "14, 20", "A" },
        { "", "5", "PRV-XL-C175-D-UNV-T5-BZ", "20", "B" },
    };
    QCOMPARE(FixtureSchedule::findTypeColumn(photometricTable, 0), 4);
    QCOMPARE(FixtureScheduleCheck::findQuantityColumn(photometricTable, 0, 4), 1);
    QCOMPARE(FixtureSchedule::findTypeColumn({ { "Symbol", "Label", "Qty" }, { "", "A", "13" } }, 0), 1);

    QCOMPARE(FixtureScheduleCheck::parseQuantity("12 EA"), 12);
    QCOMPARE(FixtureScheduleCheck::parseQuantity("(4)"), 4);
    QCOMPARE(FixtureScheduleCheck::parseQuantity("1,250 EA"), 1250);
    QCOMPARE(FixtureScheduleCheck::parseQuantity("2, 100W"), 2);
    QCOMPARE(FixtureScheduleCheck::parseQuantity(""), -1);
    QCOMPARE(FixtureScheduleCheck::parseQuantity("-"), -1);

    QCOMPARE(FixtureScheduleCheck::getTypeKey("sa-1"), QString("SA1"));
    QCOMPARE(FixtureScheduleCheck::getTypeKey(" S.A 1 "), QString("SA1"));

    // Repeated types (also in another letter case or without the dash) are skipped
    const FixtureScheduleEntries entries = FixtureScheduleCheck::readEntries(table, 1, 0, 1, 2);
    QCOMPARE(entries.size(), size_t(3));
    QCOMPARE(entries[0].type, QString("SA-1"));
    QCOMPARE(entries[0].description, QString("AREA LIGHT"));
    QCOMPARE(entries[0].quantity, 12);
    QCOMPARE(entries[1].quantity, -1);
    QCOMPARE(entries[2].type, QString("WP"));
    QCOMPARE(entries[2].quantity, 4);
    QCOMPARE(FixtureScheduleCheck::readEntries(table, 1, 0, 1, -1)[0].quantity, -1);

    // Tags of the form of a scheduled type
    QVERIFY(FixtureScheduleCheck::isLikeScheduledType("SA-3", entries));
    QVERIFY(!FixtureScheduleCheck::isLikeScheduledType("SB-3", entries));
    QVERIFY(!FixtureScheduleCheck::isLikeScheduledType("SA-10", entries));
    QVERIFY(!FixtureScheduleCheck::isLikeScheduledType("SA3", entries));
    QVERIFY(!FixtureScheduleCheck::isLikeScheduledType("WX", entries));
    QVERIFY(FixtureScheduleCheck::isLikeScheduledType("B4", { { "B1", QString(), -1 } }));
    QVERIFY(!FixtureScheduleCheck::isLikeScheduledType("E-101", { { "E1", QString(), -1 } }));

    // Tags of the schedule area are removed
    FixtureTag::Tags tags(2);
    tags[0].text = "SA-1";
    tags[0].center = QPointF(10, 10);
    tags[1].text = "SA-1";
    tags[1].center = QPointF(100, 100);
    const FixtureTag::Tags outside = FixtureScheduleCheck::removeTagsInArea(tags, rect(0, 0, 50, 50));
    QCOMPARE(outside.size(), size_t(1));
    QCOMPARE(outside.front().center, QPointF(100, 100));
}

void LightingToolsTest::scheduleCheckCompare()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page1 = builder.appendPage(QRectF(0, 0, 1000, 1000));
    const PDFObjectReference page2 = builder.appendPage(QRectF(0, 0, 1000, 1000));
    builder.build();

    // A1 counted 2x (schedule 2), WP counted 1x (schedule 3), XL counted but not
    // scheduled, a-1 is A1 written differently, B1 never placed, C1 only tagged
    FixtureCountEditor::createMarker(&builder, page1, QPointF(100, 100), 10.0, type("A1", FixtureMarkerShape::Circle, Qt::red));
    FixtureCountEditor::createMarker(&builder, page2, QPointF(100, 100), 10.0, type("a-1", FixtureMarkerShape::Circle, Qt::red));
    FixtureCountEditor::createMarker(&builder, page2, QPointF(200, 100), 10.0, type("WP", FixtureMarkerShape::Square, Qt::blue));
    FixtureCountEditor::createMarker(&builder, page1, QPointF(300, 100), 10.0, type("XL", FixtureMarkerShape::Diamond, Qt::green, "Extra light"));
    const PDFDocument document = builder.build();
    const FixtureCountData data = FixtureCountData::scan(&document);

    const FixtureScheduleEntries entries = { { "A1", "AREA LIGHT", 2 }, { "B1", "BOLLARD", 1 }, { "C1", "CANOPY", -1 }, { "WP", "WALL PACK", 3 } };

    std::map<PDFInteger, FixtureTag::Tags> pageTags;
    auto addTag = [&](PDFInteger pageIndex, const QString& text)
    {
        FixtureTag::Tag tag;
        tag.text = text;
        tag.fontSize = 8.0;
        pageTags[pageIndex].push_back(tag);
    };
    addTag(0, "A1");
    addTag(1, "A1");
    addTag(1, "C1");
    addTag(1, "C1");
    addTag(1, "B4");
    addTag(0, "B4");
    addTag(0, "B10");
    addTag(0, "NOTE");
    addTag(1, "XL");
    addTag(1, "C1.");
    addTag(1, "B4-");

    const FixtureScheduleCheckResult result = FixtureScheduleCheck::check(entries, data, pageTags);
    QVERIFY(result.hasCount);
    QCOMPARE(result.rows.size(), size_t(6));

    QCOMPARE(result.rows[0].type, QString("A1"));
    QCOMPARE(result.rows[0].status, FixtureScheduleCheckStatus::Ok);
    QCOMPARE(result.rows[0].countedTotal, 2);
    QCOMPARE(result.rows[0].tagTotal, 2);

    QCOMPARE(result.rows[1].type, QString("B1"));
    QCOMPARE(result.rows[1].status, FixtureScheduleCheckStatus::NotPlaced);
    QCOMPARE(result.rows[1].getFirstPage(), PDFInteger(-1));

    QCOMPARE(result.rows[2].type, QString("C1"));
    QCOMPARE(result.rows[2].status, FixtureScheduleCheckStatus::NotCounted);
    QCOMPARE(result.rows[2].tagTotal, 2);
    QCOMPARE(result.rows[2].getFirstPage(), PDFInteger(1));

    QCOMPARE(result.rows[3].type, QString("WP"));
    QCOMPARE(result.rows[3].status, FixtureScheduleCheckStatus::QuantityMismatch);
    QCOMPARE(result.rows[3].countedTotal, 1);

    QCOMPARE(result.rows[4].type, QString("XL"));
    QCOMPARE(result.rows[4].description, QString("Extra light"));
    QCOMPARE(result.rows[4].status, FixtureScheduleCheckStatus::NotInSchedule);
    QCOMPARE(result.rows[4].tagTotal, 1);
    QCOMPARE(result.rows[4].getFirstPage(), PDFInteger(0));

    QCOMPARE(result.rows[5].type, QString("B4"));
    QCOMPARE(result.rows[5].status, FixtureScheduleCheckStatus::TagNotInSchedule);
    QCOMPARE(result.rows[5].tagTotal, 2);
    QCOMPARE(result.rows[5].getFirstPage(), PDFInteger(0));

    QCOMPARE(result.getIssueCount(), 5);
    QCOMPARE(FixtureScheduleCheck::getSummary(result),
             QString("5 issue(s): 1 counted type(s) not in the schedule, 1 tag(s) on the sheets not in the schedule, 1 scheduled type(s) not on the plan, "
                     "1 type(s) tagged but not counted, 1 quantity difference(s)."));

    const std::vector<QStringList> table = FixtureScheduleCheck::createTable(result, { "E-101", "E-102" });
    QCOMPARE(table.size(), size_t(7));
    QCOMPARE(table[0], (QStringList{ "Type", "Description", "Schedule Qty", "Counted", "Tags on Sheets", "Status", "Counted per Sheet", "Tags per Sheet" }));
    QCOMPARE(table[1], (QStringList{ "A1", "AREA LIGHT", "2", "2", "2", "OK", "E-101: 1, E-102: 1", "E-101: 1, E-102: 1" }));
    QCOMPARE(table[3], (QStringList{ "C1", "CANOPY", "", "0", "2", "Tagged, not counted", "", "E-102: 2" }));
    QCOMPARE(table[4], (QStringList{ "WP", "WALL PACK", "3", "1", "0", "Quantity differs", "E-102: 1", "" }));
    QCOMPARE(table[5][2], QString("not in schedule"));
    QCOMPARE(table[6][5], QString("Tag not in schedule"));
    QCOMPARE(FixtureScheduleCheck::getStatusColor(FixtureScheduleCheckStatus::Ok), QColor(0, 128, 0));
    QCOMPARE(FixtureScheduleCheck::getStatusColor(FixtureScheduleCheckStatus::NotPlaced), QColor(200, 0, 0));
    QVERIFY(result.rows[3].note.isEmpty());

    // Twin-arm poles: the schedule counts the heads, the plan has one marker per pole
    {
        const FixtureScheduleEntries twinEntries = { { "A1", "AREA LIGHT TYPE III 2@180", 4 } };
        const FixtureScheduleCheckResult twin = FixtureScheduleCheck::check(twinEntries, data, std::map<PDFInteger, FixtureTag::Tags>());
        QCOMPARE(twin.rows[0].type, QString("A1"));
        QCOMPARE(twin.rows[0].headsPerPole, 2);
        QCOMPARE(twin.rows[0].status, FixtureScheduleCheckStatus::QuantityMismatch);
        QVERIFY2(twin.rows[0].note.contains("2 heads per pole"), qPrintable(twin.rows[0].note));
        const std::vector<QStringList> twinTable = FixtureScheduleCheck::createTable(twin, { "E-101", "E-102" });
        QVERIFY(twinTable[1][5].startsWith("Quantity differs - "));
    }
}

void LightingToolsTest::scheduleCheckWithoutCount()
{
    // Nothing counted yet: the tags are the only information, their count is
    // compared with the quantity of the schedule (one tag next to each fixture)
    const FixtureScheduleEntries entries = { { "A1", "AREA LIGHT", 2 }, { "B1", "BOLLARD", 1 }, { "C1", "CANOPY", 3 }, { "D1", "DOWNLIGHT", -1 } };
    std::map<PDFInteger, FixtureTag::Tags> pageTags;
    FixtureTag::Tag tag;
    tag.text = "A1";
    pageTags[0].push_back(tag);
    pageTags[1].push_back(tag);
    tag.text = "C1";
    pageTags[1].push_back(tag);
    tag.text = "D1";
    pageTags[1].push_back(tag);

    const FixtureScheduleCheckResult result = FixtureScheduleCheck::check(entries, FixtureCountData(), pageTags);
    QVERIFY(!result.hasCount);
    QCOMPARE(result.rows.size(), size_t(4));
    QCOMPARE(result.rows[0].status, FixtureScheduleCheckStatus::Ok);
    QCOMPARE(result.rows[1].status, FixtureScheduleCheckStatus::NotPlaced);
    QCOMPARE(result.rows[2].status, FixtureScheduleCheckStatus::TagQuantityMismatch);
    QCOMPARE(result.rows[3].status, FixtureScheduleCheckStatus::Ok);
    QCOMPARE(FixtureScheduleCheck::createTable(result, QStringList())[1][3], QString());
    QCOMPARE(FixtureScheduleCheck::createTable(result, QStringList())[3][5], QString("Tags differ from Qty"));
    QCOMPARE(FixtureScheduleCheck::getSummary(result), QString("2 issue(s): 1 scheduled type(s) not on the plan, 1 type(s) with tags different from the quantity."));

    const FixtureScheduleCheckResult allPlaced = FixtureScheduleCheck::check({ entries.front() }, FixtureCountData(), pageTags);
    QCOMPARE(FixtureScheduleCheck::getSummary(allPlaced), QString("All 1 scheduled type(s) are on the plan, no other types were found."));
}

void LightingToolsTest::wireScale()
{
    WireScale scale = WireScale::fromPaperScale(1.0, 20.0, "ft", 1.0);
    QVERIFY(scale.isValid());
    QCOMPARE(scale.unitsPerUserSpaceUnit, 20.0 / 72.0);
    QCOMPARE(scale.ratio, QString("1 in = 20 ft"));
    QCOMPARE(scale.feetPerUnit(), 1.0);

    // User unit enlarges the default user space
    QCOMPARE(WireScale::fromPaperScale(1.0, 20.0, "ft", 2.0).unitsPerUserSpaceUnit, 40.0 / 72.0);
    QVERIFY(!WireScale::fromPaperScale(0.0, 20.0, "ft", 1.0).isValid());
    QVERIFY(!WireScale::fromPaperScale(1.0, 0.0, "ft", 1.0).isValid());

    auto feet = [](const char* unit) { WireScale s; s.unit = unit; return s.feetPerUnit(); };
    QCOMPARE(feet("ft"), 1.0);
    QCOMPARE(feet("'"), 1.0);
    QCOMPARE(feet("in"), 1.0 / 12.0);
    QCOMPARE(feet("yd"), 3.0);
    QCOMPARE(feet("mi"), 5280.0);
    QCOMPARE(feet("m"), 1.0 / 0.3048);
    QCOMPARE(feet("cm"), 0.01 / 0.3048);
    QCOMPARE(feet("mm"), 0.001 / 0.3048);
    QCOMPARE(feet("km"), 1000.0 / 0.3048);
    QCOMPARE(feet("furlong"), 0.0);

    // Unknown unit makes the scale unusable
    WireScale unknown;
    unknown.unitsPerUserSpaceUnit = 1.0;
    unknown.unit = "parsec";
    QVERIFY(!unknown.isValid());

    WireRun run;
    run.points << QPointF(0, 0) << QPointF(72, 0) << QPointF(72, 144);
    QCOMPARE(run.getPaperLength(), 216.0);
    QCOMPARE(run.getLengthInFeet(), 0.0);
    run.scale = scale;
    QCOMPARE(run.getLengthInFeet(), 60.0);
    run.scale = WireScale::fromPaperScale(1.0, 10.0, "m", 1.0);
    QCOMPARE(run.getLengthInFeet(), 30.0 / 0.3048);
}

void LightingToolsTest::wireRunsAndTotals()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page1 = builder.appendPage(QRectF(0, 0, 2592, 1728));
    const PDFObjectReference page2 = builder.appendPage(QRectF(0, 0, 2592, 1728));
    builder.build();

    // 1 in = 20 ft: 72 units are 20 feet
    const WireScale scale = WireScale::fromPaperScale(1.0, 20.0, "ft", 1.0);
    const PDFObjectReference run1 = WireTakeoff::createRun(&builder, page1, QPolygonF({ QPointF(0, 0), QPointF(360, 0) }), "2", 3, 3, scale);       // 100 ft
    WireTakeoff::createRun(&builder, page2, QPolygonF({ QPointF(0, 0), QPointF(0, 180), QPointF(180, 180) }), "2", 2, 4, scale);                   // 100 ft
    WireTakeoff::createRun(&builder, page1, QPolygonF({ QPointF(0, 100), QPointF(720, 100) }), "10", 1, 3, scale);                                 // 200 ft
    WireTakeoff::createRun(&builder, page1, QPolygonF({ QPointF(0, 200), QPointF(72, 200) }), "B", 0, 0, scale);                                   // 20 ft, default conductors
    WireTakeoff::createRun(&builder, page2, QPolygonF({ QPointF(0, 300), QPointF(72, 300) }), "3", 1, 3, WireScale());                             // no scale

    // Measured polyline of the measuring tools (no circuit), angle measurement and a plain polyline are not runs
    const PDFObjectReference measured = builder.createAnnotationPolyline(page1, QPolygonF({ QPointF(0, 400), QPointF(36, 400), QPointF(36, 436) }), 1.0, QColor(), Qt::black,
                                                                         "author", "subject", "contents", AnnotationLineEnding::None, AnnotationLineEnding::None);
    const PDFObjectReference angle = builder.createAnnotationPolyline(page1, QPolygonF({ QPointF(0, 500), QPointF(36, 500), QPointF(36, 536) }), 1.0, QColor(), Qt::black,
                                                                      "author", "subject", "contents", AnnotationLineEnding::None, AnnotationLineEnding::None);
    builder.createAnnotationPolyline(page1, QPolygonF({ QPointF(0, 600), QPointF(36, 600) }), 1.0, QColor(), Qt::black,
                                     "author", "subject", "contents", AnnotationLineEnding::None, AnnotationLineEnding::None);
    PDFDocument document = builder.build();

    const PDFObject measure = document.getDictionaryFromObject(document.getObjectByReference(run1))->get("Measure");
    document = modify(document, [&](PDFDocumentBuilder* modifyBuilder)
    {
        for (PDFObjectReference reference : { measured, angle })
        {
            PDFObjectFactory factory;
            factory.beginDictionary();
            factory.beginDictionaryItem("Measure");
            factory << measure;
            factory.endDictionaryItem();
            if (reference == measured)
            {
                factory.beginDictionaryItem(PDFPolygonalGeometryAnnotation::MEASURED_QUANTITY_KEY);
                factory << WrapName(PDFPolygonalGeometryAnnotation::MEASURED_LENGTH);
                factory.endDictionaryItem();
            }
            factory.endDictionary();
            modifyBuilder->mergeTo(reference, factory.takeObject());
        }
    });

    QVERIFY(WireTakeoff::scan(nullptr).empty());
    const WireRuns runs = WireTakeoff::scan(&document);
    QCOMPARE(runs.size(), size_t(6));
    QCOMPARE(runs[0].annotation, run1);
    QCOMPARE(runs[0].circuit, QString("2"));
    QCOMPARE(runs[0].fixtures, 3);
    QCOMPARE(runs[0].conductors, 3);
    QCOMPARE(runs[0].pageIndex, PDFInteger(0));
    QCOMPARE(runs[0].scale.unit, QString("ft"));
    QVERIFY(qAbs(runs[0].getLengthInFeet() - 100.0) < 1e-9);
    QCOMPARE(runs[0].scale.ratio, QString("1 in = 20 ft"));

    const auto measuredRun = std::find_if(runs.cbegin(), runs.cend(), [&](const WireRun& run) { return run.annotation == measured; });
    QVERIFY(measuredRun != runs.cend());
    QVERIFY(measuredRun->circuit.isEmpty());
    QVERIFY(qAbs(measuredRun->getLengthInFeet() - 20.0) < 1e-9);
    QVERIFY(std::none_of(runs.cbegin(), runs.cend(), [&](const WireRun& run) { return run.annotation == angle; }));

    // The run annotation is a measured polyline, its contents describe it
    const QString runContents = contents(document, run1);
    QCOMPARE(runContents, QString("Circuit 2: 100.0 ft, 3 fixture(s)"));

    WireTakeoffSettings settings;
    settings.dropLength = 10.0;
    settings.wastePercent = 10.0;
    settings.defaultConductors = 2;

    const WireCircuitTotals totals = WireTakeoff::createTotals(runs, settings);
    QCOMPARE(totals.size(), size_t(4));

    // Natural order of the circuits, runs without a circuit are the last ones, runs without a scale are left out
    QCOMPARE(totals[0].circuit, QString("2"));
    QCOMPARE(totals[1].circuit, QString("10"));
    QCOMPARE(totals[2].circuit, QString("B"));
    QCOMPARE(totals[3].circuit, WireTakeoff::getUnassignedCircuitName());

    // Circuit 2: two runs of 100 ft, 5 fixtures, 50 ft of drops, 3 and 4 conductors
    QCOMPARE(totals[0].runs, 2);
    QCOMPARE(totals[0].fixtures, 5);
    QVERIFY(qAbs(totals[0].runLength - 200.0) < 1e-9);
    QVERIFY(qAbs(totals[0].dropLength - 50.0) < 1e-9);
    QVERIFY(qAbs(totals[0].conductorLength - 250.0 * 1.1) < 1e-9);
    QVERIFY(qAbs(totals[0].wireLength - (130.0 * 1.1 * 3 + 120.0 * 1.1 * 4)) < 1e-9);
    QCOMPARE(totals[0].conductors, 4);

    // Circuit B has no count of its own, the default count is used
    QCOMPARE(totals[2].conductors, 2);
    QVERIFY(qAbs(totals[2].wireLength - 20.0 * 1.1 * 2) < 1e-9);

    QCOMPARE(WireTakeoff::getCircuitColor("1"), WireTakeoff::getCircuitColor("9"));
    QVERIFY(WireTakeoff::getCircuitColor("1") != WireTakeoff::getCircuitColor("2"));
    QCOMPARE(WireTakeoff::getCircuitColor("LP-1"), WireTakeoff::getCircuitColor("lp-1"));
    QCOMPARE(WireTakeoff::getCircuitColor(QString()), QColor(96, 96, 96));
}

void LightingToolsTest::wireTakeoffTable()
{
    WireCircuitTotal total;
    total.circuit = "1";
    total.runs = 2;
    total.fixtures = 4;
    total.runLength = 300.0;
    total.dropLength = 40.0;
    total.conductorLength = 374.0;
    total.wireLength = 1122.0;
    total.conductors = 3;

    WireTakeoffSettings settings;
    settings.dropLength = 10.0;
    settings.wastePercent = 10.0;

    LightingTable table = WireTakeoff::createTable({ total, total }, settings);
    QCOMPARE(table.title, QString("WIRE TAKEOFF (DROP 10 ft PER FIXTURE, WASTE 10%)"));
    QCOMPARE(table.rows.size(), size_t(4));
    QCOMPARE(table.rows[0].cells, (QStringList{ "Circuit", "Fixtures", "Conduit (ft)", "Drops (ft)", "Per Cond. (ft)", "Cond.", "Total Wire (ft)" }));
    QCOMPARE(table.rows[1].cells, (QStringList{ "1", "4", "300", "40", "374", "3", "1122" }));
    QCOMPARE(table.rows[3].cells, (QStringList{ "Total", "8", "600", "80", "748", "", "2244" }));
    QVERIFY(table.rows[3].bold);

    settings.metric = true;
    table = WireTakeoff::createTable({ total }, settings);
    QCOMPARE(table.title, QString("WIRE TAKEOFF (DROP 3 m PER FIXTURE, WASTE 10%)"));
    QCOMPARE(table.rows[0].cells[2], QString("Conduit (m)"));
    QCOMPARE(table.rows[1].cells[2], QString("91"));

    table = WireTakeoff::createTable({}, WireTakeoffSettings());
    QCOMPARE(table.rows.size(), size_t(2));
    QCOMPARE(table.rows[1].cells[0], QString("Total"));
}

void LightingToolsTest::wireScaleOfTheDrawing()
{
    // Viewport of the drawing with its own scale (1 unit = 0.5 ft) in the lower half of the page
    const QByteArray viewport = "/VP [<< /Type /Viewport /BBox [0 0 600 400] /Measure << /Type /Measure /Subtype /RL /R (1 in = 36 ft)"
                                " /X [<< /Type /NumberFormat /U (ft) /C 0.5 >>] /D [<< /Type /NumberFormat /U (ft) /C 1 >>]"
                                " /A [<< /Type /NumberFormat /U (sq ft) /C 1 >>] >> >>]";
    PDFDocument document = readPdf(createPdf(QByteArray(), QSizeF(600, 800), 0, viewport));

    WireScale scale = WireTakeoff::findScale(&document, 0, QPointF(100, 100));
    QVERIFY(scale.isValid());
    QCOMPARE(scale.unitsPerUserSpaceUnit, 0.5);
    QCOMPARE(scale.unit, QString("ft"));
    QCOMPARE(scale.ratio, QString("1 in = 36 ft"));

    // Outside of the viewport nothing is known
    QVERIFY(!WireTakeoff::findScale(&document, 0, QPointF(100, 600)).isValid());
    QVERIFY(!WireTakeoff::findScale(&document, 5, QPointF(100, 600)).isValid());
    QVERIFY(!WireTakeoff::findScale(nullptr, 0, QPointF(100, 600)).isValid());

    // A run measured on the page gives the scale of the page
    const WireScale runScale = WireScale::fromPaperScale(1.0, 30.0, "ft", 1.0);
    document = modify(document, [&](PDFDocumentBuilder* builder)
    {
        WireTakeoff::createRun(builder, document.getCatalog()->getPage(0)->getPageReference(), QPolygonF({ QPointF(10, 600), QPointF(100, 600) }), "1", 1, 3, runScale);
    });
    scale = WireTakeoff::findScale(&document, 0, QPointF(100, 600));
    QVERIFY(scale.isValid());
    QCOMPARE(scale.unitsPerUserSpaceUnit, runScale.unitsPerUserSpaceUnit);

    // The viewport has priority
    QCOMPARE(WireTakeoff::findScale(&document, 0, QPointF(100, 100)).unitsPerUserSpaceUnit, 0.5);
}

void LightingToolsTest::takeoffTablesFollowTheRuns()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 2592, 1728));
    builder.build();

    const WireScale scale = WireScale::fromPaperScale(1.0, 20.0, "ft", 1.0);
    WireTakeoff::createRun(&builder, page, QPolygonF({ QPointF(0, 0), QPointF(360, 0) }), "1", 2, 3, scale);
    WireTakeoffSettings settings;
    settings.wastePercent = 0.0;
    settings.dropLength = 10.0;

    PDFDocument document = builder.build();
    PDFObjectReference table;
    document = modify(document, [&](PDFDocumentBuilder* modifyBuilder)
    {
        table = LightingTableWriter::createTable(modifyBuilder, page, PageRotation::None, QPointF(1000, 1000),
                                                 WireTakeoff::createTable(WireTakeoff::createTotals(WireTakeoff::scan(&document), settings), settings),
                                                 LightingTableKind::WireTakeoff, LightingLegendScope::Sheet, 12.0);
    });
    QVERIFY(contents(document, table).contains("1\t2\t100\t20\t120\t3\t360"));

    document = modify(document, [&](PDFDocumentBuilder* modifyBuilder)
    {
        WireTakeoff::createRun(modifyBuilder, page, QPolygonF({ QPointF(0, 100), QPointF(720, 100) }), "1", 1, 3, scale);
        QCOMPARE(LightingTools::updateTables(modifyBuilder, {}, settings), 1);
    });
    QVERIFY(contents(document, table).contains("1\t3\t300\t30\t330\t3\t990"));
}

void LightingToolsTest::tablePositionNextToArea()
{
    const QRectF pageBox(0, 0, 1000, 800);
    const QSizeF size(200, 100);
    const QPolygonF area = rect(100, 300, 200, 200);

    // Right of the area, top aligned with the area, gap of a half of the font size (8 points on this page)
    QCOMPARE(LightingTools::getTablePositionNextToArea(area, size, pageBox, PageRotation::None), QPointF(304, 500));

    // No space on the right: left of the area
    QCOMPARE(LightingTools::getTablePositionNextToArea(rect(700, 300, 250, 200), size, pageBox, PageRotation::None), QPointF(496, 500));

    // No space on either side: kept on the page
    const QPointF inside = LightingTools::getTablePositionNextToArea(rect(10, 300, 980, 200), size, pageBox, PageRotation::None);
    QVERIFY(pageBox.contains(LightingTableWriter::getAnnotationRect(inside, size, PageRotation::None)));

    // Area at the bottom: the table stays on the page
    const QPointF low = LightingTools::getTablePositionNextToArea(rect(100, 0, 100, 40), size, pageBox, PageRotation::None);
    QVERIFY(pageBox.contains(LightingTableWriter::getAnnotationRect(low, size, PageRotation::None)));

    // Rotated pages: the table is right of the area as displayed, and on the page
    for (PageRotation rotation : { PageRotation::Rotate90, PageRotation::Rotate180, PageRotation::Rotate270 })
    {
        const QPointF topLeft = LightingTools::getTablePositionNextToArea(area, size, pageBox, rotation);
        const QRectF tableRect = LightingTableWriter::getAnnotationRect(topLeft, size, rotation);
        QVERIFY(pageBox.contains(tableRect));
        QVERIFY(!tableRect.intersects(area.boundingRect()));
    }
}

void LightingToolsTest::shapeToolArea()
{
    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 400, 400));
    LightingFixture fixture(builder.build());

    QAction action;
    action.setCheckable(true);
    LightingShapeTool tool(fixture.widget.getDrawWidgetProxy(), LightingShapeTool::Mode::Area, &action, nullptr);
    QCOMPARE(tool.getMode(), LightingShapeTool::Mode::Area);
    QSignalSpy spy(&tool, &LightingShapeTool::shapePicked);

    // Dragged box
    fixture.drag(&tool, QPointF(100, 300), QPointF(200, 200));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.first().at(0).value<PDFInteger>(), PDFInteger(0));
    const QPolygonF box = spy.first().at(1).value<QPolygonF>();
    QCOMPARE(box.size(), qsizetype(4));
    const QRectF boxRect = box.boundingRect();
    QVERIFY(qAbs(boxRect.left() - 100) < 2 && qAbs(boxRect.right() - 200) < 2);
    QVERIFY(qAbs(boxRect.top() - 200) < 2 && qAbs(boxRect.bottom() - 300) < 2);

    // Polygon: three clicks and Enter, with a removed misplaced corner
    spy.clear();
    fixture.click(&tool, QPointF(50, 50));
    fixture.click(&tool, QPointF(150, 50));
    fixture.click(&tool, QPointF(390, 390));
    QCOMPARE(tool.getPoints().size(), qsizetype(3));
    QCOMPARE(tool.getPageIndex(), PDFInteger(0));
    fixture.key(&tool, Qt::Key_Backspace);
    QCOMPARE(tool.getPoints().size(), qsizetype(2));

    // Too few corners
    fixture.key(&tool, Qt::Key_Return);
    QCOMPARE(spy.count(), 0);

    fixture.click(&tool, QPointF(100, 150));
    fixture.key(&tool, Qt::Key_Return);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.first().at(1).value<QPolygonF>().size(), qsizetype(3));
    QVERIFY(tool.getPoints().isEmpty());

    // Esc cancels
    spy.clear();
    fixture.click(&tool, QPointF(50, 50));
    fixture.click(&tool, QPointF(150, 50));
    fixture.key(&tool, Qt::Key_Escape);
    QVERIFY(tool.getPoints().isEmpty());
    QCOMPARE(tool.getPageIndex(), PDFInteger(-1));
    QCOMPARE(spy.count(), 0);

    // Keys are not shortcuts only while a shape is being picked
    QKeyEvent enter(QEvent::ShortcutOverride, Qt::Key_Return, Qt::NoModifier);
    tool.shortcutOverrideEvent(&fixture.widget, &enter);
    QVERIFY(!enter.isAccepted());
    fixture.click(&tool, QPointF(50, 50));
    QKeyEvent enter2(QEvent::ShortcutOverride, Qt::Key_Return, Qt::NoModifier);
    tool.shortcutOverrideEvent(&fixture.widget, &enter2);
    QVERIFY(enter2.isAccepted());
    QKeyEvent other(QEvent::ShortcutOverride, Qt::Key_K, Qt::NoModifier);
    tool.shortcutOverrideEvent(&fixture.widget, &other);
    QVERIFY(!other.isAccepted());
    tool.cancelShape();
}

void LightingToolsTest::shapeToolPolygonAndPolyline()
{
    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 400, 400));
    LightingFixture fixture(builder.build());

    QAction action;
    action.setCheckable(true);
    LightingShapeTool tool(fixture.widget.getDrawWidgetProxy(), LightingShapeTool::Mode::Polyline, &action, nullptr);
    QSignalSpy spy(&tool, &LightingShapeTool::shapePicked);

    QStringList labels;
    tool.setLabelProvider([&labels](PDFInteger, const QPolygonF& shape) { labels << QString::number(shape.size()); return QString("label"); });
    tool.setColor(Qt::red);

    // Polyline finished by a double click (the first click of the double click adds the point)
    fixture.click(&tool, QPointF(50, 50));
    fixture.click(&tool, QPointF(150, 50));
    fixture.click(&tool, QPointF(150, 150));
    fixture.mouse(&tool, QEvent::MouseButtonDblClick, fixture.device(QPointF(150, 150)));
    QCOMPARE(spy.count(), 1);
    const QPolygonF polyline = spy.first().at(1).value<QPolygonF>();
    QCOMPARE(polyline.size(), qsizetype(3));
    QVERIFY(QLineF(polyline[1], QPointF(150, 50)).length() < 2.0);

    // A single point is not a run
    spy.clear();
    fixture.click(&tool, QPointF(50, 50));
    tool.finishShape();
    QCOMPARE(spy.count(), 0);

    // Right click finishes
    fixture.click(&tool, QPointF(250, 50));
    fixture.mouse(&tool, QEvent::MouseButtonPress, fixture.device(QPointF(250, 250)), Qt::RightButton);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.first().at(1).value<QPolygonF>().size(), qsizetype(2));

    // A click moving the mouse a little is a click (its point was lost), it places the point,
    // where the button was pressed
    spy.clear();
    for (const QPointF& point : { QPointF(50, 50), QPointF(150, 50) })
    {
        const QPoint press = fixture.device(point);
        fixture.mouse(&tool, QEvent::MouseButtonPress, press);
        fixture.mouse(&tool, QEvent::MouseMove, press + QPoint(4, 3));
        fixture.mouse(&tool, QEvent::MouseButtonRelease, press + QPoint(4, 3));
    }
    QCOMPARE(tool.getPoints().size(), qsizetype(2));
    QVERIFY(QLineF(tool.getPoints()[1], QPointF(150, 50)).length() < 2.0);
    tool.cancelShape();

    // Right click without a shape is left to the context menu
    QMouseEvent rightPress(QEvent::MouseButtonPress, fixture.device(QPointF(50, 50)), fixture.widget.mapToGlobal(fixture.device(QPointF(50, 50))), Qt::RightButton, Qt::RightButton, Qt::NoModifier);
    rightPress.ignore();
    tool.mousePressEvent(&fixture.widget, &rightPress);
    QVERIFY(!rightPress.isAccepted());

    // Drawing of the live shape uses the label provider
    fixture.click(&tool, QPointF(50, 50));
    fixture.mouse(&tool, QEvent::MouseMove, fixture.device(QPointF(100, 100)), Qt::NoButton);
    QImage image(400, 400, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    QPainter painter(&image);
    PDFTextLayoutGetter getter(nullptr, 0);
    QList<PDFRenderError> errors;
    tool.drawPage(&painter, 0, nullptr, getter, QTransform(), PDFColorConvertor(), errors);
    painter.end();
    QVERIFY(!labels.isEmpty());
    QCOMPARE(labels.back(), QString("2"));
    QVERIFY(image != QImage());

    // Clicking another sheet starts a new shape
    tool.removeLastPoint();
    QVERIFY(tool.getPoints().isEmpty());
}

void LightingToolsTest::shapeToolPoint()
{
    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 400, 400));
    LightingFixture fixture(builder.build());

    QAction action;
    action.setCheckable(true);
    LightingShapeTool tool(fixture.widget.getDrawWidgetProxy(), LightingShapeTool::Mode::Point, &action, nullptr);
    QSignalSpy spy(&tool, &LightingShapeTool::shapePicked);

    fixture.click(&tool, QPointF(120, 80));
    QCOMPARE(spy.count(), 1);
    const QPolygonF point = spy.first().at(1).value<QPolygonF>();
    QCOMPARE(point.size(), qsizetype(1));
    QVERIFY(QLineF(point.front(), QPointF(120, 80)).length() < 2.0);

    // Keys do nothing without a shape
    QKeyEvent event(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    event.ignore();
    tool.keyPressEvent(&fixture.widget, &event);
    QVERIFY(!event.isAccepted());

    // Click outside of the pages
    spy.clear();
    fixture.mouse(&tool, QEvent::MouseButtonPress, QPoint(-500, -500));
    fixture.mouse(&tool, QEvent::MouseButtonRelease, QPoint(-500, -500));
    QCOMPARE(spy.count(), 0);
}

void LightingToolsTest::placeLegendByClick()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 400, 400));
    builder.build();
    const FixtureType a1 = type("A1", FixtureMarkerShape::Circle, Qt::red, "Area light");
    FixtureCountEditor::createMarker(&builder, page, QPointF(50, 50), 12.0, a1);
    FixtureCountEditor::createMarker(&builder, page, QPointF(80, 50), 12.0, a1);
    LightingFixture fixture(builder.build());
    fixture.types = { a1 };

    QVERIFY(fixture.action("lighting_PlaceSheetLegendAction")->isEnabled());
    fixture.action("lighting_PlaceSheetLegendAction")->trigger();
    LightingShapeTool* tool = fixture.activeTool();
    QVERIFY(tool);
    QCOMPARE(tool->getMode(), LightingShapeTool::Mode::Point);

    fixture.click(tool, QPointF(200, 350));
    QCOMPARE(fixture.modificationCount, 1);
    QVERIFY(!fixture.tools.getActiveTool());

    const LightingTableAnnotations legends = LightingTableWriter::scan(fixture.document.data(), LightingTableKind::Legend);
    QCOMPARE(legends.size(), size_t(1));
    QCOMPARE(legends.front().scope, LightingLegendScope::Sheet);
    QVERIFY(QLineF(LightingTableWriter::getTopLeft(legends.front().rect, PageRotation::None), QPointF(200, 350)).length() < 2.0);
    QCOMPARE(contents(*fixture.document, legends.front().annotation), QString("FIXTURE COUNT - PAGE 1\nType\tDescription\tQty\nA1\tArea light\t2\nTotal\t\t2"));

    // Set legend
    fixture.action("lighting_PlaceSetLegendAction")->trigger();
    fixture.click(fixture.activeTool(), QPointF(20, 350));
    QCOMPARE(LightingTableWriter::scan(fixture.document.data(), LightingTableKind::Legend).size(), size_t(2));
    QCOMPARE(LightingTableWriter::scan(fixture.document.data(), LightingTableKind::Legend).back().scope, LightingLegendScope::Document);

    // Update after a marker was deleted as an ordinary annotation
    PDFDocument changed = modify(*fixture.document, [&](PDFDocumentBuilder* modifyBuilder)
    {
        FixtureCountEditor::removeMarker(modifyBuilder, fixture.document.data(), FixtureCountData::scan(fixture.document.data()).getMarkers().front());
    });
    fixture.document = PDFDocumentPointer(new PDFDocument(changed));
    fixture.apply(PDFModifiedDocument(fixture.document, nullptr));
    fixture.action("lighting_UpdateTablesAction")->trigger();
    QCOMPARE(fixture.modificationCount, 3);
    QVERIFY(contents(*fixture.document, legends.front().annotation).endsWith("Total\t\t1"));

    // Actions are disabled without a document
    fixture.lighting.setDocument(nullptr);
    QVERIFY(!fixture.action("lighting_PlaceSheetLegendAction")->isEnabled());
    QCOMPARE(fixture.lighting.getActions().size(), size_t(13));

    // The submittal package does not need a document
    QVERIFY(fixture.action("lighting_SubmittalPackageAction")->isEnabled());
}

void LightingToolsTest::footcandleToolPlacesTable()
{
    QByteArray content;
    content += "BT /F1 8 Tf 100 500 Td (1.0   2.0   3.0) Tj ET\n";
    content += "BT /F1 8 Tf 100 480 Td (4.0   0.0   6.0) Tj ET\n";
    LightingFixture fixture(readPdf(createPdf(content, QSizeF(800, 800))));

    QAction* action = fixture.action("lighting_FootcandleStatsAction");
    QVERIFY(action->isCheckable());
    action->trigger();
    LightingShapeTool* tool = fixture.activeTool();
    QVERIFY(tool);
    QCOMPARE(tool->getMode(), LightingShapeTool::Mode::Area);

    // The dialog shows the statistics, the zeros are left out, the table is placed
    QString average;
    handleNextDialog([&average](QDialog* dialog)
    {
        dialog->findChild<QCheckBox*>("ignoreZerosCheckBox")->setChecked(true);
        dialog->findChild<QLineEdit*>("labelEdit")->setText("Lot A");
        average = dialog->findChild<QLabel*>("averageLabel")->text();
        dialog->findChild<QPushButton*>("placeButton")->click();
    });
    fixture.drag(tool, QPointF(90, 520), QPointF(200, 470));

    QCOMPARE(average, QString("3.2 fc"));
    QCOMPARE(fixture.modificationCount, 1);
    const LightingTableAnnotations tables = LightingTableWriter::scan(fixture.document.data(), LightingTableKind::FootcandleStats);
    QCOMPARE(tables.size(), size_t(1));
    QCOMPARE(contents(*fixture.document, tables.front().annotation),
             QString("CALCULATION SUMMARY\nArea\tAvg (fc)\tMax (fc)\tMin (fc)\tAvg:Min\tMax:Min\tPoints\nLot A\t3.2\t6.0\t1.0\t3.2:1\t6.0:1\t5"));
    QVERIFY(tables.front().rect.left() > 200.0);

    // The tool stays active for the next area; an area without values is reported
    QCOMPARE(fixture.activeTool(), tool);
    fixture.drag(tool, QPointF(500, 500), QPointF(600, 400));
    QCOMPARE(fixture.modificationCount, 1);
}

void LightingToolsTest::codeCheckToolReadsTable()
{
    QByteArray content;
    content += "BT /F1 10 Tf 500 400 Td (Calculation Summary) Tj ET\n";
    content += "BT /F1 8 Tf 500 385 Td (Label) Tj ET\n";
    content += "BT /F1 8 Tf 600 385 Td (Avg) Tj ET\n";
    content += "BT /F1 8 Tf 640 385 Td (Max) Tj ET\n";
    content += "BT /F1 8 Tf 680 385 Td (Min) Tj ET\n";
    content += "BT /F1 8 Tf 500 372 Td (Parking) Tj ET\n";
    content += "BT /F1 8 Tf 600 372 Td (2.0) Tj ET\n";
    content += "BT /F1 8 Tf 640 372 Td (6.0) Tj ET\n";
    content += "BT /F1 8 Tf 680 372 Td (0.5) Tj ET\n";
    content += "BT /F1 8 Tf 500 359 Td (Drive) Tj ET\n";
    content += "BT /F1 8 Tf 600 359 Td (1.2) Tj ET\n";
    content += "BT /F1 8 Tf 640 359 Td (9.6) Tj ET\n";
    content += "BT /F1 8 Tf 680 359 Td (0.2) Tj ET\n";
    LightingFixture fixture(readPdf(createPdf(content, QSizeF(1224, 792))));

    QAction* action = fixture.action("lighting_CodeCheckAction");
    QVERIFY(action);
    QVERIFY(action->isCheckable());
    QVERIFY(action->isEnabled());
    action->trigger();
    LightingShapeTool* tool = fixture.activeTool();
    QVERIFY(tool);
    QCOMPARE(tool->getMode(), LightingShapeTool::Mode::Area);

    // The dialog shows the areas of the table checked against the chosen preset
    QString source;
    QString parkingResult;
    QString driveResult;
    QString summary;
    handleNextDialog([&](QDialog* dialog)
    {
        source = dialog->findChild<QLabel*>("sourceLabel")->text();
        QComboBox* presets = dialog->findChild<QComboBox*>("presetComboBox");
        presets->setCurrentIndex(presets->findData(2)); // uniformity Avg:Min 4:1, Max:Min 20:1
        QTableWidget* areas = dialog->findChild<QTableWidget*>("areasTable");
        parkingResult = areas->item(0, 6)->text();
        driveResult = areas->item(1, 6)->text();
        summary = dialog->findChild<QLabel*>("summaryLabel")->text();
        dialog->findChild<QPushButton*>("placeButton")->click();
    });
    fixture.drag(tool, QPointF(490, 415), QPointF(720, 350));

    QVERIFY(source.contains("statistics table"));
    QVERIFY(source.contains("sheet: 2."));
    QCOMPARE(parkingResult, QString("PASS"));
    QCOMPARE(driveResult, QString("FAIL: Avg:Min 6.0:1 > 4.0:1, Max:Min 48.0:1 > 20.0:1"));
    QCOMPARE(summary, QString("Pass: 1, Fail: 1"));

    QCOMPARE(fixture.modificationCount, 1);
    const LightingTableAnnotations tables = LightingTableWriter::scan(fixture.document.data(), LightingTableKind::CodeCheck);
    QCOMPARE(tables.size(), size_t(1));
    const QString text = contents(*fixture.document, tables.front().annotation);
    QVERIFY(text.startsWith("LIGHTING CODE CHECK - Ordinance uniformity (Avg:Min 4:1, Max:Min 20:1)\n"));
    QVERIFY(text.contains("Parking\t2.0\t6.0\t0.5\t4.0:1\t12.0:1\tPASS"));
    QVERIFY(text.contains("Drive\t1.2\t9.6\t0.2\t6.0:1\t48.0:1\tFAIL (Avg:Min, Max:Min)"));
    QVERIFY(!tables.front().rect.intersects(QRectF(490, 350, 230, 65)));

    // The chosen preset is remembered for the next check; a box without values
    // opens the dialog for typed values
    QCOMPARE(fixture.activeTool(), tool);
    QString emptySource;
    bool placeEnabled = true;
    QString typedResult;
    handleNextDialog([&](QDialog* dialog)
    {
        emptySource = dialog->findChild<QLabel*>("sourceLabel")->text();
        QComboBox* presets = dialog->findChild<QComboBox*>("presetComboBox");
        QCOMPARE(presets->currentData().toInt(), 2);
        placeEnabled = dialog->findChild<QPushButton*>("placeButton")->isEnabled();

        dialog->findChild<QPushButton*>("addAreaButton")->click();
        QTableWidget* areas = dialog->findChild<QTableWidget*>("areasTable");
        QCOMPARE(areas->rowCount(), 1);
        areas->item(0, 0)->setText("North Lot");
        areas->item(0, 1)->setText("1.5");
        areas->item(0, 2)->setText("4.5");
        areas->item(0, 3)->setText("0,5");
        typedResult = areas->item(0, 6)->text();
        dialog->findChild<QPushButton*>("placeButton")->click();
    });
    fixture.drag(tool, QPointF(100, 700), QPointF(200, 600));

    QVERIFY(emptySource.startsWith("No statistics table or calculation points"));
    QVERIFY(!placeEnabled);
    QCOMPARE(typedResult, QString("PASS"));
    QCOMPARE(fixture.modificationCount, 2);
    const LightingTableAnnotations allTables = LightingTableWriter::scan(fixture.document.data(), LightingTableKind::CodeCheck);
    QCOMPARE(allTables.size(), size_t(2));
    bool hasTyped = false;
    for (const LightingTableAnnotation& table : allTables)
    {
        hasTyped = hasTyped || contents(*fixture.document, table.annotation).contains("North Lot\t1.5\t4.5\t0.5\t3.0:1\t9.0:1\tPASS");
    }
    QVERIFY(hasTyped);
}

void LightingToolsTest::codeCheckToolOfCalculationPoints()
{
    // Plan without a statistics table (Devon Park): values of the calculation points
    QByteArray content;
    content += "BT /F1 8 Tf 100 500 Td (1.0   2.0   3.0) Tj ET\n";
    content += "BT /F1 8 Tf 100 480 Td (4.0   0.0   6.0) Tj ET\n";
    {
        // Zeros included (the setting is shared with the footcandle grid stats)
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
        settings.setValue("LightingTools/ignoreZeros", false);
    }
    LightingFixture fixture(readPdf(createPdf(content, QSizeF(800, 800))));

    fixture.action("lighting_CodeCheckAction")->trigger();
    LightingShapeTool* tool = fixture.activeTool();
    QVERIFY(tool);

    QString source;
    QStringList row;
    handleNextDialog([&](QDialog* dialog)
    {
        source = dialog->findChild<QLabel*>("sourceLabel")->text();
        QTableWidget* areas = dialog->findChild<QTableWidget*>("areasTable");
        QCOMPARE(areas->rowCount(), 1);
        for (int i = 0; i < 6; ++i)
        {
            row << areas->item(0, i)->text();
        }
        dialog->reject();
    });
    fixture.drag(tool, QPointF(90, 520), QPointF(200, 470));

    QVERIFY(source.contains("(6 points"));
    QVERIFY(source.contains("0.0 included"));
    QCOMPARE(row, (QStringList{ "Selected Area", "2.7", "6.0", "0.0", "Min 0", "Min 0" }));
    QCOMPARE(fixture.modificationCount, 0);

    // Footcandle grid stats: the statistics of the area (zeros left out) go to the code check
    fixture.action("lighting_FootcandleStatsAction")->trigger();
    LightingShapeTool* footcandleTool = fixture.activeTool();
    QVERIFY(footcandleTool && footcandleTool != tool);

    QStringList checkedRow;
    QString checkedSource;
    std::function<void(QDialog*)> handleCodeCheck = [&](QDialog* dialog)
    {
        if (!qobject_cast<LightingCodeCheckDialog*>(dialog))
        {
            handleNextDialog(handleCodeCheck);
            return;
        }
        checkedSource = dialog->findChild<QLabel*>("sourceLabel")->text();
        QTableWidget* areas = dialog->findChild<QTableWidget*>("areasTable");
        for (int i = 0; i < 6; ++i)
        {
            checkedRow << areas->item(0, i)->text();
        }
        dialog->findChild<QPushButton*>("placeButton")->click();
    };
    handleNextDialog([&](QDialog* dialog)
    {
        QVERIFY(qobject_cast<FootcandleStatsDialog*>(dialog));
        dialog->findChild<QCheckBox*>("ignoreZerosCheckBox")->setChecked(true);
        dialog->findChild<QLineEdit*>("labelEdit")->setText("Lot A");
        handleNextDialog(handleCodeCheck);
        dialog->findChild<QPushButton*>("codeCheckButton")->click();
    });
    fixture.drag(footcandleTool, QPointF(90, 520), QPointF(200, 470));

    QCOMPARE(checkedSource, QString("Computed from the calculation points in the area (5 points)."));
    QCOMPARE(checkedRow, (QStringList{ "Lot A", "3.2", "6.0", "1.0", "3.2:1", "6.0:1" }));
    QCOMPARE(fixture.modificationCount, 1);
    QCOMPARE(LightingTableWriter::scan(fixture.document.data(), LightingTableKind::CodeCheck).size(), size_t(1));
    QVERIFY(LightingTableWriter::scan(fixture.document.data(), LightingTableKind::FootcandleStats).empty());
}

void LightingToolsTest::scheduleToolCreatesTypes()
{
    QByteArray content;
    content += "BT /F1 8 Tf 100 680 Td (TYPE) Tj ET\n";
    content += "BT /F1 8 Tf 150 680 Td (DESCRIPTION) Tj ET\n";
    content += "BT /F1 8 Tf 100 665 Td (SA) Tj ET\n";
    content += "BT /F1 8 Tf 150 665 Td (LED AREA LIGHT) Tj ET\n";
    content += "BT /F1 8 Tf 100 650 Td (WP) Tj ET\n";
    content += "BT /F1 8 Tf 150 650 Td (WALL PACK) Tj ET\n";
    LightingFixture fixture(readPdf(createPdf(content, QSizeF(800, 800))));
    fixture.types = { type("SA", FixtureMarkerShape::Circle, Qt::red) };

    fixture.action("lighting_ReadScheduleAction")->trigger();
    LightingShapeTool* tool = fixture.activeTool();
    QVERIFY(tool);

    QString typesText;
    handleNextDialog([&typesText](QDialog* dialog)
    {
        typesText = dialog->findChild<QLabel*>("typesLabel")->text();
        dialog->findChild<QPushButton*>("createTypesButton")->click();
    });
    fixture.drag(tool, QPointF(90, 690), QPointF(400, 640));

    QCOMPARE(typesText, QString("Fixture types: SA, WP"));
    QCOMPARE(fixture.importedTypes.size(), size_t(1));
    QCOMPARE(fixture.importedTypes.front().name, QString("WP"));
    QCOMPARE(fixture.importedTypes.front().description, QString("WALL PACK"));
    QVERIFY(!fixture.tools.getActiveTool());
    QCOMPARE(fixture.modificationCount, 0);
}

void LightingToolsTest::scheduleToolOpensSubmittalPackage()
{
    QByteArray content;
    content += "BT /F1 8 Tf 100 680 Td (TYPE) Tj ET\n";
    content += "BT /F1 8 Tf 150 680 Td (DESCRIPTION) Tj ET\n";
    content += "BT /F1 8 Tf 100 665 Td (SA) Tj ET\n";
    content += "BT /F1 8 Tf 150 665 Td (LED AREA LIGHT) Tj ET\n";
    content += "BT /F1 8 Tf 100 650 Td (WP) Tj ET\n";
    content += "BT /F1 8 Tf 150 650 Td (WALL PACK) Tj ET\n";
    LightingFixture fixture(readPdf(createPdf(content, QSizeF(800, 800))));

    // Types of the schedule go to the submittal package (also types, which exist in the count)
    fixture.types = { type("SA", FixtureMarkerShape::Circle, Qt::red) };
    fixture.action("lighting_ReadScheduleAction")->trigger();
    LightingShapeTool* tool = fixture.activeTool();
    QVERIFY(tool);

    QStringList rows;
    std::function<void(QDialog*)> handleSubmittal = [&rows, &handleSubmittal](QDialog* dialog)
    {
        SubmittalPackageDialog* submittalDialog = qobject_cast<SubmittalPackageDialog*>(dialog);
        if (!submittalDialog)
        {
            handleNextDialog(handleSubmittal);
            return;
        }
        for (const pdf::PDFSubmittalItem& item : submittalDialog->getItems())
        {
            rows << item.type + ": " + item.description;
        }
        submittalDialog->reject();
    };
    handleNextDialog([&handleSubmittal](QDialog* dialog)
    {
        dialog->findChild<QPushButton*>("submittalButton")->click();
        handleNextDialog(handleSubmittal);
    });
    fixture.drag(tool, QPointF(90, 690), QPointF(400, 640));

    QCOMPARE(rows, QStringList({ "SA: LED AREA LIGHT", "WP: WALL PACK" }));
    QVERIFY(fixture.importedTypes.empty());
    QVERIFY(!fixture.tools.getActiveTool());
    QCOMPARE(fixture.modificationCount, 0);

    // The ribbon button starts with the types of the count
    rows.clear();
    handleNextDialog(handleSubmittal);
    fixture.action("lighting_SubmittalPackageAction")->trigger();
    QCOMPARE(rows, QStringList({ "SA: " }));
}

void LightingToolsTest::scheduleCheckTool()
{
    // Schedule on the top of the sheet, the plan below it
    QByteArray content;
    content += "BT /F1 8 Tf 100 680 Td (TYPE) Tj ET\n";
    content += "BT /F1 8 Tf 150 680 Td (DESCRIPTION) Tj ET\n";
    content += "BT /F1 8 Tf 300 680 Td (QTY) Tj ET\n";
    content += "BT /F1 8 Tf 100 665 Td (A1) Tj ET\n";
    content += "BT /F1 8 Tf 150 665 Td (AREA LIGHT) Tj ET\n";
    content += "BT /F1 8 Tf 300 665 Td (2) Tj ET\n";
    content += "BT /F1 8 Tf 100 650 Td (B1) Tj ET\n";
    content += "BT /F1 8 Tf 150 650 Td (BOLLARD) Tj ET\n";
    content += "BT /F1 8 Tf 300 650 Td (1) Tj ET\n";
    content += "BT /F1 8 Tf 100 635 Td (WP) Tj ET\n";
    content += "BT /F1 8 Tf 150 635 Td (WALL PACK) Tj ET\n";
    content += "BT /F1 8 Tf 300 635 Td (3) Tj ET\n";
    content += "BT /F1 8 Tf 100 300 Td (A1) Tj ET\n";
    content += "BT /F1 8 Tf 200 300 Td (A1) Tj ET\n";
    content += "BT /F1 8 Tf 300 300 Td (B4) Tj ET\n";
    content += "BT /F1 8 Tf 400 300 Td (WP) Tj ET\n";
    PDFDocument document = readPdf(createPdf(content, QSizeF(800, 800)));
    const PDFObjectReference page = document.getCatalog()->getPage(0)->getPageReference();
    document = modify(document, [&](PDFDocumentBuilder* builder)
    {
        FixtureCountEditor::createMarker(builder, page, QPointF(105, 290), 10.0, type("A1", FixtureMarkerShape::Circle, Qt::red));
        FixtureCountEditor::createMarker(builder, page, QPointF(205, 290), 10.0, type("A1", FixtureMarkerShape::Circle, Qt::red));
        FixtureCountEditor::createMarker(builder, page, QPointF(405, 290), 10.0, type("WP", FixtureMarkerShape::Square, Qt::blue));
        FixtureCountEditor::createMarker(builder, page, QPointF(505, 290), 10.0, type("XL", FixtureMarkerShape::Diamond, Qt::green));
    });
    LightingFixture fixture(std::move(document));

    QAction* action = fixture.action("lighting_ScheduleCheckAction");
    QVERIFY(action);
    QVERIFY(action->isEnabled());
    action->trigger();
    LightingShapeTool* tool = fixture.activeTool();
    QVERIFY(tool);

    QString summary;
    QString quantityColumn;
    QStringList types;
    QStringList statuses;
    int issueRows = -1;
    handleNextDialog([&](QDialog* dialog)
    {
        QVERIFY(qobject_cast<FixtureScheduleCheckDialog*>(dialog));
        summary = dialog->findChild<QLabel*>("summaryLabel")->text();
        quantityColumn = dialog->findChild<QComboBox*>("quantityColumnComboBox")->currentText();
        QTableWidget* results = dialog->findChild<QTableWidget*>("resultsTable");
        for (int i = 0; i < results->rowCount(); ++i)
        {
            types << results->item(i, 0)->text();
            statuses << results->item(i, 5)->text();
        }
        dialog->findChild<QCheckBox*>("issuesOnlyCheckBox")->setChecked(true);
        issueRows = results->rowCount();
        dialog->reject();
    });
    fixture.drag(tool, QPointF(90, 695), QPointF(400, 625));

    QCOMPARE(quantityColumn, QString("Column 3: QTY"));
    QCOMPARE(types, (QStringList{ "A1", "B1", "WP", "XL", "B4" }));
    QCOMPARE(statuses, (QStringList{ "OK", "Not on the plan", "Quantity differs", "Not in schedule", "Tag not in schedule" }));
    QCOMPARE(issueRows, 4);
    QVERIFY(summary.startsWith("4 issue(s): "));
    QVERIFY(!fixture.tools.getActiveTool());
    QCOMPARE(fixture.modificationCount, 0);

    // The same check from the Read Schedule dialog, with its columns (no quantities)
    fixture.action("lighting_ReadScheduleAction")->trigger();
    tool = fixture.activeTool();
    QVERIFY(tool);
    statuses.clear();
    handleNextDialog([&](QDialog* dialog)
    {
        QVERIFY(qobject_cast<FixtureScheduleDialog*>(dialog));
        handleNextDialog([&](QDialog* checkDialog)
        {
            QVERIFY(qobject_cast<FixtureScheduleCheckDialog*>(checkDialog));
            checkDialog->findChild<QComboBox*>("quantityColumnComboBox")->setCurrentIndex(0);
            QTableWidget* results = checkDialog->findChild<QTableWidget*>("resultsTable");
            for (int i = 0; i < results->rowCount(); ++i)
            {
                statuses << results->item(i, 5)->text();
            }
            checkDialog->reject();
        });
        dialog->findChild<QPushButton*>("checkPlanButton")->click();
    });
    fixture.drag(tool, QPointF(90, 695), QPointF(400, 625));

    QCOMPARE(statuses, (QStringList{ "OK", "Not on the plan", "OK", "Not in schedule", "Tag not in schedule" }));
    QVERIFY(!fixture.tools.getActiveTool());
    QCOMPARE(fixture.modificationCount, 0);
}

void LightingToolsTest::wireRunToolCreatesRun()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 720, 720));
    builder.build();
    const WireTakeoffSettings settings = LightingTools::loadTakeoffSettings();
    LightingTableWriter::createTable(&builder, page, PageRotation::None, QPointF(400, 700),
                                     WireTakeoff::createTable(WireCircuitTotals(), settings), LightingTableKind::WireTakeoff, LightingLegendScope::Sheet, 8.0);
    LightingFixture fixture(builder.build());

    fixture.action("lighting_WireRunAction")->trigger();
    LightingShapeTool* tool = fixture.activeTool();
    QVERIFY(tool);
    QCOMPARE(tool->getMode(), LightingShapeTool::Mode::Polyline);

    // The sheet has no scale, the scale is entered in the dialog (1 in = 10 ft)
    QString length;
    handleNextDialog([&length](QDialog* dialog)
    {
        dialog->findChild<QComboBox*>("circuitComboBox")->setCurrentText("LP-3");
        dialog->findChild<QSpinBox*>("fixturesSpinBox")->setValue(2);
        dialog->findChild<QSpinBox*>("conductorsSpinBox")->setValue(4);
        dialog->findChild<QDoubleSpinBox*>("paperInchesSpinBox")->setValue(1.0);
        dialog->findChild<QDoubleSpinBox*>("realLengthSpinBox")->setValue(10.0);
        length = dialog->findChild<QLabel*>("lengthLabel")->text();
        dialog->accept();
    });
    fixture.click(tool, QPointF(72, 72));
    fixture.click(tool, QPointF(72 + 288, 72));
    fixture.key(tool, Qt::Key_Return);

    QVERIFY(length.startsWith("40."));
    QCOMPARE(fixture.modificationCount, 1);
    const WireRuns runs = WireTakeoff::scan(fixture.document.data());
    QCOMPARE(runs.size(), size_t(1));
    QCOMPARE(runs.front().circuit, QString("LP-3"));
    QCOMPARE(runs.front().fixtures, 2);
    QCOMPARE(runs.front().conductors, 4);
    QVERIFY(qAbs(runs.front().getLengthInFeet() - 40.0) < 1.0);

    // The run belongs to the run item of the takeoff (default item, the library is empty):
    // circuit and conductors are its own values, the fixtures without markers extra drops
    QVERIFY(runs.front().takeoffRun);
    const PDFTakeoffItemAssignment assignment = PDFTakeoffItems::getAssignment(fixture.document.data(), runs.front().annotation);
    QVERIFY(assignment.run);
    QCOMPARE(assignment.id, QString(PDFTakeoffRuns::DEFAULT_RUN_ITEM_ID));
    auto findInput = [&assignment](const QString& name)
    {
        auto it = std::find_if(assignment.inputs.cbegin(), assignment.inputs.cend(), [&name](const PDFTakeoffProperty& property) { return property.name == name; });
        return it != assignment.inputs.cend() ? it->value : QString();
    };
    QCOMPARE(findInput("Circuit"), QString("LP-3"));
    QCOMPARE(findInput("Conductors"), QString("4"));
    QCOMPARE(findInput("Extra Drops"), QString("2"));
    const PDFMarkupsListItems markups = PDFMarkupsList::collect(fixture.document.data());
    const PDFTakeoffCircuitTotals circuitTotals = PDFTakeoffRuns::createCircuitTotals(markups);
    QCOMPARE(circuitTotals.size(), size_t(1));
    QCOMPARE(circuitTotals.front().drops, 2);
    QVERIFY(qAbs(runs.front().itemWireFeet - (40.0 + 2 * settings.dropLength) * (1.0 + settings.wastePercent / 100.0) * 4.0) < 1.0);

    // The takeoff table on the sheet was rewritten in the same step
    const LightingTableAnnotations tables = LightingTableWriter::scan(fixture.document.data(), LightingTableKind::WireTakeoff);
    QCOMPARE(tables.size(), size_t(1));
    QVERIFY(contents(*fixture.document, tables.front().annotation).contains("\nLP-3\t2\t"));

    // The second run uses the scale of the first one, the dialog asks no scale
    bool hasScaleField = true;
    handleNextDialog([&hasScaleField](QDialog* dialog)
    {
        hasScaleField = dialog->findChild<QDoubleSpinBox*>("paperInchesSpinBox") != nullptr;
        QCOMPARE(dialog->findChild<QComboBox*>("circuitComboBox")->currentText(), QString("LP-3"));
        dialog->reject();
    });
    fixture.click(tool, QPointF(72, 300));
    fixture.click(tool, QPointF(300, 300));
    fixture.key(tool, Qt::Key_Return);
    QVERIFY(!hasScaleField);
    QCOMPARE(fixture.modificationCount, 1);

    // Takeoff dialog: place the table on the sheet by a click
    handleNextDialog([](QDialog* dialog)
    {
        dialog->findChild<QPushButton*>("placeButton")->click();
    });
    fixture.action("lighting_WireTakeoffAction")->trigger();
    QVERIFY(fixture.activeTool());
    QCOMPARE(fixture.activeTool()->getMode(), LightingShapeTool::Mode::Point);
    fixture.click(fixture.activeTool(), QPointF(50, 650));
    QCOMPARE(fixture.modificationCount, 2);
    QCOMPARE(LightingTableWriter::scan(fixture.document.data(), LightingTableKind::WireTakeoff).size(), size_t(2));
}

void LightingToolsTest::wireRunToolDropsOfSharedFixture()
{
    // Two runs of one circuit meet at a counted fixture: the fixture is one drop of the
    // circuit, the second run does not get it back as an extra drop
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 720, 720));
    FixtureCountEditor::createMarker(&builder, page, QPointF(360, 72), 12.0, type("A1", FixtureMarkerShape::Circle, Qt::red));
    LightingFixture fixture(builder.build());

    fixture.action("lighting_WireRunAction")->trigger();
    LightingShapeTool* tool = fixture.activeTool();
    QVERIFY(tool);

    int offeredFixtures = -1;
    auto acceptDialog = [&offeredFixtures](QDialog* dialog)
    {
        dialog->findChild<QComboBox*>("circuitComboBox")->setCurrentText("LP-3");
        offeredFixtures = dialog->findChild<QSpinBox*>("fixturesSpinBox")->value();
        if (QDoubleSpinBox* paperInches = dialog->findChild<QDoubleSpinBox*>("paperInchesSpinBox"))
        {
            paperInches->setValue(1.0);
            dialog->findChild<QDoubleSpinBox*>("realLengthSpinBox")->setValue(10.0);
        }
        dialog->accept();
    };

    handleNextDialog(acceptDialog);
    fixture.click(tool, QPointF(72, 72));
    fixture.click(tool, QPointF(360, 72));
    fixture.key(tool, Qt::Key_Return);
    QCOMPARE(offeredFixtures, 1);

    offeredFixtures = -1;
    handleNextDialog(acceptDialog);
    fixture.click(tool, QPointF(360, 72));
    fixture.click(tool, QPointF(360, 400));
    fixture.key(tool, Qt::Key_Return);
    QCOMPARE(offeredFixtures, 1);

    const WireRuns runs = WireTakeoff::scan(fixture.document.data());
    QCOMPARE(runs.size(), size_t(2));
    for (const WireRun& run : runs)
    {
        const PDFTakeoffItemAssignment assignment = PDFTakeoffItems::getAssignment(fixture.document.data(), run.annotation);
        QVERIFY(std::none_of(assignment.inputs.cbegin(), assignment.inputs.cend(), [](const PDFTakeoffProperty& property) { return property.name == "Extra Drops"; }));
    }

    const PDFTakeoffCircuitTotals circuitTotals = PDFTakeoffRuns::createCircuitTotals(PDFMarkupsList::collect(fixture.document.data()));
    QCOMPARE(circuitTotals.size(), size_t(1));
    QCOMPARE(circuitTotals.front().drops, 1);
}

void LightingToolsTest::spaceToolCreatesSpace()
{
    // Measure of the sheet: one point is one foot
    PDFObjectFactory factory;
    auto createFormat = [&factory](const char* unit)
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
        factory << 1.0;
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endArray();
    };
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << WrapName("Measure");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subtype");
    factory << WrapName("RL");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("R");
    factory << QString("1 in = 72 ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("X");
    createFormat("ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("A");
    createFormat("sq ft");
    factory.endDictionaryItem();
    factory.endDictionary();

    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 720, 720));
    PDFViewport::addViewport(&builder, page, PDFViewport::createViewport(QRectF(0, 0, 720, 720), "Site", factory.takeObject(), false));
    LightingFixture fixture(builder.build());

    fixture.action("lighting_SpaceAction")->trigger();
    LightingShapeTool* tool = fixture.activeTool();
    QVERIFY(tool);
    QCOMPARE(tool->getMode(), LightingShapeTool::Mode::Area);

    // Polygon of 288 x 144 pt, the sheet has the scale 1 pt = 1 ft
    QString defaultName;
    QString areaText;
    handleNextDialog([&](QDialog* dialog)
    {
        QComboBox* nameComboBox = dialog->findChild<QComboBox*>("spaceNameComboBox");
        defaultName = nameComboBox->currentText();
        QLabel* areaLabel = dialog->findChild<QLabel*>("spaceAreaLabel");
        areaText = areaLabel ? areaLabel->text() : QString();
        nameComboBox->setCurrentText("  Lot   A ");
        dialog->accept();
    });
    fixture.click(tool, QPointF(72, 72));
    fixture.click(tool, QPointF(360, 72));
    fixture.click(tool, QPointF(360, 216));
    fixture.click(tool, QPointF(72, 216));
    fixture.key(tool, Qt::Key_Return);

    QCOMPARE(defaultName, QString("Space 1"));
    QVERIFY2(areaText.endsWith("sq ft"), qPrintable(areaText));
    QVERIFY2(QString(areaText).remove(QRegularExpression("[^0-9]")) == QString("41472"), qPrintable(areaText));
    QCOMPARE(fixture.modificationCount, 1);

    PDFSpaceList spaces = PDFSpaces::collect(fixture.document.data());
    QCOMPARE(spaces.size(), size_t(1));
    QCOMPARE(spaces.front().name, QString("Lot A"));
    QCOMPARE(spaces.front().pageIndex, PDFInteger(0));
    QVERIFY(qAbs(spaces.front().area - 288.0 * 144.0) < 1.0);
    const QColor firstColor = spaces.front().color;

    // Second space of the same name (another part of the lot) keeps the color of the lot,
    // the existing names are offered; an empty name is refused
    QStringList offeredNames;
    bool refused = false;
    handleNextDialog([&](QDialog* dialog)
    {
        QComboBox* nameComboBox = dialog->findChild<QComboBox*>("spaceNameComboBox");
        for (int i = 0; i < nameComboBox->count(); ++i)
        {
            offeredNames << nameComboBox->itemText(i);
        }
        nameComboBox->setCurrentText(QString());
        handleNextDialog([](QDialog* messageBox) { messageBox->accept(); });
        dialog->accept();
        refused = dialog->isVisible();
        nameComboBox->setCurrentText("Lot A");
        dialog->accept();
    });
    fixture.click(tool, QPointF(400, 400));
    fixture.click(tool, QPointF(500, 400));
    fixture.click(tool, QPointF(500, 500));
    fixture.key(tool, Qt::Key_Return);

    QVERIFY(refused);
    QCOMPARE(offeredNames, QStringList({ "Lot A" }));
    QCOMPARE(fixture.modificationCount, 2);
    spaces = PDFSpaces::collect(fixture.document.data());
    QCOMPARE(spaces.size(), size_t(2));
    QCOMPARE(PDFSpaces::getSpaceNames(spaces), QStringList({ "Lot A" }));
    QCOMPARE(spaces[0].color, firstColor);
    QCOMPARE(spaces[1].color, firstColor);

    // Cancelled dialog creates nothing
    handleNextDialog([](QDialog* dialog) { dialog->reject(); });
    fixture.click(tool, QPointF(100, 500));
    fixture.click(tool, QPointF(200, 500));
    fixture.click(tool, QPointF(200, 600));
    fixture.key(tool, Qt::Key_Return);
    QCOMPARE(fixture.modificationCount, 2);
    fixture.tools.setActiveTool(nullptr);

    // Rename on all sheets
    QStringList renameItems;
    QString renameText;
    handleNextDialog([&](QDialog* dialog)
    {
        QInputDialog* itemDialog = qobject_cast<QInputDialog*>(dialog);
        renameItems = itemDialog ? itemDialog->comboBoxItems() : QStringList();
        handleNextDialog([&](QDialog* textDialog)
        {
            QInputDialog* inputDialog = qobject_cast<QInputDialog*>(textDialog);
            renameText = inputDialog ? inputDialog->textValue() : QString();
            if (inputDialog)
            {
                inputDialog->setTextValue("Phase 1");
            }
            textDialog->accept();
        });
        dialog->accept();
    });
    fixture.action("lighting_RenameSpaceAction")->trigger();
    QCOMPARE(renameItems, QStringList({ "Lot A" }));
    QCOMPARE(renameText, QString("Lot A"));
    QCOMPARE(fixture.modificationCount, 3);
    QCOMPARE(PDFSpaces::getSpaceNames(PDFSpaces::collect(fixture.document.data())), QStringList({ "Phase 1" }));
}

void LightingToolsTest::footcandleDialog()
{
    FootcandleValues values;
    for (PDFReal value : { 0.0, 1.0, 2.0, 5.0 })
    {
        values.push_back(FootcandleValue{ value, QPointF(), 1 });
    }

    FootcandleSettings settings;
    settings.label = "Drive";
    FootcandleStatsDialog dialog(values, settings, nullptr);
    QCOMPARE(dialog.findChild<QLabel*>("countLabel")->text(), QString("4"));
    QCOMPARE(dialog.findChild<QLabel*>("averageLabel")->text(), QString("2.0 fc"));
    QCOMPARE(dialog.findChild<QLabel*>("minimumLabel")->text(), QString("0.0 fc"));
    QCOMPARE(dialog.findChild<QLabel*>("averageToMinimumLabel")->text(), QString("N/A"));

    dialog.findChild<QCheckBox*>("ignoreZerosCheckBox")->setChecked(true);
    dialog.findChild<QComboBox*>("unitComboBox")->setCurrentIndex(1);
    QCOMPARE(dialog.findChild<QLabel*>("countLabel")->text(), QString("3"));
    QCOMPARE(dialog.findChild<QLabel*>("averageLabel")->text(), QString("2.7 lx"));
    QCOMPARE(dialog.findChild<QLabel*>("maximumToMinimumLabel")->text(), QString("5.0:1"));

    const FootcandleSettings result = dialog.getSettings();
    QVERIFY(result.ignoreZeros);
    QCOMPARE(result.unit, QString("lx"));
    QCOMPARE(result.label, QString("Drive"));
    QCOMPARE(dialog.getText(), QString("CALCULATION SUMMARY\nArea\tAvg (lx)\tMax (lx)\tMin (lx)\tAvg:Min\tMax:Min\tPoints\nDrive\t2.7\t5.0\t1.0\t2.7:1\t5.0:1\t3"));

    // Only zeros left out: nothing to place
    FootcandleStatsDialog zeros({ FootcandleValue{ 0.0, QPointF(), 1 } }, result, nullptr);
    QVERIFY(!zeros.findChild<QPushButton*>("placeButton")->isEnabled());
    QCOMPARE(zeros.findChild<QLabel*>("averageLabel")->text(), QString("-"));
}

void LightingToolsTest::codeCheckDialog()
{
    LightingCalcArea parking;
    parking.label = "Parking";
    parking.average = 2.0;
    parking.maximum = 6.0;
    parking.minimum = 0.5;
    parking.averageToMinimum = 4.0;
    LightingCalcArea walkway;
    walkway.label = "Walkway";
    walkway.average = 1.0;
    walkway.maximum = 2.6;
    walkway.minimum = 0.1;

    LightingCriteria criteria = LightingCodeCheck::getPresets().front();
    LightingCriteria saved;
    saved.name = "My Township";
    saved.setLimit(LightingCriterion::MinimumAverage, 1.5);
    LightingCodeCheckDialog dialog({ parking, walkway }, criteria, { saved }, nullptr);

    QComboBox* presets = dialog.findChild<QComboBox*>("presetComboBox");
    QTableWidget* areas = dialog.findChild<QTableWidget*>("areasTable");
    QLabel* summary = dialog.findChild<QLabel*>("summaryLabel");
    QDoubleSpinBox* minMinimum = dialog.findChild<QDoubleSpinBox*>("minMinimumSpinBox");
    QDoubleSpinBox* maxAverageToMinimum = dialog.findChild<QDoubleSpinBox*>("maxAverageToMinimumSpinBox");
    QPushButton* deleteButton = dialog.findChild<QPushButton*>("deletePresetButton");
    QVERIFY(!dialog.findChild<QLabel*>("sourceLabel")->isVisibleTo(&dialog));

    // Preset of the targets used last time: IES basic (Min 0.2 fc, Max:Min 20:1)
    QCOMPARE(presets->currentData().toInt(), 0);
    QCOMPARE(presets->count(), int(LightingCodeCheck::getPresets().size()) + 2);
    QCOMPARE(presets->itemText(presets->count() - 1), QString("My Township"));
    QVERIFY(!deleteButton->isEnabled());
    QCOMPARE(minMinimum->value(), 0.2);
    QCOMPARE(maxAverageToMinimum->value(), 0.0);
    QCOMPARE(maxAverageToMinimum->text(), QString("Not checked"));
    QCOMPARE(areas->rowCount(), 2);
    QCOMPARE(areas->item(0, 4)->text(), QString("4.0:1"));
    QCOMPARE(areas->item(0, 6)->text(), QString("PASS"));
    QCOMPARE(areas->item(1, 6)->text(), QString("FAIL: Min 0.10 < 0.2 fc, Max:Min 26.0:1 > 20.0:1"));
    QCOMPARE(areas->item(1, 6)->foreground().color(), LightingCodeCheck::getFailColor());
    QCOMPARE(summary->text(), QString("Pass: 1, Fail: 1"));

    // A changed target makes the targets custom
    maxAverageToMinimum->setValue(3.0);
    QCOMPARE(presets->currentData().toInt(), -1);
    QCOMPARE(areas->item(0, 6)->text(), QString("FAIL: Avg:Min 4.0:1 > 3.0:1"));
    QVERIFY(dialog.getCriteria().name.isEmpty());
    QCOMPARE(dialog.getCriteria().getLimit(LightingCriterion::MaximumAverageToMinimum), 3.0);
    QCOMPARE(summary->text(), QString("Fail: 2"));

    // Saved as a preset of the user, replaced, deleted
    dialog.savePreset("  Lancaster  ");
    QCOMPARE(presets->currentText(), QString("Lancaster"));
    QVERIFY(deleteButton->isEnabled());
    QCOMPARE(dialog.getUserPresets().size(), size_t(2));
    QCOMPARE(dialog.getCriteria().name, QString("Lancaster"));
    QCOMPARE(dialog.getUserPresets().back().getLimit(LightingCriterion::MaximumAverageToMinimum), 3.0);
    maxAverageToMinimum->setValue(5.0);
    dialog.savePreset("Lancaster");
    QCOMPARE(dialog.getUserPresets().size(), size_t(2));
    QCOMPARE(dialog.getUserPresets().back().getLimit(LightingCriterion::MaximumAverageToMinimum), 5.0);
    dialog.savePreset("   ");
    QCOMPARE(dialog.getUserPresets().size(), size_t(2));

    presets->setCurrentIndex(presets->findText("My Township"));
    QCOMPARE(dialog.findChild<QDoubleSpinBox*>("minAverageSpinBox")->value(), 1.5);
    QCOMPARE(maxAverageToMinimum->value(), 0.0);
    QCOMPARE(areas->item(1, 6)->text(), QString("FAIL: Avg 1.00 < 1.5 fc"));
    dialog.deletePreset();
    QCOMPARE(dialog.getUserPresets().size(), size_t(1));
    QCOMPARE(dialog.getUserPresets().front().name, QString("Lancaster"));
    QCOMPARE(presets->currentData().toInt(), -1);
    QVERIFY(!deleteButton->isEnabled());

    // Lux: the targets and the values are converted
    presets->setCurrentIndex(presets->findData(0));
    dialog.findChild<QComboBox*>("unitComboBox")->setCurrentIndex(1);
    QVERIFY(qAbs(minMinimum->value() - 2.15) < 0.006);
    QCOMPARE(areas->horizontalHeaderItem(1)->text(), QString("Avg (lx)"));
    QCOMPARE(areas->item(0, 1)->text(), QString("22"));
    QCOMPARE(areas->item(0, 6)->text(), QString("PASS"));
    QCOMPARE(dialog.getCriteria().unit, QString("lx"));
    dialog.findChild<QComboBox*>("unitComboBox")->setCurrentIndex(0);
    QCOMPARE(areas->item(0, 1)->text(), QString("2.00"));
    QVERIFY(qAbs(minMinimum->value() - 0.2) < 0.006);

    // A value equal to the limit passes in both units (0.1 fc are 1.0764 lx, the target
    // was rounded to 1.08 lx and the area failed)
    minMinimum->setValue(0.1);
    const QString statusInFootcandles = areas->item(1, 6)->text();
    QVERIFY(!statusInFootcandles.contains("Min 0"));
    dialog.findChild<QComboBox*>("unitComboBox")->setCurrentIndex(1);
    QCOMPARE(minMinimum->value(), 1.08);
    QCOMPARE(areas->item(1, 6)->text(), statusInFootcandles);
    dialog.findChild<QComboBox*>("unitComboBox")->setCurrentIndex(0);
    QCOMPARE(minMinimum->value(), 0.1);
    QCOMPARE(areas->item(1, 6)->text(), statusInFootcandles);
    presets->setCurrentIndex(presets->findData(0));

    // Edited values: the ratio of the table is replaced by the computed one
    areas->item(0, 3)->setText("0.4");
    QCOMPARE(areas->item(0, 4)->text(), QString("5.0:1"));
    QCOMPARE(dialog.getAreas()[0].minimum, 0.4);
    areas->item(0, 0)->setText("Lot B");
    QCOMPARE(dialog.getAreas()[0].label, QString("Lot B"));
    areas->item(1, 5)->setText("15:1");
    QCOMPARE(dialog.getAreas()[1].maximumToMinimum, 15.0);
    areas->item(1, 3)->setText("x");
    QVERIFY(std::isnan(dialog.getAreas()[1].minimum));
    QCOMPARE(areas->item(1, 3)->text(), QString("-"));
    QCOMPARE(areas->item(1, 6)->text(), QString("CHECK: Min missing, Max:Min missing"));
    QCOMPARE(summary->text(), QString("Pass: 1, Missing values: 1"));

    // Areas added and removed
    dialog.findChild<QPushButton*>("addAreaButton")->click();
    QCOMPARE(areas->rowCount(), 3);
    QCOMPARE(areas->item(2, 0)->text(), QString("Area 3"));
    areas->setCurrentCell(1, 0);
    dialog.findChild<QPushButton*>("removeAreaButton")->click();
    QCOMPARE(dialog.getAreas().size(), size_t(2));
    QCOMPARE(dialog.getAreas()[1].label, QString("Area 3"));

    QVERIFY(dialog.getText().startsWith("LIGHTING CODE CHECK - IES RP-20 parking, basic (Min 0.2 fc, Max:Min 20:1)\n"));
    QVERIFY(dialog.getText().contains("Lot B\t2.00\t6.00\t0.40\t5.0:1\t15.0:1\tPASS"));

    // No targets: nothing to place
    presets->setCurrentIndex(0);
    minMinimum->setValue(0.0);
    dialog.findChild<QDoubleSpinBox*>("maxMaximumToMinimumSpinBox")->setValue(0.0);
    QVERIFY(!dialog.findChild<QPushButton*>("placeButton")->isEnabled());
    QCOMPARE(summary->text(), QString("Set at least one target or choose a preset."));

    // Areas in lux shown in footcandles of the targets
    LightingCalcArea luxArea;
    luxArea.label = "Lux";
    luxArea.unit = "lx";
    luxArea.average = 21.5;
    luxArea.maximum = 43.1;
    luxArea.minimum = 10.8;
    LightingCodeCheckDialog luxDialog({ luxArea }, criteria, { }, nullptr);
    luxDialog.setSourceText("From the plan");
    QVERIFY(luxDialog.findChild<QLabel*>("sourceLabel")->isVisibleTo(&luxDialog));
    QCOMPARE(luxDialog.findChild<QTableWidget*>("areasTable")->item(0, 1)->text(), QString("2.0"));
    QCOMPARE(luxDialog.getAreas()[0].unit, QString("fc"));
}

void LightingToolsTest::codeCheckRealDocument()
{
    // PDF4QT_CODE_CHECK_TEST_FILE=<file>, PDF4QT_CODE_CHECK_TEST_BOX=<page>,<left>,<bottom>,<right>,<top>
    // (page from 1, box in the page coordinate system) prints the table read from the box
    const QString fileName = qEnvironmentVariable("PDF4QT_CODE_CHECK_TEST_FILE");
    const QStringList box = qEnvironmentVariable("PDF4QT_CODE_CHECK_TEST_BOX").split(QChar(','));
    if (fileName.isEmpty() || box.size() != 5)
    {
        QSKIP("PDF4QT_CODE_CHECK_TEST_FILE and PDF4QT_CODE_CHECK_TEST_BOX are not set");
    }

    QFile file(fileName);
    QVERIFY(file.open(QFile::ReadOnly));
    const PDFDocument document = readPdf(file.readAll());
    const PDFInteger pageIndex = box[0].toInt() - 1;
    QVERIFY(pageIndex >= 0 && pageIndex < PDFInteger(document.getCatalog()->getPageCount()));

    QElapsedTimer timer;
    timer.start();
    const PDFTextLayout layout = createTextLayout(document, pageIndex);
    const qint64 layoutTime = timer.restart();
    const QRectF rectangle = QRectF(QPointF(box[1].toDouble(), box[2].toDouble()), QPointF(box[3].toDouble(), box[4].toDouble())).normalized();
    const FixtureScheduleTable table = FixtureSchedule::readTable(layout, QPolygonF(rectangle).mid(0, 4));
    const LightingCalcAreas areas = LightingCodeCheck::readSummaryTable(table);
    const FootcandleStatistics statistics = FootcandleStatistics::compute(FootcandleGrid::collectValues(layout, QPolygonF(rectangle).mid(0, 4)), false);
    const qint64 readTime = timer.elapsed();

    qInfo().noquote() << "Text layout" << layoutTime << "ms, table and values" << readTime << "ms";
    for (const QStringList& row : table)
    {
        qInfo().noquote() << "  row:" << row.join(QLatin1String(" | "));
    }
    qInfo().noquote() << LightingTableWriter::getText(LightingCodeCheck::createTable(areas, LightingCodeCheck::getPresets()[2]));
    qInfo().noquote() << "Calculation points in the box:" << statistics.count << "avg" << statistics.average << "max" << statistics.maximum << "min" << statistics.minimum;
}

void LightingToolsTest::scheduleDialog()
{
    const FixtureScheduleTable table = {
        { "SCHEDULE", "", "" },
        { "LAMPS", "TYPE", "DESCRIPTION" },
        { "2", "A", "Area light" },
        { "", "", "on pole" },
        { "1", "B", "Wall pack" }
    };

    FixtureScheduleDialog dialog(table, nullptr);
    QCOMPARE(dialog.getHeaderRow(), 1);
    QCOMPARE(dialog.getTypeColumn(), 1);
    QCOMPARE(dialog.getDescriptionColumn(), 2);
    QCOMPARE(dialog.findChild<QComboBox*>("typeColumnComboBox")->currentText(), QString("Column 2: TYPE"));
    QCOMPARE(dialog.findChild<QLabel*>("typesLabel")->text(), QString("Fixture types: A, B"));
    QCOMPARE(dialog.getTable().size(), size_t(4));
    QCOMPARE(dialog.findChild<QTableWidget*>("previewTable")->rowCount(), 4);

    dialog.findChild<QCheckBox*>("joinWrappedRowsCheckBox")->setChecked(false);
    QCOMPARE(dialog.getTable().size(), size_t(5));

    // Other type column: the numbers are no types... they are, but the header is skipped
    dialog.findChild<QComboBox*>("typeColumnComboBox")->setCurrentIndex(0);
    QCOMPARE(dialog.findChild<QLabel*>("typesLabel")->text(), QString("Fixture types: 2, 1"));

    QSignalSpy exportSpy(&dialog, &FixtureScheduleDialog::exportRequested);
    dialog.findChild<QPushButton*>("exportButton")->click();
    QCOMPARE(exportSpy.count(), 1);

    // No header: all rows are data
    dialog.findChild<QSpinBox*>("headerRowSpinBox")->setValue(0);
    QCOMPARE(dialog.getHeaderRow(), -1);
    QCOMPARE(dialog.findChild<QComboBox*>("typeColumnComboBox")->currentText(), QString("Column 1"));

    // Column without types
    FixtureScheduleDialog empty({ { "", "x" } }, nullptr);
    QVERIFY(!empty.findChild<QPushButton*>("createTypesButton")->isEnabled());
}

void LightingToolsTest::scheduleCheckRealDocument()
{
    // PDF4QT_SCHEDULE_CHECK_TEST_FILE=<file>, PDF4QT_SCHEDULE_CHECK_TEST_BOX=<page>,<left>,<bottom>,<right>,<top>
    // (page from 1, box of the schedule in the page coordinate system) prints the check
    // of the tags of all sheets against the schedule (the count of the document too)
    const QString fileName = qEnvironmentVariable("PDF4QT_SCHEDULE_CHECK_TEST_FILE");
    const QStringList box = qEnvironmentVariable("PDF4QT_SCHEDULE_CHECK_TEST_BOX").split(QChar(','));
    if (fileName.isEmpty() || box.size() != 5)
    {
        QSKIP("PDF4QT_SCHEDULE_CHECK_TEST_FILE and PDF4QT_SCHEDULE_CHECK_TEST_BOX are not set");
    }

    QFile file(fileName);
    QVERIFY(file.open(QFile::ReadOnly));
    const PDFDocument document = readPdf(file.readAll());
    const PDFInteger schedulePage = box[0].toInt() - 1;
    QVERIFY(schedulePage >= 0 && schedulePage < PDFInteger(document.getCatalog()->getPageCount()));
    const QPolygonF area = QPolygonF(QRectF(QPointF(box[1].toDouble(), box[2].toDouble()), QPointF(box[3].toDouble(), box[4].toDouble())).normalized()).mid(0, 4);

    QElapsedTimer timer;
    timer.start();
    std::map<PDFInteger, FixtureTag::Tags> pageTags;
    FixtureScheduleTable table;
    for (PDFInteger i = 0; i < PDFInteger(document.getCatalog()->getPageCount()); ++i)
    {
        const PDFTextLayout layout = createTextLayout(document, i);
        pageTags[i] = FixtureTag::getTags(layout);
        if (i == schedulePage)
        {
            table = FixtureSchedule::readTable(layout, area);
            pageTags[i] = FixtureScheduleCheck::removeTagsInArea(pageTags[i], area);
        }
    }
    const qint64 readTime = timer.restart();

    const int headerRow = FixtureSchedule::findHeaderRow(table);
    const int typeColumn = FixtureSchedule::findTypeColumn(table, headerRow);
    const FixtureScheduleTable joined = FixtureSchedule::joinWrappedRows(table, headerRow, typeColumn);
    const FixtureScheduleEntries entries = FixtureScheduleCheck::readEntries(joined, headerRow, typeColumn,
                                                                            FixtureSchedule::findDescriptionColumn(joined, headerRow, typeColumn),
                                                                            FixtureScheduleCheck::findQuantityColumn(joined, headerRow, typeColumn));
    const FixtureScheduleCheckResult result = FixtureScheduleCheck::check(entries, FixtureCountData::scan(&document), pageTags);
    qInfo().noquote() << "Sheets read in" << readTime << "ms, check" << timer.elapsed() << "ms";
    for (const QStringList& row : table)
    {
        qInfo().noquote() << "  schedule row:" << row.join(QLatin1String(" | "));
    }
    for (const QStringList& row : FixtureScheduleCheck::createTable(result, FixtureCountReport::getSheetNames(&document)))
    {
        qInfo().noquote() << "  " << row.join(QLatin1String(" | "));
    }
    for (const auto& [pageIndex, tags] : pageTags)
    {
        for (const FixtureTag::Tag& tag : tags)
        {
            const bool isRowType = std::any_of(result.rows.cbegin(), result.rows.cend(), [&tag](const FixtureScheduleCheckRow& row) { return FixtureScheduleCheck::getTypeKey(row.type) == FixtureScheduleCheck::getTypeKey(tag.text); });
            if (isRowType)
            {
                qInfo().noquote() << "  tag" << tag.text << "page" << pageIndex + 1 << "at" << tag.center << "font" << tag.fontSize;
            }
        }
    }
    qInfo().noquote() << FixtureScheduleCheck::getSummary(result);

    // PDF4QT_SCHEDULE_CHECK_TEST_SCREENSHOT=<file.png> writes a picture of the dialog
    const QString screenshot = qEnvironmentVariable("PDF4QT_SCHEDULE_CHECK_TEST_SCREENSHOT");
    if (!screenshot.isEmpty())
    {
        FixtureScheduleCheckDialog dialog(table, FixtureCountData::scan(&document), pageTags, FixtureCountReport::getSheetNames(&document), nullptr);
        dialog.resize(dialog.sizeHint().expandedTo(QSize(1000, 520)));
        dialog.show();
        QApplication::processEvents();
        QVERIFY(dialog.grab().save(screenshot));
    }
}

void LightingToolsTest::wireRunDialog()
{
    // Scale of the drawing is known: no scale fields
    const WireScale scale = WireScale::fromPaperScale(1.0, 20.0, "ft", 1.0);
    WireRunDialog known({ "1", "2" }, "2", 3, 360.0, scale, 1.0, nullptr);
    QVERIFY(!known.findChild<QDoubleSpinBox*>("paperInchesSpinBox"));
    QCOMPARE(known.findChild<QLabel*>("lengthLabel")->text(), QString("100.0 ft (scale 1 in = 20 ft)"));
    QCOMPARE(known.getCircuit(), QString("2"));
    QCOMPARE(known.getConductors(), 3);
    QCOMPARE(known.getFixtures(), 1);
    QCOMPARE(known.getScale().unitsPerUserSpaceUnit, scale.unitsPerUserSpaceUnit);
    QCOMPARE(known.getPaperInches(), 0.0);
    QCOMPARE(known.getRealUnit(), QString("ft"));
    known.setManualScale(2.0, 5.0, "m");

    // Unknown scale: entered by the user, remembered value
    WireRunDialog unknown({}, QString(), 2, 144.0, WireScale(), 1.0, nullptr);
    unknown.setManualScale(1.0, 50.0, "m");
    QCOMPARE(unknown.getRealUnit(), QString("m"));
    QCOMPARE(unknown.findChild<QLabel*>("lengthLabel")->text(), QString("100.0 m (scale 1 in = 50 m)"));
    QCOMPARE(unknown.getScale().unit, QString("m"));

    // A circuit is required
    handleNextDialog([](QDialog* messageBox) { messageBox->reject(); });
    unknown.accept();
    QCOMPARE(unknown.result(), int(QDialog::Rejected));
    unknown.findChild<QComboBox*>("circuitComboBox")->setCurrentText(" 4 ");
    unknown.accept();
    QCOMPARE(unknown.result(), int(QDialog::Accepted));
    QCOMPARE(unknown.getCircuit(), QString("4"));

    // Fixtures touched by the drawn run are the default count of the fed fixtures
    QCOMPARE(unknown.getFixtures(), 1);
    unknown.setTouchedFixtures(3);
    QCOMPARE(unknown.getFixtures(), 3);
    QVERIFY(unknown.findChild<QLabel*>("touchedLabel")->text().contains("3"));
    WireRunDialog untouched({}, QString(), 2, 144.0, WireScale(), 1.0, nullptr);
    untouched.setTouchedFixtures(0);
    QCOMPARE(untouched.getFixtures(), 1);
}

void LightingToolsTest::wireTakeoffDialog()
{
    WireRun run;
    run.circuit = "1";
    run.fixtures = 2;
    run.conductors = 3;
    run.points << QPointF(0, 0) << QPointF(360, 0);
    run.scale = WireScale::fromPaperScale(1.0, 20.0, "ft", 1.0);
    WireRun unscaled = run;
    unscaled.scale = WireScale();

    WireTakeoffSettings settings;
    settings.dropLength = 10.0;
    settings.wastePercent = 0.0;
    WireTakeoffDialog dialog({ run, unscaled }, settings, nullptr);

    QTableWidget* preview = dialog.findChild<QTableWidget*>("previewTable");
    QCOMPARE(preview->rowCount(), 3);
    QCOMPARE(preview->item(1, 6)->text(), QString("360"));
    QVERIFY(dialog.findChild<QLabel*>("infoLabel")->text().contains("1 run(s) without a scale"));

    dialog.findChild<QDoubleSpinBox*>("wasteSpinBox")->setValue(10.0);
    QCOMPARE(preview->item(1, 6)->text(), QString("396"));

    // Meters: the drop length is converted, so the takeoff is the same length
    dialog.findChild<QComboBox*>("unitComboBox")->setCurrentIndex(1);
    QCOMPARE(dialog.findChild<QDoubleSpinBox*>("dropLengthSpinBox")->value(), 3.0);
    QCOMPARE(preview->item(0, 2)->text(), QString("Conduit (m)"));
    const WireTakeoffSettings result = dialog.getSettings();
    QVERIFY(result.metric);
    QVERIFY(qAbs(result.dropLength - 3.0 / 0.3048) < 1e-9);
    QCOMPARE(result.wastePercent, 10.0);

    QSignalSpy exportSpy(&dialog, &WireTakeoffDialog::exportRequested);
    dialog.findChild<QPushButton*>("exportButton")->click();
    QCOMPARE(exportSpy.count(), 1);
    QCOMPARE(exportSpy.first().at(0).value<LightingTable>().rows.size(), size_t(3));
}

QTEST_MAIN(LightingToolsTest)

#include "tst_lightingtoolstest.moc"
