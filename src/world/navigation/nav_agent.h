#pragma once

// Port of SkyNet.Game/Navigation/NavAgent.cs: the body a nav mesh is baked for
// (one mesh per agent type: soldier, jeep, a robot's walker) and how fine it is
// baked.

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"

namespace skynet::navigation {

using retroeng::Vec2;

/// The body a nav mesh is baked for: one mesh per agent type (soldier, jeep).
/// Lengths in world units; `step_height` is the tallest ledge it walks up.
struct NavAgent {
    float radius = 0.0f;
    float height = 0.0f;
    float step_height = 0.0f;
    float max_slope_degrees = 0.0f;
    /// The highest drop off a ledge the bake links as a one-way jump down (0:
    /// none, the robots); the drop must land on the mesh.
    float max_drop = 0.0f;

    bool operator==(const NavAgent& other) const {
        return radius == other.radius && height == other.height &&
               step_height == other.step_height &&
               max_slope_degrees == other.max_slope_degrees &&
               max_drop == other.max_drop;
    }
    bool operator!=(const NavAgent& other) const { return !(*this == other); }
};

/// How fine a nav mesh is baked: voxel width and height in world units, and the
/// part of the world it covers on X and Z (`area_min`-`area_max`; none: all). An
/// outdoor map is a 65 536 u square; an arena plays in a tenth of it.
///
/// Only the tiles within `reach` of one of `spots` are baked (the robots'
/// starts: a whole outdoor map takes seconds); `spots_set` false: every tile of
/// the area.
struct NavBuild {
    float cell_size = 8.0f;
    float cell_height = 4.0f;
    std::optional<Vec2> area_min{};
    std::optional<Vec2> area_max{};
    std::vector<Vec2> spots{};
    bool spots_set = false;
    float reach = 0.0f;

    /// These cells over the tiles within `reach` of `spots` (the area is their
    /// box and the reach).
    NavBuild around(const std::vector<Vec2>& spots_, float reach_) const {
        NavBuild out = *this;
        out.spots = spots_;
        out.spots_set = true;
        out.reach = reach_;
        if (spots_.empty()) {
            return out;
        }

        float low_x = spots_.front().x;
        float high_x = low_x;
        float low_z = spots_.front().y;
        float high_z = low_z;
        for (const Vec2& spot : spots_) {
            low_x = std::min(low_x, spot.x);
            high_x = std::max(high_x, spot.x);
            low_z = std::min(low_z, spot.y);
            high_z = std::max(high_z, spot.y);
        }

        out.area_min = Vec2{low_x - reach_, low_z - reach_};
        out.area_max = Vec2{high_x + reach_, high_z + reach_};
        return out;
    }

    // Spots by value: a cached mesh is fresh only for the same spots.
    bool operator==(const NavBuild& other) const {
        return cell_size == other.cell_size &&
               cell_height == other.cell_height &&
               area_min == other.area_min && area_max == other.area_max &&
               spots_set == other.spots_set && reach == other.reach &&
               spots == other.spots;
    }
    bool operator!=(const NavBuild& other) const { return !(*this == other); }
};

/// What NavQuery::find_path found.
enum class PathResult {
    /// No mesh under either end.
    None,
    /// The goal is cut off: the corners lead to the nearest reachable point.
    Partial,
    /// The whole way.
    Found,
};

}  // namespace skynet::navigation
