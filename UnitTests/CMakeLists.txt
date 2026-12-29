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

add_executable(UnitTests
	tst_lexicalanalyzertest.cpp
)

target_link_libraries(UnitTests PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTests PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTests  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests")

add_executable(UnitTestsImageScaling
	tst_imagescalingtest.cpp
)

target_link_libraries(UnitTestsImageScaling PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsImageScaling PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsImageScaling  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsImageScaling")

add_executable(UnitTestsDeferredImage
	tst_deferredimagetest.cpp
)

target_link_libraries(UnitTestsDeferredImage PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
target_compile_definitions(UnitTestsDeferredImage PRIVATE PDF4QT_UNIT_TESTS_DATA_DIRECTORY="${CMAKE_CURRENT_SOURCE_DIR}/data")

set_target_properties(UnitTestsDeferredImage PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsDeferredImage  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDeferredImage")
set_tests_properties(UnitTestsDeferredImage PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsPageDrawing
	tst_pagedrawingtest.cpp
)

target_link_libraries(UnitTestsPageDrawing PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsPageDrawing PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsPageDrawing  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsPageDrawing")
set_tests_properties(UnitTestsPageDrawing PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsImageOptimizer
	tst_imageoptimizertest.cpp
)

target_link_libraries(UnitTestsImageOptimizer PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsImageOptimizer PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsImageOptimizer  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsImageOptimizer")

add_executable(UnitTestsBitonalDocument
	tst_bitonaldocumenttest.cpp
)

target_link_libraries(UnitTestsBitonalDocument PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsBitonalDocument PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsBitonalDocument  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsBitonalDocument")

add_executable(UnitTestsJBIG2
	tst_jbig2test.cpp
)

target_link_libraries(UnitTestsJBIG2 PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsJBIG2 PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsJBIG2  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsJBIG2")

add_executable(UnitTestsJBIG2Files
	tst_jbig2filestest.cpp
)

target_link_libraries(UnitTestsJBIG2Files PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

# The directory with the JBIG2 test files is not a part of the repository, because the files
# are covered by a copyright of their authors. The test is skipped, when the directory does
# not exist, and the environment variable PDF4QT_JBIG2_TEST_DIRECTORY overrides the location.
target_compile_definitions(UnitTestsJBIG2Files PRIVATE PDF4QT_JBIG2_TEST_DIRECTORY="${CMAKE_SOURCE_DIR}/jbig2test")

set_target_properties(UnitTestsJBIG2Files PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsJBIG2Files  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsJBIG2Files")

add_executable(UnitTestsCCITTFax
	tst_ccittfaxtest.cpp
)

target_link_libraries(UnitTestsCCITTFax PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsCCITTFax PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsCCITTFax  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsCCITTFax")

add_executable(UnitTestsJBIG2Encoder
	tst_jbig2encodertest.cpp
)

target_link_libraries(UnitTestsJBIG2Encoder PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsJBIG2Encoder PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsJBIG2Encoder  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsJBIG2Encoder")

add_executable(UnitTestsJBIG2Segments
	tst_jbig2segmentstest.cpp
)

target_link_libraries(UnitTestsJBIG2Segments PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsJBIG2Segments PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsJBIG2Segments  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsJBIG2Segments")

add_executable(UnitTestsFontEncoding
	tst_fontencodingtest.cpp
)

target_link_libraries(UnitTestsFontEncoding PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsFontEncoding PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsFontEncoding  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsFontEncoding")

add_executable(UnitTestsAuthorSettings
	tst_authorsettingstest.cpp
)

target_link_libraries(UnitTestsAuthorSettings PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsAuthorSettings PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsAuthorSettings  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAuthorSettings")

add_executable(UnitTestsContentEditor
	tst_contenteditortest.cpp
)

target_link_libraries(UnitTestsContentEditor PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsContentEditor PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsContentEditor  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsContentEditor")

add_executable(UnitTestsMeasure
	tst_measuretest.cpp
)

target_link_libraries(UnitTestsMeasure PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsMeasure PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsMeasure  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsMeasure")

add_executable(UnitTestsDynamicFill
	tst_dynamicfilltest.cpp
)

target_link_libraries(UnitTestsDynamicFill PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsDynamicFill PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsDynamicFill  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDynamicFill")
set_tests_properties(UnitTestsDynamicFill PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsPathBoolean
	tst_pathbooleantest.cpp
)

target_link_libraries(UnitTestsPathBoolean PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsPathBoolean PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsPathBoolean  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsPathBoolean")

add_executable(UnitTestsDimensions
	tst_dimensionstest.cpp
	../Pdf4QtEditorPlugins/DimensionsPlugin/dimensionsettings.cpp
	../Pdf4QtEditorPlugins/DimensionsPlugin/dimensionunits.cpp
)

target_include_directories(UnitTestsDimensions PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtEditorPlugins/DimensionsPlugin)

target_link_libraries(UnitTestsDimensions PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsDimensions PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsDimensions  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDimensions")

add_executable(UnitTestsFixtureCount
	tst_fixturecounttest.cpp
	../Pdf4QtEditorPlugins/FixtureCountPlugin/fixturecount.cpp
	../Pdf4QtEditorPlugins/FixtureCountPlugin/fixtureblockfinder.cpp
	../Pdf4QtEditorPlugins/FixtureCountPlugin/fixturesymbolfinder.cpp
	../Pdf4QtEditorPlugins/FixtureCountPlugin/fixturesimilarsearch.cpp
	../Pdf4QtEditorPlugins/FixtureCountPlugin/fixturetag.cpp
)

target_include_directories(UnitTestsFixtureCount PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtEditorPlugins/FixtureCountPlugin)

target_link_libraries(UnitTestsFixtureCount PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsFixtureCount PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsFixtureCount  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsFixtureCount")

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsLightingTools
        tst_lightingtoolstest.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/countlegend.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/fixturecount.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/fixturecountassistant.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/fixtureschedule.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/fixtureschedulecheck.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/fixtureplanreview.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/fixturetag.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/footcandlestats.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/lightingcodecheck.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/lightingdialogs.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/lightingshapetool.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/lightingtable.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/lightingtext.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/lightingtools.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/submittalpackagedialog.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/wiretakeoff.cpp
    )
    target_include_directories(UnitTestsLightingTools PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtEditorPlugins/FixtureCountPlugin)
    target_link_libraries(UnitTestsLightingTools PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsLightingTools PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsLightingTools "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsLightingTools")
    set_tests_properties(UnitTestsLightingTools PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsPlanReview
        tst_planreviewtest.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/countlegend.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/fixturecount.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/fixtureplanreview.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/fixtureschedule.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/fixtureschedulecheck.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/fixturetag.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/footcandlestats.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/lightingcodecheck.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/lightingdialogs.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/lightingshapetool.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/lightingtable.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/lightingtext.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/lightingtools.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/submittalpackagedialog.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/wiretakeoff.cpp
    )
    target_include_directories(UnitTestsPlanReview PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtEditorPlugins/FixtureCountPlugin)
    target_link_libraries(UnitTestsPlanReview PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsPlanReview PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsPlanReview "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsPlanReview")
    set_tests_properties(UnitTestsPlanReview PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsSubmittalPackage
        tst_submittalpackagetest.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/submittalpackagedialog.cpp
    )
    target_include_directories(UnitTestsSubmittalPackage PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtEditorPlugins/FixtureCountPlugin)
    target_link_libraries(UnitTestsSubmittalPackage PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsSubmittalPackage PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsSubmittalPackage "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsSubmittalPackage")
    set_tests_properties(UnitTestsSubmittalPackage PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

add_executable(UnitTestsRedact
	tst_redacttest.cpp
)

target_link_libraries(UnitTestsRedact PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsRedact PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsRedact  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsRedact")
set_tests_properties(UnitTestsRedact PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsSheetLinks
	tst_sheetlinkstest.cpp
)

target_link_libraries(UnitTestsSheetLinks PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsSheetLinks PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)

add_test(UnitTestsSheetLinks  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsSheetLinks")
set_tests_properties(UnitTestsSheetLinks PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsSheetNames
	tst_sheetnamestest.cpp
)

target_link_libraries(UnitTestsSheetNames PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsSheetNames PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)

add_test(UnitTestsSheetNames  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsSheetNames")
set_tests_properties(UnitTestsSheetNames PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsSheetStitch
	tst_sheetstitchtest.cpp
)

target_link_libraries(UnitTestsSheetStitch PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

# Dialog of the matchlines picked by the user is tested, when the application shell is built
if(TARGET Pdf4QtLibGui)
    target_link_libraries(UnitTestsSheetStitch PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Qt6::Widgets)
    target_compile_definitions(UnitTestsSheetStitch PRIVATE PDF4QT_SHEET_STITCH_DIALOG_TESTS)
endif()

set_target_properties(UnitTestsSheetStitch PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)

add_test(UnitTestsSheetStitch  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsSheetStitch")
set_tests_properties(UnitTestsSheetStitch PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsFormFieldFormat
	tst_formfieldformattest.cpp
)

target_link_libraries(UnitTestsFormFieldFormat PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)

set_target_properties(UnitTestsFormFieldFormat PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsFormFieldFormat  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsFormFieldFormat")

add_executable(UnitTestsTextLayout tst_textlayouttest.cpp)
target_link_libraries(UnitTestsTextLayout PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
set_target_properties(UnitTestsTextLayout PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsTextLayout "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsTextLayout")

add_executable(UnitTestsDocxExporter tst_docxexportertest.cpp)
target_link_libraries(UnitTestsDocxExporter PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test ZLIB::ZLIB)
set_target_properties(UnitTestsDocxExporter PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsDocxExporter "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDocxExporter")
set_tests_properties(UnitTestsDocxExporter PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsOfficeExporter tst_officeexportertest.cpp)
target_link_libraries(UnitTestsOfficeExporter PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
set_target_properties(UnitTestsOfficeExporter PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsOfficeExporter "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsOfficeExporter")
set_tests_properties(UnitTestsOfficeExporter PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsAnnotationTools tst_annotationtoolstest.cpp)
    target_link_libraries(UnitTestsAnnotationTools PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsAnnotationTools PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAnnotationTools "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAnnotationTools")
    set_tests_properties(UnitTestsAnnotationTools PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsPageContentEditorTools tst_pagecontenteditortoolstest.cpp)
    target_link_libraries(UnitTestsPageContentEditorTools PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsPageContentEditorTools PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsPageContentEditorTools "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsPageContentEditorTools")
    set_tests_properties(UnitTestsPageContentEditorTools PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsDrawSpace tst_drawspacetest.cpp)
    target_link_libraries(UnitTestsDrawSpace PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsDrawSpace PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsDrawSpace "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDrawSpace")
    set_tests_properties(UnitTestsDrawSpace PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

add_executable(UnitTestsCompiledPageMemory tst_compiledpagememorytest.cpp)
target_link_libraries(UnitTestsCompiledPageMemory PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
set_target_properties(UnitTestsCompiledPageMemory PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsCompiledPageMemory "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsCompiledPageMemory")
set_tests_properties(UnitTestsCompiledPageMemory PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsSignatureBuilder tst_signaturebuildertest.cpp)
target_link_libraries(UnitTestsSignatureBuilder PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
set_target_properties(UnitTestsSignatureBuilder PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsSignatureBuilder "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsSignatureBuilder")

add_executable(UnitTestsTimestamp tst_timestamptest.cpp)
target_link_libraries(UnitTestsTimestamp PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Network Qt6::Test OpenSSL::Crypto)
set_target_properties(UnitTestsTimestamp PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsTimestamp "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsTimestamp")

add_executable(UnitTestsAnnotationManipulator tst_annotationmanipulatortest.cpp)
target_link_libraries(UnitTestsAnnotationManipulator PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
set_target_properties(UnitTestsAnnotationManipulator PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsAnnotationManipulator "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAnnotationManipulator")
set_tests_properties(UnitTestsAnnotationManipulator PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsAnnotationSelection tst_annotationselectiontest.cpp)
    target_link_libraries(UnitTestsAnnotationSelection PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsAnnotationSelection PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAnnotationSelection "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAnnotationSelection")
    set_tests_properties(UnitTestsAnnotationSelection PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsSheetScale
        tst_sheetscaletest.cpp
        ../Pdf4QtEditorPlugins/DimensionsPlugin/autoscaledialog.cpp
        ../Pdf4QtEditorPlugins/DimensionsPlugin/dimensionunits.cpp
        ../Pdf4QtEditorPlugins/DimensionsPlugin/scaledialog.cpp
        ../Pdf4QtEditorPlugins/DimensionsPlugin/scaledialog.ui
    )
    target_include_directories(UnitTestsSheetScale PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtEditorPlugins/DimensionsPlugin)
    target_link_libraries(UnitTestsSheetScale PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    if(PDF4QT_ENABLE_OCR)
        target_link_libraries(UnitTestsSheetScale PRIVATE Pdf4QtOcrTesseract)
        target_compile_definitions(UnitTestsSheetScale PRIVATE PDF4QT_OCR_TESSERACT)
    endif()
    set_target_properties(UnitTestsSheetScale PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsSheetScale "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsSheetScale")
    set_tests_properties(UnitTestsSheetScale PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;PDF4QT_OCR_DATA_DIRECTORY=${PDF4QT_OCR_BUILD_DATA_DIR}")

    add_executable(UnitTestsMarkupMultiplier
        tst_markupmultipliertest.cpp
        ../Pdf4QtEditorPlugins/DimensionsPlugin/multiplycontroller.cpp
        ../Pdf4QtEditorPlugins/DimensionsPlugin/multiplydialog.cpp
        ../Pdf4QtEditorPlugins/DimensionsPlugin/multiplytool.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/fixturecount.cpp
    )
    target_include_directories(UnitTestsMarkupMultiplier PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtEditorPlugins/DimensionsPlugin ${CMAKE_SOURCE_DIR}/Pdf4QtEditorPlugins/FixtureCountPlugin)
    target_link_libraries(UnitTestsMarkupMultiplier PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsMarkupMultiplier PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsMarkupMultiplier "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsMarkupMultiplier")
    set_tests_properties(UnitTestsMarkupMultiplier PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsMarkupShapes
        tst_markupshapestest.cpp
        ../Pdf4QtEditorPlugins/DimensionsPlugin/markupshapecontroller.cpp
        ../Pdf4QtEditorPlugins/DimensionsPlugin/drawinglinetool.cpp
    )
    target_include_directories(UnitTestsMarkupShapes PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtEditorPlugins/DimensionsPlugin)
    target_link_libraries(UnitTestsMarkupShapes PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsMarkupShapes PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsMarkupShapes "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsMarkupShapes")
    set_tests_properties(UnitTestsMarkupShapes PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsMarkupLayout
        tst_markuplayouttest.cpp
        ../Pdf4QtEditorPlugins/DimensionsPlugin/joistgridcontroller.cpp
    )
    target_include_directories(UnitTestsMarkupLayout PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtEditorPlugins/DimensionsPlugin)
    target_link_libraries(UnitTestsMarkupLayout PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsMarkupLayout PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsMarkupLayout "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsMarkupLayout")
    set_tests_properties(UnitTestsMarkupLayout PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsEarthwork
        tst_earthworktest.cpp
        ../Pdf4QtEditorPlugins/DimensionsPlugin/earthworkcontroller.cpp
    )
    target_include_directories(UnitTestsEarthwork PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtEditorPlugins/DimensionsPlugin)
    target_link_libraries(UnitTestsEarthwork PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsEarthwork PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsEarthwork "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsEarthwork")
    set_tests_properties(UnitTestsEarthwork PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsAutoTakeoff tst_autotakeofftest.cpp)
    target_link_libraries(UnitTestsAutoTakeoff PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsAutoTakeoff PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAutoTakeoff "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAutoTakeoff")
    set_tests_properties(UnitTestsAutoTakeoff PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsLengthEntry
        tst_lengthentrytest.cpp
        ../Pdf4QtEditorPlugins/DimensionsPlugin/dimensiontool.cpp
        ../Pdf4QtEditorPlugins/DimensionsPlugin/dimensionunits.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/lightingshapetool.cpp
    )
    target_include_directories(UnitTestsLengthEntry PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtEditorPlugins/DimensionsPlugin ${CMAKE_SOURCE_DIR}/Pdf4QtEditorPlugins/FixtureCountPlugin)
    target_link_libraries(UnitTestsLengthEntry PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsLengthEntry PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsLengthEntry "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsLengthEntry")
    set_tests_properties(UnitTestsLengthEntry PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsAnnotationIntegration tst_annotationintegrationtest.cpp)
    target_link_libraries(UnitTestsAnnotationIntegration PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsAnnotationIntegration PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAnnotationIntegration "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAnnotationIntegration")
    set_tests_properties(UnitTestsAnnotationIntegration PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsAssistant tst_assistanttest.cpp)
    target_link_libraries(UnitTestsAssistant PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Network Qt6::Test)
    set_target_properties(UnitTestsAssistant PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAssistant "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAssistant")
    set_tests_properties(UnitTestsAssistant PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsAgent tst_agenttest.cpp)
    target_link_libraries(UnitTestsAgent PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Network Qt6::Test)
    set_target_properties(UnitTestsAgent PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_dependencies(UnitTestsAgent Pdf4QtAgent)
    add_test(UnitTestsAgent "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAgent")
    set_tests_properties(UnitTestsAgent PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsMarkupsList tst_markupslisttest.cpp)
    target_link_libraries(UnitTestsMarkupsList PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsMarkupsList PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsMarkupsList "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsMarkupsList")
    set_tests_properties(UnitTestsMarkupsList PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsMarkupAttachments tst_markupattachmentstest.cpp)
    target_link_libraries(UnitTestsMarkupAttachments PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsMarkupAttachments PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsMarkupAttachments "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsMarkupAttachments")
    set_tests_properties(UnitTestsMarkupAttachments PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsPlanSet tst_plansettest.cpp)
    target_link_libraries(UnitTestsPlanSet PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsPlanSet PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsPlanSet "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsPlanSet")
    set_tests_properties(UnitTestsPlanSet PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsEstimator tst_estimatortest.cpp)
    target_link_libraries(UnitTestsEstimator PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsEstimator PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsEstimator "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsEstimator")
    set_tests_properties(UnitTestsEstimator PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsMarkupColumns tst_markupcolumnstest.cpp)
    target_link_libraries(UnitTestsMarkupColumns PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsMarkupColumns PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsMarkupColumns "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsMarkupColumns")
    set_tests_properties(UnitTestsMarkupColumns PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsSpaces tst_spacestest.cpp)
    target_link_libraries(UnitTestsSpaces PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsSpaces PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsSpaces "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsSpaces")
    set_tests_properties(UnitTestsSpaces PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsMarkupLayers tst_markuplayerstest.cpp)
    target_link_libraries(UnitTestsMarkupLayers PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsMarkupLayers PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsMarkupLayers "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsMarkupLayers")
    set_tests_properties(UnitTestsMarkupLayers PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsMarkupLegend tst_markuplegendtest.cpp)
    target_link_libraries(UnitTestsMarkupLegend PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsMarkupLegend PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsMarkupLegend "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsMarkupLegend")
    set_tests_properties(UnitTestsMarkupLegend PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsLinkedWorkbook tst_linkedworkbooktest.cpp)
    target_link_libraries(UnitTestsLinkedWorkbook PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Xml Qt6::Test)
    set_target_properties(UnitTestsLinkedWorkbook PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsLinkedWorkbook "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsLinkedWorkbook")
    set_tests_properties(UnitTestsLinkedWorkbook PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsFileSafety tst_filesafetytest.cpp)
    target_link_libraries(UnitTestsFileSafety PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsFileSafety PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsFileSafety "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsFileSafety")
    set_tests_properties(UnitTestsFileSafety PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsTakeoffItems tst_takeoffitemstest.cpp)
    target_link_libraries(UnitTestsTakeoffItems PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsTakeoffItems PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsTakeoffItems "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsTakeoffItems")
    set_tests_properties(UnitTestsTakeoffItems PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsTakeoffTemplate tst_takeofftemplatetest.cpp)
    target_link_libraries(UnitTestsTakeoffTemplate PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsTakeoffTemplate PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsTakeoffTemplate "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsTakeoffTemplate")
    set_tests_properties(UnitTestsTakeoffTemplate PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsTypicalMultipliers tst_typicalmultiplierstest.cpp)
    target_link_libraries(UnitTestsTypicalMultipliers PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsTypicalMultipliers PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsTypicalMultipliers "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsTypicalMultipliers")
    set_tests_properties(UnitTestsTypicalMultipliers PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsTakeoffRuns tst_takeoffrunstest.cpp)
    target_link_libraries(UnitTestsTakeoffRuns PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsTakeoffRuns PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsTakeoffRuns "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsTakeoffRuns")
    set_tests_properties(UnitTestsTakeoffRuns PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsAnnotationFlattener tst_annotationflattenertest.cpp)
    target_link_libraries(UnitTestsAnnotationFlattener PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsAnnotationFlattener PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAnnotationFlattener "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAnnotationFlattener")
    set_tests_properties(UnitTestsAnnotationFlattener PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsVectorSnapshot tst_vectorsnapshottest.cpp)
    target_link_libraries(UnitTestsVectorSnapshot PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsVectorSnapshot PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsVectorSnapshot "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsVectorSnapshot")
    set_tests_properties(UnitTestsVectorSnapshot PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsEstimate tst_estimatetest.cpp)
    target_link_libraries(UnitTestsEstimate PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test ZLIB::ZLIB)
    set_target_properties(UnitTestsEstimate PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsEstimate "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsEstimate")
    set_tests_properties(UnitTestsEstimate PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsEstimateWorksheet tst_estimateworksheettest.cpp)
    target_link_libraries(UnitTestsEstimateWorksheet PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test ZLIB::ZLIB)
    set_target_properties(UnitTestsEstimateWorksheet PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsEstimateWorksheet "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsEstimateWorksheet")
    set_tests_properties(UnitTestsEstimateWorksheet PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsReportTemplate tst_reporttemplatetest.cpp)
    target_link_libraries(UnitTestsReportTemplate PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsReportTemplate PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsReportTemplate "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsReportTemplate")
    set_tests_properties(UnitTestsReportTemplate PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsPriceList tst_pricelisttest.cpp)
    target_link_libraries(UnitTestsPriceList PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsPriceList PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsPriceList "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsPriceList")
    set_tests_properties(UnitTestsPriceList PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsToolChest tst_toolchesttest.cpp)
    target_link_libraries(UnitTestsToolChest PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsToolChest PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsToolChest "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsToolChest")
    set_tests_properties(UnitTestsToolChest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsBluebeam tst_bluebeamtest.cpp)
    target_link_libraries(UnitTestsBluebeam PRIVATE Pdf4QtLibCore Qt6::Gui Qt6::Test)
    set_target_properties(UnitTestsBluebeam PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsBluebeam "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsBluebeam")
    set_tests_properties(UnitTestsBluebeam PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsThumbnailsDragDrop tst_thumbnailsdragdroptest.cpp)
    target_link_libraries(UnitTestsThumbnailsDragDrop PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsThumbnailsDragDrop PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsThumbnailsDragDrop "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsThumbnailsDragDrop")
    set_tests_properties(UnitTestsThumbnailsDragDrop PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsUserInterface tst_userinterfacetest.cpp)
    target_link_libraries(UnitTestsUserInterface PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsUserInterface PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsUserInterface "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsUserInterface")
    set_tests_properties(UnitTestsUserInterface PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsEditorTabs tst_editortabstest.cpp)
    target_link_libraries(UnitTestsEditorTabs PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsEditorTabs PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsEditorTabs "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsEditorTabs")
    set_tests_properties(UnitTestsEditorTabs PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsUpdateChecker tst_updatecheckertest.cpp)
    target_link_libraries(UnitTestsUpdateChecker PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Network Qt6::Test)
    set_target_properties(UnitTestsUpdateChecker PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsUpdateChecker "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsUpdateChecker")
    set_tests_properties(UnitTestsUpdateChecker PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsRibbon tst_ribbontest.cpp)
    target_link_libraries(UnitTestsRibbon PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsRibbon PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsRibbon "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsRibbon")
    set_tests_properties(UnitTestsRibbon PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsWorkspace tst_workspacetest.cpp)
    target_link_libraries(UnitTestsWorkspace PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsWorkspace PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsWorkspace "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsWorkspace")
    set_tests_properties(UnitTestsWorkspace PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsPrint tst_printtest.cpp)
    target_link_libraries(UnitTestsPrint PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::PrintSupport Qt6::Test)
    set_target_properties(UnitTestsPrint PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsPrint "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsPrint")
    set_tests_properties(UnitTestsPrint PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsLongOperation tst_longoperationtest.cpp)
    target_link_libraries(UnitTestsLongOperation PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::PrintSupport Qt6::Test)
    set_target_properties(UnitTestsLongOperation PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsLongOperation "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsLongOperation")
    set_tests_properties(UnitTestsLongOperation PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsPageStampDialog tst_pagestampdialogtest.cpp)
    target_link_libraries(UnitTestsPageStampDialog PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsPageStampDialog PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsPageStampDialog "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsPageStampDialog")
    set_tests_properties(UnitTestsPageStampDialog PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsRedactDialog
        tst_redactdialogtest.cpp
        ../Pdf4QtEditorPlugins/RedactPlugin/searchredactdialog.cpp
    )
    target_include_directories(UnitTestsRedactDialog PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtEditorPlugins/RedactPlugin)
    target_link_libraries(UnitTestsRedactDialog PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsRedactDialog PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsRedactDialog "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsRedactDialog")
    set_tests_properties(UnitTestsRedactDialog PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsFormDesigner
        tst_formdesignertest.cpp
        ../Pdf4QtEditorPlugins/FormDesignerPlugin/formdesignerplugin.cpp
        ../Pdf4QtEditorPlugins/FormDesignerPlugin/formdesignertool.cpp
        ../Pdf4QtEditorPlugins/FormDesignerPlugin/formfieldpropertiesdialog.cpp
        ../Pdf4QtEditorPlugins/FormDesignerPlugin/icons.qrc
    )
    target_include_directories(UnitTestsFormDesigner PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtEditorPlugins/FormDesignerPlugin)
    target_link_libraries(UnitTestsFormDesigner PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsFormDesigner PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsFormDesigner "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsFormDesigner")
    set_tests_properties(UnitTestsFormDesigner PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsVisualCompare tst_visualcomparetest.cpp)
    target_link_libraries(UnitTestsVisualCompare PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    if(TARGET PdfTool)
        target_compile_definitions(UnitTestsVisualCompare PRIVATE PDF4QT_PDFTOOL_PATH="$<TARGET_FILE:PdfTool>")
        add_dependencies(UnitTestsVisualCompare PdfTool)
    else()
        target_compile_definitions(UnitTestsVisualCompare PRIVATE PDF4QT_PDFTOOL_PATH="")
    endif()
    set_target_properties(UnitTestsVisualCompare PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsVisualCompare "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsVisualCompare")
    set_tests_properties(UnitTestsVisualCompare PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsDynamicFillTool tst_dynamicfilltooltest.cpp)
    target_link_libraries(UnitTestsDynamicFillTool PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsDynamicFillTool PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsDynamicFillTool "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDynamicFillTool")
    set_tests_properties(UnitTestsDynamicFillTool PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsMarkupTrim tst_markuptrimtest.cpp)
    target_link_libraries(UnitTestsMarkupTrim PRIVATE Pdf4QtLibCore Qt6::Gui Qt6::Test)
    set_target_properties(UnitTestsMarkupTrim PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsMarkupTrim "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsMarkupTrim")
    set_tests_properties(UnitTestsMarkupTrim PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsCadDrafting tst_caddraftingtest.cpp)
    target_link_libraries(UnitTestsCadDrafting PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsCadDrafting PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsCadDrafting "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsCadDrafting")
    set_tests_properties(UnitTestsCadDrafting PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsFixtureCountTool
        tst_fixturecounttooltest.cpp
        ../Pdf4QtEditorPlugins/FixtureCountPlugin/fixturecount.cpp
    )
    target_include_directories(UnitTestsFixtureCountTool PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtEditorPlugins/FixtureCountPlugin)
    target_link_libraries(UnitTestsFixtureCountTool PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsFixtureCountTool PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsFixtureCountTool "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsFixtureCountTool")
    set_tests_properties(UnitTestsFixtureCountTool PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsRevisionOverlay tst_revisionoverlaytest.cpp)
    target_link_libraries(UnitTestsRevisionOverlay PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsRevisionOverlay PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsRevisionOverlay "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsRevisionOverlay")
    set_tests_properties(UnitTestsRevisionOverlay PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsPageTextEdit tst_pagetextedittest.cpp)
    target_link_libraries(UnitTestsPageTextEdit PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsPageTextEdit PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsPageTextEdit "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsPageTextEdit")
    set_tests_properties(UnitTestsPageTextEdit PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsSheetReplace tst_sheetreplacetest.cpp)
    target_link_libraries(UnitTestsSheetReplace PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsSheetReplace PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsSheetReplace "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsSheetReplace")
    set_tests_properties(UnitTestsSheetReplace PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsPageTransform tst_pagetransformtest.cpp)
    target_link_libraries(UnitTestsPageTransform PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsPageTransform PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsPageTransform "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsPageTransform")
    set_tests_properties(UnitTestsPageTransform PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsViewNavigation tst_viewnavigationtest.cpp)
    target_link_libraries(UnitTestsViewNavigation PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsViewNavigation PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsViewNavigation "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsViewNavigation")
    set_tests_properties(UnitTestsViewNavigation PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsRequestForQuote tst_requestforquotetest.cpp)
    target_link_libraries(UnitTestsRequestForQuote PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsRequestForQuote PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsRequestForQuote "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsRequestForQuote")
    set_tests_properties(UnitTestsRequestForQuote PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsBidLog tst_bidlogtest.cpp)
    target_link_libraries(UnitTestsBidLog PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsBidLog PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsBidLog "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsBidLog")
    set_tests_properties(UnitTestsBidLog PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsCadImport tst_cadimporttest.cpp)
    target_link_libraries(UnitTestsCadImport PRIVATE Pdf4QtLibCore Qt6::Gui Qt6::Test)
    set_target_properties(UnitTestsCadImport PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsCadImport "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsCadImport")
    set_tests_properties(UnitTestsCadImport PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsPageFolders tst_pagefolderstest.cpp)
    target_link_libraries(UnitTestsPageFolders PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsPageFolders PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsPageFolders "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsPageFolders")
    set_tests_properties(UnitTestsPageFolders PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsRevisionChanges tst_revisionchangestest.cpp)
    target_link_libraries(UnitTestsRevisionChanges PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsRevisionChanges PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsRevisionChanges "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsRevisionChanges")
    set_tests_properties(UnitTestsRevisionChanges PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsBatchProcessingDialog tst_batchprocessingdialogtest.cpp)
    target_link_libraries(UnitTestsBatchProcessingDialog PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsBatchProcessingDialog PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsBatchProcessingDialog "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsBatchProcessingDialog")
    set_tests_properties(UnitTestsBatchProcessingDialog PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsDocumentCreator tst_documentcreatortest.cpp)
    target_link_libraries(UnitTestsDocumentCreator PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    target_compile_definitions(UnitTestsDocumentCreator PRIVATE PDF4QT_UNIT_TESTS_DATA_DIRECTORY="${CMAKE_CURRENT_SOURCE_DIR}/data")
    set_target_properties(UnitTestsDocumentCreator PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsDocumentCreator "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDocumentCreator")
    set_tests_properties(UnitTestsDocumentCreator PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsFormFields tst_formfieldstest.cpp)
    target_link_libraries(UnitTestsFormFields PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsFormFields PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsFormFields "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsFormFields")
    set_tests_properties(UnitTestsFormFields PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

add_executable(UnitTestsDocumentReader tst_documentreadertest.cpp)
target_link_libraries(UnitTestsDocumentReader PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
set_target_properties(UnitTestsDocumentReader PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsDocumentReader "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDocumentReader")

add_executable(UnitTestsDocumentWriter tst_documentwritertest.cpp)
target_link_libraries(UnitTestsDocumentWriter PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
set_target_properties(UnitTestsDocumentWriter PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsDocumentWriter "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDocumentWriter")

add_executable(UnitTestsPageOrganizer tst_pageorganizertest.cpp)
target_link_libraries(UnitTestsPageOrganizer PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
set_target_properties(UnitTestsPageOrganizer PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsPageOrganizer "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsPageOrganizer")

add_executable(UnitTestsPDFObject tst_pdfobjecttest.cpp)
target_link_libraries(UnitTestsPDFObject PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
set_target_properties(UnitTestsPDFObject PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsPDFObject "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsPDFObject")

add_executable(UnitTestsScanPreparation tst_scanpreparationtest.cpp)
target_link_libraries(UnitTestsScanPreparation PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
set_target_properties(UnitTestsScanPreparation PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsScanPreparation "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsScanPreparation")
set_tests_properties(UnitTestsScanPreparation PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsOCR tst_ocrtest.cpp)
target_link_libraries(UnitTestsOCR PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Network Qt6::Test)
target_compile_definitions(UnitTestsOCR PRIVATE PDF4QT_OCR_SOURCE_DATA_DIRECTORY="${PDF4QT_OCR_BUILD_DATA_DIR}")
if(PDF4QT_ENABLE_OCR)
    target_link_libraries(UnitTestsOCR PRIVATE Pdf4QtOcrTesseract)
    target_compile_definitions(UnitTestsOCR PRIVATE PDF4QT_OCR_TESSERACT)
endif()
set_target_properties(UnitTestsOCR PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
if(PDF4QT_OCR_REQUIRED)
    target_compile_definitions(UnitTestsOCR PRIVATE PDF4QT_OCR_TESTS_REQUIRED)
endif()
add_test(UnitTestsOCR "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsOCR")
set_tests_properties(UnitTestsOCR PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;PDF4QT_OCR_DATA_DIRECTORY=${PDF4QT_OCR_BUILD_DATA_DIR}")

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsOCRDialog tst_ocrdialogtest.cpp)
    target_link_libraries(UnitTestsOCRDialog PRIVATE Pdf4QtLibGui Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    if(PDF4QT_ENABLE_OCR)
        target_link_libraries(UnitTestsOCRDialog PRIVATE Pdf4QtOcrTesseract)
        target_compile_definitions(UnitTestsOCRDialog PRIVATE PDF4QT_OCR_TESSERACT)
    endif()
    set_target_properties(UnitTestsOCRDialog PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    if(PDF4QT_OCR_REQUIRED)
        target_compile_definitions(UnitTestsOCRDialog PRIVATE PDF4QT_OCR_TESTS_REQUIRED)
    endif()
    add_test(UnitTestsOCRDialog "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsOCRDialog")
    set_tests_properties(UnitTestsOCRDialog PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;PDF4QT_OCR_DATA_DIRECTORY=${PDF4QT_OCR_BUILD_DATA_DIR}")
endif()

# Smoke test of the command 'PdfTool ocr' with the Tesseract engine and the built-in models
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY AND PDF4QT_ENABLE_OCR)
    if(PDF4QT_OCR_REQUIRED)
        set(PDF4QT_OCR_SMOKE_REQUIRED ON)
    else()
        set(PDF4QT_OCR_SMOKE_REQUIRED OFF)
    endif()
    add_test(NAME PdfToolOcrSmoke
             COMMAND ${CMAKE_COMMAND} -DPDFTOOL=$<TARGET_FILE:PdfTool>
                                      -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/PdfToolOcrSmoke
                                      -DOCR_REQUIRED=${PDF4QT_OCR_SMOKE_REQUIRED}
                                      -P ${CMAKE_CURRENT_SOURCE_DIR}/pdftoolocrsmoke.cmake)
    set_tests_properties(PdfToolOcrSmoke PROPERTIES
                         ENVIRONMENT "QT_QPA_PLATFORM=offscreen;PDF4QT_OCR_DATA_DIRECTORY=${PDF4QT_OCR_BUILD_DATA_DIR}"
                         SKIP_REGULAR_EXPRESSION "PDF4QT_OCR_SKIP")
endif()

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsSignatureAppearance
        tst_signatureappearancetest.cpp
        ../Pdf4QtEditorPlugins/SignaturePlugin/signdialog.cpp
        ../Pdf4QtEditorPlugins/SignaturePlugin/signdialog.ui
    )
    target_include_directories(UnitTestsSignatureAppearance PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtEditorPlugins/SignaturePlugin)
    target_link_libraries(UnitTestsSignatureAppearance PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsSignatureAppearance PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsSignatureAppearance "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsSignatureAppearance")
    set_tests_properties(UnitTestsSignatureAppearance PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsDiffOverlay
        tst_diffoverlaytest.cpp
        ../Pdf4QtDiff/mainwindow.cpp
        ../Pdf4QtDiff/mainwindow.ui
        ../Pdf4QtDiff/aboutdialog.cpp
        ../Pdf4QtDiff/aboutdialog.ui
        ../Pdf4QtDiff/differencesdockwidget.cpp
        ../Pdf4QtDiff/differencesdockwidget.ui
        ../Pdf4QtDiff/resources.qrc
        ../Pdf4QtDiff/utils.cpp
        ../Pdf4QtDiff/settingsdockwidget.cpp
        ../Pdf4QtDiff/settingsdockwidget.ui
    )
    target_include_directories(UnitTestsDiffOverlay PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtDiff)
    target_link_libraries(UnitTestsDiffOverlay PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsDiffOverlay PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsDiffOverlay "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDiffOverlay")
    set_tests_properties(UnitTestsDiffOverlay PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

add_executable(UnitTestsBatchProcessor tst_batchprocessortest.cpp)
target_link_libraries(UnitTestsBatchProcessor PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
set_target_properties(UnitTestsBatchProcessor PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsBatchProcessor "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsBatchProcessor")
set_tests_properties(UnitTestsBatchProcessor PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsPageStamper tst_pagestampertest.cpp)
target_link_libraries(UnitTestsPageStamper PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
set_target_properties(UnitTestsPageStamper PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsPageStamper "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsPageStamper")
set_tests_properties(UnitTestsPageStamper PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
