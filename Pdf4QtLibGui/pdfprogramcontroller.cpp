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

#include "pdfprogramcontroller.h"
#include "pdfprintdialog.h"
#include "pdfdrawwidget.h"
#include "pdfworkingarea.h"
#include "pdfviewhistory.h"
#include "pdfgotosheetdialog.h"
#include "pdfannotation.h"
#include "pdfform.h"
#include "pdfmarkupattachments.h"
#include "pdfdocumentwriter.h"
#include "pdfadvancedtools.h"
#include "pdfdrawspacecontroller.h"
#include "pdfwidgetutils.h"
#include "pdfconstants.h"
#include "pdfdocumentbuilder.h"
#include "pdfcertificatemanagerdialog.h"
#include "pdfwidgetutils.h"

#include "pdfviewersettings.h"
#include "pdfundoredomanager.h"
#include "pdfrendertoimagesdialog.h"
#include "pdfoptimizedocumentdialog.h"
#include "pdfoptimizeimagesdialog.h"
#include "pdfsanitizedocumentdialog.h"
#include "pdfpagestampdialog.h"
#include "pdfvisualcomparedialog.h"
#include "pdfsheetreplacedialog.h"
#include "pdfrevisionchangesdialog.h"
#include "pdfsheetlinksdialog.h"
#include "pdfsheetlinks.h"
#include "pdfsheetnamesdialog.h"
#include "pdfsheetstitchdialog.h"
#include "pdfsheetstitchpickdialog.h"
#include "pdfrenderer.h"
#include "pdfsheetstitch.h"
#include "pdfpagetransform.h"
#include "pdfeditortabwindow.h"
#include "pdfeditormainwindow.h"
#include "pdfmarkupslist.h"
#include "pdfcompiler.h"
#include "pdfredact.h"
#include "pdfocrpagepreparer.h"
#include "pdfpagestamper.h"
#include "pdfcreatebitonaldocumentdialog.h"
#include "pdfocrdocumentdialog.h"
#include "pdfscanpreparationdialog.h"
#include "pdfocrlanguagesdialog.h"
#include "pdfocrbatchdialog.h"
#include "pdfbatchprocessingdialog.h"
#include "pdfcreatedocumentdialog.h"
#include "pdfflattendialog.h"
#include "pdfocrmakesearchable.h"

#ifdef PDF4QT_OCR_TESSERACT
#include "pdftesseractocrengine.h"
#endif
#include "pdfviewersettingsdialog.h"
#include "pdfaboutdialog.h"
#include "pdfrenderingerrorswidget.h"
#include "pdfpagegeometrydialog.h"
#include "pdfsendmail.h"
#include "pdfrecentfilemanager.h"
#include "pdflastviewkeeper.h"
#include "pdftexttospeech.h"
#include "pdfencryptionsettingsdialog.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgetformmanager.h"
#include "pdfactioncombobox.h"
#include "pdffullscreenwidget.h"
#include "pdfpagegeometry.h"
#include "pdfdocxexporter.h"
#include "pdfofficeexporter.h"
#include "pdfoperationcontrol.h"
#include "pdfvectorsnapshot.h"

#include <QSet>
#include <QMenu>
#include <QPrinter>
#include <QPrintDialog>
#include <QMessageBox>
#include <QFileInfo>
#include <QDesktopServices>
#include <QApplication>
#include <QFileDialog>
#include <QPainter>
#include <QtConcurrent/QtConcurrent>
#include <QInputDialog>
#include <QMainWindow>
#include <QToolBar>
#include <QXmlStreamWriter>
#include <QMenuBar>
#include <QStatusBar>
#include <QLocale>
#include <QDir>
#include <QRegularExpression>
#include <QUrl>
#include <QPushButton>
#include <QStandardPaths>
#include <QComboBox>
#include <QProgressDialog>
#include <QEventLoop>
#include <QTimer>
#include <QClipboard>
#include <QFile>
#include <QMimeData>

#include <algorithm>
#include <atomic>
#include <set>
#include <numeric>

#include "pdflongoperation.h"

#include "pdfdbgheap.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include "config.h"

#if defined(PDF4QT_USE_PRAGMA_LIB)
#pragma comment(lib, "Shell32")
#endif

namespace pdfviewer
{

PDFActionManager::PDFActionManager(QObject* parent) :
    BaseClass(parent),
    m_actions(),
    m_actionGroups()
{

}

QToolButton* PDFActionManager::createToolButtonForActionGroup(ActionGroup group, QWidget* parent) const
{
    QActionGroup* actionGroup = getActionGroup(group);

    if (!actionGroup)
    {
        return nullptr;
    }

    QToolButton* toolButton = new QToolButton(parent);
    toolButton->setPopupMode(QToolButton::MenuButtonPopup);
    toolButton->setMenu(new QMenu(toolButton));
    QList<QAction*> actions = actionGroup->actions();
    auto onInsertStickyNotesActionTriggered = [toolButton](QAction* action)
    {
        if (action)
        {
            toolButton->setDefaultAction(action);
        }
    };
    connect(actionGroup, &QActionGroup::triggered, toolButton, onInsertStickyNotesActionTriggered);
    for (QAction* action : actions)
    {
        toolButton->menu()->addAction(action);
    }
    toolButton->setDefaultAction(actions.front());

    return toolButton;
}

void PDFActionManager::setShortcut(Action type, QKeySequence sequence)
{
    if (QAction* action = getAction(type))
    {
        action->setShortcut(sequence);
    }
}

void PDFActionManager::setUserData(Action type, QVariant userData)
{
    if (QAction* action = getAction(type))
    {
        action->setData(userData);
    }
}

void PDFActionManager::setEnabled(Action type, bool enabled)
{
    if (QAction* action = getAction(type))
    {
        action->setEnabled(enabled);
    }
}

void PDFActionManager::setChecked(PDFActionManager::Action type, bool checked)
{
    if (QAction* action = getAction(type))
    {
        action->setChecked(checked);
    }
}

std::vector<QAction*> PDFActionManager::getRenderingOptionActions() const
{
    return getActionList({
         RenderOptionAntialiasing,
         RenderOptionTextAntialiasing,
         RenderOptionSmoothPictures,
         RenderOptionIgnoreOptionalContentSettings,
         RenderOptionDisplayRenderTimes,
         RenderOptionDisplayAnnotations,
         RenderOptionInvertColors,
         RenderOptionGrayscale,
         RenderOptionBitonal,
         RenderOptionHighContrast,
         RenderOptionCustomColors,
         RenderOptionShowTextBlocks,
         RenderOptionShowTextLines});
}

std::vector<QAction*> PDFActionManager::getActions() const
{
    std::vector<QAction*> result;
    result.reserve(LastAction + m_additionalActions.size());

    for (int i = 0; i < LastAction; ++i)
    {
        if (QAction* action = getAction(Action(i)))
        {
            result.push_back(action);
        }
    }

    result.insert(result.cend(), m_additionalActions.cbegin(), m_additionalActions.cend());
    return result;
}

void PDFActionManager::addAdditionalAction(QAction* action)
{
    m_additionalActions.push_back(action);
}

void PDFActionManager::recordDefaultShortcuts()
{
    for (QAction* action : getActions())
    {
        if (action && !action->property("pdf4qtDefaultShortcuts").isValid())
        {
            action->setProperty("pdf4qtDefaultShortcuts", QKeySequence::listToString(action->shortcuts(), QKeySequence::PortableText));
        }
    }
}

QList<QKeySequence> PDFActionManager::getDefaultShortcuts(const QAction* action)
{
    if (!action)
    {
        return { };
    }

    const QVariant defaultShortcuts = action->property("pdf4qtDefaultShortcuts");
    if (!defaultShortcuts.isValid())
    {
        return action->shortcuts();
    }

    return parseShortcuts(defaultShortcuts.toString());
}

QString PDFActionManager::getShortcutScope(const QAction* action)
{
    return action ? action->property("pdf4qtShortcutScope").toString() : QString();
}

QList<QKeySequence> PDFActionManager::parseShortcuts(const QString& text)
{
    QList<QKeySequence> shortcuts = QKeySequence::listFromString(text, QKeySequence::PortableText);
    shortcuts.removeIf([](const QKeySequence& sequence) { return sequence.isEmpty(); });
    return shortcuts;
}

void PDFActionManager::readShortcuts(QSettings& settings, const std::vector<QAction*>& actions)
{
    std::vector<QAction*> newActions;
    std::set<std::pair<QString, QKeySequence>> storedShortcuts;
    std::vector<std::pair<QAction*, QList<QKeySequence>>> incompleteActions;

    // Older versions stored only the first shortcut of a command
    const bool areAllShortcutsStored = settings.value(ALL_SHORTCUTS_STORED_KEY, false).toBool();

    settings.beginGroup("Actions");
    for (QAction* action : actions)
    {
        const QString name = action ? action->objectName() : QString();
        if (name.isEmpty())
        {
            continue;
        }

        if (settings.contains(name))
        {
            // All shortcuts of the action are stored, separated by "; " (one shortcut in older versions)
            const QList<QKeySequence> defaultShortcuts = getDefaultShortcuts(action);
            action->setShortcuts(parseShortcuts(settings.value(name).toString()));

            if (!areAllShortcutsStored && defaultShortcuts.size() > 1 && action->shortcuts().size() == 1 && action->shortcut() == defaultShortcuts.front())
            {
                incompleteActions.emplace_back(action, defaultShortcuts);
            }

            for (const QKeySequence& sequence : action->shortcuts())
            {
                storedShortcuts.emplace(getShortcutScope(action), sequence);
            }
        }
        else
        {
            newActions.push_back(action);
        }
    }
    settings.endGroup();

    for (const auto& [action, defaultShortcuts] : incompleteActions)
    {
        // The other default shortcuts are returned (Ctrl+= of Zoom In), unless the user has given them to another command
        const QString scope = getShortcutScope(action);
        QList<QKeySequence> shortcuts = action->shortcuts();
        for (const QKeySequence& sequence : defaultShortcuts)
        {
            if (!shortcuts.contains(sequence) && storedShortcuts.count(std::make_pair(scope, sequence)) == 0)
            {
                shortcuts.push_back(sequence);
            }
        }
        action->setShortcuts(shortcuts);
    }

    for (QAction* action : newActions)
    {
        const QString scope = getShortcutScope(action);
        QList<QKeySequence> shortcuts = action->shortcuts();
        if (shortcuts.removeIf([&](const QKeySequence& sequence) { return storedShortcuts.count(std::make_pair(scope, sequence)) > 0; }) > 0)
        {
            action->setShortcuts(shortcuts);
        }
    }
}

void PDFActionManager::writeShortcuts(QSettings& settings, const std::vector<QAction*>& actions)
{
    settings.beginGroup("Actions");
    for (QAction* action : actions)
    {
        const QString name = action ? action->objectName() : QString();
        if (!name.isEmpty())
        {
            settings.setValue(name, QKeySequence::listToString(action->shortcuts(), QKeySequence::PortableText));
        }
    }
    settings.endGroup();
    settings.setValue(ALL_SHORTCUTS_STORED_KEY, true);
}

void PDFActionManager::initActions(QSize iconSize, bool initializeStampActions)
{
    setShortcut(Open, QKeySequence::Open);
#ifdef Q_OS_WIN
    setShortcut(Close, QKeyCombination(Qt::CTRL, Qt::Key_W));
    setShortcut(Quit, QKeyCombination(Qt::CTRL, Qt::Key_F4));
#else
    setShortcut(Close, QKeySequence::Close);
    setShortcut(Quit, QKeySequence::Quit);
#endif
    setShortcut(ZoomIn, QKeySequence::ZoomIn);
    setShortcut(ZoomOut, QKeySequence::ZoomOut);
    setShortcut(Find, QKeySequence::Find);
    // F3 switches the object snap as in the CAD programs (Enter and Shift + Enter
    // of the Find box go to the next and to the previous result too)
    setShortcut(FindPrevious, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F3));
    setShortcut(FindNext, QKeySequence(Qt::CTRL | Qt::Key_F3));
    setShortcut(SelectTextAll, QKeySequence::SelectAll);
    setShortcut(DeselectText, QKeySequence::Deselect);
    setShortcut(CopyText, QKeySequence::Copy);
    setShortcut(RotateRight, QKeySequence("Ctrl+Shift++"));
    setShortcut(RotateLeft, QKeySequence("Ctrl+Shift+-"));
    setShortcut(Print, QKeySequence::Print);
    setShortcut(Undo, QKeySequence::Undo);
    setShortcut(Redo, QKeySequence::Redo);
    setShortcut(Save, QKeySequence::Save);
    setShortcut(SaveAs, QKeySequence::SaveAs);
    setShortcut(GoToDocumentStart, QKeySequence::MoveToStartOfDocument);
    setShortcut(GoToDocumentEnd, QKeySequence::MoveToEndOfDocument);
    setShortcut(GoToNextPage, QKeySequence::MoveToNextPage);
    setShortcut(GoToPreviousPage, QKeySequence::MoveToPreviousPage);
    setShortcut(GoToNextLine, QKeySequence::MoveToNextLine);
    setShortcut(GoToPreviousLine, QKeySequence::MoveToPreviousLine);
    setShortcut(BookmarkPage, QKeySequence("Ctrl+M"));
    setShortcut(BookmarkGoToNext, QKeySequence("Ctrl+."));
    setShortcut(BookmarkGoToPrevious, QKeySequence("Ctrl+,"));
    setShortcut(FullscreenMode, QKeySequence("Ctrl+L"));
    setShortcut(PageGeometry, QKeySequence("Ctrl+Shift+R"));
    setShortcut(ToolZoomBox, QKeySequence(Qt::Key_Z));
    setShortcut(PreviousView, QKeySequence(Qt::ALT | Qt::Key_Left));
    setShortcut(NextView, QKeySequence(Qt::ALT | Qt::Key_Right));
    setShortcut(GoToSheet, QKeySequence(Qt::CTRL | Qt::Key_G));

    if (hasActions({ CreateStickyNoteComment, CreateStickyNoteHelp, CreateStickyNoteInsert, CreateStickyNoteKey, CreateStickyNoteNewParagraph, CreateStickyNoteNote, CreateStickyNoteParagraph }))
    {
        m_actionGroups[CreateStickyNoteGroup] = new QActionGroup(this);
        m_actionGroups[CreateStickyNoteGroup]->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
        m_actionGroups[CreateStickyNoteGroup]->addAction(getAction(CreateStickyNoteComment));
        m_actionGroups[CreateStickyNoteGroup]->addAction(getAction(CreateStickyNoteHelp));
        m_actionGroups[CreateStickyNoteGroup]->addAction(getAction(CreateStickyNoteInsert));
        m_actionGroups[CreateStickyNoteGroup]->addAction(getAction(CreateStickyNoteKey));
        m_actionGroups[CreateStickyNoteGroup]->addAction(getAction(CreateStickyNoteNewParagraph));
        m_actionGroups[CreateStickyNoteGroup]->addAction(getAction(CreateStickyNoteNote));
        m_actionGroups[CreateStickyNoteGroup]->addAction(getAction(CreateStickyNoteParagraph));

        getAction(CreateStickyNoteComment)->setData(int(pdf::TextAnnotationIcon::Comment));
        getAction(CreateStickyNoteHelp)->setData(int(pdf::TextAnnotationIcon::Help));
        getAction(CreateStickyNoteInsert)->setData(int(pdf::TextAnnotationIcon::Insert));
        getAction(CreateStickyNoteKey)->setData(int(pdf::TextAnnotationIcon::Key));
        getAction(CreateStickyNoteNewParagraph)->setData(int(pdf::TextAnnotationIcon::NewParagraph));
        getAction(CreateStickyNoteNote)->setData(int(pdf::TextAnnotationIcon::Note));
        getAction(CreateStickyNoteParagraph)->setData(int(pdf::TextAnnotationIcon::Paragraph));

        getAction(CreateStickyNoteComment)->setIcon(pdf::PDFTextAnnotation::createIcon("Comment", iconSize));
        getAction(CreateStickyNoteHelp)->setIcon(pdf::PDFTextAnnotation::createIcon("Help", iconSize));
        getAction(CreateStickyNoteInsert)->setIcon(pdf::PDFTextAnnotation::createIcon("Insert", iconSize));
        getAction(CreateStickyNoteKey)->setIcon(pdf::PDFTextAnnotation::createIcon("Key", iconSize));
        getAction(CreateStickyNoteNewParagraph)->setIcon(pdf::PDFTextAnnotation::createIcon("NewParagraph", iconSize));
        getAction(CreateStickyNoteNote)->setIcon(pdf::PDFTextAnnotation::createIcon("Note", iconSize));
        getAction(CreateStickyNoteParagraph)->setIcon(pdf::PDFTextAnnotation::createIcon("Paragraph", iconSize));
    }

    if (hasActions({ CreateTextHighlight, CreateTextUnderline, CreateTextStrikeout, CreateTextSquiggly }))
    {
        m_actionGroups[CreateTextHighlightGroup] = new QActionGroup(this);
        m_actionGroups[CreateTextHighlightGroup]->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
        m_actionGroups[CreateTextHighlightGroup]->addAction(getAction(CreateTextHighlight));
        m_actionGroups[CreateTextHighlightGroup]->addAction(getAction(CreateTextUnderline));
        m_actionGroups[CreateTextHighlightGroup]->addAction(getAction(CreateTextStrikeout));
        m_actionGroups[CreateTextHighlightGroup]->addAction(getAction(CreateTextSquiggly));

        getAction(CreateTextHighlight)->setData(int(pdf::AnnotationType::Highlight));
        getAction(CreateTextUnderline)->setData(int(pdf::AnnotationType::Underline));
        getAction(CreateTextStrikeout)->setData(int(pdf::AnnotationType::StrikeOut));
        getAction(CreateTextSquiggly)->setData(int(pdf::AnnotationType::Squiggly));
    }

    if (hasActions({ CreateHyperlinkToThisPDFFit, CreateHyperlinkToThisPDFFitH, CreateHyperlinkToThisPDFFitV, CreateHyperlinkToThisPDFFitR,
                     CreateHyperlinkToThisPDFFitB, CreateHyperlinkToThisPDFFitBH, CreateHyperlinkToThisPDFFitBV, CreateHyperlinkToThisPDFXYZ,
                     CreateHyperlinkToThisPDFXYZInheritZoom }))
    {
        m_actionGroups[CreateInDocumentHyperlinkGroup] = new QActionGroup(this);
        m_actionGroups[CreateInDocumentHyperlinkGroup]->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
        m_actionGroups[CreateInDocumentHyperlinkGroup]->addAction(getAction(CreateHyperlinkToThisPDFFit));
        m_actionGroups[CreateInDocumentHyperlinkGroup]->addAction(getAction(CreateHyperlinkToThisPDFFitH));
        m_actionGroups[CreateInDocumentHyperlinkGroup]->addAction(getAction(CreateHyperlinkToThisPDFFitV));
        m_actionGroups[CreateInDocumentHyperlinkGroup]->addAction(getAction(CreateHyperlinkToThisPDFFitR));
        m_actionGroups[CreateInDocumentHyperlinkGroup]->addAction(getAction(CreateHyperlinkToThisPDFFitB));
        m_actionGroups[CreateInDocumentHyperlinkGroup]->addAction(getAction(CreateHyperlinkToThisPDFFitBH));
        m_actionGroups[CreateInDocumentHyperlinkGroup]->addAction(getAction(CreateHyperlinkToThisPDFFitBV));
        m_actionGroups[CreateInDocumentHyperlinkGroup]->addAction(getAction(CreateHyperlinkToThisPDFXYZ));
        m_actionGroups[CreateInDocumentHyperlinkGroup]->addAction(getAction(CreateHyperlinkToThisPDFXYZInheritZoom));

        getAction(CreateHyperlinkToThisPDFFit)->setData(int(pdf::DestinationType::Fit));
        getAction(CreateHyperlinkToThisPDFFitH)->setData(int(pdf::DestinationType::FitH));
        getAction(CreateHyperlinkToThisPDFFitV)->setData(int(pdf::DestinationType::FitV));
        getAction(CreateHyperlinkToThisPDFFitR)->setData(int(pdf::DestinationType::FitR));
        getAction(CreateHyperlinkToThisPDFFitB)->setData(int(pdf::DestinationType::FitB));
        getAction(CreateHyperlinkToThisPDFFitBH)->setData(int(pdf::DestinationType::FitBH));
        getAction(CreateHyperlinkToThisPDFFitBV)->setData(int(pdf::DestinationType::FitBV));
        getAction(CreateHyperlinkToThisPDFXYZ)->setData(int(pdf::DestinationType::XYZ));
        getAction(CreateHyperlinkToThisPDFXYZInheritZoom)->setData(int(pdf::DestinationType::XYZ));
        getAction(CreateHyperlinkToThisPDFXYZInheritZoom)->setProperty("inheritZoom", true);
    }

    setUserData(RenderOptionAntialiasing, pdf::PDFRenderer::Antialiasing);
    setUserData(RenderOptionTextAntialiasing, pdf::PDFRenderer::TextAntialiasing);
    setUserData(RenderOptionSmoothPictures, pdf::PDFRenderer::SmoothImages);
    setUserData(RenderOptionIgnoreOptionalContentSettings, pdf::PDFRenderer::IgnoreOptionalContent);
    setUserData(RenderOptionDisplayRenderTimes, pdf::PDFRenderer::DisplayTimes);
    setUserData(RenderOptionDisplayAnnotations, pdf::PDFRenderer::DisplayAnnotations);
    setUserData(RenderOptionInvertColors, pdf::PDFRenderer::ColorAdjust_Invert);
    setUserData(RenderOptionGrayscale, pdf::PDFRenderer::ColorAdjust_Grayscale);
    setUserData(RenderOptionBitonal, pdf::PDFRenderer::ColorAdjust_Bitonal);
    setUserData(RenderOptionHighContrast, pdf::PDFRenderer::ColorAdjust_HighContrast);
    setUserData(RenderOptionCustomColors, pdf::PDFRenderer::ColorAdjust_CustomColors);
    setUserData(RenderOptionShowTextBlocks, pdf::PDFRenderer::DebugTextBlocks);
    setUserData(RenderOptionShowTextLines, pdf::PDFRenderer::DebugTextLines);

    if (initializeStampActions)
    {
        m_actionGroups[CreateStampGroup] = new QActionGroup(this);
        m_actionGroups[CreateStampGroup]->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);

        auto createCreateStampAction = [this](Action actionType, pdf::Stamp stamp)
        {
            QString text = pdf::PDFStampAnnotation::getText(stamp, true);
            QAction* action = new QAction(text, this);
            action->setObjectName(QString("actionCreateStamp_%1").arg(int(stamp)));
            action->setData(int(stamp));
            action->setCheckable(true);
            m_actions[actionType] = action;
            m_actionGroups[CreateStampGroup]->addAction(action);
        };

        createCreateStampAction(CreateStampApproved, pdf::Stamp::Approved);
        createCreateStampAction(CreateStampAsIs, pdf::Stamp::AsIs);
        createCreateStampAction(CreateStampConfidential, pdf::Stamp::Confidential);
        createCreateStampAction(CreateStampDepartmental, pdf::Stamp::Departmental);
        createCreateStampAction(CreateStampDraft, pdf::Stamp::Draft);
        createCreateStampAction(CreateStampExperimental, pdf::Stamp::Experimental);
        createCreateStampAction(CreateStampExpired, pdf::Stamp::Expired);
        createCreateStampAction(CreateStampFinal, pdf::Stamp::Final);
        createCreateStampAction(CreateStampForComment, pdf::Stamp::ForComment);
        createCreateStampAction(CreateStampForPublicRelease, pdf::Stamp::ForPublicRelease);
        createCreateStampAction(CreateStampNotApproved, pdf::Stamp::NotApproved);
        createCreateStampAction(CreateStampNotForPublicRelease, pdf::Stamp::NotForPublicRelease);
        createCreateStampAction(CreateStampSold, pdf::Stamp::Sold);
        createCreateStampAction(CreateStampTopSecret, pdf::Stamp::TopSecret);
    }

    m_iconSize = iconSize;
}

void PDFActionManager::styleActions()
{
    if (pdf::PDFWidgetUtils::isDarkTheme())
    {
        qreal devicePixelRatio = qGuiApp->devicePixelRatio();

        // Convert icons to dark theme icons
        pdf::PDFWidgetUtils::convertActionsForDarkTheme(m_actions, m_iconSize, devicePixelRatio);
        pdf::PDFWidgetUtils::convertActionsForDarkTheme(m_additionalActions, m_iconSize, devicePixelRatio);
    }
}

bool PDFActionManager::hasActions(const std::initializer_list<Action>& actionTypes) const
{
    for (Action actionType : actionTypes)
    {
        if (!getAction(actionType))
        {
            return false;
        }
    }

    return true;
}

std::vector<QAction*> PDFActionManager::getActionList(const std::initializer_list<PDFActionManager::Action>& actionTypes) const
{
    std::vector<QAction*> result;
    result.reserve(actionTypes.size());

    for (const Action actionType : actionTypes)
    {
        if (QAction* action = getAction(actionType))
        {
            result.push_back(action);
        }
    }

    return result;
}

QList<PDFProgramController*> PDFProgramController::s_controllers;

PDFProgramController::PDFProgramController(QObject* parent) :
    BaseClass(parent),
    m_actionManager(nullptr),
    m_mainWindow(nullptr),
    m_mainWindowInterface(nullptr),
    m_pdfWidget(nullptr),
    m_settings(new PDFViewerSettings(this)),
    m_undoRedoManager(nullptr),
    m_recentFileManager(new PDFRecentFileManager(this)),
    m_optionalContentActivity(nullptr),
    m_textToSpeech(nullptr),
    m_isDocumentSetInProgress(false),
    m_futureWatcher(nullptr),
    m_CMSManager(new pdf::PDFCMSManager(this)),
    m_toolManager(nullptr),
    m_annotationManager(nullptr),
    m_formManager(nullptr),
    m_bookmarkManager(nullptr),
    m_actionComboBox(nullptr),
    m_isBusy(false),
    m_isFactorySettingsBeingRestored(false),
    m_progress(nullptr),
    m_loadAllPlugins(false),
    m_isFullscreenMode(false),
    m_fullscreenWidget(nullptr)
{
    connect(&m_fileWatcher, &QFileSystemWatcher::fileChanged, this, &PDFProgramController::onFileChanged);

    m_fileCheckTimer.setSingleShot(true);
    m_fileCheckTimer.setInterval(FILE_CHECK_INTERVAL);
    connect(&m_fileCheckTimer, &QTimer::timeout, this, [this]()
    {
        const QString fileName = m_fileInfo.absoluteFilePath;
        onFileChanged(fileName);
    });
}

PDFProgramController::~PDFProgramController()
{
    s_controllers.removeAll(this);

    // A running recognition is stopped, before the widgets of the main window are destroyed
    delete m_makeSearchable;
    m_makeSearchable = nullptr;

    // Own instances of the plugins are destroyed while the widget exists
    for (pdf::PDFPlugin* plugin : m_ownPlugins)
    {
        delete plugin;
    }
    m_ownPlugins.clear();
    m_loadedPlugins.clear();

    // The reading thread uses this object. It can wait for the answer of the question for
    // the password, which nobody gives now, so the question is removed from the queue.
    while (m_future.isRunning())
    {
        QCoreApplication::removePostedEvents(this, QEvent::MetaCall);
        QThread::msleep(5);
    }
    if (m_futureWatcher)
    {
        QApplication::restoreOverrideCursor();
        delete m_futureWatcher;
        m_futureWatcher = nullptr;
    }

    // Application is closed normally, recovery copy is not needed
    removeRecoveryCopy(m_fileInfo.originalFileName);

    delete m_formManager;
    m_formManager = nullptr;

    delete m_annotationManager;
    m_annotationManager = nullptr;

    delete m_bookmarkManager;
    m_bookmarkManager = nullptr;
}

void PDFProgramController::initializeAnnotationManager()
{
    m_annotationManager = new pdf::PDFWidgetAnnotationManager(m_pdfWidget->getDrawWidgetProxy(), this);
    connect(m_annotationManager, &pdf::PDFWidgetAnnotationManager::actionTriggered, this, &PDFProgramController::onActionTriggered);
    connect(m_annotationManager, &pdf::PDFWidgetAnnotationManager::documentModified, this, &PDFProgramController::onDocumentModified);
    m_pdfWidget->setAnnotationManager(m_annotationManager);
}

void PDFProgramController::initializeFormManager()
{
    m_formManager = new pdf::PDFWidgetFormManager(m_pdfWidget->getDrawWidgetProxy(), this);
    m_formManager->setAnnotationManager(m_annotationManager);
    m_formManager->setAppearanceFlags(m_settings->getSettings().m_formAppearanceFlags);
    m_formManager->setAutocompleteEnabled(m_settings->getSettings().m_formAutocompleteEnabled);
    m_annotationManager->setFormManager(m_formManager);
    m_pdfWidget->setFormManager(m_formManager);
    connect(m_formManager, &pdf::PDFFormManager::actionTriggered, this, &PDFProgramController::onActionTriggered);
    connect(m_formManager, &pdf::PDFFormManager::documentModified, this, &PDFProgramController::onDocumentModified);
}

void PDFProgramController::initializeBookmarkManager()
{
    m_bookmarkManager = new PDFBookmarkManager(this);
    connect(m_bookmarkManager, &PDFBookmarkManager::bookmarkActivated, this, &PDFProgramController::onBookmarkActivated);
    updateBookmarkSettings();
}

void PDFProgramController::initialize(Features features,
                                      QMainWindow* mainWindow,
                                      IMainWindow* mainWindowInterface,
                                      PDFActionManager* actionManager,
                                      pdf::PDFProgress* progress)
{
    Q_ASSERT(!m_actionManager);
    m_actionManager = actionManager;
    m_progress = progress;
    m_mainWindow = mainWindow;
    m_mainWindowInterface = mainWindowInterface;

    if (QAction* action = m_actionManager->getAction(PDFActionManager::GoToDocumentStart))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionGoToDocumentStartTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::GoToDocumentEnd))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionGoToDocumentEndTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::GoToNextPage))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionGoToNextPageTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::GoToPreviousPage))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionGoToPreviousPageTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::GoToNextLine))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionGoToNextLineTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::GoToPreviousLine))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionGoToPreviousLineTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::ZoomIn))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionZoomIn);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::ZoomOut))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionZoomOut);
    }
    for (QAction* action : m_actionManager->getRenderingOptionActions())
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionRenderingOptionTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::Print))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::performPrint);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::Save))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::performSave);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::SaveAs))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::performSaveAs);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::SaveFlattenedCopy))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::performSaveFlattenedCopy);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::RotateLeft))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionRotateLeftTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::RotateRight))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionRotateRightTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::Properties))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionPropertiesTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::About))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionAboutTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::SendByMail))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionSendByEMailTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::RenderToImages))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionRenderToImagesTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::ExportToWord))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionExportToWordTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::ExportToExcel))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionExportToExcelTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::ExportToPowerPoint))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionExportToPowerPointTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::CompareDocuments))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionCompareDocumentsTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::ReplaceSheets))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionReplaceSheetsTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::RevisionChanges))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionRevisionChangesTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::Optimize))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionOptimizeTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::OptimizeImages))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionOptimizeImagesTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::Sanitize))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionSanitizeTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::RemoveExternalLinks))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionRemoveExternalLinksTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::SheetLinks))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionSheetLinksTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::RemoveSheetLinks))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionRemoveSheetLinksTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::NameSheets))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionNameSheetsTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::StitchSheets))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionStitchSheetsTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::FlipPageHorizontally))
    {
        connect(action, &QAction::triggered, this, [this]() { onActionFlipPageTriggered(true); });
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::FlipPageVertically))
    {
        connect(action, &QAction::triggered, this, [this]() { onActionFlipPageTriggered(false); });
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::WriteBackToSheets))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionWriteBackToSheetsTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::HeaderFooter))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionHeaderFooterTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::BatesNumbering))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionBatesNumberingTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::Watermark))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionWatermarkTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::RemoveStamps))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionRemoveStampsTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::PageGeometry))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionPageGeometryTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::CreateBitonalDocument))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionCreateBitonalDocumentTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::RecognizeText))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionRecognizeTextTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::ManageOCRLanguages))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionManageOCRLanguagesTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::PrepareScannedPages))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionPrepareScannedPagesTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::BatchRecognizeText))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionBatchRecognizeTextTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::BatchProcessing))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionBatchProcessingTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::CreateDocument))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionCreateDocumentTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::CreateDocumentFromSnapshot))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionCreateDocumentFromSnapshotTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::MakeSearchable))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionMakeSearchableTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::Encryption))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionEncryptionTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::FitPage))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionFitPageTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::FitWidth))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionFitWidthTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::FitHeight))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionFitHeightTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::ShowRenderingErrors))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionRenderingErrorsTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::PageLayoutSinglePage))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionPageLayoutSinglePageTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::PageLayoutContinuous))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionPageLayoutContinuousTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::PageLayoutTwoPages))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionPageLayoutTwoPagesTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::PageLayoutTwoColumns))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionPageLayoutTwoColumnsTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::FullscreenMode))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionFullscreenModeTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::PageLayoutFirstPageOnRightSide))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionFirstPageOnRightSideTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::Find))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionFindTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::Options))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionOptionsTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::ResetToFactorySettings))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::resetSettings);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::ClearRecentFileHistory))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::clearRecentFileHistory);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::CertificateManager))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionCertificateManagerTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::Open))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionOpenTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::Close))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionCloseTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::GetSource))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionGetSource);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::BecomeSponsor))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionBecomeSponsor);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::AutomaticDocumentRefresh))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionAutomaticDocumentRefresh);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::BookmarkPage))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionBookmarkPage);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::BookmarkGoToNext))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionBookmarkGoToNext);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::BookmarkGoToPrevious))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionBookmarkGoToPrevious);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::BookmarkExport))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionBookmarkExport);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::BookmarkImport))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionBookmarkImport);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::BookmarkGenerateAutomatically))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionBookmarkGenerateAutomatically);
    }

    if (m_recentFileManager)
    {
        connect(m_recentFileManager, &PDFRecentFileManager::fileOpenRequest, this, &PDFProgramController::requestOpenDocument);

        for (QAction* action : m_recentFileManager->getActions())
        {
            m_actionManager->addAdditionalAction(action);
        }
    }

    readSettings(Settings(GeneralSettings | PluginsSettings | RecentFileSettings | CertificateSettings));

    m_pdfWidget = new pdf::PDFWidget(m_CMSManager, m_settings->getRendererEngine(), m_mainWindow);
    m_pdfWidget->setObjectName("pdfWidget");
    m_pdfWidget->updateCacheLimits(qsizetype(m_settings->getCompiledPageCacheLimit() * 1024LL), m_settings->getThumbnailsCacheLimit(), m_settings->getFontCacheLimit(), m_settings->getInstancedFontCacheLimit());
    m_pdfWidget->getDrawWidgetProxy()->setProgress(m_progress);

    connect(this, &PDFProgramController::queryPasswordRequest, this, &PDFProgramController::onQueryPasswordRequest, Qt::BlockingQueuedConnection);
    connect(m_pdfWidget->getDrawWidgetProxy(), &pdf::PDFDrawWidgetProxy::drawSpaceChanged, this, &PDFProgramController::onDrawSpaceChanged);
    connect(m_pdfWidget, &pdf::PDFWidget::sceneActivityChanged, this, &PDFProgramController::updateUndoRedoActions);
    connect(m_pdfWidget->getDrawWidgetProxy(), &pdf::PDFDrawWidgetProxy::pageLayoutChanged, this, &PDFProgramController::onPageLayoutChanged);
    connect(m_pdfWidget, &pdf::PDFWidget::pageRenderingErrorsChanged, this, &PDFProgramController::onPageRenderingErrorsChanged, Qt::QueuedConnection);
    connect(m_settings, &PDFViewerSettings::settingsChanged, this, &PDFProgramController::onViewerSettingsChanged);
    connect(m_CMSManager, &pdf::PDFCMSManager::colorManagementSystemChanged, this, &PDFProgramController::onColorManagementSystemChanged);

    if (features.testFlag(TextToSpeech))
    {
        m_textToSpeech = new PDFTextToSpeech(this);
        m_textToSpeech->setProxy(m_pdfWidget->getDrawWidgetProxy());
        m_textToSpeech->setSettings(m_settings);
    }

    initializeAnnotationManager();
    initializeBookmarkManager();

    if (features.testFlag(Forms))
    {
        initializeFormManager();
    }

    if (features.testFlag(Tools))
    {
        initializeToolManager();
    }

    if (features.testFlag(UndoRedo))
    {
        // Connect undo/redo manager
    #ifdef PDF4QT_OCR_TESSERACT
    // OCR engines are registered by a stable identifier (the registration is idempotent)
    pdf::PDFTesseractOCREngineFactory::registerEngine();
#endif

    m_undoRedoManager = new PDFUndoRedoManager(this);
        connect(m_undoRedoManager, &PDFUndoRedoManager::undoRedoStateChanged, this, &PDFProgramController::updateUndoRedoActions);
        connect(m_undoRedoManager, &PDFUndoRedoManager::documentChangeRequest, this, &PDFProgramController::onDocumentUndoRedo);
        connect(m_actionManager->getAction(PDFActionManager::Undo), &QAction::triggered, m_undoRedoManager, &PDFUndoRedoManager::doUndo);
        connect(m_actionManager->getAction(PDFActionManager::Redo), &QAction::triggered, m_undoRedoManager, &PDFUndoRedoManager::doRedo);
        updateUndoRedoSettings();
    }

    if (features.testFlag(Plugins))
    {
        loadPlugins();
    }
}

void PDFProgramController::initActionComboBox(PDFActionComboBox* comboBox)
{
    m_actionComboBox = comboBox;

    if (m_actionComboBox)
    {
        bool updatesEnabled = m_actionComboBox->updatesEnabled();
        m_actionComboBox->setUpdatesEnabled(false);

        for (QAction* action : m_actionManager->getActions())
        {
            m_actionComboBox->addQuickFindAction(action);
        }

        m_actionComboBox->setUpdatesEnabled(updatesEnabled);
        updateActionComboBoxHint();
    }
}

void PDFProgramController::updateActionComboBoxHint()
{
    if (m_actionComboBox)
    {
        // Most of the commands can't be used only because there is no document
        m_actionComboBox->setUnavailableHint(m_pdfDocument ? QString() : tr("open a document first"));
    }
}

void PDFProgramController::finishInitialization()
{
    readSettings(Settings(WindowSettings | ActionSettings));

    // Recovery copies of documents with unsaved changes are written periodically
    m_recoveryTimer = new QTimer(this);
    m_recoveryTimer->setInterval(30 * 1000);
    connect(m_recoveryTimer, &QTimer::timeout, this, &PDFProgramController::onRecoveryTimerTimeout);
    m_recoveryTimer->start();
    QTimer::singleShot(0, this, &PDFProgramController::offerRecoveryOfPreviousSession);

    if (m_textToSpeech)
    {
        m_textToSpeech->setSettings(m_settings);
    }

    updatePageLayoutActions();
    m_mainWindowInterface->updateUI(true);
    onViewerSettingsChanged();
    updateActionsAvailability();

    // From now on, the settings changed in the other windows are used also in this one
    s_controllers.push_back(this);
}

void PDFProgramController::performPrint()
{
    commitPendingChanges();

    // Are we allowed to print in high resolution? If yes, then print in high resolution,
    // otherwise print in low resolution. If this action is triggered, then print operation
    // should be allowed (at least print in low resolution).
    const pdf::PDFObjectStorage& storage = m_pdfDocument->getStorage();
    const pdf::PDFSecurityHandler* securityHandler = storage.getSecurityHandler();
    QPrinter::PrinterMode printerMode = QPrinter::HighResolution;
    if (!securityHandler->isAllowed(pdf::PDFSecurityHandler::Permission::PrintHighResolution))
    {
        printerMode = QPrinter::ScreenResolution;
    }

    // Run print dialog (scale, tiles, preview)
    pdf::PDFDrawWidgetProxy* proxy = m_pdfWidget->getDrawWidgetProxy();
    const pdf::PDFInteger currentPageIndex = proxy->getMostVisiblePage(m_pdfWidget->getDrawWidget()->getWidget()->rect());

    PDFPrintDialog printDialog(m_pdfDocument.data(), currentPageIndex, proxy, printerMode, m_mainWindow);
    printDialog.setOutputFileCheck([this](const QString& fileName, bool isReplaceConfirmed, QWidget* parent) { return checkOutputFile(fileName, isReplaceConfirmed, parent); });
    if (!m_fileInfo.originalFileName.isEmpty())
    {
        const QFileInfo documentFileInfo(m_fileInfo.originalFileName);
        printDialog.setSuggestedOutputFileName(documentFileInfo.dir().filePath(tr("%1 (printed).pdf").arg(documentFileInfo.completeBaseName())));
    }
    if (printDialog.exec() != QDialog::Accepted)
    {
        return;
    }

    const std::vector<pdf::PDFPrintSheet> sheets = printDialog.getSheets();
    if (sheets.empty())
    {
        // Nothing to be printed
        return;
    }

    // Sheets are drawn on a worker thread (QPainter can paint onto a QPrinter in
    // a worker thread), the window is not frozen and printing can be cancelled.
    pdf::PDFLongOperation operation(m_mainWindow, tr("Print"), tr("Printing %n sheet(s)...", nullptr, int(sheets.size())));
    operation.setMaximum(qint64(sheets.size()));
    QPrinter* printer = printDialog.getPrinter();
    const bool tileMarks = printDialog.getPrintSettings().tileMarks;
    const pdf::PDFDocument* document = m_pdfDocument.data();
    bool isPrinted = false;
    const bool isCompleted = operation.run([&]()
    {
        isPrinted = PDFPrintRenderer::print(printer, sheets, document, proxy, tileMarks, [&operation]() { operation.step(); return !operation.isOperationCancelled(); });
    });

    if (!isCompleted)
    {
        // Sheets sent to the printer before the cancellation can't be taken back
        m_mainWindowInterface->setStatusBarMessage(tr("Printing was cancelled."), 4000);
        return;
    }

    if (!isPrinted)
    {
        // For example, the printer is offline or the output file can't be written
        QMessageBox::critical(m_mainWindow, tr("Print"), tr("The document could not be printed. Check the printer, or the output file and its folder, if printing to a file."));
    }
}

void PDFProgramController::drawPageForPrinting(QPainter* painter,
                                               const QRectF& paperRect,
                                               pdf::PDFDocument* document,
                                               pdf::PDFInteger pageIndex,
                                               const pdf::PDFDrawWidgetProxy* proxy)
{
    const pdf::PDFPage* page = document->getCatalog()->getPage(pageIndex);
    if (!page)
    {
        return;
    }

    // Page scaled to fit the paper and centered, the paper rectangle is in the device coordinates
    pdf::PDFPrintSettings settings;
    settings.scaleMode = pdf::PDFPrintSettings::ScaleMode::FitToPaper;
    settings.autoRotate = false;

    const QSizeF paperSize(paperRect.right(), paperRect.bottom());
    for (const pdf::PDFPrintSheet& sheet : pdf::PDFPrintLayout::layoutPage(pageIndex, pdf::PDFPrintLayout::getPageSize(page), paperSize, paperRect, settings))
    {
        PDFPrintRenderer::drawSheet(painter, sheet, QTransform(), document, proxy, false);
    }
}

void PDFProgramController::onActionTriggered(const pdf::PDFAction* action)
{
    performActions(action, true);
}

QUrl PDFProgramController::getSafeUrl(const QString& address)
{
    QString text = address.trimmed();
    if (text.startsWith(QLatin1String("www."), Qt::CaseInsensitive))
    {
        // Address typed without a protocol
        text.prepend(QLatin1String("https://"));
    }

    const QUrl url(text);
    const QString scheme = url.scheme().toLower();
    const bool isWebAddress = (scheme == QLatin1String("http") || scheme == QLatin1String("https")) && !url.host().isEmpty();
    const bool isMailAddress = scheme == QLatin1String("mailto");
    return url.isValid() && (isWebAddress || isMailAddress) ? url : QUrl();
}

bool PDFProgramController::askForDocumentRequest(const QString& title, const QString& question, const QString& documentText)
{
    // Control characters and characters changing the direction of the text could
    // hide the real text, a long text would hide the buttons.
    QString displayedText;
    for (const QChar character : documentText)
    {
        displayedText += character.isPrint() ? character : QChar(QChar::ReplacementCharacter);
    }
    constexpr qsizetype MAXIMAL_LENGTH = 600;
    if (displayedText.size() > MAXIMAL_LENGTH)
    {
        displayedText = displayedText.left(MAXIMAL_LENGTH) + QStringLiteral("...");
    }

    QMessageBox messageBox(QMessageBox::Question, title, question + QStringLiteral("\n\n") + displayedText, QMessageBox::Yes | QMessageBox::No, m_mainWindow);
    messageBox.setTextFormat(Qt::PlainText);
    messageBox.setDefaultButton(QMessageBox::No);
    return messageBox.exec() == QMessageBox::Yes;
}

void PDFProgramController::performURIAction(const QString& address)
{
    const QString title = tr("Open URL");
    const QUrl url = getSafeUrl(address);
    if (!url.isValid())
    {
        QMessageBox messageBox(QMessageBox::Warning, title, tr("The address in the document is not a web address or a mail address, so it was not opened."), QMessageBox::Ok, m_mainWindow);
        messageBox.setTextFormat(Qt::PlainText);
        messageBox.setDetailedText(address.left(2000));
        messageBox.exec();
        return;
    }

    const QString question = url.host().isEmpty() ? tr("Would you like to open this address?") : tr("Would you like to open this address at '%1'?").arg(url.host(QUrl::FullyEncoded));
    if (askForDocumentRequest(title, question, QString::fromUtf8(url.toEncoded())) && !QDesktopServices::openUrl(url))
    {
        QMessageBox::warning(m_mainWindow, title, tr("Opening of the address failed."));
    }
}

void PDFProgramController::performLaunchAction(const pdf::PDFActionLaunch* action)
{
    const QString title = tr("Open File");
    const pdf::PDFActionLaunch::Win& winSpecification = action->getWinSpecification();
    QString fileName = action->getFileSpecification().getPlatformFileName();
    if (fileName.isEmpty())
    {
        fileName = QString::fromLocal8Bit(winSpecification.file);
    }
    if (fileName.isEmpty())
    {
        return;
    }

    // Drive is a first part of the path in the pdf file specification
    static const QRegularExpression driveExpression(QStringLiteral("^/([A-Za-z])/"));
    fileName.replace(driveExpression, QStringLiteral("\\1:/"));
    fileName.replace(QChar('\\'), QChar('/'));

    // File name is relative to the document
    if (QFileInfo(fileName).isRelative())
    {
        fileName = QFileInfo(m_fileInfo.absoluteFilePath).dir().absoluteFilePath(fileName);
    }
    fileName = QDir::cleanPath(fileName);

    // Programs and scripts are never started by a document, only documents are opened
    if (!winSpecification.parameters.isEmpty() || !pdf::PDFMarkupAttachmentsManager::isOpenableFileName(fileName))
    {
        QMessageBox messageBox(QMessageBox::Warning, title, tr("The document wants to start a program, or to open a file of a type, which can be harmful. It was not started."), QMessageBox::Ok, m_mainWindow);
        messageBox.setTextFormat(Qt::PlainText);
        messageBox.setDetailedText((QDir::toNativeSeparators(fileName) + QChar(' ') + QString::fromLocal8Bit(winSpecification.parameters)).left(2000));
        messageBox.exec();
        return;
    }

    if (askForDocumentRequest(title, tr("Would you like to open this file in the associated application?"), QDir::toNativeSeparators(fileName)) &&
        !QDesktopServices::openUrl(QUrl::fromLocalFile(fileName)))
    {
        QMessageBox::warning(m_mainWindow, title, tr("Opening of the file failed."));
    }
}

void PDFProgramController::performActions(const pdf::PDFAction* action, bool isUserAction)
{
    Q_ASSERT(action);

    for (const pdf::PDFAction* currentAction : action->getActionList())
    {
        switch (currentAction->getType())
        {
            case pdf::ActionType::GoTo:
            {
                const pdf::PDFActionGoTo* typedAction = dynamic_cast<const pdf::PDFActionGoTo*>(currentAction);
                pdf::PDFDestination destination = typedAction->getDestination();
                if (destination.getDestinationType() == pdf::DestinationType::Named)
                {
                    const QByteArray destinationName = destination.getName();
                    if (const pdf::PDFDestination* targetDestination = m_pdfDocument->getCatalog()->getNamedDestination(destination.getName()))
                    {
                        destination = *targetDestination;
                    }
                    else
                    {
                        QMessageBox::critical(m_mainWindow, tr("Go to action"), tr("Failed to go to destination '%1'. Destination wasn't found.").arg(pdf::PDFEncoding::convertTextString(destinationName)));
                        destination = pdf::PDFDestination();
                    }
                }

                if (destination.getDestinationType() != pdf::DestinationType::Invalid)
                {
                    m_pdfWidget->getDrawWidgetProxy()->goToDestination(destination);
                }

                break;
            }

            case pdf::ActionType::Launch:
            {
                if (isUserAction && m_settings->getSettings().m_allowLaunchApplications)
                {
                    performLaunchAction(dynamic_cast<const pdf::PDFActionLaunch*>(currentAction));
                }
                break;
            }

            case pdf::ActionType::URI:
            {
                if (isUserAction && m_settings->getSettings().m_allowLaunchURI)
                {
                    const pdf::PDFActionURI* typedAction = dynamic_cast<const pdf::PDFActionURI*>(currentAction);
                    performURIAction(QString::fromUtf8(m_pdfDocument->getCatalog()->getBaseURI() + typedAction->getURI()));
                }
                break;
            }

            case pdf::ActionType::Named:
            {
                const pdf::PDFActionNamed* typedAction = dynamic_cast<const pdf::PDFActionNamed*>(currentAction);
                switch (typedAction->getNamedActionType())
                {
                    case pdf::PDFActionNamed::NamedActionType::NextPage:
                        m_pdfWidget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::NavigateNextPage);
                        break;

                    case pdf::PDFActionNamed::NamedActionType::PrevPage:
                        m_pdfWidget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::NavigatePreviousPage);
                        break;

                    case pdf::PDFActionNamed::NamedActionType::FirstPage:
                        m_pdfWidget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::NavigateDocumentStart);
                        break;

                    case pdf::PDFActionNamed::NamedActionType::LastPage:
                        m_pdfWidget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::NavigateDocumentEnd);
                        break;

                    default:
                        break;
                }

                break;
            }

            case pdf::ActionType::SetOCGState:
            {
                const pdf::PDFActionSetOCGState* typedAction = dynamic_cast<const pdf::PDFActionSetOCGState*>(currentAction);
                const pdf::PDFActionSetOCGState::StateChangeItems& stateChanges = typedAction->getStateChangeItems();
                const bool isRadioButtonsPreserved = typedAction->isRadioButtonsPreserved();

                if (m_optionalContentActivity)
                {
                    for (const pdf::PDFActionSetOCGState::StateChangeItem& stateChange : stateChanges)
                    {
                        pdf::OCState newState = pdf::OCState::Unknown;
                        switch (stateChange.first)
                        {
                            case pdf::PDFActionSetOCGState::SwitchType::ON:
                                newState = pdf::OCState::ON;
                                break;

                            case pdf::PDFActionSetOCGState::SwitchType::OFF:
                                newState = pdf::OCState::OFF;
                                break;

                            case pdf::PDFActionSetOCGState::SwitchType::Toggle:
                            {
                                pdf::OCState oldState = m_optionalContentActivity->getState(stateChange.second);
                                switch (oldState)
                                {
                                    case pdf::OCState::ON:
                                        newState = pdf::OCState::OFF;
                                        break;

                                    case pdf::OCState::OFF:
                                        newState = pdf::OCState::ON;
                                        break;

                                    case pdf::OCState::Unknown:
                                        break;

                                    default:
                                        Q_ASSERT(false);
                                        break;
                                }

                                break;
                            }

                            default:
                                Q_ASSERT(false);
                        }

                        if (newState != pdf::OCState::Unknown)
                        {
                            m_optionalContentActivity->setState(stateChange.second, newState, isRadioButtonsPreserved);
                        }
                    }
                }

                break;
            }

            case pdf::ActionType::ResetForm:
            {
                m_formManager->performResetAction(dynamic_cast<const pdf::PDFActionResetForm*>(action));
                break;
            }

            default:
                break;
        }
    }
}

void PDFProgramController::initializeToolManager()
{
    // Initialize tools
    pdf::PDFToolManager::Actions actions;
    actions.findPrevAction = m_actionManager->getAction(PDFActionManager::FindPrevious);
    actions.findNextAction = m_actionManager->getAction(PDFActionManager::FindNext);
    actions.selectTextToolAction = m_actionManager->getAction(PDFActionManager::ToolSelectText);
    actions.selectTableToolAction = m_actionManager->getAction(PDFActionManager::ToolSelectTable);
    actions.selectAllAction = m_actionManager->getAction(PDFActionManager::SelectTextAll);
    actions.deselectAction = m_actionManager->getAction(PDFActionManager::DeselectText);
    actions.copyTextAction = m_actionManager->getAction(PDFActionManager::CopyText);
    actions.magnifierAction = m_actionManager->getAction(PDFActionManager::ToolMagnifier);
    actions.screenshotToolAction = m_actionManager->getAction(PDFActionManager::ToolScreenshot);
    actions.extractImageAction = m_actionManager->getAction(PDFActionManager::ToolExtractImage);
    actions.zoomBoxAction = m_actionManager->getAction(PDFActionManager::ToolZoomBox);
    actions.panAction = m_actionManager->getAction(PDFActionManager::ToolPan);
    m_toolManager = new pdf::PDFToolManager(m_pdfWidget->getDrawWidgetProxy(), actions, this, m_mainWindow);
    m_pdfWidget->setToolManager(m_toolManager);
    updateMagnifierToolSettings();
    connect(m_toolManager, &pdf::PDFToolManager::documentModified, this, &PDFProgramController::onDocumentModified);

    // Add special tools
    if (QActionGroup* stickyNoteGroup = m_actionManager->getActionGroup(PDFActionManager::CreateStickyNoteGroup))
    {
        pdf::PDFCreateStickyNoteTool* createStickyNoteTool = new pdf::PDFCreateStickyNoteTool(m_pdfWidget->getDrawWidgetProxy(), m_toolManager, stickyNoteGroup, this);
        m_toolManager->addTool(createStickyNoteTool);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::CreateHyperlink))
    {
        pdf::PDFCreateHyperlinkTool* createHyperlinkTool = new pdf::PDFCreateHyperlinkTool(m_pdfWidget->getDrawWidgetProxy(), m_toolManager, action, this);
        m_toolManager->addTool(createHyperlinkTool);
    }
    if (QActionGroup* inDocumentHyperlinkGroup = m_actionManager->getActionGroup(PDFActionManager::CreateInDocumentHyperlinkGroup))
    {
        pdf::PDFCreateInDocumentHyperlinkTool* createInDocumentHyperlinkTool = new pdf::PDFCreateInDocumentHyperlinkTool(m_pdfWidget->getDrawWidgetProxy(), m_toolManager, inDocumentHyperlinkGroup, this);
        m_toolManager->addTool(createInDocumentHyperlinkTool);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::InsertPageNumbers))
    {
        pdf::PDFCreateInsertPageNumbersTool* createInsertPageNumbersTool = new pdf::PDFCreateInsertPageNumbersTool(m_pdfWidget->getDrawWidgetProxy(), m_toolManager, action, this);
        m_toolManager->addTool(createInsertPageNumbersTool);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::CreateInlineText))
    {
        pdf::PDFCreateFreeTextTool* createFreeTextTool = new pdf::PDFCreateFreeTextTool(m_pdfWidget->getDrawWidgetProxy(), m_toolManager, action, this);
        m_toolManager->addTool(createFreeTextTool);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::CreateTypewriter))
    {
        pdf::PDFCreateTypewriterTool* createTypewriterTool = new pdf::PDFCreateTypewriterTool(m_pdfWidget->getDrawWidgetProxy(), m_toolManager, action, this);
        m_toolManager->addTool(createTypewriterTool);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::LevelPage))
    {
        pdf::PDFLevelPageTool* levelPageTool = new pdf::PDFLevelPageTool(m_pdfWidget->getDrawWidgetProxy(), action, this);
        m_toolManager->addTool(levelPageTool);
        connect(levelPageTool, &pdf::PDFLevelPageTool::lineLevelRequested, this, &PDFProgramController::onLevelPageRequested);
    }
    m_workingArea = new pdf::PDFWorkingArea(m_pdfWidget->getDrawWidgetProxy(), this);
    connect(m_workingArea, &pdf::PDFWorkingArea::areasChanged, this, &PDFProgramController::updateWorkingAreaActions);
    if (QAction* action = m_actionManager->getAction(PDFActionManager::WorkingArea))
    {
        pdf::PDFWorkingAreaTool* workingAreaTool = new pdf::PDFWorkingAreaTool(m_pdfWidget->getDrawWidgetProxy(), action, this);
        m_toolManager->addTool(workingAreaTool);
        connect(workingAreaTool, &pdf::PDFWorkingAreaTool::areaPicked, this, &PDFProgramController::onWorkingAreaPicked);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::WorkingAreaAllPages))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionWorkingAreaAllPagesTriggered);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::ClearWorkingArea))
    {
        connect(action, &QAction::triggered, m_workingArea, &pdf::PDFWorkingArea::clear);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::HideOutsideWorkingArea))
    {
        connect(action, &QAction::toggled, this, [this](bool checked) { m_workingArea->setMode(checked ? pdf::PDFWorkingArea::Mode::Hide : pdf::PDFWorkingArea::Mode::Dim); });
    }
    updateWorkingAreaActions();

    // Documents are opened at the place where they were left
    m_lastViewKeeper = new PDFLastViewKeeper(m_pdfWidget->getDrawWidgetProxy(), this);

    // Previous View / Next View: the places shown before the view went elsewhere
    m_viewHistory = new pdf::PDFViewHistory(m_pdfWidget->getDrawWidgetProxy(), this);
    connect(m_viewHistory, &pdf::PDFViewHistory::historyChanged, this, &PDFProgramController::updateViewHistoryActions);
    if (QAction* action = m_actionManager->getAction(PDFActionManager::PreviousView))
    {
        connect(action, &QAction::triggered, m_viewHistory, &pdf::PDFViewHistory::goBack);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::NextView))
    {
        connect(action, &QAction::triggered, m_viewHistory, &pdf::PDFViewHistory::goForward);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::GoToSheet))
    {
        connect(action, &QAction::triggered, this, &PDFProgramController::onActionGoToSheetTriggered);
    }
    updateViewHistoryActions();

    // Dim Drawing: the drawing is faded, the markups keep their colors
    m_drawingDimmer = new pdf::PDFDrawingDimmer(m_pdfWidget->getDrawWidgetProxy(), this);
    if (QAction* action = m_actionManager->getAction(PDFActionManager::DimDrawing))
    {
        QSettings dimmerSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
        const bool isDimmed = dimmerSettings.value("View/DimDrawing", false).toBool();
        m_drawingDimmer->setStrength(dimmerSettings.value("View/DimDrawingStrength", pdf::PDFDrawingDimmer::DEFAULT_STRENGTH).toDouble());
        m_drawingDimmer->setEnabled(isDimmed);
        action->setChecked(isDimmed);
        connect(action, &QAction::toggled, this, [this](bool checked)
        {
            m_drawingDimmer->setEnabled(checked);
            QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
            settings.setValue("View/DimDrawing", checked);
        });
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::CropAsNewPage))
    {
        pdf::PDFCropAsNewPageTool* cropAsNewPageTool = new pdf::PDFCropAsNewPageTool(m_pdfWidget->getDrawWidgetProxy(), action, this);
        m_toolManager->addTool(cropAsNewPageTool);
        connect(cropAsNewPageTool, &pdf::PDFCropAsNewPageTool::cropRequested, this, &PDFProgramController::onCropAsNewPageRequested);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::CreateStraightLine))
    {
        pdf::PDFCreateLineTypeTool* createStraightLineTool = new pdf::PDFCreateLineTypeTool(m_pdfWidget->getDrawWidgetProxy(), m_toolManager, pdf::PDFCreateLineTypeTool::Type::Line, action, this);
        m_toolManager->addTool(createStraightLineTool);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::CreatePolyline))
    {
        pdf::PDFCreateLineTypeTool* createPolylineTool = new pdf::PDFCreateLineTypeTool(m_pdfWidget->getDrawWidgetProxy(), m_toolManager, pdf::PDFCreateLineTypeTool::Type::PolyLine, action, this);
        m_toolManager->addTool(createPolylineTool);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::CreateRectangle))
    {
        pdf::PDFCreateLineTypeTool* createRectangleTool = new pdf::PDFCreateLineTypeTool(m_pdfWidget->getDrawWidgetProxy(), m_toolManager, pdf::PDFCreateLineTypeTool::Type::Rectangle, action, this);
        m_toolManager->addTool(createRectangleTool);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::CreatePolygon))
    {
        pdf::PDFCreateLineTypeTool* createPolygonTool = new pdf::PDFCreateLineTypeTool(m_pdfWidget->getDrawWidgetProxy(), m_toolManager, pdf::PDFCreateLineTypeTool::Type::Polygon, action, this);
        m_toolManager->addTool(createPolygonTool);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::CreateArrow))
    {
        pdf::PDFCreateLineTypeTool* tool = new pdf::PDFCreateLineTypeTool(m_pdfWidget->getDrawWidgetProxy(), m_toolManager, pdf::PDFCreateLineTypeTool::Type::Arrow, action, this);
        m_toolManager->addTool(tool);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::CreateCloudRectangle))
    {
        pdf::PDFCreateLineTypeTool* tool = new pdf::PDFCreateLineTypeTool(m_pdfWidget->getDrawWidgetProxy(), m_toolManager, pdf::PDFCreateLineTypeTool::Type::CloudRectangle, action, this);
        m_toolManager->addTool(tool);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::CreateCloudPolygon))
    {
        pdf::PDFCreateLineTypeTool* tool = new pdf::PDFCreateLineTypeTool(m_pdfWidget->getDrawWidgetProxy(), m_toolManager, pdf::PDFCreateLineTypeTool::Type::CloudPolygon, action, this);
        m_toolManager->addTool(tool);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::CreateEllipse))
    {
        pdf::PDFCreateEllipseTool* createEllipseTool = new pdf::PDFCreateEllipseTool(m_pdfWidget->getDrawWidgetProxy(), m_toolManager, action, this);
        m_toolManager->addTool(createEllipseTool);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::CreateFreehandCurve))
    {
        pdf::PDFCreateFreehandCurveTool* createFreehandCurveTool = new pdf::PDFCreateFreehandCurveTool(m_pdfWidget->getDrawWidgetProxy(), m_toolManager, action, this);
        m_toolManager->addTool(createFreehandCurveTool);
    }
    if (QActionGroup* stampGroup = m_actionManager->getActionGroup(PDFActionManager::CreateStampGroup))
    {
        pdf::PDFCreateStampTool* createStampTool = new pdf::PDFCreateStampTool(m_pdfWidget->getDrawWidgetProxy(), m_toolManager, stampGroup, this);
        m_toolManager->addTool(createStampTool);
    }
    if (QActionGroup* highlightGroup = m_actionManager->getActionGroup(PDFActionManager::CreateTextHighlightGroup))
    {
        pdf::PDFCreateHighlightTextTool* createHighlightTextTool = new pdf::PDFCreateHighlightTextTool(m_pdfWidget->getDrawWidgetProxy(), m_toolManager, highlightGroup, this);
        m_toolManager->addTool(createHighlightTextTool);
    }
    if (QAction* action = m_actionManager->getAction(PDFActionManager::DeleteAnnotation))
    {
        pdf::PDFDeleteAnnotationTool* deleteAnnotationTool = new pdf::PDFDeleteAnnotationTool(m_pdfWidget->getDrawWidgetProxy(), m_toolManager, action, this);
        m_toolManager->addTool(deleteAnnotationTool);
    }
}

void PDFProgramController::onActionGoToDocumentStartTriggered()
{
    m_pdfWidget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::NavigateDocumentStart);
}

void PDFProgramController::onActionGoToDocumentEndTriggered()
{
    m_pdfWidget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::NavigateDocumentEnd);
}

void PDFProgramController::onActionGoToSheetTriggered()
{
    if (!m_pdfDocument)
    {
        return;
    }

    const std::vector<pdf::PDFInteger> currentPages = m_pdfWidget->getDrawWidget()->getCurrentPages();
    const pdf::PDFInteger currentPage = !currentPages.empty() ? currentPages.front() : -1;

    const QStringList sheetNames = pdf::PDFMarkupsList::getSheetNames(m_pdfDocument.data());
    PDFGoToSheetDialog dialog(sheetNames, currentPage, m_mainWindow);
    if (sheetNames.size() > 1 && !PDFGoToSheetDialog::hasSheetNames(sheetNames) && m_actionManager->getAction(PDFActionManager::NameSheets))
    {
        dialog.setHint(tr("The sheets of this file have no names yet. Pages > Name Sheets reads the sheet numbers and titles from the title blocks, so a sheet can be found by typing E-101 or lighting."));
    }
    if (dialog.exec() == QDialog::Accepted && dialog.getSelectedPage() >= 0)
    {
        m_pdfWidget->getDrawWidgetProxy()->goToPage(dialog.getSelectedPage());
        m_pdfWidget->setFocus();
    }
}

void PDFProgramController::updateViewHistoryActions()
{
    const bool hasDocument = m_pdfDocument != nullptr;
    m_actionManager->setEnabled(PDFActionManager::PreviousView, hasDocument && m_viewHistory && m_viewHistory->canGoBack());
    m_actionManager->setEnabled(PDFActionManager::NextView, hasDocument && m_viewHistory && m_viewHistory->canGoForward());
}

void PDFProgramController::onActionGoToNextPageTriggered()
{
    m_pdfWidget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::NavigateNextPage);
}

void PDFProgramController::onActionGoToPreviousPageTriggered()
{
    m_pdfWidget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::NavigatePreviousPage);
}

void PDFProgramController::onActionGoToNextLineTriggered()
{
    m_pdfWidget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::NavigateNextStep);
}

void PDFProgramController::onActionGoToPreviousLineTriggered()
{
    m_pdfWidget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::NavigatePreviousStep);
}

void PDFProgramController::onActionZoomIn()
{
    m_pdfWidget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::ZoomIn);
}

void PDFProgramController::onActionZoomOut()
{
    m_pdfWidget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::ZoomOut);
}

void PDFProgramController::onActionRenderingOptionTriggered(bool checked)
{
    QAction* action = qobject_cast<QAction*>(sender());
    Q_ASSERT(action);

    pdf::PDFRenderer::Features features = m_settings->getFeatures();
    pdf::PDFRenderer::Feature affectedFeature = static_cast<pdf::PDFRenderer::Feature>(action->data().toInt());
    pdf::PDFRenderer::Features colorFeatures = pdf::PDFRenderer::getColorFeatures();

    if (colorFeatures.testFlag(affectedFeature) && checked)
    {
        features = features & ~colorFeatures;
    }

    features.setFlag(affectedFeature, checked);
    m_settings->setFeatures(features);
    changeWrittenSettings([features](PDFViewerSettings& settings) { settings.setFeatures(features); });
    updateRenderingOptionActions();
}

void PDFProgramController::performSaveAs()
{
    if (!askForWriteUnwrittenChanges())
    {
        return;
    }

    QFileInfo fileInfo(m_fileInfo.originalFileName);
    QString saveFileName = QFileDialog::getSaveFileName(m_mainWindow, tr("Save As"), fileInfo.dir().absoluteFilePath(m_fileInfo.originalFileName), tr("Portable Document (*.pdf);;All files (*.*)"));
    if (saveFileName.isEmpty())
    {
        return;
    }

    if (m_mainWindowInterface->findDocumentElsewhere(saveFileName))
    {
        // Two tabs would hold different documents of the same file
        QMessageBox::critical(m_mainWindow, tr("Save As"), tr("The file '%1' is open in another tab. Close it first, or choose another file name.").arg(QDir::toNativeSeparators(saveFileName)));
        return;
    }

    saveDocument(saveFileName);
}

void PDFProgramController::performSaveFlattenedCopy()
{
    if (!m_pdfDocument || !askForWriteUnwrittenChanges())
    {
        return;
    }

    // Choice of the markups and of the form fields
    const pdf::PDFAnnotationFlattener::KindCounts counts = pdf::PDFAnnotationFlattener::countMarkups(m_pdfDocument.data());
    const int formWidgetCount = (m_formManager && m_formManager->hasAcroForm()) ? int(m_formManager->getWidgets().size()) : 0;
    PDFFlattenDialog flattenDialog(counts, formWidgetCount, m_mainWindow);
    if (flattenDialog.exec() != QDialog::Accepted)
    {
        return;
    }

    const pdf::PDFAnnotationFlattener::Kinds kinds = flattenDialog.getKinds();
    const bool flattenForms = flattenDialog.isFlattenFormsChecked();

    // Suggest "<name> (flattened).pdf" next to the original file
    QFileInfo fileInfo(m_fileInfo.originalFileName);
    QString suggestedFileName = fileInfo.dir().absoluteFilePath(tr("%1 (flattened).pdf").arg(fileInfo.completeBaseName()));
    QString saveFileName = QFileDialog::getSaveFileName(m_mainWindow, tr("Save Flattened Copy"), suggestedFileName, tr("Portable Document (*.pdf);;All files (*.*)"));
    if (saveFileName.isEmpty())
    {
        return;
    }

    if (QFileInfo(saveFileName) == fileInfo)
    {
        QMessageBox::critical(m_mainWindow, tr("Error"), tr("Flattened copy can't replace the opened document. Choose another file name."));
        return;
    }

    if (!checkOutputFile(saveFileName, true, m_mainWindow))
    {
        return;
    }

    pdf::PDFDocument flattenedDocument = *m_pdfDocument;
    int flattenedMarkupCount = 0;
    try
    {
        QApplication::setOverrideCursor(Qt::WaitCursor);

        if (flattenForms && m_formManager)
        {
            flattenedDocument = m_formManager->createFlattenedDocument();
        }

        if (kinds != pdf::PDFAnnotationFlattener::None)
        {
            pdf::PDFAnnotationFlattener::Result flattenResult = pdf::PDFAnnotationFlattener::flatten(&flattenedDocument, kinds);
            flattenedMarkupCount = flattenResult.flattenedCount;
            if (flattenResult.isChanged())
            {
                flattenedDocument = std::move(flattenResult.document);
            }
        }

        QApplication::restoreOverrideCursor();
    }
    catch (const pdf::PDFException& exception)
    {
        QApplication::restoreOverrideCursor();
        QMessageBox::critical(m_mainWindow, tr("Error"), exception.getMessage());
        return;
    }

    // The flattened copy is written as a new file, the opened document is not changed
    pdf::PDFDocumentWriter writer(nullptr);
    pdf::PDFOperationResult result = writer.write(saveFileName, &flattenedDocument, true);
    if (!result)
    {
        QMessageBox::critical(m_mainWindow, tr("Error"), result.getErrorMessage());
    }
    else
    {
        m_mainWindow->statusBar()->showMessage(tr("Flattened copy saved to %1 (%n markup(s) flattened)", nullptr, flattenedMarkupCount).arg(QDir::toNativeSeparators(saveFileName)), 5000);
    }
}

void PDFProgramController::performSave()
{
    if (!askForWriteUnwrittenChanges())
    {
        return;
    }

    saveDocument(m_fileInfo.originalFileName);
}

bool PDFProgramController::askForWriteUnwrittenChanges()
{
    commitPendingChanges();

    // Changes, which are held by a plugin (for example the edited page content),
    // are not a part of the document - they would be lost in the saved file.
    for (const auto& plugin : m_loadedPlugins)
    {
        if (!plugin.second->hasUnwrittenChanges())
        {
            continue;
        }

        QString title = tr("Save Document");
        QString message = tr("Changes made by the plugin '%1' have not been written to the document yet and they will not be saved. "
                             "Do you wish to write them to the document before it is saved?").arg(plugin.first.name);

        switch (QMessageBox::question(m_mainWindow, title, message, QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Cancel))
        {
            case QMessageBox::Yes:
            {
                if (!plugin.second->writeUnwrittenChanges())
                {
                    return false;
                }
                break;
            }

            case QMessageBox::No:
                break;

            case QMessageBox::Cancel:
                return false;

            default:
                Q_ASSERT(false);
                break;
        }
    }

    return true;
}

bool PDFProgramController::saveDocumentTo(const QString& fileName)
{
    if (!m_pdfDocument || fileName.isEmpty() || !askForWriteUnwrittenChanges())
    {
        return false;
    }

    return saveDocument(fileName);
}

bool PDFProgramController::hasUnsavedChanges() const
{
    return (m_undoRedoManager && !m_undoRedoManager->isCurrentSaved()) || hasUnwrittenPluginChanges();
}

bool PDFProgramController::hasUnwrittenPluginChanges() const
{
    if (!m_pdfDocument || m_isPluginChangesDiscarded)
    {
        return false;
    }

    return std::any_of(m_loadedPlugins.cbegin(), m_loadedPlugins.cend(), [](const auto& plugin) { return plugin.second->hasUnwrittenChanges(); });
}

bool PDFProgramController::isFileChangedOnDisk() const
{
    if (!m_pdfDocument || m_fileInfo.absoluteFilePath.isEmpty())
    {
        return false;
    }

    const QFileInfo fileInfo(m_fileInfo.absoluteFilePath);
    if (!fileInfo.exists() || (fileInfo.size() == m_fileInfo.fileSize && fileInfo.lastModified() == m_fileInfo.lastModifiedTime))
    {
        return false;
    }

    // The time of the file can be changed without a change of the file, for example
    // by a synchronization of the folder.
    if (fileInfo.size() == m_fileInfo.fileSize && m_openedFileHash.valid() && !m_openedFileHash.get().isEmpty())
    {
        QFile file(m_fileInfo.absoluteFilePath);
        if (file.open(QFile::ReadOnly) && pdf::PDFDocumentReader::hash(file.readAll()) == m_openedFileHash.get())
        {
            return false;
        }
    }

    return true;
}

bool PDFProgramController::isDocumentSigned() const
{
    if (!m_pdfDocument)
    {
        return false;
    }

    bool isSigned = false;
    const pdf::PDFForm form = pdf::PDFForm::parse(m_pdfDocument.data(), m_pdfDocument->getCatalog()->getFormObject());
    if (form.isAcroForm() || form.isXFAForm())
    {
        auto checkField = [&isSigned](const pdf::PDFFormField* field)
        {
            if (field->getFieldType() == pdf::PDFFormField::FieldType::Signature)
            {
                const pdf::PDFFormFieldSignature* signatureField = dynamic_cast<const pdf::PDFFormFieldSignature*>(field);
                isSigned = isSigned || (signatureField && signatureField->getSignature().getType() != pdf::PDFSignature::Type::Invalid);
            }
        };
        form.apply(checkField);
    }

    return isSigned;
}

std::vector<pdf::PDFSignatureVerificationResult> PDFProgramController::verifySignatures(const pdf::PDFDocument& document, const QByteArray& source) const
{
    pdf::PDFSignatureHandler::Parameters parameters;
    parameters.store = &m_certificateStore;
    parameters.dss = &document.getCatalog()->getDocumentSecurityStore();
    parameters.enableVerification = m_settings->getSettings().m_signatureVerificationEnabled;
    parameters.ignoreExpirationDate = m_settings->getSettings().m_signatureIgnoreCertificateValidityTime;
    parameters.useSystemCertificateStore = m_settings->getSettings().m_signatureUseSystemStore;

    const pdf::PDFForm form = pdf::PDFForm::parse(&document, document.getCatalog()->getFormObject());
    return pdf::PDFSignatureHandler::verifySignatures(form, source, parameters);
}

QStringList PDFProgramController::getSaveWarnings(const QString& fileName) const
{
    QStringList warnings;
    if (!m_pdfDocument)
    {
        return warnings;
    }

    const bool isOpenedFile = !m_fileInfo.absoluteFilePath.isEmpty() && QFileInfo(fileName) == QFileInfo(m_fileInfo.absoluteFilePath);
    if (isOpenedFile && m_isOpenedFileRepaired)
    {
        warnings << tr("The file was damaged and it was repaired, when it was opened. Some of its content can be missing in the document, and it will be lost, when the file is replaced.");
    }

    if (isOpenedFile && isFileChangedOnDisk())
    {
        warnings << tr("The file was changed by another program or by another user since it was opened. Their changes will be lost, when the file is replaced.");
    }

    if (!m_isSignatureLossConfirmed && isDocumentSigned())
    {
        warnings << tr("The document is digitally signed. The signatures will not be valid in the saved file.");
    }

    return warnings;
}

bool PDFProgramController::confirmSaveWarnings(QString& fileName)
{
    // The other file chosen by the user is checked too
    while (true)
    {
        const QStringList warnings = getSaveWarnings(fileName);
        if (warnings.isEmpty())
        {
            return true;
        }

        QMessageBox messageBox(QMessageBox::Warning, tr("Save Document"), warnings.join(QStringLiteral("\n\n")), QMessageBox::NoButton, m_mainWindow);
        messageBox.setTextFormat(Qt::PlainText);
        messageBox.setInformativeText(tr("Do you want to save the document to '%1'?").arg(QDir::toNativeSeparators(fileName)));
        QPushButton* saveButton = messageBox.addButton(tr("Save"), QMessageBox::AcceptRole);
        QPushButton* saveAsButton = messageBox.addButton(tr("Save As..."), QMessageBox::ActionRole);
        QPushButton* cancelButton = messageBox.addButton(QMessageBox::Cancel);
        messageBox.setDefaultButton(saveAsButton);
        messageBox.setEscapeButton(cancelButton);
        messageBox.exec();

        if (messageBox.clickedButton() == saveButton)
        {
            m_isSignatureLossConfirmed = true;
            return true;
        }

        if (messageBox.clickedButton() != saveAsButton)
        {
            return false;
        }

        const QFileInfo fileInfo(fileName);
        const QString suggestedFileName = fileInfo.dir().absoluteFilePath(tr("%1 (copy).pdf").arg(fileInfo.completeBaseName()));
        const QString selectedFileName = QFileDialog::getSaveFileName(m_mainWindow, tr("Save As"), suggestedFileName, tr("Portable Document (*.pdf);;All files (*.*)"));
        if (selectedFileName.isEmpty())
        {
            return false;
        }

        // Loss of the signatures was shown to the user, the original file is kept
        m_isSignatureLossConfirmed = true;
        fileName = selectedFileName;
    }
}

bool PDFProgramController::saveDocument(const QString& requestedFileName)
{
    QString fileName = requestedFileName;
    if (!confirmSaveWarnings(fileName))
    {
        return false;
    }

    updateFileWatcher(true);

    pdf::PDFDocumentWriter writer(nullptr);
    pdf::PDFOperationResult result = writer.write(fileName, m_pdfDocument.data(), true);
    if (result)
    {
        if (m_undoRedoManager)
        {
            m_undoRedoManager->setIsCurrentSaved(true);
        }

        // Changes are saved, recovery copy is not needed
        removeRecoveryCopy(m_fileInfo.originalFileName);

        updateFileInfo(fileName);
        updateTitle();

        // The file is written by this program now
        m_openedFileHash = std::async(std::launch::async, [writtenFileName = m_fileInfo.absoluteFilePath]()
        {
            QFile file(writtenFileName);
            return file.open(QFile::ReadOnly) ? pdf::PDFDocumentReader::hash(file.readAll()) : QByteArray();
        }).share();
        m_isOpenedFileRepaired = false;

        if (m_recentFileManager)
        {
            m_recentFileManager->addRecentFile(fileName);
        }
    }
    else
    {
        QMessageBox::critical(m_mainWindow, tr("Error"), result.getErrorMessage());
    }

    updateFileWatcher();

    if (result)
    {
        // The user sees that the document was written (the message is shown before
        // the signal, so a message of a listener of the signal is not replaced)
        if (QStatusBar* statusBar = m_mainWindow ? m_mainWindow->findChild<QStatusBar*>(QString(), Qt::FindDirectChildrenOnly) : nullptr)
        {
            statusBar->showMessage(tr("Saved %1").arg(QDir::toNativeSeparators(fileName)), 5000);
        }

        Q_EMIT documentSaved(fileName);
    }
    return static_cast<bool>(result);
}

void PDFProgramController::commitPendingChanges()
{
    commitPendingFormChanges();

    // Text typed by a tool into an editor placed over the page
    if (m_toolManager && m_pdfDocument)
    {
        m_toolManager->commitPendingInput();
    }
}

void PDFProgramController::commitPendingFormChanges()
{
    // Value typed into the focused form field is written into the document,
    // when the user leaves the field. Before the document is saved or copied,
    // it must be written, otherwise the last typed value is lost.
    if (m_formManager && m_pdfDocument)
    {
        m_formManager->commitPendingChanges();
    }
}

void PDFProgramController::onRecoveryTimerTimeout()
{
    if (m_pdfDocument && m_lastViewKeeper && !m_isFullscreenMode)
    {
        // The place is remembered also when the application is not closed normally
        m_lastViewKeeper->storeView(m_fileInfo.absoluteFilePath);
    }

    if (!m_pdfDocument ||
        m_fileInfo.originalFileName.isEmpty() ||
        !m_undoRedoManager ||
        m_recoveryFuture.isRunning() ||
        pdf::PDFLongOperation::isAnyRunning())
    {
        return;
    }

    // The user can be typing a text into an editor of a tool now, it stays open
    commitPendingFormChanges();

    if (m_recoveryFuture.isFinished() && m_recoveryFuture.resultCount() > 0)
    {
        if (!m_recoveryFuture.result())
        {
            // The last copy was not written (full disk, file locked by an antivirus
            // program), so the changes are not in any copy and it is written again
            m_recoveryRevision = m_documentRevision - 1;
        }
        m_recoveryFuture = QFuture<bool>();
    }

    if (m_undoRedoManager->isCurrentSaved() ||
        m_recoveryRevision == m_documentRevision)
    {
        return;
    }

    if (!m_recoveryManager.lockRecoveryCopy(m_fileInfo.originalFileName))
    {
        // Another window has the same document opened with unsaved changes
        // and it writes the recovery copy, we must not overwrite it.
        return;
    }

    // Document is immutable and shared, so it can be written in a worker thread
    pdf::PDFDocumentPointer document = m_pdfDocument;
    QString fileName = m_fileInfo.originalFileName;
    QDateTime originalLastModified = m_fileInfo.lastModifiedTime;
    PDFRecoveryManager recoveryManager = m_recoveryManager;
    m_recoveryRevision = m_documentRevision;
    m_recoveryFuture = QtConcurrent::run([recoveryManager, document, fileName, originalLastModified]() { return recoveryManager.writeRecoveryCopy(fileName, originalLastModified, document.data()); });
}

void PDFProgramController::removeRecoveryCopy(const QString& fileName)
{
    // Recovery copy can be being written just now
    m_recoveryFuture.waitForFinished();
    m_recoveryFuture = QFuture<bool>();
    m_recoveryManager.releaseRecoveryCopy(fileName);
    m_recoveryRevision = m_documentRevision;
}

QString PDFProgramController::getSaveRecoveredCopyFileName(const QString& originalFileName)
{
    // Recovered copy is saved next to the original document (if its folder still
    // exists), never into the recovery folder, which is hidden in the application data.
    QFileInfo originalFileInfo(originalFileName);
    QDir directory = originalFileInfo.dir();
    if (!directory.exists())
    {
        directory = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
    }

    QString suggestedFileName = directory.absoluteFilePath(tr("%1 (recovered).pdf").arg(originalFileInfo.completeBaseName()));
    return QFileDialog::getSaveFileName(m_mainWindow, tr("Save Recovered Copy"), suggestedFileName, tr("Portable Document (*.pdf);;All files (*.*)"));
}

bool PDFProgramController::saveRecoveredCopy(const PDFRecoveryManager::RecoveryItem& item, bool openCopy)
{
    QString copyFileName = getSaveRecoveredCopyFileName(item.originalFileName);
    if (copyFileName.isEmpty())
    {
        return false;
    }

    if (QFileInfo(copyFileName) == QFileInfo(item.originalFileName))
    {
        QMessageBox::critical(m_mainWindow, tr("Error"), tr("Recovered copy can't replace the original document. Choose another file name."));
        return false;
    }

    if (!checkOutputFile(copyFileName, true, m_mainWindow))
    {
        return false;
    }

    QFile::remove(copyFileName);
    if (!QFile::copy(item.recoveryFileName, copyFileName))
    {
        QMessageBox::critical(m_mainWindow, tr("Error"), tr("Recovered copy can't be saved to '%1'.").arg(QDir::toNativeSeparators(copyFileName)));
        return false;
    }

    m_recoveryManager.removeRecoveryCopy(item.originalFileName);
    if (openCopy)
    {
        openDocument(copyFileName);
    }
    else
    {
        m_mainWindowInterface->setStatusBarMessage(tr("Recovered copy saved to %1").arg(QDir::toNativeSeparators(copyFileName)), 6000);
    }
    return true;
}

void PDFProgramController::offerRecoveryOfOpenedDocument()
{
    const QString fileName = m_fileInfo.originalFileName;
    std::optional<PDFRecoveryManager::RecoveryItem> item = m_recoveryManager.findRecoveryItem(fileName);

    const bool isAutoRecover = !m_autoRecoverFileName.isEmpty() && QFileInfo(m_autoRecoverFileName) == QFileInfo(fileName);
    m_autoRecoverFileName.clear();

    if (!item)
    {
        return;
    }

    // If the document was changed after the recovery copy was made (for example,
    // it was saved by another application), restoring the copy would undo those
    // changes. User must decide then, even if he already agreed with the recovery.
    const bool isOriginalModified = item->isOriginalModified();
    if (!isAutoRecover || isOriginalModified)
    {
        QString message = tr("The application closed unexpectedly while this document had unsaved changes. "
                             "A recovered copy from %1 is available.")
                              .arg(QLocale::system().toString(item->time, QLocale::ShortFormat));
        if (isOriginalModified)
        {
            message += QString("\n\n") + tr("Warning: the document was changed after the recovered copy was made (%1). "
                                            "Restoring the copy would replace those changes. You can save the recovered copy as a separate file instead.")
                                             .arg(QLocale::system().toString(QFileInfo(fileName).lastModified(), QLocale::ShortFormat));
        }

        QMessageBox messageBox(QMessageBox::Question, tr("Recover Unsaved Changes"), message, QMessageBox::NoButton, m_mainWindow);
        QPushButton* restoreButton = messageBox.addButton(tr("Restore Changes"), QMessageBox::AcceptRole);
        QPushButton* saveCopyButton = messageBox.addButton(tr("Save Copy As..."), QMessageBox::ActionRole);
        QPushButton* discardButton = messageBox.addButton(tr("Discard"), QMessageBox::DestructiveRole);
        messageBox.setDefaultButton(isOriginalModified ? saveCopyButton : restoreButton);
        messageBox.exec();

        if (messageBox.clickedButton() == saveCopyButton)
        {
            saveRecoveredCopy(*item, false);
            return;
        }

        if (messageBox.clickedButton() == discardButton)
        {
            m_recoveryManager.removeRecoveryCopy(fileName);
            return;
        }

        if (messageBox.clickedButton() != restoreButton)
        {
            // Dialog was closed, the copy is kept and offered next time
            return;
        }
    }

    auto queryPassword = [this](bool* ok)
    {
        QString result;
        *ok = false;
        Q_EMIT queryPasswordRequest(&result, ok);
        return result;
    };

    pdf::PDFDocumentReader reader(m_progress, qMove(queryPassword), true, false);
    pdf::PDFDocument recoveredDocument = reader.readFromFile(item->recoveryFileName);
    if (reader.getReadingResult() != pdf::PDFDocumentReader::Result::OK)
    {
        // Unreadable copy would be offered again and again, it is removed
        QMessageBox::critical(m_mainWindow, tr("Recover Unsaved Changes"), tr("Recovered copy can't be read: %1").arg(reader.getErrorMessage()));
        m_recoveryManager.removeRecoveryCopy(fileName);
        return;
    }

    // Recovery copy belongs to this window now, it is replaced by the next
    // recovery copy, and removed, when the document is saved or closed.
    m_recoveryManager.lockRecoveryCopy(fileName);

    // Recovered document is a modification of the opened document, so the
    // changes can be undone, and the document is marked as unsaved.
    pdf::PDFDocumentPointer pointer(new pdf::PDFDocument(qMove(recoveredDocument)));
    pdf::PDFModifiedDocument::ModificationFlags flags(pdf::PDFModifiedDocument::Reset | pdf::PDFModifiedDocument::PreserveUndoRedo | pdf::PDFModifiedDocument::PreserveView);
    onDocumentModified(pdf::PDFModifiedDocument(pointer, m_optionalContentActivity, flags));
    m_mainWindowInterface->setStatusBarMessage(tr("Unsaved changes were restored. Save the document to keep them."), 6000);
}

void PDFProgramController::offerRecoveryOfPreviousSession()
{
    if (m_pdfDocument || m_futureWatcher)
    {
        // Recovery copy of the opened document is offered when it is opened
        return;
    }

    m_recoveryManager.removeInvalidRecoveryCopies();

    // Copies, which the user postponed, are offered only when their document
    // is opened, so the question doesn't return at every start.
    std::vector<PDFRecoveryManager::RecoveryItem> items = m_recoveryManager.getRecoveryItems();
    items.erase(std::remove_if(items.begin(), items.end(), [](const PDFRecoveryManager::RecoveryItem& item) { return item.offered; }), items.end());
    if (items.empty())
    {
        return;
    }

    const PDFRecoveryManager::RecoveryItem item = items.front();
    const bool originalExists = QFileInfo::exists(item.originalFileName);

    QString message;
    if (originalExists)
    {
        message = tr("The application closed unexpectedly while '%1' had unsaved changes. "
                     "A recovered copy from %2 is available.\n\nDo you want to open the document and restore the unsaved changes? "
                     "If you choose Later, the recovered copy is offered when you open the document.")
                      .arg(QDir::toNativeSeparators(item.originalFileName), QLocale::system().toString(item.time, QLocale::ShortFormat));
    }
    else
    {
        message = tr("The application closed unexpectedly while '%1' had unsaved changes. "
                     "A recovered copy from %2 is available, but the document doesn't exist anymore (it was moved, renamed or deleted)."
                     "\n\nDo you want to save the recovered copy as a new document?")
                      .arg(QDir::toNativeSeparators(item.originalFileName), QLocale::system().toString(item.time, QLocale::ShortFormat));
    }

    // Other copies are offered, when their documents are opened (as the message says).
    // A document, which doesn't exist anymore, can't be opened, so its copy is
    // offered at the next start.
    size_t otherDocumentCount = 0;
    for (size_t i = 1; i < items.size(); ++i)
    {
        if (QFileInfo::exists(items[i].originalFileName))
        {
            m_recoveryManager.setOffered(items[i].originalFileName);
            ++otherDocumentCount;
        }
    }

    if (otherDocumentCount > 0)
    {
        message += QString("\n\n") + tr("Recovered copies of %1 other documents are offered, when you open them.").arg(otherDocumentCount);
    }

    QMessageBox messageBox(QMessageBox::Question, tr("Recover Unsaved Changes"), message, QMessageBox::NoButton, m_mainWindow);
    QPushButton* restoreButton = messageBox.addButton(originalExists ? tr("Open and Restore") : tr("Save As..."), QMessageBox::AcceptRole);
    QPushButton* laterButton = messageBox.addButton(tr("Later"), QMessageBox::RejectRole);
    QPushButton* discardButton = messageBox.addButton(tr("Discard"), QMessageBox::DestructiveRole);
    messageBox.setDefaultButton(restoreButton);
    messageBox.setEscapeButton(laterButton);
    messageBox.exec();

    if (messageBox.clickedButton() == restoreButton)
    {
        if (originalExists)
        {
            m_autoRecoverFileName = item.originalFileName;
            openDocument(item.originalFileName);
        }
        else
        {
            saveRecoveredCopy(item, true);
        }
    }
    else if (messageBox.clickedButton() == discardButton)
    {
        m_recoveryManager.removeRecoveryCopy(item.originalFileName);
    }
    else if (originalExists)
    {
        m_recoveryManager.setOffered(item.originalFileName);
    }
}

void PDFProgramController::savePageLayoutPerDocument()
{
    if (m_pdfDocument && !m_fileInfo.absoluteFilePath.isEmpty())
    {
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
        const pdf::PageLayout pageLayout = m_pdfWidget->getDrawWidgetProxy()->getPageLayout();
        settings.beginGroup("PageLayoutPerDocumentSettings");
        settings.setValue(m_fileInfo.absoluteFilePath, pdf::PDFPageLayoutUtils::convertPageLayoutToString(pageLayout));
        settings.endGroup();
    }
}

bool PDFProgramController::isFactorySettingsBeingRestored() const
{
    return m_isFactorySettingsBeingRestored;
}

bool PDFProgramController::getIsBusy() const
{
    return m_isBusy;
}

void PDFProgramController::setIsBusy(bool isBusy)
{
    m_isBusy = isBusy;
}

bool PDFProgramController::canClose() const
{
    // The reading of a document is finished, when its result is taken over
    // (onDocumentReadingFinished), not already when the reading thread ends.
    // A long operation works with the document, although its progress dialog is not
    // displayed yet.
    return !m_futureWatcher && !m_isBusy && !pdf::PDFLongOperation::isAnyRunning();
}

bool PDFProgramController::askForSaveDocumentBeforeClose()
{
    if (!m_pdfDocument)
    {
        // Nothing to be done
        return true;
    }

    commitPendingChanges();

    if (hasUnsavedChanges())
    {
        // The name of the document tells apart the documents of several tabs
        const QString documentName = m_fileInfo.fileName.isEmpty() ? tr("this document") : QStringLiteral("\"%1\"").arg(m_fileInfo.fileName);
        QMessageBox messageBox(QMessageBox::Question, tr("Save Document"), tr("Save the changes to %1 before closing?").arg(documentName),
                               QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, m_mainWindow);
        messageBox.setInformativeText(tr("If you don't save, the changes made since the last save are lost."));
        messageBox.button(QMessageBox::Discard)->setText(tr("Do&n't Save"));
        messageBox.setDefaultButton(QMessageBox::Save);
        switch (messageBox.exec())
        {
            case QMessageBox::Save:
            {
                // The user has just agreed with saving, so the changes held by the plugins
                // (the edited page content) are written without another question
                for (const auto& plugin : m_loadedPlugins)
                {
                    if (plugin.second->hasUnwrittenChanges() && !plugin.second->writeUnwrittenChanges())
                    {
                        return false;
                    }
                }

                performSave();
                return !hasUnsavedChanges();
            }

            case QMessageBox::Discard:
                return true;

            case QMessageBox::Cancel:
                return false;

            default:
                Q_ASSERT(false);
                return true;
        }
    }

    return true;
}

QString PDFProgramController::getOriginalFileName() const
{
    return m_fileInfo.originalFileName;
}

pdf::PDFTextSelection PDFProgramController::getSelectedText() const
{
    return m_mainWindowInterface->getSelectedText();
}

QMainWindow* PDFProgramController::getMainWindow() const
{
    return m_mainWindow;
}

pdf::IPluginDataExchange::VoiceSettings PDFProgramController::getVoiceSettings() const
{
    VoiceSettings voiceSettings;

    const PDFViewerSettings::Settings& settings = m_settings->getSettings();
    voiceSettings.directory = m_settings->getDirectory();
    voiceSettings.voiceName = settings.m_speechVoice;
    voiceSettings.pitch = settings.m_speechPitch;
    voiceSettings.rate = settings.m_speechRate;
    voiceSettings.volume = settings.m_speechVolume;

    return voiceSettings;
}

void PDFProgramController::onActionRotateRightTriggered()
{
    m_pdfWidget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::RotateRight);
}

void PDFProgramController::onActionRotateLeftTriggered()
{
    m_pdfWidget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::RotateLeft);
}


void PDFProgramController::onActionPropertiesTriggered()
{
    Q_ASSERT(m_pdfDocument);

    PDFDocumentPropertiesDialog documentPropertiesDialog(m_pdfDocument.data(), &m_fileInfo, m_mainWindow);
    if (documentPropertiesDialog.exec() == QDialog::Accepted && documentPropertiesDialog.isXMPMetadataModified())
    {
        pdf::PDFDocumentModifier modifier(m_pdfDocument.data());
        pdf::PDFDocumentBuilder* builder = modifier.getBuilder();
        builder->setCatalogMetadata(documentPropertiesDialog.getXMPMetadata());

        modifier.markReset();
        if (modifier.finalize())
        {
            pdf::PDFModifiedDocument document(modifier.getDocument(), m_optionalContentActivity, modifier.getFlags());
            onDocumentModified(qMove(document));
        }
    }
}

void PDFProgramController::onActionAboutTriggered()
{
    PDFAboutDialog dialog(m_mainWindow);
    dialog.exec();
}

void PDFProgramController::onActionSendByEMailTriggered()
{
    Q_ASSERT(m_pdfDocument);
    commitPendingChanges();

    QString subject = m_pdfDocument->getInfo()->title;
    if (subject.isEmpty())
    {
        subject = m_fileInfo.fileName;
    }

    if (!PDFSendMail::sendMail(m_mainWindow, subject, m_fileInfo.originalFileName))
    {
        QMessageBox::critical(m_mainWindow, tr("Send by E-Mail"), tr("The e-mail program could not be started. Check, that an e-mail program is installed and set as the default one, or attach the file to the message by hand."));
    }
}

void PDFProgramController::onActionRenderToImagesTriggered()
{
    PDFRenderToImagesDialog dialog(m_pdfDocument.data(), m_pdfWidget->getDrawWidgetProxy(), m_progress, m_mainWindow);
    dialog.exec();
}

/// Cancellation of the export to Word from the progress dialog
class PDFExportToWordOperationControl : public pdf::PDFOperationControl
{
public:
    virtual bool isOperationCancelled() const override { return m_cancelled.load(); }
    void cancel() { m_cancelled.store(true); }

private:
    std::atomic_bool m_cancelled = false;
};

void PDFProgramController::onActionExportToWordTriggered()
{
    exportToOfficeFormat(OfficeExportFormat::Word);
}

void PDFProgramController::onActionExportToExcelTriggered()
{
    exportToOfficeFormat(OfficeExportFormat::Excel);
}

void PDFProgramController::onActionExportToPowerPointTriggered()
{
    exportToOfficeFormat(OfficeExportFormat::PowerPoint);
}

void PDFProgramController::exportToOfficeFormat(OfficeExportFormat format)
{
    if (!m_pdfDocument)
    {
        return;
    }

    QString title;
    QString extension;
    QString filter;
    QString progressText;
    switch (format)
    {
        case OfficeExportFormat::Word:
            title = tr("Export to Word");
            extension = QStringLiteral(".docx");
            filter = tr("Word Document (*.docx)");
            progressText = tr("Exporting to Word...");
            break;

        case OfficeExportFormat::Excel:
            title = tr("Export to Excel");
            extension = QStringLiteral(".xlsx");
            filter = tr("Excel Workbook (*.xlsx)");
            progressText = tr("Exporting to Excel...");
            break;

        case OfficeExportFormat::PowerPoint:
            title = tr("Export to PowerPoint");
            extension = QStringLiteral(".pptx");
            filter = tr("PowerPoint Presentation (*.pptx)");
            progressText = tr("Exporting to PowerPoint...");
            break;
    }

    const pdf::PDFSecurityHandler* securityHandler = m_pdfDocument->getStorage().getSecurityHandler();
    if (securityHandler && !securityHandler->isAllowed(pdf::PDFSecurityHandler::Permission::CopyContent))
    {
        QMessageBox::critical(m_mainWindow, title, tr("The document doesn't allow copying of its content."));
        return;
    }

    // Default file: the same name as the PDF, in the same folder
    QString defaultFileName = tr("Document") + extension;
    if (!m_fileInfo.originalFileName.isEmpty())
    {
        QFileInfo fileInfo(m_fileInfo.originalFileName);
        defaultFileName = fileInfo.dir().filePath(fileInfo.completeBaseName() + extension);
    }

    QString fileName = QFileDialog::getSaveFileName(m_mainWindow, title, defaultFileName, filter);
    if (fileName.isEmpty())
    {
        return;
    }

    if (!fileName.endsWith(extension, Qt::CaseInsensitive))
    {
        fileName += extension;
    }

    // The document is held by the shared pointer, so it stays valid during the export
    pdf::PDFDocumentPointer document = m_pdfDocument;
    const size_t pageCount = document->getCatalog()->getPageCount();
    std::vector<pdf::PDFInteger> pageIndices(pageCount, 0);
    std::iota(pageIndices.begin(), pageIndices.end(), pdf::PDFInteger(0));

    PDFExportToWordOperationControl operationControl;
    std::atomic<size_t> processedPages = 0;
    auto progressCallback = [&processedPages](size_t processed, size_t total) { Q_UNUSED(total); processedPages.store(processed); };

    std::function<pdf::PDFOperationResult()> exportFunction;
    switch (format)
    {
        case OfficeExportFormat::Word:
            exportFunction = [&operationControl, progressCallback, document, pageIndices, fileName]()
            {
                pdf::PDFDocxExporter exporter;
                exporter.setOperationControl(&operationControl);
                exporter.setProgressCallback(progressCallback);
                return exporter.exportDocument(document.data(), pageIndices, fileName);
            };
            break;

        case OfficeExportFormat::Excel:
            exportFunction = [&operationControl, progressCallback, document, pageIndices, fileName]()
            {
                pdf::PDFXlsxExporter exporter;
                exporter.setOperationControl(&operationControl);
                exporter.setProgressCallback(progressCallback);
                return exporter.exportDocument(document.data(), pageIndices, fileName);
            };
            break;

        case OfficeExportFormat::PowerPoint:
            exportFunction = [&operationControl, progressCallback, document, pageIndices, fileName]()
            {
                pdf::PDFPptxExporter exporter;
                exporter.setOperationControl(&operationControl);
                exporter.setProgressCallback(progressCallback);
                return exporter.exportDocument(document.data(), pageIndices, fileName);
            };
            break;
    }

    QProgressDialog progressDialog(progressText, tr("Cancel"), 0, int(pageCount), m_mainWindow);
    progressDialog.setWindowTitle(title);
    progressDialog.setWindowModality(Qt::WindowModal);
    progressDialog.setMinimumDuration(500);
    progressDialog.setValue(0);

    QFutureWatcher<QString> watcher;
    QEventLoop eventLoop;
    QTimer timer;
    timer.setInterval(100);

    connect(&watcher, &QFutureWatcher<QString>::finished, &eventLoop, &QEventLoop::quit);
    connect(&progressDialog, &QProgressDialog::canceled, &progressDialog, [&operationControl]() { operationControl.cancel(); });
    connect(&timer, &QTimer::timeout, &progressDialog, [&progressDialog, &processedPages]() { progressDialog.setValue(int(processedPages.load())); });

    watcher.setFuture(QtConcurrent::run([&exportFunction]() -> QString
    {
        pdf::PDFOperationResult result = exportFunction();
        return result ? QString() : result.getErrorMessage();
    }));

    timer.start();
    if (!watcher.isFinished())
    {
        eventLoop.exec();
    }
    timer.stop();
    progressDialog.reset();

    const QString errorMessage = watcher.result();
    if (operationControl.isOperationCancelled())
    {
        return;
    }

    if (!errorMessage.isEmpty())
    {
        QMessageBox::critical(m_mainWindow, title, tr("The document can't be exported: %1").arg(errorMessage));
        return;
    }

    if (QMessageBox::question(m_mainWindow, title, tr("The document was exported to %1.\n\nDo you want to open it now?").arg(QDir::toNativeSeparators(fileName))) == QMessageBox::Yes)
    {
        QDesktopServices::openUrl(QUrl::fromLocalFile(fileName));
    }
}

void PDFProgramController::onActionOptimizeTriggered()
{
    PDFOptimizeDocumentDialog dialog(m_pdfDocument.data(), m_mainWindow);

    if (dialog.exec() == QDialog::Accepted)
    {
        pdf::PDFDocumentPointer pointer(new pdf::PDFDocument(dialog.takeOptimizedDocument()));
        pdf::PDFModifiedDocument document(qMove(pointer), m_optionalContentActivity, pdf::PDFModifiedDocument::ModificationFlags(pdf::PDFModifiedDocument::Reset | pdf::PDFModifiedDocument::PreserveUndoRedo));
        onDocumentModified(qMove(document));
    }
}

void PDFProgramController::onActionOptimizeImagesTriggered()
{
    PDFOptimizeImagesDialog dialog(m_pdfDocument.data(), m_progress, m_mainWindow);

    if (dialog.exec() == QDialog::Accepted)
    {
        pdf::PDFDocumentPointer pointer(new pdf::PDFDocument(dialog.takeOptimizedDocument()));
        pdf::PDFModifiedDocument document(qMove(pointer), m_optionalContentActivity, pdf::PDFModifiedDocument::ModificationFlags(pdf::PDFModifiedDocument::Reset | pdf::PDFModifiedDocument::PreserveUndoRedo));
        onDocumentModified(qMove(document));
    }
}

void PDFProgramController::onActionSanitizeTriggered()
{
    PDFSanitizeDocumentDialog dialog(m_pdfDocument.data(), m_mainWindow);

    if (dialog.exec() == QDialog::Accepted)
    {
        pdf::PDFDocumentPointer pointer(new pdf::PDFDocument(dialog.takeSanitizedDocument()));
        pdf::PDFModifiedDocument document(qMove(pointer), m_optionalContentActivity, pdf::PDFModifiedDocument::ModificationFlags(pdf::PDFModifiedDocument::Reset | pdf::PDFModifiedDocument::PreserveUndoRedo));
        onDocumentModified(qMove(document));
    }
}

void PDFProgramController::onActionRemoveExternalLinksTriggered()
{
    if (!m_pdfDocument)
    {
        return;
    }

    pdf::PDFDocumentModifier modifier(m_pdfDocument.data());
    pdf::PDFDocumentBuilder* builder = modifier.getBuilder();
    builder->flattenPageTree();

    const pdf::PDFObjectStorage* storage = builder->getStorage();
    pdf::PDFDocumentDataLoaderDecorator loader(storage);

    std::vector<std::pair<pdf::PDFObjectReference, pdf::PDFObjectReference>> annotationsToRemove;
    std::vector<pdf::PDFObjectReference> pageReferences = builder->getPages();

    for (const pdf::PDFObjectReference pageReference : pageReferences)
    {
        const pdf::PDFObject& pageObject = storage->getObjectByReference(pageReference);
        const pdf::PDFDictionary* pageDictionary = storage->getDictionaryFromObject(pageObject);
        if (!pageDictionary)
        {
            continue;
        }

        std::vector<pdf::PDFObjectReference> annotationReferences = loader.readReferenceArrayFromDictionary(pageDictionary, "Annots");
        for (const pdf::PDFObjectReference& annotationReference : annotationReferences)
        {
            pdf::PDFAnnotationPtr annotation = pdf::PDFAnnotation::parse(storage, annotationReference);
            if (pdf::PDFAnnotation::isExternalLinkAnnotation(annotation.data()))
            {
                annotationsToRemove.emplace_back(pageReference, annotationReference);
            }
        }
    }

    if (annotationsToRemove.empty())
    {
        QMessageBox::information(m_mainWindow, QApplication::applicationDisplayName(), tr("No external link annotations found."));
        m_mainWindowInterface->setStatusBarMessage(tr("No external link annotations found."), 4000);
        return;
    }

    for (const auto& item : annotationsToRemove)
    {
        builder->removeAnnotation(item.first, item.second);
    }
    modifier.markAnnotationsChanged();

    if (modifier.finalize())
    {
        pdf::PDFModifiedDocument document(modifier.getDocument(), m_optionalContentActivity, modifier.getFlags());
        onDocumentModified(qMove(document));
    }

    QMessageBox::information(m_mainWindow, QApplication::applicationDisplayName(),
                             tr("External link annotations removed: %1.").arg(annotationsToRemove.size()));
    m_mainWindowInterface->setStatusBarMessage(tr("External link annotations removed: %1.").arg(annotationsToRemove.size()), 4000);
}

void PDFProgramController::onActionSheetLinksTriggered()
{
    if (!m_pdfDocument)
    {
        return;
    }

    commitPendingChanges();

    // Text of all pages is needed to find the sheet numbers and the references. The text
    // of the search is used (it is created only once), the window is not frozen meanwhile.
    pdf::PDFDrawWidgetProxy* proxy = m_pdfWidget->getDrawWidgetProxy();
    std::optional<pdf::PDFTextLayoutStorage> createdStorage;
    const pdf::PDFTextLayoutStorage* storage = pdf::PDFLongOperation::getTextLayouts(proxy, m_mainWindow, createdStorage);
    if (!storage)
    {
        return;
    }

    pdf::PDFSheetLinks::Sheets sheets;
    pdf::PDFLongOperation operation(m_mainWindow, tr("Sheet Links"), tr("Finding the sheet numbers..."));
    if (!operation.run([&]() { sheets = pdf::PDFSheetLinks::findSheets(m_pdfDocument.data(), *storage); }))
    {
        return;
    }

    QStringList pageLabels;
    for (size_t i = 0; i < sheets.size(); ++i)
    {
        pageLabels << pdf::PDFOCRPagePreparer::getPageLabel(m_pdfDocument.data(), pdf::PDFInteger(i));
    }

    const int existingLinks = pdf::PDFSheetLinks::getLinkCount(m_pdfDocument.data());
    PDFSheetLinksDialog dialog(m_pdfDocument.data(), storage, sheets, pageLabels, existingLinks, m_mainWindow);
    if (dialog.exec() != QDialog::Accepted || dialog.getLinks().empty())
    {
        return;
    }

    pdf::PDFDocumentModifier modifier(m_pdfDocument.data());
    pdf::PDFDocumentBuilder* builder = modifier.getBuilder();
    pdf::PDFSheetLinks::removeLinks(builder, m_pdfDocument.data());
    const int count = pdf::PDFSheetLinks::createLinks(builder, m_pdfDocument.data(), dialog.getLinks());
    modifier.markAnnotationsChanged();

    if (modifier.finalize())
    {
        pdf::PDFModifiedDocument document(modifier.getDocument(), m_optionalContentActivity, modifier.getFlags());
        onDocumentModified(qMove(document));
    }

    m_mainWindowInterface->setStatusBarMessage(tr("Sheet links created: %1.").arg(count), 4000);
}

void PDFProgramController::onActionRemoveSheetLinksTriggered()
{
    if (!m_pdfDocument)
    {
        return;
    }

    if (pdf::PDFSheetLinks::getLinkCount(m_pdfDocument.data()) == 0)
    {
        m_mainWindowInterface->setStatusBarMessage(tr("The document has no sheet links."), 4000);
        return;
    }

    pdf::PDFDocumentModifier modifier(m_pdfDocument.data());
    const int count = pdf::PDFSheetLinks::removeLinks(modifier.getBuilder(), m_pdfDocument.data());
    modifier.markAnnotationsChanged();

    if (modifier.finalize())
    {
        pdf::PDFModifiedDocument document(modifier.getDocument(), m_optionalContentActivity, modifier.getFlags());
        onDocumentModified(qMove(document));
    }

    m_mainWindowInterface->setStatusBarMessage(tr("Sheet links removed: %1.").arg(count), 4000);
}

void PDFProgramController::onActionNameSheetsTriggered()
{
    if (!m_pdfDocument)
    {
        return;
    }

    commitPendingChanges();

    // Text of all pages is needed to read the title blocks. The text of the search
    // is used, if it is ready, otherwise it is created now.
    pdf::PDFDrawWidgetProxy* proxy = m_pdfWidget->getDrawWidgetProxy();
    std::optional<pdf::PDFTextLayoutStorage> createdStorage;
    const pdf::PDFTextLayoutStorage* storage = proxy->getTextLayoutCompiler()->getTextLayoutStorage();

    QApplication::setOverrideCursor(Qt::WaitCursor);
    if (!storage)
    {
        pdf::PDFCMSPointer cms = proxy->getCMSManager()->getCurrentCMS();
        proxy->getFontCache()->setCacheShrinkEnabled(this, false);
        createdStorage = pdf::PDFRedactSearch::createTextLayouts(m_pdfDocument.data(), proxy->getFontCache(), proxy->getIccProfileCache(), cms.data(), proxy->getOptionalContentActivity(), proxy->getMeshQualitySettings());
        proxy->getFontCache()->setCacheShrinkEnabled(this, true);
        storage = &createdStorage.value();
    }
    const pdf::PDFSheetNames::SheetNames names = pdf::PDFSheetNames::findSheetNames(m_pdfDocument.data(), *storage);
    QApplication::restoreOverrideCursor();

    QStringList pageLabels;
    for (size_t i = 0; i < names.size(); ++i)
    {
        pageLabels << pdf::PDFOCRPagePreparer::getPageLabel(m_pdfDocument.data(), pdf::PDFInteger(i));
    }

    PDFSheetNamesDialog dialog(names, pageLabels, pdf::PDFSheetNames::getDefaultBookmarkMode(m_pdfDocument.data()), m_mainWindow);
    connect(&dialog, &PDFSheetNamesDialog::pageSelected, this, [proxy](pdf::PDFInteger pageIndex) { proxy->goToPage(pageIndex); });
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    const pdf::PDFSheetNames::SheetNames correctedNames = dialog.getSheetNames();
    pdf::PDFDocumentModifier modifier(m_pdfDocument.data());
    pdf::PDFSheetNames::apply(modifier.getBuilder(), m_pdfDocument.data(), correctedNames, dialog.getSettings());
    modifier.markReset();

    if (modifier.finalize())
    {
        pdf::PDFModifiedDocument document(modifier.getDocument(), m_optionalContentActivity, modifier.getFlags());
        onDocumentModified(qMove(document));
    }

    const qsizetype count = std::count_if(correctedNames.cbegin(), correctedNames.cend(), [](const pdf::PDFSheetNames::SheetName& name) { return !name.getName().isEmpty(); });
    m_mainWindowInterface->setStatusBarMessage(tr("Sheets named: %1.").arg(count), 4000);
}

bool PDFProgramController::canModifyPages() const
{
    if (!m_pdfDocument)
    {
        return false;
    }

    const pdf::PDFSecurityHandler* securityHandler = m_pdfDocument->getStorage().getSecurityHandler();
    return securityHandler->isAllowed(pdf::PDFSecurityHandler::Permission::Modify) ||
           securityHandler->isAllowed(pdf::PDFSecurityHandler::Permission::Assemble);
}

void PDFProgramController::applyPageTransform(const pdf::PDFPageTransform::Result& result, const QString& message)
{
    if (!result.isSuccess())
    {
        QMessageBox::information(m_mainWindow, QApplication::applicationDisplayName(), result.errorMessage);
        return;
    }

    pdf::PDFModifiedDocument document(pdf::PDFDocumentPointer(result.document), m_optionalContentActivity, result.flags);
    onDocumentModified(qMove(document));
    m_mainWindowInterface->setStatusBarMessage(message, 5000);
}

void PDFProgramController::onLevelPageRequested(pdf::PDFInteger pageIndex, QPointF first, QPointF second)
{
    if (!canModifyPages())
    {
        return;
    }

    commitPendingChanges();
    const pdf::PDFPageTransform::Result result = pdf::PDFPageTransform::level(m_pdfDocument.data(), pageIndex, first, second);
    applyPageTransform(result, tr("Drawing leveled: rotated by %1°, %2 markup(s) moved with it.").arg(QLocale().toString(result.angle, 'f', 2)).arg(result.movedMarkupCount));
}

void PDFProgramController::onCropAsNewPageRequested(pdf::PDFInteger pageIndex, QRectF pageRectangle)
{
    if (!canModifyPages())
    {
        return;
    }

    commitPendingChanges();
    bool ok = false;
    const QString name = QInputDialog::getText(m_mainWindow, tr("Crop as New Page"), tr("Name of the new page:"), QLineEdit::Normal,
                                               pdf::PDFPageTransform::getDefaultCropName(m_pdfDocument.data(), pageIndex), &ok);
    if (!ok)
    {
        return;
    }

    const pdf::PDFPageTransform::Result result = pdf::PDFPageTransform::cropAsNewPage(m_pdfDocument.data(), pageIndex, pageRectangle, name);
    applyPageTransform(result, tr("Page '%1' added after the sheet.").arg(name.trimmed().isEmpty() ? pdf::PDFPageTransform::getDefaultCropName(m_pdfDocument.data(), pageIndex) : name.trimmed()));
    if (result.isSuccess())
    {
        m_pdfWidget->getDrawWidgetProxy()->goToPage(result.pageIndex);
    }
}

void PDFProgramController::onWorkingAreaPicked(pdf::PDFInteger pageIndex, QRectF pageRectangle)
{
    m_workingArea->setArea(pageIndex, pageRectangle);
    m_workingArea->zoomToArea(pageIndex);
    m_mainWindow->statusBar()->showMessage(tr("Working area set. Use on All Pages applies it to the other sheets, Clear Area shows the whole sheets again."), 8000);
}

void PDFProgramController::onActionWorkingAreaAllPagesTriggered()
{
    const std::vector<pdf::PDFInteger> currentPages = m_pdfWidget->getDrawWidget()->getCurrentPages();
    for (pdf::PDFInteger pageIndex : currentPages)
    {
        const QRectF area = m_workingArea->getArea(pageIndex);
        if (!area.isEmpty())
        {
            m_workingArea->setAreaOfAllPages(pageIndex, area, true);
            return;
        }
    }

    QMessageBox::information(m_mainWindow, tr("Working Area"), tr("Drag a working area over the current sheet first, then it can be used on all pages."));
}

void PDFProgramController::updateWorkingAreaActions()
{
    const bool hasArea = m_workingArea && m_workingArea->hasAnyArea();
    m_actionManager->setEnabled(PDFActionManager::WorkingAreaAllPages, hasArea);
    m_actionManager->setEnabled(PDFActionManager::ClearWorkingArea, hasArea);
}

void PDFProgramController::onActionFlipPageTriggered(bool horizontal)
{
    if (!canModifyPages())
    {
        return;
    }

    // The sheet, which the user looks at, not a strip of the previous sheet at the top of the view
    const pdf::PDFInteger currentPage = m_pdfWidget->getDrawWidgetProxy()->getMostVisiblePage(m_pdfWidget->getDrawWidget()->getWidget()->rect());
    if (currentPage < 0)
    {
        return;
    }

    commitPendingChanges();
    const pdf::PDFPageTransform::Result result = pdf::PDFPageTransform::flip(m_pdfDocument.data(), currentPage, horizontal ? pdf::PDFPageTransform::Flip::Horizontal : pdf::PDFPageTransform::Flip::Vertical);
    applyPageTransform(result, horizontal ? tr("Page flipped horizontally.") : tr("Page flipped vertically."));
}

void PDFProgramController::onActionStitchSheetsTriggered()
{
    if (!m_pdfDocument || m_pdfDocument->getCatalog()->getPageCount() < 2)
    {
        return;
    }

    commitPendingChanges();

    // Matchline notes and sheet numbers are read from the text of the search
    pdf::PDFDrawWidgetProxy* proxy = m_pdfWidget->getDrawWidgetProxy();
    std::optional<pdf::PDFTextLayoutStorage> createdStorage;
    const pdf::PDFTextLayoutStorage* storage = pdf::PDFLongOperation::getTextLayouts(proxy, m_mainWindow, createdStorage);
    if (!storage)
    {
        return;
    }

    std::vector<pdf::PDFSheetStitchNote> notes;
    pdf::PDFSheetLinks::Sheets sheets;
    pdf::PDFLongOperation findOperation(m_mainWindow, tr("Stitch Sheets"), tr("Finding the matchlines..."));
    if (!findOperation.run([&]() { notes = pdf::PDFSheetStitch::findNotes(*storage); sheets = pdf::PDFSheetLinks::findSheets(m_pdfDocument.data(), *storage); }))
    {
        return;
    }

    const pdf::PDFInteger pageCount = pdf::PDFInteger(m_pdfDocument->getCatalog()->getPageCount());
    QStringList sheetNames = pdf::PDFMarkupsList::getSheetNames(m_pdfDocument.data());
    QStringList sheetNumbers;
    std::vector<QStringList> pageNotes(pageCount);
    for (pdf::PDFInteger i = 0; i < pageCount; ++i)
    {
        sheetNumbers << (i < pdf::PDFInteger(sheets.size()) ? sheets[i].number : QString());

        // Pages without a sheet name are shown by the sheet number found on them
        const QString defaultName = pdf::PDFTranslationContext::tr("Page %1").arg(i + 1);
        if (i < sheetNames.size() && (sheetNames[i].isEmpty() || sheetNames[i] == defaultName) && !sheetNumbers.back().isEmpty())
        {
            sheetNames[i] = QStringLiteral("%1 (%2)").arg(sheetNumbers.back(), defaultName);
        }
    }
    for (const pdf::PDFSheetStitchNote& note : notes)
    {
        if (note.pageIndex >= 0 && note.pageIndex < pageCount && !pageNotes[note.pageIndex].contains(note.referencedSheet))
        {
            pageNotes[note.pageIndex] << note.referencedSheet;
        }
    }

    if (notes.empty())
    {
        QMessageBox::information(m_mainWindow, tr("Stitch Sheets"), tr("No matchline notes (MATCHLINE - SEE SHEET C09.2) were found in the text of the sheets. "
                                                                       "Pick the matchlines in the sheets by Pick Matchlines. "
                                                                       "Sheets drawn by AutoCAD with the text as lines can get their notes by Recognize Text (drawing mode)."));
    }

    // Pages for the matchlines picked by the user: images of the pages and their geometry (created once for each page)
    pdf::PDFDocumentPointer document = m_pdfDocument;
    auto pickGeometries = std::make_shared<std::map<pdf::PDFInteger, pdf::PDFSheetStitchGeometry>>();
    PDFSheetStitchPickDialog::Provider provider;
    provider.renderPage = [document, proxy](pdf::PDFInteger pageIndex, int width, QTransform* pageToImage) -> QImage
    {
        const pdf::PDFPage* page = document->getCatalog()->getPage(pageIndex);
        if (!page)
        {
            return QImage();
        }

        const QSizeF pageSize = page->getRotatedMediaBox().size();
        const QSize imageSize(width, qMax(1, qRound(width * pageSize.height() / qMax(pageSize.width(), 1.0))));
        QImage image(imageSize, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);

        pdf::PDFCMSPointer cms = proxy->getCMSManager()->getCurrentCMS();
        pdf::PDFRenderer renderer(document.data(), proxy->getFontCache(), proxy->getIccProfileCache(), cms.data(), proxy->getOptionalContentActivity(),
                                  pdf::PDFRenderer::getDefaultFeatures(), proxy->getMeshQualitySettings());
        const QTransform matrix = pdf::PDFRenderer::createPagePointToDevicePointMatrix(page, QRectF(QPointF(0, 0), QSizeF(imageSize)));
        {
            QPainter painter(&image);
            renderer.render(&painter, matrix, size_t(pageIndex));
        }

        if (pageToImage)
        {
            *pageToImage = matrix;
        }
        return image;
    };
    provider.findLine = [document, proxy, pickGeometries](pdf::PDFInteger pageIndex, QPointF point, pdf::PDFReal tolerance) -> std::optional<QLineF>
    {
        auto it = pickGeometries->find(pageIndex);
        if (it == pickGeometries->end())
        {
            pdf::PDFCMSPointer cms = proxy->getCMSManager()->getCurrentCMS();
            it = pickGeometries->emplace(pageIndex, pdf::PDFSheetStitch::createGeometry(document.data(), pageIndex, proxy->getFontCache(), proxy->getIccProfileCache(),
                                                                                        cms.data(), proxy->getOptionalContentActivity(), proxy->getMeshQualitySettings())).first;
        }
        return pdf::PDFSheetStitch::findLineAt(it->second, point, tolerance);
    };

    std::vector<pdf::PDFInteger> currentPages = m_pdfWidget->getDrawWidget()->getCurrentPages();
    const pdf::PDFInteger currentPageIndex = !currentPages.empty() ? currentPages.front() : 0;
    const QFileInfo sourceFileInfo(m_fileInfo.originalFileName);
    const QString defaultFileName = !m_fileInfo.originalFileName.isEmpty() ? sourceFileInfo.dir().filePath(tr("%1 - Stitched.pdf").arg(sourceFileInfo.completeBaseName())) : QString();

    proxy->getFontCache()->setCacheShrinkEnabled(this, false);
    PDFSheetStitchDialog dialog(sheetNumbers, sheetNames, pageNotes, currentPageIndex, defaultFileName, m_fileInfo.originalFileName, provider, m_mainWindow);
    dialog.setOutputFileCheck([this](const QString& fileName, bool isReplaceConfirmed, QWidget* parent) { return checkOutputFile(fileName, isReplaceConfirmed, parent); });
    const int dialogResult = dialog.exec();
    proxy->getFontCache()->setCacheShrinkEnabled(this, true);
    if (dialogResult != QDialog::Accepted)
    {
        return;
    }

    const std::vector<pdf::PDFSheetStitch::LineJoin> pickedJoins = dialog.getPickedJoins();

    const std::vector<pdf::PDFInteger> pages = dialog.getPages();
    const QStringList numbers = dialog.getSheetNumbers();
    const QString fileName = dialog.getFileName();

    QStringList names;
    for (const pdf::PDFInteger pageIndex : pages)
    {
        names << (pageIndex < sheetNames.size() ? sheetNames[pageIndex] : QString());
    }

    // Geometry of the sheets is needed to find the matchlines and the lines crossing them
    pdf::PDFSheetStitchLayout layout;
    std::optional<pdf::PDFDocument> stitchedDocument;
    QString errorMessage;
    pdf::PDFLongOperation operation(m_mainWindow, tr("Stitch Sheets"), tr("Stitching the sheets..."));
    proxy->getFontCache()->setCacheShrinkEnabled(this, false);
    const bool finished = operation.run([&]()
    {
        pdf::PDFCMSPointer cms = proxy->getCMSManager()->getCurrentCMS();
        std::map<pdf::PDFInteger, pdf::PDFSheetStitchGeometry> geometries;
        operation.setMaximum(pdf::PDFInteger(pages.size()) + 1);
        for (const pdf::PDFInteger pageIndex : pages)
        {
            if (operation.isOperationCancelled())
            {
                return;
            }
            geometries[pageIndex] = pdf::PDFSheetStitch::createGeometry(m_pdfDocument.data(), pageIndex, proxy->getFontCache(), proxy->getIccProfileCache(),
                                                                        cms.data(), proxy->getOptionalContentActivity(), proxy->getMeshQualitySettings());
            operation.step();
        }

        const std::vector<pdf::PDFSheetStitchMatchline> matchlines = pdf::PDFSheetStitch::findMatchlines(notes, geometries);
        const std::vector<pdf::PDFSheetStitch::LineJoin> joins = pdf::PDFSheetStitch::mergeLineJoins(pdf::PDFSheetStitch::getLineJoins(pages, numbers, matchlines), pickedJoins);
        layout = pdf::PDFSheetStitch::createLayoutFromLines(m_pdfDocument.data(), pages, numbers, joins, geometries);
        for (size_t i = 0; i < layout.sheets.size() && i < size_t(names.size()); ++i)
        {
            if (!names[int(i)].isEmpty())
            {
                layout.sheets[i].name = names[int(i)];
            }
        }

        if (layout.isValid())
        {
            try
            {
                QStringList placedNames;
                for (const pdf::PDFSheetStitchSheet& sheet : layout.sheets)
                {
                    if (sheet.isPlaced)
                    {
                        placedNames << sheet.name;
                    }
                }
                stitchedDocument = pdf::PDFSheetStitch::createDocument(m_pdfDocument.data(), layout, m_fileInfo.originalFileName, tr("Stitched sheets %1").arg(placedNames.join(QStringLiteral(", "))));
            }
            catch (const pdf::PDFException& exception)
            {
                errorMessage = exception.getMessage();
            }
        }
        operation.step();
    });
    proxy->getFontCache()->setCacheShrinkEnabled(this, true);

    if (!finished)
    {
        return;
    }

    if (!errorMessage.isEmpty())
    {
        QMessageBox::critical(m_mainWindow, tr("Stitch Sheets"), errorMessage);
        return;
    }

    // Summary of the joins and of the sheets, which were not joined
    QStringList summary;
    for (const pdf::PDFSheetStitchJoin& join : layout.joins)
    {
        const QString nameA = layout.sheets[join.sheetA].name;
        const QString nameB = layout.sheets[join.sheetB].name;
        if (join.isUsed)
        {
            summary << (join.isAlignedByCrossings ? tr("%1 joined to %2 (aligned by %3 crossing lines)").arg(nameB, nameA).arg(join.crossingCount)
                                                  : tr("%1 joined to %2 (centers of the matchlines)").arg(nameB, nameA));
        }
        else if (layout.sheets[join.sheetA].isPlaced && layout.sheets[join.sheetB].isPlaced)
        {
            summary << tr("%1 and %2 checked, difference %3 mm").arg(nameA, nameB).arg(pdf::convertPDFPointToMM(join.misfit), 0, 'f', 1);
        }
    }
    for (const pdf::PDFSheetStitchSheet& sheet : layout.sheets)
    {
        if (!sheet.isPlaced)
        {
            summary << tr("%1 is not joined (no mutual matchline notes found)").arg(sheet.name);
        }
    }

    if (!stitchedDocument)
    {
        QMessageBox::warning(m_mainWindow, tr("Stitch Sheets"), tr("The sheets could not be joined by their matchlines.") + QStringLiteral("\n\n") + summary.join(QChar('\n')));
        return;
    }

    pdf::PDFDocumentWriter writer(nullptr);
    pdf::PDFOperationResult result = writer.write(fileName, &stitchedDocument.value(), true);
    if (!result)
    {
        QMessageBox::critical(m_mainWindow, tr("Stitch Sheets"), result.getErrorMessage());
        return;
    }

    m_mainWindowInterface->setStatusBarMessage(tr("Sheets stitched: %1 of %2. %3").arg(layout.getPlacedCount()).arg(layout.sheets.size()).arg(summary.join(QStringLiteral("; "))), 15000);
    requestOpenDocument(fileName);
}

void PDFProgramController::onActionWriteBackToSheetsTriggered()
{
    if (!m_pdfDocument)
    {
        return;
    }

    commitPendingChanges();

    const pdf::PDFSheetStitchInfo info = pdf::PDFSheetStitch::getStitchInfo(m_pdfDocument.data());
    if (!info.isValid())
    {
        QMessageBox::information(m_mainWindow, tr("Write Back to Sheets"), tr("The document is not a page of stitched sheets. Create it by Stitch Sheets first."));
        return;
    }

    // The markups go to the document of the sheets in its tab (undo is possible, the user saves it)
    PDFEditorTabWindow* tabWindow = nullptr;
    for (QWidget* widget = m_mainWindow; widget && !tabWindow; widget = widget->parentWidget())
    {
        tabWindow = qobject_cast<PDFEditorTabWindow*>(widget);
    }

    if (!tabWindow)
    {
        QMessageBox::information(m_mainWindow, tr("Write Back to Sheets"), tr("The markups can be written back to the sheets only in the editor."));
        return;
    }

    QString sourceFileName = info.sourceFileName;
    if (sourceFileName.isEmpty() || !QFileInfo::exists(sourceFileName))
    {
        const QString directory = QFileInfo(m_fileInfo.originalFileName).absolutePath();
        sourceFileName = QFileDialog::getOpenFileName(m_mainWindow, tr("Document with the Sheets"), directory, tr("Portable Document (*.pdf)"));
        if (sourceFileName.isEmpty())
        {
            return;
        }
    }

    const pdf::PDFDocumentPointer stitchedDocument = m_pdfDocument;
    const QString stitchedFileName = QFileInfo(m_fileInfo.originalFileName).fileName();
    tabWindow->openDocument(sourceFileName, [stitchedDocument, stitchedFileName](PDFEditorMainWindow* editor)
    {
        PDFProgramController* programController = editor->getProgramController();
        pdf::PDFDocument* document = programController->getDocument();
        if (!document)
        {
            return;
        }

        pdf::PDFSheetStitchWriteBack result;
        QString errorMessage;
        pdf::PDFLongOperation operation(editor, tr("Write Back to Sheets"), tr("Writing the markups to the sheets..."));
        if (!operation.run([&]()
        {
            try
            {
                result = pdf::PDFSheetStitch::writeBack(stitchedDocument.data(), document);
            }
            catch (const pdf::PDFException& exception)
            {
                errorMessage = exception.getMessage();
            }
        }))
        {
            return;
        }

        if (!errorMessage.isEmpty())
        {
            QMessageBox::critical(editor, tr("Write Back to Sheets"), errorMessage);
            return;
        }

        if (result.document)
        {
            programController->onDocumentModified(pdf::PDFModifiedDocument(result.document, programController->getOptionalContentActivity(), pdf::PDFModifiedDocument::Annotation));
        }

        QStringList lines;
        lines << tr("%1 markups of %2 written to %3 sheets.").arg(result.markupCount).arg(stitchedFileName).arg(result.pageIndices.size());
        if (result.splitCount > 0)
        {
            lines << tr("%1 markups crossing a matchline were split into the parts of the sheets.").arg(result.splitCount);
        }
        if (result.removedCount > 0)
        {
            lines << tr("%1 markups of the previous write back were replaced.").arg(result.removedCount);
        }
        if (result.skippedCount > 0)
        {
            lines << tr("%1 markups outside of the sheets were left out.").arg(result.skippedCount);
        }
        lines << tr("Save the document to keep the markups.");
        QMessageBox::information(editor, tr("Write Back to Sheets"), lines.join(QChar('\n')));
    });
}

void PDFProgramController::onActionCompareDocumentsTriggered()
{
    // Unsaved changes of the open document are compared as they are (the document
    // in the memory is used), only the Diff application needs the saved file
    const QString openFileName = m_pdfDocument ? m_fileInfo.originalFileName : QString();
    PDFVisualCompareDialog dialog(m_pdfDocument.data(), openFileName, m_mainWindow);
    dialog.setOutputFileCheck([this](const QString& fileName, bool isReplaceConfirmed, QWidget* parent) { return checkOutputFile(fileName, isReplaceConfirmed, parent); });
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    const pdf::PDFVisualCompareResult& result = dialog.getResult();
    const QString message = tr("Comparison finished: %1 changes on %2 of %3 compared pages.").arg(result.getChangeCount()).arg(result.getChangedPageCount()).arg(result.pages.size());
    m_mainWindowInterface->setStatusBarMessage(message, 10000);

    if (dialog.isOpenReportRequested())
    {
        requestOpenDocument(dialog.getReportFileName());
    }
}

void PDFProgramController::onActionReplaceSheetsTriggered()
{
    if (!m_pdfDocument || m_pdfDocument->getCatalog()->getPageCount() == 0)
    {
        return;
    }

    std::vector<pdf::PDFInteger> currentPages = m_pdfWidget->getDrawWidget()->getCurrentPages();
    const pdf::PDFInteger currentPageIndex = !currentPages.empty() ? currentPages.front() : 0;

    PDFSheetReplaceDialog dialog(m_pdfDocument.data(), currentPageIndex, m_mainWindow);
    dialog.setDocumentFileName(m_fileInfo.originalFileName);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    const pdf::PDFSheetReplaceResult& result = dialog.getResult();
    if (result.document)
    {
        onDocumentModified(pdf::PDFModifiedDocument(result.document, m_optionalContentActivity, result.flags));
    }
    m_mainWindowInterface->setStatusBarMessage(dialog.getResultSummary(), 10000);
}

void PDFProgramController::onActionRevisionChangesTriggered()
{
    if (!m_pdfDocument)
    {
        return;
    }

    if (!m_revisionChangesDialog)
    {
        const QString title = !m_fileInfo.fileName.isEmpty() ? m_fileInfo.fileName : QFileInfo(m_fileInfo.originalFileName).fileName();
        m_revisionChangesDialog = new PDFRevisionChangesDialog(m_pdfWidget->getDrawWidgetProxy(), title, m_mainWindow);
        m_revisionChangesDialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(m_revisionChangesDialog, &PDFRevisionChangesDialog::documentModified, this, &PDFProgramController::onDocumentModified);
        m_revisionChangesDialog->setDocument(m_pdfDocument.data());
    }

    m_revisionChangesDialog->show();
    m_revisionChangesDialog->raise();
    m_revisionChangesDialog->activateWindow();
}

void PDFProgramController::onActionHeaderFooterTriggered()
{
    addPageStamp(int(PDFPageStampDialog::Mode::HeaderFooter));
}

void PDFProgramController::onActionBatesNumberingTriggered()
{
    addPageStamp(int(PDFPageStampDialog::Mode::Bates));
}

void PDFProgramController::onActionWatermarkTriggered()
{
    addPageStamp(int(PDFPageStampDialog::Mode::Watermark));
}

void PDFProgramController::addPageStamp(int mode)
{
    if (!m_pdfDocument || m_pdfDocument->getCatalog()->getPageCount() == 0)
    {
        return;
    }

    std::vector<pdf::PDFInteger> currentPages = m_pdfWidget->getDrawWidget()->getCurrentPages();
    const pdf::PDFInteger currentPageIndex = !currentPages.empty() ? currentPages.front() : 0;
    const QString fileName = !m_fileInfo.fileName.isEmpty() ? m_fileInfo.fileName : QFileInfo(m_fileInfo.originalFileName).fileName();

    PDFPageStampDialog dialog(static_cast<PDFPageStampDialog::Mode>(mode), m_pdfDocument.data(), currentPageIndex, fileName, m_mainWindow);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    // Stamps are added on a worker thread, the window is not frozen on large documents
    pdf::PDFPageStamper::Result result;
    std::function<pdf::PDFPageStamper::Result(void)> applyFunction = dialog.createApplyFunction();
    pdf::PDFLongOperation operation(m_mainWindow, dialog.windowTitle(), tr("Stamping the pages..."));
    if (!operation.run([&]() { result = applyFunction(); }))
    {
        return;
    }

    if (!result.isSuccess())
    {
        QMessageBox::critical(m_mainWindow, dialog.windowTitle(), result.errorMessage);
        return;
    }

    if (result.document)
    {
        onDocumentModified(pdf::PDFModifiedDocument(result.document, m_optionalContentActivity, result.flags));
    }

    QString message = tr("Pages stamped: %1.").arg(result.pageCount);
    if (!result.firstBatesNumber.isEmpty())
    {
        message = tr("Bates numbers %1 to %2 added. The next document continues with the number %3.").arg(result.firstBatesNumber, result.lastBatesNumber).arg(result.nextBatesNumber);
        QMessageBox::information(m_mainWindow, dialog.windowTitle(), message);
    }
    m_mainWindowInterface->setStatusBarMessage(message, 5000);
}

void PDFProgramController::onActionRemoveStampsTriggered()
{
    if (!m_pdfDocument)
    {
        return;
    }

    const pdf::PDFInteger headerFooterPages = pdf::PDFPageStamper::getStampedPageCount(m_pdfDocument.data(), pdf::PDFPageStamper::HeaderFooter);
    const pdf::PDFInteger batesPages = pdf::PDFPageStamper::getStampedPageCount(m_pdfDocument.data(), pdf::PDFPageStamper::Bates);
    const pdf::PDFInteger watermarkPages = pdf::PDFPageStamper::getStampedPageCount(m_pdfDocument.data(), pdf::PDFPageStamper::Watermark);
    if (headerFooterPages == 0 && batesPages == 0 && watermarkPages == 0)
    {
        QMessageBox::information(m_mainWindow, QApplication::applicationDisplayName(), tr("The document has no headers, footers, Bates numbers or watermarks added by this application."));
        return;
    }

    QMessageBox messageBox(QMessageBox::Question, tr("Remove Headers, Footers and Watermarks"),
                           tr("Headers and footers are on %1 pages, Bates numbers on %2 pages, watermarks on %3 pages. Which of them do you want to remove?").arg(headerFooterPages).arg(batesPages).arg(watermarkPages),
                           QMessageBox::NoButton, m_mainWindow);
    QPushButton* allButton = messageBox.addButton(tr("All"), QMessageBox::AcceptRole);
    QPushButton* headerFooterButton = headerFooterPages > 0 ? messageBox.addButton(tr("Headers and Footers"), QMessageBox::AcceptRole) : nullptr;
    QPushButton* batesButton = batesPages > 0 ? messageBox.addButton(tr("Bates Numbers"), QMessageBox::AcceptRole) : nullptr;
    QPushButton* watermarkButton = watermarkPages > 0 ? messageBox.addButton(tr("Watermarks"), QMessageBox::AcceptRole) : nullptr;
    messageBox.addButton(QMessageBox::Cancel);
    messageBox.setDefaultButton(allButton);
    messageBox.exec();

    pdf::PDFPageStamper::StampKinds kinds = pdf::PDFPageStamper::None;
    if (messageBox.clickedButton() == allButton)
    {
        kinds = pdf::PDFPageStamper::AllKinds;
    }
    else if (headerFooterButton && messageBox.clickedButton() == headerFooterButton)
    {
        kinds = pdf::PDFPageStamper::HeaderFooter;
    }
    else if (batesButton && messageBox.clickedButton() == batesButton)
    {
        kinds = pdf::PDFPageStamper::Bates;
    }
    else if (watermarkButton && messageBox.clickedButton() == watermarkButton)
    {
        kinds = pdf::PDFPageStamper::Watermark;
    }

    if (kinds == pdf::PDFPageStamper::None)
    {
        return;
    }

    pdf::PDFPageStamper::Result result;
    pdf::PDFLongOperation operation(m_mainWindow, tr("Remove Headers, Footers and Watermarks"), tr("Removing the stamps..."));
    if (!operation.run([&]() { result = pdf::PDFPageStamper::removeStamps(m_pdfDocument.data(), kinds, { }); }))
    {
        return;
    }
    if (!result.isSuccess())
    {
        QMessageBox::critical(m_mainWindow, QApplication::applicationDisplayName(), result.errorMessage);
        return;
    }

    if (result.document)
    {
        onDocumentModified(pdf::PDFModifiedDocument(result.document, m_optionalContentActivity, result.flags));
    }
    m_mainWindowInterface->setStatusBarMessage(tr("Stamps removed: %1 (pages: %2).").arg(result.removedStampCount).arg(result.pageCount), 5000);
}

void PDFProgramController::onActionPageGeometryTriggered()
{
    if (!m_pdfDocument)
    {
        return;
    }

    pdf::PDFPageGeometryDialog dialog(m_mainWindow);
    dialog.setPageCount(m_pdfDocument->getCatalog()->getPageCount());

    const pdf::PDFInteger currentPage = m_pdfWidget->getDrawWidgetProxy()->getMostVisiblePage(m_pdfWidget->getDrawWidget()->getWidget()->rect());
    if (currentPage >= 0)
    {
        pdf::PDFPageGeometrySettings settings = dialog.getSettings();
        settings.pageRange = QString::number(currentPage + 1);
        dialog.setSettings(settings);
    }

    if (dialog.exec() == QDialog::Accepted)
    {
        pdf::PDFDocument updatedDocument = *m_pdfDocument;
        pdf::PDFModifiedDocument::ModificationFlags flags;
        const pdf::PDFOperationResult result = pdf::PDFPageGeometry::apply(&updatedDocument, dialog.getSettings(), &flags);
        if (!result)
        {
            QMessageBox::critical(m_mainWindow, tr("Error"), result.getErrorMessage());
            return;
        }

        if (updatedDocument != *m_pdfDocument)
        {
            pdf::PDFDocumentPointer pointer(new pdf::PDFDocument(std::move(updatedDocument)));
            onDocumentModified(pdf::PDFModifiedDocument(std::move(pointer), m_optionalContentActivity, flags));
        }
    }
}

void PDFProgramController::onActionRecognizeTextTriggered()
{
    if (!m_pdfDocument || m_pdfDocument->getCatalog()->getPageCount() == 0)
    {
        return;
    }

    auto cms = m_CMSManager->getCurrentCMS();
    const pdf::PDFSecurityHandler* securityHandler = m_pdfDocument->getStorage().getSecurityHandler();

    PDFOCRDocumentDialog::Context context;
    context.document = m_pdfDocument.data();
    context.proxy = m_pdfWidget->getDrawWidgetProxy();
    context.cms = cms.data();
    context.progress = m_progress;
    context.visiblePages = m_pdfWidget->getDrawWidget()->getCurrentPages();
    context.fileName = m_fileInfo.absoluteFilePath.isEmpty() ? m_fileInfo.originalFileName : m_fileInfo.absoluteFilePath;
    context.canModify = securityHandler->isAllowed(pdf::PDFSecurityHandler::Permission::Modify);
    context.canCopyContent = securityHandler->isAllowed(pdf::PDFSecurityHandler::Permission::CopyContent);
    context.hasSignatures = !m_signatures.empty();
    context.isEncrypted = securityHandler->getMode() != pdf::EncryptionMode::None;
    context.certificationPermissions = PDFOCRDocumentDialog::getCertificationPermissions(m_pdfDocument.data());

    PDFOCRDocumentDialog dialog(context, m_mainWindow);
    if (dialog.exec() == QDialog::Accepted && dialog.hasModifiedDocument())
    {
        // Single atomic change of the document and a single undo/redo step. The text
        // layouts, the search results and the page cache are invalidated by the flag.
        pdf::PDFModifiedDocument document(dialog.takeModifiedDocument(), m_optionalContentActivity, pdf::PDFModifiedDocument::ModificationFlags(pdf::PDFModifiedDocument::PageContents));
        onDocumentModified(qMove(document));
    }
}

void PDFProgramController::onActionPrepareScannedPagesTriggered()
{
    if (!m_pdfDocument || m_pdfDocument->getCatalog()->getPageCount() == 0)
    {
        return;
    }

    auto cms = m_CMSManager->getCurrentCMS();
    const std::vector<pdf::PDFInteger> currentPages = m_pdfWidget->getDrawWidget()->getCurrentPages();

    PDFScanPreparationDialog::Context context;
    context.document = m_pdfDocument.data();
    context.proxy = m_pdfWidget->getDrawWidgetProxy();
    context.cms = cms.data();
    context.hasSignatures = !m_signatures.empty();
    context.currentPage = currentPages.empty() ? 0 : currentPages.front();

    PDFScanPreparationDialog dialog(context, m_mainWindow);
    if (dialog.exec() == QDialog::Accepted && dialog.hasResultDocument())
    {
        // The number of the pages can change, the whole document is reset (single undo step)
        pdf::PDFModifiedDocument document(dialog.takeResultDocument(), m_optionalContentActivity, pdf::PDFModifiedDocument::ModificationFlags(pdf::PDFModifiedDocument::Reset | pdf::PDFModifiedDocument::PreserveUndoRedo));
        onDocumentModified(qMove(document));
    }
}

void PDFProgramController::onActionBatchRecognizeTextTriggered()
{
    // The files are recognized into copies, the current document is not changed
    PDFOCRBatchDialog dialog(m_mainWindow);
    if (dialog.exec() == QDialog::Accepted && !dialog.getDocumentToOpen().isEmpty())
    {
        requestOpenDocument(dialog.getDocumentToOpen());
    }
}

void PDFProgramController::onActionBatchProcessingTriggered()
{
    // The files are processed into new files, the current document is not changed
    PDFBatchProcessingDialog dialog(m_mainWindow);
    if (dialog.exec() == QDialog::Accepted && !dialog.getDocumentToOpen().isEmpty())
    {
        requestOpenDocument(dialog.getDocumentToOpen());
    }
}

void PDFProgramController::onActionCreateDocumentTriggered()
{
    createDocumentFromFiles(QStringList());
}

void PDFProgramController::onActionCreateDocumentFromSnapshotTriggered()
{
    const QMimeData* mimeData = QApplication::clipboard()->mimeData(QClipboard::Clipboard);
    if (!mimeData || !mimeData->hasFormat(pdf::PDFVectorSnapshot::getMimeType()))
    {
        createDocumentFromSnapshot(QString());
        return;
    }

    QString directory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (!m_fileInfo.originalFileName.isEmpty())
    {
        directory = QFileInfo(m_fileInfo.originalFileName).absolutePath();
    }

    const QString fileName = QFileDialog::getSaveFileName(m_mainWindow, tr("New PDF from Snapshot"), QDir(directory).absoluteFilePath(tr("Snapshot.pdf")), tr("Portable Document (*.pdf);;All files (*.*)"));
    if (!fileName.isEmpty() && checkOutputFile(fileName, true, m_mainWindow))
    {
        createDocumentFromSnapshot(fileName);
    }
}

bool PDFProgramController::createDocumentFromSnapshot(const QString& fileName)
{
    const QMimeData* mimeData = QApplication::clipboard()->mimeData(QClipboard::Clipboard);
    const QByteArray data = mimeData ? mimeData->data(pdf::PDFVectorSnapshot::getMimeType()) : QByteArray();
    if (!pdf::PDFVectorSnapshot::isValid(pdf::PDFVectorSnapshot::deserialize(data)))
    {
        QMessageBox::information(m_mainWindow, tr("New PDF from Snapshot"), tr("The clipboard holds no snapshot. Choose Snapshot on the Home tab and drag a rectangle around a region of a page first."));
        return false;
    }

    QFile file(fileName);
    if (!file.open(QFile::WriteOnly | QFile::Truncate) || file.write(data) != data.size())
    {
        QMessageBox::critical(m_mainWindow, tr("New PDF from Snapshot"), tr("Can't write the file '%1': %2").arg(QDir::toNativeSeparators(fileName), file.errorString()));
        return false;
    }
    file.close();

    requestOpenDocument(fileName);
    return true;
}

void PDFProgramController::createDocumentFromFiles(const QStringList& files)
{
    // The new document is written into a new file, the current document is not changed
    PDFCreateDocumentDialog dialog(m_mainWindow);
    dialog.setOutputFileCheck([this](const QString& fileName, bool isReplaceConfirmed, QWidget* parent) { return checkOutputFile(fileName, isReplaceConfirmed, parent); });
    dialog.addFiles(files);
    if (dialog.exec() == QDialog::Accepted && !dialog.getCreatedFile().isEmpty())
    {
        requestOpenDocument(dialog.getCreatedFile());

        if (!dialog.getWarnings().isEmpty())
        {
            QMessageBox::warning(m_mainWindow, tr("Create PDF from Files"), tr("The PDF file was created, but check it:") + QStringLiteral("\n\n") + dialog.getWarnings().join(QStringLiteral("\n\n")));
        }
    }
}

void PDFProgramController::onActionManageOCRLanguagesTriggered()
{
    PDFOCRLanguagesDialog dialog(nullptr, m_mainWindow);
    dialog.exec();
}

void PDFProgramController::onActionMakeSearchableTriggered()
{
    if (!m_pdfDocument || m_pdfDocument->getCatalog()->getPageCount() == 0)
    {
        return;
    }

    if (!m_makeSearchable)
    {
        m_makeSearchable = new PDFOCRMakeSearchable(m_mainWindow, [this]() { return m_pdfDocument; }, this);
        connect(m_makeSearchable, &PDFOCRMakeSearchable::documentReady, this, [this](pdf::PDFDocumentPointer document)
        {
            // Single change of the document and a single undo/redo step, like the dialog Recognize Text
            onDocumentModified(pdf::PDFModifiedDocument(std::move(document), m_optionalContentActivity, pdf::PDFModifiedDocument::ModificationFlags(pdf::PDFModifiedDocument::PageContents)));
        });
        connect(m_makeSearchable, &PDFOCRMakeSearchable::runningChanged, this, &PDFProgramController::updateActionsAvailability);
    }

    // The recognition runs in the background, the document can be viewed and edited meanwhile
    const QString fileName = m_fileInfo.absoluteFilePath.isEmpty() ? m_fileInfo.originalFileName : m_fileInfo.absoluteFilePath;
    m_makeSearchable->start(fileName, m_CMSManager->getCurrentCMS());
}

void PDFProgramController::onActionCreateBitonalDocumentTriggered()
{
    auto cms = m_CMSManager->getCurrentCMS();
    PDFCreateBitonalDocumentDialog dialog(m_pdfDocument.data(), m_pdfWidget->getDrawWidgetProxy(), cms.data(), m_progress, m_mainWindow);

    if (dialog.exec() == QDialog::Accepted)
    {
        pdf::PDFDocumentPointer pointer(new pdf::PDFDocument(dialog.takeBitonaldDocument()));
        pdf::PDFModifiedDocument document(qMove(pointer), m_optionalContentActivity, pdf::PDFModifiedDocument::ModificationFlags(pdf::PDFModifiedDocument::Reset | pdf::PDFModifiedDocument::PreserveUndoRedo));
        onDocumentModified(qMove(document));
    }
}

void PDFProgramController::onActionEncryptionTriggered()
{
    auto queryPassword = [this](bool* ok)
    {
        QString result;
        *ok = false;
        onQueryPasswordRequest(&result, ok);
        return result;
    };

    // Check that we have owner access to the document
    const pdf::PDFSecurityHandler* securityHandler =  m_pdfDocument->getStorage().getSecurityHandler();
    pdf::PDFSecurityHandler::AuthorizationResult authorizationResult = securityHandler->getAuthorizationResult();
    if (authorizationResult != pdf::PDFSecurityHandler::AuthorizationResult::OwnerAuthorized &&
        authorizationResult != pdf::PDFSecurityHandler::AuthorizationResult::NoAuthorizationRequired)
    {
        // Jakub Melka: we must authorize as owner, otherwise we can't continue,
        // because we don't have sufficient permissions.
        pdf::PDFSecurityHandlerPointer clonedSecurityHandler(securityHandler->clone());
        authorizationResult = clonedSecurityHandler->authenticate(queryPassword, true);

        if (authorizationResult != pdf::PDFSecurityHandler::AuthorizationResult::OwnerAuthorized)
        {
            QMessageBox::critical(m_mainWindow, QApplication::applicationDisplayName(), tr("Permission to change document security is denied."));
            return;
        }

        pdf::PDFObjectStorage storage = m_pdfDocument->getStorage();
        storage.setSecurityHandler(qMove(clonedSecurityHandler));

        pdf::PDFDocumentPointer pointer(new pdf::PDFDocument(qMove(storage), m_pdfDocument->getInfo()->version, QByteArray()));
        pdf::PDFModifiedDocument document(qMove(pointer), m_optionalContentActivity, pdf::PDFModifiedDocument::Authorization);
        onDocumentModified(qMove(document));
    }

    PDFEncryptionSettingsDialog dialog(m_pdfDocument->getIdPart(0), m_mainWindow);
    if (dialog.exec() == QDialog::Accepted)
    {
        pdf::PDFSecurityHandlerPointer updatedSecurityHandler = dialog.getUpdatedSecurityHandler();

        if (!updatedSecurityHandler)
        {
            QMessageBox::critical(m_mainWindow, QApplication::applicationDisplayName(), tr("Failed to create security handler."));
            return;
        }

        // Jakub Melka: If we changed encryption (password), recheck, that user doesn't
        // forgot (or accidentally entered wrong) password. So, we require owner authentization
        // to continue.
        switch (updatedSecurityHandler->getMode())
        {
            case pdf::EncryptionMode::Standard:
            {
                if (updatedSecurityHandler->authenticate(queryPassword, true) != pdf::PDFSecurityHandler::AuthorizationResult::OwnerAuthorized)
                {
                    QMessageBox::critical(m_mainWindow, QApplication::applicationDisplayName(), tr("Reauthorization is required to change document encryption."));
                    return;
                }

                break;
            }

            case pdf::EncryptionMode::PublicKey:
            {
                if (updatedSecurityHandler->authenticate(queryPassword, false) != pdf::PDFSecurityHandler::AuthorizationResult::UserAuthorized)
                {
                    QMessageBox::critical(m_mainWindow, QApplication::applicationDisplayName(), tr("Reauthorization is required to change document encryption."));
                    return;
                }

                break;
            }

            case pdf::EncryptionMode::None:
                break;

            default:
                Q_ASSERT(false);
                break;
        }

        pdf::PDFDocumentBuilder builder(m_pdfDocument.data());
        builder.setSecurityHandler(qMove(updatedSecurityHandler));

        pdf::PDFDocumentPointer pointer(new pdf::PDFDocument(builder.build()));
        pdf::PDFModifiedDocument document(qMove(pointer), m_optionalContentActivity, pdf::PDFModifiedDocument::Reset);
        onDocumentModified(qMove(document));
    }
}

void PDFProgramController::onActionFitPageTriggered()
{
    m_pdfWidget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
}

void PDFProgramController::onActionFitWidthTriggered()
{
    m_pdfWidget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::ZoomFitWidth);
}

void PDFProgramController::onActionFitHeightTriggered()
{
    m_pdfWidget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::ZoomFitHeight);
}

void PDFProgramController::onActionRenderingErrorsTriggered()
{
    pdf::PDFRenderingErrorsWidget renderingErrorsDialog(m_mainWindow, m_pdfWidget);
    renderingErrorsDialog.exec();
}

void PDFProgramController::updateMagnifierToolSettings()
{
    if (m_toolManager)
    {
        pdf::PDFMagnifierTool* magnifierTool = m_toolManager->getMagnifierTool();
        magnifierTool->setMagnifierSize(pdf::PDFWidgetUtils::scaleDPI_x(m_mainWindow, m_settings->getSettings().m_magnifierSize));
        magnifierTool->setMagnifierZoom(m_settings->getSettings().m_magnifierZoom);
    }
}

void PDFProgramController::updateUndoRedoSettings()
{
    if (m_undoRedoManager)
    {
        const PDFViewerSettings::Settings& settings = m_settings->getSettings();
        m_undoRedoManager->setMaximumSteps(settings.m_maximumUndoSteps, settings.m_maximumRedoSteps);
    }
}

void PDFProgramController::updateUndoRedoActions()
{
    if (m_undoRedoManager)
    {
        // Jakub Melka: while a page content scene of a plugin is active, the plugin has
        // its own undo history bound to the same shortcuts. The document undo/redo is
        // turned off, so the shortcuts are not ambiguous and the document is not changed
        // behind the back of the editor.
        const bool isSceneActive = m_pdfWidget && m_pdfWidget->isAnySceneActive(nullptr);
        const bool isBusy = (m_futureWatcher && m_futureWatcher->isRunning()) || m_isBusy || isSceneActive;
        const bool canUndo = !isBusy && m_undoRedoManager->canUndo();
        const bool canRedo = !isBusy && m_undoRedoManager->canRedo();

        m_actionManager->setEnabled(PDFActionManager::Undo, canUndo);
        m_actionManager->setEnabled(PDFActionManager::Redo, canRedo);
    }
    else
    {
        m_actionManager->setEnabled(PDFActionManager::Undo, false);
        m_actionManager->setEnabled(PDFActionManager::Redo, false);
    }
}

void PDFProgramController::onQueryPasswordRequest(QString* password, bool* ok)
{
    *password = QInputDialog::getText(m_mainWindow, tr("Encrypted document"), tr("Enter password to access document content"), QLineEdit::Password, QString(), ok);
}

void PDFProgramController::onActionPageLayoutSinglePageTriggered()
{
    setPageLayout(pdf::PageLayout::SinglePage);
}

void PDFProgramController::onActionPageLayoutContinuousTriggered()
{
    setPageLayout(pdf::PageLayout::OneColumn);
}

void PDFProgramController::onActionPageLayoutTwoPagesTriggered()
{
    setPageLayout(m_actionManager->getAction(PDFActionManager::PageLayoutFirstPageOnRightSide)->isChecked() ? pdf::PageLayout::TwoPagesRight : pdf::PageLayout::TwoPagesLeft);
}

void PDFProgramController::onActionPageLayoutTwoColumnsTriggered()
{
    setPageLayout(m_actionManager->getAction(PDFActionManager::PageLayoutFirstPageOnRightSide)->isChecked() ? pdf::PageLayout::TwoColumnRight : pdf::PageLayout::TwoColumnLeft);
}

void PDFProgramController::onActionFullscreenModeTriggered(bool checked)
{
    if (checked)
    {
        enterFullscreenMode();
    }
    else
    {
        leaveFullscreenMode();
    }
}

void PDFProgramController::onActionFirstPageOnRightSideTriggered()
{
    switch (m_pdfWidget->getDrawWidgetProxy()->getPageLayout())
    {
        case pdf::PageLayout::SinglePage:
        case pdf::PageLayout::OneColumn:
            break;

        case pdf::PageLayout::TwoColumnLeft:
        case pdf::PageLayout::TwoColumnRight:
            onActionPageLayoutTwoColumnsTriggered();
            break;

        case pdf::PageLayout::TwoPagesLeft:
        case pdf::PageLayout::TwoPagesRight:
            onActionPageLayoutTwoPagesTriggered();
            break;

        default:
            Q_ASSERT(false);
    }
}

void PDFProgramController::onActionFindTriggered()
{
    if (m_toolManager)
    {
        m_toolManager->setActiveTool(m_toolManager->getFindTextTool());
    }
}

void PDFProgramController::readSettings(Settings settingsFlags)
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());

    if (settingsFlags.testFlag(WindowSettings))
    {
        // A main window in a tab of a window with several documents has
        // no geometry of its own, the window with the tabs keeps it.
        QByteArray geometry = m_mainWindow->isWindow() ? settings.value("geometry", QByteArray()).toByteArray() : QByteArray();
        if (!m_mainWindow->isWindow())
        {
            // Nothing to do, the geometry is given by the tab
        }
        else if (geometry.isEmpty())
        {
            QRect availableGeometry = QApplication::primaryScreen()->availableGeometry();
            QRect windowRect(0, 0, availableGeometry.width() / 2, availableGeometry.height() / 2);
            windowRect = windowRect.translated(availableGeometry.center() - windowRect.center());
            m_mainWindow->setGeometry(windowRect);
        }
        else
        {
            m_mainWindow->restoreGeometry(geometry);
        }

        QByteArray state = settings.value("windowState", QByteArray()).toByteArray();
        if (!state.isEmpty())
        {
            m_mainWindow->restoreState(state);
        }
    }

    if (settingsFlags.testFlag(GeneralSettings))
    {
        m_settings->readSettings(settings, m_CMSManager->getDefaultSettings());
        m_CMSManager->setSettings(m_settings->getColorManagementSystemSettings());

        if (m_textToSpeech)
        {
            m_textToSpeech->setSettings(m_settings);
        }

        if (m_formManager)
        {
            m_formManager->setAppearanceFlags(m_settings->getSettings().m_formAppearanceFlags);
            m_formManager->setAutocompleteEnabled(m_settings->getSettings().m_formAutocompleteEnabled);
        }

        updateBookmarkSettings();
    }

    if (settingsFlags.testFlag(PluginsSettings))
    {
        // Load allowed plugins
        settings.beginGroup("Plugins");
        m_loadAllPlugins = !settings.contains("EnabledPlugins");
        m_enabledPlugins = settings.value("EnabledPlugins").toStringList();
        m_enabledPlugins.removeDuplicates(); // Older versions could store a new plugin twice
        if (settings.contains("KnownPlugins"))
        {
            m_knownPlugins = settings.value("KnownPlugins").toStringList();
        }
        else
        {
            // Settings written before the list of the known plugins existed: the user could
            // have disabled only the plugins distributed at that time, a plugin added later is new.
            m_knownPlugins = QStringList({ "AudioBook", "Dimensions", "Editor", "ObjectInspector", "OutputPreview", "Redact", "Scanner", "Signature", "SoftProofing" });
        }
        settings.endGroup();
    }

    // Load action shortcuts
    if (settingsFlags.testFlag(ActionSettings))
    {
        // Defaults of the shortcut editor are the shortcuts before the settings of the user
        m_actionManager->recordDefaultShortcuts();
        PDFActionManager::readShortcuts(settings, m_actionManager->getActions());
    }

    if (settingsFlags.testFlag(RecentFileSettings) && m_recentFileManager)
    {
        // Load recent files
        m_recentFileManager->load();
    }

    if (settingsFlags.testFlag(CertificateSettings))
    {
        // Load trusted certificates
        m_certificateStore.loadDefaultUserCertificates();
    }
}

void PDFProgramController::setPageLayout(pdf::PageLayout pageLayout)
{
    m_pdfWidget->getDrawWidgetProxy()->setPageLayout(pageLayout);
}

void PDFProgramController::updateActionsAvailability()
{
    const bool isBusy = (m_futureWatcher && m_futureWatcher->isRunning()) || m_isBusy;
    const bool hasDocument = m_pdfDocument != nullptr;
    const bool hasValidDocument = !isBusy && hasDocument;
    bool canPrint = false;
    bool canModify = false;
    updateActionComboBoxHint();
    if (m_pdfDocument)
    {
        const pdf::PDFObjectStorage& storage = m_pdfDocument->getStorage();
        const pdf::PDFSecurityHandler* securityHandler = storage.getSecurityHandler();
        canPrint = securityHandler->isAllowed(pdf::PDFSecurityHandler::Permission::PrintLowResolution) ||
                   securityHandler->isAllowed(pdf::PDFSecurityHandler::Permission::PrintHighResolution);
        canModify = securityHandler->isAllowed(pdf::PDFSecurityHandler::Permission::Modify) ||
                    securityHandler->isAllowed(pdf::PDFSecurityHandler::Permission::Assemble);
    }

    m_actionManager->setEnabled(PDFActionManager::Open, !isBusy);
    m_actionManager->setEnabled(PDFActionManager::Close, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::Quit, !isBusy);
    m_actionManager->setEnabled(PDFActionManager::Options, !isBusy);
    m_actionManager->setEnabled(PDFActionManager::ResetToFactorySettings, !isBusy);
    m_actionManager->setEnabled(PDFActionManager::About, !isBusy);
    m_actionManager->setEnabled(PDFActionManager::FitPage, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::FitWidth, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::FitHeight, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::ShowRenderingErrors, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::GoToSheet, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::DimDrawing, hasValidDocument);
    updateViewHistoryActions();
    m_actionManager->setEnabled(PDFActionManager::Find, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::Print, hasValidDocument && canPrint);
    m_actionManager->setEnabled(PDFActionManager::RenderToImages, hasValidDocument && canPrint);
    m_actionManager->setEnabled(PDFActionManager::ExportToWord, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::ExportToExcel, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::ExportToPowerPoint, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::CompareDocuments, true);
    m_actionManager->setEnabled(PDFActionManager::ReplaceSheets, hasValidDocument && canModify);
    m_actionManager->setEnabled(PDFActionManager::RevisionChanges, hasValidDocument && canModify);
    m_actionManager->setEnabled(PDFActionManager::Optimize, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::OptimizeImages, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::Sanitize, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::RemoveExternalLinks, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::SheetLinks, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::RemoveSheetLinks, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::NameSheets, hasValidDocument && canModify);
    m_actionManager->setEnabled(PDFActionManager::FlipPageHorizontally, hasValidDocument && canModify);
    m_actionManager->setEnabled(PDFActionManager::FlipPageVertically, hasValidDocument && canModify);
    m_actionManager->setEnabled(PDFActionManager::StitchSheets, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::WriteBackToSheets, hasValidDocument && pdf::PDFSheetStitch::getStitchInfo(m_pdfDocument.data()).isValid());
    m_actionManager->setEnabled(PDFActionManager::HeaderFooter, hasValidDocument && canModify);
    m_actionManager->setEnabled(PDFActionManager::BatesNumbering, hasValidDocument && canModify);
    m_actionManager->setEnabled(PDFActionManager::Watermark, hasValidDocument && canModify);
    m_actionManager->setEnabled(PDFActionManager::RemoveStamps, hasValidDocument && canModify);
    m_actionManager->setEnabled(PDFActionManager::PageGeometry, hasValidDocument && canModify);
    m_actionManager->setEnabled(PDFActionManager::CreateBitonalDocument, hasValidDocument);

    // OCR is available for a document with at least one page; the permissions are
    // evaluated in the dialog separately for the recognition/export and for the writing.
    m_actionManager->setEnabled(PDFActionManager::RecognizeText, hasValidDocument && m_pdfDocument->getCatalog()->getPageCount() > 0);
    m_actionManager->setEnabled(PDFActionManager::ManageOCRLanguages, !isBusy);
    m_actionManager->setEnabled(PDFActionManager::BatchRecognizeText, !isBusy);
    m_actionManager->setEnabled(PDFActionManager::BatchProcessing, !isBusy);
    m_actionManager->setEnabled(PDFActionManager::CreateDocument, !isBusy);
    m_actionManager->setEnabled(PDFActionManager::MakeSearchable, hasValidDocument && m_pdfDocument->getCatalog()->getPageCount() > 0 && !(m_makeSearchable && m_makeSearchable->isRunning()));

    // Preparation of the scanned pages changes the pages (crop, split, deskew)
    m_actionManager->setEnabled(PDFActionManager::PrepareScannedPages, hasValidDocument && canModify && m_pdfDocument->getCatalog()->getPageCount() > 0);
    m_actionManager->setEnabled(PDFActionManager::Encryption, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::Save, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::SaveAs, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::SaveFlattenedCopy, hasValidDocument);
    m_actionManager->setEnabled(PDFActionManager::Properties, hasDocument);
    m_actionManager->setEnabled(PDFActionManager::SendByMail, hasDocument);
    m_actionManager->setEnabled(PDFActionManager::FullscreenMode, hasValidDocument);
    m_mainWindow->setEnabled(!isBusy);
    updateUndoRedoActions();
}

void PDFProgramController::onViewerSettingsChanged()
{
    m_pdfWidget->updateRenderer(m_settings->getRendererEngine());
    m_pdfWidget->updateCacheLimits(qsizetype(m_settings->getCompiledPageCacheLimit() * 1024LL), m_settings->getThumbnailsCacheLimit(), m_settings->getFontCacheLimit(), m_settings->getInstancedFontCacheLimit());
    m_pdfWidget->setSmoothWheelScrolling(m_settings->getSettings().m_smoothWheelScrolling);
    m_pdfWidget->setWheelZooms(m_settings->getSettings().m_mouseWheelMode == PDFViewerSettings::MouseWheelZooms);
    m_pdfWidget->setPlanNavigation(m_planNavigation);
    m_pdfWidget->setWheelScrollSpeed(m_settings->getSettings().m_wheelScrollHorizontalSpeedPercent, m_settings->getSettings().m_wheelScrollVerticalSpeedPercent);
    m_pdfWidget->getDrawWidgetProxy()->setFeatures(m_settings->getFeatures());
    m_pdfWidget->getDrawWidgetProxy()->setPreferredMeshResolutionRatio(m_settings->getPreferredMeshResolutionRatio());
    m_pdfWidget->getDrawWidgetProxy()->setMinimalMeshResolutionRatio(m_settings->getMinimalMeshResolutionRatio());
    m_pdfWidget->getDrawWidgetProxy()->setColorTolerance(m_settings->getColorTolerance());
    m_annotationManager->setFeatures(m_settings->getFeatures());
    m_annotationManager->setMeshQualitySettings(m_pdfWidget->getDrawWidgetProxy()->getMeshQualitySettings());
    pdf::PDFExecutionPolicy::setStrategy(m_settings->getMultithreadingStrategy());
    pdf::PDFAuthorSettings::setAuthorName(m_settings->getSettings().m_authorNameMode, m_settings->getSettings().m_customAuthorName);

    updateRenderingOptionActions();
}

void PDFProgramController::onColorManagementSystemChanged()
{
    m_settings->setColorManagementSystemSettings(m_CMSManager->getSettings());
}

void PDFProgramController::onFileChanged(const QString& fileName)
{
    QAction* autoRefreshDocumentAction = m_actionManager->getAction(PDFActionManager::AutomaticDocumentRefresh);

    if (!autoRefreshDocumentAction || // We do not have action
        !autoRefreshDocumentAction->isChecked() || // Auto refresh is not enabled
        !isSameFile(m_fileInfo.originalFileName, fileName)) // File is different
    {
        return;
    }

    // Many programs (also AutoCAD) replace the file: they delete it and write a new
    // one, or rename the new one over it. The watcher forgets such file, so it must be
    // watched again. The new file may not be there yet, then it is checked again later.
    updateFileWatcher();
    if (m_fileWatcher.files().isEmpty())
    {
        scheduleFileCheck();
        return;
    }

    if (hasUnsavedChanges())
    {
        // If document is modified, we do not reload it
        return;
    }

    if (QApplication::activeModalWidget())
    {
        // Dialogs (print, compare, ...) work with the current document, it must not
        // be replaced (and destroyed) under them. The file is checked again later.
        m_fileCheckTimer.start();
        return;
    }

    QFile file(fileName);
    if (!file.open(QFile::ReadOnly))
    {
        // The other program can still have the file locked
        scheduleFileCheck();
        return;
    }
    else
    {
        m_fileCheckCount = 0;
        QByteArray data = file.readAll();
        file.close();

        QByteArray hash = pdf::PDFDocumentReader::hash(data);
        if (m_pdfDocument && m_pdfDocument->getSourceDataHash() != hash)
        {
            auto queryPassword = [](bool* ok)
            {
                *ok = false;
                return QString();
            };

            // Try to open a new document
            pdf::PDFDocumentReader reader(m_progress, qMove(queryPassword), true, false);
            pdf::PDFDocument document = reader.readFromFile(fileName);

            if (reader.getReadingResult() == pdf::PDFDocumentReader::Result::OK)
            {
                // Signatures belong to the content of the file
                m_signatures = verifySignatures(document, reader.getSource());
                m_openedFileHash = document.getSourceDataHashFuture();
                m_isOpenedFileRepaired = reader.isRepaired();
                m_isSignatureLossConfirmed = false;

                pdf::PDFDocumentPointer pointer(new pdf::PDFDocument(std::move(document)));
                pdf::PDFModifiedDocument modifiedDocument(std::move(pointer), m_optionalContentActivity, pdf::PDFModifiedDocument::ModificationFlags(pdf::PDFModifiedDocument::Reset | pdf::PDFModifiedDocument::PreserveView));
                onDocumentModified(std::move(modifiedDocument));
                m_undoRedoManager->setIsCurrentSaved();

                // The watcher reports the absolute path, the document keeps its name
                const QString originalFileName = m_fileInfo.originalFileName;
                updateFileInfo(originalFileName);
            }
        }
    }
}

void PDFProgramController::scheduleFileCheck()
{
    if (m_fileCheckCount < MAX_FILE_CHECK_COUNT)
    {
        ++m_fileCheckCount;
        m_fileCheckTimer.start();
    }
}

void PDFProgramController::onBookmarkActivated(int index, PDFBookmarkManager::Bookmark bookmark)
{
    Q_UNUSED(index);

    m_pdfWidget->getDrawWidgetProxy()->goToPage(bookmark.pageIndex);
}

void PDFProgramController::updateFileInfo(const QString& fileName)
{
    QFileInfo fileInfo(fileName);
    m_fileInfo.originalFileName = fileName;
    m_fileInfo.fileName = fileInfo.fileName();
    m_fileInfo.path = fileInfo.path();
    m_fileInfo.fileSize = fileInfo.size();
    m_fileInfo.writable = fileInfo.isWritable();
    m_fileInfo.creationTime = fileInfo.birthTime();
    m_fileInfo.lastModifiedTime = fileInfo.lastModified();
    m_fileInfo.lastReadTime = fileInfo.lastRead();
    m_fileInfo.absoluteFilePath = fileInfo.absoluteFilePath();

    m_fileCheckTimer.stop();
    m_fileCheckCount = 0;
    updateFileWatcher(false);
}

void PDFProgramController::updateFileWatcher(bool forceDisable)
{
    QStringList oldFiles = m_fileWatcher.files();
    QStringList newFiles;

    QAction* action = m_actionManager->getAction(PDFActionManager::AutomaticDocumentRefresh);
    if (!forceDisable && !m_fileInfo.absoluteFilePath.isEmpty() && action && action->isChecked())
    {
        newFiles << m_fileInfo.absoluteFilePath;
    }

    if (oldFiles != newFiles)
    {
        if (!oldFiles.isEmpty())
        {
            m_fileWatcher.removePaths(oldFiles);
        }
        if (!newFiles.isEmpty())
        {
            m_fileWatcher.addPaths(newFiles);
        }
    }
}

void PDFProgramController::requestOpenDocument(const QString& fileName)
{
    // Images and Office files are converted into a new PDF document first
    if (pdf::PDFDocumentCreator::isConvertibleFile(fileName))
    {
        createDocumentFromFiles(QStringList(fileName));
        return;
    }

    if (m_mainWindowInterface && m_mainWindowInterface->openDocumentElsewhere(fileName))
    {
        return;
    }

    openDocument(fileName);
}

bool PDFProgramController::isSameFile(const QString& left, const QString& right)
{
    auto normalizedPath = [](const QString& path)
    {
        QFileInfo fileInfo(path);
        QString result = fileInfo.canonicalFilePath();
        if (result.isEmpty())
        {
            result = fileInfo.absoluteFilePath();
        }
        return QDir::cleanPath(result);
    };

#ifdef Q_OS_WIN
    const Qt::CaseSensitivity caseSensitivity = Qt::CaseInsensitive;
#else
    const Qt::CaseSensitivity caseSensitivity = Qt::CaseSensitive;
#endif

    return !left.isEmpty() && !right.isEmpty() && normalizedPath(left).compare(normalizedPath(right), caseSensitivity) == 0;
}

void PDFProgramController::discardChanges()
{
    if (m_undoRedoManager)
    {
        m_undoRedoManager->setIsCurrentSaved(true);
    }

    // Changes held by the plugins are dropped, when the document is replaced
    m_isPluginChangesDiscarded = true;
}

bool PDFProgramController::checkOutputFile(const QString& fileName, bool isReplaceConfirmed, QWidget* parent) const
{
    const QString title = parent ? parent->windowTitle() : QString();
    const QString nativeFileName = QDir::toNativeSeparators(fileName);

    if (m_pdfDocument && isSameFile(fileName, m_fileInfo.originalFileName))
    {
        QMessageBox::warning(parent, title, tr("The file '%1' is the open document. Choose another file name.").arg(nativeFileName));
        return false;
    }

    PDFProgramController* controller = m_mainWindowInterface ? m_mainWindowInterface->findDocumentElsewhere(fileName) : nullptr;
    if (controller && controller->isDocumentModified())
    {
        QMessageBox::warning(parent, title, tr("The file '%1' is open in another tab and it has unsaved changes. Save or close it first, or choose another file name.").arg(nativeFileName));
        return false;
    }

    if (!isReplaceConfirmed && QFileInfo::exists(fileName))
    {
        return QMessageBox::question(parent, title, tr("The file '%1' already exists. Do you want to replace it?").arg(nativeFileName), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
    }

    return true;
}

bool PDFProgramController::openDocumentFromPlugin(const QString& fileName)
{
    requestOpenDocument(fileName);
    return true;
}

bool PDFProgramController::isDocumentModified() const
{
    return m_pdfDocument && hasUnsavedChanges();
}

void PDFProgramController::openDocument(const QString& fileName)
{
    if (m_futureWatcher)
    {
        // Another document is being read, its result would be lost
        return;
    }

    if (pdf::PDFDocumentCreator::isConvertibleFile(fileName))
    {
        createDocumentFromFiles(QStringList(fileName));
        return;
    }

    if (m_futureWatcher)
    {
        // Another document is being read, its result would be mixed with this one
        m_mainWindowInterface->setStatusBarMessage(tr("Another document is being opened, '%1' was not opened.").arg(QFileInfo(fileName).fileName()), 5000);
        return;
    }

    // Unsaved changes of the old document would be lost (and its recovery
    // copy is removed, when it is closed), so user must decide first.
    if (!askForSaveDocumentBeforeClose())
    {
        return;
    }

    // First close old document
    closeDocument();

    updateFileInfo(fileName);

    QApplication::setOverrideCursor(Qt::WaitCursor);
    auto readDocument = [this, fileName]() -> AsyncReadingResult
    {
        AsyncReadingResult result;

        auto queryPassword = [this](bool* ok)
        {
            QString result;
            *ok = false;
            Q_EMIT queryPasswordRequest(&result, ok);
            return result;
        };

        // Try to open a new document
        pdf::PDFDocumentReader reader(m_progress, qMove(queryPassword), true, false);
        pdf::PDFDocument document = reader.readFromFile(fileName);

        result.errorMessage = reader.getErrorMessage();
        result.result = reader.getReadingResult();
        if (result.result == pdf::PDFDocumentReader::Result::OK)
        {
            result.signatures = verifySignatures(document, reader.getSource());
            result.isRepaired = reader.isRepaired();
            result.document.reset(new pdf::PDFDocument(qMove(document)));
        }

        return result;
    };
    m_future = QtConcurrent::run(readDocument);
    m_futureWatcher = new QFutureWatcher<AsyncReadingResult>();
    connect(m_futureWatcher, &QFutureWatcher<AsyncReadingResult>::finished, this, &PDFProgramController::onDocumentReadingFinished);
    m_futureWatcher->setFuture(m_future);
    updateActionsAvailability();
}

void PDFProgramController::onDocumentReadingFinished()
{
    QApplication::restoreOverrideCursor();

    AsyncReadingResult result = m_future.result();
    m_future = QFuture<AsyncReadingResult>();
    m_futureWatcher->deleteLater();
    m_futureWatcher = nullptr;

    switch (result.result)
    {
        case pdf::PDFDocumentReader::Result::OK:
        {
            // Mark current directory as this
            QFileInfo fileInfo(m_fileInfo.originalFileName);
            const QString directory = fileInfo.dir().absolutePath();
            m_settings->setDirectory(directory);
            changeWrittenSettings([&directory](PDFViewerSettings& settings) { settings.setDirectory(directory); });

            // We add file to recent files only, if we have successfully read the document
            m_recentFileManager->addRecentFile(m_fileInfo.originalFileName);

            m_pdfDocument = qMove(result.document);
            m_signatures = qMove(result.signatures);
            m_openedFileHash = m_pdfDocument->getSourceDataHashFuture();
            m_isOpenedFileRepaired = result.isRepaired;
            m_isSignatureLossConfirmed = false;
            pdf::PDFModifiedDocument document(m_pdfDocument, m_optionalContentActivity);
            if (m_workingArea)
            {
                m_workingArea->clear();
            }
            setDocument(document, m_signatures, true);

            if (m_formManager)
            {
                m_formManager->performPaging();
            }

            // The place is restored before the questions below: a command, which opened
            // the document to show a sheet or a markup, goes there while they are displayed.
            if (m_lastViewKeeper)
            {
                m_lastViewKeeper->restoreView(m_fileInfo.absoluteFilePath);
            }

            if (m_viewHistory)
            {
                // The place shown when the document was closed is where the user starts
                m_viewHistory->clear();
            }

            // The keys (Home, End, arrows, names of the commands) belong to the page. The focus
            // was on the start page or nowhere. A panel outside of this window keeps it, and a tab
            // in the background gets it when it is shown.
            const QWidget* focusWidget = QApplication::focusWidget();
            if (m_pdfWidget->isVisible() && (!focusWidget || m_mainWindow == focusWidget || m_mainWindow->isAncestorOf(focusWidget)))
            {
                m_pdfWidget->setFocus();
            }

            offerRecoveryOfOpenedDocument();

            pdf::PDFDocumentRequirements requirements = pdf::PDFDocumentRequirements::parse(&m_pdfDocument->getStorage(), m_pdfDocument->getCatalog()->getRequirements());
            constexpr pdf::PDFDocumentRequirements::Requirements requirementFlags = pdf::PDFDocumentRequirements::Requirements(pdf::PDFDocumentRequirements::OCInteract |
                                                                                                                               pdf::PDFDocumentRequirements::OCAutoStates |
                                                                                                                               pdf::PDFDocumentRequirements::Navigation |
                                                                                                                               pdf::PDFDocumentRequirements::Attachment |
                                                                                                                               pdf::PDFDocumentRequirements::DigSigValidation |
                                                                                                                               pdf::PDFDocumentRequirements::Encryption);
            pdf::PDFDocumentRequirements::ValidationResult requirementResult = requirements.validate(requirementFlags);
            if (requirementResult.isError())
            {
                QMessageBox::critical(m_mainWindow, QApplication::applicationDisplayName(), requirementResult.message);
            }
            else if (requirementResult.isWarning())
            {
                QMessageBox::warning(m_mainWindow, QApplication::applicationDisplayName(), requirementResult.message);
            }

            if (m_formManager && m_formManager->hasUnlockedCalculatedFields())
            {
                QMessageBox::information(m_mainWindow, QApplication::applicationDisplayName(),
                                         tr("The form contains fields, whose values are calculated by scripts. Scripts are not executed, so these fields were unlocked and you have to fill in their values manually."));
            }

            if (m_isOpenedFileRepaired)
            {
                m_mainWindowInterface->setStatusBarMessage(tr("Document '%1' is damaged. It was repaired, but some of its content can be missing.").arg(m_fileInfo.fileName), 30000);
            }
            else
            {
                m_mainWindowInterface->setStatusBarMessage(tr("Document '%1' was successfully loaded!").arg(m_fileInfo.fileName), 4000);
            }
            break;
        }

        case pdf::PDFDocumentReader::Result::Failed:
        {
            showDocumentReadError(m_fileInfo.originalFileName, result.errorMessage);
            break;
        }

        case pdf::PDFDocumentReader::Result::Cancelled:
            break; // Do nothing, user cancelled the document reading
    }
    updateActionsAvailability();
}

void PDFProgramController::showDocumentReadError(const QString& fileName, const QString& errorMessage)
{
    const QFileInfo fileInfo(fileName);
    QMessageBox messageBox(QMessageBox::Warning, tr("Open Document"), tr("\"%1\" could not be opened.").arg(fileInfo.fileName()), QMessageBox::Ok, m_mainWindow);
    QPushButton* removeButton = nullptr;
    constexpr qint64 PDF_HEADER_SEARCH_LENGTH = 1024;

    QFile file(fileName);
    if (!fileInfo.exists())
    {
        messageBox.setInformativeText(tr("The file is not in the folder %1 any more. It was moved, renamed or deleted, or the drive is not connected.").arg(QDir::toNativeSeparators(fileInfo.absolutePath())));
        if (m_recentFileManager && (m_recentFileManager->isPinned(fileName) || m_recentFileManager->getRecentFiles().contains(fileName)))
        {
            removeButton = messageBox.addButton(tr("Remove from Recent Files"), QMessageBox::ActionRole);
        }
    }
    else if (!file.open(QFile::ReadOnly))
    {
        messageBox.setInformativeText(tr("The file can't be read. Another program may be using it, or you may not have the permission to open it.\n\nReason: %1").arg(file.errorString()));
    }
    else if (!file.read(PDF_HEADER_SEARCH_LENGTH).contains("%PDF"))
    {
        messageBox.setInformativeText(tr("The file is not a PDF document, or it is damaged. If it came by e-mail or from a web page, try to download it again."));
    }
    else
    {
        messageBox.setInformativeText(tr("Reason: %1").arg(errorMessage));
    }

    messageBox.exec();
    if (removeButton && messageBox.clickedButton() == removeButton)
    {
        m_recentFileManager->removeFile(fileName);
    }
}

void PDFProgramController::onDocumentModified(pdf::PDFModifiedDocument document)
{
    // We will create undo/redo step from old document, with flags from the new,
    // because new document is modification of old document with flags.

    pdf::PDFBoolGuard guard(m_isDocumentSetInProgress);

    if (m_documentModifiedFilter && m_pdfDocument)
    {
        document = m_documentModifiedFilter(m_pdfDocument.data(), qMove(document));
    }

    if (m_undoRedoManager && m_pdfDocument)
    {
        m_undoRedoManager->createUndo(document, m_pdfDocument);
    }

    // Retain pointer on old document, because during the update,
    // old pointer must be valid, because some widgets holds raw
    // pointer.
    pdf::PDFDocumentPointer oldDocument = std::move(m_pdfDocument);
    Q_UNUSED(oldDocument);

    m_pdfDocument = document;
    ++m_documentRevision;
    document.setOptionalContentActivity(m_optionalContentActivity);
    setDocument(document, {}, false);
}

void PDFProgramController::onDocumentUndoRedo(pdf::PDFModifiedDocument document)
{
    ++m_documentRevision;
    m_pdfDocument = document;
    document.setOptionalContentActivity(m_optionalContentActivity);
    setDocument(document, {}, false);
}

void PDFProgramController::setDocument(pdf::PDFModifiedDocument document, std::vector<pdf::PDFSignatureVerificationResult> signatureVerificationResult, bool isCurrentSaved)
{
    if (document.hasReset())
    {
        if (m_optionalContentActivity)
        {
            // We use deleteLater, because we want to avoid consistency problem with model
            // (we set document to the model before activity).
            m_optionalContentActivity->deleteLater();
            m_optionalContentActivity = nullptr;
        }

        if (document)
        {
            m_optionalContentActivity = new pdf::PDFOptionalContentActivity(document, pdf::OCUsage::View, this);
        }

        if (m_undoRedoManager && !document.hasFlag(pdf::PDFModifiedDocument::PreserveUndoRedo))
        {
            m_undoRedoManager->clear();
        }
    }
    else if (m_optionalContentActivity)
    {
        Q_ASSERT(document);
        m_optionalContentActivity->setDocument(document);
    }

    document.setOptionalContentActivity(m_optionalContentActivity);

    if (m_annotationManager)
    {
        m_annotationManager->setDocument(document);
    }

    if (m_bookmarkManager)
    {
        m_bookmarkManager->setDocument(document);
    }

    if (m_formManager)
    {
        m_formManager->setDocument(document);
    }

    if (m_toolManager)
    {
        m_toolManager->setDocument(document);
    }

    if (m_textToSpeech)
    {
        m_textToSpeech->setDocument(document);
    }

    if (m_revisionChangesDialog)
    {
        if (document)
        {
            m_revisionChangesDialog->setDocument(document.getDocument());
        }
        else
        {
            m_revisionChangesDialog->close();
        }
    }

    if (m_undoRedoManager)
    {
        m_undoRedoManager->setIsCurrentSaved(isCurrentSaved);
    }

    std::vector<pdf::PDFSignatureVerificationResult> fullscreenSignatureVerificationResult = signatureVerificationResult;
    if (m_lastViewKeeper && document.hasReset())
    {
        // Another document, or the pages were changed
        m_lastViewKeeper->clear();
    }
    m_pdfWidget->setDocument(document, std::move(signatureVerificationResult));
    if (m_viewHistory)
    {
        m_viewHistory->setDocument(document);
    }
    if (m_fullscreenWidget)
    {
        m_fullscreenWidget->setDocument(document, std::move(fullscreenSignatureVerificationResult));
    }
    m_mainWindowInterface->setDocument(document);
    m_CMSManager->setDocument(document);

    updateTitle();
    m_mainWindowInterface->updateUI(true);

    // The pages with the working areas can be removed (or come back by an undo)
    updateWorkingAreaActions();

    for (const auto& plugin : m_loadedPlugins)
    {
        plugin.second->setDocument(document);
    }
    if (document.hasReset())
    {
        // The plugins have dropped their changes
        m_isPluginChangesDiscarded = false;
    }

    if (m_pdfDocument && document.hasReset() && !document.hasPreserveView())
    {
        const pdf::PDFCatalog* catalog = m_pdfDocument->getCatalog();

        QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
        settings.beginGroup("PageLayoutPerDocumentSettings");
        QString pageLayoutStored = settings.value(m_fileInfo.absoluteFilePath, pdf::PDFPageLayoutUtils::convertPageLayoutToString(catalog->getPageLayout())).toString();
        settings.endGroup();

        const pdf::PageLayout pageLayout = pdf::PDFPageLayoutUtils::convertStringToPageLayout(pageLayoutStored, catalog->getPageLayout());
        setPageLayout(pageLayout);
        updatePageLayoutActions();

        if (const pdf::PDFAction* action = catalog->getOpenAction())
        {
            // Other files and addresses are opened only when the user clicks on them
            performActions(action, false);
        }
        else if (m_planNavigation)
        {
            // Whole sheet is shown, not the corner of the sheet in its real size
            m_pdfWidget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
        }
    }

    updateActionsAvailability();
    Q_EMIT documentChanged();
}

void PDFProgramController::closeDocument()
{
    if (m_isFullscreenMode)
    {
        leaveFullscreenMode();
    }

    if (m_pdfDocument && !m_fileInfo.absoluteFilePath.isEmpty())
    {
        if (m_lastViewKeeper)
        {
            m_lastViewKeeper->storeView(m_fileInfo.absoluteFilePath);
        }

        savePageLayoutPerDocument();
    }

    if (m_makeSearchable)
    {
        // The text of the closed document is not written into the next one
        m_makeSearchable->cancel();
    }

    // Document is closed normally (user was asked to save the changes),
    // so the recovery copy is not needed.
    removeRecoveryCopy(m_fileInfo.originalFileName);

    m_signatures.clear();
    m_openedFileHash = std::shared_future<QByteArray>();
    m_isOpenedFileRepaired = false;
    m_isSignatureLossConfirmed = false;
    if (m_workingArea)
    {
        m_workingArea->clear();
    }
    setDocument(pdf::PDFModifiedDocument(), {}, true);
    m_pdfDocument.reset();
    updateActionsAvailability();
    updateTitle();
    updateFileInfo(QString());
}

void PDFProgramController::updateRenderingOptionActions()
{
    const pdf::PDFRenderer::Features features = m_settings->getFeatures();
    for (QAction* action : m_actionManager->getRenderingOptionActions())
    {
        action->setChecked(features.testFlag(static_cast<pdf::PDFRenderer::Feature>(action->data().toInt())));
    }
}

void PDFProgramController::updateBookmarkSettings()
{
    const bool enable = m_settings->getSettings().m_autoGenerateBookmarks;

    if (m_bookmarkManager)
    {
        m_bookmarkManager->setGenerateBookmarksAutomatically(enable);
    }

    QAction* action = m_actionManager->getAction(PDFActionManager::BookmarkGenerateAutomatically);
    if (action)
    {
        action->setChecked(enable);
    }
}

void PDFProgramController::setPlanNavigation(bool enabled)
{
    m_planNavigation = enabled;

    if (m_pdfWidget)
    {
        m_pdfWidget->setPlanNavigation(enabled);
    }

    updateTitle();
}

void PDFProgramController::updateTitle()
{
    if (m_pdfDocument)
    {
        // The name of the file is shown, as in other readers. Title of the document
        // is often meaningless ("untitled", the name of a CAD layout as "Layout2",
        // the same for every file), so it is shown only when the document asks for
        // it by DisplayDocTitle of its viewer preferences.
        const QString& documentTitle = m_pdfDocument->getInfo()->title;
        const bool displayDocumentTitle = !documentTitle.trimmed().isEmpty() &&
                                          m_pdfDocument->getCatalog()->getViewerPreferences()->getOptions().testFlag(pdf::PDFViewerPreferences::DisplayDocTitle);
        QString title = displayDocumentTitle ? documentTitle : m_fileInfo.fileName;

        if (title.isEmpty())
        {
            title = documentTitle;
        }

        if (m_undoRedoManager && !m_undoRedoManager->isCurrentSaved())
        {
            title += "*";
        }

        m_mainWindow->setWindowTitle(tr("%1 - %2").arg(title, QApplication::applicationDisplayName()));
    }
    else
    {
        m_mainWindow->setWindowTitle(QApplication::applicationDisplayName());
    }
}

void PDFProgramController::updatePageLayoutActions()
{
    for (PDFActionManager::Action action : { PDFActionManager::PageLayoutSinglePage, PDFActionManager::PageLayoutContinuous,
                                             PDFActionManager::PageLayoutTwoPages, PDFActionManager::PageLayoutTwoColumns })
    {
        m_actionManager->setChecked(action, false);
    }

    const pdf::PageLayout pageLayout = m_pdfWidget->getDrawWidgetProxy()->getPageLayout();
    switch (pageLayout)
    {
        case pdf::PageLayout::SinglePage:
            m_actionManager->setChecked(PDFActionManager::PageLayoutSinglePage, true);
            break;

        case pdf::PageLayout::OneColumn:
            m_actionManager->setChecked(PDFActionManager::PageLayoutContinuous, true);
            break;

        case pdf::PageLayout::TwoColumnLeft:
        case pdf::PageLayout::TwoColumnRight:
            m_actionManager->setChecked(PDFActionManager::PageLayoutTwoColumns, true);
            m_actionManager->setChecked(PDFActionManager::PageLayoutFirstPageOnRightSide, pageLayout == pdf::PageLayout::TwoPagesRight);
            break;

        case pdf::PageLayout::TwoPagesLeft:
        case pdf::PageLayout::TwoPagesRight:
            m_actionManager->setChecked(PDFActionManager::PageLayoutTwoPages, true);
            m_actionManager->setChecked(PDFActionManager::PageLayoutFirstPageOnRightSide, pageLayout == pdf::PageLayout::TwoPagesRight);
            break;

        default:
            Q_ASSERT(false);
    }

    m_actionManager->setChecked(PDFActionManager::FullscreenMode, m_isFullscreenMode);
}

void PDFProgramController::enterFullscreenMode()
{
    if (m_isFullscreenMode || !m_pdfDocument)
    {
        return;
    }

    m_isFullscreenMode = true;

    m_fullscreenWidget = new PDFFullscreenWidget(m_CMSManager, m_settings->getRendererEngine(), m_mainWindow);
    connect(m_fullscreenWidget, &PDFFullscreenWidget::exitRequested, this, [this]()
    {
        if (QAction* action = m_actionManager->getAction(PDFActionManager::FullscreenMode))
        {
            action->setChecked(false);
        }
        leaveFullscreenMode();
    });

    pdf::PDFWidget* fullscreenPdfWidget = m_fullscreenWidget->getPdfWidget();
    fullscreenPdfWidget->updateCacheLimits(qsizetype(m_settings->getCompiledPageCacheLimit() * 1024LL),
                                           m_settings->getThumbnailsCacheLimit(),
                                           m_settings->getFontCacheLimit(),
                                           m_settings->getInstancedFontCacheLimit());
    fullscreenPdfWidget->setSmoothWheelScrolling(m_settings->getSettings().m_smoothWheelScrolling);
    fullscreenPdfWidget->setWheelZooms(m_settings->getSettings().m_mouseWheelMode == PDFViewerSettings::MouseWheelZooms);
    fullscreenPdfWidget->setPlanNavigation(m_planNavigation);
    fullscreenPdfWidget->setWheelScrollSpeed(m_settings->getSettings().m_wheelScrollHorizontalSpeedPercent, m_settings->getSettings().m_wheelScrollVerticalSpeedPercent);
    fullscreenPdfWidget->getDrawWidgetProxy()->setProgress(m_progress);
    fullscreenPdfWidget->getDrawWidgetProxy()->setFeatures(m_settings->getFeatures());
    fullscreenPdfWidget->getDrawWidgetProxy()->setPreferredMeshResolutionRatio(m_settings->getPreferredMeshResolutionRatio());
    fullscreenPdfWidget->getDrawWidgetProxy()->setMinimalMeshResolutionRatio(m_settings->getMinimalMeshResolutionRatio());
    fullscreenPdfWidget->getDrawWidgetProxy()->setColorTolerance(m_settings->getColorTolerance());
    fullscreenPdfWidget->setDocument(pdf::PDFModifiedDocument(m_pdfDocument, m_optionalContentActivity), m_signatures);

    const std::vector<pdf::PDFInteger> currentPages = m_pdfWidget->getDrawWidget()->getCurrentPages();
    if (!currentPages.empty())
    {
        fullscreenPdfWidget->getDrawWidgetProxy()->goToPage(currentPages.front());
    }
    fullscreenPdfWidget->getDrawWidgetProxy()->zoom(m_pdfWidget->getDrawWidgetProxy()->getZoom());

    fullscreenPdfWidget->getDrawWidgetProxy()->setPageLayout(pdf::PageLayout::SinglePage);

    m_fullscreenWidget->showFullScreen();
    fullscreenPdfWidget->setFocus();
    updatePageLayoutActions();
    updateActionsAvailability();
}

void PDFProgramController::leaveFullscreenMode()
{
    if (!m_isFullscreenMode)
    {
        return;
    }

    m_isFullscreenMode = false;

    pdf::PDFInteger targetPage = -1;
    pdf::PDFReal targetZoom = m_pdfWidget->getDrawWidgetProxy()->getZoom();
    if (m_fullscreenWidget)
    {
        if (pdf::PDFWidget* fullscreenPdfWidget = m_fullscreenWidget->getPdfWidget())
        {
            const std::vector<pdf::PDFInteger> currentPages = fullscreenPdfWidget->getDrawWidget()->getCurrentPages();
            if (!currentPages.empty())
            {
                targetPage = currentPages.front();
            }
            targetZoom = fullscreenPdfWidget->getDrawWidgetProxy()->getZoom();
        }

        m_fullscreenWidget->deleteLater();
        m_fullscreenWidget = nullptr;
    }

    if (targetPage >= 0)
    {
        m_pdfWidget->getDrawWidgetProxy()->goToPage(targetPage);
    }
    m_pdfWidget->getDrawWidgetProxy()->zoom(targetZoom);
    updatePageLayoutActions();
    updateActionsAvailability();
    m_pdfWidget->setFocus();
}

void PDFProgramController::loadPlugins()
{
    QStringList availablePlugins;
    QDir directory(QApplication::applicationDirPath() + "/" PDF4QT_PLUGINS_RELATIVE_PATH);
#if defined(Q_OS_WIN)
    availablePlugins = directory.entryList(QStringList("*.dll"));
#elif defined(Q_OS_UNIX)
    availablePlugins = directory.entryList(QStringList("*.so"));
#else
    static_assert(false, "Implement this for another OS!");
#endif

    const QStringList oldEnabledPlugins = m_enabledPlugins;
    const QStringList oldKnownPlugins = m_knownPlugins;

    for (const QString& availablePlugin : availablePlugins)
    {
        QString pluginFileName = directory.absoluteFilePath(availablePlugin);
        QPluginLoader loader(pluginFileName);
        if (loader.load())
        {
            QJsonObject metaData = loader.metaData();
            m_plugins.emplace_back(pdf::PDFPluginInfo::loadFromJson(&metaData));
            m_plugins.back().pluginFile = availablePlugin;
            m_plugins.back().pluginFileWithPath = pluginFileName;

            QString pluginName = m_plugins.back().name;
            if (!m_knownPlugins.contains(pluginName))
            {
                // A plugin seen for the first time is enabled, the user can disable it later in the settings
                m_knownPlugins << pluginName;
                if (!m_enabledPlugins.contains(pluginName))
                {
                    m_enabledPlugins << pluginName;
                }
            }

            if (!m_enabledPlugins.contains(pluginName) && !m_loadAllPlugins)
            {
                loader.unload();
                continue;
            }

            if (m_loadAllPlugins && !m_enabledPlugins.contains(pluginName))
            {
                // A plugin seen for the first time is already in the list
                m_enabledPlugins << pluginName;
            }

            pdf::PDFPlugin* plugin = qobject_cast<pdf::PDFPlugin*>(loader.instance());
            if (plugin)
            {
                // The instance of a plugin library is shared by all main windows (tabs of the
                // window with several documents), but a plugin works with a single widget.
                // The first main window uses the instance of the library, the other ones
                // create their own instances (the constructor of the plugin is invokable).
                static QSet<QString> pluginsWithUsedInstance;
                if (pluginsWithUsedInstance.contains(pluginFileName))
                {
                    pdf::PDFPlugin* ownPlugin = qobject_cast<pdf::PDFPlugin*>(plugin->metaObject()->newInstance());
                    if (!ownPlugin)
                    {
                        qWarning("Plugin %s cannot be used in more windows, its constructor is not invokable.", qPrintable(pluginName));
                        continue;
                    }

                    m_ownPlugins.push_back(ownPlugin);
                    plugin = ownPlugin;
                }
                else
                {
                    pluginsWithUsedInstance.insert(pluginFileName);
                }

                m_loadedPlugins.push_back(std::make_pair(m_plugins.back(), plugin));
            }
        }
    }
    m_loadAllPlugins = false;

    if (m_enabledPlugins != oldEnabledPlugins || m_knownPlugins != oldKnownPlugins)
    {
        writePluginSettings();
    }

    auto comparator = [](const std::pair<pdf::PDFPluginInfo, pdf::PDFPlugin*>& l, const std::pair<pdf::PDFPluginInfo, pdf::PDFPlugin*>& r)
    {
        return l.first.name < r.first.name;
    };
    std::sort(m_loadedPlugins.begin(), m_loadedPlugins.end(), comparator);

    bool isPluginToolBarBreakNeeded = true;

    for (const auto& plugin : m_loadedPlugins)
    {
        plugin.second->setDataExchangeInterface(this);
        plugin.second->setWidget(m_pdfWidget);
        plugin.second->setCMSManager(m_CMSManager);
        std::vector<QAction*> actions = plugin.second->getActions();
        std::vector<QAction*> toolbarActions = plugin.second->getToolbarActions();

        if (!actions.empty())
        {
            QToolBar* toolBar = nullptr;

            // The main window decides, where the menu of the plugin is placed, and it
            // can place the toolbar actions into its own toolbar (simplified layout).
            bool toolbarActionsPlaced = false;
            QMenu* menu = m_mainWindowInterface->addPluginUserInterface(plugin.second, plugin.first.name, toolbarActions, toolbarActionsPlaced);
            if (toolbarActionsPlaced)
            {
                toolbarActions.clear();
            }

            // A plugin with many actions can keep its toolbar small, or have no
            // toolbar at all, and offer all the actions in its menu only.
            if (!toolbarActions.empty())
            {
                if (isPluginToolBarBreakNeeded)
                {
                    // Toolbars of the plugins are placed in their own row, so they do not
                    // push the toolbar of the application out of the window. Qt does not
                    // wrap the toolbars by itself, a new row is created only by a toolbar
                    // break. The user can rearrange the toolbars, the arrangement is then
                    // restored from the window state.
                    m_mainWindow->addToolBarBreak();
                    isPluginToolBarBreakNeeded = false;
                }

                toolBar = m_mainWindow->addToolBar(plugin.first.name);
                toolBar->setObjectName(QString("Plugin_Toolbar_%1").arg(plugin.first.name));
                m_mainWindowInterface->adjustToolbar(toolBar);
            }

            for (QAction* action : actions)
            {
                if (!action)
                {
                    menu->addSeparator();
                    continue;
                }

                m_actionManager->addAdditionalAction(action);
                menu->addAction(action);
            }

            for (QAction* action : toolbarActions)
            {
                if (!action)
                {
                    toolBar->addSeparator();
                    continue;
                }

                toolBar->addAction(action);
            }
        }
    }
}

void PDFProgramController::writeSettings()
{
    Q_ASSERT(!m_isFactorySettingsBeingRestored);

    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    if (m_mainWindow->isWindow())
    {
        settings.setValue("geometry", m_mainWindow->saveGeometry());
    }

    if (m_isWindowStateWritten)
    {
        settings.setValue("windowState", m_mainWindow->saveState());
    }

    // Everything else (options, shortcuts, plugins, trusted certificates, recent files) is
    // written, when it changes. It is shared by all windows, a window must not write its old copy.
}

void PDFProgramController::applySettings(const PDFViewerSettings::Settings& newSettings, const pdf::PDFCMSSettings& newColorManagementSettings)
{
    const PDFViewerSettings::Settings oldSettings = m_settings->getSettings();

    m_settings->setSettings(newSettings);
    m_settings->setColorManagementSystemSettings(newColorManagementSettings);
    m_CMSManager->setSettings(newColorManagementSettings);

    const bool isSpeechChanged = oldSettings.m_speechEngine != newSettings.m_speechEngine ||
                                 oldSettings.m_speechLocale != newSettings.m_speechLocale ||
                                 oldSettings.m_speechVoice != newSettings.m_speechVoice ||
                                 oldSettings.m_speechRate != newSettings.m_speechRate ||
                                 oldSettings.m_speechPitch != newSettings.m_speechPitch ||
                                 oldSettings.m_speechVolume != newSettings.m_speechVolume;
    if (m_textToSpeech && isSpeechChanged)
    {
        // Reading of a document in another window is not stopped by an unrelated change
        m_textToSpeech->setSettings(m_settings);
    }

    if (m_formManager)
    {
        m_formManager->setAppearanceFlags(newSettings.m_formAppearanceFlags);
        m_formManager->setAutocompleteEnabled(newSettings.m_formAutocompleteEnabled);
    }

    if (oldSettings.m_autoGenerateBookmarks != newSettings.m_autoGenerateBookmarks)
    {
        updateBookmarkSettings();
    }

    updateMagnifierToolSettings();
    updateUndoRedoSettings();
}

void PDFProgramController::changeSettings(const PDFViewerSettings::Settings& newSettings, const pdf::PDFCMSSettings& newColorManagementSettings)
{
    const PDFViewerSettings::Settings oldSettings = m_settings->getSettings();
    const pdf::PDFCMSSettings oldColorManagementSettings = m_settings->getColorManagementSystemSettings();

    // Settings of another window: what the window has on its own is kept, unless it was changed now
    auto getSettingsOf = [&](PDFViewerSettings::Settings settings)
    {
        PDFViewerSettings::Settings result = newSettings;
        if (oldSettings.m_features == newSettings.m_features)
        {
            result.m_features = settings.m_features;
        }
        if (oldSettings.m_directory == newSettings.m_directory)
        {
            result.m_directory = settings.m_directory;
        }
        if (oldSettings.m_autoGenerateBookmarks == newSettings.m_autoGenerateBookmarks)
        {
            result.m_autoGenerateBookmarks = settings.m_autoGenerateBookmarks;
        }
        return result;
    };

    applySettings(newSettings, newColorManagementSettings);

    // Written at once: a newly opened tab reads them, and they are not lost by a crash
    changeWrittenSettings([&](PDFViewerSettings& settings)
    {
        settings.setSettings(getSettingsOf(settings.getSettings()));
        settings.setColorManagementSystemSettings(newColorManagementSettings);
    });

    const bool isColorManagementChanged = !(oldColorManagementSettings == newColorManagementSettings);
    for (PDFProgramController* controller : std::as_const(s_controllers))
    {
        if (controller != this)
        {
            controller->applySettings(getSettingsOf(controller->m_settings->getSettings()),
                                      isColorManagementChanged ? newColorManagementSettings : controller->m_settings->getColorManagementSystemSettings());
        }
    }
}

void PDFProgramController::changeWrittenSettings(const std::function<void(PDFViewerSettings&)>& change) const
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());

    PDFViewerSettings writtenSettings(nullptr);
    writtenSettings.readSettings(settings, m_CMSManager->getDefaultSettings());
    change(writtenSettings);
    writtenSettings.writeSettings(settings);
}

void PDFProgramController::writePluginSettings() const
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("Plugins");
    settings.setValue("EnabledPlugins", m_enabledPlugins);
    settings.setValue("KnownPlugins", m_knownPlugins);
    settings.endGroup();
}

void PDFProgramController::shareTrustedCertificates()
{
    m_certificateStore.saveDefaultUserCertificates();

    for (PDFProgramController* controller : std::as_const(s_controllers))
    {
        if (controller != this)
        {
            controller->m_certificateStore = m_certificateStore;
        }
    }
}

void PDFProgramController::resetSettings()
{
    if (!canClose())
    {
        return;
    }

    if (QMessageBox::question(m_mainWindow, tr("Reset Settings"), tr("Do you wish to restore the default factory settings of the program? All settings changed by the user will be deleted. Application will be closed."), QMessageBox::Yes, QMessageBox::No) == QMessageBox::Yes)
    {
        if (!askForSaveDocumentBeforeClose())
        {
            return;
        }

        closeDocument();

        QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
        settings.clear();

        QMessageBox::information(m_mainWindow, tr("Reset Settings"), tr("Default factory settings were restored. Application will be now closed."));
        m_isFactorySettingsBeingRestored = true;
        m_mainWindow->window()->close();

    }
}

void PDFProgramController::clearRecentFileHistory()
{
    m_recentFileManager->clearRecentFiles();
}

void PDFProgramController::onActionOptionsTriggered()
{
    PDFViewerSettingsDialog::OtherSettings otherSettings;
    otherSettings.maximumRecentFileCount = m_recentFileManager->getRecentFilesLimit();

    PDFViewerSettingsDialog dialog(m_settings->getSettings(), m_settings->getColorManagementSystemSettings(),
                                   otherSettings, m_certificateStore, m_actionManager->getActions(), m_CMSManager,
                                   m_enabledPlugins, m_plugins, m_mainWindow);

    auto getShortcuts = [this]()
    {
        QList<QList<QKeySequence>> shortcuts;
        for (const QAction* action : m_actionManager->getActions())
        {
            shortcuts << (action ? action->shortcuts() : QList<QKeySequence>());
        }
        return shortcuts;
    };
    const QList<QList<QKeySequence>> oldShortcuts = getShortcuts();

    if (dialog.exec() == QDialog::Accepted)
    {
        const bool pluginsChanged = m_enabledPlugins != dialog.getEnabledPlugins();

        changeSettings(dialog.getSettings(), dialog.getCMSSettings());

        for (PDFProgramController* controller : std::as_const(s_controllers))
        {
            if (controller->m_recentFileManager)
            {
                controller->m_recentFileManager->setRecentFilesLimit(dialog.getOtherSettings().maximumRecentFileCount);
            }
        }

        m_certificateStore = dialog.getCertificateStore();
        shareTrustedCertificates();

        if (getShortcuts() != oldShortcuts)
        {
            QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
            PDFActionManager::writeShortcuts(settings, m_actionManager->getActions());

            for (PDFProgramController* controller : std::as_const(s_controllers))
            {
                if (controller != this)
                {
                    PDFActionManager::readShortcuts(settings, controller->m_actionManager->getActions());
                }
            }
        }

        if (pluginsChanged)
        {
            m_enabledPlugins = dialog.getEnabledPlugins();
            writePluginSettings();

            for (PDFProgramController* controller : std::as_const(s_controllers))
            {
                controller->m_enabledPlugins = m_enabledPlugins;
            }

            QMessageBox::information(m_mainWindow, tr("Plugins"), tr("Plugin on/off state has been changed. Please restart application to apply settings."));
        }
    }
}

void PDFProgramController::onActionCertificateManagerTriggered()
{
    pdf::PDFCertificateManagerDialog dialog(getMainWindow());
    dialog.exec();
}

void PDFProgramController::onDrawSpaceChanged()
{
    if (!m_isDocumentSetInProgress)
    {
        m_mainWindowInterface->updateUI(false);
    }
}

void PDFProgramController::onPageLayoutChanged()
{
    m_mainWindowInterface->updateUI(false);
    updatePageLayoutActions();
}

void PDFProgramController::onActionOpenTriggered()
{
    QString fileName = QFileDialog::getOpenFileName(m_mainWindow, tr("Select PDF document"), m_settings->getDirectory(), pdf::PDFDocumentCreator::getFileDialogFilter(true));
    if (!fileName.isEmpty())
    {
        requestOpenDocument(fileName);
    }
}

void PDFProgramController::onActionCloseTriggered()
{
    if (askForSaveDocumentBeforeClose())
    {
        closeDocument();
        Q_EMIT documentClosedByUser();
    }
}

void PDFProgramController::onActionGetSource()
{
    QDesktopServices::openUrl(QUrl("https://github.com/JakubMelka/PDF4QT"));
}

void PDFProgramController::onActionBecomeSponsor()
{
    QDesktopServices::openUrl(QUrl("https://github.com/sponsors/JakubMelka"));
}

void PDFProgramController::onActionAutomaticDocumentRefresh()
{
    updateFileWatcher();
}

void PDFProgramController::onActionBookmarkPage()
{
    std::vector<pdf::PDFInteger> currentPages = m_pdfWidget->getDrawWidget()->getCurrentPages();
    if (!currentPages.empty())
    {
        m_bookmarkManager->toggleBookmark(currentPages.front());
    }
}

void PDFProgramController::onActionBookmarkGoToNext()
{
    m_bookmarkManager->goToNextBookmark();
}

void PDFProgramController::onActionBookmarkGoToPrevious()
{
    m_bookmarkManager->goToPreviousBookmark();
}

void PDFProgramController::onActionBookmarkExport()
{
    if (!m_pdfDocument)
    {
        return;
    }

    QFileInfo fileInfo(m_fileInfo.originalFileName);
    QString saveFileName = QFileDialog::getSaveFileName(m_mainWindow, tr("Export Bookmarks As"), fileInfo.dir().absoluteFilePath(m_fileInfo.originalFileName).replace(".pdf", ".json"), tr("JSON (*.json);;All files (*.*)"));
    if (!saveFileName.isEmpty())
    {
        m_bookmarkManager->saveToFile(saveFileName);
    }
}

void PDFProgramController::onActionBookmarkImport()
{
    if (!m_pdfDocument)
    {
        return;
    }

    QFileInfo fileInfo(m_fileInfo.originalFileName);
    QString fileName = QFileDialog::getOpenFileName(m_mainWindow, tr("Select PDF document"), fileInfo.dir().absolutePath(), tr("JSON (*.json)"));
    if (!fileName.isEmpty())
    {
        m_bookmarkManager->loadFromFile(fileName);
    }
}

void PDFProgramController::onActionBookmarkGenerateAutomatically(bool checked)
{
    auto settings = m_settings->getSettings();
    settings.m_autoGenerateBookmarks = checked;
    m_settings->setSettings(settings);
    changeWrittenSettings([checked](PDFViewerSettings& writtenSettings)
    {
        PDFViewerSettings::Settings values = writtenSettings.getSettings();
        values.m_autoGenerateBookmarks = checked;
        writtenSettings.setSettings(values);
    });
    m_bookmarkManager->setGenerateBookmarksAutomatically(checked);
}

void PDFProgramController::onPageRenderingErrorsChanged(pdf::PDFInteger pageIndex, int errorsCount)
{
    if (errorsCount > 0)
    {
        m_mainWindowInterface->setStatusBarMessage(tr("Rendering of page %1: %n error(s) occurred.", nullptr, errorsCount).arg(pageIndex + 1), 4000);
    }
}

}   // namespace pdfviewer
