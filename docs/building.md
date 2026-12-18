# Building re3-recomp

There are two ways to build it. Everything below runs on a Windows PC in Git Bash (Git for
Windows).

- **With the game in it** (steps 1-4): the APK holds the game's code, recompiled from your
  exe, so it is for your own devices only. The outputs (`gen/`, `out/`, `build/`, the APK)
  stay on your PC.
- **Without the game** (`sh tools/build_ondevice.sh`, after step 1): `build/re3-recomp-<version>-android-arm64.apk`,
  "RE3 (builds on device)", holds the runtime, the tracker and a toolchain (pcrecomp's lifter
  on Python, clang and lld for Android) but none of the game. At setup it recompiles the
  user's own ResidentEvil3.exe and RE3_MERCE.exe on the device: about 2.5 minutes each on the
  Thor, once. The script downloads the pinned Termux packages it packs (about 75 MB) into
  `build/termux` the first time. This APK can be shared: it is the one in the releases.

1. Tools, in a `dev-tools` folder in your home folder (or set `DEV_TOOLS`; each can also be
   set on its own, see the top of `tools/build_android.sh`):
   - [pcrecomp](https://github.com/sp00nznet/pcrecomp) cloned as `pcrecomp` (tested at
     `c15bbe6`; the fixes in `patches/` are applied to it by the build)
   - the Android SDK as `android-sdk`, with an NDK (tested: 29) and CMake (3.31) from its
     sdkmanager
   - [SDL2](https://github.com/libsdl-org/SDL/releases) 2.32.10 source as `SDL2/SDL2-2.32.10`
   - [pl_mpeg](https://github.com/phoboslab/pl_mpeg) as `pl_mpeg`
   - a JDK 17 and Gradle 9
   - Python 3; in this folder: `python -m venv .venv` then
     `.venv/Scripts/pip install capstone pefile`
2. Recompile your exe (about a minute), and The Mercenaries' with `--merce`:
   `.venv/Scripts/python.exe tools/lift.py "C:/Program Files/GOG Galaxy/Games/Resident Evil 3"`
   `.venv/Scripts/python.exe tools/lift.py --merce "C:/Program Files/GOG Galaxy/Games/Resident Evil 3"`
3. Build the native libraries: `sh tools/build_android.sh` (set `GAME_DIR` if your game is
   somewhere else; the launcher icon comes from it). It makes `libmerce.so` too when
   `gen/merce` is there.
4. Package: in `android/`, with `JAVA_HOME` and `ANDROID_HOME` set, `gradle assembleDebug`.
   The APK is `android/app/build/outputs/apk/debug/app-debug.apk`; install it with
   `adb install -r`, then set the game up as in the [README](../README.md#install).

Don't share the APK made with the game in it, or anything else in `gen/`, `out/` or `build/`:
they contain the game. Only `build/re3-recomp-<version>-android-arm64.apk` can be shared.

## When something breaks

`Android/data/com.re3thor.game.ondevice/files/re3.log` (`merce.log` for The Mercenaries;
`com.re3thor.game` instead if you built the APK with the game in it) on the device says what
the game was doing; lines starting `ICALL: unresolved VA` mean code that still needs seeding
(`tools/lift.py`). Setup problems are in `re3build.log` and `mercebuild.log` in the same folder.
