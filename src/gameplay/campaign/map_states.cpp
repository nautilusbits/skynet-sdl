#include "gameplay/campaign/map_states.h"

#include <algorithm>

#include "formats/game_data.h"
#include "formats/map_file.h"
#include "gameplay/campaign/mission_route.h"
#include "gameplay/campaign/save_game.h"
#include "world/behaviour/behaviour_events.h"
#include "world/behaviour/behaviour_model.h"
#include "world/behaviour/mission_progress.h"

namespace skynet::campaign {

DroppedSprite MapState::add_drop(int sprite, const retroeng::Vec3& at) {
    const DroppedSprite dropped{next_drop--, sprite, at};
    drops.push_back(dropped);
    return dropped;
}

void MapState::remove_drop(int id) {
    drops.erase(std::remove_if(drops.begin(), drops.end(),
                               [id](const DroppedSprite& drop) {
                                   return drop.id == id;
                               }),
                drops.end());
}

MapStates::MapStates(const formats::GameData& data,
                     behaviour::MissionProgress& progress,
                     behaviour::BehaviourListener& listener,
                     retroeng::SimRandom& random)
    : transfrm_(behaviour::BehaviourModel::load_transfrm(data)),
      progress_(progress),
      listener_(listener),
      random_(random) {}

MapState* MapStates::find(const std::string& id) {
    const auto found = maps_.find(id);
    return found != maps_.end() ? found->second.get() : nullptr;
}

std::unique_ptr<MapState> MapStates::make(
    std::shared_ptr<formats::MapFile> map) {
    auto made = std::make_unique<MapState>();
    made->map = std::move(map);
    made->behaviour = std::make_unique<behaviour::LevelBehaviour>(
        *made->map, transfrm_, progress_, &listener_, 1, &random_);
    made->water = water::WaterLevel::find(*made->map);
    return made;
}

MapState& MapStates::add(const std::string& id,
                         std::shared_ptr<formats::MapFile> map) {
    std::unique_ptr<MapState> made = make(std::move(map));
    MapState& state = *made;
    maps_[id] = std::move(made);
    return state;
}

void MapStates::restore(const std::string& id,
                        std::shared_ptr<formats::MapFile> map,
                        const SavedMap& saved) {
    std::unique_ptr<MapState> state = make(std::move(map));
    state->behaviour->restore(saved.behaviour);
    state->taken.insert(saved.taken.begin(), saved.taken.end());
    state->dead.insert(saved.dead.begin(), saved.dead.end());
    for (const SavedShotOff& off : saved.shot_off) {
        state->shot_off[off.robot] = off.gone;
    }
    for (const SavedLoop& loop : saved.loops) {
        state->loops[loop.source] = SessionLoop{loop.sound, loop.at};
    }

    state->drops = saved.drops;
    int next = -1;
    if (!saved.drops.empty()) {
        int lowest = saved.drops.front().id;
        for (const DroppedSprite& drop : saved.drops) {
            lowest = std::min(lowest, drop.id);
        }
        next = lowest - 1;
    }
    state->next_drop = std::min(saved.next_drop, next);
    maps_[id] = std::move(state);
}

std::unique_ptr<MapState> MapStates::take(const std::string& id) {
    const auto found = maps_.find(id);
    if (found == maps_.end()) {
        return nullptr;
    }

    std::unique_ptr<MapState> state = std::move(found->second);
    maps_.erase(found);
    return state;
}

void MapStates::put(const std::string& id, std::unique_ptr<MapState> state) {
    maps_[id] = std::move(state);
}

void MapStates::clear() {
    maps_.clear();
    current_ = nullptr;
}

std::vector<SavedMap> MapStates::save(const MissionRoute& route) const {
    std::vector<std::pair<std::string, const MapState*>> ordered;
    ordered.reserve(maps_.size());
    for (const auto& entry : maps_) {
        ordered.emplace_back(entry.first, entry.second.get());
    }
    std::sort(ordered.begin(), ordered.end(),
              [&route](const std::pair<std::string, const MapState*>& a,
                       const std::pair<std::string, const MapState*>& b) {
                  const int map_a = route.map_of(a.first);
                  const int map_b = route.map_of(b.first);
                  if (map_a != map_b) {
                      return map_a < map_b;
                  }
                  return a.first < b.first;
              });

    std::vector<SavedMap> saved;
    for (const auto& entry : ordered) {
        const std::string& id = entry.first;
        const MapState& state = *entry.second;
        SavedMap map;
        map.map = route.map_of(id);
        map.behaviour = state.behaviour->snapshot();
        map.taken.assign(state.taken.begin(), state.taken.end());
        map.dead.assign(state.dead.begin(), state.dead.end());
        for (const auto& loop : state.loops) {
            map.loops.push_back(
                SavedLoop{loop.first, loop.second.id, loop.second.at});
        }
        map.drops = state.drops;
        map.next_drop = state.next_drop;
        map.instance = id;
        for (const auto& off : state.shot_off) {
            map.shot_off.push_back(SavedShotOff{off.first, off.second});
        }
        saved.push_back(std::move(map));
    }
    return saved;
}

}  // namespace skynet::campaign
