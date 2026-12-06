#!/bin/sh
# Builds the desktop runner (see main_host.cpp) into tools/hostapp/build.
# Needs g++, gcc, SDL2, SDL2_ttf and libcurl development files.
#   sh tools/hostapp/build.sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
HERE="$ROOT/tools/hostapp"
BUILD="$HERE/build"
GEN="$BUILD/include"
mkdir -p "$GEN" "$BUILD/obj" "$BUILD/sd/config/ChatNX"

# The SD card and romfs paths, pointed at the build folder and the repo.
sed -e "s#sdmc:/config/ChatNX#$BUILD/sd/config/ChatNX#g" \
    -e "s#sdmc:/config/chatbotNX#$BUILD/sd/config/chatbotNX#g" \
    "$ROOT/include/constants.h" > "$GEN/constants.h.new"
cmp -s "$GEN/constants.h.new" "$GEN/constants.h" 2>/dev/null && rm "$GEN/constants.h.new" || mv "$GEN/constants.h.new" "$GEN/constants.h"
sed -e "s#romfs:/lang/#$ROOT/romfs/lang/#g" "$ROOT/source/i18n.cpp" > "$BUILD/i18n_host.cpp.new"
cmp -s "$BUILD/i18n_host.cpp.new" "$BUILD/i18n_host.cpp" 2>/dev/null && rm "$BUILD/i18n_host.cpp.new" || mv "$BUILD/i18n_host.cpp.new" "$BUILD/i18n_host.cpp"
# album.cpp, audio.cpp, keyboard.cpp and main.cpp talk to console services:
# fakes.cpp and main_host.cpp stand in for them.
sed -e 's#"sdmc:/config"#"'"$BUILD"'/sd/config"#g' "$ROOT/source/util.cpp" > "$BUILD/util_host.cpp"
sed -e 's#"sdmc:/config"#"'"$BUILD"'/sd/config"#g' "$ROOT/source/store.cpp" > "$BUILD/store_host.cpp"

CXX=${CXX:-g++}
CC=${CC:-gcc}
FLAGS="-O1 -g -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -DAPP_VERSION_STR=\"2.0.0\""
INC="-I$GEN -I$HERE/stubs -I$HERE -I$ROOT/include $(pkg-config --cflags sdl2 SDL2_ttf libcurl)"
objs=""
pids=""
for src in app.cpp ui.cpp gfx.cpp net.cpp stt.cpp json.cpp kilo.cpp catalog.cpp imagegen.cpp \
           speech.cpp history.cpp stb_image.cpp; do
    obj="$BUILD/obj/${src%.cpp}.o"
    rm -f "$obj"   # a failed compile must not leave the old object to link
    "$CXX" -std=gnu++17 $FLAGS $INC -c "$ROOT/source/$src" -o "$obj" &
    pids="$pids $!"; objs="$objs $obj"
done
for src in "$BUILD/i18n_host.cpp" "$BUILD/util_host.cpp" "$BUILD/store_host.cpp" "$HERE/fakes.cpp" "$HERE/main_host.cpp"; do
    obj="$BUILD/obj/$(basename "${src%.cpp}").o"
    rm -f "$obj"
    "$CXX" -std=gnu++17 $FLAGS $INC -c "$src" -o "$obj" &
    pids="$pids $!"; objs="$objs $obj"
done
"$CC" -std=c99 -O1 -I"$ROOT/include" -c "$ROOT/source/cJSON.c" -o "$BUILD/obj/cJSON.o" &
pids="$pids $!"; objs="$objs $BUILD/obj/cJSON.o"
# A bare `wait` always succeeds: wait for each compile and stop on any failure.
failed=0
for p in $pids; do wait "$p" || failed=1; done
[ "$failed" = 0 ] || { echo "build failed" >&2; exit 1; }
"$CXX" -o "$BUILD/chatnx_host" $objs $(pkg-config --libs sdl2 SDL2_ttf libcurl) -lpthread
echo "built $BUILD/chatnx_host"
