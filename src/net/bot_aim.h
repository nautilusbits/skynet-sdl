#pragma once

// Port of SkyNet.Game/Net/BotAim.cs: a bot's aim on foot (Quake III's bot aim,
// ideas only): a fresh target is acquired with an error that settles while it
// is tracked; a target crossing the view drags the aim behind it; slow shots
// are led when the aim skill allows; the view turns no faster than its rate.
//
//   error ── acquire: random, acquire_error x spread
//         └─ each tick: → −(target's angular speed x lag), e^(−settle·dt) of the way left
//   aim = direction to (eye + velocity x flight time [+ the shell's drop]) + error
//   view yaw/pitch ── at most turn_rate·dt towards aim

#include <random>
#include <utility>

#include "retroeng/core/math.h"

namespace skynet::net {

/// Whether a bot's aim leads its shots.
enum class AimLead {
    /// At the target as it is.
    None,
    /// Slow shots (bolts, shells) aimed where the target will be.
    Slow,
};

class BotAim {
public:
    /// `settle`: how fast the error settles (1/s); `lag`: seconds of the
    /// target's angular motion the aim trails by; `turn_rate`: the view's top
    /// turn (rad/s); `leads`: whether slow shots are led.
    BotAim(float settle, float lag, float turn_rate, AimLead leads);

    float settle() const { return settle_; }
    float lag() const { return lag_; }
    float turn_rate() const { return turn_rate_; }
    AimLead leads() const { return leads_; }

    /// The aim's error now (yaw, pitch; radians).
    retroeng::Vec2 error() const { return error_; }

    /// The target's estimated velocity.
    retroeng::Vec3 velocity() const { return velocity_; }

    /// A target is (re)acquired: a random error of acquire_error x `spread`
    /// (radians), scaled by `share` (a re-sighted one less). `next_double`
    /// draws from the bot's stream.
    void acquire(double next_double, float spread, float share);

    /// The yaw and pitch to look along at the target (its eye `target_eye`
    /// from `eye`), the error moved on by `dt`. `shot_speed` 0: a ray (no
    /// lead); `drop`: a shell's gravity.
    std::pair<float, float> track(const retroeng::Vec3& eye,
                                  const retroeng::Vec3& target_eye,
                                  float shot_speed, float drop, float dt);

    /// `from` turned towards `to` by at most `step` (radians, wrapped).
    static float toward(float from, float to, float step);

    static float wrap(float a);

private:
    /// The target's velocity from its moves (the first sample only sets the
    /// place).
    void observe(const retroeng::Vec3& at, float dt);

    float settle_;
    float lag_;
    float turn_rate_;
    AimLead leads_;
    retroeng::Vec2 error_;
    retroeng::Vec3 last_;
    retroeng::Vec3 velocity_;
    bool tracking_ = false;
};

}  // namespace skynet::net
