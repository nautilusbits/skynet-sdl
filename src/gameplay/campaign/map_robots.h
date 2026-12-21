#pragma once

// The robots of the map being played: placed on entry less the ones killed on
// an earlier visit, with the settings that follow them from map to map.

#include <functional>
#include <memory>
#include <string>

#include "formats/ais_data.h"
#include "formats/game_data.h"
#include "gameplay/enemies/difficulty.h"
#include "gameplay/enemies/enemy_models.h"
#include "gameplay/enemies/robot_ai.h"
#include "gameplay/enemies/robots.h"

namespace retroeng {
class SimRandom;
}

namespace skynet::audio {
class SoundBank;
}

namespace skynet::formats {
class MapFile;
}

namespace skynet::weapons {
class WeaponSystem;
}

namespace skynet::campaign {

class MapWorld;
struct MapState;

class MapRobots {
public:
    /// `before_change` (null: none) runs before robots go; everything outlives
    /// the robots. `sounds` may be null.
    MapRobots(formats::GameData& data, audio::SoundBank* sounds,
              MapWorld& world, weapons::WeaponSystem& weapons,
              retroeng::SimRandom& random,
              const std::function<void()>& before_change);

    /// A robot died (statistics).
    std::function<void()> killed;

    /// The current map's robots (null: no map yet, or a deathmatch).
    enemies::Robots* get() noexcept { return robots_.get(); }
    const enemies::Robots* get() const noexcept { return robots_.get(); }

    /// MAP.`number`'s robots, less the ones killed on an earlier visit in this
    /// mission; a death raises its marker's act in the behaviour and is kept
    /// with the map. They draw looks and sounds from a copy of `cosmetic`.
    void place(MapState& state, int number,
               const retroeng::SimRandom& cosmetic);
    /// Lets the map's robots go, telling the host first (before_change): each
    /// caller changes the map.
    void drop();
    /// The same, unannounced.
    void release();

    const enemies::Difficulty& difficulty() const noexcept { return difficulty_; }
    void set_difficulty(const enemies::Difficulty& difficulty);
    enemies::RobotAi ai() const noexcept { return ai_; }
    void set_ai(enemies::RobotAi ai);
    bool show_nav() const noexcept { return show_nav_; }
    void set_show_nav(bool on);
    const std::string& nav_cache_folder() const noexcept {
        return nav_cache_folder_;
    }
    void set_nav_cache_folder(std::string folder) {
        nav_cache_folder_ = std::move(folder);
    }

    /// The walkers' nav meshes, once, when IMPROVED plays (CLASSIC never builds
    /// them).
    void bake_nav(const formats::MapFile& map, int number);

    /// The cell PVS of an indoor map, for the renderer's robot culling; kept
    /// beside the nav bakes, none without their folder.
    void bake_pvs(const formats::MapFile& map, int number);

private:
    formats::GameData& data_;
    audio::SoundBank* sounds_;
    MapWorld& world_;
    weapons::WeaponSystem& weapons_;
    retroeng::SimRandom& random_;
    const std::function<void()>& before_change_;
    enemies::EnemyModels models_;
    std::shared_ptr<const formats::AisData> ais_;
    enemies::Difficulty difficulty_ = enemies::Difficulty::medium;
    enemies::RobotAi ai_ = enemies::RobotAi::Classic;
    /// Where a nav bake is kept (NavCache); empty: never cached.
    std::string nav_cache_folder_;
    /// Console `navmesh on` (carried to every map's robots).
    bool show_nav_ = false;
    std::unique_ptr<enemies::Robots> robots_;
};

}  // namespace skynet::campaign
