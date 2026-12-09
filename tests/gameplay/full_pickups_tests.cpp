// Port of SkyNet.Game.Tests/Campaign/FullPickupsTests.cs: issue #25, FULL
// PICKUPS. TAKE (default) consumes every item as DOS does; LEAVE leaves
// health, armour and ammo on the ground while that stat is full. A weapon is
// always taken. Data tests run when SKYNET_TEST_DATA names SkyNET's folder.

#include <cstdlib>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "retroeng/core/demo_file.h"
#include "retroeng/core/loop.h"
#include "formats/game_data.h"
#include "gameplay/campaign/campaign_controls.h"
#include "gameplay/campaign/full_pickups.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/pickup_table.h"
#include "gameplay/demos/campaign_demo.h"
#include "support/test_support.h"

namespace skynet_tests {

namespace {

using skynet::formats::GameData;
using skynet::campaign::CampaignControls;
using skynet::campaign::FullPickups;
using skynet::campaign::GameSession;
using skynet::campaign::LevelPickups;
using skynet::campaign::SessionListener;
using skynet::campaign::PickupItem;
using skynet::campaign::PickupTable;
using skynet::campaign::Soldier;
using skynet::demos::CampaignDemo;

class StatusLog final : public SessionListener {
public:
    std::vector<std::string> lines;
    void status(const std::string& text) override { lines.push_back(text); }
};

using Kind = std::function<bool(const PickupItem&)>;

bool is_ammo(const PickupItem& i) {
    return i.weapon < 0 && i.pool >= 0 && i.amount > 0;
}
bool is_health(const PickupItem& i) { return i.heal_percent > 0; }
bool is_armour(const PickupItem& i) { return i.armour > 0; }
bool is_weapon(const PickupItem& i) { return i.weapon >= 0 && i.pool >= 0; }

/// Mission 1 begun, health, armour and every pool full; the first item of the
/// kind sought.
struct Start {
    std::unique_ptr<GameSession> session;
    StatusLog log;
    int offset = -1;
    retroeng::Vec3 at;
    PickupItem item;
};

PickupItem item_at(const GameSession& s, int offset) {
    for (const auto& e : s.map_file()->entities()) {
        if (e.file_offset == offset) {
            return PickupTable::items()->at(e.sprite_index);
        }
    }
    return PickupItem{};
}

bool begin(Start& st, GameData& data, const Kind& kind, FullPickups rule) {
    st.session = std::make_unique<GameSession>(data);
    GameSession& s = *st.session;
    s.set_listener(&st.log);
    s.start_mission(*s.table().by_number(1));
    s.full_pickups = rule;
    s.soldier().health = Soldier::max_health;
    s.soldier().armour = Soldier::max_armour;
    auto& inv = s.weapons().inventory();
    for (int p = 0; p < static_cast<int>(inv.table().pools.size()); ++p) {
        inv.add_ammo(p, inv.table().pools[static_cast<std::size_t>(p)].max);
    }

    for (const auto& [offset, at] : s.pickups_left()) {
        const PickupItem item = item_at(s, offset);
        if (kind(item)) {
            st.offset = offset;
            st.at = at;
            st.item = item;
            return true;
        }
    }
    CHECK(false);
    return false;
}

/// The feet put down at the spot for one tick.
void take(GameSession& s, const retroeng::Vec3& feet) {
    s.player().spawn(feet, 0.0f);
    CampaignControls::create().tick(s, retroeng::TickInput{});
}

bool taken(const Start& st) {
    return st.session->taken_pickups().count(st.offset) == 1;
}

void take_full_health_as_dos(GameData& data) {
    Start st;
    if (!begin(st, data, is_health, FullPickups::Take)) {
        return;
    }
    take(*st.session, st.at);
    CHECK(taken(st));
}

void leave_full_health(GameData& data) {
    Start st;
    if (!begin(st, data, is_health, FullPickups::Leave)) {
        return;
    }
    // Two ticks on the item: it stays, and its line shows once.
    take(*st.session, st.at);
    take(*st.session, st.at);
    CHECK(!taken(st));
    CHECK(st.log.lines ==
          std::vector<std::string>{LevelPickups::health_full});
}

void leave_takes_health_when_hurt(GameData& data) {
    Start st;
    if (!begin(st, data, is_health, FullPickups::Leave)) {
        return;
    }
    st.session->soldier().health = Soldier::max_health / 2.0f;
    take(*st.session, st.at);
    CHECK(taken(st));
}

void leave_full_armour(GameData& data) {
    Start st;
    if (!begin(st, data, is_armour, FullPickups::Leave)) {
        return;
    }
    take(*st.session, st.at);
    CHECK(!taken(st));
    CHECK(st.log.lines ==
          std::vector<std::string>{LevelPickups::armour_full});
}

void leave_full_ammo(GameData& data) {
    Start st;
    if (!begin(st, data, is_ammo, FullPickups::Leave)) {
        return;
    }
    take(*st.session, st.at);
    CHECK(!taken(st));
    CHECK(st.log.lines == std::vector<std::string>{LevelPickups::ammo_full});
}

void take_full_ammo_as_dos(GameData& data) {
    Start st;
    if (!begin(st, data, is_ammo, FullPickups::Take)) {
        return;
    }
    take(*st.session, st.at);
    CHECK(taken(st));
}

void leave_still_takes_weapon(GameData& data) {
    Start st;
    if (!begin(st, data, is_weapon, FullPickups::Leave)) {
        return;
    }
    auto& inv = st.session->weapons().inventory();
    inv.take(st.item.weapon);
    take(*st.session, st.at);
    CHECK(taken(st));
    CHECK(inv.owns(st.item.weapon));
}

void demo_without_field_takes() {
    retroeng::DemoData demo;
    CHECK(CampaignDemo::full_pickups_of(demo) == FullPickups::Take);
    demo.set_field(CampaignDemo::key_full_pickups, "Leave");
    CHECK(CampaignDemo::full_pickups_of(demo) == FullPickups::Leave);
}

}  // namespace

TEST_SUITE("full_pickups") {

TEST_CASE("full_pickups: demo without field takes") {
    demo_without_field_takes();
}

TEST_CASE("full_pickups: game data") {

    const char* dir = std::getenv("SKYNET_TEST_DATA");
    if (dir == nullptr) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    if (!data) {
        return;
    }
    take_full_health_as_dos(*data);
    leave_full_health(*data);
    leave_takes_health_when_hurt(*data);
    leave_full_armour(*data);
    leave_full_ammo(*data);
    take_full_ammo_as_dos(*data);
    leave_still_takes_weapon(*data);
}

}  // TEST_SUITE

}  // namespace skynet_tests
