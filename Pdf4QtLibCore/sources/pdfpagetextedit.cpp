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


#include "pdfpagetextedit.h"
#include "pdfpagecontentprocessor.h"
#include "pdfparser.h"
#include "pdffont.h"
#include "pdfcms.h"
#include "pdfcolorspaces.h"
#include "pdfconstants.h"
#include "pdfencoding.h"
#include "pdfexception.h"
#include "pdfobjectutils.h"
#include "pdfoptionalcontent.h"
#include "pdfpagestamper.h"
#include "pdfdocumentreader.h"
#include "pdfstreamfilters.h"

#include <QBuffer>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QLineF>
#include <QMutex>
#include <QPainter>
#include <QPdfWriter>
#include <QRegularExpression>

#include <map>
#include <set>

namespace pdf
{

/// Operand of an operator of a content stream, with its position
struct PDFPageTextEditOperand
{
    PDFLexicalAnalyzer::TokenType type = PDFLexicalAnalyzer::TokenType::Null;
    QByteArray data;
    PDFInteger start = 0;
    PDFInteger end = 0;
};

/// Operator of a content stream with its operands and its position
struct PDFPageTextEditOperation
{
    QByteArray command;
    PDFInteger start = 0;       ///< Start of the first operand (or of the operator)
    PDFInteger end = 0;         ///< End of the operator
    PDFInteger textObject = -1; ///< Index of the text object (BT ... ET), or -1
    std::vector<PDFPageTextEditOperand> operands;
};

/// Content stream of the page, or of a form XObject painted by the page
struct PDFPageTextEditSource
{
    PDFInteger contentStreamIndex = -1;     ///< Index in the page contents (-1 for a form)
    PDFInteger parent = -1;                 ///< Source, which paints the form (-1 for page contents)
    QByteArray xobjectName;                 ///< Name of the form in the resources of the parent
    PDFObjectReference reference;           ///< Reference of the stream
    PDFObject resources;                    ///< Resources used by the content (form: own, or inherited)
    bool hasOwnResources = false;           ///< Has the form its own resource dictionary?
    QByteArray content;                     ///< Decoded content
    std::vector<PDFPageTextEditOperation> operations;
    bool isReliable = true;                 ///< Do the operators match the operators processed by the processor?
    QString notReliableReason;
};

struct PDFPageTextEditCharacter
{
    QPointF start;
    QPointF end;
    QPointF up;     ///< Vector of the height of the font (one em)
};

/// Single text showing operator
struct PDFPageTextEditSegment
{
    PDFInteger source = -1;
    PDFInteger operation = -1;
    QByteArray command;
    QString text;
    std::vector<PDFPageTextEditCharacter> characters;
    std::map<char32_t, QByteArray> codes;   ///< Codes of the characters written by the operator
    PDFFontPointer font;
    QByteArray fontResourceName;
    PDFReal fontSize = 0.0;
    PDFReal characterSpacing = 0.0;
    PDFReal wordSpacing = 0.0;
    PDFReal horizontalScaling = 100.0;
    TextRenderingMode renderingMode = TextRenderingMode::Fill;
    QColor color;
    QTransform textToPage;
    QTransform textMatrix;          ///< Text matrix at the start of the operator
    QTransform textLineMatrix;      ///< Text line matrix at the start of the operator
    QTransform ctm;                 ///< Current transformation matrix
    PDFInteger textObject = -1;
    PDFInteger firstOperand = -1;   ///< First operand of the TJ array written by the segment (-1 for the whole operator)
    PDFInteger lastOperand = -1;    ///< Last operand of the TJ array written by the segment
    PDFReal width = 0.0;            ///< Displacement of the segment in the text space
    bool isEditable = false;
    QString notEditableReason;
};

struct PDFPageTextEditLineData
{
    std::vector<size_t> segments;
};

/// Font of the system (or a font of the application) embedded as a subset. The subset
/// is created by QPdfWriter (text drawn into a temporary document) and the font object
/// of the temporary document is copied into the edited document.
struct PDFPageTextEditEmbeddedFont
{
    PDFDocument document;                   ///< Temporary document holding the font
    PDFObject fontObject;                   ///< Font object (reference) of the temporary document
    PDFFontPointer font;
    std::map<char32_t, QByteArray> codes;   ///< Codes of the characters
    QString familyName;
    mutable std::map<PDFReal, PDFRealizedFontPointer> realizedFonts;

    PDFRealizedFontPointer getRealizedFont(PDFReal size) const
    {
        auto it = realizedFonts.find(size);
        if (it != realizedFonts.cend())
        {
            return it->second;
        }

        PDFRealizedFontPointer realizedFont;
        try
        {
            PDFRenderErrorReporterDummy reporter;
            realizedFont = PDFRealizedFont::createRealizedFont(font, size > 0.0 ? size : 1.0, &reporter);
        }
        catch (const PDFException&)
        {
            realizedFont.reset();
        }
        realizedFonts[size] = realizedFont;
        return realizedFont;
    }
};

using PDFPageTextEditEmbeddedFontPointer = std::shared_ptr<const PDFPageTextEditEmbeddedFont>;

/// Font, which writes the text, which can't be written by the font of the page:
/// a standard font (not embedded), or an embedded font of the system
struct PDFPageTextEditFallback
{
    bool isActive = false;
    PDFStampFont standardFont = PDFStampFont::Helvetica;
    PDFPageTextEditEmbeddedFontPointer embeddedFont;

    bool isSameFont(const PDFPageTextEditFallback& other) const
    {
        return embeddedFont ? embeddedFont == other.embeddedFont : (!other.embeddedFont && standardFont == other.standardFont);
    }

    QString getName() const
    {
        return embeddedFont ? embeddedFont->familyName : QString::fromLatin1(PDFPageStamper::getFontName(standardFont));
    }
};

using PDFPageTextEditFallbackFonts = std::map<PDFInteger, std::map<QByteArray, PDFPageTextEditFallback>>;

class PDFPageTextEditorHelper
{
public:
    PDFPageTextEditorHelper() = delete;

    static bool isTextShowingOperator(const QByteArray& command)
    {
        return command == "Tj" || command == "TJ" || command == "'" || command == "\"";
    }

    /// Reads the operators of the content stream in the same way as the content
    /// processor does. Inline images are skipped (the processor doesn't report them).
    static bool readOperations(const QByteArray& content, std::vector<PDFPageTextEditOperation>& operations, QString& errorMessage)
    {
        try
        {
            PDFLexicalAnalyzer parser(content.constBegin(), content.constEnd());
            std::vector<PDFPageTextEditOperand> operands;
            PDFInteger textObject = -1;
            PDFInteger textObjectCount = 0;

            while (true)
            {
                parser.skipWhitespaceAndComments();
                const PDFInteger start = parser.pos();
                PDFLexicalAnalyzer::Token token = parser.fetch();
                const PDFInteger end = parser.pos();

                if (token.type == PDFLexicalAnalyzer::TokenType::EndOfFile)
                {
                    break;
                }

                if (token.type == PDFLexicalAnalyzer::TokenType::Command)
                {
                    QByteArray command = token.data.getByteArray();

                    if (command == "BI")
                    {
                        // Inline image - find the end of the image data
                        PDFInteger idPosition = parser.findSubstring("ID", start);
                        if (idPosition == -1)
                        {
                            errorMessage = PDFTranslationContext::tr("Invalid inline image.");
                            return false;
                        }

                        PDFInteger position = idPosition + 3;
                        PDFInteger eiPosition = -1;
                        while (position < content.size())
                        {
                            PDFInteger candidate = parser.findSubstring("EI", position);
                            if (candidate == -1)
                            {
                                break;
                            }

                            const bool whitespaceBefore = candidate > 0 && PDFLexicalAnalyzer::isWhitespace(content.at(qsizetype(candidate - 1)));
                            const bool whitespaceAfter = candidate + 2 >= content.size() || PDFLexicalAnalyzer::isWhitespace(content.at(qsizetype(candidate + 2)));
                            if (whitespaceBefore && whitespaceAfter)
                            {
                                eiPosition = candidate;
                                break;
                            }
                            position = candidate + 2;
                        }

                        if (eiPosition == -1)
                        {
                            errorMessage = PDFTranslationContext::tr("Invalid inline image.");
                            return false;
                        }

                        parser.seek(eiPosition + 2);
                        operands.clear();
                        continue;
                    }

                    if (command == "BT")
                    {
                        textObject = textObjectCount++;
                    }

                    PDFPageTextEditOperation operation;
                    operation.command = command;
                    operation.start = operands.empty() ? start : operands.front().start;
                    operation.end = end;
                    operation.textObject = textObject;
                    operation.operands = std::move(operands);
                    operations.push_back(std::move(operation));
                    operands.clear();

                    if (command == "ET")
                    {
                        textObject = -1;
                    }
                    continue;
                }

                PDFPageTextEditOperand operand;
                operand.type = token.type;
                operand.start = start;
                operand.end = end;

                switch (token.type)
                {
                    case PDFLexicalAnalyzer::TokenType::Name:
                    case PDFLexicalAnalyzer::TokenType::String:
                        operand.data = token.data.getByteArray();
                        break;

                    default:
                        break;
                }

                operands.push_back(std::move(operand));
            }
        }
        catch (const PDFException& exception)
        {
            errorMessage = exception.getMessage();
            return false;
        }

        return true;
    }

    static QByteArray formatNumber(PDFReal value)
    {
        if (qAbs(value) < 1e-6)
        {
            return "0";
        }

        QByteArray result = QByteArray::number(value, 'f', 4);
        if (result.contains('.'))
        {
            while (result.endsWith('0'))
            {
                result.chop(1);
            }
            if (result.endsWith('.'))
            {
                result.chop(1);
            }
        }
        if (result == "-0")
        {
            result = "0";
        }
        return result;
    }

    static QByteArray formatLiteralString(const QByteArray& bytes)
    {
        QByteArray result;
        result.reserve(bytes.size() + 2);
        result.append('(');
        for (const char c : bytes)
        {
            const unsigned char uc = static_cast<unsigned char>(c);
            if (c == '(' || c == ')' || c == '\\')
            {
                result.append('\\');
                result.append(c);
            }
            else if (uc < 32 || uc > 126)
            {
                result.append('\\');
                result.append(QByteArray::number(uc, 8).rightJustified(3, '0'));
            }
            else
            {
                result.append(c);
            }
        }
        result.append(')');
        return result;
    }

    static QString getFontName(const PDFFont* font)
    {
        if (!font)
        {
            return QString();
        }

        QString name = QString::fromLatin1(font->getFontDescriptor()->fontName);
        if (name.isEmpty())
        {
            if (const PDFSimpleFont* simpleFont = dynamic_cast<const PDFSimpleFont*>(font))
            {
                name = QString::fromLatin1(simpleFont->getBaseFont());
            }
        }
        if (name.isEmpty())
        {
            name = QString::fromLatin1(font->getFontId());
        }

        // Remove the subset prefix (ABCDEF+)
        if (name.size() > 7 && name[6] == QChar('+'))
        {
            bool isPrefix = true;
            for (int i = 0; i < 6; ++i)
            {
                isPrefix = isPrefix && name[i].isUpper();
            }
            if (isPrefix)
            {
                name = name.mid(7);
            }
        }

        return name;
    }

    static bool isBold(const PDFFont* font)
    {
        const FontDescriptor* descriptor = font->getFontDescriptor();
        const QString name = getFontName(font).toLower();
        return descriptor->fontWeight >= 600.0 || descriptor->isForceBold() || name.contains("bold") || name.contains("black") || name.contains("heavy") || name.contains("semibold") || name.contains("demi");
    }

    static bool isItalic(const PDFFont* font)
    {
        const FontDescriptor* descriptor = font->getFontDescriptor();
        const QString name = getFontName(font).toLower();
        return descriptor->isItalic() || !qFuzzyIsNull(descriptor->italicAngle) || name.contains("italic") || name.contains("oblique");
    }

    static bool isFixedPitch(const PDFFont* font)
    {
        const QString name = getFontName(font).toLower();
        return font->getFontDescriptor()->isFixedPitch() || name.contains("courier") || name.contains("mono") || name.contains("consol");
    }

    static bool isSerif(const PDFFont* font)
    {
        const QString name = getFontName(font).toLower();
        if (name.contains("sans") || name.contains("arial") || name.contains("helvetica") || name.contains("verdana") || name.contains("tahoma") || name.contains("calibri") || name.contains("segoe"))
        {
            return false;
        }
        return font->getFontDescriptor()->isSerif() || name.contains("times") || name.contains("serif") || name.contains("roman") || name.contains("georgia") || name.contains("garamond") || name.contains("cambria");
    }

    static PDFStampFont getFallbackFont(const PDFFont* font)
    {
        const bool bold = isBold(font);
        if (isFixedPitch(font))
        {
            return bold ? PDFStampFont::CourierBold : PDFStampFont::Courier;
        }
        if (isSerif(font))
        {
            return bold ? PDFStampFont::TimesBold : PDFStampFont::TimesRoman;
        }
        return bold ? PDFStampFont::HelveticaBold : PDFStampFont::Helvetica;
    }

    static PDFReal getAscent(const PDFFont* font)
    {
        const PDFReal ascent = font ? font->getFontDescriptor()->ascent : 0.0;
        return (ascent > 100.0 && ascent < 1500.0) ? ascent / 1000.0 : 0.75;
    }

    static PDFReal getDescent(const PDFFont* font)
    {
        const PDFReal descent = font ? font->getFontDescriptor()->descent : 0.0;
        return (descent < -10.0 && descent > -1000.0) ? descent / 1000.0 : -0.25;
    }

    static PDFReal cross(QPointF a, QPointF b)
    {
        return a.x() * b.y() - a.y() * b.x();
    }

    static PDFReal dot(QPointF a, QPointF b)
    {
        return a.x() * b.x() + a.y() * b.y();
    }

    static PDFReal length(QPointF a)
    {
        return std::sqrt(dot(a, a));
    }

    /// Normalized name of a font family (lower case letters and digits only)
    static QString normalizeFamilyName(QString name)
    {
        QString result;
        for (const QChar character : name)
        {
            if (character.isLetterOrNumber())
            {
                result.append(character.toLower());
            }
        }
        return result;
    }

    /// Finds a family of the fonts of the system (or of the application), which matches
    /// the PostScript name of the font of the page (ArialMT = Arial, TimesNewRomanPS-BoldMT
    /// = Times New Roman, Calibri-Bold = Calibri). Returns an empty string, if none matches.
    static QString findSystemFamily(const QString& fontName)
    {
        if (fontName.isEmpty() || !qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        {
            return QString();
        }

        QString baseName = fontName;
        const qsizetype separator = baseName.indexOf(QRegularExpression("[-,]"));
        if (separator > 0)
        {
            baseName = baseName.left(separator);
        }

        QString normalized = normalizeFamilyName(baseName);
        for (const char* suffix : { "psmt", "mt", "ps" })
        {
            if (normalized.size() > 4 && normalized.endsWith(QLatin1String(suffix)))
            {
                normalized.chop(qsizetype(qstrlen(suffix)));
                break;
            }
        }

        if (normalized.isEmpty())
        {
            return QString();
        }

        const QStringList families = QFontDatabase::families();
        for (const QString& family : families)
        {
            if (normalizeFamilyName(family) == normalized)
            {
                return family;
            }
        }

        return QString();
    }

    /// Returns a family of the fonts of the application (Liberation fonts, metric
    /// compatible with Arial, Times New Roman and Courier New)
    static QString getBundledFamily(bool serif, bool fixedPitch, bool bold, bool italic)
    {
        static QMutex mutex;
        static std::map<QString, QString> families;

        QString style;
        if (bold && italic)
        {
            style = "BoldItalic";
        }
        else if (bold)
        {
            style = "Bold";
        }
        else if (italic)
        {
            style = "Italic";
        }
        else
        {
            style = "Regular";
        }

        const QString fileName = QString(":/fonts/liberation-fonts-ttf/Liberation%1-%2.ttf").arg(fixedPitch ? "Mono" : (serif ? "Serif" : "Sans"), style);

        QMutexLocker lock(&mutex);
        auto it = families.find(fileName);
        if (it != families.cend())
        {
            return it->second;
        }

        QString family;
        if (qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        {
            const int fontId = QFontDatabase::addApplicationFont(fileName);
            const QStringList fontFamilies = fontId >= 0 ? QFontDatabase::applicationFontFamilies(fontId) : QStringList();
            if (!fontFamilies.isEmpty())
            {
                family = fontFamilies.front();
            }
        }

        families[fileName] = family;
        return family;
    }

    /// Embeds the font as a subset of the characters of the text and of the printable
    /// characters of Latin-1 (so the text can be changed later without another font).
    /// Returns nullptr, if the font can't be embedded (the font doesn't allow embedding,
    /// or it can't write all characters of the text).
    static PDFPageTextEditEmbeddedFontPointer createEmbeddedFont(const QFont& font, const QString& text)
    {
        if (!qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        {
            return nullptr;
        }

        // Characters of the subset
        QString characters;
        std::set<char32_t> uniqueCharacters;
        for (const uint codePoint : text.toUcs4())
        {
            if (codePoint >= 32 && uniqueCharacters.insert(char32_t(codePoint)).second)
            {
                const char32_t character = char32_t(codePoint);
                characters.append(QString::fromUcs4(&character, 1));
            }
        }

        if (!characters.contains(QChar(' ')))
        {
            characters.append(QChar(' '));
            uniqueCharacters.insert(U' ');
        }

        // Printable characters of Latin-1 are added, they are not required
        std::set<char32_t> optionalCharacters;
        for (char32_t character = 0x21; character <= 0xFF; ++character)
        {
            if ((character < 0x7F || character > 0xA0) && !uniqueCharacters.count(character))
            {
                optionalCharacters.insert(character);
                characters.append(QString::fromUcs4(&character, 1));
            }
        }

        QBuffer buffer;
        buffer.open(QIODevice::ReadWrite);
        {
            QPdfWriter writer(&buffer);
            writer.setResolution(72);
            writer.setPageSize(QPageSize(QSizeF(14400.0, 72.0), QPageSize::Point));
            writer.setPageMargins(QMarginsF(0, 0, 0, 0));
            QPainter painter(&writer);
            QFont drawnFont = font;
            drawnFont.setPixelSize(12);
            painter.setFont(drawnFont);
            painter.drawText(QPointF(4.0, 36.0), characters);
        }

        PDFDocumentReader reader(nullptr, nullptr, false, false);
        PDFDocument document = reader.readFromBuffer(buffer.data());
        if (reader.getReadingResult() != PDFDocumentReader::Result::OK || document.getCatalog()->getPageCount() == 0)
        {
            return nullptr;
        }

        const PDFPage* page = document.getCatalog()->getPage(0);
        const PDFObjectStorage& storage = document.getStorage();
        const PDFDictionary* resources = storage.getDictionaryFromObject(page->getResources());
        const PDFDictionary* fonts = resources ? storage.getDictionaryFromObject(resources->get("Font")) : nullptr;
        if (!fonts)
        {
            // The font was drawn by paths (it doesn't allow embedding)
            return nullptr;
        }

        for (size_t i = 0; i < fonts->getCount(); ++i)
        {
            const PDFObject fontObject = fonts->getValue(i);
            const QByteArray fontKey = fonts->getKey(i).getString();
            if (!fontObject.isReference())
            {
                continue;
            }

            PDFFontPointer pdfFont;
            try
            {
                pdfFont = PDFFont::createFont(fontObject, fontKey, &document);
            }
            catch (const PDFException&)
            {
                continue;
            }

            if (!pdfFont)
            {
                continue;
            }

            // Does the font write all characters? (spaces can be written as gaps,
            // Qt maps the space glyph to the tabulator)
            std::map<char32_t, QByteArray> codes;
            bool isValid = true;
            for (const char32_t character : uniqueCharacters)
            {
                QByteArray code = pdfFont->encodeCharacter(character);
                if (code.isEmpty() && character == U' ')
                {
                    code = pdfFont->encodeCharacter(U'\t');
                }

                if (!code.isEmpty())
                {
                    codes[character] = code;
                }
                else if (character != U' ' && character != U' ')
                {
                    isValid = false;
                    break;
                }
            }

            if (!isValid)
            {
                continue;
            }

            for (const char32_t character : optionalCharacters)
            {
                QByteArray code = pdfFont->encodeCharacter(character);
                if (!code.isEmpty())
                {
                    codes[character] = code;
                }
            }

            auto embeddedFont = std::make_shared<PDFPageTextEditEmbeddedFont>();
            embeddedFont->fontObject = fontObject;
            embeddedFont->font = pdfFont;
            embeddedFont->codes = std::move(codes);
            embeddedFont->familyName = font.family();
            embeddedFont->document = std::move(document);

            // Font was created with the temporary document, which has moved - create
            // it again from the document at its final place
            try
            {
                embeddedFont->font = PDFFont::createFont(embeddedFont->fontObject, fontKey, &embeddedFont->document);
            }
            catch (const PDFException&)
            {
                return nullptr;
            }

            return embeddedFont;
        }

        return nullptr;
    }
};

/// Processes the page and collects the text showing operators with their geometry
class PDFPageTextEditProcessor : public PDFPageContentProcessor
{
    using BaseClass = PDFPageContentProcessor;

public:
    PDFPageTextEditProcessor(const PDFPage* page,
                             const PDFDocument* document,
                             const PDFFontCache* fontCache,
                             const PDFICCProfileCache* iccProfileCache,
                             const PDFCMS* cms,
                             const PDFOptionalContentActivity* optionalContentActivity,
                             const PDFMeshQualitySettings& meshQualitySettings,
                             std::vector<PDFPageTextEditSource>* sources,
                             std::vector<PDFPageTextEditSegment>* segments) :
        BaseClass(page, document, fontCache, iccProfileCache, cms, optionalContentActivity, QTransform(), meshQualitySettings),
        m_sources(sources),
        m_segments(segments)
    {
        Frame rootFrame;
        rootFrame.isRoot = true;
        rootFrame.source = getNextRootSource(-1);
        m_frames.push_back(rootFrame);
    }

protected:
    virtual bool isContentKindSuppressed(ContentKind kind) const override
    {
        switch (kind)
        {
            case ContentKind::Shapes:
            case ContentKind::Text:
            case ContentKind::Images:
            case ContentKind::Shading:
                return true;

            default:
                return false;
        }
    }

    virtual void performInterceptInstruction(Operator currentOperator, ProcessOrder processOrder, const QByteArray& operatorAsText) override
    {
        BaseClass::performInterceptInstruction(currentOperator, processOrder, operatorAsText);

        if (processOrder == ProcessOrder::BeforeOperation)
        {
            Frame& frame = m_frames.back();
            const PDFInteger operation = resolveOperation(frame, operatorAsText);

            OperationInfo info;
            info.source = operation >= 0 ? frame.source : -1;
            info.operation = operation;
            m_operations.push_back(info);

            // Child frame - content painted by this operator (form XObject, glyphs
            // of a Type 3 font, cells of a tiling pattern)
            Frame childFrame;
            if (info.operation >= 0 && operatorAsText == "Do")
            {
                childFrame.source = getFormSource(info.source, info.operation);
            }
            m_frames.push_back(childFrame);
        }
        else
        {
            if (m_frames.size() > 1)
            {
                m_frames.pop_back();
            }

            if (!m_operations.empty())
            {
                const OperationInfo info = m_operations.back();
                m_operations.pop_back();

                if (info.operation >= 0 && operatorAsText == "Tf")
                {
                    const PDFPageTextEditOperation& operation = (*m_sources)[info.source].operations[info.operation];
                    if (!operation.operands.empty() && operation.operands.front().type == PDFLexicalAnalyzer::TokenType::Name && getGraphicState()->getTextFont())
                    {
                        m_fontNames[std::make_pair(info.source, getGraphicState()->getTextFont().get())] = operation.operands.front().data;
                        m_fonts.insert(getGraphicState()->getTextFont());
                    }
                }
            }

            if (!m_pendingCharacterSegments.empty() && m_frames.size() < m_currentSegmentDepth)
            {
                m_pendingCharacterSegments.clear();
                m_pendingCharacterIndex = 0;
                m_currentSegments.clear();
            }
        }
    }

    virtual void performProcessTextSequence(const TextSequence& textSequence, ProcessOrder order) override
    {
        BaseClass::performProcessTextSequence(textSequence, order);

        if (order != ProcessOrder::BeforeOperation)
        {
            return;
        }

        m_currentSegments.clear();
        m_pendingCharacterSegments.clear();
        m_pendingCharacterIndex = 0;

        if (isContentSuppressed() || m_operations.empty())
        {
            return;
        }

        const PDFPageContentProcessorState* state = getGraphicState();
        const OperationInfo& info = m_operations.back();

        PDFPageTextEditSegment segment;
        segment.source = info.source;
        segment.operation = info.operation;
        segment.font = state->getTextFont();
        segment.fontSize = state->getTextFontSize();
        segment.characterSpacing = state->getTextCharacterSpacing();
        segment.wordSpacing = state->getTextWordSpacing();
        segment.horizontalScaling = state->getTextHorizontalScaling();
        segment.renderingMode = state->getTextRenderingMode();
        segment.color = state->getFillColor();
        segment.textToPage = state->getTextMatrix() * state->getCurrentTransformationMatrix();
        segment.textMatrix = state->getTextMatrix();
        segment.textLineMatrix = state->getTextLineMatrix();
        segment.ctm = state->getCurrentTransformationMatrix();

        const PDFPageTextEditOperation* operation = nullptr;
        if (info.operation >= 0)
        {
            const PDFPageTextEditSource& source = (*m_sources)[info.source];
            operation = &source.operations[info.operation];
            segment.command = operation->command;
            segment.textObject = operation->textObject;

            auto it = m_fontNames.find(std::make_pair(info.source, segment.font.get()));
            if (it != m_fontNames.cend())
            {
                segment.fontResourceName = it->second;
            }

            if (!PDFPageTextEditorHelper::isTextShowingOperator(operation->command))
            {
                segment.notEditableReason = PDFTranslationContext::tr("Text is not written by a text showing operator.");
            }
            else if (!segment.font)
            {
                segment.notEditableReason = PDFTranslationContext::tr("Text has no font.");
            }
            else if (segment.font->getFontType() == FontType::Type3)
            {
                segment.notEditableReason = PDFTranslationContext::tr("Text written by a Type 3 font can't be changed.");
            }
            else if (!isTextRenderingModeFilled(segment.renderingMode) && !isTextRenderingModeStroked(segment.renderingMode))
            {
                segment.notEditableReason = PDFTranslationContext::tr("Text is invisible - the visible letters are drawn as lines (for example by an AutoCAD SHX font) or they are a part of an image.");
            }
            else
            {
                segment.isEditable = true;
            }
        }
        else
        {
            const PDFInteger source = m_frames.size() >= 2 ? m_frames[m_frames.size() - 2].source : -1;
            if (source >= 0 && !(*m_sources)[source].isReliable)
            {
                segment.notEditableReason = (*m_sources)[source].notReliableReason;
            }
            else
            {
                segment.notEditableReason = PDFTranslationContext::tr("Text is a part of a pattern or of a glyph of a Type 3 font.");
            }
        }

        // Index of the operand of each item of the text sequence (TJ operator only).
        // Positioned parts of a TJ array (for example columns of a table, or
        // the values of a calculation grid) are separate segments.
        std::vector<PDFInteger> itemOperands(textSequence.items.size(), -1);
        bool hasOperandIndices = false;
        if (segment.isEditable && operation && operation->command == "TJ")
        {
            const auto& operands = getOperands();
            if (operands.size() == operation->operands.size() && operands.size() >= 2)
            {
                PDFRenderErrorReporterDummy reporter;
                PDFRealizedFontPointer realizedFont = getFontCache()->getRealizedFont(segment.font, segment.fontSize, &reporter);
                size_t itemIndex = 0;
                bool isValid = static_cast<bool>(realizedFont);
                for (size_t i = 1; isValid && i + 1 < operands.size(); ++i)
                {
                    switch (operands[i].type)
                    {
                        case PDFLexicalAnalyzer::TokenType::Integer:
                        case PDFLexicalAnalyzer::TokenType::Real:
                        {
                            if (itemIndex < itemOperands.size())
                            {
                                itemOperands[itemIndex++] = PDFInteger(i);
                            }
                            else
                            {
                                isValid = false;
                            }
                            break;
                        }

                        case PDFLexicalAnalyzer::TokenType::String:
                        {
                            TextSequence stringSequence;
                            realizedFont->fillTextSequence(operands[i].data.getByteArray(), stringSequence, &reporter);
                            for (size_t j = 0; j < stringSequence.items.size(); ++j)
                            {
                                if (itemIndex < itemOperands.size())
                                {
                                    itemOperands[itemIndex++] = PDFInteger(i);
                                }
                                else
                                {
                                    isValid = false;
                                }
                            }
                            break;
                        }

                        default:
                            isValid = false;
                            break;
                    }
                }

                hasOperandIndices = isValid && itemIndex == itemOperands.size();
            }
        }

        const PDFFontCMap* cmap = segment.font ? segment.font->getCMap() : nullptr;
        const bool isType0 = segment.font && segment.font->getFontType() == FontType::Type0;
        const PDFReal absoluteFontSize = qAbs(segment.fontSize);
        const PDFReal horizontalScaling = segment.horizontalScaling * 0.01;

        PDFPageTextEditSegment currentSegment = segment;
        PDFReal pendingGap = 0.0;          // Width of the numbers after the last character (text space)
        PDFReal pendingGapEm = 0.0;        // The same width in ems
        bool hasCharacters = false;

        auto finishSegment = [&]()
        {
            if (hasCharacters)
            {
                m_segments->push_back(currentSegment);
                m_currentSegments.push_back(PDFInteger(m_segments->size()) - 1);
            }

            currentSegment = segment;
            pendingGap = 0.0;
            pendingGapEm = 0.0;
            hasCharacters = false;
        };

        for (size_t itemIndex = 0; itemIndex < textSequence.items.size(); ++itemIndex)
        {
            const TextSequenceItem& item = textSequence.items[itemIndex];
            const PDFInteger operandIndex = itemOperands[itemIndex];

            if (item.isCharacter() || item.isContentStream())
            {
                if (hasCharacters && pendingGapEm > 0.15 && !currentSegment.text.endsWith(QChar(' ')) && item.character != QChar(' ') && item.character != QChar('\t'))
                {
                    currentSegment.text.append(QChar(' '));
                }

                // Some producers map the space glyph to the tabulator (for example Qt)
                const QChar character = item.character.isNull() ? QChar(QChar::ReplacementCharacter) : (item.character == QChar('\t') ? QChar(' ') : item.character);
                currentSegment.text.append(character);
                currentSegment.width += pendingGap + (item.advance + segment.characterSpacing + (item.character == QChar(QChar::Space) ? segment.wordSpacing : 0.0)) * horizontalScaling;
                pendingGap = 0.0;
                pendingGapEm = 0.0;

                if (hasOperandIndices)
                {
                    if (currentSegment.firstOperand < 0)
                    {
                        currentSegment.firstOperand = operandIndex;
                    }
                    currentSegment.lastOperand = operandIndex;
                }
                hasCharacters = true;

                const bool hasGlyph = item.isContentStream() || (item.glyph && (!item.glyph->isEmpty() || item.character.isSpace()));
                if (!item.character.isNull() && hasGlyph)
                {
                    QByteArray code;
                    if (isType0)
                    {
                        if (cmap)
                        {
                            code = cmap->encode(item.cid);
                        }
                    }
                    else if (item.cid < 256)
                    {
                        code = QByteArray(1, static_cast<char>(item.cid));
                    }

                    if (!code.isEmpty())
                    {
                        currentSegment.codes[item.character.unicode()] = code;
                        if (item.character == QChar('\t'))
                        {
                            currentSegment.codes.emplace(U' ', code);
                        }
                    }
                }

                if (item.glyph && !item.character.isNull())
                {
                    // Character, for which the processor reports its position
                    m_pendingCharacterSegments.push_back(PDFInteger(m_segments->size()));
                }
            }
            else
            {
                const PDFReal gapEm = -item.advance * 0.001;
                if (hasOperandIndices && hasCharacters && (gapEm > 1.0 || gapEm < -0.3))
                {
                    // Positioned part of the array, the next characters are a new segment
                    finishSegment();
                    continue;
                }

                pendingGap += gapEm * absoluteFontSize * horizontalScaling;
                pendingGapEm += gapEm;
            }
        }
        finishSegment();

        if (!hasOperandIndices)
        {
            for (PDFInteger segmentIndex : m_currentSegments)
            {
                (*m_segments)[segmentIndex].firstOperand = -1;
                (*m_segments)[segmentIndex].lastOperand = -1;
            }
        }

        m_currentSegmentDepth = m_frames.size();
    }
    virtual void performOutputCharacter(const PDFTextCharacterInfo& info) override
    {
        BaseClass::performOutputCharacter(info);

        if (m_pendingCharacterIndex >= m_pendingCharacterSegments.size() || m_frames.size() != m_currentSegmentDepth)
        {
            return;
        }

        const PDFInteger segmentIndex = m_pendingCharacterSegments[m_pendingCharacterIndex++];
        if (segmentIndex < 0 || segmentIndex >= PDFInteger(m_segments->size()))
        {
            return;
        }

        PDFPageTextEditSegment& segment = (*m_segments)[segmentIndex];
        PDFPageTextEditCharacter character;
        character.start = info.matrix.map(QPointF(0.0, 0.0));
        character.end = info.isVerticalWritingSystem ? info.matrix.map(QPointF(0.0, info.advance)) : info.matrix.map(QPointF(info.advance, 0.0));
        character.up = info.matrix.map(QPointF(0.0, info.fontSize)) - character.start;
        segment.characters.push_back(character);
    }

private:
    struct Frame
    {
        PDFInteger source = -1;
        size_t next = 0;
        bool isRoot = false;
    };

    struct OperationInfo
    {
        PDFInteger source = -1;
        PDFInteger operation = -1;
    };

    PDFInteger getNextRootSource(PDFInteger source) const
    {
        for (PDFInteger i = source + 1; i < PDFInteger(m_sources->size()); ++i)
        {
            if ((*m_sources)[i].contentStreamIndex >= 0)
            {
                return i;
            }
        }
        return -1;
    }

    PDFInteger resolveOperation(Frame& frame, const QByteArray& command)
    {
        if (frame.source < 0)
        {
            return -1;
        }

        if (frame.isRoot)
        {
            // Operators of the page contents follow each other over the content streams
            while (frame.source >= 0 && (*m_sources)[frame.source].isReliable && frame.next >= (*m_sources)[frame.source].operations.size())
            {
                frame.source = getNextRootSource(frame.source);
                frame.next = 0;
            }

            if (frame.source < 0)
            {
                return -1;
            }

            if (!(*m_sources)[frame.source].isReliable)
            {
                // We don't know, where the content stream ends, so the following
                // content streams can't be matched either.
                markRootLost(frame.source, (*m_sources)[frame.source].notReliableReason);
                frame.source = -1;
                return -1;
            }
        }

        PDFPageTextEditSource& source = (*m_sources)[frame.source];
        if (!source.isReliable)
        {
            return -1;
        }

        if (frame.next >= source.operations.size() || source.operations[frame.next].command != command)
        {
            const QString reason = PDFTranslationContext::tr("Content stream can't be read reliably.");
            source.isReliable = false;
            source.notReliableReason = reason;
            if (frame.isRoot)
            {
                markRootLost(frame.source, reason);
                frame.source = -1;
            }
            return -1;
        }

        return PDFInteger(frame.next++);
    }

    void markRootLost(PDFInteger fromSource, const QString& reason)
    {
        for (PDFInteger i = fromSource; i < PDFInteger(m_sources->size()); ++i)
        {
            PDFPageTextEditSource& source = (*m_sources)[i];
            if (source.contentStreamIndex >= 0 && source.isReliable)
            {
                source.isReliable = false;
                source.notReliableReason = reason;
            }
        }
    }

    PDFInteger getFormSource(PDFInteger parent, PDFInteger operationIndex)
    {
        const PDFPageTextEditOperation& operation = (*m_sources)[parent].operations[operationIndex];
        if (operation.operands.size() != 1 || operation.operands.front().type != PDFLexicalAnalyzer::TokenType::Name)
        {
            return -1;
        }

        const PDFDictionary* xobjectDictionary = getXObjectDictionary();
        if (!xobjectDictionary)
        {
            return -1;
        }

        const QByteArray& name = operation.operands.front().data;
        const PDFObject& entry = xobjectDictionary->get(name);
        if (!entry.isReference())
        {
            return -1;
        }

        const PDFObjectReference reference = entry.getReference();
        for (PDFInteger i = 0; i < PDFInteger(m_sources->size()); ++i)
        {
            const PDFPageTextEditSource& source = (*m_sources)[i];
            if (source.parent == parent && source.xobjectName == name && source.reference == reference)
            {
                return i;
            }
        }

        const PDFDocument* document = getDocument();
        const PDFObject& object = document->getObjectByReference(reference);
        if (!object.isStream())
        {
            return -1;
        }

        const PDFStream* stream = object.getStream();
        const PDFDictionary* dictionary = stream->getDictionary();
        PDFDocumentDataLoaderDecorator loader(document);
        if (loader.readNameFromDictionary(dictionary, "Subtype") != "Form")
        {
            return -1;
        }

        PDFPageTextEditSource source;
        source.parent = parent;
        source.xobjectName = name;
        source.reference = reference;

        const PDFObject& resources = document->getObject(dictionary->get("Resources"));
        source.hasOwnResources = resources.isDictionary();
        source.resources = source.hasOwnResources ? resources : (*m_sources)[parent].resources;

        try
        {
            source.content = document->getDecodedStream(stream);
            if (!PDFPageTextEditorHelper::readOperations(source.content, source.operations, source.notReliableReason))
            {
                source.isReliable = false;
            }
        }
        catch (const PDFException& exception)
        {
            source.isReliable = false;
            source.notReliableReason = exception.getMessage();
        }

        m_sources->push_back(std::move(source));
        return PDFInteger(m_sources->size()) - 1;
    }

    std::vector<PDFPageTextEditSource>* m_sources;
    std::vector<PDFPageTextEditSegment>* m_segments;
    std::vector<Frame> m_frames;
    std::vector<OperationInfo> m_operations;
    std::map<std::pair<PDFInteger, const PDFFont*>, QByteArray> m_fontNames;
    std::set<PDFFontPointer> m_fonts;   ///< Fonts are held, so the addresses are not reused
    std::vector<PDFInteger> m_currentSegments;          ///< Segments of the text showing operator being processed
    std::vector<PDFInteger> m_pendingCharacterSegments; ///< Segments of the characters, whose positions are reported
    size_t m_pendingCharacterIndex = 0;
    size_t m_currentSegmentDepth = 0;
};

class PDFPageTextEditor::Implementation
{
public:
    const PDFDocument* document = nullptr;
    PDFInteger pageIndex = -1;
    const PDFFontCache* fontCache = nullptr;
    std::unique_ptr<PDFFontCache> ownFontCache;
    std::unique_ptr<PDFOptionalContentActivity> ownOptionalContentActivity;
    std::unique_ptr<PDFCMSGeneric> ownCms;

    std::vector<PDFPageTextEditSource> sources;
    std::vector<PDFPageTextEditSegment> segments;
    std::vector<PDFPageTextEditLineData> lineData;
    std::vector<PDFPageTextLine> lines;
    std::vector<PDFObjectReference> contentReferences;
    bool isContentsArray = false;

    void analyze(const PDFICCProfileCache* iccProfileCache, const PDFCMS* cms, const PDFOptionalContentActivity* optionalContentActivity);
    void createLines();
    bool canJoin(const PDFPageTextEditSegment& previous, const PDFPageTextEditSegment& next, bool* insertSpace) const;

    struct Splice
    {
        PDFInteger start = 0;
        PDFInteger end = 0;
        QByteArray replacement;
    };

    struct EncodedLine
    {
        PDFInteger spliceStart = 0;
        PDFInteger spliceEnd = 0;
        QByteArray operatorText;
        PDFPageTextEditFallback fallback;
    };

    /// Element of a TJ array: a string, or a number (gap for a space,
    /// which can't be written by the font)
    struct Element
    {
        QByteArray bytes;
        PDFReal number = 0.0;
        bool isNumber = false;
    };

    /// Text encoded by the font of a segment (or by a standard font)
    struct EncodedRun
    {
        std::vector<Element> elements;
        PDFReal width = 0.0;    ///< Width in the text space
        PDFPageTextEditFallback fallback;
    };

    PDFRealizedFontPointer getRealizedFont(const PDFPageTextEditSegment& segment) const;
    bool encodeRun(const PDFPageTextEditSegment& segment, const PDFRealizedFontPointer& realizedFont,
                   const QString& text, const PDFPageTextEditFallback* forcedFallback, EncodedRun& run,
                   QString& errorMessage, QString& missingCharacters) const;

    /// Encodes the text by the font of the segment, returns the characters, which can't be written
    QString encodeWithFont(const PDFPageTextEditSegment& segment, const PDFRealizedFontPointer& realizedFont,
                           const QString& text, EncodedRun& run) const;
    bool chooseFallback(const PDFPageTextEditSegment& segment, const QString& text, const QString& missing,
                        PDFPageTextEditFallback& fallback, QString& errorMessage) const;
    static QByteArray formatArrayElements(const std::vector<Element>& elements, PDFReal leadingNumber);
    static QByteArray formatShowText(const std::vector<Element>& elements);
    static QByteArray formatMatrix(const QTransform& matrix);
    static QByteArray getOperatorPrefix(const PDFPageTextEditSource& source, const PDFPageTextEditOperation& operation);

    bool encodeLine(size_t lineIndex, const QString& text, Alignment alignment,
                    PDFPageTextEditFallbackFonts& fallbackFontsBySource,
                    EncodedLine& encodedLine, QString& errorMessage, QString& missingCharacters) const;

    /// Paragraphs - lines of a block of text, which wrap onto the next line
    std::vector<Paragraph> paragraphs;
    std::vector<PDFInteger> lineParagraphs;     ///< Paragraph of each line

    void createParagraphs();
    bool canJoinParagraph(const Paragraph& paragraph, size_t previousLine, size_t nextLine, int* alignments, PDFReal* spacing) const;
    void finishParagraph(Paragraph& paragraph, int alignments, PDFReal spacing) const;

    /// Frame of the paragraph in the page space: origin at the start of the baseline
    /// of the first line, unit vector along the baseline and unit vector up
    void getParagraphFrame(const Paragraph& paragraph, QPointF& origin, QPointF& along, QPointF& up) const;

    /// Splits the text into the lines, which fit into the width (in the page space)
    QStringList wrapText(const PDFPageTextEditSegment& segment, const PDFRealizedFontPointer& realizedFont,
                         const QString& text, const PDFPageTextEditFallback& fallback, PDFReal width, PDFReal pageScale) const;

    Result writeSplices(std::map<PDFInteger, std::vector<Splice>>& splices,
                        const PDFPageTextEditFallbackFonts& fallbackFontsBySource,
                        Result result) const;

    static PDFReal getTextSpaceToNumber(const PDFPageTextEditSegment& segment);
    void getRemovalSplice(const PDFPageTextEditSegment& segment, Splice& splice) const;

    QByteArray getFallbackFontResourceName(PDFInteger sourceIndex, const PDFPageTextEditFallback& font,
                                           PDFPageTextEditFallbackFonts& fallbackFontsBySource) const;
};

void PDFPageTextEditor::Implementation::analyze(const PDFICCProfileCache* iccProfileCache, const PDFCMS* cms, const PDFOptionalContentActivity* optionalContentActivity)
{
    const PDFCatalog* catalog = document->getCatalog();
    const PDFPage* page = catalog->getPage(pageIndex);
    if (!page)
    {
        return;
    }

    const PDFObjectStorage& storage = document->getStorage();
    const PDFDictionary* pageDictionary = storage.getDictionaryFromObject(storage.getObjectByReference(page->getPageReference()));
    if (!pageDictionary)
    {
        return;
    }

    // References of the content streams of the page
    PDFObject contents = pageDictionary->get("Contents");
    if (contents.isReference())
    {
        const PDFObjectReference reference = contents.getReference();
        contents = storage.getObjectByReference(reference);
        if (contents.isStream())
        {
            contentReferences.push_back(reference);
        }
    }

    if (contents.isArray())
    {
        isContentsArray = true;
        const PDFArray* array = contents.getArray();
        for (size_t i = 0; i < array->getCount(); ++i)
        {
            const PDFObject& item = array->getItem(i);
            contentReferences.push_back(item.isReference() ? item.getReference() : PDFObjectReference());
        }
    }

    for (size_t i = 0; i < contentReferences.size(); ++i)
    {
        PDFPageTextEditSource source;
        source.contentStreamIndex = PDFInteger(i);
        source.reference = contentReferences[i];
        source.resources = page->getResources();
        source.hasOwnResources = true;

        const PDFObject& object = storage.getObjectByReference(contentReferences[i]);
        if (object.isStream())
        {
            try
            {
                source.content = document->getDecodedStream(object.getStream());
                if (!PDFPageTextEditorHelper::readOperations(source.content, source.operations, source.notReliableReason))
                {
                    source.isReliable = false;
                }
            }
            catch (const PDFException& exception)
            {
                source.isReliable = false;
                source.notReliableReason = exception.getMessage();
            }
        }

        sources.push_back(std::move(source));
    }

    if (!fontCache)
    {
        ownFontCache = std::make_unique<PDFFontCache>(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
        if (!optionalContentActivity)
        {
            ownOptionalContentActivity = std::make_unique<PDFOptionalContentActivity>(document, OCUsage::View, nullptr);
            optionalContentActivity = ownOptionalContentActivity.get();
        }
        ownFontCache->setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(document), const_cast<PDFOptionalContentActivity*>(optionalContentActivity)));
        fontCache = ownFontCache.get();
    }

    if (!optionalContentActivity)
    {
        ownOptionalContentActivity = std::make_unique<PDFOptionalContentActivity>(document, OCUsage::View, nullptr);
        optionalContentActivity = ownOptionalContentActivity.get();
    }

    if (!cms)
    {
        ownCms = std::make_unique<PDFCMSGeneric>();
        cms = ownCms.get();
    }

    PDFMeshQualitySettings meshQualitySettings;
    PDFPageTextEditProcessor processor(page, document, fontCache, iccProfileCache, cms, optionalContentActivity, meshQualitySettings, &sources, &segments);
    processor.processContents();

    createLines();
    createParagraphs();
}

bool PDFPageTextEditor::Implementation::canJoin(const PDFPageTextEditSegment& previous, const PDFPageTextEditSegment& next, bool* insertSpace) const
{
    *insertSpace = false;

    if (!previous.isEditable || !next.isEditable ||
        previous.source != next.source ||
        previous.operation == next.operation ||
        previous.textObject != next.textObject ||
        previous.textObject < 0 ||
        previous.font != next.font ||
        !qFuzzyCompare(previous.fontSize, next.fontSize) ||
        previous.renderingMode != next.renderingMode ||
        previous.color != next.color ||
        (next.command != "Tj" && next.command != "TJ") ||
        previous.characters.empty() || next.characters.empty())
    {
        return false;
    }

    const PDFPageTextEditCharacter& last = previous.characters.back();
    const PDFPageTextEditCharacter& first = next.characters.front();
    const QPointF direction = last.end - last.start;
    const PDFReal height = PDFPageTextEditorHelper::length(last.up);
    if (height <= 0.0)
    {
        return false;
    }

    // Same direction of the text (and the same height)
    const QPointF nextDirection = first.end - first.start;
    const PDFReal directionLength = PDFPageTextEditorHelper::length(direction);
    const PDFReal nextDirectionLength = PDFPageTextEditorHelper::length(nextDirection);
    QPointF unit = PDFPageTextEditorHelper::length(last.up) > 0.0 ? QPointF(last.up.y(), -last.up.x()) / height : QPointF(1.0, 0.0);
    if (directionLength > 0.0 && nextDirectionLength > 0.0)
    {
        unit = direction / directionLength;
        const PDFReal sine = PDFPageTextEditorHelper::cross(unit, nextDirection / nextDirectionLength);
        if (qAbs(sine) > 0.05)
        {
            return false;
        }
    }

    const PDFReal nextHeight = PDFPageTextEditorHelper::length(first.up);
    if (qAbs(nextHeight - height) > 0.05 * height)
    {
        return false;
    }

    const QPointF delta = first.start - last.end;
    const PDFReal along = PDFPageTextEditorHelper::dot(delta, unit);
    const PDFReal perpendicular = PDFPageTextEditorHelper::cross(unit, delta);

    if (qAbs(perpendicular) > 0.2 * height || along < -0.3 * height || along > 1.0 * height)
    {
        return false;
    }

    if (along > 0.15 * height && !previous.text.endsWith(QChar(' ')) && !next.text.startsWith(QChar(' ')))
    {
        *insertSpace = true;
    }

    return true;
}

void PDFPageTextEditor::Implementation::createLines()
{
    for (size_t i = 0; i < segments.size(); ++i)
    {
        if (segments[i].characters.empty())
        {
            // Invisible (for example clipped out, or without any glyph)
            continue;
        }

        bool insertSpace = false;
        if (!lineData.empty())
        {
            const PDFPageTextEditSegment& previous = segments[lineData.back().segments.back()];
            if (canJoin(previous, segments[i], &insertSpace))
            {
                lineData.back().segments.push_back(i);
                PDFPageTextLine& line = lines.back();
                if (insertSpace)
                {
                    line.text.append(QChar(' '));
                }
                line.text.append(segments[i].text);
                continue;
            }
        }

        PDFPageTextEditLineData data;
        data.segments.push_back(i);
        lineData.push_back(std::move(data));

        const PDFPageTextEditSegment& segment = segments[i];
        PDFPageTextLine line;
        line.text = segment.text;
        line.isEditable = segment.isEditable;
        line.notEditableReason = segment.notEditableReason;
        line.color = segment.color;

        if (segment.isEditable && !sources[segment.source].isReliable)
        {
            line.isEditable = false;
            line.notEditableReason = sources[segment.source].notReliableReason;
        }

        if (const PDFFont* font = segment.font.get())
        {
            line.fontName = PDFPageTextEditorHelper::getFontName(font);
            line.isBold = PDFPageTextEditorHelper::isBold(font);
            line.isItalic = PDFPageTextEditorHelper::isItalic(font);
            line.isSerif = PDFPageTextEditorHelper::isSerif(font);
            line.isFixedPitch = PDFPageTextEditorHelper::isFixedPitch(font);
        }

        lines.push_back(std::move(line));
    }

    // Geometry of the lines
    for (size_t i = 0; i < lines.size(); ++i)
    {
        PDFPageTextLine& line = lines[i];
        const PDFPageTextEditSegment& firstSegment = segments[lineData[i].segments.front()];
        const PDFPageTextEditSegment& lastSegment = segments[lineData[i].segments.back()];
        const PDFPageTextEditCharacter& firstCharacter = firstSegment.characters.front();
        const PDFPageTextEditCharacter& lastCharacter = lastSegment.characters.back();

        const PDFFont* font = firstSegment.font.get();
        const PDFReal ascent = PDFPageTextEditorHelper::getAscent(font);
        const PDFReal descent = PDFPageTextEditorHelper::getDescent(font);
        const QPointF up = firstCharacter.up;

        line.baselineStart = firstCharacter.start;
        line.baselineEnd = lastCharacter.end;

        // Characters, which are placed before the start (or after the end)
        QPointF direction = line.baselineEnd - line.baselineStart;
        PDFReal length = PDFPageTextEditorHelper::length(direction);
        const PDFReal height = PDFPageTextEditorHelper::length(up);
        QPointF unit = (length > 0.0) ? direction / length : (height > 0.0 ? QPointF(up.y(), -up.x()) / height : QPointF(1.0, 0.0));

        PDFReal minimum = 0.0;
        PDFReal maximum = length;
        for (size_t segmentIndex : lineData[i].segments)
        {
            for (const PDFPageTextEditCharacter& character : segments[segmentIndex].characters)
            {
                for (const QPointF& point : { character.start, character.end })
                {
                    const PDFReal position = PDFPageTextEditorHelper::dot(point - line.baselineStart, unit);
                    minimum = qMin(minimum, position);
                    maximum = qMax(maximum, position);
                }
            }
        }

        const QPointF start = line.baselineStart + unit * minimum;
        const QPointF end = line.baselineStart + unit * maximum;

        line.fontHeight = height;
        line.angle = QLineF(QPointF(0.0, 0.0), unit).angle();
        if (line.angle >= 360.0)
        {
            line.angle -= 360.0;
        }

        line.boundingPolygon = QPolygonF({ start + up * descent, end + up * descent, end + up * ascent, start + up * ascent });
    }
}

void PDFPageTextEditor::Implementation::getParagraphFrame(const Paragraph& paragraph, QPointF& origin, QPointF& along, QPointF& up) const
{
    const PDFPageTextLine& line = lines[paragraph.lineIndices.front()];
    const QPolygonF& polygon = line.boundingPolygon;
    origin = line.baselineStart;
    up = QPointF(0.0, 1.0);
    along = QPointF(1.0, 0.0);

    if (polygon.size() == 4)
    {
        const QPointF upVector = polygon[3] - polygon[0];
        const PDFReal upLength = PDFPageTextEditorHelper::length(upVector);
        if (upLength > 0.0)
        {
            up = upVector / upLength;
            along = QPointF(up.y(), -up.x());
        }

        const QPointF alongVector = polygon[1] - polygon[0];
        const PDFReal alongLength = PDFPageTextEditorHelper::length(alongVector);
        if (alongLength > 0.0)
        {
            along = alongVector / alongLength;
        }
    }
}

bool PDFPageTextEditor::Implementation::canJoinParagraph(const Paragraph& paragraph, size_t previousLine, size_t nextLine, int* alignments, PDFReal* spacing) const
{
    const PDFPageTextLine& previous = lines[previousLine];
    const PDFPageTextLine& next = lines[nextLine];
    if (!previous.isEditable || !next.isEditable)
    {
        return false;
    }

    const PDFPageTextEditSegment& previousSegment = segments[lineData[previousLine].segments.front()];
    const PDFPageTextEditSegment& nextSegment = segments[lineData[nextLine].segments.front()];
    if (previousSegment.source != nextSegment.source ||
        previousSegment.font != nextSegment.font ||
        !qFuzzyCompare(previousSegment.fontSize, nextSegment.fontSize) ||
        previousSegment.color != nextSegment.color ||
        previousSegment.renderingMode != nextSegment.renderingMode ||
        !qFuzzyCompare(previousSegment.horizontalScaling, nextSegment.horizontalScaling) ||
        qAbs(previousSegment.characterSpacing - nextSegment.characterSpacing) > 1e-6)
    {
        return false;
    }

    const PDFReal height = previous.fontHeight;
    if (height <= 0.0 || qAbs(next.fontHeight - height) > 0.05 * height)
    {
        return false;
    }

    Paragraph previousParagraph;
    previousParagraph.lineIndices = { previousLine };
    Paragraph nextParagraph;
    nextParagraph.lineIndices = { nextLine };
    QPointF origin, along, up;
    QPointF nextOrigin, nextAlong, nextUp;
    getParagraphFrame(previousParagraph, origin, along, up);
    getParagraphFrame(nextParagraph, nextOrigin, nextAlong, nextUp);

    // Same direction of the text
    if (PDFPageTextEditorHelper::dot(along, nextAlong) < 0.9998 || PDFPageTextEditorHelper::dot(up, nextUp) < 0.9998)
    {
        return false;
    }

    // Next line is below the previous one
    const PDFReal distance = -PDFPageTextEditorHelper::dot(next.baselineStart - origin, up);
    if (distance < 0.8 * height || distance > 2.5 * height)
    {
        return false;
    }

    if (paragraph.lineIndices.size() >= 2 && qAbs(distance - *spacing) > 0.15 * *spacing)
    {
        return false;
    }

    // Lines are aligned to the left, to the center or to the right
    auto getExtent = [&](size_t lineIndex, PDFReal& start, PDFReal& end)
    {
        start = PDFPageTextEditorHelper::dot(lines[lineIndex].baselineStart - origin, along);
        end = PDFPageTextEditorHelper::dot(lines[lineIndex].baselineEnd - origin, along);
    };

    PDFReal previousStart = 0.0, previousEnd = 0.0, nextStart = 0.0, nextEnd = 0.0;
    getExtent(previousLine, previousStart, previousEnd);
    getExtent(nextLine, nextStart, nextEnd);

    const PDFReal tolerance = 0.6 * height;
    int mask = 0;
    if (qAbs(nextStart - previousStart) < tolerance)
    {
        mask |= 1;
    }
    if (qAbs((nextStart + nextEnd) - (previousStart + previousEnd)) * 0.5 < tolerance)
    {
        mask |= 2;
    }
    if (qAbs(nextEnd - previousEnd) < tolerance)
    {
        mask |= 4;
    }
    mask &= *alignments;

    if (!mask || qMin(previousEnd, nextEnd) - qMax(previousStart, nextStart) <= 0.0)
    {
        return false;
    }

    // Previous line is wrapped - it is a sentence, and the first word of the next
    // line wouldn't fit onto it. Lines of a table, of an address or of a list
    // are not joined.
    const QStringList previousWords = previous.text.split(QChar(' '), Qt::SkipEmptyParts);
    const QStringList nextWords = next.text.split(QChar(' '), Qt::SkipEmptyParts);
    if (previousWords.size() < 3 || nextWords.isEmpty())
    {
        return false;
    }

    PDFReal left = qMin(previousStart, nextStart);
    PDFReal right = qMax(previousEnd, nextEnd);
    for (size_t lineIndex : paragraph.lineIndices)
    {
        PDFReal start = 0.0, end = 0.0;
        getExtent(lineIndex, start, end);
        left = qMin(left, start);
        right = qMax(right, end);
    }

    const PDFReal wordWidth = (nextEnd - nextStart) * PDFReal(nextWords.front().size()) / PDFReal(qMax(1, int(next.text.size())));
    const PDFReal freeSpace = (right - left) - (previousEnd - previousStart);
    if (wordWidth + 0.25 * height < freeSpace - 0.1 * height)
    {
        return false;
    }

    *alignments = mask;
    if (paragraph.lineIndices.size() < 2)
    {
        *spacing = distance;
    }
    return true;
}

void PDFPageTextEditor::Implementation::finishParagraph(Paragraph& paragraph, int alignments, PDFReal spacing) const
{
    paragraph.text.clear();
    for (size_t lineIndex : paragraph.lineIndices)
    {
        const QString& text = lines[lineIndex].text;
        if (!paragraph.text.isEmpty() && !paragraph.text.endsWith(QChar(' ')) && !paragraph.text.endsWith(QChar('-')))
        {
            paragraph.text.append(QChar(' '));
        }
        paragraph.text.append(text);
    }

    QPointF origin, along, up;
    getParagraphFrame(paragraph, origin, along, up);

    PDFReal minimumAlong = 0.0, maximumAlong = 0.0, minimumUp = 0.0, maximumUp = 0.0;
    PDFReal start = 0.0, end = 0.0;
    bool first = true;
    for (size_t lineIndex : paragraph.lineIndices)
    {
        const PDFPageTextLine& line = lines[lineIndex];
        for (const QPointF& point : line.boundingPolygon)
        {
            const PDFReal x = PDFPageTextEditorHelper::dot(point - origin, along);
            const PDFReal y = PDFPageTextEditorHelper::dot(point - origin, up);
            minimumAlong = first ? x : qMin(minimumAlong, x);
            maximumAlong = first ? x : qMax(maximumAlong, x);
            minimumUp = first ? y : qMin(minimumUp, y);
            maximumUp = first ? y : qMax(maximumUp, y);
            first = false;
        }

        const PDFReal lineStart = PDFPageTextEditorHelper::dot(line.baselineStart - origin, along);
        const PDFReal lineEnd = PDFPageTextEditorHelper::dot(line.baselineEnd - origin, along);
        start = qMin(start, lineStart);
        end = qMax(end, lineEnd);
    }

    paragraph.boundingPolygon = QPolygonF({ origin + along * minimumAlong + up * minimumUp,
                                            origin + along * maximumAlong + up * minimumUp,
                                            origin + along * maximumAlong + up * maximumUp,
                                            origin + along * minimumAlong + up * maximumUp });
    paragraph.width = end - start;
    paragraph.lineSpacing = paragraph.lineIndices.size() > 1 ? spacing : 0.0;
    paragraph.alignment = Alignment::Left;
    if (paragraph.lineIndices.size() > 1 && !(alignments & 1))
    {
        paragraph.alignment = (alignments & 2) ? Alignment::Center : Alignment::Right;
    }

    // Can the paragraph be reflowed? The lines are written in place of the first
    // line by absolute text matrices, and the text matrix and the text line matrix
    // are restored afterwards, so the following operators stay at their place.
    paragraph.isEditable = true;
    for (size_t lineIndex : paragraph.lineIndices)
    {
        if (!lines[lineIndex].isEditable)
        {
            paragraph.isEditable = false;
            paragraph.notEditableReason = lines[lineIndex].notEditableReason;
            return;
        }
    }

    const PDFPageTextEditSegment& segment = segments[lineData[paragraph.lineIndices.front()].segments.front()];
    const QTransform relative = segment.textMatrix * segment.textLineMatrix.inverted();
    const bool isTranslation = qAbs(relative.m11() - 1.0) < 1e-4 && qAbs(relative.m12()) < 1e-4 && qAbs(relative.m21()) < 1e-4 && qAbs(relative.m22() - 1.0) < 1e-4;

    if (segment.fontSize <= 0.0 ||
        segment.horizontalScaling <= 0.0 ||
        !segment.ctm.isInvertible() ||
        !segment.textLineMatrix.isInvertible() ||
        !isTranslation ||
        qAbs(relative.dy()) > 1e-3 ||
        (segment.firstOperand >= 0 && segment.firstOperand != 1) ||
        !segment.font ||
        !getRealizedFont(segment) ||
        !getRealizedFont(segment)->isHorizontalWritingSystem())
    {
        paragraph.isEditable = false;
        paragraph.notEditableReason = PDFTranslationContext::tr("The text state of the paragraph doesn't allow to write more lines in its place.");
    }
}

void PDFPageTextEditor::Implementation::createParagraphs()
{
    lineParagraphs.assign(lines.size(), -1);

    size_t i = 0;
    while (i < lines.size())
    {
        Paragraph paragraph;
        paragraph.lineIndices.push_back(i);
        int alignments = 1 | 2 | 4;
        PDFReal spacing = 0.0;

        size_t next = i + 1;
        while (next < lines.size() && canJoinParagraph(paragraph, paragraph.lineIndices.back(), next, &alignments, &spacing))
        {
            paragraph.lineIndices.push_back(next);
            ++next;
        }

        finishParagraph(paragraph, alignments, spacing);
        if (paragraph.lineIndices.size() > 1 && !paragraph.isEditable)
        {
            // Lines can't be reflowed, each of them is a paragraph of its own
            for (size_t lineIndex : paragraph.lineIndices)
            {
                Paragraph single;
                single.lineIndices.push_back(lineIndex);
                finishParagraph(single, 1, 0.0);
                lineParagraphs[lineIndex] = PDFInteger(paragraphs.size());
                paragraphs.push_back(std::move(single));
            }
        }
        else
        {
            for (size_t lineIndex : paragraph.lineIndices)
            {
                lineParagraphs[lineIndex] = PDFInteger(paragraphs.size());
            }
            paragraphs.push_back(std::move(paragraph));
        }

        i = next;
    }
}

QStringList PDFPageTextEditor::Implementation::wrapText(const PDFPageTextEditSegment& segment,
                                                        const PDFRealizedFontPointer& realizedFont,
                                                        const QString& text,
                                                        const PDFPageTextEditFallback& fallback,
                                                        PDFReal width,
                                                        PDFReal pageScale) const
{
    auto measure = [&](const QString& lineText)
    {
        EncodedRun run;
        QString errorMessage;
        QString missingCharacters;
        encodeRun(segment, realizedFont, lineText, &fallback, run, errorMessage, missingCharacters);
        return run.width * pageScale;
    };

    QStringList result;
    QString normalizedText = text;
    normalizedText.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalizedText.replace(QChar('\r'), QChar('\n'));
    normalizedText.replace(QChar('\t'), QChar(' '));

    const QStringList hardLines = normalizedText.split(QChar('\n'));
    for (const QString& hardLine : hardLines)
    {
        const QStringList words = hardLine.split(QChar(' '), Qt::SkipEmptyParts);
        if (words.isEmpty())
        {
            result << QString();
            continue;
        }

        QString current = words.front();
        for (int i = 1; i < words.size(); ++i)
        {
            const QString candidate = current + QChar(' ') + words[i];
            if (measure(candidate) <= width * 1.0001 + 1e-6)
            {
                current = candidate;
            }
            else
            {
                result << current;
                current = words[i];
            }
        }
        result << current;
    }

    // Empty lines at the end are not written
    while (!result.isEmpty() && result.back().isEmpty())
    {
        result.removeLast();
    }

    return result;
}

QByteArray PDFPageTextEditor::Implementation::getFallbackFontResourceName(PDFInteger sourceIndex,
                                                                          const PDFPageTextEditFallback& font,
                                                                          PDFPageTextEditFallbackFonts& fallbackFontsBySource) const
{
    std::map<QByteArray, PDFPageTextEditFallback>& fonts = fallbackFontsBySource[sourceIndex];
    for (const auto& item : fonts)
    {
        if (item.second.isSameFont(font))
        {
            return item.first;
        }
    }

    // Find a name, which is not used in the resources of the source
    const PDFObjectStorage& storage = document->getStorage();
    const PDFDictionary* resources = storage.getDictionaryFromObject(sources[sourceIndex].resources);
    const PDFDictionary* fontDictionary = resources ? storage.getDictionaryFromObject(resources->get("Font")) : nullptr;

    for (int i = 1;; ++i)
    {
        QByteArray name = "PDF4QT_EditFont" + QByteArray::number(i);
        if ((!fontDictionary || !fontDictionary->hasKey(name)) && !fonts.count(name))
        {
            fonts[name] = font;
            return name;
        }
    }
}

PDFRealizedFontPointer PDFPageTextEditor::Implementation::getRealizedFont(const PDFPageTextEditSegment& segment) const
{
    PDFRenderErrorReporterDummy reporter;
    try
    {
        const PDFReal absoluteFontSize = qAbs(segment.fontSize);
        return fontCache->getRealizedFont(segment.font, absoluteFontSize > 0.0 ? absoluteFontSize : 1.0, &reporter);
    }
    catch (const PDFException&)
    {
        return PDFRealizedFontPointer();
    }
}

QString PDFPageTextEditor::Implementation::encodeWithFont(const PDFPageTextEditSegment& segment,
                                                          const PDFRealizedFontPointer& realizedFont,
                                                          const QString& text,
                                                          EncodedRun& run) const
{
    const PDFFontPointer& font = segment.font;
    const PDFReal absoluteFontSize = qAbs(segment.fontSize);
    const PDFReal horizontalScaling = segment.horizontalScaling * 0.01;

    run = EncodedRun();
    PDFRenderErrorReporterDummy reporter;

    auto appendBytes = [&run](const QByteArray& bytes)
    {
        if (run.elements.empty() || run.elements.back().isNumber)
        {
            run.elements.push_back(Element());
        }
        run.elements.back().bytes.append(bytes);
    };

    auto appendNumber = [&run](PDFReal number)
    {
        Element element;
        element.number = number;
        element.isNumber = true;
        run.elements.push_back(element);
    };

    QString missing;
    QByteArray allBytes;
    PDFReal gapWidth = 0.0;

    const QList<uint> codePoints = text.toUcs4();
    for (const uint codePoint : codePoints)
    {
        const char32_t character = char32_t(codePoint);
        const bool isSpace = (character == U' ' || character == U' ');

        QByteArray code;
        auto it = segment.codes.find(character);
        if (it != segment.codes.cend())
        {
            code = it->second;
        }
        else
        {
            // Codes of the same font written by other operators of the page
            for (const PDFPageTextEditSegment& otherSegment : segments)
            {
                if (otherSegment.font == font)
                {
                    auto otherIt = otherSegment.codes.find(character);
                    if (otherIt != otherSegment.codes.cend())
                    {
                        code = otherIt->second;
                        break;
                    }
                }
            }
        }

        if (code.isEmpty() && font)
        {
            code = font->encodeCharacter(character);

            // Is the glyph present in the font program? Subsets of the fonts
            // embedded in the files contain only the glyphs used by the document.
            if (!code.isEmpty() && realizedFont)
            {
                TextSequence sequence;
                realizedFont->fillTextSequence(code, sequence, &reporter);
                bool isValid = sequence.items.size() == 1;
                if (isValid)
                {
                    const TextSequenceItem& item = sequence.items.front();
                    isValid = item.isContentStream() || (item.isCharacter() && (isSpace || (item.glyph && !item.glyph->isEmpty())));
                }

                if (!isValid)
                {
                    code.clear();
                }
            }
        }

        if (code.isEmpty())
        {
            if (isSpace)
            {
                // Space, which can't be written by the font, is written as a gap
                const PDFReal gap = 250.0;
                appendNumber(-gap);
                gapWidth += gap * 0.001 * absoluteFontSize * horizontalScaling;
                continue;
            }

            missing.append(QString::fromUcs4(&character, 1));
            continue;
        }

        appendBytes(code);
        allBytes.append(code);
    }

    if (!realizedFont && missing.isEmpty())
    {
        missing = text;
    }

    if (missing.isEmpty())
    {
        // Width of the new text in the text space
        TextSequence sequence;
        if (!allBytes.isEmpty())
        {
            realizedFont->fillTextSequence(allBytes, sequence, &reporter);
        }

        PDFReal width = 0.0;
        for (const TextSequenceItem& item : sequence.items)
        {
            if (item.isCharacter())
            {
                width += item.advance + segment.characterSpacing + (item.character == QChar(QChar::Space) || item.character == QChar('\t') ? segment.wordSpacing : 0.0);
            }
        }
        run.width = width * horizontalScaling + gapWidth;
    }

    return missing;
}

bool PDFPageTextEditor::Implementation::chooseFallback(const PDFPageTextEditSegment& segment,
                                                       const QString& text,
                                                       const QString& missing,
                                                       PDFPageTextEditFallback& fallback,
                                                       QString& errorMessage) const
{
    fallback = PDFPageTextEditFallback();
    const PDFFont* font = segment.font.get();

    if (segment.fontResourceName.isEmpty())
    {
        errorMessage = PDFTranslationContext::tr("The font of the text can't write the characters '%1' and the text can't be written by another font.").arg(missing);
        return false;
    }

    const bool bold = font && PDFPageTextEditorHelper::isBold(font);
    const bool italic = font && PDFPageTextEditorHelper::isItalic(font);
    const bool serif = font && PDFPageTextEditorHelper::isSerif(font);
    const bool fixedPitch = font && PDFPageTextEditorHelper::isFixedPitch(font);

    // 1. The same font installed in the system, embedded as a subset
    const QString systemFamily = PDFPageTextEditorHelper::findSystemFamily(PDFPageTextEditorHelper::getFontName(font));
    if (!systemFamily.isEmpty())
    {
        QFont systemFont(systemFamily);
        systemFont.setBold(bold);
        systemFont.setItalic(italic);
        if (PDFPageTextEditEmbeddedFontPointer embeddedFont = PDFPageTextEditorHelper::createEmbeddedFont(systemFont, text))
        {
            fallback.isActive = true;
            fallback.embeddedFont = embeddedFont;
            return true;
        }
    }

    // 2. Standard font (not embedded), if the text can be written by it
    if (PDFPageStamper::getRepresentableText(text) == text)
    {
        fallback.isActive = true;
        fallback.standardFont = PDFPageTextEditorHelper::getFallbackFont(font);
        return true;
    }

    // 3. Font of the application (metric compatible with Arial, Times New Roman
    //    and Courier New), embedded as a subset
    const QString bundledFamily = PDFPageTextEditorHelper::getBundledFamily(serif, fixedPitch, bold, italic);
    if (!bundledFamily.isEmpty())
    {
        QFont bundledFont(bundledFamily);
        if (PDFPageTextEditEmbeddedFontPointer embeddedFont = PDFPageTextEditorHelper::createEmbeddedFont(bundledFont, text))
        {
            fallback.isActive = true;
            fallback.embeddedFont = embeddedFont;
            return true;
        }
    }

    const QString representableText = PDFPageStamper::getRepresentableText(text);
    QString notRepresentable;
    for (int i = 0; i < text.size(); ++i)
    {
        if (i < representableText.size() && representableText[i] != text[i] && !notRepresentable.contains(text[i]))
        {
            notRepresentable.append(text[i]);
        }
    }
    errorMessage = PDFTranslationContext::tr("The characters '%1' can't be written by the font of the text nor by another font.").arg(notRepresentable.isEmpty() ? missing : notRepresentable);
    return false;
}

bool PDFPageTextEditor::Implementation::encodeRun(const PDFPageTextEditSegment& segment,
                                                  const PDFRealizedFontPointer& realizedFont,
                                                  const QString& text,
                                                  const PDFPageTextEditFallback* forcedFallback,
                                                  EncodedRun& run,
                                                  QString& errorMessage,
                                                  QString& missingCharacters) const
{
    PDFPageTextEditFallback fallback;
    if (forcedFallback && forcedFallback->isActive)
    {
        fallback = *forcedFallback;
    }
    else
    {
        const QString missing = encodeWithFont(segment, realizedFont, text, run);
        if (missing.isEmpty())
        {
            return true;
        }

        if (!chooseFallback(segment, text, missing, fallback, errorMessage))
        {
            return false;
        }
        missingCharacters.append(missing);
    }

    const PDFReal absoluteFontSize = qAbs(segment.fontSize);
    const PDFReal horizontalScaling = segment.horizontalScaling * 0.01;

    if (fallback.embeddedFont)
    {
        // Embedded font of the system - the text is encoded by its codes
        PDFPageTextEditSegment embeddedSegment = segment;
        embeddedSegment.font = fallback.embeddedFont->font;
        embeddedSegment.codes = fallback.embeddedFont->codes;

        const QString missing = encodeWithFont(embeddedSegment, fallback.embeddedFont->getRealizedFont(absoluteFontSize), text, run);
        if (!missing.isEmpty())
        {
            errorMessage = PDFTranslationContext::tr("The characters '%1' can't be written by the font of the text nor by another font.").arg(missing);
            return false;
        }
    }
    else
    {
        // Standard font
        if (PDFPageStamper::getRepresentableText(text) != text)
        {
            errorMessage = PDFTranslationContext::tr("The characters '%1' can't be written by the font of the text nor by another font.").arg(text);
            return false;
        }

        run = EncodedRun();
        if (!text.isEmpty())
        {
            Element element;
            element.bytes = PDFEncoding::convertToEncoding(text, PDFEncoding::Encoding::WinAnsi);
            run.elements.push_back(element);
        }

        const PDFInteger spaces = text.count(QChar(' '));
        run.width = (PDFPageStamper::getTextWidth(fallback.standardFont, text, absoluteFontSize) + segment.characterSpacing * text.size() + segment.wordSpacing * spaces) * horizontalScaling;
    }

    run.fallback = fallback;
    return true;
}

QByteArray PDFPageTextEditor::Implementation::formatArrayElements(const std::vector<Element>& elements, PDFReal leadingNumber)
{
    QByteArray arrayElements;
    auto appendNumberElement = [&arrayElements](PDFReal number)
    {
        if (qAbs(number) > 0.01)
        {
            if (!arrayElements.isEmpty() && !arrayElements.endsWith(' ') && !arrayElements.endsWith(')'))
            {
                arrayElements.append(' ');
            }
            arrayElements.append(PDFPageTextEditorHelper::formatNumber(number));
            arrayElements.append(' ');
        }
    };

    appendNumberElement(leadingNumber);
    for (const Element& element : elements)
    {
        if (element.isNumber)
        {
            appendNumberElement(element.number);
        }
        else
        {
            arrayElements.append(PDFPageTextEditorHelper::formatLiteralString(element.bytes));
        }
    }
    return arrayElements;
}

QByteArray PDFPageTextEditor::Implementation::formatShowText(const std::vector<Element>& elements)
{
    if (elements.empty())
    {
        return QByteArray();
    }

    if (elements.size() == 1 && !elements.front().isNumber)
    {
        return PDFPageTextEditorHelper::formatLiteralString(elements.front().bytes) + " Tj";
    }

    return "[" + formatArrayElements(elements, 0.0) + "] TJ";
}

QByteArray PDFPageTextEditor::Implementation::formatMatrix(const QTransform& matrix)
{
    QByteArray result;
    for (const PDFReal value : { matrix.m11(), matrix.m12(), matrix.m21(), matrix.m22(), matrix.dx(), matrix.dy() })
    {
        result.append(PDFPageTextEditorHelper::formatNumber(value));
        result.append(' ');
    }
    return result;
}

QByteArray PDFPageTextEditor::Implementation::getOperatorPrefix(const PDFPageTextEditSource& source, const PDFPageTextEditOperation& operation)
{
    QByteArray result;
    if (operation.command == "'")
    {
        result.append("T* ");
    }
    else if (operation.command == "\"")
    {
        if (operation.operands.size() >= 3)
        {
            const PDFPageTextEditOperand& aw = operation.operands[operation.operands.size() - 3];
            const PDFPageTextEditOperand& ac = operation.operands[operation.operands.size() - 2];
            result.append(source.content.mid(aw.start, aw.end - aw.start));
            result.append(" Tw ");
            result.append(source.content.mid(ac.start, ac.end - ac.start));
            result.append(" Tc ");
        }
        result.append("T* ");
    }
    return result;
}

bool PDFPageTextEditor::Implementation::encodeLine(size_t lineIndex,
                                                   const QString& text,
                                                   Alignment alignment,
                                                   PDFPageTextEditFallbackFonts& fallbackFontsBySource,
                                                   EncodedLine& encodedLine,
                                                   QString& errorMessage,
                                                   QString& missingCharacters) const
{
    const PDFPageTextLine& line = lines[lineIndex];
    const PDFPageTextEditLineData& data = lineData[lineIndex];
    const PDFPageTextEditSegment& segment = segments[data.segments.front()];
    const PDFPageTextEditSource& source = sources[segment.source];
    const PDFPageTextEditOperation& operation = source.operations[segment.operation];
    const PDFReal fontSize = segment.fontSize;

    EncodedRun run;
    if (!encodeRun(segment, getRealizedFont(segment), text, nullptr, run, errorMessage, missingCharacters))
    {
        return false;
    }

    const std::vector<Element>& elements = run.elements;
    const PDFReal newWidth = run.width;
    const bool isFallback = run.fallback.isActive;
    const PDFPageTextEditFallback& fallbackFont = run.fallback;

    // Shift for the alignment. Original width of a single segment is known exactly,
    // width of more segments is measured along the baseline in the page space and
    // converted into the text space.
    PDFReal oldWidth = segment.width;
    if (data.segments.size() > 1)
    {
        const QLineF unitLine = segment.textToPage.map(QLineF(0.0, 0.0, 1.0, 0.0));
        const PDFReal scale = unitLine.length();
        if (scale > 0.0)
        {
            oldWidth = QLineF(line.baselineStart, line.baselineEnd).length() / scale;
        }
    }

    PDFReal shift = 0.0;
    if (alignment != Alignment::Left)
    {
        const PDFReal difference = oldWidth - newWidth;
        shift = (alignment == Alignment::Center) ? difference * 0.5 : difference;
    }

    const PDFReal toNumber = getTextSpaceToNumber(segment);
    const PDFReal shiftNumber = -shift * toNumber;

    // Elements of the TJ array (without the brackets)
    QByteArray arrayElements = formatArrayElements(elements, shiftNumber);

    QByteArray fallbackFontSelection;
    QByteArray originalFontSelection;
    if (isFallback && !elements.empty())
    {
        fallbackFontSelection = "/" + getFallbackFontResourceName(segment.source, fallbackFont, fallbackFontsBySource) + " " + PDFPageTextEditorHelper::formatNumber(fontSize) + " Tf";
        originalFontSelection = "/" + segment.fontResourceName + " " + PDFPageTextEditorHelper::formatNumber(fontSize) + " Tf";
    }

    QByteArray result;
    if (segment.firstOperand >= 0)
    {
        // Part of a TJ array - elements following the part stay at their place
        const PDFReal compensationNumber = (shift + newWidth - segment.width) * toNumber;
        if (qAbs(compensationNumber) > 0.01)
        {
            if (!arrayElements.isEmpty() && !arrayElements.endsWith(' ') && !arrayElements.endsWith(')'))
            {
                arrayElements.append(' ');
            }
            arrayElements.append(PDFPageTextEditorHelper::formatNumber(compensationNumber));
            arrayElements.append(' ');
        }

        if (isFallback && !elements.empty())
        {
            // Font can't be changed inside the array, the array is split
            result = "] TJ " + fallbackFontSelection + " [" + arrayElements + "] TJ " + originalFontSelection + " [";
        }
        else
        {
            result = arrayElements.isEmpty() ? QByteArray(" ") : arrayElements;
        }

        encodedLine.spliceStart = operation.operands[segment.firstOperand].start;
        encodedLine.spliceEnd = operation.operands[segment.lastOperand].end;
    }
    else
    {
        // Prefix of the operator (moves to the next line)
        result.append(getOperatorPrefix(source, operation));

        if (!elements.empty())
        {
            if (isFallback)
            {
                result.append(fallbackFontSelection);
                result.append(" ");
            }

            const bool useArray = elements.size() > 1 || elements.front().isNumber || qAbs(shiftNumber) > 0.01;
            if (useArray)
            {
                result.append("[");
                result.append(arrayElements);
                result.append("] TJ");
            }
            else
            {
                result.append(PDFPageTextEditorHelper::formatLiteralString(elements.front().bytes));
                result.append(" Tj");
            }

            if (isFallback)
            {
                result.append(" ");
                result.append(originalFontSelection);
            }
        }

        encodedLine.spliceStart = operation.start;
        encodedLine.spliceEnd = operation.end;
    }

    encodedLine.operatorText = result;
    encodedLine.fallback = fallbackFont;
    return true;
}

PDFReal PDFPageTextEditor::Implementation::getTextSpaceToNumber(const PDFPageTextEditSegment& segment)
{
    const PDFReal absoluteFontSize = qAbs(segment.fontSize);
    const PDFReal horizontalScaling = segment.horizontalScaling * 0.01;
    return (absoluteFontSize > 0.0 && horizontalScaling > 0.0) ? 1000.0 / (absoluteFontSize * horizontalScaling) : 0.0;
}

void PDFPageTextEditor::Implementation::getRemovalSplice(const PDFPageTextEditSegment& segment, Splice& splice) const
{
    const PDFPageTextEditOperation& operation = sources[segment.source].operations[segment.operation];
    if (segment.firstOperand >= 0)
    {
        // Text is removed, the following elements of the array stay at their place
        splice.start = operation.operands[segment.firstOperand].start;
        splice.end = operation.operands[segment.lastOperand].end;
        const PDFReal number = -segment.width * getTextSpaceToNumber(segment);
        splice.replacement = qAbs(number) > 0.01 ? PDFPageTextEditorHelper::formatNumber(number) : QByteArray(" ");
    }
    else
    {
        // Operators ' and " move to the next line, the move is kept,
        // so the following text stays at its place
        splice.start = operation.start;
        splice.end = operation.end;
        splice.replacement = getOperatorPrefix(sources[segment.source], operation);
        if (splice.replacement.isEmpty())
        {
            splice.replacement = " ";
        }
    }
}

PDFPageTextEditor::PDFPageTextEditor(const PDFDocument* document,
                                     PDFInteger pageIndex,
                                     const PDFFontCache* fontCache,
                                     const PDFICCProfileCache* iccProfileCache,
                                     const PDFCMS* cms,
                                     const PDFOptionalContentActivity* optionalContentActivity) :
    m_impl(std::make_unique<Implementation>())
{
    m_impl->document = document;
    m_impl->pageIndex = pageIndex;
    m_impl->fontCache = fontCache;

    if (document)
    {
        m_impl->analyze(iccProfileCache, cms, optionalContentActivity);
    }
}

PDFPageTextEditor::~PDFPageTextEditor() = default;

PDFInteger PDFPageTextEditor::getPageIndex() const
{
    return m_impl->pageIndex;
}

const std::vector<PDFPageTextLine>& PDFPageTextEditor::getLines() const
{
    return m_impl->lines;
}

PDFInteger PDFPageTextEditor::findLine(QPointF point, PDFReal tolerance) const
{
    PDFInteger result = -1;
    PDFReal resultArea = 0.0;

    for (size_t i = 0; i < m_impl->lines.size(); ++i)
    {
        const PDFPageTextLine& line = m_impl->lines[i];
        const QPolygonF& polygon = line.boundingPolygon;
        if (polygon.size() != 4)
        {
            continue;
        }

        // Point in the coordinates of the line (along the baseline, height)
        const QPointF origin = polygon[0];
        const QPointF along = polygon[1] - polygon[0];
        const QPointF up = polygon[3] - polygon[0];
        const PDFReal alongLength = PDFPageTextEditorHelper::length(along);
        const PDFReal upLength = PDFPageTextEditorHelper::length(up);
        if (upLength <= 0.0)
        {
            continue;
        }

        const QPointF alongUnit = alongLength > 0.0 ? along / alongLength : QPointF(up.y(), -up.x()) / upLength;
        const QPointF upUnit = up / upLength;
        const QPointF delta = point - origin;
        const PDFReal x = PDFPageTextEditorHelper::dot(delta, alongUnit);
        const PDFReal y = PDFPageTextEditorHelper::dot(delta, upUnit);

        if (x >= -tolerance && x <= alongLength + tolerance && y >= -tolerance && y <= upLength + tolerance)
        {
            const PDFReal area = qMax(alongLength, 1e-3) * upLength;
            if (result == -1 || area < resultArea)
            {
                result = PDFInteger(i);
                resultArea = area;
            }
        }
    }

    return result;
}

const std::vector<PDFPageTextEditor::Paragraph>& PDFPageTextEditor::getParagraphs() const
{
    return m_impl->paragraphs;
}

PDFInteger PDFPageTextEditor::getParagraphOfLine(size_t lineIndex) const
{
    return lineIndex < m_impl->lineParagraphs.size() ? m_impl->lineParagraphs[lineIndex] : -1;
}

PDFPageTextEditor::Result PDFPageTextEditor::replaceParagraphText(size_t paragraphIndex, const QString& text, Alignment alignment, PDFReal width) const
{
    Result result;

    const PDFDocument* document = m_impl->document;
    const PDFPage* page = document ? document->getCatalog()->getPage(m_impl->pageIndex) : nullptr;
    if (!page)
    {
        result.errorMessage = PDFTranslationContext::tr("Invalid page.");
        return result;
    }

    if (paragraphIndex >= m_impl->paragraphs.size())
    {
        result.errorMessage = PDFTranslationContext::tr("Invalid paragraph.");
        return result;
    }

    const Paragraph& paragraph = m_impl->paragraphs[paragraphIndex];
    const size_t firstLineIndex = paragraph.lineIndices.front();
    const bool isMultiline = text.contains(QChar('\n')) || text.contains(QChar('\r'));

    if (!paragraph.isEditable)
    {
        if (paragraph.lineIndices.size() == 1 && !isMultiline && width <= 0.0)
        {
            // Single line, which can't be reflowed, but its text can be replaced
            return replaceLineText(firstLineIndex, text, alignment);
        }

        result.errorMessage = PDFTranslationContext::tr("Text '%1' can't be changed. %2").arg(paragraph.text, paragraph.notEditableReason);
        return result;
    }

    if (width <= 0.0 && paragraph.text == text)
    {
        // Nothing has changed
        result.success = true;
        return result;
    }

    const PDFPageTextEditSegment& firstSegment = m_impl->segments[m_impl->lineData[firstLineIndex].segments.front()];
    const PDFPageTextEditSource& source = m_impl->sources[firstSegment.source];
    const PDFPageTextEditOperation& operation = source.operations[firstSegment.operation];
    const PDFRealizedFontPointer realizedFont = m_impl->getRealizedFont(firstSegment);

    // Lines are written without the word spacing (justified text has a different
    // word spacing on each line)
    PDFPageTextEditSegment layoutSegment = firstSegment;
    layoutSegment.wordSpacing = 0.0;

    QString plainText = text;
    plainText.replace(QChar('\r'), QChar(' '));
    plainText.replace(QChar('\n'), QChar(' '));
    plainText.replace(QChar('\t'), QChar(' '));

    Implementation::EncodedRun probe;
    QString errorMessage;
    if (!m_impl->encodeRun(layoutSegment, realizedFont, plainText, nullptr, probe, errorMessage, result.missingCharacters))
    {
        result.errorMessage = errorMessage;
        return result;
    }
    const bool isFallback = probe.fallback.isActive;

    QPointF origin, along, up;
    m_impl->getParagraphFrame(paragraph, origin, along, up);

    const PDFReal pageScale = QLineF(firstSegment.textToPage.map(QLineF(0.0, 0.0, 1.0, 0.0))).length();
    bool isCtmInvertible = false;
    const QTransform inverseCtm = firstSegment.ctm.inverted(&isCtmInvertible);
    if (pageScale <= 0.0 || !isCtmInvertible)
    {
        result.errorMessage = PDFTranslationContext::tr("The text state of the paragraph doesn't allow to write more lines in its place.");
        return result;
    }

    PDFReal left = 0.0;
    PDFReal right = 0.0;
    for (size_t lineIndex : paragraph.lineIndices)
    {
        const PDFPageTextLine& line = m_impl->lines[lineIndex];
        left = qMin(left, PDFPageTextEditorHelper::dot(line.baselineStart - origin, along));
        right = qMax(right, PDFPageTextEditorHelper::dot(line.baselineEnd - origin, along));
    }

    const PDFReal boxWidth = width > 0.0 ? width : right - left;
    const PDFReal lineSpacing = paragraph.lineSpacing > 0.0 ? paragraph.lineSpacing : 1.2 * m_impl->lines[firstLineIndex].fontHeight;
    const QStringList wrappedLines = m_impl->wrapText(layoutSegment, realizedFont, text, probe.fallback, boxWidth, pageScale);

    PDFPageTextEditFallbackFonts fallbackFontsBySource;
    const PDFReal fontSize = firstSegment.fontSize;
    const PDFPageTextEditFallback& fallbackFont = probe.fallback;

    QByteArray body;
    if (firstSegment.firstOperand < 0)
    {
        body.append(Implementation::getOperatorPrefix(source, operation));
    }

    if (!qFuzzyIsNull(firstSegment.wordSpacing))
    {
        body.append("0 Tw ");
    }

    if (isFallback && !wrappedLines.isEmpty())
    {
        body.append("/" + m_impl->getFallbackFontResourceName(firstSegment.source, fallbackFont, fallbackFontsBySource) + " " + PDFPageTextEditorHelper::formatNumber(fontSize) + " Tf ");
    }

    for (int i = 0; i < wrappedLines.size(); ++i)
    {
        const QString& lineText = wrappedLines[i];
        if (lineText.isEmpty())
        {
            continue;
        }

        Implementation::EncodedRun run;
        QString missingCharacters;
        if (!m_impl->encodeRun(layoutSegment, realizedFont, lineText, &probe.fallback, run, errorMessage, missingCharacters))
        {
            result.errorMessage = errorMessage;
            return result;
        }

        const PDFReal lineWidth = run.width * pageScale;
        PDFReal x = left;
        switch (alignment)
        {
            case Alignment::Left:
                break;

            case Alignment::Center:
                x = left + (boxWidth - lineWidth) * 0.5;
                break;

            case Alignment::Right:
                x = left + boxWidth - lineWidth;
                break;
        }

        const QPointF pagePoint = origin + along * x - up * (lineSpacing * i);
        const QPointF userPoint = inverseCtm.map(pagePoint);
        const QTransform& textMatrix = firstSegment.textMatrix;
        const QTransform lineMatrix(textMatrix.m11(), textMatrix.m12(), textMatrix.m21(), textMatrix.m22(), userPoint.x(), userPoint.y());

        body.append(Implementation::formatMatrix(lineMatrix));
        body.append("Tm ");
        body.append(Implementation::formatShowText(run.elements));
        body.append(" ");
    }

    if (isFallback && !wrappedLines.isEmpty())
    {
        body.append("/" + firstSegment.fontResourceName + " " + PDFPageTextEditorHelper::formatNumber(fontSize) + " Tf ");
    }

    if (!qFuzzyIsNull(firstSegment.wordSpacing))
    {
        body.append(PDFPageTextEditorHelper::formatNumber(firstSegment.wordSpacing) + " Tw ");
    }

    // Text line matrix and the text matrix after the original operator are restored,
    // so the following operators of the text object stay at their place
    body.append(Implementation::formatMatrix(firstSegment.textLineMatrix));
    body.append("Tm");
    const QTransform relative = firstSegment.textMatrix * firstSegment.textLineMatrix.inverted();
    const PDFReal restoreNumber = -(relative.dx() + firstSegment.width) * Implementation::getTextSpaceToNumber(firstSegment);
    if (qAbs(restoreNumber) > 0.01)
    {
        body.append(" [" + PDFPageTextEditorHelper::formatNumber(restoreNumber) + "] TJ");
    }

    std::map<PDFInteger, std::vector<Implementation::Splice>> splices;
    Implementation::Splice firstSplice;
    if (firstSegment.firstOperand >= 0)
    {
        // First part of a TJ array - the array is split
        firstSplice.start = operation.operands[firstSegment.firstOperand].start;
        firstSplice.end = operation.operands[firstSegment.lastOperand].end;
        firstSplice.replacement = "0] TJ " + body + " [";
    }
    else
    {
        firstSplice.start = operation.start;
        firstSplice.end = operation.end;
        firstSplice.replacement = body;
    }
    splices[firstSegment.source].push_back(std::move(firstSplice));

    for (size_t lineIndex : paragraph.lineIndices)
    {
        for (size_t segmentIndex : m_impl->lineData[lineIndex].segments)
        {
            const PDFPageTextEditSegment& segment = m_impl->segments[segmentIndex];
            if (&segment == &firstSegment)
            {
                continue;
            }

            Implementation::Splice splice;
            m_impl->getRemovalSplice(segment, splice);
            splices[segment.source].push_back(std::move(splice));
        }
    }

    if (isFallback)
    {
        result.fallbackLines = paragraph.lineIndices;
        result.fallbackFontName = fallbackFont.getName();
    }

    return m_impl->writeSplices(splices, fallbackFontsBySource, std::move(result));
}

PDFPageTextEditor::Result PDFPageTextEditor::replaceLineText(size_t lineIndex, const QString& text, Alignment alignment) const
{
    Edit edit;
    edit.lineIndex = lineIndex;
    edit.text = text;
    edit.alignment = alignment;
    return replaceText({ edit });
}

PDFPageTextEditor::Result PDFPageTextEditor::replaceText(const std::vector<Edit>& edits) const
{
    Result result;

    const PDFDocument* document = m_impl->document;
    const PDFPage* page = document ? document->getCatalog()->getPage(m_impl->pageIndex) : nullptr;
    if (!page)
    {
        result.errorMessage = PDFTranslationContext::tr("Invalid page.");
        return result;
    }

    std::map<PDFInteger, std::vector<Implementation::Splice>> splices;
    PDFPageTextEditFallbackFonts fallbackFontsBySource;
    std::set<size_t> editedLines;

    // A form, which is painted several times on the page, has its lines repeated on the page,
    // but the text is only once in the content of the form. Such text is replaced once.
    std::map<std::tuple<PDFInteger, qsizetype, qsizetype>, QString> writtenTexts;

    for (const Edit& edit : edits)
    {
        if (edit.lineIndex >= m_impl->lines.size())
        {
            result.errorMessage = PDFTranslationContext::tr("Invalid line of text.");
            return result;
        }

        if (!editedLines.insert(edit.lineIndex).second)
        {
            result.errorMessage = PDFTranslationContext::tr("A line of text can be changed only once.");
            return result;
        }

        const PDFPageTextLine& line = m_impl->lines[edit.lineIndex];
        if (!line.isEditable)
        {
            result.errorMessage = PDFTranslationContext::tr("Text '%1' can't be changed. %2").arg(line.text, line.notEditableReason);
            return result;
        }

        if (line.text == edit.text)
        {
            continue;
        }

        Implementation::EncodedLine encodedLine;
        QString errorMessage;
        if (!m_impl->encodeLine(edit.lineIndex, edit.text, edit.alignment, fallbackFontsBySource, encodedLine, errorMessage, result.missingCharacters))
        {
            result.errorMessage = errorMessage;
            return result;
        }

        const PDFPageTextEditLineData& data = m_impl->lineData[edit.lineIndex];
        if (!data.segments.empty())
        {
            const auto key = std::make_tuple(m_impl->segments[data.segments.front()].source, qsizetype(encodedLine.spliceStart), qsizetype(encodedLine.spliceEnd));
            const auto [it, isInserted] = writtenTexts.emplace(key, edit.text);
            if (!isInserted && it->second == edit.text)
            {
                continue;
            }
        }

        if (encodedLine.fallback.isActive)
        {
            result.fallbackLines.push_back(edit.lineIndex);
            result.fallbackFontName = encodedLine.fallback.getName();
        }

        for (size_t i = 0; i < data.segments.size(); ++i)
        {
            const PDFPageTextEditSegment& segment = m_impl->segments[data.segments[i]];

            Implementation::Splice splice;
            if (i == 0)
            {
                splice.start = encodedLine.spliceStart;
                splice.end = encodedLine.spliceEnd;
                splice.replacement = encodedLine.operatorText;
            }
            else
            {
                m_impl->getRemovalSplice(segment, splice);
            }
            splices[segment.source].push_back(std::move(splice));
        }
    }

    return m_impl->writeSplices(splices, fallbackFontsBySource, std::move(result));
}

PDFPageTextEditor::Result PDFPageTextEditor::Implementation::writeSplices(std::map<PDFInteger, std::vector<Splice>>& splices,
                                                                        const PDFPageTextEditFallbackFonts& fallbackFontsBySource,
                                                                        Result result) const
{
    const PDFPage* page = document->getCatalog()->getPage(pageIndex);
    if (!page)
    {
        result.errorMessage = PDFTranslationContext::tr("Invalid page.");
        return result;
    }

    if (splices.empty())
    {
        // Nothing has changed
        result.success = true;
        return result;
    }

    PDFDocumentModifier modifier(document);
    PDFDocumentBuilder* builder = modifier.getBuilder();
    const PDFObjectStorage& storage = document->getStorage();

    // Fonts used as the fallback (one object for each font)
    std::map<PDFStampFont, PDFObjectReference> fallbackFontReferences;
    std::map<const PDFPageTextEditEmbeddedFont*, PDFObjectReference> embeddedFontReferences;
    auto getFallbackFontReference = [&](const PDFPageTextEditFallback& font)
    {
        if (font.embeddedFont)
        {
            auto it = embeddedFontReferences.find(font.embeddedFont.get());
            if (it != embeddedFontReferences.cend())
            {
                return it->second;
            }

            std::vector<PDFObject> copiedObjects = builder->copyFrom({ font.embeddedFont->fontObject }, font.embeddedFont->document.getStorage(), true);
            const PDFObjectReference reference = !copiedObjects.empty() && copiedObjects.front().isReference() ? copiedObjects.front().getReference() : PDFObjectReference();
            embeddedFontReferences[font.embeddedFont.get()] = reference;
            return reference;
        }

        auto it = fallbackFontReferences.find(font.standardFont);
        if (it != fallbackFontReferences.cend())
        {
            return it->second;
        }

        PDFDictionaryBuilder fontDictionary;
        fontDictionary.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Font"));
        fontDictionary.setEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Type1"));
        fontDictionary.setEntry(PDFInplaceOrMemoryString("BaseFont"), PDFObject::createName(PDFPageStamper::getFontName(font.standardFont)));
        fontDictionary.setEntry(PDFInplaceOrMemoryString("Encoding"), PDFObject::createName("WinAnsiEncoding"));
        const PDFObjectReference reference = builder->addObject(PDFObject::createDictionary(std::move(fontDictionary)));
        fallbackFontReferences[font.standardFont] = reference;
        return reference;
    };

    // New content of the changed sources
    std::map<PDFInteger, QByteArray> newContents;
    for (auto& [sourceIndex, sourceSplices] : splices)
    {
        std::sort(sourceSplices.begin(), sourceSplices.end(), [](const auto& l, const auto& r) { return l.start > r.start; });

        // Two changes of the same part of the content would damage the content. It happens, when
        // a form is painted several times on the page and its repeated text is changed differently.
        for (size_t i = 1; i < sourceSplices.size(); ++i)
        {
            if (sourceSplices[i].end > sourceSplices[i - 1].start || sourceSplices[i].start == sourceSplices[i - 1].start)
            {
                result.errorMessage = PDFTranslationContext::tr("The text is drawn several times on the page from one place of the file, its copies can't be changed differently.");
                return result;
            }
        }

        QByteArray content = sources[sourceIndex].content;
        for (const Splice& splice : sourceSplices)
        {
            QByteArray replacement = splice.replacement;
            if (replacement.isEmpty())
            {
                replacement = " ";
            }
            content.replace(splice.start, splice.end - splice.start, replacement);
        }
        newContents[sourceIndex] = std::move(content);
    }

    // Sources, whose resources must change: fallback fonts, and parents of changed forms
    std::map<PDFInteger, std::map<QByteArray, PDFObjectReference>> newXObjects;
    std::set<PDFInteger> changedSources;
    for (const auto& item : newContents)
    {
        changedSources.insert(item.first);
    }
    for (const auto& item : fallbackFontsBySource)
    {
        changedSources.insert(item.first);
    }

    // Process the forms from the deepest ones, so the copy of each form
    // is known before its parent is written
    auto getDepth = [this](PDFInteger sourceIndex)
    {
        PDFInteger depth = 0;
        while (sources[sourceIndex].parent >= 0)
        {
            sourceIndex = sources[sourceIndex].parent;
            ++depth;
        }
        return depth;
    };

    bool pageResourcesChanged = false;
    PDFDictionaryBuilder pageResources = PDFObjectUtils::copyDictionary(&storage, page->getResources());
    auto updateResources = [&](PDFDictionaryBuilder& resources, PDFInteger sourceIndex)
    {
        auto fontsIt = fallbackFontsBySource.find(sourceIndex);
        if (fontsIt != fallbackFontsBySource.cend())
        {
            PDFDictionaryBuilder fonts = PDFObjectUtils::copyDictionary(&storage, resources.get("Font"));
            for (const auto& [name, font] : fontsIt->second)
            {
                fonts.setEntry(PDFInplaceOrMemoryString(name), PDFObject::createReference(getFallbackFontReference(font)));
            }
            resources.setEntry(PDFInplaceOrMemoryString("Font"), PDFObject::createDictionary(std::move(fonts)));
        }

        auto xobjectsIt = newXObjects.find(sourceIndex);
        if (xobjectsIt != newXObjects.cend())
        {
            PDFDictionaryBuilder xobjects = PDFObjectUtils::copyDictionary(&storage, resources.get("XObject"));
            for (const auto& [name, reference] : xobjectsIt->second)
            {
                xobjects.setEntry(PDFInplaceOrMemoryString(name), PDFObject::createReference(reference));
            }
            resources.setEntry(PDFInplaceOrMemoryString("XObject"), PDFObject::createDictionary(std::move(xobjects)));
        }
    };

    auto createContentStream = [&](PDFDictionaryBuilder dictionary, const QByteArray& content)
    {
        dictionary.removeEntry("Filter");
        dictionary.removeEntry("DecodeParms");
        dictionary.removeEntry("DL");
        dictionary.removeEntry("F");
        dictionary.removeEntry("FFilter");
        dictionary.removeEntry("FDecodeParms");
        QByteArray compressed = PDFFlateDecodeFilter::compress(content);
        dictionary.setEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createName("FlateDecode"));
        dictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(compressed.size()));
        return builder->addObject(PDFObject::createStream(PDFStream(std::move(dictionary), std::move(compressed))));
    };

    std::map<PDFInteger, PDFObjectReference> newContentStreams;
    while (!changedSources.empty())
    {
        // Deepest source
        auto deepestIt = std::max_element(changedSources.begin(), changedSources.end(), [&](PDFInteger l, PDFInteger r) { return getDepth(l) < getDepth(r); });
        const PDFInteger sourceIndex = *deepestIt;
        changedSources.erase(deepestIt);

        const PDFPageTextEditSource& source = sources[sourceIndex];
        auto contentIt = newContents.find(sourceIndex);
        const QByteArray& content = (contentIt != newContents.cend()) ? contentIt->second : source.content;

        if (source.contentStreamIndex >= 0)
        {
            // Content stream of the page
            if (contentIt != newContents.cend())
            {
                newContentStreams[source.contentStreamIndex] = createContentStream(PDFDictionaryBuilder(), content);
            }

            const bool resourcesChange = fallbackFontsBySource.count(sourceIndex) || newXObjects.count(sourceIndex);
            if (resourcesChange)
            {
                updateResources(pageResources, sourceIndex);
                pageResourcesChanged = true;
            }
        }
        else
        {
            // Copy of the form
            const PDFObject& formObject = storage.getObjectByReference(source.reference);
            if (!formObject.isStream())
            {
                result.errorMessage = PDFTranslationContext::tr("Invalid form XObject.");
                return result;
            }

            PDFDictionaryBuilder formDictionary(*formObject.getStream()->getDictionary());
            const bool resourcesChange = fallbackFontsBySource.count(sourceIndex) || newXObjects.count(sourceIndex);
            if (resourcesChange)
            {
                PDFDictionaryBuilder resources = PDFObjectUtils::copyDictionary(&storage, source.resources);
                updateResources(resources, sourceIndex);
                formDictionary.setEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createDictionary(std::move(resources)));
            }

            const PDFObjectReference newReference = createContentStream(std::move(formDictionary), content);
            newXObjects[source.parent][source.xobjectName] = newReference;
            changedSources.insert(source.parent);
        }
    }

    // Page dictionary
    const PDFObjectReference pageReference = page->getPageReference();
    const PDFDictionary* pageDictionary = storage.getDictionaryFromObject(storage.getObjectByReference(pageReference));
    if (!pageDictionary)
    {
        result.errorMessage = PDFTranslationContext::tr("Invalid page.");
        return result;
    }

    PDFDictionaryBuilder newPageDictionary(*pageDictionary);
    if (!newContentStreams.empty())
    {
        std::vector<PDFObject> contents;
        for (size_t i = 0; i < contentReferences.size(); ++i)
        {
            auto it = newContentStreams.find(PDFInteger(i));
            contents.push_back(PDFObject::createReference(it != newContentStreams.cend() ? it->second : contentReferences[i]));
        }

        if (contents.size() == 1 && !isContentsArray)
        {
            newPageDictionary.setEntry(PDFInplaceOrMemoryString("Contents"), contents.front());
        }
        else
        {
            newPageDictionary.setEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createArray(PDFArrayBuilder(std::move(contents))));
        }
    }

    if (pageResourcesChanged)
    {
        newPageDictionary.setEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createDictionary(std::move(pageResources)));
    }

    builder->setObject(pageReference, PDFObject::createDictionary(std::move(newPageDictionary)));
    modifier.markPageContentsChanged();

    if (modifier.finalize())
    {
        result.document = modifier.getDocument();
        result.flags = modifier.getFlags();
    }

    result.success = true;
    return result;
}

PDFPageTextEditor::Result PDFPageTextEditor::addTextBox(const PDFDocument* document, PDFInteger pageIndex, const TextBox& textBox)
{
    Result result;

    const PDFPage* page = document ? document->getCatalog()->getPage(pageIndex) : nullptr;
    if (!page)
    {
        result.errorMessage = PDFTranslationContext::tr("Invalid page.");
        return result;
    }

    if (textBox.fontSize <= 0.0)
    {
        result.errorMessage = PDFTranslationContext::tr("Invalid font size.");
        return result;
    }

    QString text = textBox.text;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QChar('\r'), QChar('\n'));
    text.replace(QChar('\t'), QChar(' '));
    while (text.endsWith(QChar('\n')) || text.endsWith(QChar(' ')))
    {
        text.chop(1);
    }

    if (text.trimmed().isEmpty())
    {
        // Nothing to write
        result.success = true;
        return result;
    }

    // Font - the font of the system, or the font of the application
    QFont font(textBox.fontFamily.isEmpty() ? PDFPageTextEditorHelper::getBundledFamily(false, false, textBox.bold, textBox.italic) : textBox.fontFamily);
    font.setBold(textBox.bold);
    font.setItalic(textBox.italic);
    PDFPageTextEditEmbeddedFontPointer embeddedFont = PDFPageTextEditorHelper::createEmbeddedFont(font, text);
    if (!embeddedFont)
    {
        QFont bundledFont(PDFPageTextEditorHelper::getBundledFamily(false, false, textBox.bold, textBox.italic));
        embeddedFont = PDFPageTextEditorHelper::createEmbeddedFont(bundledFont, text);
    }

    if (!embeddedFont)
    {
        result.errorMessage = PDFTranslationContext::tr("The text can't be written by the font '%1' nor by a font of the application.").arg(font.family());
        return result;
    }

    const PDFRealizedFontPointer realizedFont = embeddedFont->getRealizedFont(textBox.fontSize);
    if (!realizedFont)
    {
        result.errorMessage = PDFTranslationContext::tr("Invalid font.");
        return result;
    }

    PDFRenderErrorReporterDummy reporter;
    auto encode = [&](const QString& lineText, QByteArray& bytes, PDFReal& width)
    {
        bytes.clear();
        width = 0.0;
        for (const uint codePoint : lineText.toUcs4())
        {
            auto it = embeddedFont->codes.find(char32_t(codePoint));
            if (it != embeddedFont->codes.cend())
            {
                bytes.append(it->second);
            }
        }

        TextSequence sequence;
        if (!bytes.isEmpty())
        {
            realizedFont->fillTextSequence(bytes, sequence, &reporter);
        }
        for (const TextSequenceItem& item : sequence.items)
        {
            if (item.isCharacter())
            {
                width += item.advance;
            }
        }
    };

    // Lines of the text (wrapped in the width)
    QStringList lines;
    for (const QString& hardLine : text.split(QChar('\n')))
    {
        const QStringList words = hardLine.split(QChar(' '), Qt::SkipEmptyParts);
        if (words.isEmpty() || textBox.width <= 0.0)
        {
            lines << hardLine;
            continue;
        }

        QString current = words.front();
        for (int i = 1; i < words.size(); ++i)
        {
            const QString candidate = current + QChar(' ') + words[i];
            QByteArray bytes;
            PDFReal width = 0.0;
            encode(candidate, bytes, width);
            if (width <= textBox.width * 1.0001 + 1e-6)
            {
                current = candidate;
            }
            else
            {
                lines << current;
                current = words[i];
            }
        }
        lines << current;
    }

    // Content stream - the text is drawn upright in the displayed page
    const QTransform stampToPage = PDFPageStamper::getStampSpaceToPageMatrix(page);
    bool isInvertible = false;
    const QTransform pageToStamp = stampToPage.inverted(&isInvertible);
    if (!isInvertible)
    {
        result.errorMessage = PDFTranslationContext::tr("Invalid page.");
        return result;
    }

    const QPointF topLeft = pageToStamp.map(textBox.position);
    const PDFReal ascent = PDFPageTextEditorHelper::getAscent(embeddedFont->font.get());
    const PDFReal lineSpacing = textBox.fontSize * (textBox.lineSpacing > 0.0 ? textBox.lineSpacing : 1.2);
    PDFReal boxWidth = textBox.width;
    if (boxWidth <= 0.0)
    {
        for (const QString& line : lines)
        {
            QByteArray bytes;
            PDFReal width = 0.0;
            encode(line, bytes, width);
            boxWidth = qMax(boxWidth, width);
        }
    }

    // Name of the font in the resources of the page
    const PDFObjectStorage& storage = document->getStorage();
    PDFDictionaryBuilder pageResources = PDFObjectUtils::copyDictionary(&storage, page->getResources());
    PDFDictionaryBuilder fonts = PDFObjectUtils::copyDictionary(&storage, pageResources.get("Font"));
    QByteArray fontName;
    for (int i = 1;; ++i)
    {
        fontName = "PDF4QT_TextFont" + QByteArray::number(i);
        if (!fonts.hasKey(fontName))
        {
            break;
        }
    }

    const QColor color = textBox.color.isValid() ? textBox.color : QColor(Qt::black);
    QByteArray content;
    content.append("q ");
    content.append(Implementation::formatMatrix(stampToPage));
    content.append("cm BT /" + fontName + " " + PDFPageTextEditorHelper::formatNumber(textBox.fontSize) + " Tf ");
    content.append(PDFPageTextEditorHelper::formatNumber(color.redF()) + " " + PDFPageTextEditorHelper::formatNumber(color.greenF()) + " " + PDFPageTextEditorHelper::formatNumber(color.blueF()) + " rg\n");

    for (int i = 0; i < lines.size(); ++i)
    {
        QByteArray bytes;
        PDFReal width = 0.0;
        encode(lines[i], bytes, width);
        if (bytes.isEmpty())
        {
            continue;
        }

        PDFReal x = topLeft.x();
        switch (textBox.alignment)
        {
            case Alignment::Left:
                break;

            case Alignment::Center:
                x += (boxWidth - width) * 0.5;
                break;

            case Alignment::Right:
                x += boxWidth - width;
                break;
        }

        const PDFReal y = topLeft.y() - ascent * textBox.fontSize - lineSpacing * i;
        content.append("1 0 0 1 " + PDFPageTextEditorHelper::formatNumber(x) + " " + PDFPageTextEditorHelper::formatNumber(y) + " Tm ");
        content.append(PDFPageTextEditorHelper::formatLiteralString(bytes));
        content.append(" Tj\n");
    }
    content.append("ET Q\n");

    // Existing content is isolated, so the new text is drawn in the page space
    PDFInteger depth = 0;
    PDFInteger markedContentDepth = 0;
    bool isInsideText = false;
    std::vector<PDFObject> contents;
    const PDFDictionary* originalPageDictionary = storage.getDictionaryFromObject(storage.getObjectByReference(page->getPageReference()));
    if (!originalPageDictionary)
    {
        result.errorMessage = PDFTranslationContext::tr("Invalid page.");
        return result;
    }

    std::vector<PDFObject> contentItems;
    const PDFObject& pageContents = originalPageDictionary->get("Contents");
    const PDFObject& contentsObject = storage.getObject(pageContents);
    if (contentsObject.isArray())
    {
        for (const PDFObject& item : *contentsObject.getArray())
        {
            contentItems.push_back(item);
        }
    }
    else if (contentsObject.isStream())
    {
        contentItems.push_back(pageContents);
    }

    for (const PDFObject& item : contentItems)
    {
        const PDFObject& stream = storage.getObject(item);
        if (!stream.isStream())
        {
            continue;
        }

        std::vector<PDFPageTextEditOperation> operations;
        QString errorMessage;
        PDFPageTextEditorHelper::readOperations(document->getDecodedStream(stream.getStream()), operations, errorMessage);
        for (const PDFPageTextEditOperation& operation : operations)
        {
            if (operation.command == "q")
            {
                ++depth;
            }
            else if (operation.command == "Q")
            {
                depth = qMax(PDFInteger(0), depth - 1);
            }
            else if (operation.command == "BT")
            {
                isInsideText = true;
            }
            else if (operation.command == "ET")
            {
                isInsideText = false;
            }
            else if (operation.command == "BMC" || operation.command == "BDC")
            {
                ++markedContentDepth;
            }
            else if (operation.command == "EMC")
            {
                markedContentDepth = qMax(PDFInteger(0), markedContentDepth - 1);
            }
        }
    }

    QByteArray closing = "\n";
    if (isInsideText)
    {
        closing.append("ET\n");
    }
    for (PDFInteger i = 0; i < markedContentDepth; ++i)
    {
        closing.append("EMC\n");
    }
    for (PDFInteger i = 0; i <= depth; ++i)
    {
        closing.append("Q\n");
    }

    PDFDocumentModifier modifier(document);
    PDFDocumentBuilder* builder = modifier.getBuilder();

    auto createStream = [builder](const QByteArray& data)
    {
        PDFDictionaryBuilder dictionary;
        QByteArray compressed = PDFFlateDecodeFilter::compress(data);
        dictionary.setEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createName("FlateDecode"));
        dictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(compressed.size()));
        return PDFObject::createReference(builder->addObject(PDFObject::createStream(PDFStream(std::move(dictionary), std::move(compressed)))));
    };

    contents.push_back(createStream("q\n"));
    contents.insert(contents.end(), contentItems.begin(), contentItems.end());
    contents.push_back(createStream(closing));
    contents.push_back(createStream(content));

    std::vector<PDFObject> copiedFont = builder->copyFrom({ embeddedFont->fontObject }, embeddedFont->document.getStorage(), true);
    if (copiedFont.empty())
    {
        result.errorMessage = PDFTranslationContext::tr("Invalid font.");
        return result;
    }
    fonts.setEntry(PDFInplaceOrMemoryString(fontName), copiedFont.front());
    pageResources.setEntry(PDFInplaceOrMemoryString("Font"), PDFObject::createDictionary(std::move(fonts)));

    const PDFObjectReference pageReference = page->getPageReference();
    PDFDictionaryBuilder pageDictionary(*storage.getDictionaryFromObject(storage.getObjectByReference(pageReference)));
    pageDictionary.setEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createArray(PDFArrayBuilder(std::move(contents))));
    pageDictionary.setEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createDictionary(std::move(pageResources)));
    builder->setObject(pageReference, PDFObject::createDictionary(std::move(pageDictionary)));
    modifier.markPageContentsChanged();

    if (modifier.finalize())
    {
        result.document = modifier.getDocument();
        result.flags = modifier.getFlags();
    }

    result.fallbackFontName = embeddedFont->familyName;
    result.success = true;
    return result;
}

PDFInteger PDFPageTextEditor::replaceInString(QString& text,
                                              const QString& findText,
                                              const QString& replaceText,
                                              Qt::CaseSensitivity caseSensitivity,
                                              bool wholeWords)
{
    if (findText.isEmpty())
    {
        return 0;
    }

    QString pattern = QRegularExpression::escape(findText);
    if (wholeWords)
    {
        pattern = QString("(?<![\\w])%1(?![\\w])").arg(pattern);
    }

    QRegularExpression expression(pattern, caseSensitivity == Qt::CaseInsensitive ? QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption
                                                                                   : QRegularExpression::UseUnicodePropertiesOption);
    PDFInteger count = 0;
    QString result;
    PDFInteger position = 0;
    QRegularExpressionMatchIterator iterator = expression.globalMatch(text);
    while (iterator.hasNext())
    {
        QRegularExpressionMatch match = iterator.next();
        result.append(text.mid(position, match.capturedStart() - position));
        result.append(replaceText);
        position = match.capturedEnd();
        ++count;
    }

    if (count > 0)
    {
        result.append(text.mid(position));
        text = result;
    }

    return count;
}

PDFPageTextEditor::Result PDFPageTextEditor::replaceAll(const PDFDocument* document,
                                                        std::vector<PDFInteger> pageIndices,
                                                        const QString& findText,
                                                        const QString& replaceText,
                                                        Qt::CaseSensitivity caseSensitivity,
                                                        bool wholeWords,
                                                        PDFInteger* replacedCount,
                                                        PDFInteger* fallbackCount)
{
    Result result;
    PDFInteger replaced = 0;
    PDFInteger fallbacks = 0;

    if (!document || findText.isEmpty())
    {
        result.errorMessage = PDFTranslationContext::tr("Nothing to find.");
        return result;
    }

    if (pageIndices.empty())
    {
        for (size_t i = 0; i < document->getCatalog()->getPageCount(); ++i)
        {
            pageIndices.push_back(PDFInteger(i));
        }
    }

    PDFDocumentPointer currentDocument;
    const PDFDocument* current = document;
    QStringList errors;

    for (const PDFInteger pageIndex : pageIndices)
    {
        PDFPageTextEditor editor(current, pageIndex);
        const std::vector<PDFPageTextLine>& lines = editor.getLines();

        std::vector<Edit> edits;
        std::vector<PDFInteger> counts;
        for (size_t i = 0; i < lines.size(); ++i)
        {
            QString text = lines[i].text;
            const PDFInteger count = replaceInString(text, findText, replaceText, caseSensitivity, wholeWords);
            if (count > 0 && lines[i].isEditable)
            {
                Edit edit;
                edit.lineIndex = i;
                edit.text = text;
                edits.push_back(edit);
                counts.push_back(count);
            }
        }

        if (edits.empty())
        {
            continue;
        }

        Result pageResult = editor.replaceText(edits);
        if (!pageResult.success)
        {
            // Some line can't be changed, change the lines one by one
            edits.erase(std::remove_if(edits.begin(), edits.end(), [&](const Edit& edit)
            {
                Result lineResult = editor.replaceText({ edit });
                if (!lineResult.success)
                {
                    errors << lineResult.errorMessage;
                    return true;
                }
                return false;
            }), edits.end());

            counts.clear();
            for (const Edit& edit : edits)
            {
                QString text = lines[edit.lineIndex].text;
                counts.push_back(replaceInString(text, findText, replaceText, caseSensitivity, wholeWords));
            }

            if (edits.empty())
            {
                continue;
            }
            pageResult = editor.replaceText(edits);
            if (!pageResult.success)
            {
                errors << pageResult.errorMessage;
            }
        }

        if (pageResult.success && pageResult.document)
        {
            for (const PDFInteger count : counts)
            {
                replaced += count;
            }
            fallbacks += PDFInteger(pageResult.fallbackLines.size());
            if (!pageResult.fallbackFontName.isEmpty())
            {
                result.fallbackFontName = pageResult.fallbackFontName;
            }
            result.missingCharacters.append(pageResult.missingCharacters);
            currentDocument = pageResult.document;
            current = currentDocument.data();
        }
    }

    if (currentDocument)
    {
        result.document = currentDocument;
        result.flags = PDFModifiedDocument::PageContents;
    }

    if (replacedCount)
    {
        *replacedCount = replaced;
    }
    if (fallbackCount)
    {
        *fallbackCount = fallbacks;
    }

    result.success = true;
    if (!errors.isEmpty())
    {
        errors.removeDuplicates();
        result.errorMessage = errors.join(QChar('\n'));
    }
    return result;
}

}   // namespace pdf
