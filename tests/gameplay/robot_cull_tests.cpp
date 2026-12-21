// Robots culled indoors by the cell PVS (CellPvs, PvsView): from the
// corridor of mission 1's base (MAP.214) a robot behind walls is not drawn,
// one in plain sight is, and no point in plain sight of any eye over the
// map's floors is ever culled. Needs SKYNET_TEST_DATA; skipped without it.

#include "support/test_support.h"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <optional>
#include <vector>

#include "data/game_tables.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "gameplay/enemies/enemy.h"
#include "gameplay/enemies/enemy_models.h"
#include "gameplay/enemies/robots.h"
#include "world/behaviour/behaviour_model.h"
#include "world/collision/level_collision.h"
#include "world/visibility/cell_pvs.h"
#include "world/visibility/pvs_view.h"

namespace skynet_tests {

namespace {

using retroeng::Vec3;
using retroeng::physics::CollisionWorld;
using retroeng::physics::Hit;
using skynet::formats::GameData;
using skynet::visibility::CellPvs;
using skynet::visibility::PvsReach;
using skynet::visibility::PvsView;

constexpr int base_map = 214;
constexpr float eye_up = 75.0f;
/// The owner's spot: the corridor near these feet, only the corridor seen.
const Vec3 corridor_feet{6152.0f, -64.0f, -6187.0f};
/// A robot rooms away from it (the base's west end).
const Vec3 walled_robot{3600.0f, -124.0f, -4912.0f};
/// An eye with a robot in plain sight 850 u off (past PvsView::near).
const Vec3 open_eye{4305.0f, -52.5f, -5058.8f};
const Vec3 open_robot{3767.0f, -127.5f, -4403.0f};
/// A robot's middle over its root.
constexpr float body_up = 40.0f;
/// The maps the sight sweep runs on: the base's two.
constexpr int swept_maps[] = {214, 215};
/// ENHANCED draws ORIGINAL's robots and at most this many more, the ones
/// just round a corner of a seen cell (their shadows may reach the view).
constexpr int corner_extra = 2;

std::unique_ptr<GameData> real_data() {
    const char* dir = std::getenv("SKYNET_TEST_DATA");
    if (dir == nullptr || *dir == '\0') {
        return nullptr;
    }
    return GameData::open(dir);
}

/// MAP.214's static world (movers and breakables out, as MapWorld's level)
/// and its robots.
struct BaseRig {
    explicit BaseRig(const GameData& data) : BaseRig(data, base_map) {}

    std::optional<skynet::formats::MapFile> map;
    skynet::formats::TransfrmPrs transfrm;
    skynet::LevelCollisionWorld collision;
    skynet::enemies::EnemyModels models;
    std::unique_ptr<skynet::enemies::Robots> robots;

    BaseRig(const GameData& data, int number)
        : map(data.load_map(number)),
          transfrm(skynet::behaviour::BehaviourModel::load_transfrm(data)),
          models(&data) {
        if (!map) {
            return;
        }
        const skynet::formats::MapFile& m = *map;
        const skynet::formats::TransfrmPrs& t = transfrm;
        collision = skynet::LevelCollision::build(
            data, m, nullptr, [&m, &t](const skynet::formats::MapEntity& e) {
                return skynet::behaviour::BehaviourModel::is_dynamic(m, e, t);
            });
        robots = std::make_unique<skynet::enemies::Robots>(
            *skynet::data::GameTables::ais(), models, *collision.world);
        robots->populate(m);
    }
};

/// The root of the live robot nearest `spot`.
Vec3 nearest(const skynet::enemies::Robots& robots, const Vec3& spot) {
    Vec3 best = spot;
    float best_d = -1.0f;
    for (const auto& r : robots.all()) {
        if (r->hidden() || !r->alive()) {
            continue;
        }
        const Vec3 at = r->root().world.translation();
        const float d = (at - spot).length();
        if (best_d < 0.0f || d < best_d) {
            best = at;
            best_d = d;
        }
    }
    return best;
}

/// The live robots `view` draws.
int drawn_by(const skynet::enemies::Robots& robots, const PvsView& view) {
    int drawn = 0;
    for (const auto& r : robots.all()) {
        if (r->hidden() || !r->alive()) {
            continue;
        }
        drawn += view.draws(r->root().world.translation()) ? 1 : 0;
    }
    return drawn;
}

/// The map's player start (Level::find_start: the first type-0 marker).
std::optional<Vec3> start_of(const skynet::formats::MapFile& map) {
    constexpr int start_marker = 0;
    constexpr float marker_up = 16.0f;
    for (const skynet::formats::MapEntity& e : map.entities()) {
        if (e.variant() != skynet::formats::MapEntityVariant::Sprite ||
            e.marker_type != start_marker) {
            continue;
        }
        return Vec3{static_cast<float>(e.x),
                    -(static_cast<float>(e.y) + marker_up),
                    -static_cast<float>(e.z)};
    }
    return std::nullopt;
}

bool in_sight(CollisionWorld& world, const Vec3& a, const Vec3& b) {
    const Vec3 d = b - a;
    const float length = d.length();
    Hit hit;
    return !world.raycast(a, d / length, length, hit);
}

/// Every covered floor under a grid of columns `step` apart (off the
/// probes' grid) over the world's box.
std::vector<Vec3> floors(CollisionWorld& world, float step) {
    constexpr float least_room = 100.0f;
    retroeng::physics::Box box = retroeng::physics::Box::empty();
    for (const retroeng::physics::TriangleSource* source : world.sources()) {
        const retroeng::physics::Box part = source->bounds();
        box.min = retroeng::min(box.min, part.min);
        box.max = retroeng::max(box.max, part.max);
    }

    std::vector<Vec3> out;
    for (float x = box.min.x + 1.0f; x < box.max.x; x += step) {
        for (float z = box.min.z + 1.0f; z < box.max.z; z += step) {
            float y = box.max.y + 1.0f;
            Hit hit;
            while (world.raycast(Vec3{x, y, z}, Vec3{0.0f, -1.0f, 0.0f},
                                 y - box.min.y + 1.0f, hit)) {
                y = hit.point.y - 0.5f;
                Hit roof;
                const bool covered = world.raycast(
                    hit.point + Vec3{0.0f, 0.5f, 0.0f}, Vec3{0.0f, 1.0f, 0.0f},
                    1000.0f, roof);
                if (hit.normal.y > 0.5f && covered && roof.time > least_room) {
                    out.push_back(hit.point);
                }
            }
        }
    }
    return out;
}

/// Every eye over a floor of MAP.`number` against every robot's middle
/// over a floor, at any distance (the cells alone, no near radius): what a
/// clear ray joins the PVS must join.
void sweep(const GameData& data, int number) {
    BaseRig rig(data, number);
    REQUIRE(rig.collision.world != nullptr);
    CollisionWorld& world = *rig.collision.world;
    const std::shared_ptr<const CellPvs> pvs = CellPvs::bake(world);

    constexpr float step = 37.0f;
    const std::vector<Vec3> spots = floors(world, step);
    REQUIRE(spots.size() > 100);
    int pairs = 0;
    int missed = 0;
    for (const Vec3& feet : spots) {
        const Vec3 eye = feet + Vec3{0.0f, eye_up, 0.0f};
        const int from = pvs->cell_at(eye);
        for (const Vec3& root : spots) {
            const Vec3 body = root + Vec3{0.0f, body_up, 0.0f};
            const int to = pvs->cell_at(root);
            if (from == CellPvs::none || to == CellPvs::none ||
                !in_sight(world, eye, body)) {
                continue;
            }
            ++pairs;
            if (!pvs->sees(from, to)) {
                ++missed;
                MESSAGE("culled in sight: eye " << eye.x << "," << eye.y << ","
                                                << eye.z << " robot " << root.x
                                                << "," << root.y << "," << root.z);
            }
        }
    }
    MESSAGE("MAP." << number << ": " << pairs << " pairs in sight over "
                   << spots.size() << " floors, " << pvs->count() << " cells");
    CHECK(missed == 0);
}

}  // namespace

TEST_SUITE("robot_cull") {

TEST_CASE("robot_cull: the base corridor hides robots behind walls") {
    const auto data = real_data();
    if (!data) {
        MESSAGE("skipped: no SKYNET_TEST_DATA");
        return;
    }
    BaseRig rig(*data);
    REQUIRE(rig.map.has_value());
    REQUIRE(rig.collision.world != nullptr);
    CollisionWorld& world = *rig.collision.world;

    const auto started = std::chrono::steady_clock::now();
    const std::shared_ptr<const CellPvs> pvs = CellPvs::bake(world);
    MESSAGE("baked in " << std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now() - started)
                               .count()
                        << " ms");
    REQUIRE(pvs->count() > 0);

    // From the corridor: the robot rooms away is culled, with its shadow.
    const Vec3 eye = corridor_feet + Vec3{0.0f, eye_up, 0.0f};
    REQUIRE(pvs->cell_at(eye) != CellPvs::none);
    const Vec3 walled = nearest(*rig.robots, walled_robot);
    CHECK((walled - walled_robot).length() < 1.0f);
    CHECK(!in_sight(world, eye, walled + Vec3{0.0f, body_up, 0.0f}));
    PvsView view;
    view.look(pvs, eye, PvsReach::Shadow);
    CHECK(!view.draws(walled));

    // The set has no facing: yaw -197 and the look back south draw alike.
    PvsView sight;
    sight.look(pvs, eye, PvsReach::Sight);
    const int drawn = drawn_by(*rig.robots, view);
    const int seen = drawn_by(*rig.robots, sight);
    PvsView all;
    all.look(nullptr, eye, PvsReach::Sight);
    const int total = drawn_by(*rig.robots, all);
    MESSAGE(drawn << " (ENHANCED), " << seen << " (ORIGINAL) of " << total
                  << " robots drawn from the corridor, " << pvs->count()
                  << " cells");
    CHECK(drawn < total);
    CHECK(drawn >= seen);
    CHECK(drawn <= seen + corner_extra);

    // A robot in plain sight past the near radius stays.
    const Vec3 open = nearest(*rig.robots, open_robot);
    REQUIRE(in_sight(world, open_eye, open + Vec3{0.0f, body_up, 0.0f}));
    REQUIRE((open - open_eye).length() > PvsView::near);
    sight.look(pvs, open_eye, PvsReach::Sight);
    CHECK(sight.draws(open));
}

TEST_CASE("robot_cull: robots drawn from the base's starts") {
    const auto data = real_data();
    if (!data) {
        MESSAGE("skipped: no SKYNET_TEST_DATA");
        return;
    }
    for (const int number : swept_maps) {
        BaseRig rig(*data, number);
        REQUIRE(rig.collision.world != nullptr);
        const std::optional<Vec3> start = start_of(*rig.map);
        REQUIRE(start.has_value());
        const std::shared_ptr<const CellPvs> pvs =
            CellPvs::bake(*rig.collision.world);

        const Vec3 eye = *start + Vec3{0.0f, eye_up, 0.0f};
        PvsView shadow;
        shadow.look(pvs, eye, PvsReach::Shadow);
        PvsView sight;
        sight.look(pvs, eye, PvsReach::Sight);
        PvsView all;
        all.look(nullptr, eye, PvsReach::Sight);
        const int drawn = drawn_by(*rig.robots, shadow);
        const int seen = drawn_by(*rig.robots, sight);
        MESSAGE("MAP." << number << " start: " << drawn << " (ENHANCED), "
                       << seen << " (ORIGINAL) of "
                       << drawn_by(*rig.robots, all) << " robots drawn");
        // Counted, not bounded: MAP.215's start room has three robots one
        // cell past what it sees.
        CHECK(drawn >= seen);
    }
}

TEST_CASE("robot_cull: nothing in plain sight is culled") {
    const auto data = real_data();
    if (!data) {
        MESSAGE("skipped: no SKYNET_TEST_DATA");
        return;
    }
    for (const int number : swept_maps) {
        sweep(*data, number);
    }
}

}  // TEST_SUITE

}  // namespace skynet_tests
