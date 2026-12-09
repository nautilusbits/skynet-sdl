#pragma once

// What the soldier begins a mission with, and RESTART MISSION gives back.

#include <optional>

#include "formats/game_data.h"
#include "gameplay/weapons/inventory.h"

namespace skynet::campaign {

class Soldier;
class VehicleSaver;
struct SaveGame;

class MissionKit {
public:
    /// What the mission follows.
    enum class After { start, win, restart };

    MissionKit(Soldier& soldier, weapons::Inventory& inventory)
        : soldier_(soldier), inventory_(inventory) {}

    /// The kit and body of a mission (its table row `row`) that begins. A
    /// restart takes the snapshot back; else the snapshot is taken here.
    /// `ride`: the vehicle layer (null: none).
    void begin(After after, formats::GameKind game, int row,
               VehicleSaver* ride);

    /// No mission: a save holds the kit as it is.
    void leave() { kit_.reset(); }

    /// The snapshot in a save (the kit as it is, before any mission began).
    void save(SaveGame& save) const;
    void restore(const SaveGame& save);

private:
    Soldier& soldier_;
    weapons::Inventory& inventory_;
    std::optional<weapons::InventoryState> kit_;
    float health_ = 0.0f;
    float armour_ = 0.0f;
};

}  // namespace skynet::campaign
