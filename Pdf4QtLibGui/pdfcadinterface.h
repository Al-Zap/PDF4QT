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


#ifndef PDFCADINTERFACE_H
#define PDFCADINTERFACE_H

#include "pdfviewerglobal.h"
#include "pdflengthentry.h"

#include <QObject>
#include <QList>

#include <vector>

class QAction;
class QMainWindow;
class QMenu;
class QToolBar;
class QToolButton;

namespace pdfviewer
{
class PDFActionComboBox;
class PDFActionManager;
class PDFCommandLine;
class PDFProgramController;
class PDFRibbon;

/// Parts of the editor, which make drawing work as in a CAD application:
///
///  - the command line above the status bar (see \ref PDFCommandLine),
///  - the switches Object Snap (F3), Ortho (F8) and Polar (F10) of the status bar
///    with the snap modes and the polar angle (see pdf::PDFDraftingSettings),
///  - the commands Move, Copy, Rotate, Mirror, Scale (see pdf::PDFModifyTool) and
///    Erase, shown by the main window in the group Home > Modify.
///
/// The main window only creates the object and calls \ref initialize, when the
/// commands of the ribbon and of the plugins exist.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFCadInterface : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFCadInterface(QMainWindow* mainWindow,
                             PDFProgramController* programController,
                             PDFActionManager* actionManager,
                             PDFRibbon* ribbon,
                             PDFActionComboBox* actionComboBox);
    virtual ~PDFCadInterface() override;

    /// Creates the commands, the switches of the status bar and the command line
    void initialize();

    PDFCommandLine* getCommandLine() const { return m_commandLine; }
    QToolBar* getCommandLineBar() const { return m_commandLineBar; }

    /// Returns the commands created by this object
    const std::vector<QAction*>& getActions() const { return m_actions; }

    /// Returns a command created by this object (actionCadMove, actionCreateCircle...),
    /// nullptr, when there is no command of the name. The Home tab of the ribbon is
    /// filled with them by the main window.
    QAction* getAction(const QString& name) const;

    /// Returns the scale of the sheet at a place for a typed distance. Without
    /// a scale of the sheet the distance is typed in inches of the paper.
    pdf::PDFLengthEntry::Scale getLengthScale(pdf::PDFInteger pageIndex, const QPointF& point) const;

    /// Old and new default shortcut of a command, whose single key was given
    /// to the command of that name in the CAD programs
    struct ChangedShortcut
    {
        const char* actionName = nullptr;
        const char* oldShortcuts = nullptr;
    };

    /// Returns the commands, whose default shortcuts were changed with the command line
    static const std::vector<ChangedShortcut>& getChangedShortcuts();

private:
    QAction* createAction(const QString& name, const QString& text, const QString& icon, const QString& toolTip, bool checkable);
    void createDrawCommands();
    void createModifyCommands();
    void createDraftingSwitches();
    void createCommandLine();
    void addAliasesToToolTips();
    void migrateShortcuts();
    void updateDraftingSwitches();
    void updateEraseAction();
    void onEraseTriggered();
    void onActiveToolChanged();
    void focusPage();
    void setCommandLineVisible(bool visible);

    QMainWindow* m_mainWindow;
    PDFProgramController* m_programController;
    PDFActionManager* m_actionManager;
    PDFRibbon* m_ribbon;
    PDFActionComboBox* m_actionComboBox;
    PDFCommandLine* m_commandLine = nullptr;
    QToolBar* m_commandLineBar = nullptr;
    QAction* m_circleAction = nullptr;
    QAction* m_moveAction = nullptr;
    QAction* m_eraseAction = nullptr;
    QAction* m_objectSnapAction = nullptr;
    QAction* m_orthoAction = nullptr;
    QAction* m_polarAction = nullptr;
    QAction* m_commandLineAction = nullptr;
    QMenu* m_snapModesMenu = nullptr;
    QMenu* m_polarAnglesMenu = nullptr;
    QList<QAction*> m_snapModeActions;
    QList<QAction*> m_polarAngleActions;
    std::vector<QAction*> m_actions;
};

}   // namespace pdfviewer

#endif // PDFCADINTERFACE_H
