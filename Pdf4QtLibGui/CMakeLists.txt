# MIT License
#
# Copyright (c) 2018-2026 Jakub Melka and Contributors
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included in all
# copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
# SOFTWARE.

add_library(Pdf4QtLibGui SHARED
    pdfaboutdialog.cpp
    pdfaboutdialog.h
    pdfupdatechecker.cpp
    pdfupdatechecker.h
    pdfadvancedfindwidget.cpp
    pdfadvancedfindwidget.h
    pdfdocumentpropertiesdialog.cpp
    pdfdocumentpropertiesdialog.h
    pdfencryptionsettingsdialog.cpp
    pdfencryptionsettingsdialog.h
    pdfencryptionstrengthhintwidget.cpp
    pdfencryptionstrengthhintwidget.h
    pdfoptimizedocumentdialog.cpp
    pdfoptimizedocumentdialog.h
    pdfoptimizeimagesdialog.cpp
    pdfoptimizeimagesdialog.h
    pdfprogramcontroller.cpp
    pdfprogramcontroller.h
    pdflastviewkeeper.cpp
    pdflastviewkeeper.h
    pdfrecentfilemanager.cpp
    pdfrecentfilemanager.h
    pdfjobrecovery.cpp
    pdfjobrecovery.h
    pdfrecoverymanager.cpp
    pdfrecoverymanager.h
    pdfrendertoimagesdialog.cpp
    pdfrendertoimagesdialog.h
    pdfsendmail.cpp
    pdfsendmail.h
    pdfribbon.cpp
    pdfribbon.h
    pdfworkspace.cpp
    pdfworkspace.h
    pdfsidebarwidget.cpp
    pdfsidebarwidget.h
    pdfpageorganizerui.cpp
    pdfpageorganizerui.h
    pdfthumbnailslistview.cpp
    pdfthumbnailslistview.h
    pdftexttospeech.cpp
    pdftexttospeech.h
    pdfundoredomanager.cpp
    pdfundoredomanager.h
    pdfeditormainwindow.cpp
    pdfeditormainwindow.h
    pdfviewermainwindow.cpp
    pdfviewermainwindow.h
    pdfviewersettings.cpp
    pdfviewersettings.h
    pdfviewersettingsdialog.cpp
    pdfviewersettingsdialog.h
    pdfwintaskbarprogress.cpp
    pdfwintaskbarprogress.h
    pdfaboutdialog.ui
    pdfadvancedfindwidget.ui
    pdfdocumentpropertiesdialog.ui
    pdfencryptionsettingsdialog.ui
    pdfoptimizedocumentdialog.ui
    pdfoptimizeimagesdialog.ui
    pdfrendertoimagesdialog.ui
    pdfsidebarwidget.ui
    pdfeditormainwindow.ui
    pdfviewermainwindow.ui
    pdfviewersettingsdialog.ui
    pdfprintdialog.cpp
    pdfprintdialog.h
    pdfpagestampdialog.cpp
    pdfpagestampdialog.h
    pdfvisualcomparedialog.cpp
    pdfvisualcomparedialog.h
    pdfrevisionchangesdialog.cpp
    pdfrevisionchangesdialog.h
    pdfsheetreplacedialog.cpp
    pdfsheetreplacedialog.h
    pdfsheetlinksdialog.cpp
    pdfsheetlinksdialog.h
    pdfgotosheetdialog.cpp
    pdfgotosheetdialog.h
    pdfsheetnamesdialog.cpp
    pdfsheetnamesdialog.h
    pdfoutputfilecheck.h
    pdfsheetstitchdialog.cpp
    pdfsheetstitchdialog.h
    pdfsheetstitchpickdialog.cpp
    pdfsheetstitchpickdialog.h
    pdfestimatelibrarydialog.cpp
    pdfestimatelibrarydialog.h
    pdfreportdialog.cpp
    pdfreportdialog.h
    pdfaccountingexportdialog.cpp
    pdfaccountingexportdialog.h
    pdfestimateworksheetdialog.cpp
    pdfestimateworksheetdialog.h
    pdfestimatorwindow.cpp
    pdfestimatorwindow.h
    pdfpricetakeoffdialog.cpp
    pdfpricetakeoffdialog.h
    pdfbidlogdialog.cpp
    pdfbidlogdialog.h
    pdfrequestforquotedialog.cpp
    pdfrequestforquotedialog.h
    pdfpolecountsdialog.cpp
    pdfpolecountsdialog.h
    pdfpricelistimportdialog.cpp
    pdfpricelistimportdialog.h
    pdfagentconnection.cpp
    pdfagentconnection.h
    pdfassistantwidget.cpp
    pdfassistantwidget.h
    pdfsafemarkdown.cpp
    pdfsafemarkdown.h
    pdfmarkupslistwidget.cpp
    pdfmarkupslistwidget.h
    pdfmarkuplayerscontroller.cpp
    pdfmarkuplayerscontroller.h
    pdfmarkuplayersdialog.cpp
    pdfmarkuplayersdialog.h
    pdfmarkupcaptiondialog.cpp
    pdfmarkuplegenddialog.cpp
    pdfmarkuplegendcontroller.cpp
    pdflinkedworkbookdialog.cpp
    pdfmarkupcolumnsdialog.cpp
    pdfmarkupcolumnsdialog.h
    pdfmarkupcaptiondialog.h
    pdfmarkuplegenddialog.h
    pdfmarkuplegendcontroller.h
    pdflinkedworkbookdialog.h
    pdfcustomstampdialog.cpp
    pdfcustomstampdialog.h
    pdftoolchestwidget.cpp
    pdftoolchestwidget.h
    pdftakeoffitemswidget.cpp
    pdftakeoffitemswidget.h
    pdftakeofftemplatedialog.cpp
    pdftakeofftemplatedialog.h
    pdftypicalmultipliersdialog.cpp
    pdftypicalmultipliersdialog.h
    pdfsequencedialog.cpp
    pdfsequencedialog.h
    pdfsanitizedocumentdialog.ui
    pdfsanitizedocumentdialog.cpp
    pdfsanitizedocumentdialog.h
    pdfcreatebitonaldocumentdialog.ui
    pdfcreatebitonaldocumentdialog.cpp
    pdfcreatebitonaldocumentdialog.h
    pdfocrdocumentdialog.ui
    pdfocrdocumentdialog.cpp
    pdfocrdocumentdialog.h
    pdfocrlanguagesdialog.ui
    pdfocrlanguagesdialog.cpp
    pdfocrlanguagesdialog.h
    pdfocrpageview.cpp
    pdfocrpageview.h
    pdfocrcompressionpreviewdialog.cpp
    pdfocrcompressionpreviewdialog.h
    pdfocrbatchdialog.cpp
    pdfocrbatchdialog.h
    pdfcreatedocumentdialog.cpp
    pdfcreatedocumentdialog.h
    pdfbatchprocessingdialog.cpp
    pdfflattendialog.cpp
    pdfflattendialog.h
    pdfbatchprocessingdialog.h
    pdfocrbackgroundtask.cpp
    pdfocrbackgroundtask.h
    pdfocrmakesearchable.cpp
    pdfocrmakesearchable.h
    pdfscanpreparationdialog.cpp
    pdfscanpreparationdialog.h
    pdf4qtlibgui.qrc
    pdfbookmarkmanager.h
    pdfbookmarkmanager.cpp
    pdfbookmarkui.h
    pdfbookmarkui.cpp
    pdfactioncombobox.h
    pdfactioncombobox.cpp
    pdfcommandline.h
    pdfcommandline.cpp
    pdfcadinterface.h
    pdfcadinterface.cpp
    pdffullscreenwidget.h
    pdffullscreenwidget.cpp
    pdfsplitviewwidget.h
    pdfsplitviewwidget.cpp
    pdfstartpagewidget.h
    pdfstartpagewidget.cpp
    pdfrevisionoverlaywidget.h
    pdfrevisionoverlaywidget.cpp
    pdfplansetwidget.h
    pdfplansetwidget.cpp
    pdfeditortabwindow.h
    pdfeditortabwindow.cpp
)

add_compile_definitions(QT_INSTALL_DIRECTORY="${QT6_INSTALL_PREFIX}")

include(GenerateExportHeader)

GENERATE_EXPORT_HEADER(Pdf4QtLibGui
                       EXPORT_MACRO_NAME
                       PDF4QTLIBGUILIBSHARED_EXPORT
                       EXPORT_FILE_NAME "${CMAKE_BINARY_DIR}/${INSTALL_INCLUDEDIR}/pdf4qtlibgui_export.h")

target_link_libraries(Pdf4QtLibGui PRIVATE Pdf4QtLibCore Pdf4QtLibWidgets Qt6::Core Qt6::Gui Qt6::Widgets Qt6::PrintSupport Qt6::TextToSpeech Qt6::Xml Qt6::Svg Qt6::Network)
# OCR engine adapter is optional; without it, the OCR dialog works with saved projects only
if(PDF4QT_ENABLE_OCR)
    target_link_libraries(Pdf4QtLibGui PRIVATE Pdf4QtOcrTesseract)
    target_compile_definitions(Pdf4QtLibGui PRIVATE PDF4QT_OCR_TESSERACT)
endif()

# Build of the daily build (Help > Check for Updates, see pdfupdatechecker.h)
set(PDF4QT_BUILD_NUMBER 0 CACHE STRING "Build number of the daily build (run number of the Windows build workflow), 0 outside of the CI")
set(PDF4QT_BUILD_COMMIT "" CACHE STRING "Commit of the daily build")
set(PDF4QT_UPDATE_RELEASE_URL "https://api.github.com/repos/al-zap/pdf4qt/releases/latest" CACHE STRING "GitHub API url of the latest release, which is offered as an update")
if(NOT PDF4QT_BUILD_NUMBER MATCHES "^[0-9]+$")
    message(FATAL_ERROR "PDF4QT_BUILD_NUMBER must be a number, not '${PDF4QT_BUILD_NUMBER}'")
endif()
if(NOT PDF4QT_BUILD_COMMIT MATCHES "^[0-9a-fA-F]*$")
    message(FATAL_ERROR "PDF4QT_BUILD_COMMIT must be a commit hash, not '${PDF4QT_BUILD_COMMIT}'")
endif()
configure_file(pdfbuildinfo.h.in ${CMAKE_CURRENT_BINARY_DIR}/pdfbuildinfo.h)
target_include_directories(Pdf4QtLibGui PRIVATE ${CMAKE_CURRENT_BINARY_DIR})

target_include_directories(Pdf4QtLibGui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(Pdf4QtLibGui PUBLIC ${CMAKE_BINARY_DIR}/${INSTALL_INCLUDEDIR})

set_target_properties(Pdf4QtLibGui PROPERTIES
                      VERSION ${PDF4QT_VERSION}
                      SOVERSION ${PDF4QT_VERSION}
                      LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
                      RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR})

install(TARGETS Pdf4QtLibGui RUNTIME DESTINATION ${PDF4QT_INSTALL_BIN_DIR} LIBRARY DESTINATION ${PDF4QT_INSTALL_LIB_DIR})
