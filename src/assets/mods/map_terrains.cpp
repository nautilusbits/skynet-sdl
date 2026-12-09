#include "assets/mods/map_terrains.h"

#include <cctype>
#include <limits>

#include "retroeng/core/log.h"
#include "retroeng/core/vfs_path.h"
#include "retroeng/core/virtual_file_system.h"
#include "formats/game_data.h"
#include "formats/wld_terrain.h"

namespace skynet::mods {

namespace {

constexpr const char* folder = "maps/";
constexpr const char* prefix = "WLD.";

std::string d3(int value) {
    std::string text = std::to_string(value);
    while (text.size() < 3) {
        text.insert(text.begin(), '0');
    }
    return text;
}

std::string_view file_name_of(std::string_view path) {
    const std::size_t slash = path.find_last_of('/');
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

/// int.TryParse for the rest of the name: surrounding white space, an optional
/// sign, digits to the end, within int range.
bool try_parse_int(std::string_view text, int& value) {
    std::size_t at = 0;
    while (at < text.size() && std::isspace(static_cast<unsigned char>(text[at]))) {
        ++at;
    }
    bool negative = false;
    if (at < text.size() && (text[at] == '+' || text[at] == '-')) {
        negative = text[at] == '-';
        ++at;
    }
    const std::size_t digits_start = at;
    long long number = 0;
    while (at < text.size() && text[at] >= '0' && text[at] <= '9') {
        number = number * 10 + (text[at] - '0');
        if (number > static_cast<long long>(std::numeric_limits<int>::max()) + 1) {
            return false;
        }
        ++at;
    }
    if (at == digits_start) {
        return false;
    }
    while (at < text.size() && std::isspace(static_cast<unsigned char>(text[at]))) {
        ++at;
    }
    if (at != text.size()) {
        return false;
    }
    if (negative) {
        number = -number;
    }
    if (number < std::numeric_limits<int>::min() ||
        number > std::numeric_limits<int>::max()) {
        return false;
    }
    value = static_cast<int>(number);
    return true;
}

}  // namespace

std::string MapTerrains::path_of(int map) {
    return std::string(folder) + file_name(map);
}

std::string MapTerrains::file_name(int map) {
    return std::string(prefix) + d3(map);
}

std::optional<std::vector<std::uint8_t>> MapTerrains::find(
    const retroeng::VirtualFileSystem* vfs, int map) {
    if (vfs == nullptr) {
        return std::nullopt;
    }
    std::optional<std::vector<std::uint8_t>> bytes =
        vfs->try_read_all_bytes(path_of(map));
    if (!bytes) {
        return std::nullopt;
    }

    if (!formats::WldTerrain::parse(formats::ByteSpan{*bytes}, false)) {
        retroeng::Log::warn("Mods", path_of(map) +
                                        " is not a WLD the game reads; the "
                                        "data folder's stays");
        return std::nullopt;
    }

    return bytes;
}

int MapTerrains::map_of(std::string_view name) {
    if (name.size() < 4 ||
        !retroeng::vfs_path::equals_ignore_case(name.substr(0, 4), prefix)) {
        return -1;
    }
    int map = -1;
    if (!try_parse_int(name.substr(4), map) || map < 0) {
        return -1;
    }
    return map;
}

void MapTerrains::install(const retroeng::VirtualFileSystem* vfs) {
    bool any = false;
    if (vfs != nullptr) {
        for (const std::string& path : vfs->enumerate(folder)) {
            if (map_of(file_name_of(path)) >= 0) {
                any = true;
                break;
            }
        }
    }

    if (!any) {
        formats::GameData::set_wld_resolver(nullptr);
        return;
    }
    formats::GameData::set_wld_resolver(
        [vfs](int map) { return find(vfs, map); });
}

}  // namespace skynet::mods
