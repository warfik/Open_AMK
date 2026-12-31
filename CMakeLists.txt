# ============================================================================
# OpenAMK — Cross-Platform Build Configuration (Windows / Linux / macOS)
# ============================================================================
# Clean-room cross-platform mouse & keyboard automation suite built with
# C++20 and Qt 6 (Core, Gui, Widgets).
#
# Quick Build:
#   cmake -B build -DCMAKE_BUILD_TYPE=Release
#   cmake --build build --config Release
#   ctest --test-dir build --output-on-failure
#
# Packaging (DEB / TGZ / DMG / ZIP):
#   cd build && cpack
# ============================================================================

cmake_minimum_required(VERSION 3.20)

project(OpenAMK
    VERSION 1.6.0
    DESCRIPTION "Clean-Room Cross-Platform Mouse & Keyboard Automation Suite"
    LANGUAGES CXX
)

# --- C++20 Standard ---
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# --- Qt Automoc / Autorcc / Autouic ---
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC OFF)
set(CMAKE_AUTOUIC OFF)

# --- Options ---
option(OPENAMK_BUILD_TESTS "Build automated CTest unit tests" ON)
option(OPENAMK_BUILD_RUNNER "Build standalone headless OpenAMKRunner binary" ON)
option(OPENAMK_DEPLOY_QT "Run windeployqt automatically after Windows build" ON)

# --- Qt 6 Discovery ---
find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets Sql Xml Network)
find_package(Qt6 QUIET COMPONENTS CorePrivate)

# Qt 6.8.3's FindWrapOpenGL.cmake adds -framework AGL on macOS, which fails to
# link with Xcode 26 / macOS 26 SDK where AGL.framework was removed (QTBUG-137687).
if(APPLE AND TARGET WrapOpenGL::WrapOpenGL)
    get_target_property(_openamk_wrap_gl_libs WrapOpenGL::WrapOpenGL INTERFACE_LINK_LIBRARIES)
    if(_openamk_wrap_gl_libs)
        string(REGEX REPLACE "(^|;)-framework;AGL(;|$)" "\\1" _openamk_wrap_gl_libs "${_openamk_wrap_gl_libs}")
        list(FILTER _openamk_wrap_gl_libs EXCLUDE REGEX "^$|(^|/)AGL(\\.framework)?$|-framework[ \t]+AGL")
        set_target_properties(WrapOpenGL::WrapOpenGL PROPERTIES
            INTERFACE_LINK_LIBRARIES "${_openamk_wrap_gl_libs}"
        )
    endif()
endif()

# ============================================================================
# Core Library (shared between GUI app, Headless Runner, and Unit Tests)
# ============================================================================
set(OPENAMK_CORE_SOURCES
    src/core/Localization.hpp
    src/core/Localization.cpp
    src/core/LocalizationExtra.cpp
    src/core/Types.hpp
    src/core/Expression.hpp
    src/core/Expression.cpp
    src/core/Platform.hpp
    src/core/PlatformDryRun.hpp
    src/core/Vision.hpp
    src/core/Vision.cpp
    src/core/TargetFinder.cpp
    src/core/ScriptIO.hpp
    src/core/ScriptIO.cpp
    src/core/Legacy.cpp
    src/core/Workbook.cpp
    src/core/DataInternal.hpp
    src/core/Data.cpp
    src/core/DataSqlXlsx.cpp
    src/core/Automation.cpp
    src/core/RecordText.cpp
    src/core/Engine.hpp
    src/core/Engine.cpp
    src/core/Packager.hpp
    src/core/Packager.cpp
    src/core/Updater.hpp
    src/core/Updater.cpp
    src/core/WinExtras.hpp
    src/core/WinExtras.cpp
    src/core/Tools.hpp
    src/core/Tools.cpp
    src/core/SecretsStore.hpp
    src/core/SecretsStore.cpp
    src/core/OcrEngine.hpp
    src/core/OcrEngine.cpp
    src/core/UiAutomation.hpp
    src/core/UiAutomation.cpp
)

if(WIN32)
    list(APPEND OPENAMK_CORE_SOURCES src/core/PlatformWin.cpp)
elseif(APPLE)
    enable_language(OBJCXX)
    list(APPEND OPENAMK_CORE_SOURCES src/core/PlatformMac.cpp src/core/OcrMac.mm)
    set_source_files_properties(src/core/OcrMac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
elseif(UNIX)
    list(APPEND OPENAMK_CORE_SOURCES src/core/PlatformLinux.cpp)
endif()

add_library(openamk_core STATIC ${OPENAMK_CORE_SOURCES})

target_include_directories(openamk_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_link_libraries(openamk_core PUBLIC
    Qt6::Core
    Qt6::Gui Qt6::Sql Qt6::Xml Qt6::Network
)
target_compile_definitions(openamk_core PUBLIC OPENAMK_VERSION="${PROJECT_VERSION}")
if(TARGET Qt6::CorePrivate AND Qt6_VERSION VERSION_GREATER_EQUAL 6.8)
    target_link_libraries(openamk_core PRIVATE Qt6::CorePrivate)
    target_compile_definitions(openamk_core PUBLIC OPENAMK_ZIP)
else()
    message(WARNING "XLSX file support requires Qt 6.8+ Core private headers")
endif()

# Platform-specific linking
if(WIN32)
    target_link_libraries(openamk_core PUBLIC user32 gdi32 shell32 psapi ole32 oleaut32 uuid winmm crypt32 runtimeobject)
    target_compile_definitions(openamk_core PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    if(MSVC)
        target_compile_options(openamk_core PUBLIC /W4 /utf-8 /permissive-)
    endif()
elseif(APPLE)
    find_library(COREGRAPHICS_FW CoreGraphics REQUIRED)
    find_library(COREFOUNDATION_FW CoreFoundation REQUIRED)
    find_library(APPLICATIONSERVICES_FW ApplicationServices REQUIRED)
    find_library(CARBON_FW Carbon REQUIRED)
    find_library(VISION_FW Vision REQUIRED)
    find_library(FOUNDATION_FW Foundation REQUIRED)
    target_link_libraries(openamk_core PUBLIC
        ${COREGRAPHICS_FW}
        ${COREFOUNDATION_FW}
        ${APPLICATIONSERVICES_FW}
        ${CARBON_FW}
        ${VISION_FW}
        ${FOUNDATION_FW}
    )
elseif(UNIX)
    find_package(Threads REQUIRED)
    find_package(X11 REQUIRED)
    if(NOT X11_XTest_FOUND AND NOT TARGET X11::Xtst)
        message(FATAL_ERROR "libXtst not found! Install it (e.g. sudo apt install libxtst-dev / pkg install libXtst).")
    endif()
    find_path(XCB_INCLUDE_DIR NAMES xcb/xcb.h HINTS /usr/local/include /usr/X11R6/include REQUIRED)
    find_library(XCB_LIBRARY NAMES xcb HINTS /usr/local/lib /usr/X11R6/lib REQUIRED)
    target_include_directories(openamk_core PUBLIC ${X11_INCLUDE_DIR} ${XCB_INCLUDE_DIR})
    if(TARGET X11::Xtst)
        set(OPENAMK_XTST_LIB X11::Xtst)
    else()
        set(OPENAMK_XTST_LIB ${X11_XTest_LIB})
    endif()
    target_link_libraries(openamk_core PUBLIC
        ${X11_LIBRARIES}
        ${OPENAMK_XTST_LIB}
        ${XCB_LIBRARY}
        Threads::Threads
    )
    if(CMAKE_SYSTEM_NAME STREQUAL "FreeBSD")
        target_link_libraries(openamk_core PUBLIC util)
    endif()
    if(X11_Xfixes_FOUND)
        target_link_libraries(openamk_core PUBLIC ${X11_Xfixes_LIB})
        target_compile_definitions(openamk_core PRIVATE OPENAMK_HAVE_XFIXES=1)
    endif()
endif()

if(NOT MSVC)
    if(CMAKE_CXX_COMPILER MATCHES "(^|/|-)l\\+\\+$|lcc")
        target_compile_options(openamk_core PUBLIC -Wall -Wextra)
    else()
        target_compile_options(openamk_core PUBLIC -Wall -Wextra $<$<COMPILE_LANGUAGE:CXX>:-Wpedantic>)
    endif()
endif()

# ============================================================================
# Headless Runner Executable (used for CLI playback & Compile-to-EXE stub)
# ============================================================================
if(OPENAMK_BUILD_RUNNER)
    set(OPENAMK_RUNNER_SOURCES src/runner/runner_main.cpp)
    if(WIN32)
        list(APPEND OPENAMK_RUNNER_SOURCES packaging/openamk.rc)
    endif()
    add_executable(OpenAMKRunner ${OPENAMK_RUNNER_SOURCES})
    target_link_libraries(OpenAMKRunner PRIVATE openamk_core)
    if(UNIX AND NOT APPLE)
        set_target_properties(OpenAMKRunner PROPERTIES OUTPUT_NAME "open_amk_runner")
    endif()
endif()

# ============================================================================
# Main GUI Executable (OpenAMK)
# ============================================================================
set(OPENAMK_GUI_SOURCES
    src/gui/Dialogs.hpp
    src/gui/Dialogs.cpp
    src/gui/Picture.hpp
    src/gui/Picture.cpp
    src/gui/ToolsDialogs.cpp
    src/gui/RecordEditor.cpp
    src/gui/Transfer.cpp
    src/gui/Icons.cpp
    src/gui/StepOutline.hpp
    src/gui/MainWindow.hpp
    src/gui/MainWindow.cpp
    src/gui/TabManager.cpp
    src/gui/Playback.cpp
    src/main.cpp
)
if(WIN32)
    list(APPEND OPENAMK_GUI_SOURCES packaging/openamk.rc)
elseif(APPLE)
    set(OPENAMK_MAC_ICON "${CMAKE_CURRENT_SOURCE_DIR}/packaging/openamk.icns")
    set_source_files_properties("${OPENAMK_MAC_ICON}" PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")
    list(APPEND OPENAMK_GUI_SOURCES "${OPENAMK_MAC_ICON}")
endif()

add_executable(OpenAMK ${OPENAMK_GUI_SOURCES})
qt_add_resources(OpenAMK "openamk_guides"
    PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES docs/smart-click-ru.md packaging/openamk.png)

target_link_libraries(OpenAMK PRIVATE
    openamk_core
    Qt6::Widgets
)

if(WIN32)
    set_target_properties(OpenAMK PROPERTIES
        WIN32_EXECUTABLE TRUE
        OUTPUT_NAME "OpenAMK"
    )
    if(OPENAMK_DEPLOY_QT)
        find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "${Qt6_DIR}/../../../bin")
        if(WINDEPLOYQT_EXECUTABLE)
            add_custom_command(TARGET OpenAMK POST_BUILD
                COMMAND "${WINDEPLOYQT_EXECUTABLE}"
                    --no-translations
                    --no-system-d3d-compiler
                    --no-opengl-sw
                    --dir "$<TARGET_FILE_DIR:OpenAMK>"
                    "$<TARGET_FILE:OpenAMK>"
                COMMENT "Deploying Qt6 runtime DLLs via windeployqt..."
            )
        endif()
    endif()
elseif(APPLE)
    set_target_properties(OpenAMK PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/Info.plist.in"
        MACOSX_BUNDLE_BUNDLE_NAME "OpenAMK"
        MACOSX_BUNDLE_GUI_IDENTIFIER "org.openamk.automation"
        MACOSX_BUNDLE_ICON_FILE "openamk.icns"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    )
    if(OPENAMK_BUILD_RUNNER)
        add_custom_command(TARGET OpenAMK POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<TARGET_FILE:OpenAMKRunner>"
                "$<TARGET_BUNDLE_CONTENT_DIR:OpenAMK>/MacOS/OpenAMKRunner"
            COMMENT "Copying OpenAMKRunner into OpenAMK.app/Contents/MacOS..."
        )
        add_dependencies(OpenAMK OpenAMKRunner)
    endif()
elseif(UNIX)
    set_target_properties(OpenAMK PROPERTIES OUTPUT_NAME "open_amk")
endif()

# ============================================================================
# Automated Tests (CTest)
# ============================================================================
if(OPENAMK_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# ============================================================================
# INSTALL & CPACK PACKAGING RULES
# ============================================================================
include(GNUInstallDirs)

install(TARGETS OpenAMK
    BUNDLE  DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

if(OPENAMK_BUILD_RUNNER)
    if(APPLE)
        install(TARGETS OpenAMKRunner RUNTIME DESTINATION "OpenAMK.app/Contents/MacOS")
    else()
        install(TARGETS OpenAMKRunner RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    endif()
endif()

if(MSVC)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION "${CMAKE_INSTALL_BINDIR}")
    include(InstallRequiredSystemLibraries)
endif()
if(WIN32 OR APPLE)
    qt_generate_deploy_app_script(TARGET OpenAMK OUTPUT_SCRIPT deployment_script NO_UNSUPPORTED_PLATFORM_ERROR)
    install(SCRIPT ${deployment_script})
endif()

install(FILES README.md README.ru.md README.de.md README.fr.md README.es.md README.it.md README.hi.md README.ja.md README.zh.md LICENSE DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/openamk" OPTIONAL)
install(DIRECTORY examples/
    DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/openamk/examples"
)
install(FILES docs/smart-click-ru.md docs/parity-ru.md docs/clean-room-spec.md
    DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/openamk/docs")

if(UNIX AND NOT APPLE)
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/packaging/openamk.desktop.in"
        "${CMAKE_CURRENT_BINARY_DIR}/openamk.desktop"
        @ONLY
    )
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/openamk.desktop"
        DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/applications"
    )
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/packaging/openamk.png"
        DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/512x512/apps"
        RENAME "openamk.png"
    )
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/packaging/org.openamk.automation.xml"
        DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/mime/packages"
    )
endif()

set(CPACK_PACKAGE_NAME "OpenAMK")
set(CPACK_PACKAGE_VENDOR "OpenAMK Project")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Cross-Platform Mouse and Keyboard Automation Suite")
set(CPACK_RESOURCE_FILE_README "${CMAKE_CURRENT_SOURCE_DIR}/README.md")

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(CPACK_GENERATOR "DEB;TGZ")
    set(CPACK_DEBIAN_PACKAGE_MAINTAINER "OpenAMK Maintainers")
    set(CPACK_DEBIAN_PACKAGE_DEPENDS "libqt6widgets6, libqt6sql6, libqt6sql6-sqlite, libqt6xml6, qt6-qpa-plugins, libx11-6, libxtst6, libxcb1")
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
        set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "arm64")
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^e2k")
        set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "e2k")
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64)$")
        set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "amd64")
    endif()
elseif(UNIX AND NOT APPLE)
    set(CPACK_GENERATOR "TGZ")
elseif(APPLE)
    set(CPACK_GENERATOR "DragNDrop")
elseif(WIN32)
    set(CPACK_GENERATOR "ZIP")
endif()

include(CPack)
