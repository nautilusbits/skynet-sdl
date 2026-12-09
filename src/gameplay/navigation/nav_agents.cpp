// Port of SkyNet.Game/Navigation/NavAgents.cs: the game's agent types (see
// nav_agents.h).

#include "gameplay/navigation/nav_agents.h"

#include <cmath>

#include "gameplay/enemies/enemy.h"
#include "gameplay/player/player_controller.h"

namespace skynet::navigation::nav_agents {

namespace {

constexpr float pi = 3.14159265358979323846f;

float degrees(float radians) { return radians * 180.0f / pi; }

}  // namespace

const NavAgent& soldier() {
    static const NavAgent agent{
        player::PlayerController::body_radius,
        player::PlayerController::body_height,
        player::PlayerController::step_height,
        player::PlayerController::foot_max_slope_degrees};
    return agent;
}

const NavAgent& bot() {
    static const NavAgent agent{bot_radius, bot_height,
                                player::PlayerController::step_height,
                                player::PlayerController::foot_max_slope_degrees,
                                safe_drop()};
    return agent;
}

float safe_drop() {
    constexpr float speed = player::PlayerController::fall_safe_speed;
    constexpr float spare = 10.0f;
    return speed * speed / (2.0f * player::PlayerController::gravity) - spare;
}

const NavBuild& soldier_cells() {
    static const NavBuild cells{8.0f, 4.0f};
    return cells;
}

const NavAgent& jeep() {
    // The hull's half width and a margin for its turns, a low step (a ledge
    // stalls it on the slope it makes) and a gentle slope (uphill pulls back
    // 1148 sin of it).
    static const NavAgent agent{80.0f, 120.0f, 16.0f, 35.0f};
    return agent;
}

const NavBuild& jeep_cells() {
    static const NavBuild cells{16.0f, 4.0f};
    return cells;
}

const NavAgent& walker() {
    static const NavAgent agent{16.0f, 60.0f, enemies::Enemy::step_other,
                                degrees(enemies::Enemy::slope_other)};
    return agent;
}

const NavAgent& terminator() {
    static const NavAgent agent{20.0f, 64.0f, enemies::Enemy::step_terminator,
                                degrees(enemies::Enemy::slope_terminator)};
    return agent;
}

const NavAgent& big_walker() {
    static const NavAgent agent{64.0f, 110.0f, enemies::Enemy::step_other,
                                degrees(enemies::Enemy::slope_other)};
    return agent;
}

const NavBuild& big_cells() {
    static const NavBuild cells{16.0f, 4.0f};
    return cells;
}

}  // namespace skynet::navigation::nav_agents
