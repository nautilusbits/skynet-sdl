// #113: MAP.280's wall button (0x72f3) lets three hover tanks in, high over
// the roofs (tests/saves/issue113-map280.sav). DOS flies every state 6 robot
// at him; IMPROVED took the hover tank for a ground tank, which found no floor
// under it and hung where it appeared.

#include "support/test_support.h"

#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "formats/game_data.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/play_script.h"
#include "gameplay/campaign/save_game.h"
#include "gameplay/enemies/robots.h"
#include "gameplay/player/player_controller.h"

namespace skynet_tests {

namespace {

using skynet::campaign::GameSession;
using skynet::campaign::PlayScript;
using skynet::campaign::SaveFile;
using skynet::enemies::Enemy;
using skynet::enemies::RobotAi;

/// The button's spawn records with a clear way to him; the third (0x6560)
/// has no sight of him from where it appears, in DOS's AI too.
constexpr int tanks[] = {0x6584, 0x6702};

std::unique_ptr<skynet::formats::GameData> real_data() {
    const char* dir = std::getenv("SKYNET_TEST_DATA");
    return dir == nullptr || *dir == '\0' ? nullptr
                                          : skynet::formats::GameData::open(dir);
}

const Enemy& spawned(GameSession& session, int source) {
    for (const auto& r : session.robots()->all()) {
        if (r->spawn_source() == source) {
            return *r;
        }
    }
    FAIL("no robot of that record");
    return *session.robots()->all().front();
}

/// Both tanks fire at him within 20 s. DOS's die of the missiles they fire
/// beside him; IMPROVED ones keep to the laser there.
void check_attack(skynet::formats::GameData& data, RobotAi ai) {
    const std::vector<std::uint8_t> bytes = read_file(
        std::string(SKYNET_TEST_SOURCE) + "/saves/issue113-map280.sav");
    REQUIRE(!bytes.empty());
    GameSession session(data);
    session.set_robot_ai(ai);
    session.load(SaveFile::read(bytes));
    REQUIRE(session.robots() != nullptr);
    session.set_robot_ai(ai);

    PlayScript::parse({"god on", "use 0x72f3", "wait 20"}).run(session);

    for (const int source : tanks) {
        CAPTURE(source);
        const Enemy& tank = spawned(session, source);
        CHECK(!tank.hidden());
        CHECK(tank.shots_fired() > 0);
        CHECK_EQ(ai == RobotAi::Classic, tank.dead());
    }
}

}  // namespace

TEST_SUITE("robot_spawn") {

TEST_CASE("robot_spawn: CLASSIC hover tanks come at him") {
    const std::unique_ptr<skynet::formats::GameData> data = real_data();
    if (data == nullptr) {
        return;
    }

    check_attack(*data, RobotAi::Classic);
}

TEST_CASE("robot_spawn: IMPROVED hover tanks come at him") {
    const std::unique_ptr<skynet::formats::GameData> data = real_data();
    if (data == nullptr) {
        return;
    }

    check_attack(*data, RobotAi::Improved);
}

}  // TEST_SUITE

}  // namespace skynet_tests
