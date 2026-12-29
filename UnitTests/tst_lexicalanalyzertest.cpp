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
#include <QMetaType>

#include "pdfparser.h"
#include "pdfconstants.h"
#include "pdfflatmap.h"
#include "pdfstreamfilters.h"
#include "pdffunction.h"
#include "pdfdocument.h"
#include "pdfexception.h"
#include "pdfjbig2decoder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentbuilder.h"
#include "pdfoptimizer.h"
#include "pdfutils.h"

#include <regex>

#ifdef PDF4QT_COMPILER_MSVC
#pragma warning(push)
#pragma warning(disable:4125)
#endif

class LexicalAnalyzerTest : public QObject
{
    Q_OBJECT

public:
    explicit LexicalAnalyzerTest();
    virtual ~LexicalAnalyzerTest() override;

private slots:
    void test_null();
    void test_numbers();
    void test_strings();
    void test_name();
    void test_bool();
    void test_ad();
    void test_command();
    void test_names_and_commands_reference_input();
    void test_parser_objects();
    void test_parser_scratch_stacks();
    void test_dictionary_lookup();
    void test_invalid_input();
    void test_stream_length_recovery();
    void test_document_with_missing_stream_length();
    void test_header_regexp();
    void test_page_ranges();
    void test_flat_map();
    void test_lzw_filter();
    void test_flate_filter_truncated();
    void test_flate_filter_sizes();
    void test_optimizer_recompresses_only_flate_streams();
    void test_token_values();
    void test_commands_reference_input();
    void test_sampled_function();
    void test_exponential_function();
    void test_stitching_function();
    void test_postscript_function();
    void test_jbig2_arithmetic_decoder();

private:
    void scanWholeStream(const char* stream);
    void testTokens(const char* stream, const std::vector<pdf::PDFLexicalAnalyzer::Token>& tokens);

    QString getStringFromTokens(const std::vector<pdf::PDFLexicalAnalyzer::Token>& tokens);

    /// Parses a stream object and returns its data
    static QByteArray parseStreamData(const QByteArray& data);
};

LexicalAnalyzerTest::LexicalAnalyzerTest()
{

}

LexicalAnalyzerTest::~LexicalAnalyzerTest()
{

}

void LexicalAnalyzerTest::test_null()
{
    using Token = pdf::PDFLexicalAnalyzer::Token;
    using Type = pdf::PDFLexicalAnalyzer::TokenType;

    testTokens("null", { Token(Type::Null) });
    testTokens("  null  ", { Token(Type::Null), Token(Type::EndOfFile) });
    testTokens("%null\n null %comment", { Token(Type::Null), Token(Type::EndOfFile) });
    testTokens("  \n\t null\n", { Token(Type::Null), Token(Type::EndOfFile) });
    testTokens(" null %and null\n null", { Token(Type::Null), Token(Type::Null) });
    testTokens(" null %and null\n null ", { Token(Type::Null), Token(Type::Null), Token(Type::EndOfFile) });
}

void LexicalAnalyzerTest::test_numbers()
{
    using Token = pdf::PDFLexicalAnalyzer::Token;
    using Type = pdf::PDFLexicalAnalyzer::TokenType;

    testTokens("1 +2 -3 +40 -55", { Token(Type::Integer, 1), Token(Type::Integer, 2), Token(Type::Integer, -3), Token(Type::Integer, 40), Token(Type::Integer, -55) });
    testTokens(".0 0.1 3.5 -4. +5.0 -6.58 7.478", { Token(Type::Real, 0.0),  Token(Type::Real, 0.1),  Token(Type::Real, 3.5),  Token(Type::Real, -4.0),  Token(Type::Real, 5.0),  Token(Type::Real, -6.58),  Token(Type::Real, 7.478) });
    testTokens("1000000000000000000000000000", { Token(Type::Real, 1e27) });

    // Minus sign in the middle of the number is ignored (issue #223)
    testTokens("0.00-90 12-34 -5-6 --7 8- -.5-5", { Token(Type::Real, 0.009), Token(Type::Integer, 1234), Token(Type::Integer, -56), Token(Type::Integer, -7), Token(Type::Integer, 8), Token(Type::Real, -0.55) });
}

void LexicalAnalyzerTest::test_strings()
{
    using Token = pdf::PDFLexicalAnalyzer::Token;
    using Type = pdf::PDFLexicalAnalyzer::TokenType;

    testTokens("(Simple string)", { Token(Type::String, QByteArray("Simple string")) });
    testTokens("(String with (brackets))", { Token(Type::String, QByteArray("String with (brackets)")) });
    testTokens("(String with \\( unbalanced brackets \\(\\))", { Token(Type::String, QByteArray("String with ( unbalanced brackets ()")) });
    testTokens("()", { Token(Type::String, QByteArray("")) });
    testTokens("(Text with special character: \\n)", { Token(Type::String, QByteArray("Text with special character: \n")) });
    testTokens("(Text with special character: \\r)", { Token(Type::String, QByteArray("Text with special character: \r")) });
    testTokens("(Text with special character: \\t)", { Token(Type::String, QByteArray("Text with special character: \t")) });
    testTokens("(Text with special character: \\b)", { Token(Type::String, QByteArray("Text with special character: \b")) });
    testTokens("(Text with special character: \\f)", { Token(Type::String, QByteArray("Text with special character: \f")) });
    testTokens("(Text with special character: \\()", { Token(Type::String, QByteArray("Text with special character: (")) });
    testTokens("(Text with special character: \\))", { Token(Type::String, QByteArray("Text with special character: )")) });
    testTokens("(Text with special character: \\\\)", { Token(Type::String, QByteArray("Text with special character: \\")) });
    testTokens("(\53)", { Token(Type::String, QByteArray("+")) });
    testTokens("(\376\377)", { Token(Type::String, QByteArray("\376\377")) });
    testTokens("(\0533)", { Token(Type::String, QByteArray("+3")) });
    testTokens("(\053)", { Token(Type::String, QByteArray("+")) });
    testTokens("(\053053)", { Token(Type::String, QByteArray("+053")) });
    testTokens("(\5)", { Token(Type::String, QByteArray("\5")) });
    testTokens("<901FA3>", { Token(Type::String, QByteArray("\220\037\243")) });
    testTokens("<901fa3>", { Token(Type::String, QByteArray("\220\037\243")) });
    testTokens("<901fa>", { Token(Type::String, QByteArray("\220\037\240")) });
    testTokens("<901FA>", { Token(Type::String, QByteArray("\220\037\240")) });
    testTokens("<>", { Token(Type::String, QByteArray("")) });

    testTokens("(Simple string)(Simple string)", { Token(Type::String, QByteArray("Simple string")), Token(Type::String, QByteArray("Simple string")) });
    testTokens("(String with (brackets))(String with (brackets))", { Token(Type::String, QByteArray("String with (brackets)")), Token(Type::String, QByteArray("String with (brackets)")) });
    testTokens("(String with \\( unbalanced brackets \\(\\))(String with \\( unbalanced brackets \\(\\))", { Token(Type::String, QByteArray("String with ( unbalanced brackets ()")), Token(Type::String, QByteArray("String with ( unbalanced brackets ()")) });
    testTokens("()()", { Token(Type::String, QByteArray("")), Token(Type::String, QByteArray("")) });
    testTokens("(Text with special character: \\n)(Text with special character: \\n)", { Token(Type::String, QByteArray("Text with special character: \n")), Token(Type::String, QByteArray("Text with special character: \n")) });
    testTokens("(Text with special character: \\r)(Text with special character: \\r)", { Token(Type::String, QByteArray("Text with special character: \r")), Token(Type::String, QByteArray("Text with special character: \r")) });
    testTokens("(Text with special character: \\t)(Text with special character: \\t)", { Token(Type::String, QByteArray("Text with special character: \t")), Token(Type::String, QByteArray("Text with special character: \t")) });
    testTokens("(Text with special character: \\b)(Text with special character: \\b)", { Token(Type::String, QByteArray("Text with special character: \b")), Token(Type::String, QByteArray("Text with special character: \b")) });
    testTokens("(Text with special character: \\f)(Text with special character: \\f)", { Token(Type::String, QByteArray("Text with special character: \f")), Token(Type::String, QByteArray("Text with special character: \f")) });
    testTokens("(Text with special character: \\()(Text with special character: \\()", { Token(Type::String, QByteArray("Text with special character: (")), Token(Type::String, QByteArray("Text with special character: (")) });
    testTokens("(Text with special character: \\))(Text with special character: \\))", { Token(Type::String, QByteArray("Text with special character: )")), Token(Type::String, QByteArray("Text with special character: )")) });
    testTokens("(Text with special character: \\\\)(Text with special character: \\\\)", { Token(Type::String, QByteArray("Text with special character: \\")), Token(Type::String, QByteArray("Text with special character: \\")) });
    testTokens("(\53)(\53)", { Token(Type::String, QByteArray("+")), Token(Type::String, QByteArray("+")) });
    testTokens("(\0533)(\0533)", { Token(Type::String, QByteArray("+3")), Token(Type::String, QByteArray("+3")) });
    testTokens("(\053)(\053)", { Token(Type::String, QByteArray("+")), Token(Type::String, QByteArray("+")) });
    testTokens("(\053053)(\053053)", { Token(Type::String, QByteArray("+053")), Token(Type::String, QByteArray("+053")) });
    testTokens("(\5)(\5)", { Token(Type::String, QByteArray("\5")), Token(Type::String, QByteArray("\5")) });
    testTokens("<901FA3><901FA3>", { Token(Type::String, QByteArray("\220\037\243")), Token(Type::String, QByteArray("\220\037\243")) });
    testTokens("<901fa3><901fa3>", { Token(Type::String, QByteArray("\220\037\243")), Token(Type::String, QByteArray("\220\037\243")) });
    testTokens("<901fa><901fa>", { Token(Type::String, QByteArray("\220\037\240")), Token(Type::String, QByteArray("\220\037\240")) });
    testTokens("<901FA><901FA>", { Token(Type::String, QByteArray("\220\037\240")), Token(Type::String, QByteArray("\220\037\240")) });
    testTokens("<><>", { Token(Type::String, QByteArray("")), Token(Type::String, QByteArray("")) });
}

void LexicalAnalyzerTest::test_name()
{
    using Token = pdf::PDFLexicalAnalyzer::Token;
    using Type = pdf::PDFLexicalAnalyzer::TokenType;

    testTokens("/Name123", { Token(Type::Name, QByteArray("Name123")) });
    testTokens("/VeryLongName", { Token(Type::Name, QByteArray("VeryLongName")) });
    testTokens("/A;Name_With^Various***Characters", { Token(Type::Name, QByteArray("A;Name_With^Various***Characters")) });
    testTokens("/1.2", { Token(Type::Name, QByteArray("1.2")) });
    testTokens("/$$", { Token(Type::Name, QByteArray("$$")) });
    testTokens("/@MatchedPattern", { Token(Type::Name, QByteArray("@MatchedPattern")) });
    testTokens("/.undefined", { Token(Type::Name, QByteArray(".undefined")) });
    testTokens("/The#20Major#20And#20The#20#23", { Token(Type::Name, QByteArray("The Major And The #")) });
    testTokens("/A#42", { Token(Type::Name, QByteArray("AB")) });
    testTokens("/#20", { Token(Type::Name, QByteArray(" ")) });
    testTokens("/#23#20#23/AB", { Token(Type::Name, QByteArray("# #")), Token(Type::Name, QByteArray("AB")) });

    testTokens("/Name123/Name123", { Token(Type::Name, QByteArray("Name123")), Token(Type::Name, QByteArray("Name123")) });
    testTokens("/VeryLongName/VeryLongName", { Token(Type::Name, QByteArray("VeryLongName")), Token(Type::Name, QByteArray("VeryLongName")) });
    testTokens("/A;Name_With^Various***Characters/A;Name_With^Various***Characters", { Token(Type::Name, QByteArray("A;Name_With^Various***Characters")), Token(Type::Name, QByteArray("A;Name_With^Various***Characters")) });
    testTokens("/1.2/1.2", { Token(Type::Name, QByteArray("1.2")), Token(Type::Name, QByteArray("1.2")) });
    testTokens("/$$/$$", { Token(Type::Name, QByteArray("$$")), Token(Type::Name, QByteArray("$$")) });
    testTokens("/@MatchedPattern/@MatchedPattern", { Token(Type::Name, QByteArray("@MatchedPattern")), Token(Type::Name, QByteArray("@MatchedPattern")) });
    testTokens("/.undefined/.undefined", { Token(Type::Name, QByteArray(".undefined")), Token(Type::Name, QByteArray(".undefined")) });
    testTokens("/The#20Major#20And#20The#20#23/The#20Major#20And#20The#20#23", { Token(Type::Name, QByteArray("The Major And The #")), Token(Type::Name, QByteArray("The Major And The #")) });
    testTokens("/A#42/A#42", { Token(Type::Name, QByteArray("AB")), Token(Type::Name, QByteArray("AB")) });
    testTokens("/#20/#20", { Token(Type::Name, QByteArray(" ")), Token(Type::Name, QByteArray(" ")) });
    testTokens("/#23#20#23/AB/#23#20#23/AB", { Token(Type::Name, QByteArray("# #")), Token(Type::Name, QByteArray("AB")), Token(Type::Name, QByteArray("# #")), Token(Type::Name, QByteArray("AB")) });
}

void LexicalAnalyzerTest::test_bool()
{
    using Token = pdf::PDFLexicalAnalyzer::Token;
    using Type = pdf::PDFLexicalAnalyzer::TokenType;

    testTokens("true", { Token(Type::Boolean, true) });
    testTokens("false", { Token(Type::Boolean, false) });
    testTokens("true false true false", { Token(Type::Boolean, true), Token(Type::Boolean, false), Token(Type::Boolean, true), Token(Type::Boolean, false) });
}

void LexicalAnalyzerTest::test_ad()
{
    using Token = pdf::PDFLexicalAnalyzer::Token;
    using Type = pdf::PDFLexicalAnalyzer::TokenType;

    testTokens("<<", { Token(Type::DictionaryStart) });
    testTokens("%comment\n<<", { Token(Type::DictionaryStart) });
    testTokens(">>", { Token(Type::DictionaryEnd) });
    testTokens("[", { Token(Type::ArrayStart) });
    testTokens("]", { Token(Type::ArrayEnd) });
}

void LexicalAnalyzerTest::test_command()
{
    using Token = pdf::PDFLexicalAnalyzer::Token;
    using Type = pdf::PDFLexicalAnalyzer::TokenType;

    testTokens("command", { Token(Type::Command, QByteArray("command")) });
    testTokens("command1 command2", { Token(Type::Command, QByteArray("command1")), Token(Type::Command, QByteArray("command2")) });
    testTokens("command/Name", { Token(Type::Command, QByteArray("command")), Token(Type::Name, QByteArray("Name")) });
}

void LexicalAnalyzerTest::test_names_and_commands_reference_input()
{
    using Type = pdf::PDFLexicalAnalyzer::TokenType;

    const char* stream = "/ /Name /AB#41 /VeryLongNameOfTheObject R true null";
    pdf::PDFLexicalAnalyzer analyzer(stream, stream + strlen(stream));
    analyzer.setNamesAndCommandsReferenceInput();

    auto checkToken = [&analyzer](Type type, const QByteArray& data)
    {
        pdf::PDFLexicalAnalyzer::Token token = analyzer.fetch();
        QCOMPARE(token.type, type);
        QCOMPARE(token.data.toByteArray(), data);
    };

    checkToken(Type::Name, QByteArray(""));
    checkToken(Type::Name, QByteArray("Name"));
    checkToken(Type::Name, QByteArray("ABA"));
    checkToken(Type::Name, QByteArray("VeryLongNameOfTheObject"));
    checkToken(Type::Command, QByteArray("R"));

    pdf::PDFLexicalAnalyzer::Token trueToken = analyzer.fetch();
    QCOMPARE(trueToken.type, Type::Boolean);
    QCOMPARE(trueToken.data.toBool(), true);

    QCOMPARE(analyzer.fetch().type, Type::Null);
    QCOMPARE(analyzer.fetch().type, Type::EndOfFile);
}

void LexicalAnalyzerTest::test_parser_objects()
{
    pdf::PDFObject object;

    {
        // Names longer than inplace strings must not refer to the parsed data,
        // so the data are overwritten, when the object is parsed.
        QByteArray data("<< /Type /Page /VeryLongKeyOfTheDictionary /VeryLongValueOfTheName /Esc#20aped /N#41me "
                        "/Kids [1 0 R 2 0 R [3 [4.5]] << /A true >> (text) null] /Empty [] /EmptyDictionary << >> / 7 >>");
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        object = parser.getObject();
        data.fill('X');
    }

    QVERIFY(object.isDictionary());
    const pdf::PDFDictionary* dictionary = object.getDictionary();
    QCOMPARE(dictionary->getCount(), size_t(7));
    QCOMPARE(dictionary->getCount(), size_t(7));
    QCOMPARE(dictionary->get("Type").getString(), QByteArray("Page"));
    QCOMPARE(dictionary->get("VeryLongKeyOfTheDictionary").getString(), QByteArray("VeryLongValueOfTheName"));
    QVERIFY(!dictionary->getKey(1).isInplace());
    QCOMPARE(dictionary->get("Esc aped").getString(), QByteArray("NAme"));
    QCOMPARE(dictionary->get("").getInteger(), pdf::PDFInteger(7));

    const pdf::PDFObject& kidsObject = dictionary->get("Kids");
    QVERIFY(kidsObject.isArray());
    const pdf::PDFArray* kids = kidsObject.getArray();
    QCOMPARE(kids->getCount(), size_t(6));
    QCOMPARE(kids->getCount(), size_t(6));
    QCOMPARE(kids->getItem(0).getReference(), pdf::PDFObjectReference(1, 0));
    QCOMPARE(kids->getItem(1).getReference(), pdf::PDFObjectReference(2, 0));

    const pdf::PDFArray* nested = kids->getItem(2).getArray();
    QCOMPARE(nested->getCount(), size_t(2));
    QCOMPARE(nested->getItem(0).getInteger(), pdf::PDFInteger(3));
    QCOMPARE(nested->getItem(1).getArray()->getCount(), size_t(1));
    QCOMPARE(nested->getItem(1).getArray()->getItem(0).getReal(), 4.5);

    QCOMPARE(kids->getItem(3).getDictionary()->get("A").getBool(), true);
    QCOMPARE(kids->getItem(4).getString(), QByteArray("text"));
    QVERIFY(kids->getItem(5).isNull());

    QCOMPARE(dictionary->get("Empty").getArray()->getCount(), size_t(0));
    QVERIFY(dictionary->get("EmptyDictionary").getDictionary()->isEmpty());
}

void LexicalAnalyzerTest::test_parser_scratch_stacks()
{
    auto parse = [](const QByteArray& data, pdf::PDFParsingContext* context)
    {
        pdf::PDFParser parser(data, context, pdf::PDFParser::AllowStreams);
        return parser.getObject();
    };

    // Unfinished array and dictionary - items, which were collected before the
    // exception, must be removed from the scratch stacks.
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, parse("[1 2 [3 4", nullptr));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, parse("<< /A [1 2] /B << /C 3", nullptr));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, parse("[1 << /A 2 3 >>]", nullptr));

    pdf::PDFObject array = parse("[5 6]", nullptr);
    QCOMPARE(array.getArray()->getCount(), size_t(2));
    QCOMPARE(array.getArray()->getItem(0).getInteger(), pdf::PDFInteger(5));

    pdf::PDFObject dictionary = parse("<< /A 1 >>", nullptr);
    QCOMPARE(dictionary.getDictionary()->getCount(), size_t(1));

    // Nesting of the objects is limited, an object after a refused one is parsed
    QVERIFY(parse(QByteArray(200, '[') + QByteArray(200, ']'), nullptr).isArray());
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, parse(QByteArray(1000, '[') + QByteArray(1000, ']'), nullptr));
    QVERIFY(parse("[[1] [2]]", nullptr).isArray());

    // Large array exceeds the inline capacity of the scratch stack
    QByteArray largeArrayData("[");
    for (int i = 0; i < 5000; ++i)
    {
        largeArrayData += QByteArray::number(i) + ' ';
    }
    largeArrayData += "]";

    pdf::PDFObject largeArray = parse(largeArrayData, nullptr);
    QCOMPARE(largeArray.getArray()->getCount(), size_t(5000));
    QCOMPARE(largeArray.getArray()->getItem(4999).getInteger(), pdf::PDFInteger(4999));

    // Nested array and dictionary exceed the inline capacity of the scratch stacks
    // (64 items, 32 entries), while the outer array has its items on the stack, so
    // the stack is moved from the inline buffer to the heap under the outer array.
    QByteArray nestedData("[");
    for (int i = 0; i < 60; ++i)
    {
        nestedData += QByteArray::number(i) + ' ';
    }
    nestedData += "[";
    for (int i = 0; i < 10; ++i)
    {
        nestedData += QByteArray::number(100 + i) + ' ';
    }
    nestedData += "] <<";
    for (int i = 0; i < 40; ++i)
    {
        nestedData += " /K" + QByteArray::number(i) + " [" + QByteArray::number(i) + " << /V " + QByteArray::number(i) + " >>]";
    }
    nestedData += " >> 60]";

    pdf::PDFObject nested = parse(nestedData, nullptr);
    const pdf::PDFArray* nestedItems = nested.getArray();
    QCOMPARE(nestedItems->getCount(), size_t(63));
    for (int i = 0; i < 60; ++i)
    {
        QCOMPARE(nestedItems->getItem(i).getInteger(), pdf::PDFInteger(i));
    }
    const pdf::PDFArray* innerArray = nestedItems->getItem(60).getArray();
    QCOMPARE(innerArray->getCount(), size_t(10));
    QCOMPARE(innerArray->getItem(0).getInteger(), pdf::PDFInteger(100));
    QCOMPARE(innerArray->getItem(9).getInteger(), pdf::PDFInteger(109));
    const pdf::PDFDictionary* innerDictionary = nestedItems->getItem(61).getDictionary();
    QCOMPARE(innerDictionary->getCount(), size_t(40));
    for (int i = 0; i < 40; ++i)
    {
        QCOMPARE(innerDictionary->getKey(i).getString(), "K" + QByteArray::number(i));
        const pdf::PDFArray* value = innerDictionary->getValue(i).getArray();
        QCOMPARE(value->getCount(), size_t(2));
        QCOMPARE(value->getItem(0).getInteger(), pdf::PDFInteger(i));
        QCOMPARE(value->getItem(1).getDictionary()->get("V").getInteger(), pdf::PDFInteger(i));
    }
    QCOMPARE(nestedItems->getItem(62).getInteger(), pdf::PDFInteger(60));

    // Nested parser (length of the stream is an indirect object) has its own scratch
    // stacks, while the outer array has its items on the stack of the outer parser.
    pdf::PDFParsingContext context([&parse](pdf::PDFParsingContext*, pdf::PDFObjectReference reference)
    {
        // If nested array is wrong, stream length is zero and the test fails
        pdf::PDFObject nestedArray = parse("[9 9 [9] << /Nested 9 >>]", nullptr);
        const bool isNestedArrayValid = nestedArray.getArray()->getCount() == 4 && nestedArray.getArray()->getItem(3).getDictionary()->get("Nested").getInteger() == 9;
        return pdf::PDFObject::createInteger(isNestedArrayValid ? reference.objectNumber : 0);
    });

    pdf::PDFObject arrayWithStream = parse("[1 << /Key 2 >> << /Length 3 0 R >>\nstream\nabc\nendstream 4]", &context);
    const pdf::PDFArray* items = arrayWithStream.getArray();
    QCOMPARE(items->getCount(), size_t(4));
    QCOMPARE(items->getItem(0).getInteger(), pdf::PDFInteger(1));
    QCOMPARE(items->getItem(1).getDictionary()->get("Key").getInteger(), pdf::PDFInteger(2));
    QVERIFY(items->getItem(2).isStream());
    QCOMPARE(*items->getItem(2).getStream()->getContent(), QByteArray("abc"));
    QCOMPARE(items->getItem(3).getInteger(), pdf::PDFInteger(4));
}

void LexicalAnalyzerTest::test_dictionary_lookup()
{
    pdf::PDFDictionaryBuilder dictionary;
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("Type"), pdf::PDFObject::createName("Page"));
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("Typ"), pdf::PDFObject::createInteger(1));
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("Types"), pdf::PDFObject::createInteger(2));
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("FourteenCharsK"), pdf::PDFObject::createInteger(15));
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("FifteenCharsKey"), pdf::PDFObject::createInteger(16));
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString(""), pdf::PDFObject::createInteger(0));

    QVERIFY(dictionary.getKey(3).isInplace());
    QVERIFY(!dictionary.getKey(4).isInplace());

    QCOMPARE(dictionary.get("Type").getString(), QByteArray("Page"));
    QCOMPARE(dictionary.get("Typ").getInteger(), pdf::PDFInteger(1));
    QCOMPARE(dictionary.get("Types").getInteger(), pdf::PDFInteger(2));
    QCOMPARE(dictionary.get("FourteenCharsK").getInteger(), pdf::PDFInteger(15));
    QCOMPARE(dictionary.get("FifteenCharsKey").getInteger(), pdf::PDFInteger(16));
    QCOMPARE(dictionary.get("").getInteger(), pdf::PDFInteger(0));
    QCOMPARE(dictionary.get(QByteArray("Types")).getInteger(), pdf::PDFInteger(2));
    QCOMPARE(dictionary.get(QByteArray("FifteenCharsKey")).getInteger(), pdf::PDFInteger(16));
    QCOMPARE(dictionary.get(pdf::PDFInplaceOrMemoryString("Typ")).getInteger(), pdf::PDFInteger(1));
    QCOMPARE(dictionary.get(pdf::PDFInplaceOrMemoryString("FifteenCharsKey")).getInteger(), pdf::PDFInteger(16));

    QVERIFY(dictionary.get("Ty").isNull());
    QVERIFY(dictionary.get("FourteenCharsX").isNull());
    QVERIFY(dictionary.get("FifteenCharsKeY").isNull());
    QVERIFY(dictionary.get(QByteArray("Missing")).isNull());
    QVERIFY(dictionary.hasKey("Typ"));
    QVERIFY(!dictionary.hasKey("T"));
    QVERIFY(dictionary.hasKey(QByteArray("FifteenCharsKey")));

    dictionary.setEntry(pdf::PDFInplaceOrMemoryString("Typ"), pdf::PDFObject::createInteger(3));
    dictionary.setEntry(pdf::PDFInplaceOrMemoryString("FifteenCharsKey"), pdf::PDFObject::createInteger(17));
    dictionary.setEntry(pdf::PDFInplaceOrMemoryString("New"), pdf::PDFObject::createInteger(4));
    QCOMPARE(dictionary.getCount(), size_t(7));
    QCOMPARE(dictionary.get("Typ").getInteger(), pdf::PDFInteger(3));
    QCOMPARE(dictionary.get("FifteenCharsKey").getInteger(), pdf::PDFInteger(17));
    QCOMPARE(dictionary.get("New").getInteger(), pdf::PDFInteger(4));

    dictionary.removeEntry("Type");
    dictionary.removeEntry("FifteenCharsKey");
    dictionary.removeEntry("Missing");
    QCOMPARE(dictionary.getCount(), size_t(5));
    QVERIFY(!dictionary.hasKey("Type"));
    QVERIFY(!dictionary.hasKey("FifteenCharsKey"));
    QCOMPARE(dictionary.get("Types").getInteger(), pdf::PDFInteger(2));

    // Comparison of inplace strings
    QVERIFY(pdf::PDFObject::createName("Abc") == pdf::PDFObject::createName(QByteArray("Abc")));
    QVERIFY(pdf::PDFObject::createName("Abc") != pdf::PDFObject::createName("Abd"));
    QVERIFY(pdf::PDFObject::createName("Abc") != pdf::PDFObject::createName("Ab"));
    QVERIFY(pdf::PDFObject::createName("Abc") != pdf::PDFObject::createString("Abc"));
    QVERIFY(pdf::PDFObject::createName("") == pdf::PDFObject::createName(QByteArray()));
    QVERIFY(pdf::PDFObject::createString("FifteenCharsKey") == pdf::PDFObject::createString("FifteenCharsKey"));
    QVERIFY(pdf::PDFObject::createString("FifteenCharsKey") != pdf::PDFObject::createString("FifteenCharsKeY"));
}

void LexicalAnalyzerTest::test_invalid_input()
{
    QByteArray bigNumber(500, '0');
    bigNumber.front() = '1';
    bigNumber.back() = 0;

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("(\\)"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("123 456 +4+5"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("123 456 +-5"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("123 456 -+5"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("123 456 4.5.6"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("123 456 -"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("123 456 +"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("123 456 + 45"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream(bigNumber.constData()));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("/#Q1FF"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("/#1QFF"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("/# "));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("<A bad hexadecimal string>"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("<1FA3"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("<1FA"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream("> albatros"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, scanWholeStream(")"));
}

QByteArray LexicalAnalyzerTest::parseStreamData(const QByteArray& data)
{
    pdf::PDFParser parser(data, nullptr, pdf::PDFParser::AllowStreams);
    pdf::PDFObject object = parser.getObject();
    if (!object.isStream())
    {
        return QByteArray("<not a stream>");
    }
    return *object.getStream()->getContent();
}

void LexicalAnalyzerTest::test_stream_length_recovery()
{
    // Correct length
    QCOMPARE(parseStreamData("<< /Length 5 >>\nstream\nHello\nendstream"), QByteArray("Hello"));
    QCOMPARE(parseStreamData("<< /Length 5 >>\r\nstream\r\nHello\r\nendstream"), QByteArray("Hello"));
    QCOMPARE(parseStreamData("<< /Length 5 >>\nstream\nHelloendstream"), QByteArray("Hello"));
    QCOMPARE(parseStreamData("<< /Length 0 >>\nstream\n\nendstream"), QByteArray());

    // Correct length of the data containing the keyword endstream
    QCOMPARE(parseStreamData("<< /Length 14 >>\nstream\nab endstream x\nendstream"), QByteArray("ab endstream x"));

    // Missing length (files edited by other tools, for example the metadata of AutoCAD plots)
    QCOMPARE(parseStreamData("<< /Subtype /XML /Type /Metadata >>\nstream\n<x:xmpmeta/>\nendstream"), QByteArray("<x:xmpmeta/>"));
    QCOMPARE(parseStreamData("<< >>\r\nstream\r\nHello\r\nendstream"), QByteArray("Hello"));
    QCOMPARE(parseStreamData("<< >>\nstream\nHello\rendstream"), QByteArray("Hello"));

    // Wrong or invalid length
    QCOMPARE(parseStreamData("<< /Length 2 >>\nstream\nHello\nendstream"), QByteArray("Hello"));
    QCOMPARE(parseStreamData("<< /Length 100 >>\nstream\nHello\nendstream"), QByteArray("Hello"));
    QCOMPARE(parseStreamData("<< /Length -5 >>\nstream\nHello\nendstream"), QByteArray("Hello"));
    QCOMPARE(parseStreamData("<< /Length /Wrong >>\nstream\nHello\nendstream"), QByteArray("Hello"));
    QCOMPARE(parseStreamData("<< /Length 9 >>\nstream\nHello\nendstream"), QByteArray("Hello"));

    // Missing keyword endstream is still an error
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, parseStreamData("<< /Length 5 >>\nstream\nHello"));
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, parseStreamData("<< >>\nstream\nHello\nendobj"));
}

void LexicalAnalyzerTest::test_document_with_missing_stream_length()
{
    // Whole document, whose metadata stream has no length, must be readable
    QByteArray data("%PDF-1.7\n");
    std::vector<int> offsets;
    auto addObject = [&](const QByteArray& object)
    {
        offsets.push_back(data.size());
        data.append(QByteArray::number(int(offsets.size())) + " 0 obj\n" + object + "\nendobj\n");
    };

    addObject("<< /Type /Catalog /Pages 2 0 R /Metadata 4 0 R >>");
    addObject("<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
    addObject("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 5 0 R >>");
    addObject("<< /Subtype /XML /Type /Metadata >>stream\n<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"></x:xmpmeta>\nendstream");
    addObject("<< /Length 1000 >>\nstream\n0 0 m 100 100 l S\nendstream");

    const int xrefOffset = data.size();
    data.append("xref\n0 " + QByteArray::number(int(offsets.size()) + 1) + "\n0000000000 65535 f \n");
    for (int offset : offsets)
    {
        data.append(QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n");
    }
    data.append("trailer\n<< /Size " + QByteArray::number(int(offsets.size()) + 1) + " /Root 1 0 R >>\nstartxref\n" + QByteArray::number(xrefOffset) + "\n%%EOF\n");

    pdf::PDFDocumentReader reader(nullptr, nullptr, false, false);
    pdf::PDFDocument document = reader.readFromBuffer(data);
    QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));

    const pdf::PDFObject& metadata = document.getObject(pdf::PDFObject::createReference(pdf::PDFObjectReference(4, 0)));
    QVERIFY(metadata.isStream());
    QCOMPARE(*metadata.getStream()->getContent(), QByteArray("<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"></x:xmpmeta>"));

    const pdf::PDFObject& contents = document.getObject(pdf::PDFObject::createReference(pdf::PDFObjectReference(5, 0)));
    QVERIFY(contents.isStream());
    QCOMPARE(*contents.getStream()->getContent(), QByteArray("0 0 m 100 100 l S"));
}

void LexicalAnalyzerTest::test_header_regexp()
{
    std::regex regex(pdf::PDF_FILE_HEADER_REGEXP);

    for (const char* string : { "%PDF-1.4", "   %PDF-1.4abs", "%PDF-1.4", "%test %PDF %PDF-1.4", "%!PS-Adobe-3.0 PDF-1.4"})
    {
        std::cmatch cmatch;
        const bool matched = std::regex_search(string, string + strlen(string), cmatch, regex);
        QVERIFY(matched);

        if (matched)
        {
            QVERIFY(cmatch.size() == 3);
            QVERIFY(cmatch[1].matched || cmatch[2].matched);
        }
    }
}

void LexicalAnalyzerTest::test_page_ranges()
{
    auto parse = [](const QString& text, bool* isValid)
    {
        QString errorMessage;
        const std::vector<pdf::PDFInteger> pages = pdf::PDFClosedIntervalSet::parse(1, 5, text, &errorMessage).unfold();
        *isValid = errorMessage.isEmpty();
        return pages;
    };

    bool isValid = false;
    QCOMPARE(parse("-", &isValid), (std::vector<pdf::PDFInteger>{ 1, 2, 3, 4, 5 }));
    QVERIFY(isValid);
    QCOMPARE(parse("1, 4-", &isValid), (std::vector<pdf::PDFInteger>{ 1, 4, 5 }));
    QVERIFY(isValid);
    QCOMPARE(parse("-2,5", &isValid), (std::vector<pdf::PDFInteger>{ 1, 2, 5 }));
    QVERIFY(isValid);

    // Pages, which are not in the document
    for (const char* text : { "0", "6", "1-6", "0-2", "6-", "-6", "2-99999999999", "3,99999999999", "4-2", "x" })
    {
        QVERIFY2(parse(text, &isValid).empty(), text);
        QVERIFY2(!isValid, text);
    }
}

void LexicalAnalyzerTest::test_flat_map()
{
    using Map = pdf::PDFFlatMap<int, 2>;

    struct Item
    {
        int order;
        int number;
        bool erase;

        bool operator<(const Item& other) const { return order < other.order; }
    };

    for (int count = 1; count < 5; ++count)
    {
        std::vector<Item> items;
        items.reserve(2 * count);

        int order = 0;
        for (int i = 0; i < count; ++i)
        {
            items.emplace_back(Item{order++, i, false});
            items.emplace_back(Item{order++, i, true});
        }

        do
        {
            std::set<int> testSet;
            Map testFlatMap;

            for (const Item& item : items)
            {
                if (!item.erase)
                {
                    testSet.insert(item.number);
                    testFlatMap.insert(item.number);
                }
                else
                {
                    testSet.erase(item.number);
                    testFlatMap.erase(item.number);
                }

                QCOMPARE(testSet.size(), testFlatMap.size());
                QCOMPARE(testSet.empty(), testFlatMap.empty());

                for (const int testInteger : testSet)
                {
                    QVERIFY(testFlatMap.search(testInteger));
                }
            }

        } while (std::next_permutation(items.begin(), items.end()));
    }
}

void LexicalAnalyzerTest::test_lzw_filter()
{
    // This example is from PDF 1.7 Reference
    QByteArray byteArray = QByteArray::fromHex("800B6050220C0C8501");
    pdf::PDFLzwDecodeFilter filter;
    QByteArray decoded = filter.apply(byteArray, [](const pdf::PDFObject& object) -> const pdf::PDFObject& { return object; }, pdf::PDFObject(), nullptr);
    QByteArray valid = "-----A---B";

    QCOMPARE(decoded, valid);
}

void LexicalAnalyzerTest::test_flate_filter_truncated()
{
    QByteArray valid = "Sample text, which is compressed by flate method, and then truncated.";
    QByteArray compressed = pdf::PDFFlateDecodeFilter::compress(valid);

    // Truncate the Adler-32 checksum (last 4 bytes of the zlib stream). Some
    // producers write streams without the checksum, we must tolerate this.
    QByteArray truncated = compressed.left(compressed.size() - 4);

    pdf::PDFFlateDecodeFilter filter;
    auto objectFetcher = [](const pdf::PDFObject& object) -> const pdf::PDFObject& { return object; };

    QByteArray decodedComplete = filter.apply(compressed, objectFetcher, pdf::PDFObject(), nullptr);
    QCOMPARE(decodedComplete, valid);

    QByteArray decodedTruncated = filter.apply(truncated, objectFetcher, pdf::PDFObject(), nullptr);
    QCOMPARE(decodedTruncated, valid);
}

void LexicalAnalyzerTest::test_optimizer_recompresses_only_flate_streams()
{
    // Optimizer recompresses streams, whose data are compressed by flate. Damaged data
    // and data of streams, whose first filter is not flate, are kept as they are (the
    // optimization terminated the application, because an exception was thrown).
    QByteArray content;
    for (int i = 0; i < 2000; ++i)
    {
        content += "q " + QByteArray::number(i % 97) + " 0 0 1 0 0 cm 0 0 m 10 10 l S Q\n";
    }

    // qCompress has a size prefix before the zlib data, the lowest level is used
    const QByteArray weaklyCompressed = qCompress(content, 1).mid(4);
    const QByteArray damaged = QByteArray("this is not a zlib stream at all ") + weaklyCompressed.mid(20);
    const QByteArray hexCompressed = weaklyCompressed.toHex() + ">";

    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 200, 200));

    auto addStream = [&builder](const QByteArray& data, pdf::PDFObject filter)
    {
        pdf::PDFDictionaryBuilder dictionary;
        dictionary.addEntry(pdf::PDFInplaceOrMemoryString("Length"), pdf::PDFObject::createInteger(data.size()));
        dictionary.addEntry(pdf::PDFInplaceOrMemoryString("Filter"), std::move(filter));
        return builder.addObject(pdf::PDFObject::createStream(pdf::PDFStream(std::move(dictionary), QByteArray(data))));
    };

    pdf::PDFArrayBuilder hexAndFlate;
    hexAndFlate.appendItem(pdf::PDFObject::createName("ASCIIHexDecode"));
    hexAndFlate.appendItem(pdf::PDFObject::createName("FlateDecode"));

    const pdf::PDFObjectReference flateReference = addStream(weaklyCompressed, pdf::PDFObject::createName("FlateDecode"));
    const pdf::PDFObjectReference damagedReference = addStream(damaged, pdf::PDFObject::createName("FlateDecode"));
    const pdf::PDFObjectReference hexReference = addStream(hexCompressed, pdf::PDFObject::createArray(std::move(hexAndFlate)));
    pdf::PDFDocument document = builder.build();

    pdf::PDFOptimizer optimizer(pdf::PDFOptimizer::RecompressFlateStreams, nullptr);
    optimizer.setDocument(&document);
    optimizer.optimize();
    pdf::PDFDocument optimizedDocument = optimizer.takeOptimizedDocument();

    auto getStream = [&optimizedDocument](pdf::PDFObjectReference reference)
    {
        const pdf::PDFObject& object = optimizedDocument.getObjectByReference(reference);
        return object.isStream() ? object.getStream() : nullptr;
    };

    const pdf::PDFStream* flateStream = getStream(flateReference);
    QVERIFY(flateStream);
    QVERIFY(flateStream->getContent()->size() < weaklyCompressed.size());
    QCOMPARE(optimizedDocument.getDecodedStream(flateStream), content);
    QCOMPARE(pdf::PDFDocumentDataLoaderDecorator(&optimizedDocument).readIntegerFromDictionary(flateStream->getDictionary(), "Length", 0), flateStream->getContent()->size());

    const pdf::PDFStream* damagedStream = getStream(damagedReference);
    QVERIFY(damagedStream);
    QCOMPARE(*damagedStream->getContent(), damaged);

    const pdf::PDFStream* hexStream = getStream(hexReference);
    QVERIFY(hexStream);
    QCOMPARE(*hexStream->getContent(), hexCompressed);
    QCOMPARE(optimizedDocument.getDecodedStream(hexStream), content);
}

void LexicalAnalyzerTest::test_flate_filter_sizes()
{
    // Data are decompressed directly into the result, which grows, when it is too
    // small. Test empty data, data smaller than the first buffer, data with a low
    // and with a very high compression ratio (the buffer grows many times).
    std::vector<QByteArray> inputs;
    inputs.push_back(QByteArray());
    inputs.push_back(QByteArray("q 1 0 0 1 0 0 cm Q"));
    inputs.push_back(QByteArray(4096, 'a'));
    inputs.push_back(QByteArray(4097, 'a'));
    inputs.push_back(QByteArray(10 * 1024 * 1024, '\0'));

    QByteArray random;
    quint32 state = 12345;
    for (int i = 0; i < 300000; ++i)
    {
        state = state * 1664525u + 1013904223u;
        random.push_back(char(state >> 24));
    }
    inputs.push_back(random);

    QByteArray content;
    for (int i = 0; i < 200000; ++i)
    {
        content += QByteArray::number(i * 0.25) + " " + QByteArray::number(i) + " m 10.5 20.25 l S\n";
    }
    inputs.push_back(content);

    pdf::PDFFlateDecodeFilter filter;
    auto objectFetcher = [](const pdf::PDFObject& object) -> const pdf::PDFObject& { return object; };

    for (const QByteArray& input : inputs)
    {
        const QByteArray compressed = pdf::PDFFlateDecodeFilter::compress(input);
        const QByteArray uncompressed = filter.apply(compressed, objectFetcher, pdf::PDFObject(), nullptr);
        QCOMPARE(uncompressed.size(), input.size());
        QVERIFY(uncompressed == input);

        // Not much more memory is held, than is needed
        QVERIFY(uncompressed.capacity() <= input.size() + input.size() / 4 + 4096);
    }

    // Garbage is an error
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException, filter.apply(QByteArray("This is not a flate stream."), objectFetcher, pdf::PDFObject(), nullptr));
}

void LexicalAnalyzerTest::test_token_values()
{
    using Token = pdf::PDFLexicalAnalyzer::Token;
    using Type = pdf::PDFLexicalAnalyzer::TokenType;

    // No value
    pdf::PDFLexicalTokenData empty;
    QVERIFY(!empty.isValid());
    QCOMPARE(empty.typeId(), int(QMetaType::UnknownType));
    QCOMPARE(empty.toLongLong(), qint64(0));
    QCOMPARE(empty.toDouble(), 0.0);
    QVERIFY(!empty.toBool());
    QVERIFY(empty.toByteArray().isEmpty());
    QVERIFY(empty.toString().isEmpty());
    QVERIFY(empty == pdf::PDFLexicalTokenData());

    // Boolean
    pdf::PDFLexicalTokenData boolean(true);
    QVERIFY(boolean.isValid());
    QCOMPARE(boolean.typeId(), int(QMetaType::Bool));
    QVERIFY(boolean.toBool());
    QVERIFY(boolean.value<bool>());
    QCOMPARE(boolean.toLongLong(), qint64(1));
    QCOMPARE(boolean.toString(), QString("true"));
    QVERIFY(boolean == pdf::PDFLexicalTokenData(true));
    QVERIFY(boolean != pdf::PDFLexicalTokenData(false));
    QVERIFY(boolean != pdf::PDFLexicalTokenData(1));

    // Integer (of any integral type)
    pdf::PDFLexicalTokenData integer(pdf::PDFInteger(-123456789012345));
    QCOMPARE(integer.typeId(), int(QMetaType::LongLong));
    QCOMPARE(integer.toLongLong(), qint64(-123456789012345));
    QCOMPARE(integer.value<pdf::PDFInteger>(), pdf::PDFInteger(-123456789012345));
    QCOMPARE(integer.value<pdf::PDFReal>(), -123456789012345.0);
    QCOMPARE(integer.toDouble(), -123456789012345.0);
    QVERIFY(integer.toBool());
    QCOMPARE(integer.toString(), QString("-123456789012345"));
    QCOMPARE(pdf::PDFLexicalTokenData(3).toInt(), 3);
    QCOMPARE(pdf::PDFLexicalTokenData(size_t(7)).toInt(), 7);
    QVERIFY(pdf::PDFLexicalTokenData(3) == pdf::PDFLexicalTokenData(qint64(3)));
    QVERIFY(pdf::PDFLexicalTokenData(3) != pdf::PDFLexicalTokenData(4));
    QVERIFY(pdf::PDFLexicalTokenData(3) != pdf::PDFLexicalTokenData(3.0));
    QVERIFY(!pdf::PDFLexicalTokenData(0).toBool());

    // Real number
    pdf::PDFLexicalTokenData real(2.5);
    QCOMPARE(real.typeId(), int(QMetaType::Double));
    QCOMPARE(real.toDouble(), 2.5);
    QCOMPARE(real.value<pdf::PDFReal>(), 2.5);
    QCOMPARE(real.toLongLong(), qint64(3));
    QVERIFY(real.toBool());
    QCOMPARE(real.toString(), QString("2.5"));
    QVERIFY(real == pdf::PDFLexicalTokenData(2.5));
    QVERIFY(real != pdf::PDFLexicalTokenData(2.25));
    QVERIFY(real.toByteArray().isEmpty());

    // Byte array
    pdf::PDFLexicalTokenData byteArray(QByteArray("Name"));
    QCOMPARE(byteArray.typeId(), int(QMetaType::QByteArray));
    QCOMPARE(byteArray.toByteArray(), QByteArray("Name"));
    QCOMPARE(byteArray.getByteArray(), QByteArray("Name"));
    QCOMPARE(byteArray.value<QByteArray>(), QByteArray("Name"));
    QCOMPARE(byteArray.toString(), QString("Name"));
    QCOMPARE(byteArray.toLongLong(), qint64(0));
    QVERIFY(byteArray == pdf::PDFLexicalTokenData(QByteArray("Name")));
    QVERIFY(byteArray != pdf::PDFLexicalTokenData(QByteArray("Other")));
    QVERIFY(byteArray != empty);
    QVERIFY(pdf::PDFLexicalTokenData(QByteArray()).isValid());

    // Copy and assignment
    pdf::PDFLexicalTokenData copy = byteArray;
    QVERIFY(copy == byteArray);
    copy = real;
    QVERIFY(copy == real);
    QVERIFY(copy.toByteArray().isEmpty());
    copy = QByteArray("Assigned");
    QCOMPARE(copy.toByteArray(), QByteArray("Assigned"));

    // Tokens
    QVERIFY(Token(Type::Integer, 5) == Token(Type::Integer, 5));
    QVERIFY(!(Token(Type::Integer, 5) == Token(Type::Real, 5)));
    QVERIFY(!(Token(Type::Integer, 5) == Token(Type::Integer, 6)));
    QVERIFY(Token(Type::Name, QByteArray("A")) == Token(Type::Name, QByteArray("A")));
    QVERIFY(!(Token(Type::Name, QByteArray("A")) == Token(Type::Command, QByteArray("A"))));
    QVERIFY(Token(Type::Null) == Token(Type::Null));
}

void LexicalAnalyzerTest::test_commands_reference_input()
{
    using Type = pdf::PDFLexicalAnalyzer::TokenType;

    const QByteArray content("/Name 1.5 re (text) BT true unknownCommand");

    for (const bool isReferencingInput : { false, true })
    {
        pdf::PDFLexicalAnalyzer analyzer(content.constBegin(), content.constEnd());
        if (isReferencingInput)
        {
            analyzer.setCommandsReferenceInput();
        }

        std::vector<pdf::PDFLexicalAnalyzer::Token> tokens;
        while (!analyzer.isAtEnd())
        {
            tokens.push_back(analyzer.fetch());
        }

        QCOMPARE(tokens.size(), size_t(7));
        QCOMPARE(tokens[0].type, Type::Name);
        QCOMPARE(tokens[0].data.toByteArray(), QByteArray("Name"));
        QCOMPARE(tokens[1].type, Type::Real);
        QCOMPARE(tokens[2].type, Type::Command);
        QCOMPARE(tokens[2].data.toByteArray(), QByteArray("re"));
        QCOMPARE(tokens[3].type, Type::String);
        QCOMPARE(tokens[3].data.toByteArray(), QByteArray("text"));
        QCOMPARE(tokens[4].type, Type::Command);
        QCOMPARE(tokens[4].data.toByteArray(), QByteArray("BT"));
        QCOMPARE(tokens[5].type, Type::Boolean);
        QCOMPARE(tokens[6].type, Type::Command);
        QCOMPARE(tokens[6].data.toByteArray(), QByteArray("unknownCommand"));

        // Commands refer to the content only, when it is requested; names and strings own their data
        const char* commandData = tokens[2].data.getByteArray().constData();
        const bool isInContent = commandData >= content.constBegin() && commandData < content.constEnd();
        QCOMPARE(isInContent, isReferencingInput);

        for (const size_t index : { size_t(0), size_t(3) })
        {
            const char* data = tokens[index].data.getByteArray().constData();
            QVERIFY(data < content.constBegin() || data >= content.constEnd());
        }
    }
}

void LexicalAnalyzerTest::test_sampled_function()
{
    {
        // Positions in stream: f(0, 0) =    0  =   0   = 0.00
        //                      f(1, 0) = \377  = 255   = 1.00
        //                      f(0, 1) = \200  = 128   = 0.50
        //                      f(1, 1) = \300  = 192   = 0.75

        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 0 1 ] "
                            "     /Range [ 0 1 ] "
                            "     /Size [ 2 2 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 4 "
                            " >> "
                            " stream\n\000\377\200\300 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(function);

        auto apply = [&function](pdf::PDFReal x, pdf::PDFReal y) -> pdf::PDFReal
        {
            pdf::PDFReal values[2] = {x, y};
            pdf::PDFReal output = -1.0;
            function->apply(values, values + std::size(values), &output, &output + 1);
            return output;
        };

        auto bilinear = [](pdf::PDFReal x, pdf::PDFReal y)
        {
            // See https://en.wikipedia.org/wiki/Bilinear_interpolation - formulas are taken from here.
            // We are interpolating on unit square.
            const pdf::PDFReal f00 = 0.00;
            const pdf::PDFReal f10 = 1.00;
            const pdf::PDFReal f01 = 0.50;
            const pdf::PDFReal f11 = 0.75;

            const pdf::PDFReal a00 = f00;
            const pdf::PDFReal a10 = f10 - f00;
            const pdf::PDFReal a01 = f01 - f00;
            const pdf::PDFReal a11 = f11 + f00 - f10 - f01;

            return a00 + a10 * x + a01 * y + a11 * x * y;
        };

        auto compare = [](pdf::PDFReal x, pdf::PDFReal y)
        {
            // We are using 8 bits, so we need 2-digit accuracy
            return std::abs(x - y) < 0.01;
        };

        QVERIFY(compare(apply(0.0, 0.0), 0.00));
        QVERIFY(compare(apply(1.0, 0.0), 1.00));
        QVERIFY(compare(apply(0.0, 1.0), 0.50));
        QVERIFY(compare(apply(1.0, 1.0), 0.75));

        for (pdf::PDFReal x = 0.0; x <= 1.0; x += 0.01)
        {
            for (pdf::PDFReal y = 0.0; y <= 1.0; y += 0.01)
            {
                const pdf::PDFReal actual = apply(x, y);
                const pdf::PDFReal expected = bilinear(x, y);
                QVERIFY(compare(actual, expected));
            }
        }
    }

    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 ] "
                            "     /Range [ 0 1 ] "
                            "     /Size [ 2 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 2 "
                            " >> "
                            " stream\n\377\000 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        auto apply = [&function](pdf::PDFReal x) -> pdf::PDFReal
        {
            pdf::PDFReal output = -1.0;
            function->apply(&x, &x + 1, &output, &output + 1);
            return output;
        };

        auto compare = [&apply](pdf::PDFReal x)
        {
            const pdf::PDFReal actual = apply(x);
            const pdf::PDFReal expected = 1.0 - x;
            return qFuzzyCompare(actual, expected);
        };

        for (pdf::PDFReal x = 0.0; x <= 1.0; x += 0.01)
        {
            QVERIFY(compare(x));
        }

        QVERIFY(qFuzzyCompare(apply(-1.0), 1.0));
        QVERIFY(qFuzzyCompare(apply(2.0), 0.0));
    }

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 0 1 ] "
                            "     /Range [ 0 1 ] "
                            "     /Size [ 2 2 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 2 "
                            " >> "
                            " stream\n\000\377 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 0 1 ] "
                            "     /Range [ 0 1 ] "
                            "     /Size [ 2 2 ] "
                            "     /BitsPerSample -5 "
                            "     /Order 1 "
                            "     /Length 4 "
                            " >> "
                            " stream\n\000\377\200\300 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 0 ] "
                            "     /Range [ 0 1 ] "
                            "     /Size [ 2 2 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 4 "
                            " >> "
                            " stream\n\000\377\200\300 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 0 1 ] "
                            "     /Range [ 0 ] "
                            "     /Size [ 2 2 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 4 "
                            " >> "
                            " stream\n\000\377\200\300 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 0 1 ] "
                            "     /Range [ 0 1 ] "
                            "     /Size [ 2 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 4 "
                            " >> "
                            " stream\n\000\377\200\300 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 0 1 ] "
                            "     /Range [ 0 1 ] "
                            "     /Size [ 2 2 ] "
                            "     /Encode [ 1 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 4 "
                            " >> "
                            " stream\n\000\377\200\300 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 0 1 ] "
                            "     /Range [ 0 1 ] "
                            "     /Decode [ 1 ] "
                            "     /Size [ 2 2 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 4 "
                            " >> "
                            " stream\n\000\377\200\300 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Domain [ 0 1 0 1 ] "
                            "     /Size [ 2 2 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 4 "
                            " >> "
                            " stream\n\000\377\200\300 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        const char data[] = " << "
                            "     /FunctionType 0 "
                            "     /Range [ 0 1 ] "
                            "     /Size [ 2 2 ] "
                            "     /BitsPerSample 8 "
                            "     /Order 1 "
                            "     /Length 4 "
                            " >> "
                            " stream\n\000\377\200\300 endstream ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, data + std::size(data), nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });
}

void LexicalAnalyzerTest::test_exponential_function()
{
    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ 0 2 ] "
                          "     /Range [ 0 2 ] "
                          "     /N 1.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(function);
        for (double value = -1.0; value <= 3.0; value += 0.01)
        {
            const double expected = qBound(0.0, value, 2.0);

            double actual = 0.0;
            QVERIFY(function->apply(&value, &value + 1, &actual, &actual + 1));
            QVERIFY(qFuzzyCompare(expected, actual));
        }
    }

    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ 0 2 ] "
                          "     /Range [ 0 4 ] "
                          "     /N 2.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(function);
        for (double value = -1.0; value <= 3.0; value += 0.01)
        {
            const double expected = std::pow(qBound(0.0, value, 2.0), 2.0);

            double actual = 0.0;
            QVERIFY(function->apply(&value, &value + 1, &actual, &actual + 1));
            QVERIFY(qFuzzyCompare(expected, actual));
        }
    }

    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ 0 2 ] "
                          "     /Range [ -4 4 ] "
                          "     /C0 [ 1.0 ] "
                          "     /C1 [ 0.0 ] "
                          "     /N 2.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(function);
        for (double value = -1.0; value <= 3.0; value += 0.01)
        {
            const double expected = qBound(-4.0, 1.0 - std::pow(qBound(0.0, value, 2.0), 2.0), 4.0);

            double actual = 0.0;
            QVERIFY(function->apply(&value, &value + 1, &actual, &actual + 1));
            QVERIFY(qFuzzyCompare(expected, actual));
        }
    }

    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ 0 2 ] "
                          "     /Range [ 0 4 -4 4 ] "
                          "     /C0 [ 0.0 1.0 ] "
                          "     /C1 [ 1.0 0.0 ] "
                          "     /N 2.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(function);
        for (double value = -1.0; value <= 3.0; value += 0.01)
        {
            const double expected1 = std::pow(qBound(0.0, value, 2.0), 2.0);
            const double expected2 = qBound(-4.0, 1.0 - std::pow(qBound(0.0, value, 2.0), 2.0), 4.0);

            double actual[2] = { };
            QVERIFY(function->apply(&value, &value + 1, actual, actual + std::size(actual)));
            QVERIFY(qFuzzyCompare(expected1, actual[0]));
            QVERIFY(qFuzzyCompare(expected2, actual[1]));
        }
    }

    // Test invalid inputs
    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ 0 ] "
                          "     /Range [ 0 2 ] "
                          "     /N 1.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ -1 2 ] "
                          "     /N -1.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ 0 2 ] "
                          "     /N -1.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ -1 2 ] "
                          "     /N 3.4 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ 0 2 2 0] "
                          "     /Range [ 0 4 -4 4 ] "
                          "     /C0 [ 0.0 1.0 ] "
                          "     /C1 [ 1.0 0.0 ] "
                          "     /N 2.0 "
                                      " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ 0 2 ] "
                          "     /C0 [ 0.0 1.0 3.0 ] "
                          "     /C1 [ 1.0 0.0 ] "
                          "     /N 2.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain [ 0 2 ] "
                          "     /C0 [ 0.0 ] "
                          "     /C1 [ 1.0 0.0 ] "
                          "     /N 2.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 2 "
                          "     /Domain /Something "
                          "     /C0 [ 0.0 ] "
                          "     /C1 [ 1.0 0.0 ] "
                          "     /N 2.0 "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });
}

void LexicalAnalyzerTest::test_stitching_function()
{
    {
        QByteArray data = " << "
                          "     /FunctionType 3 "
                          "     /Domain [ 0 1 ] "
                          "     /Bounds [ 0.5 ] "
                          "     /Encode [ 0 0.5 0.5 1.0 ] "
                          "     /Functions [ /Identity << /FunctionType 2 /Domain [ 0.5 1.0 ] /N 2.0 >> ] "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(function);
        for (double value = -1.0; value <= 3.0; value += 0.01)
        {
            const double clampedValue = qBound(0.0, value, 1.0);
            const double expected = clampedValue < 0.5 ? clampedValue : clampedValue * clampedValue;

            double actual = 0.0;
            QVERIFY(function->apply(&value, &value + 1, &actual, &actual + 1));
            QVERIFY(qFuzzyCompare(expected, actual));
        }
    }

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 3 "
                          "     /Domain [ 0 1 ] "
                          "     /Bounds [ 0.5 ] "
                          "     /Encode [ 0 0.5 0.5 ] "
                          "     /Functions [ /Identity << /FunctionType 2 /Domain [ 0.5 1.0 ] /N 2.0 >> ] "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 3 "
                          "     /Domain [ 0 ] "
                          "     /Bounds [ 0.5 ] "
                          "     /Encode [ 0 0.5 0.5 1.0 ] "
                          "     /Functions [ /Identity << /FunctionType 2 /Domain [ 0.5 1.0 ] /N 2.0 >> ] "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 3 "
                          "     /Domain [ 0 1 ] "
                          "     /Bounds [ 0.5 0.5 ] "
                          "     /Encode [ 0 0.5 0.5 1.0 ] "
                          "     /Functions [ /Identity << /FunctionType 2 /Domain [ 0.5 1.0 ] /N 2.0 >> ] "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 3 "
                          "     /Domain [ 0 1 ] "
                          "     /Encode [ 0 0.5 0.5 1.0 ] "
                          "     /Functions [ /Identity << /FunctionType 2 /Domain [ 0.5 1.0 ] /N 2.0 >> ] "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
    });

    QVERIFY_THROWS_EXCEPTION(pdf::PDFException,
    {
        QByteArray data = " << "
                          "     /FunctionType 3 "
                          "     /Domain [ 0 1 ] "
                          "     /Bounds [ 0.5 ] "
                          "     /Functions [ /Identity << /FunctionType 2 /Domain [ 0.5 1.0 ] /N 2.0 >> ] "
                          " >> ";

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::None);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(!function);
                });
}

void LexicalAnalyzerTest::test_postscript_function()
{
    auto makeStream = [](pdf::PDFReal xMin, pdf::PDFReal xMax, pdf::PDFReal yMin, pdf::PDFReal yMax, const char* stream) -> QByteArray
    {
        QByteArray result;
        QDataStream dataStream(&result, QIODevice::WriteOnly);

        QByteArray dictionaryData = (QString(" << /FunctionType 4 ") +
                                    QString(" /Domain [ %1 %2 ] ").arg(xMin).arg(xMax) +
                                    QString(" /Range [ %1 %2 ] ").arg(yMin).arg(yMax) +
                                    QString(" /Length %1 ").arg(std::strlen(stream)) +
                                    QString(">> stream\n")).toLocal8Bit();
        QByteArray remainder = " endstream";

        dataStream.writeRawData(dictionaryData.constBegin(), dictionaryData.size());
        dataStream.writeRawData(stream, int(std::strlen(stream)));
        dataStream.writeRawData(remainder, remainder.size());
        return result;
    };

    auto test01 = [&](const char* program, auto verifyFunction)
    {
        QByteArray data = makeStream(0, 1, 0, 1, program);

        pdf::PDFDocument document;
        pdf::PDFParser parser(data, nullptr, pdf::PDFParser::AllowStreams);
        pdf::PDFFunctionPtr function = pdf::PDFFunction::createFunction(&document, parser.getObject());

        QVERIFY(function);
        for (double value = -1.0; value <= 3.0; value += 0.01)
        {
            const double clampedValue = qBound(0.0, value, 1.0);
            const double expected = verifyFunction(clampedValue);

            double actual = 0.0;
            pdf::PDFFunction::FunctionResult functionResult = function->apply(&value, &value + 1, &actual, &actual + 1);

            if (!functionResult)
            {
                qInfo() << qPrintable(QString("Program: %1").arg(QString::fromLatin1(program)));
                qInfo() << qPrintable(QString("Program execution failed: %1").arg(functionResult.errorMessage));
                QVERIFY(false);
            }
            else
            {
                bool isSame = std::abs(expected - actual) < 1e-10;
                if (!isSame)
                {
                    qInfo() << qPrintable(QString("Program: %1").arg(QString::fromLatin1(program)));
                    qInfo() << qPrintable(QString("    Expected: %1, Actual: %2, input value was: %3").arg(expected).arg(actual).arg(value));
                }

                QVERIFY(isSame);
            }
        }
    };

    test01("dup mul", [](double x) { return x * x; });
    test01("1.0 exch sub", [](double x) { return 1.0 - x; });
    test01("dup add", [](double x) { return qBound(0.0, x + x, 1.0); });
    test01("dup 1.0 add div", [](double x) { return x / (1.0 + x); });
    test01("100.0 mul cvi 10 idiv cvr 10.0 div", [](double x) { return static_cast<double>(static_cast<int>(x * 100.0) / 10) / 10.0; });
    test01("100.0 mul cvi 2 mod cvr 0.5 mul", [](double x) { return (static_cast<int>(x * 100.0) % 2) * 0.5; });
    test01("neg 1.0 exch add", [](double x) { return 1.0 - x; });
    test01("neg 0.5 add abs", [](double x) { return std::abs(0.5 - x); });
    test01("10.0 mul ceiling 10.0 div", [](double x) { return std::ceil(10.0 * x) / 10.0; });
    test01("10.0 mul floor 10.0 div", [](double x) { return std::floor(10.0 * x) / 10.0; });
    test01("10.0 mul round 10.0 div", [](double x) { return std::round(10.0 * x) / 10.0; });
    test01("10.0 mul truncate 10.0 div", [](double x) { return std::trunc(10.0 * x) / 10.0; });
    test01("sqrt", [](double x) { return std::sqrt(x); });
    test01("360.0 mul sin 2 div 0.5 add", [](double x) { return std::sin(qDegreesToRadians(360.0 * x)) / 2.0 + 0.5; });
    test01("360.0 mul cos 2 div 0.5 add", [](double x) { return std::cos(qDegreesToRadians(360.0 * x)) / 2.0 + 0.5; });
    test01("0.2 atan 360.0 div", [](double x) { return qBound(0.0, qRadiansToDegrees(qAtan2(x, 0.2)) / 360.0, 1.0); });
    test01("0.5 exp", [](double x) { return std::sqrt(x); });
    test01("2 exp", [](double x) { return x * x; });
    test01("1 add ln", [](double x) { return std::log(1 + x); });
    test01("1 add log", [](double x) { return std::log10(1 + x); });
    test01("dup 0.5 gt { 1.0 exch sub } if", [](double x) { return (x > 0.5) ? (1.0 - x) : x; });
    test01("dup 0.5 gt { 1.0 exch sub } { 2.0 mul } ifelse", [](double x) { return (x > 0.5) ? (1.0 - x) : (2.0 * x); });
    test01("0.0 eq { 1.0 } { 0.0 } ifelse", [](double x) { return (x == 0.0) ? 1.0 : 0.0; });
    test01("0.0 ne { 1.0 } { 0.0 } ifelse", [](double x) { return (x != 0.0) ? 1.0 : 0.0; });
    test01("0.5 ge { 1.0 } { 0.0 } ifelse", [](double x) { return (x >= 0.5) ? 1.0 : 0.0; });
    test01("0.5 gt { 1.0 } { 0.0 } ifelse", [](double x) { return (x > 0.5) ? 1.0 : 0.0; });
    test01("0.5 le { 1.0 } { 0.0 } ifelse", [](double x) { return (x <= 0.5) ? 1.0 : 0.0; });
    test01("0.5 lt { 1.0 } { 0.0 } ifelse", [](double x) { return (x < 0.5) ? 1.0 : 0.0; });
    test01("dup 0.25 gt exch 0.75 lt and { 1.0 } { 0.0 } ifelse", [](double x) { return (x > 0.25 && x < 0.75) ? 1.0 : 0.0; });
    test01("dup 0.25 le exch 0.75 ge or { 1.0 } { 0.0 } ifelse", [](double x) { return !(x > 0.25 && x < 0.75) ? 1.0 : 0.0; });
    test01("pop true false xor { 1.0 } { 0.0 } ifelse", [](double) { return 1.0; });
    test01("pop true false xor not { 0.0 } { 1.0 } ifelse", [](double) { return 1.0; });
    test01("1 2 bitshift cvr div", [](double x) { return x / 4.0; });
    test01("16 -2 bitshift cvr div", [](double x) { return x / 4.0; });
    test01("pop 4 3 2 1   3 1 roll 2 eq { 3 eq { 1 eq { 4 eq { 1.0 } { 0.0 } ifelse } { 0.0 } ifelse } { 0.0 } ifelse } { 0.0 } ifelse", [](double) { return 1.0; }); // we should have 4 1 3 2
    test01("pop 4 3 2 1   3 -1 roll 3 eq { 1 eq { 2 eq { 4 eq { 1.0 } { 0.0 } ifelse } { 0.0 } ifelse } { 0.0 } ifelse } { 0.0 } ifelse", [](double) { return 1.0; }); // we should have 4 2 1 3
    test01("2.0 2 copy div 3 1 roll exp add", [](double x) { return qBound(0.0, 0.5 * x + std::pow(x, 2.0), 1.0); });
    test01("2.0 1 index exch div exch pop", [](double x) { return x / 2.0; });
}

void LexicalAnalyzerTest::test_jbig2_arithmetic_decoder()
{
    std::vector<uint8_t> compressed = { 0x84, 0xC7, 0x3B, 0xFC, 0xE1, 0xA1, 0x43, 0x04, 0x02, 0x20, 0x00, 0x00, 0x41, 0x0D, 0xBB, 0x86, 0xF4, 0x31, 0x7F, 0xFF, 0x88, 0xFF, 0x37, 0x47, 0x1A, 0xDB, 0x6A, 0xDF, 0xFF, 0xAC };
    std::vector<uint8_t> decompressed = { 0x00, 0x02, 0x00, 0x51, 0x00, 0x00, 0x00, 0xC0, 0x03, 0x52, 0x87, 0x2A, 0xAA, 0xAA, 0xAA, 0xAA, 0x82, 0xC0, 0x20, 0x00, 0xFC, 0xD7, 0x9E, 0xF6, 0xBF, 0x7F, 0xED, 0x90, 0x4F, 0x46, 0xA3, 0xBF };

    QByteArray input;
    input.append(reinterpret_cast<char*>(compressed.data()), static_cast<int>(compressed.size()));

    pdf::PDFBitReader reader(&input, 1);
    pdf::PDFJBIG2ArithmeticDecoder decoder(&reader);
    decoder.initialize();

    pdf::PDFJBIG2ArithmeticDecoderState state;
    state.reset(1);
    std::vector<uint8_t> decompressedByAD;
    decompressedByAD.reserve(decompressed.size());
/*
    for (size_t i = 0; i < decompressed.size() * 8; ++i)
    {
        uint32_t Qe = state.getQe(0);
        uint8_t MPS = state.getMPS(0);
        qDebug() << (i - 1) << ", Qe = " << qPrintable(QString("0x%1").arg(Qe, 8, 16, QChar(' '))) << ", MPS = " << MPS <<
                    ", A = " << qPrintable(QString("0x%1").arg(decoder.getRegisterA(), 8, 16, QChar(' '))) << ", CT = " << decoder.getRegisterCT() <<
                    ", C = " <<  qPrintable(QString("0x%1").arg(decoder.getRegisterC(), 8, 16, QChar(' '))) ;
        decoder.readBit(0, &state);
    }

    reader.seek(0);
    state.reset(1);
    decoder.initialize();*/

    for (size_t i = 0; i < decompressed.size(); ++i)
    {
        decompressedByAD.push_back(decoder.readByte(0, &state));
    }

    QVERIFY(decompressed == decompressedByAD);
}

void LexicalAnalyzerTest::scanWholeStream(const char* stream)
{
    pdf::PDFLexicalAnalyzer analyzer(stream, stream + strlen(stream));

    // Scan whole stream
    while (!analyzer.isAtEnd())
    {
        analyzer.fetch();
    }
}

void LexicalAnalyzerTest::testTokens(const char* stream, const std::vector<pdf::PDFLexicalAnalyzer::Token>& tokens)
{
    pdf::PDFLexicalAnalyzer analyzer(stream, stream + strlen(stream));

    std::vector<pdf::PDFLexicalAnalyzer::Token> scanned;
    scanned.reserve(tokens.size());

    // Scan whole stream
    while (!analyzer.isAtEnd())
    {
        scanned.emplace_back(analyzer.fetch());
    }

    QVERIFY(scanned.size() == tokens.size());

    for (size_t i = 0; i < scanned.size(); ++i)
    {
        const pdf::PDFLexicalAnalyzer::Token& scannedItem = scanned[i];
        const pdf::PDFLexicalAnalyzer::Token& tokenItem = tokens[i];

        if (scannedItem == tokenItem)
        {
            continue;
        }

        if (scannedItem.type == tokenItem.type && scannedItem.type == pdf::PDFLexicalAnalyzer::TokenType::Real)
        {
            if (qFuzzyCompare(scannedItem.data.toDouble(), tokenItem.data.toDouble()))
            {
                continue;
            }
        }

        // Now, compare scanned tokens
        QString actual = getStringFromTokens({ scannedItem });
        QString expected = getStringFromTokens({ tokenItem });
        QVERIFY2(scannedItem == tokenItem, qPrintable(QString("stream: %1, actual = %2, expected = %3").arg(QString(stream), actual, expected)));
    }
}

QString LexicalAnalyzerTest::getStringFromTokens(const std::vector<pdf::PDFLexicalAnalyzer::Token>& tokens)
{
    QStringList stringTokens;

    QMetaEnum metaEnum = QMetaEnum::fromType<pdf::PDFLexicalAnalyzer::TokenType>();
    Q_ASSERT(metaEnum.isValid());

    for (const pdf::PDFLexicalAnalyzer::Token& token : tokens)
    {
        QString tokenTypeAsString = metaEnum.valueToKey(static_cast<int>(token.type));

        if (!token.data.isValid())
        {
            stringTokens << tokenTypeAsString;
        }
        else if (token.data.typeId() == QMetaType::Double)
        {
            const double value = token.data.toDouble();
            stringTokens << QString("%1(%2)").arg(tokenTypeAsString, QString::number(value));
        }
        else
        {
            stringTokens << QString("%1(%2)").arg(tokenTypeAsString, token.data.toString());
        }
    }

    return QString("{ %1 }").arg(stringTokens.join(", "));
}

#ifdef PDF4QT_COMPILER_MSVC
#pragma warning(pop)
#endif

QTEST_APPLESS_MAIN(LexicalAnalyzerTest)

#include "tst_lexicalanalyzertest.moc"
