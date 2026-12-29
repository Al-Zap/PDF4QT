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


#ifndef PDFCREATEDOCUMENTDIALOG_H
#define PDFCREATEDOCUMENTDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfdocumentcreator.h"
#include "pdfoutputfilecheck.h"

#include <QDialog>
#include <QFuture>

#include <memory>

class QLabel;
class QCheckBox;
class QComboBox;
class QLineEdit;
class QListWidget;
class QPushButton;
class QProgressBar;
class QDoubleSpinBox;
class QDialogButtonBox;

namespace pdf
{
class PDFBatchCancelToken;
}

namespace pdfviewer
{

/// Settings of the pages made from the images and of the converter of the Office files
class PDF4QTLIBGUILIBSHARED_EXPORT PDFDocumentCreatorSettingsWidget : public QWidget
{
    Q_OBJECT

public:
    explicit PDFDocumentCreatorSettingsWidget(QWidget* parent);

    pdf::PDFDocumentCreatorSettings getSettings() const;
    void setSettings(const pdf::PDFDocumentCreatorSettings& settings);

    /// Shows or hides the option of the bookmarks (a batch converts each file alone)
    void setBookmarkOptionVisible(bool visible);

    /// Returns an error message, if the typed CAD scale is not understood (the settings
    /// hold the automatic scale then), otherwise an empty text
    QString getCadScaleError() const;

private:
    void updateUi();

    QComboBox* m_pageSizeComboBox = nullptr;
    QComboBox* m_orientationComboBox = nullptr;
    QComboBox* m_placementComboBox = nullptr;
    QDoubleSpinBox* m_marginSpinBox = nullptr;
    QCheckBox* m_bookmarkCheckBox = nullptr;
    QComboBox* m_officeConverterComboBox = nullptr;
    QLabel* m_officeConverterLabel = nullptr;
    QComboBox* m_cadPaperComboBox = nullptr;
    QComboBox* m_cadScaleComboBox = nullptr;
    QComboBox* m_cadUnitComboBox = nullptr;
    QCheckBox* m_cadLayoutsCheckBox = nullptr;
    QLabel* m_cadConverterLabel = nullptr;
};

/// Dialog of the settings of the conversion of the images and the Office files in a batch
class PDF4QTLIBGUILIBSHARED_EXPORT PDFDocumentCreatorSettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit PDFDocumentCreatorSettingsDialog(const pdf::PDFDocumentCreatorSettings& settings, QWidget* parent);

    pdf::PDFDocumentCreatorSettings getSettings() const;

    virtual void accept() override;

private:
    PDFDocumentCreatorSettingsWidget* m_settingsWidget = nullptr;
    QLabel* m_errorLabel = nullptr;
};

/// Creation of a PDF document from images, Office files and PDF files (File > Create PDF,
/// drop of images or Office files onto the window). The files are joined in their order
/// into one PDF file, which is written in a worker thread and then opened.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFCreateDocumentDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    explicit PDFCreateDocumentDialog(QWidget* parent);
    virtual ~PDFCreateDocumentDialog() override;

    /// Adds the files to the list (unsupported files are ignored)
    void addFiles(const QStringList& files);

    /// Returns the files of the list, in their order
    QStringList getFiles() const;

    void setOutputFile(const QString& fileName);
    QString getOutputFile() const;

    pdf::PDFDocumentCreatorSettings getSettings() const;
    void setSettings(const pdf::PDFDocumentCreatorSettings& settings);

    /// Sets the check of the output file, which is called before the file is written
    /// (see PDFProgramController::checkOutputFile)
    void setOutputFileCheck(PDFOutputFileCheck check) { m_outputFileCheck = std::move(check); }

    /// Starts the creation (in a worker thread), returns false, if it can't be started
    bool startCreation();

    /// Returns true, while the document is being created
    bool isRunning() const { return m_running; }

    /// Returns the written file after a successful creation
    const QString& getCreatedFile() const { return m_createdFile; }

    /// Returns the error message of the last creation
    const QString& getErrorMessage() const { return m_errorMessage; }

    /// Returns the warnings of the last creation (parts of the files missing in the document)
    const QStringList& getWarnings() const { return m_warnings; }

    virtual void reject() override;

protected:
    virtual void dragEnterEvent(QDragEnterEvent* event) override;
    virtual void dragMoveEvent(QDragMoveEvent* event) override;
    virtual void dropEvent(QDropEvent* event) override;

private:
    struct CreationResult
    {
        QString fileName;
        QString errorMessage;
        QStringList warnings;
        bool cancelled = false;
        int pageCount = 0;
    };

    void createUi();
    void updateUi();
    void loadSettings();
    void saveSettings() const;
    void updateSuggestedOutputFile();
    void showError(const QString& message);

    void onAddFiles();
    void onRemoveFiles();
    void onMoveUp();
    void onMoveDown();
    void onSortByName();
    void onBrowseOutput();
    void onProgress(int index, int count, const QString& fileName);
    void onCreationFinished();

    QListWidget* m_filesList = nullptr;
    QPushButton* m_addFilesButton = nullptr;
    QPushButton* m_removeFilesButton = nullptr;
    QPushButton* m_moveUpButton = nullptr;
    QPushButton* m_moveDownButton = nullptr;
    QPushButton* m_sortButton = nullptr;
    PDFDocumentCreatorSettingsWidget* m_settingsWidget = nullptr;
    QLineEdit* m_outputFileEdit = nullptr;
    QPushButton* m_browseOutputButton = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QLabel* m_statusLabel = nullptr;
    QPushButton* m_createButton = nullptr;
    QDialogButtonBox* m_buttonBox = nullptr;

    bool m_running = false;
    bool m_outputFileEdited = false;
    bool m_settingOutputFile = false;
    QString m_createdFile;
    QString m_errorMessage;
    QStringList m_warnings;
    QFuture<CreationResult> m_future;
    PDFOutputFileCheck m_outputFileCheck;
    QString m_confirmedFileName;    ///< File name, whose replacement was confirmed in the file dialog
    std::shared_ptr<pdf::PDFBatchCancelToken> m_cancelToken;
};

}   // namespace pdfviewer

#endif // PDFCREATEDOCUMENTDIALOG_H
