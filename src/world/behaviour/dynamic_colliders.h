#pragma once

// Port of SkyNet.Game/Behaviour/DynamicColliders.cs: the colliders of the
// entities that move or break, out of the static grid. Each body keeps its
// triangles per stage where the map placed them (owner = the record's file
// offset) and is gathered through its current pose. Bodies are few (dozens),
// so a box test per body is enough.

#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/physics/primitives.h"

namespace skynet::behaviour {

/// Where a movable or breakable entity is drawn and collides now: `delta`
/// moves its geometry from where the map placed it, `stage` picks the
/// TRANSFRM.PRS stage mesh, `visible` / `solid` are false once it is gone.
struct EntityPose {
    retroeng::Mat4 delta = retroeng::Mat4::identity();
    int stage = 0;
    bool visible = true;
    bool solid = true;

    /// Identity, stage 0, shown and solid.
    static const EntityPose& rest();
};

/// Answers the pose of an entity by its MAP file offset (the level draws from
/// it).
class EntityPoses {
public:
    virtual ~EntityPoses() = default;

    virtual bool try_get_pose(int offset, EntityPose& pose) const = 0;

    /// The pose drawn `alpha` between the last two ticks (render interpolation;
    /// default: the tick's own, which is what the collision wants).
    virtual bool try_get_pose(int offset, float alpha, EntityPose& pose) const {
        (void)alpha;
        return try_get_pose(offset, pose);
    }
};

class DynamicColliders : public retroeng::physics::TriangleSource {
public:
    explicit DynamicColliders(const EntityPoses* poses = nullptr)
        : poses_(poses) {}

    int count() const { return static_cast<int>(bodies_.size()); }

    retroeng::physics::Box bounds() const override;

    /// Adds a body: one triangle list per stage (stage 0 = intact), placed in
    /// level axes.
    void add(int owner,
             std::vector<std::vector<retroeng::physics::Triangle>> stages);

    void gather(const retroeng::physics::Box& box,
                std::vector<retroeng::physics::Triangle>& into) const override;

    /// The box around the eight corners of `b` moved by `m`.
    static retroeng::physics::Box transform(
        const retroeng::physics::Box& b, const retroeng::Mat4& m);

private:
    struct Body {
        int owner = 0;
        std::vector<std::vector<retroeng::physics::Triangle>> stages;
        std::vector<retroeng::physics::Box> bounds;
    };

    static retroeng::physics::Box bounds_of(
        const std::vector<retroeng::physics::Triangle>& tris);

    std::vector<Body> bodies_;
    const EntityPoses* poses_ = nullptr;
};

}  // namespace skynet::behaviour
