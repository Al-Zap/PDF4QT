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


#ifndef PDFLINKEDWORKBOOKDIALOG_H
#define PDFLINKEDWORKBOOKDIALOG_H

#include "pdfviewerglobal.h"
#include "pdflinkedworkbook.h"

#include <QDialog>
#include <QStringList>

#include <functional>

class QAction;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

namespace pdfviewer
{
class PDFProgramController;

/// Dialog of the Excel workbook linked to the document: file of the workbook,
/// update on save and the named cells of the takeoff (Named Cell, Item,
/// Quantity, Total, Unit), which the user's own sheets use.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFLinkedWorkbookDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    /// Result of the dialog, when the user has removed the link
    static constexpr int Unlinked = 2;

    /// \param settings Current link (can be invalid)
    /// \param suggestedFileName File name of the workbook offered, when there is no link
    /// \param workbook Takeoff sheets of the document (the named cells are listed)
    /// \param parent Parent widget
    explicit PDFLinkedWorkbookDialog(const pdf::PDFLinkedWorkbookSettings& settings,
                                     const QString& suggestedFileName,
                                     const pdf::PDFXlsxWorkbook& workbook,
                                     QWidget* parent);
    virtual ~PDFLinkedWorkbookDialog() override;

    /// Returns the link edited by the user
    pdf::PDFLinkedWorkbookSettings getSettings() const;

    /// Returns the named cells listed by the dialog
    QStringList getNames() const;

    virtual void accept() override;

private:
    void onBrowse();
    void onCopyName();
    void onOpenWorkbook();
    void updateButtons();

    QLineEdit* m_fileNameEdit = nullptr;
    QCheckBox* m_updateOnSaveCheckBox = nullptr;
    QTableWidget* m_namesTable = nullptr;
    QPushButton* m_copyNameButton = nullptr;
    QPushButton* m_openButton = nullptr;
    QPushButton* m_unlinkButton = nullptr;
};

/// Keeps the linked workbook in step with the takeoff: the workbook is
/// written, when the document is saved (when the link asks for it), or by the
/// command Update Workbook.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFLinkedWorkbookController : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFLinkedWorkbookController(PDFProgramController* programController, QWidget* dialogParent, QObject* parent);
    virtual ~PDFLinkedWorkbookController() override;

    /// Action, which opens the dialog of the linked workbook
    QAction* getLinkAction() const { return m_linkAction; }

    /// Action, which writes the takeoff into the linked workbook now
    QAction* getUpdateAction() const { return m_updateAction; }

    /// Returns the workbook linked to the current document
    pdf::PDFLinkedWorkbookSettings getLink() const;

    /// Links the workbook to the document (one step of the undo history),
    /// invalid settings remove the link
    void setLink(const pdf::PDFLinkedWorkbookSettings& settings);

    /// Writes the takeoff into the linked workbook
    /// \param errorMessage Error message
    /// \returns true, if the workbook was written
    bool updateWorkbook(QString* errorMessage);

    /// Shows the errors of the update in a message box (default), otherwise only in the status bar
    void setShowErrors(bool showErrors) { m_showErrors = showErrors; }

    using ConfirmationHandler = std::function<bool(const QString&)>;

    /// Sets the function asking the user, if the workbook can be written (the argument
    /// is the file name of the workbook). A message box is shown by default.
    void setConfirmationHandler(ConfirmationHandler handler) { m_confirmationHandler = std::move(handler); }

    /// Returns true, if the user has linked or confirmed the workbook for the document on this
    /// computer. The link is a part of the document, so a document of somebody else, or a
    /// copy of a document, must not write into a workbook without asking.
    static bool isWorkbookConfirmed(const QString& documentFileName, const QString& workbookFileName);

    /// Remembers, that the document can write into the workbook
    static void setWorkbookConfirmed(const QString& documentFileName, const QString& workbookFileName);

    /// Opens the dialog of the linked workbook
    void showDialog();

signals:
    void statusMessageRequested(QString message, int time);

private:
    void onDocumentSaved(QString fileName);
    void onUpdateTriggered();
    void updateActions();
    bool confirmWorkbook(const QString& documentFileName, const QString& workbookFileName);
    void reportUpdate(bool updated, const QString& workbookFileName, const QString& errorMessage);

    PDFProgramController* m_programController;
    QWidget* m_dialogParent;
    QAction* m_linkAction = nullptr;
    QAction* m_updateAction = nullptr;
    bool m_showErrors = true;
    ConfirmationHandler m_confirmationHandler;
    QString m_unsavedDocumentWorkbook; ///< Workbook linked by the user to a document, which has no file yet
    QStringList m_refusedWorkbooks; ///< Workbooks refused by the user in this window (see \ref confirmWorkbook)
};

}   // namespace pdfviewer

#endif // PDFLINKEDWORKBOOKDIALOG_H
