// Port of SkyNet.Game/DevTools/GameZones.cs.

#include "core/game_zones.h"

namespace skynet::devtools {

const retroeng::ZoneId GameZones::session = retroeng::ZoneId::of("Session");
const retroeng::ZoneId GameZones::player = retroeng::ZoneId::of("Player");
const retroeng::ZoneId GameZones::vehicle = retroeng::ZoneId::of("Vehicle");
const retroeng::ZoneId GameZones::weapons = retroeng::ZoneId::of("Weapons");
const retroeng::ZoneId GameZones::projectiles =
    retroeng::ZoneId::of("Projectiles");
const retroeng::ZoneId GameZones::robots = retroeng::ZoneId::of("Robots");
const retroeng::ZoneId GameZones::behaviour =
    retroeng::ZoneId::of("Behaviour");
const retroeng::ZoneId GameZones::path_vehicles =
    retroeng::ZoneId::of("Path vehicles");
const retroeng::ZoneId GameZones::pickups = retroeng::ZoneId::of("Pickups");
const retroeng::ZoneId GameZones::exit = retroeng::ZoneId::of("Exit");

const retroeng::ZoneId GameZones::map_enter = retroeng::ZoneId::of("Map enter");
const retroeng::ZoneId GameZones::map_parse = retroeng::ZoneId::of("Map parse");
const retroeng::ZoneId GameZones::terrain = retroeng::ZoneId::of("Terrain");
const retroeng::ZoneId GameZones::behaviour_build =
    retroeng::ZoneId::of("Behaviour build");
const retroeng::ZoneId GameZones::collision_build =
    retroeng::ZoneId::of("Collision build");
const retroeng::ZoneId GameZones::robots_place =
    retroeng::ZoneId::of("Robots place");
const retroeng::ZoneId GameZones::behaviour_start =
    retroeng::ZoneId::of("Behaviour start");
const retroeng::ZoneId GameZones::pickups_place =
    retroeng::ZoneId::of("Pickups place");

const retroeng::ZoneId GameZones::capture =
    retroeng::ZoneId::of("Save capture");
const retroeng::ZoneId GameZones::restore =
    retroeng::ZoneId::of("Save restore");

const retroeng::ZoneId GameZones::music_synth =
    retroeng::ZoneId::of("Music synth");

const std::vector<retroeng::ZoneId>& GameZones::all() {
    static const std::vector<retroeng::ZoneId> zones{
        session,       player,    vehicle,       weapons,
        projectiles,   robots,    behaviour,     path_vehicles,
        pickups,       exit,      map_enter,     map_parse,
        terrain,       behaviour_build, collision_build, robots_place,
        behaviour_start, pickups_place, capture,     restore,
        music_synth,
    };
    return zones;
}

}  // namespace skynet::devtools
