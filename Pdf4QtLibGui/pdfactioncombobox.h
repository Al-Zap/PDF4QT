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

#ifndef PDFACTIONCOMBOBOX_H
#define PDFACTIONCOMBOBOX_H

#include "pdfviewerglobal.h"

#include <QHash>
#include <QAction>
#include <QPointer>
#include <QLineEdit>

class QListWidget;
class QListWidgetItem;

namespace pdfviewer
{

/// Search box of the commands ("Tell me what you want to do..."). The commands are
/// found by the words of their names, of their place in the ribbon and of their
/// descriptions, and by other usual names of the command ("merge" finds the insertion
/// of pages from a file). The list shows the place and the shortcut of each command.
/// Commands, which can't be used now, are listed too (gray), so the user learns,
/// that they exist.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFActionComboBox : public QLineEdit
{
    Q_OBJECT

private:
    using BaseClass = QLineEdit;

public:
    PDFActionComboBox(QWidget* parent);
    virtual ~PDFActionComboBox() override;

    virtual QSize sizeHint() const override;
    virtual QSize minimumSizeHint() const override;
    virtual bool event(QEvent* event) override;

    void addQuickFindAction(QAction* action);

    /// Sets the place of the command in the ribbon
    /// \param action Command
    /// \param place Place shown in the list, for example "Measure > Scale"
    /// \param label Text of the button in the ribbon
    void setActionPlace(QAction* action, const QString& place, const QString& label);

    /// Sets the reason shown at the commands, which can't be used now
    /// \param hint Reason, for example "open a document first"
    void setUnavailableHint(const QString& hint);

    /// Command found by a text
    struct Match
    {
        QAction* action = nullptr;
        int score = 0;
    };

    /// Returns the commands found by the text, the best match is the first one.
    /// Commands, which can't be used now, are after the usable ones of a similar match.
    /// \param text Searched text
    std::vector<Match> findActions(const QString& text) const;

    /// Returns the name of the command without the mnemonic and the dots
    static QString getActionName(const QAction* action);

protected:
    virtual void focusOutEvent(QFocusEvent* event) override;

private:
    static constexpr int DEFAULT_WIDTH = 220;
    static constexpr int MAXIMUM_RESULTS = 12;

    struct ActionInfo
    {
        QString place;
        QString label;
    };

    void updateResults();
    void updateResultsGeometry();
    void hideResults();
    void moveCurrentResult(int step);
    void executeResult(QListWidgetItem* item);

    /// Returns score of the match of the action with the searched words (zero, if some word was not found)
    int getScore(const QAction* action, const QStringList& words) const;

    std::vector<QPointer<QAction>> m_actions;
    QHash<const QAction*, ActionInfo> m_actionInfos;
    QString m_unavailableHint;
    QPointer<QListWidget> m_resultsList;
};

}   // namespace pdfviewer

#endif // PDFACTIONCOMBOBOX_H
