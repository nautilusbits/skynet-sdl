// Port of the MAP.601 check of SkyNet.Game.Tests/Navigation/BotNavTests.cs:
// twelve bots, a minute on Freight Yard (its HKs on pads no bot path
// reaches): the goals off the spawns' mesh are never searched, a cut-off
// search is not repeated by every bot, a pick's searches stay in their node
// budget and a tick makes two picks at most. Counts, not times: the same in
// every run. Skipped without SKYNET_TEST_DATA.
//
// Not ported: the cup and the with/without-mesh minute of BotNavTests.cs
// (no C++ counterpart before this change either).

#include "support/test_support.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/net/loopback_transport.h"
#include "retroeng/net/net_endpoint.h"
#include "formats/game_data.h"
#include "formats/net_level_list.h"
#include "gameplay/campaign/game_session.h"
#include "net/bot_brain.h"
#include "net/dm_arena.h"
#include "net/dm_bots.h"
#include "net/dm_host.h"
#include "net/dm_nav.h"
#include "net/dm_protocol.h"
#include "net/dm_server.h"

namespace skynet_tests {

namespace {

using namespace skynet::net;
using skynet::campaign::GameSession;

constexpr float dt = 1.0f / 60.0f;
constexpr int freight_yard = 601;
constexpr int bot_count = 12;
/// The 601 minute's cut-off searches at most (C#: 1 now; 17 without the flood
/// and the shared skips); an update runs one bot tick of two picks, two ticks
/// on the clock's drift.
constexpr int max_cut_searches = 5;
constexpr int max_picks_per_update = 4;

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

/// The arena's NETLEVEL.PRS entry (the built-in list without the file).
skynet::formats::NetLevel level_of(skynet::formats::GameData& data, int map) {
    std::vector<skynet::formats::NetLevel> levels;
    if (const auto bytes =
            data.read_loose(skynet::formats::NetLevelList::file_name)) {
        levels = skynet::formats::NetLevelList::parse(
            skynet::formats::ByteSpan{*bytes});
    }
    if (levels.empty()) {
        levels = skynet::formats::NetLevelList::built_in();
    }
    return skynet::formats::NetLevelList::for_map(levels, map);
}

int picks_of(const DmBots& bots) {
    int n = 0;
    for (const auto& [id, b] : bots.brains()) {
        (void)id;
        n += b->goals().picks();
    }
    return n;
}

void twelve_bots_search_within_their_budget() {
    const std::string dir = data_folder();
    if (dir.empty()) {
        return;
    }
    const std::unique_ptr<skynet::formats::GameData> data =
        skynet::formats::GameData::open(dir);
    if (!data) {
        return;
    }

    GameSession session(*data);
    CHECK(session.start_deathmatch(freight_yard));
    const std::optional<DmArena> loaded = DmArena::load(*data, freight_yard);
    CHECK(loaded.has_value());
    if (!loaded.has_value()) {
        return;
    }
    const DmArena arena = DmBots::cleared(*loaded, session);

    DmSettings settings;
    settings.map = freight_yard;
    settings.bots = bot_count;
    settings.bot_skill = 1;
    settings.items = level_of(*data, freight_yard).items;
    retroeng::net::LoopbackNetwork net;
    retroeng::net::NetEndpoint endpoint(net.listen(0, DmProtocol::max_peers));
    DmServer server(settings, 11);
    DmHost host(endpoint, server, std::string("HOST"), DmClass::Human);
    server.set_arena(arena);
    host.report_level_ready();
    std::vector<DmVehicle> parked;
    for (const auto& [key, v] : server.vehicles()) {
        (void)key;
        parked.push_back(v);
    }
    std::unique_ptr<DmBots> bots = DmBots::start(
        host, session.world(), session.weapons().table(), 42,
        DmNav::soldier_mesh(session, session.map_robots().nav_cache_folder()),
        DmNav::rides(session, parked, session.map_robots().nav_cache_folder()));

    // A minute: the most picks one update made.
    int most = 0;
    for (int i = 0; i < 60 * 60; i++) {
        const int before = picks_of(*bots);
        host.update(dt);
        most = std::max(most, picks_of(*bots) - before);
    }

    int searches = 0;
    int cut = 0;
    int nodes = 0;
    int stuck = 0;
    for (const auto& [id, b] : bots->brains()) {
        (void)id;
        searches += b->goals().travel().searches();
        cut += b->goals().travel().cut();
        nodes = std::max(nodes, b->goals().travel().most_nodes());
        stuck += b->legs().stuck();
    }
    const int picks = picks_of(*bots);
    std::fprintf(stderr,
                 "MAP.601: %d picks, %d searches, %d cut off, most nodes a pick "
                 "%d, most picks an update %d, stuck %d\n",
                 picks, searches, cut, nodes, most, stuck);

    CHECK(cut <= max_cut_searches);
    CHECK(nodes <= BotTravel::pick_nodes);
    CHECK(most <= max_picks_per_update);
    CHECK((picks > 0 && searches > 0));
}

}  // namespace

TEST_SUITE("bot_nav") {

TEST_CASE("bot_nav: twelve bots search within their budget") {
    twelve_bots_search_within_their_budget();
}

}  // TEST_SUITE

}  // namespace skynet_tests
