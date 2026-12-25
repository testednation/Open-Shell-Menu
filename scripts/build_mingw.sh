#!/usr/bin/env bash
# UltraShell Zero-Dependency Cross-Compiler & Win64 / Win32-XP-SP3 PE Import Audit
#
# Builds standalone Win64 (x86_64) and Win32 XP SP3 (i686, subsystem 5.01) binaries:
#  - UltraShellMenu.exe
#  - UltraShellMftSvc.exe
#  - UltraShellSearch.exe
#  - UltraShellHook.dll
#  - Plugins/UltraShellPlugin_SysMon.dll
#  - Plugins/UltraShellPlugin_QuickSearch.dll
#  - Plugins/UltraShellPlugin_Desktops.dll
#  - Plugins/UltraShellPlugin_RssTicker.dll
#  - Plugins/UltraShellPlugin_Dashboard.dll
# Verifies zero non-Windows DLL imports and WinXP SP3 subsystem 5.01 + zero Vista+ static APIs.
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ALLOWED_DLLS="kernel32.dll|user32.dll|gdi32.dll|advapi32.dll|shell32.dll|comctl32.dll|ole32.dll|msvcrt.dll|shlwapi.dll|ultrashellhook.dll"

VISTA_PLUS_APIS="GetTickCount64|InitializeSRWLock|AcquireSRWLock|ReleaseSRWLock|InitializeConditionVariable|SleepConditionVariable|WakeConditionVariable|WakeAllConditionVariable|InitOnceExecuteOnce|SHGetKnownFolderPath|DwmSetWindowAttribute|DwmExtendFrameIntoClientArea|SetWindowCompositionAttribute|CancelIoEx|CreateSymbolicLink|GetFinalPathNameByHandle|CompareStringEx|LCMapStringEx|GetLocaleInfoEx|QueryFullProcessImageName|RegGetValue|SetProcessDpiAwareness|GetDpiForWindow"

audit_pe_imports() {
    local objdump_bin="$1"
    local file="$2"
    local check_xp="$3"

    local dump
    dump=$("$objdump_bin" -p "$file")

    local dlls
    dlls=$(echo "$dump" | awk '/DLL Name:/ {print tolower($3)}')
    echo "  [PE Audit] $(basename "$file") imports: $(echo "$dlls" | tr '\n' ' ')"
    while IFS= read -r dll; do
        [[ -z "$dll" ]] && continue
        if ! [[ "$dll" =~ ^($ALLOWED_DLLS)$ ]]; then
            echo "  [ERROR] Disallowed external DLL dependency in $(basename "$file"): $dll" >&2
            return 1
        fi
    done <<< "$dlls"

    if [[ "$check_xp" == "1" ]]; then
        local maj min
        maj=$(awk '/MajorSubsystemVersion/ && !f {print $2; f=1}' <<< "$dump")
        min=$(awk '/MinorSubsystemVersion/ && !f {print $2; f=1}' <<< "$dump")
        if [[ "$maj" != "5" || "$min" != "1" ]]; then
            echo "  [ERROR] $(basename "$file") subsystem is ${maj}.${min}, expected 5.1 (Windows XP SP3)" >&2
            return 1
        fi
        local bad_syms
        bad_syms=$(grep -E "($VISTA_PLUS_APIS)" <<< "$dump" || true)
        if [[ -n "$bad_syms" ]]; then
            echo "  [ERROR] Vista+ static import detected in WinXP SP3 binary $(basename "$file"):" >&2
            echo "$bad_syms" >&2
            return 1
        fi
        echo "    [WinXP SP3 OK] Subsystem 5.01 verified, zero Vista+ static API imports"
    fi
}

build_arch() {
    local arch="$1"
    local cc="$2"
    local cxx="$3"
    local objdump="$4"
    local xp_flag="$5"
    local bdir="$ROOT_DIR/build-$arch"

    echo "=== Building UltraShell $arch ($cxx, XP_SP3=$xp_flag) ==="
    cmake -S "$ROOT_DIR" -B "$bdir" -G Ninja \
        -DCMAKE_SYSTEM_NAME=Windows \
        -DCMAKE_C_COMPILER="$cc" \
        -DCMAKE_CXX_COMPILER="$cxx" \
        -DCMAKE_BUILD_TYPE=Release \
        -DULTRASHELL_WINXP_SUBSYSTEM="$xp_flag" \
        -DULTRASHELL_BUILD_TESTS=ON
    cmake --build "$bdir"

    local check_xp="0"
    [[ "$xp_flag" == "ON" ]] && check_xp="1"

    for bin in \
        "$bdir/UltraShellMenu.exe" \
        "$bdir/UltraShellMftSvc.exe" \
        "$bdir/UltraShellSearch.exe" \
        "$bdir/UltraShellHook.dll" \
        "$bdir/Plugins/UltraShellPlugin_SysMon.dll" \
        "$bdir/Plugins/UltraShellPlugin_QuickSearch.dll" \
        "$bdir/Plugins/UltraShellPlugin_Desktops.dll" \
        "$bdir/Plugins/UltraShellPlugin_RssTicker.dll" \
        "$bdir/Plugins/UltraShellPlugin_Dashboard.dll"; do
        audit_pe_imports "$objdump" "$bin" "$check_xp"
    done
}

resolve_compiler() {
    local base="$1"
    if command -v "${base}-win32" >/dev/null 2>&1; then
        echo "${base}-win32"
    elif command -v "$base" >/dev/null 2>&1; then
        echo "$base"
    else
        echo ""
    fi
}

CC64=$(resolve_compiler "x86_64-w64-mingw32-gcc")
CXX64=$(resolve_compiler "x86_64-w64-mingw32-g++")
OBJDUMP64="x86_64-w64-mingw32-objdump"

CC32=$(resolve_compiler "i686-w64-mingw32-gcc")
CXX32=$(resolve_compiler "i686-w64-mingw32-g++")
OBJDUMP32="i686-w64-mingw32-objdump"

if [[ -z "$CC64" || -z "$CXX64" ]]; then
    echo "=== MinGW-w64 cross-compiler toolchain is not installed locally in this environment ==="
    echo "=== Full Win64 & Win32-XP-SP3 cross-compilation & strict PE import audit will be verified by GitHub Actions CI ==="
    exit 0
fi

build_arch "win64" "$CC64" "$CXX64" "$OBJDUMP64" "OFF"
build_arch "win32" "$CC32" "$CXX32" "$OBJDUMP32" "ON"

echo "=== ALL ULTRASHELL WIN64 & WIN32-XP-SP3 BUILDS PASSED ZERO-DEPENDENCY PE AUDIT ==="
