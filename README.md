# re3-recomp

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

Static recompilation of the 1999 PC Resident Evil 3 (GOG release) to native code, as an
Android app for the AYN Thor with a live tracker on the bottom screen.

This repository contains tools and runtime code only. It never contains game code or data:
everything generated from the user's own game files goes to `gen/` and `out/`, which git
ignores. Not affiliated with or endorsed by Capcom. Resident Evil is a trademark of Capcom.
The code here is under the MIT license (LICENSE); it builds on
[pcrecomp](https://github.com/sp00nznet/pcrecomp) (MIT). You need your own copy of the game.

<p align="center">
  <img src="docs/images/dual-screen-main-hall.jpg" width="640"
       alt="The police station's Main Hall on the top screen; on the bottom screen the station map with Jill's position, the room name and items left, her condition and heartbeat, and the equipped assault rifle with its ammo">
</p>

## Download

[Releases](https://github.com/RetroWave64/re3-recomp/releases) has `re3-recomp-<version>-android-arm64.apk`, "RE3
(builds on device)": the app without any of the game in it. Install it on an arm64 Android 11+
device (made for the AYN Thor), then choose your GOG game folder as described in
[Putting the game on the device](#putting-the-game-on-the-device). The app copies the game
files and recompiles your own ResidentEvil3.exe and RE3_MERCE.exe on the device, once: about
2.5 minutes each on the Thor. Leave about 2 GB free for setup; afterwards the app takes about 850 MB
(the game files, and the compiler, kept for rebuilding after an update).

## New in 1.4.1

- **Room names**: the tracker names every room (the room plate, the mini-map and the Items
  page) instead of showing its number. RE3 names only a few rooms itself; these are the names
  fans use, most of them from evilresource.com's maps.

## New in 1.4.0

- **Direct3D on the GPU** (OpenGL ES 3.0, from [PR 1](https://github.com/RetroWave64/re3-recomp/pull/1)
  by Mistermat2): the models and effects are drawn by the GPU instead of the CPU. On the Thor
  the game uses about a third of the CPU it did at 1024×768, with the same picture.
- **OPTIONS > RESOLUTION**: models and effects drawn at 2× or 3× the picture's size, for smooth
  edges and finer detail at the same frame rate. ORIGINAL is the default.
- **OPTIONS > CONTROLS**: MODERN moves Jill the way the left stick points on screen, with no
  turning first; CLASSIC (the default) keeps the tank controls. The d-pad is always classic.
- **Tactical reload**: press B while aiming to top up the weapon in hand from your ammo,
  without emptying it first.
- **OPTIONS > SCREEN**: STRETCH (the default), 4:3 with bars at the sides, or ZOOM.
- Faster updates: the app keeps the game's compiled code, so an update that only changes
  the app's own part rebuilds in seconds instead of minutes.

## What you get

- The game recompiled to native ARM64 code, running full screen on the Thor's top screen
  (stretched to 16:9 by default; 4:3 and zoom are options), with its movies and sound.
- A tracker on the bottom screen that reads the game as it runs:
  - the map of the current area, with the room you're in, the rooms you've explored and
    Jill's position; drag, pinch to zoom, double-tap for a full-screen map; buildings with
    more than one floor (the police station) show the floor you're on
  - doors drawn like the game's own map: yellow if they open, red if locked
  - the room's name (RE3 names only a few rooms itself; these are the names fans use, most of
    them from [evilresource.com](https://www.evilresource.com/resident-evil-3-nemesis/maps)'s
    maps)
  - the items still left in each room
  - Jill's condition (Fine, Caution, Danger, Poison, Virus) with the game's heartbeat
  - the equipped weapon with its loaded and spare ammo
  - an explored map kept per save, brought back when you load that save
- An Items page on the bottom screen (the button at the map's top-left): Jill's slots with
  the game's own item pictures and counts, and the equipped weapon outlined. Without opening
  the game's menu:
  - tap a weapon to equip it, or a healing item to use it
  - drag one item onto another to combine them: reload a weapon (the mine thrower too),
    merge ammo, mix herbs, load enhanced rounds, swap grenade launcher rounds
  - make rounds: drag the reloading tool onto gunpowder (or gunpowder onto grenade rounds);
    once the game would offer enhanced rounds, the page asks which to make
  - drag an item onto an empty slot to move it there, or onto one it doesn't combine with
    to swap the two; the Sort button (beside full-screen) puts weapons first, then ammo,
    healing items, gunpowder and the reloading tool, then everything else
  - long-press a slot to see the item's name
  - it works while Jill is free to move (not while aiming, or with the game's own menu or
    map open) and follows the game's own rules: the slot flashes green when it's done, or
    says why not ("Full", "Not now", ...)
- The Mercenaries (Operation Mad Jackal, `RE3_MERCE.exe`) too, with the same tracker.
- A start screen: Resident Evil 3 or The Mercenaries, and OPTIONS. PICTURE there is the
  picture size: 640x480 (the default: about a third of the work of 1024x768, so the Thor runs
  cooler and holds 30 fps in busy scenes) or 1024x768 (sharper models and text). It is the
  game's own setting in `bio3.ini`, written before each start. TRACKER: MAP (the default)
  opens the bottom screen on the map; STATUS on a page laid out as the game's status screen
  (Jill's face from the game's own picture, your condition with the heartbeat and the weapon
  in hand, the item grid, EQUIP, USE, COMBINE and SORT for the chosen slot, and the chosen
  item's name with MAP, which turns the page to the map); OFF leaves the bottom screen black.
  The tracker still keeps the rooms you explore, for when it is back on.
- A mini-map for a device with one screen: the tracker's map and the room's name in the
  game's top-left corner, while you are in play (not over the game's own map or menus). A
  tap makes it bigger, another smaller again. MINI MAP in OPTIONS: AUTO (the default) shows
  it when there is no second screen, ON always (also with the bottom screen), OFF never.
- Leaving the game: hold Select + Start for 1 s (or press the device's Back key). The game
  pauses and asks: BACK TO THE MENU returns to the start screen (in the Collection, its
  menu) without closing the app; KEEP PLAYING (or B) carries on. A movie paused this way
  keeps its sound in step.
- A frame counter: PERFORMANCE ON in OPTIONS shows, in the top-right corner, the frames a
  second, the average and longest time between frames (ms) and the drawing time a frame.
  The game runs at 30 frames a second (33 ms a frame); its title menu at 60.
- Setup on the device from your own GOG folder: no PC tools needed.
- Touch controls for a device without a controller: a stick and ACTION, RUN, AIM, AIM FIRE
  (aims, then fires while held), MAP (also skips a movie) and ITEMS. TOUCH in OPTIONS:
  AUTO (the default) shows them while no controller is connected (a touch brings
  them back, a controller button hides them), ON always, OFF never. The gear at the top
  opens the layout editor: drag a control to move it, SMALLER and BIGGER resize it.

## Screenshots

<table>
  <tr>
    <td><img src="docs/images/dual-screen-backyard.jpg"
             alt="A fight in the Private Backyard with the shotgun; the backyard map and shotgun ammo below"></td>
    <td><img src="docs/images/dual-screen-cable-car.jpg"
             alt="A zombie dog at the burning barricade in the Cable Car Area; the area map and handgun ammo below"></td>
  </tr>
  <tr>
    <td><img src="docs/images/dual-screen-alley.jpg"
             alt="An alley off Business Main Street; the map below shows yellow and red doors and a save room"></td>
    <td><img src="docs/images/dual-screen-main-street.jpg"
             alt="Business Main Street with a wrecked police car; the street map below"></td>
  </tr>
  <tr>
    <td><img src="docs/images/dual-screen-items.jpg"
             alt="The Items page on the bottom screen: Jill's ten slots with item pictures and counts, the equipped assault rifle outlined"></td>
    <td><img src="docs/images/dual-screen-items-drag.jpg"
             alt="A first aid spray being dragged onto the first aid box on the Items page, the box outlined where it would drop"></td>
  </tr>
</table>

Status and plan: [docs/feasibility.md](docs/feasibility.md).

## Putting the game on the device

Copy your GOG Resident Evil 3 folder (the one with ResidentEvil3.exe and Rofs1-15.dat) to the
device, for example to `Download/RE3`, then open the app and choose that folder. The app checks
the exe is the GOG build this APK was made from, copies the game (and RE3_MERCE.exe, for The
Mercenaries) into its own folder and builds the tracker's maps. An app set up before The
Mercenaries was added gets it with "Set up again" on the start screen. The copy in Download can be deleted afterwards. The Steam release is not
supported: its exe is DRM-wrapped.

## Building the APK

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
   `adb install -r`, then set the game up as above.

Don't share the APK made with the game in it, or anything else in `gen/`, `out/` or `build/`:
they contain the game. Only `build/re3-recomp-<version>-android-arm64.apk` can be shared.

## Fixes

- Nemesis broke when he first attacked: one of the enemy handlers is only reached through a
  table in the game's data and was never recompiled. It and two more found the same way are
  now (`tools/lift.py` seeds them; `patches/pcrecomp-0005`).
- Police station 2F: the tracker drew both floors over each other, hiding 2F. It now shows
  the floor you're on (also a three-floor area later in the game).
- Room 200 (and 700): no position dot, and a huge stray block drawn as the room; the dot's
  position is now fitted from the room's doors and the block left out.
- Door markers no longer spill out of the map onto the health panel.
- The renderer draws in software: it now takes a faster path for every pixel and only uses
  the phone's faster cores (the Thor's three small ones draw 7-10 times slower and held frames
  up), about 20% less CPU at 1024x768 with the same picture (`patches/pcrecomp-0002`).
- Fire and explosions dropped the game to 23-25 fps: they cover the screen many times over
  with see-through layers. Those layers now draw 3-5 times faster, and a busy scene's drawing
  time about halves (`patches/pcrecomp-0007`).
- Hairlines along the tiles of backgrounds, movies and text, when the copied folder had no
  `bio3.ini`: the game then turned on its texture adjust (a half-texel shift for 1999's graphics
  cards), and, missing the display's Driver and Device, started in 16-bit colour, the slow
  drawing path. The app now writes `TextureAdjust=off` and the whole `[Fullscreen]` block before
  each start. The runtime also edits `bio3.ini` in place now instead of adding a section at every
  write, and reports a 32-bit desktop as Windows does (`patches/pcrecomp-0008`).
- Direct3D now draws on the GPU (OpenGL ES 3.0, `patches/pcrecomp-0009`), and the frames go
  from the GPU to the screen without coming back to memory. On a Mali-G57 (Unisoc T620) the
  game holds its ~29 fps in a scene of ~1,900 triangles with the game thread waiting about
  1-2 ms a frame for drawing (software took 10-12 ms a frame in a lighter scene). Movies,
  menus and anything the game writes to a surface itself still go through memory as before. `RE3_GPU=0` in `re3.env` (in the
  game folder) brings back the software rasteriser; it is also used when the device has no
  OpenGL ES 3 context to give.
- OPTIONS > RESOLUTION: with the GPU renderer, models and effects can be drawn at 2× or 3×
  the picture's size (`patches/pcrecomp-0010`): smooth edges and finer detail, at the same
  frame rate. On the Thor the extra work is the GPU's alone (1024×768 at 3×: about 27% busy
  in the attract demo). The pre-rendered backgrounds stay as they were made. ORIGINAL is the
  default.

The tracker's map is made again on the device after an update when its format changed.

## Known issues

- Not yet played through to the end: fire and explosion scenes, the item box, some later
  movies (ins01-09, endings) and a long session with many saves need more testing.
- Items page: the "Mines out" message and the guard during cutscenes are untested.
- The Mercenaries: one run played (title, a stage, the result screen); the tracker's Items
  page actions in it are untested.
- The GPU renderer was tested on two devices: a Mali-G57 (Android 14) and the Thor's
  Adreno 740. If the picture is wrong on yours, `RE3_GPU=0` in `re3.env` turns it off.
- Only the GOG release, and only arm64 Android 11 or newer; laid out for the AYN Thor's two
  screens and tested only on it. On a phone with one screen the game should run with the
  mini-map and the touch controls, but that is untested: both were tried on the Thor's top
  screen.

If something breaks, `Android/data/com.re3thor.game.ondevice/files/re3.log` (`merce.log` for
The Mercenaries; `com.re3thor.game` instead if you built the APK with the game in it) on the
device says what the game was doing; lines starting `ICALL: unresolved VA` mean code that
still needs seeding. Setup problems are in `re3build.log` and `mercebuild.log` in the same
folder.

## Contributing

Bug reports, fixes and testing on other devices are welcome: see
[CONTRIBUTING.md](CONTRIBUTING.md), including the one rule (nothing from the game in issues
or pull requests).
