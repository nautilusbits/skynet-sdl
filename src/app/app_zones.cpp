// Port of SkyNet.App/AppZones.cs.

#include "app/app_zones.h"

namespace skynet::app {

// By name, not GameZones::session's copy: another file's static may not be
// made yet.
const retroeng::ZoneId AppZones::session = retroeng::ZoneId::of("Session");
const retroeng::ZoneId AppZones::audio_update =
    retroeng::ZoneId::of("Audio update");
const retroeng::ZoneId AppZones::hud_tick = retroeng::ZoneId::of("HUD tick");

const retroeng::ZoneId AppZones::draw_level =
    retroeng::ZoneId::of("Draw level");
const retroeng::ZoneId AppZones::draw_robots =
    retroeng::ZoneId::of("Draw robots");
const retroeng::ZoneId AppZones::draw_cockpit =
    retroeng::ZoneId::of("Draw cockpit");
const retroeng::ZoneId AppZones::draw_weapon =
    retroeng::ZoneId::of("Draw weapon");
const retroeng::ZoneId AppZones::draw_hud = retroeng::ZoneId::of("Draw HUD");
const retroeng::ZoneId AppZones::draw_menu =
    retroeng::ZoneId::of("Draw menu");
const retroeng::ZoneId AppZones::draw_overlay =
    retroeng::ZoneId::of("Draw overlay");
const retroeng::ZoneId AppZones::draw_console =
    retroeng::ZoneId::of("Draw console");
const retroeng::ZoneId AppZones::gather_lights =
    retroeng::ZoneId::of("Gather lights");
const retroeng::ZoneId AppZones::present = retroeng::ZoneId::of("Present");

const retroeng::ZoneId AppZones::level_load =
    retroeng::ZoneId::of("Level load");
const retroeng::ZoneId AppZones::level_build =
    retroeng::ZoneId::of("Level build");
const retroeng::ZoneId AppZones::robot_meshes =
    retroeng::ZoneId::of("Robot meshes");
const retroeng::ZoneId AppZones::warm_up = retroeng::ZoneId::of("Warm up");
const retroeng::ZoneId AppZones::upload_flush =
    retroeng::ZoneId::of("Upload flush");
const retroeng::ZoneId AppZones::music_start =
    retroeng::ZoneId::of("Music start");

const retroeng::ZoneId AppZones::save_game = retroeng::ZoneId::of("Save game");
const retroeng::ZoneId AppZones::load_game = retroeng::ZoneId::of("Load game");
const retroeng::ZoneId AppZones::switch_game =
    retroeng::ZoneId::of("Switch game");

}  // namespace skynet::app
