#pragma once

// Port of SkyNet.Game/DevTools/GameZones.cs: the game's profiler zones
// (retroeng::Prof::zone()), registered once so a zone costs no lookup and no
// allocation; the debug overlay's zone times see them by these names.
//
//   Tick - Session - Player (Vehicle) - Weapons - Robots - Behaviour (Path
//   vehicles) - Pickups - Exit
//   Map enter - Map parse - Terrain - Collision build - Robots place -
//   Behaviour start - Pickups place - Level load
//   Music synth (its own thread)
//
// The app adds its own (the draws, the present, the level's build stages, save
// and load).

#include <vector>

#include "retroeng/core/prof.h"

namespace skynet::devtools {

class GameZones {
public:
    // The session's tick.
    static const retroeng::ZoneId session;
    static const retroeng::ZoneId player;
    static const retroeng::ZoneId vehicle;
    static const retroeng::ZoneId weapons;
    static const retroeng::ZoneId projectiles;
    static const retroeng::ZoneId robots;
    static const retroeng::ZoneId behaviour;
    static const retroeng::ZoneId path_vehicles;
    static const retroeng::ZoneId pickups;
    static const retroeng::ZoneId exit;

    // Entering a map.
    static const retroeng::ZoneId map_enter;
    static const retroeng::ZoneId map_parse;
    static const retroeng::ZoneId terrain;
    static const retroeng::ZoneId behaviour_build;
    static const retroeng::ZoneId collision_build;
    static const retroeng::ZoneId robots_place;
    static const retroeng::ZoneId behaviour_start;
    static const retroeng::ZoneId pickups_place;

    // Saves.
    static const retroeng::ZoneId capture;
    static const retroeng::ZoneId restore;

    // The score's producer thread.
    static const retroeng::ZoneId music_synth;

    /// Every zone above (the tests touch each).
    static const std::vector<retroeng::ZoneId>& all();
};

}  // namespace skynet::devtools
