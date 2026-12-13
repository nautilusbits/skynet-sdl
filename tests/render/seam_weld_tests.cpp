// SeamWeld (#101): the enhanced look closes the slits where props miss each
// other by a unit or two; the DOS world mesh stays as baked. The data tests
// run with SKYNET_TEST_DATA (SkyNET's folder; Future Shock's found beside it)
// and pass without.

#include "support/test_support.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/vertex.h"
#include "formats/game_data.h"
#include "render/enhanced/seam_weld.h"
#include "world/baking/map_baker.h"
#include "world/baking/map_block.h"

namespace skynet_tests {

using retroeng::Vec3;
using retroeng::render::Vertex;
using skynet::baking::BlockBucket;
using skynet::baking::BlockPiece;
using skynet::baking::MapBaker;
using skynet::enhanced::SeamWeld;
using skynet::formats::GameData;
using skynet::formats::GameDataLocator;

namespace {

/// A place, quantized to 1/8 unit (a weld's middle can fall on a half).
using Place = std::tuple<int, int, int>;

Place place_of(const Vec3& p) {
    constexpr float scale = 8.0f;
    return Place{static_cast<int>(std::nearbyint(p.x * scale)),
                 static_cast<int>(std::nearbyint(p.y * scale)),
                 static_cast<int>(std::nearbyint(p.z * scale))};
}

/// The corners of the open edges (used by one triangle) of `buckets`, one per
/// place, inside the box `min`-`max`.
std::vector<Vec3> open_corners(const std::vector<BlockBucket>& buckets,
                               const Vec3& min, const Vec3& max) {
    std::map<std::pair<Place, Place>, int> uses;
    std::map<Place, Vec3> where;
    for (const BlockBucket& b : buckets) {
        for (std::size_t i = 0; i + 2 < b.indices.size(); i += 3) {
            for (int k = 0; k < 3; ++k) {
                const Vec3& p = b.vertices[b.indices[i + k]].position;
                const Vec3& q = b.vertices[b.indices[i + (k + 1) % 3]].position;
                Place a = place_of(p);
                Place c = place_of(q);
                where[a] = p;
                where[c] = q;
                if (c < a) {
                    std::swap(a, c);
                }
                ++uses[{a, c}];
            }
        }
    }

    std::map<Place, Vec3> open;
    for (const auto& [edge, count] : uses) {
        if (count != 1) {
            continue;
        }
        open[edge.first] = where[edge.first];
        open[edge.second] = where[edge.second];
    }

    // In x order: a pair's search stops past `reach`.
    std::vector<Vec3> result;
    for (const auto& [key, p] : open) {
        if (p.x >= min.x && p.x <= max.x && p.y >= min.y && p.y <= max.y &&
            p.z >= min.z && p.z <= max.z) {
            result.push_back(p);
        }
    }
    std::sort(result.begin(), result.end(),
              [](const Vec3& a, const Vec3& b) { return a.x < b.x; });
    return result;
}

/// Pairs of open corners closer than SeamWeld::reach that do not meet.
int slits(const std::vector<Vec3>& corners) {
    int count = 0;
    for (std::size_t i = 0; i < corners.size(); ++i) {
        for (std::size_t j = i + 1; j < corners.size(); ++j) {
            if (corners[j].x - corners[i].x > SeamWeld::reach) {
                break;
            }
            const float d = retroeng::distance(corners[i], corners[j]);
            if (d > 0.0f && d <= SeamWeld::reach) {
                ++count;
            }
        }
    }
    return count;
}

/// A flat quad on y = 0 from z `from` to `to`, x 0-10: Up runs its far side
/// (z = to) +x and its near side -x, Down the other way.
enum class Winding { Up, Down };

BlockBucket quad(float from, float to, Winding winding = Winding::Up) {
    BlockBucket b;
    b.key.flat = 1;
    for (const Vec3& p : {Vec3{0.0f, 0.0f, from}, Vec3{0.0f, 0.0f, to},
                          Vec3{10.0f, 0.0f, to}, Vec3{10.0f, 0.0f, from}}) {
        Vertex v;
        v.position = p;
        b.vertices.push_back(v);
    }
    b.indices = winding == Winding::Up
                    ? std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3}
                    : std::vector<std::uint32_t>{0, 2, 1, 0, 3, 2};
    b.pieces.push_back(BlockPiece{0, 0, 0, 6, Vec3{0.0f, 0.0f, from},
                                  Vec3{10.0f, 0.0f, to}});
    return b;
}

const Vec3 everywhere_min{-1e9f, -1e9f, -1e9f};
const Vec3 everywhere_max{1e9f, 1e9f, 1e9f};

std::unique_ptr<GameData> shock_data() {
    const char* dir = std::getenv("SKYNET_TEST_DATA");
    if (dir == nullptr || *dir == '\0') {
        return nullptr;
    }
    const std::optional<std::string> fs = GameDataLocator::other_game_dir(dir);
    return fs ? GameData::open(*fs, dir) : nullptr;
}

}  // namespace

TEST_SUITE("seam_weld") {

// Two quads 1.75 apart, wound alike: the slit closes on its middle line.
TEST_CASE("seam_weld: slit closes") {
    const std::vector<BlockBucket> world{quad(0.0f, 10.0f),
                                         quad(11.75f, 20.0f)};
    CHECK_EQ(2, slits(open_corners(world, everywhere_min, everywhere_max)));

    const SeamWeld::Result welded = SeamWeld::weld(world);
    CHECK_EQ(4, welded.moved);
    CHECK_EQ(0, slits(open_corners(welded.buckets, everywhere_min,
                                   everywhere_max)));
    CHECK(welded.buckets[0].vertices[1].position.z ==
          doctest::Approx(10.875f));
    CHECK(welded.buckets[1].vertices[0].position.z ==
          doctest::Approx(10.875f));
    CHECK(welded.buckets[1].pieces[0].min.z == doctest::Approx(10.875f));

    // The input stays as baked: ORIGINAL draws it.
    CHECK_EQ(10.0f, world[0].vertices[1].position.z);
    CHECK_EQ(11.75f, world[1].vertices[0].position.z);
}

// Farther than reach, wound the same way (a copy, not a joint) or both sides
// of one thin quad (welding would fold it flat): kept.
TEST_CASE("seam_weld: far, alike or thin kept") {
    CHECK_EQ(0, SeamWeld::weld({quad(0.0f, 1.5f)}).moved);
    CHECK_EQ(0, SeamWeld::weld({quad(0.0f, 10.0f), quad(13.0f, 20.0f)}).moved);
    CHECK_EQ(0, SeamWeld::weld({quad(0.0f, 10.0f),
                                quad(11.75f, 20.0f, Winding::Down)})
                    .moved);
}

// MAP.035's sewer (#101): the junction ring at x 24096 misses the pipe by up
// to 2 units; DOS and ORIGINAL show the sky through it, ENHANCED closes it.
TEST_CASE("seam_weld: MAP.035 sewer ring closes") {
    const auto data = shock_data();
    if (!data) {
        std::fprintf(stderr, "seam weld: no Future Shock data, skipped\n");
        return;
    }
    const auto block = MapBaker::bake(*data, 35);
    REQUIRE(block.has_value());

    const Vec3 ring_min{24080.0f, -2000.0f, -21200.0f};
    const Vec3 ring_max{24110.0f, 0.0f, -20700.0f};
    CHECK(slits(open_corners(block->world, ring_min, ring_max)) > 0);

    const SeamWeld::Result welded = SeamWeld::weld(block->world);
    CHECK(welded.moved > 0);
    CHECK(open_corners(welded.buckets, ring_min, ring_max).empty());
}

// ORIGINAL draws the block as baked: welding leaves its bytes as they were.
TEST_CASE("seam_weld: ORIGINAL block unchanged") {
    const auto data = shock_data();
    if (!data) {
        return;
    }
    const auto block = MapBaker::bake(*data, 35);
    REQUIRE(block.has_value());
    const std::vector<std::uint8_t> baked = block->to_bytes();

    const SeamWeld::Result welded = SeamWeld::weld(block->world);
    CHECK(welded.moved > 0);
    CHECK(block->to_bytes() == baked);
    CHECK(MapBaker::bake(*data, 35)->to_bytes() == baked);
}

}  // TEST_SUITE
}  // namespace skynet_tests
