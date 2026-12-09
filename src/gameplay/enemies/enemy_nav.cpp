// Port of SkyNet.Game/Enemies/Enemy.Nav.cs: ROBOT AI IMPROVED's paths. A walker
// with a nav mesh (RobotNav, the map's) heads for the next corner of its path to
// the goal instead of the goal itself; the walk (probes, following, backing off)
// stays as it is, so it still copes with what the mesh does not hold (doors,
// other robots). No mesh, off it, no path or past a partial path's end: straight
// at the goal.
//
//   robot --> c1 --> c2 --> goal      repath: goal moved, every repath_every,
//                                     off the leg, stuck

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

#include "gameplay/enemies/enemy.h"
#include "gameplay/enemies/robot_nav.h"
#include "gameplay/navigation/nav_agents.h"
#include "world/navigation/nav_query.h"

namespace skynet::enemies {

namespace {

/// A corner this near (flat, plus the body's radius) is passed.
constexpr float corner_reached = 24.0f;
/// A goal moved this far, or the robot this far off its leg, asks for a new
/// path.
constexpr float repath_moved = 100.0f;
constexpr float off_path = 120.0f;
constexpr float repath_every = 1.5f;
/// The path's start snapped further than this (body radii across, units up)
/// from the feet: the robot is off the mesh.
constexpr float off_mesh_radii = 3.0f;
constexpr float off_mesh_up = 64.0f;

}  // namespace

const navigation::NavAgent* Enemy::nav_body() const {
    if (is_flying_ || is_stationary_ || on_path_ ||
        (state() != 7 && state() != 13)) {
        return nullptr;
    }

    if (terminator()) {
        return &navigation::nav_agents::terminator();
    }
    return spacing() <= small_spacing ? &navigation::nav_agents::walker()
                                      : &navigation::nav_agents::big_walker();
}

std::vector<retroeng::Vec3> Enemy::nav_path() const {
    if (nav_corner_ >= static_cast<int>(nav_corners_.size())) {
        return {};
    }
    return std::vector<retroeng::Vec3>(
        nav_corners_.begin() + nav_corner_, nav_corners_.end());
}

Enemy::NavStep Enemy::steer(const retroeng::Vec3& goal, float dt,
                            retroeng::Vec3& corner, float& left) {
    left = 0.0f;
    corner = goal;

    const navigation::NavAgent* body = nav_body();
    const RobotNav* nav = ctx_ != nullptr ? ctx_->nav() : nullptr;
    if (body == nullptr || nav == nullptr) {
        return NavStep::Straight;
    }

    navigation::NavQuery* query = nav->query_for(*body);
    if (query == nullptr) {
        return NavStep::Straight;
    }

    const retroeng::Vec3 feet = position_ + retroeng::Vec3{0.0f, foot_offset_,
                                                           0.0f};
    repath_t_ -= dt;
    if (!nav_to_ || flat(*nav_to_ - goal).length() > repath_moved ||
        (repath_t_ <= 0.0f && stale(*nav_to_, goal)) || off_leg(feet)) {
        plan(*query, *body, feet, goal);
    }

    const float reached = corner_reached + body->radius;
    while (nav_corner_ < static_cast<int>(nav_corners_.size()) &&
           flat(nav_corners_[static_cast<std::size_t>(nav_corner_)] - feet)
                   .length() < reached) {
        ++nav_corner_;
    }

    if (nav_corner_ >= static_cast<int>(nav_corners_.size())) {
        return nav_result_ == navigation::PathResult::Partial &&
                       !nav_corners_.empty()
                   ? NavStep::Hold
                   : NavStep::Straight;
    }

    retroeng::Vec3 at = feet;
    for (std::size_t i = static_cast<std::size_t>(nav_corner_);
         i < nav_corners_.size(); ++i) {
        left += flat(nav_corners_[i] - at).length();
        at = nav_corners_[i];
    }

    corner = nav_corners_[static_cast<std::size_t>(nav_corner_)];
    return NavStep::Corner;
}

void Enemy::plan(navigation::NavQuery& nav,
                 const navigation::NavAgent& body,
                 const retroeng::Vec3& feet, const retroeng::Vec3& goal) {
    nav_to_ = goal;
    repath_t_ = repath_every;
    nav_corner_ = 1;
    nav_result_ = nav.find_path(feet, goal, nav_corners_);
    if (nav_result_ == navigation::PathResult::None || nav_corners_.empty()) {
        return;
    }

    const retroeng::Vec3& start = nav_corners_.front();
    if (flat(start - feet).length() > body.radius * off_mesh_radii ||
        std::fabs(start.y - feet.y) > off_mesh_up) {
        nav_corners_.clear();
    }
}

bool Enemy::stale(const retroeng::Vec3& old,
                  const retroeng::Vec3& goal) const {
    return nav_corners_.empty() ||
           (old != goal && nav_result_ != navigation::PathResult::Partial);
}

bool Enemy::off_leg(const retroeng::Vec3& feet) const {
    if (nav_corner_ == 0 ||
        nav_corner_ >= static_cast<int>(nav_corners_.size())) {
        return false;
    }

    const retroeng::Vec3& a =
        nav_corners_[static_cast<std::size_t>(nav_corner_ - 1)];
    const retroeng::Vec3& b =
        nav_corners_[static_cast<std::size_t>(nav_corner_)];
    const retroeng::Vec2 ab{b.x - a.x, b.z - a.z};
    const retroeng::Vec2 ap{feet.x - a.x, feet.z - a.z};
    const float length_squared =
        ab.x * ab.x + ab.y * ab.y;
    const float t = length_squared > 1.0f
                        ? std::clamp((ap.x * ab.x + ap.y * ab.y) /
                                         length_squared,
                                     0.0f, 1.0f)
                        : 0.0f;
    const retroeng::Vec2 miss{ap.x - ab.x * t, ap.y - ab.y * t};
    return std::sqrt(miss.x * miss.x + miss.y * miss.y) > off_path;
}

}  // namespace skynet::enemies
