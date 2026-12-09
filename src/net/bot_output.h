#pragma once

// What a bot does to the game.

#include "retroeng/core/math.h"

namespace skynet::net {

using retroeng::Vec3;

/// What a bot does to the game: the server side of the wire (DmBots sends it
/// through DmHost) or a test's recorder.
class BotOutput {
public:
    virtual ~BotOutput() = default;

    virtual void pose(int id, const Vec3& feet, float yaw, float pitch,
                      int flags) = 0;
    /// Driving: the vehicle's heading besides the view (`car_yaw`), as a
    /// human's own pose carries it. An output that does not care takes the
    /// view's.
    virtual void pose(int id, const Vec3& feet, float yaw, float pitch,
                      int flags, float car_yaw) {
        (void)car_yaw;
        pose(id, feet, yaw, pitch, flags);
    }
    virtual void fire(int id, int weapon, const Vec3& from,
                      const Vec3& dir) = 0;
    /// The bot's shot struck `victim` (reported as a human's hit is).
    virtual void hit(int id, int victim, float points, int weapon) = 0;
    /// The bot's own hurt (a fall): a self-hit.
    virtual void self_hit(int id, float points, int weapon) = 0;
    virtual void pickup(int id, int key) = 0;
    /// The bot's shot blew up at `at` (the other bots hear it).
    virtual void blast(int id, const Vec3& at) {
        (void)id;
        (void)at;
    }
};

}  // namespace skynet::net
