#pragma once

// Port of SkyNet.Game/Interpolation.cs: render interpolation — what moves is
// drawn between the last two ticks' poses at the frame's alpha (0: the previous
// tick, 1: the latest), so a 60 Hz simulation looks smooth on a faster display.
// Presentation only: the simulation keeps the previous pose (keep_pose, at a
// tick's start) and never reads it back. A move longer than snap_distance in one
// tick (a teleport, a respawn) is drawn where it ends, not swept across.

#include <algorithm>
#include <cmath>

#include "retroeng/core/math.h"

namespace skynet::interpolation {

/// Further than this in one tick is a jump, not a move (the fastest robot
/// covers ~15).
constexpr float snap_distance = 256.0f;

constexpr float tau = 6.28318530717958647692f;

/// Between `previous` and `current`; the current at alpha 1 or past a jump of
/// more than `snap`.
inline retroeng::Vec3 lerp(const retroeng::Vec3& previous,
                           const retroeng::Vec3& current, float alpha,
                           float snap = snap_distance) {
    const retroeng::Vec3 d = previous - current;
    return alpha >= 1.0f || d.length_squared() > snap * snap
               ? current
               : retroeng::lerp(previous, current, std::max(alpha, 0.0f));
}

/// An angle of `period` a turn (2048: DOS's angle units), the short way round.
inline float lerp_angle(float previous, float current, float alpha,
                        float period) {
    if (alpha >= 1.0f) {
        return current;
    }

    float d = std::fmod(current - previous, period);
    const float half = period / 2.0f;
    if (d > half) {
        d -= period;
    } else if (d < -half) {
        d += period;
    }

    return current - d * (1.0f - std::max(alpha, 0.0f));
}

/// Radians the short way round (a turn through +-pi does not spin back the long
/// way).
inline float lerp_angle(float previous, float current, float alpha) {
    return lerp_angle(previous, current, alpha, tau);
}

}  // namespace skynet::interpolation
