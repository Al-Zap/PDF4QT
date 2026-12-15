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

#ifndef PDFTAKEOFFTEMPLATE_H
#define PDFTAKEOFFTEMPLATE_H

#include "pdfglobal.h"
#include "pdfestimate.h"
#include "pdftakeoffitems.h"

#include <QStringList>

#include <vector>

namespace pdf
{

/// Template of a takeoff: takeoff items together with the assemblies, the cost
/// items, the crews and the labor factors of the price library, which price them.
/// The application ships starter templates (site lighting and electrical), the
/// user saves their own job templates and loads them into their libraries.
/// A template is a JSON file (*.pdf4qttemplate).
struct PDF4QTLIBCORESHARED_EXPORT PDFTakeoffTemplate
{
    QString name;
    QString description;
    PDFTakeoffItemLibrary takeoffItems;
    PDFEstimateLibrary priceLibrary;
    QString fileName;           ///< File of the template (a resource path for the built-in templates)
    bool builtIn = false;       ///< Template shipped with the application (it can't be removed)

    bool isEmpty() const { return takeoffItems.items.empty() && priceLibrary.isEmpty(); }

    QByteArray toJson() const;
    static PDFTakeoffTemplate fromJson(const QByteArray& data, bool* ok = nullptr);

    /// Loads the template from the file. ok is false, if the file can't be read or is not a template.
    static PDFTakeoffTemplate load(const QString& fileName, bool* ok = nullptr);

    /// Saves the template into the file
    static bool save(const PDFTakeoffTemplate& takeoffTemplate, const QString& fileName);
};

using PDFTakeoffTemplates = std::vector<PDFTakeoffTemplate>;

/// What a template has added to the libraries of the user
struct PDF4QTLIBCORESHARED_EXPORT PDFTakeoffTemplateApplyResult
{
    int addedItems = 0;         ///< New takeoff items
    int updatedItems = 0;       ///< Takeoff items of the user changed by the template (only when updating)
    int keptItems = 0;          ///< Takeoff items of the user kept (the template has an item of the same path)
    int addedAssemblies = 0;
    int updatedAssemblies = 0;
    int keptAssemblies = 0;
    int addedCostItems = 0;
    int updatedCostItems = 0;
    int keptCostItems = 0;
    int addedCrews = 0;
    int addedLaborFactors = 0;

    bool hasChanges() const { return addedItems + updatedItems + addedAssemblies + updatedAssemblies + addedCostItems + updatedCostItems + addedCrews + addedLaborFactors > 0; }

    /// Returns a translated summary ("12 takeoff items added, 3 kept, ...")
    QString getSummary() const;
};

/// Templates of the takeoff: the starter library, job templates of the user,
/// creation of a template from the libraries and loading of a template into them.
class PDF4QTLIBCORESHARED_EXPORT PDFTakeoffTemplateManager
{
public:
    PDFTakeoffTemplateManager() = delete;

    /// Extension of the template files (without the dot)
    static constexpr const char* FILE_EXTENSION = "pdf4qttemplate";

    /// Value of the "format" entry of a template file
    static constexpr const char* FORMAT = "pdf4qt-takeoff-template";

    /// Returns the templates shipped with the application (the site lighting and electrical starter library)
    static PDFTakeoffTemplates getBuiltInTemplates();

    /// Returns the directory of the job templates of the user (next to the takeoff items)
    static QString getUserTemplateDirectory();

    /// Returns the templates of the user in the directory (empty = default directory), ordered by the name.
    /// Files, which are not templates, are skipped.
    static PDFTakeoffTemplates getUserTemplates(const QString& directory = QString());

    /// Returns the file name of a new template of the user in the directory (empty = default
    /// directory): the name with the characters not allowed in file names replaced
    static QString getUserTemplateFileName(const QString& name, const QString& directory = QString());

    /// Creates a template of the libraries of the user. The template has the takeoff items
    /// of the folders (and of their subfolders; all items, if no folder is given), the
    /// assemblies, which price them (linked ones, or the ones of their name), the cost
    /// items of these assemblies, the crews of the cost items and all labor factors.
    /// Without folders the whole price library goes into the template. The tax and
    /// the markup of the price library are kept in the template.
    /// \param name Name of the template
    /// \param description Description
    /// \param takeoffItems Library of the takeoff items
    /// \param priceLibrary Price library
    /// \param folders Folders of the items (empty = all items)
    static PDFTakeoffTemplate createTemplate(const QString& name,
                                             const QString& description,
                                             const PDFTakeoffItemLibrary& takeoffItems,
                                             const PDFEstimateLibrary& priceLibrary,
                                             const QStringList& folders = QStringList());

    /// Loads the template into the libraries of the user. Things of the template,
    /// which the libraries already have (the same id, or the same name - takeoff items
    /// by their path and kind, assemblies by their name and basis, cost items by their
    /// name and unit, crews and labor factors by their name) are kept as the user has
    /// them, unless update is set: then they get the values of the template (their ids
    /// stay). Links of the template (assemblies of the items, cost items of the
    /// assemblies, crews of the cost items) are redirected to the things of the user.
    /// The tax and the markup of the template are used only when updating.
    /// \param takeoffTemplate Template
    /// \param takeoffItems Library of the takeoff items of the user
    /// \param priceLibrary Price library of the user
    /// \param update Things of the user are updated by the template
    static PDFTakeoffTemplateApplyResult apply(const PDFTakeoffTemplate& takeoffTemplate,
                                               PDFTakeoffItemLibrary& takeoffItems,
                                               PDFEstimateLibrary& priceLibrary,
                                               bool update = false);

    /// Checks the links and the formulas of the template: assemblies of the items
    /// (missing, basis not matching the kind of the item), cost items of the
    /// assemblies, crews of the cost items, properties and formulas of the
    /// components. Returns the problems (empty, if the template is valid).
    static QStringList validate(const PDFTakeoffTemplate& takeoffTemplate);
};

}   // namespace pdf

#endif // PDFTAKEOFFTEMPLATE_H
