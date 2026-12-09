#include "net/dm_frame.h"

#include "net/dm_protocol.h"

namespace skynet::net {

void DmFrame::clear() {
    bodies.clear();
    parked.clear();
    nav_outline = nullptr;
    nav_paths.clear();
}

void DmFrame::capture(const std::vector<DmAvatar>& avatars,
                      const std::vector<DmVehicle>& vehicles) {
    bodies.clear();
    for (const DmAvatar& a : avatars) {
        if (a.visible()) {
            const std::string* gun = DmAvatarTable::gun(
                a.look().number, DmProtocol::weapon_of(a.flags));
            bodies.push_back(DmBody{a.vehicle(), a.position, a.car_yaw,
                                          a.yaw, a.look(), a.frame(),
                                          a.t800_frame(), gun});
        }
    }

    // Driven ones are their drivers' avatars; wrecks are gone.
    parked.clear();
    for (const DmVehicle& v : vehicles) {
        if (v.driver == 0 && !v.wrecked) {
            parked.push_back(DmParked{v.kind, v.position, v.yaw});
        }
    }
}

}  // namespace skynet::net
