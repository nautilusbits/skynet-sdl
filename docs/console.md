# Developer console

The key left of 1 (`` ` `` / `~`) opens and closes the console in the game.
While it is open the game gets no keys.

| Key | In the console |
|---|---|
| Enter | runs the line |
| Tab | completes the command or argument (several matches: lists them) |
| Up / Down | the history (kept between runs in the game's folder) |
| PageUp / PageDown | scrolls the output |

`help` lists every command, `help <command>` shows one. Names and arguments
ignore case. Aliases are given as "also".

From the command line, `--console "line; line"` runs lines once the game has
started (`;` between commands); see [command-line.md](command-line.md).

Contents:

- [Session and cheats](#session-and-cheats)
- [Maps, missions and saves](#maps-missions-and-saves)
- [Player and world](#player-and-world)
- [Rules](#rules)
- [Display and look](#display-and-look)
- [Stereo and head tracking](#stereo-and-head-tracking)
- [Sound and movies](#sound-and-movies)
- [Demos](#demos)
- [Key binds](#key-binds)
- [Debug and information](#debug-and-information)
- [Console and program](#console-and-program)
- [Deathmatch](#deathmatch)
- [Dedicated server console](#dedicated-server-console)
- [SkyNetEdit Preview console](#skynetedit-preview-console)

## Session and cheats

The DOS cheat codes (CHEAT.PRS, typed after Alt+\ in DOS) are commands here,
each under its DOS name and a long name. `cheats` lists them.

| Command | Arguments | What it does | Example |
|---|---|---|---|
| `cheats` | | lists the DOS cheat codes | `cheats` |
| `god` (also `willnotstop`, `csej`) | `[on\|off]` | no damage; no argument toggles | `god on` |
| `noclip` (also `fly`) | `[on\|off]` | flies through walls | `noclip` |
| `arnold` (also `cskydere`) | | every weapon | `arnold` |
| `superuzi` (also `cskyder`) | | the super UZI in hand | `superuzi` |
| `slugs` (also `ammo`, `ckugler`) | | fills every ammo pool | `slugs` |
| `surgery` (also `heal`, `cfalck`) | | full health and armour | `surgery` |
| `give` | `[all \| ammo \| super \| <record> \| <name>]` | a weapon or ammo; `all` = every weapon, the super UZI and full ammo; no argument: what is owned | `give shotgun` |
| `weapon` | `<record>` | takes and holds weapon record 0-12 | `weapon 7` |
| `health` (also `hp`) | `[points]` | reads or sets the health (0-1000) | `health 1000` |
| `armor` (also `armour`) | `[0-100]` | reads or sets the armour (percent) | `armor 100` |
| `killall` (also `kill`) | | every robot on the map dies | `killall` |
| `win` (also `cslut`) | | MISSION COMPLETE | `win` |
| `nextlevel` (also `illbeback`, `cbane`) | | the next mission | `nextlevel` |
| `whoami` (also `chvem`) | | the player's name (DOS's "You are #N.") | `whoami` |
| `clearautomap` (also `ckort`) | | the automap forgets what was seen | `clearautomap` |
| `enemies` (also `showspawns`, `cfyr`) | | lists the map's robots | `enemies` |

## Maps, missions and saves

| Command | Arguments | What it does | Example |
|---|---|---|---|
| `maps` | | the maps in the data | `maps` |
| `map` | `<NNN \| MAP.NNN>` | plays the map, in the mission of its decade | `map 230` |
| `mission` | `<n>` | starts mission n from its first map | `mission 3` |
| `restart` | | RESTART MISSION | `restart` |
| `objectives` (also `obj`) | | the mission's objective counter | `objectives` |
| `save` | `[1-10]` | saves; no slot: the quick-save (F6) slot | `save 2` |
| `load` | `[1-10]` | loads; no slot: the quick-load (F7) slot | `load 2` |
| `menu` | | back to the title | `menu` |

## Player and world

| Command | Arguments | What it does | Example |
|---|---|---|---|
| `pos` (also `where`) | | where the soldier stands, and the command-line options that start there | `pos` |
| `tp` (also `teleport`) | `<x> <y> <z> [yaw]` | puts the feet there (world units) | `tp 58159 1160 -53896 90` |
| `look` | `<yaw> [pitch]` | turns the view (degrees) | `look 90 -10` |
| `hurt` | `<points>` | a hit through the armour (grunt, red flash) | `hurt 100` |
| `throw` (also `secondary`) | `[1-5]` | picks the thrown item, as F1-F5 | `throw 3` |
| `automap` | | opens the automap (Tab, pad R3) on a campaign map | `automap` |
| `moon` | `[hit \| fall \| reset]` | the night moon: one hit (OW!), the fall now, or back in the sky | `moon fall` |
| `hint` | `<text>` | a line in the panel's message window | `hint Find the lever` |
| `status` | `<text>` | a status line over the view | `status Hello` |

## Rules

| Command | Arguments | What it does | Example |
|---|---|---|---|
| `difficulty` | `<low\|med\|high>` | the robots' fire rate and the damage both ways (this run) | `difficulty high` |
| `robotai` | `[classic\|improved]` | ROBOT AI: DOS's robots or the improved ones; kept in the settings; no argument: the current one | `robotai classic` |

## Display and look

Unless noted, these change the setting for this run only.

| Command | Arguments | What it does | Example |
|---|---|---|---|
| `detail` | `<low\|med\|high>` | RENDER DETAIL: far clip and depth cue | `detail med` |
| `far` | `[units]` | the far clip, any distance; no argument: back to RENDER DETAIL's | `far 60000` |
| `hud` | `<dos\|hires>` | the 320 x 200 panel or the 640 x 480 art | `hud hires` |
| `hudstyle` | `<classic\|modern>` | DOS's panel or corner widgets over a full-frame view | `hudstyle modern` |
| `renderer` | `[default\|ascii\|engraving] [source\|green\|amber]` | DISPLAY's RENDERER and the ASCII colour; no argument: the next renderer | `renderer ascii green` |
| `renderer view` | `[normal\|wireframe\|unlit]` | the engine's debug view (scene only; HUD and menus as drawn); this run only, not saved; no word: the current one | `renderer view wireframe` |
| `relief` | `[off\|low\|medium\|high]` | ENHANCED OPTIONS' SURFACE RELIEF (hi-res textures' normal and roughness maps); no argument: the next level | `relief high` |
| `fps` | `[on\|off]` | the FPS readout (F11); kept in the settings | `fps on` |
| `screenshot` | `<file.bmp>` | saves the next frame | `screenshot shot.bmp` |

## Stereo and head tracking

| Command | Arguments | What it does | Example |
|---|---|---|---|
| `stereo` | `[off\|sbs\|sbsr\|sbsfull\|crossview\|tab\|tabr\|int\|intr\|viewer] [separation] [depth] [canvas depth]` | stereo output (both eyes on one screen), the eyes' distance, the depth at the screen and the HUD's depth (0: at the screen) | `stereo sbs` |
| `viewer` | `[generic\|cardboard1\|cardboard2\|flat\|custom] [k1 k2]` | the phone viewer's lens: a preset, or `custom` with two distortion coefficients | `viewer cardboard2` |
| `head` | `[off\|gyro\|scripted] [coupled\|decoupled]` | head tracking (phone gyroscope; `scripted`: a slow sweep) and whether it turns the aim | `head gyro decoupled` |

## Sound and movies

| Command | Arguments | What it does | Example |
|---|---|---|---|
| `music` | `[off \| title \| <song> \| 0-100]` | plays a song (`T200`, `TITLE.HMI`, ...), the title song, stops, or sets the volume (this run); no argument: what plays | `music T230` |
| `movie` (also `vid`) | `NAME` | plays a .VID movie full screen; any key skips it. Not in a demo, a recording or a deathmatch | `movie OPENING` |

## Demos

Demos are kept as `demos/<name>.sndemo` beside the game. See also `--record`,
`--playdemo`, `--timedemo` and `--rehash` in
[command-line.md](command-line.md#demos-and-video-capture).

| Command | Arguments | What it does | Example |
|---|---|---|---|
| `record` | `<name> [mission <n> \| map <n>]` | records a demo: from here (a save of the game now), or from a mission's or map's start; in a network game, what the server sends | `record run1 mission 1` |
| `stop` | | ends the recording (writes it) or the playback | `stop` |
| `playdemo` | `<name>` | plays a demo back (Esc pauses) | `playdemo run1` |
| `timedemo` | `<name>` | plays a demo as fast as frames render and reports the frame rate | `timedemo run1` |
| `demospeed` | `[0.25-8]` | playback speed; no argument: x1 | `demospeed 2` |
| `demopause` | | holds or resumes the playback | `demopause` |
| `demoseek` | `<seconds \| +seconds \| -seconds>` | network demos: jumps to the keyframe at or before a time (keyframes every 10 s) | `demoseek +30` |
| `democam` | `[first\|chase\|free]` | network demos: the followed player's eye, behind them, or a free camera; no argument: the next (End) | `democam chase` |
| `demofollow` | `[next\|prev\|jeep\|hk\|<id>]` | network demos: the player the camera follows (PageDown / PageUp) | `demofollow hk` |

## Key binds

Binds are kept in the settings.

| Command | Arguments | What it does | Example |
|---|---|---|---|
| `bind` | `<key> [command... \| +action]` | the key runs a console line in play, or `+action` adds the key to a game action; no line: what the key does | `bind f9 "screenshot a.bmp"`, `bind q "+quick save"` |
| `unbind` | `<key>` | the key runs nothing and leaves every game action | `unbind f9` |
| `unbindall` | | drops every key's console line (game actions keep their keys) | `unbindall` |
| `bindlist` | | every key's console line and game actions | `bindlist` |

## Debug and information

| Command | Arguments | What it does | Example |
|---|---|---|---|
| `debug` (also `overlay`) | `[on\|off]` | the debug overlay (F12): frame costs, memory, renderer, game state; kept in the settings | `debug on` |
| `navmesh` | `[on\|off]` | draws the walking robots' nav meshes and paths (ROBOT AI IMPROVED) | `navmesh on` |
| `stats` | | the last frames' cost, robots alive, window size, GPU memory | `stats` |
| `version` | | the build, the data and the GPU | `version` |
| `workers` (also `jobs`) | `[N\|auto]` | the job pool's worker threads (auto: cores - 1, 2-8); kept in the settings, used from the next start | `workers auto` |

## Console and program

| Command | Arguments | What it does | Example |
|---|---|---|---|
| `help` | `[command]` | the commands, or one of them | `help give` |
| `clear` | | empties the console | `clear` |
| `echo` | `<text>` | prints the text | `echo hello` |
| `quit` (also `exit`) | | leaves the game | `quit` |

## Deathmatch

In a network deathmatch (hosted, joined, or a network demo):

- `map`, `mission`, `restart`, `nextlevel`, `win`, `save` and `load` are
  refused.
- The cheats `tp`, `god`, `noclip`, `give`, `arnold`, `superuzi`, `slugs`,
  `surgery`, `health`, `armor`, `weapon`, `killall`, `hurt` and `enemies`
  (with their aliases) work only when the host allowed cheats (`--cheats`,
  or CHEATS on the host screen).
- The other commands work as in single player.

These commands exist only during a deathmatch:

| Command | Arguments | What it does | Example |
|---|---|---|---|
| `players` | | the players: id, name, alive, place, kills, deaths, points | `players` |
| `say` | `<text>` | a chat line to everybody (T or Enter in the game) | `say gg` |
| `class` | `[human\|terminator]` | HUMAN (motion detector) or TERMINATOR (machine vision, no detector) from the next spawn | `class terminator` |
| `face` | `[id]` | turns the view to a player; no id: the nearest living one, in sight first | `face 2` |
| `scores` | `[on\|off]` | keeps the scoreboard up (else it shows while Tab is held) | `scores on` |
| `newround` | | the host starts the round again (Enter on the end-of-round screen) | `newround` |
| `level` | | the arena's own state (broken records, movers) as this machine has it | `level` |
| `vehicles` | | the arena's jeeps and HKs as the server has them | `vehicles` |
| `pickups` | | the arena's items as the server lists them | `pickups` |
| `navmesh` | `[on\|off]` | draws the bots' nav mesh and their paths (the host's bots) | `navmesh on` |

## Dedicated server console

A dedicated server (`skynet-sdl --dedicated --config server.json`) has no
window. It reads these commands from stdin, one a line, in any case:

| Command | What it does |
|---|---|
| `status` | the server's state (map, players, master listing) |
| `players` | the connected players and their ids |
| `kick <id> [reason]` | drops a player |
| `ban <id\|address> [reason]` | bans a player or an IP address |
| `unban <address>` | lifts a ban |
| `bans` | lists the bans |
| `map <MAP.NNN>` | changes the arena |
| `next` | the next map of the rotation |
| `say <text>` | a chat line from the server |
| `quit` | stops the server |
| `help` | lists these commands |

## SkyNetEdit Preview console

In SkyNetEdit's Preview (F5), `` ` `` opens a console of its own; Esc closes
it. It has the [session and cheat](#session-and-cheats) commands, the
[player and world](#player-and-world) commands `pos`, `tp`, `look`, `hurt`,
`throw` and `moon`, `maps`, `restart`, `objectives`, `navmesh`, `help`,
`clear` and `echo`. It has no saves, sound, display, demo or bind commands.
These behave differently or exist only here:

| Command | Arguments | What it does | Example |
|---|---|---|---|
| `map` | `[NNN \| MAP.NNN]` | enters a map of the open mission as edited; maps outside the mission need Play-test (Ctrl+F5); no argument: the current map | `map 211` |
| `mission`, `nextlevel` (also `illbeback`, `cbane`) | | refused: other missions need Play-test | |
| `difficulty` | `[low\|med\|high]` | the robots' fire rate and the damage, for this preview; no argument: the current one | `difficulty high` |
| `robotai` | `[classic\|improved]` | ROBOT AI for this preview | `robotai improved` |
| `inspect` | `[info\|robots\|dead\|destructibles\|triggers\|window [on\|off] \| distance <units>]` | the Inspect overlay: the F12 lines, labels at robots, dead robots, destructibles and triggers, the Inspect window, and how far labels reach; no argument: what is on | `inspect robots on`, `inspect distance 4000` |
