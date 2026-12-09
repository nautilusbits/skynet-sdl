#include "master/master_settings.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "retroeng/net/master/master_protocol.h"

namespace skynet::master {

namespace {

namespace fs = std::filesystem;
namespace protocol = retroeng::net::master::protocol;
using retroeng::JsonItem;
using retroeng::JsonMember;
using retroeng::JsonPtr;

std::string trimmed(std::string_view text) {
    std::size_t first = 0;
    std::size_t last = text.size();
    while (first < last &&
           std::isspace(static_cast<unsigned char>(text[first]))) {
        ++first;
    }
    while (last > first &&
           std::isspace(static_cast<unsigned char>(text[last - 1]))) {
        --last;
    }
    return std::string(text.substr(first, last - first));
}

/// "4", "0.5": what C#'s invariant number formatting writes for the ranges.
std::string number_text(double value) {
    std::ostringstream out;
    out << value;
    return out.str();
}

std::string read_text(const std::string& path) {
    std::ifstream in(fs::u8path(path), std::ios::binary);
    if (!in) {
        throw MasterFileError("no such file");
    }

    std::ostringstream out;
    out << in.rdbuf();
    if (!in.good() && !in.eof()) {
        throw MasterFileError("could not be read");
    }
    return out.str();
}

}  // namespace

const std::array<const char*, MasterSettings::key_count>&
MasterSettings::keys() {
    static const std::array<const char*, key_count> names{
        "bind",           "port",           "max_servers",
        "max_servers_per_address",          "heartbeat_seconds",
        "missed_beats",   "challenge_seconds", "query_rate",
        "query_burst",    "heartbeat_rate", "heartbeat_burst",
        "introduce_rate", "introduce_burst", "games",
        "log_file"};
    return names;
}

MasterFile MasterSettings::load(const std::string& path) {
    MasterFile file = parse(read_text(path));
    if (file.log_file.empty() || fs::u8path(file.log_file).is_absolute()) {
        return file;
    }

    // A relative log path is beside the config, wherever the master starts.
    std::error_code ec;
    const fs::path config = fs::absolute(fs::u8path(path), ec);
    const fs::path folder = ec ? fs::current_path() : config.parent_path();
    file.log_file =
        (folder / fs::u8path(file.log_file)).lexically_normal().u8string();
    return file;
}

MasterFile MasterSettings::parse(std::string_view json) {
    const JsonItem root = JsonItem::parse(json, true).as_object();
    for (const JsonMember& member : root.members()) {
        const auto& known = keys();
        if (std::find_if(known.begin(), known.end(), [&](const char* k) {
                return member.first == k;
            }) == known.end()) {
            throw member.second->error("unknown key \"" + member.first + "\"");
        }
    }

    MasterFile file;
    retroeng::net::master::MasterConfig& c = file.config;
    if (const JsonItem* bind = root.opt("bind")) {
        c.bind = bind_of(*bind);
    }
    if (const JsonItem* games = root.opt("games")) {
        c.games = games_of(*games);
    }
    if (const JsonItem* port = root.opt("port")) {
        c.port = port->as_int(0, 65535);
    }
    if (const JsonItem* most = root.opt("max_servers")) {
        c.max_servers = most->as_int(1, 1000000);
    }
    if (const JsonItem* most = root.opt("max_servers_per_address")) {
        c.max_servers_per_address = most->as_int(1, 10000);
    }
    if (const JsonItem* beats = root.opt("missed_beats")) {
        c.missed_beats = beats->as_int(1, 100);
    }

    c.heartbeat_seconds =
        number(root, "heartbeat_seconds", 10, 3600).value_or(c.heartbeat_seconds);
    c.challenge_seconds =
        number(root, "challenge_seconds", 2, 600).value_or(c.challenge_seconds);
    c.query_rate = number(root, "query_rate", 0.01, 10000).value_or(c.query_rate);
    c.query_burst = number(root, "query_burst", 1, 10000).value_or(c.query_burst);
    c.heartbeat_rate =
        number(root, "heartbeat_rate", 0.01, 10000).value_or(c.heartbeat_rate);
    c.heartbeat_burst =
        number(root, "heartbeat_burst", 1, 10000).value_or(c.heartbeat_burst);
    c.introduce_rate =
        number(root, "introduce_rate", 0.01, 10000).value_or(c.introduce_rate);
    c.introduce_burst =
        number(root, "introduce_burst", 1, 10000).value_or(c.introduce_burst);

    if (const JsonItem* log = root.opt("log_file")) {
        file.log_file = trimmed(log->as_string());
    }
    return file;
}

std::optional<retroeng::net::IpAddress> MasterSettings::bind_of(
    const JsonItem& item) {
    // "" serves on every interface.
    const std::string text = trimmed(item.as_string());
    if (text.empty()) {
        return std::nullopt;
    }

    retroeng::net::IpAddress address;
    if (!retroeng::net::IpAddress::try_parse(text, address)) {
        throw item.error("expected an IP address, found \"" + text + "\"");
    }
    return address;
}

std::vector<std::string> MasterSettings::games_of(const JsonItem& item) {
    std::vector<std::string> games;
    for (const JsonPtr& game : item.as_array().items()) {
        std::string id = game->as_string();
        if (!protocol::valid_game_id(id)) {
            throw game->error(
                "a game id is lower-case letters, digits, '-' and '_' (at "
                "most 16)");
        }
        games.push_back(std::move(id));
    }
    return games;
}

std::optional<double> MasterSettings::number(const JsonItem& root,
                                             std::string_view key, double min,
                                             double max) {
    const JsonItem* item = root.opt(key);
    if (item == nullptr) {
        return std::nullopt;
    }

    const double value = item->as_double();
    if (std::isfinite(value) && value >= min && value <= max) {
        return value;
    }
    throw item->error("expected " + number_text(min) + "-" + number_text(max) +
                      ", found " + number_text(value));
}

}  // namespace skynet::master
