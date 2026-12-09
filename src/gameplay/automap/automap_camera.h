#pragma once

// Port of SkyNet.Game/Automap/AutomapCamera.cs: the automap's eye as
// SKYNET.EXE v1.01 places it (0x13e137 on open, 0x13e092 each frame, keys
// 0x13dd70). On open it keeps the soldier's eye and a unit offset behind and
// above it, (-forward.x, 1, -forward.z): 45 degrees up for a level look. Each
// frame that offset is turned by the orbit angle, scaled by the distance and
// added to the kept eye; the view looks the soldier's way plus the orbit,
// pitched down on its own (Up / Down change only the look, not the place).
//
//        eye *  -+ pitch (look down, 22.5..67.5 degrees)
//           / \  -+
//    offset/   \
//  x dist /     \
//        * soldier's eye at open (the arrow 40 below it)
//
// Angles are DOS's 2048 to a turn; the distance is the offset's scale
// (0x100..0x300, 0x200 at first) and is kept from one opening to the next, as
// DOS's static is.

#include <cstdint>

#include "retroeng/core/math.h"

namespace skynet::automap {

using retroeng::Vec3;

/// The automap's held controls this frame (DOS: arrows turn and tilt, + and -
/// zoom).
enum class AutomapKeys : std::uint8_t {
    None = 0,
    TurnLeft = 1,
    TurnRight = 2,
    TiltUp = 4,
    TiltDown = 8,
    ZoomIn = 16,
    ZoomOut = 32,
};

inline AutomapKeys operator|(AutomapKeys a, AutomapKeys b) {
    return static_cast<AutomapKeys>(static_cast<std::uint8_t>(a) |
                                    static_cast<std::uint8_t>(b));
}
inline AutomapKeys& operator|=(AutomapKeys& a, AutomapKeys b) {
    a = a | b;
    return a;
}
inline bool has(AutomapKeys keys, AutomapKeys flag) {
    return (static_cast<std::uint8_t>(keys) &
            static_cast<std::uint8_t>(flag)) != 0;
}

class AutomapCamera {
public:
    /// DOS's angle units to a full turn.
    static constexpr int turn = 2048;
    /// Turn and tilt: 256 units a second (45 degrees).
    static constexpr float angle_rate = 256.0f;
    /// Zoom: 250 distance units a second.
    static constexpr float zoom_rate = 250.0f;
    static constexpr float start_pitch = 0xC0;
    static constexpr float min_pitch = 0x80;
    static constexpr float max_pitch = 0x180;
    static constexpr float start_distance = 0x200;
    static constexpr float min_distance = 0x100;
    static constexpr float max_distance = 0x300;

    /// The orbit about the kept eye (DOS units; + turns left).
    float orbit() const { return orbit_; }
    /// The look's pitch down (DOS units).
    float pitch() const { return pitch_; }
    float distance() const { return distance_; }
    /// Where the eye was when the map opened (the arrow hangs 40 below it).
    const Vec3& target() const { return target_; }
    /// The soldier's yaw when the map opened (the arrow's heading), radians.
    float heading() const { return heading_; }

    /// Opening: the soldier's eye and look (`forward`, unit); the orbit and the
    /// pitch start again, the distance stays.
    void open(const Vec3& eye, float yaw, const Vec3& forward);

    /// Puts the camera where another one stood (a frame's snapshot: the frame
    /// build draws without the live screen).
    void restore(float orbit, float pitch, float distance, const Vec3& target,
                 float heading) {
        orbit_ = orbit;
        pitch_ = pitch;
        distance_ = distance;
        target_ = target;
        heading_ = heading;
    }

    /// One frame of held controls over `seconds`.
    void step(AutomapKeys keys, float seconds);

    /// The eye: the offset turned by the orbit, scaled by the distance, from
    /// the kept eye.
    Vec3 eye() const;

    /// The look's yaw (the soldier's plus the orbit) and pitch (negative: down),
    /// radians.
    float look_yaw() const;
    float look_pitch() const;

    static float radians(float units) {
        return units * (2.0f * 3.14159265358979323846f /
                        static_cast<float>(turn));
    }

private:
    /// +1 for the first control, -1 for the second, 0 for both or none.
    static int axis(AutomapKeys keys, AutomapKeys plus, AutomapKeys minus);

    Vec3 target_;
    Vec3 offset_{0.0f, 1.0f, 1.0f};
    float heading_ = 0.0f;
    float orbit_ = 0.0f;
    float pitch_ = start_pitch;
    float distance_ = start_distance;
};

}  // namespace skynet::automap
