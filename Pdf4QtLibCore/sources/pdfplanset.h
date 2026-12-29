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

#ifndef PDFPLANSET_H
#define PDFPLANSET_H

#include "pdfdocument.h"
#include "pdfmarkupslist.h"
#include "pdfestimateworksheet.h"
#include "pdftakeoffitems.h"
#include "pdfsheetreplace.h"
#include "pdftextlayout.h"

#include <QJsonObject>
#include <QStringList>
#include <QDateTime>
#include <QRectF>
#include <QCoreApplication>

#include <map>
#include <optional>
#include <vector>

class QRegularExpression;

namespace pdf
{

class PDFOperationControl;

/// File of a plan set
struct PDF4QTLIBCORESHARED_EXPORT PDFPlanSetFile
{
    QString fileName;   ///< Absolute path of the PDF file
    QString label;      ///< Name shown instead of the file name (for example "Electrical"), can be empty
    QString role;       ///< Role of the file in the job (plans, addendum, revision, ...), free text, can be empty

    bool operator==(const PDFPlanSetFile&) const = default;
};

using PDFPlanSetFiles = std::vector<PDFPlanSetFile>;

/// Job of a plan set - one takeoff and one estimate for all PDF files of the set
/// (bid sets come as one PDF for each discipline, plus addenda). The markups stay
/// in the PDF files, the job holds what belongs to the whole job:
///  - takeoff items of the job: their definitions (name, folder, assembly, properties)
///    win over the copies written into the markups of the files, so all files are
///    measured and priced by the same items, even when a file was marked up with an
///    older version of the item,
///  - job values of the properties of the items (depth of the trench, labor factor
///    of the job); the own values of a markup still win over them,
///  - assemblies pricing the takeoff labels (fixture types such as SL1, which are other
///    fixtures on other jobs) - picked or confirmed by the user for this job,
///  - estimate worksheet of the whole job (extra lines, quantities and unit costs of
///    the job, alternates, markups, the bid summary and the proposal).
/// It is stored in the entry "job" of the set file. Entries of the job, which this
/// class does not know, are kept.
struct PDF4QTLIBCORESHARED_EXPORT PDFPlanSetJob
{
    PDFTakeoffItemList items;                               ///< Takeoff items of the job
    std::map<QString, PDFTakeoffPropertyList> inputs;       ///< Job values of the properties, by the id of the item
    std::map<std::pair<QString, PDFAssemblyBasis>, QString> labelAssemblies; ///< Id of the assembly pricing the takeoff label (trimmed, lower case) by the basis; empty id = no price
    PDFEstimateWorksheet worksheet;                         ///< Estimate worksheet of the job
    QJsonObject extraData;                                  ///< Entries of the job not known to this class

    bool operator==(const PDFPlanSetJob&) const = default;

    /// Returns true, if the job has no data (the set file has no job entry then)
    bool isEmpty() const;

    /// Returns the item of the job with the id, or nullptr
    const PDFTakeoffItem* findItem(const QString& id) const;

    /// Adds the item or replaces the item with the same id
    void setItem(const PDFTakeoffItem& item);

    /// Removes the item and its job values
    void removeItem(const QString& id);

    /// Returns the job values of the properties of the item
    PDFTakeoffPropertyList getInputs(const QString& itemId) const;

    /// Sets the job values of the properties of the item. A property with an empty
    /// value is removed, so the value of the item is used again.
    void setInputs(const QString& itemId, const PDFTakeoffPropertyList& inputs);

    /// Returns the properties of the item with the job values applied (value of the
    /// item, if the job has no value of the property)
    PDFTakeoffPropertyList getJobProperties(const QString& itemId, const PDFTakeoffPropertyList& itemProperties) const;

    /// Applies the job to the markups of the set: markups of the items of the job get
    /// the name, the folder, the assembly and the properties of the item of the job,
    /// properties get the job values (own values of the markups stay in takeoffInputs,
    /// so they still win).
    void apply(PDFMarkupsListItems& markups) const;

    /// Returns the key of the job values of a takeoff label (the inputs map), which
    /// is priced by an assembly with the properties of its takeoff item, but whose
    /// markups have no takeoff item (fixture types A, B counted by Find Similar and
    /// priced as Pole Light in the estimator, see PDFEstimator::applyAssemblyItemProperties)
    static QString getLabelKey(const QString& label);

    /// Applies the job values of the takeoff labels (see getLabelKey) to the markups
    /// without a takeoff item, which have the properties of the item of their assembly
    void applyLabelValues(PDFMarkupsListItems& markups) const;

    /// Sets the assembly, which prices the takeoff label in this job. The price library
    /// remembers the assemblies of the labels too (PDFAssembly::aliases), but only to
    /// offer them in the next job, where the same label can be another fixture.
    /// \param label Takeoff label (fixture type or subject of the markups)
    /// \param basis Basis of the assembly
    /// \param assemblyId Assembly, an empty id = the label has no price in this job
    void setLabelAssembly(const QString& label, PDFAssemblyBasis basis, const QString& assemblyId);

    /// Changes the aliases of the assemblies of the price library to the assemblies of
    /// this job, see setLabelAssembly. An assembly removed from the library is ignored,
    /// the label is then priced as the library remembers it. The changed library is only
    /// for the prices of this job, it must not be saved.
    void applyLabelAssemblies(PDFEstimateLibrary& library) const;

    /// Returns the takeoff rows priced by an assembly, which the price library remembers
    /// from an earlier job and which was not confirmed for this job (the first line of
    /// the estimate of each label and basis). Rows excluded from the bid, rows priced by
    /// the name of the assembly and rows of the takeoff items linked to an assembly are
    /// not returned.
    /// \param estimate Estimate of the job
    /// \param library Price library with the assemblies of the job, see applyLabelAssemblies
    /// \param markups Markups of the job
    std::vector<PDFEstimateLine> getUnconfirmedPrices(const PDFEstimate& estimate, const PDFEstimateLibrary& library, const PDFMarkupsListItems& markups) const;

    /// Returns the takeoff items used by the markups (each item once; the item of the
    /// library, if the library has the id, otherwise the item as written in the markups)
    static PDFTakeoffItemList getMarkupItems(const PDFMarkupsListItems& markups, const PDFTakeoffItemLibrary* library);

    /// Adds the items used by the markups, which the job doesn't have yet.
    /// Returns count of the added items.
    int addItems(const PDFTakeoffItemList& newItems);

    /// Replaces the items of the job by the items of the library with the same id.
    /// Returns count of the changed items.
    int updateItemsFromLibrary(const PDFTakeoffItemLibrary& library);

    /// Merges the worksheets of the files of the set into one worksheet of the job:
    /// extra lines, overrides and alternates of all worksheets (the first worksheet
    /// wins, when a line or an alternate is in more of them), the job header and the
    /// rates of the first worksheet, which has them, the lines of the inclusions,
    /// exclusions, assumptions, addenda and open questions of all worksheets. The
    /// addenda are reviewed only when they are reviewed in all worksheets having them.
    static PDFEstimateWorksheet mergeWorksheets(const std::vector<PDFEstimateWorksheet>& worksheets);

    QJsonObject toJson() const;
    static PDFPlanSetJob fromJson(const QJsonObject& object);
};

/// Plan set - several PDF files handled as one set of drawings (bid sets often
/// arrive as one PDF for each sheet or for each discipline, plus addenda). The set
/// is stored in a small JSON file (*.pdf4qtset) next to the drawings, the paths of the
/// files are stored relative to it, so the folder can be moved or copied. The markups,
/// counts and measurements stay in the PDF files (other viewers see them, Replace
/// Sheets keeps them), the set only lists the files.
///
/// The entry "job" holds the job of the set (see PDFPlanSetJob): takeoff items, job
/// values of their properties and the estimate worksheet of all files. Other entries
/// of the JSON object, which this class does not know, are kept when the set is
/// read and written again.
class PDF4QTLIBCORESHARED_EXPORT PDFPlanSet
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFPlanSet)

public:
    PDFPlanSet() = default;

    /// Suffix of the set files (without the dot)
    static QString getFileSuffix() { return QStringLiteral("pdf4qtset"); }

    /// Returns the file name with the suffix of the set files. The suffix is added also to
    /// a name with a point (Phase 1.2), such a file would not be recognized as a set.
    static QString getFileNameWithSuffix(const QString& fileName);

    /// Value of the entry "format" of the set file
    static QString getFormatName() { return QStringLiteral("PDF4QT Plan Set"); }

    /// Version of the format written by this class
    static constexpr int FORMAT_VERSION = 1;

    const QString& getName() const { return m_name; }
    void setName(const QString& name) { m_name = name; }

    /// Returns the name of the set, or the base name of the set file, or of the only PDF, or "Plan Set"
    QString getDisplayName() const;

    /// File name of the set file, empty, if the set was not saved yet
    const QString& getFileName() const { return m_fileName; }
    void setFileName(const QString& fileName) { m_fileName = fileName; }

    const PDFPlanSetFiles& getFiles() const { return m_files; }
    size_t getFileCount() const { return m_files.size(); }
    bool isEmpty() const { return m_files.empty(); }

    /// Returns the file with the index, or nullptr, if the index is invalid
    const PDFPlanSetFile* getFile(int index) const;

    /// Adds the file to the end of the set. Returns false, if the file is already in the set.
    bool addFile(const QString& fileName, const QString& label = QString(), const QString& role = QString());

    /// Adds all PDF files of the folder (in the natural order of the names). Returns count
    /// of the added files (files already in the set are not added again).
    int addFolder(const QString& directory, bool recursive);

    /// Removes the file from the set (the file itself is not touched)
    void removeFile(int index);

    /// Moves the file to another position in the set
    void moveFile(int from, int to);

    /// Changes the label of the file
    void setFileLabel(int index, const QString& label);

    /// Returns index of the file in the set, or -1. Paths are compared after they
    /// are made absolute and clean (case insensitive on Windows).
    int indexOf(const QString& fileName) const;

    /// Returns the label of the file, or its file name, if it has no label
    static QString getFileDisplayName(const PDFPlanSetFile& file);

    /// Returns true, if both paths point to the same file
    static bool isSameFile(const QString& left, const QString& right);

    /// Additional entries of the set file, which are not interpreted by this class
    const QJsonObject& getExtraData() const { return m_extraData; }
    void setExtraData(const QJsonObject& extraData) { m_extraData = extraData; }

    /// Returns the job of the set (entry "job" of the set file)
    PDFPlanSetJob getJob() const;

    /// Sets the job of the set (an empty job removes the entry "job")
    void setJob(const PDFPlanSetJob& job);

    /// Creates the JSON object of the set. Paths are written relative to the directory
    /// (and also as absolute paths, which are used, when the relative path is not found).
    QJsonObject toJson(const QString& baseDirectory) const;

    /// Reads the set from the JSON object
    /// \param object JSON object
    /// \param baseDirectory Directory of the set file
    /// \param errorMessage Error message, if the set can't be read
    static std::optional<PDFPlanSet> fromJson(const QJsonObject& object, const QString& baseDirectory, QString* errorMessage);

    /// Writes the set into a file and remembers the file name
    bool save(const QString& fileName, QString* errorMessage);

    /// Reads the set from a file
    static std::optional<PDFPlanSet> load(const QString& fileName, QString* errorMessage);

    /// Merges the changes of two programs, which have the same set open (the editor adds
    /// plans and takeoff items, the estimator edits the worksheet). A part changed by only
    /// one of them is taken from it; when both changed the same part, this program wins.
    /// Files, takeoff items, job values and entries unknown to this class are compared one
    /// by one, so files added by both are in the result; the worksheet is one part.
    /// \param base Set, as it was in the file, when it was read or written here
    /// \param own Set of this program
    /// \param other Set, which is in the file now
    static PDFPlanSet merge(const PDFPlanSet& base, const PDFPlanSet& own, const PDFPlanSet& other);

    bool operator==(const PDFPlanSet&) const = default;

private:
    static QString normalizePath(const QString& fileName);

    QString m_name;
    QString m_fileName;
    PDFPlanSetFiles m_files;
    QJsonObject m_extraData;
};

/// What the plan set needs to know about one of its files: the sheets and the markups.
/// It is read from the document of an open tab, or from the file on the disk.
struct PDF4QTLIBCORESHARED_EXPORT PDFPlanSetFileContent
{
    QString errorMessage;           ///< The file could not be read (empty = success)
    PDFInteger pageCount = 0;
    QStringList sheetNames;         ///< Name of each page (see PDFMarkupsList::getSheetNames)
    PDFMarkupsListItems markups;    ///< Markups of all pages (see PDFMarkupsList::collect)
    PDFEstimateWorksheet worksheet; ///< Estimate worksheet stored in the file (see PDFEstimateWorksheet::load)
    QDateTime lastModified;         ///< Time of the last modification of the file, when it was read (also of a file, which can't be read)
    bool fromOpenDocument = false;  ///< Content was read from the document of an open tab
    QByteArray drawingKey;          ///< Key of the drawings (see PDFPlanSetIndex::getDrawingKey), set when some sheet has no sheet number in its label
    bool titleBlockNamesPending = false; ///< Sheet numbers of the title blocks are being read, the takeoff is complete already

    bool isValid() const { return errorMessage.isEmpty(); }
};

using PDFPlanSetFileContents = std::vector<PDFPlanSetFileContent>;

/// Sheet of the plan set
struct PDF4QTLIBCORESHARED_EXPORT PDFPlanSetSheet
{
    int fileIndex = -1;
    PDFInteger pageIndex = -1;
    QString sheetName;      ///< Name of the sheet in its file ("E-101 SITE LIGHTING PLAN", "Page 3")
    QString name;           ///< Name unique in the set, the file name is added, when the name repeats in more files
    QString key;            ///< Sheet number key used to pair the sheets (see PDFPlanSetIndex::getSheetKey), can be empty
    bool duplicateKey = false; ///< Another sheet of the set has the same sheet number
};

using PDFPlanSetSheets = std::vector<PDFPlanSetSheet>;

/// Occurrence of a searched text in a file of the plan set
struct PDF4QTLIBCORESHARED_EXPORT PDFPlanSetFindResult
{
    int fileIndex = -1;
    PDFInteger pageIndex = -1;
    QString matched;
    QString context;
    QRectF rectangle;       ///< Bounding rectangle of the match on the page (page coordinates)
};

using PDFPlanSetFindResults = std::vector<PDFPlanSetFindResult>;

/// Sheets of one file of the set, which are replaced by the sheets of a revision
struct PDF4QTLIBCORESHARED_EXPORT PDFPlanSetReplaceFile
{
    int fileIndex = -1;
    PDFSheetReplacePairs pairs;
};

/// Pairing of the sheets of a revision file with the sheets of the set
struct PDF4QTLIBCORESHARED_EXPORT PDFPlanSetReplacePlan
{
    std::vector<PDFPlanSetReplaceFile> files;   ///< Files of the set with their pairs, in the order of the set
    std::vector<PDFInteger> unmatchedPages;     ///< Pages of the revision, which have no sheet in the set
    QStringList unmatchedNames;                 ///< Names of the unmatched pages (parallel to unmatchedPages)

    /// Returns count of the paired sheets
    int getPairCount() const;
};

/// Sheet names of the title blocks are slow to find (text of all pages is read). They are
/// remembered by the drawing key of the document (PDFPlanSetIndex::getDrawingKey) in a small
/// file of the shared application data directory, so a plan read again (after the editor saved
/// its markups) or opened by another program (the estimator) gets its sheet names at once.
class PDF4QTLIBCORESHARED_EXPORT PDFPlanSetSheetNameCache
{
public:
    /// Reads the cache from the file (a missing or damaged file is an empty cache)
    void load(const QString& fileName);

    /// Writes the cache into the file
    bool save(const QString& fileName) const;

    /// Returns the title block names of the drawing key (see PDFPlanSetIndex::findTitleBlockNames)
    std::optional<QStringList> find(const QByteArray& key) const;

    /// Remembers the title block names of the drawing key (the most recent entry),
    /// the oldest entries are removed above MAXIMUM_ENTRIES
    void insert(const QByteArray& key, const QStringList& titleBlockNames);

    int getCount() const { return int(m_entries.size()); }

    /// File of the cache in the shared application data directory
    static QString getDefaultFileName();

    static constexpr int MAXIMUM_ENTRIES = 200;

private:
    struct Entry
    {
        QByteArray key;
        QStringList names;
    };

    /// Entries, the most recently inserted last
    std::vector<Entry> m_entries;
};

/// Functions, which make one set of the files: sheets of all files, markups of all
/// files (the takeoff of the set), search in all files and pairing of the sheets
/// of a revision with the sheets of the set.
class PDF4QTLIBCORESHARED_EXPORT PDFPlanSetIndex
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFPlanSetIndex)

public:
    PDFPlanSetIndex() = delete;

    /// Reads a document from the file (documents protected by a password are not read)
    /// \param fileName File name
    /// \param errorMessage Error message, if the document can't be read
    static PDFDocumentPointer readDocument(const QString& fileName, QString* errorMessage);

    /// Reads the content of a document. Text of AutoCAD SHX fonts (invisible annotations,
    /// see PDFSheetReplace::isDrawingAnnotation) is not a markup.
    /// \param document Document
    /// \param detectSheetNames Sheets without a sheet number in the page label get the sheet
    ///        number and the title from the title block (text of the pages is read, it is slow)
    static PDFPlanSetFileContent readContent(const PDFDocument* document, bool detectSheetNames);

    /// Creates the text layouts of all pages of the document
    /// \param document Document
    /// \param operationControl Cancellation (pages are left empty, when it is cancelled)
    static PDFTextLayoutStorage createTextLayouts(const PDFDocument* document, const PDFOperationControl* operationControl = nullptr);

    /// Returns true, if some sheet of the content has no sheet number in its name
    static bool hasUnnamedSheet(const PDFPlanSetFileContent& content);

    /// Finds the sheet names in the title blocks of the pages (text of all pages is read,
    /// it is the slow part of reading a large plan). Returns the name of each page, an empty
    /// name for a page without a sheet number in its title block, or an empty list, when
    /// the operation was cancelled.
    /// \param document Document
    /// \param operationControl Cancellation
    static QStringList findTitleBlockNames(const PDFDocument* document, const PDFOperationControl* operationControl = nullptr);

    /// Sheets without a sheet number get the name of their title block
    /// \param content Content
    /// \param titleBlockNames Names of the title blocks (see findTitleBlockNames)
    static void applyTitleBlockNames(PDFPlanSetFileContent& content, const QStringList& titleBlockNames);

    /// Returns the key of the drawings of the document: a hash of the page boxes, rotations,
    /// resources, content streams and form XObjects of all pages and of the sheet names of the
    /// labels, i.e. of everything the title block names are found from. Markups do not change
    /// it, so a file saved by the editor with new markups keeps its key.
    /// \param document Document
    /// \param sheetNames Sheet names of the labels (see PDFMarkupsList::getSheetNames)
    static QByteArray getDrawingKey(const PDFDocument* document, const QStringList& sheetNames);

    /// Reads the content of a file on the disk (with the sheet names of the title blocks)
    static PDFPlanSetFileContent readFile(const QString& fileName);

    /// Reads the content of a file on the disk quickly: the sheet names of the title blocks
    /// are taken from the cache. When they are not there, the content gets the drawing key and
    /// \p titleBlockNamesPending, and the document is returned for findTitleBlockNames.
    /// \param fileName File name
    /// \param cache Cache of the title block names (can be nullptr)
    /// \param document Document, when the title block names are pending
    static PDFPlanSetFileContent readFileQuickly(const QString& fileName, const PDFPlanSetSheetNameCache* cache, PDFDocumentPointer* document);

    /// Returns the sheet number key of the sheet name: the sheet number (E-101) of the
    /// name in upper case without spaces, dashes, dots and underscores (E101), or an
    /// empty string, if the name has no sheet number (Page 3).
    static QString getSheetKey(const QString& sheetName);

    /// Creates the sheets of the set. Names of the sheets, which are used in more files
    /// (Page 1, or the same sheet number in two files), get the label of the file
    /// in front of them, so each sheet has a unique name in the set.
    /// \param set Plan set
    /// \param contents Content of each file of the set (parallel to the files)
    static PDFPlanSetSheets createSheets(const PDFPlanSet& set, const PDFPlanSetFileContents& contents);

    /// Collects the markups of all files. Sheet names of the markups are the unique
    /// names of the sheets in the set, so the takeoff summary and the workbook have
    /// one column / tab for each sheet of the set.
    /// \param sheets Sheets of the set (see \ref createSheets)
    /// \param contents Content of each file of the set
    /// \param[out] fileIndices Index of the file of each markup (optional)
    static PDFMarkupsListItems collectMarkups(const PDFPlanSetSheets& sheets,
                                              const PDFPlanSetFileContents& contents,
                                              std::vector<int>* fileIndices);

    /// Returns index of the sheet of the page, or -1
    static int findSheet(const PDFPlanSetSheets& sheets, int fileIndex, PDFInteger pageIndex);

    /// Finds the text in the document (text layouts of all pages are created). The text
    /// of AutoCAD SHX fonts stored in invisible annotations is searched too.
    /// \param document Document
    /// \param fileIndex Index of the file in the set (stored in the results)
    /// \param expression Regular expression (see PDFRedactSearch::createExpression)
    static PDFPlanSetFindResults find(const PDFDocument* document, int fileIndex, const QRegularExpression& expression);

    /// Pairs the sheets of the revision with the sheets of the set:
    ///  - a file of the set with the same file name as the revision gets the revision
    ///    page by page (the same sheet names first, then in the order of the pages),
    ///  - otherwise each sheet of the revision replaces the sheet of the set with the same
    ///    sheet number (a sheet number found in more files of the set is not paired);
    ///    a revision with a single page without a sheet name takes the sheet number
    ///    from its file name (one PDF for each sheet).
    /// \param set Plan set
    /// \param contents Content of each file of the set
    /// \param revisionFileName File name of the revision
    /// \param revisionSheetNames Sheet names of the pages of the revision (PDFMarkupsList::getSheetNames)
    static PDFPlanSetReplacePlan createReplacePlan(const PDFPlanSet& set,
                                                   const PDFPlanSetFileContents& contents,
                                                   const QString& revisionFileName,
                                                   const QStringList& revisionSheetNames);
};

}   // namespace pdf

#endif // PDFPLANSET_H
