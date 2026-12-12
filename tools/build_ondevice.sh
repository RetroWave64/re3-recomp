#!/bin/sh
# Build the public APK: no game code in it. It makes the game on the phone from the user's own
# ResidentEvil3.exe (lift with pcrecomp, compile and link with clang, about 3 minutes on the
# AYN Thor), so it can be shared. Output: build/re3-recomp-<version>-android-arm64.apk (the version from git describe).
#
# Needs what tools/build_android.sh needs, plus the project's .venv (capstone's Python part is
# packed from it). Downloads the pinned Termux packages (clang, lld, Python, capstone; about
# 75 MB) into build/termux the first time.
# Env: as build_android.sh (DEV_TOOLS, ANDROID_HOME, ...), JAVA_HOME, GRADLE; RE3_SIGNING, the
# release key's properties file (see android/app/build.gradle.kts). Without it the APK is signed
# with your debug key: fine for your own devices, but not for releases.
set -eu
HERE=$(cd "$(dirname "$0")/.." && (pwd -W 2>/dev/null || pwd))
DEV_TOOLS=${DEV_TOOLS:-$(cd ~ && (pwd -W 2>/dev/null || pwd))/dev-tools}
export DEV_TOOLS
ANDROID_HOME=${ANDROID_HOME:-$DEV_TOOLS/android-sdk}
NDK=${NDK:-$(ls -d "$ANDROID_HOME"/ndk/* | tail -1)}
PCRECOMP=${PCRECOMP:-$DEV_TOOLS/pcrecomp}
PLMPEG=${PLMPEG:-$DEV_TOOLS/pl_mpeg}
JDK=${JAVA_HOME:-$(ls -d "$DEV_TOOLS"/jdk-17* | head -1)}
GRADLE=${GRADLE:-$(ls -d "$DEV_TOOLS"/gradle-*/bin/gradle | tail -1)}
PY="$HERE/.venv/Scripts/python.exe"; [ -x "$PY" ] || PY="$HERE/.venv/bin/python"

# the runtime (and SDL2), with pcrecomp's patches applied; no game code
PCRECOMP="$PCRECOMP" RUNTIME_ONLY=1 sh "$HERE/tools/build_android.sh"
# what is packed: the project's patched copy of pcrecomp (build/pcrecomp), as the build used
PATCHED=$(PCRECOMP="$PCRECOMP" sh "$HERE/tools/pcrecomp.sh")
HERE="$HERE" PCRECOMP="$PATCHED" PLMPEG="$PLMPEG" TERMUX="$HERE/build/termux" \
  NDK_TC="$(ls -d "$NDK"/toolchains/llvm/prebuilt/* | head -1)" "$PY" "$HERE/tools/pack_ondevice.py"
if [ -n "${RE3_SIGNING:-}" ] && [ -f "$RE3_SIGNING" ]; then
  TASK=assembleRelease; OUT=release/app-release.apk
else
  echo "RE3_SIGNING not set: signing with the debug key (not for releases)" >&2
  TASK=assembleDebug; OUT=debug/app-debug.apk
fi
( cd "$HERE/android" && JAVA_HOME="$JDK" ANDROID_HOME="$ANDROID_HOME" "$GRADLE" --no-daemon -q -Pondevice=true clean $TASK )
APK="$HERE/build/re3-recomp-$(git -C "$HERE" describe --tags --always --dirty)-android-arm64.apk"
cp "$HERE/android/app/build/outputs/apk/$OUT" "$APK"
ls -la "$APK"
