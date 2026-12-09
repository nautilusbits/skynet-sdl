#include "formats/net_level_list.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <limits>
#include <utility>

#include "formats/text_lines.h"

namespace skynet::formats {
namespace {

constexpr std::array<const char*, 12> k_item_keys = {
    "jeeps",  "hks",     "bullets", "energy",  "armor",   "health",
    "slugthrowers", "lasers", "plasmas", "launchers", "grenades", "rockets",
};

constexpr std::array<const char*, 4> k_weapon_keys = {
    "slugthrowers", "lasers", "plasmas", "launchers"};

constexpr std::array<int, 10> k_built_in_maps = {
    605, 601, 602, 603, 604, 600, 606, 609, 607, 608};

std::string map_name_of(int map) {
    char text[16];
    std::snprintf(text, sizeof(text), "MAP.%03d", map);
    return text;
}

bool starts_with_map(std::string_view text) {
    if (text.size() < 4) {
        return false;
    }
    const auto lower = [](char c) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    };
    return lower(text[0]) == 'm' && lower(text[1]) == 'a' &&
           lower(text[2]) == 'p' && text[3] == '.';
}

/// int.TryParse with NumberStyles.AllowLeadingSign (an optional sign, then at
/// least one digit). No whitespace; overflow fails.
std::optional<int> parse_signed(std::string_view text) {
    std::size_t i = 0;
    bool negative = false;
    if (i < text.size() && (text[i] == '+' || text[i] == '-')) {
        negative = text[i] == '-';
        ++i;
    }
    if (i >= text.size()) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    for (; i < text.size(); ++i) {
        if (text[i] < '0' || text[i] > '9') {
            return std::nullopt;
        }
        value = value * 10 + static_cast<std::uint64_t>(text[i] - '0');
        if (value > static_cast<std::uint64_t>(std::numeric_limits<int>::max()) +
                        1ULL) {
            return std::nullopt;
        }
    }
    if (negative) {
        if (value > static_cast<std::uint64_t>(std::numeric_limits<int>::max()) +
                        1ULL) {
            return std::nullopt;
        }
        return static_cast<int>(-static_cast<std::int64_t>(value));
    }
    if (value > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
        return std::nullopt;
    }
    return static_cast<int>(value);
}

int int_or(std::string_view text, int fallback) {
    const std::optional<int> value = parse_signed(text);
    return value ? *value : fallback;
}

bool is_yes(std::string_view value) {
    const std::string lower = text_lines::to_lower(value);
    return lower == "yes" || lower == "1" || lower == "true";
}

struct Builder {
    std::map<std::string, int> items;
    std::string name;
    int map = -1;
    int max_players = 0;
    std::string time = "night";
    std::string goal = "kills";
    int kill = 500;
    int death = 400;
    int hit = 100;
    bool replenish = true;

    // A key the section leaves out keeps the Godot port's default, 4.
    Builder() {
        for (const char* key : k_item_keys) {
            items[key] = 4;
        }
    }

    void set(std::string_view key, std::string_view value) {
        if (key == "name") {
            name = std::string(value);
        } else if (key == "map") {
            map = int_or(value, -1);
        } else if (key == "maxplayers") {
            max_players = int_or(value, 0);
        } else if (key == "timesetting") {
            time = text_lines::to_lower(value);
        } else if (key == "goal") {
            goal = text_lines::to_lower(value);
        } else if (key == "scoring_kill") {
            kill = int_or(value, kill);
        } else if (key == "scoring_death") {
            death = int_or(value, death);
        } else if (key == "scoring_hit") {
            hit = int_or(value, hit);
        } else if (key == "replenish") {
            replenish = is_yes(value);
        } else {
            const auto found = items.find(std::string(key));
            if (found != items.end()) {
                found->second = std::max(0, int_or(value, 0));
            }
        }
    }

    std::optional<NetLevel> build() const {
        if (map < 0) {
            return std::nullopt;
        }
        NetLevel level;
        level.name = name.empty() ? map_name_of(map) : name;
        level.map = map;
        level.max_players = std::max(0, max_players);
        level.time_setting = time;
        level.goal = goal;
        level.scoring_kill = kill;
        level.scoring_death = death;
        level.scoring_hit = hit;
        level.items = items;
        level.replenish = replenish;
        return level;
    }
};

}  // namespace

const std::array<const char*, 12>& NetLevelList::item_keys() {
    return k_item_keys;
}
const std::array<const char*, 4>& NetLevelList::weapon_keys() {
    return k_weapon_keys;
}
const std::array<int, 10>& NetLevelList::built_in_maps() {
    return k_built_in_maps;
}

std::string NetLevel::map_name() const { return map_name_of(map); }

int NetLevel::count(std::string_view item) const {
    const auto found = items.find(std::string(item));
    return found != items.end() ? found->second : 0;
}

std::vector<NetLevel> NetLevelList::parse(ByteSpan bytes) {
    std::vector<NetLevel> list;
    std::optional<Builder> current;

    for (const std::string& raw : text_lines::split(bytes)) {
        std::string line = raw;
        const std::size_t comment = line.find(';');
        if (comment != std::string::npos) {
            line = text_lines::strip(
                std::string_view(line).substr(0, comment));
        }
        if (line.empty()) {
            continue;
        }
        if (line[0] == '[') {
            if (current) {
                if (std::optional<NetLevel> done = current->build()) {
                    list.push_back(std::move(*done));
                }
            }
            current.emplace();
            continue;
        }

        const std::size_t equals = line.find('=');
        if (equals == std::string::npos || equals == 0 || !current) {
            continue;
        }
        current->set(text_lines::to_lower(
                         text_lines::strip(
                             std::string_view(line).substr(0, equals))),
                     text_lines::strip(std::string_view(line).substr(
                         equals + 1)));
    }

    if (current) {
        if (std::optional<NetLevel> last = current->build()) {
            list.push_back(std::move(*last));
        }
    }
    return list;
}

std::vector<NetLevel> NetLevelList::built_in() {
    std::vector<NetLevel> list;
    list.reserve(k_built_in_maps.size());
    for (int map : k_built_in_maps) {
        list.push_back(default_level(map));
    }
    return list;
}

NetLevel NetLevelList::default_level(int map) {
    NetLevel level;
    level.name = map_name_of(map);
    level.map = map;
    level.max_players = 0;
    level.time_setting = "night";
    level.goal = "kills";
    level.scoring_kill = 500;
    level.scoring_death = 400;
    level.scoring_hit = 100;
    for (const char* key : k_item_keys) {
        level.items[key] = 4;
    }
    level.replenish = true;
    return level;
}

NetLevel NetLevelList::for_map(const std::vector<NetLevel>& levels, int map) {
    for (const NetLevel& level : levels) {
        if (level.map == map) {
            return level;
        }
    }
    return default_level(map);
}

std::optional<int> NetLevelList::parse_map_name(std::string_view text) {
    const std::string trimmed = text_lines::strip(text);
    if (trimmed.empty()) {
        return std::nullopt;
    }

    std::string_view rest(trimmed);
    if (starts_with_map(rest)) {
        rest = rest.substr(4);
    }
    if (rest.empty()) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    for (char c : rest) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        value = value * 10 + static_cast<std::uint64_t>(c - '0');
        if (value > 999) {
            return std::nullopt;
        }
    }
    return static_cast<int>(value);
}

}  // namespace skynet::formats
