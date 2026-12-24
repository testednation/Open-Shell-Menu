cmake_minimum_required(VERSION 3.16)
project(OpenShellZero VERSION 5.0.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(OPENSHELL_BUILD_TESTS "Build automated unit and benchmark tests" ON)
option(OPENSHELL_WINXP_SUBSYSTEM "Target Windows XP SP3 (subsystem 5.01) for 32-bit x86 builds" OFF)

# Zero external dependencies: static runtime linkage for standalone Windows executables
if(MINGW)
    add_compile_options(-Wall -Wextra -Wno-unused-parameter)
    set(OPENSHELL_STATIC_LINK_FLAGS -static -static-libgcc -static-libstdc++)
    if(OPENSHELL_WINXP_SUBSYSTEM)
        add_compile_definitions(_WIN32_WINNT=0x0501 WINVER=0x0501 _WIN32_IE=0x0600)
        set(OPENSHELL_XP_CONSOLE_SUBSYS -Wl,--subsystem,console:5.01)
        set(OPENSHELL_XP_GUI_SUBSYS     -Wl,--subsystem,windows:5.01)
        set(OPENSHELL_XP_DLL_SUBSYS     -Wl,--subsystem,windows:5.01)
    endif()
elseif(MSVC)
    add_compile_options(/W4 /utf-8 /D_CRT_SECURE_NO_WARNINGS)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
    add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()

# --- Core zero-dependency library (cross-platform C17/C++20) ---
add_library(openshell_core STATIC
    src/mft/mft_parser.c
    src/mft/mft_index.cpp
    src/mft/search_query.cpp
    src/mft/ipc_protocol.cpp
    src/core/settings.cpp
    src/core/skin.cpp
    src/core/menu_model.cpp
    src/core/plugin_host.cpp
)
target_include_directories(openshell_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
if(WIN32)
    target_link_libraries(openshell_core PUBLIC kernel32 shell32 advapi32)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(openshell_core PUBLIC Threads::Threads)
endif()

# --- Cross-platform NTFS $MFT CLI search tool (Everything/UltraSearch CLI) ---
add_executable(OpenShellSearch
    src/cli/openshell_search_cli.cpp
)
target_link_libraries(OpenShellSearch PRIVATE openshell_core)
if(MINGW)
    target_link_options(OpenShellSearch PRIVATE ${OPENSHELL_STATIC_LINK_FLAGS} ${OPENSHELL_XP_CONSOLE_SUBSYS})
endif()

# --- Windows Desktop Binaries (Start Menu, MFT Service, Hook DLL, Taskbar Plugins) ---
if(WIN32)
    # OpenShellHook.dll — Pure Win32 Taskbar, Win-key & Classic Explorer Hook
    add_library(OpenShellHook SHARED
        src/hook/openshell_hook_win32.cpp
    )
    target_include_directories(OpenShellHook PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(OpenShellHook PRIVATE user32 kernel32)
    set_target_properties(OpenShellHook PROPERTIES PREFIX "")
    if(MINGW)
        target_link_options(OpenShellHook PRIVATE ${OPENSHELL_STATIC_LINK_FLAGS} ${OPENSHELL_XP_DLL_SUBSYS})
    endif()

    # OpenShellMftSvc.exe — LocalSystem NTFS $MFT & USN Journal Search Daemon
    add_executable(OpenShellMftSvc
        src/service/mft_service_win32.cpp
    )
    target_link_libraries(OpenShellMftSvc PRIVATE openshell_core advapi32 kernel32)
    if(MINGW)
        target_link_options(OpenShellMftSvc PRIVATE ${OPENSHELL_STATIC_LINK_FLAGS} ${OPENSHELL_XP_CONSOLE_SUBSYS})
    endif()

    # OpenShellMenu.exe — Native Win32 Start Menu (Classic/XP/Win7/Win11), Plugin Dock & Settings
    add_executable(OpenShellMenu WIN32
        src/menu/openshell_menu_win32.cpp
    )
    target_link_libraries(OpenShellMenu PRIVATE
        openshell_core
        OpenShellHook
        user32 gdi32 shell32 comctl32 advapi32
    )
    if(MINGW)
        target_link_options(OpenShellMenu PRIVATE ${OPENSHELL_STATIC_LINK_FLAGS} -municode ${OPENSHELL_XP_GUI_SUBSYS})
    endif()

    # Built-in Zero-Dependency C17 Taskbar Plugin DLLs (placed in Plugins/ directory)
    add_library(OpenShellPlugin_SysMon SHARED
        src/plugins/sysmon_plugin.c
    )
    target_include_directories(OpenShellPlugin_SysMon PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(OpenShellPlugin_SysMon PRIVATE user32 gdi32 kernel32)
    set_target_properties(OpenShellPlugin_SysMon PROPERTIES
        PREFIX ""
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/Plugins"
    )
    if(MINGW)
        target_link_options(OpenShellPlugin_SysMon PRIVATE ${OPENSHELL_STATIC_LINK_FLAGS} ${OPENSHELL_XP_DLL_SUBSYS})
    endif()

    add_library(OpenShellPlugin_QuickSearch SHARED
        src/plugins/quicksearch_plugin.c
    )
    target_include_directories(OpenShellPlugin_QuickSearch PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(OpenShellPlugin_QuickSearch PRIVATE user32 gdi32 kernel32)
    set_target_properties(OpenShellPlugin_QuickSearch PROPERTIES
        PREFIX ""
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/Plugins"
    )
    if(MINGW)
        target_link_options(OpenShellPlugin_QuickSearch PRIVATE ${OPENSHELL_STATIC_LINK_FLAGS} ${OPENSHELL_XP_DLL_SUBSYS})
    endif()
endif()

# --- Automated Unit & Benchmark Test Suite ---
if(OPENSHELL_BUILD_TESTS)
    enable_testing()
    add_executable(openshell_tests
        tests/openshell_tests.cpp
    )
    target_link_libraries(openshell_tests PRIVATE openshell_core)
    target_compile_definitions(openshell_tests PRIVATE
        OPENSHELL_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    if(MINGW)
        target_link_options(openshell_tests PRIVATE ${OPENSHELL_STATIC_LINK_FLAGS} ${OPENSHELL_XP_CONSOLE_SUBSYS})
    endif()
    add_test(NAME openshell_tests COMMAND openshell_tests)
endif()
