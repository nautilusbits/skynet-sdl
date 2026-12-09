#include "net/dm_items.h"

#include <cmath>
#include <memory>

#include "audio/sound_bank.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/pickup_table.h"
#include "gameplay/player/player_controller.h"

namespace skynet::net {

using retroeng::Vec2;
using retroeng::Vec3;

const std::vector<DroppedSprite>& DmItems::lying() {
    if (dirty_) {
        dirty_ = false;
        lying_.clear();
        for (const auto& [key, pickup] : link_.pickups()) {
            if (!pickup.taken) {
                lying_.push_back(
                    DroppedSprite{key, pickup.sprite, pickup.position});
            }
        }
    }
    return lying_;
}

void DmItems::ask(double now) {
    const Vec3 feet = session_.player().position;
    for (const auto& [key, item] : link_.pickups()) {
        if (item.taken) {
            continue;
        }
        const Vec3 delta = feet - item.position;
        if (Vec2{delta.x, delta.z}.length() >
                campaign::PickupTable::grab_across ||
            std::abs(delta.y) > campaign::PickupTable::grab_vertical) {
            continue;
        }
        const auto asked = asked_.find(key);
        if (asked != asked_.end() && now < asked->second) {
            continue;
        }
        asked_[key] = now + ask_every;
        link_.request_pickup(key);
    }
}

void DmItems::taken(int key, int by, Others others) {
    changed();
    const auto found = link_.pickups().find(key);
    if (found == link_.pickups().end()) {
        return;
    }

    if (by == link_.local_id()) {
        const std::shared_ptr<const std::map<int, campaign::PickupItem>> items =
            campaign::PickupTable::items();
        const auto effect = items->find(found->second.sprite);
        if (effect != items->end()) {
            campaign::PickupItem item = effect->second;
            item.heal_percent = 0;
            item.armour = 0;
            session_.apply(item);
        }
    } else if (others == Others::Heard && session_.sounds() != nullptr) {
        session_.sounds()->play_3d(campaign::PickupTable::sound,
                                   found->second.position, -10.0f);
    }
}

}  // namespace skynet::net
