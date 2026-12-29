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

#include <QtTest>

#include "pdfdocumentbuilder.h"
#include "pdfmeasure.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"

#include <QBuffer>

class MeasureTest : public QObject
{
    Q_OBJECT

private slots:
    void test_number_format_defaults();
    void test_number_format_decimal();
    void test_number_format_round_and_truncate();
    void test_number_format_fraction();
    void test_number_format_prefix_label();
    void test_number_format_array_feet_inches();
    void test_measure_invalid();
    void test_measure_distance_and_area();
    void test_measure_y_defaults_to_x();
    void test_measure_anisotropic();
    void test_viewport_parsing();
    void test_viewport_overlapping();
    void test_viewport_missing();
    void test_viewport_editing();
    void test_viewport_rotated_page();

private:
    /// Creates a number format dictionary. Items are given as pairs of the key
    /// and the already built object.
    static pdf::PDFObject createNumberFormat(const QString& unitLabel,
                                             pdf::PDFReal conversionFactor,
                                             const char* fractionDisplay = nullptr,
                                             pdf::PDFInteger denominator = -1,
                                             bool fixedDenominator = false,
                                             const char* order = nullptr,
                                             const QString* labelPrefix = nullptr,
                                             const QString* thousandSeparator = nullptr,
                                             const QString* decimalSeparator = nullptr);

    static pdf::PDFObject createArray(const std::vector<pdf::PDFObject>& objects);
};

pdf::PDFObject MeasureTest::createNumberFormat(const QString& unitLabel,
                                               pdf::PDFReal conversionFactor,
                                               const char* fractionDisplay,
                                               pdf::PDFInteger denominator,
                                               bool fixedDenominator,
                                               const char* order,
                                               const QString* labelPrefix,
                                               const QString* thousandSeparator,
                                               const QString* decimalSeparator)
{
    pdf::PDFObjectFactory factory;

    factory.beginDictionary();

    factory.beginDictionaryItem("Type");
    factory << pdf::WrapName("NumberFormat");
    factory.endDictionaryItem();

    factory.beginDictionaryItem("U");
    factory << unitLabel;
    factory.endDictionaryItem();

    factory.beginDictionaryItem("C");
    factory << conversionFactor;
    factory.endDictionaryItem();

    if (fractionDisplay)
    {
        factory.beginDictionaryItem("F");
        factory << pdf::WrapName(fractionDisplay);
        factory.endDictionaryItem();
    }

    if (denominator > 0)
    {
        factory.beginDictionaryItem("D");
        factory << denominator;
        factory.endDictionaryItem();
    }

    if (fixedDenominator)
    {
        factory.beginDictionaryItem("FD");
        factory << true;
        factory.endDictionaryItem();
    }

    if (order)
    {
        factory.beginDictionaryItem("O");
        factory << pdf::WrapName(order);
        factory.endDictionaryItem();
    }

    if (labelPrefix)
    {
        factory.beginDictionaryItem("PS");
        factory << *labelPrefix;
        factory.endDictionaryItem();
    }

    if (thousandSeparator)
    {
        factory.beginDictionaryItem("RT");
        factory << *thousandSeparator;
        factory.endDictionaryItem();
    }

    if (decimalSeparator)
    {
        factory.beginDictionaryItem("RD");
        factory << *decimalSeparator;
        factory.endDictionaryItem();
    }

    factory.endDictionary();

    return factory.takeObject();
}

pdf::PDFObject MeasureTest::createArray(const std::vector<pdf::PDFObject>& objects)
{
    pdf::PDFObjectFactory factory;

    factory.beginArray();
    for (const pdf::PDFObject& object : objects)
    {
        factory << object;
    }
    factory.endArray();

    return factory.takeObject();
}

void MeasureTest::test_number_format_defaults()
{
    pdf::PDFObjectStorage storage;

    // Only the required entries are present, everything else must default
    pdf::PDFNumberFormat format = pdf::PDFNumberFormat::parse(&storage, createNumberFormat("mm", 1.0));

    QCOMPARE(format.getUnitLabel(), QString("mm"));
    QCOMPARE(format.getConversionFactor(), 1.0);
    QCOMPARE(format.getFractionDisplay(), pdf::PDFNumberFormat::FractionDisplay::Decimal);
    QCOMPARE(format.getDenominator(), pdf::PDFInteger(100));
    QCOMPARE(format.hasFixedDenominator(), false);
    QCOMPARE(format.getThousandSeparator(), QString(","));
    QCOMPARE(format.getDecimalSeparator(), QString("."));
    QCOMPARE(format.getOrder(), pdf::PDFNumberFormat::Order::Suffix);
}

void MeasureTest::test_number_format_decimal()
{
    pdf::PDFObjectStorage storage;

    // Denominator 100 means two decimal places
    std::vector<pdf::PDFNumberFormat> formats = { pdf::PDFNumberFormat::parse(&storage, createNumberFormat("mm", 1.0)) };
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 1234.5), QString("1,234.50 mm"));

    // Denominator 1 means no decimal places at all. The value is rounded away
    // from zero, the same way as the round fraction display does it.
    formats = { pdf::PDFNumberFormat::parse(&storage, createNumberFormat("mm", 1.0, "D", 1)) };
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 1234.4), QString("1,234 mm"));
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 1234.5), QString("1,235 mm"));
    QCOMPARE(pdf::PDFNumberFormat::format(formats, -1234.5), QString("-1,235 mm"));

    // Custom separators, as they are defined by the RT/RD entries
    const QString thousandSeparator(" ");
    const QString decimalSeparator(",");
    formats = { pdf::PDFNumberFormat::parse(&storage, createNumberFormat("m", 0.001, "D", 1000, false, nullptr, nullptr, &thousandSeparator, &decimalSeparator)) };
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 1234567.0), QString("1 234,567 m"));

    // Negative values must keep the sign and must be grouped correctly
    formats = { pdf::PDFNumberFormat::parse(&storage, createNumberFormat("mm", 1.0, "D", 1)) };
    QCOMPARE(pdf::PDFNumberFormat::format(formats, -12345.0), QString("-12,345 mm"));
}

void MeasureTest::test_number_format_round_and_truncate()
{
    pdf::PDFObjectStorage storage;

    std::vector<pdf::PDFNumberFormat> roundFormat = { pdf::PDFNumberFormat::parse(&storage, createNumberFormat("in", 1.0, "R")) };
    QCOMPARE(pdf::PDFNumberFormat::format(roundFormat, 2.6), QString("3 in"));
    QCOMPARE(pdf::PDFNumberFormat::format(roundFormat, 2.4), QString("2 in"));

    std::vector<pdf::PDFNumberFormat> truncateFormat = { pdf::PDFNumberFormat::parse(&storage, createNumberFormat("in", 1.0, "T")) };
    QCOMPARE(pdf::PDFNumberFormat::format(truncateFormat, 2.9), QString("2 in"));
    QCOMPARE(pdf::PDFNumberFormat::format(truncateFormat, -2.9), QString("-2 in"));
}

void MeasureTest::test_number_format_fraction()
{
    pdf::PDFObjectStorage storage;

    // 2.5 inches with denominator 16 is 2 8/16, which is reduced to 2 1/2
    std::vector<pdf::PDFNumberFormat> formats = { pdf::PDFNumberFormat::parse(&storage, createNumberFormat("in", 1.0, "F", 16)) };
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 2.5), QString("2 1/2 in"));

    // With a fixed denominator the fraction must not be reduced
    formats = { pdf::PDFNumberFormat::parse(&storage, createNumberFormat("in", 1.0, "F", 16, true)) };
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 2.5), QString("2 8/16 in"));

    // Whole value has no fractional part displayed
    formats = { pdf::PDFNumberFormat::parse(&storage, createNumberFormat("in", 1.0, "F", 16)) };
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 3.0), QString("3 in"));

    // Value below one is displayed without the leading zero
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 0.25), QString("1/4 in"));

    // Rounding of the fraction reaches the whole unit
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 2.9999), QString("3 in"));
}

void MeasureTest::test_number_format_prefix_label()
{
    pdf::PDFObjectStorage storage;

    const QString emptyPrefix;
    std::vector<pdf::PDFNumberFormat> formats = { pdf::PDFNumberFormat::parse(&storage, createNumberFormat("$", 1.0, "D", 100, false, "P", &emptyPrefix)) };
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 12.5), QString("$12.50"));
}

void MeasureTest::test_number_format_array_feet_inches()
{
    pdf::PDFObjectStorage storage;

    // Feet and inches - the second element formats the fractional part
    // left over by the first one
    pdf::PDFObject array = createArray({ createNumberFormat("ft", 1.0, "T"),
                                         createNumberFormat("in", 12.0, "D", 1) });

    std::vector<pdf::PDFNumberFormat> formats = pdf::PDFNumberFormat::parseArray(&storage, array);
    QCOMPARE(formats.size(), size_t(2));

    // 3.5 ft is 3 ft and 6 in
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 3.5), QString("3 ft 6 in"));

    // Inches rounded up to a whole foot are added to the feet
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 99.99), QString("100 ft 0 in"));
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 99.95), QString("99 ft 11 in"));
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 1.0 / 3.0 * 3.0), QString("1 ft 0 in"));
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 0.0), QString("0 ft 0 in"));

    // The same with fractions, whole and truncated inches
    array = createArray({ createNumberFormat("ft", 1.0, "T"), createNumberFormat("in", 12.0, "F", 16) });
    formats = pdf::PDFNumberFormat::parseArray(&storage, array);
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 99.999), QString("100 ft 0 in"));
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 12.0 + 6.5 / 12.0), QString("12 ft 6 1/2 in"));
    array = createArray({ createNumberFormat("ft", 1.0, "T"), createNumberFormat("in", 12.0, "R") });
    formats = pdf::PDFNumberFormat::parseArray(&storage, array);
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 99.99), QString("100 ft 0 in"));
    array = createArray({ createNumberFormat("ft", 1.0, "T"), createNumberFormat("in", 12.0, "T") });
    formats = pdf::PDFNumberFormat::parseArray(&storage, array);
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 99.99), QString("99 ft 11 in"));

    // A single dictionary instead of an array must be tolerated
    formats = pdf::PDFNumberFormat::parseArray(&storage, createNumberFormat("ft", 1.0, "D", 1));
    QCOMPARE(formats.size(), size_t(1));
    QCOMPARE(pdf::PDFNumberFormat::format(formats, 3.0), QString("3 ft"));

    // Empty format array produces an empty string
    QCOMPARE(pdf::PDFNumberFormat::format(std::vector<pdf::PDFNumberFormat>(), 3.0), QString());
}

void MeasureTest::test_measure_invalid()
{
    pdf::PDFObjectStorage storage;

    pdf::PDFMeasure measure = pdf::PDFMeasure::parse(&storage, pdf::PDFObject());
    QCOMPARE(measure.isValid(), false);
    QCOMPARE(measure.getUnitsPerUserSpaceUnit(), 0.0);
    QCOMPARE(measure.formatDistance(100.0), QString());
    QCOMPARE(measure.formatArea(100.0), QString());
    QCOMPARE(measure.formatAngle(45.0), QString());
}

void MeasureTest::test_measure_distance_and_area()
{
    pdf::PDFObjectStorage storage;

    // Example based on the PDF specification - 1 in on the paper is 0.1 mi
    // in reality, so one point of the default user space is 0.00139 mi
    pdf::PDFObjectFactory factory;
    factory.beginDictionary();

    factory.beginDictionaryItem("Type");
    factory << pdf::WrapName("Measure");
    factory.endDictionaryItem();

    factory.beginDictionaryItem("Subtype");
    factory << pdf::WrapName("RL");
    factory.endDictionaryItem();

    factory.beginDictionaryItem("R");
    factory << QString("1 in = 0.1 mi");
    factory.endDictionaryItem();

    factory.beginDictionaryItem("X");
    factory << createArray({ createNumberFormat("mi", 0.00139, "D", 100000) });
    factory.endDictionaryItem();

    factory.beginDictionaryItem("D");
    factory << createArray({ createNumberFormat("mi", 1.0, "D", 100) });
    factory.endDictionaryItem();

    factory.beginDictionaryItem("A");
    factory << createArray({ createNumberFormat("acres", 640.0, "D", 100) });
    factory.endDictionaryItem();

    factory.beginDictionaryItem("T");
    factory << createArray({ createNumberFormat(QString::fromUtf8("°"), 1.0, "D", 10) });
    factory.endDictionaryItem();

    factory.endDictionary();

    pdf::PDFMeasure measure = pdf::PDFMeasure::parse(&storage, factory.takeObject());

    QVERIFY(measure.isValid());
    QVERIFY(measure.isRectilinear());
    QCOMPARE(measure.getScaleRatio(), QString("1 in = 0.1 mi"));
    QCOMPARE(measure.getUnitLabel(), QString("mi"));
    QCOMPARE(measure.getUnitsPerUserSpaceUnit(), 0.00139);
    QCOMPARE(measure.getFactorYX(), 1.0);

    // 1000 points of the default user space are 1.39 mi
    QCOMPARE(measure.formatDistance(1000.0), QString("1.39 mi"));

    // Area conversion applies the x factor twice - 1000000 square points
    // are 1.9321 square miles, which is 1236.54 acres
    QCOMPARE(measure.formatArea(1000000.0), QString("1,236.54 acres"));

    // Angle is passed through in degrees
    QCOMPARE(measure.formatAngle(45.24), QString::fromUtf8("45.2 °"));
}

void MeasureTest::test_measure_y_defaults_to_x()
{
    pdf::PDFObjectStorage storage;

    pdf::PDFObjectFactory factory;
    factory.beginDictionary();

    factory.beginDictionaryItem("Subtype");
    factory << pdf::WrapName("RL");
    factory.endDictionaryItem();

    factory.beginDictionaryItem("X");
    factory << createArray({ createNumberFormat("m", 0.5) });
    factory.endDictionaryItem();

    factory.endDictionary();

    pdf::PDFMeasure measure = pdf::PDFMeasure::parse(&storage, factory.takeObject());

    QVERIFY(measure.isValid());
    QCOMPARE(measure.getYFormat().size(), size_t(1));
    QCOMPARE(measure.getYFormat().front().getConversionFactor(), 0.5);

    // Distance format is missing, the x format must be used directly
    QCOMPARE(measure.formatDistance(10.0), QString("5.00 m"));
}

void MeasureTest::test_measure_anisotropic()
{
    pdf::PDFObjectStorage storage;

    // The x axis and the y axis use a different conversion and the units
    // of the y axis are twice as long as the units of the x axis
    pdf::PDFObjectFactory factory;
    factory.beginDictionary();

    factory.beginDictionaryItem("Subtype");
    factory << pdf::WrapName("RL");
    factory.endDictionaryItem();

    factory.beginDictionaryItem("X");
    factory << createArray({ createNumberFormat("m", 0.5) });
    factory.endDictionaryItem();

    factory.beginDictionaryItem("Y");
    factory << createArray({ createNumberFormat("m", 0.25) });
    factory.endDictionaryItem();

    factory.beginDictionaryItem("CYX");
    factory << pdf::PDFReal(2.0);
    factory.endDictionaryItem();

    factory.beginDictionaryItem("D");
    factory << createArray({ createNumberFormat("m", 1.0) });
    factory.endDictionaryItem();

    factory.beginDictionaryItem("A");
    factory << createArray({ createNumberFormat("sq m", 1.0) });
    factory.endDictionaryItem();

    factory.endDictionary();

    pdf::PDFMeasure measure = pdf::PDFMeasure::parse(&storage, factory.takeObject());

    QVERIFY(measure.isValid());
    QVERIFY(measure.isAnisotropic());
    QCOMPARE(measure.getUnitsPerUserSpaceUnit(), 0.5);
    QCOMPARE(measure.getUnitsPerUserSpaceUnitY(), 0.25);
    QCOMPARE(measure.getFactorYX(), 2.0);

    // The area must use the factor of both axes including the CYX factor, so it
    // is consistent with the distances - the square of 10 x 10 units has sides
    // of 5 m and 5 m, so its area is 25 square meters
    QCOMPARE(measure.formatArea(100.0), QString("25.00 sq m"));

    // The vector overload converts both components separately and expresses
    // the y component in the units of the x axis - 10 units along the x axis
    // are 5 m, 10 units along the y axis are 10 * 0.25 * 2 = 5 m
    QCOMPARE(measure.formatDistance(QPointF(10.0, 10.0)), QString("7.07 m"));
    QCOMPARE(measure.formatDistance(QPointF(10.0, 0.0)), QString("5.00 m"));

    // The scalar overload uses the x axis only
    QCOMPARE(measure.formatDistance(10.0), QString("5.00 m"));

    // The CYX entry is meaningful only if the Y entry is present, so a measure
    // with the x axis only is isotropic even when a stray CYX is written in it
    pdf::PDFObjectFactory isotropicFactory;
    isotropicFactory.beginDictionary();
    isotropicFactory.beginDictionaryItem("X");
    isotropicFactory << createArray({ createNumberFormat("m", 0.5) });
    isotropicFactory.endDictionaryItem();
    isotropicFactory.beginDictionaryItem("CYX");
    isotropicFactory << pdf::PDFReal(2.0);
    isotropicFactory.endDictionaryItem();
    isotropicFactory.endDictionary();

    pdf::PDFMeasure isotropic = pdf::PDFMeasure::parse(&storage, isotropicFactory.takeObject());
    QVERIFY(!isotropic.isAnisotropic());
    QCOMPARE(isotropic.getFactorYX(), 1.0);
    QCOMPARE(isotropic.getUnitsPerUserSpaceUnitY(), 0.5);
}

void MeasureTest::test_viewport_parsing()
{
    pdf::PDFObjectStorage storage;

    pdf::PDFObjectFactory measureFactory;
    measureFactory.beginDictionary();
    measureFactory.beginDictionaryItem("Subtype");
    measureFactory << pdf::WrapName("RL");
    measureFactory.endDictionaryItem();
    measureFactory.beginDictionaryItem("X");
    measureFactory << createArray({ createNumberFormat("mm", 0.5) });
    measureFactory.endDictionaryItem();
    measureFactory.endDictionary();

    pdf::PDFObjectFactory factory;
    factory.beginArray();

    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << pdf::WrapName("Viewport");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("BBox");
    factory << QRectF(0, 0, 100, 200);
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Name");
    factory << QString("Plan");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Measure");
    factory << measureFactory.takeObject();
    factory.endDictionaryItem();
    factory.endDictionary();

    // Viewport without a bounding box must be skipped
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << pdf::WrapName("Viewport");
    factory.endDictionaryItem();
    factory.endDictionary();

    factory.endArray();

    std::vector<pdf::PDFViewport> viewports = pdf::PDFViewport::parseViewports(&storage, factory.takeObject());

    QCOMPARE(viewports.size(), size_t(1));
    QCOMPARE(viewports.front().getName(), QString("Plan"));
    QCOMPARE(viewports.front().getBoundingBox(), QRectF(0, 0, 100, 200));
    QVERIFY(viewports.front().getMeasure().isValid());
    QCOMPARE(viewports.front().getMeasure().getUnitsPerUserSpaceUnit(), 0.5);

    QVERIFY(pdf::PDFViewport::findViewportForPoint(viewports, QPointF(50, 50)) != nullptr);
    QVERIFY(pdf::PDFViewport::findViewportForPoint(viewports, QPointF(500, 50)) == nullptr);
}

void MeasureTest::test_viewport_overlapping()
{
    pdf::PDFObjectStorage storage;

    auto createViewport = [this](const QRectF& boundingBox, const QString& name)
    {
        pdf::PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("BBox");
        factory << boundingBox;
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Name");
        factory << name;
        factory.endDictionaryItem();
        factory.endDictionary();
        return factory.takeObject();
    };

    pdf::PDFObject array = createArray({ createViewport(QRectF(0, 0, 100, 100), "First"),
                                         createViewport(QRectF(0, 0, 100, 100), "Second") });

    std::vector<pdf::PDFViewport> viewports = pdf::PDFViewport::parseViewports(&storage, array);
    QCOMPARE(viewports.size(), size_t(2));

    // If the viewports overlap, the last one in the array takes precedence
    const pdf::PDFViewport* viewport = pdf::PDFViewport::findViewportForPoint(viewports, QPointF(50, 50));
    QVERIFY(viewport != nullptr);
    QCOMPARE(viewport->getName(), QString("Second"));
}

void MeasureTest::test_viewport_missing()
{
    pdf::PDFObjectStorage storage;

    // A page without the VP entry gives a null object, and a damaged document
    // can contain anything at all. Neither must be treated as an array.
    QVERIFY(pdf::PDFViewport::parseViewports(&storage, pdf::PDFObject()).empty());
    QVERIFY(pdf::PDFViewport::parseViewports(&storage, pdf::PDFObject::createInteger(1)).empty());
    QVERIFY(pdf::PDFViewport::parseViewports(&storage, pdf::PDFObject::createName(QByteArray("VP"))).empty());

    QVERIFY(pdf::PDFNumberFormat::parseArray(&storage, pdf::PDFObject()).empty());
    QVERIFY(pdf::PDFNumberFormat::parseArray(&storage, pdf::PDFObject::createInteger(1)).empty());

    // A measure, which is not a dictionary, must be invalid, not a crash
    QVERIFY(!pdf::PDFMeasure::parse(&storage, pdf::PDFObject::createInteger(1)).isValid());
}

void MeasureTest::test_viewport_editing()
{
    pdf::PDFDocumentBuilder builder;
    const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 1224, 792));

    pdf::PDFObjectFactory measureFactory;
    measureFactory.beginDictionary();
    measureFactory.beginDictionaryItem("Type");
    measureFactory << pdf::WrapName("Measure");
    measureFactory.endDictionaryItem();
    measureFactory.beginDictionaryItem("Subtype");
    measureFactory << pdf::WrapName("RL");
    measureFactory.endDictionaryItem();
    measureFactory.beginDictionaryItem("R");
    measureFactory << QString("1 in = 10 ft");
    measureFactory.endDictionaryItem();
    measureFactory.beginDictionaryItem("X");
    measureFactory << createArray({ createNumberFormat("ft", 10.0 / 72.0) });
    measureFactory.endDictionaryItem();
    measureFactory.endDictionary();
    const pdf::PDFObject measure = measureFactory.takeObject();

    // Viewport of the drawing (plotted by CAD) and a region of the user over it
    QVERIFY(pdf::PDFViewport::addViewport(&builder, page, pdf::PDFViewport::createViewport(QRectF(0, 0, 1224, 792), "Sheet", measure, false)));
    QVERIFY(pdf::PDFViewport::addViewport(&builder, page, pdf::PDFViewport::createViewport(QRectF(800, 500, -200, -100), "Detail 3", measure, true)));

    auto getViewports = [&builder, page]()
    {
        const pdf::PDFDictionary* dictionary = builder.getDictionaryFromObject(builder.getObjectByReference(page));
        return pdf::PDFViewport::parseViewports(builder.getStorage(), dictionary->get("VP"));
    };

    std::vector<pdf::PDFViewport> viewports = getViewports();
    QCOMPARE(viewports.size(), size_t(2));
    QVERIFY(!viewports[0].isUserRegion());
    QVERIFY(viewports[1].isUserRegion());
    QCOMPARE(viewports[1].getIndex(), size_t(1));
    QCOMPARE(viewports[1].getName(), QString("Detail 3"));
    QCOMPARE(viewports[1].getBoundingBox(), QRectF(600, 400, 200, 100));
    QVERIFY(qFuzzyCompare(viewports[1].getMeasure().getUnitsPerUserSpaceUnit(), 10.0 / 72.0));
    QCOMPARE(viewports[1].getMeasure().getScaleRatio(), QString("1 in = 10 ft"));

    // The region wins over the viewport of the sheet, it is the last one
    QCOMPARE(pdf::PDFViewport::findViewportForPoint(viewports, QPointF(700, 450))->getName(), QString("Detail 3"));
    QCOMPARE(pdf::PDFViewport::findViewportForPoint(viewports, QPointF(100, 100))->getName(), QString("Sheet"));

    // Replace keeps the order, invalid indices and pages are refused
    QVERIFY(pdf::PDFViewport::replaceViewport(&builder, page, 1, pdf::PDFViewport::createViewport(QRectF(600, 400, 200, 100), "Detail 4", measure, true)));
    QVERIFY(!pdf::PDFViewport::replaceViewport(&builder, page, 2, pdf::PDFObject()));
    QVERIFY(!pdf::PDFViewport::removeViewport(&builder, page, 5));
    QVERIFY(!pdf::PDFViewport::addViewport(&builder, pdf::PDFObjectReference(), pdf::PDFObject()));
    viewports = getViewports();
    QCOMPARE(viewports.size(), size_t(2));
    QCOMPARE(viewports[1].getName(), QString("Detail 4"));

    // Indices count also the viewports skipped by the parser
    QVERIFY(pdf::PDFViewport::replaceViewport(&builder, page, 0, pdf::PDFObject::createInteger(1)));
    viewports = getViewports();
    QCOMPARE(viewports.size(), size_t(1));
    QCOMPARE(viewports[0].getIndex(), size_t(1));

    // Written, read back - the region is a part of the document
    pdf::PDFDocument document = builder.build();
    QBuffer buffer;
    buffer.open(QBuffer::ReadWrite);
    pdf::PDFDocumentWriter writer(nullptr);
    QVERIFY(bool(writer.write(&buffer, &document)));

    pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, false, false);
    pdf::PDFDocument readDocument = reader.readFromBuffer(buffer.data());
    QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);
    const pdf::PDFPage* readPage = readDocument.getCatalog()->getPage(0);
    viewports = pdf::PDFViewport::parseViewports(&readDocument.getStorage(), readPage->getViewports(&readDocument.getStorage()));
    QCOMPARE(viewports.size(), size_t(1));
    QVERIFY(viewports[0].isUserRegion());
    QCOMPARE(viewports[0].getName(), QString("Detail 4"));

    // Removal of the last viewports removes the entry
    pdf::PDFDocumentBuilder readBuilder(&readDocument);
    QVERIFY(pdf::PDFViewport::removeViewport(&readBuilder, readPage->getPageReference(), 1));
    QVERIFY(pdf::PDFViewport::removeViewport(&readBuilder, readPage->getPageReference(), 0));
    const pdf::PDFDictionary* pageDictionary = readBuilder.getDictionaryFromObject(readBuilder.getObjectByReference(readPage->getPageReference()));
    QVERIFY(!pageDictionary->hasKey("VP"));
    QVERIFY(pageDictionary->hasKey("MediaBox"));
}

void MeasureTest::test_viewport_rotated_page()
{
    // Sheet 1728 x 2592 rotated by 270 degrees (displayed 2592 x 1728) as Bluebeam writes
    // it: the viewport of the drawing in the displayed orientation [0 0 2592 1728], then
    // the viewport of the whole sheet (paper space) without a measure
    pdf::PDFDocumentBuilder builder;
    const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 1728, 2592));
    builder.setPageRotation(page, pdf::PageRotation::Rotate270);

    pdf::PDFObjectFactory measureFactory;
    measureFactory.beginDictionary();
    measureFactory.beginDictionaryItem("Type");
    measureFactory << pdf::WrapName("Measure");
    measureFactory.endDictionaryItem();
    measureFactory.beginDictionaryItem("Subtype");
    measureFactory << pdf::WrapName("RL");
    measureFactory.endDictionaryItem();
    measureFactory.beginDictionaryItem("R");
    measureFactory << QString("1 in = 30 ft");
    measureFactory.endDictionaryItem();
    measureFactory.beginDictionaryItem("X");
    measureFactory << createArray({ createNumberFormat("ft", 30.0 / 72.0) });
    measureFactory.endDictionaryItem();
    measureFactory.endDictionary();
    const pdf::PDFObject measure = measureFactory.takeObject();

    QVERIFY(pdf::PDFViewport::addViewport(&builder, page, pdf::PDFViewport::createViewport(QRectF(0, 0, 2592, 1728), "Drawing", measure, false)));
    QVERIFY(pdf::PDFViewport::addViewport(&builder, page, pdf::PDFViewport::createViewport(QRectF(0, 0, 1727, 2592), "Paper", pdf::PDFObject(), false)));
    const pdf::PDFDocument document = builder.build();
    const pdf::PDFPage* rotatedPage = document.getCatalog()->getPage(0);
    QCOMPARE(rotatedPage->getPageRotation(), pdf::PageRotation::Rotate270);

    // The box of the drawing covers the whole page in the user space
    const std::vector<pdf::PDFViewport> viewports = pdf::PDFViewport::parseViewports(&document.getStorage(), rotatedPage);
    QCOMPARE(viewports.size(), size_t(2));
    QCOMPARE(viewports[0].getBoundingBox(), QRectF(0, 0, 1728, 2592));
    QCOMPARE(viewports[1].getBoundingBox(), QRectF(0, 0, 1727, 2592));

    // Points in the left third of the displayed sheet (user y over 1728) get the scale
    // of the drawing, not the viewport of the paper without a measure
    for (const QPointF& point : { QPointF(800, 2000), QPointF(800, 1000), QPointF(100, 2500) })
    {
        const pdf::PDFViewport* viewport = pdf::PDFViewport::findViewportForPoint(viewports, point);
        QVERIFY(viewport);
        QCOMPARE(viewport->getName(), QString("Drawing"));
    }

    // Only viewports without a measure: the last one is returned
    const std::vector<pdf::PDFViewport> paperOnly(viewports.begin() + 1, viewports.end());
    QCOMPARE(pdf::PDFViewport::findViewportForPoint(paperOnly, QPointF(800, 1000))->getName(), QString("Paper"));

    // A part of the displayed sheet wider than the page in the user space
    const QRectF displayed(QPointF(100, 200), QPointF(2400, 400));
    const QRectF page270(0, 0, 1728, 2592);
    QCOMPARE(pdf::PDFViewport::getUserSpaceBoundingBox(displayed, page270, pdf::PageRotation::Rotate270), QRectF(QPointF(200, 192), QPointF(400, 2492)));
    QCOMPARE(pdf::PDFViewport::getUserSpaceBoundingBox(displayed, page270, pdf::PageRotation::Rotate90), QRectF(QPointF(1328, 100), QPointF(1528, 2400)));

    // Boxes inside of the page, boxes of pages not turned and boxes fitting neither are kept
    QCOMPARE(pdf::PDFViewport::getUserSpaceBoundingBox(QRectF(100, 100, 500, 500), page270, pdf::PageRotation::Rotate270), QRectF(100, 100, 500, 500));
    QCOMPARE(pdf::PDFViewport::getUserSpaceBoundingBox(QRectF(0, 0, 2592, 1728), page270, pdf::PageRotation::None), QRectF(0, 0, 2592, 1728));
    QCOMPARE(pdf::PDFViewport::getUserSpaceBoundingBox(QRectF(0, 0, 3000, 3000), page270, pdf::PageRotation::Rotate270), QRectF(0, 0, 3000, 3000));

    // Boxes written into the file: only a box reaching out of the page, which would be
    // taken for a box in the displayed orientation, is clipped to the page
    QCOMPARE(pdf::PDFViewport::getStoredBoundingBox(QRectF(100, 100, 500, 500), page270, pdf::PageRotation::Rotate270), QRectF(100, 100, 500, 500));
    QCOMPARE(pdf::PDFViewport::getStoredBoundingBox(QRectF(0, 0, 2592, 1728), page270, pdf::PageRotation::None), QRectF(0, 0, 2592, 1728));
    QCOMPARE(pdf::PDFViewport::getStoredBoundingBox(QRectF(0, 0, 2592, 1728), page270, pdf::PageRotation::Rotate270), QRectF(0, 0, 1728, 1728));

    // The page is turned: the boxes are converted to the user space of the page
    pdf::PDFDocumentBuilder rotatedBuilder(&document);
    pdf::PDFViewport::updateViewportsOfChangedPage(&rotatedBuilder, page, page270, pdf::PageRotation::Rotate270, page270, pdf::PageRotation::None);
    rotatedBuilder.setPageRotation(page, pdf::PageRotation::None);
    const pdf::PDFDocument turned = rotatedBuilder.build();
    const std::vector<pdf::PDFViewport> turnedViewports = pdf::PDFViewport::parseViewports(&turned.getStorage(), turned.getCatalog()->getPage(0));
    QCOMPARE(turnedViewports.size(), size_t(2));
    QCOMPARE(turnedViewports[0].getName(), QString("Drawing"));
    QCOMPARE(turnedViewports[0].getBoundingBox(), QRectF(0, 0, 1728, 2592));
    QVERIFY(turnedViewports[0].getMeasure().isValid());
    QCOMPARE(turnedViewports[1].getBoundingBox(), QRectF(0, 0, 1727, 2592));
}

QTEST_APPLESS_MAIN(MeasureTest)

#include "tst_measuretest.moc"
