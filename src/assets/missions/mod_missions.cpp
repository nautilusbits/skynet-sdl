// Port of SkyNet.Game/Mods/ModMissions.cs.

#include "assets/missions/mod_missions.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <exception>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>

#include "retroeng/core/log.h"
#include "retroeng/core/virtual_file_system.h"

namespace skynet::missions {
namespace {

struct Added {
    formats::GameKind game = formats::GameKind::SkyNet;
    missions::Mission row;
    std::shared_ptr<missions::MissionFile> file;
};

struct Snapshot {
    std::shared_ptr<retroeng::VirtualFileSystem> files;
    std::vector<Added> missions;
};

std::mutex& gate() {
    static std::mutex mutex;
    return mutex;
}

std::shared_ptr<const Snapshot>& state() {
    static std::shared_ptr<const Snapshot> snapshot =
        std::make_shared<const Snapshot>();
    return snapshot;
}

std::shared_ptr<const Snapshot> now() {
    const std::lock_guard<std::mutex> lock(gate());
    return state();
}

bool ends_with_json(const std::string& path) {
    if (path.size() < 5) {
        return false;
    }
    std::string tail = path.substr(path.size() - 5);
    for (char& c : tail) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return tail == ".json";
}

/// The file name without its folder or extension.
std::string name_without_extension(const std::string& path) {
    const std::size_t slash = path.find_last_of("/\\");
    std::string name =
        slash == std::string::npos ? path : path.substr(slash + 1);
    const std::size_t dot = name.find_last_of('.');
    if (dot != std::string::npos) {
        name.resize(dot);
    }
    return name;
}

/// MNN -> NN ("M20", "m007"); false when the name is not one.
bool mission_number(const std::string& name, int& number) {
    if (name.size() < 2 || (name[0] != 'M' && name[0] != 'm')) {
        return false;
    }

    int value = 0;
    for (std::size_t i = 1; i < name.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(name[i]);
        if (!std::isdigit(c)) {
            return false;
        }
        // int.TryParse fails past int's range: not a mission name.
        if (value > (std::numeric_limits<int>::max() - (c - '0')) / 10) {
            return false;
        }
        value = value * 10 + (c - '0');
    }
    number = value;
    return true;
}

/// One mission file: added when it reads and its number is not the table's
/// ("M01.json" of a mod replaces DOS's mission 1 through the block store
/// instead).
std::optional<Added> read(
    retroeng::VirtualFileSystem& vfs, const std::string& path) {
    const std::string name = name_without_extension(path);
    int number = 0;
    if (!ends_with_json(path) || !mission_number(name, number)) {
        return std::nullopt;
    }

    try {
        const std::optional<std::vector<std::uint8_t>> bytes =
            vfs.try_read_all_bytes(path);
        if (!bytes) {
            retroeng::Log::warn("Mods", path + " does not read; left out");
            return std::nullopt;
        }
        const missions::MissionFile file = missions::MissionFile::parse(
            std::string_view(reinterpret_cast<const char*>(bytes->data()),
                             bytes->size()),
            &vfs);
        if (missions::MissionTable::for_game(file.game()).by_number(number)) {
            return std::nullopt;
        }
        if (file.number() != number) {
            retroeng::Log::warn(
                "Mods", path + " is mission " + std::to_string(file.number()) +
                            ", not " + std::to_string(number) + ": left out");
            return std::nullopt;
        }

        const retroeng::WorldInstance* start =
            file.world().instance(file.world().start().instance);
        if (start == nullptr) {
            retroeng::Log::warn("Mods", path +
                                            ": the start instance is missing; "
                                            "left out");
            return std::nullopt;
        }

        Added added;
        added.game = file.game();
        added.row = missions::Mission{
            number, missions::MissionFile::layer_map(*start), file.mode()};
        added.file = std::make_shared<missions::MissionFile>(file);
        return added;
    } catch (const std::exception& error) {
        retroeng::Log::warn("Mods",
                            path + ": " + error.what() + "; left out");
        return std::nullopt;
    }
}

bool by_game_then_number(const Added& a, const Added& b) {
    if (a.game != b.game) {
        return static_cast<int>(a.game) < static_cast<int>(b.game);
    }
    return a.row.number < b.row.number;
}

}  // namespace

std::string ModMissions::briefing_path(std::string_view name) {
    return "briefings/" + std::string(name);
}

std::vector<missions::Mission> ModMissions::for_game(
    formats::GameKind game) {
    const std::shared_ptr<const Snapshot> snapshot = now();
    std::vector<missions::Mission> rows;
    for (const Added& added : snapshot->missions) {
        if (added.game == game) {
            rows.push_back(added.row);
        }
    }
    return rows;
}

std::shared_ptr<missions::MissionFile> ModMissions::file(
    formats::GameKind game, int number) {
    const std::shared_ptr<const Snapshot> snapshot = now();
    for (const Added& added : snapshot->missions) {
        if (added.game == game && added.row.number == number) {
            return added.file;
        }
    }
    return nullptr;
}

std::optional<std::vector<std::uint8_t>> ModMissions::briefing(
    const std::string& name) {
    const std::shared_ptr<const Snapshot> snapshot = now();
    if (!snapshot->files) {
        return std::nullopt;
    }
    // The name is the mission file's text: one leaving the mount reads nothing.
    try {
        return snapshot->files->try_read_all_bytes(briefing_path(name));
    } catch (const std::invalid_argument&) {
        return std::nullopt;
    }
}

void ModMissions::install(
    const std::shared_ptr<retroeng::VirtualFileSystem>& vfs) {
    std::vector<Added> added;
    if (vfs) {
        for (const std::string& path : vfs->enumerate("missions/")) {
            if (std::optional<Added> one = read(*vfs, path)) {
                added.push_back(std::move(*one));
            }
        }
    }
    std::sort(added.begin(), added.end(), by_game_then_number);

    auto snapshot = std::make_shared<Snapshot>();
    snapshot->files = vfs;
    snapshot->missions = std::move(added);
    const std::lock_guard<std::mutex> lock(gate());
    state() = std::move(snapshot);
}

}  // namespace skynet::missions
