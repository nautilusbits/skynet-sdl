#pragma once

// A bot's trigger: bursts with a skill- and trait-dependent spread at the
// target it faces.

#include "net/bot_driver.h"
#include "net/bot_output.h"
#include "net/bot_self.h"
#include "net/bot_senses.h"
#include "net/bot_shots.h"
#include "net/dm_server.h"
#include "retroeng/core/math.h"

namespace skynet::net {

class BotGun {
public:
    /// The shot leaves this far ahead of the eye (bot_brain.gd).
    static constexpr float muzzle_ahead = 40.0f;
    /// The firing flag stays in the pose this long after a shot (as
    /// DmGame::firing_hold).
    static constexpr float firing_hold = 0.25f;
    /// Shots only leave when facing the target within this (radians, 12 deg).
    static const float fire_cone;

    /// Both must outlive it.
    BotGun(BotSelf& self, BotShots& shots) : self_(self), shots_(shots) {}

    BotGun(const BotGun&) = delete;
    BotGun& operator=(const BotGun&) = delete;

    /// Shots fired.
    int fired() const { return fired_; }
    /// The pose's firing flag is up.
    bool firing() const { return firing_ > 0.0f; }

    void spawn();

    /// A tick of the trigger: fires when the target is in sight, faced and the
    /// burst goes on. Driving: the vehicle's guns.
    void step(float dt, DmServer& server, BotOutput& output, BotSenses& senses,
              BotDriver& driver);
    /// The firing flag's time runs down.
    void fade(float dt);

private:
    void pull(DmServer& server, BotOutput& output, const BotSenses& senses,
              BotDriver& driver, const retroeng::Vec3& eye,
              const retroeng::Vec3& to);
    retroeng::Vec3 spread(const retroeng::Vec3& dir, float spread);

    BotSelf& self_;
    BotShots& shots_;
    int fired_ = 0;
    float firing_ = 0.0f;
    float fire_cd_ = 0.0f;
    float burst_pause_ = 0.0f;
    int burst_left_ = 0;
};

}  // namespace skynet::net
