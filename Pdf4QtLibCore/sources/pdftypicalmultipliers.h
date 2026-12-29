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

#ifndef PDFTYPICALMULTIPLIERS_H
#define PDFTYPICALMULTIPLIERS_H

#include "pdfglobal.h"
#include "pdfobject.h"
#include "pdfspaces.h"

#include <QString>

#include <map>
#include <vector>

namespace pdf
{
class PDFDocument;
class PDFDocumentBuilder;
class PDFObjectStorage;

/// Typical multipliers of the takeoff. A typical is a part of the job drawn once,
/// which is built several times ("Building A x4": the sheet of the typical building,
/// the space of the typical unit, or a takeoff item, which repeats). Quantities of
/// the markups are multiplied by the multiplier of their sheet, of their space and of
/// their takeoff item (the multipliers are multiplied together, a pole of item x2
/// in a space x3 on a sheet x4 counts 24 times) in the takeoff summary, the estimate
/// and the exports. Only the takeoff (counts, lengths and areas) is multiplied,
/// comments and clouds count once. The markups themselves are not copied.
///
/// The multipliers are stored where their target is, so they follow it:
///  - sheet - entry PDF4QT_Multiplier of the page dictionary (the page can be moved,
///    replaced by a new revision or inserted into another document),
///  - space - entry PDF4QT_Multiplier of each space annotation of the name (a renamed
///    space keeps it),
///  - takeoff item - array PDF4QT_ItemMultipliers of the catalog, dictionaries with
///    the id, the name and the multiplier of the item (the library of the takeoff
///    items belongs to the user, the multiplier to the job).
/// Multiplier 1 is not stored.
class PDF4QTLIBCORESHARED_EXPORT PDFTypicalMultipliers
{
public:
    explicit PDFTypicalMultipliers() = default;

    /// Key of the multiplier in the page dictionary and in the space annotation
    static constexpr const char* MULTIPLIER_KEY = "PDF4QT_Multiplier";

    /// Key of the multipliers of the takeoff items in the catalog
    static constexpr const char* ITEM_MULTIPLIERS_KEY = "PDF4QT_ItemMultipliers";

    /// Largest multiplier
    static constexpr int MAX_MULTIPLIER = 9999;

    /// Multiplier of a takeoff item
    struct ItemMultiplier
    {
        QString id;
        QString name;
        int multiplier = 1;

        bool operator==(const ItemMultiplier&) const = default;
    };

    /// Reads the multipliers of the document (sheets, spaces and takeoff items)
    /// \param document Document (can be nullptr)
    /// \param spaces Spaces of the document (see PDFSpaces::collect), the spaces
    ///        are read from the document, if nullptr
    static PDFTypicalMultipliers read(const PDFDocument* document, const PDFSpaceList* spaces = nullptr);

    /// Returns true, if all multipliers are 1
    bool isEmpty() const;

    /// Returns the multiplier of the sheet (page index)
    int getSheetMultiplier(PDFInteger pageIndex) const;

    /// Returns the multiplier of the space (name)
    int getSpaceMultiplier(const QString& spaceName) const;

    /// Returns the multiplier of the takeoff item (id)
    int getItemMultiplier(const QString& itemId) const;

    /// Returns the multiplier of a markup: the product of the multipliers of its
    /// sheet, its space and its takeoff item (limited to MAX_MULTIPLIER, so the
    /// summed quantities stay reasonable)
    /// \param pageIndex Page of the markup
    /// \param spaceName Space of the markup (empty, if it is outside of the spaces)
    /// \param itemId Takeoff item of the markup (empty, if it has none)
    int getMultiplier(PDFInteger pageIndex, const QString& spaceName, const QString& itemId) const;

    /// Returns the multipliers of the sheets (index = page index)
    const std::vector<int>& getSheetMultipliers() const { return m_sheets; }

    /// Returns the multipliers of the spaces other than 1 (key = space name)
    const std::map<QString, int>& getSpaceMultipliers() const { return m_spaces; }

    /// Returns the multipliers of the takeoff items other than 1
    const std::vector<ItemMultiplier>& getItemMultipliers() const { return m_items; }

    /// Returns the text of the multiplier ("x4")
    static QString formatMultiplier(int multiplier);

    /// Returns the multiplier limited to 1 ... MAX_MULTIPLIER
    static int normalize(PDFInteger multiplier);

    /// Reads the multiplier stored in the dictionary of a page or a space (1, if none)
    static int readMultiplier(const PDFObjectStorage* storage, const PDFDictionary* dictionary);

    /// Sets the multiplier of the sheet (multiplier 1 removes it)
    /// \param builder Document builder
    /// \param page Page reference
    /// \param multiplier Multiplier
    static void setSheetMultiplier(PDFDocumentBuilder* builder, PDFObjectReference page, int multiplier);

    /// Sets the multiplier of all spaces of the name (on all sheets)
    /// \param builder Document builder
    /// \param spaces Spaces of the document
    /// \param spaceName Name of the space
    /// \param multiplier Multiplier (1 removes it)
    /// \returns Number of the changed space annotations
    static int setSpaceMultiplier(PDFDocumentBuilder* builder, const PDFSpaceList& spaces, const QString& spaceName, int multiplier);

    /// Sets the multiplier of the takeoff item (multiplier 1 removes it)
    /// \param builder Document builder
    /// \param itemId Id of the takeoff item
    /// \param itemName Name of the takeoff item (readable by other programs)
    /// \param multiplier Multiplier
    static void setItemMultiplier(PDFDocumentBuilder* builder, const QString& itemId, const QString& itemName, int multiplier);

    /// Adds the multipliers of the takeoff items of a document, whose pages are going to be
    /// copied into the target document. The target document wins: a multiplier of an item,
    /// which has another multiplier in the target document, or which is used by its markups
    /// without a multiplier, is not added, so the quantities of the target document stay.
    /// \param target Target document
    /// \param source Storage of the copied document
    static void mergeItemMultipliers(PDFDocumentBuilder* target, const PDFObjectStorage* source);

    /// Writes the multipliers into the document: the multipliers of the sheets,
    /// spaces and items, which differ from the current ones, are written (items
    /// missing in the new multipliers are reset to 1)
    /// \param builder Document builder
    /// \param document Document (the same as the builder was created from)
    /// \param multipliers New multipliers
    /// \returns true, if anything was changed
    static bool write(PDFDocumentBuilder* builder, const PDFDocument* document, const PDFTypicalMultipliers& multipliers);

    /// Sets the multiplier of the sheet in this object (not in a document)
    void setSheet(PDFInteger pageIndex, int multiplier);

    /// Sets the multiplier of the space in this object (not in a document)
    void setSpace(const QString& spaceName, int multiplier);

    /// Sets the multiplier of the takeoff item in this object (not in a document)
    void setItem(const QString& itemId, const QString& itemName, int multiplier);

    bool operator==(const PDFTypicalMultipliers&) const = default;

private:
    std::vector<int> m_sheets;
    std::map<QString, int> m_spaces;
    std::vector<ItemMultiplier> m_items;
};

}   // namespace pdf

#endif // PDFTYPICALMULTIPLIERS_H
