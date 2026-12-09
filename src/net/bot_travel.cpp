#include "net/bot_travel.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>

#include "net/bot_math.h"

namespace skynet::net {

namespace {

using bot_math::flat;

/// A partial path ending this far from its goal: unreachable.
constexpr float partial_slack = 150.0f;
/// Floor probes along a climbing leg.
constexpr int leg_samples = 10;
/// A rising leg's line may run this far over the floor (stairs, a ramp's
/// kink).
constexpr float rise_gap = 65.0f;
/// New paths asked a goal at most; polygons a bot blocks at most (they are the
/// map's).
constexpr int max_detours = 3;
constexpr std::size_t max_blocked = 32;

}  // namespace

float BotTravel::straight(const Vec3& to) const {
    return flat(to - self_.body.position) /
           player::PlayerController::run_speed;
}

float BotTravel::time(const Vec3& to, Reach& reach) {
    const Vec3 p = self_.body.position;
    navigation::NavQuery* nav = path_.query();
    reach = Reach::Yes;
    if (nav == nullptr) {
        return straight(to);
    }

    // A leg it cannot climb blocks the polygon it crosses for good, and the
    // path is asked again (the way round: a ramp, the roofs and a drop).
    for (int tries = 0; tries <= max_detours; tries++) {
        if (pick_nodes_ >= pick_nodes) {
            reach = Reach::Unknown;
            return std::numeric_limits<float>::max();
        }

        const navigation::PathResult found = nav->find_path(
            p, to, probe_, &path_.blocked(), pick_nodes - pick_nodes_);
        pick_nodes_ += nav->nodes();
        most_nodes_ = std::max(most_nodes_, pick_nodes_);
        searches_++;
        if (nav->out_of_nodes()) {
            reach = Reach::Unknown;
            return std::numeric_limits<float>::max();
        }

        if (found == navigation::PathResult::None || probe_.empty() ||
            (found == navigation::PathResult::Partial &&
             flat(probe_.back() - to) > partial_slack)) {
            break;
        }

        const int bad = bad_leg();
        if (bad < 0) {
            float length = flat(probe_[0] - p);
            for (std::size_t i = 1; i < probe_.size(); i++) {
                length += flat(probe_[i] - probe_[i - 1]);
            }

            return length / player::PlayerController::run_speed;
        }

        if (!block(bad)) {
            break;
        }
    }

    cut_++;
    reach = Reach::Cut;
    return std::numeric_limits<float>::max();
}

bool BotTravel::block(int bad) {
    // The polygon the leg crosses, not the floor it starts or ends on.
    navigation::NavQuery* nav = path_.query();
    std::vector<std::uint64_t>& blocked = path_.blocked();
    const Vec3 a = probe_[static_cast<std::size_t>(bad - 1)];
    const Vec3 b = probe_[static_cast<std::size_t>(bad)];
    Vec3 on_mesh;
    const std::uint64_t poly =
        nav->poly_at(retroeng::lerp(a, b, 0.5f), on_mesh);
    const bool ends =
        poly == nav->poly_at(a, on_mesh) || poly == nav->poly_at(b, on_mesh);
    if (ends || poly == 0 || blocked.size() >= max_blocked ||
        std::find(blocked.begin(), blocked.end(), poly) != blocked.end()) {
        return false;
    }

    blocked.push_back(poly);
    return true;
}

int BotTravel::bad_leg() const {
    for (std::size_t i = 1; i < probe_.size(); i++) {
        if (!climbable(probe_[i - 1], probe_[i])) {
            return static_cast<int>(i);
        }
    }

    return -1;
}

bool BotTravel::climbable(const Vec3& a, const Vec3& b) const {
    // A leg that rises more than a step has floor under it all the way (a
    // ramp, stairs): on MAP.605 the mesh joins the street to the overpass the
    // HKs park on with legs that run 90-170 over the street, no way up.
    constexpr float step = player::PlayerController::step_height;
    const navigation::NavQuery* nav = path_.query();

    // Down more than a step: only off a baked drop link (it lands unhurt on
    // the mesh). Up a step: walked.
    if (b.y - a.y <= step) {
        return a.y - b.y <= step || (nav != nullptr && nav->is_link(a, b));
    }

    // Up past a step: a climb link, or floor under the line all the way (a
    // ramp, stairs).
    if (nav != nullptr && nav->is_link(a, b)) {
        return true;
    }

    for (int k = 1; k < leg_samples; k++) {
        const Vec3 q = retroeng::lerp(
            a, b, static_cast<float>(k) / static_cast<float>(leg_samples));
        // From just over the line down: a deck over the street is above the
        // probe, not under it.
        const float reach = BotSelf::knee_height + step;
        retroeng::physics::Hit floor;
        if (!self_.world.raycast(q + Vec3{0.0f, BotSelf::knee_height, 0.0f},
                                 -Vec3::unit_y(), reach, floor) ||
            q.y - floor.point.y > rise_gap) {
            return false;
        }
    }

    return true;
}

}  // namespace skynet::net
