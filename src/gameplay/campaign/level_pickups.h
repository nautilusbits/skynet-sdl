#pragma once

// The items lying on the map being played: the map's own and what destroyed
// records dropped; taken by walking up to them.

#include <set>
#include <utility>
#include <vector>

#include "gameplay/campaign/destruction_table.h"
#include "gameplay/campaign/full_pickups.h"
#include "gameplay/campaign/pickup_table.h"
#include "retroeng/core/math.h"

namespace retroeng {
class SimRandom;
}

namespace skynet::audio {
class SoundBank;
}

namespace skynet::behaviour {
struct DestroyEvent;
}

namespace skynet::formats {
class MapFile;
}

namespace skynet::weapons {
class Inventory;
}

namespace skynet::campaign {

class MapWorld;
class SessionReport;
class SessionTexts;
class Soldier;
struct DeathmatchHooks;
struct MapState;

class LevelPickups {
public:
    /// The status lines of an item LEAVE keeps on the ground.
    static constexpr const char* ammo_full = "AMMO FULL";
    static constexpr const char* health_full = "HEALTH FULL";
    static constexpr const char* armour_full = "ARMOR FULL";

    /// Whose items lie there: the map's, or the server's (a deathmatch).
    enum class Items { map, server };

    /// `sounds` may be null; everything outlives the pickups.
    LevelPickups(MapWorld& world, Soldier& soldier,
                 weapons::Inventory& inventory, const SessionTexts& texts,
                 audio::SoundBank* sounds, const SessionReport& report);

    /// The map's items still there. The server's come instead (NETLEVEL.PRS):
    /// the map's own are taken.
    void collect(const formats::MapFile& map, MapState& state, Items items);
    void clear();

    /// A destroyed record's drop (FUN_00124619): one sprite of its destruction
    /// type's list, drawn with `random`, on the ground under it, a pickup when
    /// the item table lists it.
    void drop(const behaviour::DestroyEvent& e,
              const DestructionTable& destruction, retroeng::SimRandom& random,
              MapState* state, Items items, const DeathmatchHooks& hooks);
    /// The items within `eye`'s reach; `full`: what becomes of one that would
    /// give nothing.
    void take(const retroeng::Vec3& eye, MapState& state, FullPickups full);
    /// An item's effect: the pool topped up, health, armour, the weapon owned
    /// and selected, the "PICKED UP" line and its sound; always consumed.
    void apply(const PickupItem& item);

    /// The pickups still lying there: their record and where they stand.
    std::vector<std::pair<int, retroeng::Vec3>> left() const;
    int count() const noexcept { return static_cast<int>(pickups_.size()); }

private:
    /// An item: its foot (`base`) and its record, the point DOS reaches for.
    struct Pickup {
        int offset = 0;
        retroeng::Vec3 base;
        PickupItem item;
        retroeng::Vec3 record;
    };

    /// A drop's record: its foot SpriteRules::indoor_sprite_lift under it, as a map
    /// item's.
    static Pickup drop_pickup(int id, const retroeng::Vec3& at,
                              const PickupItem& item);
    float drop_foot(const retroeng::Vec3& record) const;
    /// LEAVE's line for an item that would give nothing (null: take it). A
    /// weapon is always taken (guns share pools). E.g. full health: a medkit ->
    /// HEALTH FULL; a shotgun with full shells -> taken.
    const char* full_line(const PickupItem& item) const;

    MapWorld& world_;
    Soldier& soldier_;
    weapons::Inventory& inventory_;
    const SessionTexts& texts_;
    audio::SoundBank* sounds_;
    const SessionReport& report_;
    std::vector<Pickup> pickups_;
    // Items LEAVE kept while the eye is in reach: their FULL line already
    // shown.
    std::set<int> left_full_;
};

}  // namespace skynet::campaign
