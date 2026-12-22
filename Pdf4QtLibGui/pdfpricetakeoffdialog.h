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

#ifndef PDFPRICETAKEOFFDIALOG_H
#define PDFPRICETAKEOFFDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfestimate.h"

#include <QDialog>

class QLabel;
class QComboBox;
class QTableWidget;
class QDialogButtonBox;

namespace pdfviewer
{

/// Prices the takeoff rows, which have no assembly: for each row (fixture type or
/// subject of the markups, such as "A" or "Length Measurement") the user picks an
/// assembly of the price library. The label of the row becomes an alias of the
/// assembly (PDFAssembly::aliases), so the same label is priced in every job.
/// Assemblies sharing words with the label are offered first and the best one
/// is preselected (Conduit -> Conduit 1 in PVC, #10).
class PDF4QTLIBGUILIBSHARED_EXPORT PDFPriceTakeoffDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    /// Takeoff row without an assembly (rows of the same label and kind of more spaces joined)
    struct Row
    {
        QString label;
        pdf::PDFMarkupKind kind = pdf::PDFMarkupKind::Other;
        pdf::PDFReal quantity = 0.0;
        QString unit;
    };

    explicit PDFPriceTakeoffDialog(const pdf::PDFEstimateLibrary& library, const std::vector<Row>& rows, QWidget* parent);
    virtual ~PDFPriceTakeoffDialog() override;

    /// Returns the takeoff rows of the estimate, which have no assembly
    static std::vector<Row> getUnpricedRows(const pdf::PDFEstimate& estimate);

    /// Returns the price library with the labels of the priced rows added to their assemblies
    pdf::PDFEstimateLibrary getLibrary() const;

    /// Returns the number of the rows, which got an assembly
    int getPricedRowCount() const;

    /// Selects the assembly of the row (empty id = the row stays without a price)
    void setAssembly(int row, const QString& assemblyId);

    /// Returns the id of the assembly selected for the row (empty = none)
    QString getAssembly(int row) const;

    QTableWidget* getTable() const { return m_table; }
    QComboBox* getComboBox(int row) const;

private:
    void updateUnitPrice(int row);

    enum Column
    {
        ColumnTakeoff,
        ColumnQuantity,
        ColumnAssembly,
        ColumnUnitPrice,
        ColumnCount
    };

    pdf::PDFEstimateLibrary m_library;
    std::vector<Row> m_rows;
    QTableWidget* m_table = nullptr;
    QDialogButtonBox* m_buttonBox = nullptr;
};

}   // namespace pdfviewer

#endif // PDFPRICETAKEOFFDIALOG_H
