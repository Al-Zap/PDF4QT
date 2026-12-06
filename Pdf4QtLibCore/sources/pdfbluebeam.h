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

#ifndef PDFBLUEBEAM_H
#define PDFBLUEBEAM_H

#include "pdfglobal.h"
#include "pdfobject.h"
#include "pdftoolchest.h"
#include "pdfmarkupcolumns.h"

#include <QStringList>

#include <vector>

namespace pdf
{
class PDFDocument;
class PDFObjectStorage;

/// Data of Bluebeam Revu: tool sets (.btx files) imported into the tool chest
/// and the custom columns of the markups (annotation entry BSIColumnData, the
/// definitions of the columns in an array of the catalog).
///
/// A tool set is an XML file (root BluebeamRevuToolSet, element Title and an
/// element ToolChestItem for each tool). The tool holds its name (Name), the
/// class of the markup (Type, for example Bluebeam.PDF.Annotations.AnnotationPolygon)
/// and the annotation dictionary in the PDF syntax (Raw), written as hexadecimal
/// digits of zlib compressed data (beginning with 789C), sometimes followed by
/// the objects it refers to (appearance streams, images). Objects can be also
/// in the element Resource.
class PDF4QTLIBCORESHARED_EXPORT PDFBluebeam
{
public:
    PDFBluebeam() = delete;

    /// Prefix of the ids of the custom columns created from the Bluebeam columns
    static constexpr const char* COLUMN_ID_PREFIX = "BB";

    /// Prefix of the keys of the values of the Bluebeam columns in
    /// PDFMarkupColumnSet::Values (followed by the index of the column)
    static constexpr const char* VALUE_KEY_PREFIX = "#BB";

    /// Key of the values of the custom columns of Bluebeam in the annotation dictionary
    static constexpr const char* COLUMN_DATA_KEY = "BSIColumnData";

    /// Tool set read from a .btx file
    struct ToolSet
    {
        QString title;
        PDFToolChestItems items;
        QStringList skippedTools;   ///< Names of the tools, which could not be read
    };

    /// Returns true, if the data are a Bluebeam tool set
    static bool isToolSet(const QByteArray& data);

    /// Reads the tool set. Each tool becomes an item of the tool chest (its id
    /// is created from the data of the tool, so a tool imported again has the
    /// same id). Tools, which can't be read, are listed in ToolSet::skippedTools.
    /// \param data Data of the .btx file
    /// \param ok Set to false, if the data are not a tool set
    static ToolSet readToolSet(const QByteArray& data, bool* ok = nullptr);

    /// Creates an item of the tool chest from the data of a tool
    /// \param name Name of the tool
    /// \param type Class of the markup (Bluebeam.PDF.Annotations.AnnotationCircle...)
    /// \param raw Decoded annotation dictionary (PDF syntax), optionally followed by objects
    /// \param resources Decoded objects, to which the dictionary refers (can be empty)
    /// \returns Item, invalid if the tool can't be read
    static PDFToolChestItem createToolChestItem(const QString& name, const QString& type, const QByteArray& raw, const QByteArray& resources);

    /// Decodes data of an element of the tool set - hexadecimal digits of zlib
    /// compressed data, hexadecimal digits of plain data, or plain data
    static QByteArray decodeData(const QByteArray& text);

    /// Encodes data as Bluebeam does - hexadecimal digits of zlib compressed data
    static QByteArray encodeData(const QByteArray& data);

    /// Returns the PDF subtype of the annotation of the Bluebeam class
    /// (Bluebeam.PDF.Annotations.AnnotationPolyLine -> PolyLine), or an empty string
    static QByteArray getSubtypeFromType(const QString& type);

    /// Definition of a Bluebeam custom column
    struct Column
    {
        int index = -1;             ///< Index of the value in BSIColumnData
        QString name;
        QString subtype;            ///< Text, Number, Currency, Date, Choice, YesNo, Formula...
        int displayOrder = 0;
        QStringList choices;
        QString expression;         ///< Formula of a formula column
        QString defaultValue;
    };

    /// Returns the definitions of the custom columns of the document in the
    /// order of the values of BSIColumnData. If the document has no definitions,
    /// but markups have values, columns "Bluebeam Column N" are returned.
    static std::vector<Column> getColumns(const PDFDocument* document);

    /// Returns the values of the Bluebeam custom columns of the markup (BSIColumnData)
    static QStringList getColumnData(const PDFObjectStorage* storage, PDFObjectReference annotation);

    /// Adds the values of the Bluebeam custom columns of the markup to the values
    /// (keys VALUE_KEY_PREFIX + index, see PDFMarkupColumn::bluebeamIndex)
    static void addColumnValues(const PDFObjectStorage* storage, PDFObjectReference annotation, PDFMarkupColumnSet::Values& values);

    /// Adds the Bluebeam custom columns of the document to the columns. A column,
    /// whose name is already used by a column, is not added, the column gets its
    /// values. Formula columns, whose formulas can't be used, become text columns.
    static void addMarkupColumns(const PDFDocument* document, PDFMarkupColumns& columns);
};

}   // namespace pdf

#endif // PDFBLUEBEAM_H
