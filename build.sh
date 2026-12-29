#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds and tests WarcraftXL64.dll with clang for mingw-w64, from Linux or from Git for Windows bash; ./build.sh --help.
set -euo pipefail

usage() {
    cat <<'TEXT'
./build.sh [--sdk <dir>] [--config Release|Debug] [--clean] [--test]

  --sdk        wxl-sdk working copy; default ../wxl-sdk or ../sdk when present, else the installed package
  --test       runs ctest; the tests are Windows programs, run under wine from Linux and directly on Windows

Toolchain: $CMAKE_TOOLCHAIN_FILE when set, otherwise the SDK's cmake/toolchain/mingw-x86_64.cmake (clang mingw-w64),
from the working copy or the installed package. $LLVM_MINGW_ROOT, when set, names the llvm-mingw folder whose bin is
put first on PATH. On Windows, llvm-mingw and Ninja are also taken from %LOCALAPPDATA%\Programs\llvm-mingw and
%LOCALAPPDATA%\Programs\ninja when they are not named or on PATH.
TEXT
}

# Git for Windows bash: cmake.exe and the compiler read D:/..., not /d/..., and path lists are split on ';'.
windows=0
list_separator=':'
case "$(uname -s)" in MINGW*|MSYS*) windows=1; list_separator=';' ;; esac
native() { if [[ $windows -eq 1 ]]; then cygpath -m "$1"; else printf '%s\n' "$1"; fi; }

root="$(native "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)")"
config="Release"
sdk=""
clean=0
test=0
reconfigure=0

while [[ $# -gt 0 ]]; do
    case "$1" in
        --sdk)     sdk="$(native "$(cd "$2" && pwd)")"; reconfigure=1; shift 2 ;;
        --config)  config="$2"; shift 2 ;;
        --clean)   clean=1; shift ;;
        --test)    test=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) echo "unknown option: $1" >&2; usage >&2; exit 2 ;;
    esac
done

if [[ $windows -eq 1 && -n "${LOCALAPPDATA:-}" ]]; then
    programs="$(cygpath -u "$LOCALAPPDATA")/Programs"
    if [[ -z "${LLVM_MINGW_ROOT:-}" && -d "$programs/llvm-mingw/bin" ]]; then
        LLVM_MINGW_ROOT="$programs/llvm-mingw"
    fi
    if ! command -v ninja >/dev/null 2>&1 && [[ -x "$programs/ninja/ninja.exe" ]]; then
        PATH="$programs/ninja:$PATH"
    fi
fi
if [[ -n "${LLVM_MINGW_ROOT:-}" ]]; then
    [[ -d "$LLVM_MINGW_ROOT/bin" ]] || { echo "LLVM_MINGW_ROOT '$LLVM_MINGW_ROOT' has no bin folder." >&2; exit 1; }
    [[ $windows -eq 1 ]] && LLVM_MINGW_ROOT="$(cygpath -u "$LLVM_MINGW_ROOT")"
    PATH="$LLVM_MINGW_ROOT/bin:$PATH"
fi

build_dir="$root/build"
toolchain_file="mingw-x86_64.cmake"

if [[ -z "$sdk" ]]; then
    for name in wxl-sdk sdk; do
        if [[ -f "$root/../$name/CMakeLists.txt" ]]; then
            sdk="$(native "$(cd "$root/../$name" && pwd)")"
            break
        fi
    done
fi
toolchain="${CMAKE_TOOLCHAIN_FILE:-}"
if [[ -z "$toolchain" ]]; then
    candidates=()
    [[ -n "$sdk" ]] && candidates+=("$sdk/cmake/toolchain/$toolchain_file")
    IFS="$list_separator" read -ra prefixes <<< "${CMAKE_PREFIX_PATH:-}"
    [[ $windows -eq 0 ]] && prefixes+=(/usr/local /usr)
    for prefix in "${prefixes[@]}"; do
        [[ -n "$prefix" ]] && candidates+=("$prefix/lib/cmake/WarcraftXL/toolchain/$toolchain_file")
    done
    for candidate in "${candidates[@]}"; do
        if [[ -f "$candidate" ]]; then toolchain="$candidate"; break; fi
    done
    [[ -n "$toolchain" ]] || { echo "No SDK toolchain found: pass --sdk, set CMAKE_PREFIX_PATH or CMAKE_TOOLCHAIN_FILE." >&2; exit 1; }
fi

if [[ $clean -eq 1 ]]; then
    rm -rf "${build_dir:?}"
fi
if [[ $clean -eq 1 || $reconfigure -eq 1 || ! -f "$build_dir/CMakeCache.txt" ]]; then
    cmake -S "$root" -B "$build_dir" -G Ninja \
        -DCMAKE_BUILD_TYPE="$config" \
        -DCMAKE_TOOLCHAIN_FILE="$toolchain" \
        ${sdk:+-DWXL_SDK_DIR="$sdk"}
fi
cmake --build "$build_dir" --parallel

if [[ $test -eq 1 ]]; then
    # One wine server for every test, instead of one started and stopped per test; it leaves 30 s after the last.
    if command -v wineserver >/dev/null; then
        (wineserver -p30 >/dev/null 2>&1 &)
    fi
    ctest --test-dir "$build_dir" --output-on-failure
fi
