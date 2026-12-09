#include "gameplay/campaign/level_pickups.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <string>

#include "audio/sound_bank.h"
#include "formats/map_file.h"
#include "gameplay/campaign/deathmatch_hooks.h"
#include "gameplay/campaign/map_states.h"
#include "gameplay/campaign/map_world.h"
#include "gameplay/campaign/session_report.h"
#include "gameplay/campaign/session_texts.h"
#include "gameplay/campaign/soldier.h"
#include "gameplay/weapons/inventory.h"
#include "world/behaviour/behaviour_events.h"
#include "world/collision/sprite_floor.h"
#include "world/sprite_rules.h"

namespace skynet::campaign {

namespace {

/// The floor window of a drop (FUN_00124619): how far over and under the
/// record.
constexpr float drop_above = 20.0f;
constexpr float drop_reach = 160.0f;
/// How far over the floor a drop's picture stands (DOS: its centre half its
/// height + 2 over it).
constexpr float drop_gap = 2.0f;

/// A position as the log prints it (C# "{x:0}").
std::string round_text(float value) {
    return std::to_string(static_cast<long long>(std::lround(value)));
}

}  // namespace

LevelPickups::LevelPickups(MapWorld& world, Soldier& soldier,
                           weapons::Inventory& inventory,
                           const SessionTexts& texts, audio::SoundBank* sounds,
                           const SessionReport& report)
    : world_(world),
      soldier_(soldier),
      inventory_(inventory),
      texts_(texts),
      sounds_(sounds),
      report_(report) {}

void LevelPickups::collect(const formats::MapFile& map, MapState& state,
                           Items items) {
    const std::shared_ptr<const std::map<int, PickupItem>> table =
        PickupTable::items();
    for (const formats::MapEntity& entity : map.entities()) {
        if (entity.variant() != formats::MapEntityVariant::Sprite ||
            entity.is_marker() || entity.marker_type != -1 ||
            state.taken.find(entity.file_offset) != state.taken.end()) {
            continue;
        }
        const auto item = table->find(entity.sprite_index);
        if (item == table->end()) {
            continue;
        }

        if (items == Items::server) {
            // The server's items (NETLEVEL.PRS) instead: the map's own are
            // hidden, as the Godot port leaves them out of an arena.
            state.taken.insert(entity.file_offset);
            continue;
        }

        // Where Level draws its foot.
        const float y =
            SpriteRules::foot(entity, world_.wld(), &world_.world());
        const float x = static_cast<float>(entity.x);
        const float z = -static_cast<float>(entity.z);
        pickups_.push_back(Pickup{entity.file_offset, retroeng::Vec3{x, y, z},
                                  item->second,
                                  retroeng::Vec3{x, -static_cast<float>(entity.y),
                                                 z}});
    }

    for (const DroppedSprite& drop : state.drops) {
        const auto item = table->find(drop.sprite);
        if (item != table->end()) {
            pickups_.push_back(drop_pickup(drop.id, drop.at, item->second));
        }
    }
}

void LevelPickups::clear() {
    pickups_.clear();
    left_full_.clear();
}

LevelPickups::Pickup LevelPickups::drop_pickup(int id, const retroeng::Vec3& at,
                                               const PickupItem& item) {
    return Pickup{id, at, item,
                  at + retroeng::Vec3{0.0f, SpriteRules::indoor_sprite_lift, 0.0f}};
}

// Where a drop stands (FUN_00124619 -> probe 0x138d00): the highest mesh top
// from drop_above over the record to drop_reach under it, or outdoors the
// ground when higher; the picture drop_gap over it. A floor outside that
// window leaves the record's height (issue #27: the drop hung at the crate's
// centre).
float LevelPickups::drop_foot(const retroeng::Vec3& record) const {
    float floor = collision::SpriteFloor::below(world_.world(), record,
                                                collision::FloorFaces::Meshes,
                                                drop_above, drop_reach)
                      .value_or(-std::numeric_limits<float>::infinity());
    if (const formats::WldTerrain* wld = world_.wld()) {
        floor = std::max(floor, static_cast<float>(
                                    wld->height_at(record.x, -record.z)));
    }

    if (floor < record.y - drop_reach || floor > record.y + drop_above) {
        return record.y;
    }
    return floor + drop_gap;
}

void LevelPickups::drop(const behaviour::DestroyEvent& e,
                        const DestructionTable& destruction,
                        retroeng::SimRandom& random, MapState* state,
                        Items items, const DeathmatchHooks& hooks) {
    const int sprite =
        state != nullptr ? destruction.pick_drop(e.destroy_type, random) : -1;
    if (state == nullptr || sprite < 0) {
        return;
    }

    const retroeng::Vec3 at{e.position.x, drop_foot(e.position), e.position.z};
    const std::shared_ptr<const std::map<int, PickupItem>> table =
        PickupTable::items();
    const auto item = table->find(sprite);
    if (items == Items::server && item != table->end()) {
        // An arena's items are the server's: the host's drop becomes one of
        // them, a client's none.
        if (hooks.drop) {
            hooks.drop(sprite, at);
        }
        return;
    }

    const DroppedSprite dropped = state->add_drop(sprite, at);
    if (item != table->end()) {
        pickups_.push_back(drop_pickup(dropped.id, dropped.at, item->second));
    }

    report_.log("drop: sprite " + std::to_string(sprite >> 7) + "/" +
                std::to_string(sprite & 0x7F) + " at " +
                round_text(dropped.at.x) + "," + round_text(dropped.at.y) +
                "," + round_text(dropped.at.z));
}

void LevelPickups::take(const retroeng::Vec3& eye, MapState& state,
                        FullPickups full) {
    for (int i = static_cast<int>(pickups_.size()) - 1; i >= 0; --i) {
        // A copy: the erase below moves the vector's items.
        const Pickup pickup = pickups_[static_cast<std::size_t>(i)];
        if (retroeng::distance(eye, pickup.record) > PickupTable::grab_reach) {
            left_full_.erase(pickup.offset);
            continue;
        }

        // LEAVE: an item that gives nothing stays; its line shows once a
        // visit, not every tick.
        const char* line =
            full == FullPickups::Leave ? full_line(pickup.item) : nullptr;
        if (line != nullptr) {
            if (left_full_.insert(pickup.offset).second) {
                report_.status(line);
            }
            continue;
        }

        pickups_.erase(pickups_.begin() + i);
        if (pickup.offset < 0) {
            state.remove_drop(pickup.offset);
        } else {
            state.taken.insert(pickup.offset);
        }

        apply(pickup.item);
    }
}

const char* LevelPickups::full_line(const PickupItem& item) const {
    if (item.weapon >= 0) {
        return nullptr;
    }

    const bool ammo = item.pool >= 0 && item.amount > 0;
    if (ammo && !inventory_.pool_full(item.pool)) {
        return nullptr;
    }
    if (item.heal_percent > 0 && soldier_.health < Soldier::max_health) {
        return nullptr;
    }
    if (item.armour > 0 && soldier_.armour < Soldier::max_armour) {
        return nullptr;
    }

    if (ammo) {
        return ammo_full;
    }
    if (item.heal_percent > 0) {
        return health_full;
    }
    return item.armour > 0 ? armour_full : nullptr;
}

void LevelPickups::apply(const PickupItem& item) {
    if (item.pool >= 0 && item.amount > 0) {
        inventory_.add_ammo(item.pool, item.amount);
    }
    if (item.heal_percent > 0) {
        soldier_.heal_percent(item.heal_percent);
    }
    if (item.armour > 0) {
        soldier_.add_armour(static_cast<float>(item.armour) / 65536.0f);
    }
    // The weapon owned and selected when new (0x11d970).
    if (item.weapon >= 0 && !inventory_.owns(item.weapon)) {
        inventory_.grant(item.weapon);
        inventory_.select(item.weapon);
    }

    const std::string text = texts_.text(item.message_key, item.message_key);
    if (sounds_ != nullptr) {
        sounds_->play_2d(PickupTable::sound, -4.0f);
    }
    report_.log("pickup: " + text);
    report_.status(text);
}

std::vector<std::pair<int, retroeng::Vec3>> LevelPickups::left() const {
    std::vector<std::pair<int, retroeng::Vec3>> left;
    left.reserve(pickups_.size());
    for (const Pickup& pickup : pickups_) {
        left.emplace_back(pickup.offset, pickup.base);
    }
    return left;
}

}  // namespace skynet::campaign
