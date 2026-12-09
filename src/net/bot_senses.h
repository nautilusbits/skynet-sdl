#pragma once

// Whom a bot hunts and where it looks: the players in its view, the hits it
// takes and the shots it hears, and the view they turn (Quake III's ideas).

#include <optional>

#include "net/bot_aim.h"
#include "net/bot_self.h"
#include "net/dm_server.h"
#include "retroeng/core/math.h"
#include "world/missions/vehicle_mode.h"

namespace skynet::net {

/// What a bot hears (C#'s Enemies.NoiseKind, the two kinds the bots tell
/// apart): a gun fired, or a blast.
enum class NoiseKind {
    Shot,
    Blast,
};

class BotSenses {
public:
    /// bot_brain.gd SEE_RANGE: nobody farther is a target.
    static constexpr float see_range = 7000.0f;
    /// A think's share of the clock (s).
    static constexpr float think_interval = 0.2f;
    /// A target out of sight is chased at most this long (5-10 s by
    /// aggression), then given up.
    static constexpr float chase_min = 5.0f;
    static constexpr float chase_max = 10.0f;
    static constexpr float lose_after = chase_max;

    /// Every one must outlive it.
    explicit BotSenses(BotSelf& self);

    BotSenses(const BotSenses&) = delete;
    BotSenses& operator=(const BotSenses&) = delete;

    /// The player hunted, if any.
    const std::optional<int>& target() const { return target_; }
    /// Where the target was last seen (feet).
    const Vec3& last_seen() const { return last_seen_; }
    /// The target is in sight at the last think.
    bool target_visible() const { return target_visible_; }
    /// Negative while reacting to a new target; the shots wait for 0.
    float target_seen() const { return target_seen_; }
    const BotAim& aim() const { return aim_; }

    /// The hunted player while in sight; null: nobody.
    const DmPlayer* in_sight(DmServer& server) const;

    /// A noise is being looked into.
    bool curious() const { return noise_t_ > 0.0f; }
    /// Where the target was last known, else the noise.
    const Vec3& hunted_place() const {
        return target_.has_value() ? last_seen_ : noise_at_;
    }

    /// A new life: nobody hunted, nothing heard.
    void spawn();

    /// A think's share of the alerts' clocks: a noise looked into long enough
    /// is given up.
    void tick_alerts();

    /// The nearest living player in sight within see_range (a new one in the
    /// view cone); else the old target is chased to where it was last seen,
    /// and given up after its chase time (at most lose_after s) out of sight
    /// or when it dies.
    void perceive(DmServer& server);

    /// A hit from `attacker`: it looks round for a moment, and an attacker out
    /// of sight (or nearer than the one it fights) becomes the target, chased
    /// from where he stands now; the view turns there after the reaction time.
    void hurt(int attacker, DmServer& server);

    /// A gun or a blast at `at` (`source` its player): heard within its radius
    /// when nobody is in sight; the lost target heard again is placed, else
    /// the noise is looked into.
    void hear(int source, const Vec3& at, NoiseKind kind);
    void hear(int source, const Vec3& at, NoiseKind kind,
              missions::VehicleMode vehicle);

    /// Player `id` is hunted from `at`, out of sight.
    void chase(int id, const Vec3& at);
    /// The target is hunted no more.
    void drop_target() { target_.reset(); }
    /// The search found nobody: no target, deaf to noises for a while.
    void give_up();
    /// A chase that sticks again and again is given up (the last seen place
    /// lies past a wall).
    void chase_stuck();

    /// The reaction's clock towards the target in sight moves on; false while
    /// still reacting.
    bool react(float dt);

    /// Turns the view: on the target in sight (BotAim), else to a hit's or
    /// noise's place once the reaction passed, else the way it walks.
    void face(DmServer& server, const Vec3& want_dir, float dt);

    /// The aim's spread (radians).
    float spread_rad() const;

private:
    bool in_view(const Vec3& at) const;
    float reaction_time() const;
    void look_at(const Vec3& at);
    /// A new face: the reaction time before the first shot and a fresh aim
    /// error.
    void new_face();

    BotSelf& self_;
    BotAim aim_;
    std::optional<int> target_;
    Vec3 last_seen_;
    bool target_visible_ = false;
    float target_seen_ = 0.0f;
    float lost_t_ = 0.0f;
    float chase_for_ = chase_max;
    int chase_stuck_ = 0;

    // Alerts: a hit or a noise turns the view to look_at_ once look_delay_
    // (the reaction) has passed.
    std::optional<Vec3> look_at_;
    float look_delay_ = 0.0f;
    float hurt_t_ = 0.0f;
    float noise_t_ = 0.0f;
    float deaf_t_ = 0.0f;
    Vec3 noise_at_;
};

}  // namespace skynet::net
