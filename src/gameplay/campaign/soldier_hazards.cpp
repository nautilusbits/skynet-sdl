#include "gameplay/campaign/soldier_hazards.h"

#include <algorithm>
#include <cmath>

#include "formats/map_file.h"
#include "gameplay/campaign/map_states.h"
#include "gameplay/campaign/map_world.h"
#include "gameplay/campaign/session_sounds.h"
#include "gameplay/campaign/soldier.h"
#include "gameplay/enemies/robots.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/vehicles/vehicle_controller.h"
#include "retroeng/core/sim_random.h"
#include "world/water/water_level.h"

namespace skynet::campaign {

namespace {

/// IMPROVED: a robot this close to his body claws him (units). A flencer
/// stopped over him (dw6, 35 off his eye) keeps its legs 8-9 clear (#95).
constexpr float claw_reach = 16.0f;

/// DOS's frames (35 a second) that end within the tick at `clock`: 0 or 1.
float dos_frames(float clock, float dt) {
    const float fps = static_cast<float>(enemies::Robots::dos_fps);
    return std::floor(clock * fps) - std::floor((clock - dt) * fps);
}

}  // namespace

SoldierHazards::SoldierHazards(player::PlayerController& player,
                               Soldier& soldier, MapWorld& world,
                               SessionSounds& sounds,
                               retroeng::SimRandom& random,
                               retroeng::SimRandom& cosmetic)
    : player_(player),
      soldier_(soldier),
      world_(world),
      sounds_(sounds),
      cosmetic_(cosmetic),
      breath_(&random) {}

void SoldierHazards::water(MapState* state, Play play, float clock, float dt) {
    if (state == nullptr || !state->water) {
        player_.water_surface.reset();
        return;
    }

    water::WaterLevel& water = *state->water;
    water.tick(dt);
    player_.water_surface = water.surface();
    const water::BreathFrame frame =
        breath_.tick(dt, player_.submerged() && play == Play::running);
    if (frame.went_under) {
        player_.velocity.y /= water::WaterBreath::under_speed_divisor;
        sounds_.once(water::WaterBreath::splash_sound, clock);
    }

    if (frame.came_up) {
        sounds_.once(water::WaterBreath::splash_sound, clock);
        if (frame.get_air) {
            sounds_.once(water::WaterBreath::get_air_sound, clock);
        }
    }

    if (frame.bubbles) {
        // FUN_0012ec34: 3D, up to 128 units off the head on each axis.
        const retroeng::Vec3 off{
            static_cast<float>(cosmetic_.next(256) - 128),
            static_cast<float>(cosmetic_.next(256) - 128),
            static_cast<float>(cosmetic_.next(256) - 128)};
        sounds_.once(water::WaterBreath::bubbles_sound, clock,
                     player_.eye_position() + off);
    }

    if (frame.drown) {
        sounds_.once(water::WaterBreath::drown_sound, clock);
    }

    if (frame.damage > 0.0f) {
        soldier_.drown(frame.damage);
    }
}

void SoldierHazards::radiation(const formats::MapFile* map, Play play,
                               float clock, float dt) {
    if (map != radiation_map_) {
        radiation_map_ = map;
        radiation_ = map != nullptr ? Radiation::find(*map) : std::nullopt;
    }

    dose_ = radiation_ && play == Play::running
                ? radiation_->dose(player_.eye_position(), player_.eye)
                : 0;
    if (dose_ <= 0) {
        return;
    }

    // DOS charges each FRAME, at least a point (0x13ba8c): the port counts
    // DOS's frames, not its ticks.
    const float fps = static_cast<float>(enemies::Robots::dos_fps);
    const float frames = dos_frames(clock, dt);
    if (frames > 0.0f) {
        soldier_.hurt(frames * Radiation::points(dose_, 1.0f / fps), true);
    }

    // Flag 2 of FUN_0012ef06: not again while it plays, the water's test.
    sounds_.once(dose_ >= Radiation::danger ? Radiation::sound_high
                                            : Radiation::sound_low,
                 clock);
}

void SoldierHazards::free_from_robots() {
    if (player_.noclip) {
        return;
    }

    const auto* vehicle =
        dynamic_cast<const vehicles::VehicleController*>(player_.mover);
    const retroeng::physics::SphereBody& body =
        vehicle != nullptr ? vehicle->sphere() : player_.body();
    player_.position = world_.robot_block().free(body, player_.position,
                                                 world_.player_world());
}

void SoldierHazards::robot_contact(float clock, float dt,
                                   enemies::RobotAi ai) {
    // Each probe of the move that meets a robot charges its contact word, 4, a
    // DOS frame through the armour, unscaled (0x12b7f1 -> 0x122d2f). A robot
    // that drove into him counts: his next probe starts inside it. IMPROVED
    // counts one within claw reach as met: DOS's hover stops just clear of
    // him and never hurts him there (#95).
    if (player_.noclip || player_.mover != nullptr) {
        return;
    }

    enemies::RobotColliders& block = world_.robot_block();
    const bool clawed = ai == enemies::RobotAi::Improved &&
                        block.reaches(player_.body(), player_.position,
                                      claw_reach);
    const int hits = player_.hits(enemies::RobotColliders::owner) +
                     (block.touched() || clawed ? 1 : 0);
    if (hits > 0) {
        soldier_.hurt(dos_frames(clock, dt) * static_cast<float>(hits) *
                      static_cast<float>(enemies::RobotColliders::contact_points));
    }
}

void SoldierHazards::object_contact(const formats::MapFile* map, float clock,
                                    float dt) {
    // Each probe that meets a variant-1 record charges the word at its link
    // record +3, a DOS frame, through the armour (0x12b7f1 -> 0x122d2f). The
    // spinning rotors of MAP.285 carry 1, so standing in one hurts (#93).
    if (map == nullptr || player_.noclip || player_.mover != nullptr) {
        return;
    }

    int points = 0;
    for (const int owner : player_.hit_owners()) {
        const formats::MapEntity* e =
            owner >= 0 ? map->try_get_entity_at(owner) : nullptr;
        if (e == nullptr || e->variant() != formats::MapEntityVariant::Mesh ||
            !e->link.has_value()) {
            continue;
        }
        points += e->link->unknown3;
    }

    if (points > 0) {
        soldier_.hurt(dos_frames(clock, dt) * static_cast<float>(points));
    }
}

void SoldierHazards::fall() {
    if (player_.fall_damage > 0.0f) {
        soldier_.hurt(player_.fall_damage);
        player_.fall_damage = 0.0f;
    }
}

void SoldierHazards::heartbeat(Play play, float clock) {
    if (play != Play::running || !soldier_.alive()) {
        return;
    }

    const int sound = heartbeat_sound(soldier_.health, soldier_.full_health);
    if (sound >= 0) {
        sounds_.once(sound, clock);
    }
}

int SoldierHazards::heartbeat_sound(float health, float full) {
    if (full <= 0.0f) {
        return -1;
    }

    // DOS: lost x 1024 / max, whole 1024ths (idiv).
    const float lost = std::clamp(full - health, 0.0f, full);
    const int share = static_cast<int>(lost * whole_bar / full);
    if (share >= fast_from) {
        return heart_fast;
    }

    return share >= slow_from ? heart_slow : -1;
}

}  // namespace skynet::campaign
