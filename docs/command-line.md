# Command line

`skynet-sdl --help` prints the options (started from Explorer: in a message
box). Options take `--option value`; the network options also take
`--option=value`. A bad option prints the error and exits with code 2.

Settings changed by an option apply to this run only; the settings file is
left as it is.

Contents:

- [Common launches](#common-launches)
- [Start and data](#start-and-data)
- [Window, display and look](#window-display-and-look)
- [Stereo and head tracking](#stereo-and-head-tracking)
- [Audio](#audio)
- [Demos and video capture](#demos-and-video-capture)
- [Network deathmatch](#network-deathmatch)
- [Dedicated server](#dedicated-server)
- [Logs and the console](#logs-and-the-console)
- [Testing and headless tools](#testing-and-headless-tools)
- [Android](#android)
- [SkyNetEdit](#skynetedit)
- [skynet-master](#skynet-master)

## Common launches

```
# Start on MAP.230 without the mission screen, data elsewhere
skynet-sdl --data D:/SkyNET/GAMEDATA --map 230 --no-briefing

# Record mission 1 to demos/run1.sndemo, then play it back
skynet-sdl --mission 1 --record run1
skynet-sdl --playdemo run1

# Benchmark: play a demo as fast as it renders
skynet-sdl --timedemo run1 --benchmark

# Host a deathmatch on MAP.605 with 4 bots, 10 minutes, cheats allowed
skynet-sdl --host=MAP.605 --bots 4 --time 10 --cheats

# Join it
skynet-sdl --join=192.168.1.20:27015 --name ALICE --class terminator

# Render a 10 s, 60 fps video of a camera flight without the HUD
skynet-sdl --map 270 --look enhanced --capture D:/video/frames \
  --capture-fps 60 --capture-frames 600 --camera-path flight.txt --no-hud
```

## Start and data

| Option | Effect |
|---|---|
| `--data <dir>` | the game's data folder or the SkyNET folder holding `GAMEDATA`. Else `SKYNET_DATA`, else `gamedata` beside the game, else the folder picked before, else the game asks |
| `--pick-data` | asks for the SkyNET folder again and remembers it |
| `--mission N` | starts mission N of the mission table (its mission screen, its first map) |
| `--map N` | starts on MAP.NNN, in the mission of its decade |
| `--no-briefing` | no mission screen at a mission start |
| `--pos x,y,z` | the eye position (world units, Y up, -Z north), in noclip; default the player start, walking. The console's `pos` prints it |
| `--yaw deg`, `--pitch deg` | the view: yaw about +Y (0 looks north, -Z), pitch up positive |
| `--difficulty low\|med\|high` | DIFFICULTY: the robots' fire rate and the damage both ways |
| `--robot-ai classic\|improved` | ROBOT AI: DOS's robots or the improved ones |
| `--mod <name>[,name]` | mods from `mods/<name>/`, in load order (later wins), instead of the MODS screen's list |
| `--no-mods` | no user mods this run |
| `--mods-dir <folder>` | the mods folder (default `mods` beside the game) |
| `--editor-link <port>` | SkyNetEdit's play-test channel (127.0.0.1 UDP); set by the editor's Play-test |
| `--workers N` | the job pool's worker threads (0: none) |
| `--help` (also `-h`, `-?`, `/?`) | the options |

## Window, display and look

| Option | Effect |
|---|---|
| `--width N`, `--height N` | the window's size (default setting 1280 x 720) |
| `--fullscreen` | fullscreen at the desktop's resolution |
| `--gpu vulkan\|d3d12` | the graphics backend (Windows default Vulkan) |
| `--novsync` (also `--no-vsync`) | draws unpaced (frame-time measurements) |
| `--look original\|enhanced` | DISPLAY's LOOK |
| `--renderer default\|ascii\|engraving` | DISPLAY's RENDERER |
| `--detail low\|med\|high` | RENDER DETAIL: far clip and depth-cue start |
| `--shadows off\|low\|high` | ENHANCED OPTIONS' SHADOWS |
| `--aa off\|fxaa\|msaa2\|msaa4` | ENHANCED OPTIONS' ANTI-ALIASING |
| `--hud classic\|modern` | DISPLAY's HUD STYLE |
| `--hires-hud` | the 640 x 480 panel art (MDMDHRES.BSA) |
| `--fps` | the FPS readout (F11 / `fps` keep it in the settings) |
| `--debug-overlay` | the debug overlay (F12 / `debug` keep it in the settings) |
| `--touch` | the on-screen touch controls always shown in play (their desktop layout) |

## Stereo and head tracking

| Option | Effect |
|---|---|
| `--stereo <layout>` | stereo output: `off`, `sbs`, `sbsr`, `sbsfull`, `crossview`, `tab`, `tabr`, `int`, `intr`, `viewer`; not saved |
| `--canvas-depth <units>` | the HUD's and menus' depth in stereo (0: zero parallax) |
| `--viewer <lens>` | the phone viewer's lens: `generic`, `cardboard1`, `cardboard2`, `flat` |
| `--stereo-grid` | a test grid instead of the eyes (checks the lens alone) |
| `--screen-mm <mm>` | the screen's width for the viewer's lenses (desktop tests) |
| `--head off\|gyro\|scripted` | head tracking (`scripted`: a slow sweep, for desktop tests) |
| `--aim coupled\|decoupled` | whether the head turns the aim (`decoupled`: the body follows slowly) |

## Audio

| Option | Effect |
|---|---|
| `--no-music` | no score |
| `--no-sound` | mutes everything |
| `--music-wav out.wav [seconds]` | renders the map's song (default 30 s) to a WAV file and quits |

## Demos and video capture

Demos are `demos/<NAME>.sndemo` beside the game; a path works too. The
console has matching commands ([console.md](console.md#demos)).

| Option | Effect |
|---|---|
| `--record NAME` | records a demo from the start of `--mission` / `--map`; written when the run ends or on the console's `stop`. With `--host` / `--join`: a network demo |
| `--playdemo NAME` | plays a demo and reports a desync |
| `--timedemo NAME` | plays a demo as fast as it renders, reports the frame rate, quits |
| `--benchmark` | with `--playdemo` / `--timedemo`: skips the per-tick desync checks |
| `--rehash NAME\|PATH` | plays a campaign demo's inputs and writes it again with this build's checks (after an intended gameplay change); the old file is kept as `NAME.sndemo.old` |
| `--capture <dir>` | saves every frame as `<dir>/frame_000000.bmp`, ...; each frame is one fixed step of 1/fps s, one thread, no VSync, HUD included; works with `--offscreen` |
| `--capture-fps N` | the capture's frame rate (default 60) |
| `--capture-frames N` | quits after N captured frames |
| `--camera-path file` | the camera flies through the file's keys by the capture's clock; no gun or panel |
| `--no-hud` | no gun, panel, hit flash or deathmatch read-outs |
| `--freeze` | no simulation ticks once the map is in, fixed animation clock: two runs draw the same frame |
| `--screenshot file.bmp` (also `--shot`) | saves the last frame |
| `--frames N` | quits after N frames |

A `--camera-path` file has one key a line, `seconds x y z yaw pitch`, in the
units of `--pos` / `--yaw` / `--pitch`:

```
0   58159 1235 -53896  86  0
5   59000 1400 -52000 120 -5
10  60500 1600 -50000 160 -10
```

## Network deathmatch

`--host` or `--join` starts a deathmatch in the game's window. With
`--headless` (or `--smoke`) it runs without a window. Default port 27015.

| Option | Effect |
|---|---|
| `--host=MAP.NNN` | hosts that arena (default MAP.605) |
| `--join=HOST[:PORT]` | joins a game (default 127.0.0.1) |
| `--find=NAME` | finds the server of that name in the master server's list and joins it; needs `--master` |
| `--port N` | the port (host: 0 = any free one) |
| `--name NAME` | the player's name (default PLAYER) |
| `--class human\|terminator` | the class |
| `--avatar 1-13` | one of DOS's avatars (sets the class too) |
| `--classes dos\|balanced` | host: the CLASSES rule (default balanced) |
| `--bots N` | host: bots, 0-12 |
| `--bot-skill 0-2` | host: bot skill (default 1) |
| `--time N` | host: time limit in minutes, 0-180 (0: none) |
| `--goal points\|kills\|lives\|time` | host: the round's goal (default the arena's) |
| `--goal-limit N` (also `--frags N`) | host: the goal's limit (0: none) |
| `--cheats` | host: the console's cheats work in this game |
| `--password TEXT` | the game's password |
| `--public` | host: lists the game on the master server; needs `--master` |
| `--master HOST[:PORT]` | the master server (also the join screen's INTERNET tab without `--host`/`--join`) |
| `--bind IP` | host: serves on this address only; without `--host`: a game started from the menus does |
| `--no-discovery` | host: does not answer the LAN browser |
| `--headless` | no window: the host serves the arena, a client joins; each stands at a spawn; the log on stdout. For scripts and tests |
| `--smoke[=dedicated]` | a two-process self-check (see each other, trade one hit); `dedicated`: against a dedicated server |
| `--quit-after S` | gives up after S seconds |

Master server details: [multiplayer.md](multiplayer.md).

## Dedicated server

```
skynet-sdl --dedicated --config server.json
skynet-sdl --password-hash "secret"
```

No window, GPU or sound. The log goes to stdout and to the config's log
file; commands come on stdin ([console.md](console.md#dedicated-server-console)).

| Option | Effect |
|---|---|
| `--dedicated` | runs a dedicated server |
| `--config FILE` | the server's config (`server.json`) |
| `--data DIR` | the data folder |
| `--port N`, `--bind IP`, `--master HOST:PORT`, `--classes dos\|balanced` | override the config |
| `--quit-after S` | stops after S seconds |
| `--password-hash TEXT` | prints a `password_sha256` for the config and exits |

## Logs and the console

| Option | Effect |
|---|---|
| `--console "lines"` | opens the console and runs the lines (`;` between commands) once the game has started; the history is not kept then |
| `--console-log` | the log on stdout too (the cmd window the game was started from) |
| `--log-dir <dir>` | the log files' folder (default `logs` beside the game, else the app-data folder) |
| `--offscreen` (also `--hidden`) | a hidden window and no sound; `SKYNET_OFFSCREEN=1` does the same for every run |

Example: `skynet-sdl --map 210 --console "god on; give all"`.

## Testing and headless tools

| Option | Effect |
|---|---|
| `--menu-script "steps"` | drives the menus, one step a frame, `;` between steps: `up`, `down`, `left`, `right`, `accept`, `back`, `esc`, `select ID`, `wait N`, `sleep MS`, `shot file.bmp`, `print`, `die`, `key NAME`, `hold NAME`, `release NAME`, `pad BUTTON`, `type TEXT`, `run COMMAND`, `quit` |
| `--play-script file` | headless: plays a script through the game session; exit 1 when a check fails; with `--screenshot` it runs windowed |
| `--walk-test N` | headless: walks forward N ticks (60 Hz) and prints the feet every half second |
| `--walk-to x,z` | with `--walk-test`: steers towards a point |
| `--walk-run` | with `--walk-test`: holds RUN |
| `--walk-every N` | with `--walk-test`: prints every N ticks (default 30) |
| `--fire-test` | headless: fires the UZI, swings the pipe, throws a pipe bomb, fires a rocket; prints every hit |
| `--fire-demo` | windowed: fires the UZI for a second and throws a pipe bomb |
| `--bake` | bakes missing or stale map blocks (`cache/skynet`, `cache/shock`) and exits |
| `--rebake` | bakes every map block again and exits |
| `--bake-irradiance MAP\|all` | bakes the ENHANCED look's bounced light of a map, or every map, and exits |
| `--gen-hires <mods dir>` | upscales the textures into a hi-res mod (not in `--help`) |
| `--banks N[,N...]` | with `--gen-hires`: only these TEXTURE banks (not in `--help`) |
| `--gen-relief <mod dir>` | makes relief maps for a hi-res mod (not in `--help`) |
| `--gen-materials <file>` | writes a guessed material table as JSON (not in `--help`) |
| `--threads single\|split` | `single`: everything on the main thread; `split` (default): simulation and frame build on threads of their own |
| `--churn` | stress: a worker thread makes and destroys textures and meshes every frame |
| `--gpu-debug` | SDL_GPU's debug mode: the D3D12 debug layer or the Vulkan validation layers |
| `--depth-sharing on\|off` | diagnostics: the ENHANCED scene pass reuses the depth pre-pass (default off) |

Example, a screenshot without a visible window:

```
skynet-sdl --offscreen --map 280 --pos 1000,500,-2000 --yaw 90 --frames 30 --screenshot view.bmp
```

## Android

The app passes `--data`, `--mods-dir` and `--log-dir` itself from its setup.
Further options go in `args.txt` in the app's own external folder
(`Android/data/<package>/files/`), one argument a line; only adb reaches it.
A run started through adb with `--data` skips the setup. `--touch`,
`--head gyro` and `--viewer` are the options most useful on a phone.

## SkyNetEdit

`skynetedit --help` prints these options.

| Option | Effect |
|---|---|
| `--mission N` | the mission to open (default where the editor was, else 1) |
| `--game skynet\|shock` | the data set whose missions open |
| `--arena N` | opens deathmatch arena MAP.N instead of a mission |
| `--instance ID` | the instance shown first |
| `--data <dir>`, `--pick-data` | the data folder, as the game's |
| `--mod <name>[,name]`, `--mods-dir <dir>` | mods, as the game's |
| `--look original\|enhanced\|flat` | the viewport's look |
| `--pos x,y,z`, `--yaw deg`, `--pitch deg` | the camera |
| `--width N`, `--height N` | the window (default 1600 x 900) |
| `--gpu vulkan\|d3d12` | the backend |
| `--offscreen` | a hidden window |
| `--screenshot file.bmp` | saves the 3D view of frame N (`--frames`, default 3) and quits |
| `--window-screenshot file.bmp` | the whole window of that frame too |
| `--frames N` | quits after N frames |
| `--capture <dir>`, `--capture-fps N`, `--capture-frames N` | video frames, as the game's |
| `--script <file\|steps>` | a scripted take, a step a frame |
| `--click x,y` | a left click at that pixel of the view |
| `--check-missions` | opens every mission; exit 1 on an error |
| `--check-ids` | draws every panel; exit 1 on an ImGui ID conflict |
| `--cycle-missions N,M,...` | opens the missions in turn; exit 1 on an error or leak |
| `--prefs <file>` | the preferences file (default `SkyNetEdit.json` beside the editor) |
| `--game-settings <file>` | the game's settings a preview reads (never written) |
| `--open-menu <name>` | that main menu shown open |
| `--move key,dx,dy,dz` | moves an entity of the shown level |
| `--select key` | selects an entity and flies to it |
| `--preview`, `--preview-camera` | plays the shown instance from its start or the camera |
| `--place kind:text` | arms a Place palette item; `--click` places it |
| `--save-as <name>` | saves the layers to mod `<name>` when the frames run out |
| `--dock <panel>[,panel...]`, `--float <panel>`, `--reset-layout` | layout checks |
| `--command "<line>"` | runs editor commands once open (`;` between them), e.g. `asset.open texture 210/002`, `table.open weapons` |
| `--export-gltf NAME\|all` | writes .3D models as glTF 2.0 `.glb` and quits |
| `--export-dir <dir>` | where `--export-gltf` writes (default `gltf`) |
| `--mcp [port]` | serves the editor to AI agents over MCP on `http://127.0.0.1:port/mcp` |
| `--splash [file.bmp]` | shows the start-up splash in an automated run too |
| `--imgui-demo` | ImGui's demo window |
| `--console-log` | the log on stdout too |
| `--help` | the options and the editor's keys |

The Preview console's commands: [console.md](console.md#skynetedit-preview-console).

## skynet-master

```
skynet-master [--config master.json] [--port N] [--bind IP] [--quit-after S]
```

The master server for internet games. It reads `status`, `list` and `quit`
on stdin. Config keys and operation: [multiplayer.md](multiplayer.md#running-the-master).
