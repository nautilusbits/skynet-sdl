// #95: MAP.286, a flencer hanging over the soldier (tests/saves/issue95.sav).
// CLASSIC is DOS: the hover stops dw6 (35) off his eye (0x137545), its legs
// clear of his body, and only his own move's probe meets a robot (0x12b18c ->
// 0x13ac3e -> 0x122d2f); its point-blank bolt starts r*17/16 out (0x13c055),
// past him. IMPROVED claws him from there and stays on him.

#include "support/test_support.h"

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "formats/game_data.h"
#include "gameplay/campaign/campaign_controls.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/save_game.h"
#include "gameplay/enemies/robots.h"
#include "gameplay/player/player_controller.h"
#include "retroeng/core/loop.h"

namespace skynet_tests {

namespace {

using retroeng::TickInput;
using retroeng::Vec3;
using skynet::campaign::CampaignControls;
using skynet::campaign::GameSession;
using skynet::campaign::SaveFile;
using skynet::enemies::Enemy;
using skynet::enemies::RobotAi;

constexpr float seconds = 5.0f;
/// The flencer over him in the save: within this of his feet.
constexpr float over_him = 150.0f;
/// IMPROVED keeps it on him: never this high over his feet (its dodge took
/// it to 180, out of reach).
constexpr float on_him = 130.0f;

enum class Switch { AtLoad, AfterLoad };

std::unique_ptr<skynet::formats::GameData> real_data() {
    const char* dir = std::getenv("SKYNET_TEST_DATA");
    return dir == nullptr || *dir == '\0' ? nullptr
                                          : skynet::formats::GameData::open(dir);
}

const Enemy* flencer_over(GameSession& session) {
    for (const auto& r : session.robots()->all()) {
        const Vec3 d = r->position() - session.player().position;
        if (!r->dead() && r->name() == "flencer" && d.length() < over_him) {
            return r.get();
        }
    }
    return nullptr;
}

/// What the flencer did to him in `seconds`, standing still.
struct Outcome {
    float lost = 0.0f;
    float highest = 0.0f;
    int shots = 0;
};

Outcome stand_under(skynet::formats::GameData& data, RobotAi ai,
                    Switch when) {
    const std::vector<std::uint8_t> bytes =
        read_file(std::string(SKYNET_TEST_SOURCE) + "/saves/issue95.sav");
    REQUIRE(!bytes.empty());
    GameSession session(data);
    session.set_robot_ai(when == Switch::AtLoad ? ai : RobotAi::Classic);
    session.load(SaveFile::read(bytes));
    REQUIRE(session.robots() != nullptr);
    session.set_robot_ai(ai);
    const Enemy* flencer = flencer_over(session);
    REQUIRE(flencer != nullptr);

    Outcome out;
    const float health = session.soldier().health;
    const CampaignControls controls = CampaignControls::create();
    const int ticks = static_cast<int>(seconds / GameSession::dt);
    for (int t = 0; t < ticks; ++t) {
        controls.tick(session, TickInput{});
        out.highest = std::max(
            out.highest, flencer->position().y - session.player().position.y);
    }

    out.lost = health - session.soldier().health;
    out.shots = flencer->shots_fired();
    return out;
}

}  // namespace

TEST_SUITE("robot_contact") {

TEST_CASE("robot_contact: CLASSIC hover over him is DOS's, harmless") {
    const std::unique_ptr<skynet::formats::GameData> data = real_data();
    if (data == nullptr) {
        return;
    }

    const Outcome classic = stand_under(*data, RobotAi::Classic, Switch::AtLoad);
    CHECK(classic.shots > 0);
    CHECK(classic.lost == 0.0f);
}

TEST_CASE("robot_contact: IMPROVED hover over him claws him") {
    const std::unique_ptr<skynet::formats::GameData> data = real_data();
    if (data == nullptr) {
        return;
    }

    for (const Switch when : {Switch::AtLoad, Switch::AfterLoad}) {
        const Outcome improved = stand_under(*data, RobotAi::Improved, when);
        CHECK_MESSAGE(improved.lost > 0.0f, "switch ", static_cast<int>(when));
        CHECK_MESSAGE(improved.highest < on_him, "switch ",
                      static_cast<int>(when));
    }
}

}  // TEST_SUITE

}  // namespace skynet_tests
