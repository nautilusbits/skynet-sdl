#pragma once

// RobotCombatTests' scripted fight (C# 4121118): three raptors, a T-800, two
// drones and a heavy turret against a soldier who strafes left and right,
// then stands. Shared by the combat tests and the hit-band baseline.

#include <cmath>
#include <memory>
#include <utility>
#include <vector>

#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/primitives.h"
#include "retroeng/physics/triangle_grid.h"
#include "data/game_tables.h"
#include "formats/game_data.h"
#include "gameplay/enemies/enemy_models.h"
#include "gameplay/enemies/robots.h"
#include "gameplay/weapons/damage.h"
#include "gameplay/weapons/weapon_data.h"
#include "gameplay/weapons/weapon_system.h"

namespace skynet_tests::fight {

using retroeng::Vec3;

constexpr float dt = 1.0f / 60.0f;
constexpr int drone_type = 2;
constexpr int hvy_turret_type = 25;
constexpr int plasma_turret_type = 59;
constexpr int raptor_type = 32;
constexpr int t800_type = 37;

struct Box {
    Vec3 min;
    Vec3 max;
};

/// A floor at Y 0 (facing up) and the boxes (both windings).
inline std::vector<retroeng::physics::Triangle> world(
    const std::vector<Box>& boxes = {}) {
    constexpr float l = 20000.0f;
    std::vector<retroeng::physics::Triangle> tris = {
        {{-l, 0.0f, -l}, {-l, 0.0f, l}, {l, 0.0f, l}, -1},
        {{-l, 0.0f, -l}, {l, 0.0f, l}, {l, 0.0f, -l}, -1}};
    static const int faces[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1},
                                    {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
    for (const Box& box : boxes) {
        const auto p = [&box](int i) {
            return Vec3{(i & 1) != 0 ? box.max.x : box.min.x,
                        (i & 2) != 0 ? box.max.y : box.min.y,
                        (i & 4) != 0 ? box.max.z : box.min.z};
        };
        for (const auto& f : faces) {
            tris.push_back({p(f[0]), p(f[1]), p(f[2]), -1});
            tris.push_back({p(f[0]), p(f[2]), p(f[3]), -1});
            tris.push_back({p(f[0]), p(f[2]), p(f[1]), -1});
            tris.push_back({p(f[0]), p(f[3]), p(f[2]), -1});
        }
    }
    return tris;
}

/// The test soldier: counts the hits the robots land on him.
class Soldier : public skynet::Damageable {
public:
    Vec3 centre() const override { return feet + Vec3{0.0f, 38.0f, 0.0f}; }
    float radius() const override { return 0.0f; }
    bool alive() const override { return true; }
    void take_damage(const skynet::Damage&) override { ++hits; }

    Vec3 feet{};
    int hits = 0;
};

/// RobotCombatTests' Setup: the world, the weapons aimed at the soldier and
/// the robots.
struct Rig {
    Rig(const skynet::formats::GameData& data,
        std::vector<retroeng::physics::Triangle> tris,
        skynet::enemies::RobotAi ai, const Vec3& at, int seed = 3)
        : grid(std::move(tris), 256.0f),
          models(&data),
          table(skynet::weapons::WeaponTable::load(data)) {
        world.add(grid);
        weapons = std::make_unique<skynet::weapons::WeaponSystem>(table,
                                                                       world);
        soldier.feet = at;
        weapons->player = &soldier;
        robots = std::make_unique<skynet::enemies::Robots>(
            *skynet::data::GameTables::ais(), models, world, weapons.get(),
            seed);
        robots->set_ai(ai);
    }

    /// A tick of the robots and the weapons (their bolts fly).
    void step() {
        robots->tick(dt, soldier.feet);
        weapons->tick(skynet::weapons::WeaponInput{},
                      skynet::weapons::Shooter{
                          soldier.feet + Vec3{0.0f, 75.0f, 0.0f}, 0.0f, 0.0f,
                          Vec3{}},
                      dt);
    }

    retroeng::physics::TriangleGrid grid;
    retroeng::physics::CollisionWorld world;
    skynet::enemies::EnemyModels models;
    skynet::weapons::WeaponTable table;
    Soldier soldier;
    std::unique_ptr<skynet::weapons::WeaponSystem> weapons;
    std::unique_ptr<skynet::enemies::Robots> robots;
};

inline float facing(const Vec3& from, const Vec3& at) {
    return std::atan2(-(at.x - from.x), -(at.z - from.z));
}

/// The robots' hits on the soldier and their shots over `seconds`.
inline std::pair<int, int> run(const skynet::formats::GameData& data,
                               skynet::enemies::RobotAi ai, int seed,
                               float seconds = 60.0f) {
    const Vec3 start{0.0f, 0.0f, -1400.0f};
    Rig rig(data, world(), ai, start, seed);
    const Vec3 at[] = {{-500.0f, 0.0f, 0.0f},   {0.0f, 0.0f, 100.0f},
                       {500.0f, 0.0f, 0.0f},    {-900.0f, 0.0f, -200.0f},
                       {-300.0f, 0.0f, -300.0f}, {300.0f, 0.0f, -300.0f},
                       {900.0f, 0.0f, -200.0f}};
    const int types[] = {raptor_type, raptor_type, raptor_type, t800_type,
                         drone_type,  drone_type,  hvy_turret_type};
    for (int i = 0; i < 7; ++i) {
        rig.robots->add(types[i], at[i], facing(at[i], start));
    }

    const int ticks = static_cast<int>(seconds / dt);
    for (int t = 0; t < ticks; ++t) {
        // Strafes 600 u side to side for two thirds of the time (turning at
        // the ends), then stands.
        const float s = static_cast<float>(t) * dt;
        const float x = s < seconds * 2.0f / 3.0f ? 600.0f * std::sin(s * 0.9f)
                                                  : 0.0f;
        rig.soldier.feet = Vec3{x, start.y, start.z};
        rig.step();
    }

    int shots = 0;
    for (const auto& r : rig.robots->all()) {
        shots += r->shots_fired();
    }
    return {rig.soldier.hits, shots};
}

/// The seeds the hit band sums over.
constexpr int seeds[] = {3, 11, 29, 41, 53, 67};

}  // namespace skynet_tests::fight
