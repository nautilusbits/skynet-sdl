// Port of SkyNet.Game/Net/ServerConfig.cs.

#include "net/server_config.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <utility>

namespace skynet::net {

namespace fs = std::filesystem;
namespace json = retroeng;

namespace {

std::string lower_trimmed(std::string_view text) {
    std::size_t first = 0;
    std::size_t last = text.size();
    while (first < last && std::isspace(static_cast<unsigned char>(text[first]))) {
        ++first;
    }
    while (last > first &&
           std::isspace(static_cast<unsigned char>(text[last - 1]))) {
        --last;
    }

    std::string out(text.substr(first, last - first));
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}

std::string trimmed(std::string_view text) {
    std::size_t first = 0;
    std::size_t last = text.size();
    while (first < last && std::isspace(static_cast<unsigned char>(text[first]))) {
        ++first;
    }
    while (last > first &&
           std::isspace(static_cast<unsigned char>(text[last - 1]))) {
        --last;
    }
    return std::string(text.substr(first, last - first));
}

int hex_digit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

std::optional<std::array<std::uint8_t, 32>> from_hex(std::string_view text) {
    if (text.size() != 64) {
        return std::nullopt;
    }

    std::array<std::uint8_t, 32> bytes{};
    for (std::size_t i = 0; i < 32; ++i) {
        const int hi = hex_digit(text[i * 2]);
        const int lo = hex_digit(text[i * 2 + 1]);
        if (hi < 0 || lo < 0) {
            return std::nullopt;
        }
        bytes[i] = static_cast<std::uint8_t>(hi * 16 + lo);
    }
    return bytes;
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw ServerConfigIoError("no such file");
    }

    std::ostringstream out;
    out << in.rdbuf();
    if (!in.good() && !in.eof()) {
        throw ServerConfigIoError("could not be read");
    }
    return out.str();
}

}  // namespace

const std::array<const char*, 26>& ServerConfig::keys() {
    static const std::array<const char*, 26> names{
        "name",       "port",       "bind",
        "max_players", "max_per_address", "password",
        "password_sha256", "cheats", "classes",
        "public",     "master",     "discovery",
        "motd",       "log_file",   "ban_file",
        "record_demos", "demo_dir", "idle_kick_seconds",
        "timeout_seconds", "intermission_seconds", "bots",
        "bot_skill",  "goal",       "goal_limit",
        "time",       "rotation"};
    return names;
}

const std::array<const char*, 9>& ServerConfig::entry_keys() {
    static const std::array<const char*, 9> names{
        "map", "goal", "goal_limit", "time", "bots", "bot_skill",
        "max_players", "replenish", "items"};
    return names;
}

ServerConfig ServerConfig::load(const std::string& path) {
    const std::string bytes = read_file(path);
    ServerConfig config = parse(
        formats::ByteSpan{reinterpret_cast<const std::uint8_t*>(bytes.data()),
                          bytes.size()});
    std::error_code error;
    const fs::path absolute = fs::absolute(path, error);
    const std::string folder =
        error ? fs::current_path().string()
              : (absolute.parent_path().empty()
                     ? fs::current_path().string()
                     : absolute.parent_path().string());
    config.base_folder = folder;
    return config;
}

std::string ServerConfig::describe(const std::string& path,
                                   const std::exception& e) {
    return path + ": " + e.what();
}

ServerConfig ServerConfig::parse(formats::ByteSpan json_bytes) {
    const std::string_view text(
        reinterpret_cast<const char*>(json_bytes.data), json_bytes.size);
    const json::JsonItem root =
        json::JsonItem::parse(text, true).as_object();
    unknown(root, keys());

    ServerConfig c;
    if (const json::JsonItem* name = root.opt("name")) {
        c.name = text_of(*name, DmProtocol::max_server_name_length);
    }
    if (const json::JsonItem* port = root.opt("port")) {
        c.port = port->as_int(0, 65535);
    }
    if (const json::JsonItem* bind = root.opt("bind")) {
        const std::string address = trimmed(bind->as_string());
        if (address.empty()) {
            c.bind = std::nullopt;
        } else {
            IpAddress parsed;
            if (!IpAddress::try_parse(address, parsed)) {
                throw bind->error("expected an IP address, found \"" + address +
                                  "\"");
            }
            c.bind = parsed;
        }
    }
    if (const json::JsonItem* mp = root.opt("max_players")) {
        c.max_players = mp->as_int(1, DmProtocol::max_peers);
    }
    if (const json::JsonItem* mpa = root.opt("max_per_address")) {
        c.max_per_address = mpa->as_int(0, DmProtocol::max_peers);
    }

    if (root.opt("password") != nullptr &&
        root.opt("password_sha256") != nullptr) {
        throw root.opt("password")->error(
            "give \"password\" or \"password_sha256\", not both");
    }

    if (const json::JsonItem* password = root.opt("password")) {
        const std::string plain = password->as_string();
        if (!plain.empty()) {
            c.password_key = DmProtocol::password_key(plain);
        }
    }

    if (const json::JsonItem* hash = root.opt("password_sha256")) {
        const std::string hex = trimmed(hash->as_string());
        const auto key = from_hex(hex);
        if (!key) {
            throw hash->error(
                "expected 64 hex digits (SkyNet --password-hash TEXT prints "
                "them)");
        }
        c.password_key = *key;
    }

    if (const json::JsonItem* cheats = root.opt("cheats")) {
        c.cheats = cheats->as_bool();
    }
    if (const json::JsonItem* classes = root.opt("classes")) {
        c.classes = rules_of(*classes);
    }
    if (const json::JsonItem* is_public = root.opt("public")) {
        c.public_game = is_public->as_bool();
    }
    if (const json::JsonItem* master = root.opt("master")) {
        c.master = trimmed(master->as_string());
    }
    if (const json::JsonItem* discovery = root.opt("discovery")) {
        c.discovery = discovery->as_bool();
    }
    if (const json::JsonItem* motd = root.opt("motd")) {
        c.motd = text_of(*motd, DmProtocol::max_chat_length);
    }
    if (const json::JsonItem* log_file = root.opt("log_file")) {
        c.log_file = trimmed(log_file->as_string());
    }
    if (const json::JsonItem* ban_file = root.opt("ban_file")) {
        c.ban_file = trimmed(ban_file->as_string());
    }
    if (const json::JsonItem* record = root.opt("record_demos")) {
        c.record_demos = record->as_bool();
    }
    if (const json::JsonItem* dir = root.opt("demo_dir")) {
        const std::string folder = trimmed(dir->as_string());
        if (folder.empty()) {
            throw dir->error("expected a folder");
        }
        c.demo_folder = folder;
    }
    if (const json::JsonItem* idle = root.opt("idle_kick_seconds")) {
        c.idle_kick_seconds = seconds(*idle, 0.0, 86400.0);
    }
    if (const json::JsonItem* timeout = root.opt("timeout_seconds")) {
        c.timeout_seconds = seconds(*timeout, 2.0, 120.0);
    }
    if (const json::JsonItem* intermission = root.opt("intermission_seconds")) {
        c.intermission_seconds = seconds(*intermission, 0.0, 600.0);
    }
    if (const json::JsonItem* bots = root.opt("bots")) {
        c.bots = bots->as_int(0, 12);
    }
    if (const json::JsonItem* skill = root.opt("bot_skill")) {
        c.bot_skill = skill->as_int(0, 2);
    }
    if (const json::JsonItem* goal = root.opt("goal")) {
        c.goal = goal_of(*goal);
    }
    if (const json::JsonItem* limit = root.opt("goal_limit")) {
        c.goal_limit = limit->as_int(0, 99999);
    }
    if (const json::JsonItem* time = root.opt("time")) {
        c.time_limit_minutes = time->as_int(0, 180);
    }
    if (const json::JsonItem* rotation = root.opt("rotation")) {
        const json::JsonItem& list = rotation->as_array();
        std::vector<RotationEntry> entries;
        for (const json::JsonPtr& item : list.items()) {
            entries.push_back(entry_of(*item));
        }
        if (entries.empty()) {
            throw rotation->error("the rotation needs at least one map");
        }
        c.rotation = std::move(entries);
    }

    return c;
}

RotationEntry ServerConfig::entry_of(const json::JsonItem& e) {
    if (e.kind() == json::JsonKind::String) {
        RotationEntry entry;
        entry.map = map_of(e);
        return entry;
    }

    e.as_object();
    unknown(e, entry_keys());
    RotationEntry entry;
    entry.map = map_of(e.member("map"));
    if (const json::JsonItem* goal = e.opt("goal")) {
        entry.goal = goal_of(*goal);
    }
    if (const json::JsonItem* limit = e.opt("goal_limit")) {
        entry.goal_limit = limit->as_int(0, 99999);
    }
    if (const json::JsonItem* time = e.opt("time")) {
        entry.time_limit_minutes = time->as_int(0, 180);
    }
    if (const json::JsonItem* bots = e.opt("bots")) {
        entry.bots = bots->as_int(0, 12);
    }
    if (const json::JsonItem* skill = e.opt("bot_skill")) {
        entry.bot_skill = skill->as_int(0, 2);
    }
    if (const json::JsonItem* max_players = e.opt("max_players")) {
        entry.max_players = max_players->as_int(1, DmProtocol::max_peers);
    }
    if (const json::JsonItem* replenish = e.opt("replenish")) {
        entry.replenish = replenish->as_bool();
    }
    if (const json::JsonItem* items = e.opt("items")) {
        entry.items = items_of(*items);
    }
    return entry;
}

std::map<std::string, int> ServerConfig::items_of(const json::JsonItem& it) {
    std::map<std::string, int> items;
    const auto& keys = formats::NetLevelList::item_keys();
    for (const json::JsonMember& member : it.as_object().members()) {
        if (std::find(keys.begin(), keys.end(), member.first) == keys.end()) {
            std::string known;
            for (const char* key : keys) {
                if (!known.empty()) {
                    known += ", ";
                }
                known += key;
            }
            throw member.second->error("unknown item \"" + member.first +
                                       "\" (one of " + known + ")");
        }
        items[member.first] = member.second->as_int(0, 999);
    }
    return items;
}

int ServerConfig::map_of(const json::JsonItem& e) {
    std::optional<int> map;
    if (e.kind() == json::JsonKind::Number) {
        map = formats::NetLevelList::parse_map_name(
            std::to_string(e.as_int()));
        if (!map) {
            throw e.error("expected a map like \"MAP.605\"");
        }
    } else {
        const std::string text = e.as_string();
        map = formats::NetLevelList::parse_map_name(text);
        if (!map) {
            throw e.error("expected a map like \"MAP.605\", found \"" + text +
                          "\"");
        }
    }
    return *map;
}

DmGoal ServerConfig::goal_of(const json::JsonItem& e) {
    const std::string word = lower_trimmed(e.as_string());
    if (word == "points" || word == "kills" || word == "lives" ||
        word == "time") {
        return DmSettings::parse_goal(word);
    }
    throw e.error("expected points, kills, lives or time, found \"" + word +
                  "\"");
}

DmClassRules ServerConfig::rules_of(const json::JsonItem& e) {
    const std::string word = e.as_string();
    if (const auto rules = DmProtocol::parse_rules(word)) {
        return *rules;
    }
    throw e.error("expected dos or balanced, found \"" + trimmed(word) + "\"");
}

double ServerConfig::seconds(const json::JsonItem& e, double min, double max) {
    const double value = e.as_double();
    if (std::isfinite(value) && value >= min && value <= max) {
        return value;
    }

    std::ostringstream message;
    message << "expected seconds " << min << "-" << max << ", found " << value;
    throw e.error(message.str());
}

std::string ServerConfig::text_of(const json::JsonItem& e, int max) {
    return DmProtocol::clean_text(e.as_string(), max);
}

void ServerConfig::unknown(const json::JsonItem& object,
                           const std::array<const char*, 26>& known) {
    for (const json::JsonMember& member : object.members()) {
        if (std::find(known.begin(), known.end(), member.first) ==
            known.end()) {
            throw member.second->error("unknown key \"" + member.first + "\"");
        }
    }
}

void ServerConfig::unknown(const json::JsonItem& object,
                           const std::array<const char*, 9>& known) {
    for (const json::JsonMember& member : object.members()) {
        if (std::find(known.begin(), known.end(), member.first) ==
            known.end()) {
            throw member.second->error("unknown key \"" + member.first + "\"");
        }
    }
}

std::string ServerConfig::resolve(std::string_view path) const {
    const fs::path p{std::string(path)};
    if (p.is_absolute()) {
        return p.string();
    }
    return fs::absolute(fs::path(base_folder) / p).string();
}

DmRunOptions ServerConfig::options_for(int index) const {
    const int n = static_cast<int>(rotation.size());
    const RotationEntry& e = rotation[static_cast<std::size_t>(
        ((index % n) + n) % n)];

    DmRunOptions options;
    options.host_map = e.map;
    options.port = port;
    options.name = name;
    options.bind = bind;
    options.discovery = discovery;
    options.bots = e.bots.value_or(bots);
    options.bot_skill = e.bot_skill.value_or(bot_skill);
    options.time_limit_minutes =
        e.time_limit_minutes.value_or(time_limit_minutes);
    options.goal = e.goal ? e.goal : goal;
    options.goal_limit = e.goal_limit ? e.goal_limit : goal_limit;
    options.cheats = cheats;
    options.classes = classes;
    options.max_players = e.max_players ? e.max_players : std::optional<int>(max_players);
    options.replenish = e.replenish;
    options.items = e.items;
    return options;
}

DmSettings ServerConfig::settings_for(
    int index, const formats::NetLevel& level) const {
    DmRunOptions options = options_for(index);
    formats::NetLevel arena = level;
    if (options.items) {
        // The entry's counts over the arena's own: a category it leaves out
        // keeps NETLEVEL's.
        for (const auto& [key, count] : *options.items) {
            arena.items[key] = count;
        }
        options.items = std::nullopt;
    }

    DmSettings settings = options.settings_for(arena);
    settings.server_name = name;
    return settings;
}

ServerConfig ServerConfig::from_options(const DmRunOptions& o,
                                        std::string base_folder) {
    ServerConfig c;
    c.name = DmProtocol::clean_text(o.name + "'s server",
                                    DmProtocol::max_server_name_length);
    c.port = o.port;
    c.bind = o.bind;
    c.discovery = o.discovery;
    c.cheats = o.cheats;
    c.classes = o.classes;
    const int asked = o.max_players.value_or(0);
    c.max_players = std::clamp(asked > 0 ? asked : 8, 1, DmProtocol::max_peers);
    c.bots = o.bots;
    c.bot_skill = o.bot_skill;
    c.goal = o.goal;
    c.goal_limit = o.goal_limit;
    c.time_limit_minutes = o.time_limit_minutes;
    if (o.password && !o.password->empty()) {
        c.password_key = DmProtocol::password_key(*o.password);
    }
    c.public_game = o.public_game;
    c.master = o.master.value_or("");

    RotationEntry entry;
    entry.map = o.host_map.value_or(605);
    entry.replenish = o.replenish;
    entry.items = o.items;
    c.rotation = {entry};
    c.log_file.clear();
    c.ban_file.clear();
    c.idle_kick_seconds = 0.0;
    c.base_folder = std::move(base_folder);
    return c;
}

}  // namespace skynet::net
