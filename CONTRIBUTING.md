# Contributing

Thanks for wanting to help. Bug reports from other devices, fixes, tracker ideas and testing
later parts of the game are all welcome.

## The one rule: nothing from the game

This project only works because it ships no part of Resident Evil 3. Never commit, attach to
an issue or pull request, or upload anywhere:

- anything in `gen/`, `out/` or `build/` (the lifted C code, the built libraries, APKs made
  with the game in them)
- files from the game folder or made from it: the exe, `Rofs*.dat`, saves, map or item
  exports (`gamemap.json`, `mapdata.json`, item pictures), memory or texture dumps

`.gitignore` keeps the build folders out, but check `git status` before you commit.
Screenshots of the game running are fine in issues. Pull requests that add game data are
closed.

## Reporting a bug

Use the bug report form under Issues. The most useful things to include:

- the device and Android version
- which app: "RE3 (builds on device)" from the releases, or one you built
- what you were doing in the game (area, cutscene, menu) when it went wrong
- the log: `Android/data/<app>/files/re3.log` (`merce.log` for The Mercenaries), where
  `<app>` is `com.re3thor.game.ondevice` for the release APK and `com.re3thor.game` for your
  own build; for setup problems, `re3build.log` or `mercebuild.log` in the same folder

Lines starting `ICALL: unresolved VA` name game code the recompiler hasn't reached yet; they
are often the whole story.

## Building and changing it

[docs/building.md](docs/building.md) has the tools and steps.
Where things live:

- `tools/lift.py`: drives [pcrecomp](https://github.com/sp00nznet/pcrecomp) over the exe; the
  seed addresses (where lifting starts) are at its top
- `patches/`: fixes to pcrecomp, applied by the build (the software renderer is in 0002)
- `runtime/host/`: the game's host side: start-up, the tracker's view of the game's memory
  (`re3_hud.c`), pad, movies
- `android/`: the app: setup and start screens (`setup/`), the game activity, and the tracker
  on the second screen (`hud/`)
- `tools/build_android.sh`, `tools/build_ondevice.sh`: the two kinds of APK

Keep pull requests to one change, say what you tested on (device, which part of the game),
and keep the code style of the file you're in. By sending a pull request you agree to license
your change under the MIT license, like the rest of the project.

## Releases

Release APKs are signed with the project's key, so only the maintainer makes them. A public
APK you build yourself has the same app id but your own key, so Android won't install it over
the release one: uninstall that first. Uninstalling deletes the app's saves (Android keeps
them in the app's folder), so back up `Android/data/com.re3thor.game.ondevice/files/saves`
before you do.
