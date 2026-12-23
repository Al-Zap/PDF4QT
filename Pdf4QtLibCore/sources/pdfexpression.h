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


#ifndef PDFEXPRESSION_H
#define PDFEXPRESSION_H

#include "pdfglobal.h"

#include <QString>
#include <QStringList>

#include <functional>
#include <memory>
#include <vector>

namespace pdf
{

/// Small expression language of the takeoff formulas (formula columns of the
/// markups list, later properties of the takeoff items), for example
/// "Length * 2.5 / 27", "Ceil([Length] / 10)" or "If(Wire = "#10", 3, 4) * Length".
///
/// Syntax:
///  - numbers (1, 2.5, .5, 1e3), texts in double or single quotes,
///  - variables: a plain name (Length, Area) or any name in square brackets
///    ([Trench Width]); names are case insensitive,
///  - operators by priority: ^ (power); unary - + not; * / %; + - & (& joins texts);
///    = == <> != < <= > >=; and &&; or ||,
///  - functions: Abs, Sqrt, Ceil(x [, step]), Floor(x [, step]), Round(x [, decimals]),
///    Min, Max, Sum, Avg, If(condition, then [, else]), IsBlank(x), IfBlank(x, value),
///    Pi(), Error(text) - the formula fails with the text; constants Pi, True, False.
///
/// A blank value (a quantity the markup doesn't measure, an empty column) makes
/// the arithmetic blank too, so a formula over Length gives nothing for a count
/// marker. Errors (division by zero, a text in arithmetic) are reported by the
/// evaluated value.
class PDF4QTLIBCORESHARED_EXPORT PDFExpression
{
public:
    PDFExpression();
    ~PDFExpression();
    PDFExpression(const PDFExpression&);
    PDFExpression(PDFExpression&&) noexcept;
    PDFExpression& operator=(const PDFExpression&);
    PDFExpression& operator=(PDFExpression&&) noexcept;

    /// Value of an expression
    struct PDF4QTLIBCORESHARED_EXPORT Value
    {
        enum class Type
        {
            Blank,
            Number,
            Text,
            Error
        };

        Type type = Type::Blank;
        PDFReal number = 0.0;
        QString text;           ///< Text, or the error message

        static Value createBlank() { return Value(); }
        static Value createNumber(PDFReal value);
        static Value createText(const QString& value);
        static Value createError(const QString& message);

        bool isBlank() const { return type == Type::Blank; }
        bool isNumber() const { return type == Type::Number; }
        bool isText() const { return type == Type::Text; }
        bool isError() const { return type == Type::Error; }

        /// Converts the value to a number. Texts holding a number (also with
        /// a decimal comma) are numbers, "yes", "true" and "x" are 1 and "no",
        /// "false" are 0. Returns false for other texts, blanks and errors.
        bool toNumber(PDFReal& result) const;

        /// Returns true, if the value is a nonzero number or a nonempty text
        bool toBool() const;

        /// Returns the value as a text (numbers with up to 6 significant decimals)
        QString toString() const;
    };

    /// Function, which returns the value of the variable. The name is passed as
    /// it is written in the formula (without the brackets), the function
    /// compares the names case insensitively.
    using VariableResolver = std::function<Value(const QString&)>;

    /// Parses the expression. Check \p isValid and \p getError.
    static PDFExpression parse(const QString& text);

    /// Returns true, if the expression has been parsed without errors
    bool isValid() const { return m_error.isEmpty() && m_root != nullptr; }

    /// Returns the parse error (with the position of the error)
    const QString& getError() const { return m_error; }

    /// Returns the text of the expression
    const QString& getText() const { return m_text; }

    /// Returns the names of the variables used by the expression (each name once,
    /// in the order of their first use, as they are written)
    QStringList getVariables() const;

    /// Evaluates the expression. An invalid expression gives an error value.
    Value evaluate(const VariableResolver& resolver) const;

    /// Returns names of the supported functions
    static QStringList getFunctionNames();

    struct Node;

private:
    QString m_text;
    QString m_error;
    std::shared_ptr<const Node> m_root;
};

}   // namespace pdf

#endif // PDFEXPRESSION_H
