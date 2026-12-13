// Robots since C# 1.8.0 (smarter AI): CLASSIC robots that never roam
// (#57), IMPROVED's own stream and memory, its perception and alert states. Ports of UnseenRobotTests and
// RobotAiTests. Every test needs SKYNET_TEST_DATA (the
// installed game's folder) and is skipped without it.

#include "support/test_support.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/primitives.h"
#include "retroeng/physics/triangle_grid.h"
#include "data/game_tables.h"
#include "formats/ais_data.h"
#include "formats/game_data.h"
#include "gameplay/enemies/enemy_models.h"
#include "gameplay/enemies/robots.h"
#include "gameplay/weapons/damage.h"
#include "gameplay/weapons/weapon_data.h"
#include "gameplay/weapons/weapon_system.h"

namespace skynet_tests {

using retroeng::Vec3;
using retroeng::physics::CollisionWorld;
using retroeng::physics::Triangle;
using retroeng::physics::TriangleGrid;
using skynet::data::GameTables;
using skynet::formats::EnemyType;
using skynet::formats::GameData;
using skynet::enemies::Enemy;
using skynet::enemies::EnemyModels;
using skynet::Damage;
using skynet::Damageable;
using skynet::enemies::RobotAi;
using skynet::enemies::RobotSnapshot;
using skynet::enemies::Robots;
using skynet::weapons::WeaponSystem;
using skynet::weapons::WeaponTable;

namespace {

constexpr float dos_dt = 1.0f / 35.0f;
constexpr float half = 20000.0f;

/// Beyond the 2000 sight cap, inside the 5x5 tick window (cells 0 and 2).
const Vec3 far_soldier{2700.0f, 0.0f, 0.0f};

std::unique_ptr<GameData> real_data() {
    const char* dir = std::getenv("SKYNET_TEST_DATA");
    if (dir == nullptr || *dir == '\0') {
        return nullptr;
    }
    return GameData::open(dir);
}

int type_of(const std::string& name) {
    for (const EnemyType& t : GameTables::ais()->types()) {
        if (t.name == name) {
            return t.index;
        }
    }
    return -1;
}

std::vector<Triangle> floor_tris() {
    return {{{-half, 0.0f, -half}, {-half, 0.0f, half}, {half, 0.0f, half}, -1},
            {{-half, 0.0f, -half}, {half, 0.0f, half}, {half, 0.0f, -half}, -1}};
}

/// A level, its world and robots that hold fire, seed 7.
struct Arena {
    Arena(const GameData& data, std::vector<Triangle> tris)
        : grid(std::move(tris), 256.0f), models(&data) {
        world.add(grid);
        robots = std::make_unique<Robots>(*GameTables::ais(), models, world,
                                          nullptr, 7);
        robots->set_hold_fire(true);
    }

    TriangleGrid grid;
    CollisionWorld world;
    EnemyModels models;
    std::unique_ptr<Robots> robots;
};

// ------------------------------------------------------- a world of boxes

constexpr float dt60 = 1.0f / 60.0f;
constexpr int globe_type = 1;
constexpr int drone_type = 2;
constexpr int hk_type = 4;
constexpr int raptor_type = 32;

struct Box {
    Vec3 min;
    Vec3 max;
};

/// A floor at Y 0 (facing up) and the boxes (both windings: solid from
/// either side).
std::vector<Triangle> box_world(const std::vector<Box>& boxes) {
    std::vector<Triangle> tris = floor_tris();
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

/// The test soldier: a body the robots' shots and blasts strike.
class Soldier : public Damageable {
public:
    Vec3 centre() const override { return feet + Vec3{0.0f, 38.0f, 0.0f}; }
    float radius() const override { return 0.0f; }
    bool alive() const override { return true; }
    void take_damage(const Damage& damage) override {
        taken += damage.points;
        ++hits;
    }

    Vec3 feet{};
    float taken = 0.0f;
    int hits = 0;
};

/// RobotAiTests' Setup: the world, the weapons aimed at the soldier and
/// robots with seed 3.
struct Rig {
    Rig(const GameData& data, std::vector<Triangle> tris, RobotAi ai,
        const Vec3& feet)
        : grid(std::move(tris), 256.0f),
          models(&data),
          table(WeaponTable::load(data)) {
        world.add(grid);
        weapons = std::make_unique<WeaponSystem>(table, world);
        soldier.feet = feet;
        weapons->player = &soldier;
        robots = std::make_unique<Robots>(*GameTables::ais(), models, world,
                                          weapons.get(), 3);
        robots->set_ai(ai);
    }

    TriangleGrid grid;
    CollisionWorld world;
    EnemyModels models;
    WeaponTable table;
    Soldier soldier;
    std::unique_ptr<WeaponSystem> weapons;
    std::unique_ptr<Robots> robots;
};

/// The yaw facing `at` from the origin (IMPROVED sees in a cone).
float facing(const Vec3& at) {
    return std::atan2(-at.x, -at.z);
}

/// Ticks the robots `seconds` at 60 Hz against the soldier at `feet`, calling
/// `each` after every tick.
template <typename Each>
void run(Robots& robots, const Vec3& feet, float seconds, Each each) {
    for (int t = 0; static_cast<float>(t) < seconds / dt60; ++t) {
        robots.tick(dt60, feet);
        each();
    }
}

void run(Robots& robots, const Vec3& feet, float seconds) {
    run(robots, feet, seconds, [] {});
}

/// The angle between the robot's facing and its way to `at`, radians.
float off(const Enemy& e, const Vec3& at) {
    Vec3 to = at - e.position();
    to.y = 0.0f;
    const float dot = retroeng::dot(retroeng::normalize(to), e.forward());
    return std::acos(std::clamp(dot, -1.0f, 1.0f));
}

float flat_distance(Vec3 a, Vec3 b) {
    a.y = 0.0f;
    b.y = 0.0f;
    return retroeng::distance(a, b);
}

// ------------------------------------------------------------------- #57

/// 0x13c7f9 / 0x13c810: no trail point and no sight, the walker skips its
/// move (0x13c904) and only turns to the soldier (0x13bf8b, turn at
/// 0x13c83a).
void walker_stands_test(const GameData& data) {
    Arena arena(data, floor_tris());
    Robots& robots = *arena.robots;
    Enemy& walker = robots.add(type_of("endoskel"), Vec3{100.0f, 0.0f, 0.0f},
                               3.14159265f / 2.0f);
    robots.tick(dos_dt, far_soldier);
    const Vec3 start = walker.position();
    float moved = 0.0f;
    for (float t = 0.0f; t < 8.0f; t += dos_dt) {
        robots.tick(dos_dt, far_soldier);
        CHECK(!walker.sees());
        moved = std::max(moved, flat_distance(walker.position(), start));
    }

    CHECK(moved < 1.0f);
    CHECK(off(walker, far_soldier) < 0.1f);
}

/// #100: a standing walker (0x13c810) skips the anim step (0x137d8b) and the
/// frame sounds (0x137db1): an ambush neither walks on the spot nor is heard.
void walker_still_test(const GameData& data, const std::string& name) {
    Arena arena(data, floor_tris());
    Robots& robots = *arena.robots;
    Enemy& walker = robots.add(type_of(name), Vec3{100.0f, 0.0f, 0.0f},
                               3.14159265f / 2.0f);
    robots.tick(dos_dt, far_soldier);
    REQUIRE(walker.brain() != nullptr);
    int frame = walker.root().frame;
    int starts = walker.brain()->anim_starts();
    int steps = 0;
    int stepped = 0;
    for (float t = 0.0f; t < 4.0f; t += dos_dt) {
        robots.tick(dos_dt, far_soldier);
        for (const auto source : walker.brain()->sound_sources()) {
            steps += source == skynet::enemies::AisSoundSource::Frame ? 1 : 0;
        }

        // A block the script starts shows its first frame; no other change.
        const bool same_block = walker.brain()->anim_starts() == starts;
        stepped += same_block && walker.root().frame != frame ? 1 : 0;
        frame = walker.root().frame;
        starts = walker.brain()->anim_starts();
    }

    INFO(name);
    CHECK(steps == 0);
    CHECK(stepped == 0);
}

/// 0x13c66f: a walker that holds a trail point follows it with no sight
/// test, the next within 25 (0x13b817): along the wall the soldier went
/// behind.
void walker_trail_test(const GameData& data) {
    // A wall at x = 200 from z = 0 to z = 3000: the soldier walks east, then
    // north behind it, slowly enough that the 150-point ring (750 units)
    // still holds the way back to the walker.
    const Vec3 a{200.0f, -500.0f, 0.0f};
    const Vec3 b{200.0f, -500.0f, 3000.0f};
    const Vec3 c{200.0f, 3000.0f, 3000.0f};
    const Vec3 d{200.0f, 3000.0f, 0.0f};
    std::vector<Triangle> tris = floor_tris();
    tris.push_back({a, b, c, -1});
    tris.push_back({a, c, d, -1});
    Arena arena(data, std::move(tris));
    Robots& robots = *arena.robots;
    Enemy& walker = robots.add(type_of("endoskel"), Vec3{-300.0f, 0.0f, 300.0f},
                               3.14159265f);
    const Vec3 path[] = {{0.0f, 0.0f, -200.0f},
                         {400.0f, 0.0f, -200.0f},
                         {400.0f, 0.0f, 1500.0f}};
    constexpr int legs = 3;
    Vec3 soldier = path[0];
    int leg = 1;
    float unseen = 0.0f;
    for (float t = 0.0f; t < 90.0f; t += dos_dt) {
        if (leg < legs) {
            const Vec3 to = path[leg] - soldier;
            const float step = 80.0f * dos_dt;
            soldier = to.length() <= step ? path[leg++]
                                          : soldier + retroeng::normalize(to) * step;
        }

        robots.tick(dos_dt, soldier);
        unseen += walker.sees() ? 0.0f : dos_dt;
    }

    // His newest point lies behind the wall: each slide along it takes the
    // one older (0x13c7c5), each free step 2 newer (0x13c7df), so it stops
    // at the wall, short of its end.
    CHECK(unseen > 3.0f);
    CHECK(walker.position().z > 400.0f);
    CHECK(walker.position().x < 200.0f);
}

/// CLASSIC walker: a free step takes the point 2 newer (v1.01 0x13c7df,
/// 0x13b817), so it cuts across his way and does not walk all of it.
void walker_cuts_trail_test(const GameData& data) {
    Arena arena(data, floor_tris());
    Robots& robots = *arena.robots;
    Enemy& walker = robots.add(type_of("endoskel"), Vec3{},
                               facing(Vec3{0.0f, 0.0f, -1000.0f}));

    // He runs east 400 from his start, then north 300, and stands: walking
    // his way would take the walker through his start.
    const Vec3 start{0.0f, 0.0f, -1000.0f};
    const Vec3 path[] = {start, {400.0f, 0.0f, -1000.0f},
                         {400.0f, 0.0f, -1300.0f}};
    constexpr int legs = 3;
    Vec3 soldier = path[0];
    int leg = 1;
    float closest = std::numeric_limits<float>::max();
    for (float t = 0.0f; t < 40.0f; t += dos_dt) {
        if (leg < legs) {
            const Vec3 to = path[leg] - soldier;
            const float step = 200.0f * dos_dt;
            soldier = to.length() <= step ? path[leg++]
                                          : soldier + retroeng::normalize(to) * step;
        }

        robots.tick(dos_dt, soldier);
        closest = std::min(closest, flat_distance(walker.position(), start));
    }

    CHECK(closest > 150.0f);
}

/// #87: a walker on a catwalk 146 high (MAP.283's) never steps off its edge
/// after the soldier below: it could not follow that drop and walked on in
/// the air. DOS takes no step without a floor near its feet (0x13b630).
void walker_ledge_test(const GameData& data, RobotAi ai) {
    constexpr float catwalk = 146.0f;
    const Box deck{{-1000.0f, 0.0f, -200.0f}, {0.0f, catwalk, 200.0f}};
    Rig rig(data, box_world({deck}), ai, Vec3{200.0f, 0.0f, 0.0f});
    Robots& robots = *rig.robots;
    robots.set_hold_fire(true);
    Enemy& walker = robots.add(type_of("endoskel"),
                               Vec3{-150.0f, catwalk, 0.0f},
                               facing(Vec3{1.0f, 0.0f, 0.0f}));

    // The soldier walks away below; the walker's trail points lead off the
    // edge.
    float worst = 0.0f;
    for (float t = 0.0f; t < 15.0f; t += dos_dt) {
        rig.soldier.feet.x = std::min(rig.soldier.feet.x + 80.0f * dos_dt,
                                      1200.0f);
        robots.tick(dos_dt, rig.soldier.feet);
        const Vec3 feet =
            walker.position() + Vec3{0.0f, walker.foot_offset(), 0.0f};
        retroeng::physics::Hit hit;
        REQUIRE(rig.world.raycast(feet + Vec3{0.0f, 1.0f, 0.0f},
                                  Vec3{0.0f, -1.0f, 0.0f}, 1000.0f, hit));
        worst = std::max(worst, feet.y - hit.point.y);
    }

    CHECK(walker.sees());
    CHECK(worst < 1.0f);
}

/// 0x13cb5e: the HK steers at the soldier with no sight test (sight only
/// gates its fire, 0x13cd9d).
void hk_flies_unseen_test(const GameData& data) {
    Arena arena(data, floor_tris());
    Robots& robots = *arena.robots;
    const Vec3 soldier{-3050.0f, 0.0f, 0.0f};  // cells -3 and -1
    Enemy& hk = robots.add(type_of("hk_ftr"), Vec3{-10.0f, 600.0f, 0.0f}, 1.0f);
    for (float t = 0.0f; t < 1.0f; t += dos_dt) {
        robots.tick(dos_dt, soldier);
        CHECK(!hk.sees());
    }

    CHECK(off(hk, soldier) < 0.35f);
}

/// 0x13d100: a tank's heading is its script's (var 44, 0x13d346); unseen,
/// the mantnk script sets speed 0 and no heading, so it neither moves nor
/// turns.
void tank_holds_heading_test(const GameData& data) {
    Arena arena(data, floor_tris());
    Robots& robots = *arena.robots;
    Enemy& tank = robots.add(type_of("mantnk"), Vec3{100.0f, 0.0f, 0.0f}, 1.0f);
    robots.tick(dos_dt, far_soldier);
    const Vec3 start = tank.position();
    for (float t = 0.0f; t < 6.0f; t += dos_dt) {
        robots.tick(dos_dt, far_soldier);
        CHECK(!tank.sees());
    }

    CHECK(std::fabs(tank.yaw() - 1.0f) < 1e-3f);
    CHECK(flat_distance(tank.position(), start) < 1.0f);
}

// ------------------------------------------------- IMPROVED's own stream

const Vec3 seen_at{700.0f, 0.0f, -300.0f};
const Vec3 hidden_at{0.0f, 0.0f, -2600.0f};
const Box hide_wall{{-3000.0f, 0.0f, -1600.0f}, {3000.0f, 2000.0f, -1500.0f}};

/// Where a robot that saw the soldier stands after hunting him out of sight
/// for 20 s, `drawn` numbers taken from the session generator as he hid.
Vec3 searched(const GameData& data, int type, int drawn) {
    Rig rig(data, box_world({hide_wall}), RobotAi::Improved, seen_at);
    Robots& robots = *rig.robots;
    robots.set_hold_fire(true);
    Enemy& robot = robots.add(type, Vec3{}, facing(seen_at));
    for (int t = 0; t < 60; ++t) {
        robots.tick(dt60, seen_at);
    }

    rig.soldier.feet = hidden_at;
    for (int i = 0; i < drawn; ++i) {
        robots.rng().next_uint();
    }

    for (int t = 0; t < 60 * 20; ++t) {
        robots.tick(dt60, hidden_at);
    }

    return robot.position();
}

/// IMPROVED's search round the soldier draws from the robot's own stream:
/// draws taken from the session generator meanwhile do not move the search.
void improved_own_rng_test(const GameData& data) {
    for (const int type : {globe_type, hk_type, raptor_type}) {
        CHECK(searched(data, type, 0) == searched(data, type, 1000));
    }
}

/// What a test save keeps of IMPROVED's memory.
enum class MemoryKept { Saved, None };

/// A save taken while the raptor hunts the hidden soldier: loaded, it still
/// goes where it saw him; an older save (no memory) forgets him.
void improved_memory_save_test(const GameData& data, MemoryKept kept,
                               bool goes) {
    Rig rig(data, box_world({hide_wall}), RobotAi::Improved, seen_at);
    Robots& robots = *rig.robots;
    robots.set_hold_fire(true);
    robots.add(raptor_type, Vec3{}, facing(seen_at));
    for (int t = 0; t < 60; ++t) {
        robots.tick(dt60, seen_at);
    }

    rig.soldier.feet = hidden_at;
    for (int t = 0; t < 60; ++t) {
        robots.tick(dt60, hidden_at);
    }

    std::vector<RobotSnapshot> saved = robots.snapshot();
    CHECK((saved[0].memory && saved[0].memory->last_seen));
    if (kept == MemoryKept::None) {
        saved[0].memory.reset();
    }

    Rig other(data, box_world({hide_wall}), RobotAi::Improved, hidden_at);
    Robots& loaded = *other.robots;
    loaded.set_hold_fire(true);
    Enemy& raptor = loaded.add(raptor_type, Vec3{}, facing(seen_at));
    CHECK(loaded.restore(saved));
    float closest = std::numeric_limits<float>::max();
    for (int t = 0; t < 60 * 20; ++t) {
        loaded.tick(dt60, hidden_at);
        closest = std::min(closest, flat_distance(raptor.position(), seen_at));
    }

    CHECK(goes == (closest < 100.0f));
}

// ------------------------------------------------ perception and alert

using skynet::DamageKind;
using skynet::enemies::NoiseKind;
using skynet::enemies::RobotAlert;

/// The raptor faces -Z: the soldier in front is seen, behind it (outside its
/// cone) not.
void cone_test(const GameData& data, float z, bool sees) {
    const Vec3 feet{0.0f, 0.0f, z};
    Rig rig(data, box_world({}), RobotAi::Improved, feet);
    Robots& robots = *rig.robots;
    robots.set_hold_fire(true);
    Enemy& raptor = robots.add(raptor_type, Vec3{});
    bool seen = false;
    run(robots, feet, 2.0f, [&] { seen = seen || raptor.sees(); });

    CHECK(sees == seen);
    CHECK(sees == (raptor.alertness() == RobotAlert::Combat));
}

/// A shot heard behind it: the raptor turns, goes there and searches; the
/// soldier stays unseen.
void heard_shot_test(const GameData& data) {
    Rig rig(data, box_world({hide_wall}), RobotAi::Improved, hidden_at);
    Robots& robots = *rig.robots;
    robots.set_hold_fire(true);
    Enemy& raptor = robots.add(raptor_type, Vec3{});
    const Vec3 noise{400.0f, 0.0f, 400.0f};
    run(robots, hidden_at, 0.5f);
    robots.noise(noise, NoiseKind::Shot);
    std::set<RobotAlert> states;
    float closest = std::numeric_limits<float>::max();
    run(robots, hidden_at, 15.0f, [&] {
        states.insert(raptor.alertness());
        closest = std::min(closest, flat_distance(raptor.position(), noise));
    });

    CHECK(states.count(RobotAlert::Suspicious) == 1);
    CHECK(states.count(RobotAlert::Investigate) == 1);
    CHECK(states.count(RobotAlert::Combat) == 0);
    CHECK(closest < 100.0f);
}

/// Saved while suspicious (or searching), loaded: it does not walk off to
/// the world's origin (the hold spot is not saved).
void loaded_alert_test(const GameData& data, RobotAlert state) {
    const Vec3 post{400.0f, 0.0f, 400.0f};
    Rig rig(data, box_world({hide_wall}), RobotAi::Improved, hidden_at);
    Robots& robots = *rig.robots;
    robots.set_hold_fire(true);
    Enemy& raptor = robots.add(raptor_type, post);
    const float off = state == RobotAlert::Search ? 30.0f : 500.0f;
    robots.noise(post + Vec3{off, 0.0f, 0.0f}, NoiseKind::Shot);
    for (int t = 0; t < 60 * 8 && raptor.alertness() != state; ++t) {
        robots.tick(dt60, hidden_at);
    }

    CHECK(state == raptor.alertness());
    const std::vector<RobotSnapshot> saved = robots.snapshot();
    Rig other(data, box_world({hide_wall}), RobotAi::Improved, hidden_at);
    Robots& loaded = *other.robots;
    loaded.set_hold_fire(true);
    Enemy& back = loaded.add(raptor_type, post);
    CHECK(loaded.restore(saved));
    const float start = flat_distance(back.position(), Vec3{});
    float nearest = start;
    run(loaded, hidden_at, 2.0f, [&] {
        nearest = std::min(nearest, flat_distance(back.position(), Vec3{}));
    });

    CHECK(start - nearest < 30.0f);
}

/// A hit raptor fights; its neighbour witnesses it and investigates at once,
/// with no suspicious hold (no shot heard: it goes for the hit one, it does
/// not know where the soldier is); one beyond the witness's and the alarm's
/// reach stays idle.
void hit_alerts_test(const GameData& data) {
    Rig rig(data, box_world({hide_wall}), RobotAi::Improved, hidden_at);
    Robots& robots = *rig.robots;
    robots.set_hold_fire(true);
    Enemy& hit = robots.add(raptor_type, Vec3{});
    Enemy& near = robots.add(raptor_type, Vec3{400.0f, 0.0f, 0.0f});
    const float beyond = std::max(Enemy::alarm_radius, Enemy::witness_sight);
    Enemy& far = robots.add(raptor_type, Vec3{beyond + 300.0f, 0.0f, 0.0f});
    run(robots, hidden_at, 0.5f);
    hit.take_damage(Damage{0.0f, DamageKind::Direct, hit.centre(), true});
    std::set<RobotAlert> near_states;
    std::set<RobotAlert> far_states;
    run(robots, hidden_at, 1.0f, [&] {
        near_states.insert(near.alertness());
        far_states.insert(far.alertness());
    });

    CHECK(near_states == std::set<RobotAlert>{RobotAlert::Investigate});
    CHECK(far_states == std::set<RobotAlert>{RobotAlert::Idle});
}

/// Nothing found where it heard the noise: it searches, gives up and goes
/// back to its post.
void search_gives_up_test(const GameData& data) {
    Rig rig(data, box_world({hide_wall}), RobotAi::Improved, hidden_at);
    Robots& robots = *rig.robots;
    robots.set_hold_fire(true);
    Enemy& raptor = robots.add(raptor_type, Vec3{});
    robots.noise(Vec3{600.0f, 0.0f, 0.0f}, NoiseKind::Blast);
    std::vector<RobotAlert> order;
    run(robots, hidden_at, 60.0f, [&] {
        if (order.empty() || order.back() != raptor.alertness()) {
            order.push_back(raptor.alertness());
        }
    });

    const auto search =
        std::find(order.begin(), order.end(), RobotAlert::Search);
    CHECK((search != order.end() && search != order.begin()));
    CHECK(std::find(search, order.end(), RobotAlert::Return) != order.end());
    CHECK((!order.empty() && order.back() == RobotAlert::Idle));
    CHECK(flat_distance(raptor.position(), Vec3{}) < 400.0f);
}

/// Idle, it patrols round its post: it moves, and it stands (a hover holds
/// in place) for seconds at a time (#57).
void patrol_pauses_test(const GameData& data, int type) {
    Rig rig(data, box_world({hide_wall}), RobotAi::Improved, hidden_at);
    Robots& robots = *rig.robots;
    robots.set_hold_fire(true);
    const Vec3 at = type == drone_type ? Vec3{0.0f, 300.0f, 0.0f} : Vec3{};
    Enemy& robot = robots.add(type, at);
    Vec3 last = robot.position();
    float path = 0.0f;
    float still = 0.0f;
    float longest = 0.0f;
    float farthest = 0.0f;
    run(robots, hidden_at, 30.0f, [&] {
        const float step = flat_distance(robot.position(), last);
        path += step;
        still = step < 0.05f ? still + dt60 : 0.0f;
        longest = std::max(longest, still);
        farthest = std::max(farthest, flat_distance(robot.position(), Vec3{}));
        last = robot.position();
    });

    CHECK(robot.alertness() == RobotAlert::Idle);
    CHECK(path > 100.0f);
    CHECK(longest >= 1.9f);
    CHECK(farthest < 450.0f);
}

/// The raptor's places while it hunts the soldier hidden at `hidden`.
std::vector<Vec3> searched(const GameData& data, const Vec3& hidden) {
    Rig rig(data, box_world({hide_wall}), RobotAi::Improved, seen_at);
    Robots& robots = *rig.robots;
    robots.set_hold_fire(true);
    Enemy& raptor = robots.add(raptor_type, Vec3{}, facing(seen_at));
    run(robots, seen_at, 1.0f);
    CHECK(raptor.alertness() == RobotAlert::Combat);

    rig.soldier.feet = hidden;
    std::vector<Vec3> path;
    run(robots, hidden, 25.0f, [&] { path.push_back(raptor.position()); });
    return path;
}

/// Lost sight of him: it searches from where it saw him on, the same
/// wherever he went.
void no_live_search_test(const GameData& data) {
    const std::vector<Vec3> there = searched(data, hidden_at);
    const std::vector<Vec3> elsewhere =
        searched(data, Vec3{2500.0f, 0.0f, -2600.0f});
    bool arrived = false;
    for (const Vec3& p : there) {
        arrived = arrived || flat_distance(p, seen_at) < 100.0f;
    }
    CHECK(arrived);
    CHECK(there == elsewhere);
}

}  // namespace

TEST_SUITE("robot_ai") {

TEST_CASE("robot_ai: game data") {
    const std::unique_ptr<GameData> data = real_data();
    if (data == nullptr) {
        return;
    }

    walker_stands_test(*data);
    walker_still_test(*data, "raptor");
    walker_still_test(*data, "endoskel");
    walker_trail_test(*data);
    walker_cuts_trail_test(*data);
    walker_ledge_test(*data, RobotAi::Classic);
    walker_ledge_test(*data, RobotAi::Improved);
    hk_flies_unseen_test(*data);
    tank_holds_heading_test(*data);
    improved_own_rng_test(*data);
    improved_memory_save_test(*data, MemoryKept::Saved, true);
    improved_memory_save_test(*data, MemoryKept::None, false);
    cone_test(*data, -500.0f, true);
    cone_test(*data, 500.0f, false);
    heard_shot_test(*data);
    loaded_alert_test(*data, RobotAlert::Suspicious);
    loaded_alert_test(*data, RobotAlert::Search);
    hit_alerts_test(*data);
    search_gives_up_test(*data);
    patrol_pauses_test(*data, raptor_type);
    patrol_pauses_test(*data, drone_type);
    no_live_search_test(*data);
}

}  // TEST_SUITE

}  // namespace skynet_tests
