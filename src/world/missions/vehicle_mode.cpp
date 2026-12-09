#include "world/missions/vehicle_mode.h"

namespace skynet::missions {

VehicleMode VehicleModes::from(missions::PlayerMode mode) {
    switch (mode) {
        case missions::PlayerMode::Jeep:
            return VehicleMode::Jeep;
        case missions::PlayerMode::Hk:
            return VehicleMode::Hk;
        default:
            return VehicleMode::Foot;
    }
}

VehicleMode VehicleModes::for_mission(formats::GameKind game,
                                      const missions::Mission* mission,
                                      int map) {
    const missions::MissionTable& table = missions::MissionTable::for_game(game);
    if (game == formats::GameKind::FutureShock) {
        const auto exact = table.starting_on(map);
        return exact ? from(exact->mode) : VehicleMode::Foot;
    }

    const auto m = mission ? std::optional<missions::Mission>(*mission)
                           : table.for_map(map);
    return m && m->start_map / 10 == map / 10 ? from(m->mode)
                                              : VehicleMode::Foot;
}

}  // namespace skynet::missions
