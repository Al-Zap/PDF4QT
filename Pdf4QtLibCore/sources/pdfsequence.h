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

#ifndef PDFSEQUENCE_H
#define PDFSEQUENCE_H

#include "pdfglobal.h"
#include "pdfobject.h"

#include <QColor>
#include <QImage>
#include <QJsonObject>

#include <vector>

class QPainter;

namespace pdf
{
class PDFDocument;
class PDFDocumentBuilder;

/// Numbered tag, which counts up by itself (P1, P2, P3 for the poles, C1, C2
/// for the circuits, ...). Each click of the user places the next number. Tags
/// are standard stamp annotations with their own appearance stream, so they look
/// the same in all PDF applications. The sequence and the number of a tag are
/// stored in the annotation (entry PDF4QT_Sequence), so the next number is always
/// found from the tags of the document - also after an undo, a deletion or
/// when the document is opened again.
struct PDF4QTLIBCORESHARED_EXPORT PDFSequence
{
    bool operator==(const PDFSequence&) const = default;

    enum class Shape
    {
        None,
        Box,
        RoundedBox,
        Circle,
        Hexagon,
        Diamond
    };

    enum class NumberFormat
    {
        Decimal,        ///< 1, 2, 3, ... (with leading zeros up to the count of digits)
        UpperLetters,   ///< A, B, ..., Z, AA, AB, ...
        LowerLetters    ///< a, b, ..., z, aa, ab, ...
    };

    enum class Scope
    {
        Document,       ///< Numbers continue over the whole document
        Page            ///< Each page (sheet) starts again
    };

    QString id;                 ///< Unique identifier (stored in the tags)
    QString name;               ///< Name displayed in the tool chest, subject of the tags
    QString prefix;             ///< Text before the number ("P")
    QString suffix;             ///< Text after the number
    PDFInteger start = 1;       ///< First number
    PDFInteger step = 1;        ///< Increment
    int digits = 1;             ///< Minimal count of digits of a decimal number
    NumberFormat format = NumberFormat::Decimal;
    Shape shape = Shape::Circle;
    Scope scope = Scope::Document;
    PDFReal fontSize = 10.0;    ///< Size of the text in points
    QColor color = QColor(198, 40, 40); ///< Color of the text and of the border
    bool filled = true;         ///< Shape is filled by white color (tag hides the lines below it)

    bool isValid() const { return !id.isEmpty() && !name.isEmpty(); }

    QJsonObject toJson() const;
    static PDFSequence fromJson(const QJsonObject& object);
};

using PDFSequences = std::vector<PDFSequence>;

/// Creates, draws, finds and stores the numbered tags
class PDF4QTLIBCORESHARED_EXPORT PDFSequenceLibrary
{
public:
    PDFSequenceLibrary() = delete;

    /// Key of the annotation dictionary, which holds the sequence and the number of a tag
    static constexpr const char* SEQUENCE_KEY = "PDF4QT_Sequence";

    /// Tag found in a document
    struct Tag
    {
        PDFObjectReference annotation;
        PDFInteger pageIndex = -1;
        PDFInteger number = 0;
        QRectF rectangle;
    };

    /// Returns the sequences offered, when the user has not defined any yet
    static PDFSequences getDefaultSequences();

    /// Creates a new unique identifier of a sequence
    static QString createId();

    /// Returns the number as text (without the prefix and the suffix)
    static QString formatNumber(const PDFSequence& sequence, PDFInteger number);

    /// Returns the text of the tag with the number ("P12")
    static QString getLabel(const PDFSequence& sequence, PDFInteger number);

    /// Returns the size of the tag with the label in points
    static QSizeF getSize(const PDFSequence& sequence, const QString& label);

    /// Draws the tag into the rectangle (0, 0, size) of the painter. Coordinate
    /// system of the painter has the y axis pointing down.
    static void draw(QPainter* painter, const PDFSequence& sequence, const QString& label);

    /// Renders the preview of the tag
    /// \param sequence Sequence
    /// \param label Text of the tag
    /// \param scale Pixels per point
    static QImage renderPreview(const PDFSequence& sequence, const QString& label, PDFReal scale);

    /// Returns the tags of the sequence in the document, ordered by the pages and the numbers
    /// \param document Document
    /// \param sequenceId Identifier of the sequence
    /// \param pageIndex Only the tags of this page (-1 means all pages)
    static std::vector<Tag> findTags(const PDFDocument* document, const QString& sequenceId, PDFInteger pageIndex = -1);

    /// Returns the number of the next tag placed on the page - the start number, or
    /// the highest number of the tags of the document (of the page, if each page
    /// starts again) plus the step, if it is higher.
    static PDFInteger getNextNumber(const PDFDocument* document, const PDFSequence& sequence, PDFInteger pageIndex);

    /// Creates the tag on the page, centered at the point
    /// \param builder Builder of the document
    /// \param page Page
    /// \param center Center of the tag in the page coordinates
    /// \param sequence Sequence
    /// \param number Number of the tag
    /// \param author Author (title of the annotation)
    /// \param rotation Rotation of the page in degrees (the tag is upright on the screen)
    /// \returns Reference of the annotation
    static PDFObjectReference createAnnotation(PDFDocumentBuilder* builder,
                                               PDFObjectReference page,
                                               QPointF center,
                                               const PDFSequence& sequence,
                                               PDFInteger number,
                                               const QString& author,
                                               int rotation = 0);

    /// Renumbers the tags of the sequence in the document: they keep their order
    /// (by the numbers, then by the pages) and get the numbers start, start + step,
    /// ... without gaps and duplicates (on each page again, if each page starts again).
    /// Tags keep their centers, their appearance is created with the current style
    /// of the sequence.
    /// \param builder Builder of the document
    /// \param sequence Sequence
    /// \returns Count of the changed tags
    static int renumber(PDFDocumentBuilder* builder, const PDFSequence& sequence);

    /// Gives the next numbers to copies of tags (a copied, pasted or multiplied tag),
    /// whose number is already used in the document (on the page, if each page starts
    /// again). A tag with a free number keeps it, so a tag can be moved by cut and
    /// paste. Copies keep their center, size and rotation. Tags of sequences, which are
    /// not in the list, are not changed - their style is not known.
    /// \param builder Builder of the document, the copies are already on their pages
    /// \param copies Copied annotations (also other annotations than tags) in the order of the numbers
    /// \param sequences Sequences
    /// \returns Count of the changed tags
    static int renumberCopies(PDFDocumentBuilder* builder, const std::vector<PDFObjectReference>& copies, const PDFSequences& sequences);

    /// Gives the next numbers to copies of tags, sequences of the user are loaded from
    /// their default file (only if there is a tag between the copies).
    /// \sa renumberCopies
    static int renumberCopies(PDFDocumentBuilder* builder, const std::vector<PDFObjectReference>& copies);

    /// Converts the sequences to JSON
    static QByteArray toJson(const PDFSequences& sequences);

    /// Reads the sequences from JSON. Invalid sequences are skipped.
    /// \param data JSON data
    /// \param ok Set to false, if the data is not a file of the sequences
    static PDFSequences fromJson(const QByteArray& data, bool* ok = nullptr);

    /// Returns the path of the file, in which the sequences of the user are stored
    static QString getDefaultFileName();

    /// Loads the sequences of the user. Default sequences are returned, if the user
    /// has not saved any sequences yet.
    /// \param fileName File name (empty means the default file)
    static PDFSequences load(const QString& fileName = QString());

    /// Saves the sequences of the user
    /// \param sequences Sequences
    /// \param fileName File name (empty means the default file)
    static bool save(const PDFSequences& sequences, const QString& fileName = QString());
};

}   // namespace pdf

#endif // PDFSEQUENCE_H
