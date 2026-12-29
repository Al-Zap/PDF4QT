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

#include "pdfsubmittalpackage.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentmanipulator.h"
#include "pdfdocumentreader.h"
#include "pdfoutline.h"
#include "pdfaction.h"
#include "pdfconstants.h"
#include "pdfutils.h"
#include "pdfencoding.h"
#include "pdfstreamfilters.h"

#include <QFileInfo>
#include <QRegularExpression>

#include <set>

#include "pdfdbgheap.h"

namespace pdf
{

/// Layout and drawing of the cover page of the submittal package
class PDFSubmittalPackageHelper
{
public:
    PDFSubmittalPackageHelper() = delete;

    /// Size of the cover page (US Letter)
    static constexpr PDFReal PAGE_WIDTH = 612.0;
    static constexpr PDFReal PAGE_HEIGHT = 792.0;
    static constexpr PDFReal MARGIN = 54.0;
    static constexpr PDFReal ROW_HEIGHT = 18.0;
    static constexpr PDFReal TABLE_HEADER_HEIGHT = 22.0;
    static constexpr PDFReal CONTENTS_TITLE_SPACE = 22.0;
    static constexpr PDFReal CONTENTS_TITLE_HEIGHT = 24.0;

    /// Content stream of a cover page, written in the coordinate system of the
    /// layout (origin at the top left corner, y axis downwards, points). The text
    /// uses the standard fonts Helvetica (/F1) and Helvetica-Bold (/F2), so it is
    /// searchable and does not depend on the fonts of the system.
    class Content
    {
    public:
        static QByteArray number(PDFReal value)
        {
            return QByteArray::number(value, 'f', 2);
        }

        static QByteArray color(const QColor& color, bool stroke)
        {
            return number(color.redF()) + " " + number(color.greenF()) + " " + number(color.blueF()) + (stroke ? " RG\n" : " rg\n");
        }

        void text(PDFReal x, PDFReal baseline, bool bold, PDFReal fontSize, const QString& string, const QColor& textColor = Qt::black)
        {
            const QByteArray encoded = PDFEncoding::convertToEncoding(PDFPageStamper::getRepresentableText(string), PDFEncoding::Encoding::WinAnsi);
            QByteArray literal = "(";
            for (const char character : encoded)
            {
                const unsigned char code = static_cast<unsigned char>(character);
                if (character == '(' || character == ')' || character == '\\')
                {
                    literal.append('\\');
                    literal.append(character);
                }
                else if (code < 32 || code >= 127)
                {
                    literal.append('\\');
                    literal.append(QByteArray::number(code, 8).rightJustified(3, '0'));
                }
                else
                {
                    literal.append(character);
                }
            }
            literal.append(')');

            data += color(textColor, false);
            data += "BT " + QByteArray(bold ? "/F2 " : "/F1 ") + number(fontSize) + " Tf " + number(x) + " " + number(PAGE_HEIGHT - baseline) + " Td " + literal + " Tj ET\n";
        }

        /// Writes a single line of text into the cell (elided), vertically centered
        void cell(const QRectF& rect, Qt::Alignment alignment, bool bold, PDFReal fontSize, const QString& string, const QColor& textColor = Qt::black)
        {
            const QString elided = elide(string.simplified(), bold, fontSize, rect.width());
            const PDFReal width = getWidth(elided, bold, fontSize);
            PDFReal x = rect.left();
            if (alignment.testFlag(Qt::AlignRight))
            {
                x = rect.right() - width;
            }
            else if (alignment.testFlag(Qt::AlignHCenter))
            {
                x = rect.center().x() - width * 0.5;
            }
            text(x, rect.center().y() + fontSize * 0.36, bold, fontSize, elided, textColor);
        }

        void line(QPointF from, QPointF to, PDFReal width)
        {
            data += "0 0 0 RG " + number(width) + " w " + number(from.x()) + " " + number(PAGE_HEIGHT - from.y()) + " m " + number(to.x()) + " " + number(PAGE_HEIGHT - to.y()) + " l S\n";
        }

        void fillRect(const QRectF& rect, const QColor& fillColor)
        {
            data += color(fillColor, false);
            data += number(rect.left()) + " " + number(PAGE_HEIGHT - rect.bottom()) + " " + number(rect.width()) + " " + number(rect.height()) + " re f\n";
        }

        QByteArray data;
    };

    static PDFReal getWidth(const QString& text, bool bold, PDFReal fontSize)
    {
        return PDFPageStamper::getTextWidth(bold ? PDFStampFont::HelveticaBold : PDFStampFont::Helvetica, text, fontSize);
    }

    /// Returns the text shortened by an ellipsis, so it fits into the width
    static QString elide(const QString& text, bool bold, PDFReal fontSize, PDFReal width)
    {
        if (getWidth(text, bold, fontSize) <= width)
        {
            return text;
        }

        const QString ellipsis = QStringLiteral("...");
        QString result = text;
        while (!result.isEmpty() && getWidth(result + ellipsis, bold, fontSize) > width)
        {
            result.chop(1);
        }
        return result.trimmed() + ellipsis;
    }

    /// Splits the text into lines, which fit into the width (words longer than the width are elided)
    static QStringList wrap(const QString& text, bool bold, PDFReal fontSize, PDFReal width)
    {
        QStringList lines;
        for (const QString& paragraph : text.split(QChar('\n')))
        {
            QString line;
            for (const QString& word : paragraph.simplified().split(QChar(' '), Qt::SkipEmptyParts))
            {
                const QString candidate = line.isEmpty() ? word : line + QChar(' ') + word;
                if (line.isEmpty() || getWidth(candidate, bold, fontSize) <= width)
                {
                    line = candidate;
                }
                else
                {
                    lines << elide(line, bold, fontSize, width);
                    line = word;
                }
            }
            lines << elide(line, bold, fontSize, width);
        }
        return lines;
    }

    /// Label and value rows of the project on the cover page
    static std::vector<std::pair<QString, QString>> getProjectRows(const PDFSubmittalSettings& settings)
    {
        std::vector<std::pair<QString, QString>> rows;
        auto addRow = [&rows](const QString& label, const QString& value)
        {
            if (!value.trimmed().isEmpty())
            {
                rows.emplace_back(label, value.simplified());
            }
        };

        addRow(PDFSubmittalPackage::tr("Project"), settings.projectName);
        addRow(PDFSubmittalPackage::tr("Project No."), settings.projectNumber);
        addRow(PDFSubmittalPackage::tr("Submitted to"), settings.submittedTo);
        addRow(PDFSubmittalPackage::tr("Submitted by"), settings.submittedBy);
        if (settings.date.isValid())
        {
            addRow(PDFSubmittalPackage::tr("Date"), QLocale().toString(settings.date, QLocale::LongFormat));
        }
        return rows;
    }

    /// Draws the header of the first cover page (title, project, notes and the
    /// title of the contents), or only measures it, when the content is nullptr.
    /// Returns the top of the table of the contents.
    /// \param content Content (can be nullptr)
    /// \param settings Settings
    /// \param isNotesCut Set to true, when the notes do not fit onto the page (can be nullptr)
    static PDFReal drawHeader(Content* content, const PDFSubmittalSettings& settings, bool* isNotesCut = nullptr)
    {
        const PDFReal left = MARGIN;
        const PDFReal right = PAGE_WIDTH - MARGIN;
        PDFReal y = MARGIN;

        const QString title = settings.title.trimmed().isEmpty() ? PDFSubmittalPackage::tr("Lighting Fixture Submittal") : settings.title.simplified();
        if (content)
        {
            content->cell(QRectF(left, y, right - left, 28.0), Qt::AlignLeft, true, 22.0, title);
            content->line(QPointF(left, y + 34.0), QPointF(right, y + 34.0), 1.5);
        }
        y += 50.0;

        for (const auto& row : getProjectRows(settings))
        {
            if (content)
            {
                content->cell(QRectF(left, y, 100.0, 16.0), Qt::AlignLeft, true, 10.0, row.first);
                content->cell(QRectF(left + 100.0, y, right - left - 100.0, 16.0), Qt::AlignLeft, false, 10.0, row.second);
            }
            y += 17.0;
        }

        const QString notes = settings.notes.trimmed();
        if (!notes.isEmpty())
        {
            constexpr PDFReal lineHeight = 13.0;
            y += 8.0;

            // Notes can fill the first page (the title of the contents and one row stay below
            // them), the other rows of the contents continue on the next page
            const PDFReal notesHeight = getTableBottom() - y - CONTENTS_TITLE_SPACE - CONTENTS_TITLE_HEIGHT - TABLE_HEADER_HEIGHT - ROW_HEIGHT;
            QStringList lines = wrap(notes, false, 10.0, right - left);
            const qsizetype maximalLineCount = qMax(qsizetype(0), qsizetype(notesHeight / lineHeight));
            if (isNotesCut)
            {
                *isNotesCut = lines.size() > maximalLineCount;
            }
            lines = lines.mid(0, maximalLineCount);
            for (const QString& line : lines)
            {
                if (content)
                {
                    content->cell(QRectF(left, y, right - left, lineHeight), Qt::AlignLeft, false, 10.0, line);
                }
                y += lineHeight;
            }
        }

        y += CONTENTS_TITLE_SPACE;
        if (content)
        {
            content->cell(QRectF(left, y, right - left, 18.0), Qt::AlignLeft, true, 12.0, PDFSubmittalPackage::tr("Contents"));
        }
        y += CONTENTS_TITLE_HEIGHT;
        return y;
    }

    /// Returns the bottom of the table of the contents
    static PDFReal getTableBottom() { return PAGE_HEIGHT - MARGIN - 6.0; }

    /// Returns the number of the rows on the first page and on the further pages
    static std::pair<int, int> getRowsPerPage(const PDFSubmittalSettings& settings)
    {
        const PDFReal tableTop = drawHeader(nullptr, settings);
        const int firstPageRows = qMax(0, int((getTableBottom() - tableTop - TABLE_HEADER_HEIGHT) / ROW_HEIGHT));
        const int otherPageRows = qMax(1, int((getTableBottom() - MARGIN - TABLE_HEADER_HEIGHT) / ROW_HEIGHT));
        return { firstPageRows, otherPageRows };
    }

    /// Returns the number of the cover pages for the given number of the rows of the contents
    static PDFInteger getCoverPageCount(const PDFSubmittalSettings& settings, size_t rowCount)
    {
        const auto [firstPageRows, otherPageRows] = getRowsPerPage(settings);
        if (rowCount <= size_t(firstPageRows))
        {
            return 1;
        }
        const size_t remaining = rowCount - size_t(firstPageRows);
        return 1 + PDFInteger((remaining + size_t(otherPageRows) - 1) / size_t(otherPageRows));
    }

    /// Columns of the table of the contents (left edges) and its right edge
    static std::array<PDFReal, 5> getColumns()
    {
        const PDFReal left = MARGIN;
        const PDFReal right = PAGE_WIDTH - MARGIN;
        return { left, left + 66.0, left + 320.0, right - 70.0, right };
    }

    static QRectF getCell(int column, PDFReal y, PDFReal height)
    {
        const std::array<PDFReal, 5> columns = getColumns();
        return QRectF(columns[column] + 4.0, y, columns[column + 1] - columns[column] - 8.0, height);
    }

    static void drawTableHeader(Content* content, PDFReal y)
    {
        const std::array<PDFReal, 5> columns = getColumns();
        content->cell(getCell(0, y, 16.0), Qt::AlignLeft, true, 10.0, PDFSubmittalPackage::tr("Type"));
        content->cell(getCell(1, y, 16.0), Qt::AlignLeft, true, 10.0, PDFSubmittalPackage::tr("Description"));
        content->cell(getCell(2, y, 16.0), Qt::AlignLeft, true, 10.0, PDFSubmittalPackage::tr("Cut sheets"));
        content->cell(getCell(3, y, 16.0), Qt::AlignRight, true, 10.0, PDFSubmittalPackage::tr("Page"));
        content->line(QPointF(columns[0], y + 18.0), QPointF(columns[4], y + 18.0), 1.0);
    }

    /// Draws a row of the contents
    static void drawRow(Content* content, PDFReal y, size_t rowIndex, const PDFSubmittalPackage::Entry& entry)
    {
        const std::array<PDFReal, 5> columns = getColumns();
        if (rowIndex % 2 == 1)
        {
            content->fillRect(QRectF(columns[0], y, columns[4] - columns[0], ROW_HEIGHT), QColor(240, 240, 240));
        }

        QStringList fileNames;
        for (const QString& file : entry.files)
        {
            fileNames << QFileInfo(file).completeBaseName();
        }

        content->cell(getCell(0, y, ROW_HEIGHT), Qt::AlignLeft, true, 10.0, entry.type);
        content->cell(getCell(1, y, ROW_HEIGHT), Qt::AlignLeft, false, 9.0, entry.description);
        content->cell(getCell(2, y, ROW_HEIGHT), Qt::AlignLeft, false, 9.0, fileNames.join(QStringLiteral(", ")));

        if (entry.pageCount > 0)
        {
            content->cell(getCell(3, y, ROW_HEIGHT), Qt::AlignRight, true, 10.0, PDFSubmittalPackage::getPageRangeText(entry));
        }
        else
        {
            content->cell(getCell(3, y, ROW_HEIGHT), Qt::AlignRight, false, 9.0, PDFSubmittalPackage::tr("Not attached"), QColor(192, 0, 0));
        }
    }

    /// Draws the page number of a cover page at the position of the page numbers of the stamps
    static void drawPageNumber(Content* content, const PDFSubmittalSettings& settings, const QString& text)
    {
        const PDFReal margin = settings.stampMargin;
        const PDFReal fontSize = settings.smallFontSize;
        const PDFReal height = fontSize * 1.2;
        const PDFHeaderFooterSettings::Position position = settings.pageNumberPosition;
        const bool isHeader = position == PDFHeaderFooterSettings::HeaderLeft || position == PDFHeaderFooterSettings::HeaderCenter || position == PDFHeaderFooterSettings::HeaderRight;

        Qt::Alignment alignment = Qt::AlignHCenter;
        switch (position)
        {
            case PDFHeaderFooterSettings::HeaderLeft:
            case PDFHeaderFooterSettings::FooterLeft:
                alignment = Qt::AlignLeft;
                break;
            case PDFHeaderFooterSettings::HeaderRight:
            case PDFHeaderFooterSettings::FooterRight:
                alignment = Qt::AlignRight;
                break;
            default:
                break;
        }

        const QRectF rect(margin, isHeader ? margin : PAGE_HEIGHT - margin - height, PAGE_WIDTH - 2.0 * margin, height);
        content->cell(rect, alignment, false, fontSize, text);
    }

    /// Creates the font dictionary of the cover pages (standard fonts, WinAnsiEncoding)
    static PDFObject createFontResources(PDFDocumentBuilder* builder)
    {
        auto createFont = [builder](PDFStampFont font)
        {
            PDFObjectFactory factory;
            factory.beginDictionary();
            factory.beginDictionaryItem("Type");
            factory << WrapName("Font");
            factory.endDictionaryItem();
            factory.beginDictionaryItem("Subtype");
            factory << WrapName("Type1");
            factory.endDictionaryItem();
            factory.beginDictionaryItem("BaseFont");
            factory << WrapName(PDFPageStamper::getFontName(font));
            factory.endDictionaryItem();
            factory.beginDictionaryItem("Encoding");
            factory << WrapName("WinAnsiEncoding");
            factory.endDictionaryItem();
            factory.endDictionary();
            return builder->addObject(factory.takeObject());
        };

        const PDFObjectReference regular = createFont(PDFStampFont::Helvetica);
        const PDFObjectReference bold = createFont(PDFStampFont::HelveticaBold);

        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Font");
        factory.beginDictionary();
        factory.beginDictionaryItem("F1");
        factory << regular;
        factory.endDictionaryItem();
        factory.beginDictionaryItem("F2");
        factory << bold;
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endDictionaryItem();
        factory.endDictionary();
        return factory.takeObject();
    }

    /// Text with the braces escaped for the variables of the stamps
    static QString escapeVariables(const QString& text)
    {
        QString result = text;
        result.replace(QStringLiteral("{"), QStringLiteral("{{"));
        return result;
    }

    /// Splits the text into uppercase alphanumeric words
    static QStringList getWords(const QString& text)
    {
        static const QRegularExpression separator(QStringLiteral("[^A-Z0-9]+"));
        return text.toUpper().split(separator, Qt::SkipEmptyParts);
    }

    /// Returns true, if the type contains all words of the other type and some more ("A-1" contains "A")
    static bool isTypeExtended(const QString& type, const QString& otherType)
    {
        const QStringList words = getWords(type);
        const QStringList otherWords = getWords(otherType);
        return !otherWords.isEmpty() && words.size() > otherWords.size() &&
               std::search(words.cbegin(), words.cend(), otherWords.cbegin(), otherWords.cend()) != words.cend();
    }
};

PDFSubmittalSettings::PDFSubmittalSettings() :
    title(PDFSubmittalPackage::tr("Lighting Fixture Submittal")),
    date(QDate::currentDate()),
    typeStampText(PDFSubmittalPackage::tr("TYPE {type}")),
    pageNumberText(PDFSubmittalPackage::tr("Page {page} of {pages}"))
{

}

QString PDFSubmittalPackage::getTypeStampText(const PDFSubmittalSettings& settings, const PDFSubmittalItem& item)
{
    QString text = settings.typeStampText;
    text.replace(QStringLiteral("{type}"), item.type.simplified());
    text.replace(QStringLiteral("{description}"), item.description.simplified());
    return text;
}

QString PDFSubmittalPackage::getProjectStampText(const PDFSubmittalSettings& settings)
{
    const QString name = settings.projectName.simplified();
    const QString number = settings.projectNumber.simplified();
    if (!name.isEmpty() && !number.isEmpty())
    {
        return tr("%1 (%2)").arg(name, number);
    }
    return name.isEmpty() ? number : name;
}

QString PDFSubmittalPackage::getPageRangeText(const Entry& entry)
{
    if (entry.pageCount <= 0 || entry.firstPageIndex < 0)
    {
        return QString();
    }

    if (entry.pageCount == 1)
    {
        return QString::number(entry.firstPageIndex + 1);
    }

    return QStringLiteral("%1-%2").arg(entry.firstPageIndex + 1).arg(entry.firstPageIndex + entry.pageCount);
}

int PDFSubmittalPackage::getFileMatchScore(const QString& type, const QString& fileName)
{
    const QStringList typeWords = PDFSubmittalPackageHelper::getWords(type);
    if (typeWords.isEmpty())
    {
        return 0;
    }

    const QString joinedType = typeWords.join(QString());
    const QStringList words = PDFSubmittalPackageHelper::getWords(QFileInfo(fileName).completeBaseName());

    auto isTypeWord = [](const QString& word)
    {
        return word == QLatin1String("TYPE") || word == QLatin1String("TYP");
    };

    int score = 0;
    for (qsizetype i = 0; i < words.size(); ++i)
    {
        // Type written as one word ("A1E" for "A1-E", "TYPEA1")
        const QString& word = words[i];
        int wordCount = 0;
        bool afterTypeWord = false;
        if (word == joinedType)
        {
            wordCount = 1;
        }
        else if ((word == QLatin1String("TYPE") + joinedType) || (word == QLatin1String("TYP") + joinedType))
        {
            wordCount = 1;
            afterTypeWord = true;
        }
        else if (i + typeWords.size() <= words.size() && std::equal(typeWords.cbegin(), typeWords.cend(), words.cbegin() + i))
        {
            wordCount = int(typeWords.size());
        }

        if (wordCount == 0)
        {
            continue;
        }

        afterTypeWord = afterTypeWord || (i > 0 && isTypeWord(words[i - 1]));
        if (afterTypeWord)
        {
            score = qMax(score, 3);
        }
        else if (i == 0)
        {
            score = qMax(score, 2);
        }
        else
        {
            score = qMax(score, 1);
        }
    }

    return score;
}

QStringList PDFSubmittalPackage::findFiles(const QString& type, const QStringList& files, const QStringList& otherTypes)
{
    QStringList extendedTypes;
    for (const QString& otherType : otherTypes)
    {
        if (PDFSubmittalPackageHelper::isTypeExtended(otherType, type))
        {
            extendedTypes << otherType;
        }
    }

    std::vector<std::pair<QString, int>> matches;
    int bestScore = 0;
    for (const QString& file : files)
    {
        const int score = getFileMatchScore(type, file);
        const bool isFileOfExtendedType = std::any_of(extendedTypes.cbegin(), extendedTypes.cend(), [&](const QString& extendedType) { return getFileMatchScore(extendedType, file) >= score; });
        if (score > 0 && !isFileOfExtendedType)
        {
            matches.emplace_back(file, score);
            bestScore = qMax(bestScore, score);
        }
    }

    const int minimalScore = bestScore >= 2 ? 2 : 1;
    QStringList result;
    for (const auto& match : matches)
    {
        if (match.second >= minimalScore)
        {
            result << match.first;
        }
    }

    std::sort(result.begin(), result.end(), [](const QString& l, const QString& r) { return PDFStringUtils::isNaturallyLess(QFileInfo(l).fileName(), QFileInfo(r).fileName()); });
    return result;
}

PDFSubmittalPackage::Result PDFSubmittalPackage::build(const PDFSubmittalSettings& settings, const PDFSubmittalItems& items, const ProgressCallback& progress)
{
    // Unique files in the order of the package
    QStringList files;
    std::set<QString> uniqueFiles;
    for (const PDFSubmittalItem& item : items)
    {
        for (const QString& file : item.files)
        {
            if (uniqueFiles.insert(file).second)
            {
                files << file;
            }
        }
    }

    QStringList warnings;
    std::map<QString, PDFDocument> documents;
    for (int i = 0; i < files.size(); ++i)
    {
        const QString& file = files[i];
        if (progress && !progress(i, int(files.size()), file))
        {
            Result result;
            result.errorMessage = tr("The submittal package was cancelled.");
            return result;
        }

        auto getPassword = [](bool* ok) -> QString
        {
            *ok = false;
            return QString();
        };

        PDFDocumentReader reader(nullptr, getPassword, true, false);
        PDFDocument document = reader.readFromFile(file);
        switch (reader.getReadingResult())
        {
            case PDFDocumentReader::Result::OK:
                documents.emplace(file, std::move(document));
                break;

            case PDFDocumentReader::Result::Cancelled:
                warnings << tr("%1 is protected by a password and was left out.").arg(QFileInfo(file).fileName());
                break;

            default:
                warnings << tr("%1 could not be read and was left out: %2").arg(QFileInfo(file).fileName(), reader.getErrorMessage());
                break;
        }
    }

    if (progress)
    {
        progress(int(files.size()), int(files.size()), QString());
    }

    std::map<QString, const PDFDocument*> documentPointers;
    for (const auto& item : documents)
    {
        documentPointers[item.first] = &item.second;
    }

    Result result = build(settings, items, documentPointers);

    // Files, which could not be read, are already reported with the reason
    for (const QString& file : files)
    {
        if (!documents.count(file))
        {
            result.warnings.removeAll(tr("%1 could not be read and was left out.").arg(QFileInfo(file).fileName()));
        }
    }
    warnings << result.warnings;
    result.warnings = std::move(warnings);
    result.warnings.removeDuplicates();
    return result;
}

PDFSubmittalPackage::Result PDFSubmittalPackage::build(const PDFSubmittalSettings& settings, const PDFSubmittalItems& items, const std::map<QString, const PDFDocument*>& documents)
{
    Result result;

    // Documents of the files (each document once) and the entries of the items
    std::vector<const PDFDocument*> sourceDocuments;
    std::map<QString, int> documentIndices;
    std::vector<std::vector<int>> itemDocuments;
    PDFInteger cutSheetPageCount = 0;

    for (const PDFSubmittalItem& item : items)
    {
        Entry entry;
        entry.type = item.type.simplified();
        entry.description = item.description.simplified();
        std::vector<int> indices;

        for (const QString& file : item.files)
        {
            auto it = documents.find(file);
            if (it == documents.cend() || !it->second)
            {
                result.warnings << tr("%1 could not be read and was left out.").arg(QFileInfo(file).fileName());
                continue;
            }

            if (it->second->getCatalog()->getPageCount() == 0)
            {
                result.warnings << tr("%1 has no pages and was left out.").arg(QFileInfo(file).fileName());
                continue;
            }

            auto indexIt = documentIndices.find(file);
            if (indexIt == documentIndices.cend())
            {
                indexIt = documentIndices.emplace(file, int(sourceDocuments.size()) + 1).first;
                sourceDocuments.push_back(it->second);
            }

            indices.push_back(indexIt->second);
            entry.files << file;
            const PDFInteger pageCount = PDFInteger(it->second->getCatalog()->getPageCount());
            entry.pageCount += pageCount;
            cutSheetPageCount += pageCount;
        }

        if (entry.files.isEmpty() && !entry.type.isEmpty())
        {
            result.warnings << tr("Type %1 has no cut sheet.").arg(entry.type);
        }

        if (entry.files.isEmpty() && (!settings.listMissingItems || entry.type.isEmpty()))
        {
            continue;
        }

        result.entries.push_back(std::move(entry));
        itemDocuments.push_back(std::move(indices));
    }

    if (cutSheetPageCount == 0)
    {
        result.errorMessage = tr("No cut sheet could be put into the package. Attach a PDF file to at least one type.");
        return result;
    }

    // Cover pages and the page ranges of the entries
    result.coverPageCount = settings.coverPage ? PDFSubmittalPackageHelper::getCoverPageCount(settings, result.entries.size()) : 0;
    const PDFInteger totalPageCount = result.coverPageCount + cutSheetPageCount;
    PDFInteger pageIndex = result.coverPageCount;
    for (size_t i = 0; i < result.entries.size(); ++i)
    {
        Entry& entry = result.entries[i];
        entry.firstPageIndex = entry.pageCount > 0 ? pageIndex : -1;
        for (int documentIndex : itemDocuments[i])
        {
            entry.fileFirstPageIndices.push_back(pageIndex);
            pageIndex += PDFInteger(sourceDocuments[documentIndex - 1]->getCatalog()->getPageCount());
        }
    }

    // Cover pages
    const QSizeF coverSize(PDFSubmittalPackageHelper::PAGE_WIDTH, PDFSubmittalPackageHelper::PAGE_HEIGHT);
    std::vector<std::vector<std::pair<size_t, QRectF>>> coverRows(result.coverPageCount);
    PDFDocument coverDocument;
    if (result.coverPageCount > 0)
    {
        PDFDocumentBuilder coverBuilder;
        const auto [firstPageRows, otherPageRows] = PDFSubmittalPackageHelper::getRowsPerPage(settings);
        size_t row = 0;
        PDFStampVariables variables;
        variables.startPageNumber = 1;

        const PDFObject resources = PDFSubmittalPackageHelper::createFontResources(&coverBuilder);
        for (PDFInteger coverPage = 0; coverPage < result.coverPageCount; ++coverPage)
        {
            const PDFObjectReference pageReference = coverBuilder.appendPage(QRectF(QPointF(0.0, 0.0), coverSize));
            PDFSubmittalPackageHelper::Content content;

            bool isNotesCut = false;
            PDFReal y = coverPage == 0 ? PDFSubmittalPackageHelper::drawHeader(&content, settings, &isNotesCut) : PDFSubmittalPackageHelper::MARGIN;
            if (isNotesCut)
            {
                result.warnings << tr("The notes do not fit onto the cover page, their end was left out.");
            }
            PDFSubmittalPackageHelper::drawTableHeader(&content, y);
            y += PDFSubmittalPackageHelper::TABLE_HEADER_HEIGHT;

            const int rowCount = coverPage == 0 ? firstPageRows : otherPageRows;
            for (int i = 0; i < rowCount && row < result.entries.size(); ++i, ++row)
            {
                PDFSubmittalPackageHelper::drawRow(&content, y, row, result.entries[row]);
                const std::array<PDFReal, 5> columns = PDFSubmittalPackageHelper::getColumns();
                coverRows[coverPage].emplace_back(row, QRectF(columns[0], y, columns[4] - columns[0], PDFSubmittalPackageHelper::ROW_HEIGHT));
                y += PDFSubmittalPackageHelper::ROW_HEIGHT;
            }

            if (settings.pageNumbers)
            {
                const QString text = PDFPageStamper::expandVariables(settings.pageNumberText, variables, coverPage, totalPageCount, settings.title);
                PDFSubmittalPackageHelper::drawPageNumber(&content, settings, text);
            }

            QByteArray compressedContent = PDFFlateDecodeFilter::compress(content.data);
            PDFDictionaryBuilder contentDictionary;
            contentDictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(compressedContent.size()));
            contentDictionary.setEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createName("FlateDecode"));
            const PDFObjectReference contentReference = coverBuilder.addObject(PDFObject::createStream(PDFStream(std::move(contentDictionary), std::move(compressedContent))));

            PDFObjectFactory factory;
            factory.beginDictionary();
            factory.beginDictionaryItem("Contents");
            factory << contentReference;
            factory.endDictionaryItem();
            factory.beginDictionaryItem("Resources");
            factory << resources;
            factory.endDictionaryItem();
            factory.endDictionary();
            coverBuilder.mergeTo(pageReference, factory.takeObject());
        }

        coverDocument = coverBuilder.build();
    }

    // Assembly of the cover and of the cut sheets
    PDFDocumentManipulator manipulator;
    manipulator.setOutlineMode(PDFDocumentManipulator::OutlineMode::NoOutline);
    PDFDocumentManipulator::AssembledPages assembledPages;
    if (result.coverPageCount > 0)
    {
        manipulator.addDocument(0, &coverDocument);
        PDFDocumentManipulator::AssembledPages coverPages = PDFDocumentManipulator::createAllDocumentPages(0, &coverDocument);
        assembledPages.insert(assembledPages.end(), coverPages.cbegin(), coverPages.cend());
    }

    for (size_t i = 0; i < sourceDocuments.size(); ++i)
    {
        manipulator.addDocument(int(i + 1), sourceDocuments[i]);
    }

    for (const std::vector<int>& indices : itemDocuments)
    {
        for (int documentIndex : indices)
        {
            PDFDocumentManipulator::AssembledPages pages = PDFDocumentManipulator::createAllDocumentPages(documentIndex, sourceDocuments[documentIndex - 1]);
            assembledPages.insert(assembledPages.end(), pages.cbegin(), pages.cend());
        }
    }

    PDFOperationResult assembleResult = manipulator.assemble(assembledPages);
    if (!assembleResult)
    {
        result.errorMessage = assembleResult.getErrorMessage();
        return result;
    }

    PDFDocumentPointer document(new PDFDocument(manipulator.takeAssembledDocument()));

    // Stamps
    const bool projectWithType = settings.stampType && settings.stampProject && settings.typeStampPosition == settings.projectStampPosition;
    const QString projectText = PDFSubmittalPackageHelper::escapeVariables(getProjectStampText(settings));
    QMarginsF margins(settings.stampMargin, settings.stampMargin, settings.stampMargin, settings.stampMargin);
    qsizetype typeStampLineCount = 0;

    if (settings.stampType)
    {
        for (size_t i = 0; i < result.entries.size(); ++i)
        {
            const Entry& entry = result.entries[i];
            if (entry.pageCount == 0)
            {
                continue;
            }

            PDFSubmittalItem item;
            item.type = entry.type;
            item.description = entry.description;
            QString text = PDFSubmittalPackageHelper::escapeVariables(getTypeStampText(settings, item));
            if (projectWithType && !projectText.isEmpty())
            {
                text += QChar('\n') + projectText;
            }

            if (text.trimmed().isEmpty())
            {
                continue;
            }
            typeStampLineCount = qMax(typeStampLineCount, text.count(QChar('\n')) + 1);

            PDFHeaderFooterSettings stampSettings;
            stampSettings.texts[settings.typeStampPosition] = text;
            stampSettings.style.font = PDFStampFont::HelveticaBold;
            stampSettings.style.fontSize = settings.typeStampFontSize;
            stampSettings.style.color = settings.typeStampColor;
            stampSettings.margins = margins;

            std::vector<PDFInteger> pageIndices(entry.pageCount);
            std::iota(pageIndices.begin(), pageIndices.end(), entry.firstPageIndex);
            PDFPageStamper::Result stampResult = PDFPageStamper::addHeaderFooter(document.data(), stampSettings, std::move(pageIndices), false);
            if (!stampResult.isSuccess())
            {
                result.errorMessage = stampResult.errorMessage;
                return result;
            }
            if (stampResult.document)
            {
                document = stampResult.document;
            }
        }
    }

    PDFHeaderFooterSettings smallSettings;
    if (settings.stampProject && !projectWithType && !projectText.isEmpty())
    {
        smallSettings.texts[settings.projectStampPosition] = projectText;
    }
    PDFHeaderFooterSettings pageNumberSettings;
    if (settings.pageNumbers && !settings.pageNumberText.trimmed().isEmpty())
    {
        // Page numbers at the position of the type are written next to it, not over it
        const bool isWithType = typeStampLineCount > 0 && settings.pageNumberPosition == settings.typeStampPosition;
        QString& text = isWithType ? pageNumberSettings.texts[settings.pageNumberPosition] : smallSettings.texts[settings.pageNumberPosition];
        text = text.isEmpty() ? settings.pageNumberText : text + QChar('\n') + settings.pageNumberText;
    }
    const PDFReal typeStampHeight = PDFReal(typeStampLineCount) * settings.typeStampFontSize * 1.2;
    smallSettings.margins = margins;
    pageNumberSettings.margins = margins + QMarginsF(0.0, typeStampHeight, 0.0, typeStampHeight);

    for (PDFHeaderFooterSettings* stampSettings : { &smallSettings, &pageNumberSettings })
    {
        if (stampSettings->isEmpty())
        {
            continue;
        }

        stampSettings->style.font = PDFStampFont::Helvetica;
        stampSettings->style.fontSize = settings.smallFontSize;
        stampSettings->variables.startPageNumber = result.coverPageCount + 1;

        std::vector<PDFInteger> pageIndices(cutSheetPageCount);
        std::iota(pageIndices.begin(), pageIndices.end(), result.coverPageCount);
        PDFPageStamper::Result stampResult = PDFPageStamper::addHeaderFooter(document.data(), *stampSettings, std::move(pageIndices), false);
        if (!stampResult.isSuccess())
        {
            result.errorMessage = stampResult.errorMessage;
            return result;
        }
        if (stampResult.document)
        {
            document = stampResult.document;
        }
    }

    // Links of the contents, bookmarks and the document information
    PDFDocumentBuilder builder(document.data());
    const PDFCatalog* catalog = document->getCatalog();
    auto getPageReference = [catalog](PDFInteger index)
    {
        const PDFPage* page = (index >= 0 && size_t(index) < catalog->getPageCount()) ? catalog->getPage(index) : nullptr;
        return page ? page->getPageReference() : PDFObjectReference();
    };

    for (PDFInteger coverPage = 0; coverPage < result.coverPageCount; ++coverPage)
    {
        const PDFObjectReference pageReference = getPageReference(coverPage);
        for (const auto& [row, rect] : coverRows[coverPage])
        {
            const Entry& entry = result.entries[row];
            const PDFObjectReference targetReference = entry.pageCount > 0 ? getPageReference(entry.firstPageIndex) : PDFObjectReference();
            if (!pageReference.isValid() || !targetReference.isValid())
            {
                continue;
            }

            // Rows are in the coordinate system of Qt (y axis down)
            const QRectF linkRect(rect.left(), coverSize.height() - rect.bottom(), rect.width(), rect.height());
            const PDFObjectReference action = builder.createActionGoTo(PDFDestination::createFit(targetReference));
            const PDFObjectReference annotation = builder.createAnnotationLink(pageReference, linkRect, action, LinkHighlightMode::Invert);

            PDFObjectFactory factory;
            factory.beginDictionary();
            factory.beginDictionaryItem("Border");
            factory << std::initializer_list<PDFInteger>{ 0, 0, 0 };
            factory.endDictionaryItem();
            factory.endDictionary();
            builder.mergeTo(annotation, factory.takeObject());
        }
    }

    if (settings.bookmarks)
    {
        auto createItem = [](const QString& title, PDFObjectReference pageReference)
        {
            QSharedPointer<PDFOutlineItem> item(new PDFOutlineItem());
            item->setTitle(title);
            item->setAction(PDFActionPtr(new PDFActionGoTo(PDFDestination::createFit(pageReference), PDFDestination())));
            return item;
        };

        PDFOutlineItem root;
        if (result.coverPageCount > 0)
        {
            root.addChild(createItem(tr("Cover"), getPageReference(0)));
        }

        for (const Entry& entry : result.entries)
        {
            if (entry.pageCount == 0)
            {
                continue;
            }

            QString title = tr("Type %1").arg(entry.type);
            if (!entry.description.isEmpty())
            {
                QString description = entry.description;
                if (description.size() > 80)
                {
                    description = description.left(79) + QChar(0x2026);
                }
                title = tr("%1 - %2").arg(title, description);
            }

            QSharedPointer<PDFOutlineItem> item = createItem(title, getPageReference(entry.firstPageIndex));
            item->setFontBold(true);
            if (entry.files.size() > 1)
            {
                for (qsizetype i = 0; i < entry.files.size(); ++i)
                {
                    item->addChild(createItem(QFileInfo(entry.files[i]).completeBaseName(), getPageReference(entry.fileFirstPageIndices[i])));
                }
            }
            root.addChild(item);
        }

        builder.setOutline(&root);
    }

    const QString projectName = settings.projectName.simplified();
    const QString title = settings.title.simplified();
    builder.setDocumentTitle(projectName.isEmpty() ? title : tr("%1 - %2").arg(projectName, title));
    builder.setDocumentSubject(title);
    if (!settings.submittedBy.trimmed().isEmpty())
    {
        builder.setDocumentAuthor(settings.submittedBy.simplified());
    }

    result.document.reset(new PDFDocument(builder.build()));
    return result;
}

}   // namespace pdf
