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

#include "pdfactioncombobox.h"
#include "pdfwidgetutils.h"

#include <QPainter>
#include <QKeyEvent>
#include <QListWidget>
#include <QKeySequence>
#include <QStyledItemDelegate>
#include <QRegularExpression>

#include <algorithm>

#include "pdfdbgheap.h"

namespace pdfviewer
{

class PDFActionComboBoxHelper
{
public:
    PDFActionComboBoxHelper() = delete;

    static constexpr int ActionRole = Qt::UserRole;
    static constexpr int PlaceRole = Qt::UserRole + 1;

    /// Splits the text to the words in the lower case
    static QStringList getWords(const QString& text)
    {
        static const QRegularExpression expression(QStringLiteral("[^\\p{L}\\p{N}]+"));
        return text.toLower().split(expression, Qt::SkipEmptyParts);
    }

    /// Other usual names of the commands, which are not a part of their names and descriptions
    static QString getKeywords(const QString& objectName)
    {
        static const QHash<QString, QString> keywords =
        {
            { QStringLiteral("dimensiontool_ScaleAction"), QStringLiteral("calibrate set scale ratio feet per inch") },
            { QStringLiteral("dimensiontool_CalibrateAction"), QStringLiteral("calibrate known distance set scale verify") },
            { QStringLiteral("dimensiontool_AutoScaleAction"), QStringLiteral("find read detect scale all sheets") },
            { QStringLiteral("dimensiontool_ScalePerSheetAction"), QStringLiteral("scale one sheet different page") },
            { QStringLiteral("dimensiontool_ScaleRegionAction"), QStringLiteral("viewport detail second scale") },
            { QStringLiteral("dimensiontool_LinearAction"), QStringLiteral("measure distance length ruler dimension tape feet") },
            { QStringLiteral("dimensiontool_PolylineAction"), QStringLiteral("measure run length conduit trench total several points feet") },
            { QStringLiteral("dimensiontool_PerimeterAction"), QStringLiteral("measure around outline curb") },
            { QStringLiteral("dimensiontool_AreaAction"), QStringLiteral("measure square feet sf surface") },
            { QStringLiteral("dimensiontool_RectangleAreaAction"), QStringLiteral("measure square feet sf box") },
            { QStringLiteral("dimensiontool_AreaWithCutoutsAction"), QStringLiteral("measure hole subtract deduct") },
            { QStringLiteral("dimensiontool_DynamicFillAction"), QStringLiteral("bucket flood fill room area automatic") },
            { QStringLiteral("dimensiontool_AngleAction"), QStringLiteral("measure degrees") },
            { QStringLiteral("dimensiontool_CircleRadiusAction"), QStringLiteral("measure round arc") },
            { QStringLiteral("dimensiontool_CircleDiameterAction"), QStringLiteral("measure round") },
            { QStringLiteral("dimensiontool_AutoTakeoffAction"), QStringLiteral("automatic first pass quantities detect lines") },
            { QStringLiteral("dimensiontool_EarthworkAction"), QStringLiteral("cut fill excavation grading dirt cubic yards volume") },
            { QStringLiteral("actionCadTrim"), QStringLiteral("cut shorten extend split line crossing edge") },
            { QStringLiteral("dimensiontool_MultiplyAction"), QStringLiteral("repeat array copy grid duplicate") },
            { QStringLiteral("dimensiontool_ClearDimensionsAction"), QStringLiteral("delete remove measurements") },
            { QStringLiteral("fixturecount_CountAction"), QStringLiteral("tally number quantity takeoff lights poles symbols click") },
            { QStringLiteral("fixturecount_FindSimilarAction"), QStringLiteral("automatic count symbol search match visual") },
            { QStringLiteral("fixturecount_FindAllSheetsAction"), QStringLiteral("automatic count symbol search match every page") },
            { QStringLiteral("fixturecount_ShowPanelAction"), QStringLiteral("counts totals tally panel") },
            { QStringLiteral("lighting_ReadScheduleAction"), QStringLiteral("luminaire fixture table import types") },
            { QStringLiteral("lighting_ScheduleCheckAction"), QStringLiteral("compare plan quantity luminaire verify") },
            { QStringLiteral("lighting_CodeCheckAction"), QStringLiteral("footcandle compliance photometric requirements") },
            { QStringLiteral("lighting_FootcandleStatsAction"), QStringLiteral("average minimum maximum uniformity photometric fc") },
            { QStringLiteral("lighting_PlaceSheetLegendAction"), QStringLiteral("table totals symbols key") },
            { QStringLiteral("lighting_PlaceSetLegendAction"), QStringLiteral("table totals symbols key") },
            { QStringLiteral("lighting_SubmittalPackageAction"), QStringLiteral("cut sheets data sheets spec submittals") },
            { QStringLiteral("lighting_PlanReviewAction"), QStringLiteral("check errors missing problems quality") },
            { QStringLiteral("lighting_WireRunAction"), QStringLiteral("circuit conduit conductor cable") },
            { QStringLiteral("lighting_WireTakeoffAction"), QStringLiteral("circuit conduit conductor cable length") },
            { QStringLiteral("lighting_SpaceAction"), QStringLiteral("room zone lot area") },
            { QStringLiteral("actionTakeoffItems"), QStringLiteral("quantities items library material") },
            { QStringLiteral("actionOpenInEstimator"), QStringLiteral("price cost estimate bid quote money proposal") },
            { QStringLiteral("actionTypicalMultipliers"), QStringLiteral("repeat typical floors times") },
            { QStringLiteral("actionLinkedWorkbook"), QStringLiteral("excel spreadsheet xlsx") },
            { QStringLiteral("actionUpdateLinkedWorkbook"), QStringLiteral("excel spreadsheet xlsx refresh") },
            { QStringLiteral("actionMarkupsList"), QStringLiteral("takeoff totals quantities summary comments annotations report") },
            { QStringLiteral("actionMarkupLegend"), QStringLiteral("table totals symbols key") },
            { QStringLiteral("actionExportToExcel"), QStringLiteral("spreadsheet xlsx table convert") },
            { QStringLiteral("actionExport_to_Word"), QStringLiteral("docx convert") },
            { QStringLiteral("actionExportToPowerPoint"), QStringLiteral("pptx slides convert") },
            { QStringLiteral("actionRender_to_Images"), QStringLiteral("png jpg jpeg picture save convert") },
            { QStringLiteral("actionCreateDocument"), QStringLiteral("new image photo word convert combine") },
            { QStringLiteral("actionCreateTypewriter"), QStringLiteral("text type write add words") },
            { QStringLiteral("actionInlineText"), QStringLiteral("text box note write") },
            { QStringLiteral("actionCreateTextHighlight"), QStringLiteral("marker yellow") },
            { QStringLiteral("actionCreateFreehandCurve"), QStringLiteral("pen pencil draw sketch ink") },
            { QStringLiteral("actionCreateStraightLine"), QStringLiteral("draw") },
            { QStringLiteral("actionCreatePolyline"), QStringLiteral("draw pline several points") },
            { QStringLiteral("actionCreateEllipse"), QStringLiteral("circle oval draw") },
            { QStringLiteral("actionCreateTextSquiggly"), QStringLiteral("wavy underline") },
            { QStringLiteral("actionCreateArrow"), QStringLiteral("pointer draw leader") },
            { QStringLiteral("actionCreateRectangle"), QStringLiteral("box square draw") },
            { QStringLiteral("actionCreateCloudRectangle"), QStringLiteral("revision bubble cloud") },
            { QStringLiteral("actionCreateCloudPolygon"), QStringLiteral("revision bubble cloud") },
            { QStringLiteral("actionStickyNoteComment"), QStringLiteral("note comment") },
            { QStringLiteral("actionCreateHyperlink"), QStringLiteral("link url web") },
            { QStringLiteral("actionDeleteAnnotation"), QStringLiteral("remove erase eraser delete markup comment") },
            { QStringLiteral("dimensiontool_OffsetAction"), QStringLiteral("parallel copy distance") },
            { QStringLiteral("dimensiontool_RoundCornersAction"), QStringLiteral("fillet radius arc") },
            { QStringLiteral("dimensiontool_ConvertMarkupAction"), QStringLiteral("change type polyline polygon measurement") },
            { QStringLiteral("actionToolChest"), QStringLiteral("saved markups stamps symbols favorites") },
            { QStringLiteral("actionManageCustomStamps"), QStringLiteral("approved reviewed rubber stamp") },
            { QStringLiteral("actionCompareDocuments"), QStringLiteral("difference changes revision versions") },
            { QStringLiteral("actionOverlayRevision"), QStringLiteral("difference changes compare versions") },
            { QStringLiteral("actionReplaceSheets"), QStringLiteral("slip sheet swap new revision update pages") },
            { QStringLiteral("actionRevisionChanges"), QStringLiteral("difference change order quantities") },
            { QStringLiteral("actionStitchSheets"), QStringLiteral("join combine matchline merge") },
            { QStringLiteral("actionNameSheets"), QStringLiteral("title number rename label pages") },
            { QStringLiteral("actionSheetLinks"), QStringLiteral("hyperlink references jump") },
            { QStringLiteral("actionPagesInsertFromFile"), QStringLiteral("merge combine join append add pdf") },
            { QStringLiteral("actionPagesInsertBlankPage"), QStringLiteral("add empty") },
            { QStringLiteral("actionPagesExtract"), QStringLiteral("save separate pages") },
            { QStringLiteral("actionPagesSplit"), QStringLiteral("separate divide") },
            { QStringLiteral("actionPagesDelete"), QStringLiteral("remove") },
            { QStringLiteral("actionPagesRotateLeft"), QStringLiteral("turn") },
            { QStringLiteral("actionPagesRotateRight"), QStringLiteral("turn") },
            { QStringLiteral("actionRotateLeft"), QStringLiteral("turn view") },
            { QStringLiteral("actionRotateRight"), QStringLiteral("turn view") },
            { QStringLiteral("actionCropAsNewPage"), QStringLiteral("cut detail") },
            { QStringLiteral("actionLevelPage"), QStringLiteral("straighten deskew rotate crooked") },
            { QStringLiteral("actionHeaderFooter"), QStringLiteral("text top bottom page") },
            { QStringLiteral("actionWatermark"), QStringLiteral("draft background") },
            { QStringLiteral("actionBatesNumbering"), QStringLiteral("page numbers") },
            { QStringLiteral("actionInsertPageNumbers"), QStringLiteral("numbering") },
            { QStringLiteral("actionRecognizeText"), QStringLiteral("ocr scan searchable read") },
            { QStringLiteral("actionMakeSearchable"), QStringLiteral("ocr scan text") },
            { QStringLiteral("actionBatchRecognizeText"), QStringLiteral("ocr scan searchable") },
            { QStringLiteral("actionPrepareScannedPages"), QStringLiteral("deskew crop scan straighten") },
            { QStringLiteral("actionBatchProcessing"), QStringLiteral("many files bulk automatic") },
            { QStringLiteral("actionOptimize"), QStringLiteral("compress reduce size smaller shrink optimize") },
            { QStringLiteral("actionOptimizeImages"), QStringLiteral("compress reduce size smaller shrink") },
            { QStringLiteral("actionEncryption"), QStringLiteral("password lock protect security") },
            { QStringLiteral("actionSanitize"), QStringLiteral("remove hidden metadata private sanitize") },
            { QStringLiteral("actionSaveFlattenedCopy"), QStringLiteral("flatten merge markups permanent") },
            { QStringLiteral("actionSend_by_E_Mail"), QStringLiteral("share send mail") },
            { QStringLiteral("actionPrint"), QStringLiteral("printer paper plot") },
            { QStringLiteral("actionSplitView"), QStringLiteral("side by side two windows") },
            { QStringLiteral("actionPlanSet"), QStringLiteral("project job folder several files drawings") },
            { QStringLiteral("actionFind"), QStringLiteral("search text word") },
            { QStringLiteral("actionAdvancedFind"), QStringLiteral("search text word") },
            { QStringLiteral("actionOptions"), QStringLiteral("settings preferences") },
            { QStringLiteral("actionKeyboardShortcuts"), QStringLiteral("hotkeys keys customize") },
            { QStringLiteral("actionWorkspaceProfiles"), QStringLiteral("layout customize") },
            { QStringLiteral("actionFitPage"), QStringLiteral("zoom whole page") },
            { QStringLiteral("actionFitWidth"), QStringLiteral("zoom") },
            { QStringLiteral("actionZoomBox"), QStringLiteral("zoom window area") },
            { QStringLiteral("actionScreenshot"), QStringLiteral("snapshot picture copy") },
            { QStringLiteral("actionMagnifier"), QStringLiteral("zoom loupe") },
            { QStringLiteral("actionHandTool"), QStringLiteral("move scroll hand drag sheet view lock") },
            { QStringLiteral("actionSelectTool"), QStringLiteral("pick pointer arrow cursor fill form") },
            { QStringLiteral("actionDrawingLayers"), QStringLiteral("cad autocad layer visibility on off freeze hide show") },
            { QStringLiteral("actionNavigationPane"), QStringLiteral("thumbnails bookmarks sidebar pages") },
            { QStringLiteral("actionAssistant"), QStringLiteral("ai claude chat ask") },
            { QStringLiteral("actionAgentConnection"), QStringLiteral("ai grok claude mcp") },
            { QStringLiteral("actionColorInvert"), QStringLiteral("dark mode night") },
            { QStringLiteral("editortool_editPageTextAction"), QStringLiteral("change text fix typo wording") },
            { QStringLiteral("editortool_addPageTextAction"), QStringLiteral("new text write type") },
            { QStringLiteral("editortool_replacePageTextAction"), QStringLiteral("find replace change") },
            { QStringLiteral("editortool_activateAction"), QStringLiteral("edit objects images move") },
            { QStringLiteral("redactplugin_RedactRectangle"), QStringLiteral("black out hide censor cover") },
            { QStringLiteral("redactplugin_SearchRedact"), QStringLiteral("black out hide censor") },
            { QStringLiteral("redactplugin_ApplyRedactions"), QStringLiteral("black out permanent") },
            { QStringLiteral("formdesigner_TextFieldAction"), QStringLiteral("fillable form box") },
            { QStringLiteral("formdesigner_CheckBoxAction"), QStringLiteral("fillable form tick") },
            { QStringLiteral("formdesigner_DetectFieldsAction"), QStringLiteral("fillable form automatic") },
            { QStringLiteral("signaturetool_signDigitallyAction"), QStringLiteral("certificate sign") },
            { QStringLiteral("signaturetool_signElectronicallyAction"), QStringLiteral("sign initials") },
            { QStringLiteral("actionCheckForUpdates"), QStringLiteral("upgrade version new") }
        };
        return keywords.value(objectName);
    }

    /// Returns score of the word in the words of a text (zero, if the word is not found)
    static int getWordScore(const QString& word, const QStringList& textWords, int exactScore, int prefixScore, int partScore)
    {
        int score = 0;
        for (const QString& textWord : textWords)
        {
            if (textWord == word)
            {
                return exactScore;
            }
            if (textWord.startsWith(word))
            {
                score = qMax(score, prefixScore);
            }
            else if (partScore > 0 && word.size() > 2 && textWord.contains(word))
            {
                score = qMax(score, partScore);
            }
        }
        return score;
    }
};

/// Draws the name of the command at the left side and its place at the right side
class PDFActionComboBoxDelegate : public QStyledItemDelegate
{
    Q_OBJECT

private:
    using BaseClass = QStyledItemDelegate;

public:
    using BaseClass::BaseClass;

    virtual void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        BaseClass::paint(painter, option, index);

        QStyleOptionViewItem itemOption(option);
        initStyleOption(&itemOption, index);

        const int margin = pdf::PDFWidgetUtils::scaleDPI_x(option.widget, 8);
        const int nameWidth = itemOption.fontMetrics.horizontalAdvance(itemOption.text) + itemOption.decorationSize.width() + 3 * margin;
        const QRect placeRect = itemOption.rect.adjusted(nameWidth, 0, -margin, 0);
        if (placeRect.width() < 2 * margin)
        {
            return;
        }

        const bool isSelected = itemOption.state.testFlag(QStyle::State_Selected);
        QColor color = itemOption.palette.color(QPalette::Active, isSelected ? QPalette::HighlightedText : QPalette::Text);
        color.setAlphaF(0.6f);

        painter->save();
        painter->setPen(color);
        painter->drawText(placeRect, Qt::AlignRight | Qt::AlignVCenter | Qt::TextSingleLine,
                          itemOption.fontMetrics.elidedText(index.data(PDFActionComboBoxHelper::PlaceRole).toString(), Qt::ElideMiddle, placeRect.width()));
        painter->restore();
    }

    virtual QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QSize size = BaseClass::sizeHint(option, index);
        size.setHeight(qMax(size.height(), pdf::PDFWidgetUtils::scaleDPI_y(option.widget, 26)));
        return size;
    }
};

PDFActionComboBox::PDFActionComboBox(QWidget* parent) :
    BaseClass(parent)
{
    setPlaceholderText(tr("Find action..."));
    setClearButtonEnabled(true);
    setMinimumWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, DEFAULT_WIDTH));
    setFocusPolicy(Qt::StrongFocus);

    connect(this, &QLineEdit::textChanged, this, &PDFActionComboBox::updateResults);
}

PDFActionComboBox::~PDFActionComboBox()
{
    // The list is a child of the window
    delete m_resultsList;
}

QSize PDFActionComboBox::sizeHint() const
{
    QSize sizeHint = BaseClass::sizeHint();
    sizeHint.setWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, DEFAULT_WIDTH));
    return sizeHint;
}

QSize PDFActionComboBox::minimumSizeHint() const
{
    QSize sizeHint = BaseClass::minimumSizeHint();
    sizeHint.setWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, DEFAULT_WIDTH));
    return sizeHint;
}

void PDFActionComboBox::addQuickFindAction(QAction* action)
{
    if (action && std::find(m_actions.begin(), m_actions.end(), action) == m_actions.end())
    {
        m_actions.push_back(action);
    }
}

void PDFActionComboBox::setActionPlace(QAction* action, const QString& place, const QString& label)
{
    addQuickFindAction(action);
    m_actionInfos[action] = ActionInfo{ place, label };
}

void PDFActionComboBox::setUnavailableHint(const QString& hint)
{
    m_unavailableHint = hint;
}

QString PDFActionComboBox::getActionName(const QAction* action)
{
    // Ampersand is a mnemonic, double ampersand is a character
    const QString text = action->text();
    QString name;
    for (qsizetype i = 0; i < text.size(); ++i)
    {
        if (text[i] == QChar('&') && ++i >= text.size())
        {
            break;
        }
        name += text[i];
    }

    while (name.endsWith(QChar('.')) || name.endsWith(QChar(0x2026)))
    {
        name.chop(1);
    }
    return name.trimmed();
}

int PDFActionComboBox::getScore(const QAction* action, const QStringList& words) const
{
    using Helper = PDFActionComboBoxHelper;

    const ActionInfo info = m_actionInfos.value(action);
    const QStringList nameWords = Helper::getWords(getActionName(action));
    const QStringList labelWords = Helper::getWords(info.label);
    const QStringList keywords = Helper::getWords(Helper::getKeywords(action->objectName()));
    const QStringList placeWords = Helper::getWords(info.place);
    const QStringList descriptionWords = Helper::getWords(action->toolTip());

    int score = 0;
    for (const QString& word : words)
    {
        int wordScore = Helper::getWordScore(word, nameWords, 100, 80, 30);
        wordScore = qMax(wordScore, Helper::getWordScore(word, labelWords, 100, 80, 30));
        wordScore = qMax(wordScore, Helper::getWordScore(word, keywords, 90, 60, 0));
        wordScore = qMax(wordScore, Helper::getWordScore(word, placeWords, 25, 20, 0));
        wordScore = qMax(wordScore, Helper::getWordScore(word, descriptionWords, 15, 8, 0));
        if (wordScore == 0)
        {
            return 0;
        }
        score += wordScore;
    }

    // The whole name is typed, or the name starts with the text
    const QString text = words.join(QChar(' '));
    if (nameWords.join(QChar(' ')) == text || labelWords.join(QChar(' ')) == text)
    {
        score += 200;
    }
    else if (nameWords.join(QChar(' ')).startsWith(text) || labelWords.join(QChar(' ')).startsWith(text))
    {
        score += 50;
    }
    return score;
}

std::vector<PDFActionComboBox::Match> PDFActionComboBox::findActions(const QString& text) const
{
    std::vector<Match> matches;
    const QStringList words = PDFActionComboBoxHelper::getWords(text);
    if (words.isEmpty())
    {
        return matches;
    }

    for (const QPointer<QAction>& action : m_actions)
    {
        if (!action || !action->isVisible() || action->isSeparator() || action->text().isEmpty())
        {
            continue;
        }

        if (const int score = getScore(action, words))
        {
            matches.push_back(Match{ action.data(), score });
        }
    }

    // A command, which can't be used now, is below the usable commands, which match as well as it does
    constexpr int UNAVAILABLE_PENALTY = 40;
    auto getOrder = [](const Match& match) { return match.action->isEnabled() ? match.score : match.score - UNAVAILABLE_PENALTY; };
    std::stable_sort(matches.begin(), matches.end(), [&getOrder](const Match& left, const Match& right)
    {
        const int leftOrder = getOrder(left);
        const int rightOrder = getOrder(right);
        if (leftOrder != rightOrder)
        {
            return leftOrder > rightOrder;
        }
        return getActionName(left.action).localeAwareCompare(getActionName(right.action)) < 0;
    });

    return matches;
}

void PDFActionComboBox::updateResults()
{
    using Helper = PDFActionComboBoxHelper;

    if (Helper::getWords(text()).isEmpty())
    {
        hideResults();
        return;
    }

    if (!m_resultsList)
    {
        // The list lies over the content of the window, the search box keeps the focus
        m_resultsList = new QListWidget(window());
        m_resultsList->setObjectName("commandSearchResultsList");
        m_resultsList->setFocusPolicy(Qt::NoFocus);
        m_resultsList->setFrameShape(QFrame::Box);
        m_resultsList->setMouseTracking(true);
        m_resultsList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_resultsList->setItemDelegate(new PDFActionComboBoxDelegate(m_resultsList));
        m_resultsList->setIconSize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(16, 16)));
        connect(m_resultsList, &QListWidget::itemClicked, this, &PDFActionComboBox::executeResult);
    }

    m_resultsList->clear();
    std::vector<Match> matches = findActions(text());
    if (matches.size() > MAXIMUM_RESULTS)
    {
        matches.resize(MAXIMUM_RESULTS);
    }

    for (const Match& match : matches)
    {
        QListWidgetItem* item = new QListWidgetItem(match.action->icon(), getActionName(match.action), m_resultsList);
        item->setData(Helper::ActionRole, QVariant::fromValue(QPointer<QObject>(match.action)));
        item->setToolTip(match.action->toolTip());

        QStringList place;
        if (!match.action->isEnabled())
        {
            item->setFlags(Qt::NoItemFlags);
            place << (m_unavailableHint.isEmpty() ? tr("not available now") : m_unavailableHint);
        }
        else if (!match.action->shortcut().isEmpty())
        {
            place << match.action->shortcut().toString(QKeySequence::NativeText);
        }
        const QString actionPlace = m_actionInfos.value(match.action).place;
        if (!actionPlace.isEmpty())
        {
            place << actionPlace;
        }
        item->setData(Helper::PlaceRole, place.join(QStringLiteral("   ")));
    }

    if (matches.empty())
    {
        QListWidgetItem* item = new QListWidgetItem(tr("No command was found. Try another word."), m_resultsList);
        item->setFlags(Qt::NoItemFlags);
    }

    // Enter starts the best match. When it can't be used now, nothing is selected:
    // a worse match would be a surprise, the hint at the best one says what to do.
    m_resultsList->setCurrentRow(-1);
    if (!matches.empty() && matches.front().action->isEnabled())
    {
        moveCurrentResult(1);
    }
    updateResultsGeometry();
    m_resultsList->show();
    m_resultsList->raise();
}

void PDFActionComboBox::updateResultsGeometry()
{
    QWidget* parent = m_resultsList->parentWidget();
    const int margin = pdf::PDFWidgetUtils::scaleDPI_x(this, 4);
    const int listWidth = qMin(pdf::PDFWidgetUtils::scaleDPI_x(this, 520), parent->width() - 2 * margin);

    int listHeight = 2 * m_resultsList->frameWidth();
    for (int i = 0; i < m_resultsList->count(); ++i)
    {
        listHeight += m_resultsList->sizeHintForRow(i);
    }

    // Right edge of the list is aligned with the search box
    const QPoint bottomRight = mapTo(parent, QPoint(width(), height()));
    const int left = qBound(margin, bottomRight.x() - listWidth, qMax(margin, parent->width() - listWidth - margin));
    const int top = bottomRight.y() + 1;
    m_resultsList->setGeometry(left, top, listWidth, qMin(listHeight, qMax(0, parent->height() - top - margin)));
}

void PDFActionComboBox::hideResults()
{
    if (m_resultsList)
    {
        m_resultsList->hide();
    }
}

void PDFActionComboBox::moveCurrentResult(int step)
{
    if (!m_resultsList)
    {
        return;
    }

    for (int row = m_resultsList->currentRow() + step; row >= 0 && row < m_resultsList->count(); row += step)
    {
        if (m_resultsList->item(row)->flags().testFlag(Qt::ItemIsEnabled))
        {
            m_resultsList->setCurrentRow(row);
            return;
        }
    }
}

void PDFActionComboBox::executeResult(QListWidgetItem* item)
{
    if (!item || !item->flags().testFlag(Qt::ItemIsEnabled))
    {
        // Text stays, the user can change it
        return;
    }

    QPointer<QAction> action = qobject_cast<QAction*>(item->data(PDFActionComboBoxHelper::ActionRole).value<QPointer<QObject>>().data());
    clear();
    clearFocus();

    // The command can open a dialog or close the window, so it is started after the event
    QMetaObject::invokeMethod(this, [action]()
    {
        if (action && action->isEnabled())
        {
            action->trigger();
        }
    }, Qt::QueuedConnection);
}

void PDFActionComboBox::focusOutEvent(QFocusEvent* event)
{
    BaseClass::focusOutEvent(event);

    if (event->reason() != Qt::PopupFocusReason)
    {
        hideResults();
    }
}

bool PDFActionComboBox::event(QEvent* event)
{
    if (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)
    {
        const bool isKeyPress = event->type() == QEvent::KeyPress;
        QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);
        const bool isListVisible = m_resultsList && m_resultsList->isVisible();

        switch (keyEvent->key())
        {
            case Qt::Key_Down:
            case Qt::Key_Up:
            {
                if (isKeyPress)
                {
                    if (isListVisible)
                    {
                        moveCurrentResult(keyEvent->key() == Qt::Key_Down ? 1 : -1);
                    }
                    else
                    {
                        updateResults();
                    }
                }
                event->accept();
                return true;
            }

            case Qt::Key_Enter:
            case Qt::Key_Return:
            {
                if (isKeyPress && isListVisible)
                {
                    executeResult(m_resultsList->currentItem());
                }
                event->accept();
                return true;
            }

            case Qt::Key_Escape:
            {
                if (isKeyPress)
                {
                    clear();
                    clearFocus();
                }
                event->accept();
                return true;
            }

            default:
                break;
        }
    }

    return BaseClass::event(event);
}

}   // namespace pdfviewer

#include "pdfactioncombobox.moc"
