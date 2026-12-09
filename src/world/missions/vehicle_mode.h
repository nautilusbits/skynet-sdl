#pragma once

// Port of SkyNet.Game/Vehicles/VehicleMode.cs: which vehicle a map is played
// in, from the mission table (docs/game-logic/vehicles.md; the Godot port's
// main.gd _vehicle_for_map):
//  - SkyNET: DOS sets the mode once at the mission start (0x11c99e) and every
//    map the mission's exits reach inherits it, so a map is played in the mode
//    of the mission whose start map shares its decade (MAP.220/260 and their
//    side maps: jeep; MAP.270 and MAP.271's tunnel: HK);
//  - Future Shock: its vehicle missions (20, 60, 100, 110, 120, 160, 170) are
//    one outdoor map with no exit, so only the start map itself rides; the
//    rest of the decade (MAP.103, MAP.129 rooms no mission reaches) is on
//    foot.

#include "formats/game_data.h"
#include "assets/missions/mission_table.h"

namespace skynet::missions {

/// What the player rides (mission table +0x08: 0 foot, 4 jeep, 8 HK).
enum class VehicleMode { Foot = 0, Jeep = 1, Hk = 2 };

struct VehicleModes {
    /// The table's mode as a vehicle.
    static VehicleMode from(missions::PlayerMode mode);
    /// The vehicle MAP.`map` is played in during `mission` (null: a loose map,
    /// looked up by its decade or start map).
    static VehicleMode for_mission(formats::GameKind game,
                                   const missions::Mission* mission, int map);
};

}  // namespace skynet::missions
