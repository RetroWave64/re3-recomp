# re3-recomp

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

Resident Evil 3 (the 1999 PC release from GOG) recompiled to native ARM64 code as an Android
app, with a live tracker on the AYN Thor's bottom screen.

You need your own GOG copy of the game. Neither this repository nor its releases hold any of it:
the app recompiles your own exe on the device.

<p align="center">
  <img src="docs/images/dual-screen-main-hall.jpg" width="640"
       alt="The police station's Main Hall on the top screen; on the bottom screen the station map with Jill's position, the room name and items left, her condition and heartbeat, and the equipped assault rifle with its ammo">
</p>

## Install

1. Copy your GOG Resident Evil 3 folder (with `ResidentEvil3.exe`, `RE3_MERCE.exe`,
   `Rofs1-15.dat` and `zmovie`) to the device, for example to `Download/RE3`.
2. Install `re3-recomp-<version>-android-arm64.apk` from
   [Releases](https://github.com/RetroWave64/re3-recomp/releases) (arm64, Android 11 or newer).
3. Open "RE3 (builds on device)" and choose that folder. The app checks it is the GOG build,
   copies the game and recompiles it: about 3 minutes on the Thor, once. Leave about 2 GB free
   for setup; afterwards the app takes about 850 MB, and the copy in Download can be deleted.

The Steam release can't be used: its exe is copy-protected. A new release installs over the
old one and keeps your saves.

## What you get

- **The game** full screen on the top screen, with its movies and sound, and **The
  Mercenaries** too. Direct3D is drawn on the GPU, with models and effects at up to 3× the
  picture's size.
- **A tracker** on the bottom screen, read from the game as it runs:
  - the area's map: the rooms you've explored, Jill's position, the floor you're on, and
    doors in yellow (open) or red (locked). Drag, pinch, or double-tap for full screen.
  - each room's name and the items still in it
  - Jill's condition with the game's heartbeat, and the weapon in hand with its ammo
- **An Items page** (the button at the map's top-left): tap a weapon to equip it or a healing
  item to use it, drag one item onto another to combine them (reload, mix herbs, make rounds),
  Sort, and long-press for an item's name. It follows the game's own rules.
- **Modern controls** (optional): Jill moves the way the left stick points. **Tactical
  reload**: B while aiming tops up the weapon in hand.
- **One screen?** A mini-map in the game's corner, and touch controls while no controller is
  connected (the gear opens a layout editor).
- **Pause**: hold Select + Start for 1 s, or press Back, to go back to the menu or keep playing.

## Options

On the start screen, under OPTIONS:

| Option | Choices |
| --- | --- |
| PICTURE | 640x480 (default; cooler and steadier) or 1024x768 (sharper) |
| SCREEN | STRETCH (default), 4:3, ZOOM |
| RESOLUTION | ORIGINAL (default), 2×, 3×: models and effects only; backgrounds stay as made |
| CONTROLS | CLASSIC (default, tank controls) or MODERN; the d-pad is always classic |
| TRACKER | MAP (default), STATUS (laid out like the game's status screen), OFF |
| MINI MAP | AUTO (default: with no second screen), ON, OFF |
| TOUCH | AUTO (default: while no controller is connected), ON, OFF |
| PERFORMANCE | ON shows frames a second and frame times |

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

## Status

- Not yet played through to the end. Still to check: some later movies, the item box, and long
  sessions with many saves. The Mercenaries: one run played.
- Made for the AYN Thor and tested only on it (the GPU renderer also on a Mali-G57). A phone
  with one screen should work with the mini-map and touch controls, but that is untested.
- If something breaks, the log is in `Android/data/com.re3thor.game.ondevice/files/`
  (`re3.log`, `merce.log`; setup in `re3build.log`).

## More

- [CONTRIBUTING.md](CONTRIBUTING.md): reporting bugs and sending fixes (nothing from the game in
  issues or pull requests)
- [docs/building.md](docs/building.md): building the APK yourself
- [docs/fixes.md](docs/fixes.md): notable fixes, and the patches to pcrecomp
- [docs/feasibility.md](docs/feasibility.md): how the exe was studied, and what's left
- Room names: most from [evilresource.com](https://www.evilresource.com/resident-evil-3-nemesis/maps)'s
  maps

The code is MIT-licensed (LICENSE) and built on [pcrecomp](https://github.com/sp00nznet/pcrecomp)
(MIT). Not affiliated with or endorsed by Capcom. Resident Evil is a trademark of Capcom.
