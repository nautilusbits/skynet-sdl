// Port of SkyNet.Edit/NewMission.cs: File > New Mission writes a mission file,
// its maps and its briefing into a folder mod.

#include "editor/new_mission.h"

#include <charconv>
#include <cstdio>
#include <map>
#include <stdexcept>
#include <string_view>
#include <system_error>

#include "retroeng/core/virtual_file_system.h"
#include "formats/map_file.h"
#include "audio/music_tracks.h"
#include "assets/missions/mission_file.h"
#include "assets/missions/mission_table.h"
#include "assets/missions/mod_missions.h"

namespace skynet::editor {
namespace {

using missions::MissionFile;
using missions::MissionTable;
using missions::PlayerMode;

/// Arrival set 0: the first map's start (the doorways' answer).
constexpr int arrival = 0;
constexpr const char* done_text = "Objective reached.";

/// The file name's number when it is a mission file ("M20.json" -> 20); -1
/// otherwise. Only the characters after the first count, as the C# parse.
int mission_of(std::string_view path) {
    const std::size_t slash = path.find_last_of("/\\");
    std::string_view name =
        slash == std::string_view::npos ? path : path.substr(slash + 1);
    const std::size_t dot = name.find_last_of('.');
    if (dot != std::string_view::npos) {
        name = name.substr(0, dot);
    }
    if (name.size() < 2) {
        return -1;
    }

    const std::string_view digits = name.substr(1);
    for (const char c : digits) {
        if (c < '0' || c > '9') {
            return -1;
        }
    }
    int number = 0;
    const auto result =
        std::from_chars(digits.data(), digits.data() + digits.size(), number);
    return result.ec == std::errc{} && result.ptr == digits.data() + digits.size()
               ? number
               : -1;
}

/// The briefing: [EN] the objective, [M1] one entry (the counter's one
/// objective), in ASCII as DOS writes it.
std::vector<std::uint8_t> briefing_bytes(const std::string& objective) {
    std::string text = "[EN]\r\n" + objective + "\r\n%%%%\r\n[M1]\r\n" +
                       done_text + "\r\n####\r\n%%%%\r\n";
    for (char& c : text) {
        if (static_cast<unsigned char>(c) > 127) {
            c = '?';
        }
    }
    return std::vector<std::uint8_t>(text.begin(), text.end());
}

}  // namespace

std::set<int> NewMissions::taken(formats::GameKind game,
                                 const retroeng::VirtualFileSystem* mods) {
    std::set<int> result;
    for (const missions::Mission& mission :
         MissionTable::for_game(game).missions()) {
        result.insert(mission.number);
    }
    if (mods != nullptr) {
        for (const std::string& path : mods->enumerate("missions/")) {
            const int number = mission_of(path);
            if (number >= 0) {
                result.insert(number);
            }
        }
    }

    return result;
}

int NewMissions::first_free(const std::set<int>& taken) {
    for (int number = missions::ModMissions::first_new;
         number <= missions::ModMissions::last_new; ++number) {
        if (taken.count(number) == 0) {
            return number;
        }
    }
    return -1;
}

std::optional<std::string> NewMissions::refuse(
    const NewMissionSpec& spec, const formats::GameData& data,
    const std::set<int>& taken_missions, const std::set<int>& taken_maps) {
    if (spec.number < missions::ModMissions::first_new ||
        spec.number > missions::ModMissions::last_new) {
        return "mission " + std::to_string(spec.number) +
               ": new missions take " +
               std::to_string(missions::ModMissions::first_new) + "-" +
               std::to_string(missions::ModMissions::last_new);
    }

    if (taken_missions.count(spec.number) != 0) {
        return "mission " + std::to_string(spec.number) +
               " exists (the table or a mod has it)";
    }

    if (spec.maps.empty()) {
        return "a mission needs a map";
    }

    std::set<int> numbers;
    for (const NewMapSpec& map : spec.maps) {
        numbers.insert(map.number);
    }
    if (numbers.size() != spec.maps.size()) {
        return "two maps share a number";
    }

    for (const NewMapSpec& map : spec.maps) {
        const std::optional<std::string> refusal =
            NewMaps::refuse(map, data, taken_maps);
        if (refusal) {
            return refusal;
        }
    }
    return std::nullopt;
}

std::vector<std::string> NewMissions::write(
    const formats::GameData& data, const std::string& mod_folder,
    const NewMissionSpec& spec) {
    std::vector<std::string> written;
    std::vector<retroeng::WorldInstance> instances;
    std::vector<retroeng::WorldLink> links;
    for (std::size_t i = 0; i < spec.maps.size(); ++i) {
        const bool last = i + 1 == spec.maps.size();
        const NewMapSpec& map = spec.maps[i];
        const int next = last ? 0 : spec.maps[i + 1].number;
        const NewMapFiles files =
            NewMaps::build(data, map,
                           last ? MapEnd::Objective : MapEnd::Doorway, next);
        for (std::string& path : NewMaps::write(mod_folder, files)) {
            written.push_back(std::move(path));
        }

        const std::optional<formats::MapFile> parsed =
            formats::MapFile::parse(files.map);
        if (!parsed) {
            throw std::runtime_error("MAP." +
                                     std::to_string(map.number) +
                                     " does not parse");
        }

        retroeng::WorldInstance instance;
        instance.id = MissionFile::default_id(map.number);
        instance.block = MissionFile::map_name(map.number);
        instance.layer = MissionFile::map_name(map.number);
        instance.properties[MissionFile::music_property] =
            std::string(audio::MusicTracks::for_map(*parsed));
        instance.properties[MissionFile::vehicle_property] =
            MissionFile::mode_name(PlayerMode::Foot);
        const std::string id = instance.id;
        instances.push_back(std::move(instance));

        if (!last) {
            retroeng::WorldLink link;
            link.from = id;
            link.source = files.doorway;
            link.to = MissionFile::default_id(next);
            link.back = false;
            link.arrival = arrival;
            links.push_back(std::move(link));
        }
    }

    const int start = spec.maps.front().number;
    const std::string briefing = briefing_name(start);
    const MissionFile file = MissionFile::create(
        data.game(), spec.number, briefing, PlayerMode::Foot, std::nullopt,
        std::nullopt, retroeng::WorldStart{MissionFile::default_id(start), -1},
        std::move(instances), std::move(links));
    const std::string json = file.to_json();
    NewMaps::write_file(mod_folder, MissionFile::path_of(spec.number),
                        std::vector<std::uint8_t>(json.begin(), json.end()),
                        written);
    NewMaps::write_file(mod_folder,
                        missions::ModMissions::briefing_path(briefing),
                        briefing_bytes(spec.objective), written);
    return written;
}

std::string NewMissions::briefing_name(int map) {
    char text[16];
    std::snprintf(text, sizeof text, "%03d.TXT", map);
    return text;
}

}  // namespace skynet::editor
