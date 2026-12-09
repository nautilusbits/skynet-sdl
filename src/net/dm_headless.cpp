// Port of SkyNet.Game/Net/DmHeadless.cs.

#include "net/dm_headless.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "retroeng/core/log.h"
#include "retroeng/net/master/master_browser.h"
#include "retroeng/net/master/master_protocol.h"
#include "retroeng/net/net_endpoint.h"
#include "retroeng/net/udp_transport.h"
#include "formats/game_data.h"
#include "formats/net_level_list.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/enemies/enemy_models.h"
#include "net/dm_arena.h"
#include "net/dm_avatar_table.h"
#include "net/dm_bots.h"
#include "net/dm_client.h"
#include "net/dm_host.h"
#include "net/dm_protocol.h"
#include "net/dm_nav.h"
#include "net/dm_run_options.h"
#include "net/dm_server.h"
#include "net/parked_vehicle_colliders.h"

namespace skynet::net {

namespace {

using retroeng::Log;
using retroeng::net::IpAddress;
using retroeng::net::NetEndpoint;
using retroeng::net::UdpTransport;

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() &&
           text.substr(0, prefix.size()) == prefix;
}

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = static_cast<char>(
            std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool equals_ignore_case(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

std::string_view trim(std::string_view text) {
    while (!text.empty() &&
           std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() &&
           std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    return text;
}

/// C# int.TryParse (NumberStyles.Integer: white space and a sign allowed).
bool try_int(std::string_view text, int& out) {
    const std::string_view t = trim(text);
    if (t.empty()) {
        return false;
    }
    const std::string copy(t);
    char* end = nullptr;
    errno = 0;
    const long value = std::strtol(copy.c_str(), &end, 10);
    if (errno != 0 || end == copy.c_str() || *end != '\0' ||
        value < std::numeric_limits<int>::min() ||
        value > std::numeric_limits<int>::max()) {
        return false;
    }
    out = static_cast<int>(value);
    return true;
}

/// C# int.TryParse (NumberStyles.None: digits alone, no sign).
bool try_digits(std::string_view text, int& out) {
    if (text.empty()) {
        return false;
    }
    int value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') {
            return false;
        }
        const int digit = c - '0';
        if (value > (std::numeric_limits<int>::max() - digit) / 10) {
            return false;
        }
        value = value * 10 + digit;
    }
    out = value;
    return true;
}

/// C# double.TryParse (NumberStyles.Float, invariant).
bool try_double(std::string_view text, double& out) {
    const std::string_view t = trim(text);
    if (t.empty()) {
        return false;
    }
    const std::string copy(t);
    char* end = nullptr;
    errno = 0;
    const double value = std::strtod(copy.c_str(), &end);
    if (end == copy.c_str() || *end != '\0' || !std::isfinite(value)) {
        return false;
    }
    out = value;
    return true;
}

/// C# `{value:0}`.
std::string num0(float value) {
    return std::to_string(static_cast<long long>(std::llround(value)));
}

/// C# `{map:000}`.
std::string three_digits(int value) {
    std::ostringstream out;
    out << std::setw(3) << std::setfill('0') << value;
    return out.str();
}

/// C# `Fmt(Vector3)`.
std::string fmt(const Vec3& v) {
    return num0(v.x) + "," + num0(v.y) + "," + num0(v.z);
}

std::string state_name(retroeng::net::master::MasterBrowserState state) {
    using State = retroeng::net::master::MasterBrowserState;
    switch (state) {
        case State::Resolving:
            return "Resolving";
        case State::Querying:
            return "Querying";
        case State::Listed:
            return "Listed";
        case State::NoAnswer:
            return "NoAnswer";
        case State::Unreachable:
            return "Unreachable";
    }
    return "Unknown";
}

/// The clock of the run's loop.
using Clock = std::chrono::steady_clock;

double seconds_since(const Clock::time_point& start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

void sleep_tick() {
    std::this_thread::sleep_for(std::chrono::duration<double>(
        DmHeadless::tick_seconds));
}

// ---- host ----------------------------------------------------------------

int run_host(formats::GameData& data, const DmRunOptions& o, int map_number) {
    std::vector<formats::NetLevel> levels;
    if (const auto bytes = data.read_loose(formats::NetLevelList::file_name)) {
        levels = formats::NetLevelList::parse(formats::ByteSpan{*bytes});
    } else {
        levels = formats::NetLevelList::built_in();
    }
    const formats::NetLevel level =
        formats::NetLevelList::for_map(levels, map_number);
    std::optional<DmArena> arena = DmArena::load(data, map_number);
    if (!arena) {
        Log::error("Net", level.map_name() + " is not in the data");
        return 1;
    }

    Log::info("Net", "arena " + level.map_name() + " '" + level.name + "': " +
                         std::to_string(arena->spawns.size()) +
                         " spawns, " +
                         std::to_string(arena->item_spots.size()) +
                         " item spots");
    const DmSettings settings = o.settings_for(level);
    const int cap = DmRunOptions::cap(settings);
    std::unique_ptr<UdpTransport> transport = UdpTransport::listen(
        o.port, DmProtocol::app_key, cap,
        o.bind.has_value() ? &*o.bind : nullptr);
    if (!transport) {
        Log::error("Net", "cannot host on port " + std::to_string(o.port) +
                              " (taken?)");
        return 1;
    }

    NetEndpoint endpoint(std::move(transport));
    DmServer server(settings);
    DmHost host(endpoint, server, o.name, o.cls, o.avatar);
    host.policy = o.host_policy();
    host.log = [](const std::string& line) { Log::info("Net", line); };
    Log::info("Net",
              "classes " + DmProtocol::rules_name(settings.classes) +
                  ", password " +
                  (host.policy.password_key ? "on" : "off"));

    // Bots walk the level's collision: the campaign's session builds it (no
    // window, no sound), and its clear-spawn nudge moves the spawns as the
    // windowed host does.
    std::unique_ptr<campaign::GameSession> session;
    if (o.bots > 0) {
        session = std::make_unique<campaign::GameSession>(data);
    }
    if (session != nullptr && session->start_deathmatch(map_number)) {
        arena = DmBots::cleared(*arena, *session);
    }

    host.server().set_arena(*arena);
    Log::info("Net", "listening on port " + std::to_string(host.port()));
    Log::info("Net", "placed " +
                         std::to_string(host.server().pickups().size()) +
                         " pickups");
    if (o.discovery && !host.start_discovery(
                            DmProtocol::discovery_port,
                            o.bind.has_value() ? &*o.bind : nullptr)) {
        Log::warn("Net",
                  "discovery port " +
                      std::to_string(DmProtocol::discovery_port) +
                      " busy: this game will not show in LAN lists");
    }

    host.report_level_ready();
    std::unique_ptr<enemies::EnemyModels> models;
    std::unique_ptr<ParkedVehicleColliders> parked;
    std::unique_ptr<DmBots> bots;
    if (session != nullptr) {
        models = std::make_unique<enemies::EnemyModels>(&data);
        // The host's server is read at the gather (the vehicles move).
        parked = std::make_unique<ParkedVehicleColliders>(
            [&host]() {
                std::vector<DmVehicle> vehicles;
                for (const auto& [key, vehicle] : host.server().vehicles()) {
                    (void)key;
                    vehicles.push_back(vehicle);
                }
                return vehicles;
            },
            *models);
        session->world().add(*parked);
        std::vector<DmVehicle> parked;
        for (const auto& entry : host.server().vehicles()) {
            parked.push_back(entry.second);
        }
        bots = DmBots::start(
            host, session->world(), session->weapons().table(), std::nullopt,
            DmNav::soldier_mesh(*session,
                                session->map_robots().nav_cache_folder()),
            DmNav::rides(*session, parked,
                         session->map_robots().nav_cache_folder()));
        Log::info("Net", std::to_string(o.bots) + " bots at skill " +
                             std::to_string(o.bot_skill));
    }

    const DmPlayer& me = host.server().players().at(host.local_id());
    Log::info("Net", "host spawned at " + fmt(me.position));

    bool saw_pose = false;
    bool was_hit = false;
    bool hit_back = false;
    bool client_left = false;
    int client = 0;
    host.pose_received = [&](int id, const Vec3& pos, float, float, int,
                             float) {
        if (!saw_pose) {
            Log::info("Net", "host sees player " + std::to_string(id) +
                                 " at " + fmt(pos));
        }
        saw_pose = true;
        client = id;
    };
    host.local_health_changed = [&](float hp, float, int attacker) {
        Log::info("Net", "host hit by " + std::to_string(attacker) +
                             ": health " + num0(hp));
        was_hit = was_hit || attacker > DmServer::host_id;
    };
    // DmHost's own removal sender went in first; this goes behind it.
    {
        auto previous = host.server().player_removed;
        host.server().player_removed = [&, previous](int id) {
            if (previous) {
                previous(id);
            }
            client_left = client_left || (id == client && client != 0);
        };
    }

    const Clock::time_point clock = Clock::now();
    double last = 0.0;
    int code = 0;
    for (;;) {
        const double now = seconds_since(clock);
        const double dt = now - last;
        last = now;
        host.update(dt);
        host.send_pose(me.position, me.yaw + static_cast<float>(now) * 0.5f,
                       0.0f, 0, dt);
        if (o.smoke) {
            if (saw_pose && was_hit && !hit_back &&
                host.server().is_alive(client)) {
                hit_back = true;
                host.hit(client, 100.0f, 1);
                Log::info("Net", "host hits player " + std::to_string(client) +
                                     " back");
            }

            if (hit_back && client_left) {
                Log::info("Net",
                          "SMOKE host: PASS (saw the client's pose, was hit, "
                          "hit back, the client left)");
                host.shutdown();
                code = 0;
                break;
            }
        }

        if (o.quit_after > 0.0 && now >= o.quit_after) {
            host.shutdown();
            if (o.smoke) {
                Log::error(
                    "Net",
                    std::string("SMOKE host: FAIL (saw pose ") +
                        (saw_pose ? "True" : "False") + ", was hit " +
                        (was_hit ? "True" : "False") + ", hit back " +
                        (hit_back ? "True" : "False") + ", client left " +
                        (client_left ? "True" : "False") + ")");
                code = 1;
            } else {
                code = 0;
            }
            break;
        }

        sleep_tick();
    }

    bots.reset();
    parked.reset();
    models.reset();
    host.dispose();
    return code;
}

// ---- client --------------------------------------------------------------

/// `--find`: the master's list until the named server shows (or the time is
/// up).
std::optional<DmRunOptions> find_in_master(formats::GameData& data,
                                           const DmRunOptions& o) {
    using retroeng::net::master::MasterBrowser;
    using retroeng::net::master::MasterBrowserState;

    std::unique_ptr<MasterBrowser> browser = MasterBrowser::start(
        *o.master, DmProtocol::game_id(data.game()), DmProtocol::version);
    if (!browser) {
        Log::error("Net", "cannot read the master address '" + *o.master + "'");
        return std::nullopt;
    }

    Log::info("Net", "asking the master server " + browser->master_name() +
                         " for '" + *o.find + "'");
    const Clock::time_point clock = Clock::now();
    const double limit = o.quit_after > 0.0 ? o.quit_after : 30.0;
    double refreshed = 0.0;
    while (seconds_since(clock) < limit) {
        const double now = seconds_since(clock);
        browser->poll(now);
        if (browser->state() == MasterBrowserState::Unreachable) {
            break;
        }

        const retroeng::net::master::BrowsedServer* match = nullptr;
        for (const retroeng::net::master::BrowsedServer& entry :
             browser->servers()) {
            if (entry.info.name == *o.find) {
                match = &entry;
                break;
            }
        }
        if (match != nullptr &&
            (match->ping_ms.has_value() || now - refreshed > 3.0)) {
            const retroeng::net::master::BrowsedServer& entry = *match;
            Log::info(
                "Net",
                "found '" + entry.info.name + "' at " + entry.address.text() +
                    " in the master's list (" + entry.info.map + ", " +
                    std::to_string(entry.info.players) + "/" +
                    std::to_string(entry.info.max_players) + " players, ping " +
                    (entry.ping_ms.has_value()
                         ? std::to_string(*entry.ping_ms) + " ms"
                         : std::string("none")) +
                    ", " + (entry.nat() ? "behind a NAT" : "direct") +
                    "); joining through the introduction");
            DmRunOptions found = o;
            found.join_host = entry.address.address.text();
            found.port = static_cast<int>(entry.address.port);
            found.introduce = true;
            return found;
        }

        if ((browser->state() == MasterBrowserState::Listed ||
             browser->state() == MasterBrowserState::NoAnswer) &&
            now - refreshed > 1.0) {
            refreshed = now;
            browser->refresh();
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }

    Log::error("Net", "'" + *o.find + "' is not in the master's list (" +
                          state_name(browser->state()) + ", " +
                          std::to_string(browser->servers().size()) +
                          " servers)");
    return std::nullopt;
}

int run_client(formats::GameData& data, DmRunOptions o) {
    if (o.find) {
        const std::optional<DmRunOptions> found = find_in_master(data, o);
        if (!found) {
            return 1;
        }
        o = *found;
    }

    std::unique_ptr<retroeng::net::NetTransport> transport =
        client_transport(o);
    if (!transport) {
        Log::error("Net", "cannot connect to " + o.join_host.value_or("") + ":" +
                              std::to_string(o.port));
        return 1;
    }

    NetEndpoint endpoint(std::move(transport));
    DmClient client(endpoint, o.name, o.cls, o.password, o.avatar);
    Log::info("Net", "connecting to " + o.join_host.value_or("") + ":" +
                         std::to_string(o.port) + " as " + client.name());

    std::optional<std::string> gone;
    bool saw_host = false;
    bool hit_sent = false;
    bool was_hit = false;
    bool left = false;
    std::vector<int> maps;
    double next_shot = 0.0;

    client.disconnected = [&](const std::string& reason) { gone = reason; };
    client.welcomed = [&]() {
        const DmSettings& s = *client.settings();
        maps.push_back(s.map);
        Log::info("Net", "welcome: player " +
                             std::to_string(client.local_id()) + ", MAP." +
                             three_digits(s.map) + " '" + s.arena + "', " +
                             std::to_string(client.players().size()) +
                             " players, " +
                             std::to_string(client.pickups().size()) +
                             " pickups");
        // The arena is loaded the way the windowed game will (here only to
        // check it is there).
        if (const std::optional<DmArena> arena = DmArena::load(data, s.map)) {
            Log::info("Net", "arena loaded: " +
                                 std::to_string(arena->spawns.size()) +
                                 " spawns");
            client.report_level_ready();
        } else {
            Log::error("Net", "MAP." + three_digits(s.map) +
                                  " is not in this game's data");
            client.leave();
        }
    };
    client.respawned = [&](int id, const DmSpawn& spawn) {
        if (id == client.local_id()) {
            Log::info("Net", "spawned at " + fmt(spawn.feet));
        }
    };
    client.pose_received = [&](int id, const Vec3& pos, float, float, int,
                               float) {
        if (id == DmServer::host_id && !saw_host) {
            saw_host = true;
            Log::info("Net", "client sees the host at " + fmt(pos));
        }
    };
    client.local_health_changed = [&](float hp, float, int attacker) {
        Log::info("Net", "client hit by " + std::to_string(attacker) +
                             ": health " + num0(hp));
        was_hit = was_hit || attacker == DmServer::host_id;
    };

    const Clock::time_point clock = Clock::now();
    double last = 0.0;
    int code = 0;
    for (;;) {
        const double now = seconds_since(clock);
        const double dt = now - last;
        last = now;
        client.update(dt);
        if (left) {
            code = 0;  // the poll after leave() let the disconnect go out
            break;
        }

        if (gone) {
            Log::error("Net", "disconnected: " + *gone);
            code = o.smoke ? 1 : 0;
            break;
        }

        const auto self = client.players().find(client.local_id());
        if (o.smoke_dedicated) {
            if (self != client.players().end() && self->second.alive) {
                client.send_pose(self->second.position,
                                 self->second.yaw +
                                     static_cast<float>(now) * 0.3f,
                                 0.0f, 0, dt);
                const DmPlayer* other = nullptr;
                for (const auto& [id, player] : client.players()) {
                    if (!player.bot && id != client.local_id() &&
                        player.alive) {
                        other = &player;
                        break;  // the map's order is by id
                    }
                }
                if (other != nullptr && client.local_id() < other->id &&
                    client.match_running() && now >= next_shot) {
                    next_shot = now + 0.4;
                    client.send_hit(other->id, 100.0f, 1);
                }
            }

            if (maps.size() >= 2) {
                Log::info("Net",
                          "SMOKE client: PASS (welcomed on MAP." +
                              three_digits(maps.front()) +
                              ", then moved to MAP." +
                              three_digits(maps.back()) + ")");
                client.leave();
                left = true;
            }
        } else if (self != client.players().end() && self->second.alive) {
            client.send_pose(self->second.position, self->second.yaw, 0.0f, 0,
                             dt);
            if (o.smoke && saw_host && !hit_sent) {
                hit_sent = true;
                client.send_hit(DmServer::host_id, 100.0f, 1);
                Log::info("Net", "client hits the host");
            }

            if (o.smoke && was_hit) {
                Log::info("Net",
                          "SMOKE client: PASS (welcomed, spawned, saw the "
                          "host's pose, hit it, was hit back)");
                client.leave();
                left = true;
            }
        }

        if (!left && o.quit_after > 0.0 && now >= o.quit_after) {
            client.leave();
            if (o.smoke) {
                if (o.smoke_dedicated) {
                    std::string list;
                    for (const int map : maps) {
                        if (!list.empty()) {
                            list += ", ";
                        }
                        list += "MAP." + three_digits(map);
                    }
                    Log::error("Net", "SMOKE client: FAIL (welcomed on " +
                                          (list.empty() ? std::string("none")
                                                        : list) +
                                          ")");
                } else {
                    Log::error(
                        "Net",
                        std::string("SMOKE client: FAIL (welcomed ") +
                            (client.active() ? "True" : "False") +
                            ", saw host " + (saw_host ? "True" : "False") +
                            ", hit sent " + (hit_sent ? "True" : "False") +
                            ", was hit " + (was_hit ? "True" : "False") +
                            ")");
                }
                code = 1;
                break;
            }

            code = 0;
            break;
        }

        sleep_tick();
    }

    client.dispose();
    return code;
}

}  // namespace

// ---- the command line ----------------------------------------------------

bool DmHeadless::wants(const std::vector<std::string>& args) {
    for (const std::string& a : args) {
        if (starts_with(a, "--host") || starts_with(a, "--join") ||
            starts_with(a, "--find")) {
            return true;
        }
    }
    return false;
}

bool DmHeadless::headless(const std::vector<std::string>& args) {
    for (const std::string& a : args) {
        if (starts_with(a, "--smoke") || a == "--headless") {
            return true;
        }
    }
    return false;
}

DmHeadless::Split DmHeadless::split(const std::vector<std::string>& args) {
    // The network options' names; a value after a space belongs to them
    // (--port 27015).
    static const std::array<const char*, 18> net_keys{{
        "--host", "--join", "--port", "--name", "--class", "--bind",
        "--bots", "--bot-skill", "--time", "--frags", "--goal",
        "--goal-limit", "--quit-after", "--password", "--master", "--find",
        "--classes", "--avatar"}};
    static const std::array<const char*, 5> net_flags{{
        "--no-discovery", "--smoke", "--headless", "--cheats", "--public"}};
    // Options both runs read (the game's own parser too).
    static const std::array<const char*, 1> shared_keys{{"--data"}};
    static const std::array<const char*, 1> shared_flags{{"--offscreen"}};

    Split split;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        const std::size_t eq = a.find('=');
        const std::string key = (eq != std::string::npos && eq > 0)
                                    ? a.substr(0, eq)
                                    : a;
        const bool takes_next =
            (eq == std::string::npos || eq == 0) && i + 1 < args.size() &&
            !starts_with(args[i + 1], "--");
        const bool net_key =
            std::find(net_keys.begin(), net_keys.end(), key) != net_keys.end();
        const bool shared_key = std::find(shared_keys.begin(),
                                          shared_keys.end(),
                                          key) != shared_keys.end();
        const bool net_flag = std::find(net_flags.begin(), net_flags.end(), a) !=
                              net_flags.end();
        const bool shared_flag =
            std::find(shared_flags.begin(), shared_flags.end(), a) !=
            shared_flags.end();
        if (net_key || shared_key) {
            split.net.push_back(a);
            if (takes_next) {
                split.net.push_back(args[++i]);
            }
            if (shared_key) {
                split.game.push_back(a);
                if (takes_next) {
                    split.game.push_back(args[i]);
                }
            }
        } else if (net_flag) {
            split.net.push_back(a);
        } else {
            split.game.push_back(a);
            if (shared_flag) {
                split.net.push_back(a);
            }
        }
    }
    return split;
}

std::optional<DmRunOptions> DmHeadless::parse(
    const std::vector<std::string>& args, std::string& error) {
    error.clear();
    DmRunOptions o;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        std::string key;
        std::string value;
        const std::size_t eq = a.find('=');
        if (eq != std::string::npos && eq > 0) {
            key = a.substr(0, eq);
            value = a.substr(eq + 1);
        } else {
            key = a;
            if (i + 1 < args.size() && !starts_with(args[i + 1], "--")) {
                value = args[++i];
            }
        }

        if (key == "--host") {
            const std::optional<int> map = formats::NetLevelList::parse_map_name(
                value.empty() ? "MAP.605" : value);
            if (!map) {
                error = "--host takes a map like MAP.605, not '" + value + "'";
                return std::nullopt;
            }
            o.host_map = *map;
        } else if (key == "--join") {
            const std::string host = value.empty() ? "127.0.0.1" : value;
            const std::size_t colon = host.rfind(':');
            int port = 0;
            if (colon != std::string::npos && colon > 0 &&
                try_digits(std::string_view(host).substr(colon + 1), port)) {
                o.join_host = host.substr(0, colon);
                o.port = port;
            } else {
                o.join_host = host;
            }
        } else if (key == "--port") {
            int port = 0;
            if (!try_int(value, port) || port < 0 || port > 65535) {
                error = "--port takes a port 0-65535, not '" + value + "'";
                return std::nullopt;
            }
            o.port = port;
        } else if (key == "--name") {
            o.name = value;
        } else if (key == "--master") {
            o.master = value;
        } else if (key == "--public") {
            o.public_game = true;
        } else if (key == "--find") {
            o.find = value;
        } else if (key == "--password") {
            o.password = value;
        } else if (key == "--classes") {
            const std::optional<DmClassRules> rules =
                DmProtocol::parse_rules(value);
            if (!rules) {
                error = "--classes takes dos or balanced, not '" + value + "'";
                return std::nullopt;
            }
            o.classes = *rules;
        } else if (key == "--class") {
            o.cls = equals_ignore_case(value, "terminator")
                        ? DmClass::Terminator
                        : DmClass::Human;
        } else if (key == "--avatar") {
            int avatar = 0;
            if (!try_int(value, avatar) || avatar < 1 ||
                avatar > DmAvatarTable::count) {
                error = "--avatar takes 1 to " +
                        std::to_string(DmAvatarTable::count) + ", not '" +
                        value + "'";
                return std::nullopt;
            }
            // The avatar names its class (7 and 13 are the machines).
            o.avatar = avatar;
            o.cls = DmAvatarTable::get(avatar).cls();
        } else if (key == "--bind") {
            IpAddress bind;
            if (!IpAddress::try_parse(value, bind)) {
                error = "--bind takes an IP address, not '" + value + "'";
                return std::nullopt;
            }
            o.bind = bind;
        } else if (key == "--no-discovery") {
            o.discovery = false;
        } else if (key == "--cheats") {
            o.cheats = true;
        } else if (key == "--goal") {
            const std::string word = lower(value);
            if (word != "points" && word != "kills" && word != "lives" &&
                word != "time") {
                error = "--goal takes points, kills, lives or time, not '" +
                        value + "'";
                return std::nullopt;
            }
            o.goal = DmSettings::parse_goal(value);
        } else if (key == "--bots" || key == "--bot-skill" ||
                   key == "--time" || key == "--frags" ||
                   key == "--goal-limit") {
            int n = 0;
            if (!try_int(value, n)) {
                error = key + " takes a whole number, not '" + value + "'";
                return std::nullopt;
            }
            if (key == "--bots") {
                o.bots = std::clamp(n, 0, 12);
            } else if (key == "--bot-skill") {
                o.bot_skill = std::clamp(n, 0, 2);
            } else if (key == "--time") {
                o.time_limit_minutes = std::clamp(n, 0, 180);
            } else {
                o.goal_limit = std::clamp(n, 0, 99999);
            }
        } else if (key == "--quit-after") {
            double after = 0.0;
            if (!try_double(value, after) || after < 0.0) {
                error = "--quit-after takes seconds, not '" + value + "'";
                return std::nullopt;
            }
            o.quit_after = after;
        } else if (key == "--smoke") {
            o.smoke = true;
            if (value == "dedicated") {
                o.smoke_dedicated = true;
            }
        } else if (key == "--headless") {
            // headless() decided it.
        } else if (key == "--data") {
            o.data = value;
        } else if (key == "--offscreen") {
            // the windowed game's; this run has no window
        } else {
            error = "Unknown option " + key + " for a network run";
            return std::nullopt;
        }
    }

    if (!o.host_map && !o.join_host && !o.find) {
        error = "--host, --join or --find is needed";
        return std::nullopt;
    }

    std::string master_host;
    int master_port = 0;
    if ((o.find || o.public_game) &&
        !retroeng::net::master::protocol::try_parse_address(
            o.master.value_or(""), retroeng::net::master::protocol::default_port,
            master_host, master_port)) {
        error = "--find and --public need --master=HOST[:PORT]";
        return std::nullopt;
    }

    if (o.port < 0 || o.port > 65535 ||
        (o.join_host.has_value() && o.port == 0)) {
        error = "--port must be 1-65535 (0 = any free port, hosting only)";
        return std::nullopt;
    }

    if (o.smoke && o.quit_after <= 0.0) {
        o.quit_after = 30.0;
    }

    return o;
}

int DmHeadless::run(const std::vector<std::string>& args) {
    retroeng::TextLogSink::attach_parent_console();
    retroeng::TextLogSink sink(/*plain=*/true);
    Log::add_sink(&sink, retroeng::LogLevel::Info);
    int code = 1;
    try {
        std::string error;
        const std::optional<DmRunOptions> o = parse(args, error);
        if (!o) {
            Log::error("Net", error.empty() ? "bad command line" : error);
            code = 2;
        } else {
            std::error_code ec;
            const std::string cwd = std::filesystem::current_path(ec).string();
            const std::optional<std::string> dir =
                formats::GameDataLocator::locate(o->data, std::nullopt,
                                                 {cwd, cwd});
            const std::unique_ptr<formats::GameData> data =
                dir ? formats::GameData::open(*dir) : nullptr;
            if (!data) {
                Log::error("Net",
                           "No game data found: pass --data <dir> or set "
                           "SKYNET_DATA.");
                code = 2;
            } else if (o->host_map) {
                code = run_host(*data, *o, *o->host_map);
            } else {
                code = run_client(*data, *o);
            }
        }
    } catch (const std::exception& e) {
        Log::error("Net", std::string("network run: ") + e.what());
        code = 1;
    }

    Log::remove_sink(&sink);
    return code;
}

}  // namespace skynet::net
