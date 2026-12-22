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

#ifndef PDFPRICELISTIMPORTDIALOG_H
#define PDFPRICELISTIMPORTDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfpricelist.h"

#include <QDialog>

#include <array>

class QLabel;
class QCheckBox;
class QComboBox;
class QDateEdit;
class QLineEdit;
class QSpinBox;
class QPushButton;
class QTableWidget;

namespace pdfviewer
{

/// Import of a supplier quote or price list (CSV, XLSX) into the price library:
/// the columns are detected from the header and can be changed, the preview shows
/// for each row of the list the cost item of its catalog number with the old and
/// the new price
class PDF4QTLIBGUILIBSHARED_EXPORT PDFPriceListImportDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    explicit PDFPriceListImportDialog(const pdf::PDFEstimateLibrary& library, QWidget* parent);
    virtual ~PDFPriceListImportDialog() override;

    /// Reads the price list file and detects its columns. Returns false (and shows
    /// no message), if the file can't be read.
    bool loadFile(const QString& fileName, QString* errorMessage = nullptr);

    /// Sets the sheets directly (used by the tests and for data from other sources)
    void setSheets(std::vector<pdf::PDFPriceListSheet> sheets);

    const pdf::PDFPriceListImportSettings& getSettings() const { return m_settings; }
    const pdf::PDFPriceListImportResult& getResult() const { return m_result; }

    /// Returns the number of the cost items, which the import changes or adds
    int getAppliedCount() const;

    QComboBox* getSheetComboBox() const { return m_sheetComboBox; }
    QSpinBox* getHeaderRowSpinBox() const { return m_headerRowSpinBox; }
    QComboBox* getColumnComboBox(pdf::PDFPriceListColumn column) const { return m_columnComboBoxes[size_t(column)]; }
    QLineEdit* getSupplierEdit() const { return m_supplierEdit; }
    QDateEdit* getDateEdit() const { return m_dateEdit; }
    QCheckBox* getAddNewItemsCheckBox() const { return m_addNewItemsCheckBox; }
    QTableWidget* getPreviewTable() const { return m_previewTable; }
    QLabel* getSummaryLabel() const { return m_summaryLabel; }
    QPushButton* getImportButton() const { return m_importButton; }

private:
    void onBrowseClicked();
    void onSheetChanged();
    void updateColumnComboBoxes();
    void readSettings();
    void updatePreview();
    const pdf::PDFPriceListSheet* getSheet() const;

    const pdf::PDFEstimateLibrary& m_library;
    std::vector<pdf::PDFPriceListSheet> m_sheets;
    pdf::PDFPriceListImportSettings m_settings;
    pdf::PDFPriceListImportResult m_result;
    bool m_updating = false;

    QLineEdit* m_fileEdit = nullptr;
    QComboBox* m_sheetComboBox = nullptr;
    QSpinBox* m_headerRowSpinBox = nullptr;
    std::array<QComboBox*, size_t(pdf::PDFPriceListColumn::LastColumn)> m_columnComboBoxes = { };
    QLineEdit* m_supplierEdit = nullptr;
    QDateEdit* m_dateEdit = nullptr;
    QCheckBox* m_addNewItemsCheckBox = nullptr;
    QComboBox* m_priceKindComboBox = nullptr;
    QComboBox* m_categoryComboBox = nullptr;
    QTableWidget* m_previewTable = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QPushButton* m_importButton = nullptr;
};

}   // namespace pdfviewer

#endif // PDFPRICELISTIMPORTDIALOG_H
