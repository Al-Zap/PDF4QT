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

#ifndef FIXTUREPLANREVIEW_H
#define FIXTUREPLANREVIEW_H

#include "fixturecount.h"
#include "fixturetag.h"
#include "pdfplanreview.h"

#include <QCoreApplication>
#include <QDialog>
#include <QJsonObject>

#include <functional>
#include <map>
#include <optional>
#include <utility>
#include <vector>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

namespace pdfplugin
{

/// Checks of the plan review chosen by the user
struct PlanReviewSettings
{
    bool missingSheets = true;      ///< References to sheets, which are not in the set
    bool numberedTags = true;       ///< Numbered tags of the tool chest (PDF4QT_Sequence)
    bool textTags = true;           ///< Numbered tags in the text of the sheets
    QString textTagPrefixes;         ///< Prefixes of the numbered tags in the text (P, POLE), none by default
    bool duplicates = true;         ///< Report numbers used more than once
    bool skipped = true;            ///< Report skipped numbers
    bool perSheet = false;          ///< Numbers of the tags in the text start again on each sheet
    bool countTags = true;          ///< Fixture tags without a count marker

    bool operator==(const PlanReviewSettings&) const = default;

    /// Returns the prefixes of the text tags as a list
    QStringList getPrefixes() const;

    QJsonObject toJson() const;
    static PlanReviewSettings fromJson(const QJsonObject& object);
};

/// Result of the checks of the plan review
struct PlanReviewResult
{
    pdf::PDFPlanReviewIssues issues;

    /// Notes about checks, which could not be made (no sheet numbers in the set)
    QStringList notes;
};

/// Checks of the plan review, which compare the fixture tags of the sheets with
/// the count: a fixture tag of a counted type without a count marker of its type
/// next to it, a sheet with the tags of the counted types, but without any count
/// marker, and a marker of one type placed at the tag of another type. Tags in
/// the columns of a table (schedule, legend) and tags inside of a sentence of the
/// notes (TYPE A1 FIXTURES SHALL...) are left out. A marker counts one fixture,
/// so it belongs to one tag only: of two fixtures of the same type standing close
/// together with one marker, the other one is reported.
class FixturePlanReview
{
    Q_DECLARE_TR_FUNCTIONS(pdfplugin::FixturePlanReview)

public:
    FixturePlanReview() = delete;

    /// Returns the issues of the count
    /// \param data Count of the document
    /// \param typeNames Fixture types, whose tags are checked (types of the count)
    /// \param pageTags Tags of the sheets
    static pdf::PDFPlanReviewIssues findCountIssues(const FixtureCountData& data,
                                                    const QStringList& typeNames,
                                                    const std::map<pdf::PDFInteger, FixtureTag::Tags>& pageTags);

    /// Returns the approximate rectangle of the tag
    static QRectF getTagRectangle(const FixtureTag::Tag& tag);

    /// Returns flags of the tags, which are words of a sentence: a word of three or more
    /// letters of the same font size on the same line right next to the tag
    /// \param tags Tags of the page (all words, which can be tags)
    static std::vector<bool> findSentenceTags(const FixtureTag::Tags& tags);

    /// Returns flags of the tags, which have a marker of their own. Each marker is given
    /// to at most one tag, as many tags as possible get a marker, and the tags with the
    /// nearest markers get it first, so the tag farthest from the markers stays without it.
    /// \param nearMarkers Markers near each tag (distance and index of the marker)
    /// \param markerCount Count of the markers
    static std::vector<bool> findCountedTags(std::vector<std::vector<std::pair<qreal, size_t>>> nearMarkers, size_t markerCount);
};

/// Dialog of the plan review: the checks to run, the list of the issues with links
/// to their places, revision clouds for the checked issues and the export
class PlanReviewDialog : public QDialog
{
    Q_OBJECT

public:
    /// Runs the checks, returns nothing, if they were cancelled
    using RunFunction = std::function<std::optional<PlanReviewResult>(const PlanReviewSettings&)>;

    /// \param settings Checks chosen the last time
    /// \param sheetNames Names of the sheets
    /// \param parent Parent widget
    explicit PlanReviewDialog(const PlanReviewSettings& settings, const QStringList& sheetNames, QWidget* parent);

    void setRunFunction(RunFunction runFunction) { m_runFunction = std::move(runFunction); }

    /// Runs the checks chosen in the dialog and fills the list
    void runChecks();

    /// Sets the issues (fills the list)
    /// \param issues Issues
    /// \param notes Notes about the checks, which could not be made
    void setIssues(const pdf::PDFPlanReviewIssues& issues, const QStringList& notes = QStringList());

    /// Returns the checks chosen in the dialog
    PlanReviewSettings getSettings() const;

    const pdf::PDFPlanReviewIssues& getIssues() const { return m_issues; }

    /// Returns the issues checked in the list
    pdf::PDFPlanReviewIssues getCheckedIssues() const;

    /// Sets the count of the clouds of the plan review in the document
    void setCloudCount(int count);

signals:
    /// Place of the issue should be shown
    void locationRequested(pdf::PDFInteger pageIndex, QRectF rectangle);

    /// Revision clouds should be created around the checked issues (\ref getCheckedIssues)
    void cloudsRequested();

    /// Clouds of the plan review should be removed
    void removeCloudsRequested();

    /// Export of the list to a CSV file was requested
    void exportRequested(const std::vector<QStringList>& table);

private:
    void updateWidgets();
    void showCurrentIssue();

    RunFunction m_runFunction;
    QStringList m_sheetNames;
    pdf::PDFPlanReviewIssues m_issues;

    QCheckBox* m_missingSheetsCheckBox;
    QCheckBox* m_numberedTagsCheckBox;
    QCheckBox* m_textTagsCheckBox;
    QLineEdit* m_prefixesEdit;
    QCheckBox* m_duplicatesCheckBox;
    QCheckBox* m_skippedCheckBox;
    QCheckBox* m_perSheetCheckBox;
    QCheckBox* m_countTagsCheckBox;
    QPushButton* m_runButton;
    QLabel* m_summaryLabel;
    QTableWidget* m_issuesTable;
    QPushButton* m_goToButton;
    QPushButton* m_cloudsButton;
    QPushButton* m_removeCloudsButton;
    QPushButton* m_exportButton;
};

}   // namespace pdfplugin

#endif // FIXTUREPLANREVIEW_H
