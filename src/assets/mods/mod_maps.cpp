#include "assets/mods/mod_maps.h"

#include <algorithm>
#include <cctype>
#include <memory>

#include "retroeng/core/log.h"
#include "retroeng/core/vfs_path.h"
#include "retroeng/core/virtual_file_system.h"
#include "formats/game_data.h"
#include "formats/map_file.h"

namespace skynet::mods {

namespace {

constexpr const char* folder = "maps/";

std::string d3(int value) {
    std::string text = std::to_string(value);
    while (text.size() < 3) {
        text.insert(text.begin(), '0');
    }
    return text;
}

bool digits_only(std::string_view text) {
    if (text.empty()) {
        return false;
    }
    for (char c : text) {
        if (c < '0' || c > '9') {
            return false;
        }
    }
    return true;
}

}  // namespace

std::string ModMaps::path_of(int map) {
    return std::string(folder) + "MAP." + d3(map);
}

std::vector<int> ModMaps::numbers(const retroeng::VirtualFileSystem* vfs) {
    if (vfs == nullptr) {
        return {};
    }

    std::vector<int> maps;
    for (const std::string& path : vfs->enumerate(folder)) {
        const std::size_t slash = path.find_last_of('/');
        const std::string_view name =
            slash == std::string::npos
                ? std::string_view(path)
                : std::string_view(path).substr(slash + 1);
        const int map = map_of(name);
        if (map >= 0) {
            maps.push_back(map);
        }
    }

    std::sort(maps.begin(), maps.end());
    maps.erase(std::unique(maps.begin(), maps.end()), maps.end());
    return maps;
}

std::optional<std::vector<std::uint8_t>> ModMaps::find(
    const retroeng::VirtualFileSystem* vfs, int map) {
    if (vfs == nullptr) {
        return std::nullopt;
    }
    const std::string path = path_of(map);
    std::optional<std::vector<std::uint8_t>> bytes =
        vfs->try_read_all_bytes(path);
    if (!bytes) {
        return std::nullopt;
    }

    if (!formats::MapFile::parse(formats::ByteSpan{*bytes})) {
        retroeng::Log::warn("Mods", path +
                                        " is not a MAP the game reads; left "
                                        "out");
        return std::nullopt;
    }

    return bytes;
}

int ModMaps::map_of(std::string_view name) {
    if (name.size() != 7 ||
        !retroeng::vfs_path::equals_ignore_case(name.substr(0, 4), "MAP.") ||
        !digits_only(name.substr(4))) {
        return -1;
    }
    return (name[4] - '0') * 100 + (name[5] - '0') * 10 + (name[6] - '0');
}

void ModMaps::install(const retroeng::VirtualFileSystem* vfs) {
    if (vfs == nullptr || numbers(vfs).empty()) {
        formats::GameData::set_map_resolver(nullptr);
        return;
    }
    formats::GameData::set_map_resolver(
        [vfs](int map) { return find(vfs, map); });
}

}  // namespace skynet::mods
