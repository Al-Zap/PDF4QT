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


#include "pdfmarkupcolumns.h"
#include "pdfmarkupslist.h"
#include "pdfmarkupcaption.h"
#include "pdfexpression.h"
#include "pdfutils.h"
#include "pdfestimate.h"
#include "pdfannotation.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfwidgetannotation.h"
#include "pdfcms.h"
#include "pdfprogress.h"
#include "pdfmarkupslistwidget.h"
#include "pdfmarkupcolumnsdialog.h"
#include "pdfestimatelibrarydialog.h"

#include <QtTest>
#include <QBuffer>
#include <QCheckBox>
#include <QSpinBox>
#include <QPlainTextEdit>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTableView>
#include <QToolButton>
#include <QTemporaryDir>
#include <QStandardItemModel>
#include <QItemSelectionModel>

using namespace pdf;

/// Tests of the custom columns of the markups list (PDFExpression, PDFMarkupColumnSet,
/// columns in the summary, the exports, the captions and the estimate, the widget and the dialog)
class MarkupColumnsTest : public QObject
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
    void expressionArithmetic();
    void expressionFunctionsAndTexts();
    void expressionErrors();
    void normalizeValues();
    void validation();
    void columnsAreStoredAndRead();
    void evaluatePresets();
    void evaluateFormulasOfFormulas();
    void appliesToKindsAndLabels();
    void summaryTotals();
    void tablesAndCsv();
    void takeoffWorkbook();
    void pdfReport();
    void captions();
    void estimateByColumn();
    void jsonAndMerge();
    void widgetShowsAndEditsColumns();
    void widgetCheckColumnAndMultipleSelection();
    void columnsDialog();
    void priceLibraryDialogColumn();

private:
    /// Test document: a trench (length 100 ft), a second trench (50 ft), a paved
    /// area (100 sq ft), two fixtures A1 and a cloud
    struct TestDocument
    {
        PDFDocument document;
        PDFObjectReference page;
        PDFObjectReference trench;
        PDFObjectReference trench2;
        PDFObjectReference area;
        PDFObjectReference fixture1;
        PDFObjectReference fixture2;
        PDFObjectReference cloud;
    };

    static TestDocument createTestDocument();
    static void setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value);
    static PDFObject createMeasure(PDFReal factor);
    static PDFDocument writeAndRead(const PDFDocument& document);
    static PDFDocument withColumns(const PDFDocument& document, const PDFMarkupColumns& columns, const std::vector<std::tuple<PDFObjectReference, QString, QString>>& values = { });
    static const PDFMarkupsListItem* findItem(const PDFMarkupsListItems& items, PDFObjectReference annotation);
    static PDFExpression::Value evaluate(const QString& formula, const std::map<QString, PDFExpression::Value>& variables = { });
    static PDFReal evaluateNumber(const QString& formula, const std::map<QString, PDFExpression::Value>& variables = { });
    static PDFReal getNumber(const PDFMarkupsListItem& item, const QString& columnName);

    QTemporaryDir m_temporaryDirectory;
};

void MarkupColumnsTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    QCoreApplication::setOrganizationName("PDF4QT-Tests");
    QCoreApplication::setApplicationName("MarkupColumns");
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_temporaryDirectory.path());
    QStandardPaths::setTestModeEnabled(true);
}

void MarkupColumnsTest::setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value)
{
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem(key);
    factory << value;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(reference, factory.takeObject());
}

PDFObject MarkupColumnsTest::createMeasure(PDFReal factor)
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
    factory << QString("1 in = 10 ft");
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

PDFDocument MarkupColumnsTest::writeAndRead(const PDFDocument& document)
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

MarkupColumnsTest::TestDocument MarkupColumnsTest::createTestDocument()
{
    TestDocument result;

    PDFDocumentBuilder builder;
    result.page = builder.appendPage(QRectF(0, 0, 1224, 792));

    // One point is 1/7.2 ft (1 in = 10 ft)
    const PDFReal factor = 1.0 / 7.2;

    // Trench: 720 pt = 100 ft
    result.trench = builder.createAnnotationPolygon(result.page, QPolygonF({ QPointF(100, 100), QPointF(400, 100), QPointF(400, 400), QPointF(520, 400) }), 1.0, QColor(), Qt::blue, "Alice", "Trench", "100 ft");
    setEntry(builder, result.trench, "Subtype", PDFObject::createName("PolyLine"));
    setEntry(builder, result.trench, "IT", PDFObject::createName("PolyLineDimension"));
    setEntry(builder, result.trench, "Measure", createMeasure(factor));

    // Second trench: 360 pt = 50 ft
    result.trench2 = builder.createAnnotationPolygon(result.page, QPolygonF({ QPointF(600, 100), QPointF(750, 100), QPointF(750, 250), QPointF(810, 250) }), 1.0, QColor(), Qt::blue, "Alice", "Trench", "50 ft");
    setEntry(builder, result.trench2, "Subtype", PDFObject::createName("PolyLine"));
    setEntry(builder, result.trench2, "IT", PDFObject::createName("PolyLineDimension"));
    setEntry(builder, result.trench2, "Measure", createMeasure(factor));

    // Area: 72 x 72 pt = 10 x 10 ft = 100 sq ft
    result.area = builder.createAnnotationPolygon(result.page, QPolygonF({ QPointF(900, 500), QPointF(972, 500), QPointF(972, 572), QPointF(900, 572) }), 1.0, QColor(), Qt::green, "Alice", "Paving", "A = 100 sq ft");
    setEntry(builder, result.area, "IT", PDFObject::createName("PolygonDimension"));
    setEntry(builder, result.area, "Measure", createMeasure(factor));

    auto createCount = [&](QRectF rect, const QString& type)
    {
        const PDFObjectReference marker = builder.createAnnotationCircle(result.page, rect, 1.0, Qt::yellow, Qt::black, "Alice", QString("Fixture %1").arg(type), type);
        PDFObjectFactory typeFactory;
        typeFactory << type;
        setEntry(builder, marker, "PDF4QT_FixtureType", typeFactory.takeObject());
        return marker;
    };
    result.fixture1 = createCount(QRectF(400, 600, 10, 10), "A1");
    result.fixture2 = createCount(QRectF(450, 600, 10, 10), "A1");

    result.cloud = builder.createAnnotationSquare(result.page, QRectF(200, 650, 100, 60), 1.0, QColor(), Qt::red, "Bob", "Revision", "Move the pole");

    result.document = builder.build();
    return result;
}

PDFDocument MarkupColumnsTest::withColumns(const PDFDocument& document, const PDFMarkupColumns& columns, const std::vector<std::tuple<PDFObjectReference, QString, QString>>& values)
{
    PDFDocumentBuilder builder(&document);
    PDFMarkupColumnSet::setColumns(&builder, columns);
    for (const auto& [annotation, columnId, value] : values)
    {
        PDFMarkupColumnSet::setValue(&builder, annotation, columnId, value);
    }
    return builder.build();
}

const PDFMarkupsListItem* MarkupColumnsTest::findItem(const PDFMarkupsListItems& items, PDFObjectReference annotation)
{
    auto it = std::find_if(items.cbegin(), items.cend(), [annotation](const PDFMarkupsListItem& item) { return item.annotation == annotation; });
    return it != items.cend() ? &*it : nullptr;
}

PDFExpression::Value MarkupColumnsTest::evaluate(const QString& formula, const std::map<QString, PDFExpression::Value>& variables)
{
    const PDFExpression expression = PDFExpression::parse(formula);
    return expression.evaluate([&variables](const QString& name)
    {
        for (const auto& [variable, value] : variables)
        {
            if (variable.compare(name, Qt::CaseInsensitive) == 0)
            {
                return value;
            }
        }
        return PDFExpression::Value::createError(QString("Unknown name '%1'").arg(name));
    });
}

PDFReal MarkupColumnsTest::evaluateNumber(const QString& formula, const std::map<QString, PDFExpression::Value>& variables)
{
    const PDFExpression::Value value = evaluate(formula, variables);
    return value.isNumber() ? value.number : qQNaN();
}

PDFReal MarkupColumnsTest::getNumber(const PDFMarkupsListItem& item, const QString& columnName)
{
    if (!item.columns)
    {
        return qQNaN();
    }
    for (size_t i = 0; i < item.columns->size(); ++i)
    {
        if ((*item.columns)[i].name == columnName)
        {
            return item.columnValues[i].applies ? item.columnValues[i].number : qQNaN();
        }
    }
    return qQNaN();
}

void MarkupColumnsTest::expressionArithmetic()
{
    using Value = PDFExpression::Value;

    QCOMPARE(evaluateNumber("1 + 2 * 3"), 7.0);
    QCOMPARE(evaluateNumber("(1 + 2) * 3"), 9.0);
    QCOMPARE(evaluateNumber("10 / 4"), 2.5);
    QCOMPARE(evaluateNumber("10 % 4"), 2.0);

    // A percent sign without a value after it is a percentage, not the remainder
    QCOMPARE(evaluateNumber("200 * 10% + 5"), 25.0);
    QCOMPARE(evaluateNumber("50%"), 0.5);
    QCOMPARE(evaluateNumber("200 / 50%"), 400.0);
    QCOMPARE(evaluateNumber("(10 + 5)%"), 0.15);
    QVERIFY(qAbs(evaluateNumber("10% - 0.05") - 0.05) < 1e-12);
    QCOMPARE(evaluateNumber("Max(10%, 5%)"), 0.1);
    QCOMPARE(evaluateNumber("10 % (2 + 2)"), 2.0);
    QCOMPARE(evaluateNumber("2 ^ 3 ^ 2"), 512.0);
    QCOMPARE(evaluateNumber("-2 ^ 2"), -4.0);
    QCOMPARE(evaluateNumber("-(3 - 5)"), 2.0);
    QCOMPARE(evaluateNumber(".5 + 1e2"), 100.5);
    QCOMPARE(evaluateNumber("1.5E-1 * 10"), 1.5);

    // Variables: plain names and names in brackets, case insensitive
    const std::map<QString, Value> variables = { { "Length", Value::createNumber(100.0) },
                                                 { "Trench Width", Value::createText("12") },
                                                 { "Trench Depth", Value::createNumber(24.0) },
                                                 { "Missing", Value::createBlank() } };
    QCOMPARE(evaluateNumber("Length * 2.5 / 27 * 27", variables), 250.0);
    QCOMPARE(evaluateNumber("Length * [Trench Width]% + 5", variables), 17.0);
    QCOMPARE(evaluateNumber("Length % [Trench Width]", variables), 4.0);
    QVERIFY(evaluate("Missing% + 1", variables).isBlank());
    QCOMPARE(evaluateNumber("length * [trench width] / 12 * [TRENCH DEPTH] / 12", variables), 200.0);
    QVERIFY(qAbs(evaluateNumber("Length * [Trench Width] / 12 * [Trench Depth] / 12 / 27", variables) - 7.407407) < 1e-5);

    // Blank values make the arithmetic blank
    QVERIFY(evaluate("Missing * 2 + 1", variables).isBlank());
    QVERIFY(evaluate("-Missing", variables).isBlank());

    // Comparisons and logic
    QCOMPARE(evaluateNumber("3 > 2 and 2 >= 2 && 1 < 2 or 0"), 1.0);
    QCOMPARE(evaluateNumber("not 1 || !0"), 1.0);
    QCOMPARE(evaluateNumber("1 = 1.0"), 1.0);
    QCOMPARE(evaluateNumber("1 == 2"), 0.0);
    QCOMPARE(evaluateNumber("1 <> 2"), 1.0);
    QCOMPARE(evaluateNumber("1 != 1"), 0.0);
    QCOMPARE(evaluateNumber("Missing = 0", variables), 0.0);
    QCOMPARE(evaluateNumber("Missing = \"\"", variables), 1.0);
    QCOMPARE(evaluateNumber("Missing <> 5", variables), 1.0);

    // Logic evaluates the right side only when needed (no error from the unknown name)
    QCOMPARE(evaluateNumber("0 and Unknown"), 0.0);
    QCOMPARE(evaluateNumber("1 or Unknown"), 1.0);

    // Variables of the expression
    const PDFExpression expression = PDFExpression::parse("LengthFt * [Trench Width] + lengthft + If([Wire] = \"#10\", 1, 2)");
    QVERIFY(expression.isValid());
    QCOMPARE(expression.getVariables(), QStringList({ "LengthFt", "Trench Width", "Wire" }));
    QCOMPARE(expression.getText(), QString("LengthFt * [Trench Width] + lengthft + If([Wire] = \"#10\", 1, 2)"));
}

void MarkupColumnsTest::expressionFunctionsAndTexts()
{
    using Value = PDFExpression::Value;
    const std::map<QString, Value> variables = { { "Wire", Value::createText("#10") },
                                                 { "Length", Value::createNumber(95.0) },
                                                 { "Blank", Value::createBlank() },
                                                 { "Empty", Value::createText("  ") } };

    QCOMPARE(evaluateNumber("Abs(-3)"), 3.0);
    QCOMPARE(evaluateNumber("Sqrt(16)"), 4.0);
    QCOMPARE(evaluateNumber("Ceil(2.1)"), 3.0);
    QCOMPARE(evaluateNumber("Floor(2.9)"), 2.0);
    QCOMPARE(evaluateNumber("Ceil(Length / 10)", variables), 10.0);
    QCOMPARE(evaluateNumber("Ceil(Length, 20)", variables), 100.0);
    QCOMPARE(evaluateNumber("Floor(Length, 20)", variables), 80.0);
    QVERIFY(qAbs(evaluateNumber("Ceil(0.1 + 0.2, 0.1)") - 0.3) < 1e-9);
    QCOMPARE(evaluateNumber("Ceil(3.0000000000001)"), 3.0);
    // 120 ft measured with the rounded scale of an older version, a real excess is rounded up
    QCOMPARE(evaluateNumber("Ceil(120.00096 / 10)"), 12.0);
    QCOMPARE(evaluateNumber("Floor(119.99904 / 10)"), 12.0);
    QCOMPARE(evaluateNumber("Ceil(120.02 / 10)"), 13.0);
    QCOMPARE(evaluateNumber("Ceil(50000.002)"), 50001.0);
    QCOMPARE(evaluateNumber("Round(2.345, 2)"), 2.35);
    QCOMPARE(evaluateNumber("Round(2.5)"), 3.0);
    QCOMPARE(evaluateNumber("Round(1234, -2)"), 1200.0);
    QCOMPARE(evaluateNumber("Min(3, 1, 2)"), 1.0);
    QCOMPARE(evaluateNumber("Max(3, 1, 2)"), 3.0);
    QCOMPARE(evaluateNumber("Sum(1, 2, 3, Blank)", variables), 6.0);
    QCOMPARE(evaluateNumber("Avg(2, 4, Blank)", variables), 3.0);
    QVERIFY(evaluate("Max(Blank)", variables).isBlank());
    QVERIFY(evaluate("Sqrt(Blank)", variables).isBlank());
    QVERIFY(qAbs(evaluateNumber("Pi() * 2 - 2 * pi")) < 1e-12);
    QCOMPARE(evaluateNumber("True + true + FALSE"), 2.0);

    // If, IsBlank, IfBlank
    QCOMPARE(evaluateNumber("If(Wire = \"#10\", 3, 4)", variables), 3.0);
    QCOMPARE(evaluateNumber("If(Wire = '#8', 3, 4)", variables), 4.0);
    QVERIFY(evaluate("If(0, 1)").isBlank());
    QCOMPARE(evaluateNumber("If(1, 5, Unknown)"), 5.0);
    QCOMPARE(evaluateNumber("IsBlank(Blank) + IsBlank(Empty) + IsBlank(Wire)", variables), 2.0);
    QCOMPARE(evaluateNumber("IfBlank(Blank, 24) + IfBlank(Length, 0)", variables), 119.0);

    // Texts: comparison ignores the case, & joins, quotes are doubled inside of a text
    QCOMPARE(evaluateNumber("\"ABC\" = \"abc\""), 1.0);
    QCOMPARE(evaluateNumber("\"b\" > \"a\""), 1.0);
    QCOMPARE(evaluate("\"Wire \" & Wire & \" x\" & 3", variables).text, QString("Wire #10 x3"));
    QCOMPARE(evaluate("'It''s'").text, QString("It's"));
    QCOMPARE(evaluate("\"say \"\"hi\"\"\"").text, QString("say \"hi\""));

    // Numbers in texts: dot, comma, yes / no
    QCOMPARE(evaluateNumber("\"2,5\" * 2"), 5.0);
    QCOMPARE(evaluateNumber("\"yes\" + \"No\" + \"x\""), 2.0);

    // Value conversions
    PDFReal number = 0.0;
    QVERIFY(Value::createText(" 3.5 ").toNumber(number));
    QCOMPARE(number, 3.5);
    QVERIFY(!Value::createText("abc").toNumber(number));
    QVERIFY(!Value::createBlank().toNumber(number));
    QVERIFY(Value::createText("abc").toBool());
    QVERIFY(!Value::createText("0").toBool());
    QVERIFY(!Value::createBlank().toBool());
    QCOMPARE(Value::createNumber(2.5).toString(), QString("2.5"));
    QCOMPARE(Value::createBlank().toString(), QString());

    // Names of the functions are case insensitive
    QCOMPARE(evaluateNumber("CEIL(2.5) + ceil(2.5)"), 6.0);
    QVERIFY(PDFExpression::getFunctionNames().contains("ifblank"));
}

void MarkupColumnsTest::expressionErrors()
{
    auto parseError = [](const QString& formula)
    {
        const PDFExpression expression = PDFExpression::parse(formula);
        return expression.isValid() ? QString() : expression.getError();
    };

    QVERIFY(parseError("").contains("empty"));
    QVERIFY(parseError("   ").contains("empty"));
    QVERIFY(parseError("1 +").contains("ends too early"));
    QVERIFY(parseError("(1 + 2").contains("Missing ')'"));
    QVERIFY(parseError("1 + 2)").contains("Unexpected"));
    QVERIFY(parseError("[Width").contains("not closed"));
    QVERIFY(parseError("[ ]").contains("Empty name"));
    QVERIFY(parseError("\"abc").contains("not closed"));
    QVERIFY(parseError("1 $ 2").contains("Unexpected character"));
    QVERIFY(parseError("Foo(1)").contains("Unknown function"));
    QVERIFY(parseError("Sqrt(1, 2)").contains("Wrong number of arguments"));
    QVERIFY(parseError("If(1)").contains("Wrong number of arguments"));
    QVERIFY(parseError("Pi(1)").contains("Wrong number of arguments"));
    QVERIFY(parseError("Max()").contains("Wrong number of arguments"));
    QVERIFY(parseError("Min(1, 2").contains("Missing ')'"));
    QVERIFY(parseError("1 2").contains("Unexpected"));
    QVERIFY(parseError("1 +").contains("at character"));

    // Errors of the evaluation
    QVERIFY(evaluate("1 / 0").isError());
    QVERIFY(evaluate("Error(\"No price\")").isError());
    QCOMPARE(evaluate("Error(\"No price\")").text, QString("No price"));
    QVERIFY(evaluate("If(2 > 1, Error(\"Too tall\"), 1)").isError());
    QCOMPARE(evaluateNumber("If(1 > 2, Error(\"Too tall\"), 1)"), 1.0);
    QVERIFY(evaluate("1 / 0").text.contains("Division by zero"));
    QVERIFY(evaluate("5 % 0").isError());
    QVERIFY(evaluate("\"abc\" * 2").text.contains("is not a number"));
    QVERIFY(evaluate("2 * \"abc\"").isError());
    QVERIFY(evaluate("-\"abc\"").isError());
    QVERIFY(evaluate("Sqrt(-1)").isError());
    QVERIFY(evaluate("Max(1, \"abc\")").isError());
    QVERIFY(evaluate("Round(1, 20)").isError());
    QVERIFY(evaluate("10 ^ 1000").isError());
    QVERIFY(evaluate("Unknown + 1").text.contains("Unknown name"));
    QVERIFY(evaluate("If(1 / 0, 1, 2)").isError());
    QVERIFY(evaluate("IsBlank(1 / 0)").isError());
    QVERIFY(evaluate("(1 / 0) and 1").isError());
    QVERIFY(evaluate("1 and (1 / 0)").isError());
    QVERIFY(evaluate("(1 / 0) = 1").isError());
    QVERIFY(evaluate("1 + 2 + (1/0)").isError());
    QVERIFY(evaluate("not (1/0)").isError());

    // An invalid expression evaluates to its error
    const PDFExpression invalid = PDFExpression::parse("1 +");
    QVERIFY(invalid.evaluate(nullptr).isError());
    QVERIFY(!PDFExpression().isValid());
    QVERIFY(PDFExpression().evaluate(nullptr).isError());

    // No resolver: names are errors
    QVERIFY(PDFExpression::parse("Length").evaluate(nullptr).isError());

    // Copies share the parsed tree
    PDFExpression expression = PDFExpression::parse("2 * 3");
    PDFExpression copy = expression;
    PDFExpression moved = std::move(expression);
    QCOMPARE(copy.evaluate(nullptr).number, 6.0);
    QCOMPARE(moved.evaluate(nullptr).number, 6.0);
    copy = PDFExpression::parse("1");
    QCOMPARE(copy.evaluate(nullptr).number, 1.0);
}

void MarkupColumnsTest::normalizeValues()
{
    PDFMarkupColumn number;
    number.type = PDFMarkupColumnType::Number;
    number.unit = "in";
    QString value;
    QVERIFY(PDFMarkupColumnSet::normalizeValue(number, " 24 ", value));
    QCOMPARE(value, QString("24"));
    QVERIFY(PDFMarkupColumnSet::normalizeValue(number, "24 in", value));
    QCOMPARE(value, QString("24"));
    QVERIFY(PDFMarkupColumnSet::normalizeValue(number, "1,5", value));
    QCOMPARE(value, QString("1.5"));

    // Commas of thousands: 1,250 typed into a property or a column is not 1.25
    QVERIFY(PDFMarkupColumnSet::normalizeValue(number, "1,250", value));
    QCOMPARE(value, QString("1250"));
    QVERIFY(PDFMarkupColumnSet::normalizeValue(number, "12,345,678.5", value));
    QCOMPARE(value, QString("12345678.5"));
    QVERIFY(PDFMarkupColumnSet::normalizeValue(number, "-2,000", value));
    QCOMPARE(value, QString("-2000"));
    QVERIFY(PDFMarkupColumnSet::normalizeValue(number, "0,250", value));
    QCOMPARE(value, QString("0.25"));
    QVERIFY(PDFMarkupColumnSet::normalizeValue(number, "1,25", value));
    QCOMPARE(value, QString("1.25"));
    QVERIFY(!PDFMarkupColumnSet::normalizeValue(number, "1,2,3", value));

    PDFReal typedNumber = 0.0;
    QVERIFY(PDFExpression::Value::createText("1,250").toNumber(typedNumber));
    QCOMPARE(typedNumber, 1250.0);
    QVERIFY(PDFExpression::Value::createText(" 1,250.5 ").toNumber(typedNumber));
    QCOMPARE(typedNumber, 1250.5);
    {
        // A user with the decimal comma types 1,250 for 1.25 and 1.250,5 for 1250.5
        const QLocale locale;
        QLocale::setDefault(QLocale(QLocale::German, QLocale::Germany));
        QVERIFY(PDFStringUtils::parseNumber("1,250", typedNumber));
        QCOMPARE(typedNumber, 1.25);
        QVERIFY(PDFStringUtils::parseNumber("1.250,5", typedNumber));
        QCOMPARE(typedNumber, 1250.5);
        QVERIFY(PDFStringUtils::parseNumber("1,250,000", typedNumber));
        QCOMPARE(typedNumber, 1250000.0);
        QLocale::setDefault(locale);
    }
    QVERIFY(!PDFStringUtils::parseNumber("deep", typedNumber));
    QVERIFY(!PDFStringUtils::parseNumber("", typedNumber));
    QVERIFY(!PDFMarkupColumnSet::normalizeValue(number, "deep", value));
    QVERIFY(PDFMarkupColumnSet::normalizeValue(number, "", value));
    QVERIFY(value.isEmpty());

    PDFMarkupColumn choice;
    choice.type = PDFMarkupColumnType::Choice;
    choice.choices = QStringList({ "#10", "#8" });
    QVERIFY(PDFMarkupColumnSet::normalizeValue(choice, "#8", value));
    QCOMPARE(value, QString("#8"));
    QVERIFY(!PDFMarkupColumnSet::normalizeValue(choice, "#6", value));

    PDFMarkupColumn date;
    date.type = PDFMarkupColumnType::Date;
    QVERIFY(PDFMarkupColumnSet::normalizeValue(date, "2026-12-06", value));
    QCOMPARE(value, QString("2026-12-06"));
    QVERIFY(PDFMarkupColumnSet::normalizeValue(date, "12/6/2026", value));
    QCOMPARE(value, QString("2026-12-06"));
    QVERIFY(!PDFMarkupColumnSet::normalizeValue(date, "tomorrow", value));

    PDFMarkupColumn check;
    check.type = PDFMarkupColumnType::Check;
    QVERIFY(PDFMarkupColumnSet::normalizeValue(check, "yes", value));
    QCOMPARE(value, QString("Yes"));
    QVERIFY(PDFMarkupColumnSet::normalizeValue(check, "0", value));
    QVERIFY(value.isEmpty());

    PDFMarkupColumn text;
    QVERIFY(PDFMarkupColumnSet::normalizeValue(text, " Circuit 3 ", value));
    QCOMPARE(value, QString("Circuit 3"));

    PDFMarkupColumn formula;
    formula.type = PDFMarkupColumnType::Formula;
    QVERIFY(!PDFMarkupColumnSet::normalizeValue(formula, "1", value));

    // Formatting
    PDFMarkupColumn volume;
    volume.unit = "cu yd";
    volume.decimals = 2;
    QCOMPARE(PDFMarkupColumnSet::formatNumber(volume, 7.407407, true), QString("7.41 cu yd"));
    QCOMPARE(PDFMarkupColumnSet::formatNumber(volume, 7.0, false), QString("7"));
    QCOMPARE(PDFMarkupColumnSet::formatNumber(volume, -0.001, false), QString("0"));
    volume.decimals = 0;
    QCOMPARE(PDFMarkupColumnSet::formatNumber(volume, 7.5, false), QString("8"));
}

void MarkupColumnsTest::validation()
{
    PDFMarkupColumns columns;
    PDFMarkupColumnSet::addPreset(columns, PDFMarkupColumnSet::Preset::TrenchVolume);
    QCOMPARE(columns.size(), size_t(3));
    QVERIFY(PDFMarkupColumnSet::validate(columns).isEmpty());

    PDFMarkupColumns invalid = columns;
    invalid[1].name = "trench width";
    QVERIFY(PDFMarkupColumnSet::validate(invalid).contains("two columns"));

    invalid = columns;
    invalid[0].name = "Length";
    QVERIFY(PDFMarkupColumnSet::validate(invalid).contains("measured value"));

    invalid = columns;
    invalid[0].name = "";
    QVERIFY(PDFMarkupColumnSet::validate(invalid).contains("no name"));

    invalid = columns;
    invalid[0].name = "Width [in]";
    QVERIFY(PDFMarkupColumnSet::validate(invalid).contains("can't contain"));

    invalid = columns;
    invalid[1].id = invalid[0].id;
    QVERIFY(PDFMarkupColumnSet::validate(invalid).contains("unique id"));

    invalid = columns;
    invalid[2].formula = "LengthFt * [Trench Widht]";
    QVERIFY(PDFMarkupColumnSet::validate(invalid).contains("unknown name 'Trench Widht'"));

    invalid = columns;
    invalid[2].formula = "LengthFt *";
    QVERIFY(PDFMarkupColumnSet::validate(invalid).contains("Formula of the column 'Trench Volume'"));

    invalid = columns;
    invalid[0].type = PDFMarkupColumnType::Formula;
    invalid[0].formula = "[Trench Volume] * 2";
    QVERIFY(PDFMarkupColumnSet::validate(invalid).contains("circular"));

    invalid = columns;
    invalid[0].defaultValue = "wide";
    QVERIFY(PDFMarkupColumnSet::validate(invalid).contains("Default value"));

    PDFMarkupColumn choice;
    choice.id = PDFMarkupColumnSet::createId(columns);
    choice.name = "Wire";
    choice.type = PDFMarkupColumnType::Choice;
    invalid = columns;
    invalid.push_back(choice);
    QVERIFY(PDFMarkupColumnSet::validate(invalid).contains("no values"));
    invalid.back().choices = QStringList({ "#10" });
    QVERIFY(PDFMarkupColumnSet::validate(invalid).isEmpty());
    QCOMPARE(invalid.back().id, QString("C4"));

    // Presets don't duplicate the columns
    PDFMarkupColumnSet::addPreset(columns, PDFMarkupColumnSet::Preset::TrenchVolume);
    QCOMPARE(columns.size(), size_t(3));
    for (int i = 0; i < int(PDFMarkupColumnSet::Preset::LastPreset); ++i)
    {
        PDFMarkupColumnSet::addPreset(columns, PDFMarkupColumnSet::Preset(i));
        QVERIFY(!PDFMarkupColumnSet::getPresetName(PDFMarkupColumnSet::Preset(i)).isEmpty());
        QVERIFY(!PDFMarkupColumnSet::getPresetDescription(PDFMarkupColumnSet::Preset(i)).isEmpty());
    }
    QCOMPARE(columns.size(), size_t(10));
    QVERIFY(PDFMarkupColumnSet::validate(columns).isEmpty());

    for (int i = 0; i < int(PDFMarkupColumnType::LastType); ++i)
    {
        QVERIFY(!PDFMarkupColumnSet::getTypeName(PDFMarkupColumnType(i)).isEmpty());
    }
    for (int i = 0; i < int(PDFMarkupColumnTotal::LastTotal); ++i)
    {
        QVERIFY(!PDFMarkupColumnSet::getTotalName(PDFMarkupColumnTotal(i)).isEmpty());
    }
    for (const QString& name : PDFMarkupColumnSet::getBuiltInNames())
    {
        QVERIFY2(!PDFMarkupColumnSet::getBuiltInDescription(name).isEmpty(), qPrintable(name));
    }
}

void MarkupColumnsTest::columnsAreStoredAndRead()
{
    TestDocument test = createTestDocument();
    QVERIFY(PDFMarkupColumnSet::getColumns(&test.document).empty());
    QVERIFY(PDFMarkupColumnSet::getColumns(nullptr).empty());

    PDFMarkupColumns columns;
    PDFMarkupColumnSet::addPreset(columns, PDFMarkupColumnSet::Preset::TrenchVolume);
    PDFMarkupColumn wire;
    wire.id = PDFMarkupColumnSet::createId(columns);
    wire.name = "Wire Size";
    wire.type = PDFMarkupColumnType::Choice;
    wire.choices = QStringList({ "#10", "#8", "#6" });
    wire.labels = QStringList({ "Trench" });
    columns.push_back(wire);

    PDFDocument document = withColumns(test.document, columns, { { test.trench, columns[1].id, "36" }, { test.trench, wire.id, "#8" } });
    document = writeAndRead(document);
    QCOMPARE(PDFMarkupColumnSet::getColumns(&document), columns);

    const PDFMarkupColumnSet::Values values = PDFMarkupColumnSet::getValues(&document.getStorage(), test.trench);
    QCOMPARE(values.size(), size_t(2));
    QCOMPARE(values.at(columns[1].id), QString("36"));
    QCOMPARE(values.at(wire.id), QString("#8"));
    QVERIFY(PDFMarkupColumnSet::getValues(&document.getStorage(), test.cloud).empty());

    // An empty value removes the entry, the last one removes the dictionary
    PDFDocumentBuilder builder(&document);
    PDFMarkupColumnSet::setValue(&builder, test.trench, columns[1].id, QString());
    PDFDocument changed = builder.build();
    QCOMPARE(PDFMarkupColumnSet::getValues(&changed.getStorage(), test.trench).size(), size_t(1));
    PDFDocumentBuilder builder2(&changed);
    PDFMarkupColumnSet::setValue(&builder2, test.trench, wire.id, QString());
    PDFMarkupColumnSet::setValue(&builder2, PDFObjectReference(), wire.id, "x");
    changed = builder2.build();
    const PDFDictionary* dictionary = changed.getStorage().getDictionaryFromObject(changed.getObjectByReference(test.trench));
    QVERIFY(dictionary && !dictionary->hasKey(PDFMarkupColumnSet::VALUES_KEY));

    // Removal of the columns
    PDFDocumentBuilder builder3(&changed);
    PDFMarkupColumnSet::setColumns(&builder3, { });
    changed = builder3.build();
    QVERIFY(PDFMarkupColumnSet::getColumns(&changed).empty());
    const PDFDictionary* catalog = changed.getStorage().getDictionaryFromObject(changed.getStorage().getDictionaryFromObject(changed.getStorage().getTrailerDictionary())->get("Root"));
    QVERIFY(catalog && !catalog->hasKey(PDFMarkupColumnSet::COLUMNS_KEY));

    // Markups list items carry the values
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    const PDFMarkupsListItem* trench = findItem(items, test.trench);
    QVERIFY(trench);
    QVERIFY(trench->columns);
    QCOMPARE(trench->columns->size(), size_t(4));
    QCOMPARE(trench->columnValues[1].raw, QString("36"));
    QCOMPARE(trench->columnValues[1].text, QString("36 in"));
    QCOMPARE(trench->columnValues[3].text, QString("#8"));
    // The measure is written with a limited precision
    QVERIFY(qAbs(trench->columnValues[2].number - 100.0 * 1.0 * 3.0 / 27.0) < 1e-3);
    QCOMPARE(PDFMarkupsList::getColumns(items).get(), trench->columns.get());
    QVERIFY(!PDFMarkupsList::getColumns(PDFMarkupsList::collect(&test.document)));
}

void MarkupColumnsTest::evaluatePresets()
{
    TestDocument test = createTestDocument();
    PDFMarkupColumns columns;
    for (int i = 0; i < int(PDFMarkupColumnSet::Preset::LastPreset); ++i)
    {
        PDFMarkupColumnSet::addPreset(columns, PDFMarkupColumnSet::Preset(i));
    }

    // Labor: 2.5 hours per fixture, 0.05 hours per foot of the trench
    const QString hoursId = columns[5].id;
    QCOMPARE(columns[5].name, QString("Hours per Unit"));
    const PDFDocument document = withColumns(test.document, columns, { { test.fixture1, hoursId, "2.5" }, { test.fixture2, hoursId, "2.5" },
                                                                       { test.trench, hoursId, "0.05" }, { test.trench2, columns[1].id, "36" } });
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);

    const PDFMarkupsListItem* trench = findItem(items, test.trench);
    const PDFMarkupsListItem* trench2 = findItem(items, test.trench2);
    const PDFMarkupsListItem* area = findItem(items, test.area);
    const PDFMarkupsListItem* fixture = findItem(items, test.fixture1);
    const PDFMarkupsListItem* cloud = findItem(items, test.cloud);
    QVERIFY(trench && trench2 && area && fixture && cloud);
    QVERIFY(qAbs(trench->length - 100.0) < 1e-6);
    QVERIFY(qAbs(trench2->length - 50.0) < 1e-6);
    QVERIFY(qAbs(area->area - 100.0) < 1e-6);

    // Trench volume: 100 ft x 12 in x 24 in (defaults) = 7.41 cu yd, 50 ft x 12 in x 36 in = 5.56 cu yd
    QVERIFY(qAbs(getNumber(*trench, "Trench Volume") - 200.0 / 27.0) < 1e-6);
    QVERIFY(qAbs(getNumber(*trench2, "Trench Volume") - 150.0 / 27.0) < 1e-6);
    QCOMPARE(getNumber(*trench, "Trench Width"), 12.0);
    QCOMPARE(trench->columnValues[0].raw, QString());
    QCOMPARE(trench->columnValues[2].text, QString("7.41 cu yd"));

    // Area volume: 100 sq ft x 4 in = 1.23 cu yd; trench columns don't apply to an area
    QVERIFY(qAbs(getNumber(*area, "Volume") - 100.0 * 4.0 / 12.0 / 27.0) < 1e-6);
    QVERIFY(!area->columnValues[0].applies);
    QVERIFY(std::isnan(getNumber(*area, "Trench Volume")));
    QVERIFY(!trench->columnValues[4].applies);

    // Labor hours: count x hours, length in feet x hours per foot
    QCOMPARE(getNumber(*fixture, "Labor Hours"), 2.5);
    QVERIFY(qAbs(getNumber(*trench, "Labor Hours") - 5.0) < 1e-9);
    QVERIFY(std::isnan(getNumber(*area, "Labor Hours")));         // no hours typed - blank
    QVERIFY(std::isnan(getNumber(*cloud, "Labor Hours")));        // cloud is not a count, length or area

    // Wire: 100 ft x 3 conductors x 1.1 = 330 ft
    QVERIFY(qAbs(getNumber(*trench, "Wire Length") - 330.0) < 1e-6);
    QCOMPARE(trench->columnValues[9].text, QString("330 ft"));

    // Cells of the list
    QCOMPARE(PDFMarkupsList::getColumnCellText(*area, 0), QString());
    QCOMPARE(PDFMarkupsList::getColumnCellText(*trench, 2), QString("7.41 cu yd"));
    QCOMPARE(PDFMarkupsList::getColumnCellText(*trench, 100), QString());
}

void MarkupColumnsTest::evaluateFormulasOfFormulas()
{
    TestDocument test = createTestDocument();

    auto createColumn = [](const QString& id, const QString& name, PDFMarkupColumnType type, const QString& formula = QString())
    {
        PDFMarkupColumn column;
        column.id = id;
        column.name = name;
        column.type = type;
        column.formula = formula;
        return column;
    };

    PDFMarkupColumns columns;
    columns.push_back(createColumn("C1", "Double", PDFMarkupColumnType::Formula, "[Spoil] * 2"));    // uses a later column
    columns.push_back(createColumn("C2", "Spoil", PDFMarkupColumnType::Formula, "LengthFt / 10"));
    columns.push_back(createColumn("C3", "Label", PDFMarkupColumnType::Formula, "Type & \" on \" & Sheet & \" by \" & Author"));
    columns.push_back(createColumn("C4", "Bad", PDFMarkupColumnType::Formula, "Length / 0"));
    columns.push_back(createColumn("C5", "Loop A", PDFMarkupColumnType::Formula, "[Loop B] + 1"));
    columns.push_back(createColumn("C6", "Loop B", PDFMarkupColumnType::Formula, "[Loop A] + 1"));
    columns.push_back(createColumn("C7", "Bored", PDFMarkupColumnType::Check));
    columns.push_back(createColumn("C8", "Bore Cost", PDFMarkupColumnType::Formula, "If(Bored, LengthFt * 12, 0)"));
    columns.push_back(createColumn("C9", "Note", PDFMarkupColumnType::Text));
    columns.push_back(createColumn("C10", "Note Length", PDFMarkupColumnType::Formula, "If(IsBlank(Note), \"none\", Note)"));
    columns.push_back(createColumn("C11", "Depth", PDFMarkupColumnType::Number));
    columns.push_back(createColumn("C12", "Units", PDFMarkupColumnType::Formula, "Area + AreaSqM * 0 + Perimeter * 0 + PerimeterFt * 0 + PerimeterM * 0 + LengthM * 0 + Page + IfBlank(Angle, 0)"));
    columns.push_back(createColumn("C13", "Texts", PDFMarkupColumnType::Formula, "Subject & Kind & Space & Layer & Status & Comment & Unknown"));
    columns[3].kinds = { PDFMarkupKind::Length };

    const PDFDocument document = withColumns(test.document, columns, { { test.trench2, "C7", "Yes" }, { test.trench2, "C9", "Bore under the drive" },
                                                                       { test.trench, "C11", "deep" } });
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    const PDFMarkupsListItem* trench = findItem(items, test.trench);
    const PDFMarkupsListItem* trench2 = findItem(items, test.trench2);
    const PDFMarkupsListItem* area = findItem(items, test.area);
    QVERIFY(trench && trench2 && area);

    QCOMPARE(getNumber(*trench, "Double"), 20.0);
    QCOMPARE(getNumber(*trench, "Spoil"), 10.0);
    QCOMPARE(trench->columnValues[2].text, QString("Trench on Page 1 by Alice"));
    QVERIFY(!trench->columnValues[2].hasNumber());
    QCOMPARE(trench->columnValues[3].text, QString("#ERROR"));
    QVERIFY(trench->columnValues[3].error.contains("Division by zero"));
    QVERIFY(!area->columnValues[3].applies);
    QVERIFY(trench->columnValues[4].error.contains("Circular reference"));
    QVERIFY(trench->columnValues[5].error.contains("Circular reference"));

    // Check column: unchecked is 0, checked is 1
    QCOMPARE(trench->columnValues[6].number, 0.0);
    QCOMPARE(trench->columnValues[6].text, QString());
    QCOMPARE(trench2->columnValues[6].number, 1.0);
    QCOMPARE(trench2->columnValues[6].text, QString("Yes"));
    QCOMPARE(getNumber(*trench, "Bore Cost"), 0.0);
    QCOMPARE(getNumber(*trench2, "Bore Cost"), 600.0);

    QCOMPARE(trench->columnValues[9].text, QString("none"));
    QCOMPARE(trench2->columnValues[9].text, QString("Bore under the drive"));

    // Invalid number typed into the column
    QCOMPARE(trench->columnValues[10].text, QString("deep"));
    QVERIFY(!trench->columnValues[10].error.isEmpty());

    // Area of an area measurement plus the page
    QVERIFY(qAbs(getNumber(*area, "Units") - 101.0) < 1e-6);
    QVERIFY(std::isnan(getNumber(*trench, "Units")));
    QVERIFY(trench->columnValues[12].error.contains("Unknown name"));

    // Built-in names
    bool found = false;
    QCOMPARE(PDFMarkupColumnSet::getBuiltInValue(*trench, "count", found).number, 1.0);
    QVERIFY(found);
    QVERIFY(qAbs(PDFMarkupColumnSet::getBuiltInValue(*trench, "LengthM", found).number - 30.48) < 1e-6);
    QVERIFY(qAbs(PDFMarkupColumnSet::getBuiltInValue(*area, "AreaSqM", found).number - 9.290304) < 1e-6);
    QVERIFY(PDFMarkupColumnSet::getBuiltInValue(*trench, "Area", found).isBlank());
    QVERIFY(PDFMarkupColumnSet::getBuiltInValue(*trench, "Space", found).isBlank());
    PDFMarkupColumnSet::getBuiltInValue(*trench, "Nothing", found);
    QVERIFY(!found);

    // Unit that can't be converted (points of an uncalibrated measurement)
    PDFMarkupsListItem points = *trench;
    points.lengthUnit = "pt";
    QVERIFY(PDFMarkupColumnSet::getBuiltInValue(points, "LengthFt", found).isBlank());
}

void MarkupColumnsTest::appliesToKindsAndLabels()
{
    TestDocument test = createTestDocument();

    PDFMarkupColumn circuit;
    circuit.id = "C1";
    circuit.name = "Circuit";
    circuit.kinds = { PDFMarkupKind::Count, PDFMarkupKind::Length };
    circuit.labels = QStringList({ " a1 ", "TRENCH" });
    circuit.defaultValue = "1";

    const PDFDocument document = withColumns(test.document, { circuit });
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    QVERIFY(findItem(items, test.fixture1)->columnValues[0].applies);
    QCOMPARE(findItem(items, test.fixture1)->columnValues[0].text, QString("1"));
    QVERIFY(findItem(items, test.trench)->columnValues[0].applies);
    QVERIFY(!findItem(items, test.area)->columnValues[0].applies);
    QVERIFY(!findItem(items, test.cloud)->columnValues[0].applies);
    QCOMPARE(PDFMarkupsList::getColumnCellText(*findItem(items, test.area), 0), QString());

    PDFMarkupsListItem item;
    item.kind = PDFMarkupKind::Count;
    item.subject = "B2";
    QVERIFY(!circuit.appliesTo(item));
    circuit.labels.clear();
    QVERIFY(circuit.appliesTo(item));
    circuit.kinds.clear();
    item.kind = PDFMarkupKind::Cloud;
    QVERIFY(circuit.appliesTo(item));
}

void MarkupColumnsTest::summaryTotals()
{
    TestDocument test = createTestDocument();
    PDFMarkupColumns columns;
    PDFMarkupColumnSet::addPreset(columns, PDFMarkupColumnSet::Preset::TrenchVolume);
    columns[1].total = PDFMarkupColumnTotal::Average;   // average depth

    const PDFDocument document = withColumns(test.document, columns, { { test.trench2, columns[1].id, "36" } });
    const PDFMarkupsSummaryItems summary = PDFMarkupsList::summarize(PDFMarkupsList::collect(&document));

    auto it = std::find_if(summary.cbegin(), summary.cend(), [](const PDFMarkupsSummaryItem& item) { return item.label == "Trench"; });
    QVERIFY(it != summary.cend());
    QCOMPARE(it->count, 2);
    QVERIFY(qAbs(it->length - 150.0) < 1e-6);
    QVERIFY(it->columns);
    QCOMPARE(it->columnTotals.size(), size_t(3));
    QVERIFY(std::isnan(it->columnTotals[0]));                       // no total
    QVERIFY(qAbs(it->columnTotals[1] - 30.0) < 1e-9);              // average of 24 and 36
    QVERIFY(qAbs(it->columnTotals[2] - 350.0 / 27.0) < 1e-6);      // 7.41 + 5.56
    QCOMPARE(it->columnValueCounts[2], 2);
    QVERIFY(qAbs(it->getColumnTotal("trench volume") - 350.0 / 27.0) < 1e-6);
    QVERIFY(std::isnan(it->getColumnTotal("Nothing")));
    QCOMPARE(PDFMarkupsList::getColumnTotalText(*it, 2), QString("12.96 cu yd"));
    QCOMPARE(PDFMarkupsList::getColumnTotalText(*it, 0), QString());

    // Rows without the column values have no totals
    auto paving = std::find_if(summary.cbegin(), summary.cend(), [](const PDFMarkupsSummaryItem& item) { return item.label == "Paving"; });
    QVERIFY(paving != summary.cend());
    QVERIFY(std::isnan(paving->columnTotals[2]));
    QVERIFY(std::isnan(paving->getColumnTotal("Trench Volume")));

    // Summary without columns
    const PDFMarkupsSummaryItems plainSummary = PDFMarkupsList::summarize(PDFMarkupsList::collect(&test.document));
    QVERIFY(!plainSummary.front().columns);
    QVERIFY(std::isnan(plainSummary.front().getColumnTotal("Trench Volume")));
}

void MarkupColumnsTest::tablesAndCsv()
{
    TestDocument test = createTestDocument();
    PDFMarkupColumns columns;
    PDFMarkupColumnSet::addPreset(columns, PDFMarkupColumnSet::Preset::TrenchVolume);
    PDFMarkupColumn note;
    note.id = PDFMarkupColumnSet::createId(columns);
    note.name = "Note";
    columns.push_back(note);

    const PDFDocument document = withColumns(test.document, columns, { { test.trench, note.id, "=HYPERLINK(\"x\")" } });
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);

    const std::vector<QStringList> table = PDFMarkupsList::createTable(items);
    const QStringList& header = table.front();
    QCOMPARE(header.mid(header.size() - 4), QStringList({ "Trench Width (in)", "Trench Depth (in)", "Trench Volume (cu yd)", "Note" }));
    const int trenchRow = int(std::distance(items.cbegin(), std::find_if(items.cbegin(), items.cend(), [&test](const PDFMarkupsListItem& item) { return item.annotation == test.trench; }))) + 1;
    const QStringList& row = table[trenchRow];
    QCOMPARE(row.mid(row.size() - 4), QStringList({ "12", "24", "7.41", "=HYPERLINK(\"x\")" }));

    // The area doesn't use the trench columns
    const int areaRow = int(std::distance(items.cbegin(), std::find_if(items.cbegin(), items.cend(), [&test](const PDFMarkupsListItem& item) { return item.annotation == test.area; }))) + 1;
    QCOMPARE(table[areaRow].mid(table[areaRow].size() - 4, 3), QStringList({ "", "", "" }));

    // CSV escapes the formula injection
    const QString csv = PDFMarkupsList::createCsv(table);
    QVERIFY(csv.contains("\"'=HYPERLINK(\"\"x\"\")\""));

    // Summary table has the totals
    const std::vector<QStringList> summaryTable = PDFMarkupsList::createSummaryTable(PDFMarkupsList::summarize(items));
    QCOMPARE(summaryTable.front().back(), QString("Total Trench Volume (cu yd)"));
    bool foundTrench = false;
    for (const QStringList& summaryRow : summaryTable)
    {
        if (summaryRow.front() == "Trench")
        {
            QCOMPARE(summaryRow.back(), QString("11.11 cu yd"));
            foundTrench = true;
        }
    }
    QVERIFY(foundTrench);

    // Average header
    columns[1].total = PDFMarkupColumnTotal::Average;
    const PDFDocument averageDocument = withColumns(test.document, columns);
    const std::vector<QStringList> averageTable = PDFMarkupsList::createSummaryTable(PDFMarkupsList::summarize(PDFMarkupsList::collect(&averageDocument)));
    QVERIFY(averageTable.front().contains("Average Trench Depth (in)"));
}

void MarkupColumnsTest::takeoffWorkbook()
{
    TestDocument test = createTestDocument();
    PDFMarkupColumns columns;
    PDFMarkupColumnSet::addPreset(columns, PDFMarkupColumnSet::Preset::TrenchVolume);
    PDFMarkupColumn bored;
    bored.id = PDFMarkupColumnSet::createId(columns);
    bored.name = "Bored";
    bored.type = PDFMarkupColumnType::Check;
    columns.push_back(bored);
    PDFMarkupColumn note;
    note.id = PDFMarkupColumnSet::createId(columns);
    note.name = "Note";
    columns.push_back(note);

    const PDFDocument document = withColumns(test.document, columns, { { test.trench, bored.id, "Yes" }, { test.trench2, note.id, "Hand dig" } });
    const PDFXlsxWorkbook workbook = PDFMarkupsList::createTakeoffWorkbook(PDFMarkupsList::collect(&document), "Site", true);
    const std::vector<PDFXlsxWorkbook::Sheet>& sheets = workbook.getSheets();
    QVERIFY(sheets.size() >= 2);

    // All markups: the custom columns follow the fixed ones
    const PDFXlsxWorkbook::Sheet& markups = sheets[1];
    const std::vector<PDFXlsxWorkbook::Cell>& header = markups.rows.front();
    QCOMPARE(header.size(), size_t(18 + 5));
    QCOMPARE(header[18].text, QString("Trench Width (in)"));
    QCOMPARE(header[20].text, QString("Trench Volume (cu yd)"));
    QCOMPARE(header[21].text, QString("Bored"));
    QCOMPARE(markups.columnWidths.size(), size_t(23));

    bool foundTrench = false;
    bool foundTrench2 = false;
    for (size_t i = 1; i < markups.rows.size(); ++i)
    {
        const std::vector<PDFXlsxWorkbook::Cell>& row = markups.rows[i];
        if (row[5].text == "100 ft")
        {
            QCOMPARE(row[20].type, PDFXlsxWorkbook::Cell::Type::Number);
            QVERIFY(qAbs(row[20].value - 200.0 / 27.0) < 1e-6);
            QCOMPARE(row[21].text, QString("Yes"));
            QCOMPARE(row[22].type, PDFXlsxWorkbook::Cell::Type::Empty);
            foundTrench = true;
        }
        if (row[5].text == "50 ft")
        {
            QCOMPARE(row[22].text, QString("Hand dig"));
            QCOMPARE(row[21].type, PDFXlsxWorkbook::Cell::Type::Empty);
            foundTrench2 = true;
        }
        if (row[3].text == "Paving")
        {
            QCOMPARE(row[20].type, PDFXlsxWorkbook::Cell::Type::Empty);
        }
    }
    QVERIFY(foundTrench && foundTrench2);

    // Summary: a row for the summed column with SUMIFS over the column W... of All Markups
    const PDFXlsxWorkbook::Sheet& summary = sheets[0];
    bool foundVolume = false;
    for (const std::vector<PDFXlsxWorkbook::Cell>& row : summary.rows)
    {
        if (row.size() > 4 && row[0].text == "Trench" && row[2].text == "Trench Volume")
        {
            QCOMPARE(row[3].text, QString("cu yd"));
            const PDFXlsxWorkbook::Cell& sheetCell = row[4];
            QCOMPARE(sheetCell.type, PDFXlsxWorkbook::Cell::Type::Formula);
            QVERIFY2(sheetCell.text.startsWith(QString("SUMIFS('All Markups'!$%1:$%1,").arg(PDFXlsxWorkbook::getColumnName(20))), qPrintable(sheetCell.text));
            QVERIFY(qAbs(sheetCell.value - 300.0 / 27.0) < 1e-6);
            // Total, then the named cell of the total
            QVERIFY(qAbs(row[row.size() - 2].value - 300.0 / 27.0) < 1e-6);
            QCOMPARE(row.back().text, QString("Trench_Trench_Volume"));
            foundVolume = true;
        }
        if (row.size() > 2 && row[2].text == "Bored")
        {
            QFAIL("Check column without a total is not a takeoff row");
        }
    }
    QVERIFY(foundVolume);

    // Total of a check column: the cells are texts (Yes), the formula counts them
    for (PDFMarkupColumn& column : columns)
    {
        if (column.id == bored.id)
        {
            column.total = PDFMarkupColumnTotal::Sum;
        }
    }
    const PDFDocument checkDocument = withColumns(test.document, columns, { { test.trench, bored.id, "Yes" } });
    const PDFXlsxWorkbook checkWorkbook = PDFMarkupsList::createTakeoffWorkbook(PDFMarkupsList::collect(&checkDocument), "Site", true);
    bool foundBored = false;
    for (const std::vector<PDFXlsxWorkbook::Cell>& row : checkWorkbook.getSheets().front().rows)
    {
        if (row.size() > 4 && row[0].text == "Trench" && row[2].text == "Bored")
        {
            QVERIFY2(row[4].text.startsWith("COUNTIFS(") && row[4].text.endsWith(QString("'All Markups'!$%1:$%1,\"=Yes\")").arg(PDFXlsxWorkbook::getColumnName(21))), qPrintable(row[4].text));
            QCOMPARE(row[4].value, 1.0);
            foundBored = true;
        }
    }
    QVERIFY(foundBored);

    // The workbook can be written
    QVERIFY(!workbook.create(false).isEmpty());
}

void MarkupColumnsTest::pdfReport()
{
    TestDocument test = createTestDocument();
    PDFMarkupColumns columns;
    PDFMarkupColumnSet::addPreset(columns, PDFMarkupColumnSet::Preset::TrenchVolume);
    const PDFDocument document = withColumns(test.document, columns);

    const QString fileName = m_temporaryDirectory.filePath("report.pdf");
    QString errorMessage;
    QVERIFY2(PDFMarkupsList::writePdfReport(fileName, "Site", PDFMarkupsList::collect(&document), &errorMessage), qPrintable(errorMessage));
    QVERIFY(QFileInfo(fileName).size() > 1000);
}

void MarkupColumnsTest::captions()
{
    TestDocument test = createTestDocument();
    PDFMarkupColumns columns;
    PDFMarkupColumnSet::addPreset(columns, PDFMarkupColumnSet::Preset::TrenchVolume);
    PDFMarkupColumn circuit;
    circuit.id = PDFMarkupColumnSet::createId(columns);
    circuit.name = "Circuit";
    circuit.kinds = { PDFMarkupKind::Count };
    columns.push_back(circuit);

    PDFDocument document = withColumns(test.document, columns, { { test.trench, columns[1].id, "30" } });

    // Captions with the column fields
    {
        PDFDocumentBuilder builder(&document);
        PDFMarkupCaption::setCaption(&builder, test.trench, "{type} {length:0} - {trench volume:1} ({Trench Depth})", { });
        PDFMarkupCaption::setCaption(&builder, test.fixture1, "{type} {circuit} {trench volume}", { { "circuit", "" } });
        PDFMarkupCaption::setCaption(&builder, test.fixture2, "{type} {circuit}", { { "circuit", "C-7" } });
        document = builder.build();
    }

    PDFDocumentBuilder builder(&document);
    const std::vector<PDFObjectReference> changed = PDFMarkupCaption::updateCaptions(&builder, &document);
    QCOMPARE(changed.size(), size_t(2));      // the caption of the first fixture is its text already
    const PDFDocument updated = builder.build();

    auto getContents = [&updated](PDFObjectReference annotation)
    {
        PDFAnnotationPtr parsed = PDFAnnotation::parse(&updated.getStorage(), annotation);
        return parsed ? parsed->getContents() : QString();
    };

    // 100 ft x 12 in x 30 in = 9.26 cu yd
    QCOMPARE(getContents(test.trench), QString("Trench 100 ft - 9.3 cu yd (30 in)"));
    // An empty own field doesn't hide the column; the trench column doesn't apply to a fixture
    QCOMPARE(getContents(test.fixture1), QString("A1"));
    // An own field with a value overrides the column
    QCOMPARE(getContents(test.fixture2), QString("A1 C-7"));

    // Own fields of the template are not the columns
    QCOMPARE(PDFMarkupCaption::getOwnFieldNames("{name} {trench volume} {circuit} {wire}", { "Trench Volume", "Circuit" }), QStringList({ "name", "wire" }));
    QCOMPARE(PDFMarkupCaption::getOwnFieldNames("{name} {trench volume}"), QStringList({ "name", "trench volume" }));
}

void MarkupColumnsTest::estimateByColumn()
{
    TestDocument test = createTestDocument();
    PDFMarkupColumns columns;
    PDFMarkupColumnSet::addPreset(columns, PDFMarkupColumnSet::Preset::TrenchVolume);
    const PDFDocument document = withColumns(test.document, columns);

    PDFEstimateLibrary library;
    PDFCostItem excavation;
    excavation.id = "excavation";
    excavation.name = "Excavation";
    excavation.category = PDFCostCategory::Subcontract;
    excavation.unit = "cu yd";
    excavation.unitCost = 27.0;
    library.items.push_back(excavation);

    PDFCostItem conduit;
    conduit.id = "conduit";
    conduit.name = "Conduit";
    conduit.unit = "ft";
    conduit.unitCost = 2.0;
    library.items.push_back(conduit);

    PDFAssembly volume;
    volume.id = "trench-volume";
    volume.name = "Trench";
    volume.basis = PDFAssemblyBasis::Column;
    volume.column = "trench volume";
    volume.unit = "cu yd";
    volume.components = { { "excavation", 1.0 } };
    library.assemblies.push_back(volume);

    PDFAssembly length;
    length.id = "trench-length";
    length.name = "Trench";
    length.basis = PDFAssemblyBasis::Length;
    length.unit = "ft";
    length.components = { { "conduit", 1.0 } };
    library.assemblies.push_back(length);

    PDFAssembly missing;
    missing.id = "missing";
    missing.name = "Paving";
    missing.basis = PDFAssemblyBasis::Column;
    missing.column = "Trench Volume";
    missing.components = { { "excavation", 1.0 } };
    library.assemblies.push_back(missing);

    const PDFEstimate estimate = PDFEstimator::calculate(library, PDFMarkupsList::collect(&document));

    // 150 ft of trench 12 x 24 in: 300 / 27 cu yd x $27 = $300, conduit 150 ft x $2 = $300
    auto findLine = [&estimate](const QString& assemblyId)
    {
        auto it = std::find_if(estimate.lines.cbegin(), estimate.lines.cend(), [&assemblyId](const PDFEstimateLine& line) { return line.assemblyId == assemblyId; });
        return it != estimate.lines.cend() ? &*it : nullptr;
    };
    const PDFEstimateLine* volumeLine = findLine("trench-volume");
    QVERIFY(volumeLine && volumeLine->priced);
    QVERIFY(qAbs(volumeLine->takeoffQuantity - 300.0 / 27.0) < 1e-6);
    QCOMPARE(volumeLine->takeoffUnit, QString("cu yd"));
    QVERIFY(qAbs(volumeLine->total - 300.0) < 1e-6);
    QVERIFY(qAbs(findLine("trench-length")->total - 300.0) < 1e-6);

    // The paving has no value of the trench volume
    const PDFEstimateLine* missingLine = findLine("missing");
    QVERIFY(missingLine && !missingLine->priced);
    QVERIFY(missingLine->note.contains("Trench Volume"));

    // JSON keeps the column basis
    const PDFEstimateLibrary read = PDFEstimateLibrary::fromJson(library.toJson());
    QCOMPARE(read.assemblies[0].basis, PDFAssemblyBasis::Column);
    QCOMPARE(read.assemblies[0].column, QString("trench volume"));
    QCOMPARE(read, library);
    QVERIFY(!PDFEstimator::getBasisName(PDFAssemblyBasis::Column).isEmpty());
    QVERIFY(PDFEstimator::getDefaultUnit(PDFAssemblyBasis::Column).isEmpty());
}

void MarkupColumnsTest::jsonAndMerge()
{
    PDFMarkupColumns columns;
    for (int i = 0; i < int(PDFMarkupColumnSet::Preset::LastPreset); ++i)
    {
        PDFMarkupColumnSet::addPreset(columns, PDFMarkupColumnSet::Preset(i));
    }
    PDFMarkupColumn wire;
    wire.id = PDFMarkupColumnSet::createId(columns);
    wire.name = "Wire Size";
    wire.type = PDFMarkupColumnType::Choice;
    wire.choices = QStringList({ "#10", "#8" });
    wire.labels = QStringList({ "Conduit" });
    wire.kinds = { PDFMarkupKind::Length, PDFMarkupKind::Cloud };
    columns.push_back(wire);

    bool ok = false;
    const PDFMarkupColumns read = PDFMarkupColumnSet::fromJson(PDFMarkupColumnSet::toJson(columns), &ok);
    QVERIFY(ok);
    QCOMPARE(read, columns);

    PDFMarkupColumnSet::fromJson("not json", &ok);
    QVERIFY(!ok);
    PDFMarkupColumnSet::fromJson("{\"other\": 1}", &ok);
    QVERIFY(!ok);

    // Invalid entries: no name skipped, duplicate ids replaced, decimals bounded
    const PDFMarkupColumns repaired = PDFMarkupColumnSet::fromJson("{\"columns\": [{\"id\": \"C1\", \"name\": \"A\", \"decimals\": 99}, {\"id\": \"C1\", \"name\": \"B\", \"type\": \"bogus\"}, {\"name\": \"\"}]}", &ok);
    QVERIFY(ok);
    QCOMPARE(repaired.size(), size_t(2));
    QCOMPARE(repaired[0].decimals, 6);
    QCOMPARE(repaired[1].id, QString("C2"));
    QCOMPARE(repaired[1].type, PDFMarkupColumnType::Text);

    // Merge: same names keep the id of the existing column, new ones get new ids
    PDFMarkupColumns existing;
    PDFMarkupColumn depth;
    depth.id = "C7";
    depth.name = "trench depth";
    depth.type = PDFMarkupColumnType::Number;
    existing.push_back(depth);
    PDFMarkupColumnSet::merge(existing, read);
    QCOMPARE(existing.size(), read.size() + 0);
    QCOMPARE(existing[0].id, QString("C7"));
    QCOMPARE(existing[0].name, QString("Trench Depth"));
    QCOMPARE(existing[0].defaultValue, QString("24"));
    QVERIFY(PDFMarkupColumnSet::validate(existing).isEmpty());

    QVERIFY(PDFMarkupColumnSet::getDefaultFileName().endsWith("markup-columns.json"));
}

/// Draw widget and annotation manager with the markups list
struct MarkupColumnsFixture
{
    PDFDocumentPointer document;
    PDFCMSManager cms{ nullptr };
    PDFProgress progress{ nullptr };
    PDFWidget widget{ &cms, RendererEngine::QPainter, nullptr };
    PDFWidgetAnnotationManager annotations{ widget.getDrawWidgetProxy(), nullptr };
    std::unique_ptr<pdfviewer::PDFMarkupsListWidget> list;

    explicit MarkupColumnsFixture(PDFDocument initialDocument) :
        document(new PDFDocument(std::move(initialDocument)))
    {
        widget.resize(800, 800);
        widget.getDrawWidget()->getWidget()->resize(800, 800);
        widget.setAnnotationManager(&annotations);
        widget.getDrawWidgetProxy()->setProgress(&progress);
        list.reset(new pdfviewer::PDFMarkupsListWidget(widget.getDrawWidgetProxy(), nullptr));
        apply(PDFModifiedDocument(document, nullptr));

        QObject::connect(list.get(), &pdfviewer::PDFMarkupsListWidget::documentModified, list.get(), [this](PDFModifiedDocument modified)
        {
            document = modified;
            apply(PDFModifiedDocument(document, nullptr, modified.getFlags()));
        });
    }

    ~MarkupColumnsFixture()
    {
        list.reset();
        annotations.setDocument(PDFModifiedDocument());
        widget.setDocument(PDFModifiedDocument(), {});
        widget.setAnnotationManager(nullptr);
    }

    void apply(PDFModifiedDocument modified)
    {
        widget.setDocument(modified, {});
        annotations.setDocument(modified);
        list->setDocument(modified);
    }

    /// Returns the row of the model of the annotation
    int findRow(PDFObjectReference annotation) const
    {
        QStandardItemModel* model = list->getModel();
        for (int row = 0; row < model->rowCount(); ++row)
        {
            const int itemIndex = model->index(row, 0).data(Qt::UserRole).toInt();
            if (list->getItems()[itemIndex].annotation == annotation)
            {
                return row;
            }
        }
        return -1;
    }

    /// Selects the rows of the annotations in the table
    void select(const std::vector<PDFObjectReference>& selectedAnnotations)
    {
        QTableView* view = list->getTableView();
        QItemSelection selection;
        for (int row = 0; row < view->model()->rowCount(); ++row)
        {
            const QModelIndex index = view->model()->index(row, 0);
            const int itemIndex = index.data(Qt::UserRole).toInt();
            if (std::find(selectedAnnotations.cbegin(), selectedAnnotations.cend(), list->getItems()[itemIndex].annotation) != selectedAnnotations.cend())
            {
                selection.select(index, view->model()->index(row, view->model()->columnCount() - 1));
            }
        }
        view->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect);
    }
};

void MarkupColumnsTest::widgetShowsAndEditsColumns()
{
    TestDocument test = createTestDocument();
    MarkupColumnsFixture fixture(std::move(test.document));
    pdfviewer::PDFMarkupsListWidget* list = fixture.list.get();
    QStandardItemModel* model = list->getModel();
    const int firstColumn = pdfviewer::PDFMarkupsListWidget::FIRST_CUSTOM_COLUMN;

    QVERIFY(!list->getColumns());
    QCOMPARE(model->columnCount(), PDFMarkupsList::ColumnCount);
    QVERIFY(list->getColumnsButton());

    // Preset adds the columns into the document
    QSignalSpy spy(list, &pdfviewer::PDFMarkupsListWidget::documentModified);
    list->addColumnPreset(PDFMarkupColumnSet::Preset::TrenchVolume);
    QCOMPARE(spy.count(), 1);
    QVERIFY(list->getColumns());
    QCOMPARE(PDFMarkupColumnSet::getColumns(fixture.document.data()).size(), size_t(3));
    QCOMPARE(model->columnCount(), firstColumn + 3);
    QCOMPARE(model->headerData(firstColumn + 2, Qt::Horizontal).toString(), QString("Trench Volume (cu yd)"));

    // The same preset again changes nothing
    list->addColumnPreset(PDFMarkupColumnSet::Preset::TrenchVolume);
    QCOMPARE(spy.count(), 1);

    const int trenchRow = fixture.findRow(test.trench);
    const int areaRow = fixture.findRow(test.area);
    QVERIFY(trenchRow >= 0 && areaRow >= 0);
    QCOMPARE(model->item(trenchRow, firstColumn + 2)->text(), QString("7.41 cu yd"));
    QVERIFY(model->item(trenchRow, firstColumn + 1)->flags().testFlag(Qt::ItemIsEditable));
    QVERIFY(!model->item(trenchRow, firstColumn + 2)->flags().testFlag(Qt::ItemIsEditable));      // formula
    QVERIFY(!model->item(areaRow, firstColumn + 1)->flags().testFlag(Qt::ItemIsEditable));        // trench column on an area
    QVERIFY(!model->item(trenchRow, PDFMarkupsList::ColumnSubject)->flags().testFlag(Qt::ItemIsEditable));
    QCOMPARE(model->item(trenchRow, firstColumn + 1)->text(), QString("24 in"));                 // default value
    QCOMPARE(model->item(trenchRow, firstColumn + 2)->data(Qt::UserRole + 1).toDouble(), 200.0 / 27.0);

    // Editor of the cell writes the value (as the delegate does)
    model->item(trenchRow, firstColumn + 1)->setData(QString("36"), Qt::UserRole + 3);
    QCOMPARE(spy.count(), 2);
    const PDFMarkupColumns columns = PDFMarkupColumnSet::getColumns(fixture.document.data());
    QCOMPARE(PDFMarkupColumnSet::getValues(&fixture.document->getStorage(), test.trench).at(columns[1].id), QString("36"));
    const int newTrenchRow = fixture.findRow(test.trench);
    QCOMPARE(model->item(newTrenchRow, firstColumn + 2)->text(), QString("11.11 cu yd"));

    // The same value is not written again
    model->item(newTrenchRow, firstColumn + 1)->setData(QString("36 in"), Qt::UserRole + 3);
    QCOMPARE(spy.count(), 2);

    // Search finds the values of the columns
    list->getSearchEdit()->setText("11.11");
    QCOMPARE(list->getTableView()->model()->rowCount(), 1);
    list->getSearchEdit()->clear();

    // Summary shows the total
    list->setSummaryVisible(true);
    QAbstractItemModel* summaryModel = list->getSummaryView()->model();
    bool foundTotal = false;
    for (int row = 0; row < summaryModel->rowCount(); ++row)
    {
        if (summaryModel->index(row, 0).data().toString() == "Trench")
        {
            QCOMPARE(summaryModel->index(row, summaryModel->columnCount() - 1).data().toString(), QString("14.81 cu yd"));
            foundTotal = true;
        }
    }
    QVERIFY(foundTotal);
    list->setSummaryVisible(false);

    // Invalid values are refused
    QVERIFY(!list->setColumnValue({ test.trench }, columns[1].id, "deep"));
    QVERIFY(!list->setColumnValue({ test.trench }, columns[2].id, "1"));                // formula
    QVERIFY(!list->setColumnValue({ test.trench }, "C99", "1"));
    QCOMPARE(spy.count(), 2);

    // Markups, which don't use the column, are skipped
    QVERIFY(list->setColumnValue({ test.area }, columns[1].id, "12"));
    QCOMPARE(spy.count(), 2);

    // Exports of the widget contain the columns
    QString errorMessage;
    const QString csvFile = m_temporaryDirectory.filePath("columns.csv");
    QVERIFY(list->exportCsv(csvFile, false, &errorMessage));
    QFile file(csvFile);
    QVERIFY(file.open(QFile::ReadOnly));
    const QString csv = QString::fromUtf8(file.readAll());
    QVERIFY(csv.contains("Trench Volume (cu yd)"));
    QVERIFY(csv.contains("11.11"));
    file.close();

    // Columns removed
    list->setColumns({ });
    QVERIFY(!list->getColumns());
    QCOMPARE(model->columnCount(), PDFMarkupsList::ColumnCount);

    // The value stays in the markup, so the column restored by the same id shows it again
    list->setColumns(columns);
    QCOMPARE(model->item(fixture.findRow(test.trench), firstColumn + 1)->text(), QString("36 in"));
}

void MarkupColumnsTest::widgetCheckColumnAndMultipleSelection()
{
    TestDocument test = createTestDocument();
    MarkupColumnsFixture fixture(std::move(test.document));
    pdfviewer::PDFMarkupsListWidget* list = fixture.list.get();
    QStandardItemModel* model = list->getModel();
    const int firstColumn = pdfviewer::PDFMarkupsListWidget::FIRST_CUSTOM_COLUMN;

    PDFMarkupColumn bored;
    bored.id = "C1";
    bored.name = "Bored";
    bored.type = PDFMarkupColumnType::Check;
    bored.kinds = { PDFMarkupKind::Length };
    PDFMarkupColumn circuit;
    circuit.id = "C2";
    circuit.name = "Circuit";
    PDFMarkupColumn lamp;
    lamp.id = "C3";
    lamp.name = "Lamp";
    lamp.type = PDFMarkupColumnType::Check;
    lamp.defaultValue = "Yes";
    list->setColumns({ bored, circuit, lamp });

    // Check boxes
    const int trenchRow = fixture.findRow(test.trench);
    QStandardItem* checkCell = model->item(trenchRow, firstColumn);
    QVERIFY(checkCell->flags().testFlag(Qt::ItemIsUserCheckable));
    QCOMPARE(checkCell->checkState(), Qt::Unchecked);
    checkCell->setCheckState(Qt::Checked);
    QCOMPARE(PDFMarkupColumnSet::getValues(&fixture.document->getStorage(), test.trench).at("C1"), QString("Yes"));
    QCOMPARE(model->item(fixture.findRow(test.trench), firstColumn)->checkState(), Qt::Checked);
    model->item(fixture.findRow(test.trench), firstColumn)->setCheckState(Qt::Unchecked);
    QVERIFY(PDFMarkupColumnSet::getValues(&fixture.document->getStorage(), test.trench).empty());

    // A check with a checked default stores "No" when unchecked
    QStandardItem* lampCell = model->item(fixture.findRow(test.fixture1), firstColumn + 2);
    QCOMPARE(lampCell->checkState(), Qt::Checked);
    lampCell->setCheckState(Qt::Unchecked);
    QCOMPARE(PDFMarkupColumnSet::getValues(&fixture.document->getStorage(), test.fixture1).at("C3"), QString("No"));
    QCOMPARE(model->item(fixture.findRow(test.fixture1), firstColumn + 2)->checkState(), Qt::Unchecked);

    // A value typed into a selected row goes to all selected rows
    fixture.select({ test.fixture1, test.fixture2, test.trench });
    QCOMPARE(list->getSelectedItems().size(), size_t(3));
    model->item(fixture.findRow(test.fixture2), firstColumn + 1)->setData(QString("LP-1 / 3"), Qt::UserRole + 3);
    for (PDFObjectReference annotation : { test.fixture1, test.fixture2, test.trench })
    {
        QCOMPARE(PDFMarkupColumnSet::getValues(&fixture.document->getStorage(), annotation).at("C2"), QString("LP-1 / 3"));
    }
    QVERIFY(PDFMarkupColumnSet::getValues(&fixture.document->getStorage(), test.area).empty());

    // The selection is kept over the rebuild
    QCOMPARE(list->getSelectedItems().size(), size_t(3));

    // A row, which is not selected, is edited alone
    model->item(fixture.findRow(test.area), firstColumn + 1)->setData(QString("LP-2"), Qt::UserRole + 3);
    QCOMPARE(PDFMarkupColumnSet::getValues(&fixture.document->getStorage(), test.area).at("C2"), QString("LP-2"));
    QCOMPARE(PDFMarkupColumnSet::getValues(&fixture.document->getStorage(), test.fixture1).at("C2"), QString("LP-1 / 3"));

    // Columns dialog of the widget starts with the columns of the document
    std::unique_ptr<pdfviewer::PDFMarkupColumnsDialog> dialog(list->createColumnsDialog());
    QCOMPARE(dialog->getColumns().size(), size_t(3));
}

void MarkupColumnsTest::columnsDialog()
{
    pdfviewer::PDFMarkupColumnsDialog dialog(PDFMarkupColumns(), nullptr);
    QCOMPARE(dialog.getColumnsList()->count(), 0);
    QVERIFY(!dialog.getNameEdit()->isEnabled() || !dialog.getNameEdit()->parentWidget()->isEnabled());
    QVERIFY(dialog.getOkButton()->isEnabled());

    // Preset
    dialog.addPreset(PDFMarkupColumnSet::Preset::TrenchVolume);
    QCOMPARE(dialog.getColumnsList()->count(), 3);
    QCOMPARE(dialog.getColumnsList()->currentRow(), 2);
    QCOMPARE(dialog.getNameEdit()->text(), QString("Trench Volume"));
    QVERIFY(dialog.getFormulaEdit()->isEnabled());
    QVERIFY(!dialog.getDefaultEdit()->isEnabled());
    QVERIFY(dialog.getKindCheckBox(1)->isChecked());
    QVERIFY(!dialog.getKindCheckBox(0)->isChecked());

    // Formula error disables OK
    dialog.getFormulaEdit()->setText("LengthFt * [Width]");
    Q_EMIT dialog.getFormulaEdit()->textEdited(dialog.getFormulaEdit()->text());
    QVERIFY(!dialog.getOkButton()->isEnabled());
    QVERIFY(dialog.getErrorLabel()->text().contains("Width"));
    dialog.getFormulaEdit()->setText("LengthFt * [Trench Width] / 12 * [Trench Depth] / 12 / 27");
    Q_EMIT dialog.getFormulaEdit()->textEdited(dialog.getFormulaEdit()->text());
    QVERIFY(dialog.getOkButton()->isEnabled());

    // New number column
    const int index = dialog.addColumn(PDFMarkupColumnType::Number);
    QCOMPARE(index, 3);
    QCOMPARE(dialog.getColumns()[3].name, QString("Number"));
    QVERIFY(dialog.getUnitEdit()->isEnabled());
    QVERIFY(!dialog.getFormulaEdit()->isEnabled());
    dialog.getNameEdit()->setText("Conductors");
    Q_EMIT dialog.getNameEdit()->textEdited(dialog.getNameEdit()->text());
    dialog.getDefaultEdit()->setText("3");
    Q_EMIT dialog.getDefaultEdit()->textEdited(dialog.getDefaultEdit()->text());
    dialog.getDecimalsSpinBox()->setValue(0);
    QCOMPARE(dialog.getColumns()[3].name, QString("Conductors"));
    QCOMPARE(dialog.getColumns()[3].defaultValue, QString("3"));
    QCOMPARE(dialog.getColumns()[3].decimals, 0);

    // Kinds: unchecking all keeps the last one
    for (int i = 1; i < 4; ++i)
    {
        dialog.getKindCheckBox(i)->setChecked(false);
    }
    QCOMPARE(dialog.getColumns()[3].kinds, std::vector<PDFMarkupKind>({ PDFMarkupKind::Count }));
    dialog.getKindCheckBox(0)->setChecked(false);
    QVERIFY(dialog.getKindCheckBox(0)->isChecked());
    QCOMPARE(dialog.getColumns()[3].kinds, std::vector<PDFMarkupKind>({ PDFMarkupKind::Count }));
    for (int i = 1; i < 4; ++i)
    {
        dialog.getKindCheckBox(i)->setChecked(true);
    }
    QVERIFY(dialog.getColumns()[3].kinds.empty());
    dialog.getKindCheckBox(3)->setChecked(false);
    QCOMPARE(dialog.getColumns()[3].kinds, std::vector<PDFMarkupKind>({ PDFMarkupKind::Count, PDFMarkupKind::Length, PDFMarkupKind::Area }));

    // Labels
    dialog.getLabelsEdit()->setText("Trench, Conduit ,");
    Q_EMIT dialog.getLabelsEdit()->textEdited(dialog.getLabelsEdit()->text());
    QCOMPARE(dialog.getColumns()[3].labels, QStringList({ "Trench", "Conduit" }));

    // Duplicate name
    dialog.getNameEdit()->setText("trench width");
    Q_EMIT dialog.getNameEdit()->textEdited(dialog.getNameEdit()->text());
    QVERIFY(!dialog.getOkButton()->isEnabled());
    dialog.getNameEdit()->setText("Conductors");
    Q_EMIT dialog.getNameEdit()->textEdited(dialog.getNameEdit()->text());
    QVERIFY(dialog.getOkButton()->isEnabled());

    // Type change: choice needs values
    dialog.getTypeComboBox()->setCurrentIndex(int(PDFMarkupColumnType::Choice));
    QVERIFY(dialog.getChoicesEdit()->isEnabled());
    QVERIFY(!dialog.getOkButton()->isEnabled());     // default 3 is not a choice and there are no values
    dialog.getChoicesEdit()->setPlainText("3\n4\n\n4");
    QCOMPARE(dialog.getColumns()[3].choices, QStringList({ "3", "4" }));
    QVERIFY(dialog.getOkButton()->isEnabled());

    // Move and remove
    dialog.moveColumn(-1);
    QCOMPARE(dialog.getColumns()[2].name, QString("Conductors"));
    QCOMPARE(dialog.getColumnsList()->currentRow(), 2);
    dialog.moveColumn(-10);
    QCOMPARE(dialog.getColumns()[2].name, QString("Conductors"));
    dialog.removeColumn(2);
    QCOMPARE(dialog.getColumns().size(), size_t(3));
    dialog.removeColumn(10);
    QCOMPARE(dialog.getColumns().size(), size_t(3));
    QVERIFY(dialog.getError().isEmpty());

    // New columns of the other types
    for (int i = 0; i < int(PDFMarkupColumnType::LastType); ++i)
    {
        dialog.addColumn(PDFMarkupColumnType(i));
    }
    QCOMPARE(dialog.getColumns().size(), size_t(9));
    QVERIFY(dialog.getError().isEmpty());
    dialog.selectColumn(0);
    QCOMPARE(dialog.getNameEdit()->text(), QString("Trench Width"));
}

void MarkupColumnsTest::priceLibraryDialogColumn()
{
    pdfviewer::PDFEstimateLibraryDialog dialog(PDFEstimateLibrary(), nullptr);
    dialog.setColumns({ { "Trench Volume", "cu yd" }, { "Labor Hours", "hr" } });
    dialog.addAssembly("Trench");
    QVERIFY(!dialog.getColumnComboBox()->isEnabled());

    dialog.getBasisComboBox()->setCurrentIndex(int(PDFAssemblyBasis::Column));
    QVERIFY(dialog.getColumnComboBox()->isEnabled());
    QCOMPARE(dialog.getColumnComboBox()->count(), 2);
    QCOMPARE(dialog.getSelectedAssembly()->basis, PDFAssemblyBasis::Column);
    QCOMPARE(dialog.getSelectedAssembly()->column, QString("Trench Volume"));
    QCOMPARE(dialog.getSelectedAssembly()->unit, QString("cu yd"));

    dialog.getColumnComboBox()->setCurrentIndex(1);
    QCOMPARE(dialog.getSelectedAssembly()->column, QString("Labor Hours"));
    QCOMPARE(dialog.getSelectedAssembly()->unit, QString("hr"));
    QCOMPARE(dialog.getUnitComboBox()->currentText(), QString("hr"));
    QCOMPARE(dialog.getLibrary().assemblies.front().column, QString("Labor Hours"));
}

QTEST_MAIN(MarkupColumnsTest)

#include "tst_markupcolumnstest.moc"
