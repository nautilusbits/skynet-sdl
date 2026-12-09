#include "net/bot_legs.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "net/bot_arms.h"
#include "net/bot_math.h"
#include "net/dm_avatar.h"
#include "retroeng/core/loop.h"
#include "retroeng/physics/primitives.h"

namespace skynet::net {

namespace {

/// The keys the bot "holds": RUN and JUMP; the walk comes as the analogue
/// stick.
const player::PlayerActions keys{-1, -1, -1, -1, 0, 1, -1};

/// How far the stuck bot looks to each side for room.
constexpr float side_probe = 200.0f;
/// The strafe's flip time (s); the share of flips a full jumper hops on.
constexpr float strafe_min = 0.4f;
constexpr float strafe_max = 0.6f;
constexpr float hop_share = 0.3f;
/// On foot a parked vehicle this near pushes the bot off it this hard (a
/// share of its walk).
constexpr float parked_avoid = 220.0f;
constexpr float avoid_push = 1.5f;

}  // namespace

void BotLegs::spawn() {
    stuck_t_ = 0.0f;
    evade_t_ = 0.0f;
}

Vec3 BotLegs::keep_distance(const Vec3& to, float dt) {
    Vec3 flat_to = to;
    flat_to.y = 0.0f;
    const float dist = flat_to.length();
    const Vec3 fwd = dist > 1.0f ? flat_to / dist : -Vec3::unit_z();
    const Vec3 side{-fwd.z, 0.0f, fwd.x};
    const float pref =
        BotArms::range_for(self_.weapon) *
        BotTraits::lerp(1.2f, 0.8f, self_.traits.aggression);
    const float strafe = BotTraits::lerp(0.5f, 1.5f, self_.traits.strafe);
    strafe_t_ -= dt;
    if (strafe_t_ <= 0.0f) {
        strafe_t_ = self_.dice.range(strafe_min, strafe_max);
        strafe_dir_ = self_.dice.unit() < 0.5 ? -1.0f : 1.0f;
        hop_ = self_.dice.unit() <
               static_cast<double>(self_.traits.jump * hop_share);
    }

    if (dist > pref + range_band) {
        return fwd + side * strafe_dir_ * 0.4f * strafe;
    }

    return dist < pref - range_band
               ? -fwd + side * strafe_dir_ * 0.6f * strafe
               : side * strafe_dir_;
}

BotLegs::Stride BotLegs::plan(DmServer& server, Vec3 intent,
                              const std::optional<int>& ahead,
                              const BotPath& path, float dt) {
    const Vec3 p = self_.body.position;

    // Parked vehicles (not on the mesh): pushed off the ones about to be walked
    // into.
    if (intent.length_squared() > 0.01f) {
        intent = intent.normalized() + off_parked(server, ahead);
    }

    // Obstacles: a knee-height ray ahead; blocked means jump, and a stuck bot
    // veers.
    bool jump = false;
    if (intent.length_squared() > 0.01f) {
        intent = intent.normalized();
        retroeng::physics::Hit hit;
        const bool knee = self_.world.raycast(
            p + Vec3{0.0f, BotSelf::knee_height, 0.0f}, intent, knee_probe,
            hit);
        jump = self_.body.on_floor() &&
               ((knee && !path.climbing()) || path.jump_off());
        if (evade_t_ > 0.0f) {
            evade_t_ -= dt;
            const Vec3 side{-intent.z, 0.0f, intent.x};
            intent = (intent * 0.3f + side * evade_dir_).normalized();
        }
    }

    return Stride{intent, jump};
}

bool BotLegs::take_hop() {
    if (!hop_ || !self_.body.on_floor()) {
        return false;
    }

    hop_ = false;
    return true;
}

void BotLegs::walk(DmServer& server, const Stride& stride, Gait gait,
                   float dt) {
    // The soldier's legs: forward / sidestep relative to the facing.
    const float yaw = self_.body.yaw;
    const Vec3 ahead{-std::sin(yaw), 0.0f, -std::cos(yaw)};
    const Vec3 right{std::cos(yaw), 0.0f, -std::sin(yaw)};
    const float fwd = dot(stride.to, ahead);
    const float str = dot(stride.to, right);
    std::uint64_t down =
        gait == Gait::Run ? retroeng::TickInput::bit(keys.run) : 0;
    if (stride.jump) {
        down |= retroeng::TickInput::bit(keys.jump);
    }

    retroeng::TickInput tick;
    tick.down = down;
    tick.move_x = str;
    tick.move_y = -fwd;

    const Vec3 before = self_.body.position;
    self_.body.step(tick, dt, keys);
    self_.body.position =
        BodyBlock::separate(before, self_.body.position, others(server),
                            self_.world, self_.body.body());
    from_ = before;
    want_ = stride.to;
    jumped_ = stride.jump;
    moved_ = std::hypot(self_.body.position.x - before.x,
                        self_.body.position.z - before.z);
    walked_ += moved_;
}

bool BotLegs::check_stuck(float dt) {
    if (want_.length_squared() <= 0.01f) {
        return false;
    }

    stuck_t_ = moved_ < 0.5f * dt * 60.0f ? stuck_t_ + dt : 0.0f;
    if (stuck_t_ <= stuck_after) {
        return false;
    }

    stuck_t_ = 0.0f;
    stuck_++;
    evade_t_ = evade_for;
    evade_dir_ = freer_side(from_, want_);
    return true;
}

float BotLegs::freer_side(const Vec3& p, const Vec3& want_dir) {
    // The side with more room at the knee (a pole or a fence end the mesh
    // hugs), a coin toss when both are as open.
    const Vec3 knee = p + Vec3{0.0f, BotSelf::knee_height, 0.0f};
    const auto room = [&](float side) {
        const Vec3 dir =
            (want_dir * 0.5f + Vec3{-want_dir.z, 0.0f, want_dir.x} * side)
                .normalized();
        retroeng::physics::Hit hit;
        return self_.world.raycast(knee, dir, side_probe, hit) ? hit.time
                                                               : side_probe;
    };

    const float left = room(1.0f);
    const float right = room(-1.0f);
    if (std::fabs(left - right) < 1.0f) {
        return self_.dice.unit() < 0.5 ? -1.0f : 1.0f;
    }

    return left > right ? 1.0f : -1.0f;
}

Vec3 BotLegs::off_parked(DmServer& server,
                         const std::optional<int>& ahead) const {
    const Vec3 p = self_.body.position;
    Vec3 push{0.0f, 0.0f, 0.0f};
    for (const auto& entry : server.vehicles()) {
        const DmVehicle& vehicle = entry.second;
        if (vehicle.driver != 0 || vehicle.wrecked ||
            (ahead.has_value() && entry.first == *ahead)) {
            continue;
        }

        Vec3 d = p - vehicle.position;
        d.y = 0.0f;
        const float len = d.length();
        if (len < 1.0f || len > parked_avoid) {
            continue;
        }

        push += d / len * (1.0f - len / parked_avoid) * avoid_push;
    }

    return push;
}

const std::vector<BodyBlock::Other>& BotLegs::others(DmServer& server) {
    others_.clear();
    for (const auto& entry : server.players()) {
        const DmPlayer& player = entry.second;
        if (entry.first != self_.id && player.alive) {
            const DmVehicle* vehicle = server.vehicle_of(entry.first);
            others_.push_back(BodyBlock::Other{
                player.position,
                vehicle != nullptr
                    ? DmAvatar::vehicle_radius(vehicle->kind)
                    : BodyBlock::radius});
        }
    }

    return others_;
}

}  // namespace skynet::net
