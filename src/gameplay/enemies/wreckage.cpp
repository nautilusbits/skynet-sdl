// Port of SkyNet.Game/Enemies/Wreckage.cs.

#include "gameplay/enemies/wreckage.h"

#include <algorithm>
#include <cmath>

#include "core/interpolation.h"

namespace skynet::enemies {
namespace {

constexpr float tau = 6.28318530717958647692f;

}  // namespace

int Wreckage::throw_parts(Enemy& robot, EnemyContext& ctx) {
    robot.update_transforms();
    return throw_segments(robot.root(), robot, ctx);
}

int Wreckage::throw_segments(EnemyPart& segment, Enemy& robot,
                             EnemyContext& ctx) {
    int n = 0;
    if (segment.gone) {
        return n;  // thrown when it was shot off
    }

    for (const auto& child : segment.children) {
        n += throw_segments(*child, robot, ctx);
    }

    if (segment.type == nullptr) {
        return n;
    }

    for (const formats::EnemyDeathPart& d : segment.type->death) {
        const retroeng::Vec3 at = segment.world.transform_point(
            retroeng::Vec3{static_cast<float>(d.x),
                           static_cast<float>(-d.y),
                           static_cast<float>(-d.z)});
        const EnemyModelInfo* model = nullptr;
        const std::vector<formats::EnemyType>& types = ctx.ais().types();
        if (d.type >= 0 && static_cast<std::size_t>(d.type) < types.size()) {
            model = ctx.models().get(
                types[static_cast<std::size_t>(d.type)].model_file);
        }

        if (add(d.type, model, at, robot.position(), ctx.rng())) {
            ++n;
        }
    }

    return n;
}

bool Wreckage::add(int type, const EnemyModelInfo* model,
                   const retroeng::Vec3& at, const retroeng::Vec3& root,
                   retroeng::SimRandom& rng) {
    int slot = -1;
    for (int i = 0; i < capacity; ++i) {
        if (!parts_[static_cast<std::size_t>(i)].live) {
            slot = i;
            break;
        }
    }

    if (slot < 0) {
        return false;
    }

    const retroeng::Vec3 spin{spin_of(rng), spin_of(rng), spin_of(rng)};
    retroeng::Vec3 flat{at.x - root.x, 0.0f, at.z - root.z};
    if (flat.length_squared() > 1e-6f) {
        flat = flat.normalized();
    }

    const retroeng::Vec3 dir = retroeng::normalize(
        flat + retroeng::Vec3{0.0f,
                              min_lift + lift_spread *
                                             (static_cast<float>(rng.next(4096)) /
                                              4096.0f),
                              0.0f});
    const float speed =
        min_speed + static_cast<float>(rng.next(static_cast<int>(speed_spread) +
                                                1));
    const float radius =
        model != nullptr
            ? std::max(model->bounds.max.length(), model->bounds.min.length())
            : 0.0f;
    const retroeng::Vec3 start = at + dir * (radius + push_out);

    WreckPart& part = parts_[static_cast<std::size_t>(slot)];
    part = WreckPart{};
    part.live = true;
    part.type = type;
    part.model = model;
    part.position = start;
    part.origin = start;
    part.previous_position = start;  // drawn before its first tick: no glide
    part.velocity = dir * speed;
    part.spin = spin;
    part.world = retroeng::Mat4::create_translation(start);
    ++count_;
    return true;
}

float Wreckage::spin_of(retroeng::SimRandom& rng) {
    const float rate =
        static_cast<float>(min_spin + rng.next(spin_spread + 1)) / 2048.0f *
        tau;
    return rng.next(2) != 0 ? -rate : rate;
}

void Wreckage::tick(
    float dt, retroeng::physics::CollisionWorld& world,
    const std::function<void(const retroeng::Vec3&, const WreckPart&)>&
        explode) {
    if (count_ == 0 || dt <= 0.0f) {
        return;
    }

    for (int i = 0; i < capacity; ++i) {
        WreckPart& p = parts_[static_cast<std::size_t>(i)];
        if (!p.live) {
            continue;
        }

        // Render interpolation: the pose now is the one the frames glide from.
        p.previous_position = p.position;
        p.previous_angles = p.angles;
        p.age += dt;
        p.angles += p.spin * dt;
        p.velocity.y -= gravity * dt;
        const retroeng::Vec3 step = p.velocity * dt;
        const float len = step.length();
        retroeng::Vec3 to = p.position + step;
        bool hit = false;
        if (len > 1e-4f) {
            retroeng::physics::Hit h;
            if (world.raycast(p.position, step / len, len, h)) {
                to = h.point;
                hit = true;
            }
        }

        p.position = to;
        p.world = retroeng::Mat4::create_rotation_y(p.angles.y) *
                  retroeng::Mat4::create_rotation_x(p.angles.x) *
                  retroeng::Mat4::create_rotation_z(-p.angles.z) *
                  retroeng::Mat4::create_translation(to);
        if (hit || p.age >= max_life ||
            retroeng::distance_squared(to, p.origin) >=
                max_travel * max_travel) {
            const WreckPart gone = p;
            p.live = false;
            --count_;
            ++exploded_;
            if (explode) {
                explode(gone.position, gone);
            }
        }
    }
}

void Wreckage::clear() {
    parts_ = {};
    count_ = 0;
}

retroeng::Mat4 WreckPart::world_at(float alpha) const {
    if (alpha >= 1.0f) {
        return world;
    }

    const retroeng::Vec3 at =
        interpolation::lerp(previous_position, position, alpha);
    // `turn`, not `angles`: a local of that name read itself (UB).
    const retroeng::Vec3 turn =
        at == position ? angles
                       : retroeng::lerp(previous_angles, angles, alpha);
    return retroeng::Mat4::create_rotation_y(turn.y) *
           retroeng::Mat4::create_rotation_x(turn.x) *
           retroeng::Mat4::create_rotation_z(-turn.z) *
           retroeng::Mat4::create_translation(at);
}

}  // namespace skynet::enemies
