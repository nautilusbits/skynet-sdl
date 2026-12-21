#include "ui/devtools/game_lines.h"

#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

namespace skynet::devtools {

namespace {

/// The "0" format: no decimals, half away from zero.
std::string rounded(double value) {
    return std::to_string(static_cast<long long>(std::llround(value)));
}

}  // namespace

std::vector<std::string> GameLines::lines(const PlayerSample& p,
                                          const RobotSample& r,
                                          const ObjectiveReport& o) {
    std::vector<std::string> lines = player(p);
    lines.push_back(robots(r));
    const std::vector<std::string> mission = objectives(o);
    lines.insert(lines.end(), mission.begin(), mission.end());
    return lines;
}

std::vector<std::string> GameLines::player(const PlayerSample& p) {
    std::string first = "MAP.";
    {
        std::ostringstream number;
        number.imbue(std::locale::classic());
        number << std::setw(3) << std::setfill('0') << p.map;
        first += number.str();
    }
    first += " mission " +
             (p.mission > 0 ? std::to_string(p.mission) : std::string("-")) +
             " " + p.phase + "; feet " + rounded(p.feet.x) + " " +
             rounded(p.feet.y) + " " + rounded(p.feet.z) + "; yaw " +
             rounded(p.yaw_degrees) + " pitch " + rounded(p.pitch_degrees);
    if (!p.view.empty()) {
        first += "; " + p.view;
    }

    std::string second = p.vehicle + "; health " + rounded(p.health) +
                         ", armour " +
                         rounded(static_cast<double>(p.armour) * 100.0) + " %";
    if (p.noclip) {
        second += "; noclip";
    }

    return {first, second};
}

std::string GameLines::robots(const RobotSample& r) {
    return "robots " + std::to_string(r.alive) + " alive, " +
           std::to_string(r.dead) + " dead, " + std::to_string(r.waiting) +
           " waiting; path vehicles " + std::to_string(r.path_moving) +
           " moving, " + std::to_string(r.path_finished) + " finished of " +
           std::to_string(r.path_total);
}

std::string GameLines::passes(const retroeng::render::RenderStats& s) {
    const auto pair = [](const retroeng::render::PassCounts& c) {
        return std::to_string(c.draw_calls) + "/" +
               std::to_string(c.triangles);
    };
    return "draws/triangles: scene " + pair(s.scene) + ", shadows " +
           pair(s.shadows) + ", HUD " + pair(s.canvas) + ", post " +
           pair(s.post);
}

std::vector<std::string> GameLines::objectives(const ObjectiveReport& o) {
    if (o.mission <= 0) {
        return {"no mission"};
    }

    std::vector<std::string> lines{
        "mission " + std::to_string(o.mission) + ": objectives " +
            std::to_string(o.total) + ", done " + std::to_string(o.done()) +
            ", left " + std::to_string(o.left) +
            (o.complete ? ", complete" : "") + (o.failed ? ", failed" : "")};

    for (const std::string& pending : o.pending) {
        lines.push_back("  " + pending);
    }
    if (o.target) {
        lines.push_back(
            retroeng::devtools::OverlayText::pointer(*o.target));
    }

    if (!o.note.empty()) {
        lines.push_back(o.note);
    }

    return lines;
}

}  // namespace skynet::devtools
