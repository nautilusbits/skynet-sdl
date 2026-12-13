#include "gameplay/weapons/damage.h"

#include <algorithm>
#include <cmath>

namespace skynet {

using retroeng::Vec3;

float Damageable::blast_pad() const {
    return Blast::pad;
}

bool Damageable::ray(const Vec3& origin, const Vec3& direction, float max,
                      float& distance) const {
    return DamageTargets::ray_sphere(origin, direction, centre(), radius(),
                                     distance) &&
           distance <= max;
}

Vec3 Damageable::hit_normal(const Vec3& /*origin*/, const Vec3& direction,
                            float /*max*/) const {
    return -direction;
}

std::vector<Damageable*> DamageTargets::all() const {
    std::vector<Damageable*> targets;
    targets.reserve(by_owner_.size() + spheres_.size());
    for (const auto& entry : by_owner_) {
        if (std::find(targets.begin(), targets.end(), entry.second) ==
            targets.end()) {
            targets.push_back(entry.second);
        }
    }
    for (Damageable* target : spheres_) {
        if (std::find(targets.begin(), targets.end(), target) ==
            targets.end()) {
            targets.push_back(target);
        }
    }
    return targets;
}

int DamageTargets::count() const {
    return static_cast<int>(by_owner_.size() + spheres_.size());
}

void DamageTargets::register_owner(int owner, Damageable* target) {
    for (auto& entry : by_owner_) {
        if (entry.first == owner) {
            entry.second = target;
            return;
        }
    }
    by_owner_.emplace_back(owner, target);
}

void DamageTargets::add(Damageable* target) {
    if (std::find(spheres_.begin(), spheres_.end(), target) == spheres_.end()) {
        spheres_.push_back(target);
    }
}

void DamageTargets::remove(Damageable* target) {
    spheres_.erase(std::remove(spheres_.begin(), spheres_.end(), target),
                   spheres_.end());
    for (auto it = by_owner_.begin(); it != by_owner_.end();) {
        if (it->second == target) {
            it = by_owner_.erase(it);
        } else {
            ++it;
        }
    }
}

void DamageTargets::unregister_owner(int owner) {
    for (auto it = by_owner_.begin(); it != by_owner_.end(); ++it) {
        if (it->first == owner) {
            by_owner_.erase(it);
            return;
        }
    }
}

Damageable* DamageTargets::by_owner(int owner) const {
    for (const auto& entry : by_owner_) {
        if (entry.first == owner) {
            return entry.second != nullptr && entry.second->alive()
                       ? entry.second
                       : nullptr;
        }
    }
    return nullptr;
}

int DamageTargets::owner_of(const Damageable* target) const {
    for (const auto& entry : by_owner_) {
        if (entry.second == target) {
            return entry.first;
        }
    }
    return -1;
}

Damageable* DamageTargets::ray_spheres(const Vec3& origin,
                                        const Vec3& direction, float max,
                                        float& distance,
                                        Damageable* ignore) const {
    distance = max;
    Damageable* best = nullptr;
    for (Damageable* target : spheres_) {
        // A shot passes through its shooter's own parts too.
        const bool own = ignore != nullptr && target->body() == ignore->body();
        if (target == ignore || own || !target->alive() ||
            target->radius() <= 0.0f) {
            continue;
        }
        float d = 0.0f;
        if (target->ray(origin, direction, distance, d)) {
            distance = d;
            best = target;
        }
    }
    return best;
}

bool DamageTargets::ray_sphere(const Vec3& origin, const Vec3& direction,
                               const Vec3& centre, float radius,
                               float& distance) {
    distance = 0.0f;
    const Vec3 m = origin - centre;
    const float c = retroeng::dot(m, m) - radius * radius;
    if (c <= 0.0f) {
        return true;
    }
    const float b = retroeng::dot(m, direction);
    if (b > 0.0f) {
        return false;
    }
    const float disc = b * b - c;
    if (disc < 0.0f) {
        return false;
    }
    distance = -b - std::sqrt(disc);
    return true;
}

float Blast::radius(float strength) {
    return std::clamp(strength, 5.0f, 500.0f);
}

float Blast::damage(float strength, float distance, float pad) {
    const float r = radius(strength);
    const float d = strength * (r - distance + pad) / r;
    return d >= strength * 0.5f ? d : 0.0f;
}

float Blast::reach(float strength, float pad) {
    return radius(strength) * 0.5f + pad;
}

Vec3 Blast::placement(const Vec3& hit, const Vec3& velocity,
                      const GroundHeight& ground) {
    constexpr float still = 1e-6f;
    Vec3 at = hit;
    if (retroeng::dot(velocity, velocity) > still) {
        at = hit - retroeng::normalize(velocity) * step_back;
    }

    if (!ground) {
        return at;
    }

    at.y = std::max(at.y, ground(at.x, at.z) + over_ground);
    return at;
}

}  // namespace skynet
