// Port of SkyNet.Game/Campaign/MissionGenerator.cs.

#include "world/missions/mission_generator.h"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "formats/bsa.h"
#include "formats/map_file.h"
#include "formats/md5.h"
#include "audio/music_tracks.h"
#include "world/behaviour/act_rules.h"
#include "world/missions/torpedo_ride.h"
#include "world/missions/vehicle_mode.h"

namespace skynet::missions {

namespace {

using formats::MapFile;
using formats::MapEntity;

bool contains(const std::vector<int>& list, int value) {
    return std::find(list.begin(), list.end(), value) != list.end();
}

/// The generator's reads of the data's MAP files, each hashed (MD5) once and
/// remembered as used. The C# BakeInputs also reads the other bake inputs; a
/// mission file only names its maps.
class Inputs {
public:
    explicit Inputs(const formats::GameData& data)
        : archive_(data.open_map_archive()) {}

    /// MAP.<map>'s bytes; nullopt when absent. Remembered as used.
    std::optional<std::vector<std::uint8_t>> read_map(int map) {
        const std::string name = MissionFile::map_name(map);
        std::optional<std::vector<std::uint8_t>> bytes = bytes_of(name);
        used_[name] = bytes ? formats::md5_hex(formats::ByteSpan(*bytes))
                            : std::string();
        return bytes;
    }

    /// An input's MD5 now ("" when absent), cached.
    std::string md5_of(std::string_view name) {
        const std::string key(name);
        if (const auto found = md5_.find(key); found != md5_.end()) {
            return found->second;
        }
        const std::optional<std::vector<std::uint8_t>> bytes = bytes_of(key);
        std::string digest =
            bytes ? formats::md5_hex(formats::ByteSpan(*bytes)) : std::string();
        md5_[key] = digest;
        return digest;
    }

    /// The inputs read so far, in name order.
    std::vector<retroeng::WorldInput> used() const {
        std::vector<retroeng::WorldInput> list;
        for (const auto& [name, md5] : used_) {
            list.push_back(retroeng::WorldInput{name, md5});
        }
        return list;
    }

private:
    std::optional<std::vector<std::uint8_t>> bytes_of(const std::string& name) {
        if (archive_ == nullptr || name.rfind("MAP.", 0) != 0) {
            return std::nullopt;
        }
        const int map = MissionFile::map_of(name);
        if (map < 0) {
            return std::nullopt;
        }
        return formats::GameData::map_bytes(*archive_, map);
    }

    std::unique_ptr<formats::BsaArchive> archive_;
    std::map<std::string, std::string> md5_;
    std::map<std::string, std::string> used_;
};

PlayerMode mode_of(missions::VehicleMode mode) {
    switch (mode) {
        case missions::VehicleMode::Jeep:
            return PlayerMode::Jeep;
        case missions::VehicleMode::Hk:
            return PlayerMode::Hk;
        case missions::VehicleMode::Foot:
        default:
            return PlayerMode::Foot;
    }
}

/// The map's 0xF0 exit records, in record order.
std::vector<const MapEntity*> exits(const MapFile& file) {
    std::vector<const MapEntity*> found;
    for (const MapEntity& e : file.entities()) {
        if (e.act_type == behaviour::ActRules::exit_act) {
            found.push_back(&e);
        }
    }
    return found;
}

/// Builds `mission`'s file, reading through `inputs`.
MissionFile build_with(const formats::GameData& data, const Mission& mission,
                       Inputs& inputs);

}  // namespace

const std::map<int, int>& MissionGenerator::variants() {
    static const std::map<int, int> map{{216, 210}, {217, 210},
                                        {234, 230}, {235, 230}};
    return map;
}

std::optional<std::string> MissionGenerator::group_of(
    formats::GameKind game, int map, const std::vector<int>& maps) {
    if (game != formats::GameKind::SkyNet) {
        return std::nullopt;
    }

    if (const auto found = variants().find(map); found != variants().end()) {
        return MissionFile::default_id(found->second);
    }

    for (const auto& [variant, base] : variants()) {
        if (base == map && contains(maps, variant)) {
            return MissionFile::default_id(map);
        }
    }
    return std::nullopt;
}

std::string MissionGenerator::source_hash_of(
    const Mission& mission, std::optional<int> next,
    const std::vector<retroeng::WorldInput>& inputs) {
    std::vector<retroeng::WorldInput> ordered = inputs;
    std::sort(ordered.begin(), ordered.end(),
              [](const retroeng::WorldInput& a, const retroeng::WorldInput& b) {
                  return a.name < b.name;
              });

    std::string text;
    for (const retroeng::WorldInput& input : ordered) {
        text += input.name;
        text += '=';
        text += input.md5;
        text += '\n';
    }

    const std::string md5 = formats::md5_hex(formats::ByteSpan(
        reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
    return "mission " + std::to_string(retroeng::WorldDefinition::Version) +
           "." + std::to_string(MissionFile::game_version) + " tool " +
           tool_version + " row " + std::to_string(mission.number) + "," +
           std::to_string(mission.start_map) + "," +
           std::to_string(static_cast<int>(mission.mode)) + "," +
           std::to_string(next.value_or(0)) + " md5 " + md5;
}

std::string MissionGenerator::current_source_hash(
    const formats::GameData& data, const Mission& mission,
    std::optional<int> next,
    const std::vector<retroeng::WorldInput>& stored) {
    Inputs inputs(data);
    std::vector<retroeng::WorldInput> now;
    now.reserve(stored.size());
    for (const retroeng::WorldInput& input : stored) {
        now.push_back(retroeng::WorldInput{input.name, inputs.md5_of(input.name)});
    }
    return source_hash_of(mission, next, now);
}

std::vector<MissionFile> MissionGenerator::build_all(
    const formats::GameData& data) {
    Inputs inputs(data);
    const MissionTable& table = MissionTable::for_game(data.game());
    std::vector<MissionFile> files;
    files.reserve(table.missions().size());
    for (const Mission& mission : table.missions()) {
        files.push_back(build_with(data, mission, inputs));
    }
    return files;
}

MissionFile MissionGenerator::build(const formats::GameData& data,
                                    const Mission& mission) {
    Inputs inputs(data);
    return build_with(data, mission, inputs);
}

namespace {

MissionFile build_with(const formats::GameData& data, const Mission& mission,
                       Inputs& inputs) {
    const MissionTable& table = MissionTable::for_game(data.game());
    std::map<int, std::optional<MapFile>> files;

    auto open = [&](int map) -> const MapFile* {
        auto found = files.find(map);
        if (found == files.end()) {
            const std::optional<std::vector<std::uint8_t>> bytes =
                inputs.read_map(map);
            std::optional<MapFile> parsed;
            if (bytes) {
                parsed = MapFile::parse(*bytes);
            }
            found = files.emplace(map, std::move(parsed)).first;
        }
        return found->second ? &*found->second : nullptr;
    };

    // The maps in the order they are reached (breadth first, exits in record
    // order).
    std::vector<int> order;
    std::deque<int> queue;
    auto reach = [&](int map) {
        if (!contains(order, map) && open(map) != nullptr) {
            order.push_back(map);
            queue.push_back(map);
        }
    };

    reach(mission.start_map);
    while (true) {
        while (!queue.empty()) {
            const int map = queue.front();
            queue.pop_front();
            for (const MapEntity* e : exits(*files[map])) {
                if (e->param16 > 0) {
                    reach(e->param16);
                }
            }
        }

        if (contains(order, TorpedoRide::map) &&
            contains(order, TorpedoRide::from) &&
            !contains(order, TorpedoRide::to_map) &&
            open(TorpedoRide::to_map) != nullptr) {
            reach(TorpedoRide::to_map);
            continue;
        }

        break;
    }

    std::vector<retroeng::WorldInstance> instances;
    std::vector<retroeng::WorldLink> links;
    for (const int map : order) {
        const MapFile& file = *files[map];

        retroeng::WorldInstance instance;
        instance.id = MissionFile::default_id(map);
        instance.block = MissionFile::map_name(map);
        instance.layer = MissionFile::map_name(map);
        instance.group = MissionGenerator::group_of(data.game(), map, order);
        instance.properties[MissionFile::music_property] =
            std::string(audio::MusicTracks::for_map(file));
        instance.properties[MissionFile::vehicle_property] =
            MissionFile::mode_name(mode_of(
                missions::VehicleModes::for_mission(data.game(), &mission, map)));
        instances.push_back(std::move(instance));

        for (const MapEntity* e : exits(file)) {
            retroeng::WorldLink link;
            link.from = MissionFile::default_id(map);
            link.source = e->file_offset;
            if (e->param16 > 0 && contains(order, e->param16)) {
                link.to = MissionFile::default_id(e->param16);
            }
            link.back = e->param16 == 0;
            link.arrival = e->param8;
            links.push_back(std::move(link));
        }
    }

    std::optional<MissionTorpedo> torpedo;
    if (contains(order, TorpedoRide::map) &&
        contains(order, TorpedoRide::from) &&
        contains(order, TorpedoRide::to_map)) {
        MissionTorpedo ride;
        ride.at = MissionFile::default_id(TorpedoRide::map);
        ride.after = MissionFile::default_id(TorpedoRide::from);
        ride.to = MissionFile::default_id(TorpedoRide::to_map);
        ride.arrival = TorpedoRide::to_set;
        torpedo = std::move(ride);
    }

    std::optional<int> next;
    if (const std::optional<Mission> after = table.after(mission)) {
        next = after->number;
    }

    const std::vector<retroeng::WorldInput> used = inputs.used();
    std::string briefing = std::to_string(mission.start_map);
    while (briefing.size() < 3) {
        briefing.insert(briefing.begin(), '0');
    }
    briefing += ".TXT";

    retroeng::WorldStart start;
    start.instance = MissionFile::default_id(mission.start_map);
    start.arrival = -1;

    return MissionFile::create(
        data.game(), mission.number, std::move(briefing), mission.mode, next,
        std::move(torpedo), start, std::move(instances), std::move(links),
        MissionGenerator::source_hash_of(mission, next, used), used);
}

}  // namespace

std::vector<MissionGenerator::SharedBlock> MissionGenerator::shared_blocks(
    const std::vector<MissionFile>& missions) {
    std::map<std::string, std::vector<BlockUse>> grouped;
    for (const MissionFile& file : missions) {
        for (const retroeng::WorldInstance& instance :
             file.world().instances()) {
            grouped[instance.block].push_back(
                BlockUse{file.number(), instance.id});
        }
    }

    std::vector<SharedBlock> shared;
    for (auto& [block, uses] : grouped) {
        if (uses.size() > 1) {
            shared.push_back(SharedBlock{block, std::move(uses)});
        }
    }
    return shared;
}

}  // namespace skynet::missions
