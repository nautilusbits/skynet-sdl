#pragma once

// Port of SkyNet.Game/Enemies/RobotColliders.cs: the live robots as solid
// geometry for the soldier alone. SKYNET.EXE v1.01 makes every robot segment a
// variant-1 map record (0x129a9d -> 0x13996e); the player's move (0x12b18c)
// gathers the records of the 4 nearby cells (0x13a95d, hidden actors skipped)
// and tests its spheres against their rotated polygons (0x13ac3e / 0x144d94),
// the driven HK's move (0x131be0) too. Robots never test the player. Here:
// each segment's frame-0 triangles at its world transform, re-placed only when
// that transform changes. Dead, hidden and flying path machines (MAP.234's
// pick-up HK) are left out; wreckage is not a robot.
//
// A robot that drove into the body (a path truck) is first pushed off it
// sideways; when there is no room (a wall behind) that robot lets the body
// through until it is clear of it.
//
//   PlayerWorld = map sources + RobotColliders   (the soldier, his vehicle)
//   World       = map sources                    (robots, shots, nav, sight)
//
// Owner thread only: gather() re-places segments in its caches.

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/primitives.h"

namespace skynet::formats {
class Model3D;
}

namespace skynet::enemies {

class Enemy;
class EnemyPart;
class Robots;

class RobotColliders final : public retroeng::physics::TriangleSource {
public:
    /// The contact word every robot segment gets (link record +3, 0x129b5a):
    /// points a DOS frame to a soldier whose move meets the robot (0x12b7f1
    /// -> 0x122d2f).
    static constexpr int contact_points = 4;
    /// The collision owner of every robot face: no map record (those are
    /// offsets >= 0).
    static constexpr int owner = -2;

    /// `robots`: the session's robots now (null: none).
    explicit RobotColliders(std::function<Robots*()> robots);

    RobotColliders(const RobotColliders&) = delete;
    RobotColliders& operator=(const RobotColliders&) = delete;

    retroeng::physics::Box bounds() const override;
    void gather(const retroeng::physics::Box& box,
                std::vector<retroeng::physics::Triangle>& into) const override;

    /// Where the body at `feet` may stand before its move: off a robot that
    /// drove into it, sideways, when `world` has room there; else in place,
    /// with the robots it touches let through until it is clear of them.
    retroeng::Vec3 free(const retroeng::physics::SphereBody& body,
                        const retroeng::Vec3& feet,
                        retroeng::physics::CollisionWorld& world);
    /// The last free() found the body in a robot that drove into it.
    bool touched() const noexcept { return touched_; }
    /// A robot within `reach` of the body at `feet`: its legs or claws get
    /// at him (IMPROVED, #95).
    bool reaches(const retroeng::physics::SphereBody& body,
                 const retroeng::Vec3& feet, float reach);

private:
    /// A segment's triangles where it last stood.
    struct Placed {
        std::optional<retroeng::Mat4> at;
        std::vector<retroeng::physics::Triangle> triangles;
        retroeng::physics::Box bounds = retroeng::physics::Box::empty();
    };

    using Faces = std::vector<std::array<retroeng::Vec3, 3>>;

    /// The session's robots; a new set (another map) drops the old
    /// placements.
    Robots* current() const;
    /// Live and shown; a flying path machine is the soldier's ride, not a
    /// wall.
    static bool blocks(const Enemy& robot);
    bool passing(const Enemy* robot) const;
    bool touches(const Enemy& robot, const retroeng::physics::SphereBody& body,
                 const retroeng::Vec3& feet);
    void gather(EnemyPart& part, const retroeng::physics::Box& box,
                std::vector<retroeng::physics::Triangle>& into) const;
    /// The segment's triangles where it stands now, re-placed when it moved.
    Placed* place(EnemyPart& part) const;

    std::function<Robots*()> robots_;
    /// This source alone: what the body overlaps of the robots.
    retroeng::physics::CollisionWorld alone_;
    mutable std::map<const formats::Model3D*, Faces> faces_;
    mutable std::map<const EnemyPart*, Placed> placed_;
    mutable std::vector<const Enemy*> passing_;
    mutable Robots* for_ = nullptr;
    const Enemy* only_ = nullptr;
    bool touched_ = false;
};

}  // namespace skynet::enemies
