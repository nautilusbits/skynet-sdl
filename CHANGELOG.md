# Changelog

Version in `CMakeLists.txt` (`project(... VERSION ...)`; the Android app
takes it from there). The C++ port counts 1.9.x until the final release:
each batch raises the patch number (1.9.1, 1.9.2, … 1.9.10, …). 2.0.0 is
the first C++ release on GitHub. The C# history is on branch `csharp`.

## 2.0.11

Performance (ENHANCED)
- Indoor maps skip robots and wrecks in rooms the eye cannot see, and
  their lamp shadows (MAP.214's corridor: 6 robots drawn instead of 18).
- Deathmatch: other players and bots cast lamp shadows only where their
  shadow can fall (7 bots at HIGH shadows: 6k draw calls instead of 27k).
- Lamp shadows cost less (RetroEng 1.1.2).

Fixes
- IMPROVED AI: hover tanks fly at the soldier and fight (#113); MAP.280's
  hung above the roofs. Beside other robots they fire the gun without a
  blast.
- The HK turns with the mouse at any frame rate (#110).
- CROUCH in the air no longer stops a jump; Tech Noir's gallery stairs
  (MAP.239) can be climbed (#107).
- Movies made of raw frames play, as the Russian Future Shock's intro
  (#109).
- Deathmatch: the heartbeat no longer sounds at full health.

Editor
- With View > Markers on, an arena's jeeps and HKs stand on their
  markers and a player model on every start point.

Debug overlay
- Draw calls and triangles are listed by scene, shadows, canvas and post.

Engine
- RetroEng 1.1.2.

## 2.0.10

Fixes
- The first start of another version deletes the old generated cache and
  makes it again (#112). Reflections kept the light of the version that
  captured them. Settings, saves and the editor's autosaves stay.

## 2.0.9

Performance (ENHANCED)
- Shadows cost less: at most 4 lamps cast shadows in an interior, lamp
  shadows use a cheaper filter, and the sun's and moon's shadows are kept
  while you walk or turn (MAP.230 at 1080p: 8.1 to 6.9 ms a frame while
  walking).
- The volumetric haze and ambient occlusion are drawn at a lower
  resolution; the night sky takes 4.3k triangles instead of 32.8k.

Fixes
- ENHANCED: small ruined interiors are no longer almost black; every
  interior keeps a little bounced light (Future Shock MAP.353).
- ENHANCED: the water's edges no longer break into big blocks at high
  resolutions, and objects above the water keep clean outlines.
- Fullscreen on Windows no longer shows the taskbar.

Console
- `renderer view normal|wireframe|unlit` draws the scene as wires or
  without lighting (not saved).

Engine
- RetroEng 1.1.1.

## 2.0.8

Fixes
- The jeep no longer freezes when a wheel falls under an overhang or it
  climbs a sloped mesh: a mesh the hull already touches blocks only if
  the car moves sideways deeper into it (DOS undoes the tick and would
  freeze too). Wheels no longer jump onto robots far above them; the
  crash sound no longer repeats while stuck.
- Debug overlay: the objective pointer counts every objective act, not
  only [M1] (mission 10's "no live source" was a false alarm).

## 2.0.7

Fixes
- arm64 (Android, macOS Apple Silicon): the soldier's position could turn
  NaN against long thin walls (FMA broke the engine's closest point).
  Fixed in RetroEng 1.0.7; the game also ignores any non-finite collision
  push (soldier, jeep, HK, robots).
- IMPROVED AI: a robot above you on a slope fires; its script now gets
  the 3D distance to your eye, as the gun does.
- ENHANCED: the map view (Tab) is drawn unlit and without haze, as DOS
  draws it; indoor corridors were black.
- ENHANCED: muzzle flashes lose their dark palette rim; distant additive
  flashes no longer show a fog-coloured card.

Engine
- RetroEng 1.0.7.

## 2.0.6

Engine
- RetroEng 1.0.5: a failed SDL assertion (Debug builds) is logged and
  ignored instead of opening a message box that could hide behind the
  window and freeze the game.

## 2.0.5

Fixes
- The start-up splash is stepped and closed on the main thread only. A
  Debug build froze at the intro movie on an SDL assertion box hidden
  behind the window; release builds pumped events off the main thread.

Editor
- Assets panel: the size slider wraps to its own line in a narrow panel;
  Ctrl+wheel works over any thumbnail.

Engine
- RetroEng 1.0.4.

## 2.0.4

Editor
- Assets panel: thumbnail size 24-256 px (slider, or Ctrl+wheel over the
  entries); from 96 px the entries show as tiles. The size is kept in the
  editor prefs.
- The panel's first open no longer stalls: at most 4 thumbnails are made
  per frame and the map's models load from one open archive.

Engine
- RetroEng 1.0.3.

## 2.0.3

A pass against the DOS code (SKYNET.EXE v1.01): ORIGINAL and CLASSIC
follow DOS wherever the port had drifted.

Vehicles
- The jeep drives on DOS's four wheels: rear pair drives, front pair
  steers, wheels catch ledges up to 60, bounce at a third (#103). ENHANCED
  keeps the softened view tilt.
- HK: turn rate with inertia capped at 90 deg/s, bank up to 22.5 deg,
  collision sphere 80.

Soldier and weapons
- Steps up to 25 (a jump for anything higher), follows the floor 25 down
  then falls; body top at 83; no walking while crouched. Deathmatch keeps
  the old step for its bots and arenas.
- Bullets fly at 4500 u/s and vanish past 6000; splash lands 0.375 s
  after impact, measured to the eye, with knockback; grenades no longer
  burst in mid-air; satchel 15.375 s.
- Head bob, recoil kick, per-weapon cooldown and switch lock, dry-click
  rate, pipe swing, look-key ramp.
- Low-health heartbeat; red flash while drowning.

World and robots
- Wall buttons answer within 60 units without aiming; Use no longer opens
  what DOS opens only by shooting; gates that start disabled wait for
  their chain; doorway exits go when their chain opens them.
- Arrival: one floor probe as in DOS.
- Rotators turn at DOS speed.
- CLASSIC walkers skip trail points and slide along walls; robot scripts
  run on DOS's animation frames; robots aim at the soldier's real eye
  height; DOS death and objective sounds; walker shapes from their
  records.
- A wreck steps on the hit that drains it, not on every hit.

## 2.0.2

Fixes
- Localized text past ASCII (Russian translations, Windows-1251 or
  CP866) draws again: briefings, radio messages, menus, HUD, LOCK; PRS
  lines no longer lose such letters at their ends (#94, #106).
- CLASSIC robots follow DOS more closely: HK bombers drop grenades within
  about 700 units (#97); HKs fly DOS's turn-and-overshoot model and the
  Flyer's rear turret fires (#98); walkers waiting in ambush stand still
  and silent (#100).
- IMPROVED AI: a robot next to or over the soldier hurts him with its
  legs, and a hover over him no longer jumps out of reach (#95).
- Robot hit pieces fly off the struck surface, as in DOS (#99).
- Future Shock mission 4 sewer exit lands inside the pipe (#102).
- A thrown satchel rests on the ground instead of half in it (#104).
- Doubled faces in models (mission 3 brick building) no longer flicker
  (#96).

ENHANCED
- Thin seams between props in the original data are welded (#101).

Engine
- RetroEng 1.0.2: a new voice reports position 0 until it is mixed;
  the game's own guard for #88 is gone.

## 2.0.1

Fixes
- Briefing videos no longer freeze their picture while the sound plays,
  e.g. after restarting one with BRIEFING several times (#88).
- Map objects whose data carries contact damage hurt the soldier, as in
  DOS: the level 8 rotors (#93), electric fences, some consoles.
- MAP.251 (no start marker) starts at its doorway, not on the roof.
- Deathmatch without cheats refuses `hurt` and `enemies` too.
- `whoami` prints the pilot name; a `--map`/`--mission` run is "Noname".

New
- ENHANCED OPTIONS: BLACK SKY gives both games a black night sky (#83).
- macOS builds (arm64 and x64) from GitHub Actions.

Docs and help
- `--help` links to docs/command-line.md and docs/console.md;
  `skynet-master --help` lists its options; the renderer help no longer
  mentions POINT CLOUD.

## 2.0.0

The first C++ release. The C# port ends at 1.8.0 (branch `csharp`); this
entry sums up 1.9.0-1.9.17 against it.

Rewrite and performance
- The game, the editor, the master server and the Android app are C++ on
  RetroEng 1.0.0, the project's own engine (public as RetroEng SDK 1.0.0).
  SDL3 is static inside the programs: no `SDL3.dll` ships.
- The main menu comes up in about a second. Preparing the maps on the
  first start is about 80 times faster (phone: ~100 s to 1.3 s).
- The level's static draws are kept in draw sets; flames, robots and
  sprites cost less to build each frame. The FPS counter counts presented
  frames; VSync offers only the modes the device supports.
- Packages: Windows x64, Linux x64 (glibc 2.28 or newer), Android arm64;
  the master server is a package of its own. Its protocol does not talk
  to 1.8.0 or older.
- Desktop: without data beside it the game asks for the SkyNET folder
  and remembers it (`--pick-data` asks again).
- Removed: the POINT CLOUD renderer and weather. ASCII and ENGRAVING stay.

ENHANCED look
- Brighter nights, thinner dusk haze.
- An interior could come up dark, without lamps or shadows, after a map
  change; fixed.
- The muzzle flash light sits at the gun and stays in front of walls
  (#80).
- Cheaper on mid-range GPUs: PARTICLES Low lights the air at quarter
  resolution, an interior at SHADOWS High shadows at most 8 lamps, only
  the soldier's own explosions cast shadows, robots far outdoors cast
  none.
- Only the shots DOS flashes flash; vehicle muzzle flares hidden; night
  stays black.

Editor
- Preview (F5): mouse look works, the game's console (`` ` ``), the
  player's key bindings, mouse sensitivity and inverted look.
- Inspect (F8) in Preview: robots, destructibles and triggers labelled
  in the view (health, damage, AI state, armed or spent, chain lines).
- Fire trigger (F6): starts Preview from the camera and sets the
  selected record off.
- Place: a plain description for every item, your own notes, filter by
  name, description or note; right-click Show in Assets, Find on this
  map, Place where the camera looks.
- Every panel row has a plain label and a tooltip; names instead of
  codes; angles in degrees. F1 opens help for the item under the
  pointer; Help > Keys lists every key.
- The Triggers panel is now Details' Trigger section. Box select in the
  Viewport. Autosave every 3 minutes, offered again on open. A view
  gizmo and a FLAT look for blocking out. A new default layout.
- Fixed: terrain edits were not saved; opening a level, applying a mod
  or starting Preview could close the editor; ImGui ID conflicts.
- MCP labels name markers and robot states.

Gameplay and DOS fixes
- Robot bolts fly DOS's range, not 1.1 s (#79); bullet blasts sit where
  DOS puts them (#81).
- IMPROVED drones attack at the soldier's height (#82); hovers without
  an attack token keep attack height (#91); mines look, slide along
  walls and sound once when armed (#84).
- Laser cannons hung from the ceiling aim down and fire (#89); turrets
  look from DOS's eye height, so MAP.283's hidden cannons fire.
- Walkers no longer step off raised catwalks (#87).
- The laser rifle's bolt aims at the robot under the crosshair (#92);
  its sight stays under the menus (#86).
- The MOUSE bars go six steps below DOS's slowest, and the view turns
  smoothly far from a map's origin (#85).
- Arrivals: the soldier stands on the floor on map entry; the fan exit
  from MAP.286 (#90) and MAP.286's start no longer put him inside a
  structure or on a roof.
- A tower's gun sees and fires over a ledge; IMPROVED robots shoot
  straight at the soldier; the RESTART MISSION box frees the mouse;
  hints and objectives name the pilot.
- Not fixed yet: #83 (black sky option), #88 (videos that do not
  start).

Android
- New signing key: 2.0.0 does not install over 1.8.0 or older. Back up
  your saves first (`Android/data/net.skynetport.skynet/files/saves/`;
  uninstalling deletes it), uninstall the old app once, install 2.0.0,
  then copy the saves back.
- First start: a dialog picks the game's folder, played in place (All
  files access) or copied into the app's storage; long-press the icon
  for Setup.
- Landscape only; an on-screen keyboard for name fields; the log in
  logcat.

## 1.9.17

- MAP.286's start (map 286, the door from MAP.281) stood the soldier on
  the roof: the arrival floor search took a ceiling's back for a floor;
  it now takes only floors, as DOS does. A test enters every map start
  and exit of every mission.
- `--rehash NAME` refreshes a demo's checks after an intended change.

## 1.9.16

- #89: laser cannons hung from the ceiling (MAP.281) could tilt their
  gun only a few degrees down; they now aim down at the soldier and
  fire.
- #92: the laser rifle's bolt, fired from the barrel, aimed at what lay
  behind a robot under the crosshair and missed; robots now count for
  the aim point, as in DOS.
- #87: walkers stepped off raised catwalks and walked on at their
  height; as in DOS they no longer step where no floor is in reach, and
  robots a save left in the air stand on the floor.

## 1.9.15

- Editor Preview: Inspect (Play > Inspect, F8; console `inspect`) shows
  the game's debug lines and labels in the view: robots (health, damage,
  AI state and script, distance), destructibles (HP, stage, drops, what
  they set off) and triggers (mode, armed/spent, chain lines). F8 frees
  the cursor for the window and pauses the game.
- Editor Fire trigger (F6) starts Preview from the camera and sets the
  selected record off in the running game; the log lines stay.
- Editor: offscreen runs no longer open panels as desktop windows.
- #90: the fan exit from MAP.286 put the player inside a structure on
  MAP.280; arrivals now look for the floor from above the marker as in
  DOS.

## 1.9.14

- Editor Preview (F5): mouse look did nothing (an invisible dock window
  took the mouse); it now turns the view.
- Editor Preview: the game's console on the ` key (god, give, noclip,
  difficulty, robotai and the other session commands); map N enters the
  edited instance of a map of this mission, mission/nextlevel point to
  Play-test.
- Editor Preview uses the player's game key bindings, mouse sensitivity
  and inverted look (read only).

## 1.9.13

- Packages 1.9.9-1.9.12 were built with RetroEng 69d8796 instead of the
  pinned faeae2e (the checkout was not updated with the lock). This one
  uses faeae2e, which fixes a renderer assert on MAP.283 among others.
  `build.cmd dist` now stops when the engine checkout differs from
  cmake/retroeng.lock.

## 1.9.12

- IMPROVED AI: flying robots without an attack token stayed too high to
  fire; they now keep attack height, and tokens go to the nearest robots
  (GitHub #91).
- Turrets look from DOS's eye height (0xF above the record, not 60), so
  the hidden laser cannons of MAP.283 fire once their covers open
  (GitHub #89). This also applies to CLASSIC.
- ENHANCED: the player's muzzle flash light sits at the gun and stays in
  front of walls (GitHub #80).

## 1.9.11

- Editor: terrain edits were never saved (the change check was inverted:
  untouched terrains were written, sculpted and painted ones skipped).
- Editor: Place lists every item with a plain description; your own
  notes (double-click or right-click) are kept in notes.json beside the
  preferences. Right-click: Show in Assets, Find on this map, Place where
  the camera looks. The filter searches names, descriptions and notes.
- Editor: the Triggers panel is now the Trigger section of Details.
- Editor: box select in the Viewport: drag from empty space, Shift adds,
  Ctrl removes; objects past the draw distance are skipped.
- Editor: autosave every 3 minutes (Preferences) to cache/autosave; a
  newer autosave is offered on open; File > Restore Autosave lists them.
- Editor: new default layout (Details takes the right column); saved
  layouts are kept, View > Reset layout applies the new one.

## 1.9.10

- Editor: every panel row has a plain label and a tooltip saying what it
  changes; names instead of codes for markers, robot states and trigger
  actions; angles in degrees and Height as world height (saved values
  stay in DOS units, untouched values exactly).
- Editor: F1 opens help for the item under the pointer, or its panel's
  page; Help > Keys lists every key.
- Editor: fixed ImGui ID conflicts (Terrain "Turn" and others); a test
  draws every panel and fails on a duplicate ID.
- Editor: a drag that does not change the stored value no longer adds an
  undo step; undecoded act values stay selectable.
- MCP: marker labels include the marker name; placed robot labels show
  the state name instead of "state N".

## 1.9.9

- Editor: opening a mission, map or arena, applying a mod, Discard on
  the unsaved-edits question, a new map, a Look change and F5 preview
  changed the level mid-frame; the frame then drew freed meshes and the
  editor closed. They now wait for the next frame.
- Editor: a view gizmo in the Viewport's corner shows the camera's axes;
  View > Look > FLAT draws the level untextured, shaded by slope, for
  blocking out.

## 1.9.8

- A map that loaded at the previous map's memory address kept that map's
  lights: an ENHANCED interior could come up dark, without lamps or
  their shadows.
- ENHANCED cheaper on mid GPUs: PARTICLES Low gets the quarter-resolution
  light in the air (an indoor corridor 18 → 8 ms of GPU time); an
  interior at SHADOWS High shadows at most 8 lamps; only the soldier's
  own explosions cast a shadow; outdoors robots past 2 000 units cast
  none.

## 1.9.7

- RetroEng faeae2e (SDK test11): draws without an index texture bind an
  array texture, as the shaders expect (a Vulkan validation error). Same
  pixels.

## 1.9.6

- On foot the soldier arrives standing on the floor, as in DOS: leaving
  a building no longer drops him onto the ground with a landing sound
  (up to 35 units on MAP.280). Mission starts sit 3.75 units lower;
  demos ns1/ns4 re-hashed.

## 1.9.5

- RetroEng a2fc901: an inset (pickup flash, laser scope) is clipped to
  the frame. On Vulkan in ENHANCED at 4:3 it was copied past the frame's
  edge and the GPU device was lost (a crash right after a pickup).

## 1.9.4

- RetroEng 560cf14 (SDK 1.0.0 test10): draw sets expand faster, and a
  frame with HUD draws no longer trips the draw-set check (a debug build
  stopped there; release lost only a shortcut). Same pixels, same speed.

## 1.9.3

- RetroEng 69d8796: SDL3 is the engine's own, SDL 3.5.0 with its patches,
  static inside the exes and `libmain.so`: no `SDL3.dll` / `libSDL3.so`
  ships. The first patch fixes Direct3D 12 drawing wrong or black textures
  and losing the device (error 554) on frames binding more than 2 048
  samplers. The log's start names the SDL that ran
  (`SDL 3.5.0 (RetroEng fixes 1)`), in the game and the editor.

## 1.9.2

- RetroEng 092754e (SDK 1.0.0 test8). The level's static draws are kept
  in draw sets: the dome, the world, the enhanced world with its
  replacement models and the movers; a frame records only what changed.
  Same pixels. Robots, sprites and flames stay immediate until the
  engine has a set_shapes edit and cheaper re-expansion of sets edited
  every frame.

## 1.9.1

- RetroEng cdbf809: a mod whose name or inner file name Windows cannot
  hold (`con.png`, `a./b`, `CONIN$`, `aux.txt`) is refused as "does not
  open" instead of half installing; the LAN/master UDP socket is not
  inherited by child processes.

## 1.9.0

First numbered C++ build (main was still reporting 1.8.0).
- C++ port on RetroEng 1.0 candidates; builds against the engine source
  or a RetroEng SDK (`SKYNET_RETROENG_SDK`).
- `build dist` packs Windows, Linux (cross-built with Zig) and Android;
  `skynet-master` ships as its own package; debug symbols go to a
  separate symbols zip.
- Master server ported to C++ (`skynet-master`), on the hardened RMS3 /
  RNT2 protocol (not compatible with older builds).
- Game data setup: on Android a first-start dialog (all-files access or
  a picked folder, played in place or copied); on Windows and Linux the
  folder is asked for and remembered (`--pick-data` changes it). The
  picked folder is the one holding `gamedata/` (and `shock/` for Future
  Shock).
- FUTURE SHOCK without its data shows the DOS message (POPUPFS1).
- First-start data generation about 80× faster (phone: ~100 s → 1.3 s).
- Android: on-screen keyboard for name fields, landscape only, log in
  logcat.
- FPS counter counts presented frames; VSync offers only the modes the
  device supports; the loop no longer spins ahead of the screen.
- Editor: CUI trial removed (ImGui stays); heightmap PNGs through the
  engine.
- Tests moved to doctest.
