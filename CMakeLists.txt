cmake_minimum_required(VERSION 3.16)
project(OpenShellZero VERSION 5.0.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(OPENSHELL_BUILD_TESTS "Build automated unit and benchmark tests" ON)

# Zero external dependencies: static runtime linkage for standalone Windows executables
if(MINGW)
    add_compile_options(-Wall -Wextra -Wno-unused-parameter)
    set(OPENSHELL_STATIC_LINK_FLAGS -static -static-libgcc -static-libstdc++)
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
    target_link_options(OpenShellSearch PRIVATE ${OPENSHELL_STATIC_LINK_FLAGS})
endif()

# --- Windows Desktop Binaries (Start Menu, MFT Service, Taskbar/Explorer Hook DLL) ---
if(WIN32)
    # OpenShellHook.dll — Pure Win32 Taskbar, Win-key & Classic Explorer Hook
    add_library(OpenShellHook SHARED
        src/hook/openshell_hook_win32.cpp
    )
    target_include_directories(OpenShellHook PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(OpenShellHook PRIVATE user32 kernel32)
    set_target_properties(OpenShellHook PROPERTIES PREFIX "")
    if(MINGW)
        target_link_options(OpenShellHook PRIVATE ${OPENSHELL_STATIC_LINK_FLAGS})
    endif()

    # OpenShellMftSvc.exe — LocalSystem NTFS $MFT & USN Journal Search Daemon
    add_executable(OpenShellMftSvc
        src/service/mft_service_win32.cpp
    )
    target_link_libraries(OpenShellMftSvc PRIVATE openshell_core advapi32 kernel32)
    if(MINGW)
        target_link_options(OpenShellMftSvc PRIVATE ${OPENSHELL_STATIC_LINK_FLAGS})
    endif()

    # OpenShellMenu.exe — Native Win32 Start Menu UI, Start Button & Settings Host
    add_executable(OpenShellMenu WIN32
        src/menu/openshell_menu_win32.cpp
    )
    target_link_libraries(OpenShellMenu PRIVATE
        openshell_core
        OpenShellHook
        user32 gdi32 shell32 comctl32 advapi32
    )
    if(MINGW)
        target_link_options(OpenShellMenu PRIVATE ${OPENSHELL_STATIC_LINK_FLAGS} -municode)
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
        target_link_options(openshell_tests PRIVATE ${OPENSHELL_STATIC_LINK_FLAGS})
    endif()
    add_test(NAME openshell_tests COMMAND openshell_tests)
endif()
