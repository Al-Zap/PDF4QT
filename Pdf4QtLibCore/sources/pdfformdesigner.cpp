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

#include "pdfformdesigner.h"
#include "pdfdocument.h"
#include "pdfcatalog.h"
#include "pdfdocumentbuilder.h"
#include "pdfannotation.h"
#include "pdfencoding.h"
#include "pdfpagestamper.h"

#include <QCoreApplication>
#include <QRegularExpression>

#include <cmath>
#include <set>

namespace pdf
{

/// Field flags of the specification (Table 226, 228, 230 and 232 of PDF 2.0)
class PDFFormDesignerHelper
{
public:
    PDFFormDesignerHelper() = delete;

    enum FieldFlagBits : PDFInteger
    {
        FlagReadOnly = 1 << 0,
        FlagRequired = 1 << 1,
        FlagNoExport = 1 << 2,
        FlagMultiline = 1 << 12,
        FlagPassword = 1 << 13,
        FlagNoToggleToOff = 1 << 14,
        FlagRadio = 1 << 15,
        FlagPushButton = 1 << 16,
        FlagCombo = 1 << 17,
        FlagEdit = 1 << 18,
        FlagSort = 1 << 19,
        FlagMultiSelect = 1 << 21,
        FlagDoNotSpellCheck = 1 << 22,
        FlagDoNotScroll = 1 << 23,
        FlagComb = 1 << 24,
        FlagCommitOnSelChange = 1 << 26
    };

    enum AnnotationFlagBits : PDFInteger
    {
        AnnotationHidden = 1 << 1,
        AnnotationPrint = 1 << 2,
        AnnotationNoView = 1 << 5
    };

    static constexpr PDFInteger MANAGED_FIELD_FLAGS = FlagReadOnly | FlagRequired | FlagNoExport | FlagMultiline | FlagPassword | FlagNoToggleToOff |
                                                      FlagRadio | FlagPushButton | FlagCombo | FlagEdit | FlagSort | FlagMultiSelect |
                                                      FlagDoNotSpellCheck | FlagDoNotScroll | FlagComb | FlagCommitOnSelChange;

    static constexpr const char* FONT_NAME = "Helv";
    static constexpr const char* SYMBOL_FONT_NAME = "ZaDb";

    struct FieldInfo
    {
        PDFObjectReference field;
        PDFObjectReference widget;
        const PDFDictionary* fieldDictionary = nullptr;
        const PDFDictionary* widgetDictionary = nullptr;
    };

    static void setEntry(PDFDictionaryBuilder& dictionary, const char* key, PDFObject value)
    {
        if (value.isNull())
        {
            dictionary.removeEntry(key);
        }
        else
        {
            dictionary.setEntry(PDFInplaceOrMemoryString(key), std::move(value));
        }
    }

    static PDFObject createName(const QString& name) { return PDFObject::createName(name.toLatin1()); }
    static PDFObject createName(const char* name) { return PDFObject::createName(QByteArray(name)); }

    static PDFObject createRectangle(const QRectF& rect)
    {
        PDFArrayBuilder array;
        array.appendItem(PDFObject::createReal(rect.left()));
        array.appendItem(PDFObject::createReal(rect.top()));
        array.appendItem(PDFObject::createReal(rect.right()));
        array.appendItem(PDFObject::createReal(rect.bottom()));
        return PDFObject::createArray(std::move(array));
    }

    static PDFObject createColor(const QColor& color)
    {
        if (!color.isValid() || color.alpha() == 0)
        {
            return PDFObject();
        }

        PDFArrayBuilder array;
        if (color.red() == color.green() && color.green() == color.blue())
        {
            array.appendItem(PDFObject::createReal(color.redF()));
        }
        else
        {
            array.appendItem(PDFObject::createReal(color.redF()));
            array.appendItem(PDFObject::createReal(color.greenF()));
            array.appendItem(PDFObject::createReal(color.blueF()));
        }
        return PDFObject::createArray(std::move(array));
    }

    static QColor readColor(const PDFObjectStorage* storage, const PDFObject& object)
    {
        PDFDocumentDataLoaderDecorator loader(storage);
        const std::vector<PDFReal> components = loader.readNumberArray(object);
        switch (components.size())
        {
            case 1:
                return QColor::fromRgbF(components[0], components[0], components[0]);
            case 3:
                return QColor::fromRgbF(components[0], components[1], components[2]);
            case 4:
                return QColor::fromCmykF(components[0], components[1], components[2], components[3]).toRgb();
            default:
                return QColor();
        }
    }

    static QByteArray getColorOperator(const QColor& color, bool stroke)
    {
        QByteArray result;
        if (color.red() == color.green() && color.green() == color.blue())
        {
            result = PDFDocumentBuilder::formatPDFReal(color.redF()) + (stroke ? " G" : " g");
        }
        else
        {
            result = PDFDocumentBuilder::formatPDFReal(color.redF()) + " " + PDFDocumentBuilder::formatPDFReal(color.greenF()) + " " +
                     PDFDocumentBuilder::formatPDFReal(color.blueF()) + (stroke ? " RG" : " rg");
        }
        return result;
    }

    static QByteArray num(PDFReal value) { return PDFDocumentBuilder::formatPDFReal(value); }

    static const PDFObject& getInherited(const PDFObjectStorage* storage, const PDFDictionary* dictionary, const char* key)
    {
        static const PDFObject nullObject;
        std::set<const PDFDictionary*> visited;
        while (dictionary && visited.insert(dictionary).second)
        {
            const PDFObject& object = storage->getObject(dictionary->get(key));
            if (!object.isNull())
            {
                return object;
            }
            dictionary = storage->getDictionaryFromObject(dictionary->get("Parent"));
        }
        return nullObject;
    }

    static const PDFDictionary* getAcroForm(const PDFObjectStorage* storage)
    {
        const PDFDictionary* trailer = storage->getDictionaryFromObject(storage->getTrailerDictionary());
        const PDFDictionary* catalog = trailer ? storage->getDictionaryFromObject(trailer->get("Root")) : nullptr;
        return catalog ? storage->getDictionaryFromObject(catalog->get("AcroForm")) : nullptr;
    }

    static std::optional<FieldInfo> getFieldInfo(const PDFObjectStorage* storage, PDFObjectReference widget)
    {
        const PDFDictionary* widgetDictionary = storage->getDictionaryFromObject(storage->getObjectByReference(widget));
        if (!widgetDictionary)
        {
            return std::nullopt;
        }

        PDFDocumentDataLoaderDecorator loader(storage);
        if (loader.readNameFromDictionary(widgetDictionary, "Subtype") != "Widget")
        {
            return std::nullopt;
        }

        FieldInfo info;
        info.widget = widget;
        info.widgetDictionary = widgetDictionary;

        const PDFObject& parent = widgetDictionary->get("Parent");
        if (widgetDictionary->hasKey("T") || !parent.isReference())
        {
            info.field = widget;
            info.fieldDictionary = widgetDictionary;
        }
        else
        {
            info.field = parent.getReference();
            info.fieldDictionary = storage->getDictionaryFromObject(storage->getObjectByReference(info.field));
        }

        if (!info.fieldDictionary || !getInherited(storage, info.fieldDictionary, "FT").isName())
        {
            return std::nullopt;
        }

        return info;
    }

    static std::optional<PDFFormFieldDesign::Type> getType(const PDFObjectStorage* storage, const PDFDictionary* fieldDictionary)
    {
        const PDFObject& fieldType = getInherited(storage, fieldDictionary, "FT");
        const PDFObject& flagsObject = getInherited(storage, fieldDictionary, "Ff");
        const PDFInteger flags = flagsObject.isInt() ? flagsObject.getInteger() : 0;

        if (!fieldType.isName())
        {
            return std::nullopt;
        }

        const QByteArray type = fieldType.getString();
        if (type == "Tx")
        {
            return PDFFormFieldDesign::Type::Text;
        }
        if (type == "Btn")
        {
            if (flags & FlagPushButton)
            {
                return PDFFormFieldDesign::Type::PushButton;
            }
            return (flags & FlagRadio) ? PDFFormFieldDesign::Type::RadioButton : PDFFormFieldDesign::Type::CheckBox;
        }
        if (type == "Ch")
        {
            return (flags & FlagCombo) ? PDFFormFieldDesign::Type::ComboBox : PDFFormFieldDesign::Type::ListBox;
        }
        if (type == "Sig")
        {
            return PDFFormFieldDesign::Type::Signature;
        }
        return std::nullopt;
    }

    static QString getPartialName(const PDFObjectStorage* storage, const PDFDictionary* dictionary)
    {
        PDFDocumentDataLoaderDecorator loader(storage);
        return loader.readTextStringFromDictionary(dictionary, "T", QString());
    }

    static QString getFullyQualifiedName(const PDFObjectStorage* storage, const PDFDictionary* dictionary)
    {
        QStringList parts;
        std::set<const PDFDictionary*> visited;
        while (dictionary && visited.insert(dictionary).second)
        {
            if (dictionary->hasKey("T"))
            {
                parts.prepend(getPartialName(storage, dictionary));
            }
            dictionary = storage->getDictionaryFromObject(dictionary->get("Parent"));
        }
        return parts.join('.');
    }

    /// Visits all terminal fields of the form (fields, whose kids are widgets only)
    /// \param includeParents Visit also the fields, which are parents of other fields
    static void forEachTerminalField(const PDFObjectStorage* storage, const std::function<void(PDFObjectReference, const PDFDictionary*)>& function, bool includeParents = false)
    {
        const PDFDictionary* acroForm = getAcroForm(storage);
        if (!acroForm)
        {
            return;
        }

        std::set<PDFObjectReference> visited;
        std::function<void(const PDFObject&)> visit = [&](const PDFObject& object)
        {
            if (!object.isReference() || !visited.insert(object.getReference()).second)
            {
                return;
            }

            const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(object));
            if (!dictionary)
            {
                return;
            }

            bool hasFieldKids = false;
            const PDFObject& kids = storage->getObject(dictionary->get("Kids"));
            if (kids.isArray())
            {
                for (const PDFObject& kid : *kids.getArray())
                {
                    const PDFDictionary* kidDictionary = storage->getDictionaryFromObject(storage->getObject(kid));
                    if (kidDictionary && kidDictionary->hasKey("T"))
                    {
                        hasFieldKids = true;
                        visit(kid);
                    }
                }
            }

            if (!hasFieldKids || includeParents)
            {
                function(object.getReference(), dictionary);
            }
        };

        const PDFObject& fields = storage->getObject(acroForm->get("Fields"));
        if (fields.isArray())
        {
            for (const PDFObject& field : *fields.getArray())
            {
                visit(field);
            }
        }
    }

    static PDFObjectReference findTerminalField(const PDFObjectStorage* storage, const QString& name)
    {
        PDFObjectReference result;
        forEachTerminalField(storage, [&](PDFObjectReference reference, const PDFDictionary* dictionary)
        {
            if (!result.isValid() && getFullyQualifiedName(storage, dictionary) == name)
            {
                result = reference;
            }
        });
        return result;
    }

    /// Returns field with the given fully qualified name, also a parent of other fields
    static PDFObjectReference findField(const PDFObjectStorage* storage, const QString& name)
    {
        PDFObjectReference result;
        forEachTerminalField(storage, [&](PDFObjectReference reference, const PDFDictionary* dictionary)
        {
            if (!result.isValid() && getFullyQualifiedName(storage, dictionary) == name)
            {
                result = reference;
            }
        }, true);
        return result;
    }

    /// Returns widgets of a terminal field (the field itself, if it is merged with its widget)
    static std::vector<PDFObjectReference> getFieldWidgets(const PDFObjectStorage* storage, PDFObjectReference field)
    {
        std::vector<PDFObjectReference> widgets;
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObjectByReference(field));
        if (!dictionary)
        {
            return widgets;
        }

        const PDFObject& kids = storage->getObject(dictionary->get("Kids"));
        if (kids.isArray())
        {
            for (const PDFObject& kid : *kids.getArray())
            {
                if (kid.isReference())
                {
                    widgets.push_back(kid.getReference());
                }
            }
        }
        else
        {
            widgets.push_back(field);
        }
        return widgets;
    }

    /// Returns the name of the "on" appearance state of a check box or a radio button
    static QByteArray getOnState(const PDFObjectStorage* storage, const PDFDictionary* widgetDictionary)
    {
        const PDFDictionary* appearance = storage->getDictionaryFromObject(widgetDictionary->get("AP"));
        if (appearance)
        {
            for (const char* key : { "N", "D" })
            {
                const PDFDictionary* states = storage->getDictionaryFromObject(appearance->get(key));
                if (!states)
                {
                    continue;
                }

                for (size_t i = 0; i < states->getCount(); ++i)
                {
                    const QByteArray state = states->getKey(i).getString();
                    if (state != "Off")
                    {
                        return state;
                    }
                }
            }
        }

        PDFDocumentDataLoaderDecorator loader(storage);
        const QByteArray state = loader.readNameFromDictionary(widgetDictionary, "AS");
        if (!state.isEmpty() && state != "Off")
        {
            return state;
        }

        return QByteArray();
    }

    static PDFInteger findPageIndex(const PDFObjectStorage* storage, const std::vector<PDFObjectReference>& pages, PDFObjectReference widget, const PDFDictionary* widgetDictionary)
    {
        const PDFObject& pageObject = widgetDictionary->get("P");
        if (pageObject.isReference())
        {
            auto it = std::find(pages.cbegin(), pages.cend(), pageObject.getReference());
            if (it != pages.cend())
            {
                return std::distance(pages.cbegin(), it);
            }
        }

        PDFDocumentDataLoaderDecorator loader(storage);
        for (size_t i = 0; i < pages.size(); ++i)
        {
            const PDFDictionary* pageDictionary = storage->getDictionaryFromObject(storage->getObjectByReference(pages[i]));
            const std::vector<PDFObjectReference> annotations = pageDictionary ? loader.readReferenceArrayFromDictionary(pageDictionary, "Annots") : std::vector<PDFObjectReference>();
            if (std::find(annotations.cbegin(), annotations.cend(), widget) != annotations.cend())
            {
                return PDFInteger(i);
            }
        }

        return -1;
    }

    static int getPageRotation(const PDFObjectStorage* storage, PDFObjectReference page)
    {
        const PDFDictionary* pageDictionary = storage->getDictionaryFromObject(storage->getObjectByReference(page));
        const PDFObject& rotate = getInherited(storage, pageDictionary, "Rotate");
        int rotation = rotate.isInt() ? int(rotate.getInteger()) : 0;
        rotation = ((rotation % 360) + 360) % 360;
        return (rotation / 90) * 90;
    }

    static QByteArray getCheckCharacter(PDFFormFieldDesign::CheckStyle style)
    {
        switch (style)
        {
            case PDFFormFieldDesign::CheckStyle::Check:
                return "4";
            case PDFFormFieldDesign::CheckStyle::Circle:
                return "l";
            case PDFFormFieldDesign::CheckStyle::Cross:
                return "8";
            case PDFFormFieldDesign::CheckStyle::Diamond:
                return "u";
            case PDFFormFieldDesign::CheckStyle::Square:
                return "n";
            case PDFFormFieldDesign::CheckStyle::Star:
                return "H";
        }
        return "4";
    }

    static PDFFormFieldDesign::CheckStyle getCheckStyle(const QString& character, PDFFormFieldDesign::CheckStyle defaultStyle)
    {
        for (PDFFormFieldDesign::CheckStyle style : { PDFFormFieldDesign::CheckStyle::Check, PDFFormFieldDesign::CheckStyle::Circle, PDFFormFieldDesign::CheckStyle::Cross,
                                                     PDFFormFieldDesign::CheckStyle::Diamond, PDFFormFieldDesign::CheckStyle::Square, PDFFormFieldDesign::CheckStyle::Star })
        {
            if (character == QString::fromLatin1(getCheckCharacter(style)))
            {
                return style;
            }
        }
        return defaultStyle;
    }

    /// Returns a name of an appearance state made of the export value
    static QByteArray getStateName(const QString& exportValue)
    {
        QByteArray name;
        for (const QChar character : exportValue.trimmed())
        {
            const char16_t code = character.unicode();
            if (code > 32 && code < 127 && !QByteArray("()<>[]{}/%#").contains(char(code)))
            {
                name.append(char(code));
            }
            else if (code == ' ')
            {
                name.append('_');
            }
        }

        if (name.isEmpty() || name == "Off")
        {
            name = "Yes";
        }
        return name;
    }

    /// Returns name of the "on" appearance state of the widget. The existing name is kept, when the
    /// export value is not changed, although it would not be created by \p getStateName (for example
    /// a name with a space) - the value of the field and the widget refer to it.
    static QByteArray getWidgetStateName(const PDFObjectStorage* storage, PDFObjectReference widget, const QString& exportValue)
    {
        if (const PDFDictionary* widgetDictionary = storage->getDictionaryFromObject(storage->getObjectByReference(widget)))
        {
            const QByteArray state = getOnState(storage, widgetDictionary);
            if (!state.isEmpty() && QString::fromLatin1(state) == exportValue)
            {
                return state;
            }
        }
        return getStateName(exportValue);
    }

    /// Returns true, if both designs have the same format of the text
    static bool isSameFormat(const PDFFormFieldDesign& left, const PDFFormFieldDesign& right)
    {
        return left.format == right.format && left.decimals == right.decimals && left.dateFormat == right.dateFormat && left.timeFormat == right.timeFormat;
    }

    /// Returns the script of the format function with another number of decimals, other
    /// arguments (currency, separators) stay. Returns empty string, if the script is not
    /// a script of the function.
    static QString replaceDecimals(const QString& script, const PDFFormFieldDesign& design)
    {
        static const QRegularExpression expression(R"(((?:AFNumber|AFPercent)_(?:Format|Keystroke)\s*\(\s*)\d+)");
        const QRegularExpressionMatch match = expression.match(script);
        if (!match.hasMatch())
        {
            return QString();
        }
        QString result = script;
        return result.replace(match.capturedStart(), match.capturedLength(), match.captured(1) + QString::number(design.decimals));
    }

    static QString getFormatScript(const PDFFormFieldDesign& design, bool keystroke)
    {
        switch (design.format)
        {
            case PDFFormFieldDesign::Format::None:
                return QString();
            case PDFFormFieldDesign::Format::Number:
                return keystroke ? QString("AFNumber_Keystroke(%1, 0, 0, 0, \"\", true);").arg(design.decimals)
                                 : QString("AFNumber_Format(%1, 0, 0, 0, \"\", true);").arg(design.decimals);
            case PDFFormFieldDesign::Format::Percent:
                return keystroke ? QString("AFPercent_Keystroke(%1, 0);").arg(design.decimals)
                                 : QString("AFPercent_Format(%1, 0);").arg(design.decimals);
            case PDFFormFieldDesign::Format::Date:
                return keystroke ? QString("AFDate_KeystrokeEx(\"%1\");").arg(design.dateFormat)
                                 : QString("AFDate_FormatEx(\"%1\");").arg(design.dateFormat);
            case PDFFormFieldDesign::Format::Time:
                return keystroke ? QString("AFTime_KeystrokeEx(\"%1\");").arg(design.timeFormat)
                                 : QString("AFTime_FormatEx(\"%1\");").arg(design.timeFormat);
            case PDFFormFieldDesign::Format::ZipCode:
            case PDFFormFieldDesign::Format::ZipCode4:
            case PDFFormFieldDesign::Format::Phone:
            case PDFFormFieldDesign::Format::SocialSecurityNumber:
            {
                const int index = int(design.format) - int(PDFFormFieldDesign::Format::ZipCode);
                return keystroke ? QString("AFSpecial_Keystroke(%1);").arg(index) : QString("AFSpecial_Format(%1);").arg(index);
            }
        }
        return QString();
    }

    static void readFormatScript(const QString& script, PDFFormFieldDesign& design)
    {
        QRegularExpressionMatch match;
        if ((match = QRegularExpression(R"(AFNumber_Format\s*\(\s*(\d+))").match(script)).hasMatch())
        {
            design.format = PDFFormFieldDesign::Format::Number;
            design.decimals = match.captured(1).toInt();
        }
        else if ((match = QRegularExpression(R"(AFPercent_Format\s*\(\s*(\d+))").match(script)).hasMatch())
        {
            design.format = PDFFormFieldDesign::Format::Percent;
            design.decimals = match.captured(1).toInt();
        }
        else if ((match = QRegularExpression(R"(AFDate_FormatEx\s*\(\s*["']([^"']*)["'])").match(script)).hasMatch())
        {
            design.format = PDFFormFieldDesign::Format::Date;
            design.dateFormat = match.captured(1);
        }
        else if (script.contains(QLatin1String("AFDate_Format")))
        {
            design.format = PDFFormFieldDesign::Format::Date;
        }
        else if ((match = QRegularExpression(R"(AFTime_FormatEx\s*\(\s*["']([^"']*)["'])").match(script)).hasMatch())
        {
            design.format = PDFFormFieldDesign::Format::Time;
            design.timeFormat = match.captured(1);
        }
        else if (script.contains(QLatin1String("AFTime_Format")))
        {
            design.format = PDFFormFieldDesign::Format::Time;
        }
        else if ((match = QRegularExpression(R"(AFSpecial_Format\s*\(\s*(\d))").match(script)).hasMatch())
        {
            const int index = qBound(0, match.captured(1).toInt(), 3);
            design.format = PDFFormFieldDesign::Format(int(PDFFormFieldDesign::Format::ZipCode) + index);
        }
    }

    static PDFObject createJavaScriptAction(const QString& script)
    {
        PDFDictionaryBuilder action;
        setEntry(action, "S", createName("JavaScript"));
        setEntry(action, "JS", PDFObjectFactory::createTextString(script));
        return PDFObject::createDictionary(std::move(action));
    }

    static QString readJavaScript(const PDFObjectStorage* storage, const PDFObject& actionObject)
    {
        const PDFDictionary* action = storage->getDictionaryFromObject(storage->getObject(actionObject));
        if (!action)
        {
            return QString();
        }

        const PDFObject& script = storage->getObject(action->get("JS"));
        if (script.isString())
        {
            PDFDocumentDataLoaderDecorator loader(storage);
            return loader.readTextString(script, QString());
        }
        if (script.isStream())
        {
            return QString::fromLatin1(storage->getDecodedStream(script.getStream()));
        }
        return QString();
    }

    static std::optional<PDFFormFieldDesign> readField(const PDFObjectStorage* storage, const std::vector<PDFObjectReference>& pages, PDFObjectReference widget);
    static void ensureAcroForm(PDFDocumentBuilder* builder, PDFObjectReference* fontReference);
    static void appendToArray(PDFDocumentBuilder* builder, PDFObjectReference owner, const char* key, PDFObjectReference item);
    static void removeFromArray(PDFDocumentBuilder* builder, PDFObjectReference owner, const char* key, PDFObjectReference item);
    static void removeFromFormFields(PDFDocumentBuilder* builder, PDFObjectReference field, const char* key = "Fields");
    /// Writes the properties of the field. If \p oldDesign is given (the field exists), then the entries, which
    /// the design can't describe completely (value, font, scripts), are written only when they are changed.
    /// \param widget Edited widget of the field
    static void applyFieldProperties(PDFDocumentBuilder* builder, PDFObjectReference field, const PDFFormFieldDesign& design,
                                     const PDFFormFieldDesign* oldDesign = nullptr, PDFObjectReference widget = PDFObjectReference());
    static void applyWidgetProperties(PDFDocumentBuilder* builder, PDFObjectReference widget, PDFObjectReference page, const PDFFormFieldDesign& design,
                                      const PDFFormFieldDesign* oldDesign = nullptr);
    static void createAppearance(PDFDocumentBuilder* builder, PDFObjectReference widget, const PDFFormFieldDesign& design);
    static QByteArray createFrame(const PDFFormFieldDesign& design, PDFReal width, PDFReal height, bool round);
    static QByteArray createCheckMark(const PDFFormFieldDesign& design, PDFReal width, PDFReal height);
    static QByteArray createText(const PDFFormFieldDesign& design, PDFReal width, PDFReal height);
    static QByteArray encodeText(const QString& text);
    static PDFReal getAutomaticFontSize(const PDFFormFieldDesign& design, PDFReal innerHeight, PDFReal innerWidth, const QString& text);
    static QStringList wrapText(const QString& text, PDFReal fontSize, PDFReal width);
};

QString PDFFormFieldDesign::getOptionExportValue(int index) const
{
    if (index < 0 || index >= options.size())
    {
        return QString();
    }

    if (index < optionExportValues.size() && !optionExportValues[index].isEmpty())
    {
        return optionExportValues[index];
    }

    return options[index];
}

bool PDFFormFieldDesign::hasText() const
{
    switch (type)
    {
        case Type::Text:
        case Type::ComboBox:
        case Type::ListBox:
        case Type::PushButton:
            return true;

        default:
            return false;
    }
}

PDFFormFieldDesign PDFFormFieldDesign::createDefault(Type type)
{
    PDFFormFieldDesign design;
    design.type = type;
    design.borderColor = QColor(110, 110, 110);
    design.backgroundColor = QColor(228, 236, 255);

    switch (type)
    {
        case Type::CheckBox:
            design.checkStyle = CheckStyle::Check;
            break;

        case Type::RadioButton:
            design.checkStyle = CheckStyle::Circle;
            design.exportValue = QStringLiteral("Choice1");
            break;

        case Type::Signature:
            design.backgroundColor = QColor(255, 250, 220);
            break;

        case Type::PushButton:
            design.backgroundColor = QColor(212, 212, 212);
            design.borderStyle = BorderStyle::Beveled;
            design.alignment = 1;
            design.caption = QCoreApplication::translate("pdf::PDFFormFieldDesign", "Button");
            break;

        default:
            break;
    }

    return design;
}

QString PDFFormFieldDesign::getTypeName(Type type)
{
    switch (type)
    {
        case Type::Text:
            return QCoreApplication::translate("pdf::PDFFormFieldDesign", "Text Field");
        case Type::CheckBox:
            return QCoreApplication::translate("pdf::PDFFormFieldDesign", "Check Box");
        case Type::RadioButton:
            return QCoreApplication::translate("pdf::PDFFormFieldDesign", "Radio Button");
        case Type::ComboBox:
            return QCoreApplication::translate("pdf::PDFFormFieldDesign", "Dropdown");
        case Type::ListBox:
            return QCoreApplication::translate("pdf::PDFFormFieldDesign", "List Box");
        case Type::Signature:
            return QCoreApplication::translate("pdf::PDFFormFieldDesign", "Signature");
        case Type::PushButton:
            return QCoreApplication::translate("pdf::PDFFormFieldDesign", "Button");
    }
    return QString();
}

QString PDFFormFieldDesign::getDefaultNamePrefix(Type type)
{
    // Names of the fields are data, not user interface texts, so they are not translated
    switch (type)
    {
        case Type::Text:
            return QStringLiteral("Text");
        case Type::CheckBox:
            return QStringLiteral("Check Box");
        case Type::RadioButton:
            return QStringLiteral("Group");
        case Type::ComboBox:
            return QStringLiteral("Dropdown");
        case Type::ListBox:
            return QStringLiteral("List Box");
        case Type::Signature:
            return QStringLiteral("Signature");
        case Type::PushButton:
            return QStringLiteral("Button");
    }
    return QStringLiteral("Field");
}

std::optional<PDFFormFieldDesign> PDFFormDesignerHelper::readField(const PDFObjectStorage* storage, const std::vector<PDFObjectReference>& pages, PDFObjectReference widget)
{
    std::optional<FieldInfo> info = getFieldInfo(storage, widget);
    if (!info)
    {
        return std::nullopt;
    }

    std::optional<PDFFormFieldDesign::Type> type = getType(storage, info->fieldDictionary);
    if (!type)
    {
        return std::nullopt;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    const PDFDictionary* field = info->fieldDictionary;
    const PDFDictionary* widgetDictionary = info->widgetDictionary;

    PDFFormFieldDesign design;
    design.type = *type;
    design.name = getPartialName(storage, field);
    design.tooltip = loader.readTextStringFromDictionary(field, "TU", QString());
    design.pageIndex = findPageIndex(storage, pages, widget, widgetDictionary);
    design.rect = loader.readRectangle(widgetDictionary->get("Rect"), QRectF()).normalized();

    const PDFObject& flagsObject = getInherited(storage, field, "Ff");
    const PDFInteger flags = flagsObject.isInt() ? flagsObject.getInteger() : 0;
    design.readOnly = flags & FlagReadOnly;
    design.required = flags & FlagRequired;
    design.noExport = flags & FlagNoExport;
    design.multiline = flags & FlagMultiline;
    design.password = flags & FlagPassword;
    design.comb = flags & FlagComb;
    design.doNotSpellCheck = flags & FlagDoNotSpellCheck;
    design.doNotScroll = flags & FlagDoNotScroll;
    design.editable = flags & FlagEdit;
    design.sort = flags & FlagSort;
    design.multiSelect = flags & FlagMultiSelect;
    design.commitOnSelectionChange = flags & FlagCommitOnSelChange;

    const PDFInteger annotationFlags = loader.readIntegerFromDictionary(widgetDictionary, "F", 0);
    if (annotationFlags & AnnotationHidden)
    {
        design.visibility = PDFFormFieldDesign::Visibility::Hidden;
    }
    else if (annotationFlags & AnnotationNoView)
    {
        design.visibility = PDFFormFieldDesign::Visibility::HiddenPrintable;
    }
    else if (!(annotationFlags & AnnotationPrint))
    {
        design.visibility = PDFFormFieldDesign::Visibility::VisibleNoPrint;
    }

    // Default appearance - the field, its parents, then the form
    QByteArray defaultAppearance;
    const PDFObject& defaultAppearanceObject = getInherited(storage, field, "DA");
    if (defaultAppearanceObject.isString())
    {
        defaultAppearance = defaultAppearanceObject.getString();
    }
    else if (const PDFDictionary* acroForm = getAcroForm(storage))
    {
        const PDFObject& formAppearance = storage->getObject(acroForm->get("DA"));
        if (formAppearance.isString())
        {
            defaultAppearance = formAppearance.getString();
        }
    }
    if (!defaultAppearance.isEmpty())
    {
        PDFAnnotationDefaultAppearance appearance = PDFAnnotationDefaultAppearance::parse(defaultAppearance);
        design.fontSize = appearance.getFontSize();
        design.textColor = appearance.getFontColor();
    }

    const PDFObject& quadding = getInherited(storage, field, "Q");
    design.alignment = quadding.isInt() ? int(qBound(PDFInteger(0), quadding.getInteger(), PDFInteger(2))) : 0;

    const PDFObject& maxLength = getInherited(storage, field, "MaxLen");
    design.maxLength = maxLength.isInt() ? maxLength.getInteger() : 0;

    // Appearance characteristics
    design.borderColor = QColor();
    design.backgroundColor = QColor();
    if (const PDFDictionary* characteristics = storage->getDictionaryFromObject(widgetDictionary->get("MK")))
    {
        design.borderColor = readColor(storage, characteristics->get("BC"));
        design.backgroundColor = readColor(storage, characteristics->get("BG"));

        const QString caption = loader.readTextStringFromDictionary(characteristics, "CA", QString());
        if (design.type == PDFFormFieldDesign::Type::PushButton)
        {
            design.caption = caption;
        }
        else
        {
            design.checkStyle = getCheckStyle(caption, design.type == PDFFormFieldDesign::Type::RadioButton ? PDFFormFieldDesign::CheckStyle::Circle : PDFFormFieldDesign::CheckStyle::Check);
        }
    }
    else if (design.type == PDFFormFieldDesign::Type::RadioButton)
    {
        design.checkStyle = PDFFormFieldDesign::CheckStyle::Circle;
    }

    design.borderWidth = 1.0;
    if (const PDFDictionary* borderStyle = storage->getDictionaryFromObject(widgetDictionary->get("BS")))
    {
        design.borderWidth = loader.readNumberFromDictionary(borderStyle, "W", 1.0);
        const QByteArray style = loader.readNameFromDictionary(borderStyle, "S");
        if (style == "D")
        {
            design.borderStyle = PDFFormFieldDesign::BorderStyle::Dashed;
        }
        else if (style == "B")
        {
            design.borderStyle = PDFFormFieldDesign::BorderStyle::Beveled;
        }
        else if (style == "I")
        {
            design.borderStyle = PDFFormFieldDesign::BorderStyle::Inset;
        }
        else if (style == "U")
        {
            design.borderStyle = PDFFormFieldDesign::BorderStyle::Underline;
        }
    }

    // Value
    const PDFObject& value = getInherited(storage, field, "V");
    switch (design.type)
    {
        case PDFFormFieldDesign::Type::Text:
        case PDFFormFieldDesign::Type::ComboBox:
        case PDFFormFieldDesign::Type::ListBox:
        {
            if (value.isString())
            {
                design.value = loader.readTextString(value, QString());
            }
            else if (value.isArray() && value.getArray()->getCount() > 0)
            {
                design.value = loader.readTextString(storage->getObject(value.getArray()->getItem(0)), QString());
            }
            break;
        }

        case PDFFormFieldDesign::Type::CheckBox:
        case PDFFormFieldDesign::Type::RadioButton:
        {
            const QByteArray onState = getOnState(storage, widgetDictionary);
            design.exportValue = onState.isEmpty() ? QStringLiteral("Yes") : QString::fromLatin1(onState);
            const QByteArray appearanceState = loader.readNameFromDictionary(widgetDictionary, "AS");
            if (!appearanceState.isEmpty())
            {
                design.checked = appearanceState != "Off";
            }
            else
            {
                design.checked = value.isName() && !onState.isEmpty() && value.getString() == onState;
            }
            break;
        }

        default:
            break;
    }

    // Options of the choice fields
    const PDFObject& options = getInherited(storage, field, "Opt");
    if (options.isArray())
    {
        bool hasExportValues = false;
        for (const PDFObject& optionObject : *options.getArray())
        {
            const PDFObject& option = storage->getObject(optionObject);
            if (option.isArray() && option.getArray()->getCount() >= 2)
            {
                const QString exportValue = loader.readTextString(storage->getObject(option.getArray()->getItem(0)), QString());
                const QString displayText = loader.readTextString(storage->getObject(option.getArray()->getItem(1)), QString());
                design.options << displayText;
                design.optionExportValues << (exportValue == displayText ? QString() : exportValue);
                hasExportValues = hasExportValues || exportValue != displayText;
            }
            else
            {
                design.options << loader.readTextString(option, QString());
                design.optionExportValues << QString();
            }
        }

        if (!hasExportValues)
        {
            design.optionExportValues.clear();
        }
    }

    // Format of the text field
    if (const PDFDictionary* actions = storage->getDictionaryFromObject(field->get("AA")))
    {
        readFormatScript(readJavaScript(storage, actions->get("F")), design);
    }

    // Action of the push button
    if (design.type == PDFFormFieldDesign::Type::PushButton)
    {
        if (const PDFDictionary* action = storage->getDictionaryFromObject(widgetDictionary->get("A")))
        {
            const QByteArray actionType = loader.readNameFromDictionary(action, "S");
            if (actionType == "ResetForm")
            {
                design.buttonAction = PDFFormFieldDesign::ButtonAction::ResetForm;
            }
            else if (actionType == "Named" && loader.readNameFromDictionary(action, "N") == "Print")
            {
                design.buttonAction = PDFFormFieldDesign::ButtonAction::Print;
            }
        }
    }

    return design;
}

void PDFFormDesignerHelper::ensureAcroForm(PDFDocumentBuilder* builder, PDFObjectReference* fontReference)
{
    const PDFObjectStorage* storage = builder->getStorage();
    const PDFObjectReference catalogReference = builder->getCatalogReference();
    const PDFDictionary* catalog = storage->getDictionaryFromObject(storage->getObjectByReference(catalogReference));
    const PDFObject acroFormObject = catalog ? catalog->get("AcroForm") : PDFObject();
    const PDFDictionary* existingForm = storage->getDictionaryFromObject(acroFormObject);

    PDFDictionaryBuilder form = existingForm ? PDFDictionaryBuilder(*existingForm) : PDFDictionaryBuilder();
    if (!storage->getObject(form.get("Fields")).isArray())
    {
        setEntry(form, "Fields", PDFObject::createArray(PDFArrayBuilder()));
    }

    // Jakub Melka: XFA forms take precedence over AcroForm in viewers supporting them,
    // a field created here would not be visible there.
    form.removeEntry("XFA");

    // Default resources with the standard fonts
    const PDFDictionary* resourcesDictionary = storage->getDictionaryFromObject(form.get("DR"));
    PDFDictionaryBuilder resources = resourcesDictionary ? PDFDictionaryBuilder(*resourcesDictionary) : PDFDictionaryBuilder();
    const PDFDictionary* fontsDictionary = storage->getDictionaryFromObject(resources.get("Font"));
    PDFDictionaryBuilder fonts = fontsDictionary ? PDFDictionaryBuilder(*fontsDictionary) : PDFDictionaryBuilder();

    auto ensureFont = [&](const char* name, const char* baseFont, bool winAnsi) -> PDFObjectReference
    {
        const PDFObject& existing = fonts.get(name);
        if (existing.isReference() && storage->getDictionaryFromObject(storage->getObject(existing)))
        {
            return existing.getReference();
        }

        PDFDictionaryBuilder font;
        setEntry(font, "Type", createName("Font"));
        setEntry(font, "Subtype", createName("Type1"));
        setEntry(font, "BaseFont", createName(baseFont));
        if (winAnsi)
        {
            setEntry(font, "Encoding", createName("WinAnsiEncoding"));
        }
        const PDFObjectReference reference = builder->addObject(PDFObject::createDictionary(std::move(font)));
        setEntry(fonts, name, PDFObject::createReference(reference));
        return reference;
    };

    const PDFObjectReference helvetica = ensureFont(FONT_NAME, "Helvetica", true);
    ensureFont(SYMBOL_FONT_NAME, "ZapfDingbats", false);
    if (fontReference)
    {
        *fontReference = helvetica;
    }

    // Storage may change by adding objects, so the dictionaries are not used further
    setEntry(resources, "Font", PDFObject::createDictionary(std::move(fonts)));
    setEntry(form, "DR", PDFObject::createDictionary(std::move(resources)));

    if (!form.hasKey("DA"))
    {
        setEntry(form, "DA", PDFObject::createString(QByteArray("/Helv 0 Tf 0 g")));
    }

    PDFObject updatedForm = PDFObject::createDictionary(std::move(form));
    if (existingForm && acroFormObject.isReference())
    {
        builder->setObject(acroFormObject.getReference(), std::move(updatedForm));
    }
    else
    {
        builder->setCatalogAcroForm(builder->addObject(std::move(updatedForm)));
    }
}

void PDFFormDesignerHelper::appendToArray(PDFDocumentBuilder* builder, PDFObjectReference owner, const char* key, PDFObjectReference item)
{
    const PDFObjectStorage* storage = builder->getStorage();
    const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObjectByReference(owner));
    if (!dictionary)
    {
        return;
    }

    const PDFObject arrayEntry = dictionary->get(key);
    const PDFObject& arrayObject = storage->getObject(arrayEntry);
    PDFArrayBuilder array = arrayObject.isArray() ? PDFArrayBuilder(*arrayObject.getArray()) : PDFArrayBuilder();
    array.appendItem(PDFObject::createReference(item));

    if (arrayEntry.isReference() && arrayObject.isArray())
    {
        builder->setObject(arrayEntry.getReference(), PDFObject::createArray(std::move(array)));
    }
    else
    {
        PDFDictionaryBuilder updated(*dictionary);
        setEntry(updated, key, PDFObject::createArray(std::move(array)));
        builder->setObject(owner, PDFObject::createDictionary(std::move(updated)));
    }
}

void PDFFormDesignerHelper::removeFromArray(PDFDocumentBuilder* builder, PDFObjectReference owner, const char* key, PDFObjectReference item)
{
    const PDFObjectStorage* storage = builder->getStorage();
    const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObjectByReference(owner));
    if (!dictionary)
    {
        return;
    }

    const PDFObject arrayEntry = dictionary->get(key);
    const PDFObject& arrayObject = storage->getObject(arrayEntry);
    if (!arrayObject.isArray())
    {
        return;
    }

    PDFArrayBuilder array;
    for (const PDFObject& object : *arrayObject.getArray())
    {
        if (!(object.isReference() && object.getReference() == item))
        {
            array.appendItem(object);
        }
    }

    if (arrayEntry.isReference())
    {
        builder->setObject(arrayEntry.getReference(), PDFObject::createArray(std::move(array)));
    }
    else
    {
        PDFDictionaryBuilder updated(*dictionary);
        setEntry(updated, key, PDFObject::createArray(std::move(array)));
        builder->setObject(owner, PDFObject::createDictionary(std::move(updated)));
    }
}

void PDFFormDesignerHelper::removeFromFormFields(PDFDocumentBuilder* builder, PDFObjectReference field, const char* key)
{
    const PDFObjectStorage* storage = builder->getStorage();
    const PDFDictionary* catalog = storage->getDictionaryFromObject(storage->getObjectByReference(builder->getCatalogReference()));
    if (!catalog)
    {
        return;
    }

    const PDFObject acroFormObject = catalog->get("AcroForm");
    if (acroFormObject.isReference())
    {
        removeFromArray(builder, acroFormObject.getReference(), key, field);
        return;
    }

    const PDFDictionary* acroForm = storage->getDictionaryFromObject(acroFormObject);
    if (!acroForm)
    {
        return;
    }

    // Direct form dictionary - it is made indirect
    const PDFObjectReference formReference = builder->addObject(PDFObject::createDictionary(PDFDictionaryBuilder(*acroForm)));
    builder->setCatalogAcroForm(formReference);
    removeFromArray(builder, formReference, key, field);
}

void PDFFormDesignerHelper::applyFieldProperties(PDFDocumentBuilder* builder, PDFObjectReference field, const PDFFormFieldDesign& design,
                                                 const PDFFormFieldDesign* oldDesign, PDFObjectReference widget)
{
    const PDFObjectStorage* storage = builder->getStorage();
    const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObjectByReference(field));
    if (!dictionary)
    {
        return;
    }

    auto getTextColor = [](const PDFFormFieldDesign& fieldDesign) { return fieldDesign.textColor.isValid() ? fieldDesign.textColor : QColor(Qt::black); };
    const bool isTextAppearanceChanged = !oldDesign || !qFuzzyCompare(1.0 + oldDesign->fontSize, 1.0 + design.fontSize) || getTextColor(*oldDesign).rgb() != getTextColor(design).rgb();

    PDFDictionaryBuilder fieldBuilder(*dictionary);
    setEntry(fieldBuilder, "T", PDFObjectFactory::createTextString(design.name));
    setEntry(fieldBuilder, "TU", design.tooltip.isEmpty() ? PDFObject() : PDFObjectFactory::createTextString(design.tooltip));

    PDFInteger flags = 0;
    if (design.readOnly)
    {
        flags |= FlagReadOnly;
    }
    if (design.required)
    {
        flags |= FlagRequired;
    }
    if (design.noExport)
    {
        flags |= FlagNoExport;
    }

    const char* fieldType = "Tx";
    switch (design.type)
    {
        case PDFFormFieldDesign::Type::Text:
            fieldType = "Tx";
            flags |= design.multiline ? FlagMultiline : 0;
            flags |= design.password ? FlagPassword : 0;
            flags |= design.doNotSpellCheck ? FlagDoNotSpellCheck : 0;
            flags |= design.doNotScroll ? FlagDoNotScroll : 0;
            flags |= (design.comb && design.maxLength > 0 && !design.multiline && !design.password) ? FlagComb : 0;
            break;

        case PDFFormFieldDesign::Type::CheckBox:
            fieldType = "Btn";
            break;

        case PDFFormFieldDesign::Type::RadioButton:
            fieldType = "Btn";
            flags |= FlagRadio | FlagNoToggleToOff;
            break;

        case PDFFormFieldDesign::Type::ComboBox:
            fieldType = "Ch";
            flags |= FlagCombo;
            flags |= design.editable ? FlagEdit : 0;
            flags |= design.sort ? FlagSort : 0;
            flags |= design.doNotSpellCheck ? FlagDoNotSpellCheck : 0;
            flags |= design.commitOnSelectionChange ? FlagCommitOnSelChange : 0;
            break;

        case PDFFormFieldDesign::Type::ListBox:
            fieldType = "Ch";
            flags |= design.sort ? FlagSort : 0;
            flags |= design.multiSelect ? FlagMultiSelect : 0;
            flags |= design.commitOnSelectionChange ? FlagCommitOnSelChange : 0;
            break;

        case PDFFormFieldDesign::Type::Signature:
            fieldType = "Sig";
            break;

        case PDFFormFieldDesign::Type::PushButton:
            fieldType = "Btn";
            flags |= FlagPushButton;
            break;
    }

    const PDFObject& oldFlags = storage->getObject(dictionary->get("Ff"));
    if (oldFlags.isInt())
    {
        flags |= oldFlags.getInteger() & ~MANAGED_FIELD_FLAGS;
    }

    setEntry(fieldBuilder, "FT", createName(fieldType));
    setEntry(fieldBuilder, "Ff", flags ? PDFObject::createInteger(flags) : PDFObject());

    if (design.hasText())
    {
        if (isTextAppearanceChanged)
        {
            QByteArray fontName = FONT_NAME;
            const PDFObject& oldAppearance = getInherited(storage, dictionary, "DA");
            if (oldDesign && oldAppearance.isString())
            {
                // The font of an existing field stays
                const QByteArray oldFontName = PDFAnnotationDefaultAppearance::parse(oldAppearance.getString()).getFontName();
                if (!oldFontName.isEmpty())
                {
                    fontName = oldFontName;
                }
            }

            QByteArray defaultAppearance = QByteArray("/") + fontName + " " + num(qMax(design.fontSize, 0.0)) + " Tf " + getColorOperator(getTextColor(design), false);
            setEntry(fieldBuilder, "DA", PDFObject::createString(defaultAppearance));
        }
        if (!oldDesign || oldDesign->alignment != design.alignment)
        {
            // Zero overrides the alignment of the parent field or of the form
            setEntry(fieldBuilder, "Q", (design.alignment || oldDesign) ? PDFObject::createInteger(design.alignment) : PDFObject());
        }
    }
    else if (design.type == PDFFormFieldDesign::Type::CheckBox || design.type == PDFFormFieldDesign::Type::RadioButton)
    {
        if (isTextAppearanceChanged)
        {
            QByteArray defaultAppearance = QByteArray("/") + SYMBOL_FONT_NAME + " 0 Tf " + getColorOperator(getTextColor(design), false);
            setEntry(fieldBuilder, "DA", PDFObject::createString(defaultAppearance));
        }
        fieldBuilder.removeEntry("Q");
    }

    if (design.type == PDFFormFieldDesign::Type::Text && design.maxLength > 0)
    {
        setEntry(fieldBuilder, "MaxLen", PDFObject::createInteger(design.maxLength));
    }
    else
    {
        fieldBuilder.removeEntry("MaxLen");
    }

    // Value of the edited button is renamed with its export value
    const QByteArray stateName = getWidgetStateName(storage, widget, design.exportValue);
    const bool isCheckedChanged = !oldDesign || oldDesign->checked != design.checked;
    if (!isCheckedChanged && (design.type == PDFFormFieldDesign::Type::CheckBox || design.type == PDFFormFieldDesign::Type::RadioButton))
    {
        const QByteArray oldStateName = getWidgetStateName(storage, widget, oldDesign->exportValue);
        for (const char* key : { "V", "DV" })
        {
            const PDFObject& value = storage->getObject(dictionary->get(key));
            if (stateName != oldStateName && value.isName() && value.getString() == oldStateName)
            {
                setEntry(fieldBuilder, key, PDFObject::createName(stateName));
            }
        }
    }

    // Value
    switch (design.type)
    {
        case PDFFormFieldDesign::Type::Text:
        case PDFFormFieldDesign::Type::ComboBox:
        case PDFFormFieldDesign::Type::ListBox:
        {
            if (oldDesign && oldDesign->value == design.value)
            {
                // The value filled in by the user must not become the default value,
                // and an array of the selected values stays.
                break;
            }

            PDFObject value = design.value.isEmpty() ? PDFObject() : PDFObjectFactory::createTextString(design.value);
            setEntry(fieldBuilder, "V", value);
            setEntry(fieldBuilder, "DV", value);
            break;
        }

        case PDFFormFieldDesign::Type::CheckBox:
        {
            if (!isCheckedChanged)
            {
                break;
            }

            PDFObject value = PDFObject::createName(design.checked ? stateName : QByteArray("Off"));
            setEntry(fieldBuilder, "V", value);
            setEntry(fieldBuilder, "DV", value);
            break;
        }

        case PDFFormFieldDesign::Type::RadioButton:
        {
            if (!isCheckedChanged)
            {
                break;
            }

            const PDFObject& oldValue = storage->getObject(dictionary->get("V"));
            if (design.checked)
            {
                setEntry(fieldBuilder, "V", PDFObject::createName(stateName));
                setEntry(fieldBuilder, "DV", PDFObject::createName(stateName));
            }
            else if (!oldValue.isName() || oldValue.getString() == stateName || (oldDesign && oldValue.getString() == getWidgetStateName(storage, widget, oldDesign->exportValue)))
            {
                setEntry(fieldBuilder, "V", createName("Off"));
                setEntry(fieldBuilder, "DV", createName("Off"));
            }
            break;
        }

        default:
            fieldBuilder.removeEntry("V");
            fieldBuilder.removeEntry("DV");
            break;
    }

    // Options
    const bool isChoice = design.type == PDFFormFieldDesign::Type::ComboBox || design.type == PDFFormFieldDesign::Type::ListBox;
    if (isChoice && oldDesign && oldDesign->options == design.options && oldDesign->optionExportValues == design.optionExportValues && oldDesign->value == design.value)
    {
        // Options and the selected items stay
    }
    else if (isChoice)
    {
        PDFArrayBuilder options;
        for (int i = 0; i < design.options.size(); ++i)
        {
            const QString exportValue = design.getOptionExportValue(i);
            if (exportValue != design.options[i])
            {
                PDFArrayBuilder pair;
                pair.appendItem(PDFObjectFactory::createTextString(exportValue));
                pair.appendItem(PDFObjectFactory::createTextString(design.options[i]));
                options.appendItem(PDFObject::createArray(std::move(pair)));
            }
            else
            {
                options.appendItem(PDFObjectFactory::createTextString(design.options[i]));
            }
        }
        setEntry(fieldBuilder, "Opt", PDFObject::createArray(std::move(options)));

        // Index of the selected option
        const int selectedIndex = [&design]()
        {
            for (int i = 0; i < design.options.size(); ++i)
            {
                if (design.getOptionExportValue(i) == design.value)
                {
                    return i;
                }
            }
            return -1;
        }();

        if (design.type == PDFFormFieldDesign::Type::ListBox && selectedIndex >= 0)
        {
            PDFArrayBuilder indices;
            indices.appendItem(PDFObject::createInteger(selectedIndex));
            setEntry(fieldBuilder, "I", PDFObject::createArray(std::move(indices)));
        }
        else
        {
            fieldBuilder.removeEntry("I");
        }
    }
    else if (design.type != PDFFormFieldDesign::Type::CheckBox && design.type != PDFFormFieldDesign::Type::RadioButton)
    {
        fieldBuilder.removeEntry("Opt");
    }

    // Format of the text fields
    {
        const PDFDictionary* actionsDictionary = storage->getDictionaryFromObject(fieldBuilder.get("AA"));
        PDFDictionaryBuilder actions = actionsDictionary ? PDFDictionaryBuilder(*actionsDictionary) : PDFDictionaryBuilder();
        const QString formatScript = design.type == PDFFormFieldDesign::Type::Text ? getFormatScript(design, false) : QString();
        if (oldDesign && isSameFormat(*oldDesign, design))
        {
            // Scripts of the existing field stay, they can have arguments, which are not
            // in the design (currency, separators, number of the date format)
        }
        else if (!formatScript.isEmpty())
        {
            // Only the number of decimals is changed, if it is possible
            const bool isDecimalsChanged = oldDesign && oldDesign->format == design.format;
            const QString decimalsFormat = isDecimalsChanged ? replaceDecimals(readJavaScript(storage, actions.get("F")), design) : QString();
            const QString decimalsKeystroke = isDecimalsChanged ? replaceDecimals(readJavaScript(storage, actions.get("K")), design) : QString();
            setEntry(actions, "F", createJavaScriptAction(decimalsFormat.isEmpty() ? formatScript : decimalsFormat));
            setEntry(actions, "K", createJavaScriptAction(decimalsKeystroke.isEmpty() ? getFormatScript(design, true) : decimalsKeystroke));
        }
        else if (actionsDictionary)
        {
            // Only the scripts of the format functions are removed, other scripts stay
            PDFFormFieldDesign oldFormat;
            readFormatScript(readJavaScript(storage, actions.get("F")), oldFormat);
            if (oldFormat.format != PDFFormFieldDesign::Format::None)
            {
                actions.removeEntry("F");
                actions.removeEntry("K");
            }
        }

        setEntry(fieldBuilder, "AA", actions.isEmpty() ? PDFObject() : PDFObject::createDictionary(std::move(actions)));
    }

    builder->setObject(field, PDFObject::createDictionary(std::move(fieldBuilder)));
}

void PDFFormDesignerHelper::applyWidgetProperties(PDFDocumentBuilder* builder, PDFObjectReference widget, PDFObjectReference page, const PDFFormFieldDesign& design,
                                                  const PDFFormFieldDesign* oldDesign)
{
    const PDFObjectStorage* storage = builder->getStorage();
    const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObjectByReference(widget));
    if (!dictionary)
    {
        return;
    }

    PDFDictionaryBuilder widgetBuilder(*dictionary);
    setEntry(widgetBuilder, "Type", createName("Annot"));
    setEntry(widgetBuilder, "Subtype", createName("Widget"));
    setEntry(widgetBuilder, "Rect", createRectangle(design.rect.normalized()));
    if (page.isValid())
    {
        setEntry(widgetBuilder, "P", PDFObject::createReference(page));
    }

    PDFInteger annotationFlags = 0;
    const PDFObject& oldFlags = storage->getObject(dictionary->get("F"));
    if (oldFlags.isInt())
    {
        annotationFlags = oldFlags.getInteger() & ~(AnnotationHidden | AnnotationPrint | AnnotationNoView);
    }
    switch (design.visibility)
    {
        case PDFFormFieldDesign::Visibility::Visible:
            annotationFlags |= AnnotationPrint;
            break;
        case PDFFormFieldDesign::Visibility::Hidden:
            annotationFlags |= AnnotationHidden;
            break;
        case PDFFormFieldDesign::Visibility::VisibleNoPrint:
            break;
        case PDFFormFieldDesign::Visibility::HiddenPrintable:
            annotationFlags |= AnnotationNoView | AnnotationPrint;
            break;
    }
    setEntry(widgetBuilder, "F", PDFObject::createInteger(annotationFlags));

    // Appearance characteristics
    const PDFDictionary* characteristicsDictionary = storage->getDictionaryFromObject(dictionary->get("MK"));
    PDFDictionaryBuilder characteristics = characteristicsDictionary ? PDFDictionaryBuilder(*characteristicsDictionary) : PDFDictionaryBuilder();
    setEntry(characteristics, "BC", createColor(design.borderColor));
    setEntry(characteristics, "BG", createColor(design.backgroundColor));
    if (design.type == PDFFormFieldDesign::Type::CheckBox || design.type == PDFFormFieldDesign::Type::RadioButton)
    {
        setEntry(characteristics, "CA", PDFObject::createString(getCheckCharacter(design.checkStyle)));
    }
    else if (design.type == PDFFormFieldDesign::Type::PushButton)
    {
        setEntry(characteristics, "CA", PDFObjectFactory::createTextString(design.caption));
    }
    else
    {
        characteristics.removeEntry("CA");
    }

    PDFObjectReference widgetPage = page;
    if (!widgetPage.isValid() && dictionary->get("P").isReference())
    {
        widgetPage = dictionary->get("P").getReference();
    }
    if (!oldDesign)
    {
        // Rotation of an existing widget stays, a vertical text is not turned
        const int rotation = widgetPage.isValid() ? getPageRotation(storage, widgetPage) : 0;
        setEntry(characteristics, "R", rotation ? PDFObject::createInteger(rotation) : PDFObject());
    }
    setEntry(widgetBuilder, "MK", characteristics.isEmpty() ? PDFObject() : PDFObject::createDictionary(std::move(characteristics)));

    // Border style
    if (design.borderColor.isValid() && design.borderWidth > 0.0)
    {
        PDFDictionaryBuilder borderStyle;
        setEntry(borderStyle, "W", PDFObject::createReal(design.borderWidth));
        const char* style = "S";
        switch (design.borderStyle)
        {
            case PDFFormFieldDesign::BorderStyle::Solid:
                style = "S";
                break;
            case PDFFormFieldDesign::BorderStyle::Dashed:
                style = "D";
                break;
            case PDFFormFieldDesign::BorderStyle::Beveled:
                style = "B";
                break;
            case PDFFormFieldDesign::BorderStyle::Inset:
                style = "I";
                break;
            case PDFFormFieldDesign::BorderStyle::Underline:
                style = "U";
                break;
        }
        setEntry(borderStyle, "S", createName(style));
        if (design.borderStyle == PDFFormFieldDesign::BorderStyle::Dashed)
        {
            PDFArrayBuilder dash;
            dash.appendItem(PDFObject::createInteger(3));
            setEntry(borderStyle, "D", PDFObject::createArray(std::move(dash)));
        }
        setEntry(widgetBuilder, "BS", PDFObject::createDictionary(std::move(borderStyle)));
    }
    else
    {
        PDFDictionaryBuilder borderStyle;
        setEntry(borderStyle, "W", PDFObject::createInteger(0));
        setEntry(widgetBuilder, "BS", PDFObject::createDictionary(std::move(borderStyle)));
    }
    widgetBuilder.removeEntry("Border");

    // Appearance state
    if (design.type == PDFFormFieldDesign::Type::CheckBox || design.type == PDFFormFieldDesign::Type::RadioButton)
    {
        setEntry(widgetBuilder, "AS", PDFObject::createName(design.checked ? getWidgetStateName(storage, widget, design.exportValue) : QByteArray("Off")));
    }
    else
    {
        widgetBuilder.removeEntry("AS");
    }

    // Action of the push button. Other actions of an existing button (for example a web link)
    // are read as no action, they stay.
    if (design.type == PDFFormFieldDesign::Type::PushButton && (!oldDesign || oldDesign->buttonAction != design.buttonAction))
    {
        switch (design.buttonAction)
        {
            case PDFFormFieldDesign::ButtonAction::None:
                widgetBuilder.removeEntry("A");
                break;

            case PDFFormFieldDesign::ButtonAction::ResetForm:
            {
                PDFDictionaryBuilder action;
                setEntry(action, "S", createName("ResetForm"));
                setEntry(widgetBuilder, "A", PDFObject::createDictionary(std::move(action)));
                break;
            }

            case PDFFormFieldDesign::ButtonAction::Print:
            {
                PDFDictionaryBuilder action;
                setEntry(action, "S", createName("Named"));
                setEntry(action, "N", createName("Print"));
                setEntry(widgetBuilder, "A", PDFObject::createDictionary(std::move(action)));
                break;
            }
        }
    }

    builder->setObject(widget, PDFObject::createDictionary(std::move(widgetBuilder)));
}

QByteArray PDFFormDesignerHelper::encodeText(const QString& text)
{
    const QByteArray encoded = PDFEncoding::convertToEncoding(PDFPageStamper::getRepresentableText(text), PDFEncoding::Encoding::WinAnsi);
    return "<" + encoded.toHex() + ">";
}

QStringList PDFFormDesignerHelper::wrapText(const QString& text, PDFReal fontSize, PDFReal width)
{
    QStringList lines;
    for (const QString& paragraph : text.split(QRegularExpression("\r\n|\r|\n")))
    {
        QString line;
        for (const QString& word : paragraph.split(' '))
        {
            const QString candidate = line.isEmpty() ? word : line + " " + word;
            if (!line.isEmpty() && PDFPageStamper::getTextWidth(PDFStampFont::Helvetica, candidate, fontSize) > width)
            {
                lines << line;
                line = word;
            }
            else
            {
                line = candidate;
            }
        }
        lines << line;
    }
    return lines;
}

PDFReal PDFFormDesignerHelper::getAutomaticFontSize(const PDFFormFieldDesign& design, PDFReal innerHeight, PDFReal innerWidth, const QString& text)
{
    if (design.fontSize > 0.0)
    {
        return design.fontSize;
    }

    if (design.multiline || design.type == PDFFormFieldDesign::Type::ListBox)
    {
        return qBound(4.0, innerHeight / 1.2, 10.0);
    }

    PDFReal fontSize = qBound(4.0, innerHeight * 0.72, 12.0);
    if (!text.isEmpty() && !design.comb)
    {
        const PDFReal width = PDFPageStamper::getTextWidth(PDFStampFont::Helvetica, text, 1.0);
        if (width > 0.0)
        {
            fontSize = qMax(4.0, qMin(fontSize, innerWidth / width));
        }
    }
    return fontSize;
}

QByteArray PDFFormDesignerHelper::createFrame(const PDFFormFieldDesign& design, PDFReal width, PDFReal height, bool round)
{
    QByteArray content;
    const bool hasBorder = design.borderColor.isValid() && design.borderWidth > 0.0;
    const PDFReal borderWidth = hasBorder ? design.borderWidth : 0.0;

    auto ellipse = [](QByteArray& data, PDFReal cx, PDFReal cy, PDFReal rx, PDFReal ry)
    {
        constexpr PDFReal k = 0.5522847498;
        data += num(cx + rx) + " " + num(cy) + " m\n";
        data += num(cx + rx) + " " + num(cy + ry * k) + " " + num(cx + rx * k) + " " + num(cy + ry) + " " + num(cx) + " " + num(cy + ry) + " c\n";
        data += num(cx - rx * k) + " " + num(cy + ry) + " " + num(cx - rx) + " " + num(cy + ry * k) + " " + num(cx - rx) + " " + num(cy) + " c\n";
        data += num(cx - rx) + " " + num(cy - ry * k) + " " + num(cx - rx * k) + " " + num(cy - ry) + " " + num(cx) + " " + num(cy - ry) + " c\n";
        data += num(cx + rx * k) + " " + num(cy - ry) + " " + num(cx + rx) + " " + num(cy - ry * k) + " " + num(cx + rx) + " " + num(cy) + " c\n";
    };

    if (round)
    {
        const PDFReal radius = qMin(width, height) * 0.5;
        if (design.backgroundColor.isValid() && design.backgroundColor.alpha() > 0)
        {
            content += getColorOperator(design.backgroundColor, false) + "\n";
            ellipse(content, width * 0.5, height * 0.5, radius - borderWidth * 0.5, radius - borderWidth * 0.5);
            content += "f\n";
        }
        if (hasBorder)
        {
            content += num(borderWidth) + " w\n" + getColorOperator(design.borderColor, true) + "\n";
            if (design.borderStyle == PDFFormFieldDesign::BorderStyle::Dashed)
            {
                content += "[3] 0 d\n";
            }
            ellipse(content, width * 0.5, height * 0.5, radius - borderWidth * 0.5, radius - borderWidth * 0.5);
            content += "S\n";
            if (design.borderStyle == PDFFormFieldDesign::BorderStyle::Dashed)
            {
                content += "[] 0 d\n";
            }
        }
        return content;
    }

    if (design.backgroundColor.isValid() && design.backgroundColor.alpha() > 0)
    {
        content += getColorOperator(design.backgroundColor, false) + "\n0 0 " + num(width) + " " + num(height) + " re f\n";
    }

    if (!hasBorder)
    {
        return content;
    }

    const PDFReal half = borderWidth * 0.5;
    content += num(borderWidth) + " w\n" + getColorOperator(design.borderColor, true) + "\n";
    switch (design.borderStyle)
    {
        case PDFFormFieldDesign::BorderStyle::Underline:
            content += "0 " + num(half) + " m " + num(width) + " " + num(half) + " l S\n";
            break;

        case PDFFormFieldDesign::BorderStyle::Dashed:
            content += "[3] 0 d\n" + num(half) + " " + num(half) + " " + num(width - borderWidth) + " " + num(height - borderWidth) + " re S\n[] 0 d\n";
            break;

        case PDFFormFieldDesign::BorderStyle::Beveled:
        case PDFFormFieldDesign::BorderStyle::Inset:
        {
            content += num(half) + " " + num(half) + " " + num(width - borderWidth) + " " + num(height - borderWidth) + " re S\n";

            // Light and dark edges inside of the border
            const bool beveled = design.borderStyle == PDFFormFieldDesign::BorderStyle::Beveled;
            const QByteArray topLeftColor = beveled ? "1 g" : "0.5 g";
            const QByteArray bottomRightColor = beveled ? (design.backgroundColor.isValid() ? getColorOperator(design.backgroundColor.darker(150), false) : QByteArray("0.75 g")) : QByteArray("0.75 g");
            const PDFReal b = borderWidth;
            const PDFReal b2 = borderWidth * 2.0;
            content += topLeftColor + "\n" + num(b) + " " + num(b) + " m " + num(b) + " " + num(height - b) + " l " + num(width - b) + " " + num(height - b) + " l " +
                       num(width - b2) + " " + num(height - b2) + " l " + num(b2) + " " + num(height - b2) + " l " + num(b2) + " " + num(b2) + " l f\n";
            content += bottomRightColor + "\n" + num(width - b) + " " + num(height - b) + " m " + num(width - b) + " " + num(b) + " l " + num(b) + " " + num(b) + " l " +
                       num(b2) + " " + num(b2) + " l " + num(width - b2) + " " + num(b2) + " l " + num(width - b2) + " " + num(height - b2) + " l f\n";
            break;
        }

        case PDFFormFieldDesign::BorderStyle::Solid:
            content += num(half) + " " + num(half) + " " + num(width - borderWidth) + " " + num(height - borderWidth) + " re S\n";
            break;
    }

    return content;
}

QByteArray PDFFormDesignerHelper::createCheckMark(const PDFFormFieldDesign& design, PDFReal width, PDFReal height)
{
    // Marks are drawn as paths, so they don't depend on the metrics of the font
    const PDFReal size = qMin(width, height);
    const PDFReal border = (design.borderColor.isValid() ? design.borderWidth : 0.0);
    const PDFReal markSize = qMax(1.0, (size - 2.0 * border) * 0.62);
    const PDFReal cx = width * 0.5;
    const PDFReal cy = height * 0.5;
    const PDFReal r = markSize * 0.5;
    const QColor color = design.textColor.isValid() ? design.textColor : QColor(Qt::black);

    QByteArray content = "q\n" + getColorOperator(color, false) + "\n" + getColorOperator(color, true) + "\n";
    switch (design.checkStyle)
    {
        case PDFFormFieldDesign::CheckStyle::Check:
            content += num(qMax(0.8, markSize * 0.16)) + " w 1 J 1 j\n";
            content += num(cx - r) + " " + num(cy + r * 0.05) + " m " + num(cx - r * 0.3) + " " + num(cy - r * 0.7) + " l " + num(cx + r) + " " + num(cy + r * 0.75) + " l S\n";
            break;

        case PDFFormFieldDesign::CheckStyle::Cross:
            content += num(qMax(0.8, markSize * 0.16)) + " w 1 J\n";
            content += num(cx - r) + " " + num(cy - r) + " m " + num(cx + r) + " " + num(cy + r) + " l S\n";
            content += num(cx - r) + " " + num(cy + r) + " m " + num(cx + r) + " " + num(cy - r) + " l S\n";
            break;

        case PDFFormFieldDesign::CheckStyle::Circle:
        {
            constexpr PDFReal k = 0.5522847498;
            const PDFReal rr = r * 0.85;
            content += num(cx + rr) + " " + num(cy) + " m\n";
            content += num(cx + rr) + " " + num(cy + rr * k) + " " + num(cx + rr * k) + " " + num(cy + rr) + " " + num(cx) + " " + num(cy + rr) + " c\n";
            content += num(cx - rr * k) + " " + num(cy + rr) + " " + num(cx - rr) + " " + num(cy + rr * k) + " " + num(cx - rr) + " " + num(cy) + " c\n";
            content += num(cx - rr) + " " + num(cy - rr * k) + " " + num(cx - rr * k) + " " + num(cy - rr) + " " + num(cx) + " " + num(cy - rr) + " c\n";
            content += num(cx + rr * k) + " " + num(cy - rr) + " " + num(cx + rr) + " " + num(cy - rr * k) + " " + num(cx + rr) + " " + num(cy) + " c f\n";
            break;
        }

        case PDFFormFieldDesign::CheckStyle::Diamond:
            content += num(cx) + " " + num(cy + r) + " m " + num(cx + r) + " " + num(cy) + " l " + num(cx) + " " + num(cy - r) + " l " + num(cx - r) + " " + num(cy) + " l h f\n";
            break;

        case PDFFormFieldDesign::CheckStyle::Square:
            content += num(cx - r * 0.8) + " " + num(cy - r * 0.8) + " " + num(r * 1.6) + " " + num(r * 1.6) + " re f\n";
            break;

        case PDFFormFieldDesign::CheckStyle::Star:
        {
            for (int i = 0; i < 10; ++i)
            {
                const PDFReal angle = M_PI * 0.5 + i * M_PI / 5.0;
                const PDFReal radius = (i % 2 == 0) ? r : r * 0.4;
                content += num(cx + radius * std::cos(angle)) + " " + num(cy + radius * std::sin(angle)) + (i == 0 ? " m " : " l ");
            }
            content += "h f\n";
            break;
        }
    }
    content += "Q\n";
    return content;
}

QByteArray PDFFormDesignerHelper::createText(const PDFFormFieldDesign& design, PDFReal width, PDFReal height)
{
    const PDFReal border = (design.borderColor.isValid() && design.borderWidth > 0.0) ? design.borderWidth : 0.0;
    const PDFReal effectiveBorder = (design.borderStyle == PDFFormFieldDesign::BorderStyle::Beveled || design.borderStyle == PDFFormFieldDesign::BorderStyle::Inset) ? border * 2.0 : border;
    const PDFReal padding = 2.0;
    const PDFReal innerWidth = qMax(1.0, width - 2.0 * (effectiveBorder + padding));
    const PDFReal innerHeight = qMax(1.0, height - 2.0 * effectiveBorder);
    const QColor color = design.textColor.isValid() ? design.textColor : QColor(Qt::black);
    const PDFReal ascent = PDFPageStamper::getFontAscent(PDFStampFont::Helvetica);
    const PDFReal descent = PDFPageStamper::getFontDescent(PDFStampFont::Helvetica);

    QString text;
    switch (design.type)
    {
        case PDFFormFieldDesign::Type::Text:
            text = design.password ? QString(design.value.size(), QChar('*')) : design.value;
            break;

        case PDFFormFieldDesign::Type::ComboBox:
        {
            text = design.value;
            for (int i = 0; i < design.options.size(); ++i)
            {
                if (design.getOptionExportValue(i) == design.value)
                {
                    text = design.options[i];
                    break;
                }
            }
            break;
        }

        case PDFFormFieldDesign::Type::PushButton:
            text = design.caption;
            break;

        default:
            break;
    }

    QByteArray content;
    const char* marker = design.type == PDFFormFieldDesign::Type::PushButton ? nullptr : "/Tx BMC\n";
    if (marker)
    {
        content += marker;
    }
    content += "q\n" + num(effectiveBorder) + " " + num(effectiveBorder) + " " + num(width - 2.0 * effectiveBorder) + " " + num(height - 2.0 * effectiveBorder) + " re W n\n";

    auto alignX = [&](const QString& line, PDFReal fontSize) -> PDFReal
    {
        const PDFReal lineWidth = PDFPageStamper::getTextWidth(PDFStampFont::Helvetica, line, fontSize);
        switch (design.alignment)
        {
            case 1:
                return effectiveBorder + padding + (innerWidth - lineWidth) * 0.5;
            case 2:
                return effectiveBorder + padding + innerWidth - lineWidth;
            default:
                return effectiveBorder + padding;
        }
    };

    if (design.type == PDFFormFieldDesign::Type::ListBox)
    {
        const PDFReal fontSize = getAutomaticFontSize(design, innerHeight, innerWidth, QString());
        const PDFReal leading = fontSize * 1.15;
        PDFReal top = height - effectiveBorder;
        for (int i = 0; i < design.options.size() && top > effectiveBorder; ++i)
        {
            if (design.getOptionExportValue(i) == design.value && !design.value.isEmpty())
            {
                content += "0.6 0.75 0.85 rg\n" + num(effectiveBorder) + " " + num(top - leading) + " " + num(width - 2.0 * effectiveBorder) + " " + num(leading) + " re f\n";
            }

            const PDFReal baseline = top - leading + (leading - (ascent - descent) * fontSize) * 0.5 - descent * fontSize;
            content += "BT\n/" + QByteArray(FONT_NAME) + " " + num(fontSize) + " Tf\n" + getColorOperator(color, false) + "\n" +
                       num(alignX(design.options[i], fontSize)) + " " + num(baseline) + " Td\n" + encodeText(design.options[i]) + " Tj\nET\n";
            top -= leading;
        }
    }
    else if (!text.isEmpty())
    {
        const PDFReal fontSize = getAutomaticFontSize(design, innerHeight, innerWidth, text);
        QByteArray textContent = "BT\n/" + QByteArray(FONT_NAME) + " " + num(fontSize) + " Tf\n" + getColorOperator(color, false) + "\n";

        if (design.type == PDFFormFieldDesign::Type::Text && design.multiline)
        {
            const PDFReal leading = fontSize * 1.15;
            const QStringList lines = wrapText(text, fontSize, innerWidth);
            PDFReal baseline = height - effectiveBorder - padding - ascent * fontSize;
            for (const QString& line : lines)
            {
                textContent += "1 0 0 1 " + num(alignX(line, fontSize)) + " " + num(baseline) + " Tm\n" + encodeText(line) + " Tj\n";
                baseline -= leading;
            }
        }
        else
        {
            const PDFReal baseline = (height - (ascent + descent) * fontSize) * 0.5;
            if (design.type == PDFFormFieldDesign::Type::Text && design.comb && design.maxLength > 0)
            {
                const PDFReal cellWidth = width / PDFReal(design.maxLength);
                for (int i = 0; i < text.size() && i < design.maxLength; ++i)
                {
                    const QString character = text.mid(i, 1);
                    const PDFReal characterWidth = PDFPageStamper::getTextWidth(PDFStampFont::Helvetica, character, fontSize);
                    textContent += "1 0 0 1 " + num(cellWidth * i + (cellWidth - characterWidth) * 0.5) + " " + num(baseline) + " Tm\n" + encodeText(character) + " Tj\n";
                }
            }
            else
            {
                textContent += num(alignX(text, fontSize)) + " " + num(baseline) + " Td\n" + encodeText(text) + " Tj\n";
            }
        }

        textContent += "ET\n";
        content += textContent;
    }

    content += "Q\n";
    if (marker)
    {
        content += "EMC\n";
    }

    // Lines of the cells of a comb field
    if (design.type == PDFFormFieldDesign::Type::Text && design.comb && design.maxLength > 1 && border > 0.0 && design.borderStyle != PDFFormFieldDesign::BorderStyle::Underline)
    {
        const PDFReal cellWidth = width / PDFReal(design.maxLength);
        content += num(border) + " w\n" + getColorOperator(design.borderColor, true) + "\n";
        for (PDFInteger i = 1; i < design.maxLength; ++i)
        {
            content += num(cellWidth * i) + " 0 m " + num(cellWidth * i) + " " + num(height) + " l S\n";
        }
    }

    return content;
}

void PDFFormDesignerHelper::createAppearance(PDFDocumentBuilder* builder, PDFObjectReference widget, const PDFFormFieldDesign& design)
{
    PDFObjectReference font;
    ensureAcroForm(builder, &font);

    const PDFObjectStorage* storage = builder->getStorage();
    const PDFDictionary* widgetDictionary = storage->getDictionaryFromObject(storage->getObjectByReference(widget));
    if (!widgetDictionary)
    {
        return;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    int rotation = 0;
    if (const PDFDictionary* characteristics = storage->getDictionaryFromObject(widgetDictionary->get("MK")))
    {
        rotation = int(loader.readIntegerFromDictionary(characteristics, "R", 0));
        rotation = (((rotation % 360) + 360) % 360 / 90) * 90;
    }

    const QRectF rect = design.rect.normalized();
    const bool swapped = rotation == 90 || rotation == 270;
    const PDFReal width = swapped ? rect.height() : rect.width();
    const PDFReal height = swapped ? rect.width() : rect.height();

    auto createStream = [&](QByteArray content) -> PDFObjectReference
    {
        PDFDictionaryBuilder fonts;
        setEntry(fonts, FONT_NAME, PDFObject::createReference(font));
        PDFDictionaryBuilder resources;
        setEntry(resources, "Font", PDFObject::createDictionary(std::move(fonts)));

        PDFDictionaryBuilder stream;
        setEntry(stream, "Type", createName("XObject"));
        setEntry(stream, "Subtype", createName("Form"));
        setEntry(stream, "BBox", createRectangle(QRectF(0, 0, width, height)));
        if (rotation)
        {
            PDFArrayBuilder matrix;
            std::array<PDFReal, 6> values = { 1, 0, 0, 1, 0, 0 };
            switch (rotation)
            {
                case 90:
                    values = { 0, 1, -1, 0, rect.width(), 0 };
                    break;
                case 180:
                    values = { -1, 0, 0, -1, rect.width(), rect.height() };
                    break;
                case 270:
                    values = { 0, -1, 1, 0, 0, rect.height() };
                    break;
                default:
                    break;
            }
            for (PDFReal value : values)
            {
                matrix.appendItem(PDFObject::createReal(value));
            }
            setEntry(stream, "Matrix", PDFObject::createArray(std::move(matrix)));
        }
        setEntry(stream, "Resources", PDFObject::createDictionary(std::move(resources)));
        setEntry(stream, "Length", PDFObject::createInteger(content.size()));
        return builder->addObject(PDFObject::createStream(PDFStream(std::move(stream), std::move(content))));
    };

    PDFDictionaryBuilder appearance;
    switch (design.type)
    {
        case PDFFormFieldDesign::Type::CheckBox:
        case PDFFormFieldDesign::Type::RadioButton:
        {
            const bool round = design.type == PDFFormFieldDesign::Type::RadioButton && design.checkStyle == PDFFormFieldDesign::CheckStyle::Circle;
            const QByteArray frame = createFrame(design, width, height, round);
            PDFDictionaryBuilder normal;
            setEntry(normal, getWidgetStateName(storage, widget, design.exportValue).constData(), PDFObject::createReference(createStream(frame + createCheckMark(design, width, height))));
            setEntry(normal, "Off", PDFObject::createReference(createStream(frame)));
            setEntry(appearance, "N", PDFObject::createDictionary(std::move(normal)));
            break;
        }

        case PDFFormFieldDesign::Type::PushButton:
        {
            setEntry(appearance, "N", PDFObject::createReference(createStream(createFrame(design, width, height, false) + createText(design, width, height))));

            // Pressed button is drawn as inset
            PDFFormFieldDesign down = design;
            if (down.borderStyle == PDFFormFieldDesign::BorderStyle::Beveled)
            {
                down.borderStyle = PDFFormFieldDesign::BorderStyle::Inset;
            }
            if (down.backgroundColor.isValid())
            {
                down.backgroundColor = down.backgroundColor.darker(115);
            }
            setEntry(appearance, "D", PDFObject::createReference(createStream(createFrame(down, width, height, false) + createText(down, width, height))));
            break;
        }

        case PDFFormFieldDesign::Type::Signature:
            setEntry(appearance, "N", PDFObject::createReference(createStream(createFrame(design, width, height, false))));
            break;

        default:
            setEntry(appearance, "N", PDFObject::createReference(createStream(createFrame(design, width, height, false) + createText(design, width, height))));
            break;
    }

    widgetDictionary = storage->getDictionaryFromObject(storage->getObjectByReference(widget));
    PDFDictionaryBuilder widgetBuilder(*widgetDictionary);
    setEntry(widgetBuilder, "AP", PDFObject::createDictionary(std::move(appearance)));
    builder->setObject(widget, PDFObject::createDictionary(std::move(widgetBuilder)));
}

QByteArray PDFFormDesigner::createWidgetFrame(const PDFObjectStorage* storage, PDFObjectReference widget, PDFReal width, PDFReal height)
{
    std::optional<PDFFormFieldDesign> design = PDFFormDesignerHelper::readField(storage, { }, widget);
    return design ? PDFFormDesignerHelper::createFrame(*design, width, height, false) : QByteArray();
}

PDFObjectReference PDFFormDesigner::createField(PDFDocumentBuilder* builder, const PDFFormFieldDesign& design)
{
    const std::vector<PDFObjectReference> pages = builder->getPages();
    if (design.pageIndex < 0 || design.pageIndex >= PDFInteger(pages.size()) || design.rect.isEmpty())
    {
        return PDFObjectReference();
    }

    const PDFObjectReference page = pages[design.pageIndex];
    PDFFormDesignerHelper::ensureAcroForm(builder, nullptr);

    PDFFormFieldDesign fieldDesign = design;
    fieldDesign.name = sanitizeName(design.name);
    if (fieldDesign.name.isEmpty())
    {
        fieldDesign.name = getUniqueName(builder->getStorage(), PDFFormFieldDesign::getDefaultNamePrefix(design.type));
    }

    PDFObjectReference widget;
    if (design.type == PDFFormFieldDesign::Type::RadioButton)
    {
        // Name of an existing group can be a fully qualified name with periods
        PDFObjectReference group = PDFFormDesignerHelper::findTerminalField(builder->getStorage(), design.name);
        if (!group.isValid())
        {
            group = PDFFormDesignerHelper::findField(builder->getStorage(), fieldDesign.name);
        }
        const PDFDictionary* groupDictionary = group.isValid() ? builder->getStorage()->getDictionaryFromObject(builder->getObjectByReference(group)) : nullptr;
        const std::optional<PDFFormFieldDesign::Type> groupType = groupDictionary ? PDFFormDesignerHelper::getType(builder->getStorage(), groupDictionary) : std::nullopt;
        const bool isRadioGroup = groupDictionary && groupType == PDFFormFieldDesign::Type::RadioButton && groupDictionary->hasKey("Kids");

        if (group.isValid() && !isRadioGroup)
        {
            // Name is used by another field
            fieldDesign.name = getUniqueName(builder->getStorage(), fieldDesign.name);
            group = PDFObjectReference();
        }

        if (!group.isValid())
        {
            PDFDictionaryBuilder groupBuilder;
            PDFFormDesignerHelper::setEntry(groupBuilder, "Kids", PDFObject::createArray(PDFArrayBuilder()));
            group = builder->addObject(PDFObject::createDictionary(std::move(groupBuilder)));
            PDFFormDesignerHelper::applyFieldProperties(builder, group, fieldDesign);
            // Field is appended to the form
            const PDFDictionary* catalog = builder->getStorage()->getDictionaryFromObject(builder->getObjectByReference(builder->getCatalogReference()));
            PDFFormDesignerHelper::appendToArray(builder, catalog->get("AcroForm").getReference(), "Fields", group);
        }
        else
        {
            // A new button of an existing group - the field properties of the group stay,
            // only the value is changed, if the new button is checked.
            PDFFormFieldDesign groupDesign = fieldDesign;
            const std::vector<PDFObjectReference> widgets = PDFFormDesignerHelper::getFieldWidgets(builder->getStorage(), group);
            if (!widgets.empty())
            {
                if (std::optional<PDFFormFieldDesign> existing = PDFFormDesignerHelper::readField(builder->getStorage(), pages, widgets.front()))
                {
                    groupDesign = *existing;
                    groupDesign.exportValue = fieldDesign.exportValue;
                    groupDesign.checked = fieldDesign.checked;
                }
            }
            if (fieldDesign.checked)
            {
                PDFFormDesignerHelper::applyFieldProperties(builder, group, groupDesign);
            }
        }

        PDFDictionaryBuilder widgetBuilder;
        PDFFormDesignerHelper::setEntry(widgetBuilder, "Parent", PDFObject::createReference(group));
        widget = builder->addObject(PDFObject::createDictionary(std::move(widgetBuilder)));
        PDFFormDesignerHelper::appendToArray(builder, group, "Kids", widget);
        PDFFormDesignerHelper::applyWidgetProperties(builder, widget, page, fieldDesign);

        // Other buttons of a group are unchecked, when the new button is checked
        if (fieldDesign.checked)
        {
            for (PDFObjectReference otherWidget : PDFFormDesignerHelper::getFieldWidgets(builder->getStorage(), group))
            {
                if (otherWidget == widget)
                {
                    continue;
                }

                const PDFDictionary* otherDictionary = builder->getStorage()->getDictionaryFromObject(builder->getObjectByReference(otherWidget));
                if (otherDictionary)
                {
                    PDFDictionaryBuilder otherBuilder(*otherDictionary);
                    PDFFormDesignerHelper::setEntry(otherBuilder, "AS", PDFFormDesignerHelper::createName("Off"));
                    builder->setObject(otherWidget, PDFObject::createDictionary(std::move(otherBuilder)));
                }
            }
        }
    }
    else
    {
        if (PDFFormDesignerHelper::findField(builder->getStorage(), fieldDesign.name).isValid())
        {
            fieldDesign.name = getUniqueName(builder->getStorage(), fieldDesign.name);
        }

        widget = builder->addObject(PDFObject::createDictionary(PDFDictionaryBuilder()));
        PDFFormDesignerHelper::applyFieldProperties(builder, widget, fieldDesign);
        PDFFormDesignerHelper::applyWidgetProperties(builder, widget, page, fieldDesign);

        const PDFDictionary* catalog = builder->getStorage()->getDictionaryFromObject(builder->getObjectByReference(builder->getCatalogReference()));
        PDFFormDesignerHelper::appendToArray(builder, catalog->get("AcroForm").getReference(), "Fields", widget);
    }

    PDFFormDesignerHelper::appendToArray(builder, page, "Annots", widget);
    PDFFormDesignerHelper::createAppearance(builder, widget, fieldDesign);
    return widget;
}

std::optional<PDFFormFieldDesign> PDFFormDesigner::readField(const PDFDocument* document, PDFObjectReference widget)
{
    if (!document)
    {
        return std::nullopt;
    }

    std::vector<PDFObjectReference> pages;
    const PDFCatalog* catalog = document->getCatalog();
    for (size_t i = 0; i < catalog->getPageCount(); ++i)
    {
        pages.push_back(catalog->getPage(i)->getPageReference());
    }
    return PDFFormDesignerHelper::readField(&document->getStorage(), pages, widget);
}

std::optional<PDFFormFieldDesign> PDFFormDesigner::readField(const PDFDocumentBuilder* builder, PDFObjectReference widget)
{
    return PDFFormDesignerHelper::readField(builder->getStorage(), builder->getPages(), widget);
}

bool PDFFormDesigner::updateField(PDFDocumentBuilder* builder, PDFObjectReference widget, const PDFFormFieldDesign& design)
{
    const std::vector<PDFObjectReference> pages = builder->getPages();
    std::optional<PDFFormDesignerHelper::FieldInfo> info = PDFFormDesignerHelper::getFieldInfo(builder->getStorage(), widget);
    std::optional<PDFFormFieldDesign> oldDesign = PDFFormDesignerHelper::readField(builder->getStorage(), pages, widget);
    if (!info || !oldDesign || oldDesign->type != design.type || design.rect.isEmpty())
    {
        return false;
    }

    PDFFormFieldDesign newDesign = design;
    newDesign.pageIndex = oldDesign->pageIndex;
    newDesign.name = sanitizeName(design.name);
    if (newDesign.name.isEmpty())
    {
        return false;
    }

    // A new name must not be used by another field. A radio button can be moved
    // into another group of radio buttons by the name of the group.
    bool isGroupChanged = false;
    if (newDesign.name != oldDesign->name)
    {
        // Name of the design is the partial name, fields are compared by their fully qualified names
        PDFObjectReference existing = PDFFormDesignerHelper::findField(builder->getStorage(), getSiblingFieldName(builder->getStorage(), widget, newDesign.name));
        if (existing.isValid() && existing != info->field)
        {
            const PDFDictionary* existingDictionary = builder->getStorage()->getDictionaryFromObject(builder->getObjectByReference(existing));
            const bool isRadioGroup = existingDictionary && existingDictionary->hasKey("Kids") &&
                                      PDFFormDesignerHelper::getType(builder->getStorage(), existingDictionary) == PDFFormFieldDesign::Type::RadioButton;
            if (newDesign.type != PDFFormFieldDesign::Type::RadioButton || !isRadioGroup || info->field == widget)
            {
                return false;
            }

            // Button leaves its group (an empty group is removed)
            isGroupChanged = true;
            PDFFormDesignerHelper::removeFromArray(builder, info->field, "Kids", widget);
            const PDFDictionary* oldGroup = builder->getStorage()->getDictionaryFromObject(builder->getObjectByReference(info->field));
            const PDFObject& oldKids = oldGroup ? builder->getStorage()->getObject(oldGroup->get("Kids")) : PDFObject();
            if (!oldKids.isArray() || oldKids.getArray()->getCount() == 0)
            {
                const PDFObject oldParent = oldGroup ? oldGroup->get("Parent") : PDFObject();
                if (oldParent.isReference())
                {
                    PDFFormDesignerHelper::removeFromArray(builder, oldParent.getReference(), "Kids", info->field);
                }
                else
                {
                    PDFFormDesignerHelper::removeFromFormFields(builder, info->field);
                }
                builder->setObject(info->field, PDFObject());
            }

            const PDFDictionary* widgetDictionary = builder->getStorage()->getDictionaryFromObject(builder->getObjectByReference(widget));
            PDFDictionaryBuilder widgetBuilder(*widgetDictionary);
            PDFFormDesignerHelper::setEntry(widgetBuilder, "Parent", PDFObject::createReference(existing));
            builder->setObject(widget, PDFObject::createDictionary(std::move(widgetBuilder)));
            PDFFormDesignerHelper::appendToArray(builder, existing, "Kids", widget);

            // The field properties of the target group stay, only the value can change
            info = PDFFormDesignerHelper::getFieldInfo(builder->getStorage(), widget);
            std::optional<PDFFormFieldDesign> groupDesign;
            for (PDFObjectReference groupWidget : PDFFormDesignerHelper::getFieldWidgets(builder->getStorage(), existing))
            {
                if (groupWidget != widget && (groupDesign = PDFFormDesignerHelper::readField(builder->getStorage(), pages, groupWidget)))
                {
                    break;
                }
            }
            if (!info)
            {
                return false;
            }
            if (groupDesign)
            {
                newDesign.tooltip = groupDesign->tooltip;
                newDesign.required = groupDesign->required;
                newDesign.readOnly = groupDesign->readOnly;
                newDesign.noExport = groupDesign->noExport;
                newDesign.textColor = groupDesign->textColor;
            }
        }
    }

    const PDFObjectReference page = (newDesign.pageIndex >= 0 && newDesign.pageIndex < PDFInteger(pages.size())) ? pages[newDesign.pageIndex] : PDFObjectReference();
    PDFFormDesignerHelper::applyFieldProperties(builder, info->field, newDesign, isGroupChanged ? nullptr : &*oldDesign, widget);
    PDFFormDesignerHelper::applyWidgetProperties(builder, widget, page, newDesign, &*oldDesign);

    // Other widgets of the field share the field properties - their appearance
    // streams are created again, a checked radio button unchecks the others.
    const std::vector<PDFObjectReference> widgets = PDFFormDesignerHelper::getFieldWidgets(builder->getStorage(), info->field);
    for (PDFObjectReference otherWidget : widgets)
    {
        if (otherWidget == widget)
        {
            continue;
        }

        std::optional<PDFFormFieldDesign> otherDesign = PDFFormDesignerHelper::readField(builder->getStorage(), pages, otherWidget);
        if (!otherDesign)
        {
            continue;
        }

        if (newDesign.type == PDFFormFieldDesign::Type::RadioButton && newDesign.checked && otherDesign->checked)
        {
            otherDesign->checked = false;
            const PDFDictionary* otherDictionary = builder->getStorage()->getDictionaryFromObject(builder->getObjectByReference(otherWidget));
            PDFDictionaryBuilder otherBuilder(*otherDictionary);
            PDFFormDesignerHelper::setEntry(otherBuilder, "AS", PDFFormDesignerHelper::createName("Off"));
            builder->setObject(otherWidget, PDFObject::createDictionary(std::move(otherBuilder)));
        }

        PDFFormDesignerHelper::createAppearance(builder, otherWidget, *otherDesign);
    }

    PDFFormDesignerHelper::createAppearance(builder, widget, newDesign);
    return true;
}

bool PDFFormDesigner::setWidgetRectangle(PDFDocumentBuilder* builder, PDFObjectReference widget, const QRectF& rect)
{
    std::optional<PDFFormFieldDesign> design = readField(builder, widget);
    if (!design || rect.normalized().isEmpty())
    {
        return false;
    }

    const QRectF newRect = rect.normalized();
    const bool sizeChanged = !qFuzzyCompare(newRect.width(), design->rect.width()) || !qFuzzyCompare(newRect.height(), design->rect.height());

    const PDFDictionary* dictionary = builder->getStorage()->getDictionaryFromObject(builder->getObjectByReference(widget));
    PDFDictionaryBuilder widgetBuilder(*dictionary);
    PDFFormDesignerHelper::setEntry(widgetBuilder, "Rect", PDFFormDesignerHelper::createRectangle(newRect));
    builder->setObject(widget, PDFObject::createDictionary(std::move(widgetBuilder)));

    if (sizeChanged)
    {
        design->rect = newRect;
        PDFFormDesignerHelper::createAppearance(builder, widget, *design);
    }
    return true;
}

void PDFFormDesigner::removeWidgets(PDFDocumentBuilder* builder, const std::vector<PDFObjectReference>& widgets)
{
    const std::vector<PDFObjectReference> pages = builder->getPages();
    const PDFObjectStorage* storage = builder->getStorage();

    for (PDFObjectReference widget : widgets)
    {
        std::optional<PDFFormDesignerHelper::FieldInfo> info = PDFFormDesignerHelper::getFieldInfo(storage, widget);
        if (!info)
        {
            continue;
        }

        const PDFInteger pageIndex = PDFFormDesignerHelper::findPageIndex(storage, pages, widget, info->widgetDictionary);
        if (pageIndex >= 0)
        {
            PDFFormDesignerHelper::removeFromArray(builder, pages[pageIndex], "Annots", widget);
        }

        // Remove the widget from the field tree, then the fields without children
        PDFObjectReference child = widget;
        PDFObjectReference parent = PDFObjectReference();
        std::set<PDFObjectReference> visited;
        while (child.isValid() && visited.insert(child).second)
        {
            const PDFDictionary* childDictionary = storage->getDictionaryFromObject(builder->getObjectByReference(child));
            const PDFObject parentObject = childDictionary ? childDictionary->get("Parent") : PDFObject();
            parent = parentObject.isReference() ? parentObject.getReference() : PDFObjectReference();

            if (parent.isValid())
            {
                PDFFormDesignerHelper::removeFromArray(builder, parent, "Kids", child);
            }
            else
            {
                PDFFormDesignerHelper::removeFromFormFields(builder, child);
            }
            // Removed field is not calculated
            PDFFormDesignerHelper::removeFromFormFields(builder, child, "CO");
            builder->setObject(child, PDFObject());

            if (!parent.isValid())
            {
                break;
            }

            const PDFDictionary* parentDictionary = storage->getDictionaryFromObject(builder->getObjectByReference(parent));
            const PDFObject& kids = parentDictionary ? storage->getObject(parentDictionary->get("Kids")) : PDFObject();
            if (kids.isArray() && kids.getArray()->getCount() > 0)
            {
                break;
            }
            child = parent;
        }
    }
}

PDFObjectReference PDFFormDesigner::duplicateWidget(PDFDocumentBuilder* builder, PDFObjectReference widget, const QPointF& offset)
{
    std::optional<PDFFormFieldDesign> design = readField(builder, widget);
    if (!design)
    {
        return PDFObjectReference();
    }

    design->rect.translate(offset);
    if (design->type == PDFFormFieldDesign::Type::RadioButton)
    {
        const QStringList exportValues = getRadioGroupExportValues(builder->getStorage(), getFieldName(builder->getStorage(), widget));
        QString base = design->exportValue;
        base.remove(QRegularExpression("\\d+$"));
        if (base.isEmpty())
        {
            base = QStringLiteral("Choice");
        }
        int index = 1;
        while (exportValues.contains(base + QString::number(index)))
        {
            ++index;
        }
        design->exportValue = base + QString::number(index);
        design->checked = false;
        design->name = getFieldName(builder->getStorage(), widget);
    }
    else
    {
        QString base = design->name;
        base.remove(QRegularExpression("\\d+$"));
        design->name = getUniqueName(builder->getStorage(), base.isEmpty() ? PDFFormFieldDesign::getDefaultNamePrefix(design->type) : base);
    }

    return createField(builder, *design);
}

std::vector<PDFObjectReference> PDFFormDesigner::getWidgets(const PDFDocument* document, PDFInteger pageIndex)
{
    std::vector<PDFObjectReference> widgets;
    if (!document || pageIndex < 0 || pageIndex >= PDFInteger(document->getCatalog()->getPageCount()))
    {
        return widgets;
    }

    const PDFObjectStorage* storage = &document->getStorage();
    PDFDocumentDataLoaderDecorator loader(storage);
    const PDFObjectReference page = document->getCatalog()->getPage(pageIndex)->getPageReference();
    const PDFDictionary* pageDictionary = storage->getDictionaryFromObject(storage->getObjectByReference(page));
    if (!pageDictionary)
    {
        return widgets;
    }

    for (PDFObjectReference annotation : loader.readReferenceArrayFromDictionary(pageDictionary, "Annots"))
    {
        if (PDFFormDesignerHelper::getFieldInfo(storage, annotation))
        {
            widgets.push_back(annotation);
        }
    }
    return widgets;
}

QStringList PDFFormDesigner::getFieldNames(const PDFObjectStorage* storage)
{
    QStringList names;
    PDFFormDesignerHelper::forEachTerminalField(storage, [&](PDFObjectReference, const PDFDictionary* dictionary)
    {
        names << PDFFormDesignerHelper::getFullyQualifiedName(storage, dictionary);
    });
    return names;
}

QString PDFFormDesigner::getFieldName(const PDFObjectStorage* storage, PDFObjectReference widget)
{
    std::optional<PDFFormDesignerHelper::FieldInfo> info = PDFFormDesignerHelper::getFieldInfo(storage, widget);
    return info ? PDFFormDesignerHelper::getFullyQualifiedName(storage, info->fieldDictionary) : QString();
}

QString PDFFormDesigner::getSiblingFieldName(const PDFObjectStorage* storage, PDFObjectReference widget, const QString& name)
{
    std::optional<PDFFormDesignerHelper::FieldInfo> info = PDFFormDesignerHelper::getFieldInfo(storage, widget);
    const PDFDictionary* parent = info ? storage->getDictionaryFromObject(info->fieldDictionary->get("Parent")) : nullptr;
    const QString parentName = parent ? PDFFormDesignerHelper::getFullyQualifiedName(storage, parent) : QString();
    return parentName.isEmpty() ? name : parentName + '.' + name;
}

QString PDFFormDesigner::getUniqueName(const PDFObjectStorage* storage, const QString& prefix)
{
    QStringList names;
    PDFFormDesignerHelper::forEachTerminalField(storage, [&](PDFObjectReference, const PDFDictionary* dictionary)
    {
        names << PDFFormDesignerHelper::getFullyQualifiedName(storage, dictionary);
    }, true);
    const QString base = sanitizeName(prefix);
    int index = 1;
    while (names.contains(base + QString::number(index)))
    {
        ++index;
    }
    return base + QString::number(index);
}

QString PDFFormDesigner::sanitizeName(const QString& name)
{
    QString result = name;
    result.replace('.', '_');
    result.remove(QRegularExpression("[\\x00-\\x1F]"));
    return result.simplified();
}

QStringList PDFFormDesigner::getRadioGroupExportValues(const PDFObjectStorage* storage, const QString& name)
{
    QStringList values;
    const PDFObjectReference group = PDFFormDesignerHelper::findTerminalField(storage, name);
    if (!group.isValid())
    {
        return values;
    }

    for (PDFObjectReference widget : PDFFormDesignerHelper::getFieldWidgets(storage, group))
    {
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObjectByReference(widget));
        if (dictionary)
        {
            const QByteArray state = PDFFormDesignerHelper::getOnState(storage, dictionary);
            if (!state.isEmpty())
            {
                values << QString::fromLatin1(state);
            }
        }
    }
    return values;
}

bool PDFFormDesigner::isNameUsedByOtherType(const PDFObjectStorage* storage, const QString& name, PDFFormFieldDesign::Type type, PDFObjectReference ignoredWidget)
{
    const PDFObjectReference field = PDFFormDesignerHelper::findField(storage, getSiblingFieldName(storage, ignoredWidget, sanitizeName(name)));
    if (!field.isValid())
    {
        return false;
    }

    if (ignoredWidget.isValid())
    {
        std::optional<PDFFormDesignerHelper::FieldInfo> info = PDFFormDesignerHelper::getFieldInfo(storage, ignoredWidget);
        if (info && info->field == field)
        {
            return false;
        }
    }

    if (type != PDFFormFieldDesign::Type::RadioButton)
    {
        return true;
    }

    const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObjectByReference(field));
    return !dictionary || !dictionary->hasKey("Kids") || PDFFormDesignerHelper::getType(storage, dictionary) != PDFFormFieldDesign::Type::RadioButton;
}

}   // namespace pdf
