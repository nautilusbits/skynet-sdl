# SkyNET SDL

An unofficial port of *The Terminator: SkyNET* (Bethesda Softworks, 1996) that
also plays *The Terminator: Future Shock*, with a level editor (SkyNetEdit).
You need your own copy of the game: no game data is included.

![HK tanks and HK-Aerials fight at sunset on MAP.270, ENHANCED look](docs/media/hk-battle.jpg)

## 2.0.0: rewritten in C++

Up to 1.8.0 the port was written in C#. From 2.0.0 the game, the editor, the
master server and the Android app are C++, on our own engine, RetroEng. The C#
code stays on branch `csharp`; 1.8.0 is its last release.

What that changes for players:

- The game reaches the main menu in about a second. The first start prepares
  the maps about 80 times faster than 1.8.0 did (on a phone, 100 s became
  1.3 s).
- Frames cost less: the level's static draws are kept in draw sets, flames,
  robots and sprites cost less to build, and ENHANCED is cheaper on mid-range
  GPUs.
- Fixes against DOS behaviour, including most of GitHub issues #79 to #92
  (#83, #88 and parts of #87 and #89 are still open): robot bolts and their range, drones and mines, hanging laser
  cannons, turrets, walkers on catwalks, the laser rifle's aim and sight,
  mouse sensitivity, map arrivals.
- A reworked editor: plain labels and help on every item, Preview with the
  game's console, Inspect and Fire trigger, autosave, box select.
- Android: a new signing key. Uninstall the old app once before installing
  2.0.0, and back up your saves first (see [Android](#android)).

The full list is in [CHANGELOG.md](CHANGELOG.md).

## The game

The port reads the DOS game's own data files and never changes them. It plays
both campaigns, SkyNET and Future Shock, with saves, demos and the DOS menus.

Two looks, switched under OPTIONS > DISPLAY > LOOK:

- **ORIGINAL** draws the game as SKYNET.EXE draws it.
- **ENHANCED** adds dynamic lights, shadows, bounced light, sky and haze, and
  improved surfaces.

![ORIGINAL on the left, ENHANCED on the right, MAP.270 at sunset](docs/media/original-enhanced.gif)

*The same fight drawn both ways: ORIGINAL on the left, ENHANCED on the right.*

![A laser corridor on MAP.281, ORIGINAL and ENHANCED](docs/media/original-enhanced-corridor.jpg)

*Inside, ENHANCED lights the walls with every shot and explosion.*

| | |
|---|---|
| ![Laser fire in a corridor on MAP.281](docs/media/corridor-lights.jpg) | ![A night street fight on MAP.230](docs/media/night-street.jpg) |
| *MAP.281: a destroyed endoskeleton burns in a corridor.* | *MAP.230 at night: a gun tower fires, a robot explodes.* |

ROBOT AI chooses between DOS's robots (CLASSIC) and IMPROVED ones that hear,
search and react to hits. DISPLAY > RENDERER also has two stylised
renderers, ASCII and ENGRAVING.

### Deathmatch

Network deathmatch on the DOS arenas, with bots that drive the jeeps and fly
the HKs. Host from the menus, join over LAN or a master server, or run a
dedicated server: [docs/multiplayer.md](docs/multiplayer.md).

![A deathmatch bot flies an HK over the arena at night](docs/media/deathmatch-hk.jpg)

*A bot flies an HK over a burning deathmatch arena.*

### Android

The same game runs on Android (arm64) with touch controls. On the first start
it asks for the game's folder: it plays it in place or copies it into the
app's storage.

2.0.0 is signed with a new key, so it cannot install over 1.8.0 or older:

1. Back up your saves: copy `Android/data/net.skynetport.skynet/files/saves/`
   off the phone (uninstalling deletes that folder).
2. Uninstall the old SkyNET app.
3. Install `skynet-sdl-2.0.0-android.apk`, start it, pick the game's folder.
4. Copy the saves back into the same folder.

Players who keep the game's folder in place (All files access) keep their
saves there; back them up anyway.

## The level editor: SkyNetEdit

`skynetedit` opens the campaign's missions, single maps and deathmatch arenas,
edits them and saves the changes as a mod. The original data stays untouched.

![SkyNetEdit: a truck cab placed on MAP.270](docs/media/editor-place.jpg)

*Place: every prop, robot, pickup, marker and light with a plain
description. Drop it into the view and move it with the gizmo; Details shows
and edits its values.*

- **Place.** Filter by name, description or your own notes; right-click to
  find an item on the map or place it where the camera looks.
- **Terrain.** Raise, lower, smooth, flatten, paint and turn the heightmap
  with a brush; import and export it as PNG.
- **Triggers.** The selected object's chain is drawn as lines in the view and
  listed in Details; the Trigger graph window shows whole chains.
- **Preview (F5).** Plays the edited level inside the editor, with your key
  bindings and the game's console (`` ` ``).
- **Inspect (F8).** In Preview, labels robots (health, damage, AI state),
  destructibles and triggers in the view, and pauses the game.
- **Fire trigger (F6).** Starts Preview from the camera and sets the
  selected trigger off.
- **MCP.** `skynetedit --mcp [port]` (or Preferences) lets AI agents drive the
  editor over MCP on `http://127.0.0.1:<port>/mcp`.
- Autosave every 3 minutes, box select, undo, F1 help on the item under the
  pointer, Help > Keys for every key.

| | |
|---|---|
| ![Trigger chain lines from a lever to the gate doors on MAP.210](docs/media/editor-triggers.jpg) | ![The terrain brush raising a ridge on MAP.270](docs/media/editor-terrain.jpg) |
| *A lever's chain to the gate doors on MAP.210.* | *Terrain mode: the raise brush grows a ridge.* |

![Inspect labels robots in Preview on MAP.280](docs/media/editor-inspect.jpg)

*Inspect in Preview: every robot's health and AI state on MAP.280.*

## Download and install

[Releases](https://github.com/nautilusbits/skynet-sdl/releases) has:

| File | For |
|---|---|
| `skynet-sdl-<version>-windows-x64.zip` | Windows x64: the game `skynet-sdl.exe` and the editor `skynetedit.exe` |
| `skynet-sdl-<version>-linux-x64.tar.gz` | Linux x64, glibc 2.28 or newer |
| `skynet-sdl-<version>-android.apk` | Android, arm64 |

You need SkyNET v1.01 and/or Future Shock v1.30 (other releases start, with a
warning that the data is an unknown version). Unpack the package and move its
files into your SkyNET folder, the one holding `GAMEDATA`:

```
SKYNET\
  GAMEDATA\          SkyNET's data (MDMDMAP2.BSA, ...)
  shock\
    GAMEDATA\        Future Shock's data (MDMDMAPS.BSA, ...), optional
  skynet-sdl.exe     the game
  skynetedit.exe     the editor
```

Run `skynet-sdl`. The game can live anywhere else too: if it finds no data
beside it, it asks for the SkyNET folder
and remembers it (`--pick-data` asks again). Future Shock shows up under NEW
GAME when its data is in `shock\GAMEDATA`.

Common options (`skynet-sdl --help` lists all):

| Option | Effect |
|---|---|
| `--data <dir>` | the game's data folder (else `SKYNET_DATA`, else `gamedata` beside the game) |
| `--mission N` / `--map N` | start mission N / on MAP.NNN |
| `--look original\|enhanced` | the look for this run |
| `--gpu vulkan\|d3d12` | the graphics backend |
| `--width N --height N`, `--fullscreen` | the window |
| `--difficulty low\|med\|high` | robots' fire rate and damage |
| `--dedicated --config server.json` | a dedicated deathmatch server |

Every option, with examples: [docs/command-line.md](docs/command-line.md).
The developer console (the `` ` `` key): [docs/console.md](docs/console.md).

## Building from source

The engine is not in this repository. Build against the public
[RetroEng SDK 1.0.0](https://github.com/nautilusbits/retroeng-packages/releases/tag/sdk-1.0.0):

```
build.cmd -DSKYNET_RETROENG_SDK=C:/sdk/retroeng-sdk-1.0.0-windows-x64
./build.sh -DSKYNET_RETROENG_SDK=$HOME/sdk/retroeng-sdk-1.0.0-linux-x64
```

The build fetches its own pinned compiler (Zig), CMake and Ninja. Details,
Android and tests: [docs/building.md](docs/building.md),
[android/README.md](android/README.md).

## Licence

The port's code: MIT, see [LICENSE](LICENSE).
Third-party components: [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt).
RetroEng is free for non-commercial use under its own licence, shipped in
each package's `licences/` folder; builds that contain it may be shared
free of charge but not used commercially. The port grants no rights to the
original games or their data.

Unofficial fan project. Not affiliated with or endorsed by Bethesda Softworks,
ZeniMax or the owners of The Terminator. SkyNET, Future Shock, Bethesda and
The Terminator are trademarks of their owners.
