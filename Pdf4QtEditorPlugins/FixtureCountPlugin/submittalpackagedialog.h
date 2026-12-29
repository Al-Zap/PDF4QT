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

#ifndef SUBMITTALPACKAGEDIALOG_H
#define SUBMITTALPACKAGEDIALOG_H

#include "fixturecount.h"
#include "pdfsubmittalpackage.h"

#include <QDialog>

#include <functional>

class QCheckBox;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;

namespace pdfplugin
{

/// Builds a submittal package of the fixture types: the types (from the fixture
/// schedule or from the count) get their cut sheets (attached by hand, or found
/// in a folder by the type in the file name), the project is filled in, and the
/// package with a cover page, stamps, page numbers and bookmarks is saved as one PDF.
class SubmittalPackageDialog : public QDialog
{
    Q_OBJECT

public:
    /// \param items Items (types) to start with, without files
    /// \param defaultDirectory Directory, where the package is saved and the cut sheets are looked for at first
    /// \param parent Parent widget
    explicit SubmittalPackageDialog(const pdf::PDFSubmittalItems& items, const QString& defaultDirectory, QWidget* parent);
    virtual ~SubmittalPackageDialog() override;

    /// Creates the items of the fixture types
    static pdf::PDFSubmittalItems createItems(const FixtureTypes& types);

    /// Returns the items of the table (rows with an empty type and without files are skipped)
    pdf::PDFSubmittalItems getItems() const;

    /// Sets the items of the table
    void setItems(const pdf::PDFSubmittalItems& items);

    /// Returns the settings of the widgets
    pdf::PDFSubmittalSettings getSettings() const;

    /// Sets the project name (when the user has not typed one)
    void setProjectName(const QString& projectName);

    /// Attaches the files to the item of the row
    void attachFiles(int row, const QStringList& files);

    /// Finds the cut sheets of the types in the directory (and in its subdirectories).
    /// Files are attached to the types without files only. Returns the number of the
    /// types, which got their files.
    int findCutSheets(const QString& directory);

    /// Builds the package and writes it into the file. Returns true on success,
    /// the result is shown in the dialog.
    bool buildPackage(const QString& fileName);

    /// Returns the file of the last package written by the dialog
    const QString& getPackageFileName() const { return m_packageFileName; }

    /// Returns the result of the last build
    const pdf::PDFSubmittalPackage::Result& getLastResult() const { return m_lastResult; }

    /// Sets the function, which opens the written package in the application
    void setOpenFunction(std::function<void(const QString&)> openFunction) { m_openFunction = std::move(openFunction); }

    /// Sets the check of the file of the package (false = the file must not be written)
    void setOutputFileCheck(std::function<bool(const QString&, QWidget*)> check) { m_outputFileCheck = std::move(check); }

private:
    void onAddRow();
    void onRemoveRows();
    void onMoveRows(int direction);
    void onAttachFiles();
    void onClearFiles();
    void onFindInFolder();
    void onBuild();
    void onOpen();
    void updateUi();
    void loadSettings();
    void saveSettings() const;

    void setFilesCell(int row, const QStringList& files);
    QStringList getFiles(int row) const;
    int getCurrentRow() const;

    static void fillPositions(QComboBox* comboBox);

    QLineEdit* m_titleEdit;
    QLineEdit* m_projectNameEdit;
    QLineEdit* m_projectNumberEdit;
    QLineEdit* m_submittedToEdit;
    QLineEdit* m_submittedByEdit;
    QDateEdit* m_dateEdit;
    QPlainTextEdit* m_notesEdit;
    QTableWidget* m_itemsTable;
    QLabel* m_itemsLabel;
    QCheckBox* m_coverPageCheckBox;
    QCheckBox* m_stampTypeCheckBox;
    QLineEdit* m_typeStampTextEdit;
    QComboBox* m_typeStampPositionComboBox;
    QCheckBox* m_stampProjectCheckBox;
    QComboBox* m_projectStampPositionComboBox;
    QCheckBox* m_pageNumbersCheckBox;
    QComboBox* m_pageNumberPositionComboBox;
    QCheckBox* m_bookmarksCheckBox;
    QCheckBox* m_listMissingCheckBox;
    QPlainTextEdit* m_resultEdit;
    QPushButton* m_buildButton;
    QPushButton* m_openButton;

    QString m_defaultDirectory;
    QString m_saveDirectory;
    QString m_packageFileName;
    pdf::PDFSubmittalPackage::Result m_lastResult;
    std::function<void(const QString&)> m_openFunction;
    std::function<bool(const QString&, QWidget*)> m_outputFileCheck;
};

}   // namespace pdfplugin

#endif // SUBMITTALPACKAGEDIALOG_H
