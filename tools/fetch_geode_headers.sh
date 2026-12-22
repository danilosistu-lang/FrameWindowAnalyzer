#!/usr/bin/env bash
# ---------------------------------------------------------------------------
#  fetch_geode_headers.sh - rebuild the type-check SDK root from scratch.
#
#  Downloads Geode 5.11.2, the GD 2.2081 .bro bindings, runs Geode's own
#  Codegen, and lays out everything tools/geode_typecheck.sh expects under
#  ~/sdk (or $1).  Needs: curl, tar, cmake, a C++20 compiler, ~250 MB of disk
#  and a few minutes (Codegen compiles its own dependency tree via CPM).
#
#  Usage:  tools/fetch_geode_headers.sh [dest]
# ---------------------------------------------------------------------------
set -euo pipefail

DEST="${1:-$HOME/sdk}"
GEODE_VER="5.11.2"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

say() { printf '\n==> %s\n' "$*"; }
mkdir -p "$DEST"

say "Geode $GEODE_VER source"
curl -sSL "https://github.com/geode-sdk/geode/archive/refs/tags/v${GEODE_VER}.tar.gz" \
     | tar xz -C "$WORK"
GEODE_SRC="$WORK/geode-${GEODE_VER}"

say "GD 2.2081 bindings"
curl -sSL "https://github.com/geode-sdk/bindings/archive/refs/heads/main.tar.gz" \
     | tar xz -C "$WORK"
BIND_SRC="$WORK/bindings-main"

say "building Geode's Codegen"
cmake -S "$BIND_SRC/codegen" -B "$WORK/cgbuild" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$WORK/cgbuild" -j"$(nproc 2>/dev/null || echo 2)" >/dev/null

say "generating GD bindings (Win64)"
mkdir -p "$DEST/gen/bindings"
"$WORK/cgbuild/Codegen" Win64 "$BIND_SRC/bindings/2.2081" "$DEST/gen/bindings"
# Codegen emits the binding classes only; these three ship as plain headers.
cp -r "$BIND_SRC"/bindings/include/Geode/* "$DEST/gen/bindings/Geode/"

say "Geode public headers"
rm -rf "$DEST/geode-include"
cp -r "$GEODE_SRC/loader/include" "$DEST/geode-include"

# Geode's own headers use two MSVC-only constructs that GCC cannot parse.  Both
# patches below are mechanical and change nothing about the API the mod sees;
# they only let a non-MSVC host finish parsing.  Applied only when the pattern
# is still present, so re-running is safe.
say "patching MSVC-only constructs for the type-check host"
python3 - "$DEST/geode-include" <<'PY'
import sys, pathlib

root = pathlib.Path(sys.argv[1])

p = root / "Geode/utils/cocos.hpp"
s = p.read_text()
if "struct GEODE_COS_NS::CCArrayExtCheck" not in s:
    # MSVC accepts an explicit specialization spelled with a global-qualified
    # name (`struct ::geode::X<T, void>`) at global scope.  GCC's grammar wants
    # a plain nested-name-specifier, so we spell it the standard way.
    s = s.replace("struct ::geode::CCArrayExtCheck<T, void> {",
                  "struct GEODE_COS_NS::CCArrayExtCheck<T, void> {")
    s = s.replace("struct ::geode::CCDictionaryExtCheck<K, V, void> {",
                  "struct GEODE_COS_NS::CCDictionaryExtCheck<K, V, void> {")
    s = s.replace("using type = cocos::CCArrayExt<T, true>;",
                  "using type = ::geode::cocos::CCArrayExt<T, true>;")
    s = s.replace("using type = cocos::CCDictionaryExt<K, V, true>;",
                  "using type = ::geode::cocos::CCDictionaryExt<K, V, true>;")
    s = s.replace("template <typename T>\nstruct GEODE_COS_NS::CCArrayExtCheck",
                  "#define GEODE_COS_NS geode\ntemplate <typename T>\nstruct GEODE_COS_NS::CCArrayExtCheck", 1)
    p.write_text(s)
    print("  patched Geode/utils/cocos.hpp")

p = root / "Geode/modify/Traits.hpp"
s = p.read_text()
if "ImplSelector" not in s:
    # A member explicit-specialization inside a class template; MSVC allows it,
    # GCC does not.  Rewritten as an equivalent partial specialization.
    s = s.replace("""        template <>
        struct Impl<nvalue> {
            static constexpr auto value = nvalue;
        };""",
"""        template <auto Value, bool = (Value == nvalue)>
        struct ImplSelector { static constexpr auto value = nvalue; };
        template <auto Value>
        struct ImplSelector<Value, false> : Impl<Value> {};""")
    p.write_text(s)
    print("  patched Geode/modify/Traits.hpp")
PY

say "header-only dependencies (asp / arc / fmt / json / std23 / result / TulipHook)"
d="$DEST"
fetch() { # <url> <dest>  - every dep keeps its headers under <root>/include
    local tmp; tmp="$(mktemp -d)"
    curl -sSL "$1" | tar xz -C "$tmp"
    local src; src="$(find "$tmp" -maxdepth 1 -mindepth 1 -type d | head -1)"
    rm -rf "$2"; mkdir -p "$2"
    cp -r "$src/include/." "$2/"
    rm -rf "$tmp"
}
fetch "https://github.com/dankmeme01/asp2/archive/ecea33b.tar.gz" "$d/dep-asp"
fetch "https://github.com/dankmeme01/arc/archive/refs/tags/v1.5.11.tar.gz" "$d/dep-arc"
fetch "https://github.com/fmtlib/fmt/archive/refs/tags/11.1.4.tar.gz" "$d/dep-fmt"
fetch "https://github.com/geode-sdk/json/archive/refs/tags/v3.3.1.tar.gz" "$d/dep-json"
fetch "https://github.com/geode-sdk/nontype_functional/archive/6d1d08c.tar.gz" "$d/dep-std23"
fetch "https://github.com/geode-sdk/result/archive/refs/tags/v1.4.1.tar.gz" "$d/dep-result"
fetch "https://github.com/geode-sdk/TulipHook/archive/refs/tags/v3.1.15.tar.gz" "$d/dep-tulip"

rm -rf "$d/bindings-inline"
cp -r "$BIND_SRC/bindings/2.2081/inline" "$d/bindings-inline"

say "done - checking toolchain"
printf 'sdk root : %s\n' "$DEST"
du -sh "$DEST" 2>/dev/null || true
printf 'next     : tools/geode_typecheck.sh %s\n' "$DEST"
