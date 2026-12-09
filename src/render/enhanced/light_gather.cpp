#include "render/enhanced/light_gather.h"

#include <algorithm>
#include <cmath>

namespace skynet::enhanced {

float LightGather::importance(const PointLight& light, const Vec3& eye) {
    const float brightest =
        std::max(light.colour.x, std::max(light.colour.y, light.colour.z));
    return light.energy * brightest /
           std::max((light.position - eye).length(), min_distance);
}

const std::vector<PointLight>& LightGather::finish(const Vec3& eye, float reach,
                                                   int budget) {
    std::vector<PointLight> kept;
    kept.reserve(all_.size());
    for (const PointLight& light : all_) {
        if (!(light.energy > 0.0f) || !(light.range > 0.0f) ||
            (light.position - eye).length() - light.range > reach) {
            continue;
        }
        kept.push_back(light);
    }

    // Most important first. C#'s Array.Sort is not stable; this one is, so the
    // lights added in the same order come out in the same order for equal
    // importance (the input order decides a froxel's keep).
    std::stable_sort(
        kept.begin(), kept.end(),
        [&eye](const PointLight& a, const PointLight& b) {
            return importance(a, eye) > importance(b, eye);
        });

    const int limit =
        std::min(static_cast<int>(kept.size()),
                 std::min(std::max(budget, 0),
                          retroeng::render::ClusterGrid::max_lights));
    over_budget_ = static_cast<int>(kept.size()) - limit;
    lights_.assign(kept.begin(), kept.begin() + limit);
    return lights_;
}

}  // namespace skynet::enhanced
