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


#include "pdfcadinterface.h"
#include "pdfcommandline.h"
#include "pdfactioncombobox.h"
#include "pdfprogramcontroller.h"
#include "pdfribbon.h"
#include "pdfdraftingsettings.h"
#include "pdfmodifytool.h"
#include "pdftrimtool.h"
#include "pdfadvancedtools.h"
#include "pdfwidgetannotation.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfwidgetutils.h"
#include "pdfmeasure.h"
#include "pdfplugin.h"
#include "pdfdocument.h"

#include <QAction>
#include <QActionGroup>
#include <QCoreApplication>
#include <QLocale>
#include <QMainWindow>
#include <QMenu>
#include <QSettings>
#include <QStatusBar>
#include <QToolBar>
#include <QToolButton>

#include "pdfdbgheap.h"

namespace pdfviewer
{

PDFCadInterface::PDFCadInterface(QMainWindow* mainWindow,
                                 PDFProgramController* programController,
                                 PDFActionManager* actionManager,
                                 PDFRibbon* ribbon,
                                 PDFActionComboBox* actionComboBox) :
    BaseClass(mainWindow),
    m_mainWindow(mainWindow),
    m_programController(programController),
    m_actionManager(actionManager),
    m_ribbon(ribbon),
    m_actionComboBox(actionComboBox)
{

}

PDFCadInterface::~PDFCadInterface()
{
    if (m_commandLine && m_programController && m_programController->getPdfWidget())
    {
        m_programController->getPdfWidget()->removeInputInterface(m_commandLine);
    }
}

const std::vector<PDFCadInterface::ChangedShortcut>& PDFCadInterface::getChangedShortcuts()
{
    // Jakub Melka: single keys of these commands were given to the commands, which
    // have them in AutoCAD (M move, C circle, E erase, U undo, F fillet, P pan), and
    // F3 switches the object snap. A user, who has the old shortcuts stored in the
    // settings, gets the new defaults once.
    static const std::vector<ChangedShortcut> changedShortcuts =
    {
        { "actionCreateCloudRectangle", "C" },
        { "actionCreateEllipse", "E" },
        { "actionCreateTextHighlight", "U" },
        { "actionCreateFreehandCurve", "F" },
        { "actionCreatePolyline", "P" },
        { "actionMeasureLastUsed", "M" },
        { "actionFindNext", "F3" },
        { "actionFindPrevious", "Shift+F3" }
    };

    return changedShortcuts;
}

void PDFCadInterface::initialize()
{
    // Settings of the drafting aids are shared by the tabs, they are read once
    pdf::PDFDraftingSettings* draftingSettings = pdf::PDFDraftingSettings::getInstance();
    if (!draftingSettings->property("pdf4qtSettingsRead").toBool())
    {
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
        draftingSettings->readSettings(settings);
        draftingSettings->setProperty("pdf4qtSettingsRead", true);
    }

    createDrawCommands();
    createModifyCommands();
    createDraftingSwitches();
    createCommandLine();

    // Lengths typed into the markup lines are lengths at the scale of the sheet
    for (pdf::PDFCreateLineTypeTool* tool : m_programController->findChildren<pdf::PDFCreateLineTypeTool*>())
    {
        tool->setLengthScaleProvider([this](pdf::PDFInteger pageIndex, const QPointF& point) { return getLengthScale(pageIndex, point); });
    }

    // Shortcuts of the new commands, as the user has changed them
    m_actionManager->recordDefaultShortcuts();
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    PDFActionManager::readShortcuts(settings, m_actions);

    migrateShortcuts();
    addAliasesToToolTips();
    updateDraftingSwitches();

    connect(draftingSettings, &pdf::PDFDraftingSettings::changed, this, [this]()
    {
        updateDraftingSwitches();

        QSettings changedSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
        pdf::PDFDraftingSettings::getInstance()->writeSettings(changedSettings);
    });
}

QAction* PDFCadInterface::createAction(const QString& name, const QString& text, const QString& icon, const QString& toolTip, bool checkable)
{
    QAction* action = new QAction(QIcon(QStringLiteral(":/resources/%1.svg").arg(icon)), text, m_mainWindow);
    action->setObjectName(name);
    action->setToolTip(toolTip);
    action->setCheckable(checkable);
    m_actionManager->addAdditionalAction(action);
    m_mainWindow->addAction(action);
    m_actions.push_back(action);
    return action;
}

pdf::PDFLengthEntry::Scale PDFCadInterface::getLengthScale(pdf::PDFInteger pageIndex, const QPointF& point) const
{
    pdf::PDFLengthEntry::Scale scale;

    const pdf::PDFDocument* document = m_programController->getDocument();
    if (document)
    {
        for (pdf::PDFPlugin* plugin : m_programController->getPlugins())
        {
            const pdf::PDFObject measureObject = plugin->getMeasureAt(pageIndex, point);
            if (measureObject.isNull())
            {
                continue;
            }

            const pdf::PDFMeasure measure = pdf::PDFMeasure::parse(&document->getStorage(), measureObject);
            if (measure.isValid() && measure.getUnitsPerUserSpaceUnit() > 0.0 && !measure.getUnitLabel().isEmpty())
            {
                scale.unitsPerPagePoint = measure.getUnitsPerUserSpaceUnit();
                scale.unit = measure.getUnitLabel();
                return scale;
            }
        }
    }

    // The sheet has no scale, the distance is a distance on the paper
    scale.unitsPerPagePoint = 1.0 / 72.0;
    scale.unit = QStringLiteral("in");
    return scale;
}

void PDFCadInterface::createDrawCommands()
{
    pdf::PDFToolManager* toolManager = m_programController->getToolManager();
    pdf::PDFDrawWidgetProxy* proxy = m_programController->getPdfWidget()->getDrawWidgetProxy();

    // Circle by its center and radius, the ellipse of the markups is drawn by its box
    m_circleAction = createAction(QStringLiteral("actionCreateCircle"), tr("&Circle"), QStringLiteral("cad-circle"),
                                  tr("Draw a circle by its center and radius: click the center, then a point of the circle, or type the radius. The points snap to the drawing."), true);
    m_circleAction->setShortcut(QKeySequence(Qt::Key_C));
    m_circleAction->setEnabled(m_programController->getDocument() != nullptr);

    pdf::PDFCreateCircleTool* circleTool = new pdf::PDFCreateCircleTool(proxy, toolManager, m_circleAction, this);
    circleTool->setLengthScaleProvider([this](pdf::PDFInteger pageIndex, const QPointF& point) { return getLengthScale(pageIndex, point); });
    toolManager->addTool(circleTool);

    if (m_ribbon)
    {
        m_ribbon->getGroup("comment", "drawing", tr("Drawing"))->addSmallAction(m_circleAction);
    }
}

void PDFCadInterface::createModifyCommands()
{
    pdf::PDFToolManager* toolManager = m_programController->getToolManager();
    pdf::PDFDrawWidgetProxy* proxy = m_programController->getPdfWidget()->getDrawWidgetProxy();

    struct ModifyCommand
    {
        pdf::PDFModifyTool::Operation operation;
        QString name;
        QString text;
        QString icon;
        QString toolTip;
    };

    const std::vector<ModifyCommand> commands =
    {
        { pdf::PDFModifyTool::Operation::Move, QStringLiteral("actionCadMove"), tr("&Move"), QStringLiteral("cad-move"),
          tr("Move the selected markups by a base point: click the base point and the second point, or type the distance. The points snap to the drawing.") },
        { pdf::PDFModifyTool::Operation::Copy, QStringLiteral("actionCadCopy"), tr("&Copy"), QStringLiteral("cad-copy"),
          tr("Copy the selected markups by a base point: click the base point, then the place of each copy. Enter ends.") },
        { pdf::PDFModifyTool::Operation::Rotate, QStringLiteral("actionCadRotate"), tr("&Rotate"), QStringLiteral("cad-rotate"),
          tr("Rotate the selected markups around a point: click the center, then the direction, or type the angle in degrees.") },
        { pdf::PDFModifyTool::Operation::Mirror, QStringLiteral("actionCadMirror"), tr("M&irror"), QStringLiteral("cad-mirror"),
          tr("Mirror the selected markups by a line: click two points of the mirror line. A mirrored copy is made, Ctrl + click mirrors the markups themselves.") },
        { pdf::PDFModifyTool::Operation::Scale, QStringLiteral("actionCadScale"), tr("&Scale"), QStringLiteral("cad-scale"),
          tr("Scale the selected markups from a base point: type the factor, or click a reference length and its new length.") }
    };

    const bool hasDocument = m_programController->getDocument() != nullptr;

    std::vector<QAction*> modifyActions;
    for (const ModifyCommand& command : commands)
    {
        QAction* action = createAction(command.name, command.text, command.icon, command.toolTip, true);
        action->setEnabled(hasDocument);
        modifyActions.push_back(action);

        pdf::PDFModifyTool* tool = new pdf::PDFModifyTool(proxy, command.operation, action, this);
        tool->setLengthScaleProvider([this](pdf::PDFInteger pageIndex, const QPointF& point) { return getLengthScale(pageIndex, point); });
        toolManager->addTool(tool);
    }

    m_moveAction = modifyActions.front();
    m_moveAction->setShortcut(QKeySequence(Qt::Key_M));

    // Trim runs until Enter, the cutting edges are its option (TR, Enter, T, Enter)
    QAction* trimAction = createAction(QStringLiteral("actionCadTrim"), tr("&Trim"), QStringLiteral("cad-trim"),
                                       tr("Trim lines at the edges of other markups: click the piece to remove, or drag across more lines. Shift + click extends a line to the next edge. A line, which crosses nothing, is deleted. Enter ends."), true);
    trimAction->setEnabled(hasDocument);
    pdf::PDFTrimTool* trimTool = new pdf::PDFTrimTool(proxy, trimAction, this);
    trimTool->setOptionKeyFunction([this]() { return !m_commandLineAction || !m_commandLineAction->isChecked(); });
    toolManager->addTool(trimTool);

    QAction* trimEdgesAction = createAction(QStringLiteral("actionCadTrimEdges"), tr("Trim to &Chosen Edges"), QStringLiteral("cad-trim-edges"),
                                            tr("Choose the cutting edges first - markups or lines of the drawing - and press Enter, then click the pieces to remove. Only the chosen edges trim."), false);
    trimEdgesAction->setEnabled(hasDocument);
    connect(trimEdgesAction, &QAction::triggered, trimTool, &pdf::PDFTrimTool::selectEdges);
    connect(trimAction, &QAction::enabledChanged, trimEdgesAction, &QAction::setEnabled);

    m_eraseAction = createAction(QStringLiteral("actionCadErase"), tr("&Erase"), QStringLiteral("cad-erase"),
                                 tr("Erase the selected markups. Without a selection, click the markups to erase."), false);
    m_eraseAction->setEnabled(hasDocument);
    connect(m_eraseAction, &QAction::triggered, this, &PDFCadInterface::onEraseTriggered);
    connect(m_moveAction, &QAction::enabledChanged, this, &PDFCadInterface::updateEraseAction);

    connect(toolManager, &pdf::PDFToolManager::activeToolChanged, this, &PDFCadInterface::onActiveToolChanged);
}

QAction* PDFCadInterface::getAction(const QString& name) const
{
    for (QAction* action : m_actions)
    {
        if (action->objectName() == name)
        {
            return action;
        }
    }

    return nullptr;
}

void PDFCadInterface::updateEraseAction()
{
    m_eraseAction->setEnabled(m_moveAction->isEnabled());
}

void PDFCadInterface::onEraseTriggered()
{
    pdf::PDFWidgetAnnotationManager* annotationManager = m_programController->getPdfWidget()->getDrawWidgetProxy()->getAnnotationManager();
    if (annotationManager && annotationManager->hasSelection())
    {
        annotationManager->deleteSelectedAnnotations();
        return;
    }

    // Nothing is selected: the markups are erased by clicking them
    if (QAction* deleteAction = m_actionManager->getAction(PDFActionManager::DeleteAnnotation))
    {
        if (deleteAction->isEnabled() && !deleteAction->isChecked())
        {
            deleteAction->trigger();
        }
    }
}

void PDFCadInterface::createDraftingSwitches()
{
    pdf::PDFDraftingSettings* draftingSettings = pdf::PDFDraftingSettings::getInstance();

    m_objectSnapAction = createAction(QStringLiteral("actionCadObjectSnap"), tr("Object &Snap"), QStringLiteral("cad-osnap"),
                                      tr("Object snap: picked points snap to the end points, midpoints and intersections of the lines of the drawing and of the markups. The arrow chooses the snap modes."), true);
    m_objectSnapAction->setShortcut(QKeySequence(Qt::Key_F3));
    m_objectSnapAction->setProperty("cadSwitch", true);
    connect(m_objectSnapAction, &QAction::triggered, draftingSettings, &pdf::PDFDraftingSettings::setObjectSnapEnabled);

    m_orthoAction = createAction(QStringLiteral("actionCadOrtho"), tr("&Ortho Mode"), QStringLiteral("cad-ortho"),
                                 tr("Ortho mode: the next point of a line is horizontal or vertical from the last one. A point snapped to the drawing is not moved."), true);
    m_orthoAction->setShortcut(QKeySequence(Qt::Key_F8));
    m_orthoAction->setProperty("cadSwitch", true);
    connect(m_orthoAction, &QAction::triggered, draftingSettings, &pdf::PDFDraftingSettings::setOrthoEnabled);

    m_polarAction = createAction(QStringLiteral("actionCadPolar"), tr("&Polar Tracking"), QStringLiteral("cad-polar"),
                                 tr("Polar tracking: the next point of a line is caught by the directions at multiples of the polar angle. The arrow chooses the angle."), true);
    m_polarAction->setShortcut(QKeySequence(Qt::Key_F10));
    m_polarAction->setProperty("cadSwitch", true);
    connect(m_polarAction, &QAction::triggered, draftingSettings, &pdf::PDFDraftingSettings::setPolarEnabled);

    // Snap modes
    m_snapModesMenu = new QMenu(m_mainWindow);
    m_snapModesMenu->setObjectName("cadSnapModesMenu");
    for (const pdf::PDFDraftingSettings::SnapMode mode : pdf::PDFDraftingSettings::getAllSnapModes())
    {
        QAction* action = m_snapModesMenu->addAction(pdf::PDFDraftingSettings::getSnapModeName(mode));
        action->setCheckable(true);
        action->setData(int(mode));
        connect(action, &QAction::triggered, draftingSettings, [draftingSettings, mode](bool checked) { draftingSettings->setSnapMode(mode, checked); });
        m_snapModeActions.append(action);
    }

    // Polar angles
    m_polarAnglesMenu = new QMenu(m_mainWindow);
    m_polarAnglesMenu->setObjectName("cadPolarAnglesMenu");
    QActionGroup* polarGroup = new QActionGroup(m_polarAnglesMenu);
    for (const pdf::PDFReal angle : pdf::PDFDraftingSettings::getPolarAngles())
    {
        QAction* action = m_polarAnglesMenu->addAction(tr("%1°").arg(QLocale().toString(angle)));
        action->setCheckable(true);
        action->setData(angle);
        polarGroup->addAction(action);
        connect(action, &QAction::triggered, draftingSettings, [draftingSettings, angle]()
        {
            draftingSettings->setPolarAngle(angle);
            draftingSettings->setPolarEnabled(true);
        });
        m_polarAngleActions.append(action);
    }

    // Switches of the status bar, as the CAD programs have them
    QStatusBar* statusBar = m_mainWindow->statusBar();
    auto addSwitch = [statusBar](QAction* action, const QString& name, const QString& text, QMenu* menu)
    {
        QToolButton* button = new QToolButton(statusBar);
        button->setObjectName(name);
        button->setDefaultAction(action);
        button->setText(text);
        button->setToolButtonStyle(Qt::ToolButtonTextOnly);
        button->setAutoRaise(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setProperty("cadSwitchButton", true);
        if (menu)
        {
            button->setMenu(menu);
            button->setPopupMode(QToolButton::MenuButtonPopup);
        }

        // The default action sets its text to the button, the short name stays
        QObject::connect(action, &QAction::changed, button, [button, text]()
        {
            if (button->text() != text)
            {
                button->setText(text);
            }
        });

        statusBar->addPermanentWidget(button);
        return button;
    };

    addSwitch(m_objectSnapAction, QStringLiteral("cadObjectSnapButton"), tr("OSNAP"), m_snapModesMenu);
    addSwitch(m_orthoAction, QStringLiteral("cadOrthoButton"), tr("ORTHO"), nullptr);
    addSwitch(m_polarAction, QStringLiteral("cadPolarButton"), tr("POLAR"), m_polarAnglesMenu);
}

void PDFCadInterface::updateDraftingSwitches()
{
    const pdf::PDFDraftingSettings* draftingSettings = pdf::PDFDraftingSettings::getInstance();

    m_objectSnapAction->setChecked(draftingSettings->isObjectSnapEnabled());
    m_orthoAction->setChecked(draftingSettings->isOrthoEnabled());
    m_polarAction->setChecked(draftingSettings->isPolarEnabled());

    for (QAction* action : m_snapModeActions)
    {
        action->setChecked(draftingSettings->getSnapModes().testFlag(pdf::PDFDraftingSettings::SnapMode(action->data().toInt())));
    }

    for (QAction* action : m_polarAngleActions)
    {
        action->setChecked(qFuzzyCompare(action->data().toDouble(), draftingSettings->getPolarAngle()));
    }
}

void PDFCadInterface::createCommandLine()
{
    m_commandLine = new PDFCommandLine(m_mainWindow);
    m_commandLine->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    PDFActionManager* actionManager = m_actionManager;
    m_commandLine->setActionProvider([actionManager]() { return actionManager->getActions(); });

    PDFActionComboBox* actionComboBox = m_actionComboBox;
    m_commandLine->setActionSearch([actionComboBox](const QString& text) -> QAction*
    {
        if (actionComboBox)
        {
            for (const PDFActionComboBox::Match& match : actionComboBox->findActions(text))
            {
                if (match.action && match.action->isEnabled())
                {
                    return match.action;
                }
            }
        }

        return nullptr;
    });

    pdf::PDFToolManager* toolManager = m_programController->getToolManager();
    m_commandLine->setToolActiveFunction([toolManager]() { return toolManager && toolManager->isWorkingToolActive(); });

    m_commandLineBar = new QToolBar(tr("Command Line"), m_mainWindow);
    m_commandLineBar->setObjectName("cadCommandLineBar");
    m_commandLineBar->setMovable(false);
    m_commandLineBar->setFloatable(false);
    m_commandLineBar->addWidget(m_commandLine);
    m_mainWindow->addToolBar(Qt::BottomToolBarArea, m_commandLineBar);

    // Keys typed in the page go to the command line
    m_programController->getPdfWidget()->addInputInterface(m_commandLine);
    m_commandLine->setPageWidget(m_programController->getPdfWidget()->getDrawWidget()->getWidget());
    connect(m_commandLine, &PDFCommandLine::pageFocusRequested, this, &PDFCadInterface::focusPage);
    connect(m_commandLine, &PDFCommandLine::commandExecuted, this, &PDFCadInterface::focusPage);

    m_commandLineAction = createAction(QStringLiteral("actionCadCommandLine"), tr("Command &Line"), QStringLiteral("cad-command-line"),
                                       tr("Show the command line: type the short name of a command anywhere in the page (L line, M move, CO copy) and press Enter or Space; Enter alone repeats the last command. When it is hidden, single keys start their commands at once."), true);
    m_commandLineAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_9));
    m_commandLineAction->setProperty("cadSwitch", true);
    connect(m_commandLineAction, &QAction::triggered, this, &PDFCadInterface::setCommandLineVisible);

    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("Drafting");
    const bool isVisible = settings.value("commandLine", true).toBool();
    settings.endGroup();

    m_commandLineAction->setChecked(isVisible);
    m_commandLineBar->setVisible(isVisible);
    m_commandLine->setCaptureEnabled(isVisible);

    // The bar can be hidden also by the menu of the toolbars of the window
    connect(m_commandLineBar, &QToolBar::visibilityChanged, this, [this](bool visible)
    {
        if (m_mainWindow->isVisible() && !m_mainWindow->isMinimized() && m_commandLineAction->isChecked() != visible)
        {
            setCommandLineVisible(visible);
        }
    });

    if (m_ribbon)
    {
        m_ribbon->getGroup("view", "panes", tr("Show"))->addSmallAction(m_commandLineAction);
    }
}

void PDFCadInterface::setCommandLineVisible(bool visible)
{
    m_commandLineAction->setChecked(visible);
    m_commandLine->setCaptureEnabled(visible);
    if (m_commandLineBar->isVisibleTo(m_mainWindow) != visible)
    {
        m_commandLineBar->setVisible(visible);
    }

    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("Drafting");
    settings.setValue("commandLine", visible);
    settings.endGroup();
}

void PDFCadInterface::onActiveToolChanged()
{
    // A tool started from the ribbon is the last command too, Enter starts it again
    pdf::PDFToolManager* toolManager = m_programController->getToolManager();
    const pdf::PDFWidgetTool* activeTool = toolManager ? toolManager->getActiveTool() : nullptr;
    if (activeTool && activeTool->getAction() && !activeTool->isPersistentMode() && m_commandLine)
    {
        m_commandLine->setLastCommand(activeTool->getAction());
    }
}

void PDFCadInterface::focusPage()
{
    if (pdf::PDFWidget* widget = m_programController->getPdfWidget())
    {
        // A window of a tool (style of the markups) must not keep the keyboard
        QWidget* pageWidget = widget->getDrawWidget()->getWidget();
        if (QWidget* window = pageWidget->window(); window && !window->isActiveWindow() && window->isVisible())
        {
            window->activateWindow();
        }

        pageWidget->setFocus(Qt::OtherFocusReason);
    }
}

void PDFCadInterface::addAliasesToToolTips()
{
    // The name typed into the command line is shown in the tooltip of the command
    for (QAction* action : m_actionManager->getActions())
    {
        if (!action || action->property("cadAlias").isValid())
        {
            continue;
        }

        const QString alias = PDFCommandLine::getAlias(action->objectName());
        if (alias.isEmpty())
        {
            continue;
        }

        action->setProperty("cadAlias", alias);
        action->setToolTip(tr("%1\nCommand line: %2").arg(action->toolTip(), alias));
    }
}

void PDFCadInterface::migrateShortcuts()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("Drafting");
    const int shortcutScheme = settings.value("shortcutScheme", 0).toInt();
    settings.endGroup();

    if (shortcutScheme >= 1)
    {
        return;
    }

    bool isChanged = false;
    for (const ChangedShortcut& changedShortcut : getChangedShortcuts())
    {
        const QString actionName = QString::fromLatin1(changedShortcut.actionName);
        const QKeySequence oldShortcut(QString::fromLatin1(changedShortcut.oldShortcuts), QKeySequence::PortableText);

        for (QAction* action : m_actionManager->getActions())
        {
            if (action && action->objectName() == actionName && action->shortcuts().contains(oldShortcut))
            {
                // The old default stored in the settings of the user
                action->setShortcuts(PDFActionManager::getDefaultShortcuts(action));
                isChanged = true;
            }
        }
    }

    settings.beginGroup("Drafting");
    settings.setValue("shortcutScheme", 1);
    settings.endGroup();

    if (isChanged)
    {
        // A new command could not get its key, while the old default of another command
        // used it (C of the circle), now it is free
        settings.beginGroup("Actions");
        const QStringList storedNames = settings.childKeys();
        settings.endGroup();

        std::vector<QAction*> storedActions;
        for (QAction* action : m_actionManager->getActions())
        {
            if (!action)
            {
                continue;
            }

            if (storedNames.contains(action->objectName()))
            {
                storedActions.push_back(action);
            }
            else
            {
                action->setShortcuts(PDFActionManager::getDefaultShortcuts(action));
            }
        }

        PDFActionManager::writeShortcuts(settings, storedActions);
        PDFActionManager::readShortcuts(settings, m_actionManager->getActions());
        PDFActionManager::writeShortcuts(settings, m_actionManager->getActions());
    }
}

}   // namespace pdfviewer
