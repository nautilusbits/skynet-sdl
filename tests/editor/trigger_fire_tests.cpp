// Play > Fire trigger in the preview: a record set off on a running level
// (TriggerFire::set_off) does what the headless firing (TriggerFire::fire)
// reports, mode by mode. Needs the game's data (SKYNET_TEST_DATA); skipped
// without it.

#include "support/test_support.h"

#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "editor/trigger_driver.h"
#include "formats/game_data.h"
#include "formats/map_file.h"
#include "world/behaviour/act_rules.h"
#include "world/behaviour/behaviour_model.h"
#include "world/behaviour/mission_progress.h"

namespace skynet_tests {
namespace {

using skynet::behaviour::ActRules;
using skynet::behaviour::MissionProgress;
using skynet::editor::Driver;
using skynet::editor::Equiv;
using skynet::editor::FireResult;
using skynet::editor::LiveFire;
using skynet::editor::TriggerFire;
using skynet::formats::GameData;
using skynet::formats::MapEntity;
using skynet::formats::MapFile;

/// The maps checked: mission 1's gate yard and HQ, and a map with a relay.
constexpr int checked_maps[] = {210, 230, 232};

/// The headless firing's objective counter (TriggerFire::fire).
constexpr int default_counter = 5;

/// The installed game's own data, when SKYNET_TEST_DATA names its folder
/// (skipped otherwise).
std::string real_data_folder() {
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

/// Record `key` set off live on a fresh, settled copy of the map, as the
/// headless firing starts from; what the level then did.
std::vector<std::string> live_effects(const MapFile& map,
                                      const skynet::formats::TransfrmPrs& prs,
                                      int key, LiveFire& outcome) {
    const MapEntity* entity = map.try_get_entity_at(key);
    MissionProgress mission(TriggerFire::mode(*entity) == "counter"
                                ? ActRules::relay_at + 1
                                : default_counter);
    Driver driver = Driver::ready(map, prs, mission);
    outcome = TriggerFire::set_off(driver.behaviour(), key);
    driver.settle();
    return driver.drain();
}

}  // namespace

TEST_SUITE("trigger_fire") {

TEST_CASE("trigger_fire: set off live does what the headless firing says") {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    REQUIRE(data != nullptr);
    const skynet::formats::TransfrmPrs prs =
        skynet::behaviour::BehaviourModel::load_transfrm(*data);

    int fired = 0;
    for (const int number : checked_maps) {
        const std::optional<MapFile> map = data->load_map(number);
        REQUIRE(map.has_value());
        for (const MapEntity& entity : map->entities()) {
            if (entity.marker_type >= 0 || entity.act_type == 0) {
                continue;
            }
            const int key = entity.file_offset;
            const std::optional<FireResult> want =
                TriggerFire::fire(*map, prs, key);
            REQUIRE(want.has_value());
            if (want->effects.empty()) {
                continue;
            }

            LiveFire outcome = LiveFire::Refused;
            const std::vector<std::string> got =
                live_effects(*map, prs, key, outcome);
            INFO("MAP." << number << " record " << key << " by "
                        << want->mode);
            if (want->mode == "exit") {
                CHECK(outcome == LiveFire::Doorway);
                continue;
            }
            CHECK(outcome == LiveFire::Done);
            CHECK(Equiv::why(want->effects, got) == "");
            ++fired;
        }
    }
    CHECK(fired > 0);
}

TEST_CASE("trigger_fire: a spent counter refuses the relay") {
    const std::string dir = real_data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<GameData> data = GameData::open(dir);
    REQUIRE(data != nullptr);
    const skynet::formats::TransfrmPrs prs =
        skynet::behaviour::BehaviourModel::load_transfrm(*data);

    int relays = 0;
    for (const int number : checked_maps) {
        const std::optional<MapFile> map = data->load_map(number);
        REQUIRE(map.has_value());
        for (const MapEntity& entity : map->entities()) {
            if (entity.marker_type >= 0 ||
                TriggerFire::mode(entity) != "counter") {
                continue;
            }
            MissionProgress spent(0);
            Driver driver = Driver::ready(*map, prs, spent);
            CHECK(TriggerFire::set_off(driver.behaviour(),
                                       entity.file_offset) ==
                  LiveFire::Refused);
            ++relays;
        }
    }
    CHECK(relays > 0);
}

}  // TEST_SUITE

}  // namespace skynet_tests
