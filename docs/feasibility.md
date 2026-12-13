# RE3 (1999 PC, GOG) static recompilation for Android: feasibility

Goal: like ff8-recomp-android, turn the user's own `ResidentEvil3.exe` into a native ARM64
Android build for the AYN Thor, with the bottom-screen tracker built in. No game code or data
is ever shipped: everything generated from the user's files stays in `gen/` and `out/`
(git-ignored) and on their own devices.

Checked 2026-12-05 against the GOG build (`SizeOfImage` 0x667000), using llvm-objdump and
small scripts; no third-party tools downloaded yet.

## The executable

| Item | Value |
|---|---|
| Format | PE32, image base 0x400000, no ASLR, not packed (normal `.text/.rdata/.data/.rsrc`) |
| Code | `.text` 0x401000–0x50947A, about 1.03 MB |
| Directly called functions | 2,162 (plus table-only ones, e.g. 144 script handlers at 0x51BF50) |
| Indirect calls | 2,051 (DirectX COM vtables, game function tables) |
| Switch jump tables | 382 (`jmp *table(,reg,4)`) |
| x87 FPU | 1,326 instructions; MMX none; SSE 2 (likely C runtime) |
| C++ | none found so far (PS1 C code compiled with MSVC) |

## What it calls into

| Area | API used | Plan |
|---|---|---|
| Graphics | DirectDraw 4 + Direct3D 3 (DirectX 6), HAL device, Texture2 | pcrecomp win32hle covers exactly DX6 DDraw/D3D in software; add an OpenGL ES / Vulkan backend for Android (its only GPU backend today is Metal) |
| Sound | DSOUND.dll loaded at runtime; MS-ADPCM via MSACM (`acmStream*`) | win32hle DirectSound on SDL2; add a small MS-ADPCM decoder behind an `acm*` shim |
| Movies | DirectShow via COM (`CoCreateInstance`), `zmovie/*.dat` = MPEG-1 program streams | shim the filter graph with an MPEG-1 decoder (pl_mpeg, MIT, single header) |
| Input | DirectInput (`DirectInputCreateA`, IDirectInputDevice2A, joystick) | win32hle dinput is keyboard/mouse only; add joystick on SDL GameController (Thor buttons) |
| Windows basics | ~150 KERNEL32/USER32/GDI32 functions, COMCTL32 property sheet (options dialog), IMM32, timeGetTime | win32hle has most; the options dialog can be replaced by a config file |

GOG's own `ddraw.dll`, `dinput.dll` and `dshow.dll` (wrappers) are not needed: the game is
built against the standard Microsoft APIs.

## Base: pcrecomp (github.com/sp00nznet/pcrecomp, MIT, ~5.7 MB)

The recompiler toolbox behind ff8-recomp-android. Relevant parts: 32-bit PE recursive-descent
disassembler and lifter to C (with x87), function recovery, a Unicorn diff-tester, `native32`
(run lifted code against real Windows) and `win32hle` (Win32 + DDraw/D3D 6 + DSound + DInput on
SDL2). Missing for us: Android, a GLES/Vulkan Direct3D backend, joystick input, DirectShow,
MSACM.

## Progress

2026-12-05, stage 1 started:
- pcrecomp cloned to `~/dev-tools/pcrecomp` (commit c15bbe6); capstone 5.0.7 + pefile in `.venv`.
- `tools/lift.py` lifts the exe (checks it is the GOG build first): 8,111 function entries
  (2,754 call targets + 4,355 reached only through pointer tables + switch targets), 9 C files
  (79 MB) and a dispatch table, in about 60 s. One untranslated instruction (`lcall` at
  0x4F98C9, data decoded as code). No calls to unlifted targets.
- All generated files compile with llvm-mingw clang for i686 (`-include recomp_funcs.h`).
- pcrecomp's `native32` runtime is "MSVC x86 only", but its core (`native32.c`, inline asm
  included) compiles with clang `-fms-extensions -fasm-blocks` and
  `runtime/compat/clang_msvc_shim.h`. Still failing under clang: `seh32.c`, `reg32.c`,
  `codepage.c`, `eh32.c`, `dinput32.c`, `palette8.c`, `w32kuser.c` and three files with one
  error each (`vb6rt.c` is for Visual Basic games and not needed).

2026-12-05, plan changed: the user wants an APK only, so the Windows-only `native32` stage is
dropped. The APK uses pcrecomp's `win32hle` (based memory, `g_mem_base`, built for arm64 the way
pcrecomp builds for Linux arm64). It already covers DDraw4 and D3D3 with a multi-threaded software
rasteriser, DirectSound on SDL2, and DirectInput keyboard and mouse. RE3 still needs: an MSACM
MS-ADPCM shim, a DirectShow stand-in for the movies (pl_mpeg), the Thor's buttons through
DInput/SDL GameController, and an SDL_ttf stub (`gdidc.c` and `screen.c` include it).
Downloads to ask for: Android NDK plus SDK CMake (sdkmanager), SDL2 source (~9 MB) and pl_mpeg.
The sdkmanager listing for NDK/CMake came back empty; check again before asking.

### APK progress (2026-12-05)

- Build: `tools/build_android.sh` (NDK 29, SDL2 2.32.10 from source, gen/c + win32hle + runtime/host
  into `libmain.so`), Gradle project in `android/`, `tools/run_thor.sh` builds, installs, runs and
  pulls `re3.log`, logcat and a screenshot. Game files stay in the app's external files folder.
- Fixes so far: the task-switch critical section is left by a thread that does not own it
  (Windows allows that; win32hle did not): `e_LeaveCriticalSection` in `re3_shims.c`. The host must
  call `hle_screen_open`. GDI drawing into 1555 textures used 565 (`patches/pcrecomp-0001`, applied by
  the build). MSACM MS-ADPCM decoder in `re3_shims.c`.
- Controls: `runtime/host/re3_pad.c` turns the Thor's built-in pad ("Odin Controller", SDL game
  controller) into the keys of bio3.ini's [Keyboard] section; `RE3_PADMAP` in re3.env overrides it.
  System bars hidden by `GameActivity`.
- Result: title screen, menus, costume select, the opening text and the first room in play at
  ~45-48 fps on the Thor, driven by its own buttons.
- Tracker: the companion's map view (re3-thor-companion's HudView, GameState, MapData, GameMap,
  Progress, Weapons, copied to `com.re3thor.hud`) runs as a non-focusable `Presentation` on the
  Thor's bottom screen (display 4, 1240x1080), owned by `GameActivity`. `runtime/host/re3_hud.c`
  reads the same addresses re3hud.exe read (the lifted game keeps the exe's memory layout) and
  answers `NativeState.snapshot()` over JNI with re3hud's JSON line, polled every 66 ms. Map files
  go in the game folder: `mapdata.json`, `gamemap.json`, `items/*.png` (from the companion's `out/`,
  generated from the user's own game files). Checked live: room name, items left, player dot,
  health band, equipped handgun and ammo; the controller keeps focus, also after a tap.
  Long-press twice on the bottom screen clears the explored rooms.
- Testing aid: `/dev/input/event9` (Odin Controller) is writable from adb, so
  `sendevent` presses real buttons (`build/press.sh <code>`, A = 304). `input keyevent` is too
  short for the game to see.
  `RE3_SETHP=1` in re3.env holds Jill's health at the number in `hp.txt` in the game folder
  (testing the Caution / Danger displays; a grab can still kill her).
- Movies: `runtime/host/re3_movie.c` registers `CLSID_AMMultiMediaStream` and answers the
  objects the game uses (0x411DB0 open, 0x411BA0 sample, 0x411B30 update, 0x412010 copy):
  IAMMultiMediaStream (Initialize, AddMediaStream, OpenFile, GetFilterGraph, GetMediaStream,
  SetState, GetTime, Seek), the graph as IBasicAudio (put_Volume), IDirectDrawMediaStream
  (GetFormat, CreateSample) and IDirectDrawStreamSample (Update: waits for the frame's time on
  the stream clock, writes it into the game's 16/32-bit system-memory surface, drops frames more
  than one frame late). pl_mpeg decodes the MPEG-1 streams (zmovie/*.dat, 320x160, 30 fps, MP2
  sound); the sound goes to the mixer through `hle_audio_stream_*`, decoded 0.35 s ahead.
  Checked on the Thor: the title-loop movie at boot (431 frames in ~14.4 s), the title after it,
  the attract demo, and the 90 s opening movie on a new game. Sound confirmed by ear (movies and game).
  `RE3_MOVIETRACE=1` logs opens, states, seeks and frame counts.
- Frame rate (fire, explosions, busy rooms): the software rasteriser drew a heavy demo scene in
  53-58 ms (14-16 fps). `patches/pcrecomp-0002` (applied by the build) steps only the attributes a
  triangle uses, takes an affine path when the triangle has no perspective, unpacks texels with a
  multiply instead of a divide, and hands out 16-row strips to the workers from a shared counter
  instead of fixed bands (the main thread draws too). Now 15-23 ms for 1,100-1,500 triangles, so
  the game's 30 fps cap holds. `HLE_D3DFPS=1` also prints the time spent remaking textures and drawing.
  The build now also recompiles runtime files when a runtime header changes (a struct that changed
  shape in one object but not another drew a black screen).
- Fire and explosions still dropped to 23-25 fps. They draw few triangles but many pixels:
  1.2-3.6 million a frame (4-12 full-screen layers of 640x480), nearly all screen-space quads
  with no perspective, the texture times the colour, filtered, no depth, drawn as they are or
  blended SRCALPHA/INVSRCALPHA. `patches/pcrecomp-0007` draws such rows in a loop made for each
  filter and blend (no per-pixel state checks), and the commonest ones in 0..255 integers (two
  channels to a 64-bit multiply) instead of floats. A full-screen layer on the Thor's fast cores:
  opaque filtered 10.5 to 2.0 ns a pixel, blended filtered 15.0 to 3.9. Opaque layers come out
  identical; blended ones differ by at most one step in a channel. The same alley scene drew in
  11.3 ms before and 5.9 ms after. `HLE_D3DINT=0` turns the integer rows off (to compare), and
  `HLE_D3DFPS=1` now also lists the six commonest kinds of pixel in each scene.
- Hairline seams in the public app (backgrounds, the attract demo, the opening movie, the
  title's text), not in the Collection. Its setup writes a `bio3.ini` with only `[General]` when
  the copied folder has none, and two things followed from that. (1) The game reads `[Fullscreen]`
  Driver, Device, Width, Height and BPP at 0x404D30, and its mode picker (0x40458B) uses them only
  when Driver and Device both parse; otherwise it falls back to 640x480x16, which the rasteriser
  draws on its slow path. Device is the HAL device's GUID, its 16 bytes each written low digit
  first (`0ed36e48aa64fc1118f600000c0251e6`); `Driver=NULL` is the primary display. (2) With no
  `[Video]` section the game writes its defaults, among them `TextureAdjust=on` (0x405A90 reads
  it), a half-texel shift that makes every tile sample its neighbour's edge in this rasteriser:
  that is the seams. GOG's own `bio3.ini` has `TextureAdjust=off`. Checked on the Thor with the
  attract demo, which plays with no input: seams with it on, none with it off, the same with
  `HLE_D3DINT=0` (so not the integer rows). The app now writes both before each start
  (SetupActivity.applyPicture). `patches/pcrecomp-0008`: WritePrivateProfileStringA edits the key in
  place (ini_edit.h; it appended a section at each call, so the file grew every run and a changed
  value was never read back), ddraw reports a 32-bit desktop before the game sets a mode (it said
  16, unlike GetDeviceCaps), and the mode log names the guest function that set it.
- Attract demo never went back to the title: when the demo ends the game kills its task
  (0x4135E0: set the stop flag, signal the task's event, then spin at 0x41362B until the task's
  thread clears its handle). win32hle runs one guest thread at a time, and the spin made no call
  that gives the machine up, so the task thread never ran. pcrecomp's `generate.py` puts a
  `RECOMP_BACKEDGE()` (a yield every 65,536 loop jumps) before backward jumps, but the `lift32.py`
  path that `--all` uses did not: `patches/pcrecomp-0003` adds it there (`tools/lift.py` applies the
  patches before lifting). Checked on the Thor: title movie, title, demo, title movie, title, demo.
- Tracker: 20B (Cable Car Area, first visit) and 212 had no player dot: some of their doors miss the map's door icons. The companion's export_gamemap.py now gives a room the position of a placed room with the same floor and walls (20B = 70B). Eight more (118, 205, 301, 30A, 40C, 40E, 414, 415) were linked by their own room number but hidden because doors with no icon on the game's map raised their mean door error; they now keep the game's anchor when one door lands on an icon or at least 40% of the floor lands on the outline (all had 45-100%). Only 200/700 (the map entry has no anchor) show without a dot; 30D and 30F are not on the game's map.
- Tracker heartbeat now drawn as the game's status screen draws it (0x4DE470, updated by 0x45E4E0
  on the status object at 0xA35EE0): a 74-column monitor; a pen moves one column a frame (30 fps)
  from -32 to 80; a trail of 32 vertical lines <y, height> from the condition's waveform, the newest
  in the condition's colour and each older one darker by a per-channel step. Colours (6 x 6 bytes at
  0x530D6C) and waveforms (74 x 2 bytes through pointers at 0x530D90) are read from the running game
  over JNI (`NativeState.heartbeat()`), so the app carries no game data. The six conditions are the
  status function's (0x45E6D0): fine, caution, caution (orange), danger, poison (flag 0x200) and
  virus (flag 0x100, the sixth label in STMOJIU.TIM; drawn like poison). The sweep speed is the
  same for all; the waveforms differ.
- Widescreen: the game draws 4:3 (1024x768) and was shown 1440x1080 with blurred bars. `patches/pcrecomp-0004` adds `hle_screen_fit` (keep aspect, stretch, zoom); the host stretches over the whole 1920x1080 screen by default. `RE3_ASPECT=zoom` in re3.env fills the screen at 4:3 with top and bottom cut off, `RE3_ASPECT=4:3` brings the bars back.
- Tracker heartbeat checked on the Thor next to the game's own status screen: Caution (orange, HP 30) matches the game's colour and trace; Caution (yellow) and Danger (red) checked on the tracker.
- Tracker map: drag to move it, pinch to zoom, double-tap or the corner button to fill the whole bottom screen (status strip hidden). After a drag a follow button appears; going through a door also re-centres on Jill. Long-press still clears explored rooms. Built and installed; tried by the user on the Thor: works.
- Tracker explored rooms: the attract demo no longer counts (system flag 0x10000000 at 0xA5C880, set by the demo loader at 0x451887 after Pdemo0x.dat, tested by room loading at 0x42B0EF), and a new game clears them by itself: the snapshot now sends `demo` and `pickups` (set bits in both item-pickup sets, 0xA62038-0xA6207B); when the game is in stage 1 with no pickups after the tracked game had some, Progress clears. Checked on the Thor: from an empty map, two minutes of the title demo recorded nothing; with a played map, a new game on Easy cleared it and the tracker then showed only Dumpster Alley (10D).
- Saving went nowhere: saves/bu00.sav and bu10.sav (blank 128 KB cards, as in the GOG folder) were pushed over adb, so they belonged to the shell user and were read-only to the app; the game's open for writing failed. Fixed on the Thor by replacing them with app-owned copies (same bytes); the host now does the same at start (`own_saves` in re3_main.c) for any save file it cannot write. Installed.
- Tracker map per save: when a save file in saves/ changes, the tracker keeps a copy of the explored map under the fingerprint of the last in-play state (room, exact position, health, item pickup flags; the inventory is left out because an ink ribbon may be used up); whenever the state changes in play it looks for a copy matching it and brings it back. Copies live in the app's files/saves (200 kept). Checked on the Thor by the user: loading the 17:22 save brought back that save's map (100, 101, 10D). A first try after a game over didn't match while the lookup was limited to 3 s after leaving the title; it is no longer tied to that (installed).
- Soft reset: hold Select + Start for 2 s and the app starts again at the title screen (the game has no way back short of a game over). GameActivity closes the tracker (which saves its map), starts RestartActivity in its own process (`:restart`), and ends its process; RestartActivity waits for it to be gone and launches the game. Installed and checked on the Thor: the game is back about 0.3 s after the reset fires (then its usual start to the title); the user tried it several times.
- Tracker door locks: the game's door function (0x45B430) tests bit 0x80 of the door's lock byte (door data +0x0F), then flag group 9 (0xA620FC) bit `lock & 0x3F` (0x426AB0; set by 0x426A60 when unlocked). The key byte (+0x10) is an item id, 0xFE (unlocks from this side), 0xFF (locked from the other side) or 0 (an event opens it). The companion's export_mapdata.py now writes `lock`, `key` and the door's script conditions (`when`) into mapdata.json (39 lockable doors; otherwise identical to the previous export); the snapshot sends group 9. Every door of the explored rooms is marked on both maps: red while locked, blue when it opens (no lock, or unlocked); doors whose script conditions are false are left out. (First version marked only doors with a lock.) Installed and checked on the Thor: after loading the Warehouse save, the warehouse exit to 102 (lock 6, Warehouse Key) shows red on the game map; the save's map copy was brought back on the load. Blue (an unlocked door) not seen yet.
- Tracker door markers came in pairs: a doorway is in the door lists of both rooms it joins (their two markers land 0-9 map pixels apart, a few 11-21), and some rooms list a doorway more than once (set under different conditions, 0-9 px apart). Now one room's markers within 10 px are merged, then each is paired with the nearest marker of the other room's side; a merged marker is red if any part is locked. Separate doorways between the same two rooms (33-94 px apart) stay separate. Installed and checked on the Thor: one marker per doorway on Business Main Street and the rooms off it.
- Black top screen (seen once, after an install at 20:09): the game ran (its attract demo played) and its SurfaceView got frames, but SurfaceFlinger had the SurfaceView hidden. The window's own first frame failed (Adreno "UpdateCurrentBuffer: Map memory failed", then EGL_BAD_SURFACE, "Surface lost, forcing relayout"), and it failed again on every redraw (focus changes too). Earlier launches drew fine. GameActivity now watches for the window's first drawn frame (frame metrics); if none within 5 s while it has focus, it restarts through RestartActivity (at most twice, then gives up and opens the tracker). The tracker now opens after that first frame instead of together with the window. findDisplay skips private displays and prefers one that is on (Lime3DS keeps a hidden presentation display). Installed: the next launch drew normally (SurfaceView shown, opening text on the top screen) and the tracker opened after the first frame; the restart itself has not been needed yet.
- Tracker: the door from 103 to 105 is locked in the game but showed blue. It is a four-corner door (opcode 0x62), and rdt_scan.py read only its corners and target: its door data (the same as 0x61's, after the corners, so the lock byte is at script+37) was skipped. Now read: 9 of 37 four-corner doors are lockable (103/105 and 11E/120 lock 28, 106/107/121 lock 29, 621 to 60F lock 0); the new mapdata.json differs from the previous one only in those 9 doors. Pushed to the Thor; the tracker reads it when it opens. Checked: that door shows red.
- Tracker doors drawn like the game's map: MAP_U.MAP's door icons are 7x6 cells at v=248 of the map sheet, six shapes (short and long upright bars, short and long flat bars, two diagonals). export_gamemap.py now writes each room entry's `door_icons` (the icon's own pixels as rectangles); added to the existing gamemap.json (everything else identical, room names kept). Each merged doorway takes the icon within 6 map px (379 of 404 doors land on one), otherwise a 4x2 bar along the door area's longer side; drawn with a dark outline, at least about 0.9u thick when zoomed out. Colours now yellow (opens) and red (locked), as asked. The per-room map draws bars too. Installed and checked on the Thor (user: looks good): upright bars at the warehouse doors, diagonal ones on Business Main Street, and the 103 to 105 door red.
- Setup from the user's GOG folder (no PC tools needed): the launcher now opens SetupActivity. If the app's folder already has the game (ResidentEvil3.exe, Rofs1-15, zmovie) and the tracker's map files, it goes straight to the game. Otherwise it asks for the GOG folder (Android's folder picker, starting in Download), checks ResidentEvil3.exe against the SHA-256 of the exe the build was made from (gen/exe.sha256, written by lift.py, baked into BuildConfig), and copies the exe, Rofs1-15, bio3.ini, zmovie and the GOG saves (only if the app has no saves yet) into Android/data/com.re3thor.game/files, skipping files already there at the same size. It then makes mapdata.json, gamemap.json and the 134 item pictures on the device: a Java port of the companion's rdt_scan.py, export_mapdata.py, export_gamemap.py and the item export (checked on the PC against the Python: same JSON, every item picture pixel-identical); room names in an existing gamemap.json are kept. The Steam build is refused with its own message (its exe is wrapped in Enigma Protector). Tested on the Thor with the GOG folder copied to Download/RE3: 32 files (411 MB) checked, maps made in 1.5 s with room names kept, the game started with the tracker; saves untouched.
- Tracker Items page: a button at the map's top-left switches the bottom screen to Jill's slots (8-10, read 15 times a second as before), each with the game's item picture and its count (weapons and ammo always, other items when they stack); the equipped weapon is outlined. Installed; checked on the Thor.
- Tap-to-equip: a tap on a weapon on the Items page has the game equip it, no menu. Found with a debug watcher (since removed: a thread polled the equipped slot/item and Jill's routine bytes and logged the last game functions running, from g_cur_func): the item menu's handler 0x4DA600 only records the choice; the swap is what the status screen does on closing (0x45DCD0) and what the room script's equip command does in play (0x46BCD0): Jill's weapon byte (0xA5CC3A, low byte), the inventory block's equipped slot and item (+0x128/+0x129 of the block 0xA623E4 points to, 0xA62164), then 0x452620 and 0x452310 on Jill's work 0xA5CBF4 (the second loads the weapon model), then 0xA4CFC9 = 1. The tracker queues the request (NativeState.use); the game thread carries it out between frames from the controller poll in the message pump (re3_actions_poll, hle_call_guest under the machine lock) and reports it back in the snapshot's "act". Only while Jill's routine is 01 00 (control, not aiming: standing and moving both are); aiming (01 01) and anything else answers "Not now" on the cell. Seen in play and not yet named: 01 03, 01 04, 01 05. Tested on the Thor: eight switches between rifle, handgun, shotgun and magnum, standing and moving, the right model in Jill's hands each time; six taps while aiming refused.
- Tap-to-heal: a tap on a healing item on the Items page uses it, as the item menu's Use does (0x4DA80C, a jump table at 0x4DA9C4 by item 0x20-0x2A): each item heals by a share of max health (all, >>1 or >>2; the amount is a byte) and/or cures poison (clears 0x200 in Jill's flags at 0xA5CCC6); health is capped at max (0xA5CCC2), the amount is added to the healing total (0xA625FC, a ranking stat) and the slot is emptied, except item 0x2A, whose count goes down (refused at 0). 0x23 can't be used alone ("Can't use"); an item that would change nothing answers "No need". Same rule as equipping: only while the routine is 01 00. Tested on the Thor: health set to 60, a tap on the first aid spray brought it to 200 of 200, emptied the slot and raised the healing total from 100 to 300.
- Drag-to-combine: on the Items page an item dragged onto another is combined as the item menu's Combine does it, without the menu's pictures, sounds and messages. The pair is looked up in the game's combine table (0x52AF00, 8 bytes an entry: type, item a, item b, result, amount; read by 0x4DCB50), stack limits in the item table (0x52AC50, 4 bytes an item: kind, limit, -, slot flags). The menu decides in 0x4DAD10 (by type: 0 reload or merge up to the limit, 1 mix into the result, 3 load the other kind of rounds into an empty weapon, 4 grenade launcher rounds, loaded ones swapped back) and writes the slots in 0x4DB760 (by the outcome it left at +0x64); re3_hud.c's combine_now does both on the slots. When the weapon in hand changes kind (enhanced rounds), it is equipped again. Type 6 answers "Use menu"; the mine thrower and gunpowder (types 2 and 5) below. Refusals show on the slot dropped on: Full, Still loaded (the game won't change rounds in a loaded weapon), Can't combine, Not now. Tested on the Thor with items written into empty slots: shells into the shotgun (3 to 7, shells 10 to 6), again (Full), red herb onto green (mixed herb), shells onto the rifle (Can't combine), enhanced rounds into the empty equipped handgun (became 0x11 with 15, in Jill's hands), normal rounds onto it then (Still loaded), flame rounds onto a loaded grenade launcher (swapped: 5 flame loaded, 3 grenade rounds back), reloading tool onto gunpowder (Use menu). Inventory put back afterwards.
- Gunpowder on the Items page: the reloading tool dragged onto gunpowder (or the other way) and gunpowder onto grenade rounds make rounds as the menu does (0x4DAA70, 0x4DAF1C, 0x4DADFD; slots as 0x4DB760's cases 3 and 4). The yield is the entry's amount plus a bonus by batches already made of that kind (u16 counters at inventory +0x12C: handgun, shotgun, magnum, grenade; the rounds' kind from 0x530D08): table 0x52B330 (and 0x52B36C for type 5), up to 2 made +0, 5 +10%, 10 +30%, 20 +50%, more +70%, rounded at .5 for the tool; enhanced rounds get 0 / 10 / 10 / 30 / 50%; doubled while game-state bit 0x17 is set (0x100 in 0xA5C880: Easy; the game sets it from the save's flag bit 0x1F of 0xA61F60 at 0x450F63 and the other way at 0x45136C, and this save has Easy's start items); the counter goes up by one. The tool loses one use (its count, 250 to start); grenade rounds give 6, or all of them with the yield times count / 6. Once more than 6 handgun or shotgun batches are made the menu asks normal or enhanced; the enhanced recipe is the next table entry (0x4DB720 adds 8). The tracker answers ACT_CHOOSE with the two results and shows "Make which rounds?" with both pictures; a tap sends the combine again with the choice, a tap elsewhere cancels. Tested on the Thor (bit 0x17 set): tool onto gunpowder A, 30 handgun rounds (15 doubled), tool 250 to 249; gunpowder B onto the tool, 14 shells; handgun batches set to 7, the chooser came up, Enhanced gave 34 (15 + 10% rounded up, doubled), a tap outside cancelled, Normal at 8 made gave 40; 10 grenade rounds + gunpowder A gave 12 flame rounds, 4 grenade rounds left; gunpowder onto those 4 gave 8 flame rounds in their slot. Inventory and counters put back afterwards.
- Menu guard: Jill's routine stays 01 00 behind the status screen, map and item box, so a tap there would have gone through. Opening the status screen sets 0x01000000 in the game state (0xA5C880; at 0x42BD50, the map sets it too, both clear it on closing). re3_hud.c refuses any action ("Not now") while that bit is set and while any of the conditions the status key is checked against says no (0x42BCC6: 0x400 in the game state, 0x80 in 0xA57468, 0x10000000 in 0xA61F5C, a screen fade in 0xA628C4 by 0x424F40) or a sub-screen is about to open (0xA587A0/A1). Tested on the Thor: with the status screen open a tap on the rifle answered "Not now" and nothing changed. Cutscenes are expected to fall under the same conditions; not seen yet.
- Status screen pictures: the status screen keeps each slot's item picture and the EQUIP box's in VRAM and only reloads them when its work flag 0x40000000 (0xA35EF4) is set (0x45DD8B; the game sets it itself when slots shift, 0x4DEB46). Tap-to-equip left the old weapon's picture in EQUIP (with the new count); every action the tracker carries out now sets the flag. Tested on the Thor: shotgun, then Western Custom, equipped from the tracker; the status screen showed each in EQUIP and every slot's picture right.
- Mine thrower: reloading it (M.T. rounds onto it) goes as 0x4DAA70 does: only an empty thrower ("Still loaded"), and none of its mines may be out in the room (0x453820 counts them, six slots at Jill's work +0xB78; "Mines out"); then 0x453640 clears the mines' work, 0x454A50 makes their models again, and the rounds go in as type 0. Tested on the Thor with items written into empty slots: an empty thrower took 5 rounds; 3 more onto it then: "Still loaded". "Mines out" not seen yet (needs mines fired).
- Success and names: a green flash on the slot(s) when the game carries an action out; a long-press on a slot shows the item's name as the status screen finds it (0x42F290: an item that becomes another once a flag is set is named as that one; the name at 0x51AF10 plus the u16 offset at 0x51B7EC, in the game's text code: 0x00 space, 0x01 '.', 0x0C-0x15 digits, 0x1D-0x36 A-Z, 0x3D-0x56 a-z, 0x3A apostrophe, 0xEA and a byte for the ligatures of S.T.A.R.S., ended by a byte from 0xF0). NativeState.itemName. Tested on the Thor: Reloading Tool, Lighter.
- Rearranging: the game never reorders slots itself, and the only thing that ties an item to its slot is the equipped slot number (inventory +0x128), so moving items is a matter of swapping the 4-byte slots and making +0x128 follow the weapon (re3_hud.c swap_slots, sort_now); the status screen's pictures follow through the reload flag above. On the Items page a drag onto an empty slot moves the item, a drag onto an item with no combine recipe swaps the two (it used to answer "Can't combine"), and a Sort button orders the slots: weapons, ammo, healing items, gunpowder and the reloading tool, then the rest, by item number in each group (stable), empty slots last ("Already sorted" when nothing moves). Same rule as the other actions (Jill free, no menu open). Tested on the Thor: the equipped rifle moved from slot 1 to 10 and stayed in hand; shotgun dropped on the first aid box swapped them; Sort gave shotgun, rifle, spray, aid box, reloading tool, lighter, ink ribbon with the rifle still equipped, then "Already sorted"; two shots fired took the rifle from 65 to 63 in its new slot; the status screen showed the new order and the rifle in EQUIP. With ten slots of mixed weapons and ammo (acid rounds, handgun bullets, shotgun equipped, shells, grenade launcher, enhanced handgun bullets, spray, magnum bullets, handgun, flame rounds) Sort gave handgun, shotgun (still equipped), launcher, then handgun, magnum, shells, flame, acid, enhanced handgun, spray; on that order handgun bullets reloaded the handgun (10 to 15, 30 to 25), shells the shotgun (3 to 7), flame rounds swapped into the launcher (3 grenade rounds back), shells onto the handgun swapped places, and Sort put the weapons back in front.
- Spare ammo: the status strip counts the Western Custom's shells (0x17) as its spare ammo. Tested: 7 spare.
- Nemesis broke on his first attack: re3.log had `ICALL: unresolved VA 0x004A9990 from 0x004A7360` over a thousand times. 0x4A7360 calls an enemy's handlers through per-type tables (0x52DCEC, 0x52DD3C, 0x52DDDC, indexed by the work's byte +5); 0x4A9990 (987 bytes, type 7 of 0x52DCEC) is only reachable through that table, so pcrecomp's scan never lifted it (it had lifted a bogus function at 0x4A9C00 out of its middle instead) and the call did nothing. `patches/pcrecomp-0005` adds `--seed VA` to the lifter; `tools/lift.py` seeds 0x4A9990 and two more found the same way (every code pointer in the image's data that lands outside a lifted function, keeping the 16-byte-aligned ones after padding): 0x498CF0 and 0x43DD90. The rest are data or a C++ exception funclet (0x509300). The other unresolved call in the log, 0x4F609B from the CRT's initializer list, only installs the C++ unhandled-exception filter.
- Police station 2F on the tracker: MAP_U.MAP's police set holds 1F (entries 00-07, rooms 110-117) and 2F (08-0A, rooms 118-11A) in one picture, so the tracker drew both floors over each other and 2F's rooms were hidden under 1F's. The first room of each floor carries the map's frame (pieces 150+ sheet pixels tall), which marks where a floor starts; part 1's second table agrees (first floor 1, 2 floors; the stage-4 set: three floors, frames at 02, 05, 09). export_gamemap.py and MapExport write each room's `level` in such sets (the frame left out of the room's own drawing), and the tracker draws only the current room's floor and its doors. gamemap.json is now version 2; setup makes an older one again at the next start, keeping room names. Java and Python output checked identical.
- Room 200 (and 700, the same street later) on the tracker: its map entry (set 1, 00) has no anchor in MAP_U.MAP, so there was no player dot, and besides the street it holds three upper-layer pieces making a solid 284x102 block far from it, drawn as one huge room. The exporters now fit a missing anchor from the room's own doors (the shift that puts the most doors on the entry's door icons, at least two, averaged: 200's two doors to 201 land within about 3 px), and leave out of an entry any piece of 1500+ sheet pixels that none of its linked rooms' floor reaches (200's block; a 51x192 strip of 400/417's entry, not visible; the police frame strips). Every room now has a dot. gamemap.json version 3 (setup makes it again); Java and Python output identical.
- CONTROLS MODERN (asked for in a GitHub issue): the left stick moves Jill the way it points on screen, at once, with no turning first. The game is left as it is and still gets keys: while Jill stands or moves under control (routine 01 00 stand, 01 01 walk, 01 02 run, 01 03 step back, 01 04 turn, as seen in play with the pad trace; no menu or event, as for the tracker's actions) and the d-pad is not held, re3_pad.c sets her facing (work + 0x6E, 4096 a turn) to the stick's direction in the room and presses only Up, so walking, running (with run held), collision, stairs and doors are the game's own. The room direction comes from the camera on screen: the room's camera list (RDT RID, `[[0xA5C898] + 0x24]`, 0x20 bytes a camera as 0x4314B0 reads it: eye x y z at +4, target at +0x10, s32) by the camera number (0xA61FAA); up on the stick is eye-to-target on the floor, right is (dz, -dx) since y points down. The angle formula is the game's own "turn toward a point" (0x456020, used by 0x456080): -atan2(dz, dx) in 4096ths (ratan of dz/dx, +0x800 for dx < 0, negated). Across a camera cut the old camera's directions stay while the stick is held, until it is let go or turned more than 45 degrees, so Jill keeps her line. Aiming (01 05), menus, events and the d-pad stay tank controls. Tests on the Thor: allowing only 01 00 let go of the stick one frame after Jill started walking, so down became a step back and left/right tank turns; the pad trace then showed walking is 01 01 (the tracker's actions refuse it as "aiming", which it is not). With 01 00-01 04 allowed, tested in the first alley (10D): up, down, left and right each turned Jill to that way on screen at once and walked her there, walking staying MODERN; held down through the cut from camera 0 (0.89, 0.45) to camera 1 (-0.97, 0.22) she kept her line, and after letting go, down turned her to face camera 1. SCREEN (STRETCH, 4:3, ZOOM; pref aspect, RE3_ASPECT) was added to OPTIONS beside PICTURE for a user who asked to play without stretching; 4:3 checked on the title screen. OPTIONS has CONTROLS CLASSIC / MODERN (pref controls_modern, RE3_CONTROLS for the runtime); classic is the default. RE2 has both now (re2-recomp's notes).
- Tactical reload: B pressed while Jill aims (RB held, routine 01 05; no menu or event) tops the weapon in her hands up at once, mid-magazine (`re3_tactical_reload` in re3_hud.c, called from re3_pad.c on B's press). It does what the item menu's reload does (combine type 0 with the weapon first in the recipe, as the tracker's combine does): up to the weapon's limit (item info byte 1), from each matching ammo stack in slot order, a stack marked unlimited (flag bits 3) given without being used up, an emptied stack cleared. The mine thrower, the grenade launcher's round kinds (combine types 3 and 4) and unlimited weapons are left alone. B's own key is held back while she aims, so it doesn't also open the status screen or cancel. No reload animation: the rounds just move.
- Still to do: fire and explosion scenes in play, a longer play test (saves, room changes,
  item box, map), the remaining movies (ins01-09, endings).

Old next step (Windows, dropped): write the host (`main`, `native32_init/map/bind/call_guest`, manual lookups), fix or
leave out the failing runtime files, link, and boot the game to its title screen on Windows.
Fallback if clang can't carry native32: Visual Studio 2022 Build Tools (several GB).

## Stages

1. **Lift and run on Windows** (`native32`): recompile the exe to C, build for x86 Windows,
   link against the real DirectX. Proves the translation. Done when the game boots and plays
   R100–R10D like the original.
2. **Portable runtime** (`win32hle` on SDL2, still on Windows): replace DirectX, DirectShow and
   MSACM. Done when it runs without any Windows DirectX call.
3. **Android build on the PC**: compile the lifted C for ARM64 with the Android NDK, add the
   GLES/Vulkan renderer, SDL2 audio and gamepad, package an APK from the user's own copy and
   sideload it. Bottom screen: the tracker reads game state in-process and draws on display 4.
4. **On-device launcher** (optional, like FF8): pick the GOG folder or sign in to GOG, lift and
   compile on the Thor with a bundled clang.

The Steam release (app 4249120) is wrapped in Enigma Protector; this project will not remove
it, so it only supports the DRM-free GOG files.

## Risks

- 32-bit pointers: the lifted game assumes 4-byte pointers and its data at fixed addresses;
  pcrecomp's lifters keep guest memory as a flat 32-bit space, so this is handled by design,
  but every host call has to translate pointers.
- Direct3D 6 on GLES/Vulkan is new work (pcrecomp's `gpu3d` targets D3D11).
- Jump tables and table-only functions may need seeding (`--seed` in tools/lift.py; "ICALL: unresolved VA" in re3.log shows one).
- Timing: the PC port's frame pacing and the movies' A/V sync.

## Downloads needed (each asked for first)

- Stage 1: pcrecomp (~5.7 MB), Python packages capstone + pefile, a 32-bit C compiler
  (the llvm-mingw toolchain already here builds i686 Windows code).
- Stage 2: SDL2 (and SDL2_ttf if win32hle needs it), pl_mpeg.
- Stage 3: Android NDK (about 1 GB) and SDL2 for Android.
- Launcher icon: the game's own, from the user's GOG install. tools/game_icon.py (run at the end of build_android.sh) takes the 256 px PNG inside goggame-*.ico and writes an adaptive icon into build/gameres (game-derived, never committed): the round badge on a dark tile, inset 15 dp so every launcher shape keeps it whole. Gradle adds build/gameres and picks the icon through manifest placeholders; without it the APK has a drawn icon in res/ (the two screens with a heartbeat and the tracker map).
