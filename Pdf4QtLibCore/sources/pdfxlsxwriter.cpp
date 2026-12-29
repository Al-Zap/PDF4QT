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

#include "pdfxlsxwriter.h"
#include "pdfdocxexporter.h"
#include "pdfutils.h"

#include <QDir>
#include <QFile>
#include <QLocale>
#include <QSaveFile>
#include <QDomDocument>
#include <QRegularExpression>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <array>
#include <algorithm>
#include <map>
#include <set>

namespace pdf
{

class PDFXlsxWorkbookHelper
{
public:
    PDFXlsxWorkbookHelper() = delete;

    struct Format
    {
        int numberFormat;   ///< Index into the number formats (-1 = General)
        int font;           ///< Index into the fonts
    };

    // Widths of the sheets in characters: on a letter page, and at most fitted to its width
    static constexpr int DEFAULT_COLUMN_WIDTH = 9;
    static constexpr int PORTRAIT_PAGE_WIDTH = 85;
    static constexpr int MAXIMAL_FITTED_WIDTH = 280;

    static constexpr const char* MAIN_NAMESPACE = "http://schemas.openxmlformats.org/spreadsheetml/2006/main";
    static constexpr const char* RELATIONSHIPS_NAMESPACE = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
    static constexpr const char* WORKSHEET_CONTENT_TYPE = "application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml";
    static constexpr const char* STYLES_CONTENT_TYPE = "application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml";
    static constexpr const char* WORKSHEET_RELATIONSHIP = "http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet";
    static constexpr const char* STYLES_RELATIONSHIP = "http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles";

    /// Returns the codes of the own number formats
    static QStringList getNumberFormats();

    /// Returns the own fonts (bold, size)
    static std::vector<std::pair<bool, int>> getFonts();

    /// Returns the formats of the styles, in the order of the enumeration Style
    static std::array<Format, PDFXlsxWorkbook::StyleCount> getFormats();

    /// Formats a number for the XML (decimal point, no thousands separators)
    static QString formatNumber(double value);

    /// Creates the XML of the styles part
    static QByteArray createStyles();

    /// Returns local name of the tag (without the prefix)
    static QString getLocalName(const QString& tagName);

    /// Returns the prefix of the tag (with the colon), or an empty string
    static QString getPrefix(const QString& tagName);

    /// Returns the child elements with the local name
    static std::vector<QDomElement> getChildren(const QDomElement& parent, const QString& localName);

    /// Returns the first child element with the local name
    static QDomElement getChild(const QDomElement& parent, const QString& localName);

    /// Creates a new element with the prefix of the parent element
    static QDomElement createElement(QDomDocument& document, const QDomElement& parent, const QString& localName);

    /// Returns the value of the attribute with the local name, ignoring its prefix
    /// (relationship id is r:id, but the prefix can be any)
    static QString getPrefixedAttribute(const QDomElement& element, const QString& localName, QString* attributeName);

    /// Returns path of the target of a relationship of a part in the directory \p directory
    static QString resolveTarget(const QString& directory, const QString& target);

    /// Returns the path of the relationships part of a part
    static QString getRelationshipsPath(const QString& partPath);

    /// Returns the directory of the part (with the trailing slash)
    static QString getDirectory(const QString& partPath);

    static bool parse(QDomDocument& document, const QByteArray& data);

    /// Returns the value of the marker of a sheet (see PDFXlsxWorkbook::SHEET_MARKER_NAME)
    static QString createSheetMarker(const QString& sheetName, const QString& writtenName);

    /// Reads the value of the marker of a sheet, returns the name of the sheet, or
    /// an empty string, if the marker doesn't belong to the sheet \p writtenName
    /// (the sheet is a copy, or it was renamed by the user).
    static QString readSheetMarker(const QString& marker, const QString& writtenName);

    /// Returns the texts of the shared strings
    static QStringList readSharedStrings(const QByteArray& data);

    /// Returns the values of the first two cells of the sheet, which are not empty
    static QStringList readFirstCells(const QByteArray& sheetData, const QStringList& sharedStrings);

    /// Returns true, if the first cells of a sheet without a marker are the title and
    /// the header of the sheet, which is going to be written, so it was written by an
    /// older version.
    static bool hasSameFirstCells(const QStringList& firstCells, const PDFXlsxWorkbook::Sheet& sheet);

    /// Replaces the names of the sheets in the references of a formula, texts in
    /// the formula are not changed.
    /// \param formula Formula
    /// \param names New names of the sheets (key is the case folded old name)
    static QString replaceSheetNames(const QString& formula, const std::map<QString, QString>& names);
};

QStringList PDFXlsxWorkbookHelper::getNumberFormats()
{
    QLocale locale;
    if (locale.language() == QLocale::C)
    {
        locale = QLocale(QLocale::English, QLocale::UnitedStates);
    }

    QString currencySymbol = locale.currencySymbol();
    if (currencySymbol.isEmpty())
    {
        currencySymbol = QStringLiteral("$");
    }
    currencySymbol.replace(QChar('"'), QString());

    return { QStringLiteral("#,##0.00"), QString("\"%1\"#,##0.00").arg(currencySymbol), QStringLiteral("0.00##%"), QStringLiteral("#,##0"), QStringLiteral("0.0"), QString("\"%1\"#,##0.00##").arg(currencySymbol) };
}

std::vector<std::pair<bool, int>> PDFXlsxWorkbookHelper::getFonts()
{
    return { { false, 11 }, { true, 11 }, { true, 14 } };
}

std::array<PDFXlsxWorkbookHelper::Format, PDFXlsxWorkbook::StyleCount> PDFXlsxWorkbookHelper::getFormats()
{
    return { Format{ -1, 0 },   // StyleDefault
             Format{ -1, 1 },   // StyleBold
             Format{ 0, 0 },    // StyleNumber
             Format{ 1, 0 },    // StyleCurrency
             Format{ 1, 1 },    // StyleBoldCurrency
             Format{ 2, 0 },    // StylePercent
             Format{ -1, 2 },   // StyleTitle
             Format{ 3, 0 },    // StyleInteger
             Format{ 0, 1 },    // StyleBoldNumber
             Format{ 4, 0 },    // StyleOneDecimal
             Format{ 5, 0 } };  // StyleUnitPrice
}

QString PDFXlsxWorkbookHelper::formatNumber(double value)
{
    if (!std::isfinite(value))
    {
        return QStringLiteral("0");
    }
    return QString::number(value, 'g', 15);
}

QByteArray PDFXlsxWorkbookHelper::createStyles()
{
    QByteArray data;
    QXmlStreamWriter writer(&data);
    writer.writeStartDocument(QStringLiteral("1.0"), true);
    writer.writeStartElement(QStringLiteral("styleSheet"));
    writer.writeDefaultNamespace(QString::fromLatin1(MAIN_NAMESPACE));

    const QStringList numberFormats = getNumberFormats();
    writer.writeStartElement(QStringLiteral("numFmts"));
    writer.writeAttribute(QStringLiteral("count"), QString::number(numberFormats.size()));
    for (int i = 0; i < numberFormats.size(); ++i)
    {
        writer.writeStartElement(QStringLiteral("numFmt"));
        writer.writeAttribute(QStringLiteral("numFmtId"), QString::number(164 + i));
        writer.writeAttribute(QStringLiteral("formatCode"), numberFormats[i]);
        writer.writeEndElement();
    }
    writer.writeEndElement();

    const std::vector<std::pair<bool, int>> fonts = getFonts();
    writer.writeStartElement(QStringLiteral("fonts"));
    writer.writeAttribute(QStringLiteral("count"), QString::number(fonts.size()));
    for (const auto& [bold, size] : fonts)
    {
        writer.writeStartElement(QStringLiteral("font"));
        if (bold)
        {
            writer.writeEmptyElement(QStringLiteral("b"));
        }
        writer.writeEmptyElement(QStringLiteral("sz"));
        writer.writeAttribute(QStringLiteral("val"), QString::number(size));
        writer.writeEmptyElement(QStringLiteral("name"));
        writer.writeAttribute(QStringLiteral("val"), QStringLiteral("Calibri"));
        writer.writeEndElement();
    }
    writer.writeEndElement();

    writer.writeStartElement(QStringLiteral("fills"));
    writer.writeAttribute(QStringLiteral("count"), QStringLiteral("2"));
    for (const QString& pattern : { QStringLiteral("none"), QStringLiteral("gray125") })
    {
        writer.writeStartElement(QStringLiteral("fill"));
        writer.writeEmptyElement(QStringLiteral("patternFill"));
        writer.writeAttribute(QStringLiteral("patternType"), pattern);
        writer.writeEndElement();
    }
    writer.writeEndElement();

    writer.writeStartElement(QStringLiteral("borders"));
    writer.writeAttribute(QStringLiteral("count"), QStringLiteral("1"));
    writer.writeStartElement(QStringLiteral("border"));
    for (const QString& side : { QStringLiteral("left"), QStringLiteral("right"), QStringLiteral("top"), QStringLiteral("bottom"), QStringLiteral("diagonal") })
    {
        writer.writeEmptyElement(side);
    }
    writer.writeEndElement();
    writer.writeEndElement();

    writer.writeStartElement(QStringLiteral("cellStyleXfs"));
    writer.writeAttribute(QStringLiteral("count"), QStringLiteral("1"));
    writer.writeEmptyElement(QStringLiteral("xf"));
    writer.writeAttribute(QStringLiteral("numFmtId"), QStringLiteral("0"));
    writer.writeAttribute(QStringLiteral("fontId"), QStringLiteral("0"));
    writer.writeAttribute(QStringLiteral("fillId"), QStringLiteral("0"));
    writer.writeAttribute(QStringLiteral("borderId"), QStringLiteral("0"));
    writer.writeEndElement();

    const auto formats = getFormats();
    writer.writeStartElement(QStringLiteral("cellXfs"));
    writer.writeAttribute(QStringLiteral("count"), QString::number(formats.size()));
    for (const Format& format : formats)
    {
        const int numberFormat = format.numberFormat < 0 ? 0 : 164 + format.numberFormat;
        writer.writeEmptyElement(QStringLiteral("xf"));
        writer.writeAttribute(QStringLiteral("numFmtId"), QString::number(numberFormat));
        writer.writeAttribute(QStringLiteral("fontId"), QString::number(format.font));
        writer.writeAttribute(QStringLiteral("fillId"), QStringLiteral("0"));
        writer.writeAttribute(QStringLiteral("borderId"), QStringLiteral("0"));
        writer.writeAttribute(QStringLiteral("xfId"), QStringLiteral("0"));
        if (numberFormat != 0)
        {
            writer.writeAttribute(QStringLiteral("applyNumberFormat"), QStringLiteral("1"));
        }
        if (format.font != 0)
        {
            writer.writeAttribute(QStringLiteral("applyFont"), QStringLiteral("1"));
        }
    }
    writer.writeEndElement();

    writer.writeStartElement(QStringLiteral("cellStyles"));
    writer.writeAttribute(QStringLiteral("count"), QStringLiteral("1"));
    writer.writeEmptyElement(QStringLiteral("cellStyle"));
    writer.writeAttribute(QStringLiteral("name"), QStringLiteral("Normal"));
    writer.writeAttribute(QStringLiteral("xfId"), QStringLiteral("0"));
    writer.writeAttribute(QStringLiteral("builtinId"), QStringLiteral("0"));
    writer.writeEndElement();

    writer.writeEndElement();
    writer.writeEndDocument();
    return data;
}

QString PDFXlsxWorkbookHelper::getLocalName(const QString& tagName)
{
    const qsizetype index = tagName.indexOf(QChar(':'));
    return index < 0 ? tagName : tagName.mid(index + 1);
}

QString PDFXlsxWorkbookHelper::getPrefix(const QString& tagName)
{
    const qsizetype index = tagName.indexOf(QChar(':'));
    return index < 0 ? QString() : tagName.left(index + 1);
}

std::vector<QDomElement> PDFXlsxWorkbookHelper::getChildren(const QDomElement& parent, const QString& localName)
{
    std::vector<QDomElement> result;
    for (QDomElement element = parent.firstChildElement(); !element.isNull(); element = element.nextSiblingElement())
    {
        if (getLocalName(element.tagName()) == localName)
        {
            result.push_back(element);
        }
    }
    return result;
}

QDomElement PDFXlsxWorkbookHelper::getChild(const QDomElement& parent, const QString& localName)
{
    for (QDomElement element = parent.firstChildElement(); !element.isNull(); element = element.nextSiblingElement())
    {
        if (getLocalName(element.tagName()) == localName)
        {
            return element;
        }
    }
    return QDomElement();
}

QDomElement PDFXlsxWorkbookHelper::createElement(QDomDocument& document, const QDomElement& parent, const QString& localName)
{
    return document.createElement(getPrefix(parent.tagName()) + localName);
}

QString PDFXlsxWorkbookHelper::getPrefixedAttribute(const QDomElement& element, const QString& localName, QString* attributeName)
{
    const QDomNamedNodeMap attributes = element.attributes();
    for (int i = 0; i < attributes.count(); ++i)
    {
        const QDomAttr attribute = attributes.item(i).toAttr();
        const QString name = attribute.name();
        if (name.contains(QChar(':')) && !name.startsWith(QStringLiteral("xmlns")) && getLocalName(name) == localName)
        {
            if (attributeName)
            {
                *attributeName = name;
            }
            return attribute.value();
        }
    }
    return QString();
}

QString PDFXlsxWorkbookHelper::resolveTarget(const QString& directory, const QString& target)
{
    QString path = target.startsWith(QChar('/')) ? target.mid(1) : directory + target;

    // Remove the "." and ".." parts of the path
    QStringList parts;
    for (const QString& part : path.split(QChar('/'), Qt::SkipEmptyParts))
    {
        if (part == QStringLiteral(".."))
        {
            if (!parts.isEmpty())
            {
                parts.removeLast();
            }
        }
        else if (part != QStringLiteral("."))
        {
            parts << part;
        }
    }
    return parts.join(QChar('/'));
}

QString PDFXlsxWorkbookHelper::getRelationshipsPath(const QString& partPath)
{
    const QString directory = getDirectory(partPath);
    return directory + QStringLiteral("_rels/") + partPath.mid(directory.size()) + QStringLiteral(".rels");
}

QString PDFXlsxWorkbookHelper::getDirectory(const QString& partPath)
{
    return partPath.left(partPath.lastIndexOf(QChar('/')) + 1);
}

bool PDFXlsxWorkbookHelper::parse(QDomDocument& document, const QByteArray& data)
{
    return static_cast<bool>(document.setContent(data));
}

QString PDFXlsxWorkbookHelper::createSheetMarker(const QString& sheetName, const QString& writtenName)
{
    // Slash is not allowed in the names of the sheets
    const bool isRenamed = sheetName.compare(writtenName, Qt::CaseInsensitive) != 0;
    return PDFXlsxWorkbook::quoteFormulaText(isRenamed ? sheetName + QChar('/') + writtenName : sheetName);
}

QString PDFXlsxWorkbookHelper::readSheetMarker(const QString& marker, const QString& writtenName)
{
    QString text = marker.trimmed();
    if (text.size() < 2 || !text.startsWith(QChar('"')) || !text.endsWith(QChar('"')))
    {
        return QString();
    }

    text = text.mid(1, text.size() - 2);
    text.replace(QStringLiteral("\"\""), QStringLiteral("\""));

    const QStringList names = text.split(QChar('/'));
    return names.back().compare(writtenName, Qt::CaseInsensitive) == 0 ? names.front() : QString();
}

QStringList PDFXlsxWorkbookHelper::readSharedStrings(const QByteArray& data)
{
    QStringList result;
    QXmlStreamReader reader(data);
    while (!reader.atEnd())
    {
        if (reader.readNext() != QXmlStreamReader::StartElement)
        {
            continue;
        }

        if (reader.name() == QLatin1String("si"))
        {
            result << QString();
        }
        else if (reader.name() == QLatin1String("rPh"))
        {
            // Phonetic hint, it is not a part of the text
            reader.skipCurrentElement();
        }
        else if (reader.name() == QLatin1String("t") && !result.isEmpty())
        {
            result.back() += reader.readElementText();
        }
    }
    return result;
}

QStringList PDFXlsxWorkbookHelper::readFirstCells(const QByteArray& sheetData, const QStringList& sharedStrings)
{
    QStringList result;
    QXmlStreamReader reader(sheetData);
    QString type;
    QString value;
    while (!reader.atEnd() && result.size() < 2)
    {
        reader.readNext();
        if (reader.isStartElement())
        {
            if (reader.name() == QLatin1String("c"))
            {
                type = reader.attributes().value(QLatin1String("t")).toString();
                value.clear();
            }
            else if (reader.name() == QLatin1String("rPh"))
            {
                reader.skipCurrentElement();
            }
            else if (reader.name() == QLatin1String("v"))
            {
                value = reader.readElementText();
                if (type == QLatin1String("s"))
                {
                    value = sharedStrings.value(value.toInt());
                }
            }
            else if (reader.name() == QLatin1String("t"))
            {
                value += reader.readElementText();
            }
        }
        else if (reader.isEndElement() && reader.name() == QLatin1String("c") && !value.trimmed().isEmpty())
        {
            result << value.trimmed();
        }
    }
    return result;
}

bool PDFXlsxWorkbookHelper::hasSameFirstCells(const QStringList& firstCells, const PDFXlsxWorkbook::Sheet& sheet)
{
    std::vector<const PDFXlsxWorkbook::Cell*> cells;
    for (const PDFXlsxWorkbook::Row& row : sheet.rows)
    {
        for (const PDFXlsxWorkbook::Cell& cell : row)
        {
            const bool isEmpty = cell.type == PDFXlsxWorkbook::Cell::Type::Empty || (cell.type == PDFXlsxWorkbook::Cell::Type::Text && cell.text.trimmed().isEmpty());
            if (!isEmpty && cells.size() < 2)
            {
                cells.push_back(&cell);
            }
        }
        if (cells.size() == 2)
        {
            break;
        }
    }

    if (cells.empty())
    {
        return firstCells.isEmpty();
    }

    if (firstCells.isEmpty() || cells.front()->type != PDFXlsxWorkbook::Cell::Type::Text)
    {
        return false;
    }

    // The title can contain the name of the document, which has changed ("Takeoff Summary - Parking Lot")
    const QString title = cells.front()->text.trimmed();
    const QString titlePrefix = sheet.name + QStringLiteral(" - ");
    const bool isSameTitle = firstCells.front() == title ||
                             (title.startsWith(titlePrefix) && (firstCells.front().startsWith(titlePrefix) || firstCells.front() == sheet.name));
    if (!isSameTitle)
    {
        return false;
    }

    // The user can have the name of the sheet in the first cell of an own sheet too, but
    // not the header below it. Cells of the data change, they are not compared.
    if (cells.size() == 2 && cells.back()->type == PDFXlsxWorkbook::Cell::Type::Text && cells.back()->style == PDFXlsxWorkbook::StyleBold)
    {
        return firstCells.size() == 2 && firstCells.back() == cells.back()->text.trimmed();
    }

    return true;
}

QString PDFXlsxWorkbookHelper::replaceSheetNames(const QString& formula, const std::map<QString, QString>& names)
{
    QString result;
    qsizetype position = 0;
    while (position < formula.size())
    {
        const QChar quote = formula.at(position);
        if (quote != QChar('"') && quote != QChar('\''))
        {
            result += quote;
            ++position;
            continue;
        }

        // Text, or a name of a sheet, the quote is doubled inside of it
        qsizetype end = position + 1;
        while (end < formula.size())
        {
            if (formula.at(end) == quote)
            {
                if (end + 1 >= formula.size() || formula.at(end + 1) != quote)
                {
                    break;
                }
                ++end;
            }
            ++end;
        }

        QString token = formula.mid(position, end + 1 - position);
        if (quote == QChar('\'') && end + 1 < formula.size() && formula.at(end + 1) == QChar('!'))
        {
            QString name = token.mid(1, token.size() - 2);
            name.replace(QStringLiteral("''"), QStringLiteral("'"));
            auto it = names.find(name.toCaseFolded());
            if (it != names.cend())
            {
                token = PDFXlsxWorkbook::quoteSheetName(it->second);
            }
        }
        result += token;
        position = end + 1;
    }
    return result;
}

QString PDFXlsxWorkbook::addSheet(const QString& name, std::vector<Row> rows, std::vector<int> columnWidths, int frozenRows)
{
    QString baseName = sanitizeSheetName(name);
    if (baseName.isEmpty())
    {
        baseName = QStringLiteral("Sheet");
    }

    auto isUsed = [this](const QString& sheetName)
    {
        return std::any_of(m_sheets.cbegin(), m_sheets.cend(), [&sheetName](const Sheet& sheet) { return sheet.name.compare(sheetName, Qt::CaseInsensitive) == 0; });
    };

    QString sheetName = baseName;
    for (int i = 2; isUsed(sheetName); ++i)
    {
        const QString suffix = QString(" (%1)").arg(i);
        sheetName = baseName.left(31 - suffix.size()).trimmed() + suffix;
    }

    m_sheets.push_back(Sheet{ sheetName, std::move(rows), std::move(columnWidths), frozenRows });
    return sheetName;
}

QString PDFXlsxWorkbook::getColumnName(int column)
{
    QString name;
    int value = column + 1;
    while (value > 0)
    {
        const int remainder = (value - 1) % 26;
        name.prepend(QChar('A' + remainder));
        value = (value - 1) / 26;
    }
    return name;
}

QString PDFXlsxWorkbook::getCellReference(int row, int column, bool absolute)
{
    if (absolute)
    {
        return QString("$%1$%2").arg(getColumnName(column)).arg(row + 1);
    }
    return QString("%1%2").arg(getColumnName(column)).arg(row + 1);
}

QString PDFXlsxWorkbook::quoteFormulaText(const QString& text)
{
    QString escapedText = text;
    escapedText.replace(QChar('"'), QStringLiteral("\"\""));
    return QString("\"%1\"").arg(escapedText);
}

QString PDFXlsxWorkbook::getExactCriterion(const QString& text)
{
    QString escapedText = text;
    escapedText.replace(QChar('~'), QStringLiteral("~~"));
    escapedText.replace(QChar('*'), QStringLiteral("~*"));
    escapedText.replace(QChar('?'), QStringLiteral("~?"));
    return quoteFormulaText(QChar('=') + escapedText);
}

QString PDFXlsxWorkbook::quoteSheetName(const QString& name)
{
    QString escapedName = name;
    escapedName.replace(QChar('\''), QStringLiteral("''"));
    return QString("'%1'").arg(escapedName);
}

QString PDFXlsxWorkbook::sanitizeSheetName(const QString& name)
{
    QString result = name.simplified();
    for (QChar character : QStringLiteral("[]:*?/\\"))
    {
        result.remove(character);
    }

    // A sheet name can't start or end with an apostrophe
    while (result.startsWith(QChar('\'')))
    {
        result.remove(0, 1);
    }
    result = result.left(31).trimmed();
    while (result.endsWith(QChar('\'')))
    {
        result.chop(1);
    }
    return result;
}

void PDFXlsxWorkbook::addDefinedName(const QString& name, const QString& sheet, int row, int column)
{
    DefinedName definedName{ sanitizeDefinedName(name), sheet, row, column };
    auto it = std::find_if(m_definedNames.begin(), m_definedNames.end(), [&definedName](const DefinedName& item) { return item.name.compare(definedName.name, Qt::CaseInsensitive) == 0; });
    if (it != m_definedNames.end())
    {
        *it = std::move(definedName);
    }
    else
    {
        m_definedNames.push_back(std::move(definedName));
    }
}

QString PDFXlsxWorkbook::sanitizeDefinedName(const QString& name)
{
    QString result;
    for (QChar character : name.trimmed())
    {
        if (character.isLetterOrNumber() || character == QChar('_') || character == QChar('.'))
        {
            result += character;
        }
        else if (!result.endsWith(QChar('_')))
        {
            result += QChar('_');
        }
    }

    while (result.size() > 1 && result.endsWith(QChar('_')))
    {
        result.chop(1);
    }

    if (result.isEmpty())
    {
        return QStringLiteral("_");
    }

    // A name starts with a letter or an underscore, and it must not be a cell
    // reference (A1, XFD100, R1C1, R, C) or a logical value
    static const QRegularExpression cellReference(QStringLiteral("^([A-Za-z]{1,3}[0-9]+|[Rr][0-9]*([Cc][0-9]*)?|[Cc][0-9]*)$"));
    if (!result.front().isLetter() && result.front() != QChar('_'))
    {
        result.prepend(QChar('_'));
    }
    else if (cellReference.match(result).hasMatch() ||
             result.compare(QStringLiteral("TRUE"), Qt::CaseInsensitive) == 0 ||
             result.compare(QStringLiteral("FALSE"), Qt::CaseInsensitive) == 0)
    {
        result.prepend(QChar('_'));
    }

    return result.left(255);
}

QString PDFXlsxWorkbook::getDefinedNameReference(const DefinedName& definedName) const
{
    return quoteSheetName(definedName.sheet) + QChar('!') + getCellReference(definedName.row, definedName.column, true);
}

QByteArray PDFXlsxWorkbook::createSheet(const Sheet& sheet, int styleOffset) const
{
    QByteArray data;
    QXmlStreamWriter writer(&data);
    writer.writeStartDocument(QStringLiteral("1.0"), true);
    writer.writeStartElement(QStringLiteral("worksheet"));
    writer.writeDefaultNamespace(QString::fromLatin1(PDFXlsxWorkbookHelper::MAIN_NAMESPACE));

    // A table is printed with all its columns side by side, unless it would be too small to read
    int sheetWidth = 0;
    for (const int columnWidth : sheet.columnWidths)
    {
        sheetWidth += columnWidth > 0 ? columnWidth : PDFXlsxWorkbookHelper::DEFAULT_COLUMN_WIDTH;
    }
    const bool isFittedToPage = sheetWidth > PDFXlsxWorkbookHelper::PORTRAIT_PAGE_WIDTH && sheetWidth <= PDFXlsxWorkbookHelper::MAXIMAL_FITTED_WIDTH;
    if (isFittedToPage)
    {
        writer.writeStartElement(QStringLiteral("sheetPr"));
        writer.writeEmptyElement(QStringLiteral("pageSetUpPr"));
        writer.writeAttribute(QStringLiteral("fitToPage"), QStringLiteral("1"));
        writer.writeEndElement();
    }

    if (sheet.frozenRows > 0)
    {
        writer.writeStartElement(QStringLiteral("sheetViews"));
        writer.writeStartElement(QStringLiteral("sheetView"));
        writer.writeAttribute(QStringLiteral("workbookViewId"), QStringLiteral("0"));
        writer.writeEmptyElement(QStringLiteral("pane"));
        writer.writeAttribute(QStringLiteral("ySplit"), QString::number(sheet.frozenRows));
        writer.writeAttribute(QStringLiteral("topLeftCell"), getCellReference(sheet.frozenRows, 0));
        writer.writeAttribute(QStringLiteral("activePane"), QStringLiteral("bottomLeft"));
        writer.writeAttribute(QStringLiteral("state"), QStringLiteral("frozen"));
        writer.writeEndElement();
        writer.writeEndElement();
    }

    if (!sheet.columnWidths.empty())
    {
        writer.writeStartElement(QStringLiteral("cols"));
        for (size_t i = 0; i < sheet.columnWidths.size(); ++i)
        {
            if (sheet.columnWidths[i] <= 0)
            {
                continue;
            }

            writer.writeStartElement(QStringLiteral("col"));
            writer.writeAttribute(QStringLiteral("min"), QString::number(i + 1));
            writer.writeAttribute(QStringLiteral("max"), QString::number(i + 1));
            writer.writeAttribute(QStringLiteral("width"), QString::number(sheet.columnWidths[i]));
            writer.writeAttribute(QStringLiteral("customWidth"), QStringLiteral("1"));
            writer.writeEndElement();
        }
        writer.writeEndElement();
    }

    writer.writeStartElement(QStringLiteral("sheetData"));
    for (size_t rowIndex = 0; rowIndex < sheet.rows.size(); ++rowIndex)
    {
        const QString rowName = QString::number(rowIndex + 1);
        writer.writeStartElement(QStringLiteral("row"));
        writer.writeAttribute(QStringLiteral("r"), rowName);

        const Row& row = sheet.rows[rowIndex];
        for (size_t columnIndex = 0; columnIndex < row.size(); ++columnIndex)
        {
            const Cell& cell = row[columnIndex];
            if (cell.type == Cell::Type::Empty)
            {
                continue;
            }

            writer.writeStartElement(QStringLiteral("c"));
            writer.writeAttribute(QStringLiteral("r"), getColumnName(int(columnIndex)) + rowName);
            const int style = styleOffset + qBound(0, cell.style, int(StyleCount) - 1);
            if (style != 0)
            {
                writer.writeAttribute(QStringLiteral("s"), QString::number(style));
            }

            switch (cell.type)
            {
                case Cell::Type::Text:
                    // Inline strings are always texts, a text starting with '=' is never a formula
                    writer.writeAttribute(QStringLiteral("t"), QStringLiteral("inlineStr"));
                    writer.writeStartElement(QStringLiteral("is"));
                    writer.writeStartElement(QStringLiteral("t"));
                    if (cell.text != cell.text.trimmed())
                    {
                        writer.writeAttribute(QStringLiteral("xml:space"), QStringLiteral("preserve"));
                    }
                    writer.writeCharacters(cell.text);
                    writer.writeEndElement();
                    writer.writeEndElement();
                    break;

                case Cell::Type::Number:
                    writer.writeTextElement(QStringLiteral("v"), PDFXlsxWorkbookHelper::formatNumber(cell.value));
                    break;

                case Cell::Type::Formula:
                    writer.writeTextElement(QStringLiteral("f"), cell.text);
                    writer.writeTextElement(QStringLiteral("v"), PDFXlsxWorkbookHelper::formatNumber(cell.value));
                    break;

                default:
                    break;
            }

            writer.writeEndElement();
        }

        writer.writeEndElement();
    }
    writer.writeEndElement();

    if (isFittedToPage)
    {
        writer.writeEmptyElement(QStringLiteral("pageSetup"));
        writer.writeAttribute(QStringLiteral("orientation"), QStringLiteral("landscape"));
        writer.writeAttribute(QStringLiteral("fitToWidth"), QStringLiteral("1"));
        writer.writeAttribute(QStringLiteral("fitToHeight"), QStringLiteral("0"));
    }

    writer.writeEndElement();
    writer.writeEndDocument();
    return data;
}

QByteArray PDFXlsxWorkbook::create(bool compress) const
{
    std::vector<Sheet> sheets = m_sheets;
    if (sheets.empty())
    {
        // A workbook must have at least one sheet
        sheets.push_back(Sheet{ QStringLiteral("Sheet1"), { }, { }, 0 });
    }

    QByteArray workbook;
    {
        QXmlStreamWriter writer(&workbook);
        writer.writeStartDocument(QStringLiteral("1.0"), true);
        writer.writeStartElement(QStringLiteral("workbook"));
        writer.writeDefaultNamespace(QString::fromLatin1(PDFXlsxWorkbookHelper::MAIN_NAMESPACE));
        writer.writeNamespace(QString::fromLatin1(PDFXlsxWorkbookHelper::RELATIONSHIPS_NAMESPACE), QStringLiteral("r"));
        writer.writeStartElement(QStringLiteral("sheets"));
        for (size_t i = 0; i < sheets.size(); ++i)
        {
            writer.writeEmptyElement(QStringLiteral("sheet"));
            writer.writeAttribute(QStringLiteral("name"), sheets[i].name);
            writer.writeAttribute(QStringLiteral("sheetId"), QString::number(i + 1));
            writer.writeAttribute(QString::fromLatin1(PDFXlsxWorkbookHelper::RELATIONSHIPS_NAMESPACE), QStringLiteral("id"), QString("rId%1").arg(i + 1));
        }
        writer.writeEndElement();
        if (!m_definedNames.empty())
        {
            writer.writeStartElement(QStringLiteral("definedNames"));
            for (const DefinedName& definedName : m_definedNames)
            {
                writer.writeStartElement(QStringLiteral("definedName"));
                writer.writeAttribute(QStringLiteral("name"), definedName.name);
                writer.writeAttribute(QStringLiteral("comment"), QString::fromLatin1(DEFINED_NAME_COMMENT));
                writer.writeCharacters(getDefinedNameReference(definedName));
                writer.writeEndElement();
            }
            // A workbook with named cells is meant to be updated, so its sheets are marked
            for (size_t i = 0; i < sheets.size(); ++i)
            {
                writer.writeStartElement(QStringLiteral("definedName"));
                writer.writeAttribute(QStringLiteral("name"), QString::fromLatin1(SHEET_MARKER_NAME));
                writer.writeAttribute(QStringLiteral("localSheetId"), QString::number(i));
                writer.writeAttribute(QStringLiteral("hidden"), QStringLiteral("1"));
                writer.writeCharacters(PDFXlsxWorkbookHelper::createSheetMarker(sheets[i].name, sheets[i].name));
                writer.writeEndElement();
            }
            writer.writeEndElement();
        }
        // Formulas are calculated again by the spreadsheet, the stored values are only a cache
        writer.writeEmptyElement(QStringLiteral("calcPr"));
        writer.writeAttribute(QStringLiteral("fullCalcOnLoad"), QStringLiteral("1"));
        writer.writeEndElement();
        writer.writeEndDocument();
    }

    QByteArray contentTypes =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>";
    for (size_t i = 0; i < sheets.size(); ++i)
    {
        contentTypes += QString("<Override PartName=\"/xl/worksheets/sheet%1.xml\" ContentType=\"%2\"/>").arg(i + 1).arg(QString::fromLatin1(PDFXlsxWorkbookHelper::WORKSHEET_CONTENT_TYPE)).toUtf8();
    }
    contentTypes += QString("<Override PartName=\"/xl/styles.xml\" ContentType=\"%1\"/></Types>").arg(QString::fromLatin1(PDFXlsxWorkbookHelper::STYLES_CONTENT_TYPE)).toUtf8();

    const QByteArray packageRelationships =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/workbook.xml\"/>"
        "</Relationships>";

    QByteArray workbookRelationships =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">";
    for (size_t i = 0; i < sheets.size(); ++i)
    {
        workbookRelationships += QString("<Relationship Id=\"rId%1\" Type=\"%2\" Target=\"worksheets/sheet%1.xml\"/>").arg(i + 1).arg(QString::fromLatin1(PDFXlsxWorkbookHelper::WORKSHEET_RELATIONSHIP)).toUtf8();
    }
    workbookRelationships += QString("<Relationship Id=\"rId%1\" Type=\"%2\" Target=\"styles.xml\"/></Relationships>").arg(sheets.size() + 1).arg(QString::fromLatin1(PDFXlsxWorkbookHelper::STYLES_RELATIONSHIP)).toUtf8();

    std::vector<std::pair<QString, QByteArray>> files;
    files.emplace_back(QStringLiteral("[Content_Types].xml"), contentTypes);
    files.emplace_back(QStringLiteral("_rels/.rels"), packageRelationships);
    files.emplace_back(QStringLiteral("xl/workbook.xml"), workbook);
    files.emplace_back(QStringLiteral("xl/_rels/workbook.xml.rels"), workbookRelationships);
    files.emplace_back(QStringLiteral("xl/styles.xml"), PDFXlsxWorkbookHelper::createStyles());
    for (size_t i = 0; i < sheets.size(); ++i)
    {
        files.emplace_back(QString("xl/worksheets/sheet%1.xml").arg(i + 1), createSheet(sheets[i], 0));
    }
    return PDFDocxExporter::createZipArchive(files, compress);
}

bool PDFXlsxWorkbook::update(const QByteArray& existingData, QByteArray& data, QString* errorMessage, bool compress) const
{
    using Helper = PDFXlsxWorkbookHelper;

    auto fail = [errorMessage](const QString& message)
    {
        if (errorMessage)
        {
            *errorMessage = message;
        }
        return false;
    };

    const QString notWorkbookMessage = PDFTranslationContext::tr("The file is not an Excel workbook (XLSX).");

    std::vector<std::pair<QString, QByteArray>> files;
    if (!PDFDocxExporter::readZipArchive(existingData, files))
    {
        return fail(notWorkbookMessage);
    }

    auto findFile = [&files](const QString& name) -> QByteArray*
    {
        auto it = std::find_if(files.begin(), files.end(), [&name](const auto& file) { return file.first.compare(name, Qt::CaseInsensitive) == 0; });
        return it != files.end() ? &it->second : nullptr;
    };
    auto removeFile = [&files](const QString& name)
    {
        files.erase(std::remove_if(files.begin(), files.end(), [&name](const auto& file) { return file.first.compare(name, Qt::CaseInsensitive) == 0; }), files.end());
    };
    auto setFile = [&files, &findFile](const QString& name, QByteArray fileData)
    {
        if (QByteArray* existingFile = findFile(name))
        {
            *existingFile = std::move(fileData);
        }
        else
        {
            files.emplace_back(name, std::move(fileData));
        }
    };

    // Package: content types and the workbook part
    QDomDocument contentTypesDocument;
    QDomDocument packageRelationshipsDocument;
    QByteArray* contentTypesData = findFile(QStringLiteral("[Content_Types].xml"));
    QByteArray* packageRelationshipsData = findFile(QStringLiteral("_rels/.rels"));
    if (!contentTypesData || !packageRelationshipsData ||
        !Helper::parse(contentTypesDocument, *contentTypesData) ||
        !Helper::parse(packageRelationshipsDocument, *packageRelationshipsData))
    {
        return fail(notWorkbookMessage);
    }

    // A workbook saved as Strict Open XML has other namespaces and types of the
    // relationships, so the written sheets and styles would damage it
    const QString strictPrefix = QStringLiteral("http://purl.oclc.org/ooxml/");
    const QString strictMessage = PDFTranslationContext::tr("The workbook is saved as a Strict Open XML Spreadsheet, which can't be updated. Save it in Excel as an Excel Workbook (*.xlsx).");

    QString workbookPath;
    for (const QDomElement& relationship : Helper::getChildren(packageRelationshipsDocument.documentElement(), QStringLiteral("Relationship")))
    {
        if (relationship.attribute(QStringLiteral("Type")).endsWith(QStringLiteral("/officeDocument")))
        {
            if (relationship.attribute(QStringLiteral("Type")).startsWith(strictPrefix))
            {
                return fail(strictMessage);
            }
            workbookPath = Helper::resolveTarget(QString(), relationship.attribute(QStringLiteral("Target")));
            break;
        }
    }

    const QString workbookDirectory = Helper::getDirectory(workbookPath);
    const QString workbookRelationshipsPath = Helper::getRelationshipsPath(workbookPath);
    QDomDocument workbookDocument;
    QDomDocument workbookRelationshipsDocument;
    QByteArray* workbookData = findFile(workbookPath);
    QByteArray* workbookRelationshipsData = findFile(workbookRelationshipsPath);
    if (workbookPath.isEmpty() || !workbookData || !workbookRelationshipsData ||
        !Helper::parse(workbookDocument, *workbookData) ||
        !Helper::parse(workbookRelationshipsDocument, *workbookRelationshipsData))
    {
        return fail(notWorkbookMessage);
    }

    QDomElement workbookElement = workbookDocument.documentElement();
    QDomElement relationshipsElement = workbookRelationshipsDocument.documentElement();
    QDomElement contentTypesElement = contentTypesDocument.documentElement();
    QDomElement sheetsElement = Helper::getChild(workbookElement, QStringLiteral("sheets"));
    if (Helper::getLocalName(workbookElement.tagName()) != QStringLiteral("workbook") || sheetsElement.isNull())
    {
        return fail(notWorkbookMessage);
    }

    if (workbookElement.attribute(QStringLiteral("conformance")) == QStringLiteral("strict"))
    {
        return fail(strictMessage);
    }

    auto getRelationships = [&relationshipsElement]()
    {
        return Helper::getChildren(relationshipsElement, QStringLiteral("Relationship"));
    };
    auto findRelationshipById = [&getRelationships](const QString& id)
    {
        for (const QDomElement& relationship : getRelationships())
        {
            if (relationship.attribute(QStringLiteral("Id")) == id)
            {
                return relationship;
            }
        }
        return QDomElement();
    };
    auto addRelationship = [&](const QString& type, const QString& target)
    {
        QString id;
        for (int i = 1; id.isEmpty() || !findRelationshipById(id).isNull(); ++i)
        {
            id = QString("rId%1").arg(i);
        }

        QDomElement relationship = Helper::createElement(workbookRelationshipsDocument, relationshipsElement, QStringLiteral("Relationship"));
        relationship.setAttribute(QStringLiteral("Id"), id);
        relationship.setAttribute(QStringLiteral("Type"), type);
        relationship.setAttribute(QStringLiteral("Target"), target);
        relationshipsElement.appendChild(relationship);
        return id;
    };
    auto setContentTypeOverride = [&](const QString& path, const QString& contentType)
    {
        const QString partName = QChar('/') + path;
        for (QDomElement element : Helper::getChildren(contentTypesElement, QStringLiteral("Override")))
        {
            if (element.attribute(QStringLiteral("PartName")).compare(partName, Qt::CaseInsensitive) == 0)
            {
                element.setAttribute(QStringLiteral("ContentType"), contentType);
                return;
            }
        }

        QDomElement element = Helper::createElement(contentTypesDocument, contentTypesElement, QStringLiteral("Override"));
        element.setAttribute(QStringLiteral("PartName"), partName);
        element.setAttribute(QStringLiteral("ContentType"), contentType);
        contentTypesElement.appendChild(element);
    };
    auto removeContentTypeOverride = [&](const QString& path)
    {
        const QString partName = QChar('/') + path;
        for (QDomElement element : Helper::getChildren(contentTypesElement, QStringLiteral("Override")))
        {
            if (element.attribute(QStringLiteral("PartName")).compare(partName, Qt::CaseInsensitive) == 0)
            {
                contentTypesElement.removeChild(element);
            }
        }
    };

    // Styles - own styles are appended to the styles of the workbook
    int styleOffset = 0;
    QString stylesPath;
    for (const QDomElement& relationship : getRelationships())
    {
        if (relationship.attribute(QStringLiteral("Type")).endsWith(QStringLiteral("/styles")))
        {
            stylesPath = Helper::resolveTarget(workbookDirectory, relationship.attribute(QStringLiteral("Target")));
            break;
        }
    }

    QByteArray* stylesData = stylesPath.isEmpty() ? nullptr : findFile(stylesPath);
    if (!stylesData)
    {
        if (stylesPath.isEmpty())
        {
            stylesPath = workbookDirectory + QStringLiteral("styles.xml");
            addRelationship(QString::fromLatin1(Helper::STYLES_RELATIONSHIP), QStringLiteral("styles.xml"));
        }
        setFile(stylesPath, Helper::createStyles());
        setContentTypeOverride(stylesPath, QString::fromLatin1(Helper::STYLES_CONTENT_TYPE));
    }
    else
    {
        QDomDocument stylesDocument;
        if (!Helper::parse(stylesDocument, *stylesData))
        {
            return fail(notWorkbookMessage);
        }

        QDomElement styleSheetElement = stylesDocument.documentElement();
        QDomElement numberFormatsElement = Helper::getChild(styleSheetElement, QStringLiteral("numFmts"));
        QDomElement fontsElement = Helper::getChild(styleSheetElement, QStringLiteral("fonts"));
        QDomElement cellFormatsElement = Helper::getChild(styleSheetElement, QStringLiteral("cellXfs"));
        if (fontsElement.isNull() || cellFormatsElement.isNull())
        {
            return fail(notWorkbookMessage);
        }

        if (numberFormatsElement.isNull())
        {
            numberFormatsElement = Helper::createElement(stylesDocument, styleSheetElement, QStringLiteral("numFmts"));
            styleSheetElement.insertBefore(numberFormatsElement, styleSheetElement.firstChildElement());
        }

        int maximalNumberFormatId = 163;
        for (const QDomElement& element : Helper::getChildren(numberFormatsElement, QStringLiteral("numFmt")))
        {
            maximalNumberFormatId = qMax(maximalNumberFormatId, element.attribute(QStringLiteral("numFmtId")).toInt());
        }

        const QStringList numberFormats = Helper::getNumberFormats();
        for (int i = 0; i < numberFormats.size(); ++i)
        {
            QDomElement element = Helper::createElement(stylesDocument, numberFormatsElement, QStringLiteral("numFmt"));
            element.setAttribute(QStringLiteral("numFmtId"), QString::number(maximalNumberFormatId + 1 + i));
            element.setAttribute(QStringLiteral("formatCode"), numberFormats[i]);
            numberFormatsElement.appendChild(element);
        }
        numberFormatsElement.setAttribute(QStringLiteral("count"), QString::number(Helper::getChildren(numberFormatsElement, QStringLiteral("numFmt")).size()));

        const int fontOffset = int(Helper::getChildren(fontsElement, QStringLiteral("font")).size());
        for (const auto& [bold, size] : Helper::getFonts())
        {
            QDomElement fontElement = Helper::createElement(stylesDocument, fontsElement, QStringLiteral("font"));
            if (bold)
            {
                fontElement.appendChild(Helper::createElement(stylesDocument, fontsElement, QStringLiteral("b")));
            }
            QDomElement sizeElement = Helper::createElement(stylesDocument, fontsElement, QStringLiteral("sz"));
            sizeElement.setAttribute(QStringLiteral("val"), QString::number(size));
            fontElement.appendChild(sizeElement);
            QDomElement nameElement = Helper::createElement(stylesDocument, fontsElement, QStringLiteral("name"));
            nameElement.setAttribute(QStringLiteral("val"), QStringLiteral("Calibri"));
            fontElement.appendChild(nameElement);
            fontsElement.appendChild(fontElement);
        }
        fontsElement.setAttribute(QStringLiteral("count"), QString::number(Helper::getChildren(fontsElement, QStringLiteral("font")).size()));

        styleOffset = int(Helper::getChildren(cellFormatsElement, QStringLiteral("xf")).size());
        for (const Helper::Format& format : Helper::getFormats())
        {
            const int numberFormat = format.numberFormat < 0 ? 0 : maximalNumberFormatId + 1 + format.numberFormat;
            QDomElement element = Helper::createElement(stylesDocument, cellFormatsElement, QStringLiteral("xf"));
            element.setAttribute(QStringLiteral("numFmtId"), QString::number(numberFormat));
            element.setAttribute(QStringLiteral("fontId"), QString::number(fontOffset + format.font));
            element.setAttribute(QStringLiteral("fillId"), QStringLiteral("0"));
            element.setAttribute(QStringLiteral("borderId"), QStringLiteral("0"));
            element.setAttribute(QStringLiteral("xfId"), QStringLiteral("0"));
            element.setAttribute(QStringLiteral("applyNumberFormat"), QStringLiteral("1"));
            element.setAttribute(QStringLiteral("applyFont"), QStringLiteral("1"));
            cellFormatsElement.appendChild(element);
        }
        cellFormatsElement.setAttribute(QStringLiteral("count"), QString::number(Helper::getChildren(cellFormatsElement, QStringLiteral("xf")).size()));

        *stylesData = stylesDocument.toByteArray(-1);
    }

    // Sheets - replaced, or added
    QString relationshipIdAttributeName;
    int maximalSheetId = 0;
    const std::vector<QDomElement> existingSheetElements = Helper::getChildren(sheetsElement, QStringLiteral("sheet"));
    for (const QDomElement& sheetElement : existingSheetElements)
    {
        maximalSheetId = qMax(maximalSheetId, sheetElement.attribute(QStringLiteral("sheetId")).toInt());
        Helper::getPrefixedAttribute(sheetElement, QStringLiteral("id"), &relationshipIdAttributeName);
    }

    if (relationshipIdAttributeName.isEmpty())
    {
        relationshipIdAttributeName = QStringLiteral("r:id");
        if (!workbookElement.hasAttribute(QStringLiteral("xmlns:r")))
        {
            workbookElement.setAttribute(QStringLiteral("xmlns:r"), QString::fromLatin1(Helper::RELATIONSHIPS_NAMESPACE));
        }
    }

    // The prefix can be declared only by the existing sheets, so the new ones need it too
    const QString relationshipIdNamespaceName = QStringLiteral("xmlns:") + relationshipIdAttributeName.section(QChar(':'), 0, 0);
    const QString relationshipIdNamespace = sheetsElement.attribute(relationshipIdNamespaceName, workbookElement.attribute(relationshipIdNamespaceName));
    const bool isRelationshipIdNamespaceDeclared = relationshipIdNamespace == QString::fromLatin1(Helper::RELATIONSHIPS_NAMESPACE);

    // Sheets of the workbook written by the earlier updates: a marked sheet, or a sheet
    // without a marker, which has the title and the header of the sheet (older versions).
    // Any other sheet belongs to the user and it is never changed.
    QDomElement definedNamesElement = Helper::getChild(workbookElement, QStringLiteral("definedNames"));
    std::vector<QString> existingSheetMarkers(existingSheetElements.size());
    std::vector<bool> existingSheetHasMarker(existingSheetElements.size(), false);
    for (const QDomElement& element : Helper::getChildren(definedNamesElement, QStringLiteral("definedName")))
    {
        bool ok = false;
        const size_t index = size_t(element.attribute(QStringLiteral("localSheetId")).toUInt(&ok));
        if (ok && index < existingSheetElements.size() && element.attribute(QStringLiteral("name")).compare(QString::fromLatin1(SHEET_MARKER_NAME), Qt::CaseInsensitive) == 0)
        {
            existingSheetHasMarker[index] = true;
            existingSheetMarkers[index] = Helper::readSheetMarker(element.text(), existingSheetElements[index].attribute(QStringLiteral("name")));
        }
    }

    QStringList sharedStrings;
    for (const QDomElement& relationship : getRelationships())
    {
        if (relationship.attribute(QStringLiteral("Type")).endsWith(QStringLiteral("/sharedStrings")))
        {
            if (const QByteArray* sharedStringsData = findFile(Helper::resolveTarget(workbookDirectory, relationship.attribute(QStringLiteral("Target")))))
            {
                sharedStrings = Helper::readSharedStrings(*sharedStringsData);
            }
            break;
        }
    }

    constexpr size_t NO_SHEET = size_t(-1);
    auto findSheetByName = [&existingSheetElements](const QString& name)
    {
        for (size_t i = 0; i < existingSheetElements.size(); ++i)
        {
            if (existingSheetElements[i].attribute(QStringLiteral("name")).compare(name, Qt::CaseInsensitive) == 0)
            {
                return i;
            }
        }
        return NO_SHEET;
    };
    auto getSheetPath = [&](size_t index)
    {
        const QDomElement relationship = findRelationshipById(Helper::getPrefixedAttribute(existingSheetElements[index], QStringLiteral("id"), nullptr));
        const bool isWorksheet = !relationship.isNull() && relationship.attribute(QStringLiteral("Type")) == QString::fromLatin1(Helper::WORKSHEET_RELATIONSHIP);
        return isWorksheet ? Helper::resolveTarget(workbookDirectory, relationship.attribute(QStringLiteral("Target"))) : QString();
    };
    auto isSheetOfOlderVersion = [&](size_t index, const Sheet& sheet)
    {
        const QByteArray* existingSheetData = existingSheetHasMarker[index] ? nullptr : findFile(getSheetPath(index));
        return existingSheetData && Helper::hasSameFirstCells(Helper::readFirstCells(*existingSheetData, sharedStrings), sheet);
    };

    // Existing sheet, which is replaced, and the name of the written sheet
    std::vector<std::pair<size_t, QString>> targetSheets;
    std::map<QString, QString> renamedSheets;
    std::set<QString> newSheetNames;
    for (const Sheet& sheet : m_sheets)
    {
        size_t index = NO_SHEET;
        const size_t sameNameIndex = findSheetByName(sheet.name);
        if (sameNameIndex != NO_SHEET && getSheetPath(sameNameIndex).isEmpty())
        {
            return fail(PDFTranslationContext::tr("The sheet '%1' of the workbook is not a worksheet, it can't be updated.").arg(sheet.name));
        }

        for (size_t i = 0; i < existingSheetMarkers.size() && index == NO_SHEET; ++i)
        {
            if (!existingSheetMarkers[i].isEmpty() && existingSheetMarkers[i].compare(sheet.name, Qt::CaseInsensitive) == 0 && !getSheetPath(i).isEmpty())
            {
                index = i;
            }
        }

        if (index == NO_SHEET && sameNameIndex != NO_SHEET && isSheetOfOlderVersion(sameNameIndex, sheet))
        {
            index = sameNameIndex;
        }

        QString name = sheet.name;
        for (int i = 2; index == NO_SHEET && findSheetByName(name) != NO_SHEET; ++i)
        {
            // The name is used by a sheet of the user, the sheet is written under a free name.
            // The markers can be lost (a workbook saved by another program), so the sheet
            // written by the last update is recognized by its title and header too.
            const QString suffix = QString(" (%1)").arg(i);
            name = sheet.name.left(31 - suffix.size()).trimmed() + suffix;

            const bool isOwnName = newSheetNames.count(name.toCaseFolded()) ||
                                   std::any_of(m_sheets.cbegin(), m_sheets.cend(), [&name](const Sheet& item) { return item.name.compare(name, Qt::CaseInsensitive) == 0; });
            if (isOwnName)
            {
                // Another sheet of this workbook, try the next number
                name = sheet.name;
                continue;
            }

            const size_t renamedIndex = findSheetByName(name);
            if (renamedIndex != NO_SHEET && isSheetOfOlderVersion(renamedIndex, sheet))
            {
                index = renamedIndex;
            }
        }

        if (index != NO_SHEET)
        {
            name = existingSheetElements[index].attribute(QStringLiteral("name"));
        }
        if (name.compare(sheet.name, Qt::CaseInsensitive) != 0)
        {
            renamedSheets[sheet.name.toCaseFolded()] = name;
        }
        newSheetNames.insert(name.toCaseFolded());
        targetSheets.emplace_back(index, name);
    }

    for (size_t i = 0; i < m_sheets.size(); ++i)
    {
        const auto& [existingSheetIndex, sheetName] = targetSheets[i];

        QByteArray sheetData;
        if (renamedSheets.empty())
        {
            sheetData = createSheet(m_sheets[i], styleOffset);
        }
        else
        {
            // Own formulas refer to the sheets under their new names
            Sheet sheet = m_sheets[i];
            for (Row& row : sheet.rows)
            {
                for (Cell& cell : row)
                {
                    if (cell.type == Cell::Type::Formula)
                    {
                        cell.text = Helper::replaceSheetNames(cell.text, renamedSheets);
                    }
                }
            }
            sheetData = createSheet(sheet, styleOffset);
        }

        if (existingSheetIndex != NO_SHEET)
        {
            const QString sheetPath = getSheetPath(existingSheetIndex);
            setFile(sheetPath, sheetData);
            setContentTypeOverride(sheetPath, QString::fromLatin1(Helper::WORKSHEET_CONTENT_TYPE));

            // Drawings, comments and tables of the old sheet are not referenced by the new sheet
            removeFile(Helper::getRelationshipsPath(sheetPath));
        }
        else
        {
            QString target;
            for (int i = 1; target.isEmpty() || findFile(workbookDirectory + target); ++i)
            {
                target = QString("worksheets/sheet%1.xml").arg(i);
            }

            const QString sheetPath = workbookDirectory + target;
            const QString id = addRelationship(QString::fromLatin1(Helper::WORKSHEET_RELATIONSHIP), target);
            setFile(sheetPath, sheetData);
            setContentTypeOverride(sheetPath, QString::fromLatin1(Helper::WORKSHEET_CONTENT_TYPE));

            QDomElement sheetElement = Helper::createElement(workbookDocument, sheetsElement, QStringLiteral("sheet"));
            sheetElement.setAttribute(QStringLiteral("name"), sheetName);
            sheetElement.setAttribute(QStringLiteral("sheetId"), QString::number(++maximalSheetId));
            if (!isRelationshipIdNamespaceDeclared)
            {
                sheetElement.setAttribute(relationshipIdNamespaceName, QString::fromLatin1(Helper::RELATIONSHIPS_NAMESPACE));
            }
            sheetElement.setAttribute(relationshipIdAttributeName, id);
            sheetsElement.appendChild(sheetElement);
        }
    }

    // Defined names - own names replace the global names of the same name, own
    // names of the earlier updates, which are not written now, are set to 0. The
    // written sheets are marked by a name local to the sheet.
    if (definedNamesElement.isNull() && (!m_definedNames.empty() || !m_sheets.empty()))
    {
        definedNamesElement = Helper::createElement(workbookDocument, workbookElement, QStringLiteral("definedNames"));
        QDomElement previousElement = sheetsElement;
        for (const QString& name : { QStringLiteral("functionGroups"), QStringLiteral("externalReferences") })
        {
            QDomElement element = Helper::getChild(workbookElement, name);
            if (!element.isNull())
            {
                previousElement = element;
            }
        }
        workbookElement.insertAfter(definedNamesElement, previousElement);
    }

    if (!definedNamesElement.isNull())
    {
        auto isOwnName = [this](const QString& name)
        {
            return std::any_of(m_definedNames.cbegin(), m_definedNames.cend(), [&name](const DefinedName& definedName) { return definedName.name.compare(name, Qt::CaseInsensitive) == 0; });
        };

        // Markers of the written sheets (index of the sheet -> value of the marker)
        std::map<int, QString> sheetMarkers;
        const std::vector<QDomElement> sheetElements = Helper::getChildren(sheetsElement, QStringLiteral("sheet"));
        for (size_t i = 0; i < m_sheets.size(); ++i)
        {
            const QString& sheetName = targetSheets[i].second;
            auto it = std::find_if(sheetElements.cbegin(), sheetElements.cend(), [&sheetName](const QDomElement& element) { return element.attribute(QStringLiteral("name")) == sheetName; });
            Q_ASSERT(it != sheetElements.cend());
            sheetMarkers[int(std::distance(sheetElements.cbegin(), it))] = Helper::createSheetMarker(m_sheets[i].name, sheetName);
        }

        for (QDomElement element : Helper::getChildren(definedNamesElement, QStringLiteral("definedName")))
        {
            if (element.hasAttribute(QStringLiteral("localSheetId")))
            {
                if (element.attribute(QStringLiteral("name")).compare(QString::fromLatin1(SHEET_MARKER_NAME), Qt::CaseInsensitive) == 0 &&
                    sheetMarkers.count(element.attribute(QStringLiteral("localSheetId")).toInt()))
                {
                    // Written again below
                    definedNamesElement.removeChild(element);
                }
                continue;
            }

            if (isOwnName(element.attribute(QStringLiteral("name"))))
            {
                definedNamesElement.removeChild(element);
            }
            else if (element.attribute(QStringLiteral("comment")) == QString::fromLatin1(DEFINED_NAME_COMMENT))
            {
                while (element.hasChildNodes())
                {
                    element.removeChild(element.firstChild());
                }
                element.appendChild(workbookDocument.createTextNode(QStringLiteral("0")));
            }
        }

        for (DefinedName definedName : m_definedNames)
        {
            auto it = renamedSheets.find(definedName.sheet.toCaseFolded());
            if (it != renamedSheets.cend())
            {
                definedName.sheet = it->second;
            }

            QDomElement element = Helper::createElement(workbookDocument, definedNamesElement, QStringLiteral("definedName"));
            element.setAttribute(QStringLiteral("name"), definedName.name);
            element.setAttribute(QStringLiteral("comment"), QString::fromLatin1(DEFINED_NAME_COMMENT));
            element.appendChild(workbookDocument.createTextNode(getDefinedNameReference(definedName)));
            definedNamesElement.appendChild(element);
        }

        for (const auto& [sheetIndex, marker] : sheetMarkers)
        {
            QDomElement element = Helper::createElement(workbookDocument, definedNamesElement, QStringLiteral("definedName"));
            element.setAttribute(QStringLiteral("name"), QString::fromLatin1(SHEET_MARKER_NAME));
            element.setAttribute(QStringLiteral("localSheetId"), QString::number(sheetIndex));
            element.setAttribute(QStringLiteral("hidden"), QStringLiteral("1"));
            element.appendChild(workbookDocument.createTextNode(marker));
            definedNamesElement.appendChild(element);
        }
    }

    // Calculation chain refers to the cells of the old sheets, the spreadsheet creates it again
    for (QDomElement relationship : getRelationships())
    {
        if (relationship.attribute(QStringLiteral("Type")).endsWith(QStringLiteral("/calcChain")))
        {
            const QString calculationChainPath = Helper::resolveTarget(workbookDirectory, relationship.attribute(QStringLiteral("Target")));
            removeFile(calculationChainPath);
            removeContentTypeOverride(calculationChainPath);
            relationshipsElement.removeChild(relationship);
        }
    }

    // All formulas are calculated again, when the workbook is opened
    QDomElement calculationElement = Helper::getChild(workbookElement, QStringLiteral("calcPr"));
    if (calculationElement.isNull())
    {
        calculationElement = Helper::createElement(workbookDocument, workbookElement, QStringLiteral("calcPr"));
        QDomElement previousElement = sheetsElement;
        for (const QString& name : { QStringLiteral("functionGroups"), QStringLiteral("externalReferences"), QStringLiteral("definedNames") })
        {
            QDomElement element = Helper::getChild(workbookElement, name);
            if (!element.isNull())
            {
                previousElement = element;
            }
        }
        workbookElement.insertAfter(calculationElement, previousElement);
    }
    calculationElement.setAttribute(QStringLiteral("fullCalcOnLoad"), QStringLiteral("1"));

    *findFile(workbookPath) = workbookDocument.toByteArray(-1);
    *findFile(workbookRelationshipsPath) = workbookRelationshipsDocument.toByteArray(-1);
    *findFile(QStringLiteral("[Content_Types].xml")) = contentTypesDocument.toByteArray(-1);

    // Content types must be the first file of the package
    std::stable_partition(files.begin(), files.end(), [](const auto& file) { return file.first == QStringLiteral("[Content_Types].xml"); });
    data = PDFDocxExporter::createZipArchive(files, compress);
    return true;
}

bool PDFXlsxWorkbook::writeFile(const QString& fileName, bool updateExisting, QString* errorMessage) const
{
    QByteArray data;
    if (updateExisting && QFile::exists(fileName))
    {
        QFile existingFile(fileName);
        if (!existingFile.open(QFile::ReadOnly))
        {
            if (errorMessage)
            {
                *errorMessage = PDFTranslationContext::tr("Can't read the file '%1': %2").arg(QDir::toNativeSeparators(fileName), existingFile.errorString());
            }
            return false;
        }

        QString updateErrorMessage;
        if (!update(existingFile.readAll(), data, &updateErrorMessage))
        {
            if (errorMessage)
            {
                *errorMessage = PDFTranslationContext::tr("Can't update the workbook '%1': %2").arg(QDir::toNativeSeparators(fileName), updateErrorMessage);
            }
            return false;
        }
    }
    else
    {
        data = create();
    }

    QSaveFile file(fileName);
    if (!file.open(QFile::WriteOnly) || file.write(data) != data.size() || !file.commit())
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("Can't write the file '%1': %2").arg(QDir::toNativeSeparators(fileName), file.errorString());
        }
        return false;
    }

    return true;
}

}   // namespace pdf
