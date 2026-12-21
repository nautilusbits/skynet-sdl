#pragma once

// The game's lines of the debug overlay, after the engine's (OverlayText):
// the soldier, the robots, the mission's objectives and the pointer.
//
//   MAP.210 mission 1 Playing; feet 1200 64 -3400; yaw 90 pitch 0
//   on foot; health 1000, armour 0 %
//   robots 12 alive, 3 dead, 2 waiting; path vehicles 1 moving, 0 finished of 3
//   draws/triangles: scene 120/7000, shadows 300/21000, HUD 40/1800, post 6/12
//   mission 1: objectives 5, done 2, left 3
//     [M2] Destroy the radar dish.
//   > [M2] @1a2b3 act 27 <- switch @1a000 act 2C trigger  1234 u

#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/core/overlay_text.h"
#include "retroeng/render/view.h"

namespace skynet::devtools {

/// Where the soldier is and what he rides.
struct PlayerSample {
    int map = 0;
    int mission = 0;
    std::string phase;
    retroeng::Vec3 feet;
    float yaw_degrees = 0.0f;
    float pitch_degrees = 0.0f;
    bool noclip = false;
    std::string vehicle;
    float health = 0.0f;
    float armour = 0.0f;
    std::string view;
};

/// The map's robots and its marker-path vehicles.
struct RobotSample {
    int alive = 0;
    int dead = 0;
    int waiting = 0;
    int path_moving = 0;
    int path_finished = 0;
    int path_total = 0;
};

/// The mission's counter as the overlay shows it, and the pointer to the next
/// objective.
struct ObjectiveReport {
    int mission = 0;
    int total = 0;
    int left = 0;
    bool complete = false;
    bool failed = false;
    std::vector<std::string> pending;
    std::optional<retroeng::devtools::OverlayTarget> target;
    std::string note;

    int done() const { return total - left; }

    static ObjectiveReport none() { return ObjectiveReport{}; }
};

class GameLines {
public:
    /// Every part's lines, as the overlay shows them.
    static std::vector<std::string> lines(const PlayerSample& p,
                                          const RobotSample& r,
                                          const ObjectiveReport& o);

    static std::vector<std::string> player(const PlayerSample& p);
    static std::string robots(const RobotSample& r);

    /// The last frame's draw calls and triangles by pass group.
    static std::string passes(const retroeng::render::RenderStats& s);

    /// The counter, the entries still to come, the pointer and its note.
    static std::vector<std::string> objectives(const ObjectiveReport& o);
};

}  // namespace skynet::devtools
