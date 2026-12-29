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


#include "pdfestimatorwindow.h"
#include "pdfplansetwidget.h"
#include "pdfconstants.h"
#include "pdfwidgetutils.h"
#include "pdfviewersettings.h"
#include "pdfapplicationtranslator.h"
#include "pdfsettings.h"

#include <QTimer>
#include <QApplication>
#include <QCommandLineParser>

#include "pdfdbgheap.h"

int main(int argc, char *argv[])
{
#if defined(PDF4QT_USE_DBG_HEAP)
    _CrtSetDbgFlag( _CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF );
#endif

    QApplication::setAttribute(Qt::AA_CompressHighFrequencyEvents, true);
    QApplication application(argc, argv);

    // The price library, the takeoff items and the report templates are shared with
    // the editor (see pdf::PDFSysUtils::getSharedApplicationDataDirectory)
    QCoreApplication::setOrganizationName("MelkaJ");
    QCoreApplication::setApplicationName("PDF4QT Estimator");
    QCoreApplication::setApplicationVersion(pdf::PDF_LIBRARY_VERSION);
    QApplication::setApplicationDisplayName(QApplication::translate("Application", "PDF4QT Estimator"));

    QCommandLineOption lightGui("theme-light", "Use a light theme for the GUI.");
    QCommandLineOption darkGui("theme-dark", "Use a dark theme for the GUI.");
    QCommandLineOption configPath = pdf::PDFSettings::getConfigPathOption();

    QCommandLineParser parser;
    parser.setApplicationDescription(QCoreApplication::applicationName());
    parser.addOption(lightGui);
    parser.addOption(darkGui);
    parser.addOption(configPath);
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument("file", "The job (plan set *.pdf4qtset) or the PDF file with the takeoff to open.", "[file]");
    parser.process(application);
    pdf::PDFSettings::applyCommandLineSettingsPath(parser);

    pdf::PDFApplicationTranslator translator;
    translator.loadSettings();
    translator.installTranslator();

    bool isLightGui = false;
    bool isDarkGui = false;
    switch (pdfviewer::PDFViewerSettings::getColorSchemeStatic())
    {
        case pdfviewer::PDFViewerSettings::LightScheme:
            isLightGui = true;
            break;

        case pdfviewer::PDFViewerSettings::DarkScheme:
            isDarkGui = true;
            break;

        default:
            isLightGui = parser.isSet(lightGui);
            isDarkGui = parser.isSet(darkGui);
            break;
    }

    pdf::PDFWidgetUtils::setDarkTheme(isLightGui, isDarkGui);

    QIcon appIcon(":/app-icon.svg");
    QApplication::setWindowIcon(appIcon);

    pdfviewer::PDFEstimatorMainWindow mainWindow;
    mainWindow.show();
    mainWindow.startJobRecovery();

    // The editor starts the estimator with its document or its plan set, more files
    // (selected in the file manager and opened by the estimator) become one job
    const QStringList arguments = parser.positionalArguments();
    if (!arguments.isEmpty())
    {
        mainWindow.openFiles(arguments);
    }

    // Unsaved jobs of a crashed estimator, a copy of the opened job is offered when it is opened
    if (mainWindow.getPlanSetWidget()->getPlanSet().isEmpty())
    {
        QTimer::singleShot(0, &mainWindow, &pdfviewer::PDFEstimatorMainWindow::offerJobRecovery);
    }

    return application.exec();
}
