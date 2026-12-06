#!/bin/sh
# ============================================================================
#  Native (host) test suite — no Switch, no network, no devkitPro.
#
#  util, json, kilo, catalog, store and i18n are portable C++; only types.h drags in <switch.h>
#  and <SDL2/SDL.h>, which tests/stubs supplies. Two files are generated into
#  the build directory rather than edited in place:
#    - constants.h  with the sdmc:/ paths pointed at a scratch dir
#    - i18n copy    with romfs:/lang pointed at the repo's romfs/lang
#  so the tests drive the real code without an SD card mounted.
#
#  Everything links into ONE executable and the build is incremental: a rerun
#  with nothing changed produces no new binary at all. That matters because
#  real-time antivirus inspects every freshly written unsigned .exe, and five
#  new ones per run is a lot of interruption for nothing.
#
#  Usage:  sh tests/run.sh [--clean] [suite ...]
#          suite = json | kilo | catalog | history | util | store | i18n | image | speech  (default: all)
#  Exits non-zero if any suite fails.
# ============================================================================
set -u

# The binaries are built by MinGW and use the Win32 CRT, so every path baked
# into them must be Windows-style. Under Git Bash / MSYS `pwd` yields /c/... ,
# which those binaries cannot open; `pwd -W` yields C:/... . Elsewhere plain
# `pwd` is already right.
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && { pwd -W 2>/dev/null || pwd; })
BUILD="$ROOT/tests/build"
GEN="$BUILD/include"
OBJ="$BUILD/obj"
BIN="$BUILD/chatnx_tests.exe"

if [ "${1:-}" = "--clean" ]; then rm -rf "$BUILD"; shift; fi

CXX=${CXX:-$(command -v g++ || true)}
if [ -z "$CXX" ]; then
    echo "error: no g++ on PATH. Install MinGW-w64 (scoop install mingw) or set CXX." >&2
    exit 2
fi
CC=${CC:-$(command -v gcc || true)}
if [ -z "$CC" ]; then
    echo "error: no gcc on PATH (needed for the vendored cJSON). Set CC." >&2
    exit 2
fi

mkdir -p "$GEN" "$OBJ" "$BUILD/sd/config/ChatNX"

# Regenerate the two path-patched files, but only replace them when the content
# actually differs -- otherwise their timestamp moves on every run and the
# incremental build below rebuilds everything, every time.
refresh() {   # refresh <generated path> <content on stdin>
    cat > "$1.new"
    if [ -f "$1" ] && cmp -s "$1" "$1.new"; then rm -f "$1.new"; else mv -f "$1.new" "$1"; fi
}
sed -e "s#sdmc:/config/ChatNX#$BUILD/sd/config/ChatNX#g" \
    -e "s#sdmc:/config/chatbotNX#$BUILD/sd/config/chatbotNX#g" \
    "$ROOT/include/constants.h" | refresh "$GEN/constants.h"
sed -e "s#romfs:/lang/#$BUILD/lang/#g" \
    "$ROOT/source/i18n.cpp" | refresh "$BUILD/i18n_host.cpp"

# The i18n suite reads a copy of the shipped .lang files plus one key that only
# English defines. check-lang.sh keeps the real files in lockstep, so without
# this fixture there would be no untranslated key left to test the fallback on.
mkdir -p "$BUILD/lang"
cp "$ROOT"/romfs/lang/*.lang "$BUILD/lang/"
printf '\ntest_en_only\tEnglish only\n' >> "$BUILD/lang/en.lang"

CXXFLAGS="-std=gnu++17 -Wall -Wextra -O1 -g"
INC="-I$GEN -I$ROOT/tests/stubs -I$ROOT/tests -I$ROOT/include"

# Headers are not tracked per-object; if any of them is newer than an object,
# that object is stale. Cheap, and correct in the direction that matters.
HEADERS="$GEN/constants.h $ROOT/include/types.h $ROOT/include/util.h $ROOT/include/json.h \
$ROOT/include/store.h $ROOT/include/i18n.h $ROOT/include/kilo.h $ROOT/include/catalog.h $ROOT/include/imagegen.h $ROOT/include/speech.h $ROOT/include/cJSON.h $ROOT/include/history.h $ROOT/tests/check.h $ROOT/tests/suites.h \
$ROOT/tests/stubs/switch.h $ROOT/tests/stubs/SDL2/SDL.h"

stale() {     # stale <object> <source>
    [ -f "$1" ] || return 0
    [ "$2" -nt "$1" ] && return 0
    for h in $HEADERS; do [ -f "$h" ] && [ "$h" -nt "$1" ] && return 0; done
    return 1
}

built=0
compile() {   # compile <source> <object>
    if stale "$2" "$1"; then
        built=$((built + 1))
        if ! "$CXX" $CXXFLAGS $INC -c "$1" -o "$2"; then
            echo "error: failed to compile $1" >&2
            exit 2
        fi
    fi
}

# cJSON is C: build it with the C compiler that matches $CXX.
compile_c() { # compile_c <source> <object>
    if stale "$2" "$1"; then
        built=$((built + 1))
        if ! "$CC" -std=c99 -O1 -g -I"$ROOT/include" -c "$1" -o "$2"; then
            echo "error: failed to compile $1" >&2
            exit 2
        fi
    fi
}

compile "$ROOT/source/util.cpp"     "$OBJ/util.o"
compile "$ROOT/source/json.cpp"     "$OBJ/json.o"
compile "$ROOT/source/kilo.cpp"     "$OBJ/kilo.o"
compile "$ROOT/source/catalog.cpp"  "$OBJ/catalog.o"
compile "$ROOT/source/imagegen.cpp" "$OBJ/imagegen.o"
compile "$ROOT/source/speech.cpp"   "$OBJ/speech.o"
compile_c "$ROOT/source/cJSON.c"    "$OBJ/cJSON.o"
compile "$ROOT/source/history.cpp"  "$OBJ/history.o"
compile "$ROOT/source/store.cpp"    "$OBJ/store.o"
compile "$BUILD/i18n_host.cpp"      "$OBJ/i18n.o"
compile "$ROOT/tests/main.cpp"      "$OBJ/main.o"
compile "$ROOT/tests/test_json.cpp" "$OBJ/test_json.o"
compile "$ROOT/tests/test_kilo.cpp" "$OBJ/test_kilo.o"
compile "$ROOT/tests/test_catalog.cpp" "$OBJ/test_catalog.o"
compile "$ROOT/tests/test_history.cpp" "$OBJ/test_history.o"
compile "$ROOT/tests/test_util.cpp" "$OBJ/test_util.o"
compile "$ROOT/tests/test_store.cpp" "$OBJ/test_store.o"
compile "$ROOT/tests/test_i18n.cpp" "$OBJ/test_i18n.o"
compile "$ROOT/tests/test_image.cpp" "$OBJ/test_image.o"
compile "$ROOT/tests/test_speech.cpp" "$OBJ/test_speech.o"

if [ "$built" -gt 0 ] || [ ! -f "$BIN" ]; then
    if ! "$CXX" $CXXFLAGS "$OBJ"/*.o -o "$BIN"; then
        echo "error: link failed" >&2
        exit 2
    fi
    echo "  built $built object(s), relinked $BIN"
else
    echo "  nothing changed; reusing $BIN"
fi

"$BIN" "$ROOT/assets/logo.png" "$ROOT/assets/icon.jpg" "$@"
