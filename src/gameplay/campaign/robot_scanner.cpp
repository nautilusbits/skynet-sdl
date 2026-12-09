#include "gameplay/campaign/robot_scanner.h"

#include <vector>

#include "audio/sound_bank.h"
#include "gameplay/campaign/soldier.h"
#include "gameplay/enemies/robots.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/vehicles/vehicle_controller.h"
#include "gameplay/weapons/inventory.h"
#include "gameplay/weapons/weapon_data.h"

namespace skynet::campaign {

bool RobotScanner::in_hand() const {
    return soldier_.alive() &&
           dynamic_cast<const vehicles::VehicleController*>(player_.mover) ==
               nullptr &&
           inventory_.primary() == weapons::WeaponTable::motion_detector;
}

weapons::ScannerPlot RobotScanner::plot(const enemies::Robots* robots) const {
    std::vector<retroeng::Vec3> at;
    if (robots != nullptr) {
        for (const enemies::Enemy* r : robots->listed(player_.position)) {
            at.push_back(r->position());
        }
    }
    return weapons::Scanner::scan(at, player_.position, player_.yaw);
}

void RobotScanner::sweep(float dt) {
    if (sweep_.tick(dt) && sounds_ != nullptr) {
        sounds_->play_2d(weapons::Scanner::sweep_sound);
    }
}

}  // namespace skynet::campaign
