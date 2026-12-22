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


#ifndef PDFPOLECOUNTSDIALOG_H
#define PDFPOLECOUNTSDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfpolecounts.h"
#include "pdfvoltagedrop.h"

#include <QDialog>

class QLabel;
class QListWidget;
class QTableWidget;

namespace pdfviewer
{

/// Shows the poles, the bases and the heads of the takeoff (PDFPoleCounts) and
/// the problems: poles with more heads marked at them than their Heads (twin-arm
/// poles), poles without a base.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFPoleCountsDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    explicit PDFPoleCountsDialog(const pdf::PDFPoleCounts& counts, QWidget* parent);
    virtual ~PDFPoleCountsDialog() override;

    QTableWidget* getTable() const { return m_table; }
    QListWidget* getIssuesList() const { return m_issuesList; }
    QLabel* getSummaryLabel() const { return m_summaryLabel; }

private:
    QTableWidget* m_table = nullptr;
    QListWidget* m_issuesList = nullptr;
    QLabel* m_summaryLabel = nullptr;
};

/// Shows the circuits of the conduit / wire runs with their loads, voltage drops
/// and the wire they need (PDFVoltageDrop), and the warnings of the circuits
/// needing a wire larger than the largest one of the settings.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFCircuitSizingDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    explicit PDFCircuitSizingDialog(const pdf::PDFCircuitSizings& sizings, const pdf::PDFWireSizingSettings& settings, QWidget* parent);
    virtual ~PDFCircuitSizingDialog() override;

    QTableWidget* getTable() const { return m_table; }
    QListWidget* getIssuesList() const { return m_issuesList; }
    QLabel* getSummaryLabel() const { return m_summaryLabel; }

private:
    QTableWidget* m_table = nullptr;
    QListWidget* m_issuesList = nullptr;
    QLabel* m_summaryLabel = nullptr;
};

}   // namespace pdfviewer

#endif // PDFPOLECOUNTSDIALOG_H
