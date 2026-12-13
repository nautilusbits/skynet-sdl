#include "gameplay/campaign/soldier.h"

#include <algorithm>

#include "gameplay/player/player_controller.h"

namespace skynet::campaign {

retroeng::Vec3 Soldier::centre() const {
    return player_->position +
           retroeng::Vec3{0.0f, player::PlayerController::body_height / 2.0f,
                          0.0f};
}

float Soldier::crouch() const {
    if (player_->mover != nullptr) {
        return 0.0f;
    }

    return std::max(0.0f, player::PlayerController::eye_height - player_->eye);
}

retroeng::Vec3 Soldier::blast_origin() const {
    return player_->eye_position();
}

void Soldier::take_damage(const Damage& damage) {
    if (damage.kind == DamageKind::Blast && player_->mover == nullptr &&
        !player_->noclip && alive()) {
        const retroeng::Vec3 away = player_->eye_position() - damage.point;
        if (away.length_squared() > 1e-6f) {
            player_->push(retroeng::normalize(away) * damage.points *
                          shove_per_point);
        }
    }

    hurt(damage.points);
}

void Soldier::hurt(float points, bool silent) {
    take(points, silent ? Voice::Silent : Voice::Grunt, Flash::Shown);
}

void Soldier::drown(float points) {
    take(points, Voice::Silent, Flash::Cleared);
}

void Soldier::take(float points, Voice voice, Flash flash) {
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

    if (alive() && survived && flash == Flash::Shown) {
        survived();
    }

    if (voice == Voice::Grunt && alive() && pained) {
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
