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

#ifndef PDFRIBBON_H
#define PDFRIBBON_H

#include "pdfviewerglobal.h"

#include <QIcon>
#include <QList>
#include <QString>
#include <QWidget>
#include <QPointer>
#include <QToolButton>

#include <array>
#include <vector>

class QMenu;
class QContextMenuEvent;
class QLabel;
class QAction;
class QTabBar;
class QHBoxLayout;
class QVBoxLayout;
class QScrollArea;
class QStatusBar;
class QStackedWidget;

namespace pdfviewer
{

/// Button of the ribbon. The button is bound to an action (it shows its icon,
/// text and state and triggers it), and it can have a drop down list of other
/// actions. A large button has the icon above the text (wrapped to two lines),
/// a small button has the icon beside the text.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFRibbonButton : public QToolButton
{
    Q_OBJECT

private:
    using BaseClass = QToolButton;

public:
    enum class Size
    {
        Large,      ///< Icon above the text
        Small,      ///< Icon beside the text
        IconOnly    ///< Small icon without the text
    };

    explicit PDFRibbonButton(Size size, QWidget* parent);

    /// Binds the button to the action
    /// \param action Action
    /// \param text Text of the button, the text of the action is used, if it is empty
    void setAction(QAction* action, const QString& text = QString());

    /// Adds a drop down list of actions. If the button is bound to an action, the
    /// arrow opens the list and the button triggers the action, otherwise the
    /// whole button opens the list. A nullptr is a separator.
    /// \param actions Actions of the list
    /// \param rememberLastUsed The button is bound to the action triggered last
    void setActionList(const QList<QAction*>& actions, bool rememberLastUsed);

    /// Uses an existing menu as the drop down list of the button
    void setDropDownMenu(QMenu* menu);

    /// Sets the text and the icon of a button, which is not bound to an action
    void setCaption(const QString& text, const QIcon& icon);

    QAction* getAction() const { return m_action; }
    Size getButtonSize() const { return m_size; }

    /// Returns the name of the command shown on the button (also when the button is reduced to an icon)
    QString getLabel() const;

    /// Changes the size of the button (a group of the ribbon makes its buttons
    /// smaller, when the window is narrow)
    void setButtonSize(Size size);

    /// Returns the text of the action as it is displayed on a button
    /// (without the mnemonics and the ellipsis)
    static QString getCleanText(const QString& text);

    /// Wraps the text to two lines of similar length
    static QString getWrappedText(const QString& text);

    virtual QSize sizeHint() const override;
    virtual QSize minimumSizeHint() const override;

signals:
    /// The text or the visibility of the button has changed, so has its size
    void sizeHintChanged();

    /// The button was clicked, its action is triggered after this signal
    void aboutToTrigger();

protected:
    /// Opens the context menu of the ribbon (add to / remove from the quick access toolbar)
    virtual void contextMenuEvent(QContextMenuEvent* event) override;

private:
    void applyButtonSize();
    void updateFromAction();
    void onClicked();
    void setDisplayedText(const QString& text);

    Size m_size;
    QPointer<QAction> m_action;
    QString m_text;
    bool m_hasFixedText;
};

/// Group of buttons on a page of the ribbon, with a caption below the buttons.
/// The buttons are placed in columns from the left to the right: a large button
/// takes a whole column, small buttons are stacked by three.
///
/// When the window is narrow, the group is reduced step by step (as in the office
/// applications): large buttons become small buttons, then the buttons lose their
/// texts, and at last the whole group is collapsed into a single button, which
/// opens the group in a drop down window.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFRibbonGroup : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFRibbonGroup(const QString& title, QWidget* parent);

    enum class Reduction
    {
        None,           ///< Buttons have the size, which they were created with
        SmallButtons,   ///< Large buttons are small buttons
        IconButtons,    ///< Large and small buttons have no text
        Collapsed,      ///< The group is a single button with a drop down window
        Count
    };

    /// Adds a large button of the action
    PDFRibbonButton* addLargeAction(QAction* action, const QString& text = QString());

    /// Adds a small button of the action
    PDFRibbonButton* addSmallAction(QAction* action, const QString& text = QString());

    /// Adds a small button without the text
    PDFRibbonButton* addIconAction(QAction* action);

    /// Adds a button with a drop down list of the actions. The button triggers the
    /// first action (or the action used last), the arrow opens the list.
    /// \param text Text of the button, texts of the actions are used, if it is empty
    PDFRibbonButton* addActionList(PDFRibbonButton::Size size, const QList<QAction*>& actions, bool rememberLastUsed = true, const QString& text = QString());

    /// Adds a button, which opens the list of the actions
    PDFRibbonButton* addMenu(PDFRibbonButton::Size size, const QString& text, const QIcon& icon, const QList<QAction*>& actions);

    /// Adds a button, which opens an existing menu
    PDFRibbonButton* addMenu(PDFRibbonButton::Size size, const QString& text, const QIcon& icon, QMenu* menu);

    /// Adds a widget, which takes a whole column
    void addWidget(QWidget* widget);

    /// Adds a widget into the column of the small buttons
    void addSmallWidget(QWidget* widget);

    /// Next small button starts a new column
    void breakColumn();

    /// Adds a vertical line between the columns
    void addSeparator();

    /// Returns true, if the group has no buttons and widgets
    bool isEmpty() const { return m_itemCount == 0; }

    QString getTitle() const;

    /// Returns the width of the group with a given reduction. The widths are
    /// cached, the group is laid out only when a width is not known.
    int getReducedWidth(Reduction reduction);

    /// Checks, that the cached width of the current reduction is the width of the laid out
    /// group (the size of a button can change without a notification, for example when
    /// the style is polished). A wrong width is removed from the cache.
    /// \return true, if the cached width is valid
    bool checkReducedWidth();

    /// Reduces the group (or restores it with Reduction::None)
    void setReduction(Reduction reduction);
    Reduction getReduction() const { return m_reduction; }

    /// Returns the button of the collapsed group, or nullptr, if the group was never collapsed
    PDFRibbonButton* getCollapsedButton() const { return m_collapsedButton; }

    /// Returns the drop down window of the collapsed group, or nullptr
    QMenu* getCollapsedMenu() const { return m_collapsedMenu; }

    /// Returns the widget, which contains the buttons of the group (it lies in the
    /// drop down window, while the window of the collapsed group is open)
    QWidget* getContentWidget() const { return m_contentWidget; }

signals:
    /// The size of the group has changed (texts or visibility of the buttons),
    /// the widths of the reductions must be computed again
    void reductionInvalidated();

protected:
    virtual void changeEvent(QEvent* event) override;

private:
    enum class ItemType
    {
        Button,
        Widget,
        SmallWidget,
        ColumnBreak,
        Separator
    };

    struct Item
    {
        ItemType type = ItemType::Widget;
        QWidget* widget = nullptr;
        PDFRibbonButton::Size size = PDFRibbonButton::Size::Large;
    };

    PDFRibbonButton* createButton(PDFRibbonButton::Size size);
    void addItem(ItemType type, QWidget* widget);
    void layoutContent(Reduction reduction);
    void applyReduction(Reduction reduction);
    void invalidateReduction();
    void createCollapsedButton();
    void closeCollapsedMenu();
    void onCollapsedMenuAboutToShow();
    void onCollapsedMenuAboutToHide();

    QVBoxLayout* m_groupLayout;
    QWidget* m_contentWidget;
    QHBoxLayout* m_contentLayout;
    QLabel* m_titleLabel;
    PDFRibbonButton* m_collapsedButton;
    QMenu* m_collapsedMenu;
    QWidget* m_collapsedMenuContainer;
    std::vector<Item> m_items;
    std::array<int, size_t(Reduction::Count)> m_reducedWidths;
    Reduction m_reduction;
    Reduction m_appliedReduction;
    Reduction m_contentReduction;
    int m_itemCount;
    bool m_isUpdatingLayout;
    bool m_isCollapsedMenuOpen;
};

/// Page (tab) of the ribbon, it consists of the groups
class PDF4QTLIBGUILIBSHARED_EXPORT PDFRibbonPage : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFRibbonPage(const QString& id, QWidget* parent);

    const QString& getId() const { return m_id; }

    /// Returns the group with a given identifier, the group is created
    /// at the end of the page, if it does not exist.
    PDFRibbonGroup* getGroup(const QString& id, const QString& title);

    /// Returns the group with a given identifier, or nullptr
    PDFRibbonGroup* findGroup(const QString& id) const;

    /// Hides the groups without buttons
    void updateGroups();

    /// Reduces the groups, so the page fits into a given width. The groups are reduced
    /// from the right to the left, all groups get small buttons first, then they lose
    /// the texts of the buttons, and then they are collapsed.
    /// \return true, if the page fits
    bool fitToWidth(int width);

    /// Returns the groups of the page
    std::vector<PDFRibbonGroup*> getGroups() const;

signals:
    void reductionInvalidated();

private:
    bool fitGroupsToWidth(const std::vector<PDFRibbonGroup*>& groups, int width);

    QString m_id;
    QHBoxLayout* m_layout;
    std::vector<std::pair<QString, PDFRibbonGroup*>> m_groups;
};

/// Quick access toolbar of the ribbon: small buttons of the commands, which the user
/// has pinned, and a button with the menu, which customizes the toolbar. It lies in its
/// own row above the tabs, or in the row of the tabs next to the search box.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFRibbonQuickAccessBar : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFRibbonQuickAccessBar(QWidget* parent);

    /// Sets the pinned commands (duplicates and nullptr are skipped)
    void setActions(const QList<QAction*>& actions);
    const QList<QAction*>& getActions() const { return m_actions; }
    bool containsAction(const QAction* action) const { return m_actions.contains(action); }

    /// Pins the command at the end of the toolbar, returns false, if it is pinned already
    bool pinAction(QAction* action);

    /// Removes the command from the toolbar, returns false, if it was not pinned
    bool unpinAction(QAction* action);

    /// Commands offered as check boxes in the customize menu (common commands)
    void setSuggestedActions(const QList<QAction*>& actions);

    /// Commands at the end of the customize menu (dialogs, profiles), nullptr is a separator
    void setCustomizeActions(const QList<QAction*>& actions);

    /// Returns the menu of the customize button, it is filled, when it is shown
    QMenu* getCustomizeMenu() const { return m_customizeMenu; }

    /// Fills the customize menu (it is called, when the menu is about to show)
    void updateCustomizeMenu();

    /// Returns the buttons of the pinned commands
    QList<PDFRibbonButton*> getButtons() const;

signals:
    /// The pinned commands were changed (by the user or by the program)
    void actionsChanged();

private:
    void rebuildButtons();
    void onActionDestroyed(QObject* object);

    QHBoxLayout* m_layout;
    QToolButton* m_customizeButton;
    QMenu* m_customizeMenu;
    QList<QAction*> m_actions;
    QList<PDFRibbonButton*> m_buttons;
    QList<QPointer<QAction>> m_suggestedActions;
    QList<QPointer<QAction>> m_customizeActions;
};

/// Ribbon: the application button (File), tabs with pages of grouped buttons
/// and an area for widgets on the right side of the tabs. It replaces the menu
/// bar and the toolbars of the main window.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFRibbon : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFRibbon(QWidget* parent);

    /// Sets the menu opened by the application button
    void setFileMenu(const QString& text, QMenu* menu);

    /// Adds a new page at the end of the ribbon
    PDFRibbonPage* addPage(const QString& id, const QString& title);

    /// Returns the page with a given identifier, or nullptr
    PDFRibbonPage* getPage(const QString& id) const;

    /// Returns the group of a page, the group is created, if it does not exist.
    /// Returns nullptr, if the page does not exist.
    PDFRibbonGroup* getGroup(const QString& pageId, const QString& groupId, const QString& title);

    /// Adds a widget to the right side of the tabs. A widget with a positive minimum
    /// width (for example a search box) is shrunk down to this width, when the window
    /// is narrow, and hidden, if even this does not fit. Only one such widget is supported.
    /// \param widget Widget
    /// \param minimumWidth Minimum width of the shrinkable widget, 0 for a widget of a fixed size
    void addCornerWidget(QWidget* widget, int minimumWidth = 0);

    /// Adds a small button of the action to the right side of the tabs
    PDFRibbonButton* addCornerAction(QAction* action);

    void setCurrentPage(const QString& id);
    QString getCurrentPageId() const;

    /// Pages are hidden in the collapsed ribbon, only the tabs are visible
    void setCollapsed(bool collapsed);
    bool isCollapsed() const { return m_isCollapsed; }

    /// Hides the groups without buttons, call it after the ribbon is filled
    void updateGroups();

    /// Returns the style sheet of the ribbon and of the main window
    /// \param isDarkTheme Colors for the dark theme
    static QString createStyleSheet(bool isDarkTheme);

    /// Accent color of the user interface
    static QColor getAccentColor(bool isDarkTheme);

    enum class QuickAccessPosition
    {
        AboveRibbon,    ///< Own row above the tabs
        TabRow          ///< In the row of the tabs, on the left of the search box
    };

    /// Returns the quick access toolbar
    PDFRibbonQuickAccessBar* getQuickAccessBar() const { return m_quickAccessBar; }

    void setQuickAccessPosition(QuickAccessPosition position);
    QuickAccessPosition getQuickAccessPosition() const { return m_quickAccessPosition; }

    /// Returns the checkable action, which moves the quick access toolbar into the row of the tabs
    QAction* getQuickAccessPositionAction() const { return m_quickAccessPositionAction; }

    /// Command of the ribbon: an action of a button with the place of the button
    struct Command
    {
        QAction* action = nullptr;
        QString label; ///< Text of the button (or of the item of its menu)
        QString pageId;
        QString pageTitle;
        QString groupTitle;
    };

    /// Returns the commands of the buttons of all pages in the order of the pages
    /// and the groups. Each action is listed once (at its first place). Actions of
    /// the drop down lists of the buttons are listed too. The first page is a selection
    /// of the most used commands: a command, which is also on another page, is listed
    /// at its place on that page.
    std::vector<Command> getCommands() const;

    /// Returns the title of the page (without the mnemonic)
    QString getPageTitle(const QString& id) const;

    /// Creates the context menu of a button (pin to / remove from the quick access toolbar,
    /// position of the toolbar, collapse of the ribbon). The caller owns the menu.
    QMenu* createButtonContextMenu(PDFRibbonButton* button, QWidget* parent);

signals:
    void collapsedChanged(bool collapsed);
    void currentPageChanged(const QString& id);
    void quickAccessPositionChanged();

protected:
    virtual void resizeEvent(QResizeEvent* event) override;
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void onCurrentTabChanged(int index);
    void updateScrollButtons();
    void updateTabRow();
    void updateReduction();
    void scheduleReduction();
    void scrollPage(int direction);

    QToolButton* m_fileButton;
    QWidget* m_quickAccessRow;
    PDFRibbonQuickAccessBar* m_quickAccessBar;
    QAction* m_quickAccessPositionAction;
    QuickAccessPosition m_quickAccessPosition;
    QTabBar* m_tabBar;
    QHBoxLayout* m_tabRowLayout;
    QHBoxLayout* m_cornerLayout;
    QPointer<QWidget> m_shrinkableCornerWidget;
    int m_shrinkableMinimumWidth;
    int m_shrinkablePreferredWidth;
    QScrollArea* m_scrollArea;
    QStackedWidget* m_stackedWidget;
    QToolButton* m_scrollLeftButton;
    QToolButton* m_scrollRightButton;
    std::vector<PDFRibbonPage*> m_pages;
    bool m_isCollapsed;
    bool m_isReductionScheduled;
};

/// Hides the less important permanent widgets of the status bar (page layout, zoom
/// slider, ...), while a message is shown, which would be cut off by them. The
/// widgets are shown again, when the message is cleared. The widgets are hidden too,
/// when the window is narrower than all of them (they don't set the minimum width of
/// the window).
class PDF4QTLIBGUILIBSHARED_EXPORT PDFStatusBarMessageFitter : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFStatusBarMessageFitter(QStatusBar* statusBar);

    /// Adds widgets, which are hidden together. Widgets added first are hidden first.
    void addWidgets(const QList<QWidget*>& widgets);

    /// Shows or hides the widgets for the current message and width of the status bar
    void update();

    /// Returns the width available for the message (between the left side of the
    /// status bar and the first visible permanent widget)
    int getMessageWidth() const;

    /// Returns the width needed to show the message
    static int getRequiredWidth(const QStatusBar* statusBar, const QString& message);

protected:
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QStatusBar* m_statusBar;
    std::vector<std::vector<QPointer<QWidget>>> m_groups;
    bool m_isUpdating;
};

}   // namespace pdfviewer

#endif // PDFRIBBON_H
