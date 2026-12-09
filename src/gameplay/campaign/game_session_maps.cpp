// GameSession's maps: entering, leaving, the exits taken.

#include "gameplay/campaign/game_session.h"

#include <map>
#include <utility>

#include "retroeng/core/prof.h"
#include "audio/music_tracks.h"
#include "core/game_zones.h"
#include "gameplay/player/player_start.h"
#include "world/baking/map_block.h"

namespace skynet::campaign {

namespace {

using devtools::GameZones;
using retroeng::Prof;

}  // namespace

bool GameSession::enter_map(int map, int marker_set) {
    return enter(route_.instance_for(map), marker_set, std::nullopt);
}

bool GameSession::enter_instance(const std::string& id, int marker_set) {
    if (mission_file() == nullptr) {
        return false;
    }
    const retroeng::WorldInstance* instance =
        mission_file()->world().instance(id);
    return instance != nullptr && enter(*instance, marker_set, std::nullopt);
}

bool GameSession::reload_map() {
    if (instance() == nullptr || deathmatch_) {
        return false;
    }

    const MissionRoute::Previous previous = route_.previous();
    const std::string id = instance()->id;
    const Placement place{player_.position, player_.yaw, player_.pitch,
                          player_.noclip};
    std::unique_ptr<MapState> old = maps_.take(id);

    if (!enter(*instance(), -1, place)) {
        if (old) {
            maps_.put(id, std::move(old));
        }
        return false;
    }

    route_.set_previous(previous);
    return true;
}

bool GameSession::enter(const retroeng::WorldInstance& target,
                        int marker_set, std::optional<Placement> place) {
    // A copy, as C# passes it: a "back" exit's target is the previous
    // instance, which is overwritten below with the map being left.
    const retroeng::WorldInstance instance = target;
    const auto zone = Prof::zone(GameZones::map_enter);
    const int map = missions::MissionFile::layer_map(instance);
    // Every reader of the map from here (level, block, collision, robots)
    // sees this layer.
    data_->use_layer(map, instance.layer);
    std::optional<formats::MapFile> parsed;
    {
        const auto parse = Prof::zone(GameZones::map_parse);
        parsed = data_->load_map(map);
    }
    if (!parsed) {
        report_.log(MissionRoute::map_text(map) +
                    " is not in the data: the exit is refused");
        return false;
    }

    if (before_change) {
        before_change();
    }

    leave_map();
    route_.go(instance);
    const bool fresh = enter_state(std::move(*parsed));
    MapState& state = *maps_.current();
    build_world(state);

    robots_.drop();
    // An arena's only opponents are the other players.
    if (!deathmatch_) {
        const auto place_zone = Prof::zone(GameZones::robots_place);
        robots_.place(state, map, cosmetic_);
    }
    torpedo_ = route_.torpedo_due() ? std::make_unique<missions::TorpedoRide>()
                                    : nullptr;

    place_player(state, marker_set, place);
    hazards_.breath().reset();
    hit_flash_.reset();
    moon_.reset(NightMoon::sky_of(map, *state.map));
    start_behaviour(state, fresh);
    sounds_.start_sprite_loops(*state.map);

    sounds_.body().enter(audio::MusicTracks::map_type_of(*state.map));
    weapons_.metal_world = sounds_.body().surface() == audio::PlayerSounds::metal;

    {
        const auto pickups_zone = Prof::zone(GameZones::pickups_place);
        level_targets_.add(*state.map, *state.behaviour);
        pickups_.collect(*state.map, state, items());
    }

    maps_entered_++;
    entered_line_ = locations_.entered_line(map);
    report_.log(
        "enter " + MissionRoute::describe(instance) +
        (marker_set >= 0 ? " at marker set " + std::to_string(marker_set) : "") +
        (fresh ? "" : " (state kept)") + "; " +
        std::to_string(level_targets_.count()) + " breakables, " +
        std::to_string(pickups_.count()) + " pickups");
    if (listener() != nullptr) {
        listener()->map_entered(*this);
    }
    return true;
}

bool GameSession::enter_state(formats::MapFile parsed) {
    {
        const auto zone = Prof::zone(GameZones::terrain);
        world_.load_terrain(*data_, parsed, map_number());
    }

    // Explosions stay over the terrain outdoors (height_at takes DOS z,
    // world -z).
    weapons_.ground = nullptr;
    if (const formats::WldTerrain* ground = wld()) {
        weapons_.ground = [ground](float x, float z) {
            return static_cast<float>(ground->height_at(x, -z));
        };
    }

    const std::string& id = instance()->id;
    if (MapState* kept = maps_.find(id)) {
        maps_.set_current(*kept);
        return false;
    }
    const auto zone = Prof::zone(GameZones::behaviour_build);
    maps_.set_current(maps_.add(
        id, std::make_shared<formats::MapFile>(std::move(parsed))));
    return true;
}

void GameSession::build_world(const MapState& state) {
    const auto zone = Prof::zone(GameZones::collision_build);
    const std::shared_ptr<const baking::MapBlock> block =
        blocks ? blocks(route_.block_map()) : nullptr;
    world_.build(*data_, state, block.get());
}

void GameSession::place_player(const MapState& state, int marker_set,
                               const std::optional<Placement>& place) {
    if (place) {
        player_.spawn(place->feet, place->yaw);
        player_.pitch = place->pitch;
        player_.noclip = place->noclip;
    } else {
        PlayerStartPosition start =
            PlayerStart::find(*state.map, wld(), marker_set);
        const bool foot = arrival_mode() == missions::VehicleMode::Foot;
        if (foot) {
            start.feet =
                PlayerStart::raise(world(), player_.body(), start.feet);
        }
        start.feet = PlayerStart::clear(world(), player_.body(), start.feet);
        // On foot DOS stands him on the floor (FUN_0012c02f); a vehicle
        // keeps the marker's height (its own init).
        if (foot) {
            start.feet =
                PlayerStart::ground(world(), player_.body(), start.feet);
        }
        player_.spawn(start.feet, start.yaw);
        player_.noclip = false;
    }

    player_.fall_damage = 0.0f;
    player_.water_surface = state.water
                                ? std::optional<float>(state.water->surface())
                                : std::nullopt;
}

missions::VehicleMode GameSession::arrival_mode() const {
    // As VehicleRig::map_entered picks it: the route's vehicle, else the
    // mission table's.
    if (const std::optional<missions::PlayerMode> named = route_.vehicle()) {
        return missions::VehicleModes::from(*named);
    }

    return missions::VehicleModes::for_mission(
        data_->game(), mission_ ? &*mission_ : nullptr, map_number());
}

void GameSession::start_behaviour(MapState& state, bool fresh) {
    const auto zone = Prof::zone(GameZones::behaviour_start);
    if (fresh) {
        state.behaviour->start(player_.position, player_.eye_position());
        return;
    }

    // The latch of the exit taken out of it.
    state.behaviour->exit_refused();
    state.behaviour->arm(player_.position, player_.eye_position());
    for (const auto& entry : state.loops) {
        sounds_.start_loop(entry.first, entry.second.id, entry.second.at);
    }
}

void GameSession::leave_map() {
    // DOS forgets the automap with the map.
    automap_seen_.clear();

    sounds_.stop_loops();
    level_targets_.clear();
    pickups_.clear();
    weapons_.clear();
    (void)bridge_.take_exit();
}

void GameSession::take_exit(const behaviour::ExitRequest& exit) {
    const retroeng::WorldLink* link =
        instance() != nullptr && mission_file() != nullptr
            ? mission_file()->world().link(instance()->id, exit.source)
            : nullptr;
    if (link != nullptr) {
        const retroeng::WorldInstance* to = route_.target(*link);
        report_.log("exit " + MissionRoute::describe(*instance()) + " -> " +
                    (to != nullptr ? MissionRoute::describe(*to) : "?") +
                    " (marker set " + std::to_string(link->arrival) + ")");
        if (to == nullptr || !enter(*to, link->arrival, std::nullopt)) {
            if (behaviour()) {
                behaviour()->exit_refused();
            }
        }
        return;
    }

    const int target = exit.back() ? previous_map() : exit.target_map;
    report_.log("exit " + MissionRoute::map_text(map_number()) + " -> " +
                (target > 0 ? MissionRoute::map_text(target) : "?") +
                " (marker set " + std::to_string(exit.marker_set) + ")");
    if (target <= 0 || !enter_map(target, exit.marker_set)) {
        if (behaviour()) {
            behaviour()->exit_refused();
        }
    }
}

void GameSession::reset_level(const behaviour::BehaviourSnapshot& start,
                              const std::map<int, SessionLoop>& loops) {
    MapState* state = maps_.current();
    if (state == nullptr || state->map == nullptr) {
        return;
    }

    sounds_.stop_loops();
    state->loops.clear();
    level_targets_.clear();
    weapons_.clear();

    state->behaviour->reset_to(start);
    level_targets_.add(*state->map, *state->behaviour);
    for (const auto& entry : loops) {
        state->loops[entry.first] = entry.second;
        sounds_.start_loop(entry.first, entry.second.id, entry.second.at);
    }

    sounds_.start_sprite_loops(*state->map);
    report_.log("level reset to its start");
}

}  // namespace skynet::campaign
