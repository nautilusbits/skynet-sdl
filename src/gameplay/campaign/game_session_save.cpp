// GameSession's saves: the game as it stands into a SaveGame, and back.

#include "gameplay/campaign/game_session.h"

#include <chrono>
#include <map>
#include <stdexcept>
#include <utility>

#include "retroeng/core/prof.h"
#include "core/game_zones.h"

namespace skynet::campaign {

bool GameSession::can_save() const {
    return end_.playing() && map_file() != nullptr &&
           !bridge_.exit_pending() && !deathmatch_ && !riding() &&
           soldier_.alive();
}

SaveGame GameSession::capture(std::int64_t when_ticks) {
    const auto zone = retroeng::Prof::zone(devtools::GameZones::capture);
    if (!can_save()) {
        throw std::logic_error("the game cannot be saved now");
    }

    SaveGame save;
    save.game = data_->game();
    save.mission = mission_ ? mission_->number : 0;
    save.map = map_number();
    save.previous_map = previous_map();
    save.feet = player_.position;
    save.yaw = player_.yaw;
    save.pitch = player_.pitch;
    save.noclip = player_.noclip;
    const std::optional<SavedVehicle> ride = ride_ ? ride_->save() : std::nullopt;
    save.vehicle = ride ? ride->mode : missions::PlayerMode::Foot;
    save.health = soldier_.health;
    save.armour = soldier_.armour;
    save.kit = weapons_.inventory().save();
    kit_.save(save);

    save.progress = progress_.snapshot();
    save.complete_in = end_.complete_in(clock_);
    save.maps = maps_.save(route_);
    save.robots = robots() ? robots()->snapshot()
                           : std::vector<enemies::RobotSnapshot>{};
    save.saved = when_ticks;
    save.ride = ride;
    save.stats = stats_.save();
    save.pilot = pilot_;
    save.instance = instance() != nullptr
                        ? std::optional<std::string>(instance()->id)
                        : std::nullopt;
    save.previous_instance =
        route_.previous_instance() != nullptr
            ? std::optional<std::string>(route_.previous_instance()->id)
            : std::nullopt;
    save.random_state = random_.state();
    save.seen = automap_seen_.save();
    save.trail = robots() ? robots()->save_trail() : std::nullopt;
    return save;
}

SaveGame GameSession::capture() {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    const std::int64_t hundred_ns =
        std::chrono::duration_cast<std::chrono::nanoseconds>(now).count() / 100;
    return capture(unix_epoch_ticks + hundred_ns);
}

void GameSession::load(const SaveGame& save) {
    const auto zone = retroeng::Prof::zone(devtools::GameZones::restore);
    if (save.game != data_->game()) {
        throw SaveFormatException(
            "the save is from " + missions::MissionFile::game_name(save.game) +
            ", the data is " + missions::MissionFile::game_name(data_->game()));
    }

    std::optional<missions::Mission> mission;
    if (save.mission > 0) {
        mission = table_.by_number(save.mission);
        if (!mission) {
            throw SaveFormatException("no mission " +
                                      std::to_string(save.mission) +
                                      " in the table");
        }
    }

    std::map<int, std::shared_ptr<formats::MapFile>> files;
    for (const SavedMap& saved : save.maps) {
        std::optional<formats::MapFile> map = data_->load_map(saved.map);
        if (!map) {
            throw SaveFormatException(MissionRoute::map_text(saved.map) +
                                      " is not in the data");
        }
        files[saved.map] =
            std::make_shared<formats::MapFile>(std::move(*map));
    }

    if (files.find(save.map) == files.end()) {
        throw SaveFormatException(
            "the save holds no state for its own map " +
            MissionRoute::map_text(save.map));
    }

    std::shared_ptr<missions::MissionFile> file =
        mission ? library_.file(*mission) : nullptr;

    leave_map();
    robots_.drop();
    // A save is always a campaign game (can_save() is false in a deathmatch):
    // a load after one leaves deathmatch mode and takes DIFFICULTY back.
    deathmatch_ = false;
    set_difficulty(difficulty());
    mission_ = mission;
    set_mission_file(std::move(file));
    progress_.restore(save.progress);
    reset_clock();
    end_.restore(save.complete_in, clock_);
    restore_maps(save, files);

    weapons_.inventory().restore(save.kit);
    soldier_.health = save.health;
    soldier_.armour = save.armour;
    kit_.restore(save);
    if (save.pilot) {
        pilot_ = *save.pilot;
    }

    if (save.stats) {
        stats_.restore(*save.stats);
    } else {
        // An older save: a fresh row for its mission; the career is unknown.
        stats_.new_game();
        stats_.begin(mission ? table_.index_of(*mission) : -1, false);
    }

    restore_place(save);

    if (robots() && !robots()->restore(save.robots)) {
        report_.log("load: the robots do not match the map; they start afresh");
    }
    if (robots()) {
        robots()->restore_trail(save.trail);
    }

    // Last: the generator stands where the saved game's stood, whatever the
    // entry drew.
    if (save.random_state) {
        random_.set_state(*save.random_state);
    }

    // The automap's seen set is the saved one (an older save marked nothing).
    automap_seen_.restore(save.seen);
}

void GameSession::restore_maps(
    const SaveGame& save,
    const std::map<int, std::shared_ptr<formats::MapFile>>& files) {
    maps_.clear();
    for (const SavedMap& saved : save.maps) {
        const retroeng::WorldInstance at =
            route_.saved_instance(saved.instance, saved.map);
        maps_.restore(at.id, files.at(saved.map), saved);
    }
}

void GameSession::restore_place(const SaveGame& save) {
    route_.leave();
    report_.log("load: mission " + std::to_string(save.mission) + ", " +
                MissionRoute::map_text(save.map) + ", " +
                std::to_string(save.maps.size()) + " maps, " +
                std::to_string(progress_.left()) + " objectives left");
    enter(route_.saved_instance(save.instance, save.map), -1,
          Placement{save.feet, save.yaw, save.pitch, save.noclip});
    route_.set_previous(
        {save.previous_map,
         save.previous_map > 0
             ? std::optional<retroeng::WorldInstance>(route_.saved_instance(
                   save.previous_instance, save.previous_map))
             : std::nullopt});

    torpedo_.reset();
    if (save.ride) {
        // The map's entry gave a fresh ride from the mission table (its seat
        // levelled the view); the saved one replaces it.
        player_.pitch = save.pitch;
        if (ride_) {
            ride_->restore(*save.ride);
        }
    }
}

}  // namespace skynet::campaign
