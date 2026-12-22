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

#ifndef PDFAPPLICATIONTRANSLATOR_H
#define PDFAPPLICATIONTRANSLATOR_H

#include "pdfglobal.h"

#include <QTranslator>

class QSettings;

namespace pdf
{

/// Plural forms of the English texts of the application. The texts with a count
/// are written as "%n page(s)" in the source code, and they are shown as "1 page"
/// or "3 pages" by this translator, when no other translation of the text exists.
/// It is installed before the translation of the selected language, so it is used
/// only as a fallback.
class PDF4QTLIBCORESHARED_EXPORT PDFEnglishPluralTranslator : public QTranslator
{
    Q_OBJECT

private:
    using BaseClass = QTranslator;

public:
    using BaseClass::BaseClass;

    virtual QString translate(const char* context, const char* sourceText, const char* disambiguation = nullptr, int n = -1) const override;
    virtual bool isEmpty() const override { return false; }

    /// Returns the text with the plural form for the count \p n (the text "%n" is kept,
    /// it is replaced by the application). A null string is returned, if the text
    /// has no optional plural.
    /// \param text Text from the source code
    /// \param n Count
    static QString getPluralForm(const QString& text, int n);
};

class PDF4QTLIBCORESHARED_EXPORT PDFApplicationTranslator
{
    Q_GADGET

public:
    explicit PDFApplicationTranslator();
    ~PDFApplicationTranslator();

    enum ELanguage
    {
        E_LANGUAGE_AUTOMATIC_SELECTION,
        E_LANGUAGE_ENGLISH,
        E_LANGUAGE_CZECH,
        E_LANGUAGE_GERMAN,
        E_LANGUAGE_KOREAN,
        E_LANGUAGE_SPANISH,
        E_LANGUAGE_CHINESE_SIMPLIFIED,
        E_LANGUAGE_CHINESE_TRADITIONAL,
        E_LANGUAGE_FRENCH,
        E_LANGUAGE_TURKISH,
        E_LANGUAGE_RUSSIAN
    };

    Q_ENUM(ELanguage)

    void installTranslator();
    void uninstallTranslator();
    void loadSettings();
    void saveSettings();

    ELanguage getLanguage() const;
    void setLanguage(ELanguage newLanguage);

    static ELanguage loadSettings(QSettings& settings);
    static void saveSettings(QSettings& settings, ELanguage language);

private:
    static QString loadLanguageKeyFromSettings(QSettings& settings);

    QString loadLanguageKeyFromSettings();
    QString getLanguageFileName() const;

    QTranslator* m_translator = nullptr;
    PDFEnglishPluralTranslator* m_pluralTranslator = nullptr;
    ELanguage m_language = E_LANGUAGE_AUTOMATIC_SELECTION;
};

}   // namespace

#endif // PDFAPPLICATIONTRANSLATOR_H
