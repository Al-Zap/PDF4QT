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
    void tablesAndExternalReferences();
    void frozenLayers();
    void notPlottedLayers();
    void missingReferences();
    void rotatedParagraphText();
    void widePolylines();
    void chosenUnit();
    void strayEntity();
    void layoutLargerThanLimits();
    void croppedByPaper();
    void invalidFiles();
    void documentCreator();

private:
    /// Writes the group codes of a DXF file
    static QByteArray dxf(const std::vector<std::pair<int, QString>>& codes);
    static QByteArray createDrawing(bool withLayout, const QString& limitsWidth = "36", const QString& limitsHeight = "24", const std::vector<std::pair<int, QString>>& paperCodes = { });
    static int countDarkPixels(const QImage& image, QRectF pageRect, const PDFDocument& document, PDFInteger pageIndex);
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

QByteArray CadImportTest::createDrawing(bool withLayout, const QString& limitsWidth, const QString& limitsHeight, const std::vector<std::pair<int, QString>>& paperCodes)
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
                { 72, "1" }, { 10, "70" }, { 20, "20" }, { 11, "90" }, { 21, "20" },
                { 72, "1" }, { 10, "90" }, { 20, "20" }, { 11, "90" }, { 21, "30" },
                { 72, "1" }, { 10, "90" }, { 20, "30" }, { 11, "70" }, { 21, "30" },
                { 72, "1" }, { 10, "70" }, { 20, "30" }, { 11, "70" }, { 21, "20" },
            { 97, "0" }, { 75, "0" }, { 76, "1" }, { 52, "0" }, { 41, "1" }, { 77, "0" }, { 78, "1" },
            { 53, "45" }, { 43, "0" }, { 44, "0" }, { 45, "-1" }, { 46, "1" }, { 79, "0" },
            { 98, "0" },
    };

    if (withLayout)
    {
        codes.insert(codes.end(), paperCodes.cbegin(), paperCodes.cend());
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
        { 0, "LAYOUT" }, { 100, "AcDbPlotSettings" }, { 1, "" }, { 72, "0" }, { 100, "AcDbLayout" }, { 1, "Sheet 1" }, { 71, "1" }, { 10, "0" }, { 20, "0" }, { 11, limitsWidth }, { 21, limitsHeight }, { 330, "1B" },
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

int CadImportTest::countDarkPixels(const QImage& image, QRectF pageRect, const PDFDocument& document, PDFInteger pageIndex)
{
    const QRectF mediaBox = document.getCatalog()->getPage(pageIndex)->getMediaBox();
    int count = 0;
    for (int y = int(mediaBox.bottom() - pageRect.bottom()); y <= int(mediaBox.bottom() - pageRect.top()); ++y)
    {
        for (int x = int(pageRect.left() - mediaBox.left()); x <= int(pageRect.right() - mediaBox.left()); ++x)
        {
            if (image.rect().contains(x, y) && qGray(image.pixel(x, y)) < 200)
            {
                ++count;
            }
        }
    }
    return count;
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

    // Units as words, a plain number is inches on the paper and feet of the drawing
    QCOMPARE(PDFCadImport::parseScale("1 in = 20 ft").value_or(0.0), 240.0);
    QCOMPARE(PDFCadImport::parseScale("1in=20ft").value_or(0.0), 240.0);
    QCOMPARE(PDFCadImport::parseScale("1 in. = 20 feet.").value_or(0.0), 240.0);
    QCOMPARE(PDFCadImport::parseScale("1\" = 20").value_or(0.0), 240.0);
    QCOMPARE(PDFCadImport::parseScale("1=20").value_or(0.0), 240.0);
    QCOMPARE(PDFCadImport::parseScale("1 = 20'").value_or(0.0), 240.0);
    QCOMPARE(PDFCadImport::parseScale("1:240").value_or(0.0), 240.0);
    QVERIFY(!PDFCadImport::parseScale("1 cm = 5"));
    QVERIFY(!PDFCadImport::parseScale("1 = "));
    QVERIFY(!PDFCadImport::parseScale("1 = 0"));
    QVERIFY(!PDFCadImport::parseScale("in = ft"));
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

    // The pattern hatch 70..90 ft x 20..30 ft is drawn by lines at 45 degrees, 1.41 ft from each other:
    // some 14 lines cross the middle row of the area, the paper between them stays white
    const QRectF hatchRect(36.0 + 7.1 * 72.0, 36.0 + 2.1 * 72.0, 1.8 * 72.0, 0.8 * 72.0);
    const int hatchPixels = countDarkPixels(image, hatchRect, document, 0);
    QVERIFY2(hatchPixels > 50, qPrintable(QString::number(hatchPixels)));
    QVERIFY(hatchPixels < int(hatchRect.width() * hatchRect.height() * 0.6));
    const int rowPixels = countDarkPixels(image, QRectF(hatchRect.left(), hatchRect.center().y(), hatchRect.width(), 0.5), document, 0);
    QVERIFY2(rowPixels >= 8, qPrintable(QString::number(rowPixels)));

    // The hidden circle is not drawn, unless the layer is on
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

    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(" ")));

    // A scale which is not understood is reported, the automatic scale is used
    settings.scale = "twenty";
    result = PDFCadImport::importDxf(createDrawing(false), "Site", settings, &document, &warnings);
    QVERIFY(result);
    QCOMPARE(warnings.size(), qsizetype(1));
    QVERIFY(warnings.front().contains("twenty"));
    warnings.clear();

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
    QVERIFY(!content.contains(QByteArray("HELLO").toHex()));

    // Objects partially in the viewport are kept: the multiline text at 70 ft, the line 0..100 ft,
    // the dashed polyline, both hatches and the block at (80, 80) ft reaching down to 78 ft
    QVERIFY(content.contains(QByteArray("FIRST").toHex()));
    QVERIFY(content.contains("] 0 d"));
    QVERIFY(content.contains("f*"));
    QVERIFY(countDarkPixels(image, QRectF(13.0 * 72.0 + 7.1 * 72.0, 9.5 * 72.0 + 2.1 * 72.0, 1.8 * 72.0, 0.8 * 72.0), document, 0) > 50);
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(" ")));

    // A viewport showing only the surroundings of the solid hatch: the line of the bottom, the texts
    // and the pattern hatch are not in the page, the solid hatch is
    {
        const std::vector<std::pair<int, QString>> smallViewport = {
            { 0, "VIEWPORT" }, { 8, "0" }, { 67, "1" }, { 10, "5" }, { 20, "5" }, { 40, "2" }, { 41, "2" }, { 68, "3" }, { 69, "3" }, { 12, "25" }, { 22, "25" }, { 45, "20" } };
        PDFDocument smallDocument;
        QVERIFY(PDFCadImport::importDxf(createDrawing(true, "36", "24", smallViewport), "Sheets", PDFCadImportSettings(), &smallDocument, &warnings));
        const QByteArray smallContent = smallDocument.getDecodedStream(smallDocument.getCatalog()->getPage(0)->getContents().getStream());
        const qsizetype firstClipEnd = smallContent.indexOf("Q\n", smallContent.indexOf(" re W n"));
        QVERIFY(firstClipEnd > 0);
        const QByteArray clipped = smallContent.left(firstClipEnd);
        QVERIFY(clipped.contains("f*"));
        QVERIFY(!clipped.contains(QByteArray("FIRST").toHex()));
        QVERIFY(!clipped.contains("] 0 d"));
        QVERIFY(!clipped.contains(" S\n") && !clipped.contains("\nS\n"));
        QVERIFY(isDark(renderPage(smallDocument, 0), QPointF(5.0 * 72.0, 5.0 * 72.0), smallDocument, 0));
    }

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
        { 0, "LWPOLYLINE" }, { 8, "0" }, { 90, "1" }, { 70, "0" }, { 10, "45" }, { 20, "45" },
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
    QVERIFY(isDark(image, drawingPoint(100.0, 40.0), document, 0));                    // point
    QVERIFY(isDark(image, drawingPoint(45.0, 45.0), document, 0));                     // polyline of one vertex

    // Special characters of the text
    const PDFPage* page = document.getCatalog()->getPage(0);
    const QByteArray content = document.getDecodedStream(page->getContents().getStream());
    QVERIFY(content.contains(QByteArray("\xD8 4\xB0").toHex()));
}

void CadImportTest::tablesAndExternalReferences()
{
    const std::vector<std::pair<int, QString>> head = {
        { 0, "SECTION" }, { 2, "HEADER" }, { 9, "$INSUNITS" }, { 70, "1" }, { 0, "ENDSEC" },
        { 0, "SECTION" }, { 2, "BLOCKS" },
        { 0, "BLOCK" }, { 2, "*T1" }, { 70, "1" }, { 10, "0" }, { 20, "0" },
        { 0, "LINE" }, { 8, "0" }, { 10, "0" }, { 20, "0" }, { 11, "10" }, { 21, "0" },
        { 0, "ENDBLK" },
        { 0, "BLOCK" }, { 2, "CIVIL-BASE" }, { 70, "4" }, { 10, "0" }, { 20, "0" }, { 1, "..\\Base\\Civil.dwg" },
        { 0, "ENDBLK" },
        { 0, "ENDSEC" },
        { 0, "SECTION" }, { 2, "ENTITIES" } };
    const std::vector<std::pair<int, QString>> reference = {
        { 0, "INSERT" }, { 8, "0" }, { 2, "CIVIL-BASE" }, { 10, "0" }, { 20, "0" } };
    const std::vector<std::pair<int, QString>> objects = {
        { 0, "LINE" }, { 8, "0" }, { 10, "0" }, { 20, "0" }, { 11, "50" }, { 21, "0" },
        // The table is turned by its direction to the vertical, the codes 41 and 70 are not a scale and an array
        { 0, "ACAD_TABLE" }, { 8, "0" }, { 2, "*T1" }, { 10, "30" }, { 20, "10" }, { 11, "0" }, { 21, "1" }, { 41, "5" }, { 70, "3" } };
    const std::vector<std::pair<int, QString>> end = { { 0, "ENDSEC" }, { 0, "EOF" } };

    std::vector<std::pair<int, QString>> codes = head;
    codes.insert(codes.end(), reference.cbegin(), reference.cend());
    codes.insert(codes.end(), objects.cbegin(), objects.cend());
    codes.insert(codes.end(), end.cbegin(), end.cend());

    PDFCadImportSettings settings;
    settings.scale = "1:1";
    settings.paperSize = QSizeF();
    PDFDocument document;
    QStringList warnings;
    PDFOperationResult result = PDFCadImport::importDxf(dxf(codes), "Table", settings, &document, &warnings);
    QVERIFY2(result, qPrintable(result.getErrorMessage()));

    // The table is drawn by its block, the external drawing is reported by its file
    QCOMPARE(warnings.size(), 1);
    QVERIFY2(warnings.front().contains("Civil.dwg"), qPrintable(warnings.front()));
    QVERIFY(!warnings.front().contains("ACAD_TABLE"));

    const QImage image = renderPage(document, 0);
    auto drawingPoint = [](PDFReal x, PDFReal y) { return QPointF(36.0 + x * 72.0, 36.0 + y * 72.0); };
    QVERIFY(isDark(image, drawingPoint(30.0, 15.0), document, 0));
    QVERIFY(isDark(image, drawingPoint(30.0, 19.0), document, 0));
    QVERIFY(!isDark(image, drawingPoint(35.0, 10.0), document, 0));

    // A drawing with nothing else than the external drawings says why it is empty
    codes = head;
    codes.insert(codes.end(), reference.cbegin(), reference.cend());
    codes.insert(codes.end(), end.cbegin(), end.cend());
    result = PDFCadImport::importDxf(dxf(codes), "Reference", settings, &document, &warnings);
    QVERIFY(!result);
    QVERIFY2(result.getErrorMessage().contains("Civil.dwg"), qPrintable(result.getErrorMessage()));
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

void CadImportTest::notPlottedLayers()
{
    // Construction lines on a layer, which is not plotted, are not drawn, as on the plotted sheets
    const std::vector<std::pair<int, QString>> codes = {
        { 0, "SECTION" }, { 2, "HEADER" }, { 9, "$INSUNITS" }, { 70, "1" }, { 0, "ENDSEC" },
        { 0, "SECTION" }, { 2, "TABLES" },
        { 0, "TABLE" }, { 2, "LAYER" },
        { 0, "LAYER" }, { 2, "Walls" }, { 70, "0" }, { 62, "7" }, { 290, "1" },
        { 0, "LAYER" }, { 2, "Construction" }, { 70, "0" }, { 62, "7" }, { 290, "0" },
        { 0, "ENDTAB" },
        { 0, "ENDSEC" },
        { 0, "SECTION" }, { 2, "ENTITIES" },
        { 0, "LINE" }, { 8, "Walls" }, { 10, "0" }, { 20, "0" }, { 11, "20" }, { 21, "0" },
        { 0, "LINE" }, { 8, "Construction" }, { 10, "0" }, { 20, "5" }, { 11, "20" }, { 21, "5" },
        { 0, "LINE" }, { 8, "Walls" }, { 10, "0" }, { 20, "10" }, { 11, "20" }, { 21, "10" },
        { 0, "ENDSEC" },
        { 0, "EOF" } };

    PDFDocument document;
    PDFCadImportSettings settings;
    settings.scale = "1:1";
    QVERIFY(PDFCadImport::importDxf(dxf(codes), "Plot", settings, &document, nullptr));

    const QImage image = renderPage(document, 0);
    const QPointF center = document.getCatalog()->getPage(0)->getMediaBox().center();
    QVERIFY(isDark(image, center + QPointF(0.0, -5.0 * 72.0), document, 0));
    QVERIFY(isDark(image, center + QPointF(0.0, 5.0 * 72.0), document, 0));
    QVERIFY(!isDark(image, center, document, 0));
}

void CadImportTest::missingReferences()
{
    // The site plan is an external reference, which was not bound: its block is empty
    const std::vector<std::pair<int, QString>> codes = {
        { 0, "SECTION" }, { 2, "HEADER" }, { 9, "$INSUNITS" }, { 70, "1" }, { 0, "ENDSEC" },
        { 0, "SECTION" }, { 2, "BLOCKS" },
        { 0, "BLOCK" }, { 2, "XSITE" }, { 70, "4" }, { 10, "0" }, { 20, "0" }, { 1, "xrefs/site-base.dwg" },
        { 0, "ENDBLK" },
        { 0, "BLOCK" }, { 2, "XBOUND" }, { 70, "36" }, { 10, "0" }, { 20, "0" }, { 1, "xrefs/building.dwg" },
        { 0, "LINE" }, { 8, "0" }, { 10, "0" }, { 20, "0" }, { 11, "10" }, { 21, "0" },
        { 0, "ENDBLK" },
        { 0, "ENDSEC" },
        { 0, "SECTION" }, { 2, "ENTITIES" },
        { 0, "LINE" }, { 8, "0" }, { 10, "0" }, { 20, "0" }, { 11, "20" }, { 21, "0" },
        { 0, "INSERT" }, { 8, "0" }, { 2, "XSITE" }, { 10, "0" }, { 20, "0" },
        { 0, "INSERT" }, { 8, "0" }, { 2, "XBOUND" }, { 10, "0" }, { 20, "5" },
        { 0, "ENDSEC" },
        { 0, "EOF" } };

    PDFDocument document;
    QStringList warnings;
    QVERIFY(PDFCadImport::importDxf(dxf(codes), "References", PDFCadImportSettings(), &document, &warnings));
    QCOMPARE(warnings.size(), qsizetype(1));
    QVERIFY2(warnings.front().contains("xrefs/site-base.dwg"), qPrintable(warnings.front()));
    QVERIFY2(!warnings.front().contains("building.dwg"), qPrintable(warnings.front()));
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

void CadImportTest::strayEntity()
{
    // A site of 600 x 400 ft in state plane coordinates and a line left at the origin of the drawing
    auto createSite = [](int strayCount, int siteLineCount)
    {
        std::vector<std::pair<int, QString>> codes = {
            { 0, "SECTION" }, { 2, "HEADER" }, { 9, "$INSUNITS" }, { 70, "2" }, { 0, "ENDSEC" },
            { 0, "SECTION" }, { 2, "ENTITIES" },
            { 0, "LWPOLYLINE" }, { 8, "0" }, { 90, "4" }, { 70, "1" }, { 10, "2400000" }, { 20, "310000" }, { 10, "2400600" }, { 20, "310000" },
                { 10, "2400600" }, { 20, "310400" }, { 10, "2400000" }, { 20, "310400" } };
        for (int i = 0; i < siteLineCount; ++i)
        {
            const QString y = QString::number(310000 + 4 * (i + 1));
            const std::vector<std::pair<int, QString>> line = { { 0, "LINE" }, { 8, "0" }, { 10, "2400100" }, { 20, y }, { 11, "2400500" }, { 21, y } };
            codes.insert(codes.end(), line.cbegin(), line.cend());
        }
        for (int i = 0; i < strayCount; ++i)
        {
            const QString y = QString::number(i);
            const std::vector<std::pair<int, QString>> line = { { 0, "LINE" }, { 8, "0" }, { 10, "0" }, { 20, y }, { 11, "1" }, { 21, y } };
            codes.insert(codes.end(), line.cbegin(), line.cend());
        }
        const std::vector<std::pair<int, QString>> end = { { 0, "ENDSEC" }, { 0, "EOF" } };
        codes.insert(codes.end(), end.cbegin(), end.cend());
        return dxf(codes);
    };

    auto getRatio = [](const PDFDocument& document)
    {
        return PDFCadImport::parseScale(getViewport(document, 0, 0).getMeasure().getScaleRatio()).value_or(0.0);
    };

    // One line of 80 objects far away: the site decides the scale (600 ft on 35 in is 1" = 20'), a warning tells it
    PDFDocument document;
    QStringList warnings;
    QVERIFY(PDFCadImport::importDxf(createSite(1, 79), "Site", PDFCadImportSettings(), &document, &warnings));
    QVERIFY2(getRatio(document) > 0.0 && getRatio(document) <= 600.0, qPrintable(QString::number(getRatio(document))));
    QCOMPARE(warnings.size(), qsizetype(1));
    QVERIFY(warnings.front().contains("1 "));

    // The site is on the page: its lower left corner is dark
    const QRectF mediaBox = document.getCatalog()->getPage(0)->getMediaBox();
    const PDFReal factor = 12.0 / getRatio(document) * 72.0;
    const QPointF corner = mediaBox.center() - QPointF(300.0, 200.0) * factor;
    QVERIFY(isDark(renderPage(document, 0), corner, document, 0));

    // A typed scale and a page of the size of the drawing: the page is the site, not 80 000 inches
    PDFCadImportSettings settings;
    settings.scale = "1\" = 30'";
    settings.paperSize = QSizeF();
    warnings.clear();
    QVERIFY(PDFCadImport::importDxf(createSite(1, 79), "Site", settings, &document, &warnings));
    QCOMPARE(getRatio(document), 360.0);
    QVERIFY(std::abs(document.getCatalog()->getPage(0)->getMediaBox().width() - 21.0 * 72.0) < 1.0);
    QCOMPARE(warnings.size(), qsizetype(1));

    // A larger share of the objects far away is a part of the drawing (two areas of a site): nothing is left out
    warnings.clear();
    QVERIFY(PDFCadImport::importDxf(createSite(20, 60), "Site", PDFCadImportSettings(), &document, &warnings));
    QVERIFY(getRatio(document) > 100000.0);
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(" ")));

    // Two objects: none of them is the stray one
    QVERIFY(PDFCadImport::importDxf(createSite(1, 0), "Site", PDFCadImportSettings(), &document, &warnings));
    QVERIFY(getRatio(document) > 100000.0);
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(" ")));

    // Objects next to the drawing (a legend 2000 ft from a site of 600 ft) are kept
    {
        std::vector<std::pair<int, QString>> codes = { { 0, "SECTION" }, { 2, "HEADER" }, { 9, "$INSUNITS" }, { 70, "2" }, { 0, "ENDSEC" }, { 0, "SECTION" }, { 2, "ENTITIES" } };
        for (int i = 0; i < 100; ++i)
        {
            const QString y = QString::number(4 * i);
            const std::vector<std::pair<int, QString>> line = { { 0, "LINE" }, { 8, "0" }, { 10, "0" }, { 20, y }, { 11, "600" }, { 21, y } };
            codes.insert(codes.end(), line.cbegin(), line.cend());
        }
        const std::vector<std::pair<int, QString>> end = { { 0, "LINE" }, { 8, "0" }, { 10, "2600" }, { 20, "0" }, { 11, "2700" }, { 21, "0" }, { 0, "ENDSEC" }, { 0, "EOF" } };
        codes.insert(codes.end(), end.cbegin(), end.cend());
        QVERIFY(PDFCadImport::importDxf(dxf(codes), "Site", PDFCadImportSettings(), &document, &warnings));
        QVERIFY(2700.0 * 12.0 / getRatio(document) <= 35.0);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(" ")));
    }
}

void CadImportTest::layoutLargerThanLimits()
{
    // The limits of the layout were left as 12 x 9 in, the border of the sheet is 36 x 24 in
    const std::vector<std::pair<int, QString>> border = {
        { 0, "LWPOLYLINE" }, { 8, "0" }, { 67, "1" }, { 90, "4" }, { 70, "1" }, { 10, "0" }, { 20, "0" }, { 10, "36" }, { 20, "0" }, { 10, "36" }, { 20, "24" }, { 10, "0" }, { 20, "24" } };
    PDFDocument document;
    QStringList warnings;
    QVERIFY(PDFCadImport::importDxf(createDrawing(true, "12", "9", border), "Sheets", PDFCadImportSettings(), &document, &warnings));
    QRectF mediaBox = document.getCatalog()->getPage(0)->getMediaBox();
    QVERIFY2(std::abs(mediaBox.width() - 36.0 * 72.0) < 1.0, qPrintable(QString::number(mediaBox.width())));
    QVERIFY2(std::abs(mediaBox.height() - 24.0 * 72.0) < 1.0, qPrintable(QString::number(mediaBox.height())));
    QCOMPARE(warnings.size(), qsizetype(1));
    QVERIFY(warnings.front().contains("Sheet 1"));

    // The viewport is in the page
    const PDFViewport viewport = getViewport(document, 0, 0);
    QVERIFY(mediaBox.adjusted(-0.01, -0.01, 0.01, 0.01).contains(viewport.getBoundingBox()));
    QVERIFY(isDark(renderPage(document, 0), QPointF(18.0 * 72.0, 9.5 * 72.0), document, 0));

    // Notes left next to the sheet, which do not touch it, do not enlarge the page
    const std::vector<std::pair<int, QString>> note = {
        { 0, "TEXT" }, { 8, "0" }, { 67, "1" }, { 10, "50" }, { 20, "10" }, { 40, "0.25" }, { 1, "UNUSED NOTE" } };
    warnings.clear();
    QVERIFY(PDFCadImport::importDxf(createDrawing(true, "36", "24", note), "Sheets", PDFCadImportSettings(), &document, &warnings));
    QCOMPARE(document.getCatalog()->getPage(0)->getMediaBox().size(), QSizeF(36.0 * 72.0, 24.0 * 72.0));
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(" ")));

    // Layout without limits: the page is the bounds of the objects and of all viewports, not only of the last one
    const std::vector<std::pair<int, QString>> secondViewport = {
        { 0, "VIEWPORT" }, { 8, "0" }, { 67, "1" }, { 10, "50" }, { 20, "12" }, { 40, "10" }, { 41, "10" }, { 68, "3" }, { 69, "3" }, { 12, "50" }, { 22, "25" }, { 45, "100" } };
    QVERIFY(PDFCadImport::importDxf(createDrawing(true, "0", "0", secondViewport), "Sheets", PDFCadImportSettings(), &document, &warnings));
    mediaBox = document.getCatalog()->getPage(0)->getMediaBox();
    QVERIFY2(std::abs(mediaBox.width() - (55.0 - 8.0) * 72.0) < 1.0, qPrintable(QString::number(mediaBox.width())));
    QVERIFY(mediaBox.adjusted(-0.01, -0.01, 0.01, 0.01).contains(getViewport(document, 0, 0).getBoundingBox()));
    QVERIFY(mediaBox.adjusted(-0.01, -0.01, 0.01, 0.01).contains(getViewport(document, 0, 1).getBoundingBox()));
}

void CadImportTest::croppedByPaper()
{
    // 100 ft at 1" = 2' is 50 in, the paper is 17 x 11 in
    PDFCadImportSettings settings;
    settings.scale = "1\" = 2'";
    settings.paperSize = QSizeF(17.0 * 72.0, 11.0 * 72.0);
    PDFDocument document;
    QStringList warnings;
    QVERIFY(PDFCadImport::importDxf(createDrawing(false), "Site", settings, &document, &warnings));
    QCOMPARE(document.getCatalog()->getPage(0)->getMediaBox().size(), QSizeF(17.0 * 72.0, 11.0 * 72.0));
    QCOMPARE(getViewport(document, 0, 0).getMeasure().getScaleRatio(), QString("1/2\" = 1'-0\""));
    QCOMPARE(warnings.size(), qsizetype(1));
    QVERIFY2(warnings.front().contains("1/2\" = 1'-0\"") && warnings.front().contains("50.0 x"), qPrintable(warnings.front()));

    // The drawing fits the paper: no warning
    settings.scale = "1\" = 10'";
    warnings.clear();
    QVERIFY(PDFCadImport::importDxf(createDrawing(false), "Site", settings, &document, &warnings));
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(" ")));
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
