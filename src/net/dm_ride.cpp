#include "net/dm_ride.h"

#include <cmath>
#include <map>
#include <string>

#include "audio/sound_bank.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/soldier.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/player/player_start.h"
#include "gameplay/vehicles/hull.h"
#include "gameplay/vehicles/vehicle_controller.h"
#include "gameplay/vehicles/vehicle_guns.h"
#include "gameplay/weapons/weapon_system.h"
#include "net/dm_protocol.h"
#include "net/dm_text.h"
#include "retroeng/core/log.h"

namespace skynet::net {

using missions::VehicleMode;
using retroeng::Vec3;

DmRide::DmRide(campaign::GameSession& session, DmLink& link)
    : session_(session),
      link_(link),
      rig_(dynamic_cast<vehicles::VehicleRig*>(session.ride())) {}

float DmRide::car_yaw() const {
    return driving_ != 0 && rig_ != nullptr && rig_->riding()
               ? rig_->controller().car_yaw
               : session_.player().yaw;
}

int DmRide::weapon_in_hand() const {
    if (driving_ != 0 && rig_ != nullptr && rig_->guns() != nullptr) {
        return rig_->guns()->gun();
    }
    return session_.weapons().inventory().primary();
}

bool DmRide::use() {
    if (!session_.soldier().alive() || rig_ == nullptr) {
        return false;
    }

    const Vec3 feet = session_.player().position;
    if (driving_ != 0) {
        link_.leave_vehicle(feet, rig_->controller().car_yaw);
        return true;
    }

    for (const auto& [key, vehicle] : link_.vehicles()) {
        if (vehicle.driver != 0 || vehicle.wrecked ||
            retroeng::distance(vehicle.position, feet) >
                DmProtocol::vehicle_board_reach) {
            continue;
        }
        link_.request_vehicle(vehicle.key);
        (void)key;
        return true;
    }
    return false;
}

DmRide::Word DmRide::follow(const DmVehicle& vehicle) {
    if (rig_ != nullptr && vehicle.driver == link_.local_id() &&
        driving_ != vehicle.key && session_.soldier().alive()) {
        board(vehicle);
        return Word::Nothing;
    }

    if (driving_ != vehicle.key) {
        return Word::Nothing;
    }
    if (vehicle.driver != link_.local_id()) {
        step_out(&vehicle);
        return Word::Nothing;
    }
    if (rig_ == nullptr) {
        return Word::Nothing;
    }

    const bool hurt = vehicle.hull < rig_->hull().points;
    if (hurt && session_.sounds() != nullptr) {
        session_.sounds()->play_2d(vehicles::VehicleRig::hit_sound, -3.0f);
    }
    rig_->hull().points = vehicle.hull;
    return hurt ? Word::Hurt : Word::Nothing;
}

void DmRide::board(const DmVehicle& vehicle) {
    player::PlayerController& player = session_.player();
    player.position = vehicle.position;
    player.yaw = vehicle.yaw;
    player.pitch = 0.0f;
    player.velocity = Vec3{};
    rig_->board(vehicle.kind);
    rig_->controller().resume(vehicle.yaw, 0.0f, 0.0f, 0.0f);
    rig_->hull().points = vehicle.hull;
    driving_ = vehicle.key;
    retroeng::Log::info(
        "Net", "boarded vehicle " + std::to_string(vehicle.key) + " (" +
                   dm_text::vehicle_name(vehicle.kind) + ") at " +
                   dm_text::place(vehicle.position));
}

void DmRide::step_out(const DmVehicle* vehicle) {
    if (driving_ == 0) {
        return;
    }
    driving_ = 0;
    if (rig_ == nullptr || !rig_->riding()) {
        return;
    }

    player::PlayerController& player = session_.player();
    const float ridden_yaw = rig_->mode() == VehicleMode::Jeep
                               ? rig_->controller().car_yaw
                               : player.yaw;
    const float heading = vehicle != nullptr ? vehicle->yaw : ridden_yaw;
    const Vec3 right{std::cos(heading), 0.0f, -std::sin(heading)};
    const Vec3 at =
        (vehicle != nullptr ? vehicle->position : player.position) +
        right * step_aside + Vec3{0.0f, step_up, 0.0f};
    rig_->board(VehicleMode::Foot);
    player.position = PlayerStart::clear(session_.world(), player.body(), at);
    player.velocity = Vec3{};
    retroeng::Log::info("Net", "climbed out");
}

void DmRide::release() {
    if (rig_ == nullptr) {
        return;
    }

    rig_->hull().remote = nullptr;
    if (rig_->riding()) {
        rig_->board(VehicleMode::Foot);
    }
}

}  // namespace skynet::net
