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

#include "pdfpagefolders.h"
#include "pdfdocumentbuilder.h"
#include "pdfocrpagepreparer.h"
#include "pdfoutline.h"
#include "pdfsheetnames.h"

#include <QRegularExpression>

#include <map>

namespace pdf
{

class PDFPageFoldersHelper
{
public:
    PDFPageFoldersHelper() = delete;

    using ItemPointer = QSharedPointer<PDFOutlineItem>;

    /// Returns the outline of the document (a copy, which can be changed)
    static ItemPointer cloneOutline(const PDFDocument& document)
    {
        const PDFOutlineItem* root = document.getCatalog()->getOutlineRootPtr().get();
        return root ? root->clone() : ItemPointer(new PDFOutlineItem());
    }

    /// Returns index of the top level folder of the name, or -1
    static PDFInteger findFolder(const PDFDocument* document, const PDFOutlineItem* root, const QString& name)
    {
        for (size_t i = 0; i < root->getChildCount(); ++i)
        {
            const PDFOutlineItem* child = root->getChild(i);
            if (child->getTitle().simplified().compare(name.simplified(), Qt::CaseInsensitive) == 0 &&
                (PDFPageFolders::isFolder(document, child) || isEmptyFolder(child)))
            {
                return PDFInteger(i);
            }
        }

        return -1;
    }

    /// Folder without bookmarks and without a destination of its own
    static bool isEmptyFolder(const PDFOutlineItem* item)
    {
        return item->getChildCount() == 0 && !item->getAction();
    }

    /// Removes the bookmarks of the page from the folder (direct children),
    /// returns the first removed bookmark
    static ItemPointer takePageBookmarks(const PDFDocument* document, PDFOutlineItem* folder, PDFInteger pageIndex)
    {
        ItemPointer result;
        for (size_t i = 0; i < folder->getChildCount();)
        {
            if (PDFSheetNames::getDestinationPageIndex(document, folder->getChild(i)) == pageIndex)
            {
                if (!result)
                {
                    result = folder->getChildPtr(i);
                }
                folder->removeChild(i);
            }
            else
            {
                ++i;
            }
        }

        return result;
    }

    /// Inserts the bookmark among the bookmarks of the folder in the order of the pages
    static void insertInPageOrder(const PDFDocument* document, PDFOutlineItem* folder, ItemPointer item, PDFInteger pageIndex)
    {
        size_t position = folder->getChildCount();
        for (size_t i = 0; i < folder->getChildCount(); ++i)
        {
            if (PDFSheetNames::getDestinationPageIndex(document, folder->getChild(i)) > pageIndex)
            {
                position = i;
                break;
            }
        }

        folder->insertChild(position, std::move(item));
    }

    /// Creates the bookmark of a page named by its page label
    static ItemPointer createPageBookmark(const PDFDocument* document, PDFInteger pageIndex)
    {
        const PDFPage* page = document->getCatalog()->getPage(pageIndex);
        QString title = PDFOCRPagePreparer::getPageLabel(document, pageIndex).simplified();
        if (title.isEmpty())
        {
            title = PDFPageFolders::tr("Page %1").arg(pageIndex + 1);
        }

        ItemPointer item(new PDFOutlineItem());
        item->setTitle(title);
        item->setAction(PDFActionPtr(new PDFActionGoTo(PDFDestination::createFit(page->getPageReference()), PDFDestination())));
        return item;
    }

    /// Valid pages, sorted and unique
    static std::vector<PDFInteger> normalizePages(const PDFDocument& document, std::vector<PDFInteger> pages)
    {
        const PDFInteger pageCount = PDFInteger(document.getCatalog()->getPageCount());
        pages.erase(std::remove_if(pages.begin(), pages.end(), [pageCount](PDFInteger page) { return page < 0 || page >= pageCount; }), pages.end());
        std::sort(pages.begin(), pages.end());
        pages.erase(std::unique(pages.begin(), pages.end()), pages.end());
        return pages;
    }

    /// Removes the folders emptied by the change (the list holds folders, which had bookmarks before)
    static void removeEmptiedFolders(PDFOutlineItem* root, const std::vector<const PDFOutlineItem*>& foldersWithBookmarks)
    {
        for (size_t i = root->getChildCount(); i-- > 0;)
        {
            const PDFOutlineItem* child = root->getChild(i);
            if (isEmptyFolder(child) && std::find(foldersWithBookmarks.cbegin(), foldersWithBookmarks.cend(), child) != foldersWithBookmarks.cend())
            {
                root->removeChild(i);
            }
        }
    }

    static std::vector<const PDFOutlineItem*> getFoldersWithBookmarks(const PDFOutlineItem* root)
    {
        std::vector<const PDFOutlineItem*> result;
        for (size_t i = 0; i < root->getChildCount(); ++i)
        {
            if (root->getChild(i)->getChildCount() > 0)
            {
                result.push_back(root->getChild(i));
            }
        }
        return result;
    }

    static PDFDocument createDocument(const PDFDocument& document, const PDFOutlineItem* root)
    {
        PDFDocumentBuilder builder(&document);
        builder.setOutline(root);
        return builder.build();
    }

    static void collectPages(const PDFDocument* document, const PDFOutlineItem* item, std::vector<PDFInteger>& pages)
    {
        for (size_t i = 0; i < item->getChildCount(); ++i)
        {
            const PDFOutlineItem* child = item->getChild(i);
            const PDFInteger pageIndex = PDFSheetNames::getDestinationPageIndex(document, child);
            if (pageIndex >= 0)
            {
                pages.push_back(pageIndex);
            }
            collectPages(document, child, pages);
        }
    }
};

bool PDFPageFolders::isFolder(const PDFDocument* document, const PDFOutlineItem* item)
{
    if (!document || !item || item->getChildCount() == 0 || PDFSheetNames::isGenericBookmark(item->getTitle()))
    {
        return false;
    }

    std::vector<PDFInteger> pages;
    PDFPageFoldersHelper::collectPages(document, item, pages);
    return !pages.empty();
}

PDFPageFolders::Folders PDFPageFolders::getFolders(const PDFDocument* document)
{
    Folders folders;
    const PDFOutlineItem* root = document ? document->getCatalog()->getOutlineRootPtr().get() : nullptr;
    if (!root)
    {
        return folders;
    }

    for (size_t i = 0; i < root->getChildCount(); ++i)
    {
        const PDFOutlineItem* child = root->getChild(i);
        if (!isFolder(document, child) && !PDFPageFoldersHelper::isEmptyFolder(child))
        {
            continue;
        }

        Folder folder;
        folder.name = child->getTitle().simplified();
        PDFPageFoldersHelper::collectPages(document, child, folder.pages);
        std::sort(folder.pages.begin(), folder.pages.end());
        folder.pages.erase(std::unique(folder.pages.begin(), folder.pages.end()), folder.pages.end());
        folders.push_back(std::move(folder));
    }

    return folders;
}

std::vector<PDFInteger> PDFPageFolders::getUnfiledPages(const PDFDocument* document, const Folders& folders)
{
    std::vector<PDFInteger> pages;
    if (!document)
    {
        return pages;
    }

    const PDFInteger pageCount = PDFInteger(document->getCatalog()->getPageCount());
    std::vector<bool> filed(pageCount, false);
    for (const Folder& folder : folders)
    {
        for (PDFInteger page : folder.pages)
        {
            if (page >= 0 && page < pageCount)
            {
                filed[page] = true;
            }
        }
    }

    for (PDFInteger page = 0; page < pageCount; ++page)
    {
        if (!filed[page])
        {
            pages.push_back(page);
        }
    }

    return pages;
}

PDFDocument PDFPageFolders::moveToFolder(const PDFDocument& document, std::vector<PDFInteger> pages, const QString& folderName)
{
    const QString name = folderName.simplified();
    pages = PDFPageFoldersHelper::normalizePages(document, std::move(pages));
    if (name.isEmpty() || pages.empty())
    {
        return document;
    }

    PDFPageFoldersHelper::ItemPointer root = PDFPageFoldersHelper::cloneOutline(document);
    const std::vector<const PDFOutlineItem*> foldersWithBookmarks = PDFPageFoldersHelper::getFoldersWithBookmarks(root.data());

    PDFPageFoldersHelper::ItemPointer target;
    const PDFInteger targetIndex = PDFPageFoldersHelper::findFolder(&document, root.data(), name);
    if (targetIndex >= 0)
    {
        target = root->getChildPtr(targetIndex);
    }
    else
    {
        target.reset(new PDFOutlineItem());
        target->setTitle(name);
        target->setFontBold(true);
        root->addChild(target);
    }

    bool changed = targetIndex < 0;
    for (PDFInteger pageIndex : pages)
    {
        // The page is already in the folder
        bool isInTarget = false;
        for (size_t i = 0; i < target->getChildCount(); ++i)
        {
            if (PDFSheetNames::getDestinationPageIndex(&document, target->getChild(i)) == pageIndex)
            {
                isInTarget = true;
                break;
            }
        }

        // Bookmarks of the page in the other folders are taken out of them
        PDFPageFoldersHelper::ItemPointer bookmark;
        for (size_t i = 0; i < root->getChildCount(); ++i)
        {
            PDFPageFoldersHelper::ItemPointer folder = root->getChildPtr(i);
            if (folder == target || !isFolder(&document, folder.data()))
            {
                continue;
            }

            PDFPageFoldersHelper::ItemPointer taken = PDFPageFoldersHelper::takePageBookmarks(&document, folder.data(), pageIndex);
            if (taken)
            {
                changed = true;
                if (!bookmark)
                {
                    bookmark = std::move(taken);
                }
            }
        }

        if (isInTarget)
        {
            continue;
        }

        // Sheet bookmark at the top level (Name Sheets)
        if (!bookmark)
        {
            for (size_t i = 0; i < root->getChildCount(); ++i)
            {
                const PDFOutlineItem* child = root->getChild(i);
                if (child->getChildCount() == 0 && PDFSheetNames::getDestinationPageIndex(&document, child) == pageIndex)
                {
                    bookmark = root->getChildPtr(i);
                    root->removeChild(i);
                    break;
                }
            }
        }

        if (!bookmark)
        {
            bookmark = PDFPageFoldersHelper::createPageBookmark(&document, pageIndex);
        }

        PDFPageFoldersHelper::insertInPageOrder(&document, target.data(), std::move(bookmark), pageIndex);
        changed = true;
    }

    if (!changed)
    {
        return document;
    }

    PDFPageFoldersHelper::removeEmptiedFolders(root.data(), foldersWithBookmarks);
    return PDFPageFoldersHelper::createDocument(document, root.data());
}

PDFDocument PDFPageFolders::removeFromFolders(const PDFDocument& document, std::vector<PDFInteger> pages)
{
    pages = PDFPageFoldersHelper::normalizePages(document, std::move(pages));
    if (pages.empty() || !document.getCatalog()->getOutlineRootPtr())
    {
        return document;
    }

    PDFPageFoldersHelper::ItemPointer root = PDFPageFoldersHelper::cloneOutline(document);
    const std::vector<const PDFOutlineItem*> foldersWithBookmarks = PDFPageFoldersHelper::getFoldersWithBookmarks(root.data());

    std::vector<PDFPageFoldersHelper::ItemPointer> bookmarks;
    for (PDFInteger pageIndex : pages)
    {
        PDFPageFoldersHelper::ItemPointer bookmark;
        for (size_t i = 0; i < root->getChildCount(); ++i)
        {
            PDFPageFoldersHelper::ItemPointer folder = root->getChildPtr(i);
            if (!isFolder(&document, folder.data()))
            {
                continue;
            }

            PDFPageFoldersHelper::ItemPointer taken = PDFPageFoldersHelper::takePageBookmarks(&document, folder.data(), pageIndex);
            if (taken && !bookmark)
            {
                bookmark = std::move(taken);
            }
        }

        if (bookmark)
        {
            bookmarks.push_back(std::move(bookmark));
        }
    }

    if (bookmarks.empty())
    {
        return document;
    }

    PDFPageFoldersHelper::removeEmptiedFolders(root.data(), foldersWithBookmarks);
    for (PDFPageFoldersHelper::ItemPointer& bookmark : bookmarks)
    {
        root->addChild(std::move(bookmark));
    }

    return PDFPageFoldersHelper::createDocument(document, root.data());
}

PDFDocument PDFPageFolders::renameFolder(const PDFDocument& document, const QString& folderName, const QString& newName)
{
    const QString name = newName.simplified();
    if (name.isEmpty() || !document.getCatalog()->getOutlineRootPtr())
    {
        return document;
    }

    PDFPageFoldersHelper::ItemPointer root = PDFPageFoldersHelper::cloneOutline(document);
    const PDFInteger index = PDFPageFoldersHelper::findFolder(&document, root.data(), folderName);
    const PDFInteger otherIndex = PDFPageFoldersHelper::findFolder(&document, root.data(), name);
    if (index < 0 || (otherIndex >= 0 && otherIndex != index) || root->getChild(index)->getTitle() == name)
    {
        return document;
    }

    root->getChildPtr(index)->setTitle(name);
    return PDFPageFoldersHelper::createDocument(document, root.data());
}

PDFDocument PDFPageFolders::removeFolder(const PDFDocument& document, const QString& folderName)
{
    if (!document.getCatalog()->getOutlineRootPtr())
    {
        return document;
    }

    PDFPageFoldersHelper::ItemPointer root = PDFPageFoldersHelper::cloneOutline(document);
    const PDFInteger index = PDFPageFoldersHelper::findFolder(&document, root.data(), folderName);
    if (index < 0)
    {
        return document;
    }

    PDFPageFoldersHelper::ItemPointer folder = root->getChildPtr(index);
    root->removeChild(index);
    for (size_t i = 0; i < folder->getChildCount(); ++i)
    {
        root->insertChild(index + i, folder->getChildPtr(i));
    }

    return PDFPageFoldersHelper::createDocument(document, root.data());
}

QString PDFPageFolders::getDiscipline(const QString& sheetNumber)
{
    static const QRegularExpression expression(QStringLiteral("^\\s*([A-Za-z]{1,3})[-._ ]?\\d"));
    const QRegularExpressionMatch match = expression.match(sheetNumber);
    if (!match.hasMatch())
    {
        return QString();
    }

    const QString prefix = match.captured(1).toUpper();

    // Prefixes of site lighting plans, which are not disciplines of the standard
    if (prefix == QLatin1String("LT") || prefix == QLatin1String("LP"))
    {
        return tr("Lighting");
    }
    if (prefix == QLatin1String("SL"))
    {
        return tr("Site Lighting");
    }
    if (prefix == QLatin1String("PH"))
    {
        return tr("Photometrics");
    }
    if (prefix == QLatin1String("FP"))
    {
        return tr("Fire Protection");
    }

    // Discipline designator of the US National CAD Standard (first letter, the second
    // letter is a modifier: EL electrical lighting, CS civil site, ...)
    switch (prefix.front().toLatin1())
    {
        case 'G': return tr("General");
        case 'H': return tr("Hazardous Materials");
        case 'V': return tr("Survey / Mapping");
        case 'B': return tr("Geotechnical");
        case 'W': return tr("Civil Works");
        case 'C': return tr("Civil");
        case 'L': return tr("Landscape");
        case 'S': return tr("Structural");
        case 'A': return tr("Architectural");
        case 'I': return tr("Interiors");
        case 'Q': return tr("Equipment");
        case 'F': return tr("Fire Protection");
        case 'P': return tr("Plumbing");
        case 'D': return tr("Process");
        case 'M': return tr("Mechanical");
        case 'E': return tr("Electrical");
        case 'T': return tr("Telecommunications");
        case 'R': return tr("Resource");
        case 'X': return tr("Other Disciplines");
        case 'Z': return tr("Contractor / Shop Drawings");
        case 'O': return tr("Operations");
        default:
            break;
    }

    return QString();
}

std::vector<QString> PDFPageFolders::getSheetNumbers(const PDFDocument* document, const PDFTextLayoutStorage* storage)
{
    std::vector<QString> numbers;
    if (!document)
    {
        return numbers;
    }

    static const QRegularExpression plainNumber(QStringLiteral("^[A-Za-z]{1,3}[-._ ]?\\d[\\w.\\-]*$"));
    const PDFInteger pageCount = PDFInteger(document->getCatalog()->getPageCount());
    numbers.resize(pageCount);
    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        const QString label = PDFOCRPagePreparer::getPageLabel(document, pageIndex).simplified();
        QString number;
        QString title;
        PDFSheetNames::parsePageLabel(label, number, title);
        if (number.isEmpty())
        {
            // Label written by Name Sheets is the sheet number alone ("E-101"),
            // a label with the title starts with it ("E-101 SITE LIGHTING PLAN")
            const QString firstWord = label.section(QChar(' '), 0, 0);
            if (plainNumber.match(firstWord).hasMatch())
            {
                number = firstWord;
            }
        }
        numbers[pageIndex] = number;
    }

    // Pages without a sheet number in the label get the number of the title block
    const bool hasMissingNumber = std::any_of(numbers.cbegin(), numbers.cend(), [](const QString& number) { return number.isEmpty(); });
    if (storage && hasMissingNumber)
    {
        const PDFSheetNames::SheetNames names = PDFSheetNames::findSheetNames(document, *storage);
        for (size_t i = 0; i < numbers.size() && i < names.size(); ++i)
        {
            if (numbers[i].isEmpty())
            {
                numbers[i] = names[i].number.simplified();
            }
        }
    }

    return numbers;
}

PDFDocument PDFPageFolders::createDisciplineFolders(const PDFDocument& document, const std::vector<QString>& sheetNumbers)
{
    // Disciplines in the order of their first sheets
    std::vector<QString> disciplines;
    std::map<QString, std::vector<PDFInteger>> pagesOfDiscipline;
    const size_t pageCount = qMin(sheetNumbers.size(), document.getCatalog()->getPageCount());
    for (size_t i = 0; i < pageCount; ++i)
    {
        const QString discipline = getDiscipline(sheetNumbers[i]);
        if (discipline.isEmpty())
        {
            continue;
        }

        std::vector<PDFInteger>& pages = pagesOfDiscipline[discipline];
        if (pages.empty())
        {
            disciplines.push_back(discipline);
        }
        pages.push_back(PDFInteger(i));
    }

    PDFDocument result = document;
    for (const QString& discipline : disciplines)
    {
        result = moveToFolder(result, pagesOfDiscipline[discipline], discipline);
    }

    return result;
}

}   // namespace pdf
