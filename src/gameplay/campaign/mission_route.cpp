#include "gameplay/campaign/mission_route.h"

#include <cstdio>
#include <exception>

#include "world/missions/torpedo_ride.h"

namespace skynet::campaign {

void MissionRoute::go(const retroeng::WorldInstance& instance) {
    if (map_ != 0) {
        previous_ = Previous{map_, instance_};
    }

    map_ = missions::MissionFile::layer_map(instance);
    instance_ = instance;
}

void MissionRoute::leave() {
    map_ = 0;
    instance_.reset();
    previous_ = {};
}

int MissionRoute::block_map() const {
    return instance_ ? missions::MissionFile::block_map(*instance_) : map_;
}

const std::string* MissionRoute::music() const {
    return instance_ ? missions::MissionFile::music(*instance_) : nullptr;
}

std::optional<missions::PlayerMode> MissionRoute::vehicle() const {
    return instance_ ? missions::MissionFile::vehicle(*instance_) : std::nullopt;
}

retroeng::WorldInstance MissionRoute::loose(const std::string& id, int map) {
    return retroeng::WorldInstance{id, missions::MissionFile::map_name(map),
                                   missions::MissionFile::map_name(map), std::nullopt, {}};
}

retroeng::WorldInstance MissionRoute::instance_for(int map) const {
    if (file_) {
        if (const retroeng::WorldInstance* found = file_->instance_of(map)) {
            return *found;
        }
    }
    return loose(missions::MissionFile::default_id(map), map);
}

int MissionRoute::map_of(const std::string& id) const {
    if (file_) {
        if (const retroeng::WorldInstance* found = file_->world().instance(id)) {
            return missions::MissionFile::layer_map(*found);
        }
    }
    if (instance_ && instance_->id == id) {
        return missions::MissionFile::layer_map(*instance_);
    }
    if (previous_.instance && previous_.instance->id == id) {
        return missions::MissionFile::layer_map(*previous_.instance);
    }

    bool digits = !id.empty();
    for (char c : id) {
        if (c < '0' || c > '9') {
            digits = false;
            break;
        }
    }
    if (digits) {
        try {
            return std::stoi(id);
        } catch (const std::exception&) {
            return 0;
        }
    }
    return 0;
}

retroeng::WorldInstance MissionRoute::saved_instance(
    const std::optional<std::string>& id, int map) const {
    if (id) {
        if (file_) {
            if (const retroeng::WorldInstance* found =
                    file_->world().instance(*id)) {
                if (missions::MissionFile::layer_map(*found) == map) {
                    return *found;
                }
            }
        } else {
            return loose(*id, map);
        }
    }
    return instance_for(map);
}

const retroeng::WorldInstance* MissionRoute::target(
    const retroeng::WorldLink& link) const {
    if (link.back) {
        return previous_instance();
    }
    return file_ && link.to ? file_->world().instance(*link.to) : nullptr;
}

bool MissionRoute::torpedo_due() const {
    if (file_) {
        const std::optional<missions::MissionTorpedo>& torpedo = file_->torpedo();
        return torpedo && instance_ && previous_.instance &&
               instance_->id == torpedo->at &&
               previous_.instance->id == torpedo->after;
    }
    return missions::TorpedoRide::due(map_, previous_.map);
}

std::string MissionRoute::map_text(int map) {
    char text[16] = {};
    std::snprintf(text, sizeof(text), "MAP.%03d", map);
    return text;
}

std::string MissionRoute::describe(const retroeng::WorldInstance& instance) {
    const int map = missions::MissionFile::layer_map(instance);
    return instance.id == missions::MissionFile::default_id(map)
               ? map_text(map)
               : map_text(map) + " (instance " + instance.id + ")";
}

}  // namespace skynet::campaign
