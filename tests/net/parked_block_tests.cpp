// Port of SkyNet.Game.Tests/Net/ParkedBlockTests.cs: owner report (MAP.601
// Freight Yard, demo): the soldier walked into a parked HK on a deck. Every
// parked jeep and HK of every arena stops him, from every side. Skipped
// without SKYNET_TEST_DATA.

#include "support/test_support.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "retroeng/core/loop.h"
#include "retroeng/net/net_address.h"
#include "formats/game_data.h"
#include "formats/net_level_list.h"
#include "gameplay/campaign/game_session.h"
#include "net/dm_game.h"
#include "net/dm_run_options.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/vehicles/vehicle_rig.h"
#include "gameplay/weapons/weapon_system.h"

namespace skynet_tests {

namespace {

using namespace skynet::net;
using retroeng::Vec3;
using skynet::campaign::GameSession;
using skynet::missions::VehicleMode;

constexpr float pi = 3.14159265358979323846f;
/// Where the walk starts, from the vehicle's marker.
constexpr float start_out = 260.0f;
/// Feet this far above the vehicle's floor still stand on that floor (not on
/// its roof).
constexpr float on_floor = 10.0f;
/// How deep into the hull's box the feet must get to count as inside.
constexpr float margin = 10.0f;
/// The sides walked from, the seconds walked.
constexpr int sides = 8;
constexpr int walk_seconds = 3;

std::string data_folder() {
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t length = 0;
    const bool found =
        _dupenv_s(&value, &length, "SKYNET_TEST_DATA") == 0 && value != nullptr;
    const std::string dir = found ? value : std::string();
    std::free(value);
    return dir;
#else
    const char* value = std::getenv("SKYNET_TEST_DATA");
    return value != nullptr ? value : std::string();
#endif
}

/// The parked hulls' half extents across and along (0x51F54 / 0x51FFE).
void half(VehicleMode kind, float& across, float& along) {
    across = kind == VehicleMode::Hk ? 50.0f : 57.0f;
    along = kind == VehicleMode::Hk ? 115.0f : 72.0f;
}

/// The feet on the vehicle's floor within its hull's box (in its frame).
bool inside(const DmVehicle& v, const Vec3& feet) {
    const Vec3 d = feet - v.position;
    if (std::fabs(d.y) > on_floor) {
        return false;  // below the deck or on the roof: not in the hull
    }

    float across = 0.0f;
    float along = 0.0f;
    half(v.kind, across, along);
    const float x =
        std::fabs(dot(d, Vec3{std::cos(v.yaw), 0.0f, -std::sin(v.yaw)}));
    const float z =
        std::fabs(dot(d, Vec3{-std::sin(v.yaw), 0.0f, -std::cos(v.yaw)}));
    return x < across - margin && z < along - margin;
}

/// Hosts `map` and walks the soldier at each parked vehicle from every side;
/// how many walks ended in a hull.
int walks_in(skynet::formats::GameData& data, int map) {
    GameSession session(data);
    skynet::vehicles::VehicleRig rig(session);
    DmRunOptions options;
    options.host_map = map;
    options.port = 0;
    retroeng::net::IpAddress loopback;
    CHECK(retroeng::net::IpAddress::try_parse("127.0.0.1", loopback));
    options.bind = loopback;
    options.discovery = false;
    options.name = "HOST";
    std::string error;
    std::unique_ptr<DmGame> game = DmGame::start_host(session, options, &error);
    CHECK(game != nullptr);
    if (!game) {
        std::fprintf(stderr, "MAP.%d: %s\n", map, error.c_str());
        return 0;
    }

    retroeng::TickInput ahead;
    ahead.down = retroeng::TickInput::bit(0);
    const skynet::player::PlayerActions keys{0, 1, 2, 3, 4, 5, 6};
    const skynet::weapons::WeaponInput no_weapons;
    int fails = 0;
    for (const DmVehicle& v : game->vehicles()) {
        for (int side = 0; side < sides; side++) {
            // Start on the vehicle's floor, face its marker, walk.
            const float a = static_cast<float>(side) * pi / 4.0f;
            const Vec3 start =
                v.position + Vec3{std::cos(a), 0.0f, std::sin(a)} * start_out;
            const Vec3 to = v.position - start;
            session.player().spawn(start + Vec3{0.0f, 2.0f, 0.0f},
                                   std::atan2(-to.x, -to.z));
            for (int t = 0; t < walk_seconds * GameSession::ticks_per_second;
                 t++) {
                session.tick(ahead, keys, no_weapons, false);
                game->frame(GameSession::dt);
                const Vec3 at = session.player().position;
                if (inside(v, at)) {
                    std::fprintf(stderr,
                                 "MAP.%d vehicle %d (%s) from side %d: in at "
                                 "(%.0f %.0f %.0f)\n",
                                 map, v.key,
                                 v.kind == VehicleMode::Hk ? "HK" : "jeep",
                                 side, at.x, at.y, at.z);
                    ++fails;
                    break;
                }
            }
        }
    }
    return fails;
}

void soldier_cannot_walk_into_a_parked_vehicle() {
    const std::string dir = data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<skynet::formats::GameData> data =
        skynet::formats::GameData::open(dir);
    if (!data) {
        return;
    }

    for (const int map : skynet::formats::NetLevelList::built_in_maps()) {
        CHECK_EQ(0, walks_in(*data, map));
    }
}

}  // namespace

TEST_SUITE("parked_block") {

TEST_CASE("parked_block: soldier cannot walk into a parked vehicle") {
    soldier_cannot_walk_into_a_parked_vehicle();
}

}  // TEST_SUITE

}  // namespace skynet_tests
