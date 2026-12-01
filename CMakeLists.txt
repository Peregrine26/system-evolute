cmake_minimum_required(VERSION 3.20)

project(CrossDesk VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(CROSSDESK_BUILD_GUI "Build the Qt desktop application" ON)
option(CROSSDESK_BUILD_SCANNER "Build the Windows scanner example" ${WIN32})
set(CROSSDESK_C_UI_SOURCE_DIR "" CACHE PATH "Optional unchanged C UI checkout for compatibility tests")
include(CTest)

if(CROSSDESK_BUILD_GUI)
    find_package(Qt6 6.2 REQUIRED COMPONENTS Widgets)

    add_executable(crossdesk WIN32
        src/app/main.cpp
    )
    target_link_libraries(crossdesk PRIVATE Qt6::Widgets)
endif()

# This target exposes only platform-neutral headers to future core modules.
add_library(crossdesk_window_api INTERFACE)
target_include_directories(crossdesk_window_api INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Core logic (B): filtering, selection validation, two-window layout and the
# workspace state model.
# Pure C++17 on purpose - no Win32, no Qt - so it builds on every platform and
# its tests run without a desktop.
add_library(crossdesk_core STATIC
    src/core/window_filter.cpp
    src/core/window_layout.cpp
    src/core/window_selection.cpp
    src/core/workspace.cpp
)
target_link_libraries(crossdesk_core PUBLIC crossdesk_window_api)

# The core holds Chinese user-facing messages; without /utf-8 MSVC reads them in
# the system code page and mangles the literals.
if(MSVC)
    target_compile_options(crossdesk_core PRIVATE /utf-8)
endif()

if(BUILD_TESTING)
    add_executable(crossdesk_core_tests tests/core_tests.cpp)
    target_link_libraries(crossdesk_core_tests PRIVATE crossdesk_core)
    if(MSVC)
        target_compile_options(crossdesk_core_tests PRIVATE /utf-8)
    endif()
    add_test(NAME core_tests COMMAND crossdesk_core_tests)

    add_executable(crossdesk_workspace_tests tests/workspace_tests.cpp)
    target_link_libraries(crossdesk_workspace_tests PRIVATE crossdesk_core)
    if(MSVC)
        target_compile_options(crossdesk_workspace_tests PRIVATE /utf-8)
    endif()
    add_test(NAME workspace_tests COMMAND crossdesk_workspace_tests)
endif()

if(CROSSDESK_BUILD_SCANNER)
    if(NOT WIN32)
        message(FATAL_ERROR "The scanner example currently requires Windows.")
    endif()

    add_library(crossdesk_window_scanner_lib STATIC
        src/windows_window_scanner.cpp
        src/platform/layout_executor.cpp
    )
    target_link_libraries(crossdesk_window_scanner_lib PUBLIC crossdesk_window_api)

    add_library(crossdesk_win32_backend STATIC
        src/platform/windows/win32_api_adapter.cpp
        src/platform/windows/desktop_services.cpp
    )
    target_link_libraries(crossdesk_win32_backend
        PUBLIC crossdesk_window_api
        PRIVATE user32 dwmapi
    )
    target_compile_definitions(crossdesk_win32_backend PRIVATE
        UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
    )

    add_executable(crossdesk_window_scanner
        src/main.cpp
    )
    if(MINGW)
        # The scanner uses wmain so titles stay Unicode on Windows.
        target_link_options(crossdesk_window_scanner PRIVATE -municode)
    endif()
    add_executable(crossdesk_dwm_demo src/dwm_demo.cpp)
    target_link_libraries(crossdesk_dwm_demo PRIVATE crossdesk_win32_backend user32 gdi32)
    target_compile_definitions(crossdesk_dwm_demo PRIVATE
        UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(crossdesk_window_scanner PRIVATE
        crossdesk_window_scanner_lib
        crossdesk_win32_backend
    )

    if(BUILD_TESTING)
        add_executable(crossdesk_layout_executor_test tests/layout_executor_test.cpp)
        target_link_libraries(crossdesk_layout_executor_test PRIVATE crossdesk_window_scanner_lib)
        add_test(NAME layout_executor_test COMMAND crossdesk_layout_executor_test)

        add_executable(crossdesk_win32_backend_selftest
            tests/win32_backend_selftest.cpp
        )
        target_link_libraries(crossdesk_win32_backend_selftest PRIVATE
            crossdesk_win32_backend
            user32
        )
        add_test(NAME win32_backend_selftest
            COMMAND crossdesk_win32_backend_selftest
        )
        add_executable(crossdesk_desktop_services_selftest tests/desktop_services_selftest.cpp)
        target_link_libraries(crossdesk_desktop_services_selftest PRIVATE crossdesk_win32_backend user32)
        target_compile_definitions(crossdesk_desktop_services_selftest PRIVATE
            UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
        add_test(NAME desktop_services_selftest COMMAND crossdesk_desktop_services_selftest)
        set_tests_properties(win32_backend_selftest desktop_services_selftest PROPERTIES
            LABELS "interactive-desktop")

        # A -> B seam: the real scanner and layout executor driven by a fake
        # adapter, so the whole hand-over runs without a real desktop.
        add_executable(crossdesk_pipeline_tests tests/pipeline_tests.cpp)
        target_link_libraries(crossdesk_pipeline_tests PRIVATE
            crossdesk_core
            crossdesk_window_scanner_lib
        )
        if(MSVC)
            target_compile_options(crossdesk_pipeline_tests PRIVATE /utf-8)
        endif()
        add_test(NAME pipeline_tests COMMAND crossdesk_pipeline_tests)
    endif()
endif()

if(WIN32 AND CROSSDESK_BUILD_GUI AND CROSSDESK_BUILD_SCANNER)
    add_library(crossdesk_qt_platform STATIC src/platform/windows/qt_desktop_bridge.cpp)
    target_link_libraries(crossdesk_qt_platform PUBLIC Qt6::Widgets crossdesk_win32_backend)
    target_compile_definitions(crossdesk_qt_platform PRIVATE
        UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(crossdesk PRIVATE crossdesk_qt_platform)
    add_executable(crossdesk_qt_dwm_demo src/app/qt_dwm_demo.cpp)
    target_link_libraries(crossdesk_qt_dwm_demo PRIVATE crossdesk_qt_platform)
    if(BUILD_TESTING)
        add_executable(crossdesk_qt_preview_region_test tests/qt_preview_region_test.cpp)
        target_link_libraries(crossdesk_qt_preview_region_test PRIVATE crossdesk_qt_platform)
        add_test(NAME qt_preview_region_test COMMAND crossdesk_qt_preview_region_test)
        add_test(NAME qt_preview_region_hidpi_test COMMAND crossdesk_qt_preview_region_test)
        set_tests_properties(qt_preview_region_test PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
        set_tests_properties(qt_preview_region_hidpi_test PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=1.5" TIMEOUT 15)
        add_executable(crossdesk_qt_widget_previews_selftest tests/qt_widget_previews_selftest.cpp)
        target_link_libraries(crossdesk_qt_widget_previews_selftest PRIVATE crossdesk_qt_platform)
        add_test(NAME qt_widget_previews_selftest COMMAND crossdesk_qt_widget_previews_selftest)
        set_tests_properties(qt_widget_previews_selftest PROPERTIES
            LABELS "interactive-desktop" TIMEOUT 15)
        add_executable(crossdesk_qt_bridge_lifecycle_test tests/qt_bridge_lifecycle_test.cpp)
        target_link_libraries(crossdesk_qt_bridge_lifecycle_test PRIVATE crossdesk_qt_platform)
        target_compile_definitions(crossdesk_qt_bridge_lifecycle_test PRIVATE
            UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
        add_test(NAME qt_bridge_lifecycle_test COMMAND crossdesk_qt_bridge_lifecycle_test)
        set_tests_properties(qt_bridge_lifecycle_test PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
        add_test(NAME qt_dwm_smoke COMMAND crossdesk_qt_dwm_demo --smoke)
        set_tests_properties(qt_dwm_smoke PROPERTIES
            LABELS "interactive-desktop" TIMEOUT 15)
        if(CROSSDESK_C_UI_SOURCE_DIR)
            set(crossdesk_c_ui "${CROSSDESK_C_UI_SOURCE_DIR}/src/ui")
            add_library(crossdesk_c_ui_fixture STATIC
                "${crossdesk_c_ui}/main_window.cpp" "${crossdesk_c_ui}/main_window.h"
                "${crossdesk_c_ui}/preview_widgets.cpp" "${crossdesk_c_ui}/preview_widgets.h"
                "${crossdesk_c_ui}/window_cards.cpp" "${crossdesk_c_ui}/window_cards.h"
                "${crossdesk_c_ui}/crossdesk_service.h")
            set_target_properties(crossdesk_c_ui_fixture PROPERTIES AUTOMOC ON)
            target_include_directories(crossdesk_c_ui_fixture PUBLIC "${CROSSDESK_C_UI_SOURCE_DIR}/src")
            target_link_libraries(crossdesk_c_ui_fixture PUBLIC Qt6::Widgets)
            if(MSVC)
                target_compile_options(crossdesk_c_ui_fixture PRIVATE /utf-8)
            endif()
            add_executable(crossdesk_c_ui_bridge_selftest tests/c_ui_bridge_selftest.cpp)
            # Prefer current A headers over the older A copy in C's checkout.
            target_include_directories(crossdesk_c_ui_bridge_selftest BEFORE PRIVATE
                "${CMAKE_CURRENT_SOURCE_DIR}/src")
            target_link_libraries(crossdesk_c_ui_bridge_selftest PRIVATE
                crossdesk_c_ui_fixture crossdesk_qt_platform)
            add_test(NAME c_ui_bridge_mapping_test COMMAND crossdesk_c_ui_bridge_selftest)
            set_tests_properties(c_ui_bridge_mapping_test PROPERTIES
                ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
            add_test(NAME c_ui_bridge_selftest COMMAND crossdesk_c_ui_bridge_selftest --desktop)
            set_tests_properties(c_ui_bridge_selftest PROPERTIES
                LABELS "interactive-desktop" TIMEOUT 15)
        endif()
    endif()
endif()
