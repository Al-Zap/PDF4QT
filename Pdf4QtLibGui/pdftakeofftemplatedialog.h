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

#ifndef PDFTAKEOFFTEMPLATEDIALOG_H
#define PDFTAKEOFFTEMPLATEDIALOG_H

#include "pdfviewerglobal.h"
#include "pdftakeofftemplate.h"

#include <QDialog>

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QTreeWidget;

namespace pdfviewer
{

/// Dialog of the takeoff templates: the starter libraries shipped with the
/// application and the job templates of the user. The chosen template is loaded
/// into the libraries of the user by the caller (see getSelectedTemplate).
class PDF4QTLIBGUILIBSHARED_EXPORT PDFTakeoffTemplatesDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    /// Creates the dialog
    /// \param takeoffItems Library of the takeoff items of the user (saved as a template)
    /// \param priceLibrary Price library of the user (saved as a template)
    /// \param userDirectory Directory of the templates of the user
    /// \param parent Parent widget
    explicit PDFTakeoffTemplatesDialog(const pdf::PDFTakeoffItemLibrary& takeoffItems,
                                       const pdf::PDFEstimateLibrary& priceLibrary,
                                       const QString& userDirectory,
                                       QWidget* parent);
    virtual ~PDFTakeoffTemplatesDialog() override;

    /// Returns the template, which the user has chosen to load
    const pdf::PDFTakeoffTemplate& getSelectedTemplate() const { return m_selectedTemplate; }

    /// Returns true, if the things of the user are updated by the template
    bool isUpdate() const;

    /// Returns the listed templates (built-in first, then the templates of the user)
    const pdf::PDFTakeoffTemplates& getTemplates() const { return m_templates; }

    /// Makes the template of the index current
    void setCurrentTemplate(int index);

    /// Adds a template from the file into the list (Open File). Returns false, if the file is not a template.
    bool openTemplateFile(const QString& fileName);

    /// Saves the libraries of the user as a template (the dialog of the name and the folders is shown)
    bool saveLibraryAsTemplate();

    /// Removes the template of the user of the index (its file is deleted)
    bool removeTemplate(int index);

    /// Reloads the list of the templates
    void reloadTemplates();

    virtual void accept() override;

private:
    void updateDetails();
    int getCurrentIndex() const;

    pdf::PDFTakeoffItemLibrary m_takeoffItems;
    pdf::PDFEstimateLibrary m_priceLibrary;
    QString m_userDirectory;
    pdf::PDFTakeoffTemplates m_templates;
    pdf::PDFTakeoffTemplates m_openedTemplates;     ///< Templates opened from the other files
    pdf::PDFTakeoffTemplate m_selectedTemplate;

    QListWidget* m_listWidget;
    QLabel* m_descriptionLabel;
    QTreeWidget* m_contentsTree;
    QCheckBox* m_updateCheckBox;
    QPushButton* m_loadButton;
    QPushButton* m_exportButton;
    QPushButton* m_removeButton;
};

/// Dialog of a new template of the libraries of the user: name, description and
/// the folders of the takeoff items in the template
class PDF4QTLIBGUILIBSHARED_EXPORT PDFSaveTakeoffTemplateDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    /// Creates the dialog
    /// \param takeoffItems Library of the takeoff items (its folders are offered)
    /// \param parent Parent widget
    explicit PDFSaveTakeoffTemplateDialog(const pdf::PDFTakeoffItemLibrary& takeoffItems, QWidget* parent);
    virtual ~PDFSaveTakeoffTemplateDialog() override;

    QString getName() const;
    QString getDescription() const;

    /// Returns the checked folders (empty = the whole library)
    QStringList getFolders() const;

    void setName(const QString& name);
    void setDescription(const QString& description);

    /// Checks only the folders (and their subfolders); an empty list checks all
    void setFolders(const QStringList& folders);

    QTreeWidget* getFoldersTree() const { return m_foldersTree; }

    virtual void accept() override;

private:
    QLineEdit* m_nameEdit;
    QPlainTextEdit* m_descriptionEdit;
    QTreeWidget* m_foldersTree;
};

}   // namespace pdfviewer

#endif // PDFTAKEOFFTEMPLATEDIALOG_H
