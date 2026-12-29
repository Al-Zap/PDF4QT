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

#ifndef PDFFORMDESIGNER_H
#define PDFFORMDESIGNER_H

#include "pdfglobal.h"
#include "pdfobject.h"

#include <QColor>
#include <QRectF>
#include <QStringList>

#include <optional>
#include <vector>

namespace pdf
{
class PDFDocument;
class PDFDocumentBuilder;
class PDFObjectStorage;

/// Properties of a form field and of its widget, as they are set by the user
/// in the form designer. One design describes one widget: a radio button group
/// has several widgets (one for each button), which share the field properties
/// (name, flags, value) and differ in the rectangle and in the export value.
struct PDF4QTLIBCORESHARED_EXPORT PDFFormFieldDesign
{
    enum class Type
    {
        Text,
        CheckBox,
        RadioButton,
        ComboBox,
        ListBox,
        Signature,
        PushButton
    };

    /// Format of a text field (Acrobat format and keystroke functions,
    /// which are implemented natively by \p PDFFormFieldFormat)
    enum class Format
    {
        None,
        Number,
        Percent,
        Date,
        Time,
        ZipCode,
        ZipCode4,
        Phone,
        SocialSecurityNumber
    };

    /// Symbol of a check box or of a radio button (ZapfDingbats)
    enum class CheckStyle
    {
        Check,
        Circle,
        Cross,
        Diamond,
        Square,
        Star
    };

    enum class BorderStyle
    {
        Solid,
        Dashed,
        Beveled,
        Inset,
        Underline
    };

    enum class Visibility
    {
        Visible,
        Hidden,
        VisibleNoPrint,
        HiddenPrintable
    };

    /// Action of a push button
    enum class ButtonAction
    {
        None,
        ResetForm,
        Print
    };

    bool operator==(const PDFFormFieldDesign&) const = default;

    Type type = Type::Text;

    /// Partial name of the field (entry T), it can't contain a period
    QString name;

    /// Tooltip of the field (entry TU)
    QString tooltip;

    /// Index of the page of the widget
    PDFInteger pageIndex = 0;

    /// Rectangle of the widget in the coordinates of the page (unrotated)
    QRectF rect;

    bool required = false;
    bool readOnly = false;
    bool noExport = false;
    Visibility visibility = Visibility::Visible;

    // Appearance
    PDFReal fontSize = 0.0;         ///< Zero means automatic size
    QColor textColor = Qt::black;
    QColor borderColor = Qt::black; ///< Invalid color means no border
    QColor backgroundColor;         ///< Invalid color means transparent background
    PDFReal borderWidth = 1.0;
    BorderStyle borderStyle = BorderStyle::Solid;
    int alignment = 0;              ///< 0 = left, 1 = center, 2 = right

    // Text field
    bool multiline = false;
    bool password = false;
    bool comb = false;
    bool doNotSpellCheck = false;
    bool doNotScroll = false;
    PDFInteger maxLength = 0;
    Format format = Format::None;
    int decimals = 2;
    QString dateFormat = QStringLiteral("mm/dd/yyyy");
    QString timeFormat = QStringLiteral("HH:MM");

    /// Value of the field: text of a text field, export value of the selected
    /// option of a combo box or of a list box. Check boxes and radio buttons
    /// use \p checked instead.
    QString value;

    // Check box, radio button
    bool checked = false;
    QString exportValue = QStringLiteral("Yes");
    CheckStyle checkStyle = CheckStyle::Check;

    // Combo box, list box
    QStringList options;            ///< Displayed texts of the options
    QStringList optionExportValues; ///< Export values (empty item = same as the displayed text)
    bool editable = false;
    bool sort = false;
    bool multiSelect = false;
    bool commitOnSelectionChange = false;

    // Push button
    QString caption;
    ButtonAction buttonAction = ButtonAction::None;

    /// Returns export value of the option with the given index
    QString getOptionExportValue(int index) const;

    /// Returns true, if the type of the field has a text (font size, alignment, text color)
    bool hasText() const;

    /// Creates a design of the given type with the defaults of the form designer
    /// (light blue background of the text fields, borders etc.)
    static PDFFormFieldDesign createDefault(Type type);

    /// Returns translated name of the type
    static QString getTypeName(Type type);

    /// Returns prefix of the automatically created names ("Text", "Check Box", ...)
    static QString getDefaultNamePrefix(Type type);
};

/// Creates, changes and removes form fields of a document. Fields are created
/// with their own appearance streams (standard fonts Helvetica and ZapfDingbats
/// shared through the default resources of the form), so other applications
/// show them in the same way.
class PDF4QTLIBCORESHARED_EXPORT PDFFormDesigner
{
public:
    PDFFormDesigner() = delete;

    /// Returns content of an appearance stream, which draws the background and the border of
    /// the widget (entries MK and BS), or empty data, if it has none
    static QByteArray createWidgetFrame(const PDFObjectStorage* storage, PDFObjectReference widget, PDFReal width, PDFReal height);

    /// Creates a new field with one widget. A radio button is added to an existing
    /// radio button group of the same name, if there is one. Returns the widget.
    /// \param builder Builder of the document
    /// \param design Design of the field
    static PDFObjectReference createField(PDFDocumentBuilder* builder, const PDFFormFieldDesign& design);

    /// Reads the design of the widget. Returns nothing, if the reference
    /// is not a widget of a form field.
    static std::optional<PDFFormFieldDesign> readField(const PDFDocument* document, PDFObjectReference widget);

    /// Reads the design of the widget from the builder (with its changes)
    static std::optional<PDFFormFieldDesign> readField(const PDFDocumentBuilder* builder, PDFObjectReference widget);

    /// Changes the field and the widget according to the design and creates new
    /// appearance streams. Field properties are changed in the field (shared by
    /// all its widgets), the rectangle, the colors and the export value of a radio
    /// button in the widget. The page of the widget is not changed.
    static bool updateField(PDFDocumentBuilder* builder, PDFObjectReference widget, const PDFFormFieldDesign& design);

    /// Sets the rectangle of the widget. If only the position is changed,
    /// the appearance streams are kept, otherwise they are created again.
    static bool setWidgetRectangle(PDFDocumentBuilder* builder, PDFObjectReference widget, const QRectF& rect);

    /// Removes the widgets. A field without widgets is removed from the form
    /// (and its parent fields without children too).
    static void removeWidgets(PDFDocumentBuilder* builder, const std::vector<PDFObjectReference>& widgets);

    /// Creates a copy of the widget shifted by the offset. A copy of a radio button
    /// is a new button of the same group with a new export value, other fields get
    /// a new unique name. Returns the new widget.
    static PDFObjectReference duplicateWidget(PDFDocumentBuilder* builder, PDFObjectReference widget, const QPointF& offset);

    /// Returns widget annotations of form fields of the page
    static std::vector<PDFObjectReference> getWidgets(const PDFDocument* document, PDFInteger pageIndex);

    /// Returns fully qualified names of all terminal fields of the form
    static QStringList getFieldNames(const PDFObjectStorage* storage);

    /// Returns fully qualified name of the field of the widget
    static QString getFieldName(const PDFObjectStorage* storage, PDFObjectReference widget);

    /// Returns fully qualified name of a field with the given partial name, which has the same
    /// parent as the field of the widget (the name itself, if the widget is not valid)
    static QString getSiblingFieldName(const PDFObjectStorage* storage, PDFObjectReference widget, const QString& name);

    /// Returns a name, which is not used in the form, made of the prefix
    /// and of a number ("Text1", "Text2", ...)
    static QString getUniqueName(const PDFObjectStorage* storage, const QString& prefix);

    /// Returns a name suitable as a partial field name - periods are replaced
    /// and the white space at the ends is removed
    static QString sanitizeName(const QString& name);

    /// Returns export values of the radio buttons of the group with the given name
    static QStringList getRadioGroupExportValues(const PDFObjectStorage* storage, const QString& name);

    /// Returns true, if a field of the given name exists and it has another type
    /// (so a new field can't use this name). If \p ignoredWidget is valid, then
    /// the name is a partial name in the parent of its field.
    static bool isNameUsedByOtherType(const PDFObjectStorage* storage, const QString& name, PDFFormFieldDesign::Type type, PDFObjectReference ignoredWidget = PDFObjectReference());

private:
    friend class PDFFormDesignerHelper;
};

}   // namespace pdf

#endif // PDFFORMDESIGNER_H
