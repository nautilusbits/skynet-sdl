// Port of SkyNet.Game/Net/DmDedicated.cs.

#include "net/dm_dedicated.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <map>
#include <random>
#include <sstream>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/log.h"
#include "retroeng/net/net_endpoint.h"
#include "retroeng/net/udp_transport.h"
#include "retroeng/physics/collision_world.h"
#include "formats/game_data.h"
#include "formats/net_level_list.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/demos/campaign_demo.h"
#include "net/net_demo.h"
#include "gameplay/enemies/enemy_models.h"
#include "net/dm_arena.h"
#include "net/dm_bots.h"
#include "net/dm_level_blasts.h"
#include "net/dm_host.h"
#include "net/dm_level.h"
#include "net/dm_nav.h"
#include "net/dm_server.h"
#include "net/parked_vehicle_colliders.h"
#include "gameplay/player/player_start.h"
#include "gameplay/weapons/weapon_system.h"

namespace skynet::net {

namespace {

using retroeng::Log;
using retroeng::Vec3;

std::string map_tag(int map) {
    char text[16];
    std::snprintf(text, sizeof text, "MAP.%03d", map);
    return text;
}

std::string three_digits(int value) {
    std::ostringstream out;
    out << std::setw(3) << std::setfill('0') << value;
    return out.str();
}

/// "{value:0}": no decimals.
std::string num0(double value) {
    char text[32];
    std::snprintf(text, sizeof text, "%.0f", value);
    return text;
}

std::string trimmed(std::string text) {
    while (!text.empty() &&
           (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' ||
            text.back() == '\n')) {
        text.pop_back();
    }
    std::size_t begin = 0;
    while (begin < text.size() &&
           (text[begin] == ' ' || text[begin] == '\t' ||
            text[begin] == '\r' || text[begin] == '\n')) {
        ++begin;
    }
    return text.substr(begin);
}

/// DateTime.UtcNow:yyyyMMdd-HHmmss.
std::string utc_stamp() {
    const std::time_t now =
        std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm parts{};
#ifdef _WIN32
    gmtime_s(&parts, &now);
#else
    gmtime_r(&now, &parts);
#endif
    char text[32];
    std::snprintf(text, sizeof text, "%04d%02d%02d-%02d%02d%02d",
                  parts.tm_year + 1900, parts.tm_mon + 1, parts.tm_mday,
                  parts.tm_hour, parts.tm_min, parts.tm_sec);
    return text;
}

std::string lower(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

std::string upper(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

std::string goal_word(DmGoal goal) {
    switch (goal) {
        case DmGoal::Points:
            return "POINTS";
        case DmGoal::Kills:
            return "KILLS";
        case DmGoal::Lives:
            return "LIVES";
        case DmGoal::Time:
            return "TIME";
    }
    return "KILLS";
}

/// C# int.TryParse (a whole number, leading sign allowed).
bool try_int(std::string_view text, int& out) {
    if (text.empty()) {
        return false;
    }
    const std::string copy(text);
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

std::vector<formats::NetLevel> level_list(const formats::GameData& data) {
    if (const auto bytes =
            data.read_loose(formats::NetLevelList::file_name)) {
        return formats::NetLevelList::parse(formats::ByteSpan{*bytes});
    }
    return formats::NetLevelList::built_in();
}

std::string join(const std::vector<std::string>& items,
                 std::string_view separator) {
    std::string text;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i != 0) {
            text += separator;
        }
        text += items[i];
    }
    return text;
}

}  // namespace

// ---- start ---------------------------------------------------------------

std::unique_ptr<DmDedicated> DmDedicated::start(formats::GameData& data,
                                                const ServerConfig& config,
                                                std::string* error) {
    if (error != nullptr) {
        error->clear();
    }

    BanList bans;
    try {
        bans = BanList::load(config.ban_file.empty()
                                 ? std::string()
                                 : config.resolve(config.ban_file));
    } catch (const std::exception& e) {
        if (error != nullptr) {
            *error = "ban file " + config.ban_file + ": " + e.what();
        }
        return nullptr;
    }

    int cap = 1;
    for (const RotationEntry& entry : config.rotation) {
        cap = std::max(cap, entry.max_players.value_or(config.max_players));
    }
    cap = std::clamp(cap, 1, DmProtocol::max_peers);

    // A few more connections than players: a full server still says "Server is
    // full." itself.
    std::unique_ptr<retroeng::net::UdpTransport> transport =
        retroeng::net::UdpTransport::listen(
            config.port, DmProtocol::app_key, cap + 4,
            config.bind ? &*config.bind : nullptr,
            static_cast<int>(config.timeout_seconds * 1000.0));
    if (!transport) {
        if (error != nullptr) {
            *error = "cannot serve on port " + std::to_string(config.port) +
                     " (taken?)";
        }
        return nullptr;
    }

    std::unique_ptr<DmDedicated> d(new DmDedicated(
        data, config, std::move(bans), std::move(transport)));
    if (!d->load(0, error)) {
        d->dispose();
        return nullptr;
    }

    if (config.discovery &&
        !d->host().start_discovery(DmProtocol::discovery_port,
                                   config.bind ? &*config.bind : nullptr)) {
        d->write("discovery port " + std::to_string(DmProtocol::discovery_port) +
                 " busy: this server will not show in LAN lists");
    }

    std::string line = "'" + config.name + "' listening on port " +
                       std::to_string(d->port());
    if (config.bind) {
        line += " (" + config.bind->text() + ")";
    }
    line += ", " + std::to_string(config.rotation.size()) +
            " map(s) in the rotation, classes " +
            DmProtocol::rules_name(config.classes) + ", password " +
            (config.password_key ? "on" : "off") + ", " +
            std::to_string(d->bans().entries().size()) + " ban(s)";
    if (config.public_game) {
        line += ", public (master server " + config.master + ")";
    }
    d->write(line);

    if (config.public_game &&
        !d->host().start_master(config.master,
                                DmProtocol::game_id(data.game()),
                                config.bind ? &*config.bind : nullptr)) {
        d->write("public, but the master server's address '" + config.master +
                 "' cannot be read ('master' in the config): not listed");
    }

    return d;
}

DmDedicated::DmDedicated(formats::GameData& data, ServerConfig config,
                         BanList bans,
                         std::unique_ptr<retroeng::net::UdpTransport> transport)
    : data_(data),
      config_(std::move(config)),
      bans_(std::move(bans)),
      transport_(transport.get()),
      endpoint_(std::make_unique<retroeng::net::NetEndpoint>(
          std::move(transport))),
      session_(std::make_unique<campaign::GameSession>(data)),
      models_(std::make_unique<enemies::EnemyModels>(&data)) {
    if (transport_ != nullptr) {
        transport_->screen =
            [this](const retroeng::net::IpEndpoint& from) {
                return screen(from);
            };
    }
}

DmDedicated::~DmDedicated() { dispose(); }

DmHost& DmDedicated::host() { return *host_; }
const DmHost& DmDedicated::host() const { return *host_; }
DmServer& DmDedicated::server() { return *server_; }
const DmServer& DmDedicated::server() const { return *server_; }

int DmDedicated::port() const {
    return transport_ != nullptr ? transport_->local_port() : 0;
}

std::optional<double> DmDedicated::intermission() const {
    if (!intermission_until_) {
        return std::nullopt;
    }
    return std::max(0.0, *intermission_until_ - uptime_);
}

// ---- the frame -----------------------------------------------------------

void DmDedicated::update(double dt) {
    if (stopped_) {
        return;
    }

    dt = std::clamp(dt, 0.0, 0.25);
    uptime_ += dt;
    if (demo_) {
        demo_->clock = uptime_;
    }

    host_->update(dt);
    if (demo_ && demo_->keyframe_due()) {
        demo_->keyframe(keyframe());
    }

    tick_accum_ = std::min(tick_accum_ + dt, 0.25);
    while (tick_accum_ >= campaign::GameSession::dt) {
        tick_accum_ -= campaign::GameSession::dt;
        session_->tick_server();
    }

    if (intermission_until_ && uptime_ >= *intermission_until_) {
        intermission_until_.reset();
        next();
    }
}

void DmDedicated::next() {
    if (config_.rotation.size() == 1 &&
        server_->settings().map == config_.rotation[0].map) {
        write("new round");
        server_->restart();
        begin_demo();
        return;
    }

    const int next_index =
        static_cast<int>((index_ + 1) % config_.rotation.size());
    std::string error;
    if (!load(next_index, &error)) {
        write("rotation: " + error + "; staying on " +
              map_tag(server_->settings().map));
        server_->restart();
        begin_demo();
    }
}

// ---- the round's demo ----------------------------------------------------

void DmDedicated::begin_demo() {
    end_demo();
    round_over_.reset();
    // Every round plays out its own way (C#'s Random.Shared.Next: not
    // negative).
    if (bots_ != nullptr) {
        bots_->reseed(static_cast<int>(std::random_device{}() & 0x7fffffffu));
    }
    if (!config_.record_demos) {
        return;
    }

    const std::string name =
        "round-" + utc_stamp() + "-" + three_digits(rounds_ + 1) + "-" +
        map_tag(server_->settings().map) + demos::CampaignDemo::extension;
    const std::string path =
        (std::filesystem::path(config_.resolve(config_.demo_folder)) / name)
            .string();
    demo_data_ = std::make_unique<retroeng::NetDemoData>(
        net::NetDemo::create(&data_, net::NetDemoRole::Dedicated, 0, "",
                               server_->settings()));
    if (bots_ != nullptr) {
        demo_data_->set_field(net::NetDemo::key_bot_seed,
                              std::to_string(bots_->seed()));
    }

    demo_ = std::make_unique<net::NetDemoRecorder>(*demo_data_, path);
    demo_->clock = uptime_;
    demo_->keyframe(keyframe());
    write("recording the round to " + path);
}

void DmDedicated::end_demo() {
    if (!demo_) {
        return;
    }

    std::unique_ptr<net::NetDemoRecorder> d = std::move(demo_);
    demo_.reset();
    try {
        write("demo written: " + d->save() + " (" + num0(d->seconds()) + " s)");
    } catch (const std::exception& e) {
        write("the round's demo was not written: " + std::string(e.what()));
    }
}

std::vector<std::uint8_t> DmDedicated::keyframe() {
    std::optional<LevelUpdate> overlay;
    if (host_->level != nullptr) {
        overlay = host_->level->overlay();
    }

    return net::NetDemo::keyframe(
        0, server_->settings(), server_->players(), server_->pickups(),
        server_->time_left(), server_->match_running(), server_->vehicles(),
        [this](const DmPlayer& p) {
            net::NetDemoPlayerPose pose;
            pose.feet = p.position;
            pose.yaw = p.yaw;
            pose.pitch = p.pitch;
            pose.flags = server_->server_flags(
                p.id, DmProtocol::weapon_bits(p.weapon));  // as DmHost (C# drops it)
            const DmVehicle* v = server_->vehicle_of(p.id);
            pose.car_yaw = v != nullptr ? v->yaw : p.yaw;
            return pose;
        },
        overlay ? &*overlay : nullptr, round_over_, nullptr, nullptr);
}

// ---- maps ----------------------------------------------------------------

bool DmDedicated::change_map(int map, std::string* error) {
    const std::vector<RotationEntry>& rotation = config_.rotation;
    int at = -1;
    for (std::size_t i = 0; i < rotation.size(); ++i) {
        if (rotation[i].map == map) {
            at = static_cast<int>(i);
            break;
        }
    }

    if (at >= 0) {
        return load(at, error);
    }

    return load(index_, error, map);
}

bool DmDedicated::load(int index, std::string* error,
                       std::optional<int> map_override) {
    if (error != nullptr) {
        error->clear();
    }

    const DmRunOptions opts = config_.options_for(index);
    const int map = map_override.value_or(opts.host_map.value_or(605));
    const formats::NetLevel level =
        formats::NetLevelList::for_map(level_list(data_), map);
    const std::optional<DmArena> arena = DmArena::load(data_, map);
    if (!arena) {
        if (error != nullptr) {
            *error = level.map_name() + " is not in the data";
        }
        return false;
    }

    if (!session_->start_deathmatch(map)) {
        if (error != nullptr) {
            *error = level.map_name() + " does not load";
        }
        // The failed start dropped the old map's behaviour: the old level
        // server would read freed memory.
        if (host_) {
            host_->level = nullptr;
        }
        session_->deathmatch_hooks.level_blast = nullptr;
        level_server_.reset();
        return false;
    }

    DmSettings settings = config_.settings_for(index, level);
    settings.map = map;
    settings.arena = level.name;

    std::unique_ptr<DmServer> new_server =
        std::make_unique<DmServer>(settings);
    const std::map<int, campaign::SessionLoop> start_loops = session_->loops();
    std::unique_ptr<DmLevelServer> new_level =
        std::make_unique<DmLevelServer>(
            *session_->behaviour(),
            [this, start_loops](const behaviour::BehaviourSnapshot& snap) {
                session_->reset_level(snap, start_loops);
            });
    session_->deathmatch_hooks.drop = [this](int sprite, const Vec3& at) {
        if (host_) {
            host_->server().drop(sprite, at);
        }
    };
    own_level_blasts(*session_, *new_level, *new_server);

    DmArena placed = *arena;
    for (DmSpawn& sp : placed.spawns) {
        sp.feet = PlayerStart::clear(session_->world(),
                                     session_->player().body(), sp.feet);
    }
    const auto floor = [this](const Vec3& marker) {
        retroeng::physics::Hit hit;
        if (session_->world().raycast(marker + Vec3{0.0f, 40.0f, 0.0f},
                                      Vec3{0.0f, -1.0f, 0.0f}, 4000.0f, hit)) {
            return hit.point;
        }
        return marker;
    };
    for (Vec3& spot : placed.jeep_spots) {
        spot = floor(spot);
    }
    for (Vec3& spot : placed.hk_spots) {
        spot = floor(spot);
    }
    new_server->set_arena(placed);

    if (!host_) {
        host_ = std::make_unique<DmHost>(*endpoint_, *new_server, std::nullopt,
                                         DmClass::Human);
        host_->level = new_level.get();
        host_->policy =
            DmHostPolicy{config_.password_key, config_.idle_kick_seconds};
        host_->log = [this](const std::string& text) { write(text); };
        host_->joined = [this](int id) { on_joined(id); };
        host_->tap = [this](const std::vector<std::uint8_t>& bytes) {
            if (demo_) {
                demo_->message(bytes.data(), bytes.size());
            }
        };
        host_->chat_received = [this](int from, const std::string& text) {
            write(name_of(from) + ": " + text);
        };
    } else {
        host_->change_arena(*new_server, new_level.get());
        rotations_++;
    }

    // The host wired its own match_over (C#'s handler added before the host's
    // runs first; the order of the round's bookkeeping and the message does
    // not matter); the round's follows it.
    if (auto previous = new_server->match_over) {
        new_server->match_over = [this, previous](const std::string& reason) {
            previous(reason);
            on_match_over(reason);
        };
    } else {
        new_server->match_over = [this](const std::string& reason) {
            on_match_over(reason);
        };
    }

    server_ = std::move(new_server);
    level_server_ = std::move(new_level);

    // The arena's parked vehicles stop bodies and shots (the session's world is
    // the same across maps, so once; it asks the server of the day).
    if (!parked_) {
        parked_ = std::make_unique<ParkedVehicleColliders>(
            [this]() {
                std::vector<DmVehicle> list;
                for (const auto& entry : host_->server().vehicles()) {
                    list.push_back(entry.second);
                }
                return list;
            },
            *models_);
        session_->world().add(*parked_);
    }

    host_->report_level_ready();
    if (settings.bots > 0) {
        std::vector<DmVehicle> parked;
        for (const auto& entry : host_->server().vehicles()) {
            parked.push_back(entry.second);
        }
        bots_ = DmBots::start(
            *host_, session_->world(), session_->weapons().table(),
            std::nullopt,
            DmNav::soldier_mesh(*session_,
                                session_->map_robots().nav_cache_folder()),
            DmNav::rides(*session_, parked,
                         session_->map_robots().nav_cache_folder()));
    }

    index_ = index;
    intermission_until_.reset();
    arena_ = level.name;
    begin_demo();
    write("map " + map_tag(map) + " '" + level.name + "': goal " +
          goal_word(settings.goal) + " " + std::to_string(settings.goal_limit) +
          ", time " + std::to_string(settings.time_limit_minutes) + " min, " +
          std::to_string(server_->spawns().size()) + " spawns, " +
          std::to_string(server_->pickups().size()) + " items, " +
          std::to_string(server_->vehicles().size()) + " vehicles, " +
          std::to_string(settings.bots) + " bot(s) at skill " +
          std::to_string(settings.bot_skill) + ", " +
          std::to_string(server_->humans()) + " player(s) carried over");
    return true;
}

void DmDedicated::on_match_over(const std::string& reason) {
    rounds_++;
    const std::vector<const DmPlayer*> board =
        DmServer::rank(server_->players(), server_->settings().goal);
    std::string line = "round over: " + reason + "; ";
    const std::size_t shown = std::min<std::size_t>(board.size(), 8);
    for (std::size_t i = 0; i < shown; ++i) {
        if (i != 0) {
            line += ", ";
        }
        const DmPlayer& p = *board[i];
        line += p.name + " " + std::to_string(p.frags) + "/" +
                std::to_string(p.deaths) + "/" + std::to_string(p.points);
    }
    write(line);
    intermission_until_ = uptime_ + config_.intermission_seconds;
    round_over_ = reason;
}

void DmDedicated::on_joined(int id) {
    joins_++;
    if (!config_.motd.empty()) {
        host_->server_chat_to(id, config_.motd);
    }
}

// ---- the door ------------------------------------------------------------

std::optional<std::string> DmDedicated::screen(
    const retroeng::net::IpEndpoint& from) {
    if (const std::optional<BanEntry> ban = bans_.find(from.address)) {
        write("refused " + from.address.text() + ": banned" +
              (ban->reason.empty() ? "" : " (" + ban->reason + ")"));
        return ban->reason.empty()
                   ? std::string("You are banned from this server.")
                   : "You are banned from this server: " + ban->reason;
    }

    if (config_.max_per_address > 0 &&
        connections_from(from.address) >= config_.max_per_address) {
        write("refused " + from.address.text() + ": " +
              std::to_string(config_.max_per_address) +
              " connection(s) from it already");
        return "Too many connections from your address (at most " +
               std::to_string(config_.max_per_address) + ").";
    }

    return std::nullopt;
}

int DmDedicated::connections_from(const IpAddress& address) {
    int count = 0;
    if (transport_ == nullptr) {
        return count;
    }
    for (int peer = 1; peer <= DmProtocol::max_peers + 8; ++peer) {
        retroeng::net::IpEndpoint ep;
        if (transport_->remote_endpoint(peer, ep) && ep.address == address) {
            count++;
        }
    }
    return count;
}

// ---- the console ---------------------------------------------------------

const std::vector<std::string>& DmDedicated::commands() {
    static const std::vector<std::string> list{
        "status",  "players", "kick <id> [reason]", "ban <id|address> [reason]",
        "unban <address>", "bans", "map <MAP.NNN>", "next", "say <text>",
        "quit", "help"};
    return list;
}

std::string DmDedicated::execute(const std::string& line) {
    const std::string text = trimmed(line);
    if (text.empty()) {
        return "";
    }

    const std::size_t sp = text.find(' ');
    const std::string command =
        upper(sp == std::string::npos ? text : text.substr(0, sp));
    const std::string rest =
        sp == std::string::npos ? std::string() : trimmed(text.substr(sp + 1));

    if (command == "HELP") {
        return "commands: " + join(commands(), ", ");
    }
    if (command == "STATUS") {
        return status();
    }
    if (command == "PLAYERS") {
        return players();
    }
    if (command == "SAY") {
        if (rest.empty()) {
            return "say <text>";
        }
        host_->server_chat(rest);
        return "";
    }
    if (command == "KICK") {
        std::optional<int> who;
        std::string reason;
        const std::size_t end = rest.find(' ');
        if (end == std::string::npos) {
            int id = 0;
            if (!rest.empty() && try_int(rest, id)) {
                who = id;
            }
        } else {
            int id = 0;
            if (try_int(rest.substr(0, end), id)) {
                who = id;
                reason = trimmed(rest.substr(end + 1));
            }
        }
        if (!who) {
            return "kick <id> [reason]  (the id from 'players')";
        }

        std::string name;
        if (const auto found = server_->players().find(*who);
            found != server_->players().end()) {
            name = found->second.name;
        }
        return host_->kick_player(
                   *who, reason.empty() ? "Kicked by the server."
                                        : "Kicked: " + reason)
                   ? "kicked " + name + " (" + std::to_string(*who) + ")"
                   : "no human player " + std::to_string(*who);
    }
    if (command == "BAN") {
        std::optional<int> who;
        std::string reason;
        const std::size_t end = rest.find(' ');
        if (end != std::string::npos) {
            int id = 0;
            if (try_int(rest.substr(0, end), id)) {
                who = id;
                reason = trimmed(rest.substr(end + 1));
            }
        } else {
            int id = 0;
            if (!rest.empty() && try_int(rest, id)) {
                who = id;
            }
        }

        if (who) {
            const std::optional<retroeng::net::IpEndpoint> ep =
                host_->address_of(*who);
            if (!ep) {
                return "no human player " + std::to_string(*who) +
                       " with an address";
            }

            const auto found = server_->players().find(*who);
            const std::string name =
                found != server_->players().end() ? found->second.name
                                                  : std::string();
            bans_.add(ep->address, name, reason);
            host_->kick_player(*who, reason.empty()
                                         ? "Banned from this server."
                                         : "Banned: " + reason);
            kick_address(ep->address, reason);
            return "banned " + name + " (" + ep->address.text() + ")";
        }

        const std::size_t split = rest.find(' ');
        const std::string word =
            split == std::string::npos ? rest : rest.substr(0, split);
        IpAddress address;
        if (!IpAddress::try_parse(word, address)) {
            return "ban <id|address> [reason]";
        }

        const std::string why =
            split == std::string::npos ? std::string()
                                       : trimmed(rest.substr(split + 1));
        bans_.add(address, "", why);
        kick_address(address, why);
        return "banned " + address.text();
    }
    if (command == "UNBAN") {
        IpAddress address;
        if (!IpAddress::try_parse(rest, address)) {
            return "unban <address>";
        }
        return bans_.remove(address) ? "unbanned " + address.text()
                                     : address.text() + " was not banned";
    }
    if (command == "BANS") {
        if (bans_.entries().empty()) {
            return "no bans";
        }
        std::string text_out;
        for (std::size_t i = 0; i < bans_.entries().size(); ++i) {
            const BanEntry& b = bans_.entries()[i];
            if (i != 0) {
                text_out += "\n";
            }
            text_out += b.address + "  " + b.name + "  " + b.reason + "  " +
                        b.when;
        }
        return text_out;
    }
    if (command == "MAP") {
        const std::optional<int> map =
            formats::NetLevelList::parse_map_name(rest);
        if (!map) {
            return "map <MAP.NNN>";
        }
        std::string error;
        return change_map(*map, &error) ? "now on " + map_tag(*map)
                                        : (error.empty() ? "failed" : error);
    }
    if (command == "NEXT") {
        next();
        return "now on " + map_tag(server_->settings().map);
    }
    if (command == "QUIT" || command == "STOP" || command == "EXIT") {
        stop("The server is shutting down.");
        return "stopping";
    }
    return "unknown command '" + lower(command) + "' (help lists them)";
}

void DmDedicated::kick_address(const IpAddress& address,
                               const std::string& reason) {
    std::vector<int> victims;
    for (const auto& entry : server_->players()) {
        if (!entry.second.bot) {
            victims.push_back(entry.first);
        }
    }
    for (const int id : victims) {
        const std::optional<retroeng::net::IpEndpoint> ep =
            host_->address_of(id);
        if (ep && ep->address == address) {
            host_->kick_player(id, reason.empty() ? "Banned from this server."
                                                  : "Banned: " + reason);
        }
    }
}

// ---- status --------------------------------------------------------------

std::string DmDedicated::status() const {
    const DmSettings& s = server_->settings();
    std::string time;
    if (s.round_seconds() > 0.0) {
        const int left = static_cast<int>(server_->time_left());
        char text[48];
        std::snprintf(text, sizeof text, "%d:%02d left", left / 60,
                      left % 60);
        time = text;
    } else {
        time = "no time limit";
    }

    std::string state = time;
    if (const std::optional<double> wait = intermission()) {
        state = "round over, next map in " + num0(*wait) + " s";
    }

    const int total = static_cast<int>(uptime_);
    char up[32];
    std::snprintf(up, sizeof up, "%02d:%02d:%02d", total / 3600 % 24,
                  total / 60 % 60, total % 60);

    return "'" + config_.name + "' port " + std::to_string(port()) + ", " +
           map_tag(s.map) + " '" + arena_ + "' (" +
           std::to_string(index_ + 1) + "/" +
           std::to_string(config_.rotation.size()) + "), " + state + ", " +
           std::to_string(server_->humans()) + "/" +
           std::to_string(s.max_players) + " players + " +
           std::to_string(server_->bot_count()) + " bots, up " + up + ", " +
           std::to_string(rounds_) + " round(s), " + std::to_string(joins_) +
           " join(s)";
}

std::string DmDedicated::players() const {
    const std::vector<const DmPlayer*> board =
        DmServer::rank(server_->players(), server_->settings().goal);
    if (board.empty()) {
        return "no players";
    }

    std::ostringstream out;
    for (const DmPlayer* p : board) {
        std::string where = "local";
        if (p->bot) {
            where = "bot";
        } else if (const auto ep = host_->address_of(p->id)) {
            where = ep->address.text();
        }

        out << std::setw(4) << p->id << "  " << std::left << std::setw(16)
            << p->name << std::right << std::setw(4) << p->frags << " kills "
            << std::setw(4) << p->deaths << " deaths " << std::setw(6)
            << p->points << " points  " << where;
        if (!p->bot) {
            out << "  idle " << num0(host_->idle_of(p->id)) << " s";
        }
        out << "\n";
    }
    std::string text = out.str();
    while (!text.empty() && text.back() == '\n') {
        text.pop_back();
    }
    return text;
}

// ---- stop / dispose ------------------------------------------------------

void DmDedicated::stop(const std::string& reason) {
    if (stopped_) {
        return;
    }

    write("stopping: " + reason);
    std::vector<int> humans;
    for (const auto& entry : server_->players()) {
        if (!entry.second.bot) {
            humans.push_back(entry.first);
        }
    }
    for (const int id : humans) {
        host_->kick_player(id, reason);
    }

    host_->update(0.0);
    end_demo();
    stopped_ = true;
}

void DmDedicated::dispose() {
    // Twice is once (SERVER STATUS's QUIT and its owner may both close it).
    if (disposed_) {
        return;
    }

    disposed_ = true;
    if (host_) {
        if (!stopped_) {
            stop("The server closed.");
        }
        host_->dispose();
    } else if (endpoint_) {
        endpoint_->dispose();
    }

    session_->end_deathmatch();
}

std::string DmDedicated::name_of(int id) {
    if (id == 0) {
        return "SERVER";
    }
    if (const auto found = server_->players().find(id);
        found != server_->players().end()) {
        return found->second.name;
    }
    return "PLAYER " + std::to_string(id);
}

void DmDedicated::write(const std::string& line) {
    log_.push_back(line);
    if (static_cast<int>(log_.size()) > log_lines) {
        log_.erase(log_.begin(),
                   log_.begin() +
                       (static_cast<int>(log_.size()) - log_lines));
    }

    Log::info("Server", line);
    if (logged) {
        logged(line);
    }
}

}  // namespace skynet::net
