#pragma once

// A bot's legs: the soldier's own controller fed as if its keys were held,
// jumping what blocks it at the knee, veering off what it is stuck on, clear of
// the parked vehicles and the other bodies.

#include <optional>
#include <vector>

#include "net/body_block.h"
#include "net/bot_path.h"
#include "net/bot_self.h"
#include "net/dm_server.h"
#include "retroeng/core/math.h"

namespace skynet::net {

class BotLegs {
public:
    /// The distance band about the preferred range.
    static constexpr float range_band = 250.0f;
    static constexpr float knee_probe = 110.0f;
    static constexpr float stuck_after = 0.6f;
    static constexpr float evade_for = 0.8f;

    enum class Gait { Walk, Run };

    /// A tick's step: where to (unit or zero), and whether off the floor.
    struct Stride {
        retroeng::Vec3 to;
        bool jump = false;
    };

    explicit BotLegs(BotSelf& self) : self_(self) {}

    BotLegs(const BotLegs&) = delete;
    BotLegs& operator=(const BotLegs&) = delete;

    /// The last tick's horizontal intent (unit or zero).
    const retroeng::Vec3& want() const { return want_; }
    /// JUMP was held on the last tick (blocked at the knee).
    bool jumped() const { return jumped_; }
    /// Distance walked (horizontal units).
    float walked() const { return walked_; }
    /// Times it got stuck and veered.
    int stuck() const { return stuck_; }

    void spawn();

    /// The horizontal intent towards `to` (from the bot to its target): closer
    /// when beyond the weapon's range, back when inside it, sideways within the
    /// band, always with some strafe (harder with the strafe trait) that flips
    /// every 0.4-0.6 s; an aggressive bot holds a shorter range.
    retroeng::Vec3 keep_distance(const retroeng::Vec3& to, float dt);

    /// The step that gets `intent` past what stands in its way; the vehicle
    /// walked to (`ahead`) is not pushed off.
    Stride plan(DmServer& server, retroeng::Vec3 intent,
                const std::optional<int>& ahead, const BotPath& path, float dt);
    /// A hop due (the jump trait) while on the floor: once.
    bool take_hop();

    /// Walks `stride`, the body facing where it faces.
    void walk(DmServer& server, const Stride& stride, Gait gait, float dt);
    /// Pushing without progress for a while veers off for a moment: true when
    /// it starts to.
    bool check_stuck(float dt);

private:
    /// The push off the parked vehicles near.
    retroeng::Vec3 off_parked(DmServer& server,
                              const std::optional<int>& ahead) const;
    float freer_side(const retroeng::Vec3& p, const retroeng::Vec3& want_dir);
    /// Every other living body: its feet and half width (a driver's
    /// vehicle's sphere).
    const std::vector<BodyBlock::Other>& others(DmServer& server);

    BotSelf& self_;
    retroeng::Vec3 want_;
    bool jumped_ = false;
    float walked_ = 0.0f;
    int stuck_ = 0;
    /// The last walk: where from, how far.
    retroeng::Vec3 from_;
    float moved_ = 0.0f;
    float stuck_t_ = 0.0f;
    float evade_t_ = 0.0f;
    float evade_dir_ = 1.0f;
    float strafe_dir_ = 1.0f;
    float strafe_t_ = 0.0f;
    bool hop_ = false;
    std::vector<BodyBlock::Other> others_;
};

}  // namespace skynet::net
