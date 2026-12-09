#pragma once

// A network demo's chase camera: behind and above a body, swung round
// smoothly, pulled in at once where the level stands between and let out
// again slowly.
//
//            camera  <-- reach --  head (feet + eye)
//              \                   /
//               `-- clearance(head, back, distance): a sphere swept back

#include <functional>

#include "retroeng/core/math.h"

namespace skynet::net {

class ChaseCamera {
public:
    /// The camera's pitch (rad, down).
    static constexpr float pitch = -0.35f;
    /// Seconds to close most (63 %) of a turn, of a let-out.
    static constexpr float turn_lag = 0.25f;
    static constexpr float let_out_lag = 0.6f;
    /// A head moved this far in one step is a new place (a respawn): no glide.
    static constexpr float jump = 400.0f;

    /// What the camera follows: the head, the heading, the distance wanted.
    struct Target {
        retroeng::Vec3 head;
        float yaw = 0.0f;
        float distance = 0.0f;
    };

    /// Where the camera is and where it looks.
    struct Shot {
        retroeng::Vec3 eye;
        float yaw = 0.0f;
        float pitch = 0.0f;
    };

    /// How far from `head` along `back` (unit) the level lets the camera, up
    /// to `distance`.
    using Clearance = std::function<float(
        const retroeng::Vec3& head, const retroeng::Vec3& back, float distance)>;

    /// One step of `seconds`; the first after reset() snaps to the target.
    Shot step(float seconds, const Target& target, const Clearance& clear);
    /// The next step snaps (another player followed).
    void reset() { placed_ = false; }

private:
    bool placed_ = false;
    float yaw_ = 0.0f;
    float reach_ = 0.0f;
    retroeng::Vec3 head_;
};

}  // namespace skynet::net
