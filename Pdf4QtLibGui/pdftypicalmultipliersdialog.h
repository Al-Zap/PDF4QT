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

#ifndef PDFTYPICALMULTIPLIERSDIALOG_H
#define PDFTYPICALMULTIPLIERSDIALOG_H

#include "pdfviewerglobal.h"
#include "pdftypicalmultipliers.h"
#include "pdfdocument.h"

#include <QDialog>

class QLabel;
class QSpinBox;
class QTreeWidget;
class QTreeWidgetItem;

namespace pdfviewer
{

/// Typical multipliers of the document (ribbon Measure > Takeoff > Multipliers):
/// a multiplier for each sheet, each space and each takeoff item of the document
/// ("Building A x4"). The markups are counted so many times in the takeoff summary,
/// the estimate and the exports.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFTypicalMultipliersDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    /// Target of a multiplier in the dialog
    enum class Target
    {
        Sheet,
        Space,
        Item
    };

    /// Creates the dialog with the multipliers of the document
    /// \param document Document
    /// \param parent Parent widget
    explicit PDFTypicalMultipliersDialog(const pdf::PDFDocument* document, QWidget* parent);
    virtual ~PDFTypicalMultipliersDialog() override;

    /// Returns the multipliers set by the user
    pdf::PDFTypicalMultipliers getMultipliers() const;

    /// Returns the spin box of the multiplier of the target (sheet: page index as
    /// a text, space: name, item: id), or nullptr
    QSpinBox* getSpinBox(Target target, const QString& key) const;

    /// Writes the multipliers into the document. Returns the modified document,
    /// or nullptr, if nothing was changed.
    static pdf::PDFDocumentPointer apply(const pdf::PDFDocument* document, const pdf::PDFTypicalMultipliers& multipliers);

private:
    struct Row
    {
        Target target = Target::Sheet;
        QString key;
        QString name;
        QString itemName;           ///< Name of the takeoff item (without the folder)
        QSpinBox* spinBox = nullptr;
    };

    QTreeWidgetItem* addGroup(const QString& title);
    void addRow(QTreeWidgetItem* group, Target target, const QString& key, const QString& name, int multiplier);
    void updateSummary();
    void resetAll();

    QTreeWidget* m_treeWidget = nullptr;
    QLabel* m_summaryLabel = nullptr;
    std::vector<Row> m_rows;
};

}   // namespace pdfviewer

#endif // PDFTYPICALMULTIPLIERSDIALOG_H
