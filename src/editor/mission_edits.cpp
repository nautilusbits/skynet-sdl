#include "editor/mission_edits.h"

#include <algorithm>
#include <cctype>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/json.h"

namespace skynet::editor {
namespace {

using retroeng::JsonItem;
using retroeng::WorldInstance;
using retroeng::WorldLink;
using retroeng::WorldStart;
using missions::MissionFile;

std::string trim(const std::string& text) {
    auto space = [](unsigned char c) { return std::isspace(c) != 0; };
    std::size_t first = 0;
    std::size_t last = text.size();
    while (first < last && space(static_cast<unsigned char>(text[first]))) {
        ++first;
    }
    while (last > first && space(static_cast<unsigned char>(text[last - 1]))) {
        --last;
    }
    return text.substr(first, last - first);
}

bool blank(const std::optional<std::string>& text) {
    return !text || trim(*text).empty();
}

}  // namespace

JsonItem MissionEdits::with_member(const JsonItem& object,
                                   const std::string& name, JsonItem value) {
    JsonItem result = JsonItem::new_object();
    bool set = false;
    for (const auto& [key, item] : object.members()) {
        set = set || key == name;
        result.add(key, key == name ? std::move(value) : *item);
    }
    if (!set) {
        result.add(name, std::move(value));
    }
    return result;
}

MissionFile MissionEdits::with(const MissionFile& mission,
                               const WorldStart* start,
                               const std::vector<WorldInstance>* instances,
                               const std::vector<WorldLink>* links,
                               std::optional<missions::PlayerMode> mode) {
    const retroeng::WorldDefinition& world = mission.world();
    std::optional<JsonItem> game;
    if (world.game() != nullptr) {
        game = *world.game();
    }
    if (mode && game) {
        game = with_member(*game, "vehicle", JsonItem(MissionFile::mode_name(*mode)));
    }

    return MissionFile::from(retroeng::WorldDefinition(
        world.id(), start != nullptr ? *start : world.start(),
        instances != nullptr ? *instances : world.instances(),
        links != nullptr ? *links : world.links(), game, world.source_hash(),
        world.inputs()));
}

MissionFile MissionEdits::set_exit(const MissionFile& mission,
                                   const std::string& from, int source,
                                   std::optional<std::string> to, bool back,
                                   int arrival) {
    const WorldLink link{from, source, back ? std::nullopt : std::move(to), back,
                         arrival};
    std::vector<WorldLink> links = mission.world().links();
    const auto found = std::find_if(
        links.begin(), links.end(), [&](const WorldLink& other) {
            return other.from == from && other.source == source;
        });
    if (found != links.end()) {
        *found = link;
    } else {
        links.push_back(link);
    }
    return with(mission, nullptr, nullptr, &links);
}

MissionFile MissionEdits::remove_exit(const MissionFile& mission,
                                      const std::string& from, int source) {
    std::vector<WorldLink> links;
    for (const WorldLink& link : mission.world().links()) {
        if (!(link.from == from && link.source == source)) {
            links.push_back(link);
        }
    }
    return with(mission, nullptr, nullptr, &links);
}

MissionFile MissionEdits::set_start(const MissionFile& mission,
                                    const std::string& instance, int arrival) {
    const WorldStart start{instance, arrival};
    return with(mission, &start);
}

MissionFile MissionEdits::set_mode(const MissionFile& mission,
                                   missions::PlayerMode mode) {
    return with(mission, nullptr, nullptr, nullptr, mode);
}

MissionFile MissionEdits::add_instance(const MissionFile& mission,
                                       const std::string& id, int map,
                                       std::optional<std::string> group) {
    const std::string name = MissionFile::map_name(map);
    WorldInstance instance{id, name, name,
                           blank(group) ? std::nullopt
                                        : std::optional<std::string>(trim(*group)),
                           {}};
    std::vector<WorldInstance> instances = mission.world().instances();
    instances.push_back(std::move(instance));
    return with(mission, nullptr, &instances);
}

MissionFile MissionEdits::remove_instance(const MissionFile& mission,
                                          const std::string& id) {
    if (mission.world().start().instance == id) {
        throw retroeng::WorldFormatException(
            "\"" + id + "\" is the start instance: make another the start first");
    }

    if (const std::optional<missions::MissionTorpedo>& torpedo =
            mission.torpedo()) {
        if (torpedo->at == id || torpedo->after == id || torpedo->to == id) {
            throw retroeng::WorldFormatException("\"" + id +
                                                 "\" is part of the torpedo ride");
        }
    }

    std::vector<WorldInstance> instances;
    for (const WorldInstance& instance : mission.world().instances()) {
        if (instance.id != id) {
            instances.push_back(instance);
        }
    }
    std::vector<WorldLink> links;
    for (const WorldLink& link : mission.world().links()) {
        if (link.from == id) {
            continue;
        }
        WorldLink copy = link;
        if (copy.to && *copy.to == id) {
            copy.to.reset();
        }
        links.push_back(std::move(copy));
    }
    return with(mission, nullptr, &instances, &links);
}

MissionFile MissionEdits::set_group(const MissionFile& mission,
                                    const std::string& id,
                                    std::optional<std::string> group) {
    return replace(mission, id, [&](const WorldInstance& instance) {
        WorldInstance copy = instance;
        copy.group = blank(group) ? std::nullopt
                                  : std::optional<std::string>(trim(*group));
        return copy;
    });
}

MissionFile MissionEdits::set_property(const MissionFile& mission,
                                       const std::string& id,
                                       const std::string& name,
                                       std::optional<std::string> value) {
    return replace(mission, id, [&](const WorldInstance& instance) {
        WorldInstance copy = instance;
        if (blank(value)) {
            copy.properties.erase(name);
        } else {
            copy.properties[name] = trim(*value);
        }
        return copy;
    });
}

MissionFile MissionEdits::replace(
    const MissionFile& mission, const std::string& id,
    const std::function<WorldInstance(const WorldInstance&)>& change) {
    if (mission.world().instance(id) == nullptr) {
        throw retroeng::WorldFormatException("the mission has no instance \"" +
                                             id + "\"");
    }

    std::vector<WorldInstance> instances;
    for (const WorldInstance& instance : mission.world().instances()) {
        instances.push_back(instance.id == id ? change(instance) : instance);
    }
    return with(mission, nullptr, &instances);
}

}  // namespace skynet::editor
