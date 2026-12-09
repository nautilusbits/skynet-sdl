#include "gameplay/campaign/mission_kit.h"

#include "gameplay/campaign/mission_grants.h"
#include "gameplay/campaign/save_game.h"
#include "gameplay/campaign/soldier.h"

namespace skynet::campaign {

namespace {

/// What a won mission adds to the body for the next (campaign loop
/// FUN_0011c900): half the health bar and half the armour, each capped.
constexpr int carry_heal_percent = 50;
constexpr float carry_armour = 0.5f;
constexpr float new_game_armour = 1.0f;

}  // namespace

void MissionKit::begin(After after, formats::GameKind game, int row,
                       VehicleSaver* ride) {
    if (after == After::restart && kit_) {
        inventory_.restore(*kit_);
        soldier_.health = health_;
        soldier_.armour = armour_;
        return;
    }

    // A new game or a jump: full health and armour (DOS sets 0x10000).
    // After a win the kit and the body carry, +1/2 health and +0.5
    // armour, except from a vehicle, whose hull took the bonus (loop
    // FUN_0011c900; FUN_0011d41f puts the soldier's stashed body back).
    if (after != After::win) {
        soldier_.reset();
        soldier_.add_armour(new_game_armour);
    } else if (ride == nullptr || !ride->save()) {
        soldier_.heal_percent(carry_heal_percent);
        soldier_.add_armour(carry_armour);
    }

    // After a win the next mission's ammo (FUN_00126605), inside the
    // restart snapshot.
    if (after == After::win) {
        for (const AmmoGrant& grant : MissionGrants::of(game, row)) {
            inventory_.add_ammo(grant.pool, grant.amount);
        }
    }

    kit_ = inventory_.save();
    health_ = soldier_.health;
    armour_ = soldier_.armour;
}

void MissionKit::save(SaveGame& save) const {
    if (!kit_) {
        save.start_kit = inventory_.save();
        save.start_health = soldier_.health;
        save.start_armour = soldier_.armour;
        return;
    }

    save.start_kit = *kit_;
    save.start_health = health_;
    save.start_armour = armour_;
}

void MissionKit::restore(const SaveGame& save) {
    kit_ = save.start_kit;
    health_ = save.start_health;
    armour_ = save.start_armour;
}

}  // namespace skynet::campaign
