// How a deathmatch starts: a host's arena, a client's join, a network demo's
// playback.

#include "net/dm_game.h"

#include <map>
#include <utility>

#include "formats/game_data.h"
#include "formats/net_level_list.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/player/player_start.h"
#include "gameplay/weapons/weapon_system.h"
#include "net/dm_arena.h"
#include "net/dm_bots.h"
#include "net/dm_client.h"
#include "net/dm_host.h"
#include "net/dm_level_blasts.h"
#include "net/dm_nav.h"
#include "net/dm_server.h"
#include "net/dm_text.h"
#include "net/net_demo.h"
#include "retroeng/core/log.h"
#include "retroeng/net/net_endpoint.h"
#include "retroeng/net/replay_transport.h"
#include "retroeng/net/udp_transport.h"
#include "retroeng/physics/collision_world.h"
#include "world/behaviour/level_behaviour.h"

namespace skynet::net {

namespace {

using missions::VehicleMode;
using retroeng::net::ByteSpan;
using retroeng::net::Channel;
using retroeng::net::IpAddress;
using retroeng::net::IpEndpoint;
using retroeng::net::NetEndpoint;
using retroeng::net::NetTransport;
using retroeng::net::TransportListener;

/// The demo player's transport, borrowed: the endpoint owns what it is given
/// and destroys it, the replay's transport belongs to the player.
class BorrowedTransport final : public NetTransport {
public:
    explicit BorrowedTransport(NetTransport& inner) : inner_(inner) {}

    bool is_server() const override { return inner_.is_server(); }
    int local_port() const override { return inner_.local_port(); }
    void poll(TransportListener& listener) override { inner_.poll(listener); }
    void send(int peer, ByteSpan data, Channel channel) override {
        inner_.send(peer, data, channel);
    }
    void disconnect(int peer, ByteSpan reason) override {
        inner_.disconnect(peer, reason);
    }
    bool remote_endpoint(int peer, IpEndpoint& out) const override {
        return inner_.remote_endpoint(peer, out);
    }

private:
    NetTransport& inner_;
};

void fail(std::string* error, std::string why) {
    if (error != nullptr) {
        *error = std::move(why);
    }
}

formats::NetLevel net_level(const formats::GameData& data, int map) {
    std::vector<formats::NetLevel> levels;
    if (const auto bytes =
            data.read_loose(formats::NetLevelList::file_name)) {
        levels = formats::NetLevelList::parse(formats::ByteSpan{*bytes});
    } else {
        levels = formats::NetLevelList::built_in();
    }
    return formats::NetLevelList::for_map(levels, map);
}

const IpAddress* bound(const DmRunOptions& o) {
    return o.bind.has_value() ? &*o.bind : nullptr;
}

/// DOS drops each parked vehicle on the floor under its marker (0x131002): a
/// deck or a bridge over the terrain holds it.
Vec3 floor_of(campaign::GameSession& session, const Vec3& marker) {
    retroeng::physics::Hit hit;
    if (session.world().raycast(marker + Vec3{0.0f, 40.0f, 0.0f},
                                Vec3{0.0f, -1.0f, 0.0f}, 4000.0f, hit)) {
        return hit.point;
    }
    return marker;
}

/// The arena on the host's own level: the campaign's clear-spawn nudge moves a
/// spawn marker inside a prop to the nearest free spot.
DmArena placed(campaign::GameSession& session, const DmArena& arena,
               int& nudged) {
    DmArena out;
    out.map = arena.map;
    out.item_spots = arena.item_spots;
    out.spawns = arena.spawns;
    for (DmSpawn& spawn : out.spawns) {
        const Vec3 fixed = PlayerStart::clear(
            session.world(), session.player().body(), spawn.feet);
        if (!(fixed == spawn.feet)) {
            ++nudged;
        }
        spawn.feet = fixed;
    }
    for (const Vec3& spot : arena.jeep_spots) {
        out.jeep_spots.push_back(floor_of(session, spot));
    }
    for (const Vec3& spot : arena.hk_spots) {
        out.hk_spots.push_back(floor_of(session, spot));
    }
    return out;
}

/// "arena MAP.605 'CITY': 12 spawns (1 nudged clear), ...".
void log_arena(const formats::NetLevel& level, const DmArena& arena, int nudged,
               const DmServer& server) {
    int jeeps = 0;
    int hks = 0;
    for (const auto& [key, vehicle] : server.vehicles()) {
        (void)key;
        if (vehicle.kind == VehicleMode::Jeep) {
            ++jeeps;
        } else if (vehicle.kind == VehicleMode::Hk) {
            ++hks;
        }
    }
    retroeng::Log::info(
        "Net", "arena " + level.map_name() + " '" + level.name + "': " +
                   std::to_string(arena.spawns.size()) + " spawns (" +
                   std::to_string(nudged) + " nudged clear), " +
                   std::to_string(arena.item_spots.size()) + " item spots, " +
                   std::to_string(server.pickups().size()) +
                   " pickups placed, " + std::to_string(jeeps) +
                   " jeeps and " + std::to_string(hks) + " HKs parked");
}

}  // namespace

std::unique_ptr<DmGame> DmGame::start_host(
    campaign::GameSession& session, const DmRunOptions& o, std::string* error,
    std::unique_ptr<NetTransport> transport) {
    fail(error, "");
    const int map = o.host_map.value_or(605);
    const formats::NetLevel level = net_level(session.data(), map);
    const std::optional<DmArena> arena = DmArena::load(session.data(), map);
    if (!arena) {
        fail(error, level.map_name() + " is not in the data");
        return nullptr;
    }

    const DmSettings settings = o.settings_for(level);
    std::unique_ptr<NetTransport> listening = std::move(transport);
    if (!listening) {
        listening = retroeng::net::UdpTransport::listen(
            o.port, DmProtocol::app_key, DmRunOptions::cap(settings),
            bound(o));
    }
    if (!listening) {
        fail(error, "cannot host on port " + std::to_string(o.port) +
                        " (taken?)");
        return nullptr;
    }

    auto endpoint = std::make_unique<NetEndpoint>(std::move(listening));
    auto server = std::make_unique<DmServer>(settings);
    auto host = std::make_unique<DmHost>(*endpoint, *server, o.name, o.cls,
                                         o.avatar);
    host->policy = o.host_policy();
    retroeng::Log::info(
        "Net", "classes " + DmProtocol::rules_name(settings.classes) +
                   ", password " +
                   (host->policy.password_key ? "on" : "off"));
    std::unique_ptr<DmGame> game(new DmGame(
        session,
        std::make_unique<DmLink>(std::move(endpoint), std::move(server),
                                 std::move(host)),
        nullptr));
    if (!session.start_deathmatch(map)) {
        game->dispose();
        fail(error, level.map_name() + " does not load");
        return nullptr;
    }

    game->host_level(level, *arena);
    game->open_doors(o);
    if (o.bots > 0) {
        game->start_bots();
    }
    return game;
}

void DmGame::host_level(const formats::NetLevel& level, const DmArena& arena) {
    level_up_ = true;
    // Step 8: the map's own state is the server's (the host's level, in the
    // server role); a broken crate's item becomes a server pickup. NEW ROUND
    // puts the level back as it starts now (its loops too).
    campaign::GameSession& session = session_;
    const std::map<int, campaign::SessionLoop> start_loops = session.loops();
    level_server_ = std::make_unique<DmLevelServer>(
        *session.behaviour(),
        [&session, start_loops](const behaviour::BehaviourSnapshot& snap) {
            session.reset_level(snap, start_loops);
        });
    DmHost* host = link_->host();
    DmServer& server = host->server();
    host->level = level_server_.get();
    // The host's server is read at the drop.
    session.deathmatch_hooks.drop = [host](int sprite, const Vec3& at) {
        host->server().drop(sprite, at);
    };
    own_level_blasts(session, *level_server_, server);

    int nudged = 0;
    const DmArena on_level = placed(session, arena, nudged);
    server.set_arena(on_level);
    log_arena(level, on_level, nudged, server);
}

void DmGame::open_doors(const DmRunOptions& o) {
    DmHost& host = *link_->host();
    retroeng::Log::info("Net",
                        "listening on port " + std::to_string(host.port()));
    if (o.discovery &&
        !host.start_discovery(DmProtocol::discovery_port, bound(o))) {
        retroeng::Log::warn(
            "Net", "discovery port " +
                       std::to_string(DmProtocol::discovery_port) +
                       " busy: this game will not show in LAN lists");
    }

    if (o.public_game) {
        if (!host.start_master(o.master.value_or(""),
                               DmProtocol::game_id(session_.data().game()),
                               bound(o))) {
            retroeng::Log::warn(
                "Net", "PUBLIC: the master server's address '" +
                           o.master.value_or("") +
                           "' cannot be read: this game is not listed");
        }
    }

    host.report_level_ready();
    for (const auto& [key, vehicle] : host.server().vehicles()) {
        retroeng::Log::info(
            "Net", "vehicle " + std::to_string(key) + " (" +
                       dm_text::vehicle_name(vehicle.kind) + ") at " +
                       dm_text::place(vehicle.position));
    }
}

void DmGame::start_bots() {
    DmHost& host = *link_->host();
    const std::string& cache = session_.map_robots().nav_cache_folder();
    bots_ = DmBots::start(
        host, session_.world(), session_.weapons().table(), std::nullopt,
        DmNav::soldier_mesh(session_, cache),
        DmNav::rides(session_, link_->vehicle_list(), cache));
}

std::unique_ptr<DmGame> DmGame::start_client(
    campaign::GameSession& session, const DmRunOptions& o, std::string* error,
    std::unique_ptr<NetTransport> transport) {
    fail(error, "");
    const bool given = transport != nullptr;
    if (!given && !o.join_host) {
        fail(error, "--find works headless only (--headless or --smoke)");
        return nullptr;
    }

    std::unique_ptr<NetTransport> joined =
        given ? std::move(transport) : client_transport(o);
    if (!joined) {
        fail(error, "cannot connect to " + *o.join_host + ":" +
                        std::to_string(o.port));
        return nullptr;
    }

    auto endpoint = std::make_unique<NetEndpoint>(std::move(joined));
    auto client = std::make_unique<DmClient>(*endpoint, o.name, o.cls,
                                             o.password, o.avatar);
    if (!given) {
        retroeng::Log::info(
            "Net", "connecting to " + *o.join_host + ":" +
                       std::to_string(o.port) + " as " + client->name() +
                       (o.introduce ? " through the master server " +
                                          o.master.value_or("")
                                    : ""));
    }
    return std::unique_ptr<DmGame>(new DmGame(
        session,
        std::make_unique<DmLink>(std::move(endpoint), std::move(client)),
        nullptr));
}

std::unique_ptr<DmGame> DmGame::start_replay(campaign::GameSession& session,
                                             NetDemoPlayer& player) {
    auto endpoint = std::make_unique<NetEndpoint>(
        std::make_unique<BorrowedTransport>(player.transport));
    auto client =
        std::make_unique<DmClient>(*endpoint, "DEMO", DmClass::Human);
    std::unique_ptr<DmGame> game(new DmGame(
        session,
        std::make_unique<DmLink>(std::move(endpoint), std::move(client)),
        &player));
    session.player().noclip = true;
    return game;
}

bool DmGame::join_level(int map) {
    if (!session_.start_deathmatch(map)) {
        return false;
    }

    level_up_ = true;
    const std::map<int, campaign::SessionLoop> start_loops = session_.loops();
    level_ = std::make_unique<DmLevelClient>(
        *session_.behaviour(),
        [this](const behaviour::LevelIntent& intent) {
            link_->client()->send_level_intent(intent);
        },
        [this, start_loops](const behaviour::BehaviourSnapshot& snap) {
            session_.reset_level(snap, start_loops);
        });
    // Level blasts are the server's: here they are only seen and heard, they
    // strike nothing.
    session_.deathmatch_hooks.level_blast = [](int source, const Vec3& at,
                                               float strength) {
        (void)source;
        (void)at;
        (void)strength;
    };
    return true;
}

}  // namespace skynet::net
