// Port of SkyNet.Game.Tests/Enhanced/ReflectionTests.cs: the enhanced look's
// reflection probes: where they go (ReflectionPlacement), their cache file
// (ReflectionFiles) and the quality per platform (LookLighting::
// reflections_of; No_probes_no_reflections is in look_g6_tests.cpp).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "retroeng/platform/display.h"
#include "retroeng/render/half_float.h"
#include "retroeng/render/lighting.h"
#include "retroeng/render/reflection_probe.h"
#include "formats/game_data.h"
#include "render/enhanced/look_lighting.h"
#include "render/enhanced/reflection_files.h"
#include "render/enhanced/reflection_placement.h"
#include "render/level.h"
#include "support/test_support.h"

namespace skynet_tests {

namespace {

namespace fs = std::filesystem;
using retroeng::Vec3;
using retroeng::platform::Os;
using retroeng::render::Bounds;
using retroeng::render::ProbeCapture;
using retroeng::render::ReflectionProbe;
using retroeng::render::ReflectionQuality;
using retroeng::render::Reflections;
using retroeng::render::ShadowQuality;
using skynet::formats::GameKind;
using skynet::Detail;
using skynet::enhanced::LookLighting;
using skynet::enhanced::ProbeSite;
using skynet::enhanced::ReflectionFiles;
using skynet::enhanced::ReflectionPlacement;
using Face = ReflectionPlacement::Face;

constexpr float far_clip = 4000.0f;

/// A square floor of side `side` at height y, centred on (x, z), as two
/// triangles' faces.
std::vector<Face> floor_of(float x, float z, float side, float y = 0.0f) {
    const float h = side / 2.0f;
    const Vec3 min{x - h, y, z - h};
    const Vec3 max{x + h, y, z + h};
    return {Face{Vec3{x - h / 3.0f, y, z - h / 3.0f}, side * side / 2.0f, min, max},
            Face{Vec3{x + h / 3.0f, y, z + h / 3.0f}, side * side / 2.0f, min, max}};
}

std::vector<Face> join(std::vector<Face> a, const std::vector<Face>& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

/// A probe of the smallest size filled with one grey.
std::shared_ptr<const ReflectionProbe> probe(const Vec3& position, float grey) {
    constexpr int size = ReflectionProbe::min_size;
    constexpr int channels = 4;
    const int count = ReflectionProbe::texel_count(size);
    std::vector<std::uint16_t> texels(static_cast<std::size_t>(count) * channels);
    for (std::size_t i = 0; i < texels.size(); ++i) {
        texels[i] = retroeng::render::half_float::from_float(
            i % channels == channels - 1 ? 1.0f : grey);
    }
    const Vec3 reach{100.0f, 100.0f, 100.0f};
    const Bounds box(position - reach, position + reach);
    return std::make_shared<const ReflectionProbe>(position, box, box, size,
                                                   std::move(texels));
}

bool same_box(const Bounds& a, const Bounds& b) {
    return a.min == b.min && a.max == b.max;
}

void a_room_gets_one_probe_an_eye_over_its_floor_under_its_ceiling() {
    const std::vector<Face> floors = floor_of(500.0f, 500.0f, 1000.0f);
    const std::vector<Face> ceilings = floor_of(500.0f, 500.0f, 1000.0f, 300.0f);

    const std::vector<ProbeCapture> probes =
        ReflectionPlacement::place(floors, ceilings, ProbeSite::Interior, far_clip);
    CHECK_EQ(std::size_t(1), probes.size());
    if (probes.size() != 1) {
        return;
    }

    const ProbeCapture& p = probes[0];
    CHECK((p.position.x >= 0.0f && p.position.x <= 1000.0f));
    CHECK((p.position.z >= 0.0f && p.position.z <= 1000.0f));
    CHECK(p.position.y == ReflectionPlacement::eye_height);
    CHECK((p.influence.max.y >= 300.0f && p.influence.min.y <= 0.0f));
    CHECK((p.influence.min.x <= 0.0f && p.influence.max.x >= 1000.0f));
    CHECK(same_box(p.influence, p.projection));
    CHECK_EQ(ReflectionPlacement::size, p.size);
    CHECK(p.far == far_clip);
}

void two_rooms_apart_get_a_probe_each_inside_its_own() {
    const std::vector<Face> floors =
        join(floor_of(0.0f, 0.0f, 1000.0f), floor_of(5000.0f, 0.0f, 1000.0f));

    std::vector<ProbeCapture> probes =
        ReflectionPlacement::place(floors, {}, ProbeSite::Interior, far_clip);
    std::sort(probes.begin(), probes.end(),
              [](const ProbeCapture& a, const ProbeCapture& b) {
                  return a.position.x < b.position.x;
              });

    CHECK_EQ(std::size_t(2), probes.size());
    if (probes.size() != 2) {
        return;
    }
    CHECK((probes[0].position.x >= -500.0f && probes[0].position.x <= 500.0f));
    CHECK((probes[1].position.x >= 4500.0f && probes[1].position.x <= 5500.0f));
    CHECK(probes[0].influence.max.x < probes[1].influence.min.x);
}

/// A ring of floors round a hole (a courtyard, a shaft): the probe stands over
/// a floor, not in the void.
void a_probe_stands_over_a_floor_not_over_a_hole() {
    const float corners[][2] = {{0, 0},   {300, 0},   {600, 0},   {0, 300},
                                {600, 300}, {0, 600}, {300, 600}, {600, 600}};
    std::vector<Face> floors;
    for (const auto& c : corners) {
        floors = join(floors, floor_of(c[0], c[1], 300.0f));
    }

    const std::vector<ProbeCapture> probes =
        ReflectionPlacement::place(floors, {}, ProbeSite::Interior, far_clip);
    CHECK_EQ(std::size_t(1), probes.size());
    if (probes.size() != 1) {
        return;
    }

    const Vec3& p = probes[0].position;
    CHECK(std::any_of(floors.begin(), floors.end(), [&p](const Face& f) {
        return p.x >= f.min.x && p.x <= f.max.x && p.z >= f.min.z && p.z <= f.max.z;
    }));
}

/// Two storeys over one plan: a probe each, at its own floor's eye height.
void storeys_get_a_probe_each() {
    const std::vector<Face> floors =
        join(floor_of(0.0f, 0.0f, 1000.0f), floor_of(0.0f, 0.0f, 1000.0f, 600.0f));
    const std::vector<Face> ceilings =
        join(floor_of(0.0f, 0.0f, 1000.0f, 400.0f), floor_of(0.0f, 0.0f, 1000.0f, 1000.0f));

    std::vector<ProbeCapture> probes =
        ReflectionPlacement::place(floors, ceilings, ProbeSite::Interior, far_clip);
    std::sort(probes.begin(), probes.end(),
              [](const ProbeCapture& a, const ProbeCapture& b) {
                  return a.position.y < b.position.y;
              });

    CHECK_EQ(std::size_t(2), probes.size());
    if (probes.size() != 2) {
        return;
    }
    CHECK(probes[0].position.y == ReflectionPlacement::eye_height);
    CHECK(probes[1].position.y == 600.0f + ReflectionPlacement::eye_height);
    CHECK(probes[0].influence.max.y < 600.0f);
}

void a_big_interior_gets_no_more_than_eight() {
    std::vector<Face> floors;
    for (int i = 0; i < 40; ++i) {
        floors = join(floors, floor_of(static_cast<float>(i % 8) * 2000.0f,
                                    static_cast<float>(i / 8) * 2000.0f, 1000.0f));
    }

    CHECK_EQ(std::size_t(ReflectionPlacement::max_probes),
             ReflectionPlacement::place(floors, {}, ProbeSite::Interior, far_clip).size());
}

void outdoors_one_or_two_over_the_built_area() {
    const struct {
        float apart;
        std::size_t count;
    } cases[] = {{3000.0f, 1}, {9000.0f, 2}};
    for (const auto& c : cases) {
        const std::vector<Face> floors =
            join(floor_of(0.0f, 0.0f, 1000.0f), floor_of(c.apart, 0.0f, 1000.0f));
        CHECK_EQ(c.count,
                 ReflectionPlacement::place(floors, {}, ProbeSite::Outdoor, far_clip).size());
    }
}

void no_floor_no_probe() {
    CHECK(ReflectionPlacement::place({}, {}, ProbeSite::Interior, far_clip).empty());
}

void the_placement_is_the_same_every_time() {
    std::vector<Face> floors;
    for (int i = 0; i < 12; ++i) {
        floors = join(floors, floor_of(std::fmod(i * 700.0f, 3100.0f),
                                    std::fmod(i * 1300.0f, 2900.0f), 600.0f));
    }

    const std::vector<ProbeCapture> a =
        ReflectionPlacement::place(floors, {}, ProbeSite::Interior, far_clip);
    const std::vector<ProbeCapture> b =
        ReflectionPlacement::place(floors, {}, ProbeSite::Interior, far_clip);

    CHECK_EQ(a.size(), b.size());
    for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i) {
        CHECK(a[i].position == b[i].position);
    }
}

/// The cache's key: the data, the version, the look and the map each give
/// another file.
void the_cache_path_is_keyed_by_game_data_version_look_and_map() {
    const std::string look = ReflectionFiles::look_of({"skynet-hd"}, "High", 100, "High");
    const std::string path = fs::u8path(ReflectionFiles::path_of(
                                            "cache", GameKind::SkyNet, "cfbd571a1b412888",
                                            look, 231))
                                 .generic_u8string();

    CHECK_EQ("cache/reflections/skynet/cfbd571a1b412888-v" +
                 std::to_string(ReflectionFiles::capture_version) + "/" + look +
                 "/MAP.231.reprobes",
             path);
    CHECK(look != ReflectionFiles::look_of({}, "High", 100, "High"));
    CHECK(look != ReflectionFiles::look_of({"skynet-hd"}, "Low", 100, "High"));
    CHECK(look != ReflectionFiles::look_of({"skynet-hd"}, "High", 80, "High"));
    CHECK(look != ReflectionFiles::look_of({"skynet-hd"}, "High", 100, "Off"));
    CHECK(path != fs::u8path(ReflectionFiles::path_of("cache", GameKind::FutureShock,
                                                      "cfbd571a1b412888", look, 231))
                      .generic_u8string());
    CHECK_EQ(std::size_t(16), look.size());
}

void probes_round_trip_through_the_file() {
    const Reflections::Probes probes{probe(Vec3{1.0f, 2.0f, 3.0f}, 0.25f),
                                     probe(Vec3{-50.0f, 75.0f, 900.0f}, 0.5f)};

    const std::vector<std::uint8_t> bytes = ReflectionFiles::to_bytes(probes);
    const Reflections::Probes read = ReflectionFiles::from_bytes(bytes.data(), bytes.size());

    CHECK_EQ(probes.size(), read.size());
    for (std::size_t i = 0; i < std::min(probes.size(), read.size()); ++i) {
        CHECK(probes[i]->position() == read[i]->position());
        CHECK(same_box(probes[i]->influence(), read[i]->influence()));
        CHECK_EQ(probes[i]->size(), read[i]->size());
        CHECK(probes[i]->to_bytes() == read[i]->to_bytes());
    }
}

void a_file_that_does_not_read_is_a_miss() {
    std::random_device seed;
    const fs::path file = fs::temp_directory_path() /
                          ("probes-" + std::to_string(seed()) + ReflectionFiles::extension);
    {
        std::ofstream out(file, std::ios::binary);
        const char junk[] = {1, 2, 3, 4, 5, 6, 7, 8, 9};
        out.write(junk, sizeof(junk));
    }
    CHECK(!ReflectionFiles::read(file.u8string()).has_value());
    CHECK(!ReflectionFiles::read(file.u8string() + ".missing").has_value());

    CHECK(ReflectionFiles::write(file.u8string(), {probe(Vec3{}, 1.0f)}));
    const std::optional<Reflections::Probes> read = ReflectionFiles::read(file.u8string());
    CHECK((read.has_value() && read->size() == 1));

    // Longer than eight probes at the largest size can be: never slurped.
    constexpr std::size_t too_long = std::size_t(24) << 20;
    std::vector<std::uint8_t> bytes = ReflectionFiles::to_bytes({});
    bytes.resize(too_long);
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
    }
    CHECK(!ReflectionFiles::read(file.u8string()).has_value());

    std::error_code error;
    fs::remove(file, error);
}

/// Desktop: probes and the screen's reflections; phones: probes alone;
/// SHADOWS Off or DETAIL Low (the cheap look asked for): probes alone too.
void the_quality_follows_the_platform_and_the_cheap_look() {
    const struct {
        Os os;
        ShadowQuality shadows;
        Detail detail;
        ReflectionQuality quality;
    } cases[] = {
        {Os::Windows, ShadowQuality::High, Detail::High, ReflectionQuality::High},
        {Os::Linux, ShadowQuality::Low, Detail::Medium, ReflectionQuality::High},
        {Os::Android, ShadowQuality::High, Detail::High, ReflectionQuality::Low},
        {Os::Windows, ShadowQuality::Off, Detail::High, ReflectionQuality::Low},
        {Os::Windows, ShadowQuality::High, Detail::Low, ReflectionQuality::Low},
    };
    const Reflections::Probes probes{probe(Vec3{}, 1.0f)};
    for (const auto& c : cases) {
        const std::optional<Reflections> reflections =
            LookLighting::reflections_of(&probes, c.os, c.shadows, c.detail);
        CHECK(reflections.has_value());
        if (reflections) {
            CHECK(reflections->quality == c.quality);
            CHECK_EQ(std::size_t(1), reflections->probes().size());
        }
    }
}

}  // namespace

TEST_SUITE("reflection") {

TEST_CASE("reflection: a room gets one probe an eye over its floor under its ceiling") {
    a_room_gets_one_probe_an_eye_over_its_floor_under_its_ceiling();
}

TEST_CASE("reflection: two rooms apart get a probe each inside its own") {
    two_rooms_apart_get_a_probe_each_inside_its_own();
}

TEST_CASE("reflection: a probe stands over a floor not over a hole") {
    a_probe_stands_over_a_floor_not_over_a_hole();
}

TEST_CASE("reflection: storeys get a probe each") {
    storeys_get_a_probe_each();
}

TEST_CASE("reflection: a big interior gets no more than eight") {
    a_big_interior_gets_no_more_than_eight();
}

TEST_CASE("reflection: outdoors one or two over the built area") {
    outdoors_one_or_two_over_the_built_area();
}

TEST_CASE("reflection: no floor no probe") {
    no_floor_no_probe();
}

TEST_CASE("reflection: the placement is the same every time") {
    the_placement_is_the_same_every_time();
}

TEST_CASE("reflection: the cache path is keyed by game data version look and map") {
    the_cache_path_is_keyed_by_game_data_version_look_and_map();
}

TEST_CASE("reflection: probes round trip through the file") {
    probes_round_trip_through_the_file();
}

TEST_CASE("reflection: a file that does not read is a miss") {
    a_file_that_does_not_read_is_a_miss();
}

TEST_CASE("reflection: the quality follows the platform and the cheap look") {
    the_quality_follows_the_platform_and_the_cheap_look();
}

}  // TEST_SUITE

}  // namespace skynet_tests
