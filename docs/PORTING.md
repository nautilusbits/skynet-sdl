# SkyNET port to C++: progress

The C# tree (`../skynet-sdl/src`) is ported project by project to `skynet::*`
libraries on the C++ RetroEngine. Tests (doctest) live in `tests/` and
print `all skynet tests passed`.

| C# project | C++ library | Status |
| --- | --- | --- |
| SkyNet.Formats | `skynet_formats` | done: parsers and tests |
| SkyNet.Data | `skynet_data` | done: tables, schemas, mods, robots, tests |
| SkyNet.Game | `skynet_game` | done: the world, the campaign, deathmatch, the menus, the enhanced look, the mods and the hi-res texture pipeline, with tests |
| SkyNet.App | `skynet` executable | done: title and menus, both games' campaigns (SkyNET and Future Shock), saves, demos, deathmatch in a window, the developer console, the editor link and the headless tools (including `--gen-hires`/`--gen-relief`/`--gen-materials`); the frame is caught by the simulation and built on the frame-build thread (`--threads split`, the default) or on one thread (`--threads single`, `--capture`) |
| SkyNet.Edit | `skynetedit.exe` | done: the editor's data model, the window and its view target, the panels, the gizmos, placement and the batch automation, the trigger graph window, the terrain toolbar and modes, the New Map/New Mission windows, the viewers, the tables and the Assets panel's own frame, and MCP (see below) |
| SkyNet.Upscale | `skynet_upscale` | done: `TexturePipeline` with tests; PNG writer, child process, Real-ESRGAN install and upscaler now RetroEng's (`encode_png`, `ChildProcess`, `ToolInstall`, `EsrganTool`) |
| SkyNet.Android | `android/` Gradle project | done: the game as `libmain.so` in `app-debug.apk` (arm64-v8a by default), data in the app's external files folder; the editor is not packaged |

## Building

The game's executable is `skynet-sdl` (`skynet-sdl.exe` on Windows), as the C#
port's is: the game sits in a SkyNET folder beside the original DOS
`SKYNET.EXE`, and a build must not overwrite it. The CMake target is still
named `skynet`; only the file it writes carries the `-sdl` suffix.

How to build: `docs/building.md`; the APK: `android/README.md`.

## SkyNet.Game

Ported so far:

- C# 0.38–1.1.0 deltas: the start-up splash (`AppHost.Splash.cs`,
  `TitleArt::splash` on the engine's `SplashWindow`, the main window
  `Deferred` until eight frames land), DISPLAY's **HUD ART** row with the
  640 × 480 set as the default and the version-2 settings migration, **UI
  SCALE** (`UiMetrics`/`UiScale`, the MODERN HUD's unit, status lines,
  console pixel and the below-4:3 field of view), scenery and dropped sprites
  at DOS's 1:1 scale (the bake tool is version 2, so maps re-bake once), the
  indoor `SpriteFloor` under a sprite model (0.39/0.39.1), bullet impact puffs
  on robots and machines for the player's, remote and robots' shots (1.1.0
  #8), laser and rocket models unlit so the enhanced look casts no shadow
  from them (1.1.0 #4), dialogs kept below the title's menu bar (1.1.0), the
  debug overlay's GPU memory from `Renderer::Memory` (0.32/0.45.1), and the
  engine's `HdPixels::Released` hand-off with `ModContent::handed`
  (`trim_handed` at each map load), so a load's HD pixels go once uploaded.

- GAMEPLAY (C# 0.45, `Menu/GameplayScreen`): DETAIL's button over DOS's
  RESOLUTION pair opens the port's own screen, whose ROBOT AI row flips
  CLASSIC / IMPROVED (hinted as "ROBOTS AS IN DOS" / "ROBOTS MOVE AND AIM
  SMARTER") and is applied at once. Test in `tests/ui/menu_tests.cpp`; the
  screen's HD-textures hint arrives with `Mods/HdDetail`, which DETAIL's third
  line describes.

- The automap (C# 0.45): `AutomapSeen` (the map's records the player has seen,
  wiped on a map change and by `clearautomap`, kept in save format 9),
  `AutomapIndex` (the map's non-actor meshes, marked seen by what the frame's
  view holds within the far clip, shown in the 5 x 5 cells round the eye),
  `AutomapLight` (DOS's one directional light and its shade rows),
  `AutomapCamera` (the kept eye, an orbit offset and the zoom, in DOS's
  2048-to-a-turn units), `AutomapScreen` (the seven-button bar) and
  `AutomapView` (MAPGRID.IMG between the two bar images, the 3D in that window
  with no haze, ARROW.3D under the kept eye). Tab opens it on a campaign map
  (not in a deathmatch) and pauses the game; Esc, Tab or EXIT closes it, and the
  console's `automap` opens it too (`Automap`, or `No automap here (a campaign
  map being played)`). Tests in `tests/render/automap_tests.cpp`.

  One deviation from the C# port: its view aims the soldier's way with the
  camera's own pitch, which in this engine leaves the kept eye outside the
  inset's frame, so the port looks at the kept eye instead and the arrow sits at
  the centre rather than a little below it.

- A nav mesh of the map's static collision (C# 0.43/0.46, `Navigation`):
  `NavAgent`/`NavBuild` (the body's radius, height, step and slope, and the
  cells: 8 x 4 u for the soldier, 16 x 4 for the jeep and the big walkers),
  `recast::bake` (Recast's tiled build — 64-cell tiles, watershed regions,
  eroded by the radius — then Detour tiles joined in (x, z) order, so a bake is
  the same on every run, with Recast's diagnostics in the log through an
  `rcContext`), `NavMesh` (build, the FNV-1a source hash a cached mesh must
  match, `is_for`, save/load, `outlines` for a debug view), `NavQuery`
  (nearest, `find_path` with the partial result and its string-pulled corners,
  `raycast`), `NavCache` (a bake slower than 300 ms kept under
  `<cache>/nav/<name>.nav`) and `nav_agents` (soldier, jeep, walker,
  terminator, big walker). Recast/Detour come from
  `recastnavigation` v1.6.0 through FetchContent; only its two source folders
  are compiled (its own CMake wants a CMake older than 4 allows). Tests in
  `tests/world/navigation_tests.cpp` (a floor bakes, points snap onto it, a path
  crosses it, a wall splits it, a saved mesh comes back equal).

  ROBOT AI IMPROVED uses it (0.46): `RobotNav` bakes one mesh per robot body
  (walker, terminator, big walker) over the tiles within 2 048 u of those
  robots' starts and the soldier's, once per map — set up at the level's entry,
  or when the setting is applied to a map already in; CLASSIC never builds one.
  `Enemy::steer` (a port of `Enemy.Nav.cs`) keeps a path of string-pulled
  corners to the goal, replanning when the goal moves 100 u, every 1.5 s or
  when the robot is 120 u off its leg; a walker heads for the next corner (the
  drop probe shortened to it, the shoulder probes narrowed to the body's) and
  holds at a partial path's end. Off the mesh, without a path, or past its end,
  it walks straight at the goal as before.

  The deathmatch's bots walk one too (0.43): `DmNav` bakes the arena's mesh
  for the soldier over the tiles round its spots (spawns, items, vehicles) and
  a 2 048 u margin, cached as `skynet-MAP.605`; a bot's brain plans its path
  the same way (`BotPath::toward`/`next_corner`, replanning when the goal
  moves 100 u, every 1.5 s or 120 u off its leg). A bot also drives the arena's jeep and HK
  (`BotRide`, 0.49): the campaign's `VehicleController` fed a stick and keys as
  a human's, the jeep following its own (wider) mesh with a pursuit point and
  speed caps for the turn radius, the next corner and the goal, feelers for
  what the mesh does not hold, a back-out spell when it jams and a wedge out of
  a corner it cannot take; the HK flying the highest ground under and ahead
  plus 300 u, climbing over what blocks it or going round at the ceiling, and
  landing before its driver climbs out. The brain weighs a ride once a second
  (`BotBrain::decide`, per skill), walks to the vehicle's side, takes the
  server's seat, orbits a target it can see, rams one on foot (the jeep's
  `Ramming` with the other players as targets) and fires the vehicle's gun and
  its rockets from the energy pool; the hull gone, a jam it cannot leave or a
  target it cannot reach, it climbs out (an HK lands first) and walks. `DmNavLines` draws it: the
  console's `navmesh on` (the campaign's `navmesh on` in a mission, "navmesh
  on (the walkers' meshes and paths)"; the arena's, "navmesh: on (the bots' mesh
  and paths)") outlines every polygon and draws each robot's or bot's path ahead
  in red, unfogged, 6 u over the ground.

  Two differences from the C# port: its Detour mesh is saved in DotRecast's
  "mesh set" format, which the C++ Detour does not write, so the port saves the
  tiles' own blobs; and the bake's box gets headroom above and below the
  collision (a flat map would otherwise leave Recast's heightfield no room).

- Render interpolation (C# 0.41, `interpolation`): what moves is drawn
  between the last two ticks' poses at the frame's alpha, so a 60 Hz simulation
  looks smooth on a faster display, and a move past 256 u in one tick (a
  teleport, a respawn) is drawn where it ends instead of sweeping across. The
  simulation keeps the previous pose (`keep_pose`, at a tick's start) and never
  reads it back: the robots (`Enemy::drawn_root`, every part gliding by the same
  rigid step), the wreck parts (`WreckPart::world_at`, angles lerped), the shots
  (`Projectile::drawn_at`, its own 4 096 u guard), the impact pieces and a
  level's movers (`LevelBehaviour::keep_poses` with `try_get_pose(offset, alpha,
  pose)`: a slide or a swing glides, a rotator turns the short way round at
  DOS's 2048 units a turn, a jump's mover does not) all glide; the angles turn
  the short way round too.
  Tests in `tests/render/interpolation_tests.cpp`. A frozen run is unaffected (alpha 1
  is the tick's own pose), so the look regression shots stay byte-identical —
  checked with two `--freeze` runs of MAP.210 (the same md5).

- The load's first seconds in the log (the engine's `LoadHitches`): a map's entry starts a
  ten-second window; each frame longer than 33 ms is a hitch, and what a frame
  built on first use (a robot's mesh, the sprite models and their meshes, the
  gun in hand's, a segment's replacement, a mod's `glb`) is charged to it from
  any thread. The report lists the longest hitches with their causes and the
  first-use builds. The port's own MAP.210 run: *"MAP.210, the first 10 s: 4780
  frames, 3 over 33 ms (worst 153 ms); 153 ms at 0.2 s; ... built on first use:
  robot mesh 7x 1 ms, sprite models read 1x 1 ms, sprite-model mesh 2x 0 ms,
  glb read 11x 0 ms, robot glb read 7x 0 ms"*.

- A mod model's levels of detail' settings (C# 0.48, `lod_settings`): the
  screen-height thresholds and the hysteresis band a switch must clear, the
  sidecar's `lod` (`{"screen": [...], "hysteresis": ...}` or `"off"`, refused
  when the thresholds do not descend or the band is too wide), the robot
  template's `NAME.robot.json` holding only `lod`, and `LodView` (the
  screen-height fraction a thing covers from the eye). A sidecar with `lod`
  no longer fails to load. Tests in `tests/assets/lod_tests.cpp`.

- A mod model's levels of detail (C# 0.48): `lod_settings` (the thresholds and
  the hysteresis band, the sidecar's `lod`, the robot template's
  `NAME.robot.json`, and the screen-height fraction a thing covers), `LodMesh`
  (a static model's `NAME.lodN.glb` levels placed alike and picked per frame,
  each its own mesh so one level's draws still instance) and `AnimatedLods` (a
  skinned model's levels merged onto its own skeleton by joint name, their
  parts drawn in place of the main ones; a level with another skeleton, or one
  that does not read, ends the list). Wired: a prop's replacements and stages,
  the sprite models (static per seed, animated by parts) and the robots'
  templates (`NAME.robot.lodN.glb`, picked from the level's eye). A model
  without levels loads exactly as before. Tests in `tests/assets/lod_tests.cpp` and
  `tests/assets/mods_tests.cpp` (`model_lods_test`); checked in play that a sprite
  model with a `lod1` file reports two levels and switches to level 1 as the
  eye moves away.

- DETAIL's HD texture size and the caches the memory work needs (C#
  0.42/0.47): `hd_detail` (a box filter over four kinds of texels: colour
  averaged in linear light weighted by alpha, opaque colour at alpha 255,
  plain data, normals made unit again; each side divided by 4 at LOW and 2 at
  MED, never past a whole scale of the record), `ScopedCache` (a map's GPU
  objects, built on first use and forgotten when its scope goes) and
  `KeptBudget` (now `retroeng::UseLru`: what the current map and the one just left use stays, the rest
  least recently used first within a byte budget) and `KeptSurfaces` (a mod's
  surfaces kept on the GPU across maps: `GameContext` owns one, the app calls
  `before_map()` after the old map's scope goes and `trim()` once the map is
  built, and the level's replacements, the robots, the drops, the gun in hand
  and the cockpits take it). `ModContent::use_detail` takes DETAIL at a map's
  entry and drops the decoded HD textures when it changes; the textures and a
  mod's surfaces are shrunk as they are decoded. Tests in
  `tests/assets/mod_cache_tests.cpp`. Verified in play: with `pickup-models` mounted,
  MAP.210's sprite models are 5 kept surfaces, and entering the map again reuses
  all five (no spare taken, the same frames drawn).

- The enhanced look's skies (C# 0.44): `SunsetSky`/`SunsetTable` (the dusk
  maps' sphere round the eye, its glow on the dome's bright side, the haze the
  terrain fades into) and `StarrySky`/`NightSkyTable` (the DOS stars brightened
  and crowded, the Milky Way, the near side of the moon from the embedded LRO
  grey with its halo, the thin night deck), each read from its mod table
  (`tables/skies.json`, `tables/night_skies.json`; a decade's first map covers
  the decade, an exact map's row wins). `LookLighting::for_level` now carries
  the map's own deck, and `Level` draws the dusk sphere in place of the DOS dome
  and the night sky in place of the DOS stars and moon quad. Tests in
  `tests/render/sky_tests.cpp`; `assets/sky/moon_near_side.gray` is embedded by
  `cmake/embed_sky.cmake`.

- `SpriteRules` and `IndoorShading` (the room's ambient plus its variant-2
  lights, each vertex shaded by Godot's falloff and turned into the nearest
  HAZE.000 row), with tests in `tests/render/indoor_shading_tests.cpp`.
- Audio: SoundIds, SoundEvent, SoundBank, SoundMods, MusicTracks, Instruments,
  MidiSynth, MusicPlayer, WavWriter, PlayerSounds, RainHiss, Thunder,
  WeatherSound, WindHowl, with tests.
- The world on the renderer: `TextureStore` (TEXTURE.NNN records as index
  textures, animated frames, opaque index 0, HD and material hooks),
  `ModelMesh` (faces grouped by texture word, flat colours, corner normals),
  `StaticBatch` (placed surfaces merged per texture) and `Terrain` (the WLD
  ground as one atlas-textured mesh in chunks), with CPU-side tests in
  `tests/world/level_tests.cpp`.
- Water: `WaterLevel` (marker 103/104 surface, glide, acts), `WaterLook`
  (HAZE row remap and the fitted surface/underwater blends from SKYNTWTR.COL)
  and `WaterBreath` (splash, bubbles, 12 s breath, drowning), with tests in
  `tests/world/water_tests.cpp`.
- `LevelCollision`: the WLD ground heightfield and placed variant-1 meshes as
  a `CollisionWorld`, with the map's placement matrix, and `from_block` over a
  baked `MapBlock` (its collision triangles and ground, with the dynamic
  entities left out), tests in `tests/world/collision_tests.cpp`.
- `PlayerStart`: the map's spawn (marker 0's feet and the yaw toward the
  nearest marker 1), the doorway marker sets, and the clear-spawn ring search,
  with tests in `tests/world/player_start_tests.cpp`.
- The weapons foundation: `Damage`/`IDamageable`/`DamageTargets` (blast
  strength curve, sphere picking), `WeaponTable` (the DOS 26 weapons, 25 ammo
  types and 13 pools, DOS defaults and the data tables), and `Inventory`
  (ownership, pools, the select/cycle ring, fire and throw timers), with tests in
  `tests/gameplay/weapons_tests.cpp`.
- `Difficulty` (the four multipliers, DOS defaults and the mods' table),
  `TickWindow` (the 5x5 map-grid AI sweep), `RobotAnims` (a script's animation
  blocks by role), `AisBrain` (the AIS script VM, the animation stepper and its
  frame events), `EnemyModels` (a robot .3D's frames, feet, bounds and tips,
  from MDMDENMS/MDMDOBJS) and `EnemyPart` (a robot's segments and their local
  placement), with tests in `tests/gameplay/enemies_tests.cpp`.
- `Enemy` (one robot: the model tree and its bounds, perception and the brain's
  frame events, walker/flyer/tank movement with slopes and drops, turret and
  machine aim, firing, kamikaze and traps, damage, the death act and the
  death-blast curve) and `Wreckage` (the death parts thrown with gravity, spin
  and the 2000-unit fuse), with tests in `tests/gameplay/enemies_tests.cpp`. The port
  takes the level facade it needs as `EnemyContext` instead of the C# `Robots`
  container (which joins with `Robots`); `Robots::NewRng` returns the shared
  generator, so one `rng()` covers it.
- ROBOT AI: `RobotAi` (Classic or Improved, with `robot_ai_word` and the
  case-insensitive `parse_robot_ai`), the menu's `robotAi` setting, the
  `--robot-ai` switch, the console's `robotai` command, the campaign demo's
  `robot ai` field and `!robotai` event, and `TickWindow::contains_improved`
  (the sweep widened to 3200 units). `Enemy.Improved.cs` is ported in
  `src/gameplay/enemies/enemy_improved.cpp`: the remembered sighting and search
  round the soldier, the walker's obstacle follow and back-off (the `Unstuck`
  counter), keeping apart from other robots, the flyer's swept hull with
  look-ahead, avoid and climb, and the clear-shot rule for every shot; DOS's
  states, scripts and weapons stay, and Classic never enters the code.
- NIGHT MOON: `NightMoon` (FUN_0013a132/FUN_0013a1e7/FUN_0013a210: shown on
  the night outdoor maps, the 15-pixel crosshair hit, "OW!" in colour 8, the
  25th hit's fall in DOS 16.16 fixed point to below the horizon), wired through
  `WeaponSystem::moon` (a pull with nothing under the crosshair; the gun and
  the vehicles' guns, not the thrown items) and the `Level::moon` pointer with
  `LevelFrame::moon_way` (the quad follows the fall), with the console's
  `moon [hit|fall|reset]`. `ISessionListener::status(text, colour)` feeds the
  HUD.
- `MissionProgress` (the mission's objective counter, briefing texts and hints,
  save/restore), `ActRules` (the act table as data: kinds, fire edges, the
  mover and water tables and their parameters) and `BehaviourModel` (MAP
  record classification: node kinds, placement, chain links, stages, dynamic
  and switch tests), `IBehaviourListener` with `EffectLog` (the events the
  level raises, and their trigger-graph vocabulary) and `DynamicColliders`
  (posed and staged entity triangles out of the static grid), with tests in
  `tests/world/behaviour_tests.cpp`.
- `PathVehicle`/`PathVehicles` with `IPathHost` (DOS AI state 11: a machine
  driving a marker path at its segment speeds, the path's end fired through the
  level, TICKWNDW's always-active convoy ticks, save/restore), with tests in
  `tests/gameplay/enemies_tests.cpp`.
- `LevelBehaviour` (the whole entity logic of a level: state/act/link bytes,
  `ObjFlipLink` chains and cues, movers and lifts, gates and proximity chains,
  walk-on pads, switches and doorways, lights, relays, spawns, water,
  destructibles and wrecks, demolition, path vehicles, and the snapshot/hash/
  restore of all of it), with tests in `tests/world/behaviour_tests.cpp`.
- `Projectile` (a shot in flight and DOS's two-thirds bounce), the cosmetic
  `Effect`/`BlastCloud`/`BulletPuff`/`ImpactFlash` records and `ImpactPieces`
  (the DOS spark and fragment pool, its types from the impact_pieces table, the
  fall, wall slide and expiry), with tests in `tests/gameplay/weapons_tests.cpp`.
- `WeaponSystem` (the soldier's guns in the world: selections and the two
  triggers, hitscan/melee/bolt/gravity shots, the aim bit, remote and robot
  fire, the pipe, bounces, blasts with line of sight, impact puffs, sparks,
  effect sprites and the rocket eye; `IWeaponMount` for vehicles), with tests in
  `tests/gameplay/weapons_tests.cpp`. The C# `Prof.Zone` wrapper is left out (no
  profiler in the port); `WeaponInput::throw_item` is C# `Throw`.
- `ViewModelAnimation` (the held gun's frame clock: the shot cycle timed to the
  cooldown, the scanner's sweep, the throw dip), `ViewModelState` and
  `ViewModelLayout` (the gun's screen rectangle over the DOS panel),
  `ViewModelPose`, and `ViewModel` itself (WEAPONnn.CFA from MDMDIMGS.BSA or
  MDMDHRES.BSA, the hi-res set falling back per file, hooked to the weapon
  system's shots and throws), with `hud/hud_layout.h`'s panel geometry and
  tests in `tests/gameplay/weapons_tests.cpp`. `src/app/main.cpp` draws it before the
  panel; `--hires-hud` loads the hi-res set.
- `PlayerController` (the soldier on foot: the keys' acceleration to walk/run
  and strafe caps, gravity, the jump, the 40-degree slope rule, move-and-slide
  with crease sliding and the floor snap, stair stepping, crouch, noclip, fall
  damage, the anti-wedge, the two-tick view glide, and the water scales of
  `PlayerController.Water.cs`: wading and submerging), with tests in
  `tests/gameplay/player_tests.cpp`.
- `MissionTable` (the campaign's rows: SkyNET's eight missions and Future
  Shock's seventeen, the number/index/start-map lookups, `for_map`'s same-decade
  rule and `after`) and `Soldier` (the player's health and armour: the 82/65536
  wear per hit, `(1 - armour) * points`, the pained and silent sounds, the
  remote diversion, God, the medkit's percentage and the armour pickups), with
  tests in `tests/gameplay/vehicles_tests.cpp`.
- The rest of Campaign, headless: `PickupTable` (the DOS item table with the
  mods' `tables/items.json` over it), `DestructionTable` (the destroy type's
  effects, sound and drop), `TorpedoRide` (mission 5's flight), `MissionStats`
  (the mission and career counters and the STATISTICS page), `MissionFile` and
  `MissionGenerator` (the generated world: instances, exits, markers, music and
  vehicle, the next mission and the torpedo, a briefing), `Pilot`,
  `SaveGame`/`SaveFile`/`SaveSlots` (the port's own save, format 8, with each
  visited map's behaviour, pickups, robots and loops), and `GameSession` (the
  headless campaign: mission start and restart, map entry and reload with the
  other maps' state, pickups and drops, water and breath, exits and the
  torpedo ride, the end screen and the save/load; its parts are classes of
  their own, listed in `game_session.h`). `CampaignControls` is the
  input side (the actions and their defaults, the weapon keys) and `PlayScript`
  the scripted play. Tests in `tests/gameplay/campaign_tests.cpp`: the item table and
  its mod rows, the controls' ids and weapon input, the script parser, and
  (with SKYNET_TEST_DATA) mission 1 starting, ticking, saving and loading back
  where it stood.
- `VehicleModes` (the mission's ride: `PlayerMode` to Jeep/HK, Future Shock's
  exact start map only, the HUD's `HudVehicle`), `Hull` (the jeep's 1000 and
  the HK's 1500 points, the ARMOR bar's fraction, the centre and radius, the
  soldier dying with the hull, remote hits), `Ramming` (the post-move ram box,
  `floor(v/2)` damage, the 0.3 s rearm, the bounced/stopped/drove-through
  outcomes and the breakable records' owned triangles), `VehicleGuns` (the jeep
  24/25 and HK 21/22 records as DOS 0x1257a4 picks them, the alternating
  barrels, the energy pool's 300/s regen firing or not, no overheat),
  `MapBorder` (marker pairs 30-39 as the map's fence, the undo-and-stop clamp,
  the refuge rule and the edge hint, at the map's extent too and only inside
  one box) and `VehicleController` (the jeep's drive at DOS gravity 392, the
  throttle while rolling back, the pedals' dip and the wheel's lean of the
  view, no shake, the engine pitch, no snap-down off edges, no ramp launch,
  the tilt from the ground below while hopping, the late-latched mouse view
  (#51), turret and wall bounce, the HK's hover and ceiling clamp, the
  cockpit's model, offset and world transform), with tests in
  `tests/gameplay/vehicles_tests.cpp` and `tests/gameplay/jeep_tests.cpp`; `VehicleRig` (the
  session's ride: sounds, the hurt sound, the ram log, the map fence as the
  session's Moved hook, the mission's vehicle on map entry, boarding's gun
  mount and grants, the save/restore and the HUD fields) and
  `CockpitRenderer` (the cockpit meshes from MDMDOBJS/MDMDENMS built once,
  flat and unfogged, the mods' replacement in the enhanced look), tested with
  the real data in `tests/gameplay/campaign_tests.cpp`.
- `WeaponRenderer` (what the weapons have in the world: the effect sprites
  scaled to their size and clamped to their frames, the muzzle flare, lobbed
  bodies as billboards at 2 units a texel (bank 200 at 1), bolts and rockets
  turned along their flight with their .3D model from MDMDENMS/MDMDOBJS (and
  the LASER fattening), the impact pieces' sprites, `frames_of`, `preload` and
  the `WeaponFrame` capture for a draw on another thread), with tests in
  `tests/render/weapon_renderer_tests.cpp`. Its draw covers both looks: the enhanced
  look's sparks, dust, fireballs and smoke (`ImpactEffects`), the mods' sprite
  models (`SpriteModelView`) and the Campaign's drops (`draw_drops`), with a
  burning drop's painted flames replaced by `FireFlames`.
- `Robots` (a level's robots: the map's enemy-start markers with DOS's 0x10
  lift and stand height, the 0xF3 spawn sprites and their chains, the 5x5
  activity window and its all-on-first-tick catch, the shared targets and
  `WeaponSystem::enemy_fire`, the death acts, wreck parts and death blast 75
  from `Enemy`/`Wreckage`, retirement and the save snapshot/restore), with
  tests in `tests/gameplay/robots_tests.cpp`.
- Robots since C# 1.1.0 (to 1.6.2+): every segment its own target
  (`EnemyPart` is an `IDamageable`: its own hit points, struck by its drawn
  frame's triangles, blasted by its origin padded by its model radius; shot
  off by `Robots::part_destroyed`, kept by `Robots::shoot_off` on a map's
  return), each segment's own look and alert, the root's blast pad and
  origin, the death blast striking map records, dormant robots teleporting
  in (`Robots::woke`, `WeaponSystem::warp`), the DOS fire roll once a DOS
  frame on the robots' clock (no cooldown, no spread, twin muzzles), the
  hover bob, hung guns' tilt, CLASSIC hovers on `PlayerTrail`, mines under
  ceilings and homing, IMPROVED engage, hovers kept apart and the phone
  savings (column gather, step probe reuse, hull re-aim, follow probe every
  4 ticks, the nav's stale re-plan), `RobotColliders` (the robots as walls
  for the soldier alone) and `Hull::ray` (DOS's jeep and HK body spheres).
  `RobotSnapshot` carries the segments' hit points, shot-off bits and looks
  and a hover's trail point; `Robots::save_trail`/`restore_trail` the trail
  and clock. Tests in `tests/gameplay/robot_parts_tests.cpp` (the real-data ones need
  `SKYNET_TEST_DATA`). The C# per-frame garbage cuts and the map-backed
  Future Shock tests (MAP.070 flencer, MAP.010 drone, MAP.032 hung turret,
  MAP.283 dormant marker) are left out; the same behaviour is tested on
  synthetic worlds.
- `MapBlock`/`MapBaker` (the game-ready form of one map with no GPU: the world
  batch split per 1024-unit cell, the robots' rest pose, the dynamic meshes per
  stage, the sprite placements, the collision triangles and the cropped ground),
  the block format v3 (`SNMB`, its input list and source hash, its source read
  without the payloads), `MapGround` (the per-WLD ground layer: its key and
  source hash, the full field gathered from the WLD in chunk order, a crop
  back into chunk meshes, `SNMG`), `BakeInputs`/`BakeTables` (the data, the mods
  and the shipped tables behind a bake, with each input's MD5) and `BlockStore`
  (the system mod `cache/<dataset>/`: stale detection, the bake, the shared
  ground layers, the mission files, the mount and the last block kept for the
  next entry), with tests in `tests/world/baking_tests.cpp` (the key and source hash,
  a block and a ground round trip, the map list, and with SKYNET_TEST_DATA a
  real bake and the store's stale/bake/mount/load cycle).
- `Level` (the map on the renderer: the palette and HAZE.000 shade table,
  the WLD ground, the merged world mesh, the staged dynamic meshes and their
  billboards, the night sky's fill, 256 stars and the moon or the dusk dome,
  the water plane and underwater fill, the depth cue, the start marker, the
  frame capture and the material list), with CPU-side tests in
  `tests/world/level_tests.cpp` (the queries, bucket merging, the terrain crop and a
  bake).
- `Hud` (the DOS panel and the MODERN HUD: `HudState`/`HudRecords`/
  `HudFormat` — the counts, RADCOUNT's frame, the PANELBAR fill, the compass
  scroll and bearing — `TextLayout`'s DOS word-wrap, `StatusQueue`, the
  `MessageBox` typewriter, `LocationNames`, `HudFont`, `HudArt` (the palette,
  the mask palette and each image on the GPU), `ModernLayout`, `ReticleShape`
  (CROSHAIR.IMG as arcs and row runs), `EndBanner` and the drawing in
  `DosHud` and `DosHud.Modern`), with CPU-side tests in
  `tests/ui/hud_tests.cpp` (the format arithmetic, the wrap, the status queue,
  the modern geometry, the reticle shape, the typing, the font and the DOS
  screen maths). The draw needs a renderer, so it is not covered there.

- Mods: `ModMirror` (now RetroEng's, as `ModCatalog`/`ModOrder`/`ModInfo`; the source-to-mods-folder plan, the reserved system-mod
  paths and the manifest), `ReliefMaps` (luminance -> blur -> Sobel normal and
  the contrast roughness), `HdTexture`/`premultiply`, `ReplacementSurface`
  (glTF materials as surface textures: base colour, normal, ORM and emissive
  layers, the alpha modes), `ModelSidecar`/`ModelReplacement` (the glTF model,
  its JSON sidecar, rotation/fit/align/frames/frameModels and its placement
  against the DOS box), `ReplacementMesh`/`ReplacedModels` (a replacement built
  as a static batch with the DOS model's placement), `RobotReplacement`,
  `Materials` (the shipped table over the mods' materials.json),
  `ModMissions` (the missions a mod adds under a number the table lacks: its
  row after the table's, the file and the mods' briefings, installed with the
  mount), `ModContent` (the mounted mods' files, the prefetched HD textures,
  the model and robot caches, and the table hand-off to `GameTables`),
  `SpriteModels`
  and `SpriteModelView`, with tests in `tests/assets/mods_tests.cpp` (the mirror
  plan and manifest, the relief of an even surface and of a ramp, the sidecar
  parse and placement, sprite keys and `SpriteModel::world`, and a mounted
  mod's PNG textures, relief maps, glb model and sprite model).
  `ModContent::mount` publishes one immutable snapshot, so a mount racing a
  prefetch never leaves an old mod's cache behind.
- Hi-res textures and guessed materials: `HiresTextures` (the TEXTURE banks'
  records, holes filled and frames padded, one upscaler batch, cropped with an
  alpha mask and the hole colour of palette 31, the PNGs and relief maps moved
  into `mods/hires-esrgan-x4plus` only when complete, `upscale-stats.json` and
  `mod.json` as the tool writes them, and --gen-relief's rebuild from an
  existing mod's PNGs), `MaterialGuess` (the record statistics, the guess tree
  with both games' hand picks, and `--gen-materials`' table) and the Enhanced
  `EmissionClassifier` (Godot's integer lit test and the lit fraction's
  emissive window). `HiresJob` runs the download and the generation as a
  background job for the MODS screen (`IMenuJob`: progress lines, cancel and
  `explain`'s messages), and the command line runs the same job blocking
  (`--gen-hires`, with `--banks`). Tests in `tests/assets/upscale_tests.cpp` cover the
  classifier and its mask, the pipeline (holes, wrap, padding, crop and alpha),
  the PNG writer round-tripped through the engine's decoder, a written relief
  pair, MaterialGuess's measurements and every guess branch, the upscaler
  source's defaults and overrides, and the job's names. On the installed data
  `--gen-materials` writes the shipped
  `assets/materials/skynet.json` line for line.
- `Level.Replacements`: the level's HD textures prefetched (`prefetch_hd`), the
  static props whose DOS model a mod replaces drawn as the glTF model in the
  enhanced look from a second world mesh built with `without()` (the DOS
  prop's triangles found by their corners quantized to 1/8 unit), the dynamic
  entities' per-stage replacements, and the sprite models that stand in for
  their billboards, with `enhanced()`, `replaced_props()`,
  `hidden_triangles()` and `world_enhanced()`. `tests/world/level_tests.cpp` covers
  `without()` (corner matching and quantization, mixed corners, per-texture
  keys, piece shrinking, pieces-less buckets); the rest needs a renderer.
- Enhanced weather tables: `Weather` and its six tables (`StormTable`,
  `RainTable`, `CloudTable`, `HazeAirTable`, `DustTable`, `WindTable`). Every
  mounted mod's `weather/*.json` is read by kind (its `"kind"`, else the file's
  name, case-insensitively), with the strict unknown-key, range and colour
  checks; kinds combine, a repeated kind is warned and left out, a file that
  does not read is warned and left out, `"on": false` leaves a kind out, and
  rain forces the cloud deck overcast (`CloudTable::rain_coverage`). The mod's
  `weather/thunder.wav`, `rain.wav` and `wind.wav` replace the sounds made in
  code, `current()` caches on the mounted `ModContent::files()`, and
  `describe()` gives the one-line log. Tests in `tests/render/enhanced_tests.cpp`
  cover the defaults, every table's keys and errors, kind selection,
  duplicates, the rain deck, `describe` and colour parsing. Presentation only;
  its readers (`Storm`, `Rain`, `Wind`, `Atmosphere`, `DustClouds`, `Dust`,
  `Air`, `WeatherSky`, `FireFlames`, `ImpactEffects`, `EnhancedEffects`,
  `EffectPreview`) are ported, and `EmissionClassifier` with them.
- Enhanced effect table: `EffectTable` (the thirteen effects' rows, their
  column names and the columns each effect reads, the particle count by
  `ParticleLevel`, the colour `tint()` and added-effect `light()`). The game's
  rows are the code's numbers; each mounted mod's `tables/effects.json` lies
  over them by effect name, `current()` caches on the mounted
  `ModContent::files()` and a file that does not read is logged and the game's
  rows stay; `with(row)` holds the editor's unsaved preview. Tests in
  `tests/render/enhanced_tests.cpp`.
- Enhanced lights: `ShotLightTable` (`lights/shots.json`: the hand / heavy /
  vehicle class lights, the robots' minimum class, and per-ammo or per-model
  rows, a later row winning field by field; the LASER1/2/3, ROCKET colours),
  `GameLights` (the muzzle flash, an explosion's light, a bolt's light ramped
  over its first 260 u, and the coloured impact flash a named shot gets instead
  of the explosion's) and `LevelLights` (the map's variant-2 lights: indoor
  capped at 0.3, outdoor sodium lamps scaled and clamped, their range from the
  enable word, and `energy_now` from the behaviour's live on/off and intensity
  state; `linear()` turns the Godot colours into linear light). Both tables
  cache on `ModContent::files()`. Tests in `tests/render/enhanced_tests.cpp` cover the
  defaults, classes, parsing and its errors, the mod file being picked up and a
  broken one falling back, the lights' ramps and ranges, and the indoor and
  outdoor map lights. `LightGather` is the frame's list for the renderer: the
  importance rank (energy × brightest colour over the distance, nearer than
  50 u counted as 50), the drops (no energy, no range, a sphere past `reach`),
  the most important first up to the budget and `ClusterGrid::max_lights`, with
  `over_budget()`. `SkyCover` finds what is open to the sky round the eye from
  the collision world: 96 downward rays a tick over the nearest of a 32 × 32
  grid of 48 u cells, the roof or ground each finds (a new scene or world
  forgets them), plus `openness()` over the 3-cell radius round the ears and
  `capture()` into a `CoverView` the renderer reads. With the lamps in, the
  caller feeds `LevelLights::append` their spots. `EmissiveLamps` is in: the
  records (`LampLight`,
  `LitMask`, `EmissiveSurface`, `EmissiveMesh`, `FireSprite`), the fire sprite
  table and its kinds, `is_fire` (the table or a full-bright sprite),
  `flicker_scale` and `phase_of`, the lit sampling (`lit_samples`), a model's
  emissive surfaces (`from_model`), the cell gathering and budget (`build`:
  lit-weighted centres in 900-u cells, the furthest-down lamp hung under its
  mesh's top and dimmed, the brightest 128), the fires' lights (`fires`) and
  the map's fire sprites' placement (`fire_sprites`, `sprite_height`,
  `placement_of`), and the classifier's part (`mask_of` through
  `EmissionClassifier` and the map walk `for_map`).
  Tests in `tests/render/enhanced_tests.cpp` cover the table, the flicker and phases,
  the mask and sampling, one lamp's position, range, energy and fields, the
  wall-patch lift, the budget, the fire kinds, the placement, and on the
  installed data a fire sprite's height, a map's fires and a dome's surfaces.
  `LampSpots` turns an art lamp whose lit triangles agree on one way
  (coherence at least 0.8) into a shadowless spot along it — full at 45° and
  dark at 88° facing down, 35°/85° otherwise — and leaves a bulb, a fire and a
  MAP light omni (`is_spot`, `derive`); `lights/lamps.json` in a mod overrides
  the colour, intensity, range, kind, direction and cone, its rows matched by
  map, record key, model (any case, ".3D" dropped) and texture word, in order
  (`parse`, `rows_for`, `apply`, `current` cached on `ModContent::files()`).
  Tests cover the derived spots, the selectors, the overrides and the file's
  errors and mod pickup. `MastLamps` turns an outdoor map light standing at
  a tall billboard (a non-marker sprite at least 250 u high, its foot on the
  WLD's ground, or `-y` without a terrain) into the post's floodlight: the
  nearest post within 96 u that the light is below the head of, lifted to
  foot + height × 0.92, a spot straight down with a 30°..62° cone, intensity
  12 at 150 u and range height × 6 (at least the map's, at most 3200), colour
  kept (`posts_of`, `heads`, `apply`). `LampGlow` gives a light back the share
  the haze's depth cue hides of it, as additive glows: the cue's level from
  `Fog` (`hidden`, null past a clip), a 120 u halo at the light and a pool
  `range × 0.4 ≤ 900` u over it (`pool_drop` down a spot), tinted by the
  light's intensity at 150 u and its gains, only in the air's haze or dust and
  within reach (`of`, `draw`; the `AirView` parameter becomes a bool until
  `Air` is ported). Tests cover the post selection, the lift, the cone,
  energy and range, the outdoor-only walk on the installed data, and the
  cue's curve, the halo and pool, the clear-air and reach cases.
  `LookLighting` is the level's light for the enhanced look:
  indoors the even indoor ambient, outdoors the moon (pale blue, away from
  `Level::moon_direction`) at night and a low warm sun on the dusk maps, each
  hemisphere scaled by the mood, the far clip as the shadows' reach, the
  stars round the moon at night, and the options' exposure, shadows, ambient,
  occlusion and glow (`for_preset`, `for_level`, `relief_of`, `sprite_tint`;
  the `MenuSettings` overload waits for MenuSettings). The dusk sun's way
  comes from the luminance-weighted direction of the brightest 1 % of the
  dome's texels, its height kept in the 15–60° band (`dusk_sun_direction`,
  `clamp_elevation`); the haze is the palette's haze colour. The tests check
  the presets, the moods and options, the billboard tint, the clamped
  elevations and the haze, and sample the installed `SKY_SKY.3D` when
  `SKYNET_TEST_DATA` names the game's data folder. `Wind` is the weather's one
  wind on its own clock: a mean way and speed, the gust a pair of smooth
  hashed swells clamped to 0.15..2.2, the way wandering ±20° at full gusts,
  the velocity integrated into a drift that a new scene restarts and a squall
  (a dust cloud's) hardens (`tick`, `velocity_at`, `gust_at`). `Atmosphere`
  is the air's particles: ash/dust motes hashed in a box round the eye drifting
  by the wind's drift and their own wobble, smoke puffs on a six-second loop
  per fire (lit at the flame, leaning downwind, thinned out) with the nearest
  fires at once, distant fires' tall columns, and the horizon's hashed columns
  past the far clip with the haze mixed in (`draw`, `column_foot`,
  `sources_of`, `hash3`); the row's count, size, speed, rise, spread,
  intensity and tint come from `EffectTable`. Tests cover the gusts and squall,
  the drift and scene reset, the hash, the columns' ways and the smoke sources.
  `Storm` is the lightning over the outdoor maps: an exponential wait between
  strikes (0.8 s at least), a forced strike from the console within 15° of the
  way ahead, two or three flash pulses and a bolt of a jagged main channel and
  three to six branches, thunder queued for distance / 343 m/s and played by
  the Effects bus, and a new scene starting afresh (`tick`, `strike`,
  `next_wait`, `thunder_delay`, `thunder_gain`, `flash_at`,
  `bolt_alpha_at`, `over`, `distance_scale`, `Bolt::make`/`jagged`). The
  flash lights the map from the bolt's way (`lit`, stars washed out), the
  clear sky brightens (`sky_of`) and the bolt is drawn as additive soft
  particles past the far clip (`draw`, `apply_light`). `Rain` is the rain's
  presentation: its own 48 u cover grid (shared with the weather when the
  caller passes one) ticking a few rays a tick, the table's own wind or a
  `WindState`'s drifting the drops, a hiss eased to volume × intensity and
  quieter under cover, and 0/1800/4500 hashed streaks in a 1000 × 850 × 1000
  box, each falling with its own speed and gust, wrapped into the box,
  sheltered under its cell's top and faded out towards the box's sides
  (`tick`, `capture`, `own_wind`, `drops`, `draw`); `RainView` carries the
  cover, clock, wind and drift to the frame build. Tests cover the thunder's
  distance and gain, the flash and bolt curves, the bolt's shape and its
  determinism, a strike's frame and the queued thunder, the scene reset, the
  flash's light and sky, the rain's own wind, the drops' box, determinism,
  intensity and shelter, the hiss's easing and a new scene's reset.
  `DustClouds` raises dust clouds upwind of the eye on a hashed schedule
  (event `k` at interval × (k + 0.25 + 0.6 × hash)), rolls them with the wind,
  ages, thins and spreads them (strength `sin(π age/life)^0.7`, radius growing
  by 60 %, 1.6 times as wide across the wind), drops the spent ones, takes a
  forced gust and reports the strongest cloud's strength as the squall that
  hardens the wind (`tick`, `start_of`, `gust`, `density_at`, `DustCloud`'s
  `phase`/`strength`/`thinning`/`radius_now`/`density_at`). `Dust` is the
  dust's presentation: 16/44 hashed sheets 150–420 u wide on their cell's top,
  drifting with the wind's drift or a calm air, faded at the box's sides;
  14/40 puffs per cloud bunched round its core and rolling as it rises, faded
  near the eye where the haze takes over; and 140/420 grit streaks only while
  a cloud is at the eye (or a squall blows), blown at 1.6 times the wind and
  as long as 0.035 s of their flight (`draw`, `sheets`, `puffs`, `grit`,
  `place`, `clamped_top_at`); the sRGB tables are decoded to linear light and
  scaled by the ambient. `Air` ties the weather together: the cover shared
  with `Rain`, the wind, the dust clouds and how thick they are at the eye
  (eased, none under cover), the deck's drift from the wind, the rain's own
  wind or a calm air, and the wind's howl (eased, pitch with the gust,
  quieter under cover) (`tick`, `gust`, `howl_gain`, `capture`, `AirView`,
  `AirFrame`). Tests cover the schedule, a cloud's curve and density, the
  squall, the forced gust and scene reset, the sheets, puffs and grit (their
  boxes, determinism, shelter, intensity), and the air's wind, howl, drift,
  dust clouds and capture. `WeatherSky` puts the weather's sky and air on the
  renderer each frame: what was last set from outside is the base (compared by
  value), the storm's flash is added (`Storm::lit`), the deck takes its light
  from the level's hemisphere (2/3/5 noise octaves by PARTICLES level), drifts,
  and is lit from below by the map's fires (`MapBlock::lamps`, the flickering
  ones) and a flash, its horizon taking the haze's colour or the depth cue's;
  the moon is dimmed by the cover and the stars dropped at 0.99. The depth cue
  takes the haze's colour and ends at its visibility (held past it, exponent
  0.75), then closes and is tinted inside a dust cloud (`apply`, `clouded`,
  `hazed`, `dusted`, `fire_amount`, `luma`, `linear`). `MapBlock` now carries
  the baked lamps: the map's fires (`EmissiveLamps::fires` over
  `fire_sprites`) and its art lamps (`EmissiveLamps::for_map` through
  `EmissionClassifier`). Tests cover the night's light, the deck's fields,
  octaves, colour, drift and underlight, the flash, overcast stars, the haze
  and cue horizons, the haze's end, start, exponent, colour, flash and hold,
  the dust's closing, tint and thresholds, and `fire_amount` without a level.
  `FireFlames` is the enhanced look's fires: where a DOS fire sprite burns,
  3/5 tongues stand in a volume, each three upright sheets of rising noise
  crossed about its axis and fixed in the world (ParticleShape::Flame with an
  axis, added, brightness following the lamp's flicker), with 5/12 embers per
  fire from the nearest 8/16 within 2400 u, born in the flame, rising, drifting
  with the outdoor wind or the indoor draught, wobbling and cooling
  (`draw`, `mask_palette`, `is_fire_colour`, `replaces`, `burns`,
  `sprite_look`, `of`, `FireFlame`, `FireSpriteLook`). A burning barrel keeps
  its sprite with its painted flames cut out (`Masked`); a camp fire, a wreck
  and a plain flame hide theirs (`Hidden`); PARTICLES OFF draws DOS's own
  sprites. Tests cover the palette colours and mask, the sprite looks and a
  flame's shape per fire kind.
  `ImpactEffects` draws the enhanced look's weapon effects as particles, all
  hashed from the pose (a frozen clock draws the same frame, nothing kept):
  an explosion's dark smoke first (born over 0.08-0.43 s, rising, drifting
  downwind, thinning), its dust ring blown out along the ground (0-1.6 s at
  `explosion_dust`'s life), its fireball (a white-hot core for 0.2 s over
  flame quads swelling and cooling, at `explosion`'s life) and its sparks and
  debris thrown up and out falling at `ImpactPieces::gravity`; a bullet
  strike's dust cloud blown off the surface, swelling and rising, and on metal
  its sparks (0-0.35 s, bounced off the surface); and a hot streak behind each
  flying impact piece for 0.45 s plus, at HIGH, two thrown sparks
  (`draw_blasts`, `draw_puffs`, `draw_sparks`). Per-level counts, lifetimes,
  `spark_colour` and the rows' agreement with them are tested; drawing needs a
  renderer.
  `EnhancedEffects` is the enhanced look's frame as one piece, as the game and
  the editor show it: `apply` puts ENHANCED OPTIONS' light budget and particles
  on the level (and the weapons' view, with the level's fire-mask palette), and
  `gather` sets the renderer's lights from `collect` (the level's map lights
  with or without the lamp posts' heads, switched by the behaviour, its art and
  fire lamps, then the weapons' flashes and blasts), draws `Sky`, the storm, the
  air's dust and the rain from the wall clock (a stall counts as a quarter
  second), and the lamps' glow through the haze; with no renderer lighting (the
  original look) or no level it sets no lights and ticks the weather held, as
  C# does. `apply(lights)` is the simulation thread's version, `forget` drops
  the level's lights when its map is gone, and `lights()` hands the level's
  lights to the editor's preview. The C# `Apply(Level, MenuSettings, ...)` waits
  for `MenuSettings`, so the port takes the light budget and particle level
  directly. Tests cover the empty start and `forget`; the rest needs a renderer
  and a level.
  `EffectPreview` shows one effect of the table on its own at a point, as the
  editor's live preview of an unsaved row: `spawn` starts it (any case, an
  unknown name throws), `advance` moves its age (a one-off effect loops past
  `duration`), and `draw` queues it with the given row over the current table:
  a flame (FireFlames), smoke, smoke columns or motes (Atmosphere, the other
  rows silenced), an explosion's blast, an impact's puff, `sparks` as ten pieces
  on their own fall, or the lightning strike drawn at `at` (Storm). It draws
  nothing without the renderer's lighting, and a row of another effect throws.
  Tests cover the defaults, the duration per effect, spawn's case folding and
  error, and the looping age.

  Menu's foundation: `campaign::Pilot` (the
  two 17-letter A-Z fields, STRINGS.PRS's defaults, capitalising and #N/#C/#P/
  #K expansion), the deathmatch protocol's shared part (`net::DmProtocol`:
  version 8, app key, ports, classes and their pace, CLASSES' names, the text
  cleaning, the pose flags, the world bound, `net::DmGoal`), the thirteen
  avatars (`net::DmAvatarTable`, with the skin remaps and wire indices),
  `net::MasterAddresses` (the command line, the settings and masters.txt, in
  that order) and `ScreenBrightness` (3D VIEW's BACKLIGHT levels and the window
  hook once per change; the engine's `render` now). `menu::MenuSettings` and its
  `menu::NetMenuSettings` keep the C# port's fields and JSON layout key for
  key, with the same load rules (out-of-range values back to their defaults,
  the pre-levels `surfaceRelief` read, the unknown enum names ignored) and the
  same actions (gamma, ambient scale, gains, the mouse and pad look on the
  engine's `Input`, the viewer's lens). `menu::SettingsStore` reads and writes
  that JSON beside the game or in the app-data folder, through a temporary
  file, refusing a file whose `format` is not its own; its `create_if_missing`
  writes a first run's full file (every default and every action's keys and
  buttons), and the key binds ride in `commandBinds`. The app restores the
  saved keys, pad buttons and binds into the engine's `Input` at startup and
  snapshots them back, as AppHost.cs does. Tests cover Pilot, the
  protocol's constants and cleaning, the avatar table, master addresses, the
  settings' defaults, a full save/load round trip (binds and command binds
  too), the first-run file, and the invalid, foreign, broken and absent files.

  The deathmatch rules are in (`net::DmServer`, DmServer.cs): the roster
  (humans and bots with negative ids, unique cleaned names, the peer cap), DOS
  health and armour (150 for every class, armour 82/65536 a point), frags,
  points and deaths with FUN_00121313's scoring, respawns three seconds after
  death at the farthest spawn (300 u of jitter), CLASSES' pace, the level's
  items laid by `net::DmItemLayout` on the marker-100 spots and returned after
  0x578/70 s when REPLENISH is on, drops that never return, the arena's parked
  jeeps and HKs (DOS's 0x80-of-2048 heading step, one driver a seat, hulls and
  wrecks), the input budgets (`retroeng::net::TokenBucket` per protocol limit),
  the travel guard (a pose within its top speed's budget, clamped and logged,
  a stale one after a respawn dropped), reported fires and hits (range,
  positive damage, the dead-shot grace, the damage cap), chat cleaning, the
  round's time and goal, DOS's scoreboard order and restart. `net::DmArena`
  reads NETLEVEL's spawns and markers, `net::DmPickup`/`net::DmVehicle` are
  the server's state, and `campaign::PickupTable` is the DOS item table
  (0x35800) with the mods' `tables/items.json` over it. Tests in
  `tests/net/net_tests.cpp` mirror DmServerTests.cs: scoring, suicides and bot
  kills, respawn timing, armour, the 150-point bar, class pace, spawn choice,
  the item layout and returns, drops, reach, the time and frag limits and
  restart, hit checks, the dead shooter, rate limits, names, class changes,
  the scanner flag and the scoreboard order.

  `net::BotBrain` (BotBrain.cs, the Godot port's bot_brain.gd; its parts are
  classes of their own, listed in `bot_brain.h`) is in: the see
  ray through the level's collision, target choice and the reaction clock,
  distance keeping per weapon with a flipping strafe, bursts with a skill's
  spread and pause, roaming goals (health when hurt), the knee ray and jump,
  the stuck evade, the soldier's `PlayerController` fed as held keys and the
  other bodies separated by `net::BodyBlock`, grabs within the DOS reach, and
  its shots (hitscan rays with the ammo's points and DOS's blast,
  `Projectile` bolts and lobbed shells with the two-thirds bounce, `Blast`
  falloff, self-hits from its own blast and fall damage). Output goes through
  `net::IBotOutput` (DmBots sends it; a test records it). Tests in
  `tests/net/net_tests.cpp` cover the wall's line of sight, distance keeping, the
  reaction and burst cadence, skill's spread, losing a target, and roaming,
  jumping a kerb and taking an item.

  The deathmatch's wire and runs are in: `net::DmHost` (the server's side:
  hello and password admission, poses, shots, hits, chat, the level's intents,
  the welcome and relay), `net::DmClient` (a client's copy of the roster, items,
  vehicles and clock), `net::DmLevel` (the server's level role and a client's
  overlay), `net::DmBots` (the brains on the host's clock), `net::DmGame` (the
  windowed host and client game: vehicles, avatars, the HUD's state and capture,
  network demos) and the headless front ends `net::DmDedicated` /
  `net::DmDedicatedRunner` (server.json, the rotation, bans, the console and the
  log file, not a byte of SDL) and `net::DmHeadless` (the `--host` / `--join` /
  `--find` run, `--smoke`, and the windowed game's command-line split).
  `net::DmLan` is the join screen's discovery browser, integrated with the
  network screens. Tests in `tests/net/net_tests.cpp` cover the protocol's
  messages, the server's admission and relay, the client, the headless options
  and, with SKYNET_TEST_DATA, a dedicated server serving MAP.605 (its console,
  rotation, bans, status and log).
  1.2.0+ (C# 7d7ec159..b946890b): the pain and death grunts in an arena
  (DOS FUN_00122b52), the gun in the players' hands (`DmAvatarTable::gun`,
  AVSOL*/AVFEM*, the super UZI as the UZI) carried in the poses' bits 8-15
  (`DmProtocol::weapon_bits`, protocol 9), the avatar meshes built at the
  map's load (`DmGame::prepare`, steps of a `LoadProgress`), bots' shells
  falling at their record's +0x1c and vehicle energy without overheat;
  tests in `tests/net/dm_play_tests.cpp`.

  DevTools is in (but for `GameZones`, `GameLines`, `ObjectivePointer`,
  `SessionCommands` and `EditorLink` the engine's now): `GameZones` (the
  profiler's names and nesting),
  `FrameStats` (the frame's cost as an exponential average, with its text),
  `FrameCapture` (the frame's own sizes, resolved from the style and the
  window), `AudioCapture` (the mixed samples a recorder asks for, muted on
  demand), `DevDisplays` (which of the debug displays are on, from the command
  line and toggles), `OverlayText` (the wrapped, shadowed lines and their
  layout), `GameLines` (the game's lines after them), `ObjectivePointer` (the
  nearest live objective and its marker),
  `SessionCommands` (the dev console's commands over a session: teleport, map,
  weapons, health, noclip), `KeyBinds` (Quake's bind: `bind KEY line`,
  `unbind`, `unbindall`, `bindlist`; a key runs its console line in play
  through the registry, `bind KEY +action` puts it on a game action, and the
  binds live in the settings' `commandBinds`; with `Bindings`, `Rebind` and
  `PadRebind` the engine's `platform` now), `OverlayView` (the FPS line,
  the console's lines, the off-screen objective arrow) and `EditorLink` (the
  loopback hello/reload channel between SkyNetEdit and a play-test). Tests are
  in `tests/ui/devtools_tests.cpp` and `tests/ui/menu_tests.cpp`.

  Demos is in: `SessionHash` (the six state-hash components, the probes and a
  run's fingerprint), `CampaignDemo` (the header fields and keys, the mission
  and save starts, `refusal()` and its warnings, `begin()`, the events between
  ticks, `line()`, the data and mods fingerprints), `CampaignRecorder` (the
  header, each tick's input and hashes, DIFFICULTY changes, the commands that
  change the game, RESTART MISSION, the file), `CampaignPlayback` (the due
  events and the recorded input, the check after each tick) and
  `HeadlessCampaign` / `DemoRun` (a windowless session with the vehicle rig and
  the session commands, recording a mission or a save, and `play()`). The
  network demos (`NetDemo`, `retroeng::NetDemoData`) were already ported.
  Tests are in `tests/gameplay/demos_tests.cpp`: the names, paths and quoting, the
  header's refusal and warnings, the DIFFICULTY event, two sessions put at the
  same start hashing alike, and, with SKYNET_TEST_DATA, a mission and a save
  recorded on a headless session, written to a file, read back and played to
  the end without a desync and with the recording's fingerprint.

  The Menu screens are in: `MenuLayout` (the DOS screens' boxes, lists and
  title art), `MenuPainter` (the title image and palette, the help line and the
  black frame), `MenuFrame`/`MenuInput` (the per-screen input step),
  `MenuItem`/`ListScroll`, `MenuActions` (the callbacks a screen raises),
  `MenuSystem` (the stack, the open*() calls and the game's pause), `Screens`
  (TITLE, MISSION, OPTIONS, DETAIL, CONTROLS, MOUSE, GAMEPAD, DISPLAY, ENHANCED
  OPTIONS, MODS, NET and their dialogs), `MissionScreen`, `ModsScreen`,
  `NetScreens` (host/join/browser/chat and the status screen),
  `MouseScreen`, `PadBindScreen`, `StereoScreen`, `DisplayScreen`,
  `EnhancedScreen`, `ServerStatusScreen`, `Bindings`, `ViewStyles`,
  `AvatarPreview`, `TacticalPreview`, `DosDialog` and the display-mode list.
  Tests are in `tests/ui/menu_tests.cpp` (the layout, the stacks and navigation,
  the settings' screens and their actions, the lists' scrolling, the mods and
  network screens' state).

Remaining, in the order they are ported (a file joins `skynet_game` when its
dependencies are in):

1. `SkyNet.App` itself. `Options` (the whole command line, its help and its
   parse tests), `AppZones`, `IAppMode`, `PlatformHooks` and `AppTools` are
   ported in `skynet_app`; `src/app/main.cpp` parses the command line with
   `Options`, chooses the tool or the window, sets up the log sinks (ring and
   console for a tool, ring, console and `logs/skynet.log` for the window)
   and runs the headless tools: `--bake`/`--rebake` (SkyNET's data and, beside
   it, Future Shock's), `--walk-test`, `--fire-test`, `--music-wav`,
   `--play-script` (headless) and the network front ends
   (`--headless`, `--dedicated`), and carries `GameMain`'s crash handling, the
   engine's `CrashReport` now
   (`CrashHandler`'s report with the log ring's last lines, the message box and
   exit code 3, the terminate handler and Windows' unhandled-exception filter)
   and the job pool (`--workers`, else the settings' workers, else auto).
   `--gen-hires` (through `HiresJob`, the download and the upscaler in
   `cache/`), `--gen-relief` and `--gen-materials` make their files before the
   window, as the C# tools do.
   `AppHost` (`src/app/app_host.cpp`, `src/app/app_modes.cpp`) opens the
   window, the renderer and the sound, the data, the map blocks the mods
   folder, the context and the loop, and hands each frame to the mode of the
   moment: `TitleMode` (frozen; the frame draws the menu and the title) and
   `PlayMode` (the session's ticks). The player's settings file is loaded and
   this run's command-line overrides laid over it (`--detail`, `--difficulty`,
   `--robot-ai`, `--look`, `--style`, `--hud`, `--hires-hud`, `--shadows`,
   `--aa`), never saved, as `AppHost.cs` does. The menus are wired to the host
   (`wire_menus`: the openers, the settings' actions, quick save/load on
   F6/F7, Esc's pause menu, the mission screen unless `--no-briefing` or a
   script drives it); `--menu-script` runs one step a frame (navigation,
   `select`, `type`, `run`, `key`, `hold`/`release`, `pad`, `die`, `shot`,
   `print`, `wait`/`sleep`, `quit`); `--record`, `--playdemo` and
   `--timedemo` run the campaign demos (from a mission's start or the game as
   it stands, with `demopause`, `demospeed`, and the desync check); and the
   developer console (`--console`, the ` key) has its commands
   (`AppHost.Commands.cs`: version, quit, workers, menu, save/load,
   difficulty, detail, far, hud, hudstyle, relief, renderer, music, hint,
   status, screenshot, record/stop/playdemo/timedemo/demospeed/demopause,
   storm, weather, stats, besides the session's own) and draws over the
   frame. The network demo commands (`demoseek`, `democam`, `demofollow`)
   answer "No network demo is playing" until `DeathmatchMode` lands.
   `GameContext` is ported too (`src/app/game_context.cpp`): it owns the
   sound bank and the score, the session (auto-restart off, its logger on the
   app's), the palette texture, the weapon art and view-model, the vehicles
   and cockpit, the panel, the banner font, the menu painter and the save slots
   and their names, all in a renderer scope released with it; `main.cpp` adopts
   it for the playable run, and `ResourceChurn` (`src/app/resource_churn.cpp`)
   is wired to `--churn` and runs its worker while main presents.
   `AppHost` has the windowed deathmatch (`--host`/`--join` over `DmGame`,
   with `NetFrame`/`NetKeys` and the network demos), the stereo views, the
   enhanced look's lighting and effects on the level and the views,
   `ApplySettings` (display, vsync, HUD art and style, pad vibration),
   `Future Shock`'s second data folder (`SwitchGame`, the title's LOAD bar
   showing the newer of both games' saves) and the editor link
   (`--editor-link`: hello, reload polling and the `reloaded`/`failed`
   answer). The frame is split as in C# `AppHost.Render.cs` and
   `AppHost.Threads.cs`: `capture_frame` copies what the frame draws into a
   pooled `FrameSnapshot` (`src/app/frame_snapshot.h`) on the simulation's
   thread, `build_frame` draws it on the engine's `FrameBuildThread` while main
   presents, and a live frame (menus, the console, touch, `--churn`) waits for
   the simulation; `--threads single|split` chooses (Split by default, Single
   under `--capture`), and the level loads, settings, look, games and the
   editor link drain the frames in flight before they change what a build
   reads. The MODS screen's GENERATE HI-RES TEXTURES is wired
   (`context.hires_textures` / `generate_hires`), so every C# module has its
   port.

### C# 1.2.0-HEAD: weapons (package G3)

- `Inventory`: DOS's whole-frame cooldowns at 35 fps with the overshoot kept,
  number-key groups (`select_group`, `WeaponInput::group`), `cycle_thrown`
  (`WeaponInput::cycle_thrown`, the touch ITEM button).
- `WeaponSystem`: the satchel's 15 s fuse, the record's +0x1c as the shot's
  fall (`Projectile::fall`), the throw along forward + up/2, the rocket lock
  (`lock()`, `Projectile::steer`), blasts placed 50 back along the shot and
  over `ground`, `IDamageable::blast_pad/blast_origin/body/ray`, blasts that
  spare none, `blast_at`'s `falloff`, the soldier's three DOS body spheres,
  effects pushed out to 12 units with a DOS texel scale (`dos_scale`),
  `warp()`, the muzzle smoke data (`smokes()`, `Effect::direction/seed`).
- `WeaponRenderer`: the ORIGINAL look draws `dos_scale`, only impacts and
  explosions give way to particles, `map_released` remakes sprites, bolts and
  the texture store, thrown sprites animate and their mod models tumble
  (`draw(frame, eye, ms, own)`).
- `LaserScope`, `FlashErase` (pixels only), `ViewModelAnimation::anim_fps`,
  the hard-cut gun edge (`ViewModelLayout::hard_cut/edge_fill`).
- Bolts drawn Lit + shadowless (`WeaponRenderer::shadowless`), the
  enhanced particle muzzle flash (`enhanced::MuzzleFlashes`), the no-flash
  frames in `ViewModel` (`HudArt::cel(name, name + "#noflash", pixels)`).
- Not yet: a thrown item's mod model tumbles without C#'s
  `SpriteModelView.Ready` check (no such API).
  Tests: `tests/gameplay/weapons_dos_tests.cpp`.

### C# 1.2.0-HEAD: world (package G4)

- `ActRules`: 0x5F drops p6 units in free fall (`fall_gravity`, the mean
  speed), a jump adds the signed p6 whatever the parity, state bit
  `hit_flip_bit` makes a record a weapon target (`is_damageable`); 0x5F
  slides straight down the level's Y; a wreck's last stage keeps colliding;
  a jump moves any record (Bishop's pictures: `Level` shifts the billboard
  and its mod model, `Level::model_foot`).
- `MapBaker` (tool version 14, a rebake): borrowed ground for WLD-less
  maps (`GameData::load_wld_for`, also in `Level` and `LevelCollision`),
  vertices welded to whole units, sprites centred on their record (outdoors
  scenery never under the ground), items on the meshes' tops
  (`SpriteRules::foot`, `SpriteFloor::below(.., FloorFaces::Meshes)`),
  `MoverFaces` lifting doors off flush walls.
- `BlockStore`: the system mod as a cache folder
  (`BlockStore(mods, cache, data)`; the two-argument form keeps it in the
  mods folder), `remove_legacy` (older builds' ZIPs), the `.stamp` that skips a check (the
  build part is the code module's size and time, C#: ModuleVersionId),
  `stale`'s progress, the system mod as `mods/<dataset>/` over the cache.
- `PlayerController`: the ledge grab in the air (`ledge_rise`), the
  late-latched mouse (`view(alpha, look)`); `PlayerStart::clear` drops a
  blocked marker onto its floor first. `TextureStore`'s `HdArt::DosOnly`.
- The `LIGHTS:` bake input (`bake_inputs.cpp`,
  `LampSpots::shipped_rows_of`), the shadow casters (`LevelDraw`, `Motion`,
  `caster_of` into `Material::caster`), the near plane 4
  (`SceneDepth::near_plane`, #72); the irradiance and reflection probes came
  with G6. Tests: `tests/world/world_bake_tests.cpp`,
  `tests/gameplay/player_ledge_tests.cpp`.

### C# 1.2.0-HEAD: menus, HUD, movies (package G8a)

- `formats::VidFile` (#6): the XnGine .VID reader (palette blocks mid-movie,
  the three RLE frame kinds, 8-bit sound on the frames' clock) over an owned
  `std::istream` (`open`, `open_file`); `palette()` is a shared object that a
  palette block replaces, so the painter re-uploads only then.
- `audio::MovieCues`: Future Shock's BEGIN / END cue tracks mixed from the
  RAW clips at SoundBank's rate.
- `menu::MovieScreen` / `MovieClock`: the full-screen movie on the
  interface bus, skipped by any new press after 0.5 s, started on its first
  tick (after a load); the pictures follow the voice's playback position
  (G8b), the wall clock without one. A stopped voice's sound lives until the next movie lets go (the
  mixer holds a pointer). `MenuPainter::picture` uploads a changing indexed
  frame; `own_image` draws Future Shock's own DEMOSCR3 with its patches
  (`MenuLayout::shock_loading_*`).
- Movie moments: `MissionBriefing::movie`, the BRIEFING tab plays it and
  opens on page 0, `MenuSystem::open_mission` autoplays it on a mission's
  first briefing only; `IMenuActions::play_movie` / `MenuEvents::on_play_movie`.
  `AppHost` (movie_player.cpp): `play_movie`, `movies_allowed`,
  `play_opening`, `start_new_game` (BEGIN), `play_won_then`,
  `play_campaign_end`, `wire_movies`, `idle_credits` (the title's ~20 s idle:
  no window focus query in the engine, so only a minimised window stops the
  count), the console's `movie NAME`. The session-event wiring is G5's.
- HUD: DISPLAY's CROSSHAIR (#31: CURRENT / DOS's MDMAIM.IMG / DOT / CROSS,
  `HudState::crosshair`, settings key `crosshair`), the satchel's
  "Detonation in:NN secs." (#15, `HudState::countdown`), the rocket LOCK
  text under the crosshair (`HudState::lock`), the jeep's rockets record 25
  and the HK's 22, `HudArt::cel(name, key, pixels)` and
  `ViewModel::draw(..., look)`: ENHANCED draws the frames without DOS's
  painted flash (`FlashErase`).
- Menus: SKYNET.COL for the menus and BRIEF.COL for the TACTICAL model (#33,
  `TacticalPreview::model_palette`, its textures `HdArt::DosOnly`); the
  briefing's MISSION N counts the campaign's missions (#39); TACTICAL's
  arrows scroll the dossier, the wheel changes the unit (#29); the title
  LOAD's SKYNET / FUTURE SHOCK tabs (#69: FS slots are 10..19 to
  `load_game` / `slot_name`); the network screens take text only on a box
  and know an on-screen keyboard (`MenuContext::keyboard`); UNKNOWN GAME
  DATA offered once a run from `MenuContext::unknown_data` unless
  `MenuSettings::ignored_data` (JSON `ignoredData`) holds its key.
- Settings: `crosshair`, `ignoredData`, SHADOWS Off by default on Android,
  `SettingsStore::copy_from_app_data(from, to)` copies the history into
  cache/.
- 3D VIEW's HUD SIZE / HEIGHT: `MenuSettings` into LensProfile
  `canvas_scale` / `canvas_lift` (G6 A1). The touch layout, TEXTURE FILTER,
  ENGRAVING and `--depth-sharing` came with G8b. Tests:
  `tests/formats/vid_file_tests.cpp`, `tests/app/movie_tests.cpp`,
  `tests/ui/menu_g8_tests.cpp`.

### C# 1.2.0-HEAD: touch, renderer options (package G8b)

C# 5a4f03d2, 948a7e7f (touch part), b87b50c9, b5e57226 (aim part),
a3ae4102, 6966becc, d1d9eee4 (focus part); engine RetroEng 0.50.5.

- `hud::TouchLayout` (`TouchSpot`, `TouchRoom`): the grid, stick and pause
  defaults, the settings' text (`"ax,ay,ox,oy,size"` or a size alone),
  `spot_at` (nearer corner, in range, above the HUD panel), `fit`, `apply`
  (buttons via `ActionSet::set_touch`, `fixed_stick`, `stick_scale`,
  `pause_place/size`; edge, shape and aim kept).
- `hud::TouchView`: the HUD-green buttons with icons, brackets and words,
  the dotted stick; drawn in window pixels (b87b50c9). Replaces the engine's
  `touch_controls_view` in `AppHost::draw_overlays`; `touch_area` maps the
  window layout to the frame.
- `menu::TouchEditor` / `TouchLayoutScreen` (CONTROLS' TOUCH LAYOUT bar,
  `ControlsScreen::touch_bar`, `frame_in`); `MenuContext::touch` returns a
  `TouchContext` (controls, the game's `ActionSet`, window pixels: the
  engine keeps `TouchControls::action_set` private, so the actions come
  alongside). `MenuSettings::touch_layout` (JSON `touchLayout`).
- `CampaignControls`: FIRE aims (`TouchAim::Look`, b5e57226). The ITEM
  button was already there (G5). `AppHost::apply_touch` runs at start and
  on each settings apply; `--touch` now calls `Window::force_touch`.
- ENHANCED OPTIONS' TEXTURE FILTER (`texture_filtering`, JSON
  `textureFiltering`), `MenuSettings::scale_filter()` (sharp for ORIGINAL),
  both set on the renderer in `apply_look`. `--depth-sharing on|off`
  (default off). ENGRAVING in `ViewStyles` (Y-up, brightness 0.25), the
  settings, `--renderer` and the console's `renderer`.
- Bolts: `WeaponRenderer::bolt_shading` Lit, parts `shadowless()`.
- Movies follow `Mixer::playback_time`; the title's idle CREDITS stop while
  the window lacks focus.
- Skipped: ADPF performance hints (Android-only), Android's speed hints.
  Tests: `tests/ui/touch_tests.cpp`, `tests/render/enhanced_g8_tests.cpp`.

## SkyNet.Edit

Ported so far:

- The data model (`skynet_edit_core`, no window code): `EditDocument` (the
  edited layers over a `MissionFile`, dirty tracking, undo of the layers'
  edits), `EditorWorld` (a level instance per map, the edited map over the
  DOS files), `EditorOptions`/`EditorPrefs`, `SaveTarget` and `MissionEdits`,
  the outliner (`OutlinerStates`, `OutlinerFilter`), `EntityDetails`,
  `EntityArrange`, `EntityClipboard`, `EntityDrag`, `EntityPicking`,
  `PlacePalette`, the trigger graph (`TriggerGraph`, `GraphLayouts`,
  `TriggerDriver`, `Validation`), `TableGrid`/`TableSources`,
  `ModelReplace`, `GlbWriter`/`GltfExport`, and the terrain core
  (`TerrainBrush`, `TerrainEdit`, `TerrainGenerator`, `TerrainImport`, the
  `terrain_mode*` split, `TerrainNoise`, `TerrainPng`).
- `NewMap`/`NewMission` (`new_map.cpp`, `new_mission.cpp`): a new map built in
  the DOS format (MAP.NNN with `MapWriter`, WLD.NNN with `WldFile::create`,
  flat or value-noise ground, a doorway or objective pad), an interior copied
  from another map's meshes, and a mission file with one instance per map, its
  doorway links and its briefing, written into a folder mod. `EditorScript`
  (`--script`'s steps and waits) and `EditorKeys` (the full key list) are
  ported as data.
- `ViewShot` (`src/editor/view_shot.cpp`): the view target's picture made opaque
  and written as a 32-bit BMP through the engine's `render::bmp` writer, the
  folder made first.
- The editor's app (`editor_app*.cpp` and the parts it makes): `main.cpp` ports Program.cs (the help,
  the command line, the log ring and the console sink, `GameDataLocator`,
  `--game`, the mods and `--mods-dir`, the batch error count); `EditorApp`
  opens a mission into its own `Level` and view target, draws the view with a
  fly camera, and has the panels (outliner, details, place, triggers, mission,
  validation, log), the dock/float layout with `WindowTracker`, the settings
  window, the main menu and status bar, the shortcuts and the gizmo toolbar.
  The outliner and picking share a selection (`SelectionOutline`, extra
  outlines, `TransformGizmo`, group drag), the clipboard, duplicate, arrange
  and foot-to-floor work, the place palette arms an item and draws the ghost,
  and the triggers panel draws the links and edits the chain, state and exit
  fields. The mission panel edits every mission field through `MissionEdits`,
  and the validation panel lists the graph's rows.
- The layout: a saved layout (the preferences file's `.imgui.ini`) is restored
  as it was. The first start — no layout file yet, and neither `--dock` nor
  `--float` — and View > Reset layout dock the panels round the Viewport (Log
  across the bottom, Outliner over Triggers on the left, Details over Place on
  the right). This is the one deliberate divergence from C# 0.37, whose fresh
  layout floats the panels over a whole-window Viewport: docked, the scene is
  drawn only in the Viewport's rectangle (its render target is that much
  smaller), not under the panels.
- The start-up splash and the About box (`SplashScreen.cs`, `TitleArt.cs`,
  `AboutBox.cs`, `EditorVersions.cs` → `splash_screen.cpp`, `title_art.cpp`,
  `about_box.cpp`, `editor_versions.cpp`, `about_window.cpp`,
  `window_reveal.cpp`):
  `SplashScreen` holds the stage statuses (`Loading data...`, `Opening
  mission N...`/`Opening arena MAP.NNN...`, `Building map...`, `Compiling
  shaders...`) and presents one frame per stage; `SplashRequest` (Normal,
  Automated, Forced) makes `--splash [file.bmp]` force it in offscreen,
  capture, script and batch runs, while automated runs otherwise skip it and a
  plain start follows the `showSplash` preference (Settings window). The splash
  window opens small (640 x 400, the title art at twice its size) in the middle
  of the display (`Window::center()`) with no title bar
  (`WindowOptions::bordered = false`, the engine's `SDL_WINDOW_BORDERLESS`),
  and takes the editor's frame, size and saved place only when the splash closes
  (`EditorApp::show_editor_window`, which brings the title bar back with
  `Window::set_bordered(true)`). C# 0.37 instead opens the editor's window at
  once and draws the splash in it; the small borderless window is the port's
  deviation. That window resize is followed by one more splash frame at the
  editor's size (and an event pump, so SDL's new size reaches ImGui), because a
  flip-model swapchain keeps the small splash's picture in the corner of the
  resized window until the first editor frame. A shown run without a splash
  opens at once as before; an offscreen run that forces `--splash` keeps the
  editor's size, because its hidden window has no screen to be centred on and
  its later screenshots are the editor's. The splash
  frame draws the title art cover-cropped under a veil from `MDMDIMGS.BSA`'s
  `SKYNTRMP.IMG`/`.COL`, the editor's name and `MainMenuScreen::version_label()`,
  the status line and the version line bottom-right; `editor_app_panels.cpp`'s
  `panels()` draws only the splash while it is open. The port draws the frame on
  the main viewport's background list (`ImGui::GetBackgroundDrawList(main)`),
  not on `GetBackgroundDrawList()`: with multi-viewport enabled the no-argument
  call borrows the current window's viewport, which on the splash's first frames
  is not the main one, so C#'s call draws the splash into a viewport nothing
  presents (the port's first builds showed a black window). `TitleArt` loads the
  image, `AboutBox` is the fixed 520-wide centred window (banner, description,
  version info, notice, `Copy version info`, `Close`, Escape closes), reached
  from Help → About and `help.about`/`help.version`, and `EditorVersions` gives
  the `SkyNetEdit <version> (<build date>) · RetroEng <version>` line the status
  bar right-aligns.
- The trigger graph window (`graph_camera.cpp`, `graph_layout.cpp`,
  `graph_canvas.cpp`, `trigger_graph_verify.cpp`, `trigger_graph_view.cpp`,
  `trigger_graph_window*.cpp`, `trigger_graph_panel.cpp`): the view over the
  edited layer's graph (nodes, pins, links, labels), the camera and pan/zoom,
  the canvas's move/link/box/delete/keyboard handling, graph layout and
  verification (failed chains first), the window itself (node cards, add menu,
  move/connect/disconnect, node activation, entity/payload drag source), and
  the app wiring (picking into the trigger-graph window, the View menu item,
  the layout frame, "Open in Trigger graph" in the details panel, graph payload
  drags from the outliner).
- Terrain editing (`live_ground.cpp`, `level_terrain.cpp`, `terrain_tools.cpp`,
  `terrain_panel.cpp`): `LiveGround`
  applies the edited height field to the level's ground, and the app has the
  toolbar toggle, tile palette, brush modes and their input, the pending
  height-edits preview, the ground field used by picking and floor snapping,
  the generator window and its commands, the terrains saved with the document,
  and the ground refreshed on an edit.
- `New Map`/`New Mission` windows (`new_map_windows.cpp`): the two window
  forms over `NewMap`/`NewMission` (map number and size, ground, doorway or
  objective, the interior source; the mission's maps, links and briefing), the
  `map.new`/`mission.new` commands, the folder mod and its mounting.
- The viewers and their app wiring (`model_viewer*.cpp`, `sprite_viewer.cpp`,
  `sound_viewer.cpp`, `music_viewer.cpp`, `viewer_target.cpp`, `play_key.cpp`,
  `editor_audio.cpp`, `model_subject.cpp`, `sound_usage.cpp`,
  `editor_viewers.cpp`, `*_viewer_host.cpp`): the Model Viewer under the Assets panel with its
  orbit/zoom controls, model/sprite/sound/music viewing, the viewer target the
  viewport draws, sound use lists and sample playback, PlayKey's space-bar
  playback, and the model/sprite/sound commands (replace in a mod, remove,
  sidecar, export, sprite model, sound settings and music play/stop). The
  Model Viewer's robot pane stages the whole robot (`RobotAssets::parts` and
  `clip_map`, `GltfPack`, `RobotModelEdits`): Export as glTF, Replace with
  glTF/Revert to original with their unsaved state, the shared-types line,
  Show original and the Clips and Parts lists.
- The viewers' own scene (`viewer_studio.cpp`, `viewer_target.cpp`): each view
  target draws only what the viewer draws (`begin`/`end`), lit by
  `ViewerStudio::scene` (a neutral key light and ambient with the frame's
  shadow quality; unlit in the original look) at the origin, with the target's
  own point lights (an effect's fire or explosion flash); the Effects window
  stands its preview on a lit floor.
- The shown level's robots (`editor_robots.cpp`, `EditorRobots`): the game's
  own `Robots::populate`, `Enemy::settle` and `EnemyRenderer` stand and draw
  them in the viewport (View > Robots); the level loads with
  `static_robots=false`, and a stored map block is used only while nothing is
  unsaved (C#'s `stored` rule with `UnsavedRobots`/`RobotResolver`).
- The tables and the Assets panel frame (`table_hints.cpp`,
  `tables_window.cpp`, `editor_tables.cpp`, `editor_assets.cpp`): the
  game tables window with its hints, the engine Assets panel scoped to the
  shown map, "Override in mod", the material edits' folder and mount, the
  `asset.*` and `model.gltf` commands, and the `--command` run.
- Asset data classes: `MaterialEdits`, `EntityModel`, `RobotTables` (the robot
  records, AI, segments and parameter rows), `SoundUsage`/`SoundEdits`,
  `McpArgs` and the core of `PreviewSession` (a mission in its own data set
  with the document's edited layers, spawn and tick).
- The effect editor (`effect_stage.cpp`, `effects_window.cpp`,
  `editor_effects.cpp`): the effect stage's preview of the selected row
  (spawn, tick, draw, scale), the window's effect list, field editors and
  reset, and the app wiring (the window made with the Tables window, its
  `effect.*` commands, the View menu item and the preview drawn over the
  view).
- The asset sources (`game_assets*.cpp`, `robot_assets.cpp`,
  `sprite_model_table.cpp`, `editor_asset_host.cpp`): `GameAssets` and
  `RobotAssets` over the engine's `IAssetSource` (textures, models, robots,
  sounds, music and everything else the browser lists, with their use and
  override panes), the `sprite_models` table source, and the `AssetsHost`
  implementation the Assets panel makes for a data set
  (materials, the viewers, the save mod's folder).
- Robot editing (`robot_type_edits.cpp`, `robot_table_source.cpp`,
  `unsaved_robots.cpp`, `robot_type_section.cpp`, `model_section.cpp`,
  `entity_commands.cpp`): the robot types as a table
  (one row a type, the robot file's keys, changed rows and new types written
  as the save mod's `robots/*.json`), the resolver the game reads while the
  rows are unsaved, the Details panel's robot section (base type, the type's
  fields through the tables, add and remove) and model section (the entity's
  model, replace/remove in a mod, its sprite models row), and the
  `entity.model`/`entity.model.add` commands.
- Play, preview and scripts (`preview_player.cpp`, `play_test_runner.cpp`,
  `play_menu.cpp`, `script_runner.cpp`, `capture_clock.cpp`, `play_test.cpp`,
  `game_process.cpp`): the Play menu and its keys, a preview of the edited
  mission in the editor's view (`PreviewSession`, the session's level built
  from the edited block, robot and weapon renderers, effects, the overlay,
  Esc back to editing), Fire trigger through `TriggerFire`, the game started
  in a second window on a scratch `_playtest` mod with reload through
  `EditorLinkHost`, the `--script` verbs (cam, tool, mouse, key, type,
  preview, stop, hold/release, window, quit, editor commands), `--capture`
  frames on the capture's clock, and the `--preview`/`--preview-camera` start.
- MCP (`mcp_service.cpp`, `mcp_tools.cpp`, a class per topic in
  `mcp_*_tools.cpp`, `mcp_entity_edits.cpp`): a Streamable HTTP
  JSON-RPC server on localhost (`--mcp [port]`, Preferences' switch and port,
  the status bar's address), the typed tools of `EditorApp.Mcp.cs`,
  `.McpWorld.cs` and `.McpData.cs` — save target/save, missions and maps
  (list, open, new, get), entities (query, get, set, place, delete,
  duplicate, move, drop, select), the trigger graph (get, connect,
  disconnect, set act/param, add, delete, verify), the tables (list, get,
  set, add, revert) and the terrain (brush, generate) — plus the deferred
  play-test and the Viewport screenshot, the engine's command, undo and redo
  tools registered beside them, and the `--script` `tool` verb that runs any
  of them without a server.
- Automation matching the C# flags: `--mission`/`--instance`/`--arena`/
  `--data`/`--mod`/`--mods-dir`/`--game`/`--look`/`--pos`/`--yaw`/`--pitch`/
  `--prefs`/`--open-menu`/`--move`/`--save-as`/`--place`/`--select`/
  `--preview`/`--click`, the offscreen runs (`--offscreen`, `--screenshot`,
  `--window-screenshot`), `--check-missions`, `--cycle-missions`, `--imgui-demo`,
  `--mcp [port]`, `--console-log`, `--dock`, `--float` and `--reset-layout`.
  `--click` runs once, after the layout's first frame and with a view area at
  least a pixel wide, as C#'s `ScriptedClick`; a pick's failure or a placement
  that finds nothing ends the run with the error count. `--select` and
  `--place` refuse unknown entities and palette items before the loop.
  `--command` runs once,
  on the first assets-panel frame (`pref`, `pref.reset` and `view_distance`
  as C#'s `RegisterPrefCommands`); `--export-gltf` (with `--export-dir`)
  writes the models and exits before the window opens; `--preview`,
  `--preview-camera`, `--script` and `--capture` (with `--capture-fps`) are
  handled.

## Remaining C# 0.38–1.1.0 work

The port follows C# 1.1.0's fixes above; these larger features are still to
port, in a sensible order:

1. Engine 0.34–0.44 (index/RGBA pages, engraving, `Mixer::Seek`, the 0.44
   touch options): the game builds against RetroEng 0.33.1, so these are
   engine-only progress not needed for 1.1.0 parity.

Nothing of C# 1.1.0's gameplay is left to port: the deathmatch bots' vehicles
(`BotRide`, 0.49) came last, and 0.41's interpolation covers the movers, the
switches, the robots, the wreck parts, the shots and the impact pieces (the
deathmatch avatars are drawn where the server's last pose put them, as in C#).

## Known deviations

- `KeptSurfaces` keeps a surface's GPU texture but not the C# port's memory
  saving: its surfaces make their pixels on first use and let them go once on
  the GPU (`ReplacementSurface.ReleasePixels`), while this port decodes a
  surface's pixels when its model is read and keeps them for the mod's lifetime.
- `HiresJob` holds its data through a `std::shared_ptr<GameData>` (the job may
  outlive the menu screen that started it); the command line passes a
  non-owning pointer because it waits for the job before the data goes away.
- `SettingsStore` uses the C++ port's own names, so the two ports' files never
  meet: the folder `SkyNET-Cpp`, the file `skynet-cpp-settings.json`, the
  format marker `skynet-cpp-settings` (C#: `SkyNET-CSharp`,
  `skynet-csharp-settings.json`, `skynet-csharp-settings`). The JSON's keys
  and order are the C# port's. The user folder is the exe's folder when a
  probe file can be written there, else the app-data folder (`%APPDATA%` on
  Windows, `$XDG_CONFIG_HOME` or `~/.config` on Linux, the game's folder as a
  last resort); `NetMenuSettings`'s `Public` is `public_game` in C++.
- The port targets C++17, which has no `std::span`: `formats::ByteSpan` and
  `formats::MutableByteSpan` (non-owning views in `formats/bytes.h`)
  stand in for C#'s `ReadOnlySpan<byte>` and `Span<byte>`.
- `Materials` has both the explicit-VFS `current(game, mods)` and a
  `current(game)` over `ModContent::files()`; the cache keys on the VFS
  pointer and a version, and `ModContent::mount` calls `Materials::invalidate()`
  (C# compares object references). `Materials::stack` is public for tests.
- `ModContent` keeps its state in one immutable snapshot with mutex-guarded
  caches (C# uses `ConcurrentDictionary`, `Volatile` and an
  `Interlocked.CompareExchange` publish); `texture()` returns
  `std::shared_ptr<const HdTexture>` so a caller never copies a level's
  textures.
- glTF images are decoded as PNG (SDL_image); a JPEG image in a mod's model is
  logged and left out, while C# also reads JPEG.
- (Gone: RetroEng's `ModMirror`.) `ModMirror` exposed the plan's `remove` list; the C# record calls it
  `Delete`.
- `Level` draws the enhanced look's lighting, emissive lamps, flames,
  atmosphere and effects (`LookLighting`, `FireFlames`, `EmissiveLamps`, the
  haze cue and the sprite tint): `apply(Look::Enhanced)` turns them on when
  the renderer has lighting; the mods' replacement art is drawn in both
  looks. The dropped weapons are drawn through `WeaponRenderer::draw_drops`.
  `MapBlock` carries the format, the source hash and the shared `MapGround`
  layer; `Level::load` takes a baked block from a `BlockStore` and otherwise
  bakes the map in memory. Its draw needs a renderer, so the tests cover the
  CPU side (queries, bucket merging, `without()`, the bake, the terrain crop
  and the block/ground formats) only.
- The HD art hooks are in: `TextureStore` asks the level for a record's or a
  bank's HD image (`material_of_record`, `material_of_bank`, `hd_image_for`)
  and swaps it in with `Renderer::replace_texture`, the relief map as the
  colour texture's next layer; `Terrain`'s HD atlas takes the tiles only when
  all share one scale, fills the missing relief maps with `flat_relief`
  (four bytes per texel: the normal facing out, fully rough) and uploads the
  atlas relief alongside the colour.
- `LevelBehaviour` is the local/server logic only: the Net partial
  (`LevelBehaviour.Net.cs`: the client role, intents, the tick from wire rows
  and `_fired`) joins with the Net port.
- `GameSession` follows GameSession.cs: its table is `MissionTable::playable`
  (the game's rows plus the mods' added missions at construction), a mission
  file comes from the `missions` provider when one is set (the app's provider
  is the `BlockStore`'s files), else from `ModMissions`, else from
  `MissionGenerator`; the chosen file's start map must be loadable. Briefings
  come from `MDMDBRIF.BSA`, else from the mods.
  A map's baked block comes from the `blocks` provider (`BlockStore::load`),
  which also gives the level collision; a missing or refused block falls back
  to the in-memory bake. Re-entering a map uses the map file
  parsed on the first entry where C# re-parses (the data is the same);
  `reload_map` builds a fresh state. `capture` is
  `capture(when_ticks)` plus a no-argument `capture()` that stamps the system
  clock, and the save's clock is DateTime ticks as in the C# port.
- `VehicleController` leaves out the C# `Prof.Zone(GameZones.Vehicle)` wrapper
  (no profiler in the port). `CockpitRenderer` builds its meshes lazily, as
  C#, but
  `ReplacedModels::mesh` takes the DOS `Model3D` by reference and keeps it
  owned by the renderer (C# passes the same object).
- `WeaponRenderer` draws both looks: with lighting the effects are unlit and
  the other sprites take the hemisphere tint, and with PARTICLES on the
  enhanced look's sparks, dust, fireballs and smoke are drawn (`ImpactEffects`)
  in place of the DOS impact sprites. Its draw needs a renderer, so the tests
  cover the static frame capture only.
- `MessageBox::set_layout` always rewraps: C# skips an unchanged advance
  delegate, but a `std::function` has no equality. The typed character count
  is carried over, so the box shows the same text.
- `ReticleShape` builds its rects through `std::map`, so they come out in a
  different order than C#'s `Dictionary`; the rects themselves are the same.
- The Hud's drawing needs a renderer, so `tests/ui/hud_tests.cpp` covers the CPU
  side (geometry, formatting, wrapping, typing, the reticle shape) only.
- CMake regex has no `{n}` repetition; the embedded table arrays in
  `build/generated/embedded_tables.cpp` are one long line each.
- The debug overlay's frame sections line is empty and its GC memory figures
  are zeros: the port measures no frame sections and has no garbage
  collector; the zone timer carries the frame's parts instead
  (`dev_overlay.cpp`).
- `--hidden` and `--shot` remain shorthands for `--offscreen` and
  `--screenshot`. The data folder comes from `--data`, `SKYNET_DATA` or
  `GameDataLocator`; Future Shock's folder is found by
  `GameDataLocator::other_game_dir` beside SkyNET's. The blocks live in `mods`
  beside the executable (`--mods-dir`): the stale ones are baked into
  `cache/skynet/`/`cache/shock/` before the first map (printing
  `PREPARING GAME DATA n/N`), and levels, their collision and mission files
  come from it, with the raw files as the fallback.
- `--menu-script` drives the menus for checks (`select`, `accept`, `type`,
  `run`, `key`, `hold`/`release`, `pad`, `die`, `shot`, `print`,
  `wait`/`sleep`, `quit`); it is a port extra for automated runs.
- The game's `AudioDevice` is driven by SDL's audio callback alone; the app
  never calls `AudioDevice::update` (C# `AppHost` doesn't either, only the
  editor's `EditorAudio` does). Under `--capture` (with `--capture-fps`) the
  device is muted and the `AudioCapture` pulls every fixed step's mix into
  `audio.wav` beside the frames, the capture's clock driving the loop; the
  editor keeps C#'s `update` call. An extra per-frame `update` in the game
  mixed and dropped another frame of audio between captured steps, leaving a
  735-sample gap and a waveform jump at every step's seam (heard as rain
  crackle).
- Random content uses `Pcg32` where C# uses `System.Random`: weather waits,
  drop and dust hashes, one-shot choices and similar schedules differ run to
  run between the two builds while their distributions and structure match.
  Demo hashes and other recorded state are unaffected.
- `AirView`/`RainView` carry pointers to the weather tables, as C# shares its
  `Weather` object by reference. `Weather::current()` returns by value, so the
  tables must be copied into the air and rain (and the air's copy pointed at
  directly): a conditional such as `on_ ? weather_ : Weather::none()` makes a
  temporary, and every pointer taken from it dangled once `capture` returned.
  The frame build then read whatever held that stack: dust sheets came out
  saturated blue, the haze red and the sky clear instead of hazy. Both views
  now point at long-lived copies; a forced dust cloud (`--console "weather
  gust"`), which reliably overwrote the stack, is the reproduction.
- The renderer's cull (`Renderer::culled`) hands back the kept draws by
  reference (a job's list, the stereo cache, or `inline_culled_`, reused on the
  next cull of that thread) instead of a fresh vector; a pass copies no
  `DrawCommand`s. C# returns a new list per cull. The frame times are within
  run-to-run noise, but a complex scene no longer copies its draw list several
  times a frame.

## C# 1.2–1.6: infra (package G1)

- `storage::DataVersions`/`KnownData` fingerprint MDMD*.BSA as C#; the hash
  cache (`cache/datahash.txt`) stamps a file with .NET UTC ticks (`stat` /
  `GetFileAttributesExW`), so both ports' lines agree. SHA-256 reads a whole
  archive (at most 64 MB) at once: the engine has no streaming hash.
- The cache root is `storage::cache_folder()` (`storage::user_folder()`
  + `cache`); C# keeps it as `SettingsStore.CacheFolder`.
- `menu::DataNotice` hands IGNORE's key to a callback (the settings'
  `ignored_data` lives in `MenuSettings`, wired by the app).
- A frame model with its main model's look copies the main model's surfaces
  (no second decode) and points at them (`ReplacementSurface::origin`): one GPU
  texture per `look()`. C# shares the surface objects; the copy keeps the pixels
  in memory as before.
- (Gone: RetroEng's `ModCatalog`.) `ModCatalog::scan(mods, system)` remained beside C#'s three-argument form, the
  cache then being `storage::cache_folder()`.
- Not ported: `StorageChoice`/`StorageMigration`/`TreePaths` (the .NET
  Android project's folder picker; the C++ APK keeps its data folder).

## C# 1.2–HEAD: campaign integration (package G5)

- Save format 11 (`SaveFile::version`; reads 1-11): 10 adds each map's
  shot-off robots (`SavedMap::shot_off`) and each robot's segments (hit
  points, shot-off bits, looks), 11 the soldier's trail
  (`SaveGame::trail`, f64 clock) and each robot's trail point. The retired
  overheat flag keeps its byte (always 0); `SavedVehicle::overheated` and its
  demo hash input are gone, as in C#. Labels count the campaign's missions
  (Future Shock's 7 is the 6th).
- `GameSession`: radiation (`Radiation`, charged per DOS frame,
  `radiation_dose()`), the hit flash (`HitFlash`, `Soldier::survived`),
  objectives-left status lines, the mission end waiting for the typewriter
  (`typing`, HUDTEXT's advance), new games in full armour, a win carrying
  +1/2 health and +0.5 armour (none from a vehicle) and the next mission's
  ammo (`MissionGrants`), pickups within 80 of the eye, a pickup selecting
  only a new gun, items on `SpriteRules::foot`, crate drops on
  `SpriteFloor::below` (`drop_foot`), borrowed ground (`load_wld_for`),
  `weapons().ground`, records padding blasts with their .3D radius and
  sparing hit-flip switches, shot billboards (`SpriteTarget`: Bishop),
  stage blasts at the plain origin and destruction effects on the viewer's
  side with DOS sizes (`DestructionTable::spreads/listed/spread_of`), robots
  blocking the soldier (`RobotColliders`, `player_world()`), shot-off
  segments kept per map, `steering()`, Future Shock reading SkyNET's
  MDMDBRIF.BSA. `VehicleRig` moves in `player_world()`.
- `SoundBank`: Future Shock's missing sounds from SkyNET's archive,
  `LoopHandle::set_rate`. `CampaignControls`: weapon keys 1-7 as groups,
  `next_thrown` (ITEM touch button), `triggers_held/without_triggers` (#30).
  `MissionTable` movie names, `WinMovieSlot`; `hurt` in PlayScript and the
  console.
- Fixed in passing: `take_pickups` read a pickup through a reference the
  erase had moved.
- The touch layout slots and FIRE-aims came with G8b.
  Tests: `tests/gameplay/session_dos_tests.cpp` (fixtures `tests/saves/*.sav`, #23's
  format-9 Future Shock saves).
- App (`AppHost`): the system mod in `storage::cache_folder()` (app, tools,
  editor) with CHECKING / PREPARING GAME DATA, the loading screen
  (`draw_loading`; Future Shock's own art; hidden for in-tick exits; the DM's
  player models), the data-version check into `MenuContext::unknown_data`,
  PerfLog, the cache root for mods and hi-res textures, the console history in
  `logs/` (migrated), mount-only MODS taps, late-latched mouse look, jeep revs,
  HUD lock / radiation / satchel countdown / crosshair, the #30 menu-click
  latch, a demo's end back to the title, G8a's movies (opening, credits, win
  and briefing movies via `WinMovieSlot`) and the LOAD tabs' slots.
- The laser scope (`scope_inset.cpp`, AppHost.Scope.cs): the scene again
  as an `OverCanvas` inset over the DOS gun's monitor, `LaserScope::magnify`
  about the crosshair, `ViewRemap` table = `LaserScope::remap`, ramp =
  `AppTools::scope_ramp` (a grey palette's remap), the sky's green under it.
  The ORIGINAL hit flash: the scene again as an `UnderCanvas` inset through
  the SHADE.003 row's single-level shade table (`flash_tables`); ENHANCED
  keeps the red fill. GPU paths compile-verified only; `scope_ramp` is
  tested in `app_tests.cpp`.
- The load stages (8f627abb): "Preparing the map..." (1/2, not in DM) builds
  the automap index (`prepare_automap`) in the load instead of on the first
  played frame; "Preparing textures..." (5/6) flushes the uploads
  (`Renderer::flush_uploads`).
- Done: `mods_window.cpp` scans mods with the cache folder (fixed in the review batch).

## C# 1.4–HEAD: ENHANCED lamps, look, baked light (package G6)

- Lamps, HUD lift, near plane (part A1): EmissiveLamps merges lamps per
  200-unit world cell and facing (merge_cell), cap 512 (weight, mesh, cell
  order). Floor/desk panels hang lamp 150 u above, omni. Bank-204 lit pendants
  -> steady bulbs; a map light within 128 across / 160 up-down moves to it
  (not lamp posts). Hand lights from assets/lights/<game>.json (embedded) + mod
  lights/lamps.json ("lights", "cut" keys). Shipped rows are bake input
  LIGHTS:MAP.NNN (LampSpots::shipped_rows_of; floats std::to_chars shortest,
  colours .NET "<r, g, b>"). 3D VIEW HUD SIZE/HEIGHT (hudSize 30-100 def 60,
  hudLift 0-30 def 15) -> LensProfile canvas_scale/canvas_lift, also
  --viewer. Near plane SceneDepth::near_plane=4 (#72). SceneDepth test uses
  mt19937(72) not C# Random; at gap 6 / distance 3992 relative bound instead
  of zero.
- Look, shadows, flashes (part A2): LookGrade/LookLighting follow C# HEAD
  except #61 (until engine 0.66); For(Level, MenuSettings) =
  LookLighting::for_level; level_draw.h free caster_of;
  Terrain::ground_material public static; reflection_probes shared list;
  MuzzleFlashes::queued() for tests; LookGrade rounds half-to-even.
- Baked light and reflections (part B): IrradianceScene, IrradianceFiles,
  IrradianceJob, ReflectionFiles, ReflectionPlacement
  (`game/enhanced/irradiance_*`, `reflection_*`); AppHost.Irradiance.cs,
  AppHost.Reflections.cs and AppHost.DataVersion.cs's IrradianceOf in
  `irradiance_loader.cpp` / `reflection_loader.cpp` (`// G6:` calls in
  `enter_level`: `set_irradiance(irradiance_of())` after Level::load,
  `load_reflections()` after apply_look). `--bake-irradiance MAP|all`
  (`AppTools::bake_irradiance`); `main` deletes the legacy `lighting/` beside
  the game. Files are C#'s: `.reiv` = IrradianceVolume::to_bytes,
  `.reprobes` = "SNRP" + ReflectionProbe::to_bytes, the same keys (bake
  version 4, capture version 1), so a C# cache is read as is.
- Deviations: IrradianceJob's worker is a detached std::thread (C#'s
  background thread); the input lambda owns copies of the block and the
  MapFile and a shared_ptr to the data, so a bake left by Esc / quit finishes
  unseen safely. failure() is "no input", "out of memory" (std::bad_alloc) or
  the exception's what() (C#: the exception type's name). Cancel (C# has
  none): ~IrradianceJob sets the bake's `settings.cancel` (engine
  BakeCancelled; failure "left", never a failed bake); `start(input, bake,
  previous)` cancels `previous` and waits for its worker's end before its
  input. AppHost: entering another map than the parked bake's cancels it
  and bakes the new map at once (C#: an abandoned bake runs on and a new
  one starts beside it); the same map still resumes the parked bake. ReflectionFiles'
  Save/Load are to_bytes/from_bytes (byte vectors, ReflectionFilesError).
  ReflectionPlacement::For is `of(block, ProbeSite, far)` (enum, not bool).
  The look key's mods are AppHost's mounted list (`mods_mounted_`), C#'s
  `ModContent.Files.Mounts` names. LookBounceTests and the "no probes" case are in
  `look_g6_tests.cpp`, the fingerprint test in `storage_tests.cpp`.
  Tests: `irradiance_files_tests`, `irradiance_job_tests`,
  `irradiance_scene_tests` (MAP.242 with SKYNET_TEST_DATA),
  `reflection_tests`.

## C# 1.6–HEAD: ENHANCED weather on the engine, #61 (package G7)

- Weather on RetroEng's WeatherSystem (a9e667cc, bd718db3, ef018c31): the
  CPU rain streaks, storm pulses, particle bolt and flash on Lighting are
  gone (Storm::lit/sky_of/draw, StormStrike/StormFrame, RainView,
  Rain::drops/draw, EffectPreview's lightning). WeatherMap (new) maps the
  mods' files to retroeng::render::Weather in world units; WeatherSky owns
  the WeatherSystem on the frame build (SkyFrame from capture_lights),
  keeps the deck colour (volumetric albedo on desktop, flat colour on
  Android), fire underlight, hidden stars, haze and dust, bolt by the
  effects table's lightning row, stars washed by the flash. Storm only
  queues thunder from WeatherSystem::struck (Storm::post, mutex-guarded;
  C# ConcurrentQueue); a scene change drops the old map's strikes; storm
  interval capped at 3600 s. Fixed a use-after-free the 1.1 port had: the
  mixer keeps a raw Sound pointer, so Storm now keeps each made thunder
  alive for its length + 1 s (C#'s GC did). Wind reads the engine's Wind::at at the eye
  (max_gust 2); Air no longer drifts the deck (the engine does).
- Rain/wind loops no longer clip (3f754486): RainHiss::level caps at peak
  0.95, hiss_rms 0.11, howl_rms 0.18, Rain::hiss_gain 0.49, WindHowl::gain
  0.2.
- #61 (aa887e47): the own muzzle flash is ShadowRole::Flash; LookLighting
  adds LampShadows::flash_slots_for (1 at High) to point_shadow_count, sets
  flash_shadow_slots and point_shadow_hold (flash_hold_seconds 0.15);
  LampShadows' weapon reserve counts Lamp-role casters only. This
  supersedes G6 part A2's "except #61" note.
- Latency (36ee8f58, #51): app_host's `set_vsync(renderer, mode)` helper
  sets Latency::Smooth with VSync On, Low otherwise, at all five C# sites.
- Deviations: RainHiss with Pcg32 (not .NET Random) peaks a little higher,
  so the 0.95 cap leaves its RMS ~2 % under hiss_rms (test allows 3 %).
  WeatherSky blends to a changed weather when WeatherMap::of's
  result differs (C#: Weather object identity), so a new map's own deck
  cover can also trigger a blend. The EffectTable lightning-preview "draws
  nothing" check is not ported (no recording renderer in C++ tests).
  Tests: `weather_g7_tests` (Storm, Weather hiss, ThunderHeard, Air wind
  and WeatherMap, deck, SunsetSky haze-alone, RainHiss); old CPU-rain/storm
  blocks removed from `enhanced_tests`; #61 cases in `lamp_shadows_tests`.

## Parity audit fixes (gaps from the C# 0.38-1.1 window)

- 648db0bd: `DmRide::step_out` steps 90 right of the vehicle heading and
  40 up (as BotBrain), not DOS's fixed {20,40,0}, which landed inside the
  parked hull. Test `parity_gaps_tests` out_of_an_hk_clear_of_hull.
- 9ddc6110: `Rebind::restore` skips an action already holding its saved
  keys (as a set). The C++ input lists keys in scancode order, so the
  order swap never occurred; ported for parity.
- d7c1f3cc: `DmHud::board_scaled` gives the board its own whole-number
  scale (height/300 per DOS pixel), stepped down to fit 60 % of the width.
- 01dba8e2: `EditorPrefs::default_path` lives in the user folder;
  `move_beside_settings` moves SkyNetEdit.json/.imgui.ini from the exe
  folder and cache/ (newer wins). No C++ test (editor core not linked
  into skynet_tests).
- EditorApp CoverWorld: `EditorApp::cover_world` (outdoor, lighting on,
  mod weather) feeds `EnhancedEffects::gather`, so dust and rain settle
  on the level and live ground. Dropped with the live ground it points to.

## C# 1.7.0 – 1.7.1

- e1d0751 (#63): enhanced LASER* bolts half as wide, twice as long, unlit
  and bright (`WeaponRenderer::bolt_scale`/`bolt_material`); DOS's look 1:1.
  `ModelMesh::draw` takes a material in place of the part's.
- 2f71bf3 (#25): GAMEPLAY > FULL PICKUPS (`campaign::FullPickups`,
  `GameSession::full_pickups`, `LevelPickups::full_line`), in the settings and the demo
  header and events. Test `full_pickups_tests`.
- 452c303 + fdf9c78 (#62), as their net result:
  `LookLighting::sprite_material` (engine `SpriteLight::Sun | Probe`) for
  level sprites and weapon billboards.
- ad18b08, a9c5e6d, 0377841 (#70): MUSIC = SOUNDFONT. `HmiSequencer` is
  the clock both synths share; `SoundFontSynth` plays through a C++ port
  of MeltySynth 2.4.1 (`src/audio/meltysynth`, MIT,
  `THIRD-PARTY-NOTICES.txt`), C#'s synth: same events, same samples
  (`meltysynth_tests` holds C# reference values), level 1.25. `SoundFonts`
  (soundfonts/ beside the game), `MusicPlayer::use_sound_font` with the
  fallback to the port's synth. Tests `sound_font_tests` (tiny .sf2 built
  in `tiny_sound_font.h`), music rows in `menu_tests`.
- f76dee5 (+ edfdbc6, no golden here): SkyNET's start list gains record 13;
  `MotionDetector::scan(robots)`, `Robots::listed`,
  `GameSession::detector_active`/`scanner` (`RobotScanner`), `ScannerView` shared with
  `DmHud`. Test `campaign_scanner_tests`.
- 58767ec + 743eac6 (#74): the fix is the engine's key names; the game
  keeps the binding tests (`campaign_tests`).
- Skipped: 0206c98 (C#'s console docs), changelogs, release bumps.

## Weather removed (2026-11-30, as in C#)

- The mods' weather (`weather/*.json`: storm, rain, clouds, haze, dust, wind),
  its sounds, the console's `storm` and `weather`, LampGlow and the effects
  table's `lightning` row are gone; the sections above on them are history.
  The maps' own decks still drift (`CloudDrift`).
- POINT CLOUD (engine and game) and TERMINATOR VISION are gone the same day;
  so is the disk cache of decoded HD textures (`TextureCache`).
