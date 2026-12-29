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

add_library(Pdf4QtLibCore SHARED
    sources/pdfglobal.h
    sources/pdfaccountingexport.cpp
    sources/pdfaccountingexport.h
    sources/pdfearthwork.cpp
    sources/pdfearthwork.h
    sources/pdfaction.cpp
    sources/pdfaction.h
    sources/pdfalgorithmlcs.cpp
    sources/pdfalgorithmlcs.h
    sources/pdfannotation.cpp
    sources/pdfannotation.h
    sources/pdfannotationflattener.cpp
    sources/pdfannotationflattener.h
    sources/pdfannotationmanipulator.cpp
    sources/pdfannotationmanipulator.h
    sources/pdfmarkupmultiplier.cpp
    sources/pdfmarkupmultiplier.h
    sources/pdfmarkupshapes.cpp
    sources/pdfmarkupshapes.h
    sources/pdfmarkuptrim.cpp
    sources/pdfmarkuptrim.h
    sources/pdfmarkuplayout.cpp
    sources/pdfmarkuplayout.h
    sources/pdfautotakeoff.cpp
    sources/pdfautotakeoff.h
    sources/pdfblendfunction.cpp
    sources/pdfblendfunction.h
    sources/pdfccittfaxcodes.h
    sources/pdfccittfaxdecoder.cpp
    sources/pdfccittfaxdecoder.h
    sources/pdfccittfaxencoder.cpp
    sources/pdfccittfaxencoder.h
    sources/pdfcertificatemanager.cpp
    sources/pdfcertificatemanager.h
    sources/pdfcms.cpp
    sources/pdfcms.h
    sources/pdfdynamicfill.cpp
    sources/pdfdynamicfill.h
    sources/pdfdiff.cpp
    sources/pdfdiff.h
    sources/pdfdocumentbuilder.cpp
    sources/pdfdocumentbuilder.h
    sources/pdfcadimport.cpp
    sources/pdfdocumentcreator.cpp
    sources/pdfdocumentcreator.h
    sources/pdfdocumentmanipulator.cpp
    sources/pdfdocumentmanipulator.h
    sources/pdfdocumentsigner.cpp
    sources/pdfdocumentsigner.h
    sources/pdfpagegeometry.cpp
    sources/pdfpagegeometry.h
    sources/pdfpageorganizer.cpp
    sources/pdfpageorganizer.h
    sources/pdfdocumenttextflow.cpp
    sources/pdfdocumenttextflow.h
    sources/pdfdocumenttextfloweditormodel.cpp
    sources/pdfdocumenttextfloweditormodel.h
    sources/pdfdocumentwriter.cpp
    sources/pdfdocumentwriter.h
    sources/pdfexecutionpolicy.cpp
    sources/pdfexecutionpolicy.h
    sources/pdffile.cpp
    sources/pdffile.h
    sources/pdfform.cpp
    sources/pdfform.h
    sources/pdfformdesigner.cpp
    sources/pdfformdesigner.h
    sources/pdfformfielddetector.cpp
    sources/pdfformfielddetector.h
    sources/pdfformfieldformat.cpp
    sources/pdfformfieldformat.h
    sources/pdficontheme.cpp
    sources/pdficontheme.h
    sources/pdfjavascriptscanner.cpp
    sources/pdfjavascriptscanner.h
    sources/pdfjbig2decoder.cpp
    sources/pdfjbig2decoder.h
    sources/pdfjbig2encoder.cpp
    sources/pdfjbig2encoder.h
    sources/pdfjsonhelper.cpp
    sources/pdfjsonhelper.h
    sources/pdfmeasure.cpp
    sources/pdfmeasure.h
    sources/pdfestimate.cpp
    sources/pdfestimateworksheet.cpp
    sources/pdfpricelist.cpp
    sources/pdfxlsxwriter.cpp
    sources/pdfxlsxwriter.h
    sources/pdflinkedworkbook.cpp
    sources/pdflinkedworkbook.h
    sources/pdfestimate.h
    sources/pdfreporttemplate.cpp
    sources/pdfreporttemplate.h
    sources/pdfestimateworksheet.h
    sources/pdfpricelist.h
    sources/pdfassistant.cpp
    sources/pdfassistant.h
    sources/pdfagentserver.cpp
    sources/pdfagentserver.h
    sources/pdfagenttools.cpp
    sources/pdfagenttools.h
    sources/pdfmarkuplayers.cpp
    sources/pdfmarkuplayers.h
    sources/pdfmarkupcaption.cpp
    sources/pdfmarkuplegend.cpp
    sources/pdfmarkupcolumns.cpp
    sources/pdfmarkupcolumns.h
    sources/pdfexpression.cpp
    sources/pdfexpression.h
    sources/pdfmarkupcaption.h
    sources/pdfmarkuplegend.h
    sources/pdfmarkupattachments.cpp
    sources/pdfmarkupattachments.h
    sources/pdfmarkupslist.cpp
    sources/pdfmarkupslist.h
    sources/pdfspaces.cpp
    sources/pdfspaces.h
    sources/pdftakeoffitems.cpp
    sources/pdftakeoffitems.h
    sources/pdftakeofftemplate.cpp
    sources/pdftakeofftemplate.h
    sources/pdftypicalmultipliers.cpp
    sources/pdftypicalmultipliers.h
    sources/pdftakeoffruns.cpp
    sources/pdftakeoffruns.h
    sources/pdfpolecounts.cpp
    sources/pdfpolecounts.h
    sources/pdfquotecheck.cpp
    sources/pdfquotecheck.h
    sources/pdfbidlog.cpp
    sources/pdfbidlog.h
    sources/pdfrequestforquote.cpp
    sources/pdfrequestforquote.h
    sources/pdfvoltagedrop.cpp
    sources/pdfvoltagedrop.h
    sources/pdfcustomstamp.cpp
    sources/pdfcustomstamp.h
    sources/pdftoolchest.cpp
    sources/pdfbluebeam.cpp
    sources/pdfbluebeam.h
    sources/pdftoolchest.h
    sources/pdfsequence.cpp
    sources/pdfsequence.h
    sources/pdfmultimedia.cpp
    sources/pdfmultimedia.h
    sources/pdfobject.cpp
    sources/pdfobject.h
    sources/pdfobjecteditormodel.cpp
    sources/pdfobjecteditormodel.h
    sources/pdfobjectutils.cpp
    sources/pdfobjectutils.h
    sources/pdfoptimizer.cpp
    sources/pdfoptimizer.h
    sources/pdfoptionalcontent.cpp
    sources/pdfoptionalcontent.h
    sources/pdfoutline.cpp
    sources/pdfoutline.h
    sources/pdfpagenavigation.cpp
    sources/pdfpagenavigation.h
    sources/pdfpagetransition.cpp
    sources/pdfpagetransition.h
    sources/pdfpainterutils.cpp
    sources/pdfpainterutils.h
    sources/pdfpathboolean.cpp
    sources/pdfpathboolean.h
    sources/pdfparser.cpp
    sources/pdfparser.h
    sources/pdfdocument.cpp
    sources/pdfdocument.h
    sources/pdfdocumentreader.cpp
    sources/pdfdocumentreader.h
    sources/pdfpattern.cpp
    sources/pdfpattern.h
    sources/pdfplugin.cpp
    sources/pdfplugin.h
    sources/pdfprogress.cpp
    sources/pdfprogress.h
    sources/pdfbatchprocessor.cpp
    sources/pdfbatchprocessor.h
    sources/pdfprintlayout.cpp
    sources/pdfprintlayout.h
    sources/pdfpagestamper.cpp
    sources/pdfpagestamper.h
    sources/pdfpagetextedit.cpp
    sources/pdfpagetextedit.h
    sources/pdfvisualcompare.cpp
    sources/pdfvisualcompare.h
    sources/pdfrevisionoverlay.cpp
    sources/pdfrevisionoverlay.h
    sources/pdfpagetransform.cpp
    sources/pdfpagetransform.h
    sources/pdfpagefolders.cpp
    sources/pdfpagefolders.h
    sources/pdfrevisionchanges.cpp
    sources/pdfrevisionchanges.h
    sources/pdfsheetreplace.cpp
    sources/pdfsheetreplace.h
    sources/pdfsheetstitch.cpp
    sources/pdfsheetstitch.h
    sources/pdfvectorsnapshot.cpp
    sources/pdfvectorsnapshot.h
    sources/pdfredact.cpp
    sources/pdfredact.h
    sources/pdfsheetlinks.cpp
    sources/pdfsheetlinks.h
    sources/pdfplanreview.cpp
    sources/pdfplanreview.h
    sources/pdfsubmittalpackage.cpp
    sources/pdfsubmittalpackage.h
    sources/pdfsheetnames.cpp
    sources/pdfsheetnames.h
    sources/pdfsheetscale.cpp
    sources/pdfsheetscale.h
    sources/pdfplanset.cpp
    sources/pdfplanset.h
    sources/pdfsecurityhandler.cpp
    sources/pdfsecurityhandler.h
    sources/pdfsignaturehandler.cpp
    sources/pdfsignaturehandler.h
    sources/pdfsnapper.cpp
    sources/pdfsnapper.h
    sources/pdfstructuretree.cpp
    sources/pdfstructuretree.h
    sources/pdftextlayout.cpp
    sources/pdftextlayout.h
    sources/pdftransparencyrenderer.cpp
    sources/pdftransparencyrenderer.h
    sources/pdfutils.cpp
    sources/pdfutils.h
    sources/pdfxfaengine.cpp
    sources/pdfxfaengine.h
    sources/pdfxreftable.cpp
    sources/pdfxreftable.h
    sources/pdfvisitor.cpp
    sources/pdfvisitor.h
    sources/pdfencoding.cpp
    sources/pdfencoding.h
    sources/pdfcatalog.cpp
    sources/pdfcatalog.h
    sources/pdfpage.cpp
    sources/pdfpage.h
    sources/pdfstreamfilters.cpp
    sources/pdfstreamfilters.h
    sources/pdfcolorspaces.cpp
    sources/pdfcolorspaces.h
    sources/pdfrenderer.cpp
    sources/pdfrenderer.h
    sources/pdfpagecontentprocessor.cpp
    sources/pdfpagecontentprocessor.h
    sources/pdfcompactpath.cpp
    sources/pdfcompactpath.h
    sources/pdfpainter.cpp
    sources/pdfpainter.h
    sources/pdffunction.cpp
    sources/pdffunction.h
    sources/pdfnametounicode.cpp
    sources/pdfnametounicode.h
    sources/pdffont.cpp
    sources/pdffont.h
    sources/pdfimagecompressor.cpp
    sources/pdfimagecompressor.h
    sources/pdfimageoptimizer.cpp
    sources/pdfimageoptimizer.h
    sources/pdfimage.cpp
    sources/pdfimage.h
    sources/pdfdeferredimage.cpp
    sources/pdfdeferredimage.h
    sources/pdfdocumentsanitizer.h
    sources/pdfdocumentsanitizer.cpp
    sources/pdfimageconversion.h
    sources/pdfimageconversion.cpp
    sources/pdfimagescaling.h
    sources/pdfimagescaling.cpp
    sources/pdfbitonaldocumentcreator.h
    sources/pdfbitonaldocumentcreator.cpp
    sources/pdfcolorconvertor.h
    sources/pdfcolorconvertor.cpp
    sources/pdftextlayoutgenerator.h
    sources/pdftextlayoutgenerator.cpp
    sources/pdfwidgetsnapshot.cpp
    sources/pdfwidgetsnapshot.h
    cmaps.qrc
    aatl.qrc
    takeofftemplates.qrc
    sources/pdfcertificatestore.h
    sources/pdfcertificatestore.cpp
    sources/pdfblpainter.h
    sources/pdfblpainter.cpp
    sources/pdfpagecontenteditorprocessor.h
    sources/pdfpagecontenteditorprocessor.cpp
    sources/pdfpagecontenteditorcontentstreambuilder.h
    sources/pdfpagecontenteditorcontentstreambuilder.cpp
    sources/pdfeditorfallbackfont.h
    sources/pdfeditorfallbackfont.cpp
    sources/pdfapplicationtranslator.h
    sources/pdfapplicationtranslator.cpp
    sources/pdfsettings.h
    sources/pdfsettings.cpp
    sources/pdfocrmodel.h
    sources/pdfocrmodel.cpp
    sources/pdfocrconfiguration.h
    sources/pdfocrconfiguration.cpp
    sources/pdfocrengine.h
    sources/pdfocrengine.cpp
    sources/pdfocrpagepreparer.h
    sources/pdfocrpagepreparer.cpp
    sources/pdfocrproject.h
    sources/pdfocrproject.cpp
    sources/pdfocrexport.h
    sources/pdfocrexport.cpp
    sources/pdfdocxexporter.h
    sources/pdfdocxexporter.cpp
    sources/pdfofficeexporter.h
    sources/pdfofficeexporter.cpp
    sources/pdfocrcompression.h
    sources/pdfocrcompression.cpp
    sources/pdfocrapplyprocessor.h
    sources/pdfocrapplyprocessor.cpp
    sources/pdfocrdocumentrunner.h
    sources/pdfocrdocumentrunner.cpp
    sources/pdfscanpreparation.h
    sources/pdfscanpreparation.cpp
    sources/pdfocrtextlayerwriter.h
    sources/pdfocrtextlayerwriter.cpp
    sources/pdfocrmodelmanager.h
    sources/pdfocrmodelmanager.cpp
    sources/pdfocrjobcontroller.h
    sources/pdfocrjobcontroller.cpp
    sources/pdfocrsession.h
    sources/pdfocrsession.cpp
    fonts.qrc
    ocr.qrc
)

include(GenerateExportHeader)

GENERATE_EXPORT_HEADER(Pdf4QtLibCore
                       EXPORT_MACRO_NAME
                       PDF4QTLIBCORESHARED_EXPORT
                       EXPORT_FILE_NAME "${CMAKE_BINARY_DIR}/${INSTALL_INCLUDEDIR}/pdf4qtlibcore_export.h")

target_link_libraries(Pdf4QtLibCore PRIVATE Qt6::Core Qt6::Gui Qt6::Xml Qt6::Svg Qt6::Network)
target_link_libraries(Pdf4QtLibCore PRIVATE ${LCMS2_LIBRARIES})
target_link_libraries(Pdf4QtLibCore PRIVATE OpenSSL::SSL OpenSSL::Crypto)
target_link_libraries(Pdf4QtLibCore PRIVATE ZLIB::ZLIB)
target_link_libraries(Pdf4QtLibCore PRIVATE Freetype::Freetype)
target_link_libraries(Pdf4QtLibCore PRIVATE openjp2)
target_link_libraries(Pdf4QtLibCore PRIVATE JPEG::JPEG)

if(LINUX_GCC)
    target_link_libraries(Pdf4QtLibCore PUBLIC TBB::tbb)
endif()

if(MINGW)
    target_link_libraries(Pdf4QtLibCore PRIVATE Secur32 Mscms Gdi32 User32 crypt32)
endif()

target_include_directories(Pdf4QtLibCore INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/sources)
target_include_directories(Pdf4QtLibCore PUBLIC ${CMAKE_BINARY_DIR}/${INSTALL_INCLUDEDIR})

target_link_libraries(Pdf4QtLibCore PRIVATE blend2d::blend2d)
target_link_libraries(Pdf4QtLibCore PRIVATE Clipper2::Clipper2)

set_target_properties(Pdf4QtLibCore PROPERTIES
                      VERSION ${PDF4QT_VERSION}
                      SOVERSION ${PDF4QT_VERSION}
                      LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
                      RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR})

install(TARGETS Pdf4QtLibCore RUNTIME DESTINATION ${PDF4QT_INSTALL_BIN_DIR} LIBRARY DESTINATION ${PDF4QT_INSTALL_LIB_DIR})
