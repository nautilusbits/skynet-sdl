// Port of SkyNet.Game/Automap/AutomapCamera.cs.

#include "gameplay/automap/automap_camera.h"

#include <algorithm>
#include <cmath>

namespace skynet::automap {

void AutomapCamera::open(const Vec3& eye, float yaw, const Vec3& forward) {
    target_ = eye;
    heading_ = yaw;
    offset_ = Vec3{-forward.x, 1.0f, -forward.z};
    orbit_ = 0.0f;
    pitch_ = start_pitch;
}

void AutomapCamera::step(AutomapKeys keys, float seconds) {
    const float angle = angle_rate * seconds;
    orbit_ = std::fmod(orbit_ + static_cast<float>(
                                    axis(keys, AutomapKeys::TurnLeft,
                                         AutomapKeys::TurnRight)) *
                                    angle,
                       static_cast<float>(turn));
    pitch_ = std::clamp(
        pitch_ + static_cast<float>(axis(keys, AutomapKeys::TiltUp,
                                         AutomapKeys::TiltDown)) *
                     angle,
        min_pitch, max_pitch);
    distance_ = std::clamp(
        distance_ + static_cast<float>(axis(keys, AutomapKeys::ZoomOut,
                                            AutomapKeys::ZoomIn)) *
                        zoom_rate * seconds,
        min_distance, max_distance);
}

Vec3 AutomapCamera::eye() const {
    // Vector3.Transform(v, Matrix4x4.CreateRotationY(radians)): x' = x cos +
    // z sin, z' = -x sin + z cos.
    const float a = radians(orbit_);
    const float c = std::cos(a);
    const float s = std::sin(a);
    const Vec3 turned{offset_.x * c + offset_.z * s, offset_.y,
                      -offset_.x * s + offset_.z * c};
    return target_ + turned * distance_;
}

float AutomapCamera::look_yaw() const { return heading_ + radians(orbit_); }

float AutomapCamera::look_pitch() const { return -radians(pitch_); }

int AutomapCamera::axis(AutomapKeys keys, AutomapKeys plus,
                        AutomapKeys minus) {
    return (has(keys, plus) ? 1 : 0) - (has(keys, minus) ? 1 : 0);
}

}  // namespace skynet::automap
