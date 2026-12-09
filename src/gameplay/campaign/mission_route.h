#pragma once

// Where the player is among a mission's map instances: the mission file, the
// instance being played and the one he came from. Without a file every map is
// a loose instance, its id the map's number.

#include <memory>
#include <optional>
#include <string>

#include "assets/missions/mission_file.h"
#include "retroeng/core/world_definition.h"

namespace skynet::campaign {

class MissionRoute {
public:
    /// The instance the player came from.
    struct Previous {
        int map = 0;
        std::optional<retroeng::WorldInstance> instance;
    };

    /// The mission file being played (null: loose maps).
    missions::MissionFile* file() const noexcept { return file_.get(); }
    void set_file(std::shared_ptr<missions::MissionFile> file) {
        file_ = std::move(file);
    }

    /// The instance being played (null before the first map).
    const retroeng::WorldInstance* instance() const noexcept {
        return instance_ ? &*instance_ : nullptr;
    }
    int map() const noexcept { return map_; }
    const Previous& previous() const noexcept { return previous_; }
    const retroeng::WorldInstance* previous_instance() const noexcept {
        return previous_.instance ? &*previous_.instance : nullptr;
    }

    /// The player goes to `instance`; the one he leaves is the previous.
    void go(const retroeng::WorldInstance& instance);
    void set_previous(Previous previous) { previous_ = std::move(previous); }
    /// No map yet, as before the first.
    void leave();

    /// The map whose block the current instance draws.
    int block_map() const;
    /// The current instance's song (null: none named; the map's maptype
    /// decides).
    const std::string* music() const;
    /// The current instance's vehicle (null: none named; the mission table
    /// decides).
    std::optional<missions::PlayerMode> vehicle() const;

    /// MAP.`map`'s instance in the mission file, else a loose one (id = the
    /// number).
    retroeng::WorldInstance instance_for(int map) const;
    /// The map an instance id of the current mission (or a loose instance, id =
    /// its number) runs.
    int map_of(const std::string& id) const;
    /// A saved map's instance: the mission file's instance of the id it was
    /// saved under (format 6) when that instance runs the same map, else the
    /// instance the file gives its map number (an older save, or a mission file
    /// changed since).
    retroeng::WorldInstance saved_instance(
        const std::optional<std::string>& id, int map) const;
    /// The instance a link leads to (null: none).
    const retroeng::WorldInstance* target(
        const retroeng::WorldLink& link) const;
    /// The torpedo ride is due on entry: the mission file's (its instance
    /// entered from the named one), or DOS's own test on map numbers for a
    /// loose map.
    bool torpedo_due() const;

    /// "MAP.123", DOS's spelling of a map number.
    static std::string map_text(int map);
    static std::string describe(const retroeng::WorldInstance& instance);

private:
    static retroeng::WorldInstance loose(const std::string& id, int map);

    std::shared_ptr<missions::MissionFile> file_;
    std::optional<retroeng::WorldInstance> instance_;
    Previous previous_;
    int map_ = 0;
};

}  // namespace skynet::campaign
