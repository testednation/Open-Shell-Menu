#!/usr/bin/env bash
# Open-Shell Zero-Dependency Cross-Compiler & PE Import Audit Script
# Builds standalone Win64 (x86_64) and Win32 (i686) binaries with MinGW-w64
# (win32 threading model -> zero libwinpthread, zero libgcc, zero libstdc++, zero ATL)
# and verifies every PE import table contains ONLY stock Windows system DLLs.
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ALLOWED_DLLS="kernel32.dll|user32.dll|gdi32.dll|advapi32.dll|shell32.dll|comctl32.dll|ole32.dll|msvcrt.dll|shlwapi.dll|openshellhook.dll"

audit_pe_imports() {
    local objdump_bin="$1"
    local file="$2"
    local dlls
    dlls=$("$objdump_bin" -p "$file" | awk '/DLL Name:/ {print tolower($3)}')
    echo "  [PE Audit] $(basename "$file") imports: $(echo "$dlls" | tr '\n' ' ')"
    while IFS= read -r dll; do
        [[ -z "$dll" ]] && continue
        if ! [[ "$dll" =~ ^($ALLOWED_DLLS)$ ]]; then
            echo "  [ERROR] Disallowed external DLL dependency in $(basename "$file"): $dll" >&2
            return 1
        fi
    done <<< "$dlls"
}

build_arch() {
    local arch="$1"
    local cc="$2"
    local cxx="$3"
    local objdump="$4"
    local bdir="$ROOT_DIR/build-$arch"

    echo "=== Building $arch ($cxx) ==="
    cmake -S "$ROOT_DIR" -B "$bdir" -G Ninja \
        -DCMAKE_SYSTEM_NAME=Windows \
        -DCMAKE_C_COMPILER="$cc" \
        -DCMAKE_CXX_COMPILER="$cxx" \
        -DCMAKE_BUILD_TYPE=Release \
        -DOPENSHELL_BUILD_TESTS=ON
    cmake --build "$bdir"

    for bin in "$bdir/OpenShellMenu.exe" "$bdir/OpenShellMftSvc.exe" "$bdir/OpenShellSearch.exe" "$bdir/OpenShellHook.dll"; do
        audit_pe_imports "$objdump" "$bin"
    done
}

build_arch "win64" "x86_64-w64-mingw32-gcc-win32" "x86_64-w64-mingw32-g++-win32" "x86_64-w64-mingw32-objdump"
build_arch "win32" "i686-w64-mingw32-gcc-win32"   "i686-w64-mingw32-g++-win32"   "i686-w64-mingw32-objdump"

echo "=== ALL WIN64 & WIN32 BUILDS PASSED ZERO-DEPENDENCY PE AUDIT ==="
