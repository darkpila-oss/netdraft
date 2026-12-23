# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.21)
# Oldest macOS the program runs on (Qt 6.10's own limit). Without this the build
# only runs on the macOS version of the machine that made it.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum macOS version")
endif()
project(NetDraft VERSION 0.4.2 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets Svg Xml PrintSupport Network LinguistTools)
option(NETD_BUILD_TESTS "Build unit tests" ON)

# --- core: document model, no GUI dependency --------------------------------
add_library(netd_core STATIC
    src/core/Document.h src/core/Document.cpp
    src/core/Arrange.h src/core/Arrange.cpp
    src/core/Routing.h src/core/Routing.cpp
    src/core/Csv.h src/core/Csv.cpp
    src/core/NetworkData.h src/core/NetworkData.cpp
    src/core/Layout.h src/core/Layout.cpp
    src/core/LabelLayout.h src/core/LabelLayout.cpp
    src/core/DrawShapes.h src/core/DrawShapes.cpp
    src/core/Geo.h src/core/Geo.cpp
    src/core/Exchange.h src/core/Exchange.cpp
    src/core/Vsdx.cpp
    src/core/McpEngine.h src/core/McpEngine.cpp
    3rdparty/miniz/miniz.h 3rdparty/miniz/miniz.c)
target_include_directories(netd_core PUBLIC src)
target_include_directories(netd_core PRIVATE 3rdparty/miniz)
target_link_libraries(netd_core PUBLIC Qt6::Core Qt6::Network)
target_compile_definitions(netd_core PRIVATE NETD_VERSION="${PROJECT_VERSION}")

# --- canvas: scene, items, undo commands, stencils (GUI, no main window) -----
add_library(netd_canvas STATIC
    src/canvas/DiagramScene.h src/canvas/DiagramScene.cpp
    src/canvas/DiagramView.h src/canvas/DiagramView.cpp
    src/canvas/NodeItem.h src/canvas/NodeItem.cpp
    src/canvas/RelationsItem.h src/canvas/RelationsItem.cpp
    src/canvas/LinkItem.h src/canvas/LinkItem.cpp
    src/canvas/Commands.h src/canvas/Commands.cpp
    src/canvas/GuideItem.h src/canvas/GuideItem.cpp
    src/canvas/AnnotationItem.h src/canvas/AnnotationItem.cpp
    src/canvas/Ruler.h src/canvas/Ruler.cpp
    src/canvas/MapLayer.h src/canvas/MapLayer.cpp
    src/stencils/StencilLibrary.h src/stencils/StencilLibrary.cpp
    src/stencils/VisioImport.h src/stencils/VisioImport.cpp
    src/stencils/Metafile.h src/stencils/Metafile.cpp
    src/stencils/PortEditor.h src/stencils/PortEditor.cpp
    src/stencils/StencilPanel.h src/stencils/StencilPanel.cpp
    src/mcp/McpSupport.h src/mcp/McpSupport.cpp)
target_link_libraries(netd_canvas PUBLIC netd_core Qt6::Widgets Qt6::Svg Qt6::Xml Qt6::Network)
target_include_directories(netd_canvas PRIVATE 3rdparty/miniz)

# --- libvisio (optional): Visio 2002-2010 drawings (.vsd) ---------------------------
# Uses the system's libvisio and librevenge when pkg-config finds them, else the
# copy built from 3rdparty/ (see cmake/LibVisio.cmake). Without it, .vsdx still works.
option(NETD_WITH_LIBVISIO "Read .vsd drawings with libvisio" ON)
option(NETD_SYSTEM_LIBVISIO "Prefer the system's libvisio (pkg-config) to the bundled one" ON)
option(NETD_REQUIRE_LIBVISIO "Fail instead of building without .vsd support (used by CI)" OFF)
if(NETD_WITH_LIBVISIO)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND AND NETD_SYSTEM_LIBVISIO)
        pkg_check_modules(LIBVISIO IMPORTED_TARGET libvisio-0.1 librevenge-0.0 librevenge-stream-0.0 librevenge-generators-0.0)
    endif()
    if(LIBVISIO_FOUND)
        message(STATUS "libvisio: system (${LIBVISIO_libvisio-0.1_VERSION})")
        target_link_libraries(netd_canvas PRIVATE PkgConfig::LIBVISIO)
        set(NETD_LIBVISIO_TARGET ON)
    elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/cmake/LibVisio.cmake)
        include(cmake/LibVisio.cmake)
        if(TARGET netd_libvisio)
            target_link_libraries(netd_canvas PRIVATE netd_libvisio)
            set(NETD_LIBVISIO_TARGET ON)
        endif()
    endif()
    if(NETD_LIBVISIO_TARGET)
        target_sources(netd_canvas PRIVATE src/stencils/VisioBinary.cpp)
        target_compile_definitions(netd_canvas PRIVATE NETD_HAVE_LIBVISIO)
    elseif(NETD_REQUIRE_LIBVISIO)
        message(FATAL_ERROR "libvisio: neither the system's nor the bundled one can be built (Boost headers, libxml2, zlib, iconv)")
    else()
        message(STATUS "libvisio not found: .vsd drawings will not open (.vsdx works)")
    endif()
endif()
# miniz (MIT): ZIP for Visio .vssx/.vsdx packages, inflate for compressed draw.io files.
set_source_files_properties(3rdparty/miniz/miniz.c PROPERTIES LANGUAGE C SKIP_AUTOMOC ON)

# --- application -------------------------------------------------------------
qt_add_executable(netdraft WIN32 MACOSX_BUNDLE
    src/app/main.cpp
    src/app/MainWindow.h src/app/MainWindow.cpp src/app/MainWindowExchange.cpp src/app/MainWindowAi.cpp
    src/app/MainWindowHelp.cpp src/app/MainWindowMap.cpp src/app/MainWindowContext.cpp src/app/Language.h src/app/Language.cpp
    src/app/McpServer.h src/app/McpServer.cpp
    src/app/LabelEdit.h src/app/LabelEdit.cpp
    src/app/PropertiesPanel.h src/app/PropertiesPanel.cpp
    src/app/NotesPanel.h src/app/NotesPanel.cpp
    src/app/AttachmentsPanel.h src/app/AttachmentsPanel.cpp
    src/app/FormatPanel.h src/app/FormatPanel.cpp
    src/app/LayersPanel.h src/app/LayersPanel.cpp
    src/app/FindPanel.h src/app/FindPanel.cpp
    src/app/MapDialog.h src/app/MapDialog.cpp
    src/app/ArrangeIcons.h src/app/ArrangeIcons.cpp)

# --- application icon: the hand with a pencil drawing a network ---------------
# resources/icons/netdraft.svg is the master; the PNG/ICO/ICNS files are made from it.
qt_add_resources(netdraft "icons"
    PREFIX "/"
    FILES resources/icons/netdraft-16.png resources/icons/netdraft-24.png resources/icons/netdraft-32.png
          resources/icons/netdraft-48.png resources/icons/netdraft-64.png resources/icons/netdraft-128.png
          resources/icons/netdraft-256.png resources/icons/netdraft-512.png)
if(WIN32)
    target_sources(netdraft PRIVATE resources/icons/netdraft.rc)    # icon of netdraft.exe
endif()
if(APPLE)
    set(NETD_ICNS ${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/netdraft.icns)
    target_sources(netdraft PRIVATE ${NETD_ICNS})
    set_source_files_properties(${NETD_ICNS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(netdraft PROPERTIES
        OUTPUT_NAME NetDraft
        MACOSX_BUNDLE_ICON_FILE netdraft.icns
        MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
        MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
        MACOSX_BUNDLE_BUNDLE_NAME NetDraft
        MACOSX_BUNDLE_GUI_IDENTIFIER org.netdraft.NetDraft)
endif()

file(GLOB GENERIC_STENCILS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
     resources/stencils/generic/*)
qt_add_resources(netdraft "stencils"
    PREFIX "/"
    FILES ${GENERIC_STENCILS})

target_link_libraries(netdraft PRIVATE netd_canvas Qt6::PrintSupport)

# --- languages -------------------------------------------------------------------
# The texts in the code are English; translations/netdraft_<lang>.ts hold the
# other languages (scripts/update-translations.sh collects new texts). They are
# compiled into the app, with Qt's own translations of standard dialogs.
file(GLOB NETD_TS_FILES ${CMAKE_CURRENT_SOURCE_DIR}/translations/netdraft_*.ts)
qt_add_lrelease(netdraft TS_FILES ${NETD_TS_FILES} QM_FILES_OUTPUT_VARIABLE NETD_QM_FILES)
set(NETD_QT_TRANSLATIONS "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS}")
foreach(ts ${NETD_TS_FILES})
    get_filename_component(lang ${ts} NAME_WE)
    string(REPLACE "netdraft_" "" lang ${lang})
    if(EXISTS "${NETD_QT_TRANSLATIONS}/qtbase_${lang}.qm")
        configure_file("${NETD_QT_TRANSLATIONS}/qtbase_${lang}.qm" ${CMAKE_CURRENT_BINARY_DIR}/qtbase_${lang}.qm COPYONLY)
        list(APPEND NETD_QM_FILES ${CMAKE_CURRENT_BINARY_DIR}/qtbase_${lang}.qm)
    endif()
endforeach()
qt_add_resources(netdraft "translations" PREFIX "/i18n" BASE ${CMAKE_CURRENT_BINARY_DIR} FILES ${NETD_QM_FILES})

# --- user manual (Help > User Manual), in every language -------------------------
file(GLOB NETD_MANUAL RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} docs/manual/*.md docs/manual/images/*.png)
qt_add_resources(netdraft "manual" PREFIX "/" FILES ${NETD_MANUAL})

# --- netdraft-mcp: MCP server on stdin/stdout for AI assistants ----------------
# Works on .netd files on its own, or forwards to the open app (--connect).
qt_add_executable(netdraft-mcp src/mcp/main.cpp)
qt_add_resources(netdraft-mcp "mcp_stencils" PREFIX "/" FILES ${GENERIC_STENCILS})
target_link_libraries(netdraft-mcp PRIVATE netd_canvas)
if(APPLE)
    # Next to the app binary inside NetDraft.app/Contents/MacOS.
    set_target_properties(netdraft-mcp PROPERTIES MACOSX_BUNDLE OFF)
endif()
target_compile_definitions(netdraft PRIVATE NETD_VERSION="${PROJECT_VERSION}")

include(GNUInstallDirs)
install(TARGETS netdraft BUNDLE DESTINATION . RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(NOT APPLE)
    install(TARGETS netdraft-mcp RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
if(UNIX AND NOT APPLE)
    install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/netdraft)
    install(DIRECTORY licenses DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/netdraft)
    install(FILES resources/icons/netdraft.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES resources/icons/netdraft.svg
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
    foreach(size 16 24 32 48 64 128 256 512)
        install(FILES resources/icons/netdraft-${size}.png
                DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps RENAME netdraft.png)
    endforeach()
endif()

if(NETD_BUILD_TESTS)
    enable_testing()
    # Tests that draw run without a screen. On Windows Qt's offscreen platform
    # finds no fonts by itself (R-026): point it at the system fonts.
    set(NETD_OFFSCREEN_ENV "QT_QPA_PLATFORM=offscreen")
    if(WIN32)
        file(TO_CMAKE_PATH "$ENV{WINDIR}/Fonts" _netd_fonts)
        if(_netd_fonts STREQUAL "/Fonts")
            set(_netd_fonts "C:/Windows/Fonts")
        endif()
        list(APPEND NETD_OFFSCREEN_ENV "QT_QPA_FONTDIR=${_netd_fonts}")
    endif()
    find_package(Qt6 REQUIRED COMPONENTS Test)
    qt_add_executable(test_document tests/test_document.cpp)
    target_link_libraries(test_document PRIVATE netd_core Qt6::Test)
    add_test(NAME test_document COMMAND test_document)
    qt_add_executable(test_arrange tests/test_arrange.cpp)
    target_link_libraries(test_arrange PRIVATE netd_core Qt6::Test)
    add_test(NAME test_arrange COMMAND test_arrange)
    qt_add_executable(test_labels tests/test_labels.cpp)
    target_link_libraries(test_labels PRIVATE netd_core Qt6::Test)
    add_test(NAME test_labels COMMAND test_labels)
    qt_add_executable(test_routing tests/test_routing.cpp)
    target_link_libraries(test_routing PRIVATE netd_core Qt6::Test)
    add_test(NAME test_routing COMMAND test_routing)
    qt_add_executable(test_geo tests/test_geo.cpp)
    target_link_libraries(test_geo PRIVATE netd_core Qt6::Test)
    add_test(NAME test_geo COMMAND test_geo)
    qt_add_executable(test_scene tests/test_scene.cpp)
    target_link_libraries(test_scene PRIVATE netd_canvas Qt6::Test)
    add_test(NAME test_scene COMMAND test_scene)
    set_tests_properties(test_scene PROPERTIES ENVIRONMENT "${NETD_OFFSCREEN_ENV}")
    qt_add_executable(test_properties tests/test_properties.cpp src/app/LabelEdit.h src/app/LabelEdit.cpp
        src/app/PropertiesPanel.h src/app/PropertiesPanel.cpp)
    target_link_libraries(test_properties PRIVATE netd_canvas Qt6::Test)
    target_include_directories(test_properties PRIVATE src)
    add_test(NAME test_properties COMMAND test_properties)
    set_tests_properties(test_properties PROPERTIES ENVIRONMENT "${NETD_OFFSCREEN_ENV}")
    qt_add_executable(test_drawing tests/test_drawing.cpp)
    target_link_libraries(test_drawing PRIVATE netd_canvas Qt6::Test)
    add_test(NAME test_drawing COMMAND test_drawing)
    set_tests_properties(test_drawing PROPERTIES ENVIRONMENT "${NETD_OFFSCREEN_ENV}")
    qt_add_executable(test_map tests/test_map.cpp src/mcp/McpSupport.cpp)
    target_link_libraries(test_map PRIVATE netd_canvas Qt6::Test)
    add_test(NAME test_map COMMAND test_map)
    set_tests_properties(test_map PROPERTIES ENVIRONMENT "${NETD_OFFSCREEN_ENV}")
    qt_add_executable(test_network tests/test_network.cpp)
    target_link_libraries(test_network PRIVATE netd_core Qt6::Test)
    add_test(NAME test_network COMMAND test_network)
    qt_add_executable(test_exchange tests/test_exchange.cpp)
    target_link_libraries(test_exchange PRIVATE netd_core Qt6::Test)
    target_include_directories(test_exchange PRIVATE 3rdparty/miniz)
    add_test(NAME test_exchange COMMAND test_exchange)
    qt_add_executable(test_mcp tests/test_mcp.cpp)
    target_link_libraries(test_mcp PRIVATE netd_core Qt6::Test)
    add_test(NAME test_mcp COMMAND test_mcp)
    qt_add_executable(test_mcpserver tests/test_mcpserver.cpp src/app/McpServer.h src/app/McpServer.cpp)
    target_link_libraries(test_mcpserver PRIVATE netd_core Qt6::Test)
    target_include_directories(test_mcpserver PRIVATE src)
    add_test(NAME test_mcpserver COMMAND test_mcpserver)
    qt_add_executable(test_stencils tests/test_stencils.cpp)
    target_link_libraries(test_stencils PRIVATE netd_canvas Qt6::Test)
    target_include_directories(test_stencils PRIVATE 3rdparty/miniz)
    target_compile_definitions(test_stencils PRIVATE NETD_STENCILS="${CMAKE_CURRENT_SOURCE_DIR}/resources/stencils/generic")
    # An old binary Visio drawing cannot be made with free tools, so none is kept in
    # the repository: scripts/fetch-test-files.sh downloads the one libvisio tests with.
    set(NETD_TEST_VSD "${CMAKE_CURRENT_SOURCE_DIR}/tests/downloads/fdo73908.vsd" CACHE FILEPATH
        "fdo73908.vsd from libvisio's tests; its test is skipped when missing")
    target_compile_definitions(test_stencils PRIVATE NETD_TEST_VSD="${NETD_TEST_VSD}")
    add_test(NAME test_stencils COMMAND test_stencils)
    set_tests_properties(test_stencils PROPERTIES ENVIRONMENT "${NETD_OFFSCREEN_ENV}")
    qt_add_executable(test_metafile tests/test_metafile.cpp)
    target_link_libraries(test_metafile PRIVATE netd_canvas Qt6::Test)
    target_include_directories(test_metafile PRIVATE 3rdparty/miniz)
    add_test(NAME test_metafile COMMAND test_metafile)
    set_tests_properties(test_metafile PROPERTIES ENVIRONMENT "${NETD_OFFSCREEN_ENV}")
endif()
