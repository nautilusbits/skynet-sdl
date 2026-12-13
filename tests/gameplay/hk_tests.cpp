// The HKs (state 9, v1.01 0x13cb00) under CLASSIC: the bomber's bombs (#97),
// the fighter's turn and rear gun (#98).
// Every test needs SKYNET_TEST_DATA and is skipped without it.

#include "support/test_support.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>

#include "data/game_tables.h"
#include "formats/ais_data.h"
#include "formats/game_data.h"
#include "gameplay/enemies/robots.h"
#include "gameplay/weapons/projectile.h"
#include "gameplay/weapons/weapon_system.h"
#include "robot_fight.h"
#include "support/bytes_builder.h"

namespace skynet_tests {

using retroeng::Vec3;
using skynet::data::GameTables;
using skynet::enemies::Enemy;
using skynet::enemies::RobotAi;
using skynet::formats::EnemyType;
using skynet::formats::GameData;

namespace {

/// The bomber's bomb (dw32) and the fall DOS gives it (0x2c920, 16.16).
constexpr int bomb_ammo = 19;
constexpr float bomb_fall = 392.0f;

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

/// #97, motion kind 4 (0x13cfe8): within 700 of the soldier the bomber drops
/// ammo 19 under itself, falling at 392; no bomb from the fighter.
int bombs_dropped(const GameData& data, const std::string& name) {
    fight::Rig rig(data, fight::world(), RobotAi::Classic, Vec3{});
    rig.robots->add(type_of(name), Vec3{0.0f, 450.0f, 300.0f}, 0.0f);
    int bombs = 0;
    for (float t = 0.0f; t < 3.0f; t += fight::dt) {
        rig.step();
        for (const auto& p : rig.weapons->projectiles()) {
            // New this step: the weapons' tick aged it once.
            if (p.ammo().index != bomb_ammo || p.age > fight::dt * 1.5f) {
                continue;
            }

            CHECK(p.fall == doctest::Approx(bomb_fall));
            CHECK(p.velocity.y < 0.0f);
            ++bombs;
        }
    }
    return bombs;
}

/// The fighter's rear gun (smlplsm under smltrrt) fires ammo 15; its nose 8.
constexpr int rear_gun_ammo = 15;
/// Past this the yaw swing is measured. Under the DOS script rules (3D
/// distance, a script run a frame, var 56 capped while it climbs) the rear
/// gun comes round a few times in 5 minutes.
constexpr float settled = 30.0f;
constexpr float flight_time = 300.0f;

struct Flight {
    /// Least and most yaw (radians, unwrapped) once settled.
    float yaw_min = 1e9f;
    float yaw_max = -1e9f;
    int rear_shots = 0;
};

/// #98, 0x13cb00: the HK's turn rate gains dw6 a second toward his bearing
/// up to dw5 and never brakes: it overshoots and swings past him again, so
/// it never hangs facing him, and its rear gun gets shots.
/// An empty outdoor map (MAP +0x2344 = 1): the HK's floor climb runs only
/// outdoors (0x13cb00).
std::optional<skynet::formats::MapFile> outdoor_map() {
    using skynet::formats::MapFile;
    Bytes bytes;
    bytes.u32(0).u32(1).u32(1).u32(MapFile::grid_offset).u32(0xFFFFFFFF);
    bytes.ascii("TEST").zeros(MapFile::name_length - 4);
    bytes.pad_to(MapFile::defaults_head_offset).u32(0).zeros(4).u32(1);
    bytes.pad_to(MapFile::grid_offset).u32(0);
    return MapFile::parse(bytes);
}

Flight fly(const GameData& data) {
    const std::optional<skynet::formats::MapFile> map = outdoor_map();
    REQUIRE(map.has_value());
    REQUIRE(map->is_outdoor());
    fight::Rig rig(data, fight::world(), RobotAi::Classic, Vec3{});
    rig.robots->populate(*map);
    const Enemy& hk = rig.robots->add(type_of("hk_ftr"),
                                      Vec3{0.0f, 450.0f, -1500.0f}, 0.0f);
    Flight flight;
    float yaw = hk.yaw();
    float last = hk.yaw();
    for (float t = 0.0f; t < flight_time; t += fight::dt) {
        rig.step();
        yaw += std::remainder(hk.yaw() - last, 2.0f * 3.14159265f);
        last = hk.yaw();
        if (t >= settled) {
            flight.yaw_min = std::min(flight.yaw_min, yaw);
            flight.yaw_max = std::max(flight.yaw_max, yaw);
        }

        for (const auto& p : rig.weapons->projectiles()) {
            const bool fresh = p.age <= fight::dt * 1.5f;
            flight.rear_shots +=
                fresh && p.ammo().index == rear_gun_ammo ? 1 : 0;
        }
    }
    return flight;
}

}  // namespace

TEST_SUITE("hk") {

TEST_CASE("hk: game data") {
    const std::unique_ptr<GameData> data = real_data();
    if (data == nullptr) {
        return;
    }

    CHECK(bombs_dropped(*data, "hk_bmbr") > 0);
    CHECK(bombs_dropped(*data, "hk_ftr") == 0);

    const Flight flight = fly(*data);
    MESSAGE("yaw swing " << flight.yaw_max - flight.yaw_min
                         << ", rear shots " << flight.rear_shots);
    CHECK(flight.yaw_max - flight.yaw_min > 0.5f);
    CHECK(flight.rear_shots > 0);
}

}  // TEST_SUITE

}  // namespace skynet_tests
