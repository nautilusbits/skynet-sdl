#pragma once

// The maps of a mission visited so far: each instance's state - the live
// LevelBehaviour itself (states, movers, wrecks, spent cues), the pickups taken
// and the robots killed - is kept for the rest of the mission and put back on
// re-entry (DOS's Mst overlay). A restart or a new mission drops it all.

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "formats/transfrm_prs.h"
#include "retroeng/core/math.h"
#include "world/behaviour/level_behaviour.h"
#include "world/dropped_sprite.h"
#include "world/water/water_level.h"

namespace retroeng {
class SimRandom;
}

namespace skynet::behaviour {
class BehaviourListener;
class MissionProgress;
}  // namespace skynet::behaviour

namespace skynet::formats {
class GameData;
class MapFile;
}  // namespace skynet::formats

namespace skynet::campaign {

class MissionRoute;
struct SavedMap;

/// An ambient loop running on a map (source record -> sound and place).
struct SessionLoop {
    int id = 0;
    retroeng::Vec3 at{};

    bool operator==(const SessionLoop& other) const {
        return id == other.id && at == other.at;
    }
    bool operator!=(const SessionLoop& other) const { return !(*this == other); }
};

struct MapState {
    /// The parsed map the behaviour reads; owned because a visited map's
    /// behaviour outlives the parse that entered it.
    std::shared_ptr<formats::MapFile> map;
    std::unique_ptr<behaviour::LevelBehaviour> behaviour;
    /// The map's water surface (marker 103/104), moved by acts 0xD6-0xDA.
    std::optional<water::WaterLevel> water;
    std::set<int> taken;
    std::set<int> dead;
    /// The robots with segments shot off, by the same id: their shot-off
    /// bits (issue #58).
    std::map<int, std::uint64_t> shot_off;
    /// The ambient loops running when the map was left, to start again on
    /// re-entry.
    std::map<int, SessionLoop> loops;
    /// What destroyed records left here and is still lying (ids -1, -2...).
    std::vector<DroppedSprite> drops;
    int next_drop = -1;

    /// What a destroyed record left: on the ground until it is taken.
    DroppedSprite add_drop(int sprite, const retroeng::Vec3& at);
    void remove_drop(int id);
};

class MapStates {
public:
    /// Each map's behaviour shares the mission's counter, one listener and one
    /// generator; all outlive the states.
    MapStates(const formats::GameData& data,
              behaviour::MissionProgress& progress,
              behaviour::BehaviourListener& listener,
              retroeng::SimRandom& random);

    /// The map being played (null before the first).
    MapState* current() noexcept { return current_; }
    const MapState* current() const noexcept { return current_; }
    void set_current(MapState& state) noexcept { current_ = &state; }
    behaviour::LevelBehaviour* behaviour() const noexcept {
        return current_ != nullptr ? current_->behaviour.get() : nullptr;
    }
    /// The current map as parsed (null before the first).
    const formats::MapFile* map_file() const noexcept {
        return current_ != nullptr ? current_->map.get() : nullptr;
    }

    /// The state kept under an instance id (null: never visited).
    MapState* find(const std::string& id);
    /// A fresh state under `id`.
    MapState& add(const std::string& id,
                  std::shared_ptr<formats::MapFile> map);
    /// A saved one.
    void restore(const std::string& id,
                 std::shared_ptr<formats::MapFile> map, const SavedMap& saved);
    /// The state out of the keeping (null: none), and back.
    std::unique_ptr<MapState> take(const std::string& id);
    void put(const std::string& id, std::unique_ptr<MapState> state);
    /// Forgets them all.
    void clear();

    /// Every visited map, by map number then id.
    std::vector<SavedMap> save(const MissionRoute& route) const;

private:
    std::unique_ptr<MapState> make(std::shared_ptr<formats::MapFile> map);

    formats::TransfrmPrs transfrm_;
    behaviour::MissionProgress& progress_;
    behaviour::BehaviourListener& listener_;
    retroeng::SimRandom& random_;
    std::map<std::string, std::unique_ptr<MapState>> maps_;
    MapState* current_ = nullptr;
};

}  // namespace skynet::campaign
