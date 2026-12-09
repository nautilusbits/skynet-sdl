// Walkers stand on the floor under them (#87): MAP.283's T-800 walked in
// the air over the soldier.

#include "support/test_support.h"

#include <algorithm>
#include <cstdlib>
#include <limits>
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
#include "retroeng/physics/collision_world.h"

namespace skynet_tests {

namespace {

using retroeng::TickInput;
using retroeng::Vec3;
using skynet::campaign::CampaignControls;
using skynet::campaign::GameSession;
using skynet::campaign::SaveFile;
using skynet::enemies::RobotAi;

/// CLASSIC walker (0x13c600).
constexpr int walker_state = 7;
/// 4 s at 60 Hz.
constexpr int ticks = 240;
/// How far down the floor is looked for.
constexpr float reach = 4000.0f;

std::unique_ptr<skynet::formats::GameData> real_data() {
    const char* dir = std::getenv("SKYNET_TEST_DATA");
    return dir == nullptr || *dir == '\0' ? nullptr
                                          : skynet::formats::GameData::open(dir);
}

/// A walker's feet over the floor straight under them (+inf: none).
float gap(GameSession& session, const skynet::enemies::Enemy& r) {
    const Vec3 feet = r.position() + Vec3{0.0f, r.foot_offset(), 0.0f};
    retroeng::physics::Hit hit;
    if (!session.world().raycast(feet + Vec3{0.0f, 1.0f, 0.0f},
                                 Vec3{0.0f, -1.0f, 0.0f}, reach, hit)) {
        return std::numeric_limits<float>::infinity();
    }

    return feet.y - hit.point.y;
}

/// MAP.283 (#87): the T-800s saved 146 over the floor, beside the catwalk
/// they walked off, stand on the floor under them in both AIs.
void saved_floaters_test(skynet::formats::GameData& data) {
    const std::vector<std::uint8_t> bytes = read_file(
        std::string(SKYNET_TEST_SOURCE) + "/saves/issue87-map283.sav");
    REQUIRE(!bytes.empty());
    for (const RobotAi ai : {RobotAi::Classic, RobotAi::Improved}) {
        GameSession session(data);
        session.set_robot_ai(ai);
        session.load(SaveFile::read(bytes));
        REQUIRE(session.robots() != nullptr);
        session.soldier().god = true;

        const CampaignControls controls = CampaignControls::create();
        float worst = 0.0f;
        for (int t = 1; t <= ticks; ++t) {
            controls.tick(session, TickInput{});
            for (const auto& r : session.robots()->all()) {
                if (r->state() != walker_state || !r->alive() ||
                    r->hidden() || r->on_path()) {
                    continue;
                }

                worst = std::max(worst, gap(session, *r));
            }
        }

        CHECK(worst < 1.0f);
    }
}

}  // namespace

TEST_SUITE("walker_floor") {

TEST_CASE("walker_floor: game data") {
    const std::unique_ptr<skynet::formats::GameData> data = real_data();
    if (data == nullptr) {
        return;
    }

    saved_floaters_test(*data);
}

}  // TEST_SUITE

}  // namespace skynet_tests
