#!/usr/bin/env bash
# ---------------------------------------------------------------------------
#  geode_typecheck.sh - compile every mod translation unit against the *real*
#                       Geode SDK headers and GD bindings, on a non-Windows host.
#
#  The mod is built for Win64 by MSVC.  This host cannot link a .geode (it has
#  no MSVC and no MSVC-ABI toolchain, and Geode's CMake has no Linux target),
#  but it *can* still answer the question that matters most during development:
#
#      "does every line of mod source type-check against the actual Geode API?"
#
#  We get that by pointing GCC at the genuine SDK headers, the genuine
#  Codegen-produced GD bindings, and a small Win32 shim.  Any signature drift,
#  renamed method, wrong argument count, or missing include fails here - the
#  same class of error MSVC reports as C2xxx.
#
#  Usage:  tools/geode_typecheck.sh [sdk-root]     (default: $HOME/sdk)
#  Env:    SDKCXX (default g++)   HARNESS_WARNINGS=1 to also run -Wall -Wextra
# ---------------------------------------------------------------------------
set -u

SDK_ROOT="${1:-$HOME/sdk}"
REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CXX="${SDKCXX:-g++}"

if [ ! -d "$SDK_ROOT/geode-include/Geode" ]; then
    echo "error: no Geode headers at $SDK_ROOT/geode-include/Geode" >&2
    echo "       run tools/fetch_geode_headers.sh first, or pass the SDK root" >&2
    exit 2
fi

INCLUDES=(
    -I "$REPO_ROOT/tools/win32-shim"
    -I "$SDK_ROOT/geode-include"
    -I "$SDK_ROOT/geode-include/Geode/cocos"
    -I "$SDK_ROOT/geode-include/Geode/cocos/include"
    -I "$SDK_ROOT/geode-include/Geode/cocos/extensions"
    -I "$SDK_ROOT/gen/bindings"
    -I "$SDK_ROOT/bindings-inline"
    -I "$SDK_ROOT/dep-asp"
    -I "$SDK_ROOT/dep-arc"
    -I "$SDK_ROOT/dep-fmt"
    -I "$SDK_ROOT/dep-json"
    -I "$SDK_ROOT/dep-std23"
    -I "$SDK_ROOT/dep-result"
    -I "$SDK_ROOT/dep-tulip"
    -I "$REPO_ROOT/src"
    -I "$REPO_ROOT"
    -I "$REPO_ROOT/include"
)

# CC_TARGET_OS_WIN32 selects cocos2d's Win32 branch (otherwise cplatform.h
# hard-errors with "Unsupported PlatformID!").  __MINGW32__ makes cocos2d pick
# its portable stdint/CRT path instead of the MSVC-only compat headers.
# GEODE_DEFINE_ALIAS is the __declspec(property) alias macro; MSVC only.
DEFINES=(
    -DCC_TARGET_OS_WIN32
    -D__MINGW32__
    -DFMT_CONSTEVAL=
    -DGEODE_GD_VERSION=22081
    -DGEODE_COMP_GD_VERSION=22081
    "-DGEODE_DEFINE_ALIAS(a,b)="
)

WARN_FLAGS=()
[ "${HARNESS_WARNINGS:-0}" = "1" ] && WARN_FLAGS=(-Wall -Wextra)

total=0
failed=0
declare -a FAILED_TUS=()

mapfile -t TUS < <(printf '%s\n' "$REPO_ROOT"/src/*.cpp "$REPO_ROOT"/src/ui/*.cpp)

for tu in "${TUS[@]}"; do
    total=$((total + 1))
    out=$("$CXX" -std=c++23 -include prelude.h -fsyntax-only \
               "${WARN_FLAGS[@]}" "${INCLUDES[@]}" "${DEFINES[@]}" "$tu" 2>&1)
    n=$(printf '%s\n' "$out" | grep -c 'error:')
    if [ "$n" -gt 0 ]; then
        failed=$((failed + 1))
        FAILED_TUS+=("$(basename "$tu")")
        printf '\n=== FAIL (%d) %s\n' "$n" "$(basename "$tu")"
        printf '%s\n' "$out" | grep 'error:' | head -6
    fi
done

printf '\n----------------------------------------------------------\n'
printf '  %d/%d translation units type-check clean\n' "$((total - failed))" "$total"
if [ "$failed" -gt 0 ]; then
    printf '  failing: %s\n' "${FAILED_TUS[*]}"
    exit 1
fi
printf '  Geode 5.11.2 / GD 2.2081 API surface: OK\n'
printf '%s\n' '----------------------------------------------------------'
exit 0
