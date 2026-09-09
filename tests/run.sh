#!/bin/sh
# ============================================================================
#  Native (host) test suite — no Switch, no network, no devkitPro.
#
#  util, json, store and i18n are portable C++; only types.h drags in <switch.h>
#  and <SDL2/SDL.h>, which tests/stubs supplies. Two files are generated into
#  the build directory rather than edited in place:
#    - constants.h  with the sdmc:/ paths pointed at a scratch dir
#    - i18n copy    with romfs:/lang pointed at the repo's romfs/lang
#  so the tests drive the real code without an SD card mounted.
#
#  Usage:  sh tests/run.sh          (from anywhere in the repo)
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
SD="$BUILD/sd/config/ChatNX"

CXX=${CXX:-$(command -v g++ || true)}
if [ -z "$CXX" ]; then
    echo "error: no g++ on PATH. Install MinGW-w64 (scoop install mingw) or set CXX." >&2
    exit 2
fi

rm -rf "$BUILD"
mkdir -p "$GEN" "$SD" "$BUILD/obj"

# Scratch versions of the two files that hardcode Horizon paths.
sed -e "s#sdmc:/config/ChatNX#$BUILD/sd/config/ChatNX#g" \
    -e "s#sdmc:/config/chatbotNX#$BUILD/sd/config/chatbotNX#g" \
    "$ROOT/include/constants.h" > "$GEN/constants.h"
sed -e "s#romfs:/lang/#$ROOT/romfs/lang/#g" \
    "$ROOT/source/i18n.cpp" > "$BUILD/i18n_host.cpp"

CXXFLAGS="-std=gnu++17 -Wall -Wextra -O1 -g"
INC="-I$GEN -I$ROOT/tests/stubs -I$ROOT/tests -I$ROOT/include"

compile() {   # compile <source> <object>
    if ! "$CXX" $CXXFLAGS $INC -c "$1" -o "$2"; then
        echo "error: failed to compile $1" >&2
        exit 2
    fi
}

echo "  compiler: $CXX"
echo "  building modules under test..."
compile "$ROOT/source/util.cpp"  "$BUILD/obj/util.o"
compile "$ROOT/source/json.cpp"  "$BUILD/obj/json.o"
compile "$ROOT/source/store.cpp" "$BUILD/obj/store.o"
compile "$BUILD/i18n_host.cpp"   "$BUILD/obj/i18n.o"

link() {      # link <test name> <objects...>
    name=$1; shift
    if ! "$CXX" $CXXFLAGS $INC "$ROOT/tests/$name.cpp" "$@" -o "$BUILD/$name"; then
        echo "error: failed to build $name" >&2
        exit 2
    fi
}

link test_json  "$BUILD/obj/json.o"
link test_util  "$BUILD/obj/util.o" "$BUILD/obj/json.o"
link test_store "$BUILD/obj/store.o" "$BUILD/obj/util.o" "$BUILD/obj/json.o" "$BUILD/obj/i18n.o"
link test_i18n  "$BUILD/obj/i18n.o" "$BUILD/obj/util.o"
link test_image "$BUILD/obj/util.o"

failed=0
run() {       # run <test name> [args...]
    name=$1; shift
    printf '\n=== %s ===\n' "$name"
    if "$BUILD/$name" "$@"; then :; else failed=$((failed + 1)); fi
}

run test_json
run test_util
run test_store
run test_i18n
run test_image "$ROOT/romfs/logo.png" "$ROOT/assets/icon.jpg"

printf '\n============================================================\n'
if [ "$failed" -eq 0 ]; then
    echo "  all suites passed"
else
    echo "  $failed suite(s) FAILED"
fi
printf '============================================================\n'
exit "$failed"
