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

#ifndef AUTOSCALEDIALOG_H
#define AUTOSCALEDIALOG_H

#include "dimensionunits.h"
#include "pdfsheetscale.h"

#include <QDialog>

#include <vector>

class QComboBox;
class QLabel;
class QTableWidget;

namespace pdfplugin
{

/// Dialog of Auto Scale: the scales read from the text of the sheets (scale notes
/// and scale bars) are proposed for each sheet, the user picks the scale of each
/// sheet or keeps its current scale. Sheets without a scale are marked.
class AutoScaleDialog : public QDialog
{
    Q_OBJECT

public:
    /// Sheet listed in the dialog
    struct Sheet
    {
        pdf::PDFInteger pageIndex = -1;
        QString name;                               ///< Name of the sheet (number and title), can be empty
        pdf::PDFSheetScale::SheetScale scale;       ///< Scale read from the text of the sheet
        DimensionScale currentScale;                ///< Scale currently used on the sheet
        bool isCurrentScaleSet = false;             ///< The current scale was set by the user or by the drawing (not the default)
        bool isCurrentScaleOfSheet = false;         ///< The current scale was set by the user for this sheet (typed or calibrated), not for the whole document
        bool hasDrawingScale = false;               ///< The drawing defines its scale by viewports (CAD)
        bool hasText = true;                        ///< The sheet has a text (otherwise the letters are drawn as lines or the sheet is a scan)
    };

    /// Result of the recognition of the sheets without text
    struct RecognitionResult
    {
        int recognizedSheets = 0;   ///< Sheets read by OCR
        int foundScales = 0;        ///< Sheets with a scale read by OCR
        bool cancelled = false;
        QString errorMessage;       ///< OCR is not available, models are missing, error of the engine
    };

    /// Returns true, if the sheet has no text, or only a few words - a date stamp, a digital
    /// signature or a plot stamp on a sheet, whose letters are drawn as lines. The title
    /// block of such a sheet is read by OCR.
    static bool isTextMissing(const pdf::PDFTextLayout& textLayout);

    /// Reads the scales of the sheets without text by OCR (their letters are drawn as lines,
    /// as in plans printed into PDF by a printer driver, or they are scans). The title block
    /// areas of the sheets are recognized in a long operation with a progress and Cancel,
    /// the scales of the sheets are replaced by the scales read from the recognized text.
    /// \param parent Window blocked by the progress dialog
    /// \param document Document
    /// \param pages Pages without text
    /// \param scales Scales of all pages of the document
    static RecognitionResult recognizeSheetsWithoutText(QWidget* parent,
                                                        const pdf::PDFDocument* document,
                                                        const std::vector<pdf::PDFInteger>& pages,
                                                        pdf::PDFSheetScale::SheetScales& scales);

    /// Sets the message of the recognition of the sheets without text, shown below the table
    void setRecognitionMessage(const QString& message);

    explicit AutoScaleDialog(QWidget* parent, std::vector<Sheet> sheets);
    virtual ~AutoScaleDialog() override;

    /// Returns the scales chosen for the sheets (sheets kept at their current scale are not listed)
    std::vector<std::pair<pdf::PDFInteger, DimensionScale>> getChosenScales() const;

    /// Returns the scale of a note of a sheet (1" = 30'-0" is 1 in = 30 ft)
    static DimensionScale createScale(const pdf::PDFSheetScale::Note& note);

    /// Returns true, if the proposed scale of the sheet is written as a ratio (SCALE: 1:20),
    /// which can mean 1 in = 20 ft: it is one of the engineering scales, no scale bar
    /// confirms it, and the sheet has notes in feet or the user measures in feet
    static bool isRatioInFeetPossible(const pdf::PDFSheetScale::SheetScale& sheetScale);

    /// Returns the table of the sheets (for the tests)
    QTableWidget* getTable() const { return m_table; }

    /// Returns the combo box with the scale choices of a row (for the tests)
    QComboBox* getScaleComboBox(int row) const;

    enum Column
    {
        SheetColumn,
        FoundColumn,
        ScaleColumn,
        CurrentColumn,
        StatusColumn,
        ColumnCount
    };

signals:
    /// The user has selected a sheet in the list
    void pageSelected(pdf::PDFInteger pageIndex);

protected:
    virtual void resizeEvent(QResizeEvent* event) override;

private:
    void updateSummary();

    /// Narrows the wrapped Sheet and Found columns, when the table is too narrow
    /// for all columns, so the status column is always visible
    void fitColumns();

    std::vector<Sheet> m_sheets;
    std::vector<bool> m_needsChoice;    ///< The scale of the sheet is not certain, the user chooses it
    QTableWidget* m_table = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QLabel* m_recognitionLabel = nullptr;
    int m_sheetColumnWidth = 0;     ///< Width of the Sheet column, when there is enough space
    int m_foundColumnWidth = 0;     ///< Width of the Found column, when there is enough space
};

}   // namespace pdfplugin

#endif // AUTOSCALEDIALOG_H
