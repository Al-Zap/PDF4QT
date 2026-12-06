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


#ifndef PDFMARKUPLEGENDDIALOG_H
#define PDFMARKUPLEGENDDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfmarkuplegend.h"
#include "pdfmarkupcolumns.h"

#include <QDialog>

class QComboBox;
class QCheckBox;
class QLineEdit;
class QListWidget;

namespace pdfviewer
{

/// Settings of a markup legend: scope (sheet / all sheets), markups (takeoff
/// only or all), columns (kind, count, length, area, custom columns of the
/// markups list), total row and title. The dialog does not change the document.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFMarkupLegendDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    /// \param columns Custom columns of the document
    /// \param settings Initial settings
    /// \param isNewLegend The dialog places a new legend (otherwise it edits an existing one)
    /// \param parent Parent widget
    explicit PDFMarkupLegendDialog(const pdf::PDFMarkupColumns& columns, const pdf::PDFMarkupLegendSettings& settings, bool isNewLegend, QWidget* parent);
    virtual ~PDFMarkupLegendDialog() override;

    /// Returns the settings of the widgets
    pdf::PDFMarkupLegendSettings getSettings() const;

    /// Sets the widgets from the settings
    void setSettings(const pdf::PDFMarkupLegendSettings& settings);

    /// Returns the remembered settings of the new legends
    static pdf::PDFMarkupLegendSettings loadSettings();

    /// Remembers the settings of the new legends
    static void saveSettings(const pdf::PDFMarkupLegendSettings& settings);

private:
    pdf::PDFMarkupColumns m_columns;
    QComboBox* m_scopeComboBox = nullptr;
    QCheckBox* m_takeoffOnlyCheckBox = nullptr;
    QCheckBox* m_kindCheckBox = nullptr;
    QCheckBox* m_countCheckBox = nullptr;
    QCheckBox* m_lengthCheckBox = nullptr;
    QCheckBox* m_areaCheckBox = nullptr;
    QCheckBox* m_totalCheckBox = nullptr;
    QListWidget* m_columnsListWidget = nullptr;
    QLineEdit* m_titleEdit = nullptr;
};

}   // namespace pdfviewer

#endif // PDFMARKUPLEGENDDIALOG_H
