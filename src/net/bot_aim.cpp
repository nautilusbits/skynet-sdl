// Port of SkyNet.Game/Net/BotAim.cs.

#include "net/bot_aim.h"

#include <algorithm>
#include <cmath>

namespace skynet::net {

namespace {

using retroeng::Vec2;
using retroeng::Vec3;

constexpr float pi = 3.14159265358979323846f;
constexpr float tau = 6.283185307179586f;

/// A new target's error: this many shot spreads.
constexpr float acquire_error = 3.0f;
/// The target's velocity estimate: weight of each new sample.
constexpr float velocity_blend = 0.25f;
/// A lead never looks further ahead than this (s).
constexpr float max_lead = 1.5f;
/// Pitch error is this share of the yaw's (the target moves mostly across).
constexpr float pitch_share = 0.4f;

}  // namespace

BotAim::BotAim(float settle, float lag, float turn_rate, AimLead leads)
    : settle_(settle), lag_(lag), turn_rate_(turn_rate), leads_(leads) {}

void BotAim::acquire(double next_double, float spread, float share) {
    const float a = static_cast<float>(next_double * static_cast<double>(tau));
    const float size = acquire_error * spread * share;
    error_ = Vec2{std::cos(a) * size, std::sin(a) * size * pitch_share};
    tracking_ = false;
}

std::pair<float, float> BotAim::track(const Vec3& eye, const Vec3& target_eye,
                                      float shot_speed, float drop, float dt) {
    observe(target_eye, dt);
    const Vec3 to = target_eye - eye;
    const float dist = std::max(to.length(), 1.0f);

    // A slow shot is aimed where the target will be (a shell also over its
    // drop).
    Vec3 aim_at = target_eye;
    if (leads_ == AimLead::Slow && shot_speed > 0.0f) {
        const float t = std::min(dist / shot_speed, max_lead);
        aim_at += velocity_ * t + Vec3{0.0f, 0.5f * drop * t * t, 0.0f};
    }

    // The aim trails a target crossing the view: its angular speed across x
    // lag.
    const Vec3 right =
        (Vec3{-to.z, 0.0f, to.x} + Vec3{1e-4f, 0.0f, 0.0f}).normalized();
    const float across = retroeng::dot(velocity_, right) / dist;
    const Vec2 trail{across * lag_, 0.0f};
    error_ = trail + (error_ - trail) * std::exp(-settle_ * dt);

    const Vec3 d = aim_at - eye;
    const float yaw = std::atan2(-d.x, -d.z) + error_.x;
    const float pitch = std::atan2(d.y, std::hypot(d.x, d.z)) + error_.y;
    return {yaw, pitch};
}

float BotAim::toward(float from, float to, float step) {
    return from + std::clamp(wrap(to - from), -step, step);
}

float BotAim::wrap(float a) {
    a = std::fmod(a, tau);
    return a > pi ? a - tau : a < -pi ? a + tau : a;
}

void BotAim::observe(const Vec3& at, float dt) {
    if (!tracking_ || dt <= 0.0f) {
        last_ = at;
        velocity_ = Vec3{0.0f, 0.0f, 0.0f};
        tracking_ = true;
        return;
    }

    velocity_ = retroeng::lerp(velocity_, (at - last_) / dt, velocity_blend);
    last_ = at;
}

}  // namespace skynet::net
