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

#include <QFileInfo>
#include <QFontMetricsF>
#include <QPainter>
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
    static constexpr PDFReal MAXIMAL_NOTES_HEIGHT = 160.0;

    static QFont createFont(int pixelSize, bool bold)
    {
        QFont font(QStringLiteral("Helvetica"));
        font.setPixelSize(pixelSize);
        font.setBold(bold);
        return font;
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
    /// title of the contents), or only measures it, when the painter is nullptr.
    /// Returns the top of the table of the contents.
    static PDFReal drawHeader(QPainter* painter, const PDFSubmittalSettings& settings)
    {
        const PDFReal left = MARGIN;
        const PDFReal right = PAGE_WIDTH - MARGIN;
        PDFReal y = MARGIN;

        const QFont titleFont = createFont(22, true);
        const QFont labelFont = createFont(10, true);
        const QFont textFont = createFont(10, false);
        const QFont sectionFont = createFont(12, true);

        const QString title = settings.title.trimmed().isEmpty() ? PDFSubmittalPackage::tr("Lighting Fixture Submittal") : settings.title.simplified();
        if (painter)
        {
            painter->setFont(titleFont);
            painter->setPen(Qt::black);
            painter->drawText(QRectF(left, y, right - left, 28.0), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                              QFontMetricsF(titleFont).elidedText(title, Qt::ElideRight, right - left));
            painter->setPen(QPen(Qt::black, 1.5));
            painter->drawLine(QPointF(left, y + 34.0), QPointF(right, y + 34.0));
        }
        y += 50.0;

        for (const auto& row : getProjectRows(settings))
        {
            if (painter)
            {
                painter->setPen(Qt::black);
                painter->setFont(labelFont);
                painter->drawText(QRectF(left, y, 100.0, 16.0), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, row.first);
                painter->setFont(textFont);
                painter->drawText(QRectF(left + 100.0, y, right - left - 100.0, 16.0), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                                  QFontMetricsF(textFont).elidedText(row.second, Qt::ElideRight, right - left - 100.0));
            }
            y += 17.0;
        }

        const QString notes = settings.notes.trimmed();
        if (!notes.isEmpty())
        {
            y += 8.0;
            const QRectF notesRect(left, y, right - left, MAXIMAL_NOTES_HEIGHT);
            const QRectF boundingRect = QFontMetricsF(textFont).boundingRect(notesRect, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, notes);
            const PDFReal height = qMin(boundingRect.height(), MAXIMAL_NOTES_HEIGHT);
            if (painter)
            {
                painter->setPen(Qt::black);
                painter->setFont(textFont);
                painter->save();
                painter->setClipRect(QRectF(left, y, right - left, height));
                painter->drawText(notesRect, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, notes);
                painter->restore();
            }
            y += height;
        }

        y += 22.0;
        if (painter)
        {
            painter->setPen(Qt::black);
            painter->setFont(sectionFont);
            painter->drawText(QRectF(left, y, right - left, 18.0), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, PDFSubmittalPackage::tr("Contents"));
        }
        y += 24.0;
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

    static void drawTableHeader(QPainter* painter, PDFReal y)
    {
        const std::array<PDFReal, 5> columns = getColumns();
        painter->setPen(Qt::black);
        painter->setFont(createFont(10, true));
        const int alignment = Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine;
        painter->drawText(QRectF(columns[0] + 4.0, y, columns[1] - columns[0] - 8.0, 16.0), alignment, PDFSubmittalPackage::tr("Type"));
        painter->drawText(QRectF(columns[1] + 4.0, y, columns[2] - columns[1] - 8.0, 16.0), alignment, PDFSubmittalPackage::tr("Description"));
        painter->drawText(QRectF(columns[2] + 4.0, y, columns[3] - columns[2] - 8.0, 16.0), alignment, PDFSubmittalPackage::tr("Cut sheets"));
        painter->drawText(QRectF(columns[3] + 4.0, y, columns[4] - columns[3] - 8.0, 16.0), Qt::AlignRight | Qt::AlignVCenter | Qt::TextSingleLine, PDFSubmittalPackage::tr("Page"));
        painter->setPen(QPen(Qt::black, 1.0));
        painter->drawLine(QPointF(columns[0], y + 18.0), QPointF(columns[4], y + 18.0));
    }

    /// Draws a row of the contents
    static void drawRow(QPainter* painter, PDFReal y, size_t rowIndex, const PDFSubmittalPackage::Entry& entry)
    {
        const std::array<PDFReal, 5> columns = getColumns();
        const QRectF rowRect(columns[0], y, columns[4] - columns[0], ROW_HEIGHT);
        if (rowIndex % 2 == 1)
        {
            painter->fillRect(rowRect, QColor(240, 240, 240));
        }

        const int alignment = Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine;
        const QFont boldFont = createFont(10, true);
        const QFont textFont = createFont(9, false);

        auto drawCell = [&](int column, const QFont& font, const QString& text, int cellAlignment)
        {
            const QRectF cell(columns[column] + 4.0, y, columns[column + 1] - columns[column] - 8.0, ROW_HEIGHT);
            painter->setFont(font);
            painter->drawText(cell, cellAlignment, QFontMetricsF(font).elidedText(text.simplified(), Qt::ElideRight, cell.width()));
        };

        QStringList fileNames;
        for (const QString& file : entry.files)
        {
            fileNames << QFileInfo(file).completeBaseName();
        }

        painter->setPen(Qt::black);
        drawCell(0, boldFont, entry.type, alignment);
        drawCell(1, textFont, entry.description, alignment);
        drawCell(2, textFont, fileNames.join(QStringLiteral(", ")), alignment);

        if (entry.pageCount > 0)
        {
            drawCell(3, boldFont, PDFSubmittalPackage::getPageRangeText(entry), Qt::AlignRight | Qt::AlignVCenter | Qt::TextSingleLine);
        }
        else
        {
            painter->setPen(QColor(192, 0, 0));
            drawCell(3, textFont, PDFSubmittalPackage::tr("Not attached"), Qt::AlignRight | Qt::AlignVCenter | Qt::TextSingleLine);
        }
    }

    /// Draws the page number of a cover page at the position of the page numbers of the stamps
    static void drawPageNumber(QPainter* painter, const PDFSubmittalSettings& settings, const QString& text)
    {
        const PDFReal margin = settings.stampMargin;
        const QFont font = createFont(qRound(settings.smallFontSize), false);
        const PDFReal height = QFontMetricsF(font).height();
        const PDFHeaderFooterSettings::Position position = settings.pageNumberPosition;
        const bool isHeader = position == PDFHeaderFooterSettings::HeaderLeft || position == PDFHeaderFooterSettings::HeaderCenter || position == PDFHeaderFooterSettings::HeaderRight;

        int alignment = Qt::AlignVCenter | Qt::TextSingleLine;
        switch (position)
        {
            case PDFHeaderFooterSettings::HeaderLeft:
            case PDFHeaderFooterSettings::FooterLeft:
                alignment |= Qt::AlignLeft;
                break;
            case PDFHeaderFooterSettings::HeaderRight:
            case PDFHeaderFooterSettings::FooterRight:
                alignment |= Qt::AlignRight;
                break;
            default:
                alignment |= Qt::AlignHCenter;
                break;
        }

        const QRectF rect(margin, isHeader ? margin : PAGE_HEIGHT - margin - height, PAGE_WIDTH - 2.0 * margin, height);
        painter->setPen(Qt::black);
        painter->setFont(font);
        painter->drawText(rect, alignment, text);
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

QStringList PDFSubmittalPackage::findFiles(const QString& type, const QStringList& files)
{
    std::vector<std::pair<QString, int>> matches;
    int bestScore = 0;
    for (const QString& file : files)
    {
        const int score = getFileMatchScore(type, file);
        if (score > 0)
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

        for (PDFInteger coverPage = 0; coverPage < result.coverPageCount; ++coverPage)
        {
            const PDFObjectReference pageReference = coverBuilder.appendPage(QRectF(QPointF(0.0, 0.0), coverSize));
            PDFPageContentStreamBuilder contentBuilder(&coverBuilder);
            QPainter* painter = contentBuilder.begin(pageReference);

            PDFReal y = coverPage == 0 ? PDFSubmittalPackageHelper::drawHeader(painter, settings) : PDFSubmittalPackageHelper::MARGIN;
            PDFSubmittalPackageHelper::drawTableHeader(painter, y);
            y += PDFSubmittalPackageHelper::TABLE_HEADER_HEIGHT;

            const int rowCount = coverPage == 0 ? firstPageRows : otherPageRows;
            for (int i = 0; i < rowCount && row < result.entries.size(); ++i, ++row)
            {
                PDFSubmittalPackageHelper::drawRow(painter, y, row, result.entries[row]);
                const std::array<PDFReal, 5> columns = PDFSubmittalPackageHelper::getColumns();
                coverRows[coverPage].emplace_back(row, QRectF(columns[0], y, columns[4] - columns[0], PDFSubmittalPackageHelper::ROW_HEIGHT));
                y += PDFSubmittalPackageHelper::ROW_HEIGHT;
            }

            if (settings.pageNumbers)
            {
                const QString text = PDFPageStamper::expandVariables(settings.pageNumberText, variables, coverPage, totalPageCount, settings.title);
                PDFSubmittalPackageHelper::drawPageNumber(painter, settings, text);
            }

            contentBuilder.end(painter);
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
    if (settings.pageNumbers && !settings.pageNumberText.trimmed().isEmpty())
    {
        QString& text = smallSettings.texts[settings.pageNumberPosition];
        text = text.isEmpty() ? settings.pageNumberText : text + QChar('\n') + settings.pageNumberText;
    }

    if (!smallSettings.isEmpty())
    {
        smallSettings.style.font = PDFStampFont::Helvetica;
        smallSettings.style.fontSize = settings.smallFontSize;
        smallSettings.margins = margins;
        smallSettings.variables.startPageNumber = result.coverPageCount + 1;

        std::vector<PDFInteger> pageIndices(cutSheetPageCount);
        std::iota(pageIndices.begin(), pageIndices.end(), result.coverPageCount);
        PDFPageStamper::Result stampResult = PDFPageStamper::addHeaderFooter(document.data(), smallSettings, std::move(pageIndices), false);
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
