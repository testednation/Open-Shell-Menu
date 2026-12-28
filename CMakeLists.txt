cmake_minimum_required(VERSION 3.16)
project(UltraShell VERSION 6.2.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ULTRASHELL_BUILD_TESTS "Build automated unit and benchmark tests" ON)
option(ULTRASHELL_WINXP_SUBSYSTEM "Target Windows XP SP3 (subsystem 5.01) for 32-bit x86 builds" OFF)

# Zero external dependencies: static runtime linkage for standalone Windows executables
if(MINGW)
    add_compile_options(-Wall -Wextra -Wno-unused-parameter)
    set(ULTRASHELL_STATIC_LINK_FLAGS -static -static-libgcc -static-libstdc++)
    if(ULTRASHELL_WINXP_SUBSYSTEM)
        add_compile_definitions(_WIN32_WINNT=0x0501 WINVER=0x0501 _WIN32_IE=0x0600)
        set(ULTRASHELL_XP_CONSOLE_SUBSYS -Wl,--subsystem,console:5.01)
        set(ULTRASHELL_XP_GUI_SUBSYS     -Wl,--subsystem,windows:5.01)
        set(ULTRASHELL_XP_DLL_SUBSYS     -Wl,--subsystem,windows:5.01)
    endif()
elseif(MSVC)
    add_compile_options(/W4 /utf-8 /D_CRT_SECURE_NO_WARNINGS /DNOMINMAX)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
    add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()

# --- Core zero-dependency library (cross-platform C17/C++20) ---
add_library(ultrashell_core STATIC
    src/mft/mft_parser.c
    src/mft/mft_index.cpp
    src/mft/search_query.cpp
    src/mft/ipc_protocol.cpp
    src/core/settings.cpp
    src/core/skin.cpp
    src/core/menu_model.cpp
    src/core/plugin_host.cpp
    src/core/rss_feed.cpp
    src/core/virtual_desktops.cpp
    src/core/dashboard.cpp
    src/core/process_killer.cpp
    src/core/powertoys.cpp
    src/core/lnk_resolver.cpp
    src/core/mft_superpowers.cpp
    src/core/rescue_suite.cpp
    src/core/config_pack.cpp
    src/core/power_engine.cpp
    src/core/startmenux.cpp
)
target_include_directories(ultrashell_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
if(WIN32)
    target_link_libraries(ultrashell_core PUBLIC kernel32 shell32 advapi32 user32)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(ultrashell_core PUBLIC Threads::Threads)
endif()

# --- Cross-platform NTFS $MFT CLI search tool (Everything/UltraSearch CLI) ---
add_executable(UltraShellSearch
    src/cli/openshell_search_cli.cpp
)
target_link_libraries(UltraShellSearch PRIVATE ultrashell_core)
if(MINGW)
    target_link_options(UltraShellSearch PRIVATE ${ULTRASHELL_STATIC_LINK_FLAGS} ${ULTRASHELL_XP_CONSOLE_SUBSYS})
endif()

# --- Windows Desktop Binaries (Start Menu, MFT Service, Hook DLL, Taskbar Plugins) ---
if(WIN32)
    # UltraShellHook.dll — Pure Win32 Taskbar, Win-key & Classic Explorer Hook
    add_library(UltraShellHook SHARED
        src/hook/openshell_hook_win32.cpp
    )
    target_include_directories(UltraShellHook PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(UltraShellHook PRIVATE user32 kernel32)
    set_target_properties(UltraShellHook PROPERTIES PREFIX "")
    if(MINGW)
        target_link_options(UltraShellHook PRIVATE ${ULTRASHELL_STATIC_LINK_FLAGS} ${ULTRASHELL_XP_DLL_SUBSYS})
    endif()

    # UltraShellMftSvc.exe — LocalSystem NTFS $MFT & USN Journal Search Daemon
    add_executable(UltraShellMftSvc
        src/service/mft_service_win32.cpp
    )
    target_link_libraries(UltraShellMftSvc PRIVATE ultrashell_core advapi32 kernel32)
    if(MINGW)
        target_link_options(UltraShellMftSvc PRIVATE ${ULTRASHELL_STATIC_LINK_FLAGS} ${ULTRASHELL_XP_CONSOLE_SUBSYS})
    endif()

    # UltraShellMenu.exe — Native Win32 Omni Launcher, Storage Radar, Rescue Suite, PowerToys, Independent Shell & Start Menu
    add_executable(UltraShellMenu WIN32
        src/menu/openshell_menu_win32.cpp
        src/menu/dashboard_win32.cpp
        src/menu/shell_win32.cpp
        src/menu/powertoys_win32.cpp
        src/menu/omni_win32.cpp
        src/menu/icon_cache_win32.cpp
        src/menu/power_win32.cpp
    )
    target_link_libraries(UltraShellMenu PRIVATE
        ultrashell_core
        UltraShellHook
        user32 gdi32 shell32 comctl32 advapi32
    )
    if(MINGW)
        target_link_options(UltraShellMenu PRIVATE ${ULTRASHELL_STATIC_LINK_FLAGS} -municode ${ULTRASHELL_XP_GUI_SUBSYS})
    endif()

    # Built-in Zero-Dependency C17 Taskbar Plugin DLLs (placed in Plugins/ directory)
    foreach(PLUGIN_SPEC
        "UltraShellPlugin_SysMon:src/plugins/sysmon_plugin.c"
        "UltraShellPlugin_QuickSearch:src/plugins/quicksearch_plugin.c"
        "UltraShellPlugin_Desktops:src/plugins/desktops_plugin.c"
        "UltraShellPlugin_RssTicker:src/plugins/rss_ticker_plugin.c"
        "UltraShellPlugin_Dashboard:src/plugins/dashboard_plugin.c"
    )
        string(REPLACE ":" ";" PLUGIN_PARTS "${PLUGIN_SPEC}")
        list(GET PLUGIN_PARTS 0 PLUGIN_NAME)
        list(GET PLUGIN_PARTS 1 PLUGIN_SRC)
        add_library(${PLUGIN_NAME} SHARED ${PLUGIN_SRC})
        target_include_directories(${PLUGIN_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
        target_link_libraries(${PLUGIN_NAME} PRIVATE user32 gdi32 kernel32)
        set_target_properties(${PLUGIN_NAME} PROPERTIES
            PREFIX ""
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/Plugins"
        )
        if(MINGW)
            target_link_options(${PLUGIN_NAME} PRIVATE ${ULTRASHELL_STATIC_LINK_FLAGS} ${ULTRASHELL_XP_DLL_SUBSYS})
        endif()
    endforeach()
endif()

# --- Automated Unit & Benchmark Test Suite ---
if(ULTRASHELL_BUILD_TESTS)
    enable_testing()
    add_executable(ultrashell_tests
        tests/openshell_tests.cpp
    )
    target_link_libraries(ultrashell_tests PRIVATE ultrashell_core)
    target_compile_definitions(ultrashell_tests PRIVATE
        OPENSHELL_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    if(MINGW)
        target_link_options(ultrashell_tests PRIVATE ${ULTRASHELL_STATIC_LINK_FLAGS} ${ULTRASHELL_XP_CONSOLE_SUBSYS})
    endif()
    add_test(NAME ultrashell_tests COMMAND ultrashell_tests)
endif()
