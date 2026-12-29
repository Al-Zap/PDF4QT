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

#ifndef PDFWIDGETUTILS_H
#define PDFWIDGETUTILS_H

#include "pdfwidgetsglobal.h"
#include "pdfglobal.h"

#include <QIcon>
#include <QWidget>
#include <QCoreApplication>

class QDockWidget;
class QMainWindow;

namespace pdf
{

class PDF4QTLIBWIDGETSSHARED_EXPORT PDFWidgetUtils
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFWidgetUtils)

public:
    PDFWidgetUtils() = delete;

    /// Returns the nearest main window, in which the widget lies, or nullptr. In the window
    /// of the tabs it is the window of the document, while QWidget::window returns the
    /// window of all tabs, which has no status bar.
    /// \param widget Widget
    static QMainWindow* getMainWindow(QWidget* widget);

    /// Adds a panel to the area of the main window. When there are other panels in the area,
    /// the panels are tabs, so each of them has the full height instead of a part of it.
    /// \param mainWindow Main window
    /// \param area Area of the panel
    /// \param panel Panel
    static void addPanel(QMainWindow* mainWindow, Qt::DockWidgetArea area, QDockWidget* panel);

    /// Makes tabs of all panels docked in the area of the main window
    /// \param mainWindow Main window
    /// \param area Area of the panels
    static void tabifyPanels(QMainWindow* mainWindow, Qt::DockWidgetArea area);

    /// Protects the value of a spin box, of a combo box or of a similar widget lying in a
    /// scrolled area (such as a cell of a table) from the mouse wheel. The wheel changes
    /// the value only when the widget has the focus, otherwise the area is scrolled, so
    /// a price is not changed by scrolling the table with the cursor over it.
    /// \param widget Widget
    static void ignoreWheelWithoutFocus(QWidget* widget);

    /// Returns the name (of a file, layer, folder...) as a text of a menu item or of a tab.
    /// An ampersand would otherwise underline the next letter and disappear, so the
    /// plans "E&S.pdf" were shown as "ES.pdf".
    /// \param name Name given by the user
    static QString getMenuText(const QString& name);

    /// Tells the user, that the file has been written, and offers to open it or to show
    /// its folder, so an export does not end without any answer.
    /// \param parent Parent widget of the message
    /// \param title Title of the message
    /// \param fileName Written file
    static void showWrittenFile(QWidget* parent, const QString& title, const QString& fileName);

    /// Asks for the name of a file to write. A name without one of the suffixes gets it, also
    /// a name with another dot ("Smith St. Lighting", "Phase 1.2"); when a file of the name with
    /// the suffix already exists, the user is asked before it is overwritten, because the
    /// dialog asked only about the typed name.
    /// \param parent Parent widget
    /// \param title Title of the dialog
    /// \param defaultFileName Offered file name
    /// \param filter Filters of the dialog
    /// \param suffixes Suffixes of the written files (without the dot)
    /// \param selectedFilter Selected filter (can be nullptr)
    /// \returns File name, or an empty text when the user cancels the dialog
    static QString getSaveFileName(QWidget* parent,
                                   const QString& title,
                                   const QString& defaultFileName,
                                   const QString& filter,
                                   const QStringList& suffixes,
                                   QString* selectedFilter = nullptr);

    /// Returns the file name with one of the suffixes. A name without them gets the
    /// suffix of the selected filter, or the first one.
    /// \param fileName File name
    /// \param suffixes Suffixes (without the dot)
    /// \param selectedFilter Selected filter, such as "Excel workbooks (*.xlsx)"
    static QString ensureSuffix(const QString& fileName, const QStringList& suffixes, const QString& selectedFilter = QString());

    /// Converts size in MM to pixel size
    static int getPixelSize(const QPaintDevice* device, pdf::PDFReal sizeMM);

    /// Scale horizontal DPI value
    /// \param device Paint device to obtain logical DPI for scaling
    static int scaleDPI_x(const QPaintDevice* device, int unscaledSize);

    /// Scale vertical DPI value
    /// \param device Paint device to obtain logical DPI for scaling
    static int scaleDPI_y(const QPaintDevice* device, int unscaledSize);

    /// Scale horizontal DPI value
    /// \param device Paint device to obtain logical DPI for scaling
    static PDFReal scaleDPI_x(const QPaintDevice* device, PDFReal unscaledSize);

    /// Scales widget based on DPI
    /// \param widget Widget to be scaled
    /// \param unscaledSize Unscaled size of the widget
    static void scaleWidget(QWidget* widget, QSize unscaledSize);

    /// Scales size based on DPI
    /// \param device Paint device to obtain logical DPI for scaling
    /// \param unscaledSize Unscaled size
    static QSize scaleDPI(const QPaintDevice* widget, QSize unscaledSize);

    /// Apply style to the widget
    static void style(QWidget* widget);

    /// Overrides automatically detected dark theme / light theme settings
    static void setDarkTheme(bool isLightTheme, bool isDarkTheme);

    /// Returns true if the dark theme is currently set for the application.
    static bool isDarkTheme();

    /// Converts an action's icon for use in a dark theme.
    /// \param action Pointer to the QAction to be converted.
    /// \param iconSize The size of the action's icon.
    /// \param devicePixelRatioF The device pixel ratio factor.
    static void convertActionForDarkTheme(QAction* action, QSize iconSize, qreal devicePixelRatioF);

    /// Converts an icon for use in a dark theme.
    /// \param icon The icon to be converted.
    /// \param iconSize The size of the icon.
    /// \param devicePixelRatioF The device pixel ratio factor.
    static QIcon convertIconForDarkTheme(QIcon icon, QSize iconSize, qreal devicePixelRatioF);

    /// Converts an action's icon for use in a dark theme.
    /// \param action Pointer to the QAction to be converted.
    /// \param iconSize The size of the action's icon.
    /// \param devicePixelRatioF The device pixel ratio factor.
    template<typename Container>
    static void convertActionsForDarkTheme(const Container& actions, QSize iconSize, qreal devicePixelRatioF)
    {
        for (QAction* action : actions)
        {
            convertActionForDarkTheme(action, iconSize, devicePixelRatioF);
        }
    }

    /// Checks menu accessibility for all descendants of the specified widget.
    /// \param widget The widget whose descendants are to be checked.
    static void checkMenuAccessibility(QWidget* widget);

    /// Checks menu accessibility for the specified menu.
    /// \param menu The menu to be checked for accessibility.
    static void checkMenuAccessibility(QMenu* menu);
};

} // namespace pdf

#endif // PDFWIDGETUTILS_H
