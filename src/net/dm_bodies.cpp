#include "net/dm_bodies.h"

#include <string>
#include <utility>

#include "gameplay/campaign/game_session.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/weapons/weapon_system.h"
#include "net/body_block.h"
#include "net/dm_avatar_table.h"
#include "net/dm_protocol.h"
#include "world/missions/vehicle_mode.h"

namespace skynet::net {

using missions::VehicleMode;
using retroeng::Vec3;

DmBodies::DmBodies(campaign::GameSession& session, const DmLink& link, Hit hit)
    : session_(session), link_(link), hit_(std::move(hit)) {}

DmAvatar* DmBodies::find(int id) {
    const auto found = avatars_.find(id);
    return found != avatars_.end() ? &found->second : nullptr;
}

const DmAvatar* DmBodies::find(int id) const {
    const auto found = avatars_.find(id);
    return found != avatars_.end() ? &found->second : nullptr;
}

std::vector<const DmAvatar*> DmBodies::list() const {
    std::vector<const DmAvatar*> list;
    list.reserve(avatars_.size());
    for (const auto& [id, avatar] : avatars_) {
        (void)id;
        list.push_back(&avatar);
    }
    return list;
}

DmAvatar& DmBodies::ensure(int id) {
    if (DmAvatar* known = find(id)) {
        return *known;
    }
    if (id == link_.local_id()) {
        scratch_ = std::make_unique<DmAvatar>(id, "", DmClass::Human);
        return *scratch_;
    }

    const auto who = link_.players().find(id);
    const bool known = who != link_.players().end();
    DmAvatar avatar(id, known ? who->second.name : std::string(),
                    known ? who->second.cls : DmClass::Human);
    avatar.hit = hit_;
    avatar.avatar = known ? who->second.avatar
                          : DmAvatarTable::for_class(avatar.cls);
    const auto [at, inserted] = avatars_.emplace(id, std::move(avatar));
    (void)inserted;
    session_.weapons().targets().add(&at->second);
    return at->second;
}

void DmBodies::remove(int id) {
    const auto found = avatars_.find(id);
    if (found != avatars_.end()) {
        session_.weapons().targets().remove(&found->second);
        avatars_.erase(found);
    }
}

void DmBodies::clear() {
    for (auto& [id, avatar] : avatars_) {
        (void)id;
        session_.weapons().targets().remove(&avatar);
    }

    avatars_.clear();
}

void DmBodies::place_roster() {
    for (const auto& [id, player] : link_.players()) {
        if (id != link_.local_id()) {
            ensure(id).set_alive(player.alive, player.position, player.yaw);
        }
    }
}

void DmBodies::step(float seconds) {
    for (auto& [id, avatar] : avatars_) {
        (void)id;
        avatar.step(seconds);
    }
}

void DmBodies::pose(int id, const Vec3& pos, float yaw, float pitch, int flags,
                    float car_yaw) {
    DmAvatar& avatar = ensure(id);
    const auto who = link_.players().find(id);
    if (!avatar.is_alive && (flags & DmProtocol::flag_dead) == 0 &&
        who != link_.players().end() && who->second.alive) {
        // A joiner's first sight of someone already in the arena.
        avatar.spawn_at(pos, yaw);
    }
    avatar.apply_pose(pos, yaw, pitch, flags, car_yaw);
}

void DmBodies::wear(int id, DmClass cls) {
    const auto found = avatars_.find(id);
    if (found == avatars_.end()) {
        return;
    }
    found->second.cls = cls;
    const auto who = link_.players().find(id);
    found->second.avatar = who != link_.players().end()
                               ? who->second.avatar
                               : DmAvatarTable::for_class(cls);
}

Vec3 DmBodies::block(const Vec3& before, const Vec3& after) const {
    std::vector<BodyBlock::Other> others;
    for (const auto& [id, avatar] : avatars_) {
        (void)id;
        if (!avatar.is_alive || !avatar.visible()) {
            continue;
        }
        const VehicleMode mode = avatar.vehicle();
        others.push_back(BodyBlock::Other{
            avatar.position,
            mode == VehicleMode::Foot ? BodyBlock::radius
                                      : DmAvatar::vehicle_radius(mode)});
    }
    return BodyBlock::separate(before, after, others, session_.world(),
                               session_.player().body());
}

}  // namespace skynet::net
