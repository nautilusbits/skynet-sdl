// Port of the C# port's navigation checks (no C# test file ships for these; the
// behaviour is NavMesh/NavQuery's): a flat floor bakes, a point above it lands
// on it, a path runs straight across it, a wall splits it, and a saved mesh
// comes back equal.

#include "support/test_support.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "retroeng/core/file_io.h"

#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/primitives.h"
#include "world/navigation/nav_agent.h"
#include "gameplay/navigation/nav_agents.h"
#include "world/navigation/nav_cache.h"
#include "world/navigation/nav_mesh.h"
#include "world/navigation/nav_query.h"

namespace skynet_tests {

using retroeng::Vec3;
using retroeng::physics::Box;
using retroeng::physics::CollisionWorld;
using retroeng::physics::TriangleSource;
using retroeng::physics::Triangle;

namespace {

/// Triangles given as they are (a test's own world).
class Soup final : public TriangleSource {
public:
    explicit Soup(std::vector<Triangle> triangles)
        : triangles_(std::move(triangles)) {}

    Box bounds() const override {
        Box box = Box::empty();
        for (const Triangle& t : triangles_) {
            box.min = retroeng::min(box.min, t.min());
            box.max = retroeng::max(box.max, t.max());
        }
        return box;
    }

    void gather(const Box& box, std::vector<Triangle>& into) const override {
        for (const Triangle& t : triangles_) {
            const Vec3 low = t.min();
            const Vec3 high = t.max();
            if (high.x < box.min.x || low.x > box.max.x ||
                high.y < box.min.y || low.y > box.max.y ||
                high.z < box.min.z || low.z > box.max.z) {
                continue;
            }
            into.push_back(t);
        }
    }

private:
    std::vector<Triangle> triangles_;
};

/// A flat floor `size` square at `y`, two triangles.
std::vector<Triangle> floor_at(float y, float size) {
    const float h = size * 0.5f;
    const Vec3 a{-h, y, -h};
    const Vec3 b{h, y, -h};
    const Vec3 c{h, y, h};
    const Vec3 d{-h, y, h};
    return {{a, b, c, 0}, {a, c, d, 0}};
}

/// A wall standing on the floor along z, `height` tall, split into `segments`.
std::vector<Triangle> wall(float x, float y, float half_length, float height,
                           int segments) {
    std::vector<Triangle> out;
    for (int i = 0; i < segments; ++i) {
        const float z0 = -half_length + 2.0f * half_length *
                                           static_cast<float>(i) /
                                           static_cast<float>(segments);
        const float z1 = -half_length + 2.0f * half_length *
                                           static_cast<float>(i + 1) /
                                           static_cast<float>(segments);
        const Vec3 low0{x, y, z0};
        const Vec3 low1{x, y, z1};
        const Vec3 top0{x, y + height, z0};
        const Vec3 top1{x, y + height, z1};
        out.push_back(Triangle{low0, low1, top1, 0});
        out.push_back(Triangle{low0, top1, top0, 0});
    }
    return out;
}

// A flat floor bakes; points snap onto it and a path crosses it.
void floor_bake_test() {
    CollisionWorld world;
    Soup floor(floor_at(0.0f, 2048.0f));
    world.add(floor);

    const skynet::navigation::NavAgent& agent =
        skynet::navigation::nav_agents::soldier();
    skynet::navigation::NavBuild cells =
        skynet::navigation::nav_agents::soldier_cells();

    const std::shared_ptr<skynet::navigation::NavMesh> mesh =
        skynet::navigation::NavMesh::build(world, agent, cells);
    CHECK(mesh != nullptr);
    if (!mesh) {
        return;
    }

    const std::vector<std::vector<Vec3>> outlines = mesh->outlines();
    CHECK(!outlines.empty());

    skynet::navigation::NavQuery query(mesh);
    Vec3 on_mesh;
    CHECK(query.nearest(Vec3{100.0f, 40.0f, -100.0f},
                        Vec3{64.0f, 152.0f, 64.0f}, on_mesh));
    CHECK(std::fabs(on_mesh.y) < 8.0f);
    CHECK(std::fabs(on_mesh.x - 100.0f) < 40.0f);
    CHECK(std::fabs(on_mesh.z + 100.0f) < 40.0f);

    // A path across the floor: the snapped start and end, straight in between.
    std::vector<Vec3> corners;
    const skynet::navigation::PathResult result = query.find_path(
        Vec3{-400.0f, 0.0f, -400.0f}, Vec3{400.0f, 0.0f, 400.0f}, corners);
    CHECK(result == skynet::navigation::PathResult::Found);
    CHECK(corners.size() >= 2);
    if (!corners.empty()) {
        const Vec3& last = corners.back();
        CHECK(std::fabs(last.x - 400.0f) < 40.0f);
        CHECK(std::fabs(last.z - 400.0f) < 40.0f);
    }

    // A clear walk along the floor: no edge stops it.
    Vec3 hit;
    CHECK(!query.raycast(Vec3{-300.0f, 0.0f, 0.0f}, Vec3{300.0f, 0.0f, 0.0f},
                         hit));

    // The same collision hashes the same: a cached mesh stays fresh.
    CHECK(mesh->is_for(world, agent, cells));
    CHECK(mesh->source() ==
          skynet::navigation::NavMesh::hash(world));
    // Another agent, or a cell size the mesh was not baked at: stale.
    CHECK(!mesh->is_for(world, skynet::navigation::nav_agents::walker(),
                        cells));
    skynet::navigation::NavBuild other_cells = cells;
    other_cells.cell_size = 16.0f;
    CHECK(!mesh->is_for(world, agent, other_cells));
}

// A point far off the mesh lands nowhere (a whole world without a floor).
void no_mesh_test() {
    CollisionWorld world;
    Soup nothing(std::vector<Triangle>{});
    world.add(nothing);

    const std::shared_ptr<skynet::navigation::NavMesh> mesh =
        skynet::navigation::NavMesh::build(
            world, skynet::navigation::nav_agents::soldier(),
            skynet::navigation::nav_agents::soldier_cells());
    CHECK(mesh == nullptr);
}

// A wall the agent cannot walk over splits the floor: the far side is cut off.
void wall_splits_test() {
    CollisionWorld world;
    std::vector<Triangle> triangles = floor_at(0.0f, 2048.0f);
    const std::vector<Triangle> barrier =
        wall(0.0f, 0.0f, 1024.0f, 200.0f, 8);
    triangles.insert(triangles.end(), barrier.begin(), barrier.end());
    Soup soup(std::move(triangles));
    world.add(soup);

    const std::shared_ptr<skynet::navigation::NavMesh> mesh =
        skynet::navigation::NavMesh::build(
            world, skynet::navigation::nav_agents::soldier(),
            skynet::navigation::nav_agents::soldier_cells());
    CHECK(mesh != nullptr);
    if (!mesh) {
        return;
    }

    skynet::navigation::NavQuery query(mesh);
    std::vector<Vec3> corners;
    const skynet::navigation::PathResult result = query.find_path(
        Vec3{-400.0f, 0.0f, 0.0f}, Vec3{400.0f, 0.0f, 0.0f}, corners);
    // The goal is across the wall: the walk stops at the nearest reachable
    // point, so the path is partial and never crosses x = 0 by far.
    CHECK(result == skynet::navigation::PathResult::Partial);
    if (!corners.empty()) {
        CHECK(corners.back().x < 40.0f);
    }

    // A walk into the wall is stopped at it.
    Vec3 hit;
    CHECK(query.raycast(Vec3{-300.0f, 0.0f, 0.0f}, Vec3{300.0f, 0.0f, 0.0f},
                        hit));
    CHECK(hit.x < 40.0f);
}

// A saved mesh comes back with the same polygons and answers the same queries.
void save_and_load_test() {
    CollisionWorld world;
    Soup floor(floor_at(0.0f, 1024.0f));
    world.add(floor);

    const skynet::navigation::NavAgent& agent =
        skynet::navigation::nav_agents::soldier();
    const skynet::navigation::NavBuild& cells =
        skynet::navigation::nav_agents::soldier_cells();

    const std::shared_ptr<skynet::navigation::NavMesh> mesh =
        skynet::navigation::NavMesh::build(world, agent, cells);
    CHECK(mesh != nullptr);
    if (!mesh) {
        return;
    }

    const TempFile file(std::vector<std::uint8_t>{});
    CHECK(mesh->save(file.path()));

    const std::shared_ptr<skynet::navigation::NavMesh> loaded =
        skynet::navigation::NavMesh::load(file.path());
    CHECK(loaded != nullptr);
    if (!loaded) {
        return;
    }

    CHECK(loaded->agent() == mesh->agent());
    CHECK(loaded->settings() == mesh->settings());
    CHECK_EQ(mesh->source(), loaded->source());
    CHECK_EQ(mesh->outlines().size(), loaded->outlines().size());
    CHECK(loaded->is_for(world, agent, cells));

    skynet::navigation::NavQuery query(loaded);
    Vec3 on_mesh;
    CHECK(query.nearest(Vec3{0.0f, 60.0f, 0.0f}, Vec3{64.0f, 152.0f, 64.0f},
                        on_mesh));
    CHECK(std::fabs(on_mesh.y) < 8.0f);

    std::vector<Vec3> corners;
    CHECK(query.find_path(Vec3{-200.0f, 0.0f, 0.0f},
                          Vec3{200.0f, 0.0f, 0.0f}, corners) ==
          skynet::navigation::PathResult::Found);
    CHECK(corners.size() >= 2);

    // Another file is not a mesh of this version: null.
    const TempFile rubbish(std::vector<std::uint8_t>{1, 2, 3, 4, 5, 6, 7, 8,
                                                    9, 10});
    CHECK(skynet::navigation::NavMesh::load(rubbish.path()) == nullptr);
}

// The cache keeps a mesh only for the collision it was baked from.
void cache_test() {
    CollisionWorld world;
    Soup floor(floor_at(0.0f, 1024.0f));
    world.add(floor);

    const skynet::navigation::NavAgent& agent =
        skynet::navigation::nav_agents::soldier();
    const skynet::navigation::NavBuild& cells =
        skynet::navigation::nav_agents::soldier_cells();

    const std::string folder = unique_temp_dir("skynet_nav_cache").string();

    const std::shared_ptr<skynet::navigation::NavMesh> first =
        skynet::navigation::NavCache::get("test", world, agent, cells,
                                                folder);
    CHECK(first != nullptr);
    // Every bake is kept, a fast one too (a demo's map loads it next time).
    CHECK(retroeng::file_exists(
        skynet::navigation::NavCache::path_of(folder, "test")));

    // It comes back as the cached one.
    const std::shared_ptr<skynet::navigation::NavMesh> cached =
        skynet::navigation::NavCache::get("test", world, agent, cells,
                                                folder);
    CHECK(cached != nullptr);
    if (cached && first) {
        CHECK_EQ(first->source(), cached->source());
        CHECK_EQ(first->outlines().size(), cached->outlines().size());
    }

    std::filesystem::remove_all(folder);
}

/// A floor quad from (x0, z0) to (x1, z1) at height 0.
void add_floor(std::vector<Triangle>& into, float x0, float z0, float x1,
               float z1) {
    const Vec3 a{x0, 0.0f, z0};
    const Vec3 b{x1, 0.0f, z0};
    const Vec3 c{x1, 0.0f, z1};
    const Vec3 d{x0, 0.0f, z1};
    into.push_back(Triangle{a, b, c, 0});
    into.push_back(Triangle{a, c, d, 0});
}

// Two floors with a pit between: the far one off the flood from the near one
// (NavMeshTests.cs); a capped search stops at its cap and says so.
void flood_and_node_cap_test() {
    CollisionWorld world;
    std::vector<Triangle> triangles;
    add_floor(triangles, -1000.0f, 0.0f, 1000.0f, 1500.0f);
    add_floor(triangles, -1000.0f, -2000.0f, 1000.0f, -600.0f);
    Soup floors(std::move(triangles));
    world.add(floors);
    const std::shared_ptr<skynet::navigation::NavMesh> mesh =
        skynet::navigation::NavMesh::build(
            world, skynet::navigation::nav_agents::soldier(),
            skynet::navigation::nav_agents::soldier_cells());
    CHECK(mesh != nullptr);
    if (!mesh) {
        return;
    }

    skynet::navigation::NavQuery query(mesh);
    const std::unordered_set<std::uint64_t> reached =
        query.flood({Vec3{0.0f, 0.0f, 700.0f}});
    CHECK(reached.count(query.end_poly(Vec3{800.0f, 0.0f, 100.0f})) != 0);
    CHECK(reached.count(query.end_poly(Vec3{0.0f, 0.0f, -1200.0f})) == 0);

    // Uncapped enough: it expands every polygon it reaches.
    std::vector<Vec3> corners;
    query.find_path(Vec3{0.0f, 0.0f, 700.0f}, Vec3{0.0f, 0.0f, -1200.0f},
                    corners, nullptr, 100000);
    const int all = query.nodes();
    CHECK(!query.out_of_nodes());
    CHECK(all > 2);

    query.find_path(Vec3{0.0f, 0.0f, 700.0f}, Vec3{0.0f, 0.0f, -1200.0f},
                    corners, nullptr, 2);
    CHECK(query.out_of_nodes());
    CHECK_EQ(2, query.nodes());
}

}  // namespace

TEST_SUITE("navigation") {

TEST_CASE("navigation: floor bake test") {
    floor_bake_test();
}

TEST_CASE("navigation: no mesh test") {
    no_mesh_test();
}

TEST_CASE("navigation: wall splits test") {
    wall_splits_test();
}

TEST_CASE("navigation: save and load test") {
    save_and_load_test();
}

TEST_CASE("navigation: cache test") {
    cache_test();
}

TEST_CASE("navigation: flood and node cap test") {
    flood_and_node_cap_test();
}

}  // TEST_SUITE

}  // namespace skynet_tests
