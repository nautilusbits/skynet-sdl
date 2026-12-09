#include "net/bot_path.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

#include "gameplay/navigation/nav_agents.h"
#include "gameplay/player/player_controller.h"
#include "net/bot_math.h"

namespace skynet::net {

namespace {

using bot_math::flat;

/// A nav path's corner this near (flat) is passed; a goal moved this far, or
/// the bot this far off its leg, asks for a new path; one is asked for this
/// often at least (s).
constexpr float corner_reached = 40.0f;
/// ...and no higher over the feet than this: a spiral stair's next turn lies
/// right over the last one, and a turn skipped walks the bot off the flight's
/// side (one below is passed: the bot falls to it, or stands on a prop over
/// it).
constexpr float corner_rise = player::PlayerController::step_height / 2.0f;
constexpr float repath_moved = 100.0f;
constexpr float off_path = 120.0f;
constexpr float repath_every = 1.5f;
/// A landing farther than this from its ledge is jumped to (a walk off falls
/// short); a jump's rise (DOS 177 x 177 / 2 x 392) must still land unhurt.
constexpr float walk_off_reach = 100.0f;
constexpr float jump_rise = player::PlayerController::jump_speed *
                            player::PlayerController::jump_speed /
                            (2.0f * player::PlayerController::gravity);

}  // namespace

BotPath::BotPath(const BotSelf& self,
                 std::shared_ptr<const navigation::NavMesh> nav)
    : self_(self) {
    if (nav) {
        nav_ = std::make_unique<navigation::NavQuery>(std::move(nav));
    }
}

std::vector<Vec3> BotPath::ahead() const {
    if (corner_ >= static_cast<int>(corners_.size())) {
        return {};
    }
    return std::vector<Vec3>(corners_.begin() + corner_, corners_.end());
}

void BotPath::forget() {
    path_to_.reset();
    corners_.clear();
    corner_ = 0;
    repath_t_ = 0.0f;
}

Vec3 BotPath::toward(const Vec3& dest, float dt) {
    const Vec3 p = self_.body.position;
    const Vec3 aim_at = nav_ != nullptr ? next_corner(dest, dt) : dest;
    Vec3 to = aim_at - p;
    to.y = 0.0f;
    return to.length() > 1.0f ? to.normalized() : Vec3{0.0f, 0.0f, 0.0f};
}

Vec3 BotPath::next_corner(const Vec3& dest, float dt) {
    const Vec3 p = self_.body.position;
    repath_t_ -= dt;
    const bool moved =
        !path_to_.has_value() || flat(*path_to_ - dest) > repath_moved;
    // Not in the air: a drop is followed to its landing before a new plan.
    const bool plan = moved || repath_t_ <= 0.0f || off_leg(p);
    if (plan && (self_.body.on_floor() || !path_to_.has_value())) {
        nav_->find_path(p, dest, corners_, &blocked_, walk_nodes);
        path_to_ = dest;
        corner_ = 0;
        repath_t_ = repath_every;
    }

    while (corner_ < static_cast<int>(corners_.size()) &&
           flat(corners_[static_cast<std::size_t>(corner_)] - p) <
               corner_reached &&
           !overhead(p)) {
        ++corner_;
    }

    return corner_ < static_cast<int>(corners_.size())
               ? corners_[static_cast<std::size_t>(corner_)]
               : dest;
}

bool BotPath::overhead(const Vec3& p) const {
    // Passed: the path's start (snapped maybe onto a flight over the bot), a
    // climb link's top (walking on steps the body up onto it), a corner the
    // bot is under (off the flight: on its way back).
    const Vec3& next = corners_[static_cast<std::size_t>(corner_)];
    if (corner_ == 0 || next.y - p.y < corner_rise) {
        return false;
    }

    const Vec3& last = corners_[static_cast<std::size_t>(corner_ - 1)];
    return last.y - p.y < corner_rise && !nav_->is_link(last, next);
}

bool BotPath::climbing() const {
    if (nav_ == nullptr || corner_ < 1 ||
        corner_ >= static_cast<int>(corners_.size())) {
        return false;
    }

    const Vec3& from = corners_[static_cast<std::size_t>(corner_ - 1)];
    const Vec3& to = corners_[static_cast<std::size_t>(corner_)];
    return to.y - from.y > BotSelf::knee_height && nav_->is_link(from, to);
}

bool BotPath::jump_off() const {
    if (corner_ < 1 || corner_ >= static_cast<int>(corners_.size())) {
        return false;
    }

    const Vec3& edge = corners_[static_cast<std::size_t>(corner_ - 1)];
    const Vec3& land = corners_[static_cast<std::size_t>(corner_)];
    if (edge.y - land.y <= player::PlayerController::step_height) {
        return false;  // no drop: walked
    }

    const bool high =
        edge.y - land.y + jump_rise <= navigation::nav_agents::safe_drop();
    return high && flat(land - edge) > walk_off_reach &&
           flat(edge - self_.body.position) < corner_reached * 1.5f;
}

bool BotPath::off_leg(const Vec3& p) const {
    if (corner_ == 0 || corner_ >= static_cast<int>(corners_.size())) {
        return false;
    }

    const Vec3& a = corners_[static_cast<std::size_t>(corner_ - 1)];
    const Vec3& b = corners_[static_cast<std::size_t>(corner_)];
    const float ab_x = b.x - a.x;
    const float ab_z = b.z - a.z;
    const float ap_x = p.x - a.x;
    const float ap_z = p.z - a.z;
    const float length_squared = ab_x * ab_x + ab_z * ab_z;
    const float t = length_squared > 1.0f
                        ? std::clamp((ap_x * ab_x + ap_z * ab_z) /
                                         length_squared,
                                     0.0f, 1.0f)
                        : 0.0f;
    const float miss_x = ap_x - ab_x * t;
    const float miss_z = ap_z - ab_z * t;
    return std::hypot(miss_x, miss_z) > off_path;
}

}  // namespace skynet::net
