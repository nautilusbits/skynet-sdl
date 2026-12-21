#include "gameplay/campaign/map_robots.h"

#include <cstdio>
#include <utility>
#include <vector>

#include "data/game_tables.h"
#include "formats/map_file.h"
#include "gameplay/campaign/map_states.h"
#include "gameplay/campaign/map_world.h"
#include "gameplay/enemies/robot_nav.h"
#include "gameplay/player/player_start.h"
#include "gameplay/weapons/weapon_system.h"
#include "world/visibility/cell_pvs.h"

namespace skynet::campaign {

MapRobots::MapRobots(formats::GameData& data, audio::SoundBank* sounds,
                     MapWorld& world, weapons::WeaponSystem& weapons,
                     retroeng::SimRandom& random,
                     const std::function<void()>& before_change)
    : data_(data),
      sounds_(sounds),
      world_(world),
      weapons_(weapons),
      random_(random),
      before_change_(before_change),
      models_(&data),
      ais_(skynet::data::GameTables::ais()) {}

void MapRobots::place(MapState& state, int number,
                      const retroeng::SimRandom& cosmetic) {
    auto robots = std::make_unique<enemies::Robots>(
        *ais_, models_, world_.world(), &weapons_, 1, &random_);
    robots->sounds = sounds_;
    robots->set_difficulty(difficulty_);
    robots->set_ai(ai_);
    robots->paths = &state.behaviour->paths();
    robots->show_nav = show_nav_;
    robots->cosmetic = cosmetic;
    robots->populate(*state.map);
    robots->retire(std::vector<int>(state.dead.begin(), state.dead.end()));
    robots->shoot_off(state.shot_off);

    behaviour::LevelBehaviour* behaviour = state.behaviour.get();
    MapState* map_state = &state;
    robots->part_lost = [map_state](enemies::Enemy& robot) {
        map_state->shot_off[enemies::Robots::id(robot)] = robot.gone_bits();
    };
    robots->death_act = [behaviour](const enemies::RobotActEvent& e) {
        behaviour->robot_act(e.act, e.marker_offset);
    };
    robots->died = [this, map_state](enemies::Enemy& robot) {
        map_state->dead.insert(robot.marker_offset() >= 0
                                   ? robot.marker_offset()
                                   : robot.spawn_source());
        if (killed) {
            killed();
        }
    };
    robots_ = std::move(robots);
    bake_nav(*state.map, number);
    bake_pvs(*state.map, number);
}

void MapRobots::drop() {
    if (!robots_) {
        return;
    }

    // Frames know robots by id (RobotShot), but every caller changes the
    // map: the host's gate runs before any of its state goes.
    if (before_change_) {
        before_change_();
    }
    release();
}

void MapRobots::release() {
    if (robots_) {
        robots_->detach();
        robots_.reset();
    }
}

void MapRobots::set_difficulty(const enemies::Difficulty& difficulty) {
    difficulty_ = difficulty;
    if (robots_) {
        robots_->set_difficulty(difficulty);
    }
}

void MapRobots::set_ai(enemies::RobotAi ai) {
    ai_ = ai;
    if (robots_) {
        robots_->set_ai(ai);
    }
}

void MapRobots::set_show_nav(bool on) {
    show_nav_ = on;
    if (robots_) {
        robots_->show_nav = on;
    }
}

void MapRobots::bake_nav(const formats::MapFile& map, int number) {
    if (ai_ != enemies::RobotAi::Improved || !robots_ ||
        robots_->nav() != nullptr || world_.level() == nullptr) {
        return;
    }

    // The soldier's start is a spot too: the robots find him from it.
    std::vector<retroeng::Vec3> extra;
    extra.push_back(PlayerStart::find(map, world_.wld()).feet);

    // "skynet-MAP.210" / "shock-MAP.210" (the cache's name).
    char label[32];
    std::snprintf(label, sizeof(label), "%s-MAP.%03d",
                  data_.game() == formats::GameKind::SkyNet ? "skynet"
                                                            : "shock",
                  number);
    robots_->set_nav(enemies::RobotNav::bake(*world_.level(), *robots_, extra,
                                             label, nav_cache_folder_));
}

void MapRobots::bake_pvs(const formats::MapFile& map, int number) {
    // Headless sessions (tests, tools) set no cache and draw nothing.
    if (map.is_outdoor() || nav_cache_folder_.empty() || !robots_ ||
        world_.level() == nullptr) {
        return;
    }

    // "skynet-MAP.214" (the cache's name); the level world counts doors open.
    char label[32];
    std::snprintf(label, sizeof(label), "%s-MAP.%03d",
                  data_.game() == formats::GameKind::SkyNet ? "skynet"
                                                            : "shock",
                  number);
    robots_->set_pvs(
        visibility::CellPvs::get(label, *world_.level(), nav_cache_folder_));
}

}  // namespace skynet::campaign
