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

#ifndef PDFREQUESTFORQUOTEDIALOG_H
#define PDFREQUESTFORQUOTEDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfrequestforquote.h"

#include <QDialog>
#include <QTemporaryDir>

#include <functional>
#include <memory>

class QLabel;
class QSpinBox;
class QCheckBox;
class QComboBox;
class QDateEdit;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QPlainTextEdit;

namespace pdfviewer
{

/// Request for quote to the suppliers (Estimate > Request for Quote of PDF4QT Estimator):
/// the material of the bid with the catalog numbers and the quantities. The user picks
/// the supplier (items, whose current price is from the supplier), or only the items
/// without a current price, unchecks or changes the lines, fills in the header and
/// saves the request as a PDF letter or an Excel / CSV file with an empty Unit Price
/// column, copies it as the text of an e-mail, or opens a new e-mail with it. The file
/// returned by the supplier with the prices is read by Import Price List of the price library.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFRequestForQuoteDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    /// Opens a new e-mail with the subject, the text and the attached files. Returns false,
    /// if no e-mail has been opened.
    using MailFunction = std::function<bool(const QString& subject, const QString& text, const QStringList& fileNames)>;

    /// \param lines Material of the bid (PDFRequestForQuote::createLines)
    /// \param settings Header of the request (project, company...). Empty texts of the company,
    ///        the contact and the notes are filled by the texts of the last request.
    /// \param parent Parent widget
    explicit PDFRequestForQuoteDialog(const pdf::PDFRequestForQuoteLines& lines, const pdf::PDFRequestForQuoteSettings& settings, QWidget* parent);
    virtual ~PDFRequestForQuoteDialog() override;

    /// Returns the lines as they are in the table (lines in the request, quantities typed by the user)
    pdf::PDFRequestForQuoteLines getLines() const;

    /// Returns the header of the request as it is filled in
    pdf::PDFRequestForQuoteSettings getSettings() const;

    /// Sets the file name offered by Save As (without the suffix)
    void setDefaultFileName(const QString& fileName) { m_defaultFileName = fileName; }

    /// Shows a warning above the lines (plans, which can't be read, rows without a price: material
    /// is missing in the request); empty text hides it
    void setNotice(const QString& notice);

    /// Writes the request into the file (PDF, Excel, CSV or text by the suffix)
    bool saveFile(const QString& fileName, QString* errorMessage);

    /// Copies the text of the request into the clipboard
    void copyText();

    /// Opens a new e-mail with the text of the request and with the PDF and Excel files
    /// attached, when the mail program takes them; otherwise the text only. Returns false, if
    /// the request has no lines or no e-mail could be opened.
    bool sendMail();

    /// Replaces the function opening the e-mail (empty = the mail program of the user);
    /// the tests use it
    static void setMailFunction(MailFunction function);

    /// Longest address of a mailto link, which is opened (the text of a longer request
    /// is copied into the clipboard instead and the user pastes it)
    static constexpr int MAX_MAILTO_LENGTH = 1800;

    virtual void done(int result) override;

private:
    enum Column
    {
        ColumnDescription,
        ColumnCatalogNumber,
        ColumnQuantity,
        ColumnUnit,
        ColumnSupplier,
        ColumnLastPrice,
        ColumnPriceDate,
        ColumnCount
    };

    void fillTable();
    void applyFilter();
    void updateStatus();
    void onSaveClicked();
    void onSupplierChanged();
    void saveDialogSettings() const;
    bool checkLines();

    pdf::PDFRequestForQuoteLines m_lines;
    QString m_defaultFileName;
    QString m_pickedSupplier;   ///< Supplier written into the To field by the filter
    bool m_isUpdating = false;
    std::unique_ptr<QTemporaryDir> m_temporaryDirectory;

    QComboBox* m_supplierComboBox;
    QCheckBox* m_needsPriceCheckBox;
    QSpinBox* m_priceAgeSpinBox;
    QTableWidget* m_table;
    QLabel* m_noticeLabel;
    QLabel* m_statusLabel;
    QLineEdit* m_supplierEdit;
    QLineEdit* m_projectEdit;
    QLineEdit* m_locationEdit;
    QCheckBox* m_dueDateCheckBox;
    QDateEdit* m_dueDateEdit;
    QLineEdit* m_deliveryEdit;
    QLineEdit* m_companyEdit;
    QPlainTextEdit* m_contactEdit;
    QPlainTextEdit* m_notesEdit;
    QCheckBox* m_roundUpCheckBox;
    QPushButton* m_copyButton;
    QPushButton* m_mailButton;
    QPushButton* m_saveButton;
    pdf::PDFRequestForQuoteSettings m_settings;
};

}   // namespace pdfviewer

#endif // PDFREQUESTFORQUOTEDIALOG_H
