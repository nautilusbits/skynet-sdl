#pragma once

// The bots' angles and flat distances.

#include <cmath>

#include "retroeng/core/math.h"

namespace skynet::net::bot_math {

inline constexpr float pi = 3.14159265358979323846f;
inline constexpr float tau = 6.283185307179586f;

/// `v`'s length over the ground.
inline float flat(const retroeng::Vec3& v) { return std::hypot(v.x, v.z); }

/// `a` in -pi..pi.
inline float wrap_angle(float a) {
    a = std::fmod(a, tau);
    return a > pi ? a - tau : a < -pi ? a + tau : a;
}

}  // namespace skynet::net::bot_math
