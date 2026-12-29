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

#include "autoscaledialog.h"

#include "pdfwidgetutils.h"
#include "pdflongoperation.h"
#include "pdfocrengine.h"
#include "pdfocrmodelmanager.h"
#include "pdfexecutionpolicy.h"

#include <QComboBox>
#include <QLocale>
#include <algorithm>
#include <numeric>
#include <QDialogButtonBox>
#include <QGuiApplication>
#include <QScreen>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace pdfplugin
{

AutoScaleDialog::AutoScaleDialog(QWidget* parent, std::vector<Sheet> sheets) :
    QDialog(parent),
    m_sheets(std::move(sheets))
{
    setWindowTitle(tr("Auto Scale"));

    QVBoxLayout* layout = new QVBoxLayout(this);

    QLabel* descriptionLabel = new QLabel(tr("Scales read from the text of the sheets (scale notes like SCALE: 1\" = 30'-0\" and graphic scale bars). "
                                             "Choose the scale of each sheet, or keep its current scale. Sheets without a scale need a calibration."), this);
    descriptionLabel->setWordWrap(true);
    descriptionLabel->setText(descriptionLabel->text() + QChar(' ') + tr("Sheets without text (letters drawn as lines, scans) are read by OCR."));
    layout->addWidget(descriptionLabel);

    m_table = new QTableWidget(int(m_sheets.size()), ColumnCount, this);
    m_table->setObjectName("autoScaleTable");
    m_table->setHorizontalHeaderLabels({ tr("Sheet"), tr("Found on the Sheet"), tr("Scale"), tr("Current Scale"), tr("Status") });
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(m_table);

    const QColor warningColor(192, 0, 0);

    m_needsChoice.assign(m_sheets.size(), false);

    for (int row = 0; row < int(m_sheets.size()); ++row)
    {
        // A ratio of a plan drawn in feet (SCALE: 1:20) is often 1" = 20': both readings are offered
        const bool isRatioUnclear = isRatioInFeetPossible(m_sheets[row].scale);
        QStringList foundTexts;
        if (const pdf::PDFSheetScale::Note* note = m_sheets[row].scale.getProposedNote())
        {
            foundTexts << note->text;
        }
        for (const pdf::PDFSheetScale::Note& note : m_sheets[row].scale.notes)
        {
            if (!foundTexts.contains(note.text))
            {
                foundTexts << note.text;
            }
        }
        if (isRatioUnclear)
        {
            pdf::PDFSheetScale::Note note = *m_sheets[row].scale.getProposedNote();
            const pdf::PDFReal ratio = note.getRatio();
            note.isRatio = false;
            note.paperValue = 1.0;
            note.paperUnit = "in";
            note.realValue = ratio;
            note.realUnit = "ft";
            m_sheets[row].scale.notes.push_back(std::move(note));
        }

        const Sheet& sheet = m_sheets[row];
        const pdf::PDFSheetScale::SheetScale& sheetScale = sheet.scale;
        const pdf::PDFSheetScale::Note* proposed = sheetScale.getProposedNote();

        const QString sheetText = sheet.name.isEmpty() ? tr("Page %1").arg(sheet.pageIndex + 1) : tr("%1 (page %2)").arg(sheet.name).arg(sheet.pageIndex + 1);
        m_table->setItem(row, SheetColumn, new QTableWidgetItem(sheetText));

        // Texts of the notes of the sheet, the proposed one first
        QTableWidgetItem* foundItem = new QTableWidgetItem(foundTexts.join(QLatin1String("; ")));
        foundItem->setToolTip(foundTexts.join(QChar('\n')));
        m_table->setItem(row, FoundColumn, foundItem);

        // Choices: keep the current scale, the proposed scale, other scales of the sheet
        QComboBox* comboBox = new QComboBox(m_table);
        comboBox->setObjectName("autoScaleComboBox");
        comboBox->addItem(tr("Keep current scale"), -1);

        std::vector<pdf::PDFReal> ratios;
        std::vector<size_t> choices;
        if (sheetScale.proposed)
        {
            choices.push_back(*sheetScale.proposed);
        }
        for (size_t i = 0; i < sheetScale.notes.size(); ++i)
        {
            choices.push_back(i);
        }
        for (size_t index : choices)
        {
            const pdf::PDFSheetScale::Note& note = sheetScale.notes[index];
            const pdf::PDFReal ratio = note.getRatio();
            if (!note.isValid() || note.isVertical ||
                std::any_of(ratios.cbegin(), ratios.cend(), [ratio](pdf::PDFReal value) { return pdf::PDFSheetScale::isSameRatio(value, ratio); }))
            {
                continue;
            }
            ratios.push_back(ratio);
            comboBox->addItem(createScale(note).getRatioText(), int(index));
        }

        const bool isSameAsCurrent = proposed && sheet.isCurrentScaleSet && sheet.currentScale.isValid() &&
                                     pdf::PDFSheetScale::isSameRatio(proposed->getRatio(), sheet.currentScale.getScaleFactor());

        // A scale set by the user for this sheet (typed or calibrated) is not replaced without asking
        const bool isOwnScaleKept = proposed && !isSameAsCurrent && sheet.isCurrentScaleOfSheet && !sheet.hasDrawingScale;

        // The scale of the sheet is not certain, the user chooses it
        bool needsChoice = false;

        // Status of the sheet
        QStringList status;
        bool isWarning = false;
        if (!proposed)
        {
            if (sheet.hasDrawingScale)
            {
                status << tr("The drawing defines its scale");
            }
            else if (sheetScale.isNotToScale)
            {
                status << tr("Not to scale");
                isWarning = true;

                if (sheetScale.hasMoreScales)
                {
                    status << tr("The scales found belong to the details, use Scale Region for them");
                }
            }
            else if (!sheet.hasText)
            {
                status << tr("No text or only a few words on the sheet (letters drawn as lines), no scale read by OCR, calibrate this sheet");
                isWarning = true;
            }
            else
            {
                status << tr("No scale found, calibrate this sheet");
                isWarning = true;
            }
        }
        else
        {
            if (isSameAsCurrent)
            {
                status << tr("Already set");
            }
            else if (sheet.hasDrawingScale)
            {
                status << tr("The drawing defines its scale, the note differs");
                isWarning = true;
            }
            else if (isOwnScaleKept)
            {
                status << tr("This sheet has its own scale, which differs from the note. It is kept, choose the scale of the note to replace it");
                isWarning = true;
            }

            if (sheetScale.isAmbiguous)
            {
                status << tr("More scales on the sheet are equally likely, choose the scale of the plan");
                needsChoice = true;
            }
            else if (sheetScale.isContradictedByScaleBar)
            {
                status << tr("A scale bar of the sheet measures another scale than the note (a reduced print?), choose the scale");
                needsChoice = true;
            }
            else if (sheetScale.isWeak)
            {
                status << tr("The scale is written inside of a sentence, check it and choose it");
                needsChoice = true;
            }
            else if (isRatioUnclear)
            {
                status << tr("Written as a ratio, which can also mean 1 in = %1 ft, choose the scale").arg(QLocale().toString(proposed->getRatio(), 'g', 6));
                needsChoice = true;
            }

            if (proposed->isRecognized)
            {
                status << tr("Read by OCR from a sheet without text, check it");
            }

            if (proposed->kind == pdf::PDFSheetScale::Kind::ScaleBar)
            {
                status << tr("Measured from the scale bar, check it");
            }
            else if (sheetScale.isConfirmedByScaleBar)
            {
                status << tr("Confirmed by the scale bar");
            }

            if (sheetScale.hasMoreScales && !sheetScale.isAmbiguous)
            {
                status << tr("More scales on the sheet, use Scale Region for the details");
            }
        }

        needsChoice = needsChoice && !isSameAsCurrent && !sheet.hasDrawingScale && !isOwnScaleKept;
        isWarning = isWarning || needsChoice;
        m_needsChoice[row] = needsChoice;

        // The proposed scale is selected, unless the sheet has it already, the drawing
        // defines its own scale (CAD viewports are exact), the user has set another scale
        // for this sheet, or the scale is not certain
        comboBox->setCurrentIndex((comboBox->count() > 1 && proposed && !isSameAsCurrent && !sheet.hasDrawingScale && !isOwnScaleKept && !needsChoice) ? 1 : 0);
        comboBox->setEnabled(comboBox->count() > 1);
        connect(comboBox, &QComboBox::currentIndexChanged, this, &AutoScaleDialog::updateSummary);
        pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(comboBox);
        m_table->setCellWidget(row, ScaleColumn, comboBox);

        m_table->setItem(row, CurrentColumn, new QTableWidgetItem(sheet.isCurrentScaleSet ? sheet.currentScale.getDisplayName() : tr("Not set")));

        QTableWidgetItem* statusItem = new QTableWidgetItem(status.join(QLatin1String(". ")));
        if (isWarning)
        {
            statusItem->setForeground(warningColor);
        }
        m_table->setItem(row, StatusColumn, statusItem);
    }

    // The long texts are wrapped, the status takes the rest of the width
    m_table->setWordWrap(true);
    m_table->setTextElideMode(Qt::ElideNone);
    m_table->setMinimumHeight(pdf::PDFWidgetUtils::scaleDPI_y(this, 160));
    m_table->resizeColumnsToContents();
    m_sheetColumnWidth = qMin(m_table->columnWidth(SheetColumn), pdf::PDFWidgetUtils::scaleDPI_x(this, 280));
    m_foundColumnWidth = qMin(m_table->columnWidth(FoundColumn), pdf::PDFWidgetUtils::scaleDPI_x(this, 260));
    m_table->setColumnWidth(SheetColumn, m_sheetColumnWidth);
    m_table->setColumnWidth(FoundColumn, m_foundColumnWidth);
    const int statusWidth = qMin(m_table->columnWidth(StatusColumn), pdf::PDFWidgetUtils::scaleDPI_x(this, 420));
    m_table->horizontalHeader()->setSectionResizeMode(StatusColumn, QHeaderView::Stretch);
    connect(m_table->horizontalHeader(), &QHeaderView::sectionResized, m_table, &QTableWidget::resizeRowsToContents);

    int tableWidth = statusWidth + 2 * m_table->frameWidth() + m_table->style()->pixelMetric(QStyle::PM_ScrollBarExtent) + pdf::PDFWidgetUtils::scaleDPI_x(this, 8);
    for (int column = 0; column < StatusColumn; ++column)
    {
        tableWidth += m_table->columnWidth(column);
    }

    connect(m_table, &QTableWidget::currentCellChanged, this, [this](int currentRow, int, int, int)
    {
        if (currentRow >= 0 && currentRow < int(m_sheets.size()))
        {
            Q_EMIT pageSelected(m_sheets[currentRow].pageIndex);
        }
    });

    m_recognitionLabel = new QLabel(this);
    m_recognitionLabel->setObjectName("autoScaleRecognitionLabel");
    m_recognitionLabel->setWordWrap(true);
    m_recognitionLabel->setVisible(false);
    layout->addWidget(m_recognitionLabel);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName("autoScaleSummaryLabel");
    m_summaryLabel->setWordWrap(true);
    layout->addWidget(m_summaryLabel);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttonBox->button(QDialogButtonBox::Ok)->setText(tr("&Apply Scales"));
    connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttonBox);

    updateSummary();

    pdf::PDFWidgetUtils::scaleWidget(this, QSize(900, 500));
    pdf::PDFWidgetUtils::style(this);

    // Wide enough for all columns, as far as the screen allows
    QScreen* screen = parent ? parent->screen() : QGuiApplication::primaryScreen();
    const int availableWidth = screen ? screen->availableGeometry().width() * 9 / 10 : tableWidth;
    const int margins = layout->contentsMargins().left() + layout->contentsMargins().right();
    const int width = qMin(qMax(this->width(), tableWidth + margins), qMax(availableWidth, this->width()));
    resize(width, height());
    fitColumns();
}

void AutoScaleDialog::resizeEvent(QResizeEvent* event)
{
    QDialog::resizeEvent(event);
    fitColumns();
}

void AutoScaleDialog::fitColumns()
{
    if (!m_table || m_sheetColumnWidth <= 0)
    {
        return;
    }

    // Width of the viewport of the table - before the dialog is shown, the layout
    // has not placed the table yet, so it is estimated from the width of the dialog
    int viewportWidth = m_table->viewport()->width();
    if (!isVisible())
    {
        const QMargins margins = layout()->contentsMargins();
        viewportWidth = width() - margins.left() - margins.right() - 2 * m_table->frameWidth() - m_table->verticalHeader()->width();
    }

    const int minimalStatusWidth = pdf::PDFWidgetUtils::scaleDPI_x(this, 160);
    const int minimalWrappedWidth = pdf::PDFWidgetUtils::scaleDPI_x(this, 80);
    const int otherWidth = m_table->columnWidth(ScaleColumn) + m_table->columnWidth(CurrentColumn);
    const int wrappedWidth = m_sheetColumnWidth + m_foundColumnWidth;
    const int availableWrappedWidth = viewportWidth - otherWidth - minimalStatusWidth;

    int sheetWidth = m_sheetColumnWidth;
    int foundWidth = m_foundColumnWidth;
    if (availableWrappedWidth < wrappedWidth)
    {
        // Both wrapped columns are narrowed in the ratio of their widths
        const int available = qMax(availableWrappedWidth, 2 * minimalWrappedWidth);
        sheetWidth = qMax(minimalWrappedWidth, m_sheetColumnWidth * available / wrappedWidth);
        foundWidth = qMax(minimalWrappedWidth, available - sheetWidth);
    }

    if (m_table->columnWidth(SheetColumn) != sheetWidth || m_table->columnWidth(FoundColumn) != foundWidth)
    {
        m_table->setColumnWidth(SheetColumn, sheetWidth);
        m_table->setColumnWidth(FoundColumn, foundWidth);
    }
    m_table->resizeRowsToContents();
}

AutoScaleDialog::~AutoScaleDialog() = default;

QComboBox* AutoScaleDialog::getScaleComboBox(int row) const
{
    return qobject_cast<QComboBox*>(m_table->cellWidget(row, ScaleColumn));
}

bool AutoScaleDialog::isRatioInFeetPossible(const pdf::PDFSheetScale::SheetScale& sheetScale)
{
    const pdf::PDFSheetScale::Note* proposed = sheetScale.getProposedNote();
    if (!proposed || !proposed->isRatio || sheetScale.isConfirmedByScaleBar)
    {
        return false;
    }

    // Engineering scales of the plans in feet: 1" = 10', 20', 30', 40', 50', 60', 100', 200'
    const pdf::PDFReal ratio = proposed->getRatio();
    static constexpr pdf::PDFReal ENGINEERING_SCALES[] = { 10.0, 20.0, 30.0, 40.0, 50.0, 60.0, 100.0, 200.0 };
    const bool isEngineeringScale = std::any_of(std::begin(ENGINEERING_SCALES), std::end(ENGINEERING_SCALES), [ratio](pdf::PDFReal value) { return qFuzzyCompare(value, ratio); });
    if (!isEngineeringScale)
    {
        return false;
    }

    // Feet or inches on the sheet, or a user measuring in feet
    const bool hasImperialNote = std::any_of(sheetScale.notes.cbegin(), sheetScale.notes.cend(), [](const pdf::PDFSheetScale::Note& note) { return note.isValid() && (note.paperUnit == "in" || note.realUnit == "ft"); });
    return hasImperialNote || QLocale().measurementSystem() != QLocale::MetricSystem;
}

bool AutoScaleDialog::isTextMissing(const pdf::PDFTextLayout& textLayout)
{
    // A title block alone has more characters, a digital signature has about 200 of them
    constexpr size_t MINIMAL_CHARACTER_COUNT = 250;

    size_t characterCount = 0;
    for (const pdf::PDFTextBlock& block : textLayout.getTextBlocks())
    {
        for (const pdf::PDFTextLine& line : block.getLines())
        {
            characterCount += line.getCharacters().size();
            if (characterCount >= MINIMAL_CHARACTER_COUNT)
            {
                return false;
            }
        }
    }

    return true;
}

DimensionScale AutoScaleDialog::createScale(const pdf::PDFSheetScale::Note& note)
{
    if (!note.isValid())
    {
        return DimensionScale();
    }

    return DimensionScale(note.paperValue, note.paperUnit, note.realValue, note.realUnit);
}

std::vector<std::pair<pdf::PDFInteger, DimensionScale>> AutoScaleDialog::getChosenScales() const
{
    std::vector<std::pair<pdf::PDFInteger, DimensionScale>> result;
    for (int row = 0; row < int(m_sheets.size()); ++row)
    {
        const QComboBox* comboBox = getScaleComboBox(row);
        const int noteIndex = comboBox ? comboBox->currentData().toInt() : -1;
        if (noteIndex >= 0 && noteIndex < int(m_sheets[row].scale.notes.size()))
        {
            result.emplace_back(m_sheets[row].pageIndex, createScale(m_sheets[row].scale.notes[noteIndex]));
        }
    }
    return result;
}

void AutoScaleDialog::setRecognitionMessage(const QString& message)
{
    m_recognitionLabel->setText(message);
    m_recognitionLabel->setVisible(!message.isEmpty());
}

AutoScaleDialog::RecognitionResult AutoScaleDialog::recognizeSheetsWithoutText(QWidget* parent,
                                                                               const pdf::PDFDocument* document,
                                                                               const std::vector<pdf::PDFInteger>& pages,
                                                                               pdf::PDFSheetScale::SheetScales& scales)
{
    RecognitionResult result;
    if (!document || pages.empty())
    {
        return result;
    }

    pdf::PDFOCRConfiguration configuration;
    std::shared_ptr<pdf::PDFOCREngineFactory> factory = pdf::PDFOCREngineRegistry::getInstance()->getFactory(configuration.engineId);
    QString reason;
    if (!factory || !factory->isAvailable(&reason))
    {
        result.errorMessage = tr("OCR is not available (%1).").arg(reason.isEmpty() ? tr("no OCR engine") : reason);
        return result;
    }

    // Drawing mode: sparse text of a sheet, English
    configuration.languages = QStringList() << QStringLiteral("eng");
    configuration.cadDrawing = true;
    configuration.layout = pdf::PDFOCRLayout::SparseText;
    configuration.dpi = 300.0;

    pdf::PDFOCRResolvedModelSet models;
    if (factory->usesManagedModels())
    {
        pdf::PDFOCRModelManager modelManager(nullptr);
        modelManager.loadBundledCatalog();
        modelManager.refresh();

        // The standard models read better than the built-in fast ones, the best ones are too slow here
        const bool hasStandardModels = modelManager.getMissingModels(configuration.engineId, configuration.languages, pdf::PDFOCRModelProfile::Standard).isEmpty();
        configuration.profile = hasStandardModels ? pdf::PDFOCRModelProfile::Standard : pdf::PDFOCRModelProfile::Fast;

        pdf::PDFOCRError modelError;
        models = modelManager.resolveModelSet(configuration.engineId, configuration.languages, configuration.profile, &modelError);
        if (modelError)
        {
            result.errorMessage = tr("OCR models are not available (%1).").arg(modelError.message);
            return result;
        }
    }
    else
    {
        models.dataPath = QStringLiteral("-");
        models.languages = configuration.languages;
        models.profile = configuration.profile;
    }

    pdf::PDFLongOperation operation(parent, tr("Auto Scale"), tr("Reading the scales of %n sheet(s) without text by OCR...", nullptr, int(pages.size())));
    operation.setMaximum(qint64(pages.size()));

    pdf::PDFSheetScale::SheetScales recognizedScales(pages.size());
    std::vector<char> isRecognized(pages.size(), 0);
    std::vector<pdf::PDFOCRError> errors(pages.size());
    const bool finished = operation.run([&]()
    {
        // Sheets are read side by side, each by its own engine (reading of a sheet with
        // millions of lines takes most of the time in a single thread)
        std::vector<size_t> indices(pages.size());
        std::iota(indices.begin(), indices.end(), size_t(0));
        pdf::PDFExecutionPolicy::execute(pdf::PDFExecutionPolicy::Scope::Page, indices.cbegin(), indices.cend(), [&](size_t i)
        {
            if (operation.isOperationCancelled())
            {
                return;
            }

            std::unique_ptr<pdf::PDFOCREngine> engine = factory->createEngine();
            if (!engine)
            {
                errors[i] = pdf::PDFOCRError::create(pdf::PDFOCRErrorCode::InitializationFailed, tr("The OCR engine can't be created."));
                return;
            }

            errors[i] = engine->prepare(configuration, models);
            if (!errors[i])
            {
                pdf::PDFSheetScale::Notes notes = pdf::PDFSheetScale::recognizeNotes(document, pages[i], engine.get(), configuration, models, &operation, &errors[i]);
                if (!errors[i])
                {
                    recognizedScales[i] = pdf::PDFSheetScale::proposeScale(std::move(notes));
                    isRecognized[i] = 1;
                }
            }
            engine->release();
            operation.step();
        });
    });

    pdf::PDFOCRError error;
    for (const pdf::PDFOCRError& pageError : errors)
    {
        if (pageError && !error)
        {
            error = pageError;
        }
    }

    for (size_t i = 0; i < pages.size(); ++i)
    {
        const size_t pageIndex = size_t(pages[i]);
        if (isRecognized[i] && pageIndex < scales.size())
        {
            ++result.recognizedSheets;
            result.foundScales += recognizedScales[i].proposed ? 1 : 0;
            scales[pageIndex] = std::move(recognizedScales[i]);
        }
    }

    result.cancelled = !finished || error.code == pdf::PDFOCRErrorCode::Cancelled;
    if (error && !result.cancelled)
    {
        result.errorMessage = error.message;
    }
    return result;
}

void AutoScaleDialog::updateSummary()
{
    int found = 0;
    int missing = 0;
    for (const Sheet& sheet : m_sheets)
    {
        if (sheet.scale.proposed)
        {
            ++found;
        }
        else if (!sheet.hasDrawingScale)
        {
            ++missing;
        }
    }

    QString text = tr("%n sheet(s) will get a new scale.", nullptr, int(getChosenScales().size()));
    text += QChar(' ') + tr("A scale was found on %n sheet(s).", nullptr, found);
    if (missing > 0)
    {
        text += QChar(' ') + tr("%n sheet(s) have no scale, calibrate them.", nullptr, missing);
    }

    int undecided = 0;
    for (int row = 0; row < int(m_sheets.size()); ++row)
    {
        const QComboBox* comboBox = getScaleComboBox(row);
        if (row < int(m_needsChoice.size()) && m_needsChoice[row] && comboBox && comboBox->currentIndex() == 0)
        {
            ++undecided;
        }
    }
    if (undecided > 0)
    {
        text += QChar(' ') + tr("The scale of %n sheet(s) is not certain, choose it in the column Scale.", nullptr, undecided);
    }
    m_summaryLabel->setText(text);

    // Without a chosen scale, there is nothing to apply
    if (QDialogButtonBox* buttonBox = findChild<QDialogButtonBox*>())
    {
        buttonBox->button(QDialogButtonBox::Ok)->setEnabled(!getChosenScales().empty());
    }
}

}   // namespace pdfplugin
