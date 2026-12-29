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
#include "pdfformfielddetector.h"
#include "pdfformfieldformat.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentwriter.h"
#include "pdfdocumentreader.h"
#include "pdfform.h"
#include "pdfcms.h"
#include "pdffont.h"
#include "pdfoptionalcontent.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfwidgettool.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgetformmanager.h"
#include "pdfprogress.h"
#include "pdfconstants.h"

#include "formdesignerplugin.h"
#include "formdesignertool.h"
#include "formfieldpropertiesdialog.h"

#include <QtTest>
#include <QBuffer>
#include <QElapsedTimer>
#include <QAction>
#include <QLineEdit>
#include <QComboBox>
#include <QCheckBox>
#include <QTableWidget>

using namespace pdf;

class FormDesignerTest : public QObject
{
    Q_OBJECT

private slots:
    void createAllTypes();
    void roundTripThroughFile();
    void radioGroup();
    void moveRadioButtonToOtherGroup();
    void updateAndRename();
    void formatScripts();
    void removeWidgets();
    void removeHierarchicalField();
    void moveAndResize();
    void duplicate();
    void uniqueNamesAndSanitize();
    void appearanceStreams();
    void rotatedPage();
    void existingFormIsKept();
    void detectorLabelColumn();
    void detectorPrimitives();
    void detectorTransformedContent_data();
    void detectorTransformedContent();
    void detectorDocument();
    void detectorSkipsExistingFields();
    void propertiesDialog();
    void updateKeepsExistingField();
    void namesOfNestedFields();
    void stateNameWithSpace();
    void removeFromCalculationOrder();
    void propertiesDialogKeepsValues();
    void toolCreateSelectMoveDelete();
    void toolResizeAndKeys();
    void pluginDetectAndAlign();
    void detectRealForm();

private:
    static PDFDocument createDocument(int pageCount = 1, QByteArray content = QByteArray(), int rotation = 0);
    static PDFDocument build(PDFDocumentBuilder& builder) { return builder.build(); }
    static PDFDocument reopen(const PDFDocument& document);
    static PDFForm parseForm(const PDFDocument& document);
    static std::vector<PDFObjectReference> getAnnotations(const PDFDocument& document, PDFInteger pageIndex);
    static std::vector<PDFObjectReference> getFormFields(const PDFDocument& document);
    static QByteArray getAppearanceContent(const PDFDocument& document, PDFObjectReference widget, const QByteArray& state = QByteArray());
    static void setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value);
    static void setFormEntry(PDFDocumentBuilder& builder, const char* key, PDFObject value);
    static PDFFormFieldDesign createDesign(PDFFormFieldDesign::Type type, const QString& name, const QRectF& rect, PDFInteger pageIndex = 0);
};

/// Widget with the tools of the form designer, connected as in the application
struct DesignerFixture
{
    PDFDocumentPointer document;
    PDFCMSManager cms{ nullptr };
    PDFProgress progress{ nullptr };
    PDFWidget widget{ &cms, RendererEngine::QPainter, nullptr };
    PDFWidgetAnnotationManager annotations{ widget.getDrawWidgetProxy(), nullptr };
    PDFWidgetFormManager forms{ widget.getDrawWidgetProxy(), nullptr };
    std::array<QAction, 10> actions;
    PDFToolManager tools{ widget.getDrawWidgetProxy(),
        { &actions[0], &actions[1], &actions[2], &actions[3], &actions[4], &actions[5],
          &actions[6], &actions[7], &actions[8], &actions[9] }, nullptr, &widget };
    pdfplugin::FormDesignerPlugin plugin;
    int modificationCount = 0;

    explicit DesignerFixture(PDFDocument initialDocument) :
        document(new PDFDocument(std::move(initialDocument)))
    {
        widget.resize(800, 800);
        widget.getDrawWidget()->getWidget()->resize(800, 800);
        widget.setAnnotationManager(&annotations);
        widget.setFormManager(&forms);
        widget.setToolManager(&tools);
        widget.getDrawWidgetProxy()->setProgress(&progress);
        forms.setAnnotationManager(&annotations);
        annotations.setFormManager(&forms);
        plugin.setWidget(&widget);
        plugin.getController()->setOpenPropertiesAfterCreation(false);
        apply(PDFModifiedDocument(document, nullptr));

        QObject::connect(&tools, &PDFToolManager::documentModified, &tools, [this](PDFModifiedDocument modified)
        {
            ++modificationCount;

            // The old document is kept during the update as in the application,
            // the widgets hold raw pointers to it until they get the new one
            PDFDocumentPointer oldDocument = document;
            Q_UNUSED(oldDocument);
            document = modified;
            apply(PDFModifiedDocument(document, nullptr, modified.getFlags()));
        });
    }

    ~DesignerFixture()
    {
        tools.setActiveTool(nullptr);
        plugin.setDocument(PDFModifiedDocument());
        tools.setDocument(PDFModifiedDocument());
        forms.setDocument(PDFModifiedDocument());
        annotations.setDocument(PDFModifiedDocument());
        widget.setDocument(PDFModifiedDocument(), {});
        widget.setFormManager(nullptr);
        widget.setAnnotationManager(nullptr);
        widget.setToolManager(nullptr);
    }

    void apply(PDFModifiedDocument modified)
    {
        widget.setDocument(modified, {});
        annotations.setDocument(modified);
        forms.setDocument(modified);
        tools.setDocument(modified);
        plugin.setDocument(modified);
    }

    QWidget* target() { return widget.getDrawWidget()->getWidget(); }

    QPoint device(const QPointF& pagePoint) const
    {
        const PDFWidgetSnapshot snapshot = widget.getDrawWidgetProxy()->getSnapshot();
        return snapshot.items.empty() ? QPoint() : snapshot.items.front().pageToDeviceMatrix.map(pagePoint).toPoint();
    }

    void mouse(QEvent::Type type, const QPointF& pagePoint, Qt::MouseButton button, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        const QPoint position = device(pagePoint);
        QMouseEvent event(type, position, target()->mapToGlobal(position), button, buttons, modifiers);
        QCoreApplication::sendEvent(target(), &event);
    }

    void drag(const QPointF& from, const QPointF& to, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        mouse(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton, modifiers);
        mouse(QEvent::MouseMove, (from + to) * 0.5, Qt::NoButton, Qt::LeftButton, modifiers);
        mouse(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton, modifiers);
        mouse(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton, modifiers);
    }

    void click(const QPointF& point, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        mouse(QEvent::MouseButtonPress, point, Qt::LeftButton, Qt::LeftButton, modifiers);
        mouse(QEvent::MouseButtonRelease, point, Qt::LeftButton, Qt::NoButton, modifiers);
    }

    void key(int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QKeyEvent shortcut(QEvent::ShortcutOverride, key, modifiers);
        QCoreApplication::sendEvent(target(), &shortcut);
        QKeyEvent press(QEvent::KeyPress, key, modifiers);
        QCoreApplication::sendEvent(target(), &press);
        QKeyEvent release(QEvent::KeyRelease, key, modifiers);
        QCoreApplication::sendEvent(target(), &release);
    }

    void activate(std::optional<PDFFormFieldDesign::Type> type)
    {
        tools.setActiveTool(plugin.getTool(type));
    }

    std::vector<PDFObjectReference> widgets() const { return PDFFormDesigner::getWidgets(document.data(), 0); }

    std::optional<PDFFormFieldDesign> design(PDFObjectReference widgetReference) const { return PDFFormDesigner::readField(document.data(), widgetReference); }

    /// Returns true, if something dark is drawn in the page rectangle
    bool hasDarkPixels(const QRectF& pageRectangle)
    {
        const QImage image = target()->grab().toImage();
        const PDFWidgetSnapshot snapshot = widget.getDrawWidgetProxy()->getSnapshot();
        if (snapshot.items.empty())
        {
            return false;
        }

        const QRect deviceRect = snapshot.items.front().pageToDeviceMatrix.mapRect(pageRectangle).toAlignedRect();
        const qreal ratio = image.devicePixelRatio();
        for (int y = int(deviceRect.top() * ratio); y < int(deviceRect.bottom() * ratio); ++y)
        {
            for (int x = int(deviceRect.left() * ratio); x < int(deviceRect.right() * ratio); ++x)
            {
                if (image.rect().contains(x, y) && image.pixelColor(x, y).lightness() < 80)
                {
                    return true;
                }
            }
        }
        return false;
    }
};

PDFDocument FormDesignerTest::createDocument(int pageCount, QByteArray content, int rotation)
{
    PDFDocumentBuilder builder;
    builder.createDocument();
    for (int i = 0; i < pageCount; ++i)
    {
        const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 612, 792));

        PDFDictionaryBuilder contentDictionary;
        contentDictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(content.size()));
        const PDFObjectReference contentReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(contentDictionary), QByteArray(content))));

        PDFDictionaryBuilder font;
        font.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Font"));
        font.setEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Type1"));
        font.setEntry(PDFInplaceOrMemoryString("BaseFont"), PDFObject::createName("Helvetica"));
        font.setEntry(PDFInplaceOrMemoryString("Encoding"), PDFObject::createName("WinAnsiEncoding"));
        const PDFObjectReference fontReference = builder.addObject(PDFObject::createDictionary(std::move(font)));

        PDFDictionaryBuilder fonts;
        fonts.setEntry(PDFInplaceOrMemoryString("F1"), PDFObject::createReference(fontReference));
        PDFDictionaryBuilder resources;
        resources.setEntry(PDFInplaceOrMemoryString("Font"), PDFObject::createDictionary(std::move(fonts)));

        PDFDictionaryBuilder pageEntries;
        pageEntries.setEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createReference(contentReference));
        pageEntries.setEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createDictionary(std::move(resources)));
        if (rotation)
        {
            pageEntries.setEntry(PDFInplaceOrMemoryString("Rotate"), PDFObject::createInteger(rotation));
        }
        builder.mergeTo(page, PDFObject::createDictionary(std::move(pageEntries)));
    }
    builder.setPages(builder.getPages());
    return builder.build();
}

PDFDocument FormDesignerTest::reopen(const PDFDocument& document)
{
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    PDFDocumentWriter writer(nullptr);
    const bool written = bool(writer.write(&buffer, &document));
    buffer.close();
    if (!written)
    {
        return PDFDocument();
    }

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    PDFDocument result = reader.readFromBuffer(data);
    if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
    {
        return PDFDocument();
    }
    return result;
}

PDFForm FormDesignerTest::parseForm(const PDFDocument& document)
{
    return PDFForm::parse(&document, document.getCatalog()->getFormObject());
}

std::vector<PDFObjectReference> FormDesignerTest::getAnnotations(const PDFDocument& document, PDFInteger pageIndex)
{
    return document.getCatalog()->getPage(pageIndex)->getAnnotations();
}

std::vector<PDFObjectReference> FormDesignerTest::getFormFields(const PDFDocument& document)
{
    std::vector<PDFObjectReference> result;
    const PDFDictionary* form = document.getDictionaryFromObject(document.getCatalog()->getFormObject());
    if (!form)
    {
        return result;
    }

    const PDFObject& fields = document.getObject(form->get("Fields"));
    if (fields.isArray())
    {
        for (const PDFObject& field : *fields.getArray())
        {
            result.push_back(field.getReference());
        }
    }
    return result;
}

QByteArray FormDesignerTest::getAppearanceContent(const PDFDocument& document, PDFObjectReference widget, const QByteArray& state)
{
    const PDFDictionary* widgetDictionary = document.getDictionaryFromObject(document.getObjectByReference(widget));
    const PDFDictionary* appearance = widgetDictionary ? document.getDictionaryFromObject(widgetDictionary->get("AP")) : nullptr;
    if (!appearance)
    {
        return QByteArray();
    }

    PDFObject normal = document.getObject(appearance->get("N"));
    if (!state.isEmpty() && normal.isDictionary())
    {
        normal = document.getObject(normal.getDictionary()->get(state));
    }
    return normal.isStream() ? document.getDecodedStream(normal.getStream()) : QByteArray();
}

void FormDesignerTest::setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value)
{
    PDFDictionaryBuilder dictionary(*builder.getDictionaryFromObject(builder.getObjectByReference(reference)));
    dictionary.removeEntry(key);
    if (!value.isNull())
    {
        dictionary.addEntry(PDFInplaceOrMemoryString(key), std::move(value));
    }
    builder.setObject(reference, PDFObject::createDictionary(std::move(dictionary)));
}

void FormDesignerTest::setFormEntry(PDFDocumentBuilder& builder, const char* key, PDFObject value)
{
    const PDFObject form = builder.getDictionaryFromObject(builder.getObjectByReference(builder.getCatalogReference()))->get("AcroForm");
    if (form.isReference())
    {
        setEntry(builder, form.getReference(), key, std::move(value));
        return;
    }

    PDFDictionaryBuilder dictionary(*form.getDictionary());
    dictionary.removeEntry(key);
    dictionary.addEntry(PDFInplaceOrMemoryString(key), std::move(value));
    setEntry(builder, builder.getCatalogReference(), "AcroForm", PDFObject::createDictionary(std::move(dictionary)));
}

PDFFormFieldDesign FormDesignerTest::createDesign(PDFFormFieldDesign::Type type, const QString& name, const QRectF& rect, PDFInteger pageIndex)
{
    PDFFormFieldDesign design = PDFFormFieldDesign::createDefault(type);
    design.name = name;
    design.rect = rect;
    design.pageIndex = pageIndex;
    return design;
}

void FormDesignerTest::createAllTypes()
{
    PDFDocument document = createDocument();
    PDFDocumentBuilder builder(&document);

    PDFFormFieldDesign text = createDesign(PDFFormFieldDesign::Type::Text, "Project", QRectF(100, 700, 200, 20));
    text.tooltip = "Project name";
    text.required = true;
    text.value = "Devon Park";
    text.maxLength = 40;
    text.fontSize = 10;
    text.alignment = 1;

    PDFFormFieldDesign checkBox = createDesign(PDFFormFieldDesign::Type::CheckBox, "Approved", QRectF(100, 660, 12, 12));
    checkBox.checked = true;
    checkBox.exportValue = "On";
    checkBox.checkStyle = PDFFormFieldDesign::CheckStyle::Cross;

    PDFFormFieldDesign radio = createDesign(PDFFormFieldDesign::Type::RadioButton, "Voltage", QRectF(100, 630, 12, 12));
    radio.exportValue = "120V";

    PDFFormFieldDesign combo = createDesign(PDFFormFieldDesign::Type::ComboBox, "Mounting", QRectF(100, 600, 150, 20));
    combo.options = QStringList{ "Pole", "Wall", "Ceiling" };
    combo.optionExportValues = QStringList{ "P", QString(), "C" };
    combo.value = "C";
    combo.editable = true;

    PDFFormFieldDesign list = createDesign(PDFFormFieldDesign::Type::ListBox, "CCT", QRectF(100, 520, 150, 60));
    list.options = QStringList{ "3000K", "4000K", "5000K" };
    list.value = "4000K";
    list.multiSelect = true;

    PDFFormFieldDesign signature = createDesign(PDFFormFieldDesign::Type::Signature, "Engineer", QRectF(100, 460, 180, 40));

    PDFFormFieldDesign button = createDesign(PDFFormFieldDesign::Type::PushButton, "Clear", QRectF(100, 420, 72, 22));
    button.caption = "Clear Form";
    button.buttonAction = PDFFormFieldDesign::ButtonAction::ResetForm;

    std::vector<PDFFormFieldDesign> designs = { text, checkBox, radio, combo, list, signature, button };
    std::vector<PDFObjectReference> widgets;
    for (const PDFFormFieldDesign& design : designs)
    {
        widgets.push_back(PDFFormDesigner::createField(&builder, design));
        QVERIFY(widgets.back().isValid());
    }

    PDFDocument result = build(builder);
    QCOMPARE(getAnnotations(result, 0).size(), size_t(7));
    QCOMPARE(getFormFields(result).size(), size_t(7));

    // The form parser of the library sees the fields
    PDFForm form = parseForm(result);
    QCOMPARE(form.getFormFields().size(), size_t(7));
    QCOMPARE(form.getFormFields()[0]->getFieldType(), PDFFormField::FieldType::Text);
    QCOMPARE(form.getFormFields()[0]->getName(PDFFormField::NameType::FullyQualified), QString("Project"));
    QCOMPARE(form.getFormFields()[1]->getFieldType(), PDFFormField::FieldType::Button);
    QCOMPARE(form.getFormFields()[3]->getFieldType(), PDFFormField::FieldType::Choice);
    QCOMPARE(form.getFormFields()[5]->getFieldType(), PDFFormField::FieldType::Signature);
    QVERIFY(form.getFormFields()[2]->getFlags().testFlag(PDFFormField::Radio));
    QVERIFY(form.getFormFields()[6]->getFlags().testFlag(PDFFormField::PushButton));
    QCOMPARE(form.getFormFields()[2]->getChildFields().size(), size_t(1));

    const PDFFormFieldChoice* choice = dynamic_cast<const PDFFormFieldChoice*>(form.getFormFields()[3].data());
    QVERIFY(choice);
    QVERIFY(choice->isComboBox());
    QVERIFY(choice->isEditableComboBox());
    QCOMPARE(choice->getOptions().size(), size_t(3));
    QCOMPARE(choice->getOptions()[0].exportString, QString("P"));
    QCOMPARE(choice->getOptions()[0].userString, QString("Pole"));
    QCOMPARE(choice->getOptions()[1].exportString, QString("Wall"));

    // Designs read back are the same
    for (size_t i = 0; i < designs.size(); ++i)
    {
        std::optional<PDFFormFieldDesign> read = PDFFormDesigner::readField(&result, widgets[i]);
        QVERIFY(read);
        PDFFormFieldDesign expected = designs[i];
        if (expected.type == PDFFormFieldDesign::Type::ComboBox)
        {
            expected.optionExportValues = QStringList{ "P", QString(), "C" };
        }
        QCOMPARE(read->type, expected.type);
        QCOMPARE(read->name, expected.name);
        QCOMPARE(read->tooltip, expected.tooltip);
        QCOMPARE(read->rect, expected.rect);
        QCOMPARE(read->required, expected.required);
        QCOMPARE(read->value, expected.value);
        QCOMPARE(read->checked, expected.checked);
        QCOMPARE(read->options, expected.options);
        QCOMPARE(read->optionExportValues, expected.optionExportValues);
        QCOMPARE(read->editable, expected.editable);
        QCOMPARE(read->multiSelect, expected.multiSelect);
        QCOMPARE(read->caption, expected.caption);
        QCOMPARE(read->buttonAction, expected.buttonAction);
        QCOMPARE(read->borderColor.rgb(), expected.borderColor.rgb());
        QCOMPARE(read->backgroundColor.rgb(), expected.backgroundColor.rgb());
        if (expected.hasText())
        {
            QCOMPARE(read->fontSize, expected.fontSize);
            QCOMPARE(read->alignment, expected.alignment);
        }
        if (expected.type == PDFFormFieldDesign::Type::CheckBox || expected.type == PDFFormFieldDesign::Type::RadioButton)
        {
            QCOMPARE(read->exportValue, expected.exportValue);
            QCOMPARE(read->checkStyle, expected.checkStyle);
        }
        if (expected.type == PDFFormFieldDesign::Type::Text)
        {
            QCOMPARE(read->maxLength, expected.maxLength);
        }
    }

    // Default resources of the form have the standard fonts
    const PDFDictionary* acroForm = result.getDictionaryFromObject(result.getCatalog()->getFormObject());
    const PDFDictionary* resources = result.getDictionaryFromObject(acroForm->get("DR"));
    const PDFDictionary* fonts = resources ? result.getDictionaryFromObject(resources->get("Font")) : nullptr;
    QVERIFY(fonts);
    QVERIFY(fonts->hasKey("Helv"));
    QVERIFY(fonts->hasKey("ZaDb"));
}

void FormDesignerTest::roundTripThroughFile()
{
    PDFDocument document = createDocument(2);
    PDFDocumentBuilder builder(&document);
    PDFFormFieldDesign text = createDesign(PDFFormFieldDesign::Type::Text, "Notes", QRectF(50, 50, 300, 80), 1);
    text.multiline = true;
    text.value = "Line one\nLine two";
    text.backgroundColor = QColor(255, 255, 200);
    text.borderStyle = PDFFormFieldDesign::BorderStyle::Dashed;
    const PDFObjectReference widget = PDFFormDesigner::createField(&builder, text);
    PDFDocument result = build(builder);

    PDFDocument reopened = reopen(result);
    QCOMPARE(reopened.getCatalog()->getPageCount(), size_t(2));
    QCOMPARE(getAnnotations(reopened, 1).size(), size_t(1));
    QVERIFY(getAnnotations(reopened, 0).empty());

    std::optional<PDFFormFieldDesign> read = PDFFormDesigner::readField(&reopened, getAnnotations(reopened, 1).front());
    QVERIFY(read);
    QCOMPARE(read->pageIndex, PDFInteger(1));
    QCOMPARE(read->multiline, true);
    QCOMPARE(read->value, text.value);
    QCOMPARE(read->borderStyle, PDFFormFieldDesign::BorderStyle::Dashed);
    QCOMPARE(read->backgroundColor.rgb(), text.backgroundColor.rgb());
    Q_UNUSED(widget);

    // Both lines are in the appearance stream
    const QByteArray content = getAppearanceContent(reopened, getAnnotations(reopened, 1).front());
    QVERIFY(content.contains("/Tx BMC"));
    QVERIFY(content.contains(QByteArray("Line one").toHex()));
    QVERIFY(content.contains(QByteArray("Line two").toHex()));
}

void FormDesignerTest::radioGroup()
{
    PDFDocument document = createDocument();
    PDFDocumentBuilder builder(&document);

    std::vector<PDFObjectReference> widgets;
    for (const QString& value : { QString("Small"), QString("Medium"), QString("Large") })
    {
        PDFFormFieldDesign radio = createDesign(PDFFormFieldDesign::Type::RadioButton, "Size", QRectF(100 + widgets.size() * 30, 600, 12, 12));
        radio.exportValue = value;
        radio.checked = value == "Medium";
        widgets.push_back(PDFFormDesigner::createField(&builder, radio));
    }

    PDFDocument result = build(builder);
    QCOMPARE(getFormFields(result).size(), size_t(1));
    PDFForm form = parseForm(result);
    QCOMPARE(form.getFormFields().size(), size_t(1));
    QCOMPARE(form.getFormFields().front()->getChildFields().size(), size_t(3));
    QVERIFY(form.getFormFields().front()->getValue().isName());
    QCOMPARE(form.getFormFields().front()->getValue().getString(), QByteArray("Medium"));
    QCOMPARE(PDFFormDesigner::getRadioGroupExportValues(&result.getStorage(), "Size"), QStringList({ "Small", "Medium", "Large" }));

    QVERIFY(!PDFFormDesigner::readField(&result, widgets[0])->checked);
    QVERIFY(PDFFormDesigner::readField(&result, widgets[1])->checked);
    QVERIFY(!PDFFormDesigner::readField(&result, widgets[2])->checked);

    // Checking the third button unchecks the second one
    PDFDocumentBuilder builder2(&result);
    PDFFormFieldDesign large = *PDFFormDesigner::readField(&result, widgets[2]);
    large.checked = true;
    QVERIFY(PDFFormDesigner::updateField(&builder2, widgets[2], large));
    PDFDocument result2 = build(builder2);
    QVERIFY(!PDFFormDesigner::readField(&result2, widgets[1])->checked);
    QVERIFY(PDFFormDesigner::readField(&result2, widgets[2])->checked);
    QCOMPARE(parseForm(result2).getFormFields().front()->getValue().getString(), QByteArray("Large"));

    // A new radio button of another name and a name used by a text field
    PDFDocumentBuilder builder3(&result2);
    PDFFormDesigner::createField(&builder3, createDesign(PDFFormFieldDesign::Type::Text, "Color", QRectF(100, 500, 100, 20)));
    PDFFormFieldDesign color = createDesign(PDFFormFieldDesign::Type::RadioButton, "Color", QRectF(100, 450, 12, 12));
    const PDFObjectReference colorWidget = PDFFormDesigner::createField(&builder3, color);
    PDFDocument result3 = build(builder3);
    QCOMPARE(PDFFormDesigner::getFieldName(&result3.getStorage(), colorWidget), QString("Color1"));
    QVERIFY(PDFFormDesigner::isNameUsedByOtherType(&result3.getStorage(), "Color", PDFFormFieldDesign::Type::RadioButton));
    QVERIFY(!PDFFormDesigner::isNameUsedByOtherType(&result3.getStorage(), "Size", PDFFormFieldDesign::Type::RadioButton));
    QVERIFY(PDFFormDesigner::isNameUsedByOtherType(&result3.getStorage(), "Size", PDFFormFieldDesign::Type::Text));
    QVERIFY(!PDFFormDesigner::isNameUsedByOtherType(&result3.getStorage(), "Size", PDFFormFieldDesign::Type::Text, widgets[0]));
}

void FormDesignerTest::moveRadioButtonToOtherGroup()
{
    PDFDocument document = createDocument();
    PDFDocumentBuilder builder(&document);
    PDFFormFieldDesign a = createDesign(PDFFormFieldDesign::Type::RadioButton, "GroupA", QRectF(100, 600, 12, 12));
    a.exportValue = "One";
    const PDFObjectReference widgetA = PDFFormDesigner::createField(&builder, a);
    PDFFormFieldDesign b = createDesign(PDFFormFieldDesign::Type::RadioButton, "GroupB", QRectF(140, 600, 12, 12));
    b.exportValue = "Two";
    const PDFObjectReference widgetB = PDFFormDesigner::createField(&builder, b);
    PDFDocument result = build(builder);
    QCOMPARE(getFormFields(result).size(), size_t(2));

    // Button B joins the group A, its empty group is removed
    PDFDocumentBuilder builder2(&result);
    PDFFormFieldDesign moved = *PDFFormDesigner::readField(&result, widgetB);
    moved.name = "GroupA";
    QVERIFY(PDFFormDesigner::updateField(&builder2, widgetB, moved));
    PDFDocument result2 = build(builder2);
    QCOMPARE(getFormFields(result2).size(), size_t(1));
    QCOMPARE(PDFFormDesigner::getRadioGroupExportValues(&result2.getStorage(), "GroupA"), QStringList({ "One", "Two" }));
    QCOMPARE(PDFFormDesigner::getFieldName(&result2.getStorage(), widgetB), QString("GroupA"));
    QCOMPARE(PDFFormDesigner::getFieldName(&result2.getStorage(), widgetA), QString("GroupA"));
    QCOMPARE(parseForm(result2).getFormFields().front()->getChildFields().size(), size_t(2));
}

void FormDesignerTest::updateAndRename()
{
    PDFDocument document = createDocument();
    PDFDocumentBuilder builder(&document);
    const PDFObjectReference first = PDFFormDesigner::createField(&builder, createDesign(PDFFormFieldDesign::Type::Text, "First", QRectF(100, 700, 200, 20)));
    const PDFObjectReference second = PDFFormDesigner::createField(&builder, createDesign(PDFFormFieldDesign::Type::Text, "Second", QRectF(100, 650, 200, 20)));
    PDFDocument result = build(builder);

    PDFDocumentBuilder builder2(&result);
    PDFFormFieldDesign design = *PDFFormDesigner::readField(&result, second);

    // Name of another field can't be used, the type can't be changed
    design.name = "First";
    QVERIFY(!PDFFormDesigner::updateField(&builder2, second, design));
    design.name = "Second";
    design.type = PDFFormFieldDesign::Type::CheckBox;
    QVERIFY(!PDFFormDesigner::updateField(&builder2, second, design));
    design.type = PDFFormFieldDesign::Type::Text;

    design.name = "Renamed";
    design.readOnly = true;
    design.password = true;
    design.value = "secret";
    design.textColor = QColor(200, 0, 0);
    design.visibility = PDFFormFieldDesign::Visibility::VisibleNoPrint;
    QVERIFY(PDFFormDesigner::updateField(&builder2, second, design));
    PDFDocument result2 = build(builder2);

    std::optional<PDFFormFieldDesign> read = PDFFormDesigner::readField(&result2, second);
    QCOMPARE(read->name, QString("Renamed"));
    QVERIFY(read->readOnly);
    QVERIFY(read->password);
    QCOMPARE(read->visibility, PDFFormFieldDesign::Visibility::VisibleNoPrint);
    QCOMPARE(read->textColor.rgb(), QColor(200, 0, 0).rgb());
    QCOMPARE(PDFFormDesigner::getFieldNames(&result2.getStorage()), QStringList({ "First", "Renamed" }));

    // Password is drawn as asterisks
    const QByteArray content = getAppearanceContent(result2, second);
    QVERIFY(!content.contains(QByteArray("secret").toHex()));
    QVERIFY(content.contains(QByteArray("******").toHex()));
    Q_UNUSED(first);
}

void FormDesignerTest::formatScripts()
{
    PDFDocument document = createDocument();
    PDFDocumentBuilder builder(&document);

    struct Case
    {
        PDFFormFieldDesign::Format format;
        PDFFormFieldFormat::Function function;
    };

    const std::vector<Case> cases = {
        { PDFFormFieldDesign::Format::Number, PDFFormFieldFormat::Function::NumberFormat },
        { PDFFormFieldDesign::Format::Percent, PDFFormFieldFormat::Function::PercentFormat },
        { PDFFormFieldDesign::Format::Date, PDFFormFieldFormat::Function::DateFormat },
        { PDFFormFieldDesign::Format::Time, PDFFormFieldFormat::Function::DateFormat },
        { PDFFormFieldDesign::Format::ZipCode, PDFFormFieldFormat::Function::SpecialFormat },
        { PDFFormFieldDesign::Format::Phone, PDFFormFieldFormat::Function::SpecialFormat },
        { PDFFormFieldDesign::Format::SocialSecurityNumber, PDFFormFieldFormat::Function::SpecialFormat }
    };

    std::vector<PDFObjectReference> widgets;
    for (size_t i = 0; i < cases.size(); ++i)
    {
        PDFFormFieldDesign design = createDesign(PDFFormFieldDesign::Type::Text, QString("F%1").arg(i), QRectF(100, 700 - 30 * i, 100, 20));
        design.format = cases[i].format;
        design.decimals = 3;
        design.dateFormat = "yyyy-mm-dd";
        widgets.push_back(PDFFormDesigner::createField(&builder, design));
    }
    PDFDocument result = build(builder);
    PDFForm form = parseForm(result);

    for (size_t i = 0; i < cases.size(); ++i)
    {
        const PDFFormField* field = form.getFormFields()[i].data();
        PDFFormFieldFormat format = PDFFormFieldFormat::parse(field->getAction(PDFAnnotationAdditionalActions::FormFieldFormatted));
        PDFFormFieldFormat keystroke = PDFFormFieldFormat::parse(field->getAction(PDFAnnotationAdditionalActions::FormFieldModified));
        QCOMPARE(format.getFunction(), cases[i].function);
        QVERIFY(keystroke.isKeystroke());

        std::optional<PDFFormFieldDesign> read = PDFFormDesigner::readField(&result, widgets[i]);
        QCOMPARE(read->format, cases[i].format);
    }

    QCOMPARE(PDFFormDesigner::readField(&result, widgets[0])->decimals, 3);
    QCOMPARE(PDFFormDesigner::readField(&result, widgets[2])->dateFormat, QString("yyyy-mm-dd"));
    QCOMPARE(PDFFormFieldFormat::parse(form.getFormFields()[2]->getAction(PDFAnnotationAdditionalActions::FormFieldFormatted)).format("2026-12-06").text, QString("2026-12-06"));

    // Removal of the format removes only the format scripts
    PDFDocumentBuilder builder2(&result);
    PDFFormFieldDesign design = *PDFFormDesigner::readField(&result, widgets[0]);
    design.format = PDFFormFieldDesign::Format::None;
    QVERIFY(PDFFormDesigner::updateField(&builder2, widgets[0], design));
    PDFDocument result2 = build(builder2);
    const PDFDictionary* dictionary = result2.getDictionaryFromObject(result2.getObjectByReference(widgets[0]));
    QVERIFY(!dictionary->hasKey("AA"));
    QCOMPARE(PDFFormDesigner::readField(&result2, widgets[0])->format, PDFFormFieldDesign::Format::None);
}

void FormDesignerTest::removeWidgets()
{
    PDFDocument document = createDocument();
    PDFDocumentBuilder builder(&document);
    const PDFObjectReference text = PDFFormDesigner::createField(&builder, createDesign(PDFFormFieldDesign::Type::Text, "Text", QRectF(100, 700, 100, 20)));
    PDFFormFieldDesign radio = createDesign(PDFFormFieldDesign::Type::RadioButton, "Group", QRectF(100, 600, 12, 12));
    const PDFObjectReference radio1 = PDFFormDesigner::createField(&builder, radio);
    radio.exportValue = "Choice2";
    radio.rect.translate(30, 0);
    const PDFObjectReference radio2 = PDFFormDesigner::createField(&builder, radio);
    PDFDocument result = build(builder);
    QCOMPARE(getAnnotations(result, 0).size(), size_t(3));
    QCOMPARE(getFormFields(result).size(), size_t(2));

    PDFDocumentBuilder builder2(&result);
    PDFFormDesigner::removeWidgets(&builder2, { text, radio1 });
    PDFDocument result2 = build(builder2);
    QCOMPARE(getAnnotations(result2, 0), std::vector<PDFObjectReference>({ radio2 }));
    QCOMPARE(getFormFields(result2).size(), size_t(1));
    QCOMPARE(PDFFormDesigner::getRadioGroupExportValues(&result2.getStorage(), "Group"), QStringList({ "Choice2" }));
    QVERIFY(result2.getObjectByReference(text).isNull());

    // The last button removes the group
    PDFDocumentBuilder builder3(&result2);
    PDFFormDesigner::removeWidgets(&builder3, { radio2 });
    PDFDocument result3 = build(builder3);
    QVERIFY(getAnnotations(result3, 0).empty());
    QVERIFY(getFormFields(result3).empty());
    QVERIFY(PDFFormDesigner::getFieldNames(&result3.getStorage()).isEmpty());

    // Document is valid after writing
    PDFDocument reopened = reopen(result3);
    QCOMPARE(reopened.getCatalog()->getPageCount(), size_t(1));
}

void FormDesignerTest::removeHierarchicalField()
{
    // Field "Address" with the children "Street" (two widgets on two pages) and "City"
    PDFDocument document = createDocument(2);
    PDFDocumentBuilder builder(&document);
    const std::vector<PDFObjectReference> pages = builder.getPages();

    auto createWidget = [&](PDFObjectReference parent, PDFObjectReference page, QRectF rect)
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Type");
        factory << WrapName("Annot");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Subtype");
        factory << WrapName("Widget");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Parent");
        factory << parent;
        factory.endDictionaryItem();
        factory.beginDictionaryItem("P");
        factory << page;
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Rect");
        factory << rect;
        factory.endDictionaryItem();
        factory.endDictionary();
        const PDFObjectReference widget = builder.addObject(factory.takeObject());

        PDFObjectFactory annots;
        annots.beginDictionary();
        annots.beginDictionaryItem("Annots");
        annots << std::vector<PDFObjectReference>{ widget };
        annots.endDictionaryItem();
        annots.endDictionary();
        builder.appendTo(page, annots.takeObject());
        return widget;
    };

    auto createField = [&](PDFObjectReference parent, const char* name, bool terminal)
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("T");
        factory << QString(name);
        factory.endDictionaryItem();
        if (terminal)
        {
            factory.beginDictionaryItem("FT");
            factory << WrapName("Tx");
            factory.endDictionaryItem();
        }
        if (parent.isValid())
        {
            factory.beginDictionaryItem("Parent");
            factory << parent;
            factory.endDictionaryItem();
        }
        factory.endDictionary();
        return builder.addObject(factory.takeObject());
    };

    const PDFObjectReference address = createField(PDFObjectReference(), "Address", false);
    const PDFObjectReference street = createField(address, "Street", true);
    const PDFObjectReference city = createField(address, "City", true);
    const PDFObjectReference street1 = createWidget(street, pages[0], QRectF(100, 700, 200, 20));
    const PDFObjectReference street2 = createWidget(street, pages[1], QRectF(100, 700, 200, 20));
    const PDFObjectReference cityWidget = createWidget(city, pages[0], QRectF(100, 650, 200, 20));

    auto setKids = [&](PDFObjectReference field, std::vector<PDFObjectReference> kids)
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Kids");
        factory << kids;
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(field, factory.takeObject());
    };
    setKids(address, { street, city });
    setKids(street, { street1, street2 });
    setKids(city, { cityWidget });
    builder.setCatalogAcroForm(builder.createAcroForm({ address }));
    PDFDocument result = build(builder);

    QCOMPARE(PDFFormDesigner::getFieldNames(&result.getStorage()), QStringList({ "Address.Street", "Address.City" }));
    QCOMPARE(PDFFormDesigner::getFieldName(&result.getStorage(), street2), QString("Address.Street"));
    QCOMPARE(PDFFormDesigner::readField(&result, street2)->pageIndex, PDFInteger(1));

    PDFDocumentBuilder builder2(&result);
    PDFFormDesigner::removeWidgets(&builder2, { street1 });
    PDFDocument result2 = build(builder2);
    QCOMPARE(PDFFormDesigner::getFieldNames(&result2.getStorage()), QStringList({ "Address.Street", "Address.City" }));

    PDFDocumentBuilder builder3(&result2);
    PDFFormDesigner::removeWidgets(&builder3, { street2, cityWidget });
    PDFDocument result3 = build(builder3);
    QVERIFY(PDFFormDesigner::getFieldNames(&result3.getStorage()).isEmpty());
    QVERIFY(getFormFields(result3).empty());
    QVERIFY(getAnnotations(result3, 0).empty());
    QVERIFY(getAnnotations(result3, 1).empty());
}

void FormDesignerTest::moveAndResize()
{
    PDFDocument document = createDocument();
    PDFDocumentBuilder builder(&document);
    PDFFormFieldDesign design = createDesign(PDFFormFieldDesign::Type::Text, "Name", QRectF(100, 700, 200, 20));
    design.value = "Value";
    const PDFObjectReference widget = PDFFormDesigner::createField(&builder, design);
    PDFDocument result = build(builder);

    const PDFDictionary* oldDictionary = result.getDictionaryFromObject(result.getObjectByReference(widget));
    const PDFObject oldAppearance = oldDictionary->get("AP");

    // Move keeps the appearance
    PDFDocumentBuilder builder2(&result);
    QVERIFY(PDFFormDesigner::setWidgetRectangle(&builder2, widget, QRectF(150, 600, 200, 20)));
    PDFDocument result2 = build(builder2);
    QCOMPARE(PDFFormDesigner::readField(&result2, widget)->rect, QRectF(150, 600, 200, 20));
    const PDFDictionary* movedDictionary = result2.getDictionaryFromObject(result2.getObjectByReference(widget));
    QVERIFY(movedDictionary->get("AP") == oldAppearance);

    // Resize creates the appearance of the new size
    PDFDocumentBuilder builder3(&result2);
    QVERIFY(PDFFormDesigner::setWidgetRectangle(&builder3, widget, QRectF(150, 600, 300, 40)));
    PDFDocument result3 = build(builder3);
    const PDFDictionary* resizedDictionary = result3.getDictionaryFromObject(result3.getObjectByReference(widget));
    QVERIFY(!(resizedDictionary->get("AP") == oldAppearance));
    const PDFDictionary* appearance = result3.getDictionaryFromObject(resizedDictionary->get("AP"));
    const PDFObject& normal = result3.getObject(appearance->get("N"));
    QVERIFY(normal.isStream());
    PDFDocumentDataLoaderDecorator loader(&result3);
    QCOMPARE(loader.readRectangle(normal.getStream()->getDictionary()->get("BBox"), QRectF()), QRectF(0, 0, 300, 40));
    QVERIFY(!PDFFormDesigner::setWidgetRectangle(&builder3, widget, QRectF()));
}

void FormDesignerTest::duplicate()
{
    PDFDocument document = createDocument();
    PDFDocumentBuilder builder(&document);
    const PDFObjectReference text = PDFFormDesigner::createField(&builder, createDesign(PDFFormFieldDesign::Type::Text, "Text1", QRectF(100, 700, 100, 20)));
    PDFFormFieldDesign radio = createDesign(PDFFormFieldDesign::Type::RadioButton, "Group", QRectF(100, 600, 12, 12));
    const PDFObjectReference radioWidget = PDFFormDesigner::createField(&builder, radio);

    const PDFObjectReference textCopy = PDFFormDesigner::duplicateWidget(&builder, text, QPointF(0, -30));
    const PDFObjectReference radioCopy = PDFFormDesigner::duplicateWidget(&builder, radioWidget, QPointF(30, 0));
    PDFDocument result = build(builder);

    QCOMPARE(PDFFormDesigner::getFieldName(&result.getStorage(), textCopy), QString("Text2"));
    QCOMPARE(PDFFormDesigner::readField(&result, textCopy)->rect, QRectF(100, 670, 100, 20));
    QCOMPARE(PDFFormDesigner::getFieldName(&result.getStorage(), radioCopy), QString("Group"));
    QCOMPARE(PDFFormDesigner::getRadioGroupExportValues(&result.getStorage(), "Group"), QStringList({ "Choice1", "Choice2" }));
    QCOMPARE(getAnnotations(result, 0).size(), size_t(4));
}

void FormDesignerTest::uniqueNamesAndSanitize()
{
    QCOMPARE(PDFFormDesigner::sanitizeName("  Name.First  "), QString("Name_First"));
    QCOMPARE(PDFFormDesigner::sanitizeName("A\tB"), QString("AB"));

    PDFDocument document = createDocument();
    PDFDocumentBuilder builder(&document);
    QCOMPARE(PDFFormDesigner::getUniqueName(builder.getStorage(), "Text"), QString("Text1"));
    PDFFormDesigner::createField(&builder, createDesign(PDFFormFieldDesign::Type::Text, QString(), QRectF(100, 700, 100, 20)));
    QCOMPARE(PDFFormDesigner::getFieldNames(builder.getStorage()), QStringList({ "Text1" }));
    QCOMPARE(PDFFormDesigner::getUniqueName(builder.getStorage(), "Text"), QString("Text2"));

    // A name of an existing field gets a number
    PDFFormDesigner::createField(&builder, createDesign(PDFFormFieldDesign::Type::CheckBox, "Text1", QRectF(100, 600, 12, 12)));
    QCOMPARE(PDFFormDesigner::getFieldNames(builder.getStorage()), QStringList({ "Text1", "Text11" }));

    // Invalid design is not created
    QVERIFY(!PDFFormDesigner::createField(&builder, createDesign(PDFFormFieldDesign::Type::Text, "X", QRectF())).isValid());
    QVERIFY(!PDFFormDesigner::createField(&builder, createDesign(PDFFormFieldDesign::Type::Text, "X", QRectF(0, 0, 10, 10), 5)).isValid());
}

void FormDesignerTest::appearanceStreams()
{
    PDFDocument document = createDocument();
    PDFDocumentBuilder builder(&document);

    PDFFormFieldDesign checkBox = createDesign(PDFFormFieldDesign::Type::CheckBox, "Check", QRectF(100, 700, 12, 12));
    checkBox.exportValue = "Approved value";
    const PDFObjectReference checkWidget = PDFFormDesigner::createField(&builder, checkBox);

    PDFFormFieldDesign comb = createDesign(PDFFormFieldDesign::Type::Text, "Zip", QRectF(100, 650, 100, 20));
    comb.maxLength = 5;
    comb.comb = true;
    comb.value = "19101";
    const PDFObjectReference combWidget = PDFFormDesigner::createField(&builder, comb);

    PDFFormFieldDesign button = createDesign(PDFFormFieldDesign::Type::PushButton, "Print", QRectF(100, 600, 72, 22));
    button.caption = "Print";
    button.buttonAction = PDFFormFieldDesign::ButtonAction::Print;
    const PDFObjectReference buttonWidget = PDFFormDesigner::createField(&builder, button);

    PDFDocument result = build(builder);

    // Check box has the "on" state named by the export value and the "off" state
    QByteArray checkedContent = getAppearanceContent(result, checkWidget, "Approved_value");
    QByteArray uncheckedContent = getAppearanceContent(result, checkWidget, "Off");
    QVERIFY(!checkedContent.isEmpty());
    QVERIFY(!uncheckedContent.isEmpty());
    QVERIFY(checkedContent.size() > uncheckedContent.size());
    QCOMPARE(PDFFormDesigner::readField(&result, checkWidget)->exportValue, QString("Approved_value"));

    // Comb field - each character in its cell, lines between the cells
    const QByteArray combContent = getAppearanceContent(result, combWidget);
    QCOMPARE(combContent.count(" Tm\n"), qsizetype(5));
    QVERIFY(combContent.contains("20 0 m 20 20 l S"));

    // Button has the normal and the down appearance and the action
    const PDFDictionary* buttonDictionary = result.getDictionaryFromObject(result.getObjectByReference(buttonWidget));
    const PDFDictionary* buttonAppearance = result.getDictionaryFromObject(buttonDictionary->get("AP"));
    QVERIFY(buttonAppearance->hasKey("N"));
    QVERIFY(buttonAppearance->hasKey("D"));
    QVERIFY(getAppearanceContent(result, buttonWidget).contains(QByteArray("Print").toHex()));
    const PDFDictionary* action = result.getDictionaryFromObject(buttonDictionary->get("A"));
    QVERIFY(action);
    PDFDocumentDataLoaderDecorator loader(&result);
    QCOMPARE(loader.readNameFromDictionary(action, "N"), QByteArray("Print"));
}

void FormDesignerTest::rotatedPage()
{
    PDFDocument document = createDocument(1, QByteArray(), 90);
    PDFDocumentBuilder builder(&document);
    PDFFormFieldDesign design = createDesign(PDFFormFieldDesign::Type::Text, "Rotated", QRectF(100, 100, 20, 200));
    design.value = "Text";
    const PDFObjectReference widget = PDFFormDesigner::createField(&builder, design);
    PDFDocument result = build(builder);

    const PDFDictionary* dictionary = result.getDictionaryFromObject(result.getObjectByReference(widget));
    const PDFDictionary* characteristics = result.getDictionaryFromObject(dictionary->get("MK"));
    PDFDocumentDataLoaderDecorator loader(&result);
    QCOMPARE(loader.readIntegerFromDictionary(characteristics, "R", 0), PDFInteger(90));

    // Appearance is upright on the rotated page: its box has the size of the rotated rectangle
    const PDFDictionary* appearance = result.getDictionaryFromObject(dictionary->get("AP"));
    const PDFObject& normal = result.getObject(appearance->get("N"));
    QCOMPARE(loader.readRectangle(normal.getStream()->getDictionary()->get("BBox"), QRectF()), QRectF(0, 0, 200, 20));
    QCOMPARE(loader.readNumberArray(normal.getStream()->getDictionary()->get("Matrix")), std::vector<PDFReal>({ 0, 1, -1, 0, 20, 0 }));
}

void FormDesignerTest::existingFormIsKept()
{
    PDFDocument document = createDocument();
    PDFDocumentBuilder builder(&document);
    const PDFObjectReference signature = builder.createSignatureField("ExistingSignature", PDFObjectReference(), builder.getPages().front());
    PDFDocument withSignature = build(builder);

    PDFDocumentBuilder builder2(&withSignature);
    PDFFormDesigner::createField(&builder2, createDesign(PDFFormFieldDesign::Type::Text, "New", QRectF(100, 700, 100, 20)));
    PDFDocument result = build(builder2);

    QCOMPARE(PDFFormDesigner::getFieldNames(&result.getStorage()), QStringList({ "ExistingSignature", "New" }));
    const PDFDictionary* acroForm = result.getDictionaryFromObject(result.getCatalog()->getFormObject());
    PDFDocumentDataLoaderDecorator loader(&result);
    QCOMPARE(loader.readIntegerFromDictionary(acroForm, "SigFlags", 0), PDFInteger(3));
    Q_UNUSED(signature);
}

void FormDesignerTest::detectorLabelColumn()
{
    // Labels of a spec sheet in a column, without any lines (as the sample form)
    PDFFormFieldDetector::PageContent content;
    content.pageRect = QRectF(0, 0, 595, 842);

    int line = 0;
    auto addText = [&](const QString& text, qreal x, qreal baseline, qreal fontSize)
    {
        qreal position = x;
        for (const QChar character : text)
        {
            const qreal width = fontSize * 0.55;
            if (!character.isSpace())
            {
                content.characters.push_back({ character, QRectF(position, baseline - fontSize * 0.2, width, fontSize), fontSize, line });
            }
            position += width;
        }
        ++line;
    };

    addText("LIGHT FIXTURE SPEC SHEET", 50, 782, 16);
    const QStringList labels = { "Project", "Fixture Type", "Manufacturer", "Catalog Number", "Lamp / CCT", "Voltage" };
    for (int i = 0; i < labels.size(); ++i)
    {
        addText(labels[i], 50, 728 - 40 * i, 11);
    }
    addText("Date:", 300, 300, 10);

    const std::vector<PDFFormFieldDesign> designs = PDFFormFieldDetector::detect(content, 0);
    QCOMPARE(designs.size(), size_t(labels.size() + 1));
    for (int i = 0; i < labels.size(); ++i)
    {
        QCOMPARE(designs[i].type, PDFFormFieldDesign::Type::Text);
        QCOMPARE(designs[i].name, labels[i]);
        QVERIFY(designs[i].rect.left() > 50 + 11 * 0.55 * 14);
        QVERIFY(designs[i].rect.right() <= 545.0 + 0.1);
        QVERIFY(designs[i].rect.contains(QPointF(designs[i].rect.center().x(), 728 - 40 * i + 3)));
    }

    // Fields of a column are aligned
    QCOMPARE(designs[0].rect.left(), designs[3].rect.left());
    QCOMPARE(designs.back().name, QString("Date"));
    QCOMPARE(designs.back().format, PDFFormFieldDesign::Format::Date);
    QVERIFY(!designs.back().borderColor.isValid());
    QVERIFY(!designs.back().backgroundColor.isValid());
}

void FormDesignerTest::detectorPrimitives()
{
    PDFFormFieldDetector::PageContent content;
    content.pageRect = QRectF(0, 0, 612, 792);

    int line = 0;
    auto addText = [&](const QString& text, qreal x, qreal baseline, qreal fontSize)
    {
        qreal position = x;
        for (const QChar character : text)
        {
            const qreal width = fontSize * 0.55;
            if (!character.isSpace())
            {
                content.characters.push_back({ character, QRectF(position, baseline - fontSize * 0.2, width, fontSize), fontSize, line });
            }
            position += width;
        }
        ++line;
        return position;
    };

    // Underline with a label
    const qreal nameEnd = addText("Name:", 50, 700, 10);
    content.lines.emplace_back(nameEnd + 5, 698, 300, 698);

    // Underscores in the text
    addText("Phone: ____________", 320, 700, 10);

    // Signature line with the label below
    content.lines.emplace_back(50, 600, 250, 600);
    addText("Signature", 50, 588, 9);

    // Box with a label above
    addText("Comments", 50, 560, 10);
    content.boxes.push_back(QRectF(50, 480, 400, 70));

    // Check boxes with labels on the right
    content.boxes.push_back(QRectF(50, 440, 10, 10));
    addText("Yes", 66, 442, 10);
    content.boxes.push_back(QRectF(120, 440, 10, 10));
    addText("No", 136, 442, 10);

    // Table of 2 x 2 cells made of lines, the header row has the labels
    for (qreal y : { 300.0, 330.0, 360.0 })
    {
        content.lines.emplace_back(50, y, 450, y);
    }
    for (qreal x : { 50.0, 250.0, 450.0 })
    {
        content.lines.emplace_back(x, 300, x, 360);
    }
    addText("Item", 55, 340, 10);
    addText("Quantity", 255, 340, 10);

    // Separator of the page and a text with an underline under it - not fields
    content.lines.emplace_back(36, 250, 576, 250);
    addText("Underlined heading", 50, 202, 12);
    content.lines.emplace_back(50, 199, 160, 199);

    const std::vector<PDFFormFieldDesign> designs = PDFFormFieldDetector::detect(content, 0);
    auto find = [&designs](const QString& name) -> const PDFFormFieldDesign*
    {
        for (const PDFFormFieldDesign& design : designs)
        {
            if (design.name == name)
            {
                return &design;
            }
        }
        return nullptr;
    };

    const PDFFormFieldDesign* name = find("Name");
    QVERIFY(name);
    QCOMPARE(name->type, PDFFormFieldDesign::Type::Text);
    QVERIFY(qAbs(name->rect.left() - (nameEnd + 5)) < 0.1);
    QVERIFY(qAbs(name->rect.right() - 300) < 0.1);
    QVERIFY(name->rect.top() >= 698);

    const PDFFormFieldDesign* phone = find("Phone");
    QVERIFY(phone);
    QVERIFY(phone->rect.left() > 320 + 6 * 5.5 - 1);

    const PDFFormFieldDesign* signature = find("Signature");
    QVERIFY(signature);
    QCOMPARE(signature->type, PDFFormFieldDesign::Type::Signature);

    const PDFFormFieldDesign* comments = find("Comments");
    QVERIFY(comments);
    QVERIFY(comments->multiline);
    QVERIFY(QRectF(50, 480, 400, 70).contains(comments->rect));

    const PDFFormFieldDesign* yes = find("Yes");
    const PDFFormFieldDesign* no = find("No");
    QVERIFY(yes && no);
    QCOMPARE(yes->type, PDFFormFieldDesign::Type::CheckBox);
    QCOMPARE(no->type, PDFFormFieldDesign::Type::CheckBox);
    QCOMPARE(yes->rect, QRectF(50, 440, 10, 10));

    // Cells of the table below the header are fields named by the header
    const PDFFormFieldDesign* item = find("Item");
    const PDFFormFieldDesign* quantity = find("Quantity");
    QVERIFY(item && quantity);
    QVERIFY(QRectF(50, 300, 200, 30).contains(item->rect));
    QVERIFY(QRectF(250, 300, 200, 30).contains(quantity->rect));

    // Nothing at the separator and at the underlined heading
    for (const PDFFormFieldDesign& design : designs)
    {
        QVERIFY2(design.rect.top() > 255 || design.rect.bottom() < 245 || design.rect.width() < 500, qPrintable(design.name));
        QVERIFY2(!design.rect.intersects(QRectF(50, 199, 110, 14)), qPrintable(design.name));
    }
    QCOMPARE(designs.size(), size_t(8));
}

void FormDesignerTest::detectorTransformedContent_data()
{
    QTest::addColumn<QByteArray>("transformation");
    QTest::addColumn<bool>("isTextFlipped");

    QTest::newRow("shifted") << QByteArray("1 0 0 1 40 30 cm") << false;
    QTest::newRow("scaled") << QByteArray("0.1 0 0 0.1 0 0 cm 10 0 0 10 400 300 cm") << false;
    QTest::newRow("flipped") << QByteArray("0.75 0 0 -0.75 0 792 cm") << true;
}

void FormDesignerTest::detectorTransformedContent()
{
    QFETCH(QByteArray, transformation);
    QFETCH(bool, isTextFlipped);

    // Many programs scale or flip the whole page, the fields must be found at the drawn places
    const QByteArray text = isTextFlipped ? QByteArray("BT /F1 10 Tf 1 0 0 -1 %1 %2 Tm (%3) Tj ET\n") : QByteArray("BT /F1 10 Tf 1 0 0 1 %1 %2 Tm (%3) Tj ET\n");
    auto drawText = [&text](int x, int y, const char* string) { return QString::fromLatin1(text).arg(x).arg(y).arg(QLatin1String(string)).toLatin1(); };

    const QByteArray content = transformation + "\n" + drawText(50, 600, "Name:") + "0.5 w 90 " + (isTextFlipped ? "602" : "598") + " m 300 " + (isTextFlipped ? "602" : "598") + " l S\n" +
                               drawText(66, 502, "Approved") + "50 500 12 12 re S\n";

    QTransform matrix;
    if (isTextFlipped)
    {
        matrix = QTransform(0.75, 0, 0, -0.75, 0, 792);
    }
    else
    {
        matrix = QTransform::fromTranslate(40, 30);
    }

    PDFDocument document = createDocument(1, content);

    PDFCMSGeneric cms;
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    PDFModifiedDocument modifiedDocument(&document, &activity);
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);
    fontCache.setCacheShrinkEnabled(nullptr, false);

    const std::vector<PDFFormFieldDesign> designs = PDFFormFieldDetector::detect(&document, 0, &fontCache, &iccProfileCache, &cms, &activity, PDFMeshQualitySettings());

    QRectF nameRect;
    QRectF approvedRect;
    for (const PDFFormFieldDesign& design : designs)
    {
        if (design.name == "Name")
        {
            nameRect = design.rect;
        }
        else if (design.name == "Approved")
        {
            approvedRect = design.rect;
        }
    }

    // Text field stands on the line, the check box is in the drawn box
    const QRectF line = matrix.mapRect(QRectF(90, isTextFlipped ? 602 : 598, 210, 0.01));
    QVERIFY(nameRect.isValid());
    QVERIFY2(qAbs(nameRect.top() - line.center().y()) < 4.0, qPrintable(QString::number(nameRect.top())));
    QVERIFY2(nameRect.left() > line.left() - 3.0 && nameRect.right() < line.right() + 3.0 && nameRect.width() > line.width() * 0.8, qPrintable(QString::number(nameRect.width())));

    const QRectF box = matrix.mapRect(QRectF(50, 500, 12, 12));
    QVERIFY(approvedRect.isValid());
    QVERIFY(box.adjusted(-2, -2, 2, 2).contains(approvedRect));
}

void FormDesignerTest::detectorDocument()
{
    // The same kinds of places drawn in a real content stream
    const QByteArray content =
        "BT /F1 10 Tf 50 700 Td (Name:) Tj ET\n"
        "0.5 w 90 698 m 300 698 l S\n"
        "BT /F1 10 Tf 320 700 Td (Date: ______________) Tj ET\n"
        "BT /F1 10 Tf 66 642 Td (Approved) Tj ET\n"
        "50 640 10 10 re S\n"
        "BT /F1 10 Tf 50 590 Td (Remarks) Tj ET\n"
        "50 500 400 80 re S\n"
        "1 1 1 rg 50 450 200 0.5 re f\n"
        "0 0 0 rg 50 400 100 1 re f\n"
        "BT /F1 10 Tf 50 402 Td (Signature) Tj ET\n";

    PDFDocument document = createDocument(1, content);

    PDFCMSGeneric cms;
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    PDFModifiedDocument modifiedDocument(&document, &activity);
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);
    fontCache.setCacheShrinkEnabled(nullptr, false);

    const PDFFormFieldDetector::PageContent pageContent = PDFFormFieldDetector::readPage(&document, 0, &fontCache, &iccProfileCache, &cms, &activity, PDFMeshQualitySettings());
    QVERIFY(!pageContent.characters.empty());
    QVERIFY(pageContent.boxes.size() >= 2);

    const std::vector<PDFFormFieldDesign> designs = PDFFormFieldDetector::detect(pageContent, 0);
    QStringList names;
    for (const PDFFormFieldDesign& design : designs)
    {
        names << design.name;
    }
    QVERIFY2(names.contains("Name"), qPrintable(names.join(", ")));
    QVERIFY2(names.contains("Date"), qPrintable(names.join(", ")));
    QVERIFY2(names.contains("Approved"), qPrintable(names.join(", ")));
    QVERIFY2(names.contains("Remarks"), qPrintable(names.join(", ")));

    // White line is not a line to write on, the filled rectangle with a label above it is
    for (const PDFFormFieldDesign& design : designs)
    {
        QVERIFY2(!design.rect.intersects(QRectF(50, 449, 200, 8)), qPrintable(design.name));
    }

    // Detected fields are created in the document
    PDFDocumentBuilder builder(&document);
    for (const PDFFormFieldDesign& design : designs)
    {
        QVERIFY(PDFFormDesigner::createField(&builder, design).isValid());
    }
    PDFDocument result = build(builder);
    QCOMPARE(PDFFormDesigner::getWidgets(&result, 0).size(), designs.size());

    // Second detection finds nothing new - places are occupied by the fields
    PDFOptionalContentActivity activity2(&result, OCUsage::View, nullptr);
    fontCache.setDocument(PDFModifiedDocument(&result, &activity2));
    iccProfileCache.setDocument(PDFModifiedDocument(&result, &activity2));
    QVERIFY(PDFFormFieldDetector::detect(&result, 0, &fontCache, &iccProfileCache, &cms, &activity2, PDFMeshQualitySettings()).empty());
}

void FormDesignerTest::detectorSkipsExistingFields()
{
    PDFFormFieldDetector::PageContent content;
    content.pageRect = QRectF(0, 0, 612, 792);
    content.boxes.push_back(QRectF(50, 480, 400, 70));
    content.boxes.push_back(QRectF(50, 400, 400, 40));
    content.occupiedAreas.push_back(QRectF(52, 482, 396, 66));

    const std::vector<PDFFormFieldDesign> designs = PDFFormFieldDetector::detect(content, 3);
    QCOMPARE(designs.size(), size_t(1));
    QCOMPARE(designs.front().pageIndex, PDFInteger(3));
    QVERIFY(QRectF(50, 400, 400, 40).contains(designs.front().rect));
    QVERIFY(designs.front().name.isEmpty());

    QCOMPARE(PDFFormFieldDetector::getNameFromLabel("  Name:  "), QString("Name"));
    QCOMPARE(PDFFormFieldDetector::getNameFromLabel("Phone #"), QString("Phone"));
    QCOMPARE(PDFFormFieldDetector::getNameFromLabel("Address (street, city)."), QString("Address (street, city)_"));
}

void FormDesignerTest::propertiesDialog()
{
    PDFDocument document = createDocument();
    PDFDocumentBuilder builder(&document);
    PDFFormFieldDesign combo = createDesign(PDFFormFieldDesign::Type::ComboBox, "Mounting", QRectF(100, 600, 150, 20));
    combo.options = QStringList{ "Pole", "Wall" };
    combo.value = "Wall";
    const PDFObjectReference comboWidget = PDFFormDesigner::createField(&builder, combo);
    PDFFormDesigner::createField(&builder, createDesign(PDFFormFieldDesign::Type::Text, "Taken", QRectF(100, 700, 100, 20)));
    PDFDocument result = build(builder);

    std::optional<PDFFormFieldDesign> design = PDFFormDesigner::readField(&result, comboWidget);
    pdfplugin::FormFieldPropertiesDialog dialog(&result.getStorage(), comboWidget, *design, nullptr);

    // Unchanged dialog returns the same design
    QCOMPARE(dialog.getDesign().options, design->options);
    QCOMPARE(dialog.getDesign().value, QString("Wall"));
    QVERIFY(dialog.validate().isEmpty());

    QLineEdit* nameEdit = dialog.findChild<QLineEdit*>("nameEdit");
    QTableWidget* items = dialog.findChild<QTableWidget*>("itemsTable");
    QComboBox* defaultItem = dialog.findChild<QComboBox*>("defaultItemCombo");
    QVERIFY(nameEdit && items && defaultItem);
    QCOMPARE(items->rowCount(), 2);

    nameEdit->setText("Taken");
    QVERIFY(!dialog.validate().isEmpty());
    nameEdit->setText("");
    QVERIFY(!dialog.validate().isEmpty());
    nameEdit->setText("Mount.Type");

    items->insertRow(2);
    items->setItem(2, 0, new QTableWidgetItem("Ceiling"));
    items->setItem(2, 1, new QTableWidgetItem("C"));
    defaultItem->setCurrentIndex(defaultItem->findData("C"));

    PDFFormFieldDesign changed = dialog.getDesign();
    QCOMPARE(changed.name, QString("Mount_Type"));
    QCOMPARE(changed.options, QStringList({ "Pole", "Wall", "Ceiling" }));
    QCOMPARE(changed.optionExportValues, QStringList({ QString(), QString(), "C" }));
    QCOMPARE(changed.value, QString("C"));
    QVERIFY(dialog.validate().isEmpty());

    // Text field page - format and limit
    pdfplugin::FormFieldPropertiesDialog textDialog(&result.getStorage(), PDFObjectReference(), PDFFormFieldDesign::createDefault(PDFFormFieldDesign::Type::Text), nullptr);
    textDialog.findChild<QLineEdit*>("nameEdit")->setText("Amount");
    QComboBox* format = textDialog.findChild<QComboBox*>("formatCombo");
    format->setCurrentIndex(format->findData(int(PDFFormFieldDesign::Format::Number)));
    textDialog.findChild<QCheckBox*>("limitCheck")->setChecked(true);
    PDFFormFieldDesign text = textDialog.getDesign();
    QCOMPARE(text.format, PDFFormFieldDesign::Format::Number);
    QCOMPARE(text.maxLength, PDFInteger(10));
    QCOMPARE(text.name, QString("Amount"));
}

void FormDesignerTest::updateKeepsExistingField()
{
    // Fields of another application, only the tooltip is changed in the properties
    PDFDocument document = createDocument();
    PDFDocumentBuilder builder(&document);
    PDFFormFieldDesign price = createDesign(PDFFormFieldDesign::Type::Text, "Price", QRectF(100, 700, 100, 20));
    price.format = PDFFormFieldDesign::Format::Number;
    const PDFObjectReference priceWidget = PDFFormDesigner::createField(&builder, price);
    const PDFObjectReference buttonWidget = PDFFormDesigner::createField(&builder, createDesign(PDFFormFieldDesign::Type::PushButton, "Link", QRectF(100, 600, 100, 20)));

    auto createScript = [](const char* script)
    {
        PDFDictionaryBuilder action;
        action.addEntry(PDFInplaceOrMemoryString("S"), PDFObject::createName("JavaScript"));
        action.addEntry(PDFInplaceOrMemoryString("JS"), PDFObject::createString(QByteArray(script)));
        return PDFObject::createDictionary(std::move(action));
    };
    PDFDictionaryBuilder actions;
    actions.addEntry(PDFInplaceOrMemoryString("F"), createScript("AFNumber_Format(2, 0, 0, 0, \"$\", true);"));
    actions.addEntry(PDFInplaceOrMemoryString("K"), createScript("AFNumber_Keystroke(2, 0, 0, 0, \"$\", true);"));
    setEntry(builder, priceWidget, "AA", PDFObject::createDictionary(std::move(actions)));
    setEntry(builder, priceWidget, "DA", PDFObject::createString(QByteArray("/Arial 9 Tf 0 g")));
    setEntry(builder, priceWidget, "V", PDFObject::createString(QByteArray("1250")));
    setEntry(builder, priceWidget, "DV", PDFObject());

    PDFDictionaryBuilder link;
    link.addEntry(PDFInplaceOrMemoryString("S"), PDFObject::createName("URI"));
    link.addEntry(PDFInplaceOrMemoryString("URI"), PDFObject::createString(QByteArray("https://example.com")));
    setEntry(builder, buttonWidget, "A", PDFObject::createDictionary(std::move(link)));
    PDFDocument result = build(builder);

    PDFDocumentBuilder builder2(&result);
    for (const PDFObjectReference widget : { priceWidget, buttonWidget })
    {
        PDFFormFieldDesign design = *PDFFormDesigner::readField(&result, widget);
        design.tooltip = "Changed";
        QVERIFY(PDFFormDesigner::updateField(&builder2, widget, design));
    }
    PDFDocument result2 = build(builder2);

    for (const auto& [widget, keys] : { std::pair<PDFObjectReference, std::vector<const char*>>{ priceWidget, { "AA", "DA", "V", "DV" } }, { buttonWidget, { "A" } } })
    {
        const PDFDictionary* oldDictionary = result.getDictionaryFromObject(result.getObjectByReference(widget));
        const PDFDictionary* newDictionary = result2.getDictionaryFromObject(result2.getObjectByReference(widget));
        QCOMPARE(PDFFormDesigner::readField(&result2, widget)->tooltip, QString("Changed"));
        for (const char* key : keys)
        {
            QVERIFY2(newDictionary->get(key) == oldDictionary->get(key), key);
        }
    }

    // Changed decimals and font size keep the currency and the font
    PDFDocumentBuilder builder3(&result2);
    PDFFormFieldDesign design = *PDFFormDesigner::readField(&result2, priceWidget);
    design.decimals = 0;
    design.fontSize = 14;
    QVERIFY(PDFFormDesigner::updateField(&builder3, priceWidget, design));
    PDFDocument result3 = build(builder3);
    const PDFForm form = parseForm(result3);
    const PDFFormFieldFormat format = PDFFormFieldFormat::parse(form.getFormFields().front()->getAction(PDFAnnotationAdditionalActions::FormFieldFormatted));
    QCOMPARE(format.format("1250").text, QString("$1,250"));
    PDFDocumentDataLoaderDecorator loader(&result3);
    const PDFDictionary* dictionary = result3.getDictionaryFromObject(result3.getObjectByReference(priceWidget));
    const QByteArray defaultAppearance = loader.readStringFromDictionary(dictionary, "DA");
    QVERIFY2(defaultAppearance.contains("/Arial 14"), defaultAppearance.constData());
}

void FormDesignerTest::namesOfNestedFields()
{
    // Fields "Form.Page1.Name" and "Form.Page1.Other", as the forms of Designer have them
    PDFDocument document = createDocument();
    PDFDocumentBuilder builder(&document);
    const PDFObjectReference name = PDFFormDesigner::createField(&builder, createDesign(PDFFormFieldDesign::Type::Text, "Name", QRectF(100, 700, 100, 20)));
    const PDFObjectReference other = PDFFormDesigner::createField(&builder, createDesign(PDFFormFieldDesign::Type::Text, "Other", QRectF(100, 650, 100, 20)));

    auto createNode = [&builder](const char* nodeName, const std::vector<PDFObjectReference>& kids)
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("T");
        factory << QString(nodeName);
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Kids");
        factory << kids;
        factory.endDictionaryItem();
        factory.endDictionary();
        const PDFObjectReference node = builder.addObject(factory.takeObject());
        for (const PDFObjectReference kid : kids)
        {
            setEntry(builder, kid, "Parent", PDFObject::createReference(node));
        }
        return node;
    };
    const PDFObjectReference root = createNode("Form", { createNode("Page1", { name, other }) });
    PDFArrayBuilder fields;
    fields.appendItem(PDFObject::createReference(root));
    setFormEntry(builder, "Fields", PDFObject::createArray(std::move(fields)));

    // A new field can't have the name of the parent field
    const PDFObjectReference form = PDFFormDesigner::createField(&builder, createDesign(PDFFormFieldDesign::Type::Text, "Form", QRectF(100, 600, 100, 20)));
    PDFFormDesigner::createField(&builder, createDesign(PDFFormFieldDesign::Type::Text, "Root", QRectF(100, 550, 100, 20)));
    PDFDocument result = build(builder);
    QCOMPARE(PDFFormDesigner::getFieldName(&result.getStorage(), name), QString("Form.Page1.Name"));
    QVERIFY(PDFFormDesigner::getFieldName(&result.getStorage(), form) != QString("Form"));
    QCOMPARE(PDFFormDesigner::getSiblingFieldName(&result.getStorage(), name, "Renamed"), QString("Form.Page1.Renamed"));

    // Name is compared with the fields of the same parent
    QVERIFY(PDFFormDesigner::isNameUsedByOtherType(&result.getStorage(), "Other", PDFFormFieldDesign::Type::Text, name));
    QVERIFY(!PDFFormDesigner::isNameUsedByOtherType(&result.getStorage(), "Root", PDFFormFieldDesign::Type::Text, name));

    PDFDocumentBuilder builder2(&result);
    PDFFormFieldDesign design = *PDFFormDesigner::readField(&result, name);
    design.name = "Other";
    QVERIFY(!PDFFormDesigner::updateField(&builder2, name, design));
    design.name = "Root";
    QVERIFY(PDFFormDesigner::updateField(&builder2, name, design));
    PDFDocument result2 = build(builder2);
    QCOMPARE(PDFFormDesigner::getFieldName(&result2.getStorage(), name), QString("Form.Page1.Root"));
}

void FormDesignerTest::stateNameWithSpace()
{
    // Name of the checked state of another application has a space
    PDFDocument document = createDocument();
    PDFDocumentBuilder builder(&document);
    PDFFormFieldDesign checkBox = createDesign(PDFFormFieldDesign::Type::CheckBox, "Type", QRectF(100, 700, 12, 12));
    checkBox.checked = true;
    const PDFObjectReference widget = PDFFormDesigner::createField(&builder, checkBox);

    const PDFDictionary* widgetDictionary = builder.getDictionaryFromObject(builder.getObjectByReference(widget));
    const PDFDictionary* normal = builder.getDictionaryFromObject(builder.getDictionaryFromObject(widgetDictionary->get("AP"))->get("N"));
    PDFDictionaryBuilder states;
    states.addEntry(PDFInplaceOrMemoryString("Off"), PDFObject(normal->get("Off")));
    states.addEntry(PDFInplaceOrMemoryString("Flood Light"), PDFObject(normal->get("Yes")));
    PDFDictionaryBuilder appearance;
    appearance.addEntry(PDFInplaceOrMemoryString("N"), PDFObject::createDictionary(std::move(states)));
    setEntry(builder, widget, "AP", PDFObject::createDictionary(std::move(appearance)));
    setEntry(builder, widget, "AS", PDFObject::createName("Flood Light"));
    setEntry(builder, widget, "V", PDFObject::createName("Flood Light"));
    PDFDocument result = build(builder);
    QVERIFY(PDFFormDesigner::readField(&result, widget)->checked);

    PDFDocumentBuilder builder2(&result);
    QVERIFY(PDFFormDesigner::setWidgetRectangle(&builder2, widget, QRectF(100, 700, 20, 20)));
    PDFDocument result2 = build(builder2);
    QVERIFY(PDFFormDesigner::readField(&result2, widget)->checked);
    QVERIFY(!getAppearanceContent(result2, widget, "Flood Light").isEmpty());
    PDFDocumentDataLoaderDecorator loader(&result2);
    const PDFDictionary* dictionary = result2.getDictionaryFromObject(result2.getObjectByReference(widget));
    QCOMPARE(loader.readNameFromDictionary(dictionary, "V"), QByteArray("Flood Light"));
    QCOMPARE(loader.readNameFromDictionary(dictionary, "AS"), QByteArray("Flood Light"));
}

void FormDesignerTest::removeFromCalculationOrder()
{
    PDFDocument document = createDocument();
    PDFDocumentBuilder builder(&document);
    const PDFObjectReference first = PDFFormDesigner::createField(&builder, createDesign(PDFFormFieldDesign::Type::Text, "First", QRectF(100, 700, 100, 20)));
    const PDFObjectReference second = PDFFormDesigner::createField(&builder, createDesign(PDFFormFieldDesign::Type::Text, "Second", QRectF(100, 650, 100, 20)));
    PDFArrayBuilder order;
    order.appendItem(PDFObject::createReference(first));
    order.appendItem(PDFObject::createReference(second));
    setFormEntry(builder, "CO", PDFObject::createArray(std::move(order)));
    PDFDocument result = build(builder);

    PDFDocumentBuilder builder2(&result);
    PDFFormDesigner::removeWidgets(&builder2, { first });
    PDFDocument result2 = build(builder2);
    PDFDocumentDataLoaderDecorator loader(&result2);
    const PDFDictionary* form = result2.getDictionaryFromObject(result2.getCatalog()->getFormObject());
    QCOMPARE(loader.readReferenceArrayFromDictionary(form, "CO"), std::vector<PDFObjectReference>({ second }));
}

void FormDesignerTest::propertiesDialogKeepsValues()
{
    // Values, which the widgets of the dialog can't show, are kept, when they are not changed
    PDFFormFieldDesign combo = createDesign(PDFFormFieldDesign::Type::ComboBox, "Mounting", QRectF(100, 600, 150, 20));
    combo.options = QStringList{ "Pole", "Wall" };
    combo.editable = true;
    combo.value = "Typed by the user";
    combo.borderColor = QColor();
    combo.borderWidth = 0.0;
    combo.fontSize = 9.96;

    PDFDocument document = createDocument();
    pdfplugin::FormFieldPropertiesDialog dialog(&document.getStorage(), PDFObjectReference(), combo, nullptr);
    const PDFFormFieldDesign design = dialog.getDesign();
    QCOMPARE(design.value, combo.value);
    QCOMPARE(design.borderWidth, combo.borderWidth);
    QCOMPARE(design.fontSize, combo.fontSize);
}

void FormDesignerTest::toolCreateSelectMoveDelete()
{
    DesignerFixture fixture(createDocument());

    // Drag creates a text field, the selection tool is activated
    fixture.activate(PDFFormFieldDesign::Type::Text);
    QVERIFY(fixture.plugin.getTool(PDFFormFieldDesign::Type::Text)->isActive());
    fixture.drag(QPointF(100, 700), QPointF(300, 680));
    QCOMPARE(fixture.widgets().size(), size_t(1));
    const PDFObjectReference widget = fixture.widgets().front();
    std::optional<PDFFormFieldDesign> design = fixture.design(widget);
    QCOMPARE(design->type, PDFFormFieldDesign::Type::Text);
    QCOMPARE(design->name, QString("Text1"));
    QVERIFY(qAbs(design->rect.left() - 100) < 2 && qAbs(design->rect.right() - 300) < 2);
    QVERIFY(qAbs(design->rect.top() - 680) < 2 && qAbs(design->rect.bottom() - 700) < 2);
    QVERIFY(fixture.plugin.getTool(std::nullopt)->isActive());
    QCOMPARE(fixture.plugin.getController()->getSelection(), std::vector<PDFObjectReference>({ widget }));

    // Click with the check box tool creates a check box of the default size, Shift keeps the tool
    fixture.activate(PDFFormFieldDesign::Type::CheckBox);
    fixture.click(QPointF(100, 600), Qt::ShiftModifier);
    QVERIFY(fixture.plugin.getTool(PDFFormFieldDesign::Type::CheckBox)->isActive());
    fixture.click(QPointF(150, 600));
    QCOMPARE(fixture.widgets().size(), size_t(3));
    std::optional<PDFFormFieldDesign> checkBox = fixture.design(fixture.widgets()[1]);
    QCOMPARE(checkBox->type, PDFFormFieldDesign::Type::CheckBox);
    QVERIFY(qAbs(checkBox->rect.width() - 12) < 0.5);
    QCOMPARE(checkBox->name, QString("Check Box1"));
    QCOMPARE(fixture.design(fixture.widgets()[2])->name, QString("Check Box2"));

    // Radio buttons - the second one joins the group of the selected one
    fixture.activate(PDFFormFieldDesign::Type::RadioButton);
    fixture.click(QPointF(100, 500));
    fixture.activate(PDFFormFieldDesign::Type::RadioButton);
    fixture.click(QPointF(150, 500));
    QCOMPARE(fixture.widgets().size(), size_t(5));
    QCOMPARE(PDFFormDesigner::getRadioGroupExportValues(&fixture.document->getStorage(), "Group1"), QStringList({ "Choice1", "Choice2" }));

    // Click selects, drag moves
    fixture.click(QPointF(200, 690));
    QCOMPARE(fixture.plugin.getController()->getSelection(), std::vector<PDFObjectReference>({ widget }));
    fixture.drag(QPointF(200, 690), QPointF(200, 640));
    design = fixture.design(widget);
    QVERIFY(qAbs(design->rect.top() - 630) < 2);
    QVERIFY(qAbs(design->rect.left() - 100) < 2);

    // Ctrl + click adds to the selection, rubber band selects
    fixture.click(QPointF(106, 594), Qt::ControlModifier);
    QCOMPARE(fixture.plugin.getController()->getSelection().size(), size_t(2));
    fixture.click(QPointF(500, 300));
    QVERIFY(fixture.plugin.getController()->getSelection().empty());
    fixture.drag(QPointF(90, 520), QPointF(200, 480));
    QCOMPARE(fixture.plugin.getController()->getSelection().size(), size_t(2));

    // Delete removes the selected radio buttons and the group
    fixture.key(Qt::Key_Delete);
    QCOMPARE(fixture.widgets().size(), size_t(3));
    QVERIFY(!PDFFormDesigner::getFieldNames(&fixture.document->getStorage()).contains("Group1"));

    // Fields are drawn by their appearance streams (check box with a border)
    fixture.tools.setActiveTool(nullptr);
    QVERIFY(fixture.hasDarkPixels(QRectF(99, 587, 14, 14)));
}

void FormDesignerTest::toolResizeAndKeys()
{
    DesignerFixture fixture(createDocument());
    pdfplugin::FormDesignerController* controller = fixture.plugin.getController();

    PDFFormFieldDesign design = createDesign(PDFFormFieldDesign::Type::Text, "Field", QRectF(100, 600, 200, 40));
    const PDFObjectReference widget = controller->createField(design);
    QVERIFY(widget.isValid());
    QCOMPARE(controller->getSelection(), std::vector<PDFObjectReference>({ widget }));
    fixture.activate(std::nullopt);

    // Bottom right handle (on the screen) - the right edge and the bottom edge
    fixture.drag(QPointF(300, 600), QPointF(400, 560));
    std::optional<PDFFormFieldDesign> resized = fixture.design(widget);
    QVERIFY2(qAbs(resized->rect.right() - 400) < 2, qPrintable(QString::number(resized->rect.right())));
    QVERIFY(qAbs(resized->rect.top() - 560) < 2);
    QVERIFY(qAbs(resized->rect.left() - 100) < 2);
    QVERIFY(qAbs(resized->rect.bottom() - 640) < 2);

    // Arrow keys move the field by a point, Shift by 10 points
    fixture.key(Qt::Key_Right);
    fixture.key(Qt::Key_Up, Qt::ShiftModifier);
    std::optional<PDFFormFieldDesign> moved = fixture.design(widget);
    QVERIFY(qAbs(moved->rect.left() - resized->rect.left() - 1) < 0.01);
    QVERIFY(qAbs(moved->rect.top() - resized->rect.top() - 10) < 0.01);

    // Ctrl + D duplicates, Escape clears the selection
    fixture.key(Qt::Key_D, Qt::ControlModifier);
    QCOMPARE(fixture.widgets().size(), size_t(2));
    QCOMPARE(controller->getSelection().size(), size_t(1));
    QVERIFY(controller->getSelection().front() != widget);
    fixture.key(Qt::Key_Escape);
    QVERIFY(!fixture.plugin.getTool(std::nullopt)->isActive());
    QTRY_VERIFY(controller->getSelection().empty());
    fixture.activate(std::nullopt);

    // Undo steps: each change is a modification of the document
    QVERIFY(fixture.modificationCount >= 5);

    // Ctrl + A selects all fields of the page
    fixture.key(Qt::Key_A, Qt::ControlModifier);
    QCOMPARE(controller->getSelection().size(), size_t(2));
}

void FormDesignerTest::pluginDetectAndAlign()
{
    const QByteArray content =
        "BT /F1 10 Tf 50 700 Td (Name:) Tj ET\n"
        "0.5 w 90 698 m 300 698 l S\n"
        "50 640 10 10 re S\n"
        "BT /F1 10 Tf 66 642 Td (Approved) Tj ET\n";
    DesignerFixture fixture(createDocument(1, content));
    pdfplugin::FormDesignerController* controller = fixture.plugin.getController();

    QCOMPARE(fixture.plugin.detectFields({ 0 }), 2);
    QCOMPARE(fixture.widgets().size(), size_t(2));
    QCOMPARE(controller->getSelection().size(), size_t(2));
    QCOMPARE(fixture.modificationCount, 1);

    // Alignment to the first selected field
    QVERIFY(controller->alignSelection(pdfplugin::FormDesignerController::Alignment::Left));
    const std::vector<PDFObjectReference> widgets = controller->getSelection();
    QCOMPARE(fixture.design(widgets[0])->rect.left(), fixture.design(widgets[1])->rect.left());

    QVERIFY(controller->matchSelectionSize(pdfplugin::FormDesignerController::SizeMatch::Width));
    QCOMPARE(fixture.design(widgets[0])->rect.width(), fixture.design(widgets[1])->rect.width());

    // Properties are changed through the controller
    PDFFormFieldDesign design = *fixture.design(widgets[0]);
    design.name = "Changed";
    QVERIFY(controller->updateField(widgets[0], design));
    QCOMPARE(fixture.design(widgets[0])->name, QString("Changed"));

    // Actions follow the selection
    QAction* deleteAction = fixture.widget.findChild<QAction*>("formdesigner_DeleteAction");
    if (!deleteAction)
    {
        for (QAction* action : fixture.plugin.getActions())
        {
            if (action->objectName() == "formdesigner_DeleteAction")
            {
                deleteAction = action;
            }
        }
    }
    QVERIFY(deleteAction);
    QVERIFY(deleteAction->isEnabled());
    controller->clearSelection();
    QVERIFY(!deleteAction->isEnabled());
}

void FormDesignerTest::detectRealForm()
{
    // Runs only with a real form: its fields are removed, the fields are detected
    // on the flat pages and the result is written to the output file
    const QString fileName = qEnvironmentVariable("PDF4QT_FORM_DESIGNER_TEST_FILE");
    const QString outputFileName = qEnvironmentVariable("PDF4QT_FORM_DESIGNER_TEST_OUTPUT");
    if (fileName.isEmpty() || outputFileName.isEmpty())
    {
        QSKIP("Set PDF4QT_FORM_DESIGNER_TEST_FILE and PDF4QT_FORM_DESIGNER_TEST_OUTPUT to run this test.");
    }

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    PDFDocument document = reader.readFromFile(fileName);
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);

    const PDFInteger pageCount = PDFInteger(document.getCatalog()->getPageCount());
    if (qEnvironmentVariableIntValue("PDF4QT_FORM_DESIGNER_TEST_KEEP_FIELDS") == 0)
    {
        PDFDocumentBuilder builder(&document);
        std::vector<PDFObjectReference> widgets;
        for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
        {
            const std::vector<PDFObjectReference> pageWidgets = PDFFormDesigner::getWidgets(&document, pageIndex);
            widgets.insert(widgets.end(), pageWidgets.cbegin(), pageWidgets.cend());
        }
        PDFFormDesigner::removeWidgets(&builder, widgets);
        document = build(builder);
    }

    PDFCMSGeneric cms;
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    PDFModifiedDocument modifiedDocument(&document, &activity);
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);
    fontCache.setCacheShrinkEnabled(nullptr, false);

    QElapsedTimer timer;
    timer.start();
    std::vector<PDFFormFieldDesign> designs;
    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        std::vector<PDFFormFieldDesign> pageDesigns = PDFFormFieldDetector::detect(&document, pageIndex, &fontCache, &iccProfileCache, &cms, &activity, PDFMeshQualitySettings());
        designs.insert(designs.end(), pageDesigns.cbegin(), pageDesigns.cend());
    }
    const qint64 detectionTime = timer.elapsed();

    PDFDocumentBuilder builder(&document);
    for (PDFFormFieldDesign design : designs)
    {
        // Detected fields are shown with a border, so they can be seen in the output
        design.borderColor = QColor(0, 90, 200);
        design.backgroundColor = QColor(228, 236, 255);
        if (design.name.isEmpty() || PDFFormDesigner::getFieldNames(builder.getStorage()).contains(design.name))
        {
            design.name = PDFFormDesigner::getUniqueName(builder.getStorage(), design.name.isEmpty() ? PDFFormFieldDesign::getDefaultNamePrefix(design.type) : design.name);
        }
        QVERIFY(PDFFormDesigner::createField(&builder, design).isValid());
        qInfo().noquote() << QString("page %1: %2 \"%3\" [%4, %5, %6, %7]").arg(design.pageIndex + 1).arg(PDFFormFieldDesign::getTypeName(design.type), design.name)
                                .arg(design.rect.left(), 0, 'f', 1).arg(design.rect.top(), 0, 'f', 1).arg(design.rect.right(), 0, 'f', 1).arg(design.rect.bottom(), 0, 'f', 1);
    }
    PDFDocument result = build(builder);
    qInfo() << "Detected fields:" << designs.size() << "pages:" << pageCount << "time (ms):" << detectionTime;

    PDFDocumentWriter writer(nullptr);
    QVERIFY(bool(writer.write(outputFileName, &result, false)));
}

QTEST_MAIN(FormDesignerTest)

#include "tst_formdesignertest.moc"
