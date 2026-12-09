#include "gameplay/campaign/soldier.h"

#include <algorithm>

#include "gameplay/player/player_controller.h"

namespace skynet::campaign {

retroeng::Vec3 Soldier::centre() const {
    return player_->position +
           retroeng::Vec3{0.0f, player::PlayerController::body_height / 2.0f,
                          0.0f};
}

void Soldier::hurt(float points, bool silent) {
    if (points <= 0.0f || god || !alive()) {
        return;
    }

    if (remote) {
        remote(points);
        return;
    }

    armour = std::max(0.0f, armour - armour_wear * points);
    const float before = health;
    health = std::max(0.0f, health - (1.0f - armour) * points);
    if (health < before && wounded) {
        wounded(before - health);
    }

    if (alive() && survived) {
        survived();
    }

    if (!silent && alive() && pained) {
        pained();
    }
}

void Soldier::heal_percent(int percent) {
    health = std::min(max_health,
                      health + max_health * static_cast<float>(percent) / 100.0f);
}

void Soldier::add_armour(float fraction) {
    armour = std::clamp(armour + fraction, 0.0f, max_armour);
}

void Soldier::reset() {
    health = max_health;
    armour = 0.0f;
}

}  // namespace skynet::campaign
