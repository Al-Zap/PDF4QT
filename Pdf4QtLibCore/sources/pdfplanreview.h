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

#ifndef PDFPLANREVIEW_H
#define PDFPLANREVIEW_H

#include "pdfsheetlinks.h"
#include "pdfsequence.h"

#include <QRectF>
#include <QStringList>

#include <functional>
#include <vector>

namespace pdf
{
class PDFDocumentBuilder;

/// Problem found by a check of the plan review
struct PDF4QTLIBCORESHARED_EXPORT PDFPlanReviewIssue
{
    enum class Kind
    {
        MissingSheet,       ///< Reference to a sheet ("SEE SHEET C09.2"), which is not in the set
        DuplicateTag,       ///< Numbered tag (pole, circuit), whose number is used more than once
        SkippedTag,         ///< Number skipped in a sequence of numbered tags
        UncountedTag,       ///< Fixture tag on the plan without a count marker of its type
        UncountedSheet,     ///< Sheet with fixture tags of the counted types, but without count markers
        MarkerTagMismatch   ///< Count marker of one type placed next to the tag of another type
    };

    Kind kind = Kind::MissingSheet;
    PDFInteger pageIndex = -1;
    QRectF rectangle;               ///< Place of the problem (page space)
    QString text;                   ///< Subject of the problem (sheet number, tag)
    QString description;            ///< Text of the problem (comment of the cloud)
    PDFObjectReference annotation;  ///< Annotation of the problem (numbered tag, count marker), or invalid

    bool operator==(const PDFPlanReviewIssue&) const = default;
};

using PDFPlanReviewIssues = std::vector<PDFPlanReviewIssue>;

/// Word of the text of a page, which is a numbered tag (P12, C-3)
struct PDF4QTLIBCORESHARED_EXPORT PDFPlanReviewTextTag
{
    PDFInteger pageIndex = -1;
    QString text;       ///< Text of the tag as written
    QString prefix;     ///< Prefix of the tag (capitals, P)
    PDFInteger number = 0;
    QRectF rectangle;   ///< Rectangle of the tag (page space)
};

using PDFPlanReviewTextTags = std::vector<PDFPlanReviewTextTag>;

/// Checks of the plan review, which find the usual review comments of a plan
/// set in seconds: references to sheets, which are not in the set, numbered
/// tags used twice and numbers skipped in a sequence of tags. The checks of the
/// fixture count (tags without a marker) are made by the fixture count plugin,
/// which reports them by the same issues. Issues can be marked on the sheets by
/// revision clouds with the description of the problem as the comment.
class PDF4QTLIBCORESHARED_EXPORT PDFPlanReview
{
public:
    PDFPlanReview() = delete;

    /// Name of the entry of the cloud annotation, which marks the clouds created by the plan review
    static constexpr const char* REVIEW_CLOUD_KEY = "PDF4QT_PlanReview";

    /// Returns the key, under which the sheet numbers are compared: capitals
    /// without spaces and dashes (E-101 is E101, C09.2 is not C092)
    static QString getSheetKey(const QString& number);

    /// Returns the expression of a reference to a sheet: SEE SHEET C09.2, SEE E-101,
    /// REFER TO SHEET E2, SHEETS E-101 AND E-102, CONTINUED ON E-102, MATCHLINE SEE C09.2,
    /// a detail callout 3/E-501
    static QRegularExpression getReferenceExpression();

    /// Returns the sheet numbers of the set: the numbers of the pages (page labels
    /// and title blocks) and the sheet numbers in the names of the sheets (bookmarks)
    /// \param sheets Sheet numbers of the pages
    /// \param sheetNames Names of the sheets (one for each page, can be empty)
    static QStringList getSetSheetNumbers(const PDFSheetLinks::Sheets& sheets, const QStringList& sheetNames);

    /// Finds the references to sheets, which are not in the set
    /// \param storage Text layouts of all pages of the document
    /// \param setSheetNumbers Sheet numbers of the set (\ref getSetSheetNumbers)
    static PDFPlanReviewIssues findMissingSheets(const PDFTextLayoutStorage& storage, const QStringList& setSheetNumbers);

    /// Checks the numbered tags of the document (PDF4QT_Sequence): numbers used more
    /// than once and numbers skipped in each sequence (on each page, if the sequence
    /// starts again on each page)
    /// \param document Document
    /// \param sequences Sequences of the user (prefix, start, step, scope of the tags),
    ///        tags of other sequences are checked with the start 1, the step 1 and over
    ///        the whole document
    /// \param duplicates Report the numbers used more than once
    /// \param skipped Report the skipped numbers
    static PDFPlanReviewIssues checkSequenceTags(const PDFDocument* document, const PDFSequences& sequences, bool duplicates, bool skipped);

    /// Returns the expression of the numbered tags in the text with the prefixes (P, C-, POLE)
    static QRegularExpression getTextTagExpression(const QStringList& prefixes);

    /// Finds the numbered tags with the prefixes in the text of the pages. Tags in
    /// the columns of a table (pole schedule, panel schedule) are left out.
    /// \param storage Text layouts of all pages of the document
    /// \param prefixes Prefixes of the tags (P, C)
    static PDFPlanReviewTextTags findTextTags(const PDFTextLayoutStorage& storage, const QStringList& prefixes);

    /// Checks the numbered tags of the text: numbers used more than once and numbers
    /// skipped (from the lowest number to the highest one), each prefix separately
    /// \param tags Tags found in the text
    /// \param perSheet Numbers start again on each sheet
    /// \param duplicates Report the numbers used more than once (not for circuits, whose tags repeat)
    /// \param skipped Report the skipped numbers
    static PDFPlanReviewIssues checkTextTags(const PDFPlanReviewTextTags& tags, bool perSheet, bool duplicates, bool skipped);

    /// Returns flags of the rectangles, which are in a column of a table: three or more
    /// rectangles of a similar height stacked above each other with their centers on
    /// one vertical line and gaps of at most three heights (a schedule, a legend)
    /// \param rectangles Rectangles of the words of a single page
    static std::vector<bool> findTableColumns(const std::vector<QRectF>& rectangles);

    /// Creates revision clouds around the issues with the description as the comment.
    /// A place, which already has a cloud of the plan review with the same comment, is skipped.
    /// \param builder Builder of the document
    /// \param document Document
    /// \param issues Issues
    /// \param author Author of the clouds
    /// \returns Number of the created clouds
    static int createClouds(PDFDocumentBuilder* builder, const PDFDocument* document, const PDFPlanReviewIssues& issues, const QString& author);

    /// Removes the clouds created by the plan review
    /// \returns Number of the removed clouds
    static int removeClouds(PDFDocumentBuilder* builder, const PDFDocument* document);

    /// Returns the number of the clouds created by the plan review
    static int getCloudCount(const PDFDocument* document);

    /// Returns the localized name of the kind of the issue
    static QString getKindName(PDFPlanReviewIssue::Kind kind);

    /// Returns the subject of the clouds of the plan review
    static QString getCloudSubject();

    /// Returns the issues sorted by the pages, then by the kinds, then from the top of the page
    static PDFPlanReviewIssues sortIssues(PDFPlanReviewIssues issues);

    /// Creates the table of the issues (the first row is the header): sheet, check, item, problem
    /// \param issues Issues
    /// \param sheetNames Names of the sheets (one for each page, can be empty)
    static std::vector<QStringList> createTable(const PDFPlanReviewIssues& issues, const QStringList& sheetNames);

    /// Returns the name of the sheet of the page, or "Page N"
    static QString getSheetName(const QStringList& sheetNames, PDFInteger pageIndex);

private:
    static std::vector<std::pair<PDFObjectReference, PDFObjectReference>> getCloudAnnotations(const PDFDocument* document);
    /// Numbered tag of a sequence
    struct NumberedItem
    {
        PDFInteger pageIndex = -1;
        PDFInteger number = 0;
        QRectF rectangle;
        PDFObjectReference annotation;
    };

    /// Adds the duplicate numbers and the skipped numbers of the tags of one sequence
    /// \param issues Issues
    /// \param items Tags of the sequence
    /// \param start First number of the sequence, or the lowest number of the tags, if it is lower
    /// \param step Increment of the sequence
    /// \param formatLabel Returns the label of the number (P12)
    /// \param duplicates Report the numbers used more than once
    /// \param skipped Report the skipped numbers
    static void addNumberIssues(PDFPlanReviewIssues& issues,
                                std::vector<NumberedItem> items,
                                PDFInteger start,
                                PDFInteger step,
                                bool duplicates,
                                bool skipped,
                                const std::function<QString(PDFInteger)>& formatLabel);
};

}   // namespace pdf

#endif // PDFPLANREVIEW_H
