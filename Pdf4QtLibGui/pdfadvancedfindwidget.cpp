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

#include "pdfadvancedfindwidget.h"
#include "ui_pdfadvancedfindwidget.h"

#include "pdfcms.h"
#include "pdfcompiler.h"
#include "pdfdocument.h"
#include "pdfdrawspacecontroller.h"

#include "pdfocrpagepreparer.h"

#include <QApplication>
#include <QMessageBox>
#include <QSignalBlocker>

#include <map>

#include "pdfdbgheap.h"

namespace pdfviewer
{

PDFAdvancedFindWidget::PDFAdvancedFindWidget(pdf::PDFDrawWidgetProxy* proxy, QWidget* parent) :
    QWidget(parent),
    ui(new Ui::PDFAdvancedFindWidget),
    m_proxy(proxy),
    m_document(nullptr)
{
    ui->setupUi(this);

    ui->resultsTableWidget->setHorizontalHeaderLabels({ tr("Page No."), tr("Phrase"), tr("Context") });

    connect(ui->regularExpressionsCheckbox, &QCheckBox::clicked, this, &PDFAdvancedFindWidget::onRegularExpressionsCheckboxClicked);
    connect(ui->wildcardsCheckbox, &QCheckBox::clicked, this, &PDFAdvancedFindWidget::onWildcardsCheckboxClicked);
    connect(ui->searchPhraseEdit, &QLineEdit::returnPressed, this, &PDFAdvancedFindWidget::onPhraseReturnPressed);
    connect(m_proxy, &pdf::PDFDrawWidgetProxy::textLayoutChanged, this, &PDFAdvancedFindWidget::performSearch);
    connect(ui->resultsTableWidget, &QTableWidget::cellDoubleClicked, this, &PDFAdvancedFindWidget::onResultItemDoubleClicked);
    connect(ui->resultsTableWidget, &QTableWidget::itemSelectionChanged, this, &PDFAdvancedFindWidget::onSelectionChanged);
    updateUI();
}

PDFAdvancedFindWidget::~PDFAdvancedFindWidget()
{
    delete ui;
}

void PDFAdvancedFindWidget::setDocument(const pdf::PDFModifiedDocument& document)
{
    if (m_document != document)
    {
        m_document = document;

        // If document is not being reset, then page text should remain the same,
        // so, there is no need to clear the results.
        if (document.hasReset() || document.hasPageContentsChanged())
        {
            const bool isSameDocument = document && (!document.hasReset() || document.hasPreserveView() || document.hasPreserveUndoRedo());
            const bool isSearchPending = !m_parameters.isSearchFinished && !m_isSearchRepeated;
            const bool isSearchRepeated = isSameDocument && !m_parameters.phrase.isEmpty() && (isSearchPending || isVisible());

            if (isSearchRepeated)
            {
                // The document was edited, the results are found again in the new text
                m_isSearchRepeated = !isSearchPending;
                m_parameters.isSearchFinished = false;
            }
            else
            {
                // Search belongs to the old document
                m_isSearchRepeated = false;
                m_parameters = SearchParameters();
            }

            updateUI();
            clearResults();

            if (isSearchRepeated)
            {
                startSearch();
            }
        }
    }
}

pdf::PDFTextSelection PDFAdvancedFindWidget::getSelectedText() const
{
    pdf::PDFTextSelection result;

    std::vector<size_t> selectedRowIndices;
    QModelIndexList selectedRows = ui->resultsTableWidget->selectionModel()->selectedRows();
    std::transform(selectedRows.cbegin(), selectedRows.cend(), std::back_inserter(selectedRowIndices), [] (const QModelIndex& index) { return index.row(); });
    std::sort(selectedRowIndices.begin(), selectedRowIndices.end());

    for (size_t i = 0; i < m_findResults.size(); ++i)
    {
        const pdf::PDFFindResult& findResult = m_findResults[i];

        QColor color(Qt::yellow);
        if (std::binary_search(selectedRowIndices.cbegin(), selectedRowIndices.cend(), i))
        {
            result.addItems(findResult.textSelectionItems, color);
        }
    }
    result.build();

    return result;
}

void PDFAdvancedFindWidget::search(const QString& phrase, bool caseSensitive, bool wholeWords)
{
    ui->searchPhraseEdit->setText(phrase);
    ui->caseSensitiveCheckBox->setChecked(caseSensitive);
    ui->wholeWordsOnlyCheckBox->setChecked(wholeWords);
    ui->regularExpressionsCheckbox->setChecked(false);
    ui->wildcardsCheckbox->setChecked(false);
    updateUI();
    on_searchButton_clicked();
}

void PDFAdvancedFindWidget::onPhraseReturnPressed()
{
    // Enter with the same phrase goes to the next result (as in the other PDF programs)
    const bool isSameSearch = m_parameters.isSearchFinished &&
                              !m_findResults.empty() &&
                              m_parameters.phrase == ui->searchPhraseEdit->text() &&
                              m_parameters.isCaseSensitive == ui->caseSensitiveCheckBox->isChecked() &&
                              m_parameters.isWholeWordsOnly == ui->wholeWordsOnlyCheckBox->isChecked() &&
                              m_parameters.isRegularExpression == ui->regularExpressionsCheckbox->isChecked() &&
                              m_parameters.isWildcard == ui->wildcardsCheckbox->isChecked();
    if (isSameSearch)
    {
        const int currentRow = ui->resultsTableWidget->currentRow();
        const bool backwards = QApplication::keyboardModifiers().testFlag(Qt::ShiftModifier);
        const int rowCount = int(m_findResults.size());
        int row = 0;
        if (currentRow >= 0)
        {
            row = backwards ? (currentRow + rowCount - 1) % rowCount : (currentRow + 1) % rowCount;
        }
        selectResult(row);
        return;
    }

    on_searchButton_clicked();
}

void PDFAdvancedFindWidget::selectResult(int row)
{
    if (row < 0 || row >= int(m_findResults.size()))
    {
        return;
    }

    ui->tabWidget->setCurrentWidget(ui->resultsTab);
    ui->resultsTableWidget->selectRow(row);
    ui->resultsTableWidget->setCurrentCell(row, 0);
    ui->resultsTableWidget->scrollToItem(ui->resultsTableWidget->item(row, 0));
    goToResult(row);
}

void PDFAdvancedFindWidget::goToResult(int row)
{
    if (row < 0 || row >= int(m_findResults.size()) || m_findResults[row].textSelectionItems.empty())
    {
        return;
    }

    // The view zooms nowhere, it only scrolls, so the found text is visible
    pdf::PDFTextSelection textSelection;
    textSelection.addItems(m_findResults[row].textSelectionItems, Qt::transparent);
    textSelection.build();

    const pdf::PDFInteger pageIndex = m_findResults[row].textSelectionItems.front().first.pageIndex;
    pdf::PDFTextLayoutGetter textLayoutGetter = m_proxy->getTextLayoutCompiler()->getTextLayoutLazy(pageIndex);
    pdf::PDFTextSelectionPainter textSelectionPainter(&textSelection);
    QPainterPath painterPath = textSelectionPainter.prepareGeometry(pageIndex, textLayoutGetter, QTransform(), nullptr);

    if (!painterPath.isEmpty())
    {
        m_proxy->goToPageAndEnsureVisible(pageIndex, painterPath.boundingRect());
    }
    else
    {
        m_proxy->goToPage(pageIndex);
    }
}

QString PDFAdvancedFindWidget::getPageText(pdf::PDFInteger pageIndex) const
{
    // Sheet number of the plan sets (page label), if it differs from the page number
    const QString pageNumber = QString::number(pageIndex + 1);
    if (m_document)
    {
        const QString label = pdf::PDFOCRPagePreparer::getPageLabel(m_document, pageIndex);
        if (!label.isEmpty() && label != pageNumber)
        {
            return tr("%1 (%2)").arg(pageNumber, label);
        }
    }

    return pageNumber;
}

void PDFAdvancedFindWidget::on_searchButton_clicked()
{
    m_parameters.phrase = ui->searchPhraseEdit->text();
    m_parameters.isCaseSensitive = ui->caseSensitiveCheckBox->isChecked();
    m_parameters.isWholeWordsOnly = ui->wholeWordsOnlyCheckBox->isChecked();
    m_parameters.isRegularExpression = ui->regularExpressionsCheckbox->isChecked();
    m_parameters.isWildcard = ui->wildcardsCheckbox->isChecked();
    m_parameters.isDotMatchingEverything = ui->dotMatchesEverythingCheckBox->isChecked();
    m_parameters.isMultiline = ui->multilineMatchingCheckBox->isChecked();
    m_parameters.isSoftHyphenRemoved = ui->removeSoftHyphenCheckBox->isChecked();
    m_parameters.isSearchFinished = m_parameters.phrase.isEmpty();
    m_isSearchRepeated = false;

    if (m_parameters.isSearchFinished)
    {
        // We have nothing to search for
        clearResults();
        return;
    }

    // Validate regular expression
    if (m_parameters.isRegularExpression)
    {
        QRegularExpression expression(m_parameters.phrase);
        if (!expression.isValid())
        {
            m_parameters = SearchParameters();
            clearResults();
            const int patternErrorOffset = expression.patternErrorOffset();
            QMessageBox::critical(this, tr("Search error"), tr("Search phrase regular expression has error '%1' near symbol %2.").arg(expression.errorString()).arg(patternErrorOffset));
            ui->searchPhraseEdit->setFocus();
            ui->searchPhraseEdit->setSelection(patternErrorOffset, 1);
            return;
        }
    }

    clearResults();
    startSearch();
}

void PDFAdvancedFindWidget::clearResults()
{
    // Table is changed with blocked signals, so the found text drawn on the pages
    // must be updated here
    m_findResults.clear();
    m_textSelection.dirty();
    m_proxy->repaintNeeded();
    updateResultsUI();
}

void PDFAdvancedFindWidget::startSearch()
{
    pdf::PDFAsynchronousTextLayoutCompiler* compiler = m_proxy->getTextLayoutCompiler();
    if (compiler->isTextLayoutReady())
    {
        performSearch();
    }
    else
    {
        compiler->makeTextLayout();
    }
}

void PDFAdvancedFindWidget::on_clearButton_clicked()
{
    m_parameters = SearchParameters();
    m_isSearchRepeated = false;
    clearResults();
}

void PDFAdvancedFindWidget::onSelectionChanged()
{
    m_textSelection.dirty();
    m_proxy->repaintNeeded();

    // A single selected result is shown in the view (keyboard and mouse)
    const QModelIndexList selectedRows = ui->resultsTableWidget->selectionModel()->selectedRows();
    if (selectedRows.size() == 1)
    {
        goToResult(selectedRows.front().row());
    }
}

void PDFAdvancedFindWidget::onResultItemDoubleClicked(int row, int column)
{
    Q_UNUSED(column);

    if (row >= 0 && row < m_findResults.size())
    {
        goToResult(row);
    }
}

void PDFAdvancedFindWidget::onRegularExpressionsCheckboxClicked(bool checked)
{
    if (checked)
    {
        ui->wildcardsCheckbox->setChecked(false);
    }
    updateUI();
}

void PDFAdvancedFindWidget::onWildcardsCheckboxClicked(bool checked)
{
    if (checked)
    {
        ui->regularExpressionsCheckbox->setChecked(false);
    }
    updateUI();
}

void PDFAdvancedFindWidget::updateUI()
{
    const bool enableUI = m_document && m_document->getCatalog()->getPageCount() > 0;
    const bool enableRegularExpressionUI = enableUI && ui->regularExpressionsCheckbox->isChecked();
    ui->searchForGroupBox->setEnabled(enableUI);
    ui->regularExpressionSettingsGroupBox->setEnabled(enableRegularExpressionUI);
}

void PDFAdvancedFindWidget::updateResultsUI()
{
    const bool isFinishedSearch = m_parameters.isSearchFinished && !m_parameters.phrase.isEmpty();
    ui->tabWidget->setTabText(ui->tabWidget->indexOf(ui->resultsTab), (!m_findResults.empty() || isFinishedSearch) ? tr("Results (%1)").arg(m_findResults.size()) : tr("Results"));

    QSignalBlocker blocker(ui->resultsTableWidget);
    ui->resultsTableWidget->clearSelection();
    ui->resultsTableWidget->setRowCount(static_cast<int>(m_findResults.size()));

    std::map<pdf::PDFInteger, QString> pageTexts;
    for (int i = 0, rowCount = int(m_findResults.size()); i < rowCount; ++i)
    {
        const pdf::PDFFindResult& findResult = m_findResults[i];
        const pdf::PDFInteger pageIndex = findResult.textSelectionItems.front().first.pageIndex;
        auto it = pageTexts.find(pageIndex);
        if (it == pageTexts.end())
        {
            it = pageTexts.emplace(pageIndex, getPageText(pageIndex)).first;
        }

        ui->resultsTableWidget->setItem(i, 0, new QTableWidgetItem(it->second));
        ui->resultsTableWidget->setItem(i, 1, new QTableWidgetItem(findResult.matched));
        ui->resultsTableWidget->setItem(i, 2, new QTableWidgetItem(findResult.context.simplified()));
    }

    if ((!m_findResults.empty() || isFinishedSearch) && !m_isSearchRepeated)
    {
        ui->tabWidget->setCurrentWidget(ui->resultsTab);
    }
}

void PDFAdvancedFindWidget::drawPage(QPainter* painter,
                                     pdf::PDFInteger pageIndex,
                                     const pdf::PDFPrecompiledPage* compiledPage,
                                     pdf::PDFTextLayoutGetter& layoutGetter,
                                     const QTransform& pagePointToDevicePointMatrix,
                                     const pdf::PDFColorConvertor& convertor,
                                     QList<pdf::PDFRenderError>& errors) const
{
    Q_UNUSED(compiledPage);
    Q_UNUSED(errors);

    const pdf::PDFTextSelection& textSelection = getTextSelection();
    pdf::PDFTextSelectionPainter textSelectionPainter(&textSelection);
    textSelectionPainter.draw(painter, pageIndex, layoutGetter, pagePointToDevicePointMatrix, convertor);
}

void PDFAdvancedFindWidget::performSearch()
{
    if (m_parameters.isSearchFinished || m_parameters.phrase.isEmpty())
    {
        return;
    }

    pdf::PDFAsynchronousTextLayoutCompiler* compiler = m_proxy->getTextLayoutCompiler();
    if (!compiler->isTextLayoutReady())
    {
        // Text layout is not ready yet, the search is performed, when it is
        return;
    }

    m_parameters.isSearchFinished = true;

    // Prepare string to search
    bool useRegularExpression = m_parameters.isRegularExpression || m_parameters.isWildcard;
    QString expression = m_parameters.phrase;

    if (m_parameters.isWildcard)
    {
        expression = QRegularExpression::wildcardToRegularExpression(expression,
                                                                     QRegularExpression::UnanchoredWildcardConversion |
                                                                     QRegularExpression::NonPathWildcardConversion);
    }

    if (m_parameters.isWholeWordsOnly)
    {
        expression = pdf::PDFTextFlow::createWholeWordsExpression(useRegularExpression ? expression : QRegularExpression::escape(expression));
        useRegularExpression = true;
    }

    pdf::PDFTextFlow::FlowFlags flowFlags = pdf::PDFTextFlow::FlowFlags(pdf::PDFTextFlow::SeparateBlocks | pdf::PDFTextFlow::ExpandLigatures);
    if (m_parameters.isSoftHyphenRemoved)
    {
        flowFlags |= pdf::PDFTextFlow::RemoveSoftHyphen;
    }
    if (m_parameters.isRegularExpression)
    {
        flowFlags |= pdf::PDFTextFlow::AddLineBreaks;
    }

    const pdf::PDFTextLayoutStorage* textLayoutStorage = compiler->getTextLayoutStorage();
    if (!useRegularExpression)
    {
        // Use simple text search
        Qt::CaseSensitivity caseSensitivity = m_parameters.isCaseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;
        m_findResults = textLayoutStorage->find(expression, caseSensitivity, flowFlags);
    }
    else
    {
        // Use regular expression search
        QRegularExpression::PatternOptions patternOptions = QRegularExpression::UseUnicodePropertiesOption;
        if (!m_parameters.isCaseSensitive)
        {
            patternOptions |= QRegularExpression::CaseInsensitiveOption;
        }
        if (m_parameters.isDotMatchingEverything)
        {
            patternOptions |= QRegularExpression::DotMatchesEverythingOption;
        }
        if (m_parameters.isMultiline)
        {
            patternOptions |= QRegularExpression::MultilineOption;
        }

        QRegularExpression regularExpression(expression, patternOptions);
        m_findResults = textLayoutStorage->find(regularExpression, flowFlags);
    }

    // Results in the order of the pages
    std::sort(m_findResults.begin(), m_findResults.end());

    m_textSelection.dirty();
    m_proxy->repaintNeeded();

    updateResultsUI();

    // The first result is shown at once. The view stays at its place, if the search
    // was repeated after an edit of the document.
    if (!m_findResults.empty() && !m_isSearchRepeated)
    {
        selectResult(0);
    }
    m_isSearchRepeated = false;
}

pdf::PDFTextSelection PDFAdvancedFindWidget::getTextSelectionImpl() const
{
    pdf::PDFTextSelection result;

    std::vector<size_t> selectedRowIndices;
    QModelIndexList selectedRows = ui->resultsTableWidget->selectionModel()->selectedRows();
    std::transform(selectedRows.cbegin(), selectedRows.cend(), std::back_inserter(selectedRowIndices), [] (const QModelIndex& index) { return index.row(); });
    std::sort(selectedRowIndices.begin(), selectedRowIndices.end());

    for (size_t i = 0; i < m_findResults.size(); ++i)
    {
        const pdf::PDFFindResult& findResult = m_findResults[i];

        QColor color(Qt::blue);
        if (std::binary_search(selectedRowIndices.cbegin(), selectedRowIndices.cend(), i))
        {
            color = QColor(Qt::yellow);
        }

        result.addItems(findResult.textSelectionItems, color);
    }
    result.build();

    return result;
}

void PDFAdvancedFindWidget::showEvent(QShowEvent* event)
{
    BaseClass::showEvent(event);
    m_proxy->registerDrawInterface(this);
}

void PDFAdvancedFindWidget::hideEvent(QHideEvent* event)
{
    m_proxy->unregisterDrawInterface(this);
    BaseClass::hideEvent(event);
}

}   // namespace pdfviewer
