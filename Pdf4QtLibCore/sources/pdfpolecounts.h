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


#ifndef PDFPOLECOUNTS_H
#define PDFPOLECOUNTS_H

#include "pdfglobal.h"
#include "pdfmarkupslist.h"

#include <QStringList>

#include <vector>

namespace pdf
{

/// Poles, bases and heads of one takeoff row (label of the markups)
struct PDF4QTLIBCORESHARED_EXPORT PDFPoleCountRow
{
    QString label;              ///< Label of the markups (takeoff item, fixture type)
    int markups = 0;            ///< Count of the markups (with their typical multipliers)
    PDFReal poles = 0.0;
    PDFReal bases = 0.0;
    PDFReal heads = 0.0;        ///< Heads of the poles, or the fixtures of a fixture type
    bool isPole = false;        ///< Markups are poles (property Poles)
};

/// Problem found by the comparison of the poles, the bases and the heads
struct PDF4QTLIBCORESHARED_EXPORT PDFPoleCountIssue
{
    PDFInteger pageIndex = -1;      ///< Page of the pole (-1 for a problem of the whole takeoff)
    PDFObjectReference annotation;  ///< Markup of the pole (null for a problem of the whole takeoff)
    QString sheet;
    QString label;
    QString message;
};

/// Counts of the poles, the bases and the heads of the takeoff. A count markup is a
/// pole, when it has the property Poles greater than zero (the pole items of the
/// starter library have Poles = 1, Bases = 1 and Heads = 1); its heads are the
/// property Heads. Other count markups with the property Heads are fixture heads
/// (area lights, wall packs, bollards) and markers of the fixture count without a
/// takeoff item are a head each. Bases are the property Bases (poles without it
/// have a base each). Twin-arm poles are the usual mistake: a pole of 1 head with
/// 2 heads marked at it, or a fixture schedule with twice the counted heads.
/// Heads marked at a pole are the head markers, whose centers are nearer to the
/// center of the pole than the size of the larger of the two markers.
struct PDF4QTLIBCORESHARED_EXPORT PDFPoleCounts
{
    std::vector<PDFPoleCountRow> rows;  ///< Rows in the natural order of the labels, poles first
    PDFReal poles = 0.0;
    PDFReal bases = 0.0;
    PDFReal poleHeads = 0.0;            ///< Heads of the poles (property Heads of the poles)
    PDFReal fixtureHeads = 0.0;         ///< Heads counted as fixtures (head markers)
    PDFReal headsAtPoles = 0.0;         ///< Head markers at the poles
    int polesWithMarkedHeads = 0;       ///< Poles, at which a head marker lies
    std::vector<PDFPoleCountIssue> issues;

    /// Returns true, if the takeoff has poles, bases or heads
    bool isEmpty() const { return rows.empty(); }

    /// Returns the row of the label, or nullptr
    const PDFPoleCountRow* findRow(const QString& label) const;

    /// Counts the poles, the bases and the heads of the markups (the priced ones, see PDFEstimator::isPriced)
    static PDFPoleCounts calculate(const PDFMarkupsListItems& markups);

    /// Compares the heads with the quantities of a fixture schedule (fixture type
    /// and its quantity) and adds the problems to the issues. A schedule quantity
    /// equal to 2, 3 or 4 times the counted heads is reported as twin-arm (or
    /// triple, quad) poles counted with 1 head.
    void compareWithSchedule(const std::vector<std::pair<QString, PDFReal>>& schedule);

    /// Returns the count of the heads of a pole described by the text of a fixture
    /// schedule (TWIN, DOUBLE, 2@180, D180, (2), BACK TO BACK, TRIPLE, 3@120, QUAD,
    /// 4@90), or 0, if the text doesn't say it
    static int getHeadsFromDescription(const QString& description);

    /// Table of the rows and the totals (header first)
    std::vector<QStringList> createTable() const;

    /// Name of the property of the count of the poles of a markup
    static constexpr const char* POLES_PROPERTY = "Poles";
    /// Name of the property of the count of the bases of a markup
    static constexpr const char* BASES_PROPERTY = "Bases";
    /// Name of the property of the count of the heads of a markup
    static constexpr const char* HEADS_PROPERTY = "Heads";
};

}   // namespace pdf

#endif // PDFPOLECOUNTS_H
