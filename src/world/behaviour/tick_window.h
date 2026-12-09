#pragma once

// Port of SkyNet.Game/Enemies/TickWindow.cs: DOS's actor sweep, which actors
// run their AI this frame. The play loop asks the collector for every actor
// linked into the map-grid cells (1024 units, index = coordinate >> 10) from
// player - 2 to player + 2 on X and on Z. An actor outside the 5x5 window is
// not run at all: it keeps its state, pose, timers and alert as they were and
// resumes there when the window reaches it again.

#include <cmath>

#include "retroeng/core/math.h"

namespace skynet::behaviour {

class TickWindow {
public:
    /// A map-grid cell, units.
    static constexpr float cell = 1024.0f;
    /// Cells either side of the player's cell (5 >> 1).
    static constexpr int reach = 2;

    /// ROBOT AI IMPROVED's activation scale. DOS's cells reach 2 to 3 cells
    /// from the player (2.5 on average); IMPROVED also wakes an actor within
    /// 1.25 x 2.5 cells (3200 units) on each axis.
    static constexpr float improved_scale = 1.25f;
    /// IMPROVED's reach on each axis, units.
    static constexpr float improved_reach =
        (static_cast<float>(reach) + 0.5f) * cell * improved_scale;

    /// The grid cell of a DOS coordinate (arithmetic shift by 10).
    static int cell_of(float dos) {
        return static_cast<int>(std::floor(dos / cell));
    }

    /// The cell column (X) of a port position.
    static int cell_x(const retroeng::Vec3& at) { return cell_of(at.x); }

    /// The cell row (DOS Z = -port Z) of a port position.
    static int cell_z(const retroeng::Vec3& at) { return cell_of(-at.z); }

    /// The actor at `actor` is in the window around `player`.
    static bool contains(const retroeng::Vec3& actor,
                         const retroeng::Vec3& player) {
        return std::abs(cell_x(actor) - cell_x(player)) <= reach &&
               std::abs(cell_z(actor) - cell_z(player)) <= reach;
    }

    /// IMPROVED's window: DOS's cells, or within `improved_reach` on both
    /// axes.
    static bool contains_improved(const retroeng::Vec3& actor,
                                  const retroeng::Vec3& player) {
        return contains(actor, player) ||
               (std::abs(actor.x - player.x) <= improved_reach &&
                std::abs(actor.z - player.z) <= improved_reach);
    }
};

}  // namespace skynet::behaviour
