#include "gameplay/vehicles/ramming.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "retroeng/physics/collision_world.h"

namespace skynet::vehicles {

namespace {

retroeng::Vec3 clamp_to_half(const retroeng::Vec3& v) {
    return {std::clamp(v.x, -Ramming::half.x, Ramming::half.x),
            std::clamp(v.y, -Ramming::half.y, Ramming::half.y),
            std::clamp(v.z, -Ramming::half.z, Ramming::half.z)};
}

bool contains(const std::vector<Damageable*>& list, Damageable* target) {
    return std::find(list.begin(), list.end(), target) != list.end();
}

}  // namespace

Ramming::Ramming(retroeng::physics::CollisionWorld& world,
                 DamageTargets& targets)
    : world_(&world), targets_(&targets) {}

void Ramming::reset() {
    next_.clear();
    clock_ = 0.0f;
}

float Ramming::damage_at(float speed) {
    return std::max(std::floor(speed * 0.5f), 0.0f);
}

RamOutcome Ramming::check(const retroeng::Vec3& pre_pos, float pre_yaw,
                          const retroeng::Vec3& pos, float yaw, float speed,
                          float dt) {
    clock_ += dt;
    if (next_.size() > static_cast<std::size_t>(prune_at)) {
        for (auto it = next_.begin(); it != next_.end();) {
            if (clock_ >= it->second) {
                it = next_.erase(it);
            } else {
                ++it;
            }
        }
    }

    if (std::fabs(speed) < min_speed) {
        return RamOutcome::None;
    }

    touching(pos, yaw, now_);
    if (now_.empty()) {
        return RamOutcome::None;
    }

    // Only a touch THIS move made is a ram: something already inside the hull
    // before it (a robot that walked into a standing car) is left alone, or
    // the restore would pin the car for good.
    touching(pre_pos, pre_yaw, before_);
    for (Damageable* target : now_) {
        if (contains(before_, target)) {
            continue;
        }

        const auto due = next_.find(target);
        if (due != next_.end() && clock_ < due->second) {
            if (rammed) {
                rammed(RamEvent{target, 0.0f, speed, RamOutcome::Stopped});
            }
            return RamOutcome::Stopped;
        }

        next_[target] = clock_ + rearm;
        const float points = damage_at(speed);
        target->take_damage(
            Damage{points, DamageKind::Direct, target->centre(), false});
        const RamOutcome outcome =
            target->alive() ? RamOutcome::Bounced : RamOutcome::DroveThrough;
        if (rammed) {
            rammed(RamEvent{target, points, speed, outcome});
        }
        return outcome;
    }

    return RamOutcome::None;
}

void Ramming::touching(const retroeng::Vec3& at, float yaw,
                       std::vector<Damageable*>& into) {
    into.clear();
    const retroeng::Vec3 centre = at + retroeng::Vec3{0.0f, lift, 0.0f};
    const retroeng::Vec3 right{std::cos(yaw), 0.0f, -std::sin(yaw)};
    const retroeng::Vec3 back{std::sin(yaw), 0.0f, std::cos(yaw)};
    for (Damageable* target : targets_->all()) {
        if (target->radius() > 0.0f && target->alive() &&
            sphere_overlaps(local(target->centre() - centre, right, back),
                            target->radius())) {
            into.push_back(target);
        }
    }

    const retroeng::Vec3 reach{half.z, half.y, half.z};
    tris_.clear();
    world_->gather(retroeng::physics::Box{centre - reach, centre + reach},
                   tris_);
    for (const retroeng::physics::Triangle& tri : tris_) {
        if (tri.owner < 0) {
            continue;
        }
        Damageable* target = targets_->by_owner(tri.owner);
        if (target == nullptr || contains(into, target)) {
            continue;
        }

        if (triangle_overlaps(local(tri.a - centre, right, back),
                              local(tri.b - centre, right, back),
                              local(tri.c - centre, right, back))) {
            into.push_back(target);
        }
    }
}

retroeng::Vec3 Ramming::local(const retroeng::Vec3& d,
                              const retroeng::Vec3& right,
                              const retroeng::Vec3& back) {
    return {retroeng::dot(d, right), d.y, retroeng::dot(d, back)};
}

bool Ramming::sphere_overlaps(const retroeng::Vec3& centre, float radius) {
    const retroeng::Vec3 q = clamp_to_half(centre);
    return retroeng::distance_squared(q, centre) < radius * radius;
}

bool Ramming::triangle_overlaps(const retroeng::Vec3& v0,
                                const retroeng::Vec3& v1,
                                const retroeng::Vec3& v2) {
    const retroeng::Vec3& h = half;
    if (std::max(v0.x, std::max(v1.x, v2.x)) < -h.x ||
        std::min(v0.x, std::min(v1.x, v2.x)) > h.x) {
        return false;
    }
    if (std::max(v0.y, std::max(v1.y, v2.y)) < -h.y ||
        std::min(v0.y, std::min(v1.y, v2.y)) > h.y) {
        return false;
    }
    if (std::max(v0.z, std::max(v1.z, v2.z)) < -h.z ||
        std::min(v0.z, std::min(v1.z, v2.z)) > h.z) {
        return false;
    }

    const std::array<retroeng::Vec3, 3> edges{v1 - v0, v2 - v1, v0 - v2};
    const retroeng::Vec3 n = retroeng::cross(edges[0], edges[1]);
    if (std::fabs(retroeng::dot(n, v0)) >
        h.x * std::fabs(n.x) + h.y * std::fabs(n.y) + h.z * std::fabs(n.z)) {
        return false;
    }

    const std::array<retroeng::Vec3, 3> axes{
        retroeng::Vec3::unit_x(), retroeng::Vec3::unit_y(),
        retroeng::Vec3::unit_z()};
    for (const retroeng::Vec3& e : edges) {
        for (const retroeng::Vec3& u : axes) {
            const retroeng::Vec3 a = retroeng::cross(u, e);
            if (a.length_squared() < 1e-12f) {
                continue;
            }
            const float p0 = retroeng::dot(a, v0);
            const float p1 = retroeng::dot(a, v1);
            const float p2 = retroeng::dot(a, v2);
            const float r = h.x * std::fabs(a.x) + h.y * std::fabs(a.y) +
                            h.z * std::fabs(a.z);
            if (std::min(p0, std::min(p1, p2)) > r ||
                std::max(p0, std::max(p1, p2)) < -r) {
                return false;
            }
        }
    }

    return true;
}

}  // namespace skynet::vehicles
