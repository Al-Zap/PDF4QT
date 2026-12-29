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

#include "fixtureplanreview.h"
#include "fixtureschedulecheck.h"
#include "pdfwidgetutils.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>

namespace pdfplugin
{

QStringList PlanReviewSettings::getPrefixes() const
{
    return textTagPrefixes.split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts);
}

QJsonObject PlanReviewSettings::toJson() const
{
    QJsonObject object;
    object["missingSheets"] = missingSheets;
    object["numberedTags"] = numberedTags;
    object["textTags"] = textTags;
    object["textTagPrefixes"] = textTagPrefixes;
    object["duplicates"] = duplicates;
    object["skipped"] = skipped;
    object["perSheet"] = perSheet;
    object["countTags"] = countTags;
    return object;
}

PlanReviewSettings PlanReviewSettings::fromJson(const QJsonObject& object)
{
    PlanReviewSettings settings;
    settings.missingSheets = object.value("missingSheets").toBool(settings.missingSheets);
    settings.numberedTags = object.value("numberedTags").toBool(settings.numberedTags);
    settings.textTags = object.value("textTags").toBool(settings.textTags);
    settings.textTagPrefixes = object.value("textTagPrefixes").toString(settings.textTagPrefixes);
    settings.duplicates = object.value("duplicates").toBool(settings.duplicates);
    settings.skipped = object.value("skipped").toBool(settings.skipped);
    settings.perSheet = object.value("perSheet").toBool(settings.perSheet);
    settings.countTags = object.value("countTags").toBool(settings.countTags);
    return settings;
}

QRectF FixturePlanReview::getTagRectangle(const FixtureTag::Tag& tag)
{
    const qreal width = qMax<qreal>(1.0, 0.65 * tag.fontSize * tag.text.length());
    const qreal height = 0.75 * tag.fontSize;
    return QRectF(tag.center.x() - width * 0.5, tag.center.y() - height * 0.5, width, height);
}

std::vector<bool> FixturePlanReview::findSentenceTags(const FixtureTag::Tags& tags)
{
    std::vector<bool> result(tags.size(), false);
    for (size_t i = 0; i < tags.size(); ++i)
    {
        const FixtureTag::Tag& tag = tags[i];
        for (size_t j = 0; j < tags.size(); ++j)
        {
            const FixtureTag::Tag& word = tags[j];
            if (i == j || word.text.length() < 3 || std::abs(word.fontSize - tag.fontSize) > 0.05 * tag.fontSize ||
                !std::all_of(word.text.cbegin(), word.text.cend(), [](QChar character) { return character.isLetter(); }))
            {
                continue;
            }

            // Same line (horizontal or vertical text), the gap between the words at most a font size
            const qreal halfLengths = 0.35 * tag.fontSize * (tag.text.length() + word.text.length());
            const qreal dx = std::abs(word.center.x() - tag.center.x());
            const qreal dy = std::abs(word.center.y() - tag.center.y());
            const bool horizontal = dy < 0.2 * tag.fontSize && dx < halfLengths + 1.0 * tag.fontSize;
            const bool vertical = dx < 0.2 * tag.fontSize && dy < halfLengths + 1.0 * tag.fontSize;
            if (horizontal || vertical)
            {
                result[i] = true;
                break;
            }
        }
    }
    return result;
}

std::vector<bool> FixturePlanReview::findCountedTags(std::vector<std::vector<std::pair<qreal, size_t>>> nearMarkers, size_t markerCount)
{
    constexpr size_t NONE = std::numeric_limits<size_t>::max();

    // The tags with the nearest markers get their markers first
    std::vector<size_t> order;
    for (size_t i = 0; i < nearMarkers.size(); ++i)
    {
        if (!nearMarkers[i].empty())
        {
            std::sort(nearMarkers[i].begin(), nearMarkers[i].end());
            order.push_back(i);
        }
    }
    std::stable_sort(order.begin(), order.end(), [&nearMarkers](size_t left, size_t right) { return nearMarkers[left].front().first < nearMarkers[right].front().first; });

    std::vector<bool> result(nearMarkers.size(), false);
    std::vector<size_t> tagOfMarker(markerCount, NONE);
    for (const size_t startTag : order)
    {
        // Path to a free marker (breadth first), on which each tag gives its marker
        // to the previous tag and takes the next one, so a counted tag stays counted
        std::vector<size_t> reachedFromTag(markerCount, NONE);
        std::vector<size_t> markerOfTag(nearMarkers.size(), NONE);
        std::vector<size_t> queue = { startTag };
        size_t freeMarker = NONE;
        for (size_t i = 0; i < queue.size() && freeMarker == NONE; ++i)
        {
            const size_t tag = queue[i];
            for (const auto& [distance, marker] : nearMarkers[tag])
            {
                if (reachedFromTag[marker] != NONE)
                {
                    continue;
                }

                reachedFromTag[marker] = tag;
                if (tagOfMarker[marker] == NONE)
                {
                    freeMarker = marker;
                    break;
                }

                markerOfTag[tagOfMarker[marker]] = marker;
                queue.push_back(tagOfMarker[marker]);
            }
        }

        result[startTag] = freeMarker != NONE;
        while (freeMarker != NONE)
        {
            const size_t tag = reachedFromTag[freeMarker];
            tagOfMarker[freeMarker] = tag;
            freeMarker = markerOfTag[tag];
        }
    }
    return result;
}

pdf::PDFPlanReviewIssues FixturePlanReview::findCountIssues(const FixtureCountData& data,
                                                            const QStringList& typeNames,
                                                            const std::map<pdf::PDFInteger, FixtureTag::Tags>& pageTags)
{
    pdf::PDFPlanReviewIssues issues;

    // Types, whose tags are checked, by their keys (SA-1 is SA1)
    std::map<QString, QString> typeOfKey;
    for (const QString& typeName : typeNames)
    {
        const QString key = FixtureScheduleCheck::getTypeKey(typeName);
        if (!key.isEmpty() && !typeOfKey.count(key))
        {
            typeOfKey[key] = typeName;
        }
    }

    if (typeOfKey.empty())
    {
        return issues;
    }

    for (const auto& pageItem : pageTags)
    {
        const pdf::PDFInteger pageIndex = pageItem.first;
        const FixtureTag::Tags& allTags = pageItem.second;

        // Tags of the checked types, which are not in a table or in a sentence
        std::vector<QRectF> rectangles;
        for (const FixtureTag::Tag& tag : allTags)
        {
            rectangles.push_back(getTagRectangle(tag));
        }
        const std::vector<bool> inTable = pdf::PDFPlanReview::findTableColumns(rectangles);
        const std::vector<bool> inSentence = findSentenceTags(allTags);

        FixtureTag::Tags tags;
        std::vector<QString> keys;
        for (size_t i = 0; i < allTags.size(); ++i)
        {
            const QString key = FixtureScheduleCheck::getTypeKey(allTags[i].text);
            if (inTable[i] || inSentence[i] || !typeOfKey.count(key))
            {
                continue;
            }

            // A text drawn twice at one place (bold text, a text under its copy) is one tag
            bool isDrawnTwice = false;
            for (size_t j = 0; j < tags.size() && !isDrawnTwice; ++j)
            {
                isDrawnTwice = keys[j] == key && QLineF(tags[j].center, allTags[i].center).length() < 0.5 * allTags[i].fontSize;
            }

            if (!isDrawnTwice)
            {
                tags.push_back(allTags[i]);
                keys.push_back(key);
            }
        }

        if (tags.empty())
        {
            continue;
        }

        std::vector<const FixtureMarker*> markers;
        for (const FixtureMarker& marker : data.getMarkers())
        {
            if (marker.pageIndex == pageIndex)
            {
                markers.push_back(&marker);
            }
        }

        if (markers.empty())
        {
            QRectF boundingRectangle;
            QStringList types;
            for (size_t i = 0; i < tags.size(); ++i)
            {
                boundingRectangle = boundingRectangle.united(getTagRectangle(tags[i]));
                if (!types.contains(typeOfKey[keys[i]]))
                {
                    types << typeOfKey[keys[i]];
                }
            }

            pdf::PDFPlanReviewIssue issue;
            issue.kind = pdf::PDFPlanReviewIssue::Kind::UncountedSheet;
            issue.pageIndex = pageIndex;
            issue.rectangle = boundingRectangle;
            issue.text = types.join(QStringLiteral(", "));
            issue.description = tr("The sheet has %n fixture tag(s) of the counted types (%1), but no count markers.", nullptr, int(tags.size())).arg(issue.text);
            issues.push_back(std::move(issue));
            continue;
        }

        auto getRadius = [](const FixtureMarker* marker)
        {
            return qMax(marker->size * 0.5, 0.5 * qMin(marker->rect.width(), marker->rect.height()));
        };

        // Distance, at which a marker belongs to the tag: the tag is next to the
        // symbol and the marker is on the symbol
        auto isNear = [&getRadius](const FixtureMarker* marker, const FixtureTag::Tag& tag)
        {
            const qreal radius = getRadius(marker);
            const qreal reach = 2.0 * radius + FixtureTag::MAXIMAL_DISTANCE * tag.fontSize + 0.35 * tag.fontSize * tag.text.length();
            return QLineF(marker->getCenter(), tag.center).length() <= reach * 1.25;
        };

        // Markers placed at the tag of another type
        std::vector<bool> claimedTags(tags.size(), false);
        for (const FixtureMarker* marker : markers)
        {
            const QString markerKey = FixtureScheduleCheck::getTypeKey(marker->typeName);
            const qreal radius = getRadius(marker);

            int nearestIndex = -1;
            qreal nearestDistance = 0.0;
            bool hasOwnTag = false;
            for (size_t i = 0; i < tags.size(); ++i)
            {
                const qreal distance = QLineF(marker->getCenter(), tags[i].center).length();
                if (keys[i] == markerKey && isNear(marker, tags[i]))
                {
                    hasOwnTag = true;
                }

                if (distance <= radius + FixtureTag::MAXIMAL_DISTANCE * tags[i].fontSize && (nearestIndex < 0 || distance < nearestDistance))
                {
                    nearestIndex = int(i);
                    nearestDistance = distance;
                }
            }

            if (nearestIndex >= 0 && !hasOwnTag && keys[nearestIndex] != markerKey)
            {
                claimedTags[nearestIndex] = true;

                pdf::PDFPlanReviewIssue issue;
                issue.kind = pdf::PDFPlanReviewIssue::Kind::MarkerTagMismatch;
                issue.pageIndex = pageIndex;
                issue.rectangle = marker->rect.united(getTagRectangle(tags[nearestIndex]));
                issue.text = marker->typeName;
                issue.annotation = marker->annotation;
                issue.description = tr("Count marker of type %1 is placed at the tag %2.").arg(marker->typeName, tags[nearestIndex].text);
                issues.push_back(std::move(issue));
            }
        }

        // Tags without a marker of their type
        std::vector<std::vector<std::pair<qreal, size_t>>> nearMarkers(tags.size());
        for (size_t j = 0; j < markers.size(); ++j)
        {
            const QString markerKey = FixtureScheduleCheck::getTypeKey(markers[j]->typeName);
            for (size_t i = 0; i < tags.size(); ++i)
            {
                if (keys[i] == markerKey && isNear(markers[j], tags[i]))
                {
                    nearMarkers[i].emplace_back(QLineF(markers[j]->getCenter(), tags[i].center).length(), j);
                }
            }
        }
        const std::vector<bool> countedTags = findCountedTags(std::move(nearMarkers), markers.size());

        for (size_t i = 0; i < tags.size(); ++i)
        {
            if (claimedTags[i] || countedTags[i])
            {
                continue;
            }

            pdf::PDFPlanReviewIssue issue;
            issue.kind = pdf::PDFPlanReviewIssue::Kind::UncountedTag;
            issue.pageIndex = pageIndex;
            issue.rectangle = getTagRectangle(tags[i]);
            issue.text = tags[i].text;
            issue.description = tr("Fixture tag %1 has no count marker of type %2 next to it.").arg(tags[i].text, typeOfKey[keys[i]]);
            issues.push_back(std::move(issue));
        }
    }

    return issues;
}

PlanReviewDialog::PlanReviewDialog(const PlanReviewSettings& settings, const QStringList& sheetNames, QWidget* parent) :
    QDialog(parent),
    m_sheetNames(sheetNames),
    m_missingSheetsCheckBox(nullptr),
    m_numberedTagsCheckBox(nullptr),
    m_textTagsCheckBox(nullptr),
    m_prefixesEdit(nullptr),
    m_duplicatesCheckBox(nullptr),
    m_skippedCheckBox(nullptr),
    m_perSheetCheckBox(nullptr),
    m_countTagsCheckBox(nullptr),
    m_runButton(nullptr),
    m_summaryLabel(nullptr),
    m_issuesTable(nullptr),
    m_goToButton(nullptr),
    m_cloudsButton(nullptr),
    m_removeCloudsButton(nullptr),
    m_exportButton(nullptr)
{
    setWindowTitle(tr("Plan Review Checks"));

    QVBoxLayout* layout = new QVBoxLayout(this);

    QGroupBox* checksGroupBox = new QGroupBox(tr("Checks"), this);
    QGridLayout* checksLayout = new QGridLayout(checksGroupBox);

    m_missingSheetsCheckBox = new QCheckBox(tr("Sheets referenced on the plans, which are not in the set (SEE SHEET C09.2)"), checksGroupBox);
    m_missingSheetsCheckBox->setObjectName("missingSheetsCheckBox");
    m_countTagsCheckBox = new QCheckBox(tr("Fixture tags without a count marker, markers at the tag of another type"), checksGroupBox);
    m_countTagsCheckBox->setObjectName("countTagsCheckBox");
    m_numberedTagsCheckBox = new QCheckBox(tr("Numbered tags placed from the tool chest"), checksGroupBox);
    m_numberedTagsCheckBox->setObjectName("numberedTagsCheckBox");
    m_textTagsCheckBox = new QCheckBox(tr("Numbered tags in the text of the sheets with the prefixes:"), checksGroupBox);
    m_textTagsCheckBox->setObjectName("textTagsCheckBox");
    m_prefixesEdit = new QLineEdit(checksGroupBox);
    m_prefixesEdit->setObjectName("prefixesEdit");
    m_prefixesEdit->setPlaceholderText(tr("P, POLE"));
    m_prefixesEdit->setToolTip(tr("Prefixes of the tags separated by commas: P finds P1, P-2, P12. Tags in the columns of a table (pole schedule) are left out."));
    m_duplicatesCheckBox = new QCheckBox(tr("Duplicate numbers"), checksGroupBox);
    m_duplicatesCheckBox->setObjectName("duplicatesCheckBox");
    m_duplicatesCheckBox->setToolTip(tr("Report a number used more than once (poles). Switch it off for circuits, whose tags repeat at each fixture."));
    m_skippedCheckBox = new QCheckBox(tr("Skipped numbers"), checksGroupBox);
    m_skippedCheckBox->setObjectName("skippedCheckBox");
    m_perSheetCheckBox = new QCheckBox(tr("Numbers in the text start again on each sheet"), checksGroupBox);
    m_perSheetCheckBox->setObjectName("perSheetCheckBox");

    checksLayout->addWidget(m_missingSheetsCheckBox, 0, 0, 1, 3);
    checksLayout->addWidget(m_countTagsCheckBox, 1, 0, 1, 3);
    checksLayout->addWidget(m_numberedTagsCheckBox, 2, 0, 1, 3);
    checksLayout->addWidget(m_textTagsCheckBox, 3, 0, 1, 2);
    checksLayout->addWidget(m_prefixesEdit, 3, 2);
    QHBoxLayout* tagOptionsLayout = new QHBoxLayout();
    tagOptionsLayout->setContentsMargins(pdf::PDFWidgetUtils::scaleDPI_x(this, 20), 0, 0, 0);
    tagOptionsLayout->addWidget(m_duplicatesCheckBox);
    tagOptionsLayout->addWidget(m_skippedCheckBox);
    tagOptionsLayout->addWidget(m_perSheetCheckBox);
    tagOptionsLayout->addStretch(1);
    checksLayout->addLayout(tagOptionsLayout, 4, 0, 1, 3);
    checksLayout->setColumnStretch(2, 1);
    layout->addWidget(checksGroupBox);

    QHBoxLayout* runLayout = new QHBoxLayout();
    m_runButton = new QPushButton(tr("Run Checks"), this);
    m_runButton->setObjectName("runButton");
    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName("summaryLabel");
    m_summaryLabel->setWordWrap(true);
    runLayout->addWidget(m_runButton);
    runLayout->addWidget(m_summaryLabel, 1);
    layout->addLayout(runLayout);

    m_issuesTable = new QTableWidget(0, 4, this);
    m_issuesTable->setObjectName("issuesTable");
    m_issuesTable->setHorizontalHeaderLabels({ tr("Sheet"), tr("Check"), tr("Item"), tr("Problem") });
    m_issuesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_issuesTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_issuesTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_issuesTable->verticalHeader()->setVisible(false);
    m_issuesTable->horizontalHeader()->setStretchLastSection(true);
    m_issuesTable->setToolTip(tr("Click a row to show its place. Checked rows get a revision cloud by Add Clouds."));
    layout->addWidget(m_issuesTable, 1);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_goToButton = buttonBox->addButton(tr("Go To"), QDialogButtonBox::ActionRole);
    m_goToButton->setObjectName("goToButton");
    m_cloudsButton = buttonBox->addButton(tr("Add Clouds"), QDialogButtonBox::ActionRole);
    m_cloudsButton->setObjectName("cloudsButton");
    m_cloudsButton->setToolTip(tr("Draw a revision cloud with the problem as its comment around each checked row"));
    m_removeCloudsButton = buttonBox->addButton(tr("Remove Clouds"), QDialogButtonBox::ActionRole);
    m_removeCloudsButton->setObjectName("removeCloudsButton");
    m_removeCloudsButton->setToolTip(tr("Remove the clouds added by the plan review (other markups are kept)"));
    m_exportButton = buttonBox->addButton(tr("Export..."), QDialogButtonBox::ActionRole);
    m_exportButton->setObjectName("exportButton");
    layout->addWidget(buttonBox);

    m_missingSheetsCheckBox->setChecked(settings.missingSheets);
    m_numberedTagsCheckBox->setChecked(settings.numberedTags);
    m_textTagsCheckBox->setChecked(settings.textTags);
    m_prefixesEdit->setText(settings.textTagPrefixes);
    m_duplicatesCheckBox->setChecked(settings.duplicates);
    m_skippedCheckBox->setChecked(settings.skipped);
    m_perSheetCheckBox->setChecked(settings.perSheet);
    m_countTagsCheckBox->setChecked(settings.countTags);

    connect(buttonBox, &QDialogButtonBox::rejected, this, &PlanReviewDialog::reject);
    connect(m_runButton, &QPushButton::clicked, this, &PlanReviewDialog::runChecks);
    connect(m_goToButton, &QPushButton::clicked, this, &PlanReviewDialog::showCurrentIssue);
    connect(m_issuesTable, &QTableWidget::itemSelectionChanged, this, &PlanReviewDialog::showCurrentIssue);
    connect(m_issuesTable, &QTableWidget::itemChanged, this, &PlanReviewDialog::updateWidgets);
    connect(m_cloudsButton, &QPushButton::clicked, this, [this]() { Q_EMIT cloudsRequested(); });
    connect(m_removeCloudsButton, &QPushButton::clicked, this, [this]() { Q_EMIT removeCloudsRequested(); });
    connect(m_exportButton, &QPushButton::clicked, this, [this]() { Q_EMIT exportRequested(pdf::PDFPlanReview::createTable(m_issues, m_sheetNames)); });
    connect(m_textTagsCheckBox, &QCheckBox::toggled, this, &PlanReviewDialog::updateWidgets);
    connect(m_numberedTagsCheckBox, &QCheckBox::toggled, this, &PlanReviewDialog::updateWidgets);

    setCloudCount(0);
    updateWidgets();
    resize(pdf::PDFWidgetUtils::scaleDPI_x(this, 860), pdf::PDFWidgetUtils::scaleDPI_y(this, 560));
}

PlanReviewSettings PlanReviewDialog::getSettings() const
{
    PlanReviewSettings settings;
    settings.missingSheets = m_missingSheetsCheckBox->isChecked();
    settings.numberedTags = m_numberedTagsCheckBox->isChecked();
    settings.textTags = m_textTagsCheckBox->isChecked();
    settings.textTagPrefixes = m_prefixesEdit->text().trimmed();
    settings.duplicates = m_duplicatesCheckBox->isChecked();
    settings.skipped = m_skippedCheckBox->isChecked();
    settings.perSheet = m_perSheetCheckBox->isChecked();
    settings.countTags = m_countTagsCheckBox->isChecked();
    return settings;
}

void PlanReviewDialog::runChecks()
{
    if (!m_runFunction)
    {
        return;
    }

    std::optional<PlanReviewResult> result = m_runFunction(getSettings());
    if (result)
    {
        setIssues(result->issues, result->notes);
    }
}

void PlanReviewDialog::setIssues(const pdf::PDFPlanReviewIssues& issues, const QStringList& notes)
{
    m_issues = pdf::PDFPlanReview::sortIssues(issues);

    QSignalBlocker blocker(m_issuesTable);
    m_issuesTable->clearContents();
    m_issuesTable->setRowCount(int(m_issues.size()));
    for (int row = 0; row < int(m_issues.size()); ++row)
    {
        const pdf::PDFPlanReviewIssue& issue = m_issues[row];
        QTableWidgetItem* sheetItem = new QTableWidgetItem(pdf::PDFPlanReview::getSheetName(m_sheetNames, issue.pageIndex));
        sheetItem->setFlags(sheetItem->flags() | Qt::ItemIsUserCheckable);
        sheetItem->setCheckState(Qt::Checked);
        m_issuesTable->setItem(row, 0, sheetItem);
        m_issuesTable->setItem(row, 1, new QTableWidgetItem(pdf::PDFPlanReview::getKindName(issue.kind)));
        m_issuesTable->setItem(row, 2, new QTableWidgetItem(issue.text));
        m_issuesTable->setItem(row, 3, new QTableWidgetItem(issue.description));
    }
    m_issuesTable->resizeColumnsToContents();
    m_issuesTable->horizontalHeader()->setStretchLastSection(true);

    // Summary: count of the issues of each kind
    QStringList parts;
    std::map<pdf::PDFPlanReviewIssue::Kind, int> counts;
    for (const pdf::PDFPlanReviewIssue& issue : m_issues)
    {
        ++counts[issue.kind];
    }
    for (const auto& item : counts)
    {
        parts << QString("%1: %2").arg(pdf::PDFPlanReview::getKindName(item.first)).arg(item.second);
    }

    QString summary = m_issues.empty() ? tr("No problems were found.")
                                       : tr("%n problem(s) found. %1", nullptr, int(m_issues.size())).arg(parts.join(QStringLiteral(", ")));
    for (const QString& note : notes)
    {
        summary += QChar('\n') + note;
    }
    m_summaryLabel->setText(summary);
    updateWidgets();
}

pdf::PDFPlanReviewIssues PlanReviewDialog::getCheckedIssues() const
{
    pdf::PDFPlanReviewIssues issues;
    for (int row = 0; row < m_issuesTable->rowCount() && row < int(m_issues.size()); ++row)
    {
        const QTableWidgetItem* item = m_issuesTable->item(row, 0);
        if (item && item->checkState() == Qt::Checked)
        {
            issues.push_back(m_issues[row]);
        }
    }
    return issues;
}

void PlanReviewDialog::setCloudCount(int count)
{
    m_removeCloudsButton->setEnabled(count > 0);
    m_removeCloudsButton->setText(count > 0 ? tr("Remove Clouds (%1)").arg(count) : tr("Remove Clouds"));
}

void PlanReviewDialog::updateWidgets()
{
    m_prefixesEdit->setEnabled(m_textTagsCheckBox->isChecked());
    const bool hasTagChecks = m_textTagsCheckBox->isChecked() || m_numberedTagsCheckBox->isChecked();
    m_duplicatesCheckBox->setEnabled(hasTagChecks);
    m_skippedCheckBox->setEnabled(hasTagChecks);
    m_perSheetCheckBox->setEnabled(m_textTagsCheckBox->isChecked());
    m_goToButton->setEnabled(m_issuesTable->currentRow() >= 0 && !m_issues.empty());
    m_cloudsButton->setEnabled(!getCheckedIssues().empty());
    m_exportButton->setEnabled(!m_issues.empty());
}

void PlanReviewDialog::showCurrentIssue()
{
    const int row = m_issuesTable->currentRow();
    updateWidgets();
    if (row >= 0 && row < int(m_issues.size()))
    {
        Q_EMIT locationRequested(m_issues[row].pageIndex, m_issues[row].rectangle);
    }
}

}   // namespace pdfplugin
