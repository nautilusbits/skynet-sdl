#pragma once

// Port of SkyNet.App/AppZones.cs: the app's profiler zones (the game's are
// skynet::devtools::GameZones): the parts of a rendered frame, the level's
// build after the session entered a map, saves and the game switch.
//
//   Render - Draw level - Draw robots - Draw cockpit - Draw weapon - Draw HUD -
//   Draw menu - Draw overlay - Draw console - Gather lights - Present
//   Tick - Session - ... - Audio update - HUD tick
//   Map enter - ... - Level load - Level build - Robot meshes - Warm up -
//   Upload flush - Music start

#include "retroeng/core/prof.h"
#include "core/game_zones.h"

namespace skynet::app {

class AppZones {
public:
    static const retroeng::ZoneId session;
    static const retroeng::ZoneId audio_update;
    static const retroeng::ZoneId hud_tick;

    static const retroeng::ZoneId draw_level;
    static const retroeng::ZoneId draw_robots;
    static const retroeng::ZoneId draw_cockpit;
    static const retroeng::ZoneId draw_weapon;
    static const retroeng::ZoneId draw_hud;
    static const retroeng::ZoneId draw_menu;
    static const retroeng::ZoneId draw_overlay;
    static const retroeng::ZoneId draw_console;
    static const retroeng::ZoneId gather_lights;
    static const retroeng::ZoneId present;

    static const retroeng::ZoneId level_load;
    static const retroeng::ZoneId level_build;
    static const retroeng::ZoneId robot_meshes;
    static const retroeng::ZoneId warm_up;
    static const retroeng::ZoneId upload_flush;
    static const retroeng::ZoneId music_start;

    static const retroeng::ZoneId save_game;
    static const retroeng::ZoneId load_game;
    static const retroeng::ZoneId switch_game;
};

}  // namespace skynet::app
