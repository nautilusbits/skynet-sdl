#pragma once

// What the map does to the soldier each tick: the water and his breath, the
// radiation, robots that drive into him.

#include <optional>

#include "gameplay/campaign/radiation.h"
#include "world/water/water_breath.h"

namespace retroeng {
class SimRandom;
}

namespace skynet::formats {
class MapFile;
}

namespace skynet::player {
class PlayerController;
}

namespace skynet::campaign {

class MapWorld;
class SessionSounds;
class Soldier;
struct MapState;

class SoldierHazards {
public:
    /// Whether the mission is being played.
    enum class Play { running, stopped };

    /// The breath draws from `random`, the bubbles' places from `cosmetic`.
    SoldierHazards(player::PlayerController& player, Soldier& soldier,
                   MapWorld& world, SessionSounds& sounds,
                   retroeng::SimRandom& random, retroeng::SimRandom& cosmetic);

    water::WaterBreath& breath() noexcept { return breath_; }
    const water::WaterBreath& breath() const noexcept { return breath_; }
    /// The radiation dose a second at the soldier this tick.
    int radiation_dose() const noexcept { return dose_; }

    /// The water's frame before the soldier moves (FUN_00121083 then
    /// FUN_0012ea6b): the surface glides, the breath runs, and the sounds play.
    void water(MapState* state, Play play, float clock, float dt);
    /// One frame of radiation (FUN_0013ba9a): a silent hit, the Geiger sound
    /// and the dose.
    void radiation(const formats::MapFile* map, Play play, float clock,
                   float dt);
    /// A robot that drove into the soldier (or his vehicle) since his last move
    /// lets go of him.
    void free_from_robots();
    /// A robot met on foot hurts (#64), after his move.
    void robot_contact(float clock, float dt);
    /// A map object met on foot hurts by its contact word (#93), after his
    /// move.
    void object_contact(const formats::MapFile* map, float clock, float dt);
    void fall();

private:
    player::PlayerController& player_;
    Soldier& soldier_;
    MapWorld& world_;
    SessionSounds& sounds_;
    retroeng::SimRandom& cosmetic_;
    water::WaterBreath breath_;
    std::optional<Radiation> radiation_;
    const formats::MapFile* radiation_map_ = nullptr;
    int dose_ = 0;
};

}  // namespace skynet::campaign
