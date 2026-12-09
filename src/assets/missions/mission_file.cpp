// Port of SkyNet.Game/Campaign/MissionFile.cs.

#include "assets/missions/mission_file.h"

#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/json.h"
#include "retroeng/core/world_definition.h"
#include "assets/mods/map_layer.h"

namespace skynet::missions {

namespace {

using retroeng::JsonItem;

std::string formatted(const char* pattern, int value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), pattern, value);
    return buffer;
}

}  // namespace

std::string MissionFile::path_of(int mission) {
    return formatted("missions/M%02d.json", mission);
}

std::string MissionFile::map_name(int map) {
    return formatted("MAP.%03d", map);
}

std::string MissionFile::default_id(int map) {
    return std::to_string(map);
}

int MissionFile::map_of(std::string_view name) {
    if (name.size() != 7 || name.substr(0, 4) != "MAP.") {
        return -1;
    }

    int value = 0;
    for (std::size_t i = 4; i < name.size(); ++i) {
        const char c = name[i];
        if (c < '0' || c > '9') {
            return -1;
        }
        value = value * 10 + (c - '0');
    }
    return value;
}

int MissionFile::layer_map(const retroeng::WorldInstance& instance,
                           const retroeng::VirtualFileSystem* vfs) {
    return mods::MapLayers::base_of(instance.layer, vfs);
}

int MissionFile::block_map(const retroeng::WorldInstance& instance) {
    return map_of(instance.block);
}

const retroeng::WorldInstance* MissionFile::instance_of(
    int map, const retroeng::VirtualFileSystem* vfs) const {
    for (const retroeng::WorldInstance& instance : world_.instances()) {
        if (layer_map(instance, vfs) == map) {
            return &instance;
        }
    }
    return nullptr;
}

const std::string* MissionFile::music(const retroeng::WorldInstance& instance) {
    return instance.property(music_property);
}

std::optional<PlayerMode> MissionFile::vehicle(
    const retroeng::WorldInstance& instance) {
    if (const std::string* value = instance.property(vehicle_property)) {
        return parse_mode(*value);
    }
    return std::nullopt;
}

std::string MissionFile::mode_name(PlayerMode mode) {
    switch (mode) {
        case PlayerMode::Jeep:
            return "jeep";
        case PlayerMode::Hk:
            return "hk";
        case PlayerMode::Foot:
        default:
            return "foot";
    }
}

PlayerMode MissionFile::parse_mode(std::string_view text) {
    if (text == "foot") {
        return PlayerMode::Foot;
    }
    if (text == "jeep") {
        return PlayerMode::Jeep;
    }
    if (text == "hk") {
        return PlayerMode::Hk;
    }
    throw retroeng::WorldFormatException("vehicle \"" + std::string(text) +
                                         "\" is not foot, jeep or hk");
}

std::string MissionFile::game_name(formats::GameKind game) {
    return game == formats::GameKind::FutureShock ? "shock" : "skynet";
}

MissionFile MissionFile::create(
    formats::GameKind game, int number, std::optional<std::string> briefing,
    PlayerMode mode, std::optional<int> next,
    std::optional<MissionTorpedo> torpedo, const retroeng::WorldStart& start,
    std::vector<retroeng::WorldInstance> instances,
    std::vector<retroeng::WorldLink> links, std::string source_hash,
    std::vector<retroeng::WorldInput> inputs,
    const retroeng::VirtualFileSystem* vfs) {
    JsonItem g = JsonItem::new_object();
    g.add("data", game_name(game));
    g.add("version", game_version);
    g.add("mission", number);
    if (briefing) {
        g.add("briefing", *briefing);
    }

    g.add("vehicle", mode_name(mode));
    if (next) {
        g.add("next", *next);
    }

    if (torpedo) {
        JsonItem t = JsonItem::new_object();
        t.add("at", torpedo->at);
        t.add("after", torpedo->after);
        t.add("to", torpedo->to);
        t.add("arrival", torpedo->arrival);
        g.add("torpedo", std::move(t));
    }

    const std::string id =
        game_name(game) + "/" + formatted("M%02d", number);
    return from(retroeng::WorldDefinition(id, start, std::move(instances),
                                          std::move(links), std::move(g),
                                          std::move(source_hash),
                                          std::move(inputs)),
                vfs);
}

MissionFile MissionFile::parse(std::string_view utf8,
                               const retroeng::VirtualFileSystem* vfs) {
    return from(retroeng::WorldDefinition::parse(utf8), vfs);
}

MissionFile MissionFile::from(const retroeng::WorldDefinition& world,
                              const retroeng::VirtualFileSystem* vfs) {
    const JsonItem* game_section = world.game();
    if (game_section == nullptr) {
        throw retroeng::WorldFormatException(world.id() +
                                             ": no \"game\" section");
    }
    const JsonItem& g = *game_section;

    const std::string data = str(g, "data");
    formats::GameKind game = formats::GameKind::SkyNet;
    if (data == "skynet") {
        game = formats::GameKind::SkyNet;
    } else if (data == "shock") {
        game = formats::GameKind::FutureShock;
    } else {
        throw retroeng::WorldFormatException(world.id() + ": game.data \"" +
                                             data +
                                             "\" is not skynet or shock");
    }

    const int version = integer(g, "version");
    if (version != game_version) {
        throw retroeng::WorldFormatException(
            world.id() + ": game.version " + std::to_string(version) +
            ", this build reads " + std::to_string(game_version));
    }

    for (const retroeng::WorldInstance& instance : world.instances()) {
        if (layer_map(instance, vfs) < 0 || block_map(instance) < 0) {
            throw retroeng::WorldFormatException(
                world.id() + ": instance \"" + instance.id +
                "\": block must be MAP.NNN and layer MAP.NNN or a layer file "
                "in the mods");
        }

        // A layer is a base MAP's records plus edits
        // (maps/<layer>.layer.json), keyed as the block's sections are
        // (record file offsets): an instance draws its layer's base map's
        // block.
        if (layer_map(instance, vfs) != block_map(instance)) {
            throw retroeng::WorldFormatException(
                world.id() + ": instance \"" + instance.id + "\": layer " +
                instance.layer + " on block " + instance.block +
                " (the layer's base must be the block's map)");
        }

        (void)vehicle(instance);
    }

    std::optional<MissionTorpedo> torpedo;
    if (const JsonItem* t = g.opt("torpedo")) {
        if (t->kind() == retroeng::JsonKind::Object) {
            MissionTorpedo ride;
            ride.at = str(*t, "at");
            ride.after = str(*t, "after");
            ride.to = str(*t, "to");
            ride.arrival = integer(*t, "arrival");
            for (const std::string& id : {ride.at, ride.after, ride.to}) {
                if (world.instance(id) == nullptr) {
                    throw retroeng::WorldFormatException(
                        world.id() + ": game.torpedo names unknown instance \"" +
                        id + "\"");
                }
            }
            torpedo = std::move(ride);
        }
    }

    const JsonItem* briefing_item = g.opt("briefing");
    std::optional<std::string> briefing;
    if (briefing_item != nullptr) {
        briefing = str(g, "briefing");
    }

    const JsonItem* next_item = g.opt("next");
    std::optional<int> next;
    if (next_item != nullptr) {
        next = integer(g, "next");
    }

    return MissionFile(world, game, integer(g, "mission"), std::move(briefing),
                       parse_mode(str(g, "vehicle")), next,
                       std::move(torpedo));
}

std::string MissionFile::to_json() const {
    return world_.to_json();
}

std::string MissionFile::str(const JsonItem& o, const char* key) {
    std::string value;
    if (const JsonItem* v = o.opt(key);
        v != nullptr && v->try_string(value) && !value.empty()) {
        return value;
    }
    throw retroeng::WorldFormatException(where(o, key) +
                                         "missing or not a string");
}

int MissionFile::integer(const JsonItem& o, const char* key) {
    int value = 0;
    if (const JsonItem* v = o.opt(key);
        v != nullptr && v->try_int(value)) {
        return value;
    }
    throw retroeng::WorldFormatException(where(o, key) +
                                         "missing or not an integer");
}

std::string MissionFile::where(const JsonItem& o, const char* key) {
    const JsonItem* at = o[key];
    if (at == nullptr) {
        at = &o;
    }
    const std::string path = o.line() > 0 ? o.path() : "game";
    if (at->line() > 0) {
        return path + "." + key + " (line " + std::to_string(at->line()) +
               ", column " + std::to_string(at->column()) + "): ";
    }
    return path + "." + key + ": ";
}

}  // namespace skynet::missions
