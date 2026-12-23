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


#include "pdfexpression.h"
#include "pdfutils.h"

#include <QLocale>

#include <cmath>
#include <numbers>

namespace pdf
{

/// Node of the syntax tree of an expression
struct PDFExpression::Node
{
    enum class Type
    {
        Number,
        Text,
        Variable,
        Unary,
        Binary,
        Function
    };

    Type type = Type::Number;
    PDFReal number = 0.0;
    QString text;                               ///< Text, name of the variable or of the function (lower case), operator
    std::vector<std::shared_ptr<const Node>> children;
};

/// Recursive descent parser of the expressions
class PDFExpressionParser
{
public:
    using Node = PDFExpression::Node;
    using NodePtr = std::shared_ptr<const Node>;

    explicit PDFExpressionParser(const QString& text) : m_text(text) { }

    NodePtr parse(QString& error);

private:
    enum class TokenType
    {
        End,
        Number,
        Text,
        Identifier,         ///< Plain name (variable, function or keyword)
        BracketName,        ///< Name in square brackets
        Operator,
        LeftParenthesis,
        RightParenthesis,
        Comma
    };

    struct Token
    {
        TokenType type = TokenType::End;
        QString text;
        PDFReal number = 0.0;
        qsizetype position = 0;
    };

    void tokenize();
    const Token& current() const { return m_tokens[m_index]; }
    bool isOperator(const char* op) const { return current().type == TokenType::Operator && current().text == QLatin1String(op); }
    bool isKeyword(const char* keyword) const { return current().type == TokenType::Identifier && current().text.compare(QLatin1String(keyword), Qt::CaseInsensitive) == 0; }

    /// Returns true, if the current token is the percent sign of a percentage (10%,
    /// [Waste]% + 5): no value follows it. A value after it makes it the remainder (10 % 4).
    bool isPercentSign() const;
    void fail(const QString& message, qsizetype position);

    NodePtr parseOr();
    NodePtr parseAnd();
    NodePtr parseComparison();
    NodePtr parseAdditive();
    NodePtr parseMultiplicative();
    NodePtr parseUnary();
    NodePtr parsePower();
    NodePtr parsePrimary();

    static NodePtr createBinary(const QString& op, NodePtr left, NodePtr right);
    static NodePtr createUnary(const QString& op, NodePtr operand);

    QString m_text;
    std::vector<Token> m_tokens;
    size_t m_index = 0;
    QString m_error;
};

/// Evaluation of the syntax tree
class PDFExpressionEvaluator
{
public:
    using Node = PDFExpression::Node;
    using Value = PDFExpression::Value;

    PDFExpressionEvaluator() = delete;

    static Value evaluate(const Node* node, const PDFExpression::VariableResolver& resolver);
    static void collectVariables(const Node* node, QStringList& variables);

private:
    static Value evaluateUnary(const Node* node, const PDFExpression::VariableResolver& resolver);
    static Value evaluateBinary(const Node* node, const PDFExpression::VariableResolver& resolver);
    static Value evaluateFunction(const Node* node, const PDFExpression::VariableResolver& resolver);
    static Value createNumberChecked(PDFReal value);
    static int compareValues(const Value& left, const Value& right, bool& comparable);
};

void PDFExpressionParser::fail(const QString& message, qsizetype position)
{
    if (m_error.isEmpty())
    {
        m_error = PDFTranslationContext::tr("%1 (at character %2)").arg(message).arg(position + 1);
    }
}

void PDFExpressionParser::tokenize()
{
    const qsizetype length = m_text.size();
    qsizetype i = 0;
    while (i < length && m_error.isEmpty())
    {
        const QChar character = m_text[i];
        if (character.isSpace())
        {
            ++i;
            continue;
        }

        Token token;
        token.position = i;

        if (character.isDigit() || (character == QChar('.') && i + 1 < length && m_text[i + 1].isDigit()))
        {
            qsizetype end = i;
            while (end < length && (m_text[end].isDigit() || m_text[end] == QChar('.')))
            {
                ++end;
            }
            if (end < length && (m_text[end] == QChar('e') || m_text[end] == QChar('E')))
            {
                qsizetype exponentEnd = end + 1;
                if (exponentEnd < length && (m_text[exponentEnd] == QChar('+') || m_text[exponentEnd] == QChar('-')))
                {
                    ++exponentEnd;
                }
                if (exponentEnd < length && m_text[exponentEnd].isDigit())
                {
                    while (exponentEnd < length && m_text[exponentEnd].isDigit())
                    {
                        ++exponentEnd;
                    }
                    end = exponentEnd;
                }
            }

            bool ok = false;
            token.type = TokenType::Number;
            token.number = m_text.mid(i, end - i).toDouble(&ok);
            if (!ok)
            {
                fail(PDFTranslationContext::tr("Invalid number '%1'").arg(m_text.mid(i, end - i)), i);
            }
            i = end;
        }
        else if (character == QChar('"') || character == QChar('\''))
        {
            // Quote inside of a text is written twice
            QString text;
            qsizetype j = i + 1;
            bool closed = false;
            while (j < length)
            {
                if (m_text[j] == character)
                {
                    if (j + 1 < length && m_text[j + 1] == character)
                    {
                        text += character;
                        j += 2;
                        continue;
                    }
                    closed = true;
                    break;
                }
                text += m_text[j++];
            }

            if (!closed)
            {
                fail(PDFTranslationContext::tr("Text is not closed by a quote"), i);
            }
            token.type = TokenType::Text;
            token.text = text;
            i = j + 1;
        }
        else if (character == QChar('['))
        {
            const qsizetype end = m_text.indexOf(QChar(']'), i + 1);
            if (end < 0)
            {
                fail(PDFTranslationContext::tr("Name is not closed by ']'"), i);
                break;
            }
            token.type = TokenType::BracketName;
            token.text = m_text.mid(i + 1, end - i - 1).trimmed();
            if (token.text.isEmpty())
            {
                fail(PDFTranslationContext::tr("Empty name in brackets"), i);
            }
            i = end + 1;
        }
        else if (character.isLetter() || character == QChar('_'))
        {
            qsizetype end = i;
            while (end < length && (m_text[end].isLetterOrNumber() || m_text[end] == QChar('_')))
            {
                ++end;
            }
            token.type = TokenType::Identifier;
            token.text = m_text.mid(i, end - i);
            i = end;
        }
        else if (character == QChar('('))
        {
            token.type = TokenType::LeftParenthesis;
            ++i;
        }
        else if (character == QChar(')'))
        {
            token.type = TokenType::RightParenthesis;
            ++i;
        }
        else if (character == QChar(',') || character == QChar(';'))
        {
            token.type = TokenType::Comma;
            ++i;
        }
        else
        {
            static const char* operators[] = { "<=", ">=", "<>", "!=", "==", "&&", "||", "+", "-", "*", "/", "%", "^", "&", "=", "<", ">", "!" };
            bool found = false;
            for (const char* op : operators)
            {
                const QLatin1String opText(op);
                if (QStringView(m_text).mid(i).startsWith(opText))
                {
                    token.type = TokenType::Operator;
                    token.text = opText;
                    i += opText.size();
                    found = true;
                    break;
                }
            }

            if (!found)
            {
                fail(PDFTranslationContext::tr("Unexpected character '%1'").arg(character), i);
                break;
            }
        }

        m_tokens.push_back(std::move(token));
    }

    Token end;
    end.type = TokenType::End;
    end.position = length;
    m_tokens.push_back(end);
}

PDFExpressionParser::NodePtr PDFExpressionParser::createBinary(const QString& op, NodePtr left, NodePtr right)
{
    auto node = std::make_shared<Node>();
    node->type = Node::Type::Binary;
    node->text = op;
    node->children = { std::move(left), std::move(right) };
    return node;
}

PDFExpressionParser::NodePtr PDFExpressionParser::createUnary(const QString& op, NodePtr operand)
{
    auto node = std::make_shared<Node>();
    node->type = Node::Type::Unary;
    node->text = op;
    node->children = { std::move(operand) };
    return node;
}

PDFExpressionParser::NodePtr PDFExpressionParser::parse(QString& error)
{
    tokenize();

    NodePtr root;
    if (m_error.isEmpty())
    {
        if (current().type == TokenType::End)
        {
            fail(PDFTranslationContext::tr("Formula is empty"), 0);
        }
        else
        {
            root = parseOr();
            if (m_error.isEmpty() && current().type != TokenType::End)
            {
                fail(PDFTranslationContext::tr("Unexpected '%1'").arg(m_text.mid(current().position, 1)), current().position);
            }
        }
    }

    error = m_error;
    return m_error.isEmpty() ? root : NodePtr();
}

PDFExpressionParser::NodePtr PDFExpressionParser::parseOr()
{
    NodePtr left = parseAnd();
    while (m_error.isEmpty() && (isOperator("||") || isKeyword("or")))
    {
        ++m_index;
        left = createBinary(QStringLiteral("or"), left, parseAnd());
    }
    return left;
}

PDFExpressionParser::NodePtr PDFExpressionParser::parseAnd()
{
    NodePtr left = parseComparison();
    while (m_error.isEmpty() && (isOperator("&&") || isKeyword("and")))
    {
        ++m_index;
        left = createBinary(QStringLiteral("and"), left, parseComparison());
    }
    return left;
}

PDFExpressionParser::NodePtr PDFExpressionParser::parseComparison()
{
    NodePtr left = parseAdditive();
    while (m_error.isEmpty() && current().type == TokenType::Operator)
    {
        QString op = current().text;
        if (op == QLatin1String("=="))
        {
            op = QStringLiteral("=");
        }
        else if (op == QLatin1String("!="))
        {
            op = QStringLiteral("<>");
        }

        if (op != QLatin1String("=") && op != QLatin1String("<>") && op != QLatin1String("<") &&
            op != QLatin1String("<=") && op != QLatin1String(">") && op != QLatin1String(">="))
        {
            break;
        }

        ++m_index;
        left = createBinary(op, left, parseAdditive());
    }
    return left;
}

PDFExpressionParser::NodePtr PDFExpressionParser::parseAdditive()
{
    NodePtr left = parseMultiplicative();
    while (m_error.isEmpty() && (isOperator("+") || isOperator("-") || isOperator("&")))
    {
        const QString op = current().text;
        ++m_index;
        left = createBinary(op, left, parseMultiplicative());
    }
    return left;
}

PDFExpressionParser::NodePtr PDFExpressionParser::parseMultiplicative()
{
    NodePtr left = parseUnary();
    while (m_error.isEmpty() && (isOperator("*") || isOperator("/") || isOperator("%")))
    {
        const QString op = current().text;
        ++m_index;
        left = createBinary(op, left, parseUnary());
    }
    return left;
}

PDFExpressionParser::NodePtr PDFExpressionParser::parseUnary()
{
    if (isOperator("-") || isOperator("+"))
    {
        const QString op = current().text;
        ++m_index;
        return createUnary(op, parseUnary());
    }

    if (isOperator("!") || isKeyword("not"))
    {
        ++m_index;
        return createUnary(QStringLiteral("not"), parseUnary());
    }

    return parsePower();
}

bool PDFExpressionParser::isPercentSign() const
{
    if (!isOperator("%") || m_index + 1 >= m_tokens.size())
    {
        return false;
    }

    const Token& next = m_tokens[m_index + 1];
    switch (next.type)
    {
        case TokenType::Number:
        case TokenType::Text:
        case TokenType::Identifier:
        case TokenType::BracketName:
        case TokenType::LeftParenthesis:
            return false;

        case TokenType::Operator:
            // 10% + 5 and 10% - 5 are percentages, 10 % !A is a remainder
            return next.text != QLatin1String("!");

        default:
            return true;
    }
}

PDFExpressionParser::NodePtr PDFExpressionParser::parsePower()
{
    NodePtr base = parsePrimary();

    // Length * 10% + 5: the percent sign divides its value by one hundred
    while (m_error.isEmpty() && isPercentSign())
    {
        ++m_index;
        base = createUnary(QStringLiteral("%"), base);
    }
    if (m_error.isEmpty() && isOperator("^"))
    {
        ++m_index;
        // Right associative, 2^3^2 = 2^9; -2^2 = -4
        return createBinary(QStringLiteral("^"), base, parseUnary());
    }
    return base;
}

PDFExpressionParser::NodePtr PDFExpressionParser::parsePrimary()
{
    if (!m_error.isEmpty())
    {
        return NodePtr();
    }

    const Token token = current();
    switch (token.type)
    {
        case TokenType::Number:
        {
            ++m_index;
            auto node = std::make_shared<Node>();
            node->type = Node::Type::Number;
            node->number = token.number;
            return node;
        }

        case TokenType::Text:
        {
            ++m_index;
            auto node = std::make_shared<Node>();
            node->type = Node::Type::Text;
            node->text = token.text;
            return node;
        }

        case TokenType::BracketName:
        {
            ++m_index;
            auto node = std::make_shared<Node>();
            node->type = Node::Type::Variable;
            node->text = token.text;
            return node;
        }

        case TokenType::Identifier:
        {
            ++m_index;
            if (current().type == TokenType::LeftParenthesis)
            {
                ++m_index;
                auto node = std::make_shared<Node>();
                node->type = Node::Type::Function;
                node->text = token.text.toLower();

                if (!PDFExpression::getFunctionNames().contains(node->text, Qt::CaseInsensitive))
                {
                    fail(PDFTranslationContext::tr("Unknown function '%1'").arg(token.text), token.position);
                    return NodePtr();
                }

                if (current().type != TokenType::RightParenthesis)
                {
                    while (m_error.isEmpty())
                    {
                        node->children.push_back(parseOr());
                        if (current().type == TokenType::Comma)
                        {
                            ++m_index;
                            continue;
                        }
                        break;
                    }
                }

                if (m_error.isEmpty() && current().type != TokenType::RightParenthesis)
                {
                    fail(PDFTranslationContext::tr("Missing ')' of the function '%1'").arg(token.text), current().position);
                    return NodePtr();
                }
                ++m_index;

                // Number of the arguments
                const size_t count = node->children.size();
                const QString& name = node->text;
                bool countOk = true;
                if (name == QLatin1String("pi"))
                {
                    countOk = count == 0;
                }
                else if (name == QLatin1String("abs") || name == QLatin1String("sqrt") || name == QLatin1String("isblank") || name == QLatin1String("error"))
                {
                    countOk = count == 1;
                }
                else if (name == QLatin1String("ceil") || name == QLatin1String("floor") || name == QLatin1String("round"))
                {
                    countOk = count == 1 || count == 2;
                }
                else if (name == QLatin1String("if"))
                {
                    countOk = count == 2 || count == 3;
                }
                else if (name == QLatin1String("ifblank"))
                {
                    countOk = count == 2;
                }
                else
                {
                    countOk = count >= 1;
                }

                if (!countOk)
                {
                    fail(PDFTranslationContext::tr("Wrong number of arguments of the function '%1'").arg(token.text), token.position);
                    return NodePtr();
                }

                return node;
            }

            auto node = std::make_shared<Node>();
            if (token.text.compare(QLatin1String("pi"), Qt::CaseInsensitive) == 0)
            {
                node->type = Node::Type::Number;
                node->number = std::numbers::pi;
            }
            else if (token.text.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0)
            {
                node->type = Node::Type::Number;
                node->number = 1.0;
            }
            else if (token.text.compare(QLatin1String("false"), Qt::CaseInsensitive) == 0)
            {
                node->type = Node::Type::Number;
                node->number = 0.0;
            }
            else
            {
                node->type = Node::Type::Variable;
                node->text = token.text;
            }
            return node;
        }

        case TokenType::LeftParenthesis:
        {
            ++m_index;
            NodePtr node = parseOr();
            if (m_error.isEmpty() && current().type != TokenType::RightParenthesis)
            {
                fail(PDFTranslationContext::tr("Missing ')'"), current().position);
                return NodePtr();
            }
            ++m_index;
            return node;
        }

        case TokenType::End:
            fail(PDFTranslationContext::tr("Formula ends too early"), token.position);
            return NodePtr();

        default:
            fail(PDFTranslationContext::tr("Unexpected '%1'").arg(m_text.mid(token.position, 1)), token.position);
            return NodePtr();
    }
}

PDFExpression::Value PDFExpression::Value::createNumber(PDFReal value)
{
    Value result;
    result.type = Type::Number;
    result.number = value;
    return result;
}

PDFExpression::Value PDFExpression::Value::createText(const QString& value)
{
    Value result;
    result.type = Type::Text;
    result.text = value;
    return result;
}

PDFExpression::Value PDFExpression::Value::createError(const QString& message)
{
    Value result;
    result.type = Type::Error;
    result.text = message;
    return result;
}

bool PDFExpression::Value::toNumber(PDFReal& result) const
{
    switch (type)
    {
        case Type::Number:
            result = number;
            return true;

        case Type::Text:
        {
            // 1,250 is a thousand, 1,5 a decimal number
            const QString trimmed = text.trimmed();
            if (PDFStringUtils::parseNumber(trimmed, result))
            {
                return true;
            }

            const QString lower = trimmed.toLower();
            if (lower == QLatin1String("yes") || lower == QLatin1String("true") || lower == QLatin1String("x"))
            {
                result = 1.0;
                return true;
            }
            if (lower == QLatin1String("no") || lower == QLatin1String("false"))
            {
                result = 0.0;
                return true;
            }
            return false;
        }

        default:
            return false;
    }
}

bool PDFExpression::Value::toBool() const
{
    switch (type)
    {
        case Type::Number:
            return number != 0.0;

        case Type::Text:
        {
            PDFReal value = 0.0;
            if (toNumber(value))
            {
                return value != 0.0;
            }
            return !text.isEmpty();
        }

        default:
            return false;
    }
}

QString PDFExpression::Value::toString() const
{
    switch (type)
    {
        case Type::Number:
            return QString::number(number, 'g', 12);
        case Type::Text:
        case Type::Error:
            return text;
        default:
            return QString();
    }
}

PDFExpression::Value PDFExpressionEvaluator::createNumberChecked(PDFReal value)
{
    if (!std::isfinite(value))
    {
        return Value::createError(PDFTranslationContext::tr("Result is not a number"));
    }
    return Value::createNumber(value);
}

int PDFExpressionEvaluator::compareValues(const Value& left, const Value& right, bool& comparable)
{
    comparable = true;
    PDFReal leftNumber = 0.0;
    PDFReal rightNumber = 0.0;
    if (left.toNumber(leftNumber) && right.toNumber(rightNumber))
    {
        return leftNumber < rightNumber ? -1 : (leftNumber > rightNumber ? 1 : 0);
    }

    if (left.isBlank() || right.isBlank())
    {
        // Blank equals an empty text only
        const QString leftText = left.isBlank() ? QString() : left.toString();
        const QString rightText = right.isBlank() ? QString() : right.toString();
        if (leftText.isEmpty() && rightText.isEmpty())
        {
            return 0;
        }
        comparable = !leftText.isEmpty() || !rightText.isEmpty();
        return leftText.isEmpty() ? -1 : 1;
    }

    return left.toString().trimmed().compare(right.toString().trimmed(), Qt::CaseInsensitive);
}

PDFExpression::Value PDFExpressionEvaluator::evaluate(const Node* node, const PDFExpression::VariableResolver& resolver)
{
    if (!node)
    {
        return Value::createError(PDFTranslationContext::tr("Invalid formula"));
    }

    switch (node->type)
    {
        case Node::Type::Number:
            return Value::createNumber(node->number);

        case Node::Type::Text:
            return Value::createText(node->text);

        case Node::Type::Variable:
            return resolver ? resolver(node->text) : Value::createError(PDFTranslationContext::tr("Unknown name '%1'").arg(node->text));

        case Node::Type::Unary:
            return evaluateUnary(node, resolver);

        case Node::Type::Binary:
            return evaluateBinary(node, resolver);

        case Node::Type::Function:
            return evaluateFunction(node, resolver);
    }

    return Value();
}

PDFExpression::Value PDFExpressionEvaluator::evaluateUnary(const Node* node, const PDFExpression::VariableResolver& resolver)
{
    const Value operand = evaluate(node->children.front().get(), resolver);
    if (operand.isError())
    {
        return operand;
    }

    if (node->text == QLatin1String("not"))
    {
        return Value::createNumber(operand.toBool() ? 0.0 : 1.0);
    }

    if (operand.isBlank())
    {
        return operand;
    }

    PDFReal value = 0.0;
    if (!operand.toNumber(value))
    {
        return Value::createError(PDFTranslationContext::tr("'%1' is not a number").arg(operand.toString()));
    }

    if (node->text == QLatin1String("%"))
    {
        return Value::createNumber(value / 100.0);
    }

    return Value::createNumber(node->text == QLatin1String("-") ? -value : value);
}

PDFExpression::Value PDFExpressionEvaluator::evaluateBinary(const Node* node, const PDFExpression::VariableResolver& resolver)
{
    const QString& op = node->text;

    // Logical operators evaluate the right side only when needed
    if (op == QLatin1String("and") || op == QLatin1String("or"))
    {
        const Value left = evaluate(node->children[0].get(), resolver);
        if (left.isError())
        {
            return left;
        }
        const bool leftValue = left.toBool();
        if (op == QLatin1String("and") && !leftValue)
        {
            return Value::createNumber(0.0);
        }
        if (op == QLatin1String("or") && leftValue)
        {
            return Value::createNumber(1.0);
        }
        const Value right = evaluate(node->children[1].get(), resolver);
        if (right.isError())
        {
            return right;
        }
        return Value::createNumber(right.toBool() ? 1.0 : 0.0);
    }

    const Value left = evaluate(node->children[0].get(), resolver);
    if (left.isError())
    {
        return left;
    }
    const Value right = evaluate(node->children[1].get(), resolver);
    if (right.isError())
    {
        return right;
    }

    if (op == QLatin1String("&"))
    {
        return Value::createText(left.toString() + right.toString());
    }

    if (op == QLatin1String("=") || op == QLatin1String("<>") || op == QLatin1String("<") ||
        op == QLatin1String("<=") || op == QLatin1String(">") || op == QLatin1String(">="))
    {
        bool comparable = true;
        const int order = compareValues(left, right, comparable);
        bool result = false;
        if (op == QLatin1String("="))
        {
            result = comparable && order == 0;
        }
        else if (op == QLatin1String("<>"))
        {
            result = !comparable || order != 0;
        }
        else if (comparable)
        {
            if (op == QLatin1String("<")) { result = order < 0; }
            else if (op == QLatin1String("<=")) { result = order <= 0; }
            else if (op == QLatin1String(">")) { result = order > 0; }
            else { result = order >= 0; }
        }
        return Value::createNumber(result ? 1.0 : 0.0);
    }

    // Arithmetic - a blank operand gives a blank result
    if (left.isBlank() || right.isBlank())
    {
        return Value::createBlank();
    }

    PDFReal leftNumber = 0.0;
    PDFReal rightNumber = 0.0;
    if (!left.toNumber(leftNumber))
    {
        return Value::createError(PDFTranslationContext::tr("'%1' is not a number").arg(left.toString()));
    }
    if (!right.toNumber(rightNumber))
    {
        return Value::createError(PDFTranslationContext::tr("'%1' is not a number").arg(right.toString()));
    }

    if (op == QLatin1String("+"))
    {
        return createNumberChecked(leftNumber + rightNumber);
    }
    if (op == QLatin1String("-"))
    {
        return createNumberChecked(leftNumber - rightNumber);
    }
    if (op == QLatin1String("*"))
    {
        return createNumberChecked(leftNumber * rightNumber);
    }
    if (op == QLatin1String("/") || op == QLatin1String("%"))
    {
        if (rightNumber == 0.0)
        {
            return Value::createError(PDFTranslationContext::tr("Division by zero"));
        }
        return createNumberChecked(op == QLatin1String("/") ? leftNumber / rightNumber : std::fmod(leftNumber, rightNumber));
    }
    if (op == QLatin1String("^"))
    {
        return createNumberChecked(std::pow(leftNumber, rightNumber));
    }

    return Value::createError(PDFTranslationContext::tr("Unknown operator '%1'").arg(op));
}

PDFExpression::Value PDFExpressionEvaluator::evaluateFunction(const Node* node, const PDFExpression::VariableResolver& resolver)
{
    const QString& name = node->text;

    if (name == QLatin1String("pi"))
    {
        return Value::createNumber(std::numbers::pi);
    }

    // Functions with lazy arguments
    if (name == QLatin1String("if"))
    {
        const Value condition = evaluate(node->children[0].get(), resolver);
        if (condition.isError())
        {
            return condition;
        }
        if (condition.toBool())
        {
            return evaluate(node->children[1].get(), resolver);
        }
        return node->children.size() > 2 ? evaluate(node->children[2].get(), resolver) : Value::createBlank();
    }

    if (name == QLatin1String("isblank"))
    {
        const Value value = evaluate(node->children[0].get(), resolver);
        if (value.isError())
        {
            return value;
        }
        return Value::createNumber(value.isBlank() || (value.isText() && value.text.trimmed().isEmpty()) ? 1.0 : 0.0);
    }

    if (name == QLatin1String("ifblank"))
    {
        const Value value = evaluate(node->children[0].get(), resolver);
        if (value.isError())
        {
            return value;
        }
        if (value.isBlank() || (value.isText() && value.text.trimmed().isEmpty()))
        {
            return evaluate(node->children[1].get(), resolver);
        }
        return value;
    }

    // The author of the formula says, what is wrong (a height without a price, for example)
    if (name == QLatin1String("error"))
    {
        const Value value = evaluate(node->children[0].get(), resolver);
        return value.isError() ? value : Value::createError(value.toString());
    }

    // Numeric functions
    std::vector<PDFReal> arguments;
    bool hasBlank = false;
    for (const auto& child : node->children)
    {
        const Value value = evaluate(child.get(), resolver);
        if (value.isError())
        {
            return value;
        }
        if (value.isBlank())
        {
            hasBlank = true;
            continue;
        }

        PDFReal number = 0.0;
        if (!value.toNumber(number))
        {
            return Value::createError(PDFTranslationContext::tr("'%1' is not a number").arg(value.toString()));
        }
        arguments.push_back(number);
    }

    // Aggregates skip the blank values, the other functions give a blank
    if (name == QLatin1String("min") || name == QLatin1String("max") || name == QLatin1String("sum") || name == QLatin1String("avg"))
    {
        if (arguments.empty())
        {
            return Value::createBlank();
        }

        PDFReal result = arguments.front();
        PDFReal sum = 0.0;
        for (PDFReal value : arguments)
        {
            sum += value;
            if (name == QLatin1String("min"))
            {
                result = qMin(result, value);
            }
            else if (name == QLatin1String("max"))
            {
                result = qMax(result, value);
            }
        }
        if (name == QLatin1String("sum"))
        {
            result = sum;
        }
        else if (name == QLatin1String("avg"))
        {
            result = sum / PDFReal(arguments.size());
        }
        return createNumberChecked(result);
    }

    if (hasBlank)
    {
        return Value::createBlank();
    }

    const PDFReal x = arguments.front();
    if (name == QLatin1String("abs"))
    {
        return Value::createNumber(std::abs(x));
    }
    if (name == QLatin1String("sqrt"))
    {
        if (x < 0.0)
        {
            return Value::createError(PDFTranslationContext::tr("Square root of a negative number"));
        }
        return Value::createNumber(std::sqrt(x));
    }
    if (name == QLatin1String("ceil") || name == QLatin1String("floor"))
    {
        // Ceil(x, step) rounds to a multiple of the step (Ceil(Length, 10) = whole 10 ft lengths)
        const PDFReal step = arguments.size() > 1 ? std::abs(arguments[1]) : 1.0;
        if (step == 0.0)
        {
            return Value::createNumber(x);
        }
        // A small tolerance, so a measured value is not rounded up to the next piece: a run of 120 ft
        // reads 120.00096 ft, when the scale was stored with five decimals by an older version
        const PDFReal ratio = x / step;
        const PDFReal tolerance = qMin(1e-5 * qMax(1.0, std::abs(ratio)), 1e-3);
        const PDFReal rounded = name == QLatin1String("ceil") ? std::ceil(ratio - tolerance) : std::floor(ratio + tolerance);
        return createNumberChecked(rounded * step);
    }
    if (name == QLatin1String("round"))
    {
        const int decimals = arguments.size() > 1 ? int(std::lround(arguments[1])) : 0;
        if (decimals < -12 || decimals > 12)
        {
            return Value::createError(PDFTranslationContext::tr("Too many decimals"));
        }
        const PDFReal factor = std::pow(10.0, decimals);
        return createNumberChecked(std::round(x * factor) / factor);
    }

    return Value::createError(PDFTranslationContext::tr("Unknown function '%1'").arg(name));
}

void PDFExpressionEvaluator::collectVariables(const Node* node, QStringList& variables)
{
    if (!node)
    {
        return;
    }

    if (node->type == Node::Type::Variable && !variables.contains(node->text, Qt::CaseInsensitive))
    {
        variables << node->text;
    }

    for (const auto& child : node->children)
    {
        collectVariables(child.get(), variables);
    }
}

PDFExpression::PDFExpression() = default;
PDFExpression::~PDFExpression() = default;
PDFExpression::PDFExpression(const PDFExpression&) = default;
PDFExpression::PDFExpression(PDFExpression&&) noexcept = default;
PDFExpression& PDFExpression::operator=(const PDFExpression&) = default;
PDFExpression& PDFExpression::operator=(PDFExpression&&) noexcept = default;

PDFExpression PDFExpression::parse(const QString& text)
{
    PDFExpression expression;
    expression.m_text = text;

    PDFExpressionParser parser(text);
    expression.m_root = parser.parse(expression.m_error);
    return expression;
}

QStringList PDFExpression::getVariables() const
{
    QStringList variables;
    PDFExpressionEvaluator::collectVariables(m_root.get(), variables);
    return variables;
}

PDFExpression::Value PDFExpression::evaluate(const VariableResolver& resolver) const
{
    if (!isValid())
    {
        return Value::createError(m_error.isEmpty() ? PDFTranslationContext::tr("Invalid formula") : m_error);
    }

    return PDFExpressionEvaluator::evaluate(m_root.get(), resolver);
}

QStringList PDFExpression::getFunctionNames()
{
    return { "abs", "sqrt", "ceil", "floor", "round", "min", "max", "sum", "avg", "if", "isblank", "ifblank", "error", "pi" };
}

}   // namespace pdf
