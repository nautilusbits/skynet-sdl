#pragma once

// Port of SkyNet.Game/Enemies/Wreckage.cs: the wreck parts a destroyed robot
// throws. DOS EnemyKill (v1.01 0x129f30) walks the type's death spec for the
// robot and each of its segments and builds one state-1 actor per entry
// (0x12a059): at the segment's position plus the entry's offset turned by the
// segment's angles, pushed out along its flight direction by the part model's
// radius + 10; flight direction = normalize(horizontal unit away from the root
// plus 2..4 up); speed 120 + (rand & 0x7f) u/s; each axis spinning
// +/-(1024 + (rand & 0x3ff)) / 2048 rev/s. The state-1 handler (0x1377fe) adds
// gravity 392 u/s^2, moves and spins the part, and once it touches the world
// (0x123e36) or is 2000 u from where it was thrown, ObjHits itself (HP 10): its
// own EnemyKill. There is no bounce and no rest. Pooled: capacity parts, a
// throw past it is dropped.

#include <array>
#include <functional>

#include "retroeng/core/math.h"
#include "retroeng/core/sim_random.h"
#include "retroeng/physics/collision_world.h"
#include "gameplay/enemies/enemy.h"
#include "gameplay/enemies/enemy_models.h"

namespace skynet::enemies {

/// One flying wreck part: a DOS state-1 actor (types 88-99: engine, gun, fin,
/// wing, all on the shared parameter block 0x49e73).
struct WreckPart {
    bool live = false;
    /// The part's enemy type (the death list's type).
    int type = 0;
    const EnemyModelInfo* model = nullptr;
    retroeng::Vec3 position{};
    /// Where it was thrown from: DOS blows it up 2000 u from here (0x13790f).
    retroeng::Vec3 origin{};
    /// Units per second, Y up.
    retroeng::Vec3 velocity{};
    /// Pitch, yaw, roll (radians) and their rates (radians per second).
    retroeng::Vec3 angles{};
    retroeng::Vec3 spin{};
    float age = 0.0f;
    /// Model to world, kept by tick() for the draw.
    retroeng::Mat4 world = retroeng::Mat4::identity();
    /// Place and angles at the previous tick's end (render interpolation; never
    /// simulated).
    retroeng::Vec3 previous_position{};
    retroeng::Vec3 previous_angles{};

    /// Model to world between the last two ticks (Interpolation; alpha 1: the
    /// tick's own).
    retroeng::Mat4 world_at(float alpha) const;
};

/// The wreck parts of one level.
class Wreckage {
public:
    static constexpr int capacity = 48;
    static constexpr float gravity = 392.0f;
    static constexpr float min_speed = 120.0f;
    static constexpr float speed_spread = 127.0f;
    static constexpr float min_lift = 2.0f;
    static constexpr float lift_spread = 2.0f;
    static constexpr int min_spin = 1024;
    static constexpr int spin_spread = 1023;
    static constexpr float max_travel = 2000.0f;
    /// DOS pushes the part out by its model radius plus this.
    static constexpr float push_out = 10.0f;
    /// A part thrown into a void (nothing under it) still goes off by then:
    /// 2000 u of fall takes 3.2 s, so this only guards a part that cannot move.
    static constexpr float max_life = 8.0f;

    const std::array<WreckPart, capacity>& parts() const { return parts_; }
    /// Live parts.
    int count() const { return count_; }
    /// Parts that went off (a test counter).
    int exploded() const { return exploded_; }

    /// Throws every part of `robot`'s death lists (its own and each segment's,
    /// children first as EnemyKill recurses). Returns how many flew.
    int throw_parts(Enemy& robot, EnemyContext& ctx);
    /// Throws the parts of one shot-off segment and of its children (issue
    /// #58).
    int throw_parts(EnemyPart& segment, Enemy& robot, EnemyContext& ctx) {
        return throw_segments(segment, robot, ctx);
    }

    /// One part of `type` thrown from `at` away from `root` (0x12a059). False
    /// when the pool is full.
    bool add(int type, const EnemyModelInfo* model, const retroeng::Vec3& at,
             const retroeng::Vec3& root, retroeng::SimRandom& rng);

    /// One step of every part (0x1377fe): gravity, move, spin; a part that
    /// touches the world, is max_travel from where it was thrown or outlives
    /// max_life goes off through `explode` at its position.
    void tick(float dt, retroeng::physics::CollisionWorld& world,
              const std::function<void(const retroeng::Vec3&,
                                       const WreckPart&)>& explode);

    /// Drops every part (the map is left or restored).
    void clear();

private:
    int throw_segments(EnemyPart& segment, Enemy& robot, EnemyContext& ctx);
    static float spin_of(retroeng::SimRandom& rng);

    std::array<WreckPart, capacity> parts_{};
    int count_ = 0;
    int exploded_ = 0;
};

}  // namespace skynet::enemies
