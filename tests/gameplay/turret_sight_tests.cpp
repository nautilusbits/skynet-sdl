// The gun tower over mission 1's canyon (MAP.210, marker 0x0c7d0) shot from
// the ledges under it: it looks from its gun to his eye (0x137965, 0x13c4da),
// and IMPROVED fires where CLASSIC does and turns to a shot from afar.

#include "support/test_support.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "formats/game_data.h"
#include "gameplay/campaign/campaign_controls.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/save_game.h"
#include "assets/missions/mission_table.h"
#include "gameplay/enemies/robots.h"
#include "retroeng/core/loop.h"
#include "gameplay/player/player_controller.h"

namespace skynet_tests {

namespace {

using retroeng::TickInput;
using retroeng::Vec3;
using skynet::campaign::CampaignControls;
using skynet::campaign::GameSession;
using skynet::campaign::SaveFile;
using skynet::enemies::Enemy;
using skynet::enemies::EnemyPart;
using skynet::enemies::RobotAi;

constexpr int tower_marker = 0x0c7d0;
constexpr float seconds = 8.0f;
/// The gun points at him within this (about 10 degrees).
constexpr float aimed_cos = 0.985f;

/// Feet in the canyon, his eye clear to the gun.
/// By the start: beyond the range (2200) and IMPROVED's window.
const Vec3 by_start{58223.0f, 1162.0f, -53576.0f};
/// Beyond the range, in the window.
const Vec3 beyond_range{57265.0f, 1357.0f, -53949.0f};
/// 1880 away: the ledge hides him 60 over the feet, not his eye.
const Vec3 eye_over_ledge{56751.0f, 1345.0f, -53949.0f};
/// 1820 away: the ledge hides the tower's foot from him.
const Vec3 foot_hidden{56687.0f, 1225.0f, -53821.0f};

std::unique_ptr<skynet::formats::GameData> real_data() {
    const char* dir = std::getenv("SKYNET_TEST_DATA");
    return dir == nullptr || *dir == '\0' ? nullptr
                                          : skynet::formats::GameData::open(dir);
}

enum class Act { Stand, ShootOnce, Crouch };

/// What the tower did in `seconds`.
struct Reaction {
    bool hit = false;
    bool aimed = false;
    int shots = 0;
};

Vec3 eye_at(GameSession& session) {
    return session.player().position +
           Vec3{0.0f, session.player().eye, 0.0f};
}

/// The view onto the gun, sweeping from its middle to its top each second:
/// the ledge hides the middle from some spots.
void look_at(GameSession& session, const EnemyPart& gun, int tick) {
    const float up = static_cast<float>(tick % 60) / 60.0f * gun.radius();
    const Vec3 to = gun.centre() + Vec3{0.0f, up, 0.0f} - eye_at(session);
    session.player().yaw = std::atan2(-to.x, -to.z);
    session.player().pitch = std::asin(to.y / to.length());
}

Reaction react(skynet::formats::GameData& data, RobotAi ai, const Vec3& feet,
               Act act) {
    GameSession session(data);
    session.set_robot_ai(ai);
    session.start_mission(*session.table().by_number(1));
    session.soldier().god = true;
    const auto& robots = session.robots()->all();
    const auto found =
        std::find_if(robots.begin(), robots.end(), [](const auto& r) {
            return r->marker_offset() == tower_marker;
        });
    CHECK(found != robots.end());
    if (found == robots.end()) {
        return {};
    }

    Enemy& tower = **found;
    const EnemyPart* gun = nullptr;
    for (const EnemyPart* p : tower.segments()) {
        gun = p->fire() != nullptr ? p : gun;
    }
    CHECK(gun != nullptr);
    if (gun == nullptr) {
        return {};
    }

    const CampaignControls controls = CampaignControls::create();
    session.player().spawn(feet, 0.0f);
    Reaction out;
    const int ticks = static_cast<int>(seconds / GameSession::dt);
    for (int t = 0; t < ticks; ++t) {
        TickInput input;
        if (act == Act::Crouch) {
            input.down = TickInput::bit(controls.crouch);
        } else if (act == Act::ShootOnce && !out.hit) {
            input.down = TickInput::bit(controls.fire);
        }

        look_at(session, *gun, t);
        controls.tick(session, input);
        for (const EnemyPart* p : tower.segments()) {
            out.hit = out.hit || p->hp < p->full_hp();
        }
    }

    const Vec3 to = eye_at(session) - gun->world.translation();
    out.aimed = retroeng::dot(gun->forward(), retroeng::normalize(to)) > aimed_cos;
    out.shots = tower.shots_fired();
    return out;
}

/// The gun sees him: both AIs fire. IMPROVED asked for a clear line from the
/// tower's foot and never did.
void foot_hidden_test(skynet::formats::GameData& data) {
    for (const RobotAi ai : {RobotAi::Classic, RobotAi::Improved}) {
        const Reaction r = react(data, ai, foot_hidden, Act::ShootOnce);
        CHECK((r.hit && r.aimed));
        CHECK(r.shots > 0);
    }
}

/// His eye over the ledge is seen; crouched he is behind it.
void eye_over_ledge_test(skynet::formats::GameData& data) {
    for (const RobotAi ai : {RobotAi::Classic, RobotAi::Improved}) {
        CHECK(react(data, ai, eye_over_ledge, Act::Stand).shots > 0);
        CHECK_EQ(0, react(data, ai, eye_over_ledge, Act::Crouch).shots);
    }
}

/// Shot from beyond its range: CLASSIC's alert waits (DOS), IMPROVED turns to
/// him; neither fires.
void shot_from_afar_test(skynet::formats::GameData& data) {
    for (const Vec3& feet : {by_start, beyond_range}) {
        const Reaction classic = react(data, RobotAi::Classic, feet, Act::ShootOnce);
        CHECK((classic.hit && !classic.aimed));
        CHECK_EQ(0, classic.shots);

        const Reaction improved =
            react(data, RobotAi::Improved, feet, Act::ShootOnce);
        CHECK((improved.hit && improved.aimed));
        CHECK_EQ(0, improved.shots);

        CHECK(!react(data, RobotAi::Improved, feet, Act::Stand).aimed);
    }
}

/// A hit counts as seen for four DOS frames (114 ms), not four ticks (67 ms).
void hit_remembered_test(skynet::formats::GameData& data) {
    GameSession session(data);
    session.set_robot_ai(RobotAi::Classic);
    session.start_mission(*session.table().by_number(1));
    session.soldier().god = true;
    Enemy* tower = nullptr;
    for (const auto& robot : session.robots()->all()) {
        tower = robot->marker_offset() == tower_marker ? robot.get() : tower;
    }
    CHECK(tower != nullptr);
    if (tower == nullptr) {
        return;
    }

    const CampaignControls controls = CampaignControls::create();
    session.player().spawn(eye_over_ledge, 0.0f);
    TickInput crouched;
    crouched.down = TickInput::bit(controls.crouch);
    const auto tick = [&] {
        controls.tick(session, crouched);
    };
    for (int t = 0; t < 120; ++t) {
        tick();
    }
    const EnemyPart* head = nullptr;
    for (const EnemyPart* p : tower->segments()) {
        head = p->is_turret() ? p : head;
    }
    CHECK((head != nullptr && !head->perceived));
    if (head == nullptr) {
        return;
    }

    skynet::Damage hit;
    hit.points = 1.0f;
    tower->take_damage(hit);
    int seen = 0;
    for (int t = 0; t < 60; ++t) {
        tick();
        seen += head->perceived ? 1 : 0;
    }
    CHECK(seen >= 6);
    CHECK(seen <= 8);
}

/// MAP.283 (#89): Use at the console opens the wall covers; the laser
/// cannons hung under the ledge behind them fire, in both AIs. They looked
/// from a soldier's eye over their record, through the ledge, and never saw
/// him; DOS looks from 0xF over it (0x13c4da).
void hidden_cannons_test(skynet::formats::GameData& data) {
    const int cannons[] = {0x277d, 0x28fb, 0x291f, 0x2ef2, 0x2f16, 0x3892,
                           0x38b6};
    const std::vector<std::uint8_t> bytes = read_file(
        std::string(SKYNET_TEST_SOURCE) + "/saves/issue89-map283.sav");
    REQUIRE(!bytes.empty());
    for (const RobotAi ai : {RobotAi::Classic, RobotAi::Improved}) {
        GameSession session(data);
        session.set_robot_ai(ai);
        session.load(SaveFile::read(bytes));
        REQUIRE(session.robots() != nullptr);
        session.soldier().god = true;

        const CampaignControls controls = CampaignControls::create();
        TickInput use;
        use.down = TickInput::bit(controls.use);
        controls.tick(session, use);
        const int ticks = static_cast<int>(seconds / GameSession::dt);
        for (int t = 0; t < ticks; ++t) {
            controls.tick(session, TickInput{});
        }

        int shots = 0;
        for (const auto& r : session.robots()->all()) {
            for (const int marker : cannons) {
                shots += r->marker_offset() == marker ? r->shots_fired() : 0;
            }
        }
        CHECK(shots > 0);
    }
}

/// MAP.281 (#89): the laser cannons hung from the ceiling see him below and
/// fire. Their gun swings 480 away from its mount and 32 toward it
/// (dw angle limits); read the other way round it stopped 5 degrees under
/// the ceiling and never came into its aim gate.
void hung_cannons_test(skynet::formats::GameData& data) {
    const int cannons[] = {0x9027, 0x904b, 0x906f, 0x9093};
    const std::vector<std::uint8_t> bytes = read_file(
        std::string(SKYNET_TEST_SOURCE) + "/saves/issue89-map281.sav");
    REQUIRE(!bytes.empty());
    for (const RobotAi ai : {RobotAi::Classic, RobotAi::Improved}) {
        GameSession session(data);
        session.set_robot_ai(ai);
        session.load(SaveFile::read(bytes));
        REQUIRE(session.robots() != nullptr);
        session.soldier().god = true;

        const CampaignControls controls = CampaignControls::create();
        const int ticks = static_cast<int>(seconds / GameSession::dt);
        for (int t = 0; t < ticks; ++t) {
            controls.tick(session, TickInput{});
        }

        for (const int marker : cannons) {
            int shots = 0;
            for (const auto& r : session.robots()->all()) {
                shots += r->marker_offset() == marker ? r->shots_fired() : 0;
            }
            CHECK_MESSAGE(shots > 0, "cannon ", marker);
        }
    }
}

}  // namespace

TEST_SUITE("turret_sight") {

TEST_CASE("turret_sight: game data") {
    const std::unique_ptr<skynet::formats::GameData> data = real_data();
    if (data == nullptr) {
        return;
    }

    foot_hidden_test(*data);
    eye_over_ledge_test(*data);
    shot_from_afar_test(*data);
    hit_remembered_test(*data);
    hidden_cannons_test(*data);
    hung_cannons_test(*data);
}

}  // TEST_SUITE

}  // namespace skynet_tests
