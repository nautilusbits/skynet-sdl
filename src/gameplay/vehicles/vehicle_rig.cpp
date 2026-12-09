#include "gameplay/vehicles/vehicle_rig.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

#include "formats/map_file.h"
#include "audio/sound_bank.h"
#include "gameplay/campaign/game_session.h"
#include "assets/missions/mission_table.h"

namespace skynet::vehicles {

namespace {

/// The ram line's outcome, as the C# enum prints it.
const char* outcome_text(RamOutcome outcome) {
    switch (outcome) {
        case RamOutcome::DroveThrough:
            return "DroveThrough";
        case RamOutcome::Bounced:
            return "Bounced";
        case RamOutcome::Stopped:
            return "Stopped";
        case RamOutcome::None:
            break;
    }
    return "None";
}

}  // namespace

VehicleRig::VehicleRig(campaign::GameSession& session)
    : session_(session),
      controller_(session.player_world(), session.player()),
      hull_(controller_, &session.soldier()),
      ramming_(session.world(), session.weapons().targets()),
      border_(MapBorder::none()) {
    controller_.sound = [this](int id) {
        if (audio::SoundBank* sounds = session_.sounds()) {
            sounds->play_2d(id, -6.0f);
        }
    };
    hull_.hurt = [this](float) {
        if (audio::SoundBank* sounds = session_.sounds()) {
            sounds->play_2d(hit_sound, -3.0f);
        }
    };
    ramming_.rammed = [this](const RamEvent& event) {
        if (session_.logger) {
            session_.logger(
                "[ram] " + std::to_string(std::llround(event.points)) + " at " +
                std::to_string(std::llround(event.speed)) + " u/s -> " +
                outcome_text(event.outcome));
        }
    };
    controller_.ram = &ramming_;
    session_.set_ride(this);
    session_.moved = [this](const retroeng::Vec3& before) { fence(before); };
}

void VehicleRig::map_entered() {
    missions::VehicleMode mode = missions::VehicleMode::Foot;
    if (const std::optional<missions::PlayerMode> named =
            session_.route().vehicle()) {
        mode = missions::VehicleModes::from(*named);
    } else {
        const std::optional<missions::Mission>& mission = session_.mission();
        mode = missions::VehicleModes::for_mission(
            session_.data().game(), mission ? &*mission : nullptr,
            session_.map_number());
    }

    const formats::MapFile* map = session_.map_file();
    controller_.ceiling =
        map != nullptr ? VehicleController::ceiling_of(*map)
                       : std::numeric_limits<float>::infinity();
    border_ = map != nullptr ? MapBorder::from(*map) : MapBorder::none();
    ramming_.reset();
    board(mode, true);
}

void VehicleRig::board(missions::VehicleMode mode, bool entry_rise) {
    weapons::WeaponSystem& weapons = session_.weapons();
    controller_.enter(mode, entry_rise && mode == missions::VehicleMode::Hk);
    if (mode == missions::VehicleMode::Foot) {
        weapons.mount = nullptr;
        guns_.reset();
        weapons.player = &session_.soldier();
        return;
    }

    hull_.reset();
    guns_.emplace(mode);
    for (int record : VehicleGuns::records(mode)) {
        weapons.inventory().grant(record);
    }
    weapons.mount = &*guns_;
    weapons.player = &hull_;
    if (mode == missions::VehicleMode::Jeep) {
        if (audio::SoundBank* sounds = session_.sounds()) {
            sounds->play_2d(VehicleController::sound_car_start, -6.0f);
        }
    }
}

void VehicleRig::fence(const retroeng::Vec3& before) {
    bool hint = false;
    if (border_.clamp(session_.player(), before, hint)) {
        controller_.speed = 0.0f;
    }
    if (hint) {
        if (campaign::SessionListener* listener = session_.listener()) {
            const std::string text =
                session_.progress().hint_text(MapBorder::hint_slot);
            if (!text.empty()) {
                listener->hint(text);
            }
        }
    }
}

std::optional<campaign::SavedVehicle> VehicleRig::save() {
    if (!guns_) {
        return std::nullopt;
    }

    campaign::SavedVehicle saved;
    saved.mode = controller_.mode() == missions::VehicleMode::Hk
                     ? missions::PlayerMode::Hk
                     : missions::PlayerMode::Jeep;
    saved.hull = hull_.points;
    saved.speed = controller_.speed;
    saved.car_yaw = controller_.car_yaw;
    saved.aim_yaw = controller_.aim_yaw;
    saved.aim_pitch = controller_.aim_pitch;
    saved.energy =
        session_.weapons().inventory().pool(VehicleGuns::energy_pool);
    saved.altitude = session_.player().position.y;
    return saved;
}

void VehicleRig::restore(const campaign::SavedVehicle& saved) {
    player::PlayerController& body = session_.player();
    const float pitch = body.pitch;
    board(missions::VehicleModes::from(saved.mode));
    if (!guns_) {
        return;
    }

    body.position.y = saved.altitude;
    body.pitch = pitch;
    hull_.points = std::clamp(saved.hull, 0.0f, hull_.max_points());
    weapons::Inventory& inventory = session_.weapons().inventory();
    inventory.add_ammo(VehicleGuns::energy_pool,
                       saved.energy -
                           inventory.pool(VehicleGuns::energy_pool));
    controller_.resume(saved.car_yaw, saved.aim_yaw, saved.aim_pitch,
                       saved.speed);
}

hud::HudVehicle VehicleRig::hud_vehicle(missions::VehicleMode mode) {
    return static_cast<hud::HudVehicle>(static_cast<int>(mode));
}

hud::HudState VehicleRig::hud(hud::HudState state) {
    if (!guns_) {
        return state;
    }

    weapons::Inventory& inventory = session_.weapons().inventory();
    state.vehicle = hud_vehicle(controller_.mode());
    state.armour = hull_.fraction();
    state.primary_record = guns_->gun();
    state.primary_ammo = inventory.ammo_for(guns_->gun());
    state.secondary_record = guns_->pod();
    state.secondary_ammo = inventory.ammo_for(guns_->pod());
    return state;
}

}  // namespace skynet::vehicles
