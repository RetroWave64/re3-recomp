#!/bin/sh
# Build the native libraries for the APK (arm64-v8a) into build/jniLibs:
#   libSDL2.so  SDL2 from source (CMake + Ninja from the Android SDK)
#   libmain.so  the lifted game (gen/c, from tools/lift.py) + pcrecomp's win32hle + runtime/host
#   libmerce.so The Mercenaries the same way (gen/merce/c, from tools/lift.py --merce), if lifted
# Then package with Gradle in android/. Game-derived output: never commit or share it.
#
# Also the launcher icon, from the game's own icon in the GOG install, into build/gameres.
#
# Env: DEV_TOOLS (default: dev-tools in your home folder), and to override single tools
# ANDROID_HOME, NDK, SDL2_SRC, PCRECOMP, PLMPEG; also JOBS, OPT, GAME_DIR
# RUNTIME_ONLY=1: only SDL2 and the runtime objects (no game code), for tools/build_ondevice.sh
set -eu
HERE=$(cd "$(dirname "$0")/.." && (pwd -W 2>/dev/null || pwd))
DEV_TOOLS=${DEV_TOOLS:-$(cd ~ && (pwd -W 2>/dev/null || pwd))/dev-tools}
ANDROID_HOME=${ANDROID_HOME:-$DEV_TOOLS/android-sdk}
NDK=${NDK:-$(ls -d "$ANDROID_HOME"/ndk/* | tail -1)}
SDL2_SRC=${SDL2_SRC:-$DEV_TOOLS/SDL2/SDL2-2.32.10}
PCRECOMP=${PCRECOMP:-$DEV_TOOLS/pcrecomp}
PLMPEG=${PLMPEG:-$DEV_TOOLS/pl_mpeg}
CMAKE_BIN=$(ls -d "$ANDROID_HOME"/cmake/*/bin | tail -1)
JOBS=${JOBS:-$(nproc)}
OPT=${OPT:--O2}
API=30
TC="$NDK/toolchains/llvm/prebuilt/windows-x86_64"
CC="$TC/bin/clang.exe --target=aarch64-linux-android$API"
B="$HERE/build/android"
OUT="$HERE/build/jniLibs/arm64-v8a"
mkdir -p "$B/obj" "$OUT"

# --- pcrecomp with RE3's fixes (patches/), in build/pcrecomp (the checkout is left as it is) ---
PCRECOMP=$(PCRECOMP="$PCRECOMP" sh "$HERE/tools/pcrecomp.sh")

# --- SDL2 ---
if [ ! -f "$B/sdl2/libSDL2.so" ]; then
  "$CMAKE_BIN/cmake.exe" -S "$SDL2_SRC" -B "$B/sdl2" -G Ninja \
    -DCMAKE_MAKE_PROGRAM="$CMAKE_BIN/ninja.exe" \
    -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-$API -DCMAKE_BUILD_TYPE=Release \
    -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF
  "$CMAKE_BIN/cmake.exe" --build "$B/sdl2" -j "$JOBS"
fi
cp "$B/sdl2/libSDL2.so" "$OUT/"
# --- libmain.so ---
HLE="$PCRECOMP/runtime/win32hle"
R32="$PCRECOMP/runtime/recomp32"
COMMON="-fPIC -fno-strict-aliasing -fwrapv -w -I$B/sdl2/include -I$B/sdl2/include-config-release/SDL2 -I$B/sdl2/include/SDL2 -I$HERE/runtime/compat -I$R32 -I$HLE -I$HERE/gen/c -I$PLMPEG -DHLE_NO_METAL"
# The newest runtime header: an object older than it is rebuilt too (a struct that changed
# shape in one file but not in the others draws nothing, or worse).
NEWEST_H=$(ls -t "$HLE"/*.h "$R32"/*.h "$HERE"/runtime/host/*.h 2>/dev/null | head -1)
compile() {  # src obj extra-flags [rt: also rebuilt after a runtime header changed]
  [ "$2" -nt "$1" ] && { [ "${4:-}" != rt ] || [ -z "$NEWEST_H" ] || [ "$2" -nt "$NEWEST_H" ]; } && return 0
  $CC $COMMON $3 -c "$1" -o "$2" || { echo "FAILED $1" >&2; return 1; }
}
export -f compile 2>/dev/null || true
OBJS=""
pids=""
[ "${RUNTIME_ONLY:-0}" = 1 ] || for f in "$HERE"/gen/c/*.c; do
  o="$B/obj/gen_$(basename "$f" .c).o"; OBJS="$OBJS $o"
  compile "$f" "$o" "$OPT -include recomp_funcs.h" &
  pids="$pids $!"
done
for f in $(ls "$HLE"/*.c | grep -v _selftest.c) "$HERE"/runtime/host/*.c; do
  o="$B/obj/rt_$(basename "$f" .c).o"; OBJS="$OBJS $o"
  compile "$f" "$o" "-O2 -D_GNU_SOURCE" rt &
  pids="$pids $!"
done
fail=0
for p in $pids; do wait "$p" || fail=1; done
[ $fail = 0 ] || { echo "compile failed" >&2; exit 1; }
[ "${RUNTIME_ONLY:-0}" = 1 ] && { echo "runtime objects in $B/obj"; exit 0; }
$CC -shared -o "$OUT/libmain.so" $OBJS -L"$OUT" -lSDL2 -lGLESv3 -lEGL -llog -landroid -lm -Wl,--no-undefined

# --- libmerce.so: The Mercenaries (RE3_MERCE.exe, from tools/lift.py --merce), when lifted ---
# Its own lifted code with the same runtime objects; the app loads one or the other.
rm -f "$OUT/libmerce.so"
if [ -f "$HERE/gen/merce/c/recomp_funcs.h" ]; then
  RT_OBJS=""
  for o in $OBJS; do case "$o" in */rt_*) RT_OBJS="$RT_OBJS $o";; esac; done
  MOBJS=""
  pids=""
  for f in "$HERE"/gen/merce/c/*.c; do
    o="$B/obj/merce_$(basename "$f" .c).o"; MOBJS="$MOBJS $o"
    if [ ! "$o" -nt "$f" ]; then
      ( $CC $(echo "$COMMON" | sed "s#-I$HERE/gen/c#-I$HERE/gen/merce/c#") $OPT -include recomp_funcs.h -c "$f" -o "$o"         || { echo "FAILED $f" >&2; exit 1; } ) &
      pids="$pids $!"
    fi
  done
  fail=0
  for p in $pids; do wait "$p" || fail=1; done
  [ $fail = 0 ] || { echo "compile failed" >&2; exit 1; }
  $CC -shared -o "$OUT/libmerce.so" $MOBJS $RT_OBJS -L"$OUT" -lSDL2 -lGLESv3 -lEGL -llog -landroid -lm -Wl,--no-undefined
fi
ls -la "$OUT"

# --- launcher icon: the game's own (goggame-*.ico), when the install has it ---
python "$HERE/tools/game_icon.py" "${GAME_DIR:-C:/Program Files/GOG Galaxy/Games/Resident Evil 3}" "$HERE/build/gameres"
