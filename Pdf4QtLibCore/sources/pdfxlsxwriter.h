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

#ifndef PDFXLSXWRITER_H
#define PDFXLSXWRITER_H

#include "pdfglobal.h"

#include <QString>
#include <QByteArray>

#include <vector>

namespace pdf
{

/// Writer of simple Excel workbooks (XLSX, Office Open XML spreadsheets).
/// The workbook is a set of sheets with texts, numbers and formulas (with
/// cached values, the spreadsheet calculates them again when the file is
/// opened) and a fixed set of cell styles. Texts are written as inline strings,
/// so a text starting with '=' is never evaluated as a formula.
///
/// An existing workbook can be updated in place (\ref update): the sheets of
/// this workbook replace the sheets written earlier, missing sheets are added
/// and all other sheets of the existing workbook (with their formulas, styles,
/// charts, ...) are kept, so the user's own sheets referring to the written
/// sheets are refreshed by the new values. The written sheets are marked
/// (\ref SHEET_MARKER_NAME), so a sheet of the user with the same name is kept.
class PDF4QTLIBCORESHARED_EXPORT PDFXlsxWorkbook
{
public:
    /// Styles of the cells
    enum Style
    {
        StyleDefault = 0,
        StyleBold = 1,
        StyleNumber = 2,        ///< #,##0.00
        StyleCurrency = 3,      ///< currency of the locale, two decimals
        StyleBoldCurrency = 4,
        StylePercent = 5,       ///< 0.00##% (a tax of 8.875 % is not shown as 8.88 %)
        StyleTitle = 6,         ///< bold, larger font
        StyleInteger = 7,       ///< #,##0
        StyleBoldNumber = 8,    ///< bold #,##0.00
        StyleOneDecimal = 9,    ///< 0.0 (values of the calculation points of the photometric plans)
        StyleUnitPrice = 10,    ///< currency of the locale, two to four decimals (prices per foot are fractions of a cent)
        StyleCount
    };

    /// Cell of a sheet
    struct Cell
    {
        enum class Type
        {
            Empty,
            Text,
            Number,
            Formula
        };

        Type type = Type::Empty;
        QString text;           ///< Text, or the formula (without the leading '=')
        double value = 0.0;     ///< Number, or the cached value of the formula
        int style = StyleDefault;

        static Cell createText(QString text, int style = StyleDefault) { return Cell{ Type::Text, std::move(text), 0.0, style }; }
        static Cell createNumber(double value, int style = StyleDefault) { return Cell{ Type::Number, QString(), value, style }; }
        static Cell createFormula(QString formula, double value, int style = StyleDefault) { return Cell{ Type::Formula, std::move(formula), value, style }; }

        /// Creates the total of a quantity and a price. The formula multiplying their cells is used
        /// only when it gives the total, otherwise the spreadsheet would show another amount
        /// than the program (a sum of lines with different prices, labor in a sell price).
        static Cell createProduct(QString formula, double quantity, double price, double total, int style = StyleDefault)
        {
            const bool isProduct = qAbs(quantity * price - total) < 0.005;
            return isProduct ? createFormula(std::move(formula), total, style) : createNumber(total, style);
        }
    };

    using Row = std::vector<Cell>;

    struct Sheet
    {
        QString name;
        std::vector<Row> rows;
        std::vector<int> columnWidths;  ///< Widths of the columns in characters (0 = default)
        int frozenRows = 0;             ///< Count of the rows frozen at the top (header)
    };

    /// Defined name of the workbook (a named cell), which the user's own
    /// formulas use instead of the cell reference (=LT_1_Count*Price), so they
    /// stay valid, when the rows of the takeoff sheets move.
    struct DefinedName
    {
        QString name;       ///< Name (see \ref sanitizeDefinedName)
        QString sheet;      ///< Name of the sheet of the cell
        int row = 0;        ///< Row of the cell (zero based)
        int column = 0;     ///< Column of the cell (zero based)
    };

    /// Comment of the defined names written by this class. When an existing
    /// workbook is updated, the names with this comment, which are no longer
    /// written, are set to 0, so the formulas using them don't show #NAME?
    /// errors (an item removed from the takeoff has the quantity 0).
    static constexpr const char* DEFINED_NAME_COMMENT = "Takeoff quantity written by PDF4QT";

    /// Hidden defined name local to each sheet written by this class into a workbook,
    /// which can be updated (a workbook with named cells). Its value is a text with the
    /// name of the sheet, or "name/written name", when the sheet had to be written under
    /// another name, because the user has an own sheet of the name ("E-101/E-101 (2)").
    /// The mark is valid only for the sheet of the written name: a copy of the sheet
    /// (Excel copies the local names too) and a renamed sheet belong to the user.
    static constexpr const char* SHEET_MARKER_NAME = "PDF4QT_Sheet";

    /// Adds a sheet. The name is sanitized (characters not allowed in the sheet
    /// names are removed, at most 31 characters) and made unique within the workbook.
    /// Returns the final name of the sheet, which is used in the formulas.
    QString addSheet(const QString& name, std::vector<Row> rows, std::vector<int> columnWidths = { }, int frozenRows = 0);

    const std::vector<Sheet>& getSheets() const { return m_sheets; }

    /// Adds a defined name of a cell. A name already added is replaced.
    void addDefinedName(const QString& name, const QString& sheet, int row, int column);

    const std::vector<DefinedName>& getDefinedNames() const { return m_definedNames; }

    /// Creates a new workbook (XLSX data)
    QByteArray create(bool compress = true) const;

    /// Updates the existing workbook. The sheets of this workbook replace the
    /// sheets of the existing workbook with the same names (case insensitive),
    /// which were written by this class: they are marked (\ref SHEET_MARKER_NAME),
    /// or they start with the same title and header (files of older versions).
    /// Another sheet of the same name belongs to the user and it is kept, the sheet
    /// is then written under a free name ("E-101 (2)", the next update finds it
    /// again) and own formulas and defined names follow it.
    /// Missing sheets are appended. Other sheets, defined names, shared strings
    /// and styles of the existing workbook are kept. Defined names of this
    /// workbook replace the global names with the same names, names written
    /// earlier by this class (\ref DEFINED_NAME_COMMENT), which are not written
    /// again, are set to 0. Cached values of all formulas are recalculated when
    /// the workbook is opened.
    /// \param existingData Data of the existing workbook
    /// \param[out] data Updated workbook
    /// \param errorMessage Error message, if the existing workbook can't be read (also
    ///        a Strict Open XML workbook, which uses other namespaces)
    /// \returns true, if the workbook has been updated
    bool update(const QByteArray& existingData, QByteArray& data, QString* errorMessage, bool compress = true) const;

    /// Writes the workbook to the file. If \p updateExisting is true and the file
    /// exists, it is updated (\ref update), otherwise a new workbook is written.
    bool writeFile(const QString& fileName, bool updateExisting, QString* errorMessage) const;

    /// Returns the name of the column (0 = A, 26 = AA)
    static QString getColumnName(int column);

    /// Returns the reference of a cell ("C5", row and column are zero based)
    static QString getCellReference(int row, int column, bool absolute = false);

    /// Returns a formula string literal ("text" with doubled quotes)
    static QString quoteFormulaText(const QString& text);

    /// Returns a criterion of COUNTIFS / SUMIFS matching exactly the text
    /// (wildcards and comparison operators of the text are escaped)
    static QString getExactCriterion(const QString& text);

    /// Returns the sheet name for the formulas ('Sheet Name' with doubled apostrophes)
    static QString quoteSheetName(const QString& name);

    /// Removes the characters, which are not allowed in a sheet name, and shortens it to 31 characters
    static QString sanitizeSheetName(const QString& name);

    /// Creates a valid defined name from the text: characters other than
    /// letters, digits, '_' and '.' become '_', the name starts with a letter
    /// or '_', it is not a cell reference (A1, R1C1) nor TRUE / FALSE, and it
    /// has at most 255 characters. An empty text gives "_".
    static QString sanitizeDefinedName(const QString& name);

private:
    QByteArray createSheet(const Sheet& sheet, int styleOffset) const;
    QString getDefinedNameReference(const DefinedName& definedName) const;

    std::vector<Sheet> m_sheets;
    std::vector<DefinedName> m_definedNames;
};

}   // namespace pdf

#endif // PDFXLSXWRITER_H
