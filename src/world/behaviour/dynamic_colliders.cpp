#include "world/behaviour/dynamic_colliders.h"

#include <algorithm>
#include <utility>

namespace skynet::behaviour {

using retroeng::Mat4;
using retroeng::Vec3;
using retroeng::physics::Box;
using retroeng::physics::Triangle;

const EntityPose& EntityPose::rest() {
    static const EntityPose pose{};
    return pose;
}

Box DynamicColliders::bounds() const {
    Box box = Box::empty();
    for (const Body& body : bodies_) {
        for (const Box& stage : body.bounds) {
            box = box.union_with(stage);
        }
    }
    return box;
}

void DynamicColliders::add(
    int owner, std::vector<std::vector<retroeng::physics::Triangle>> stages) {
    Body body;
    body.owner = owner;
    body.stages = std::move(stages);
    body.bounds.reserve(body.stages.size());
    for (const auto& tris : body.stages) {
        body.bounds.push_back(bounds_of(tris));
    }
    bodies_.push_back(std::move(body));
}

void DynamicColliders::gather(
    const Box& box, std::vector<retroeng::physics::Triangle>& into) const {
    for (const Body& body : bodies_) {
        EntityPose pose = EntityPose::rest();
        if (poses_ != nullptr) {
            poses_->try_get_pose(body.owner, pose);
        }

        if (!pose.solid || body.stages.empty()) {
            continue;
        }

        const int stage = std::clamp(pose.stage, 0,
                                     static_cast<int>(body.stages.size()) - 1);
        const std::vector<Triangle>& tris = body.stages[stage];
        if (pose.delta == Mat4::identity()) {
            if (!body.bounds[stage].overlaps(box)) {
                continue;
            }

            for (const Triangle& t : tris) {
                if (Box{t.min(), t.max()}.overlaps(box)) {
                    into.push_back(t);
                }
            }
            continue;
        }

        if (!transform(body.bounds[stage], pose.delta).overlaps(box)) {
            continue;
        }

        for (const Triangle& t : tris) {
            const Triangle moved{pose.delta.transform_point(t.a),
                                 pose.delta.transform_point(t.b),
                                 pose.delta.transform_point(t.c), t.owner};
            if (Box{moved.min(), moved.max()}.overlaps(box)) {
                into.push_back(moved);
            }
        }
    }
}

Box DynamicColliders::bounds_of(
    const std::vector<retroeng::physics::Triangle>& tris) {
    Box box = Box::empty();
    for (const Triangle& t : tris) {
        box = box.include(t.a).include(t.b).include(t.c);
    }
    return box;
}

Box DynamicColliders::transform(const Box& b, const Mat4& m) {
    if (b.is_empty()) {
        return b;
    }

    Box out = Box::empty();
    for (int i = 0; i < 8; ++i) {
        const Vec3 corner{(i & 1) != 0 ? b.max.x : b.min.x,
                          (i & 2) != 0 ? b.max.y : b.min.y,
                          (i & 4) != 0 ? b.max.z : b.min.z};
        out = out.include(m.transform_point(corner));
    }
    return out;
}

}  // namespace skynet::behaviour
