// IMPROVED robots that witness a hit and search with purpose (C# cbcf474,
// the owner's mission 3 playtest): ports of RobotWitnessTests and
// RobotMission3Tests. Every test needs SKYNET_TEST_DATA and is skipped
// without it.

#include "support/test_support.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <vector>

#include "gameplay/robot_fight.h"
#include "world/collision/level_collision.h"
#include "gameplay/enemies/robot_nav.h"
#include "world/navigation/nav_query.h"
#include "gameplay/player/player_start.h"

namespace skynet_tests {

namespace {

using retroeng::Vec3;
using skynet::formats::GameData;
using skynet::enemies::Enemy;
using skynet::enemies::RobotAi;
using skynet::enemies::RobotAlert;
using skynet::enemies::RobotSearch;
using skynet::enemies::RobotSnapshot;
using skynet::enemies::Robots;
using skynet::weapons::Shooter;
using skynet::weapons::WeaponInput;
using skynet::weapons::WeaponSystem;
using namespace fight;

constexpr int uzi = 1;
constexpr int shotgun = 4;
constexpr float eye_up = 75.0f;

std::unique_ptr<GameData> real_data() {
    const char* dir = std::getenv("SKYNET_TEST_DATA");
    if (dir == nullptr || *dir == '\0') {
        return nullptr;
    }
    return GameData::open(dir);
}

float flat(const Vec3& a, const Vec3& b) {
    return std::hypot(a.x - b.x, a.z - b.z);
}

/// The soldier's aim from his eye at `at`.
Shooter aim(const Vec3& feet, const Vec3& at) {
    const Vec3 eye = feet + Vec3{0.0f, eye_up, 0.0f};
    const Vec3 to = retroeng::normalize(at - eye);
    return Shooter{eye, std::atan2(-to.x, -to.z), std::asin(to.y), Vec3{}};
}

WeaponInput firing(bool fire) {
    WeaponInput in;
    in.fire = fire;
    return in;
}

void arm(WeaponSystem& weapons, const Vec3& feet, int weapon, int rounds) {
    weapons.inventory().grant(weapon);
    weapons.inventory().add_ammo(
        weapons.inventory().table().weapons[static_cast<std::size_t>(weapon)].pool,
        rounds);
    WeaponInput select;
    select.select = weapon;
    weapons.tick(select, aim(feet, feet + Vec3{0.0f, eye_up, -100.0f}), dt);
}

/// One tick: the robots, then his weapon (firing at `at` when given).
void step(Rig& rig, const std::optional<Vec3>& at = std::nullopt) {
    rig.robots->tick(dt, rig.soldier.feet);
    const Vec3 target =
        at.value_or(rig.soldier.feet + Vec3{0.0f, eye_up, -100.0f});
    rig.weapons->tick(firing(at.has_value()), aim(rig.soldier.feet, target), dt);
}

Vec3 body(const Enemy& r) {
    return r.root().world.transform_point(Vec3{0.0f, 0.0f, 30.0f});
}

std::unique_ptr<Rig> make(const GameData& data, const std::vector<Box>& boxes,
                          const Vec3& feet) {
    auto rig = std::make_unique<Rig>(data, world(boxes), RobotAi::Improved, feet);
    rig->robots->set_hold_fire(true);
    return rig;
}

// ---------------------------------------------------------------- witnesses

const Box hide_wall{{-3000.0f, 0.0f, -1600.0f}, {3000.0f, 2000.0f, -1500.0f}};
const Vec3 hidden{0.0f, 0.0f, -2600.0f};
/// A pillar between him and the neighbour (it never sees him there).
const Box pillar{{120.0f, 0.0f, -420.0f}, {260.0f, 400.0f, -300.0f}};
constexpr float pi = 3.14159265358979323846f;

/// He shoots the raptor next to another (both facing away), then hides: the
/// neighbour goes at once (no suspicious hold) for where he shot from, not
/// where he went.
void witness_origin_test(const GameData& data) {
    const Vec3 shot_from{0.0f, 0.0f, -700.0f};
    const auto rig = make(data, {hide_wall, pillar}, shot_from);
    Enemy& victim = rig->robots->add(raptor_type, Vec3{}, pi);
    Enemy& witness = rig->robots->add(raptor_type, Vec3{300.0f, 0.0f, 0.0f}, pi);
    arm(*rig->weapons, rig->soldier.feet, uzi, 200);
    for (int t = 0; t < 30; ++t) {
        step(*rig);
    }
    for (int t = 0; t < 60 * 3 && victim.hp() >= victim.max_hp(); ++t) {
        step(*rig, body(victim));
    }

    CHECK(victim.hp() < victim.max_hp());
    rig->soldier.feet = hidden;
    const RobotAlert after = witness.alertness();
    std::set<RobotAlert> states;
    float closest = std::numeric_limits<float>::max();
    for (int t = 0; t < 60 * 15; ++t) {
        step(*rig);
        states.insert(witness.alertness());
        closest = std::min(closest, flat(witness.position(), shot_from));
    }

    CHECK(after == RobotAlert::Investigate);
    CHECK(states.count(RobotAlert::Combat) == 0);
    CHECK(closest < 100.0f);
}

/// A pillar hides him from a raptor 1200 u off that watches the victim: it
/// sees the hit and goes for him at once; facing away it stays idle.
void watcher_test(const GameData& data, bool watches) {
    const Vec3 shot_from{0.0f, 0.0f, -700.0f};
    const Box column{{500.0f, 0.0f, -450.0f}, {700.0f, 400.0f, -250.0f}};
    const auto rig = make(data, {column}, shot_from);
    Enemy& victim = rig->robots->add(raptor_type, Vec3{}, pi);
    const Vec3 at{1200.0f, 0.0f, 0.0f};
    const float yaw = watches ? facing(at, Vec3{}) : facing(at, Vec3{2400.0f, 0.0f, 0.0f});
    Enemy& witness = rig->robots->add(raptor_type, at, yaw);
    arm(*rig->weapons, rig->soldier.feet, uzi, 200);
    for (int t = 0; t < 30; ++t) {
        step(*rig);
    }

    CHECK(!witness.line_of_sight(shot_from));
    for (int t = 0; t < 60 * 3 && victim.hp() >= victim.max_hp(); ++t) {
        step(*rig, body(victim));
    }

    CHECK(victim.hp() < victim.max_hp());
    CHECK(witness.alertness() ==
          (watches ? RobotAlert::Investigate : RobotAlert::Idle));
}

/// He fires from beyond its hearing; the bullets strike the floor next to
/// the raptor: it goes for him at once.
void near_miss_test(const GameData& data) {
    const Vec3 shot_from{0.0f, 0.0f, -1800.0f};
    const auto rig = make(data, {}, shot_from);
    Enemy& raptor = rig->robots->add(raptor_type, Vec3{}, pi);
    arm(*rig->weapons, rig->soldier.feet, uzi, 200);
    for (int t = 0; t < 30; ++t) {
        step(*rig);
    }

    const Vec3 floor{0.0f, 0.0f, -120.0f};
    for (int t = 0; t < 6; ++t) {
        step(*rig, floor);
    }
    // The bullets fly 1700 at 4500 u/s (0x1261b1).
    for (int t = 0; t < 30; ++t) {
        step(*rig);
    }

    CHECK(raptor.alertness() == RobotAlert::Investigate);
    const float start = flat(raptor.position(), shot_from);
    for (int t = 0; t < 60 * 5; ++t) {
        step(*rig);
    }
    CHECK(start - flat(raptor.position(), shot_from) > 200.0f);
}

// ---------------------------------------------------------------- the search

/// A crafted save (a lead and an order past its own, an hour to reach the
/// lead, a sighting at a huge speed) loads held to the robot's limits.
void crafted_search_test(const GameData& data) {
    const auto rig = make(data, {}, hidden);
    rig->robots->add(raptor_type, Vec3{});
    step(*rig);
    RobotSnapshot s = rig->robots->snapshot()[0];
    RobotSearch crafted;
    crafted.seen_vel = Vec3{1e6f, 0.0f, 0.0f};
    crafted.way = Vec3{3.0f, 0.0f, 4.0f};
    crafted.lead = 1000;
    crafted.slot = -5;
    crafted.lead_t = 3600.0f;
    s.memory->search = crafted;
    CHECK(rig->robots->restore({s}));

    const RobotSearch back = *rig->robots->snapshot()[0].memory->search;
    CHECK((back.lead <= 4 && back.slot >= 0 && back.lead_t <= 20.0f &&
           back.seen_vel.length() <= 4001.0f));
    CHECK(std::fabs(1.0f - back.way.length()) < 1e-3f);
}

/// A wall he runs along out of sight (+X), past its end at x 150.
const Box run_wall{{150.0f, 0.0f, -450.0f}, {3000.0f, 2000.0f, -430.0f}};

/// He is seen at the wall's end, runs +X behind it and vanishes. The
/// searchers go to where they lost him, then on along his way, and keep at
/// it for 25 s; two pick different spots.
void search_follows_test(const GameData& data) {
    const Vec3 start{0.0f, 0.0f, -650.0f};
    const auto rig = make(data, {run_wall, hide_wall}, start);
    const Vec3 at[] = {{-80.0f, 0.0f, 0.0f}, {80.0f, 0.0f, 0.0f}};
    Enemy* raptors[2];
    for (int i = 0; i < 2; ++i) {
        raptors[i] = &rig->robots->add(raptor_type, at[i], facing(at[i], start));
    }
    for (int t = 0; t < 60; ++t) {
        step(*rig);
    }
    for (Enemy* r : raptors) {
        CHECK(r->alertness() == RobotAlert::Combat);
    }

    // He runs +X at 250 u/s; once both lost him, he is gone.
    std::optional<Vec3> lost_at[2];
    for (int t = 0; t < 60 * 3 && (!lost_at[0] || !lost_at[1]); ++t) {
        rig->soldier.feet += Vec3{250.0f * dt, 0.0f, 0.0f};
        step(*rig);
        for (int i = 0; i < 2; ++i) {
            if (!lost_at[i] && raptors[i]->alertness() == RobotAlert::Search) {
                lost_at[i] = rig->soldier.feet;
            }
        }
    }

    CHECK((lost_at[0] && lost_at[1]));
    if (!lost_at[0] || !lost_at[1]) {
        return;
    }

    rig->soldier.feet = hidden;
    float along[2] = {0.0f, 0.0f};
    float search_t[2] = {0.0f, 0.0f};
    float apart = 0.0f;
    for (int t = 0; t < 60 * 60; ++t) {
        step(*rig);
        for (int i = 0; i < 2; ++i) {
            if (raptors[i]->alertness() != RobotAlert::Search) {
                continue;
            }
            search_t[i] += dt;
            along[i] = std::max(along[i], raptors[i]->position().x - lost_at[i]->x);
        }
        if (raptors[0]->alertness() == RobotAlert::Search &&
            raptors[1]->alertness() == RobotAlert::Search) {
            apart = std::max(apart, flat(raptors[0]->position(), raptors[1]->position()));
        }
    }

    CHECK(std::max(along[0], along[1]) > 450.0f);
    CHECK((search_t[0] >= 25.0f && search_t[1] >= 25.0f));
    CHECK(apart > 200.0f);
    CHECK((raptors[0]->alertness() == RobotAlert::Idle &&
           raptors[1]->alertness() == RobotAlert::Idle));
}

// ------------------------------------------------- mission 3 (real maps)

/// The map's robots nearest `keep` alone, IMPROVED, on its nav mesh.
struct MapRig {
    std::optional<skynet::LevelCollisionLoad> level;
    skynet::enemies::EnemyModels models;
    skynet::weapons::WeaponTable table;
    Soldier soldier;
    std::unique_ptr<WeaponSystem> weapons;
    std::unique_ptr<Robots> robots;

    MapRig(const GameData& data, int map, const std::vector<Vec3>& keep)
        : level(skynet::LevelCollision::load(data, map)),
          models(&data),
          table(skynet::weapons::WeaponTable::load(data)) {
        if (!level) {
            return;
        }
        retroeng::physics::CollisionWorld& w = *level->collision.world;
        weapons = std::make_unique<WeaponSystem>(table, w);
        weapons->player = &soldier;
        robots = std::make_unique<Robots>(*skynet::data::GameTables::ais(),
                                          models, w, weapons.get(), 7);
        robots->set_ai(RobotAi::Improved);
        robots->set_hold_fire(true);
        robots->populate(level->map);
        const auto start = skynet::PlayerStart::find(
            level->map, level->wld ? &*level->wld : nullptr);
        robots->set_nav(skynet::enemies::RobotNav::bake(
            w, *robots, {start.feet}, "", ""));

        std::vector<const Enemy*> kept;
        for (const Vec3& k : keep) {
            const Enemy* best = nullptr;
            for (const auto& r : robots->all()) {
                if (!r->hidden() &&
                    (best == nullptr || flat(r->position(), k) < flat(best->position(), k))) {
                    best = r.get();
                }
            }
            kept.push_back(best);
        }
        std::vector<int> gone;
        for (const auto& r : robots->all()) {
            if (std::find(kept.begin(), kept.end(), r.get()) == kept.end()) {
                gone.push_back(Robots::id(*r));
            }
        }
        robots->retire(gone);
    }

    retroeng::physics::CollisionWorld& world() { return *level->collision.world; }
};

std::optional<Vec3> floor_at(retroeng::physics::CollisionWorld& w, const Vec3& p) {
    retroeng::physics::Hit hit;
    if (w.raycast(p + Vec3{0.0f, 100.0f, 0.0f}, Vec3{0.0f, -1.0f, 0.0f}, 400.0f, hit)) {
        return hit.point;
    }
    return std::nullopt;
}

bool clear_line(retroeng::physics::CollisionWorld& w, const Vec3& a, const Vec3& b) {
    const Vec3 d = b - a;
    const float len = d.length();
    retroeng::physics::Hit hit;
    return len < 1.0f || !w.raycast(a, d / len, len - 1.0f, hit);
}

/// How far off the robot's facing `p` lies (radians).
float off_facing(const Enemy& r, const Vec3& p) {
    const float tau = 2.0f * pi;
    const float d = std::fmod(
        std::fabs(std::atan2(-(p.x - r.position().x), -(p.z - r.position().z)) - r.yaw()),
        tau);
    return d > pi ? tau - d : d;
}

/// He shoots one of a pair from out of the other's sight: the other goes
/// for him the tick the shot lands, with no suspicious hold.
void witness_at_once_test(const GameData& data, int map, Vec3 a, Vec3 b, int weapon) {
    MapRig rig(data, map, {a, b});
    if (!rig.level) {
        return;
    }

    Enemy* victim = nullptr;
    Enemy* witness = nullptr;
    for (const auto& r : rig.robots->all()) {
        if (!r->alive()) {
            continue;
        }
        if (flat(r->position(), a) < 30.0f) {
            victim = r.get();
        } else {
            witness = r.get();
        }
    }
    CHECK((victim != nullptr && witness != nullptr));
    if (victim == nullptr || witness == nullptr) {
        return;
    }

    // He stands 250-600 u from the victim with a clear line to it, out of
    // the witness's cone or sight.
    std::optional<Vec3> feet;
    for (float r = 250.0f; r <= 600.0f && !feet; r += 50.0f) {
        for (int i = 0; i < 32 && !feet; ++i) {
            const float t = static_cast<float>(i) * 2.0f * pi / 32.0f;
            const std::optional<Vec3> f = floor_at(
                rig.world(), victim->position() + Vec3{std::sin(t), 0.0f, std::cos(t)} * r);
            if (f && clear_line(rig.world(), *f + Vec3{0.0f, 75.0f, 0.0f}, victim->centre()) &&
                (off_facing(*witness, *f) > 1.4f || !witness->line_of_sight(*f))) {
                feet = f;
            }
        }
    }

    CHECK(feet.has_value());
    if (!feet) {
        return;
    }

    rig.soldier.feet = *feet;
    arm(*rig.weapons, *feet, weapon, 400);
    int t = 0;
    for (; t < 60; ++t) {
        rig.robots->tick(dt, rig.soldier.feet);
        rig.weapons->tick(firing(false), aim(*feet, body(*victim)), dt);
    }
    for (; t < 60 * 6 && victim->hp() >= victim->max_hp(); ++t) {
        rig.robots->tick(dt, rig.soldier.feet);
        rig.weapons->tick(firing(true), aim(*feet, body(*victim)), dt);
    }

    CHECK(victim->hp() < victim->max_hp());
    const RobotAlert struck = witness->alertness();
    std::set<RobotAlert> states;
    for (int i = 0; i < 60 * 3; ++i) {
        rig.robots->tick(dt, rig.soldier.feet);
        rig.weapons->tick(firing(false), aim(*feet, body(*victim)), dt);
        states.insert(witness->alertness());
    }

    CHECK((struck == RobotAlert::Investigate || struck == RobotAlert::Combat));
    CHECK(states.count(RobotAlert::Suspicious) == 0);
}

/// MAP.233: a raptor sees him, he walks round a corner and down the ramp out
/// of its sight, and stands there. It goes where it lost him, on along his
/// way down the ramp, and finds him.
void search_round_corner_test(const GameData& data) {
    MapRig rig(data, 233, {Vec3{10927.0f, 0.0f, -10591.0f}});
    if (!rig.level) {
        return;
    }

    Enemy* raptor = nullptr;
    for (const auto& r : rig.robots->all()) {
        if (r->alive()) {
            raptor = r.get();
        }
    }
    CHECK((raptor != nullptr && raptor->nav_body() != nullptr));
    if (raptor == nullptr || raptor->nav_body() == nullptr) {
        return;
    }

    skynet::navigation::NavQuery* nav =
        rig.robots->nav()->query_for(*raptor->nav_body());
    const Vec3 p1{11057.0f, -576.0f, -10861.0f};
    std::vector<Vec3> way;
    CHECK((nav != nullptr &&
           nav->find_path(p1, Vec3{11427.0f, -703.0f, -11014.0f}, way) ==
               skynet::navigation::PathResult::Found));
    CHECK(raptor->line_of_sight(p1));
    if (way.empty()) {
        return;
    }

    rig.soldier.feet = way[0];
    for (int t = 0; t < 60 && raptor->alertness() != RobotAlert::Combat; ++t) {
        rig.robots->tick(dt, rig.soldier.feet);
    }

    CHECK(raptor->alertness() == RobotAlert::Combat);
    std::size_t leg = 1;
    std::vector<RobotAlert> order;
    for (int t = 0; t < 60 * 50; ++t) {
        // He walks the way at 250 u/s.
        if (leg < way.size()) {
            const Vec3 to = way[leg] - rig.soldier.feet;
            const float stride = 250.0f * dt;
            rig.soldier.feet = to.length() <= stride
                                   ? way[leg++]
                                   : rig.soldier.feet + retroeng::normalize(to) * stride;
        }

        rig.robots->tick(dt, rig.soldier.feet);
        if (order.empty() || order.back() != raptor->alertness()) {
            order.push_back(raptor->alertness());
        }
    }

    const auto lost = std::find(order.begin(), order.end(), RobotAlert::Search);
    CHECK((lost != order.end() && lost != order.begin() &&
           std::find(lost, order.end(), RobotAlert::Combat) != order.end()));
}

}  // namespace

TEST_SUITE("robot_witness") {

TEST_CASE("robot_witness: game data") {
    const std::unique_ptr<GameData> data = real_data();
    if (data == nullptr) {
        return;
    }

    witness_origin_test(*data);
    watcher_test(*data, true);
    watcher_test(*data, false);
    near_miss_test(*data);
    crafted_search_test(*data);
    search_follows_test(*data);
    witness_at_once_test(*data, 230, Vec3{13026.0f, 0.0f, -51262.0f},
                         Vec3{12642.0f, 0.0f, -51326.0f}, uzi);
    witness_at_once_test(*data, 233, Vec3{10745.0f, 0.0f, -10762.0f},
                         Vec3{10927.0f, 0.0f, -10591.0f}, uzi);
    witness_at_once_test(*data, 233, Vec3{10745.0f, 0.0f, -10762.0f},
                         Vec3{10927.0f, 0.0f, -10591.0f}, shotgun);
    search_round_corner_test(*data);
}

}  // TEST_SUITE

}  // namespace skynet_tests
