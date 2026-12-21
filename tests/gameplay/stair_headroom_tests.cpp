// #107: the stairs of Tech Noir (MAP.239, tests/saves/issue107-map239.sav)
// run under the edge of a floor slab: one step of each flight has a little
// under the soldier's 83 units over it. DOS moves him a whole picture's way at
// once and so past the edge; the port stopped there, and the gallery between
// the flights had no way out.

#include "support/test_support.h"

#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "formats/game_data.h"
#include "gameplay/campaign/campaign_controls.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/save_game.h"
#include "gameplay/player/player_controller.h"

namespace skynet_tests {

namespace {

using retroeng::TickInput;
using retroeng::Vec3;
using skynet::campaign::CampaignControls;
using skynet::campaign::GameSession;
using skynet::campaign::SaveFile;

/// Both flights run east.
constexpr float east = -1.5707963f;
constexpr int walk_ticks = 180;

std::unique_ptr<skynet::formats::GameData> real_data() {
    const char* dir = std::getenv("SKYNET_TEST_DATA");
    return dir == nullptr || *dir == '\0' ? nullptr
                                          : skynet::formats::GameData::open(dir);
}

/// Where a walk east from `feet` ends.
Vec3 walk_east(skynet::formats::GameData& data, const Vec3& feet, bool run) {
    const std::vector<std::uint8_t> bytes = read_file(
        std::string(SKYNET_TEST_SOURCE) + "/saves/issue107-map239.sav");
    REQUIRE(!bytes.empty());
    GameSession session(data);
    session.load(SaveFile::read(bytes));
    session.soldier().god = true;
    session.player().spawn(feet, east);

    const CampaignControls controls = CampaignControls::create();
    TickInput input;
    input.down = TickInput::bit(controls.forward);
    if (run) {
        input.down |= TickInput::bit(controls.run);
    }
    for (int t = 0; t < walk_ticks; ++t) {
        controls.tick(session, input);
    }
    return session.player().position;
}

}  // namespace

TEST_SUITE("stair_headroom") {

TEST_CASE("stair_headroom: Tech Noir's stairs lead up and down") {
    const std::unique_ptr<skynet::formats::GameData> data = real_data();
    if (data == nullptr) {
        return;
    }

    for (const bool run : {false, true}) {
        for (const float z : {-3060.0f, -3045.0f, -3030.0f}) {
            CAPTURE(run);
            CAPTURE(z);
            CHECK(walk_east(*data, Vec3{1800.0f, -79.0f, z}, run).y > 75.0f);
            CHECK(walk_east(*data, Vec3{1690.0f, -127.0f, z}, run).y < -200.0f);
        }
    }
}

}  // TEST_SUITE

}  // namespace skynet_tests
