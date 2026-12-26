cmake_minimum_required(VERSION 3.24)
project(OpenOfficeNative VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
if(MSVC)
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
endif()

set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets PrintSupport CorePrivate)

option(OPEN_OFFICE_WITH_ONLYOFFICE "Build the real ONLYOFFICE native adapter" OFF)
set(ONLYOFFICE_SOURCE_ROOT "${CMAKE_SOURCE_DIR}/upstream/DesktopEditors" CACHE PATH "Pinned upstream source")
set(ONLYOFFICE_RUNTIME_ROOT "${CMAKE_SOURCE_DIR}/dependencies/onlyoffice-v10.0.0/runtime" CACHE PATH "Verified official native runtime")
set(ONLYOFFICE_NATIVE_IMPORT_DIR "${CMAKE_SOURCE_DIR}/build/native-qt-wrapper-imports" CACHE PATH "Import libraries generated from verified DLL exports")
set(ONLYOFFICE_CORE_IMPORT_LIBRARY "" CACHE FILEPATH "Explicit locally built ascdocumentscore import library; empty preserves the existing import layout")
set(ONLYOFFICE_QT_WRAPPER_BUILD "${CMAKE_SOURCE_DIR}/build/native-onlyoffice-qt6" CACHE PATH "Locally built Qt6 wrapper directory")

set(office_adapter_source app/engine/onlyoffice_engine_adapter.cpp)
if(OPEN_OFFICE_WITH_ONLYOFFICE)
    if(NOT WIN32 OR NOT MSVC)
        message(FATAL_ERROR "The native ONLYOFFICE build requires Windows x64 MSVC.")
    endif()
    if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "The verified native runtime requires x64.")
    endif()
    set(_asc_import "${ONLYOFFICE_NATIVE_IMPORT_DIR}/ascdocumentscore/ascdocumentscore.lib")
    if(ONLYOFFICE_CORE_IMPORT_LIBRARY)
        set(_asc_import "${ONLYOFFICE_CORE_IMPORT_LIBRARY}")
    endif()
    set(_qt_import "${ONLYOFFICE_QT_WRAPPER_BUILD}/lib/openoffice_qt6_documentscore.lib")
    foreach(_required IN ITEMS "${_asc_import}" "${_qt_import}"
            "${ONLYOFFICE_RUNTIME_ROOT}/ascdocumentscore.dll"
            "${ONLYOFFICE_RUNTIME_ROOT}/editors_helper.exe"
            "${ONLYOFFICE_RUNTIME_ROOT}/converter/x2t.exe"
            "${ONLYOFFICE_QT_WRAPPER_BUILD}/bin/openoffice_qt6_documentscore.dll"
            "${ONLYOFFICE_QT_WRAPPER_BUILD}/bin/openoffice_qt6_videoplayer.dll")
        if(NOT EXISTS "${_required}")
            message(FATAL_ERROR "Required real native build input is missing: ${_required}")
        endif()
    endforeach()
    add_library(onlyoffice_core SHARED IMPORTED)
    set_target_properties(onlyoffice_core PROPERTIES
        IMPORTED_IMPLIB "${_asc_import}"
        IMPORTED_LOCATION "${ONLYOFFICE_RUNTIME_ROOT}/ascdocumentscore.dll")
    add_library(onlyoffice_qt6 SHARED IMPORTED)
    set_target_properties(onlyoffice_qt6 PROPERTIES
        IMPORTED_IMPLIB "${_qt_import}"
        IMPORTED_LOCATION "${ONLYOFFICE_QT_WRAPPER_BUILD}/bin/openoffice_qt6_documentscore.dll")
    set(office_adapter_source app/engine/onlyoffice_engine_adapter_lazy.cpp)
endif()

# Shared by every module; Qt Core only (QZipReader needs the private headers of the same Qt SDK).
add_library(office_core STATIC
    app/core/child_processes.h app/core/child_processes.cpp
    app/core/file_io.h app/core/file_io.cpp
    app/core/hardware_limits.h app/core/hardware_limits.cpp
    app/core/xlsx_package.h app/core/xlsx_package.cpp)
target_include_directories(office_core PUBLIC app)
target_include_directories(office_core PRIVATE $<TARGET_PROPERTY:Qt6::CorePrivate,INTERFACE_INCLUDE_DIRECTORIES>)
target_link_libraries(office_core PUBLIC Qt6::Core)

add_library(office_engine STATIC
    app/engine/office_engine.h
    app/engine/office_engine.cpp
    app/engine/onlyoffice_engine_adapter.h
    ${office_adapter_source})
target_include_directories(office_engine PUBLIC app)
# PrintSupport: the editor prints through a QPrinter the window sets up (printRequested).
target_link_libraries(office_engine PUBLIC office_core Qt6::Widgets Qt6::PrintSupport)
# The program and the editor plugin check that they were built from the same interface (AR-08).
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS app/engine/office_engine.h app/engine/native_backend.h)
file(SHA256 "${CMAKE_SOURCE_DIR}/app/engine/office_engine.h" _engine_header)
file(SHA256 "${CMAKE_SOURCE_DIR}/app/engine/native_backend.h" _backend_header)
string(SHA256 _engine_interface "${_engine_header}${_backend_header}")
string(SUBSTRING "${_engine_interface}" 0 16 _engine_interface)
target_compile_definitions(office_engine PUBLIC OPEN_OFFICE_ENGINE_INTERFACE="${_engine_interface}")
# 创作手感 of the text editor: run inside the editor page (setWritingFeel).
qt_add_resources(office_engine "writing_feel" PREFIX "/" BASE "app/engine" FILES app/engine/writing_feel.js app/engine/ribbon_launchers.js)
if(OPEN_OFFICE_WITH_ONLYOFFICE)
    add_library(openoffice_pdf_tools SHARED app/toolbox/pdf_native.cpp)
    target_compile_definitions(openoffice_pdf_tools PRIVATE WIN32 WIN64 NOMINMAX)
    target_include_directories(openoffice_pdf_tools PRIVATE "${ONLYOFFICE_SOURCE_ROOT}/core")
    target_link_directories(openoffice_pdf_tools PRIVATE "${ONLYOFFICE_SOURCE_ROOT}/core/build/lib/win_64")
    target_link_libraries(openoffice_pdf_tools PRIVATE PdfFile graphics kernel)
    add_library(openoffice_native_engine SHARED app/engine/onlyoffice_engine_adapter_native.cpp)
    target_compile_definitions(office_engine PUBLIC OPEN_OFFICE_WITH_ONLYOFFICE=1)
    target_compile_definitions(openoffice_native_engine PRIVATE WIN32 WIN64 NOMINMAX)
    target_include_directories(openoffice_native_engine PRIVATE
        "${ONLYOFFICE_SOURCE_ROOT}/core/Common"
        "${ONLYOFFICE_SOURCE_ROOT}/desktop-sdk/ChromiumBasedEditors/lib/include"
        "${ONLYOFFICE_SOURCE_ROOT}/desktop-sdk/ChromiumBasedEditors/lib/qt_wrapper/include")
    target_link_libraries(openoffice_native_engine PRIVATE office_engine onlyoffice_core onlyoffice_qt6)
endif()

find_package(Qt6 REQUIRED COMPONENTS Network)
add_library(office_assistant STATIC app/assistant/chinese_guard.cpp
    app/assistant/system_fonts.h app/assistant/system_fonts.cpp
    app/assistant/assistant_commands.h app/assistant/assistant_commands.cpp
    app/assistant/ollama_client.h app/assistant/ollama_client.cpp
    app/assistant/assistant_coordinator.h app/assistant/assistant_coordinator.cpp
    app/assistant/local_assistant.h app/assistant/local_assistant.cpp
    app/assistant/markdown_html.h app/assistant/markdown_html.cpp
    app/assistant/assistant_tasks.h app/assistant/assistant_tasks.cpp
    app/assistant/task_helpers.h app/assistant/task_helpers.cpp app/assistant/draft_tasks.cpp
    app/assistant/word_tasks.cpp app/assistant/table_tasks.cpp app/assistant/sheet_tasks.cpp app/assistant/slide_tasks.cpp
    app/assistant/chat_client.h app/assistant/engine_client.h app/assistant/engine_client.cpp
    app/assistant/local_engine.h app/assistant/local_engine.cpp
    app/assistant/model_catalog.h app/assistant/model_catalog.cpp
    app/assistant/model_downloader.h app/assistant/model_downloader.cpp
    app/assistant/conversation_store.h app/assistant/conversation_store.cpp
    app/assistant/cloud_models.h app/assistant/cloud_models.cpp
    app/assistant/document_style.h app/assistant/document_style.cpp
    app/assistant/style_profile.h app/assistant/style_profile.cpp)
# The style packs drafts are laid out with (a JSON file, so packs can be read, checked and shared).
qt_add_resources(office_assistant "style_packs" PREFIX "/" BASE "app/assistant" FILES app/assistant/style_packs.json)
target_include_directories(office_assistant PUBLIC app)
target_link_libraries(office_assistant PUBLIC office_core Qt6::Core Qt6::Network)
if(WIN32)
    target_link_libraries(office_assistant PRIVATE dxgi dwrite crypt32) # crypt32: API keys kept with DPAPI
endif()

# What the editor page runs for each command. No SDK needed, so it is tested without an editor.
add_library(office_editor_commands STATIC
    app/engine/editor_command_contract.h
    app/engine/editor_commands.h app/engine/editor_commands.cpp)
target_link_libraries(office_editor_commands PUBLIC office_engine office_assistant)
file(GLOB_RECURSE editor_scripts CONFIGURE_DEPENDS RELATIVE "${CMAKE_SOURCE_DIR}" app/engine/scripts/*.js)
qt_add_resources(office_editor_commands "editor_scripts" PREFIX "/editor-scripts" BASE "app/engine/scripts" FILES ${editor_scripts})
if(OPEN_OFFICE_WITH_ONLYOFFICE)
    target_link_libraries(openoffice_native_engine PRIVATE office_editor_commands)
endif()

# QZipReader is exported by QtCore. Use the headers of the same Qt SDK.
add_library(office_cli_core STATIC app/cli/cli.cpp app/cli/ooxml_reader.cpp
    app/cli/x2t_converter.cpp app/cli/mcp_client.cpp)
target_include_directories(office_cli_core PRIVATE $<TARGET_PROPERTY:Qt6::CorePrivate,INTERFACE_INCLUDE_DIRECTORIES>)
target_link_libraries(office_cli_core PUBLIC office_assistant Qt6::Core Qt6::Network)
add_executable(openoffice-cli app/cli/cli_main.cpp)
target_link_libraries(openoffice-cli PRIVATE office_cli_core)

add_library(office_ui STATIC app/ui/single_instance.h app/ui/single_instance.cpp app/ui/main_window.h app/ui/main_window.cpp
    app/ui/main_window_helpers.h app/ui/main_window_helpers.cpp app/ui/main_window_assistant.cpp
    app/ui/main_window_drafts.cpp app/ui/main_window_plans.cpp app/ui/main_window_conversations.cpp
    app/ui/main_window_requests.cpp app/ui/main_window_toolbox.cpp
    app/ui/brand_icon.h app/ui/brand_icon.cpp
    app/ui/spring_physics.h app/ui/spring_physics.cpp
    app/ui/assistant_art.h app/ui/assistant_art.cpp app/ui/assistant_ball.h app/ui/assistant_ball.cpp
    app/ui/ai_settings_dialog.h app/ui/ai_settings_dialog.cpp
    app/ui/style_profile_dialog.h app/ui/style_profile_dialog.cpp
    app/ui/relocation.h app/ui/relocation.cpp
    app/ui/theme_tokens.h app/ui/theme_tokens.cpp app/ui/home_widgets.h app/ui/home_widgets.cpp
    app/ui/mcp_server.h app/ui/mcp_server.cpp)
qt_add_resources(office_ui "brand_assets" PREFIX "/brand" BASE "app/resources" FILES
    app/resources/openoffice-brand-32.png
    app/resources/openoffice-brand-64.png
    app/resources/openoffice-brand-128.png
    app/resources/openoffice-brand-256.png)
target_include_directories(office_ui PUBLIC app)
target_sources(office_ui PRIVATE app/toolbox/dialogs.cpp app/toolbox/tools.cpp app/toolbox/documents.cpp app/toolbox/templates.cpp)
target_include_directories(office_ui PRIVATE $<TARGET_PROPERTY:Qt6::CorePrivate,INTERFACE_INCLUDE_DIRECTORIES>)
target_link_libraries(office_ui PUBLIC office_cli_core office_engine office_assistant Qt6::Widgets)
if(WIN32)
    target_link_libraries(office_ui PRIVATE dwmapi) # the top bar in the title bar: the frame follows the theme
endif()

add_executable(OpenOffice WIN32 app/main.cpp app/resources/openoffice.rc)
target_link_libraries(OpenOffice PRIVATE office_ui)
if(OPEN_OFFICE_WITH_ONLYOFFICE)
    add_dependencies(OpenOffice openoffice_native_engine openoffice_pdf_tools)
    # The host print dialog uses functions only. Native data imports live in the plugin.
    target_link_libraries(OpenOffice PRIVATE delayimp)
    target_link_options(OpenOffice PRIVATE /DELAYLOAD:Qt6PrintSupport.dll)
endif()
target_compile_definitions(OpenOffice PRIVATE OPEN_OFFICE_VERSION="${PROJECT_VERSION}")

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_executable(engine_contract_test tests/native/engine_contract_test.cpp)
    target_include_directories(engine_contract_test PRIVATE $<TARGET_PROPERTY:Qt6::CorePrivate,INTERFACE_INCLUDE_DIRECTORIES>)
    target_link_libraries(engine_contract_test PRIVATE office_editor_commands Qt6::Test)
    target_compile_definitions(engine_contract_test PRIVATE PROJECT_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    add_test(NAME engine_contract COMMAND engine_contract_test -o engine-contract-results.txt,txt)
    add_executable(native_ui_test tests/native/native_ui_test.cpp)
    target_sources(native_ui_test PRIVATE tests/native/toolbox_checks.cpp)
    target_include_directories(native_ui_test PRIVATE $<TARGET_PROPERTY:Qt6::CorePrivate,INTERFACE_INCLUDE_DIRECTORIES>)
    target_link_libraries(native_ui_test PRIVATE office_ui Qt6::Test)
    target_compile_definitions(native_ui_test PRIVATE TOOLBOX_ROOT="${ONLYOFFICE_RUNTIME_ROOT}" PROJECT_SOURCE_DIR="${CMAKE_SOURCE_DIR}" PROJECT_FIXTURES_DIR="${CMAKE_SOURCE_DIR}/fixtures/generated")
    add_test(NAME native_ui COMMAND native_ui_test -o native-ui-results.txt,txt)
    add_executable(assistant_test tests/native/assistant_test.cpp)
    target_link_libraries(assistant_test PRIVATE office_assistant Qt6::Test)
    add_test(NAME assistant COMMAND assistant_test -o assistant-results.txt,txt)
    # Manual end-to-end check of the built-in AI with a real engine and model; not run by CTest.
    add_executable(local_ai_smoke tests/manual/local_ai_smoke.cpp)
    target_link_libraries(local_ai_smoke PRIVATE office_assistant)
    add_executable(cli_test tests/native/cli_test.cpp)
    target_link_libraries(cli_test PRIVATE office_cli_core Qt6::Test)
    target_compile_definitions(cli_test PRIVATE FIXTURES="${CMAKE_SOURCE_DIR}/fixtures/generated" RUNTIME="${ONLYOFFICE_RUNTIME_ROOT}")
    add_test(NAME cli_test COMMAND cli_test -o cli-results.txt,txt)
    set_tests_properties(engine_contract native_ui assistant cli_test PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
endif()
