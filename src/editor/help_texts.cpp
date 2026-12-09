#include "editor/help_texts.h"

#include <array>
#include <iterator>

namespace skynet::editor::help_texts {

namespace {

// ---- Menus (File, Edit, View, Play, Settings, Help) -------------------------

constexpr ItemHelp menus[] = {
    {"Open Arena...", "Open Deathmatch Arena...",
     "Opens one of the multiplayer deathmatch maps for editing.",
     "NETLEVEL.PRS lists the arenas."},
    {"New Map...", "New Map in This Mission...",
     "Creates an empty map in your mod and adds it to the open mission.", ""},
    {"Mods...", "Mods...",
     "Tick the mods to load; a later mod overrides an earlier one.", ""},
    {"Save", "Save",
     "Saves every change into your mod folder. The original game files are "
     "never touched.",
     ""},
    {"Save As Mod...", "Choose Mod to Save To...",
     "Picks the mod folder that Save writes into. It does not save a copy.",
     ""},
    {"Restore Autosave...", "Restore Autosave...",
     "Lists the kept autosaves of the open mission; Restore brings one back "
     "as an undo step.",
     "cache/autosave/<mod>-<hash>-<mission>/<UTC time>/"},
    {"Paste in place", "Paste in place",
     "Paste puts the copies at the mouse pointer; Paste in place keeps their "
     "positions.",
     ""},
    {"Snap to grid", "Snap Position to Grid Now",
     "Rounds the selection's position to the grid size once. The Grid box "
     "snaps while you move.",
     ""},
    {"Align", "Align",
     "Lines the selection up on one axis. Y is height: Y min lines them up "
     "at the lowest one.",
     ""},
    {"Reset settings", "Reset All Preferences",
     "Restores every editor preference (camera, look, folders, panels) to its "
     "default.",
     ""},
    {"Keys", "Keys and Help",
     "Every key of the editor. F1 over an item shows its help instead.", ""},
    {"Triggers", "Triggers",
     "Shows Details with the selected object's Trigger section open: its "
     "link, the chain it starts and its exit.",
     ""},
    {"Validation", "Validation",
     "The mission's errors and warnings; a click selects the object.", ""},
    {"Tables", "Tables",
     "The game's data tables: weapons, ammo, robots, pickups, difficulty and "
     "effects.",
     ""},
    {"Effect editor", "Effect editor",
     "Edits the fire, smoke, sparks and explosions of the ENHANCED look.", ""},
    {"Link lines", "Link lines",
     "Draws an arrow from each trigger to the object it sets off.", ""},
    {"Markers", "Markers",
     "Shows the invisible markers (player starts, robot spawns, water "
     "level...) as boxes.",
     ""},
    {"Lights", "Lights", "Shows the lamps as icons.", ""},
    {"Robots", "Robots",
     "Shows the robots in the view. Switching it reloads the level.", ""},
    {"Effects", "Effects",
     "Shows fire, smoke and lamp glow (ENHANCED look only). Switching it "
     "reloads the level.",
     ""},
    {"Angle step", "Angle step",
     "The step turns snap to while Angle (or View > Snapping > Snap angles) "
     "is on.",
     "Saved as DOS angle units (2048 a turn)."},
    {"Grid size", "Grid size",
     "The step moves snap to, in map units: 256 units = one ground cell.",
     "DOS world units."},
    {"View distance", "View distance",
     "How far the view draws. At the left end it uses the map's own fog "
     "distance.",
     ""},
    {"Go to instance", "Go to map",
     "Shows another map of the mission. Each row is the mission's name for "
     "the map, then its MAP number.",
     "The mission file's instance id, then MAP.NNN."},
    {"Preview", "Preview",
     "Walk the shown map inside the editor from the player start; the "
     "mouse looks, Esc returns. The ` key opens the game's console: cheats "
     "(god, give, noclip), difficulty, robotai; Esc closes it. F8 frees the "
     "cursor for the Inspect window. Fire trigger (F6) is the editor's: "
     "leave Preview with Esc first.",
     "help in the console lists its commands. map NNN enters a map of this "
     "mission as edited; other missions only in Play-test. Keys and mouse "
     "are the game's settings, read only."},
    {"Preview from camera", "Preview from camera",
     "As Preview, starting where the camera is.", ""},
    {"Inspect", "Inspect",
     "Debug text over Preview: the F12 overlay's lines and labels at the "
     "robots (health, damage, AI and script state, distance), the "
     "destructibles (health, stage, drops, what they set off) and the "
     "triggers (how they are set off, armed or spent, a line along what "
     "they start). In Preview, F8 frees the cursor to click this window and "
     "pauses the game; F8 again plays on.",
     "The console's inspect command sets the same: inspect robots on, "
     "inspect triggers on, inspect distance 3000."},
    {"Play-test in game window", "Play-test in game window",
     "Runs the real game in a second window on your edits; press again to "
     "push new edits into it.",
     ""},
    {"Fire trigger", "Fire trigger in Preview",
     "Starts Preview from the camera and, a second in, sets off the selected "
     "record as the player would (use, walk on, shoot, doorway...). What it "
     "does is also written to the Log.",
     "Records that set nothing off start no preview."},
};

// ---- The toolbar in the menu bar --------------------------------------------

constexpr ItemHelp toolbar[] = {
    {"space", "Local / World (L)",
     "Local turns the move arrows with the object; World keeps them on the "
     "map's axes.",
     ""},
    {"Grid", "Grid",
     "Moves in steps of the grid size (View > Snapping > Grid size).", ""},
    {"Angle", "Angle",
     "Turns in fixed steps (View > Snapping > Angle step).", ""},
    {"Floor", "Floor",
     "While dragging, keeps the object standing on the ground below it.", ""},
    {"Terrain (Shift+2)", "Terrain (Shift+2)",
     "Switches the mouse from selecting objects to painting the outdoor "
     "ground.",
     ""},
};

// ---- Preferences --------------------------------------------------------------

constexpr ItemHelp preferences[] = {
    {"Lights", "Lights",
     "Most lamps lit at once in the ENHANCED look; lower is faster.", ""},
    {"Ambient", "Ambient", "The light level of unlit areas (ENHANCED).", ""},
    {"Ambient occlusion", "Ambient occlusion",
     "Darkens corners and creases (ENHANCED).", ""},
    {"Surface relief", "Surface relief",
     "How strongly walls and ground show bumps (ENHANCED).", ""},
    {"Look", "Look",
     "The look the view starts in. View > Look switches it now.", ""},
    {"Data folder", "Data folder",
     "The folder with the original game files. Used from the next start.",
     ""},
    {"Reset to system", "Reset to system",
     "Sizes the editor from the display's scale setting again.", ""},
    {"Autosave", "Autosave (minutes)",
     "While there are unsaved edits, a copy is kept this often; your mod is "
     "never touched. At the next start a newer copy is offered back. 0 = off.",
     "cache/autosave/<mod>-<hash>-<mission>/<UTC time>/, the last 5 kept."},
    {"AI agents (MCP)", "AI agents (MCP)",
     "A tool server that lets scripts and AI agents on this computer drive "
     "the editor.",
     "MCP over HTTP on 127.0.0.1."},
    {"Serve the editor's tools on localhost", "Allow automation on this PC",
     "Lets scripts and AI agents on this computer open, edit and save "
     "missions in this editor.",
     ""},
    {"Port (0: any free)", "Port (0: any free)",
     "The local port the tool server listens on; 0 takes any free one.", ""},
};

// ---- Outliner -----------------------------------------------------------------

constexpr ItemHelp outliner[] = {
    {"instance", "Map",
     "A map of the mission: a click shows it, the arrow lists its objects. "
     "The first word is the mission's name for the map.",
     "The mission file's instance id, then MAP.NNN."},
    {"entity", "Object",
     "A click selects it, a double-click flies there. The grey @number is "
     "its record key.",
     "@key: the record's byte offset in MAP.NNN."},
    {"search", "Search",
     "Type a name. type:12 finds robot type 12, act:239 a trigger action, "
     "@1234 one record.",
     ""},
    {"count", "Count", "How many objects the search shows, of all on the map.",
     ""},
};

// ---- Details: rows by their label, a section's own first ("Robot/on
// death") ---------------------------------------------------------------------

constexpr ItemHelp details[] = {
    {"x", "X", "Position east-west in map units (256 = one ground cell).",
     "Record x, DOS world units."},
    {"y", "Height", "Height in map units; more is higher (up).",
     "Record y, DOS world units, down positive: shown negated, saved as "
     "DOS y."},
    {"z", "Z", "Position north-south in map units (256 = one ground cell).",
     "Record z, DOS world units."},
    {"pitch", "Tilt", "Tilts the object forward or back, in degrees.",
     "Mesh sub-record +0, 11-bit angle: 2048 = 360 deg, saved as DOS units."},
    {"yaw", "Facing", "Turns the object round, in degrees.",
     "Mesh sub-record +4, 11-bit angle: 2048 = 360 deg, saved as DOS units."},
    {"roll", "Roll", "Rolls the object sideways, in degrees.",
     "Mesh sub-record +8, 11-bit angle: 2048 = 360 deg, saved as DOS units."},
    {"model", "Model", "Which 3D object this is, from this map's model list.",
     "nameIndex: the slot in the map's name table."},
    {"actor", "Animated object",
     "Marks it as an actor: doors, lifts and other parts that move or "
     "animate.",
     "The record's actor bit (variant 1 mesh/actor)."},
    {"robot type", "Robot", "Which enemy this is.",
     "The marker's act byte = enemy type (Skynet.exe table 0x44d00)."},
    {"convoy", "Drives a path",
     "The robot follows its path of markers (trucks, convoys, HKs).",
     "Path vehicle, AI state 11."},
    {"dormant for", "Wake-up distance",
     "The robot sleeps until the player comes this close, in map units "
     "(256 = one ground cell); 0 = awake from the start.",
     "param16, 0-65535: AI state 12's wake distance."},
    {"Robot/on death", "Trigger on death",
     "When the robot dies it sets off the action below.",
     "State bit 0x10."},
    {"death act", "Death action",
     "What happens when the robot dies (with Trigger on death).",
     "param8: the act byte run on death, 0-255."},
    {"item", "Item", "What the player picks up.",
     "The sprite index (bank << 7 | record) the item table keys."},
    {"intensity", "Brightness",
     "How bright the lamp is (MAP.210's lamps use 16 to 47).",
     "Light sub-record intensity, 0-65535."},
    {"range (enable)", "Reach",
     "How far the lamp reaches, about 10 map units per step; 0 = off when "
     "the map starts (a lamp switch action turns it on).",
     "Light sub-record +8 'enable' (u16): > 0 lit, its size the reach "
     "(x 10 units, ENHANCED and indoor shading); the toggle act negates it."},
    {"enable", "Reach",
     "How far the lamp reaches, about 10 map units per step; 0 = off when "
     "the map starts (a lamp switch action turns it on).",
     "Light sub-record +8 'enable' (u16): > 0 lit, its size the reach "
     "(x 10 units, ENHANCED and indoor shading); the toggle act negates it."},
    {"sprite", "Picture", "Which flat picture this sprite shows.",
     "Sprite index = bank << 7 | record (TEXTURE.<bank>)."},
    {"bank/record", "Bank / record", "Where the picture is in the game files.",
     "TEXTURE.<bank>, record."},
    {"marker type", "Marker",
     "What this invisible marker does: a player start, a direction, a water "
     "level...",
     "Marker sprite (bank 299), its type number."},
    {"act", "Action",
     "What happens when this trigger fires: a door opens, a lamp switches, "
     "a mission goal is met...",
     "The record's act byte, run by the handler table at 0x59b00."},
    {"next", "Then triggers",
     "The object set off after this one. Use Pick in view below or drag an "
     "Outliner row here.",
     "Link sub-record next: the target's record key (0 = none)."},
    {"armed", "Active",
     "Off: this trigger ignores the player until another trigger arms it.",
     "State bit 0x01."},
    {"on every hit", "Fires when shot", "Fires each time the object is hit.",
     "State bit 0x02."},
    {"on death", "Fires when destroyed", "Fires when the object breaks.",
     "State bit 0x04."},
    {"wall button", "Wall switch",
     "Fires when the player presses Use on it.", "State bit 0x08."},
    {"walk-on pad", "Floor pad", "Fires when the player steps on it.",
     "State bit 0x10."},
    {"hit points", "Strength", "Damage it takes before it breaks.",
     "hitPoints (ObjHit), 0-65535."},
    {"destroy type", "Wreck style",
     "How the object breaks: what it turns into or drops.",
     "Link sub-record destroyType, 0-255 (destruction 0x423d6)."},
    {"destroy param", "Wreck setting",
     "A value the wreck style reads; its meaning depends on the style.",
     "Link sub-record destroyParam, -32768..32767."},
    {"map", "Leads to map", "The map number this exit takes the player to.",
     "param16: MAP.NNN (act 0xF0)."},
    {"arrival set", "Arrive at start point",
     "Which arrival marker set of the target map the player appears at.",
     "param8: arrival marker set."},
    {"voice line", "Voice line", "The spoken line this sprite plays.",
     "param16: voice number."},
    {"Trigger/sound", "Sound", "The sound this trigger plays.",
     "param16 or the act's sound cue number."},
    {"Trigger/robot type", "Robot to spawn",
     "The enemy type this spawner creates.", "param16: enemy type."},
    {"motion", "Motion", "How this door or lift moves: slides or swings.",
     "Fixed by the act (mover family)."},
    {"axis", "Axis", "The axis it moves along (Y is up).",
     "Fixed by the act."},
    {"travel", "Travel", "How far it moves, in map units.",
     "Fixed by the act."},
    {"direction", "Direction", "1 forward, -1 back along the axis.",
     "Fixed by the act."},
    {"speed", "Speed", "How fast it moves.", "Fixed by the act."},
    {"op", "Lamp action", "What the action does to its lamp.",
     "Fixed by the act (lamp acts 0x01-0x03, 0x0d-0x12)."},
    {"stages", "Stages", "How the object breaks in steps.",
     "0x18 ramps while armed, 0x19 one stage per trigger."},
    {"hint", "Hint", "The mission hint this action shows.",
     "Acts 0x1C-0x25."},
    {"objective", "Objective",
     "The mission goal this action completes; all done ends the mission.",
     "Acts 0x26-0x2A ([M1]-[M5])."},
    {"at count", "Fires after",
     "Passes on only after it was set off this many times.",
     "Relay act counter."},
    {"delta", "Water moves by", "How far the water level moves.",
     "Water acts 0xd6-0xda."},
    {"partner act", "Paired action", "The action that moves the water back.",
     "Water acts 0xd6-0xda."},
    {"sound", "Sound", "The sound this action plays.", "Sound cue number."},
    {"reach", "Use distance",
     "How close the player must be to use it.", "Use-gate reach."},
    {"radius", "Trigger radius",
     "How close the player must come to set it off.", "Proximity radius."},
    {"header", "Selected",
     "What is selected and where: its record key, map cell and position.",
     "Key: the record's byte offset in MAP.NNN; cell: the map cell (1024 "
     "units a side); a ground cell is 256."},
    {"group", "Place",
     "Maps that are variants of the same place share this name.", ""},
    {"Open in Trigger graph", "Open in Trigger graph",
     "Shows this object's trigger chain as a graph.", ""},
};

// ---- Details: the robot type section and the robots table's columns --------

constexpr ItemHelp robot_type[] = {
    {"type", "Type", "This robot type's number.", "Enemy type index."},
    {"base", "Copied from", "The type a new type starts from.",
     "robots/*.json base."},
    {"model", "Model", "The 3D model the robot is drawn with.", ".3D file."},
    {"look", "Look", "The ENHANCED look's model for this type.",
     "String id of the replacement."},
    {"state", "Behaviour",
     "How the robot acts: turret, walker, flyer, path vehicle...",
     "AI state (AIS script, docs/formats/ais.md)."},
    {"hitPoints", "Strength", "Damage the robot takes before it dies.", ""},
    {"speed", "Speed", "How fast it moves, in map units per second.",
     "AI parameter; 0: 480."},
    {"near", "Stop distance",
     "How close it comes to the player, in map units.",
     "AI parameter."},
    {"turn", "Turn speed", "How fast it turns, in degrees per second.",
     "AI parameter, DOS angle units (2048 a turn) per second."},
    {"axis", "Aim axis", "Which axis it turns on to aim.", "AI parameter."},
    {"angleMin", "Aim limit low", "The lowest angle it can aim at, in degrees.",
     "AI parameter, DOS angle units."},
    {"angleMax", "Aim limit high", "The highest angle it can aim at, in degrees.",
     "AI parameter, DOS angle units."},
    {"range", "Sight range", "How far it sees the player, in map units.",
     "AI parameter."},
    {"altitude", "Flying height", "How high a flyer keeps.", "AI parameter."},
    {"verticalAccel", "Climb rate", "How fast a flyer climbs or sinks.",
     "AI parameter."},
    {"avoidRadius", "Avoid distance", "How far it keeps from obstacles.",
     "AI parameter."},
    {"forwardSpeed", "Forward speed", "Speed when driving straight on.",
     "AI parameter."},
    {"stand", "Stand height", "How high it stands above the floor.",
     "Record dword +0x18."},
    {"fireAmmo", "Weapon", "What it shoots (a row of the ammo table).",
     "Ammo table index."},
    {"fireRate", "Fire chance",
     "How likely it fires each game frame it may: out of 1024 (the "
     "difficulty scales it).",
     "Chance per DOS frame, x difficulty enemyFire."},
    {"fireRange", "Fire range", "How far it shoots, in map units.", ""},
    {"fireSpeed", "Bullet speed",
     "How fast its shots fly, in map units per second; below 0 its two guns "
     "take turns.",
     "Negative: twin muzzles alternate."},
    {"fireMuzzleX", "Muzzle X", "Where its shots start, sideways.",
     "Offset from the model's origin."},
    {"fireMuzzleY", "Muzzle Y", "Where its shots start, up.",
     "Offset from the model's origin."},
    {"fireMuzzleZ", "Muzzle Z", "Where its shots start, forward.",
     "Offset from the model's origin."},
    {"fireAimGate", "Aim cone", "How well it must aim before it fires.", ""},
    {"script", "AI script from",
     "The type whose AI script this type runs; its own number keeps its own.",
     "AIS script block of that type."},
    {"segments", "Body parts from",
     "The type whose body parts this type has; its own number keeps its own.",
     "Child segment list of that type."},
    {"death", "Death from",
     "The type whose death (explosion, wreck) this type uses.",
     "Record death spec of that type."},
    {"engineSound", "Engine sound", "The sound it makes while moving.", ""},
    {"comment", "Note", "Your note on this type; the game ignores it.", ""},
    {"users", "Used by",
     "How many robots of this map are this type. Saved in your mod.",
     "robots/*.json in the save mod."},
    {"Make unique", "Make unique",
     "A new robot type copied from this one, for this robot only.", ""},
    {"Open in Tables", "Open in Tables",
     "Shows this type's row in the robots table.", ""},
};

// ---- Trigger links (Details' Trigger section) --------------------------------

constexpr ItemHelp triggers[] = {
    {"Add link record", "Make it a trigger",
     "Lets this object set things off: adds the trigger data to it.",
     "Adds the DOS link sub-record."},
    {"marker", "Robot spawn",
     "For a robot spawn the action is its robot type, and Then triggers is "
     "the path it follows.",
     "A marker's act byte = enemy type; next = path."},
    {"pick", "Pick in view",
     "Click an object in the view to make it the next one (Esc cancels).",
     ""},
    {"Clear", "Unlink", "Removes the next link.", ""},
    {"Add exit link", "Connect exit",
     "Sends the player to a map of this mission through this exit.",
     "A mission link."},
    {"to", "Leads to", "The map the exit leads to.", ""},
    {"arrival set", "Arrive at start point",
     "Which arrival marker set of the target map the player appears at.",
     ""},
    {"Remove exit link", "Disconnect exit",
     "Disconnects this exit from the mission.", ""},
};

// ---- Place --------------------------------------------------------------------

constexpr ItemHelp place[] = {
    {"Player start facing", "Player start facing",
     "Put it in front of the player start: the player looks towards it.",
     "Marker type 1."},
    {"Map type / music", "Map type / music",
     "Its number picks the song the map plays, from the same list as New "
     "Map's Music.",
     "Marker type 6: the map type."},
    {"Border box 30", "Border box 30",
     "One corner of the playable area's border.", "Marker types 30-33."},
    {"Border box 31", "Border box 31",
     "One corner of the playable area's border.", "Marker types 30-33."},
    {"Border box 32", "Border box 32",
     "One corner of the playable area's border.", "Marker types 30-33."},
    {"Border box 33", "Border box 33",
     "One corner of the playable area's border.", "Marker types 30-33."},
    {"Water level", "Water level", "Height of the water surface.",
     "Marker 103: water at its Y - 16."},
    {"Water level (second)", "Water level (second)",
     "Height of a second water surface, for maps with two pools.",
     "Marker 104."},
    {"Path loop", "Path loop",
     "Makes a robot path go back to its first point.", "Marker 105."},
    {"arrival", "Arrival set",
     "Where the player appears when coming through an exit that names this "
     "set; facing sets the direction.",
     "Marker types 10-98: even = position, odd = facing."},
    {"prop", "Prop",
     "A 3D object of this map. hp = strength, act = its trigger action.",
     "Defaults from the map's per-name table (MAP 0x233C)."},
    {"robot", "Robot",
     "An enemy: state = its behaviour, hp = strength.", "Enemy type table."},
    {"Delete (Del)", "Delete (Del)", "Deletes the selection.", ""},
    {"Duplicate (Ctrl+D)", "Duplicate (Ctrl+D)", "Copies the selection.",
     ""},
    {"Name", "Name",
     "The item: click arms it, drag puts it in the view, double click edits "
     "its note. Hover: picture, hp and act.",
     ""},
    {"Description", "Description",
     "What the item is: your note first, the built-in line under it "
     "(dimmed); right-click > Edit note. A narrow panel shows it under the "
     "name.",
     "Built-in: prop_info.json beside the editor. Notes: notes.json beside "
     "the preferences."},
    {"Show in Assets", "Show in Assets",
     "Selects the item's model or sprite in the Assets panel.",
     "As the command asset.select."},
    {"Edit note", "Edit note",
     "Your own line for this item, shown instead of the description.", ""},
    {"Find on this map", "Find on this map",
     "Sets the Outliner's search to this item's things on the map.", ""},
    {"Place where the camera looks", "Place where the camera looks",
     "Puts the item where the view's centre meets the level.", ""},
    {"note", "Note",
     "Enter saves; empty brings the description back; Esc cancels.", ""},
};

// ---- Mission ------------------------------------------------------------------

constexpr ItemHelp mission[] = {
    {"vehicle (mission table)", "Player starts in",
     "On foot, in the jeep, or flying the HK.",
     "Mission table 0x34846 mode."},
    {"start", "First map",
     "The map the mission starts on (the mission's name for it).",
     "Start instance id."},
    {"arrival", "Start point",
     "Which arrival marker set of the first map the player starts at.",
     "Arrival set number."},
    {"instance", "Map", "The mission's name for this map; a click shows it.",
     "Instance id."},
    {"map", "MAP", "The map file this row uses.", "MAP.NNN."},
    {"group", "Place",
     "A name shared by maps that are variants of one place.", ""},
    {"music", "Music", "The song this map plays (its name).",
     "Music track name."},
    {"vehicle", "Vehicle", "As mission, or this map's own: On foot, Jeep or HK.",
     ""},
    {"x", "Remove",
     "Removes this map from the mission. The map file stays.", ""},
    {"new id", "New map's name",
     "The mission's name for the map you add (letters and digits).",
     "Instance id."},
    {"MAP number", "MAP number", "The map file to add (MAP.NNN).", ""},
    {"Add instance", "Add map to mission",
     "Adds the MAP number above to this mission under the new name.", ""},
};

// ---- Validation ---------------------------------------------------------------

constexpr ItemHelp validation[] = {
    {"row", "Problem",
     "Red = error, amber = warning, blue = note. A click selects the "
     "object.",
     ""},
};

// ---- Trigger graph ------------------------------------------------------------

constexpr ItemHelp graph[] = {
    {"Fit all", "Fit all", "Zooms to show every node (Home).", ""},
    {"Frame", "Frame", "Zooms to the selected nodes (F).", ""},
    {"All rows", "All rows",
     "Off: only the selected node shows all its settings.", ""},
    {"Verify", "Verify",
     "Runs each trigger chain and reports which ones reach their goal.", ""},
    {"pick", "Pick",
     "Click an object in the view to set this field (Esc cancels).", ""},
    {"add", "Add node",
     "Adds a trigger with this action; the actions are grouped by what they "
     "do.",
     "Act byte, as Details > Action."},
};

// ---- Tables: "table" for the picker, then "table.column" ------------------------

constexpr ItemHelp tables[] = {
    {"table", "Table",
     "weapons, ammo, pools (ammo pools), pieces (debris), items (pickups), "
     "difficulty, robots, sprite_models (3D pickups), effects.",
     "The tables' JSON file names in the mod."},
    {"Add row", "Add row", "Adds a new row copied from the selected one.", ""},
    {"weapons.viewX", "Gun position", "Where the gun sits on screen.", ""},
    {"weapons.ammo", "Ammo", "What it fires (a row of the ammo table).",
     "Ammo index."},
    {"weapons.speed", "Bullet speed", "How fast its shots fly.", ""},
    {"weapons.lift", "Arc", "How much its shots rise.", ""},
    {"weapons.rate", "Fire rate", "Time between shots.", ""},
    {"weapons.pool", "Ammo pool", "Which ammo counter it uses.",
     "Pools table index."},
    {"weapons.cost", "Ammo per shot", "Ammo one shot uses.", ""},
    {"weapons.flags", "Flags", "Special behaviour bits.", "Raw bits."},
    {"ammo.callback", "Handler",
     "The game code that flies this shot; not for editing.",
     "Code address in SKYNET.EXE."},
    {"ammo.look", "Look", "The shot's ENHANCED look.", "String id."},
    {"ammo.effect", "Effect", "The effect it shows (effects table).", ""},
    {"ammo.pieceType", "Debris", "What debris it throws (pieces table).",
     ""},
    {"pools.current", "Now", "Ammo held now.", ""},
    {"pools.initial", "At start", "Ammo at the start.", ""},
    {"pools.max", "Max", "Most ammo the player can carry.", ""},
    {"pieces.sprite", "Picture", "The debris picture.", "Sprite index."},
    {"items.sprite", "Picture", "The pickup's picture.", "Sprite index."},
    {"items.pool", "Ammo pool", "The ammo counter it fills.", ""},
    {"items.amount", "Amount", "How much ammo it gives.", ""},
    {"items.heal", "Health", "How much health it gives.", ""},
    {"items.armour", "Armour", "How much armour it gives.", ""},
    {"items.weapon", "Gives weapon", "The weapon it gives.", ""},
    {"items.message", "Message", "The text shown on pick-up.",
     "String key."},
    {"difficulty.enemyFire", "Enemy fire rate x",
     "Multiplies how often enemies fire.", ""},
    {"difficulty.damageToEnemy", "Damage to robots x",
     "Multiplies damage the player deals.", ""},
    {"difficulty.damageToPlayer", "Damage to player x",
     "Multiplies damage the player takes.", ""},
    {"difficulty.armourRegen", "Armour regain x",
     "Multiplies how fast armour comes back.", ""},
    {"sprite_models.scale", "Size", "The model's size.", ""},
    {"sprite_models.yaw", "Facing", "The model's turn.", ""},
    {"sprite_models.spin", "Spin", "How fast it spins.", ""},
    {"sprite_models.bob", "Bob", "How much it bobs up and down.", ""},
    {"sprite_models.offsetY", "Lift", "How high it floats.", ""},
    {"effects.low", "Particles (low)",
     "Particle count at Particles: low.", ""},
    {"effects.high", "Particles (high)",
     "Particle count at Particles: high.", ""},
    {"effects.rise", "Rise", "How fast the particles rise.", ""},
    {"effects.intensity", "Light", "The light the effect gives.", ""},
    {"effects.flicker", "Flicker", "How much its light flickers.", ""},
    {"effects.r", "Red", "Colour, red part.", ""},
    {"effects.g", "Green", "Colour, green part.", ""},
    {"effects.b", "Blue", "Colour, blue part.", ""},
};

// ---- Effects window -----------------------------------------------------------

constexpr ItemHelp effects[] = {
    {"Trigger", "Fire once",
     "Plays the effect once (explosions, impacts).", ""},
    {"play", "Play / Pause", "Plays the effect in a loop (Space).", ""},
};

// ---- Assets and the viewers -----------------------------------------------------

constexpr ItemHelp assets[] = {
    {"Material", "Material",
     "How the ENHANCED look shades this texture: metal, stone...", ""},
    {"Edit row", "Edit 3D settings",
     "Opens this sprite's 3D model settings in the tables.",
     "sprite_models row."},
    {"source", "Animation",
     "Which animation plays: a robot action or all the model's frames.",
     "AIS block or all .3D frames."},
    {"frames", "Frames", "Which frames the replacement uses: all, or 0, 2-5.",
     "DOS frame numbers."},
    {"fit", "Fit", "How the replacement is sized to the original.", ""},
    {"align", "Align", "Which point of the replacement lines up.", ""},
    {"play", "Play / Pause", "Plays the animation (Space).", ""},
};

// ---- Terrain ------------------------------------------------------------------

constexpr ItemHelp terrain[] = {
    {"Noise", "Noise", "Roughens the ground under the brush.", ""},
    {"Turn", "Turn",
     "Turns the ground pictures under the brush by 90 degrees.",
     "Tile byte bits 6-7."},
    {"Falloff", "Falloff",
     "The brush edge: Constant = hard, Linear, Smooth = soft, Sphere = dome.",
     ""},
    {"tile rotation", "Tile rotation",
     "How Paint turns the tile it lays: 0, 90, 180 or 270 degrees.",
     "Tile byte bits 6-7."},
    {"tile", "Tile", "Click to paint with this ground picture.",
     "TEXTURE.302 record."},
    {"keys", "Keys",
     "[ ] brush size, Shift inverts, Ctrl+click picks the height or tile.",
     ""},
};

// ---- New Map / New Mission --------------------------------------------------------

constexpr ItemHelp new_map[] = {
    {"Setting", "Setting",
     "Outdoor = a terrain map; Interior = rooms.", ""},
    {"Size (corners a side)", "Size (corners a side)",
     "How big the ground is, in cells per side.", "WLD heightmap size."},
    {"Height (curve index)", "Height",
     "Starting height of the flat ground.",
     "Index into the DOS height curve (dword_104FA8)."},
    {"Ground tile (TEXTURE.302)", "Ground tile",
     "The picture the ground starts with.", "TEXTURE.302 record."},
    {"Interior walls from MAP", "Interior walls from MAP",
     "Starts the interior with the rooms of an existing map.",
     "MAP.NNN copied."},
    {"Maptype (song)", "Music",
     "The song the map plays; its name shows below.", "Map type index."},
};

using Table = std::array<PanelHelp, static_cast<std::size_t>(HelpPanel::Count)>;

template <std::size_t N>
constexpr PanelHelp panel_of(const char* title, const char* about,
                             const ItemHelp (&items)[N]) {
    return PanelHelp{title, about, items, N};
}

const Table& all() {
    static const Table table = {
        panel_of("Menus", "The menu bar: files, editing, the view, play.",
                 menus),
        panel_of("Toolbar", "The move, rotate and snap switches.", toolbar),
        panel_of("Preferences", "The editor's settings.", preferences),
        panel_of("Outliner",
                 "The mission's maps and, under each, its objects by kind.",
                 outliner),
        panel_of("Details",
                 "The selected object's settings: where it is, what it is and "
                 "what it triggers (its chain and exit in the Trigger "
                 "section).",
                 details),
        panel_of("Robot type",
                 "The robot type's settings; they change every robot of this "
                 "type.",
                 robot_type),
        panel_of("Trigger links",
                 "In Details' Trigger section: pick the next object in the "
                 "view, the chain it starts and its exit.",
                 triggers),
        panel_of("Place",
                 "Things to put on the map: pick one, then click in the view.",
                 place),
        panel_of("Mission",
                 "The mission's maps, where it starts and how the player "
                 "travels.",
                 mission),
        panel_of("Validation", "The mission's errors and warnings.",
                 validation),
        panel_of("Trigger graph",
                 "The map's triggers as nodes; a link is what fires what.",
                 graph),
        panel_of("Tables", "The game's data tables; edits go to your mod.",
                 tables),
        panel_of("Effect editor", "The ENHANCED look's particle effects.",
                 effects),
        panel_of("Assets", "The game's pictures, models, sounds and music.",
                 assets),
        panel_of("Terrain", "Sculpts and paints the outdoor ground.",
                 terrain),
        panel_of("New Map", "Makes a new map or mission in your mod.",
                 new_map),
    };
    return table;
}

}  // namespace

const PanelHelp& panel(HelpPanel panel) {
    return all()[static_cast<std::size_t>(panel)];
}

const ItemHelp* find(HelpPanel which, std::string_view id) {
    const PanelHelp& help = panel(which);
    for (std::size_t i = 0; i < help.count; ++i) {
        if (id == help.items[i].id) {
            return &help.items[i];
        }
    }
    return nullptr;
}

const char* label(HelpPanel which, const char* id) {
    const ItemHelp* help = find(which, id);
    return help != nullptr ? help->label : id;
}

}  // namespace skynet::editor::help_texts
