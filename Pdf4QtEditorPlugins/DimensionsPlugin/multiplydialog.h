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

#ifndef MULTIPLYDIALOG_H
#define MULTIPLYDIALOG_H

#include "pdfmarkupmultiplier.h"

#include <QDialog>

class QButtonGroup;
class QCheckBox;
class QDoubleSpinBox;
class QGroupBox;
class QLabel;
class QPushButton;
class QRadioButton;
class QSpinBox;
class QStackedWidget;

namespace pdfplugin
{

/// Settings of the copies of the markups (Multiply). Distances are real
/// distances in the length unit of the measurements (for example feet),
/// they are converted to the page by the scale of the sheet.
struct MultiplySettings
{
    /// Where the copies are placed
    enum class Layout
    {
        DrawnPath,      ///< Along a line or polyline, which the user draws after the dialog
        SelectedLine,   ///< Along a line or polyline markup, which is selected together with the markups
        Grid            ///< In rows and columns
    };

    Layout layout = Layout::DrawnPath;
    pdf::PDFMarkupMultiplier::Distribution distribution = pdf::PDFMarkupMultiplier::Distribution::Spacing;
    pdf::PDFReal spacing = 100.0;
    int count = 5;
    bool includeStart = false;

    int rows = 1;
    int columns = 5;
    pdf::PDFReal columnSpacing = 100.0;    ///< Distance of the columns (to the right on the screen, negative to the left)
    pdf::PDFReal rowSpacing = 100.0;       ///< Distance of the rows (down on the screen, negative up)

    /// Settings of the copies along a path, the spacing converted by the scale
    /// \param realPerPageUnit Real length (in the unit of the spacing) of one unit of the page
    pdf::PDFMarkupMultiplier::PathSettings getPathSettings(pdf::PDFReal realPerPageUnit) const;

    /// Loads the settings used last
    static MultiplySettings load();

    /// Remembers the settings for the next time
    void save() const;
};

/// Dialog of Multiply: where the copies go and how they are spaced.
/// It emits \p settingsChanged on every change, so the copies can be
/// previewed on the page while the dialog is open.
class MultiplyDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    /// \param settings Initial settings
    /// \param unitSymbol Unit of the distances ("ft", "m")
    /// \param scaleText Description of the scale of the sheet, shown in the dialog
    /// \param selectedLineAvailable A line or polyline markup is selected together with the markups
    /// \param markupCount Count of the markups, which are copied
    /// \param parent Parent widget
    explicit MultiplyDialog(const MultiplySettings& settings,
                            const QString& unitSymbol,
                            const QString& scaleText,
                            bool selectedLineAvailable,
                            int markupCount,
                            QWidget* parent);

    MultiplySettings getSettings() const;

    /// Shows the result of the current settings (for example "7 copies"),
    /// an empty text hides it. Copies, which cannot be created, disable the OK button.
    void setSummary(const QString& text, bool isValid);

signals:
    void settingsChanged();

private:
    void updateControls();

    QRadioButton* m_drawnPathButton;
    QRadioButton* m_selectedLineButton;
    QRadioButton* m_gridButton;
    QStackedWidget* m_pages;

    QRadioButton* m_spacingButton;
    QRadioButton* m_countButton;
    QDoubleSpinBox* m_spacingEdit;
    QSpinBox* m_countEdit;
    QCheckBox* m_includeStartCheckBox;

    QSpinBox* m_rowsEdit;
    QSpinBox* m_columnsEdit;
    QDoubleSpinBox* m_columnSpacingEdit;
    QDoubleSpinBox* m_rowSpacingEdit;

    QLabel* m_hintLabel;
    QLabel* m_summaryLabel;
    QPushButton* m_okButton;
};

}   // namespace pdfplugin

#endif // MULTIPLYDIALOG_H
