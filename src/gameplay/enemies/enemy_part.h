#pragma once

// Port of SkyNet.Game/Enemies/EnemyPart.cs: one segment of a robot, the root
// body or a child from the type's segment list (turret head -> gun -> missile
// pod), with its own type, model and frame. A turret segment (state 2/8) aims
// one axis; a machine segment (state 10: the grabber and welding arms) runs its
// own AIS script. local() is DOS's FUN_0014e100 placement in Y-up axes (as
// Level places segments): Ry(yaw)*Rx(pitch)*Rz(-roll) then the offset
// (x, -y, -z), for row vectors.
//
// Each segment is its own map record (v1.01 0x129a9d -> 0x13996e) and so its
// own weapons target (EnemyPart.Target.cs, issue #58): its own hit points (its
// type's), struck by its drawn frame's triangles (0x144600), blasted by its own
// origin padded by its model's radius (0x124886); ObjHit (0x139819) drains it.

#include <memory>
#include <vector>

#include "retroeng/core/math.h"
#include "formats/ais_data.h"
#include "gameplay/enemies/ais_brain.h"
#include "gameplay/enemies/enemy_models.h"
#include "gameplay/weapons/damage.h"

namespace skynet::enemies {

class Enemy;

/// One segment of a robot. The type and model are owned elsewhere (the AIS
/// data and the EnemyModels cache) and must outlive the part; a child part is
/// owned by its parent's `children`.
class EnemyPart : public Damageable {
public:
    /// 0x129a9d clamps a segment's hit points to a short.
    static constexpr int max_hp = 0x7FFF;

    EnemyPart(int type_index, const formats::EnemyType* type,
              const EnemyModelInfo* model, EnemyPart* parent,
              const retroeng::Vec3& offset, float yaw, float pitch,
              float roll);

    EnemyPart(const EnemyPart&) = delete;
    EnemyPart& operator=(const EnemyPart&) = delete;

    int type_index = 0;
    const formats::EnemyType* type = nullptr;
    const EnemyModelInfo* model = nullptr;
    EnemyPart* parent = nullptr;
    std::vector<std::unique_ptr<EnemyPart>> children;
    retroeng::Vec3 offset;
    float rest_yaw = 0.0f;
    float rest_pitch = 0.0f;
    float roll = 0.0f;
    /// The segment's angles now (radians); a turret turns one of them.
    float yaw = 0.0f;
    float pitch = 0.0f;
    /// The model frame drawn.
    int frame = 0;
    /// A machine segment's own script (state 10).
    std::unique_ptr<AisBrain> brain;
    /// A twin gun's muzzle X stands swapped (a negative bolt speed swaps it
    /// each shot, 0x137d66).
    bool muzzle_swapped = false;
    /// Where the segment is in the world (after Enemy::update_transforms).
    retroeng::Mat4 world = retroeng::Mat4::identity();

    int state() const { return type != nullptr ? type->state : 0; }
    bool is_turret() const { return state() == 2 || state() == 8; }
    bool is_machine() const { return state() == 10; }
    const formats::AisFire* fire() const {
        return type != nullptr && type->fire ? &*type->fire : nullptr;
    }

    retroeng::Mat4 local() const;

    /// This part and every segment under it, depth first.
    std::vector<EnemyPart*> walk();

    /// The segment's forward (its -Z) in the world.
    retroeng::Vec3 forward() const;

    /// Takes ownership of a child; returns it.
    EnemyPart* add(std::unique_ptr<EnemyPart> child);

    // ---- the segment as a weapons target (EnemyPart.Target.cs) -------------

    /// The robot the segment belongs to.
    Enemy* robot = nullptr;
    float hp = 0.0f;
    /// Shot off (EnemyKill on this segment or an ancestor): not drawn, not
    /// run, not struck.
    bool gone = false;
    /// Its actor's perception (0x13c4da): the counter it looks at 0 of, the
    /// last answer (flag 0x100) and a hit's alert not yet spent (0x8000). The
    /// root's are the robot's.
    int sense_count = 0;
    bool perceived = false;
    bool alerted = false;

    /// The type's hit points, as the segment is built.
    float full_hp() const;
    /// The model's radius (.3D +0x0C, 1/256 units); Blast::pad without one.
    static float model_radius(const EnemyModelInfo* model);

    retroeng::Vec3 centre() const override;
    /// The bounds' sphere: what a ray must cross before its triangles are
    /// tried.
    float radius() const override;
    /// Struck by shots and blasts: a dormant robot's segments are, its root
    /// is not (0x13aa1e tests the root record's dormant bit, 0x13aa44 only
    /// the root actor's hidden flag).
    bool alive() const override;
    void take_damage(const Damage& damage) override;
    float blast_pad() const override { return model_radius(model); }
    retroeng::Vec3 blast_origin() const override {
        return world.translation();
    }
    const Damageable* body() const override;
    /// The nearest of the drawn frame's triangles along the ray (both sides,
    /// as the collision does), in the segment's own axes: its placement is
    /// rigid.
    bool ray(const retroeng::Vec3& origin, const retroeng::Vec3& direction,
             float max, float& distance) const override;
    /// The struck triangle's normal in world axes, facing the ray.
    retroeng::Vec3 hit_normal(const retroeng::Vec3& origin,
                              const retroeng::Vec3& direction,
                              float max) const override;

private:
    /// ray() and hit_normal(): the nearest struck triangle within `max`, its
    /// distance and its world normal facing the ray.
    bool nearest(const retroeng::Vec3& origin, const retroeng::Vec3& direction,
                 float max, float& distance, retroeng::Vec3& normal) const;
    /// The quick reject's radius: round the origin through the drawn
    /// frame's farthest vertex.
    float reach() const;
};

}  // namespace skynet::enemies
