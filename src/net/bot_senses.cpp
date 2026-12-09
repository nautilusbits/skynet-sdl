#include "net/bot_senses.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <tuple>

#include "net/bot_math.h"

namespace skynet::net {

namespace {

using bot_math::flat;
using bot_math::pi;
using bot_math::wrap_angle;

/// A new face is seen within this half angle of the view (75 deg), or this
/// near all round; the target it hunts by line of sight alone; all round for
/// hurt_wide s after a hit.
constexpr float view_half = 75.0f * pi / 180.0f;
constexpr float feel_range = 300.0f;
constexpr float hurt_wide = 1.5f;
/// A gun is heard this far, a blast this far; a noise is looked into for this
/// long (s).
constexpr float hear_shot = 2500.0f;
constexpr float hear_blast = 4000.0f;
constexpr float investigate_for = 6.0f;
/// Stuck this often in a chase: given up.
constexpr int chase_stuck_max = 3;
/// A look turned to (a hit, a noise) counts as done within this (rad).
constexpr float looked_at = 0.15f;
/// A re-sighted target's aim error: this share of a new one's.
constexpr float resight_share = 0.5f;

/// Per skill 0-2, the aim (BotAim): error settle rate (1/s), trail behind a
/// crossing target (s), the view's top turn (degrees a second).
struct AimSkill {
    float settle;
    float lag;
    float turn_deg;
};
constexpr std::array<AimSkill, 3> aim_skills{{
    {1.2f, 0.30f, 200.0f},
    {2.2f, 0.18f, 320.0f},
    {3.5f, 0.08f, 480.0f},
}};

/// Slow shots are led from this aim score on (skill / 4 + aim skill / 2).
constexpr float lead_at = 0.45f;

/// The aim a bot of `skill` with these traits gets.
BotAim aim_for(int skill, const BotTraits& traits) {
    const AimSkill& a = aim_skills[static_cast<std::size_t>(skill)];
    const float s = traits.aim_skill;
    const AimLead lead =
        static_cast<float>(skill) / 4.0f + s / 2.0f >= lead_at ? AimLead::Slow
                                                               : AimLead::None;
    return BotAim(a.settle * BotTraits::lerp(0.6f, 1.4f, s),
                  a.lag * BotTraits::lerp(1.4f, 0.6f, s),
                  a.turn_deg * BotTraits::lerp(0.75f, 1.25f, s) * pi / 180.0f,
                  lead);
}

}  // namespace

BotSenses::BotSenses(BotSelf& self)
    : self_(self), aim_(aim_for(self.skill, self.traits)) {}

const DmPlayer* BotSenses::in_sight(DmServer& server) const {
    if (!target_.has_value() || !target_visible_) {
        return nullptr;
    }

    const auto found = server.players().find(*target_);
    return found != server.players().end() ? &found->second : nullptr;
}

void BotSenses::spawn() {
    target_.reset();
    target_visible_ = false;
    look_at_.reset();
    hurt_t_ = 0.0f;
    noise_t_ = 0.0f;
}

void BotSenses::tick_alerts() {
    hurt_t_ = std::max(0.0f, hurt_t_ - think_interval);
    deaf_t_ = std::max(0.0f, deaf_t_ - think_interval);
    if (noise_t_ > 0.0f) {
        noise_t_ -= think_interval;
        if (noise_t_ <= 0.0f) {
            give_up();  // looked into long enough
        }
    }
}

// ---- perception ----

void BotSenses::perceive(DmServer& server) {
    std::optional<int> best_id;
    float best_d = see_range;
    const Vec3 me = self_.body.position;
    const Vec3 eye_pos = BotSelf::eye_of(me);
    const bool all_round = hurt_t_ > 0.0f;
    for (const auto& [pid, player] : server.players()) {
        if (pid == self_.id || !player.alive) {
            continue;
        }

        const float d = (player.position - me).length();
        if (d >= best_d) {
            continue;
        }

        // A new face must be in the view cone (or near, or the bot just hit);
        // the hunted one is watched.
        const bool hunted = target_.has_value() && *target_ == pid;
        if (!hunted && !all_round && d > feel_range &&
            !in_view(player.position)) {
            continue;
        }

        if (self_.can_see(eye_pos, BotSelf::eye_of(player.position))) {
            best_id = pid;
            best_d = d;
        }
    }

    if (best_id.has_value()) {
        // A new face costs the reaction time before the first shot and a fresh
        // aim error; one seen again only half the error. (bot_brain.gd clamps
        // the same target's clock up to 0 on every think, which cut any
        // reaction to one think.)
        if (!target_.has_value() || *best_id != *target_) {
            new_face();
        } else if (!target_visible_) {
            aim_.acquire(self_.dice.unit(), spread_rad(), resight_share);
        }

        target_ = best_id;
        target_visible_ = true;
        last_seen_ = server.players().at(*best_id).position;
        lost_t_ = 0.0f;
        look_at_.reset();
        return;
    }

    if (!target_.has_value()) {
        return;
    }

    target_visible_ = false;
    lost_t_ += think_interval;
    if (lost_t_ > chase_for_ || !server.is_alive(*target_)) {
        target_.reset();
    }
}

bool BotSenses::in_view(const Vec3& at) const {
    const Vec3 d = at - self_.body.position;
    return std::fabs(wrap_angle(std::atan2(-d.x, -d.z) - self_.body.yaw)) <=
           view_half;
}

float BotSenses::reaction_time() const {
    return self_.base().reaction *
           BotTraits::lerp(1.3f, 0.7f, self_.traits.reaction);
}

float BotSenses::spread_rad() const {
    return self_.base().spread *
           BotTraits::lerp(1.4f, 0.6f, self_.traits.accuracy) * pi / 180.0f;
}

void BotSenses::new_face() {
    target_seen_ = -reaction_time();
    aim_.acquire(self_.dice.unit(), spread_rad(), 1.0f);
    chase_for_ = BotTraits::lerp(chase_min, chase_max, self_.traits.aggression);
}

// ---- alerts ----

void BotSenses::hurt(int attacker, DmServer& server) {
    const auto found = server.players().find(attacker);
    if (attacker == self_.id || found == server.players().end()) {
        return;
    }

    hurt_t_ = hurt_wide;
    const bool on_attacker = target_.has_value() && *target_ == attacker;
    if (on_attacker && target_visible_) {
        return;
    }

    // The nearer threat in sight stays the target.
    const Vec3 me = self_.body.position;
    const Vec3 at = found->second.position;
    if (target_.has_value() && target_visible_ &&
        flat(at - me) >= flat(last_seen_ - me)) {
        return;
    }

    if (!on_attacker) {
        new_face();
    }

    chase(attacker, at);
    look_at(at);
}

void BotSenses::chase(int id, const Vec3& at) {
    target_ = id;
    target_visible_ = false;
    last_seen_ = at;
    lost_t_ = 0.0f;
}

void BotSenses::hear(int source, const Vec3& at, NoiseKind kind,
                     missions::VehicleMode vehicle) {
    if (source == self_.id || target_visible_) {
        return;
    }

    const float radius = kind == NoiseKind::Blast ? hear_blast : hear_shot;
    if ((at - self_.body.position).length_squared() > radius * radius) {
        return;
    }

    // The lost target heard again: placed.
    if (target_.has_value() && *target_ == source) {
        last_seen_ = at;
        lost_t_ = 0.0f;
        return;
    }

    // One noise at a time, and a rest after a search that found nobody (a
    // battle elsewhere does not pull it round the map).
    if (target_.has_value() || vehicle != missions::VehicleMode::Foot ||
        curious() || deaf_t_ > 0.0f) {
        return;
    }

    noise_at_ = at;
    noise_t_ = investigate_for;
    look_at(at);
}

void BotSenses::look_at(const Vec3& at) {
    look_at_ = at;
    look_delay_ = reaction_time();
}

void BotSenses::give_up() {
    target_.reset();
    noise_t_ = 0.0f;
    deaf_t_ = investigate_for;
    chase_stuck_ = 0;
}

void BotSenses::chase_stuck() {
    if (++chase_stuck_ >= chase_stuck_max) {
        give_up();
    }
}

bool BotSenses::react(float dt) {
    target_seen_ += dt;
    return target_seen_ >= 0.0f;
}

// ---- the view ----

void BotSenses::face(DmServer& server, const Vec3& want_dir, float dt) {
    float yaw = self_.body.yaw;
    float pitch = 0.0f;
    const DmPlayer* seen = in_sight(server);
    if (seen != nullptr) {
        const weapons::WeaponRecord& record =
            self_.table.weapons[static_cast<std::size_t>(self_.weapon)];
        const weapons::AmmoRecord* ammo = self_.table.ammo_of(record);
        const float speed =
            ammo == nullptr || ammo->family == weapons::AmmoFamily::Hitscan
                ? 0.0f
                : static_cast<float>(record.speed);
        const float drop = ammo != nullptr &&
                                   ammo->family == weapons::AmmoFamily::Gravity
                               ? static_cast<float>(record.lift)
                               : 0.0f;
        std::tie(yaw, pitch) = aim_.track(
            self_.body.eye_position(), BotSelf::eye_of(seen->position), speed,
            drop, dt);
    } else if (look_at_.has_value() && (look_delay_ -= dt) <= 0.0f) {
        const Vec3 d = *look_at_ - self_.body.position;
        yaw = std::atan2(-d.x, -d.z);
        if (std::fabs(wrap_angle(yaw - self_.body.yaw)) < looked_at) {
            look_at_.reset();  // looked: now the way it walks
        }
    } else if (!look_at_.has_value() && want_dir.length_squared() > 0.01f) {
        yaw = std::atan2(-want_dir.x, -want_dir.z);
    }

    const float turn = aim_.turn_rate() * dt;
    self_.body.yaw = wrap_angle(BotAim::toward(self_.body.yaw, yaw, turn));
    self_.body.pitch = std::clamp(
        self_.body.pitch + std::clamp(pitch - self_.body.pitch, -turn, turn),
        -player::PlayerController::pitch_max,
        player::PlayerController::pitch_max);
}

}  // namespace skynet::net
