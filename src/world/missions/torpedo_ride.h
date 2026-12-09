#pragma once

// Port of SkyNet.Game/Campaign/TorpedoRide.cs: mission 5's torpedo ride
// (FUN_00132e00, called by the main loop every frame). MAP.253's tube hatches
// open and its 0xF0 drops the soldier on MAP.250 at set 10, inside the tube. No
// trigger of the map follows: whenever the map register is 250 and the previous
// map 253, the view keys lock at once; from the second frame the view leaves
// the eye along the body's heading at 700 u/s, rolling 90 deg/s about the
// flight line, with TORPEDO.WAV (125); once it is 2100 units from the body
// (about three seconds) the map changes to 254, marker set 0. The body never
// moves. Ported from the Godot port's main.gd (_torpedo_step).

#include "retroeng/core/math.h"

namespace skynet::missions {

class TorpedoRide {
public:
    static constexpr int map = 250;
    static constexpr int from = 253;
    static constexpr int to_map = 254;
    static constexpr int to_set = 0;
    static constexpr float speed = 700.0f;
    /// Tau * 0x200 / 2048: 90 degrees a second.
    static constexpr float roll_rate = 6.283185307179586f * 512.0f / 2048.0f;
    static constexpr float reach = 0x834;
    static constexpr int sound = 125;

    enum class RidePhase { Armed, Swim, Out };

    /// DOS's own test: on MAP.250 with MAP.253 as the map before (whatever
    /// marker set).
    static bool due(int map_now, int previous) {
        return map_now == map && previous == from;
    }

    RidePhase phase() const noexcept { return phase_; }
    /// The detached view's position (valid from RidePhase::Swim).
    const retroeng::Vec3& view() const noexcept { return view_; }
    const retroeng::Vec3& direction() const noexcept { return direction_; }
    /// Radians about the flight line, right-handed.
    float roll() const noexcept { return roll_; }
    /// The view is not the player's (keys locked, weapon and HUD not drawn).
    bool riding() const noexcept { return phase_ != RidePhase::Out; }

    /// One frame with the body at `feet`/`eye` facing `yaw` (0 faces -Z).
    /// True on the frame the view is out: change to to_map set to_set.
    /// `start_sound` is true on the frame TORPEDO.WAV starts.
    bool step(float dt, const retroeng::Vec3& feet, const retroeng::Vec3& eye,
              float yaw, bool& start_sound);

private:
    RidePhase phase_ = RidePhase::Armed;
    retroeng::Vec3 view_;
    retroeng::Vec3 direction_{0.0f, 0.0f, -1.0f};
    float roll_ = 0.0f;
};

}  // namespace skynet::missions
