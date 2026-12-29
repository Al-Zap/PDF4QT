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

#include "pdfform.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfpainterutils.h"
#include "pdfoptimizer.h"
#include "pdfformfieldformat.h"
#include "pdfdbgheap.h"

#include <QFont>
#include <QPainter>
#include <QTextLayout>
#include <QFontMetricsF>

#include <algorithm>
#include <limits>
#include <map>
#include <set>

namespace pdf
{

/// Drawing of the values of the text and choice fields without the form editors of the widgets
/// (batch processing, command line tool). The result corresponds to the drawing of the editors,
/// when the field is not being edited.
class PDFFormFieldValuePainter
{
public:
    PDFFormFieldValuePainter() = delete;

    static void draw(const PDFFormManager* formManager, const PDFFormField* formField, AnnotationDrawParameters& parameters);

private:
    struct Style
    {
        QFont font;
        QColor color = Qt::black;
        Qt::Alignment alignment = Qt::AlignLeft;
        bool isAutomaticFontSize = false;
    };

    static void drawText(const PDFFormFieldText* formField, PDFFormField::FieldFlags flags, QString text, Style style, QRectF rectangle, QPainter* painter);
    static void drawTextLayout(const QString& text, const Style& style, bool isMultiline, QRectF rectangle, QPainter* painter);
    static void drawComb(const QString& text, const Style& style, int cellCount, QRectF rectangle, QPainter* painter);
    static void drawListBox(const PDFDocument* document, const PDFFormFieldChoice* formField, Style style, QRectF rectangle, const PDFColorConvertor& colorConvertor, QPainter* painter);

    /// Returns the action of the widget, or of the field (it is inherited from the parent fields)
    static const PDFAction* getAction(const PDFFormField* formField, PDFObjectReference widget, PDFAnnotationAdditionalActions::Action actionType);

    static void setFontSize(Style& style, PDFReal fontSize);
};

const PDFAction* PDFFormFieldValuePainter::getAction(const PDFFormField* formField, PDFObjectReference widget, PDFAnnotationAdditionalActions::Action actionType)
{
    for (const PDFFormWidget& formWidget : formField->getWidgets())
    {
        if (formWidget.getWidget() == widget)
        {
            if (const PDFAction* action = formWidget.getAction(actionType))
            {
                return action;
            }
        }
    }

    for (const PDFFormField* field = formField; field; field = field->getParentField())
    {
        if (const PDFAction* action = field->getAction(actionType))
        {
            return action;
        }
    }

    return nullptr;
}

void PDFFormFieldValuePainter::setFontSize(Style& style, PDFReal fontSize)
{
    style.font.setPixelSize(qMax(1, qCeil(fontSize)));
}

void PDFFormFieldValuePainter::draw(const PDFFormManager* formManager, const PDFFormField* formField, AnnotationDrawParameters& parameters)
{
    const PDFDocument* document = formManager->getDocument();
    if (!document || !formField || !parameters.annotation || !parameters.painter)
    {
        return;
    }

    const PDFFormFieldText* textField = dynamic_cast<const PDFFormFieldText*>(formField);
    const PDFFormFieldChoice* choiceField = dynamic_cast<const PDFFormFieldChoice*>(formField);
    const QRectF rectangle = parameters.annotation->getRectangle().normalized();
    if ((!textField && !choiceField) || rectangle.isEmpty())
    {
        return;
    }

    QByteArray defaultAppearanceString = textField ? textField->getDefaultAppearance() : choiceField->getDefaultAppearance();
    if (defaultAppearanceString.isEmpty())
    {
        defaultAppearanceString = formManager->getForm()->getDefaultAppearance().value_or(QByteArray());
    }
    const PDFAnnotationDefaultAppearance defaultAppearance = PDFAnnotationDefaultAppearance::parse(defaultAppearanceString);

    Style style;
    style.font = QFont(QString::fromLatin1(defaultAppearance.getFontName()));
    style.font.setHintingPreference(QFont::PreferNoHinting);
    style.font.setStyleStrategy(QFont::ForceOutline);
    style.isAutomaticFontSize = qFuzzyIsNull(defaultAppearance.getFontSize());
    style.alignment = formManager->getForm()->getDefaultAlignment();
    setFontSize(style, style.isAutomaticFontSize ? (rectangle.height() - 4.0) * 0.7 : defaultAppearance.getFontSize());

    if (textField && (textField->getAlignment() & Qt::AlignHorizontal_Mask))
    {
        style.alignment = textField->getAlignment();
    }
    else if (choiceField)
    {
        style.alignment = choiceField->getEffectiveAlignment(style.alignment);
    }

    if (defaultAppearance.getFontColor().isValid())
    {
        style.color = defaultAppearance.getFontColor();
    }

    PDFDocumentDataLoaderDecorator loader(document);
    PDFPainterStateGuard guard(parameters.painter);
    parameters.boundingRectangle = rectangle;
    parameters.painter->setClipRect(rectangle, Qt::IntersectClip);

    // Origin is the upper left corner of the field, y axis goes down
    parameters.painter->translate(rectangle.left(), rectangle.bottom());
    parameters.painter->scale(1.0, -1.0);
    const QRectF fieldRectangle(0.0, 0.0, rectangle.width(), rectangle.height());

    if (choiceField && choiceField->isListBox())
    {
        if (style.isAutomaticFontSize)
        {
            setFontSize(style, qMax<PDFReal>(rectangle.height() / qMax<size_t>(choiceField->getOptions().size(), 1), 12.0));
        }

        style.color = parameters.colorConvertor.convert(style.color, false, true);
        drawListBox(document, choiceField, style, fieldRectangle, parameters.colorConvertor, parameters.painter);
        return;
    }

    QString text = loader.readTextString(formField->getValue(), QString());
    if (choiceField)
    {
        // Value of the field is the export value of the option
        const PDFFormFieldChoice::Options& options = choiceField->getOptions();
        auto it = std::find_if(options.cbegin(), options.cend(), [&text](const PDFFormFieldChoice::Option& option) { return option.exportString == text; });
        if (it != options.cend() && !it->userString.isEmpty())
        {
            text = it->userString;
        }
    }
    else
    {
        const PDFObjectReference widget = parameters.annotation->getSelfReference();
        const PDFFormFieldFormat format = PDFFormFieldFormat::parse(getAction(formField, widget, PDFAnnotationAdditionalActions::FormFieldFormatted));
        if (format.isFormat())
        {
            PDFFormFieldFormat::FormattedText formattedText = format.format(text);
            text = formattedText.text;

            if (formattedText.textColor.isValid())
            {
                style.color = formattedText.textColor;
            }
        }
        else
        {
            text = PDFFormFieldFormat::parse(getAction(formField, widget, PDFAnnotationAdditionalActions::FormFieldModified)).getEditText(text);
        }
    }

    style.color = parameters.colorConvertor.convert(style.color, false, true);
    drawText(textField, formManager->getEffectiveFieldFlags(formField), text, style, fieldRectangle, parameters.painter);
}

void PDFFormFieldValuePainter::drawText(const PDFFormFieldText* formField, PDFFormField::FieldFlags flags, QString text, Style style, QRectF rectangle, QPainter* painter)
{
    const bool isPassword = formField && flags.testFlag(PDFFormField::Password);
    const bool isMultiline = formField && flags.testFlag(PDFFormField::Multiline);
    const PDFInteger maximalLength = formField ? formField->getTextMaximalLength() : 0;
    const bool isComb = formField && maximalLength > 0 && flags.testFlag(PDFFormField::Comb) && !isMultiline && !isPassword && !flags.testFlag(PDFFormField::FileSelect);

    text.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    text.replace(QChar('\r'), QChar('\n'));
    text.replace(QChar('\n'), isMultiline ? QChar(QChar::LineSeparator) : QChar(' '));

    if (isPassword)
    {
        text = QString(text.size(), QChar('*'));
    }

    if (isComb)
    {
        drawComb(text, style, int(qMin<PDFInteger>(maximalLength, 10000)), rectangle, painter);
        return;
    }

    if (style.isAutomaticFontSize)
    {
        if (isMultiline)
        {
            setFontSize(style, qMin(style.font.pixelSize(), 12));
        }
        else
        {
            // Text of a single line is shrunk to the width of the field
            const PDFReal textWidth = QFontMetricsF(style.font).horizontalAdvance(text);
            if (textWidth > rectangle.width())
            {
                style.font.setPixelSize(qMax(1, qFloor(style.font.pixelSize() * rectangle.width() / textWidth)));
            }
        }
    }

    drawTextLayout(text, style, isMultiline, rectangle, painter);
}

void PDFFormFieldValuePainter::drawTextLayout(const QString& text, const Style& style, bool isMultiline, QRectF rectangle, QPainter* painter)
{
    QTextOption option(style.alignment);
    option.setWrapMode(isMultiline ? QTextOption::WrapAtWordBoundaryOrAnywhere : QTextOption::NoWrap);
    option.setUseDesignMetrics(true);

    QTextLayout layout(text, style.font);
    layout.setTextOption(option);
    layout.beginLayout();

    PDFReal position = 0.0;
    for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine())
    {
        position += line.leading();
        line.setLineWidth(rectangle.width());
        line.setPosition(QPointF(0.0, position));
        position += line.height();
    }
    layout.endLayout();

    // Single line is centered vertically
    const PDFReal offset = isMultiline ? 0.0 : (rectangle.height() - position) * 0.5;
    painter->setPen(style.color);
    layout.draw(painter, QPointF(0.0, offset));
}

void PDFFormFieldValuePainter::drawComb(const QString& text, const Style& style, int cellCount, QRectF rectangle, QPainter* painter)
{
    // Characters of the text (a character can consist of more code units)
    QTextLayout layout(text, style.font);
    QStringList characters;
    for (int position = 0; position < text.size() && characters.size() < cellCount;)
    {
        const int nextPosition = layout.nextCursorPosition(position, QTextLayout::SkipCharacters);
        if (nextPosition <= position)
        {
            break;
        }
        characters << text.mid(position, nextPosition - position);
        position = nextPosition;
    }

    const int emptyCellCount = cellCount - int(characters.size());
    int cellOffset = 0;
    if (style.alignment.testFlag(Qt::AlignRight))
    {
        cellOffset = emptyCellCount;
    }
    else if (style.alignment.testFlag(Qt::AlignHCenter))
    {
        cellOffset = emptyCellCount / 2;
    }

    const PDFReal cellWidth = rectangle.width() / cellCount;
    QRectF cellRectangle(cellWidth * cellOffset, 0.0, cellWidth, rectangle.height());
    painter->setFont(style.font);
    painter->setPen(style.color);
    for (const QString& character : std::as_const(characters))
    {
        painter->drawText(cellRectangle, Qt::AlignCenter, character);
        cellRectangle.translate(cellWidth, 0.0);
    }
}

void PDFFormFieldValuePainter::drawListBox(const PDFDocument* document, const PDFFormFieldChoice* formField, Style style, QRectF rectangle, const PDFColorConvertor& colorConvertor, QPainter* painter)
{
    PDFDocumentDataLoaderDecorator loader(document);
    const PDFFormFieldChoice::Options& options = formField->getOptions();
    const std::vector<PDFInteger> selectedIndices = loader.readIntegerArray(formField->getSelection());

    QStringList selectedValues;
    const PDFObject& value = document->getObject(formField->getValue());
    if (value.isArray())
    {
        selectedValues = loader.readTextStringList(value);
    }
    else if (value.isString())
    {
        selectedValues << loader.readTextString(value, QString());
    }

    const QColor highlightColor = colorConvertor.convert(QColor(153, 193, 218), false, false);
    const PDFReal lineSpacing = qMax<PDFReal>(QFontMetricsF(style.font).lineSpacing(), 1.0);
    painter->setFont(style.font);
    painter->setPen(style.color);

    QRectF lineRectangle(0.0, 0.0, rectangle.width(), lineSpacing);
    for (size_t i = size_t(qMax<PDFInteger>(formField->getTopIndex(), 0)); i < options.size() && lineRectangle.top() < rectangle.height(); ++i)
    {
        const PDFFormFieldChoice::Option& option = options[i];
        const bool isSelected = selectedIndices.empty() ? selectedValues.contains(option.exportString) || selectedValues.contains(option.userString)
                                                        : std::find(selectedIndices.cbegin(), selectedIndices.cend(), PDFInteger(i)) != selectedIndices.cend();
        if (isSelected)
        {
            painter->fillRect(lineRectangle, highlightColor);
        }

        painter->drawText(lineRectangle, style.alignment | Qt::TextSingleLine, option.userString);
        lineRectangle.translate(0.0, lineSpacing);
    }
}

PDFForm PDFForm::parse(const PDFDocument* document, PDFObject object)
{
    PDFForm form;

    if (const PDFDictionary* formDictionary = document->getDictionaryFromObject(object))
    {
        PDFDocumentDataLoaderDecorator loader(document);

        std::vector<PDFObjectReference> fieldRoots = loader.readReferenceArrayFromDictionary(formDictionary, "Fields");
        form.m_formFields.reserve(fieldRoots.size());
        for (const PDFObjectReference& fieldRootReference : fieldRoots)
        {
            form.m_formFields.emplace_back(PDFFormField::parse(&document->getStorage(), fieldRootReference, nullptr));
        }

        form.m_formType = FormType::AcroForm;
        form.m_needAppearances = loader.readBooleanFromDictionary(formDictionary, "NeedAppearances", false);
        form.m_signatureFlags = static_cast<SignatureFlags>(static_cast<int32_t>(loader.readIntegerFromDictionary(formDictionary, "SigFlags", 0)));
        form.m_calculationOrder = loader.readReferenceArrayFromDictionary(formDictionary, "CO");
        form.m_resources = formDictionary->get("DR");
        form.m_defaultAppearance = loader.readOptionalStringFromDictionary(formDictionary, "DA");
        form.m_quadding = loader.readOptionalIntegerFromDictionary(formDictionary, "Q");
        form.m_xfa = formDictionary->get("XFA");

        if (!form.m_xfa.isNull())
        {
            // Jakub Melka: handle XFA form
            form.m_formType = FormType::XFAForm;
        }

        // As post-processing, delete all form fields, which are nullptr (are incorrectly defined)
        form.m_formFields.erase(std::remove_if(form.m_formFields.begin(), form.m_formFields.end(), [](const auto& field){ return !field; }), form.m_formFields.end());
        form.updateWidgetToFormFieldMapping();

        // If we have form, then we must also look for 'rogue' form fields, which are
        // incorrectly not in the 'Fields' entry of this form. We do this by iterating
        // all pages, and their annotations and try to find these 'rogue' fields.
        bool rogueFieldFound = false;
        const size_t pageCount = document->getCatalog()->getPageCount();
        for (size_t i = 0; i < pageCount; ++i)
        {
            const PDFPage* page = document->getCatalog()->getPage(i);
            for (PDFObjectReference annotationReference : page->getAnnotations())
            {
                const PDFDictionary* annotationDictionary = document->getDictionaryFromObject(document->getObjectByReference(annotationReference));

                if (!annotationDictionary)
                {
                    // Annotation is missing in the document
                    continue;
                }

                if (form.m_widgetToFormField.count(annotationReference))
                {
                    // This widget/form field is already present
                    continue;
                }

                if (loader.readNameFromDictionary(annotationDictionary, "Subtype") == "Widget" &&
                    !annotationDictionary->hasKey("Kids"))
                {
                    rogueFieldFound = true;
                    form.m_formFields.emplace_back(PDFFormField::parse(&document->getStorage(), annotationReference, nullptr));
                }
            }
        }

        // As post-processing, delete all form fields, which are nullptr (are incorrectly defined)
        form.m_formFields.erase(std::remove_if(form.m_formFields.begin(), form.m_formFields.end(), [](const auto& field){ return !field; }), form.m_formFields.end());

        if (rogueFieldFound)
        {
            form.updateWidgetToFormFieldMapping();
        }
    }

    return form;
}

void PDFForm::updateWidgetToFormFieldMapping()
{
    m_widgetToFormField.clear();

    if (isAcroForm() || isXFAForm())
    {
        for (const PDFFormFieldPointer& formFieldPtr : getFormFields())
        {
            formFieldPtr->fillWidgetToFormFieldMapping(m_widgetToFormField);
        }
    }
}

Qt::Alignment PDFForm::getDefaultAlignment() const
{
    Qt::Alignment alignment = Qt::AlignVCenter;

    switch (getQuadding().value_or(0))
    {
        default:
        case 0:
            alignment |= Qt::AlignLeft;
            break;

        case 1:
            alignment |= Qt::AlignHCenter;
            break;

        case 2:
            alignment |= Qt::AlignRight;
            break;
    }

    return alignment;
}

const PDFFormField* PDFForm::getFormFieldForWidget(PDFObjectReference widget) const
{
    auto it = m_widgetToFormField.find(widget);
    if (it != m_widgetToFormField.cend())
    {
        return it->second;
    }

    return nullptr;
}

PDFFormField* PDFForm::getFormFieldForWidget(PDFObjectReference widget)
{
    auto it = m_widgetToFormField.find(widget);
    if (it != m_widgetToFormField.cend())
    {
        return it->second;
    }

    return nullptr;
}

void PDFForm::apply(const std::function<void (const PDFFormField*)>& functor) const
{
    for (const PDFFormFieldPointer& childField : getFormFields())
    {
        childField->apply(functor);
    }
}

void PDFFormField::fillWidgetToFormFieldMapping(PDFWidgetToFormFieldMapping& mapping)
{
    for (const auto& childField : m_childFields)
    {
        childField->fillWidgetToFormFieldMapping(mapping);
    }

    for (const PDFFormWidget& formWidget : m_widgets)
    {
        mapping[formWidget.getWidget()] = formWidget.getParent();
    }
}

void PDFFormField::reloadValue(const PDFObjectStorage* storage, PDFObject parentValue)
{
    Q_ASSERT(storage);

    if (const PDFDictionary* fieldDictionary = storage->getDictionaryFromObject(storage->getObjectByReference(getSelfReference())))
    {
        m_value = fieldDictionary->hasKey("V") ? fieldDictionary->get("V") : parentValue;
    }

    for (const PDFFormFieldPointer& childField : m_childFields)
    {
        childField->reloadValue(storage, m_value);
    }
}

void PDFFormField::apply(const std::function<void (const PDFFormField*)>& functor) const
{
    functor(this);

    for (const PDFFormFieldPointer& childField : m_childFields)
    {
        childField->apply(functor);
    }
}

void PDFFormField::modify(const std::function<void (PDFFormField*)>& functor)
{
    functor(this);

    for (const PDFFormFieldPointer& childField : m_childFields)
    {
        childField->modify(functor);
    }
}

PDFFormFieldPointer PDFFormField::parse(const PDFObjectStorage* storage, PDFObjectReference reference, PDFFormField* parentField)
{
    std::set<PDFObjectReference> parsedFields;
    return parseImpl(storage, reference, parentField, parsedFields, 0);
}

PDFFormFieldPointer PDFFormField::parseImpl(const PDFObjectStorage* storage, PDFObjectReference reference, PDFFormField* parentField, std::set<PDFObjectReference>& parsedFields, size_t depth)
{
    PDFFormFieldPointer result;
    parsedFields.insert(reference);

    if (const PDFDictionary* fieldDictionary = storage->getDictionaryFromObject(storage->getObjectByReference(reference)))
    {
        PDFFormField* formField = nullptr;
        PDFFormFieldButton* formFieldButton = nullptr;
        PDFFormFieldText* formFieldText = nullptr;
        PDFFormFieldChoice* formFieldChoice = nullptr;
        PDFFormFieldSignature* formFieldSignature = nullptr;

        constexpr const std::array<std::pair<const char*, FieldType>, 4> fieldTypes = {
            std::pair<const char*, FieldType>{ "Btn", FieldType::Button },
            std::pair<const char*, FieldType>{ "Tx", FieldType::Text },
            std::pair<const char*, FieldType>{ "Ch", FieldType::Choice },
            std::pair<const char*, FieldType>{ "Sig", FieldType::Signature }
        };

        PDFDocumentDataLoaderDecorator loader(storage);
        FieldType formFieldType = parentField ? parentField->getFieldType() : FieldType::Invalid;
        if (fieldDictionary->hasKey("FT"))
        {
            formFieldType = loader.readEnumByName(fieldDictionary->get("FT"), fieldTypes.begin(), fieldTypes.end(), FieldType::Invalid);
        }

        switch (formFieldType)
        {
            case FieldType::Invalid:
                formField = new PDFFormField();
                break;

            case FieldType::Button:
                formFieldButton = new PDFFormFieldButton();
                formField = formFieldButton;
                break;

            case FieldType::Text:
                formFieldText = new PDFFormFieldText();
                formField = formFieldText;
                break;

            case FieldType::Choice:
                formFieldChoice = new PDFFormFieldChoice();
                formField = formFieldChoice;
                break;

            case FieldType::Signature:
                formFieldSignature = new PDFFormFieldSignature();
                formField = formFieldSignature;
                break;

            default:
                Q_ASSERT(false);
                break;
        }
        result.reset(formField);

        PDFObject parentV = parentField ? parentField->getValue() : PDFObject();
        PDFObject parentDV = parentField ? parentField->getDefaultValue() : PDFObject();
        FieldFlags parentFlags = parentField ? parentField->getFlags() : None;

        formField->m_selfReference = reference;
        formField->m_fieldType = formFieldType;
        formField->m_parentField = parentField;
        formField->m_fieldNames[Partial] = loader.readTextStringFromDictionary(fieldDictionary, "T", QString());
        formField->m_fieldNames[UserCaption] = loader.readTextStringFromDictionary(fieldDictionary, "TU", QString());
        formField->m_fieldNames[Export] = loader.readTextStringFromDictionary(fieldDictionary, "TM", QString());
        formField->m_fieldFlags = fieldDictionary->hasKey("Ff") ? static_cast<FieldFlags>(static_cast<int32_t>(loader.readIntegerFromDictionary(fieldDictionary, "Ff", 0))) : parentFlags;
        formField->m_value = fieldDictionary->hasKey("V") ? fieldDictionary->get("V") : parentV;
        formField->m_defaultValue = fieldDictionary->hasKey("DV") ? fieldDictionary->get("DV") : parentDV;
        formField->m_additionalActions = PDFAnnotationAdditionalActions::parse(storage, fieldDictionary->get("AA"), fieldDictionary->get("A"));

        // Generate fully qualified name. If partial name is empty, then fully qualified name
        // is generated from parent fully qualified name (i.e. it is same as parent's name).
        // This is according the PDF specification 1.7.
        QStringList names;
        if (parentField)
        {
            names << parentField->getName(FullyQualified);
        }
        names << formField->m_fieldNames[Partial];
        names.removeAll(QString());

        formField->m_fieldNames[FullyQualified] = names.join(".");

        if (formFieldButton)
        {
            formFieldButton->m_options = loader.readTextStringList(fieldDictionary->get("Opt"));
        }

        if (formFieldText)
        {
            PDFInteger maxLengthDefault = 0;
            QByteArray defaultAppearance;
            Qt::Alignment alignment = Qt::Alignment();

            if (PDFFormFieldText* parentTextField = dynamic_cast<PDFFormFieldText*>(parentField))
            {
                maxLengthDefault = parentTextField->getTextMaximalLength();
                defaultAppearance = parentTextField->getDefaultAppearance();
                alignment = parentTextField->getAlignment();
            }

            if (fieldDictionary->hasKey("DA"))
            {
                defaultAppearance = loader.readStringFromDictionary(fieldDictionary, "DA");
            }
            if (fieldDictionary->hasKey("Q"))
            {
                const PDFInteger quadding = loader.readIntegerFromDictionary(fieldDictionary, "Q", -1);
                switch (quadding)
                {
                    case 0:
                        alignment = Qt::AlignLeft;
                        break;

                    case 1:
                        alignment = Qt::AlignHCenter;
                        break;

                    case 2:
                        alignment = Qt::AlignRight;
                        break;

                    default:
                        break;
                }
            }
            alignment |= Qt::AlignVCenter;

            formFieldText->m_maxLength = loader.readIntegerFromDictionary(fieldDictionary, "MaxLen", maxLengthDefault);
            formFieldText->m_defaultAppearance = defaultAppearance;
            formFieldText->m_alignment = alignment;
            formFieldText->m_defaultStyle = loader.readTextStringFromDictionary(fieldDictionary, "DS", QString());
            formFieldText->m_richTextValue = loader.readTextStringFromDictionary(fieldDictionary, "RV", QString());
        }

        if (formFieldChoice)
        {
            // Parse options - it is array of options values. Option value can be either a single text
            // string, or array of two values - export value and text to be displayed.
            PDFObject options = storage->getObject(fieldDictionary->get("Opt"));
            if (options.isArray())
            {
                const PDFArray* optionsArray = options.getArray();
                formFieldChoice->m_options.reserve(optionsArray->getCount());
                for (size_t i = 0; i < optionsArray->getCount(); ++i)
                {
                    PDFFormFieldChoice::Option option;

                    PDFObject optionItemObject = storage->getObject(optionsArray->getItem(i));
                    if (optionItemObject.isArray())
                    {
                        QStringList stringList = loader.readTextStringList(optionItemObject);
                        if (stringList.size() == 2)
                        {
                            option.exportString = stringList[0];
                            option.userString = stringList[1];
                        }
                    }
                    else
                    {
                        option.userString = loader.readTextString(optionItemObject, QString());
                        option.exportString = option.userString;
                    }

                    formFieldChoice->m_options.emplace_back(qMove(option));
                }
            }

            // Jakub Melka: a widget annotation, which is a kid of the choice field, is parsed as
            // a child field (it has the Parent entry). It has no options of its own, they are
            // defined by the field, so the options are taken from the parent field.
            if (!fieldDictionary->hasKey("Opt"))
            {
                if (const PDFFormFieldChoice* parentChoiceField = dynamic_cast<const PDFFormFieldChoice*>(parentField))
                {
                    formFieldChoice->m_options = parentChoiceField->getOptions();
                }
            }

            formFieldChoice->m_topIndex = loader.readIntegerFromDictionary(fieldDictionary, "TI", 0);
            formFieldChoice->m_selection = fieldDictionary->get("I");

            // Alignment is inherited from the parent field, as in the text field
            if (const PDFFormFieldChoice* parentChoiceField = dynamic_cast<const PDFFormFieldChoice*>(parentField))
            {
                formFieldChoice->m_alignment = parentChoiceField->m_alignment;
            }
            switch (loader.readIntegerFromDictionary(fieldDictionary, "Q", -1))
            {
                case 0:
                    formFieldChoice->m_alignment = Qt::AlignLeft;
                    break;

                case 1:
                    formFieldChoice->m_alignment = Qt::AlignHCenter;
                    break;

                case 2:
                    formFieldChoice->m_alignment = Qt::AlignRight;
                    break;

                default:
                    break;
            }

            // Default appearance is inherited from the parent field, as in the text field
            if (const PDFFormFieldChoice* parentChoiceField = dynamic_cast<const PDFFormFieldChoice*>(parentField))
            {
                formFieldChoice->m_defaultAppearance = parentChoiceField->getDefaultAppearance();
            }
            if (fieldDictionary->hasKey("DA"))
            {
                formFieldChoice->m_defaultAppearance = loader.readStringFromDictionary(fieldDictionary, "DA");
            }
        }

        if (formFieldSignature)
        {
            formFieldSignature->m_signature = PDFSignature::parse(storage, fieldDictionary->get("V"));
        }

        // Jakub Melka: kids are parsed as the last ones, because they inherit the attributes
        // of this field (for example the default appearance), which must be already loaded.
        std::vector<PDFObjectReference> kids = loader.readReferenceArrayFromDictionary(fieldDictionary, "Kids");
        if (kids.empty())
        {
            // This means, that field's dictionary is merged with annotation's dictionary,
            // so, we will add pointer to self to the form widgets. But we must test, if we
            // really have merged annotation's dictionary - we test it by checking for 'Subtype'
            // presence.
            if (loader.readNameFromDictionary(fieldDictionary, "Subtype") == "Widget")
            {
                formField->m_widgets.emplace_back(PDFFormWidget::parse(storage, reference, formField));
            }
        }
        else
        {
            // Otherwise we must scan all references, and determine, if kid is another form field,
            // or it is a widget annotation. Widget annotations has required field 'Subtype', which
            // has value 'Widget', form field has required field 'Parent' (for non-root fields).

            for (const PDFObjectReference& kid : kids)
            {
                if (const PDFDictionary* childDictionary = storage->getDictionaryFromObject(storage->getObjectByReference(kid)))
                {
                    const bool isWidget = loader.readNameFromDictionary(childDictionary, "Subtype") == "Widget";
                    const bool isField = loader.readReferenceFromDictionary(childDictionary, "Parent").isValid();

                    if (isField)
                    {
                        // This is form field (potentially merged with widget)
                        if (depth < MAXIMAL_DEPTH && !parsedFields.count(kid))
                        {
                            formField->m_childFields.emplace_back(parseImpl(storage, kid, formField, parsedFields, depth + 1));
                        }
                    }
                    else if (isWidget)
                    {
                        // This is pure widget (with no form field)
                        formField->m_widgets.emplace_back(PDFFormWidget::parse(storage, kid, formField));
                    }
                }
            }
        }
    }

    return result;
}

bool PDFFormField::setValue(const SetValueParameters& parameters)
{
    Q_UNUSED(parameters);

    // Default behaviour: return false, value cannot be set
    return false;
}

void PDFFormField::resetValue(const ResetValueParameters& parameters)
{
    Q_UNUSED(parameters);

    // Default behaviour: do nothing
}

PDFFormWidget::PDFFormWidget(PDFObjectReference page, PDFObjectReference widget, PDFFormField* parentField, PDFAnnotationAdditionalActions actions) :
    m_page(page),
    m_widget(widget),
    m_parentField(parentField),
    m_actions(qMove(actions))
{

}

PDFFormWidget PDFFormWidget::parse(const PDFObjectStorage* storage, PDFObjectReference reference, PDFFormField* parentField)
{
    PDFObjectReference pageReference;
    PDFAnnotationAdditionalActions actions;
    if (const PDFDictionary* annotationDictionary = storage->getDictionaryFromObject(storage->getObjectByReference(reference)))
    {
        PDFDocumentDataLoaderDecorator loader(storage);
        pageReference = loader.readReferenceFromDictionary(annotationDictionary, "P");
        actions = PDFAnnotationAdditionalActions::parse(storage, annotationDictionary->get("AA"), annotationDictionary->get("A"));
    }

    return PDFFormWidget(pageReference, reference, parentField, qMove(actions));
}

PDFFormFieldButton::ButtonType PDFFormFieldButton::getButtonType() const
{
    if (m_fieldFlags.testFlag(PushButton))
    {
        return ButtonType::PushButton;
    }
    else if (m_fieldFlags.testFlag(Radio))
    {
        return ButtonType::RadioButton;
    }

    return ButtonType::CheckBox;
}

QByteArray PDFFormFieldButton::getOnAppearanceState(const PDFFormManager* formManager, const PDFFormWidget* widget)
{
    Q_ASSERT(formManager);
    Q_ASSERT(widget);

    const PDFDocument* document = formManager->getDocument();
    Q_ASSERT(document);

    if (const PDFDictionary* dictionary = document->getDictionaryFromObject(document->getObjectByReference(widget->getWidget())))
    {
        PDFAppeareanceStreams streams = PDFAppeareanceStreams::parse(&document->getStorage(), dictionary->get("AP"));
        QByteArrayList states = streams.getAppearanceStates(PDFAppeareanceStreams::Appearance::Normal);

        for (const QByteArray& state : states)
        {
            if (!state.isEmpty() && state != "Off")
            {
                return state;
            }
        }
    }

    // Jakub Melka: check box doesn't have to have an appearance stream of the checked
    // state, so the name of this state can't be found in the appearance dictionary.
    // Such check box is checked by its value (if it is checked), otherwise by the name
    // 'Yes', which is the name of the checked state defined by the PDF specification.
    // Radio buttons are distinguished only by these names, so they have no default.
    const PDFFormFieldButton* button = dynamic_cast<const PDFFormFieldButton*>(widget->getParent());
    if (button && button->getButtonType() == ButtonType::CheckBox)
    {
        PDFDocumentDataLoaderDecorator loader(document);
        for (const PDFObject& value : { button->getValue(), button->getDefaultValue() })
        {
            QByteArray state = loader.readName(value);
            if (!state.isEmpty() && state != "Off")
            {
                return state;
            }
        }

        return "Yes";
    }

    return QByteArray();
}

bool PDFFormFieldButton::hasNormalAppearance(const PDFFormManager* formManager, const PDFFormWidget* widget, const QByteArray& state)
{
    const PDFDocument* document = formManager->getDocument();
    if (const PDFDictionary* dictionary = document->getDictionaryFromObject(document->getObjectByReference(widget->getWidget())))
    {
        PDFAppeareanceStreams streams = PDFAppeareanceStreams::parse(&document->getStorage(), dictionary->get("AP"));
        return streams.getAppearanceStates(PDFAppeareanceStreams::Appearance::Normal).contains(state);
    }

    return false;
}

QByteArray PDFFormFieldButton::getOffAppearanceState(const PDFFormManager* formManager, const PDFFormWidget* widget)
{
    Q_UNUSED(formManager);
    Q_UNUSED(widget);

    // 'Off' value is specified by PDF 1.7 specification. It has always value 'Off'.
    // 'On' values can have different appearance states.
    return "Off";
}

bool PDFFormFieldButton::setValue(const SetValueParameters& parameters)
{
    // Do not allow to set value to push buttons
    if (getFlags().testFlag(PushButton))
    {
        return false;
    }

    // If form field is readonly, and scope is user (form field is changed by user,
    // not by calculated value), then we must not allow value change.
    const bool isReadOnly = parameters.formManager ? parameters.formManager->isReadOnly(this) : getFlags().testFlag(ReadOnly);
    if (isReadOnly && parameters.scope == SetValueParameters::Scope::User)
    {
        return false;
    }

    Q_ASSERT(parameters.formManager);
    Q_ASSERT(parameters.modifier);
    Q_ASSERT(parameters.value.isName());

    PDFDocumentBuilder* builder = parameters.modifier->getBuilder();
    QByteArray state = parameters.value.getString();
    parameters.modifier->markFormFieldChanged();
    builder->setFormFieldValue(getSelfReference(), parameters.value);

    // Change widget appearance states
    const bool isRadio = getFlags().testFlag(Radio);
    const bool isRadioInUnison = getFlags().testFlag(RadiosInUnison);
    const bool isSameValueForAllWidgets = !isRadio || isRadioInUnison;
    const bool isAllowedToCheckAllOff = !getFlags().testFlag(NoToggleToOff);
    bool hasWidgets = !m_widgets.empty();
    bool isAnyWidgetToggledOn = false;

    for (const PDFFormWidget& formWidget : getWidgets())
    {
        QByteArray onState = PDFFormFieldButton::getOnAppearanceState(parameters.formManager, &formWidget);

        // Jakub Melka: check box without the appearance stream of the checked state would be
        // displayed as unchecked. The name of its checked state can be also known only from
        // the value of the field, so it would be lost, when the check box is being unchecked.
        // The missing appearance streams of the unchecked state and of the checked state are
        // created (so the name is stored in the appearance dictionary), existing ones are kept.
        if (!isRadio && !hasNormalAppearance(parameters.formManager, &formWidget, onState))
        {
            builder->setAnnotationAppearanceState(formWidget.getWidget(), onState);
            builder->updateAnnotationAppearanceStreams(formWidget.getWidget(), true);
        }

        // We set appearance to 'On' if following two conditions both hold:
        //  1) State equals to widget's "On" state
        //  2) Either we are setting value to invoking widget, or setting of same
        //     value to other widgets is allowed (it is a checkbox, or radio in unison)
        if (state == onState && (isSameValueForAllWidgets || formWidget.getWidget() == parameters.invokingWidget))
        {
            isAnyWidgetToggledOn = true;
            builder->setAnnotationAppearanceState(formWidget.getWidget(), onState);
        }
        else
        {
            QByteArray offState = PDFFormFieldButton::getOffAppearanceState(parameters.formManager, &formWidget);
            builder->setAnnotationAppearanceState(formWidget.getWidget(), offState);
        }
        parameters.modifier->markAnnotationsChanged();
    }

    // We must check, if correct value has been set. If form field has no widgets,
    // but has same qualified name, then no check is performed (just form field value is set
    // to same value in all form fields with same qualified name, according to the PDF specification.
    if (hasWidgets && !isAnyWidgetToggledOn && !isAllowedToCheckAllOff)
    {
        return false;
    }

    return true;
}

void PDFFormFieldButton::resetValue(const ResetValueParameters& parameters)
{
    // Do not allow to reset value of push buttons
    if (getFlags().testFlag(PushButton))
    {
        return;
    }

    Q_ASSERT(parameters.modifier);
    Q_ASSERT(parameters.formManager);

    PDFObject defaultValue = getDefaultValue();
    PDFDocumentBuilder* builder = parameters.modifier->getBuilder();
    parameters.modifier->markFormFieldChanged();
    builder->setFormFieldValue(getSelfReference(), defaultValue);

    PDFDocumentDataLoaderDecorator loader(parameters.formManager->getDocument());
    const QByteArray defaultState = loader.readName(defaultValue);

    for (const PDFFormWidget& formWidget : getWidgets())
    {
        QByteArray onState = PDFFormFieldButton::getOnAppearanceState(parameters.formManager, &formWidget);
        if (defaultState == onState)
        {
            builder->setAnnotationAppearanceState(formWidget.getWidget(), onState);
        }
        else
        {
            QByteArray offState = PDFFormFieldButton::getOffAppearanceState(parameters.formManager, &formWidget);
            builder->setAnnotationAppearanceState(formWidget.getWidget(), offState);
        }
        parameters.modifier->markAnnotationsChanged();
    }
}

PDFFormManager::PDFFormManager(QObject* parent) :
    BaseClass(parent),
    m_document(nullptr),
    m_flags(getDefaultApperanceFlags()),
    m_isCommitDisabled(false)
{

}

PDFFormManager::~PDFFormManager()
{

}

const PDFDocument* PDFFormManager::getDocument() const
{
    return m_document;
}

void PDFFormManager::setDocument(const PDFModifiedDocument& document)
{
    if (m_document != document)
    {
        PDFTemporaryValueChange change(&m_isCommitDisabled, true);
        m_document = document;

        if (document.hasReset())
        {
            if (m_document)
            {
                m_form = PDFForm::parse(m_document, m_document->getCatalog()->getFormObject());
            }
            else
            {
                // Clean the form
                m_form = PDFForm();
            }

            onDocumentReset();
        }
        else if (document.hasFlag(PDFModifiedDocument::FormField))
        {
            // Just update field values
            updateFieldValues();
        }

        m_xfaEngine.setDocument(document, &m_form);
    }
}

PDFFormManager::FormAppearanceFlags PDFFormManager::getAppearanceFlags() const
{
    return m_flags;
}

void PDFFormManager::setAppearanceFlags(FormAppearanceFlags flags)
{
    if (m_flags != flags)
    {
        m_flags = flags;
        onAppearanceFlagsChanged();
    }
}

bool PDFFormManager::isUnlockedCalculatedField(const PDFFormField* formField) const
{
    if (!formField ||
        !formField->getFlags().testFlag(PDFFormField::ReadOnly) ||
        formField->getFieldType() == PDFFormField::FieldType::Signature ||
        m_form.getSignatureFlags().testFlag(PDFForm::SignatureExists))
    {
        return false;
    }

    // JavaScript is not executed, so value of the calculated field is never
    // computed, and user must be allowed to enter the value manually.
    for (const PDFFormField* field = formField; field; field = field->getParentField())
    {
        if (field->getAction(PDFAnnotationAdditionalActions::FormFieldCalculated))
        {
            return true;
        }
    }

    const PDFFormWidgets& widgets = formField->getWidgets();
    return std::any_of(widgets.cbegin(), widgets.cend(), [](const PDFFormWidget& widget) { return widget.getAction(PDFAnnotationAdditionalActions::FormFieldCalculated) != nullptr; });
}

bool PDFFormManager::hasUnlockedCalculatedFields() const
{
    if (!m_document)
    {
        return false;
    }

    auto isWidgetVisible = [this](const PDFFormWidget& widget)
    {
        PDFDocumentDataLoaderDecorator loader(m_document);
        const PDFDictionary* dictionary = m_document->getDictionaryFromObject(m_document->getObjectByReference(widget.getWidget()));
        const PDFAnnotation::Flags flags = dictionary ? PDFAnnotation::Flags(static_cast<PDFAnnotation::Flag>(loader.readIntegerFromDictionary(dictionary, "F", 0))) : PDFAnnotation::Flags();
        return !flags.testFlag(PDFAnnotation::Hidden) && !flags.testFlag(PDFAnnotation::NoView);
    };

    bool result = false;
    auto checkField = [this, &result, &isWidgetVisible](const PDFFormField* formField)
    {
        if (!result && isUnlockedCalculatedField(formField))
        {
            const PDFFormWidgets& widgets = formField->getWidgets();
            result = std::any_of(widgets.cbegin(), widgets.cend(), isWidgetVisible);
        }
    };
    apply(checkField);

    return result;
}

bool PDFFormManager::isReadOnly(const PDFFormField* formField) const
{
    if (!formField->getFlags().testFlag(PDFFormField::ReadOnly))
    {
        return false;
    }

    return !m_flags.testFlag(EditReadOnlyFields) && !isUnlockedCalculatedField(formField);
}

PDFFormField::FieldFlags PDFFormManager::getEffectiveFieldFlags(const PDFFormField* formField) const
{
    PDFFormField::FieldFlags flags = formField->getFlags();
    flags.setFlag(PDFFormField::ReadOnly, isReadOnly(formField));
    return flags;
}

bool PDFFormManager::hasFormFieldWidgetText(PDFObjectReference widgetAnnotation) const
{
    if (const PDFFormField* formField = getFormFieldForWidget(widgetAnnotation))
    {
        switch (formField->getFieldType())
        {
            case PDFFormField::FieldType::Text:
                return true;

            case PDFFormField::FieldType::Choice:
            {
                PDFFormField::FieldFlags flags = formField->getFlags();
                return flags.testFlag(PDFFormField::Combo) && flags.testFlag(PDFFormField::Edit);
            }

            default:
                break;
        }
    }

    return false;
}

PDFFormWidgets PDFFormManager::getWidgets() const
{
    PDFFormWidgets result;

    auto functor = [&result](const PDFFormField* formField)
    {
        const PDFFormWidgets& widgets = formField->getWidgets();
        result.insert(result.cend(), widgets.cbegin(), widgets.cend());
    };
    apply(functor);

    return result;
}

PDFFormWidgets PDFFormManager::getWidgetsInTabOrder() const
{
    PDFFormWidgets widgets = getWidgets();

    if (!m_document || widgets.size() < 2)
    {
        return widgets;
    }

    struct TabOrderKey
    {
        size_t pageIndex = std::numeric_limits<size_t>::max();
        size_t orderOnPage = std::numeric_limits<size_t>::max();
    };

    // Position of each widget annotation on the pages (page index and index in Annots)
    std::map<PDFObjectReference, TabOrderKey> annotationPositions;
    const PDFCatalog* catalog = m_document->getCatalog();
    const size_t pageCount = catalog->getPageCount();
    for (size_t pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        const PDFPage* page = catalog->getPage(pageIndex);
        const std::vector<PDFObjectReference>& annotations = page->getAnnotations();
        for (size_t annotationIndex = 0; annotationIndex < annotations.size(); ++annotationIndex)
        {
            annotationPositions.emplace(annotations[annotationIndex], TabOrderKey{ pageIndex, annotationIndex });
        }
    }

    std::vector<TabOrderKey> keys(widgets.size());
    std::map<size_t, std::vector<size_t>> widgetsOnPages;
    std::vector<size_t> widgetsWithoutPage;
    for (size_t i = 0; i < widgets.size(); ++i)
    {
        auto it = annotationPositions.find(widgets[i].getWidget());
        if (it != annotationPositions.cend())
        {
            keys[i] = it->second;
            widgetsOnPages[it->second.pageIndex].push_back(i);
        }
        else
        {
            widgetsWithoutPage.push_back(i);
        }
    }

    PDFFormWidgets result;
    result.reserve(widgets.size());

    for (auto& [pageIndex, indices] : widgetsOnPages)
    {
        // Annotation order (the order of the Annots array) is the default
        std::stable_sort(indices.begin(), indices.end(), [&keys](size_t l, size_t r) { return keys[l].orderOnPage < keys[r].orderOnPage; });

        const PageTabOrder tabOrder = catalog->getPage(pageIndex)->getTabOrder();
        if (tabOrder == PageTabOrder::Row || tabOrder == PageTabOrder::Column)
        {
            const bool isRow = tabOrder == PageTabOrder::Row;

            std::vector<QRectF> rectangles(widgets.size());
            for (size_t index : indices)
            {
                rectangles[index] = getWidgetRectangle(widgets[index]).normalized();
            }

            // Primary axis: rows go from top to bottom (PDF y axis points up),
            // columns go from left to right.
            auto primaryStart = [&](size_t index) { return isRow ? -rectangles[index].bottom() : rectangles[index].left(); };
            auto primaryEnd = [&](size_t index) { return isRow ? -rectangles[index].top() : rectangles[index].right(); };
            auto primaryCenter = [&](size_t index) { return (primaryStart(index) + primaryEnd(index)) * 0.5; };
            auto secondary = [&](size_t index) { return isRow ? rectangles[index].left() : -rectangles[index].bottom(); };

            std::stable_sort(indices.begin(), indices.end(), [&](size_t l, size_t r) { return primaryStart(l) < primaryStart(r); });

            // Group widgets into rows (columns). Widget belongs to the current row,
            // if its center lies inside the extent of the first widget of the row.
            std::vector<size_t> ordered;
            ordered.reserve(indices.size());
            auto rowBegin = indices.begin();
            while (rowBegin != indices.end())
            {
                const PDFReal rowEnd = primaryEnd(*rowBegin);
                auto rowLast = std::find_if(std::next(rowBegin), indices.end(), [&](size_t index) { return primaryCenter(index) > rowEnd; });
                std::vector<size_t> row(rowBegin, rowLast);
                std::stable_sort(row.begin(), row.end(), [&](size_t l, size_t r) { return secondary(l) < secondary(r); });
                ordered.insert(ordered.end(), row.cbegin(), row.cend());
                rowBegin = rowLast;
            }

            indices = std::move(ordered);
        }

        for (size_t index : indices)
        {
            result.push_back(widgets[index]);
        }
    }

    for (size_t index : widgetsWithoutPage)
    {
        result.push_back(widgets[index]);
    }

    return result;
}

PDFObject PDFFormManager::createFlattenedContentStream(PDFDictionaryBuilder dictionary, QByteArray content)
{
    dictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(content.size()));
    return PDFObject::createStream(PDFStream(std::move(dictionary), std::move(content)));
}

PDFDocument PDFFormManager::createFlattenedDocument() const
{
    if (!m_document)
    {
        return PDFDocument();
    }

    if (!hasAcroForm())
    {
        return *m_document;
    }

    PDFDocumentBuilder builder(m_document);
    builder.setFormManager(this);

    // Resources are inheritable, after flattening of the page tree,
    // each page has its own resources, which we can extend.
    builder.flattenPageTree();

    const PDFFormWidgets formWidgets = getWidgets();
    std::set<PDFObjectReference> formWidgetReferences;
    for (const PDFFormWidget& formWidget : formWidgets)
    {
        formWidgetReferences.insert(formWidget.getWidget());
    }

    // Make sure, that each widget has an up-to-date appearance stream
    const bool needAppearances = m_form.isAppearanceUpdateNeeded();
    for (const PDFFormWidget& formWidget : formWidgets)
    {
        const PDFFormField* formField = formWidget.getParent();
        const bool isTextOrChoice = formField && (formField->getFieldType() == PDFFormField::FieldType::Text ||
                                                  formField->getFieldType() == PDFFormField::FieldType::Choice);

        PDFAnnotationPtr annotation = PDFAnnotation::parse(builder.getStorage(), formWidget.getWidget());
        if (!annotation)
        {
            continue;
        }

        const bool hasNormalAppearance = !annotation->getAppearanceStreams().getAppearanceStates(PDFAppeareanceStreams::Appearance::Normal).isEmpty() ||
                                         !annotation->getAppearanceStreams().getAppearance(PDFAppeareanceStreams::Appearance::Normal).isNull();

        if (isTextOrChoice && (needAppearances || !hasNormalAppearance))
        {
            builder.updateAnnotationAppearanceStreams(formWidget.getWidget());
        }
        else if (!hasNormalAppearance)
        {
            builder.updateAnnotationAppearanceStreams(formWidget.getWidget(), true);
        }
    }

    const PDFObjectStorage* storage = builder.getStorage();
    PDFDocumentDataLoaderDecorator loader(storage);

    for (const PDFObjectReference pageReference : builder.getPages())
    {
        // Objects are copied (the content is shared), because objects
        // in the storage can be relocated, when a new object is added.
        const PDFObject pageObject = storage->getObjectByReference(pageReference);
        const PDFDictionary* pageDictionary = storage->getDictionaryFromObject(pageObject);
        if (!pageDictionary)
        {
            continue;
        }

        const std::vector<PDFObjectReference> annotations = loader.readReferenceArrayFromDictionary(pageDictionary, "Annots");
        std::vector<PDFObjectReference> keptAnnotations;
        keptAnnotations.reserve(annotations.size());

        QByteArray flattenedContent;
        PDFDictionaryBuilder xobjects;
        if (const PDFDictionary* resourcesDictionary = storage->getDictionaryFromObject(pageDictionary->get("Resources")))
        {
            if (const PDFDictionary* xobjectDictionary = storage->getDictionaryFromObject(resourcesDictionary->get("XObject")))
            {
                xobjects = PDFDictionaryBuilder(*xobjectDictionary);
            }
        }

        bool isPageChanged = false;
        int xobjectIndex = 0;

        for (const PDFObjectReference annotationReference : annotations)
        {
            const PDFDictionary* annotationDictionary = storage->getDictionaryFromObject(storage->getObjectByReference(annotationReference));
            const bool isWidget = formWidgetReferences.count(annotationReference) ||
                                  (annotationDictionary && loader.readNameFromDictionary(annotationDictionary, "Subtype") == "Widget");

            if (!isWidget)
            {
                keptAnnotations.push_back(annotationReference);
                continue;
            }

            isPageChanged = true;

            PDFAnnotationPtr annotation = PDFAnnotation::parse(storage, annotationReference);
            if (!annotation)
            {
                continue;
            }

            const PDFAnnotation::Flags flags = annotation->getFlags();
            if (flags.testFlag(PDFAnnotation::Hidden) || flags.testFlag(PDFAnnotation::NoView))
            {
                // Hidden widgets are not visible, so they are simply removed
                continue;
            }

            PDFObject appearance = annotation->getAppearanceStreams().getAppearance(PDFAppeareanceStreams::Appearance::Normal, annotation->getAppearanceState());
            if (appearance.isNull())
            {
                appearance = annotation->getAppearanceStreams().getAppearance(PDFAppeareanceStreams::Appearance::Normal);
            }

            // Appearance stream must be an indirect object, so we can refer to it from the resources
            PDFObjectReference appearanceReference;
            if (appearance.isReference())
            {
                appearanceReference = appearance.getReference();
            }

            const PDFObject appearanceObject = storage->getObject(appearance);
            const PDFStream* appearanceStream = appearanceObject.isStream() ? appearanceObject.getStream() : nullptr;
            if (!appearanceStream)
            {
                continue;
            }

            const PDFDictionary* appearanceDictionary = appearanceStream->getDictionary();
            QRectF boundingBox = loader.readRectangle(appearanceDictionary->get("BBox"), QRectF()).normalized();
            const QTransform formMatrix = loader.readMatrixFromDictionary(appearanceDictionary, "Matrix", QTransform());
            const QRectF annotationRectangle = annotation->getRectangle().normalized();

            if (!boundingBox.isValid() || annotationRectangle.isEmpty())
            {
                continue;
            }

            // Form XObject used in page content must have Type and Subtype entries
            if (!appearanceReference.isValid() ||
                loader.readNameFromDictionary(appearanceDictionary, "Subtype") != "Form")
            {
                PDFDictionaryBuilder dictionary(*appearanceDictionary);
                dictionary.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
                dictionary.setEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Form"));
                PDFObject formObject = PDFObject::createStream(PDFStream(std::move(dictionary), QByteArray(*appearanceStream->getContent())));

                if (appearanceReference.isValid())
                {
                    builder.setObject(appearanceReference, std::move(formObject));
                }
                else
                {
                    appearanceReference = builder.addObject(std::move(formObject));
                }
            }

            // PDF 2.0, 12.5.5, Algorithm: appearance streams. Bounding box transformed
            // by the form matrix is mapped onto the annotation rectangle by matrix A.
            const QRectF transformedBoundingBox = formMatrix.mapRect(boundingBox);
            if (transformedBoundingBox.width() <= 0.0 || transformedBoundingBox.height() <= 0.0)
            {
                continue;
            }

            const PDFReal scaleX = annotationRectangle.width() / transformedBoundingBox.width();
            const PDFReal scaleY = annotationRectangle.height() / transformedBoundingBox.height();
            const PDFReal translateX = annotationRectangle.left() - transformedBoundingBox.left() * scaleX;
            const PDFReal translateY = annotationRectangle.top() - transformedBoundingBox.top() * scaleY;

            QByteArray xobjectName;
            do
            {
                xobjectName = QByteArray("PDF4QT_Flat") + QByteArray::number(xobjectIndex++);
            }
            while (xobjects.hasKey(xobjectName));

            xobjects.setEntry(PDFInplaceOrMemoryString(xobjectName), PDFObject::createReference(appearanceReference));

            flattenedContent += QString("q %1 0 0 %2 %3 %4 cm /%5 Do Q\n")
                                    .arg(scaleX, 0, 'f', 6)
                                    .arg(scaleY, 0, 'f', 6)
                                    .arg(translateX, 0, 'f', 6)
                                    .arg(translateY, 0, 'f', 6)
                                    .arg(QString::fromLatin1(xobjectName)).toLatin1();
        }

        if (!isPageChanged && !pageDictionary->hasKey("AA"))
        {
            continue;
        }

        PDFDictionaryBuilder newPageDictionary(*pageDictionary);

        // Page scripts (open/close actions) are removed
        newPageDictionary.removeEntry("AA");

        PDFArrayBuilder newAnnotations;
        for (const PDFObjectReference annotationReference : keptAnnotations)
        {
            newAnnotations.appendItem(PDFObject::createReference(annotationReference));
        }

        if (keptAnnotations.empty())
        {
            newPageDictionary.removeEntry("Annots");
        }
        else
        {
            newPageDictionary.setEntry(PDFInplaceOrMemoryString("Annots"), PDFObject::createArray(std::move(newAnnotations)));
        }

        if (!flattenedContent.isEmpty())
        {
            // Resources
            PDFDictionaryBuilder resources;
            if (const PDFDictionary* resourcesDictionary = storage->getDictionaryFromObject(pageDictionary->get("Resources")))
            {
                resources = PDFDictionaryBuilder(*resourcesDictionary);
            }
            resources.setEntry(PDFInplaceOrMemoryString("XObject"), PDFObject::createDictionary(std::move(xobjects)));
            newPageDictionary.setEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createDictionary(std::move(resources)));

            // Contents - the original content is enclosed in q/Q, so the
            // graphic state left by it does not affect the flattened widgets.
            const PDFObject contentsObject = pageDictionary->get("Contents");
            const PDFObject dereferencedContents = storage->getObject(contentsObject);

            PDFArrayBuilder contents;
            contents.appendItem(PDFObject::createReference(builder.addObject(createFlattenedContentStream(PDFDictionaryBuilder(), QByteArray("q\n")))));
            if (dereferencedContents.isArray())
            {
                const PDFArray* array = dereferencedContents.getArray();
                for (size_t i = 0; i < array->getCount(); ++i)
                {
                    contents.appendItem(array->getItem(i));
                }
            }
            else if (contentsObject.isReference())
            {
                contents.appendItem(contentsObject);
            }
            else if (dereferencedContents.isStream())
            {
                contents.appendItem(PDFObject::createReference(builder.addObject(dereferencedContents)));
            }

            QByteArray closingContent = "\nQ\n" + flattenedContent;
            contents.appendItem(PDFObject::createReference(builder.addObject(createFlattenedContentStream(PDFDictionaryBuilder(), std::move(closingContent)))));
            newPageDictionary.setEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createArray(std::move(contents)));
        }

        builder.setObject(pageReference, PDFObject::createDictionary(std::move(newPageDictionary)));
    }

    // Remove the interactive form from the catalog
    const PDFObjectReference catalogReference = builder.getCatalogReference();
    if (const PDFDictionary* catalogDictionary = storage->getDictionaryFromObject(storage->getObjectByReference(catalogReference)))
    {
        PDFDictionaryBuilder newCatalog(*catalogDictionary);
        newCatalog.removeEntry("AcroForm");

        // Flattened copy is meant to be sent out, document scripts are removed
        // (they would also refer to the fields, which don't exist anymore).
        newCatalog.removeEntry("AA");
        if (const PDFDictionary* openActionDictionary = storage->getDictionaryFromObject(catalogDictionary->get("OpenAction")))
        {
            if (loader.readNameFromDictionary(openActionDictionary, "S") == "JavaScript")
            {
                newCatalog.removeEntry("OpenAction");
            }
        }
        if (const PDFDictionary* namesDictionary = storage->getDictionaryFromObject(catalogDictionary->get("Names")))
        {
            if (namesDictionary->hasKey("JavaScript"))
            {
                PDFDictionaryBuilder newNames(*namesDictionary);
                newNames.removeEntry("JavaScript");
                newCatalog.setEntry(PDFInplaceOrMemoryString("Names"), PDFObject::createDictionary(std::move(newNames)));
            }
        }

        builder.setObject(catalogReference, PDFObject::createDictionary(std::move(newCatalog)));
    }

    PDFDocument flattenedDocument = builder.build();

    // Field dictionaries (with values of hidden fields), widgets and scripts
    // are not referenced anymore, they must be removed from the file.
    PDFOptimizer optimizer(PDFOptimizer::RemoveUnusedObjects, nullptr);
    optimizer.setDocument(&flattenedDocument);
    optimizer.optimize();

    return PDFDocument(optimizer.takeStorage(), flattenedDocument.getInfo()->version, QByteArray());
}

void PDFFormManager::apply(const std::function<void (const PDFFormField*)>& functor) const
{
    m_form.apply(functor);
}

void PDFFormManager::modify(const std::function<void (PDFFormField*)>& functor) const
{
    for (const PDFFormFieldPointer& childField : m_form.getFormFields())
    {
        childField->modify(functor);
    }
}

const PDFAction* PDFFormManager::getAction(PDFAnnotationAdditionalActions::Action actionType, const PDFFormWidget* widget)
{
    if (const PDFAction* action = widget->getAction(actionType))
    {
        return action;
    }

    for (const PDFFormField* formField = widget->getParent(); formField; formField = formField->getParentField())
    {
        if (const PDFAction* action = formField->getAction(actionType))
        {
            return action;
        }
    }

    return nullptr;
}

void PDFFormManager::setFormFieldValue(PDFFormField::SetValueParameters parameters)
{
    if (!m_document)
    {
        // This can happen, when we are closing the document and some editor is opened
        return;
    }

    Q_ASSERT(parameters.invokingFormField);
    Q_ASSERT(parameters.invokingWidget.isValid());

    parameters.formManager = this;
    parameters.scope = PDFFormField::SetValueParameters::Scope::User;

    PDFDocumentModifier modifier(m_document);
    modifier.getBuilder()->setFormManager(this);
    parameters.modifier = &modifier;

    if (parameters.invokingFormField->setValue(parameters))
    {
        // We must also set dependent fields with same name
        QString qualifiedFormFieldName = parameters.invokingFormField->getName(PDFFormField::NameType::FullyQualified);
        if (!qualifiedFormFieldName.isEmpty())
        {
            parameters.scope = PDFFormField::SetValueParameters::Scope::Internal;
            auto updateDependentField = [&parameters, &qualifiedFormFieldName](PDFFormField* formField)
            {
                if (parameters.invokingFormField == formField)
                {
                    // Do not update self
                    return;
                }

                if (qualifiedFormFieldName == formField->getName(PDFFormField::NameType::FullyQualified))
                {
                    formField->setValue(parameters);
                }
            };
            modify(updateDependentField);
        }

        if (modifier.finalize())
        {
            Q_EMIT documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
        }
    }
}

QRectF PDFFormManager::getWidgetRectangle(const PDFFormWidget& widget) const
{
    if (const PDFDictionary* dictionary = m_document->getDictionaryFromObject(m_document->getObjectByReference(widget.getWidget())))
    {
        PDFDocumentDataLoaderDecorator loader(m_document);
        return loader.readRectangle(dictionary->get("Rect"), QRectF());
    }

    return QRectF();
}

void PDFFormManager::drawXFAForm(const QTransform& pagePointToDevicePointMatrix,
                                 const PDFPage* page,
                                 QList<PDFRenderError>& errors,
                                 QPainter* painter)
{
    if (hasXFAForm())
    {
        m_xfaEngine.draw(pagePointToDevicePointMatrix, page, errors, painter);
    }
}

void PDFFormManager::performPaging()
{
    if (!hasXFAForm() || !m_document)
    {
        return;
    }

    std::vector<QSizeF> pageSizes = m_xfaEngine.getPageSizes();

    const PDFCatalog* catalog = m_document->getCatalog();
    const size_t pageCount = catalog->getPageCount();
    std::vector<QSizeF> oldPageSizes;
    oldPageSizes.reserve(pageCount);

    for (size_t i = 0; i < pageCount; ++i)
    {
        oldPageSizes.push_back(catalog->getPage(i)->getMediaBox().size());
    }

    bool changed = pageSizes.size() != oldPageSizes.size();
    if (!changed)
    {
        for (size_t i = 0; i < pageCount; ++i)
        {
            changed = changed ||
                      !qFuzzyCompare(pageSizes[i].width(), oldPageSizes[i].width()) ||
                      !qFuzzyCompare(pageSizes[i].height(), oldPageSizes[i].height());
        }
    }

    if (changed && !oldPageSizes.empty())
    {
        PDFDocumentModifier modifier(m_document);
        modifier.getBuilder()->setFormManager(this);
        modifier.markReset();

        PDFDocumentBuilder* builder = modifier.getBuilder();
        builder->flattenPageTree();
        std::vector<PDFObjectReference> pages = builder->getPages();

        // Do we have more pages?
        if (pages.size() > pageSizes.size())
        {
            pages.resize(pageSizes.size());
        }

        // Do we have less pages?
        while (pages.size() < pageSizes.size())
        {
            std::vector<pdf::PDFObjectReference> references = pdf::PDFDocumentBuilder::createReferencesFromObjects(builder->copyFrom(pdf::PDFDocumentBuilder::createObjectsFromReferences({ pages.front() }), *builder->getStorage(), true));
            Q_ASSERT(references.size() == 1);
            pages.push_back(references.front());
        }

        Q_ASSERT(pages.size() == pageSizes.size());
        for (size_t i = 0; i < pages.size(); ++i)
        {
            builder->setPageMediaBox(pages[i], QRectF(QPointF(0, 0), pageSizes[i]));
        }

        builder->setPages(std::move(pages));

        if (modifier.finalize())
        {
            Q_EMIT documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
        }
    }
}

bool PDFFormManager::isFocused(PDFObjectReference widget) const
{
    Q_UNUSED(widget);
    return false;
}

bool PDFFormManager::isEditorDrawEnabled(const PDFObjectReference& reference) const
{
    Q_UNUSED(reference);
    return false;
}

bool PDFFormManager::isEditorDrawEnabled(const PDFFormField* formField) const
{
    Q_UNUSED(formField);
    return false;
}

void PDFFormManager::drawFormField(const PDFFormField* formField, AnnotationDrawParameters& parameters, bool edit) const
{
    // There are no editors here, the values of the fields are always just drawn
    Q_UNUSED(edit);
    PDFFormFieldValuePainter::draw(this, formField, parameters);
}

void PDFFormManager::updateFieldValues()
{
    if (m_document)
    {
        for (const PDFFormFieldPointer& childField : m_form.getFormFields())
        {
            childField->reloadValue(&m_document->getStorage(), PDFObject());
        }
    }
}

void PDFFormManager::performResetAction(const PDFActionResetForm* action)
{
    Q_ASSERT(action);
    Q_ASSERT(m_document);

    PDFDocumentModifier modifier(m_document);
    modifier.getBuilder()->setFormManager(this);

    auto resetFieldValue = [this, action, &modifier](PDFFormField* formField)
    {
        const PDFFormAction::FieldList& fieldList = action->getFieldList();

        // Akceptujeme form field dle daného filtru?
        bool accept = false;
        bool isInFieldList = false;

        // A field of the list, which is not terminal, means all its descendants
        for (const PDFFormField* listedField = formField; listedField && !isInFieldList; listedField = listedField->getParentField())
        {
            isInFieldList = std::find(fieldList.fieldReferences.cbegin(), fieldList.fieldReferences.cend(), listedField->getSelfReference()) != fieldList.fieldReferences.cend() ||
                            fieldList.qualifiedNames.contains(listedField->getName(PDFFormField::NameType::FullyQualified));
        }
        switch (action->getFieldScope())
        {
            case PDFFormAction::FieldScope::All:
                accept = true;
                break;

            case PDFFormAction::FieldScope::Include:
                accept = isInFieldList;
                break;

            case PDFFormAction::FieldScope::Exclude:
                accept = !isInFieldList;
                break;

            default:
                Q_ASSERT(false);
                break;
        }

        if (accept)
        {
            PDFFormField::ResetValueParameters parameters;
            parameters.formManager = this;
            parameters.modifier = &modifier;
            formField->resetValue(parameters);
        }
    };
    modify(resetFieldValue);

    if (modifier.finalize())
    {
        Q_EMIT documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    }
}

bool PDFFormFieldText::setValue(const SetValueParameters& parameters)
{
    // If form field is readonly, and scope is user (form field is changed by user,
    // not by calculated value), then we must not allow value change.
    const bool isReadOnly = parameters.formManager ? parameters.formManager->isReadOnly(this) : getFlags().testFlag(ReadOnly);
    if (isReadOnly && parameters.scope == SetValueParameters::Scope::User)
    {
        return false;
    }

    Q_ASSERT(parameters.formManager);
    Q_ASSERT(parameters.modifier);

    PDFDocumentBuilder* builder = parameters.modifier->getBuilder();
    parameters.modifier->markFormFieldChanged();
    builder->setFormFieldValue(getSelfReference(), parameters.value);
    m_value = parameters.value;

    // Change widget appearance states
    for (const PDFFormWidget& formWidget : getWidgets())
    {
        builder->updateAnnotationAppearanceStreams(formWidget.getWidget());
        parameters.modifier->markAnnotationsChanged();
    }

    return true;
}

void PDFFormFieldText::resetValue(const ResetValueParameters& parameters)
{
    Q_ASSERT(parameters.formManager);
    Q_ASSERT(parameters.modifier);

    PDFObject defaultValue = getDefaultValue();
    PDFDocumentBuilder* builder = parameters.modifier->getBuilder();
    parameters.modifier->markFormFieldChanged();
    builder->setFormFieldValue(getSelfReference(), defaultValue);
    m_value = defaultValue;

    // Change widget appearance states
    for (const PDFFormWidget& formWidget : getWidgets())
    {
        builder->updateAnnotationAppearanceStreams(formWidget.getWidget());
        parameters.modifier->markAnnotationsChanged();
    }
}

int PDFFormFieldChoice::findOption(const QString& value) const
{
    if (value.isEmpty())
    {
        return -1;
    }

    for (const auto text : { &Option::exportString, &Option::userString })
    {
        auto it = std::find_if(m_options.cbegin(), m_options.cend(), [&value, text](const Option& option) { return option.*text == value; });
        if (it != m_options.cend())
        {
            return int(std::distance(m_options.cbegin(), it));
        }
    }

    return -1;
}

bool PDFFormFieldChoice::setValue(const SetValueParameters& parameters)
{
    // If form field is readonly, and scope is user (form field is changed by user,
    // not by calculated value), then we must not allow value change.
    const bool isReadOnly = parameters.formManager ? parameters.formManager->isReadOnly(this) : getFlags().testFlag(ReadOnly);
    if (isReadOnly && parameters.scope == SetValueParameters::Scope::User)
    {
        return false;
    }

    Q_ASSERT(parameters.formManager);
    Q_ASSERT(parameters.modifier);

    PDFDocumentBuilder* builder = parameters.modifier->getBuilder();
    parameters.modifier->markFormFieldChanged();
    builder->setFormFieldValue(getSelfReference(), parameters.value);

    if (isListBox())
    {
        // Listbox has special values, which must be set
        builder->setFormFieldChoiceTopIndex(getSelfReference(), parameters.listboxTopIndex);
        builder->setFormFieldChoiceIndices(getSelfReference(), parameters.listboxChoices);
    }

    m_value = parameters.value;
    m_topIndex = parameters.listboxTopIndex;

    PDFObjectFactory objectFactory;
    objectFactory << parameters.listboxChoices;
    m_selection = objectFactory.takeObject();

    // Change widget appearance states
    for (const PDFFormWidget& formWidget : getWidgets())
    {
        builder->updateAnnotationAppearanceStreams(formWidget.getWidget());
        parameters.modifier->markAnnotationsChanged();
    }

    return true;
}

void PDFFormFieldChoice::resetValue(const PDFFormField::ResetValueParameters& parameters)
{
    Q_ASSERT(parameters.formManager);
    Q_ASSERT(parameters.modifier);

    PDFObject defaultValue = getDefaultValue();
    PDFDocumentBuilder* builder = parameters.modifier->getBuilder();
    parameters.modifier->markFormFieldChanged();
    builder->setFormFieldValue(getSelfReference(), defaultValue);
    m_value = defaultValue;
    m_selection = PDFObject();

    if (isListBox())
    {
        // Listbox has special values, which must be set
        builder->setFormFieldChoiceTopIndex(getSelfReference(), 0);
        builder->setFormFieldChoiceIndices(getSelfReference(), { });
    }

    // Change widget appearance states
    for (const PDFFormWidget& formWidget : getWidgets())
    {
        builder->updateAnnotationAppearanceStreams(formWidget.getWidget());
        parameters.modifier->markAnnotationsChanged();
    }
}

void PDFFormFieldChoice::reloadValue(const PDFObjectStorage* storage, PDFObject parentValue)
{
    BaseClass::reloadValue(storage, parentValue);

    if (const PDFDictionary* fieldDictionary = storage->getDictionaryFromObject(storage->getObjectByReference(getSelfReference())))
    {
        PDFDocumentDataLoaderDecorator loader(storage);
        m_topIndex = loader.readIntegerFromDictionary(fieldDictionary, "TI", 0);
        m_selection = fieldDictionary->get("I");
    }
}

}   // namespace pdf
