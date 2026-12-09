#pragma once

// Port of SkyNet.Game/Enhanced/LightGather.cs: the frame's point lights for
// the renderer, everything the level and the weapons give, those that can
// reach the view kept, the most important first, up to a budget. The cluster
// grid lights the first ClusterGrid::max_lights and keeps the first
// max_per_cluster of each froxel in input order, so the order is the choice:
//
//   importance = energy * max colour / max(distance to the eye, min_distance)
//   dropped: no energy, no range, or its sphere wholly past `reach` from the eye
//
// Presentation only: nothing here feeds the simulation.

#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/lights.h"
#include "retroeng/render/point_light.h"

namespace skynet::enhanced {

using retroeng::Vec3;
using retroeng::render::PointLight;

class LightGather {
public:
    /// Nearer than this a light ranks as if this far (an explosion in the face
    /// doesn't outrank every lamp by a thousandfold).
    static constexpr float min_distance = 50.0f;

    /// The list the frame's lights are added to (cleared by begin()).
    std::vector<PointLight>& all() { return all_; }
    const std::vector<PointLight>& all() const { return all_; }

    /// The lights handed to the renderer by the last finish().
    const std::vector<PointLight>& lights() const { return lights_; }

    /// Lights the last finish() left out past the budget.
    int over_budget() const { return over_budget_; }

    void begin() { all_.clear(); }

    /// A light's rank for an eye at `eye`.
    static float importance(const PointLight& light, const Vec3& eye);

    /// Sorts the gathered lights by importance for `eye`, drops those that
    /// can't reach within `reach` of it, keeps at most `budget` (and
    /// ClusterGrid::max_lights), and returns them.
    const std::vector<PointLight>& finish(
        const Vec3& eye, float reach,
        int budget = retroeng::render::ClusterGrid::max_lights);

private:
    std::vector<PointLight> all_;
    std::vector<PointLight> lights_;
    int over_budget_ = 0;
};

}  // namespace skynet::enhanced
