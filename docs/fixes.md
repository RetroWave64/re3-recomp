# Fixes

Notable problems found and fixed, with the patches that fix them. Each release's notes list what
changed in it.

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
