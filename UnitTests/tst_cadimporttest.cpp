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

#include "pdfcadimport.h"
#include "pdfdocumentcreator.h"
#include "pdfmeasure.h"
#include "pdfrenderer.h"
#include "pdffont.h"
#include "pdfcms.h"
#include "pdfoptionalcontent.h"
#include "pdfocrpagepreparer.h"
#include "pdfconstants.h"

#include <QtTest>
#include <QPainter>
#include <QTemporaryDir>

using namespace pdf;

class CadImportTest : public QObject
{
    Q_OBJECT

private slots:
    void scales();
    void indexColors();
    void modelSpace();
    void layoutWithViewport();
    void entitiesOfAllKinds();
    void frozenLayers();
    void rotatedParagraphText();
    void widePolylines();
    void chosenUnit();
    void invalidFiles();
    void documentCreator();

private:
    /// Writes the group codes of a DXF file
    static QByteArray dxf(const std::vector<std::pair<int, QString>>& codes);
    static QByteArray createDrawing(bool withLayout);
    static QImage renderPage(const PDFDocument& document, PDFInteger pageIndex, bool allLayersOn = false);
    static PDFViewport getViewport(const PDFDocument& document, PDFInteger pageIndex, size_t index);
    static bool isDark(const QImage& image, QPointF pagePoint, const PDFDocument& document, PDFInteger pageIndex);
};

QByteArray CadImportTest::dxf(const std::vector<std::pair<int, QString>>& codes)
{
    QByteArray data;
    for (const auto& [code, value] : codes)
    {
        data += QByteArray::number(code).rightJustified(3, ' ') + "\r\n" + value.toUtf8() + "\r\n";
    }
    return data;
}

QByteArray CadImportTest::createDrawing(bool withLayout)
{
    std::vector<std::pair<int, QString>> codes = {
        { 0, "SECTION" }, { 2, "HEADER" },
        { 9, "$ACADVER" }, { 1, "AC1027" },
        { 9, "$INSUNITS" }, { 70, "2" },
        { 9, "$MEASUREMENT" }, { 70, "0" },
        { 0, "ENDSEC" },
        { 0, "SECTION" }, { 2, "TABLES" },
        { 0, "TABLE" }, { 2, "LTYPE" },
        { 0, "LTYPE" }, { 2, "DASHED" }, { 70, "0" }, { 73, "2" }, { 40, "0.75" }, { 49, "0.5" }, { 49, "-0.25" },
        { 0, "ENDTAB" },
        { 0, "TABLE" }, { 2, "LAYER" },
        { 0, "LAYER" }, { 2, "0" }, { 70, "0" }, { 62, "7" }, { 6, "CONTINUOUS" },
        { 0, "LAYER" }, { 2, "Walls" }, { 70, "0" }, { 62, "1" }, { 6, "CONTINUOUS" }, { 370, "50" },
        { 0, "LAYER" }, { 2, "E-TRENCH" }, { 70, "0" }, { 62, "5" }, { 6, "DASHED" },
        { 0, "LAYER" }, { 2, "Hidden" }, { 70, "0" }, { 62, "-3" }, { 6, "CONTINUOUS" },
        { 0, "ENDTAB" },
        { 0, "TABLE" }, { 2, "BLOCK_RECORD" },
        { 0, "BLOCK_RECORD" }, { 5, "1F" }, { 2, "*Model_Space" },
        { 0, "BLOCK_RECORD" }, { 5, "1B" }, { 2, "*Paper_Space" },
        { 0, "BLOCK_RECORD" }, { 5, "2A" }, { 2, "LIGHT" },
        { 0, "ENDTAB" },
        { 0, "ENDSEC" },
        { 0, "SECTION" }, { 2, "BLOCKS" },
        { 0, "BLOCK" }, { 2, "LIGHT" }, { 70, "0" }, { 10, "0" }, { 20, "0" }, { 30, "0" },
        { 0, "CIRCLE" }, { 8, "0" }, { 10, "0" }, { 20, "0" }, { 40, "1" },
        { 0, "ENDBLK" },
        { 0, "BLOCK" }, { 2, "*Paper_Space" }, { 70, "1" }, { 10, "0" }, { 20, "0" },
        { 0, "ENDBLK" },
        { 0, "ENDSEC" },
        { 0, "SECTION" }, { 2, "ENTITIES" },
        // A line of 100 ft along the bottom
        { 0, "LINE" }, { 8, "Walls" }, { 10, "0" }, { 20, "0" }, { 11, "100" }, { 21, "0" },
        // A dashed polyline with an arc (bulge 1 = half circle)
        { 0, "LWPOLYLINE" }, { 8, "E-TRENCH" }, { 90, "3" }, { 70, "0" }, { 10, "0" }, { 20, "50" }, { 10, "60" }, { 20, "50" }, { 42, "1" }, { 10, "80" }, { 20, "50" },
        // A circle on a hidden layer
        { 0, "CIRCLE" }, { 8, "Hidden" }, { 10, "50" }, { 20, "25" }, { 40, "5" },
        { 0, "TEXT" }, { 8, "Walls" }, { 10, "10" }, { 20, "80" }, { 40, "2" }, { 1, "HELLO" },
        { 0, "MTEXT" }, { 8, "Walls" }, { 10, "10" }, { 20, "70" }, { 40, "1" }, { 71, "1" }, { 1, "{\\fArial|b1;FIRST}\\PSECOND LINE" },
        { 0, "INSERT" }, { 8, "Walls" }, { 2, "LIGHT" }, { 10, "80" }, { 20, "80" }, { 41, "2" }, { 42, "2" },
        { 0, "HATCH" }, { 8, "Walls" }, { 10, "0" }, { 20, "0" }, { 2, "SOLID" }, { 70, "1" }, { 71, "0" }, { 91, "1" },
            { 92, "2" }, { 72, "0" }, { 73, "1" }, { 93, "4" }, { 10, "20" }, { 20, "20" }, { 10, "30" }, { 20, "20" }, { 10, "30" }, { 20, "30" }, { 10, "20" }, { 20, "30" },
            { 97, "0" }, { 75, "0" }, { 76, "1" }, { 98, "0" },
        { 0, "HATCH" }, { 8, "Walls" }, { 10, "0" }, { 20, "0" }, { 2, "ANSI31" }, { 70, "0" }, { 71, "0" }, { 91, "1" },
            { 92, "1" }, { 93, "4" },
                { 72, "1" }, { 10, "40" }, { 20, "20" }, { 11, "60" }, { 21, "20" },
                { 72, "1" }, { 10, "60" }, { 20, "20" }, { 11, "60" }, { 21, "30" },
                { 72, "1" }, { 10, "60" }, { 20, "30" }, { 11, "40" }, { 21, "30" },
                { 72, "1" }, { 10, "40" }, { 20, "30" }, { 11, "40" }, { 21, "20" },
            { 97, "0" }, { 75, "0" }, { 76, "1" }, { 52, "0" }, { 41, "1" }, { 77, "0" }, { 78, "1" },
            { 53, "45" }, { 43, "0" }, { 44, "0" }, { 45, "-1" }, { 46, "1" }, { 79, "0" },
            { 98, "0" },
    };

    if (withLayout)
    {
        const std::vector<std::pair<int, QString>> paper = {
            { 0, "VIEWPORT" }, { 8, "0" }, { 67, "1" }, { 10, "18" }, { 20, "12" }, { 40, "36" }, { 41, "24" }, { 68, "1" }, { 69, "1" }, { 12, "18" }, { 22, "12" }, { 45, "24" },
            { 0, "VIEWPORT" }, { 8, "0" }, { 67, "1" }, { 10, "18" }, { 20, "12" }, { 40, "20" }, { 41, "10" }, { 68, "2" }, { 69, "2" }, { 12, "50" }, { 22, "25" }, { 45, "100" },
            { 0, "TEXT" }, { 8, "0" }, { 67, "1" }, { 10, "30" }, { 20, "2" }, { 40, "0.25" }, { 1, "TITLE" },
        };
        codes.insert(codes.end(), paper.cbegin(), paper.cend());
    }

    const std::vector<std::pair<int, QString>> end = {
        { 0, "ENDSEC" },
        { 0, "SECTION" }, { 2, "OBJECTS" },
        { 0, "LAYOUT" }, { 100, "AcDbPlotSettings" }, { 1, "" }, { 72, "0" }, { 100, "AcDbLayout" }, { 1, "Model" }, { 71, "0" }, { 10, "0" }, { 20, "0" }, { 11, "12" }, { 21, "9" }, { 330, "1F" },
        { 0, "LAYOUT" }, { 100, "AcDbPlotSettings" }, { 1, "" }, { 72, "0" }, { 100, "AcDbLayout" }, { 1, "Sheet 1" }, { 71, "1" }, { 10, "0" }, { 20, "0" }, { 11, "36" }, { 21, "24" }, { 330, "1B" },
        { 0, "ENDSEC" },
        { 0, "EOF" } };
    codes.insert(codes.end(), end.cbegin(), end.cend());
    return dxf(codes);
}

QImage CadImportTest::renderPage(const PDFDocument& document, PDFInteger pageIndex, bool allLayersOn)
{
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    PDFOptionalContentActivity optionalContentActivity(&document, OCUsage::View, nullptr);
    if (allLayersOn)
    {
        for (const PDFObjectReference& group : document.getCatalog()->getOptionalContentProperties()->getAllOptionalContentGroups())
        {
            optionalContentActivity.setState(group, OCState::ON);
        }
    }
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
    painter.end();
    return image;
}

bool CadImportTest::isDark(const QImage& image, QPointF pagePoint, const PDFDocument& document, PDFInteger pageIndex)
{
    const PDFPage* page = document.getCatalog()->getPage(pageIndex);
    const QRectF mediaBox = page->getMediaBox();
    const int x = int(pagePoint.x() - mediaBox.left());
    const int y = int(mediaBox.bottom() - pagePoint.y());
    for (int dy = -2; dy <= 2; ++dy)
    {
        for (int dx = -2; dx <= 2; ++dx)
        {
            const QPoint point(x + dx, y + dy);
            if (image.rect().contains(point) && qGray(image.pixel(point)) < 200)
            {
                return true;
            }
        }
    }
    return false;
}

PDFViewport CadImportTest::getViewport(const PDFDocument& document, PDFInteger pageIndex, size_t index)
{
    const PDFPage* page = document.getCatalog()->getPage(pageIndex);
    const std::vector<PDFViewport> viewports = PDFViewport::parseViewports(&document.getStorage(), page->getViewports(&document.getStorage()));
    return index < viewports.size() ? viewports[index] : PDFViewport();
}

void CadImportTest::scales()
{
    QCOMPARE(PDFCadImport::parseScale("1\" = 20'").value_or(0.0), 240.0);
    QCOMPARE(PDFCadImport::parseScale("1\"=20'-0\"").value_or(0.0), 240.0);
    QCOMPARE(PDFCadImport::parseScale("1/8\" = 1'-0\"").value_or(0.0), 96.0);
    QCOMPARE(PDFCadImport::parseScale("1 1/2\" = 1'-0\"").value_or(0.0), 8.0);
    QCOMPARE(PDFCadImport::parseScale("1 inch = 50 ft").value_or(0.0), 600.0);
    QCOMPARE(PDFCadImport::parseScale("1:100").value_or(0.0), 100.0);
    QCOMPARE(PDFCadImport::parseScale("1 cm = 5 m").value_or(0.0), 500.0);
    QVERIFY(!PDFCadImport::parseScale(QString()));
    QVERIFY(!PDFCadImport::parseScale("automatic"));
    QVERIFY(!PDFCadImport::parseScale("0:100"));
    QVERIFY(!PDFCadImport::parseScale("1\" = x"));

    QCOMPARE(PDFCadImport::getScaleText(240.0, false), QString("1\" = 20'"));
    QCOMPARE(PDFCadImport::getScaleText(96.0, false), QString("1/8\" = 1'-0\""));
    QCOMPARE(PDFCadImport::getScaleText(100.0, true), QString("1:100"));
    for (PDFReal ratio : { 12.0, 48.0, 96.0, 120.0, 240.0, 480.0, 600.0 })
    {
        QCOMPARE(PDFCadImport::parseScale(PDFCadImport::getScaleText(ratio, false)).value_or(0.0), ratio);
    }

    // 400 ft x 200 ft on 35 x 23 in: 1" = 20' is too small, 1" = 30' fits
    QCOMPARE(PDFCadImport::chooseScale(QSizeF(4800.0, 2400.0), QSizeF(35.0, 23.0), false), 192.0);
    QCOMPARE(PDFCadImport::chooseScale(QSizeF(10.0, 10.0), QSizeF(35.0, 23.0), false), 1.0);
    QCOMPARE(PDFCadImport::chooseScale(QSizeF(40000.0 / 25.4, 20000.0 / 25.4), QSizeF(800.0 / 25.4, 500.0 / 25.4), true), 50.0);
}

void CadImportTest::indexColors()
{
    QCOMPARE(PDFCadImport::getIndexColor(1), QColor(255, 0, 0));
    QCOMPARE(PDFCadImport::getIndexColor(5), QColor(0, 0, 255));
    QCOMPARE(PDFCadImport::getIndexColor(7), QColor(0, 0, 0));
    QCOMPARE(PDFCadImport::getIndexColor(250), QColor(51, 51, 51));
    QCOMPARE(PDFCadImport::getIndexColor(10).hue(), 0);
    QCOMPARE(PDFCadImport::getIndexColor(30).hue(), 30);
    QVERIFY(PDFCadImport::getIndexColor(11).saturation() < PDFCadImport::getIndexColor(10).saturation());
    QVERIFY(PDFCadImport::getIndexColor(18).value() < PDFCadImport::getIndexColor(10).value());
}

void CadImportTest::modelSpace()
{
    PDFCadImportSettings settings;
    settings.scale = "1\" = 10'";
    settings.paperSize = QSizeF();
    settings.margin = 36.0;

    PDFDocument document;
    QStringList warnings;
    PDFOperationResult result = PDFCadImport::importDxf(createDrawing(false), "Site", settings, &document, &warnings);
    QVERIFY2(result, qPrintable(result.getErrorMessage()));
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));
    QCOMPARE(document.getInfo()->title, QString("Site"));
    QCOMPARE(PDFOCRPagePreparer::getPageLabel(&document, 0), QString("Model"));

    // 100 ft at 1" = 10' is 10 in, the margins add 1 in
    const QRectF mediaBox = document.getCatalog()->getPage(0)->getMediaBox();
    QVERIFY(std::abs(mediaBox.width() - 11.0 * 72.0) < 1.0);

    // The viewport measures 1 in of the paper as 10 ft
    const PDFViewport viewport = getViewport(document, 0, 0);
    QVERIFY(viewport.getMeasure().isValid());
    QCOMPARE(viewport.getMeasure().getScaleRatio(), QString("1\" = 10'"));
    QCOMPARE(viewport.getMeasure().getUnitLabel(), QString("ft"));
    QVERIFY(std::abs(viewport.getMeasure().getUnitsPerUserSpaceUnit() * 72.0 - 10.0) < 1e-6);

    // Layers: the hidden layer is off
    const PDFOptionalContentProperties* properties = document.getCatalog()->getOptionalContentProperties();
    QVERIFY(properties->isValid());
    QStringList layerNames;
    QStringList hiddenLayers;
    for (const PDFObjectReference& group : properties->getAllOptionalContentGroups())
    {
        const QString name = properties->getOptionalContentGroup(group).getName();
        layerNames << name;
        const std::vector<PDFObjectReference>& offArray = properties->getDefaultConfiguration().getOffArray();
        if (std::find(offArray.cbegin(), offArray.cend(), group) != offArray.cend())
        {
            hiddenLayers << name;
        }
    }
    QVERIFY(layerNames.contains("Walls"));
    QVERIFY(layerNames.contains("E-TRENCH"));
    QCOMPARE(hiddenLayers, QStringList({ "Hidden" }));

    // The line of the bottom is drawn 0.5 in above the bottom edge of the page from 0.5 in to 10.5 in
    const QImage image = renderPage(document, 0);
    const PDFReal top = mediaBox.height();
    QVERIFY(top > 0.0);
    const PDFReal bottomY = mediaBox.bottom() - (mediaBox.height() - 36.0) + 0.0;
    Q_UNUSED(bottomY);
    QVERIFY(isDark(image, QPointF(36.0 + 5.0 * 72.0, 36.0), document, 0));
    QVERIFY(isDark(image, QPointF(36.0 + 9.9 * 72.0, 36.0), document, 0));
    QVERIFY(!isDark(image, QPointF(36.0 + 5.0 * 72.0, 36.0 + 1.0 * 72.0), document, 0));

    // The solid hatch 20..30 ft is filled
    QVERIFY(isDark(image, QPointF(36.0 + 2.5 * 72.0, 36.0 + 2.5 * 72.0), document, 0));

    // Lines of the pattern of the hatch 40..60 ft at 45 degrees, 2 ft from each other horizontally
    QVERIFY(isDark(image, QPointF(36.0 + 4.5 * 72.0, 36.0 + 2.5 * 72.0), document, 0));
    QVERIFY(isDark(image, QPointF(36.0 + 5.7 * 72.0, 36.0 + 2.5 * 72.0), document, 0));
    QVERIFY(!isDark(image, QPointF(36.0 + 3.7 * 72.0, 36.0 + 2.5 * 72.0), document, 0));

    // The hidden circle is not drawn, unless the layer is on
    // (the point of the circle at 45 degrees lies between the lines of the pattern)
    const QPointF circlePoint(36.0 + 5.35355 * 72.0, 36.0 + 2.85355 * 72.0);
    QVERIFY(!isDark(image, circlePoint, document, 0));
    QVERIFY(isDark(renderPage(document, 0, true), circlePoint, document, 0));

    // The text is written in Helvetica
    const PDFPage* page = document.getCatalog()->getPage(0);
    const PDFObject contents = page->getContents();
    QByteArray content;
    if (contents.isStream())
    {
        content = document.getDecodedStream(contents.getStream());
    }
    QVERIFY(content.contains(QByteArray("HELLO").toHex()));
    QVERIFY(content.contains(QByteArray("FIRST").toHex()));
    QVERIFY(content.contains(QByteArray("SECOND LINE").toHex()));
    QVERIFY(content.contains("/OC /L"));
    QVERIFY(content.contains("] 0 d"));

    // An automatic scale fits the paper
    settings.scale.clear();
    settings.paperSize = QSizeF(17.0 * 72.0, 11.0 * 72.0);
    result = PDFCadImport::importDxf(createDrawing(false), "Site", settings, &document, &warnings);
    QVERIFY(result);
    QCOMPARE(document.getCatalog()->getPage(0)->getMediaBox().size(), QSizeF(17.0 * 72.0, 11.0 * 72.0));
    const PDFReal ratio = PDFCadImport::parseScale(getViewport(document, 0, 0).getMeasure().getScaleRatio()).value_or(0.0);
    QVERIFY(ratio > 0.0);
    QVERIFY(1200.0 / ratio <= 16.0);
    QVERIFY(1000.0 / ratio <= 10.0);

    // Units in meters
    settings.unit = PDFCadUnit::Meters;
    settings.scale = "1:500";
    result = PDFCadImport::importDxf(createDrawing(false), "Site", settings, &document, &warnings);
    QVERIFY(result);
    const PDFViewport metricViewport = getViewport(document, 0, 0);
    QCOMPARE(metricViewport.getMeasure().getUnitLabel(), QString("m"));
    QVERIFY(std::abs(metricViewport.getMeasure().getUnitsPerUserSpaceUnit() * 72.0 / 25.4 * 1000.0 - 500.0) < 1e-6);
}

void CadImportTest::layoutWithViewport()
{
    PDFDocument document;
    QStringList warnings;
    const PDFOperationResult result = PDFCadImport::importDxf(createDrawing(true), "Sheets", PDFCadImportSettings(), &document, &warnings);
    QVERIFY2(result, qPrintable(result.getErrorMessage()));
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));
    QCOMPARE(PDFOCRPagePreparer::getPageLabel(&document, 0), QString("Sheet 1"));
    QCOMPARE(document.getCatalog()->getPage(0)->getMediaBox().size(), QSizeF(36.0 * 72.0, 24.0 * 72.0));

    // Viewport 20 x 10 in showing 100 ft vertically: 1" = 10'
    const PDFViewport viewport = getViewport(document, 0, 0);
    QCOMPARE(viewport.getMeasure().getScaleRatio(), QString("1\" = 10'"));
    QVERIFY((viewport.getBoundingBox().center() - QPointF(18.0 * 72.0, 12.0 * 72.0)).manhattanLength() < 0.01);
    QVERIFY(std::abs(viewport.getBoundingBox().width() - 20.0 * 72.0) < 0.01);

    // Model point (0, 0) is at 13 in, 9.5 in of the paper; the line goes 10 in to the right
    const QImage image = renderPage(document, 0);
    QVERIFY(isDark(image, QPointF(18.0 * 72.0, 9.5 * 72.0), document, 0));
    QVERIFY(isDark(image, QPointF(22.9 * 72.0, 9.5 * 72.0), document, 0));

    // Clipped by the viewport: the text of the model at (10, 80) ft is outside of it
    const PDFPage* page = document.getCatalog()->getPage(0);
    QByteArray content = document.getDecodedStream(page->getContents().getStream());
    QVERIFY(content.contains(" re W n"));
    QVERIFY(content.contains(QByteArray("TITLE").toHex()));

    // Without the layouts the model is the page
    PDFCadImportSettings settings;
    settings.layouts = false;
    QVERIFY(PDFCadImport::importDxf(createDrawing(true), "Sheets", settings, &document, &warnings));
    QCOMPARE(PDFOCRPagePreparer::getPageLabel(&document, 0), QString("Model"));
}

void CadImportTest::entitiesOfAllKinds()
{
    const std::vector<std::pair<int, QString>> codes = {
        { 0, "SECTION" }, { 2, "HEADER" }, { 9, "$INSUNITS" }, { 70, "1" }, { 0, "ENDSEC" },
        { 0, "SECTION" }, { 2, "ENTITIES" },
        { 0, "ARC" }, { 8, "0" }, { 10, "0" }, { 20, "0" }, { 40, "10" }, { 50, "0" }, { 51, "90" },
        { 0, "ELLIPSE" }, { 8, "0" }, { 10, "50" }, { 20, "0" }, { 11, "10" }, { 21, "0" }, { 40, "0.5" }, { 41, "0" }, { 42, "6.283185307" },
        { 0, "SPLINE" }, { 8, "0" }, { 71, "3" }, { 72, "8" }, { 73, "4" }, { 40, "0" }, { 40, "0" }, { 40, "0" }, { 40, "0" }, { 40, "1" }, { 40, "1" }, { 40, "1" }, { 40, "1" },
            { 10, "0" }, { 20, "30" }, { 10, "10" }, { 20, "40" }, { 10, "20" }, { 20, "20" }, { 10, "30" }, { 20, "30" },
        { 0, "POLYLINE" }, { 8, "0" }, { 66, "1" }, { 70, "1" },
        { 0, "VERTEX" }, { 8, "0" }, { 10, "60" }, { 20, "30" },
        { 0, "VERTEX" }, { 8, "0" }, { 10, "70" }, { 20, "30" },
        { 0, "VERTEX" }, { 8, "0" }, { 10, "70" }, { 20, "40" },
        { 0, "SEQEND" }, { 8, "0" },
        { 0, "SOLID" }, { 8, "0" }, { 62, "3" }, { 10, "80" }, { 20, "0" }, { 11, "90" }, { 21, "0" }, { 12, "80" }, { 22, "10" }, { 13, "90" }, { 23, "10" },
        { 0, "POINT" }, { 8, "0" }, { 10, "100" }, { 20, "40" },
        { 0, "LEADER" }, { 8, "0" }, { 71, "1" }, { 76, "2" }, { 10, "100" }, { 20, "0" }, { 10, "110" }, { 20, "10" },
        { 0, "TEXT" }, { 8, "0" }, { 10, "0" }, { 20, "50" }, { 11, "50" }, { 21, "50" }, { 40, "2" }, { 72, "1" }, { 73, "2" }, { 1, "%%c 4\\U+00B0" },
        { 0, "MLINE" }, { 8, "0" }, { 10, "0" }, { 20, "0" },
        { 0, "ENDSEC" },
        { 0, "EOF" } };

    PDFCadImportSettings settings;
    settings.scale = "1:1";
    settings.paperSize = QSizeF();
    PDFDocument document;
    QStringList warnings;
    const PDFOperationResult result = PDFCadImport::importDxf(dxf(codes), "Kinds", settings, &document, &warnings);
    QVERIFY2(result, qPrintable(result.getErrorMessage()));

    // Inches at full size: the page is the drawing (110 x ~52 in) with the margins
    const QRectF mediaBox = document.getCatalog()->getPage(0)->getMediaBox();
    QVERIFY(std::abs(mediaBox.width() - (110.0 + 1.0) * 72.0) < 3.0);
    QVERIFY(warnings.join(" ").contains("MLINE"));

    const QImage image = renderPage(document, 0);
    const QPointF origin(36.0, 36.0);
    auto pagePoint = [&](PDFReal x, PDFReal y) { return origin + QPointF(x * 72.0, y * 72.0) - QPointF(0.0, 0.0); };

    // Bounds start at x = 0 and y = -5 (the ellipse) - points of the drawing are shifted by 5 in up
    auto drawingPoint = [&](PDFReal x, PDFReal y) { return pagePoint(x, y + 5.0); };
    QVERIFY(isDark(image, drawingPoint(10.0, 0.0), document, 0));                      // arc start
    QVERIFY(isDark(image, drawingPoint(10.0 * M_SQRT1_2, 10.0 * M_SQRT1_2), document, 0));  // arc middle
    QVERIFY(isDark(image, drawingPoint(50.0, 5.0), document, 0));                      // ellipse top
    QVERIFY(isDark(image, drawingPoint(65.0, 30.0), document, 0));                     // polyline
    QVERIFY(isDark(image, drawingPoint(65.0, 35.0), document, 0));                     // closing segment of the polyline
    QVERIFY(isDark(image, drawingPoint(85.0, 5.0), document, 0));                      // solid
    QVERIFY(isDark(image, drawingPoint(100.0, 0.0), document, 0));                     // leader arrow
    QVERIFY(isDark(image, drawingPoint(0.0, 30.0), document, 0));                      // spline start
    QVERIFY(isDark(image, drawingPoint(30.0, 30.0), document, 0));                     // spline end
    QVERIFY(!isDark(image, drawingPoint(40.0, 30.0), document, 0));

    // Special characters of the text
    const PDFPage* page = document.getCatalog()->getPage(0);
    const QByteArray content = document.getDecodedStream(page->getContents().getStream());
    QVERIFY(content.contains(QByteArray("\xD8 4\xB0").toHex()));
}

void CadImportTest::frozenLayers()
{
    // Two viewports of the same drawing, the equipment is frozen in the second one (as the viewports of an
    // architectural and an electrical plan). A block inserted on a frozen layer is hidden wholly.
    const std::vector<std::pair<int, QString>> codes = {
        { 0, "SECTION" }, { 2, "HEADER" }, { 9, "$INSUNITS" }, { 70, "2" }, { 0, "ENDSEC" },
        { 0, "SECTION" }, { 2, "TABLES" },
        { 0, "TABLE" }, { 2, "LAYER" },
        { 0, "LAYER" }, { 5, "10" }, { 2, "0" }, { 70, "0" }, { 62, "7" },
        { 0, "LAYER" }, { 5, "a1" }, { 2, "Walls" }, { 70, "0" }, { 62, "7" },
        { 0, "LAYER" }, { 5, "A2" }, { 2, "Equipment" }, { 70, "0" }, { 62, "7" },
        { 0, "LAYER" }, { 5, "A3" }, { 2, "Demolition" }, { 70, "1" }, { 62, "7" },
        { 0, "ENDTAB" },
        { 0, "TABLE" }, { 2, "BLOCK_RECORD" },
        { 0, "BLOCK_RECORD" }, { 5, "1F" }, { 2, "*Model_Space" },
        { 0, "BLOCK_RECORD" }, { 5, "1B" }, { 2, "*Paper_Space" },
        { 0, "ENDTAB" },
        { 0, "ENDSEC" },
        { 0, "SECTION" }, { 2, "BLOCKS" },
        { 0, "BLOCK" }, { 2, "BENCH" }, { 70, "0" }, { 10, "0" }, { 20, "0" },
        { 0, "LINE" }, { 8, "Walls" }, { 10, "0" }, { 20, "0" }, { 11, "20" }, { 21, "0" },
        { 0, "ENDBLK" },
        { 0, "BLOCK" }, { 2, "*Paper_Space" }, { 70, "1" }, { 10, "0" }, { 20, "0" },
        { 0, "ENDBLK" },
        { 0, "ENDSEC" },
        { 0, "SECTION" }, { 2, "ENTITIES" },
        { 0, "LINE" }, { 8, "Walls" }, { 10, "0" }, { 20, "0" }, { 11, "100" }, { 21, "0" },
        { 0, "LINE" }, { 8, "Equipment" }, { 10, "0" }, { 20, "20" }, { 11, "100" }, { 21, "20" },
        { 0, "INSERT" }, { 8, "Walls" }, { 2, "BENCH" }, { 10, "40" }, { 20, "40" },
        { 0, "INSERT" }, { 8, "Equipment" }, { 2, "BENCH" }, { 10, "40" }, { 20, "50" },
        { 0, "INSERT" }, { 8, "Demolition" }, { 2, "BENCH" }, { 10, "40" }, { 20, "10" },
        { 0, "VIEWPORT" }, { 8, "0" }, { 67, "1" }, { 10, "18" }, { 20, "12" }, { 40, "36" }, { 41, "24" }, { 68, "1" }, { 69, "1" }, { 12, "18" }, { 22, "12" }, { 45, "24" },
        { 0, "VIEWPORT" }, { 8, "0" }, { 67, "1" }, { 10, "10" }, { 20, "12" }, { 40, "15" }, { 41, "10" }, { 68, "2" }, { 69, "2" }, { 12, "50" }, { 22, "25" }, { 45, "100" },
        { 0, "VIEWPORT" }, { 8, "0" }, { 67, "1" }, { 10, "26" }, { 20, "12" }, { 40, "15" }, { 41, "10" }, { 68, "3" }, { 69, "3" }, { 12, "50" }, { 22, "25" }, { 45, "100" }, { 331, "A2" },
        { 0, "ENDSEC" },
        { 0, "SECTION" }, { 2, "OBJECTS" },
        { 0, "LAYOUT" }, { 100, "AcDbPlotSettings" }, { 1, "" }, { 72, "0" }, { 100, "AcDbLayout" }, { 1, "Sheet 1" }, { 71, "1" }, { 10, "0" }, { 20, "0" }, { 11, "36" }, { 21, "24" }, { 330, "1B" },
        { 0, "ENDSEC" },
        { 0, "EOF" } };

    PDFDocument document;
    QStringList warnings;
    const PDFOperationResult result = PDFCadImport::importDxf(dxf(codes), "Frozen", PDFCadImportSettings(), &document, &warnings);
    QVERIFY2(result, qPrintable(result.getErrorMessage()));
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));

    // 1" = 10', the view is centered in the viewports
    const QImage image = renderPage(document, 0);
    auto paperPoint = [](PDFReal viewportCenter, PDFReal x, PDFReal y) { return QPointF((viewportCenter + (x - 50.0) / 10.0) * 72.0, (12.0 + (y - 25.0) / 10.0) * 72.0); };
    for (const PDFReal center : { 10.0, 26.0 })
    {
        const bool equipment = center < 18.0;
        QVERIFY(isDark(image, paperPoint(center, 50.0, 0.0), document, 0));
        QVERIFY(isDark(image, paperPoint(center, 50.0, 40.0), document, 0));
        QCOMPARE(isDark(image, paperPoint(center, 50.0, 20.0), document, 0), equipment);
        QCOMPARE(isDark(image, paperPoint(center, 50.0, 50.0), document, 0), equipment);

        // The lines of the block are on a visible layer, the block is inserted on the frozen one
        QVERIFY(!isDark(image, paperPoint(center, 50.0, 10.0), document, 0));
    }
}

void CadImportTest::rotatedParagraphText()
{
    const std::vector<std::pair<int, QString>> codes = {
        { 0, "SECTION" }, { 2, "HEADER" }, { 9, "$INSUNITS" }, { 70, "2" }, { 0, "ENDSEC" },
        { 0, "SECTION" }, { 2, "ENTITIES" },
        { 0, "LINE" }, { 8, "0" }, { 10, "0" }, { 20, "0" }, { 11, "100" }, { 21, "0" },
        { 0, "LINE" }, { 8, "0" }, { 10, "0" }, { 20, "80" }, { 11, "100" }, { 21, "80" },
        // Rotation in degrees, the text goes up from the point, its top is on the left
        { 0, "MTEXT" }, { 8, "0" }, { 10, "50" }, { 20, "10" }, { 40, "10" }, { 71, "1" }, { 50, "90" }, { 1, "HHHHHH" },
        { 0, "ENDSEC" },
        { 0, "EOF" } };

    PDFCadImportSettings settings;
    settings.scale = "1\" = 10'";
    settings.paperSize = QSizeF();
    settings.margin = 36.0;
    PDFDocument document;
    QStringList warnings;
    const PDFOperationResult result = PDFCadImport::importDxf(dxf(codes), "Rotated", settings, &document, &warnings);
    QVERIFY2(result, qPrintable(result.getErrorMessage()));

    const QImage image = renderPage(document, 0);
    auto countDark = [&](const QRectF& feet)
    {
        int count = 0;
        for (int y = 0; y < image.height(); ++y)
        {
            for (int x = 0; x < image.width(); ++x)
            {
                const QPointF point((x - 36.0) / 7.2, (image.height() - 36.0 - y) / 7.2);
                count += feet.contains(point) && qGray(image.pixel(x, y)) < 128;
            }
        }
        return count;
    };
    QVERIFY(countDark(QRectF(50.0, 12.0, 11.0, 40.0)) > 500);
    QCOMPARE(countDark(QRectF(1.0, 1.0, 47.0, 78.0)), 0);
    QCOMPARE(countDark(QRectF(63.0, 1.0, 36.0, 78.0)), 0);
}

void CadImportTest::widePolylines()
{
    const std::vector<std::pair<int, QString>> codes = {
        { 0, "SECTION" }, { 2, "HEADER" }, { 9, "$INSUNITS" }, { 70, "2" }, { 0, "ENDSEC" },
        { 0, "SECTION" }, { 2, "ENTITIES" },
        { 0, "LINE" }, { 8, "0" }, { 10, "0" }, { 20, "0" }, { 11, "100" }, { 21, "0" },
        { 0, "LINE" }, { 8, "0" }, { 10, "0" }, { 20, "80" }, { 11, "100" }, { 21, "80" },
        // Arrow: a line without a width and a head from the width 10 to 0
        { 0, "LWPOLYLINE" }, { 8, "0" }, { 90, "3" }, { 70, "0" },
            { 10, "10" }, { 20, "20" }, { 40, "0" }, { 41, "0" },
            { 10, "40" }, { 20, "20" }, { 40, "10" }, { 41, "0" },
            { 10, "60" }, { 20, "20" }, { 40, "0" }, { 41, "0" },
        // Filled rectangle 10 x 20: a short segment of a constant width with flat ends
        { 0, "LWPOLYLINE" }, { 8, "0" }, { 90, "2" }, { 70, "0" }, { 43, "20" }, { 10, "20" }, { 20, "60" }, { 10, "30" }, { 20, "60" },
        // The same arrow as an old polyline
        { 0, "POLYLINE" }, { 8, "0" }, { 66, "1" }, { 70, "0" }, { 10, "0" }, { 20, "0" },
            { 0, "VERTEX" }, { 8, "0" }, { 10, "70" }, { 20, "50" }, { 40, "10" }, { 41, "0" },
            { 0, "VERTEX" }, { 8, "0" }, { 10, "90" }, { 20, "50" },
            { 0, "SEQEND" }, { 8, "0" },
        { 0, "ENDSEC" },
        { 0, "EOF" } };

    PDFCadImportSettings settings;
    settings.scale = "1\" = 10'";
    settings.paperSize = QSizeF();
    settings.margin = 36.0;
    PDFDocument document;
    QStringList warnings;
    const PDFOperationResult result = PDFCadImport::importDxf(dxf(codes), "Wide", settings, &document, &warnings);
    QVERIFY2(result, qPrintable(result.getErrorMessage()));

    const QImage image = renderPage(document, 0);
    auto isDarkAt = [&](PDFReal x, PDFReal y) { return isDark(image, QPointF(36.0 + x * 7.2, 36.0 + y * 7.2), document, 0); };

    QVERIFY(isDarkAt(20.0, 20.0));
    QVERIFY(!isDarkAt(20.0, 22.0));
    QVERIFY(isDarkAt(41.0, 24.0));
    QVERIFY(isDarkAt(50.0, 21.5));
    QVERIFY(!isDarkAt(57.0, 23.0));
    QVERIFY(!isDarkAt(62.0, 20.0));

    QVERIFY(isDarkAt(21.0, 69.0));
    QVERIFY(isDarkAt(29.0, 51.0));
    QVERIFY(!isDarkAt(17.0, 60.0));
    QVERIFY(!isDarkAt(33.0, 60.0));

    QVERIFY(isDarkAt(71.0, 54.0));
    QVERIFY(!isDarkAt(88.0, 53.0));
}

void CadImportTest::chosenUnit()
{
    // A drawing saved as metric, but drawn in feet: the chosen unit decides
    const std::vector<std::pair<int, QString>> codes = {
        { 0, "SECTION" }, { 2, "HEADER" }, { 9, "$INSUNITS" }, { 70, "6" }, { 9, "$MEASUREMENT" }, { 70, "1" }, { 0, "ENDSEC" },
        { 0, "SECTION" }, { 2, "ENTITIES" },
        { 0, "LINE" }, { 8, "0" }, { 10, "0" }, { 20, "0" }, { 11, "100" }, { 21, "50" },
        { 0, "ENDSEC" },
        { 0, "EOF" } };

    PDFCadImportSettings settings;
    settings.scale = "1\" = 10'";
    settings.paperSize = QSizeF();
    settings.unit = PDFCadUnit::Feet;
    PDFDocument document;
    QStringList warnings;
    QVERIFY(PDFCadImport::importDxf(dxf(codes), "Feet", settings, &document, &warnings));
    const PDFViewport viewport = getViewport(document, 0, 0);
    QCOMPARE(viewport.getMeasure().getUnitLabel(), QString("ft"));
    QCOMPARE(viewport.getMeasure().getScaleRatio(), QString("1\" = 10'"));

    settings.unit = PDFCadUnit::Automatic;
    settings.scale = "1:100";
    QVERIFY(PDFCadImport::importDxf(dxf(codes), "Meters", settings, &document, &warnings));
    QCOMPARE(getViewport(document, 0, 0).getMeasure().getUnitLabel(), QString("m"));
}

void CadImportTest::invalidFiles()
{
    PDFDocument document;
    QVERIFY(!PDFCadImport::importDxf(QByteArray("AutoCAD Binary DXF\r\n\x1a"), "x", PDFCadImportSettings(), &document));
    QVERIFY(!PDFCadImport::importDxf(QByteArray("hello\nworld\n"), "x", PDFCadImportSettings(), &document));
    QVERIFY(!PDFCadImport::importDxf(dxf({ { 0, "SECTION" }, { 2, "ENTITIES" }, { 0, "ENDSEC" }, { 0, "EOF" } }), "x", PDFCadImportSettings(), &document));
    QVERIFY(!PDFCadImport::importDxf(QByteArray(), "x", PDFCadImportSettings(), &document));
}

void CadImportTest::documentCreator()
{
    QCOMPARE(PDFDocumentCreator::getFileKind("site.dxf"), PDFDocumentCreator::FileKind::Cad);
    QCOMPARE(PDFDocumentCreator::getFileKind("site.DWG"), PDFDocumentCreator::FileKind::Cad);
    QVERIFY(PDFDocumentCreator::isConvertibleFile("site.dxf"));
    QVERIFY(PDFDocumentCreator::getFileDialogFilter(true).contains("*.dxf"));

    PDFDocumentCreatorSettings settings;
    settings.cad.scale = "1\" = 30'";
    settings.cad.paperSize = QSizeF();
    settings.cad.unit = PDFCadUnit::Feet;
    settings.cad.layouts = false;
    QCOMPARE(PDFDocumentCreatorSettings::fromJson(settings.toJson()), settings);

    QTemporaryDir directory;
    const QString fileName = directory.filePath("site.dxf");
    {
        QFile file(fileName);
        QVERIFY(file.open(QFile::WriteOnly));
        file.write(createDrawing(true));
    }

    PDFDocumentCreator creator(settings);
    PDFDocumentCreator::Result result = creator.createDocument({ fileName });
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    QCOMPARE(result.document->getCatalog()->getPageCount(), size_t(1));
    QCOMPARE(getViewport(*result.document, 0, 0).getMeasure().getScaleRatio(), QString("1\" = 30'"));

    // DWG without the converter
    qputenv("PDF4QT_ODA_CONVERTER", directory.filePath("missing.exe").toUtf8());
    const QString dwgFileName = directory.filePath("site.dwg");
    {
        QFile file(dwgFileName);
        QVERIFY(file.open(QFile::WriteOnly));
        file.write("AC1027");
    }
    QVERIFY(PDFCadImport::findDwgConverter().isEmpty());
    result = creator.createDocument({ dwgFileName });
    QVERIFY(!result.isSuccess());
    QVERIFY(result.errorMessage.contains("ODA File Converter"));
    qunsetenv("PDF4QT_ODA_CONVERTER");
}

QTEST_MAIN(CadImportTest)

#include "tst_cadimporttest.moc"
