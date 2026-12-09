#pragma once

// The view matrix of an eye looking along a direction.

#include "retroeng/core/math.h"

namespace skynet {

/// Turns by the direction itself. create_look_at(eye, eye + forward) would lose
/// it: 60000 units from the world's origin the sum rounds to 1/256 unit, so the
/// view turns in steps of 0.2 degrees (#85).
inline retroeng::Mat4 view_along(const retroeng::Vec3& eye,
                                 const retroeng::Vec3& forward,
                                 const retroeng::Vec3& up) {
    return retroeng::Mat4::create_translation(-eye) *
           retroeng::Mat4::create_look_at(retroeng::Vec3{}, forward, up);
}

}  // namespace skynet
