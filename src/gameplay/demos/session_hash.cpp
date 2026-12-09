// Port of SkyNet.Game/Demos/SessionHash.cs.

#include "gameplay/demos/session_hash.h"

#include <optional>
#include <utility>
#include <vector>

#include "retroeng/core/sim_random.h"
#include "retroeng/core/state_hash.h"
#include "world/behaviour/level_behaviour.h"
#include "world/behaviour/mission_progress.h"
#include "world/dropped_sprite.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/save_game.h"
#include "world/missions/torpedo_ride.h"
#include "gameplay/enemies/ais_brain.h"
#include "gameplay/enemies/enemy.h"
#include "gameplay/enemies/enemy_part.h"
#include "gameplay/enemies/robots.h"
#include "gameplay/enemies/wreckage.h"
#include "gameplay/player/player_controller.h"
#include "world/water/water_breath.h"
#include "world/water/water_level.h"
#include "gameplay/weapons/inventory.h"
#include "gameplay/weapons/projectile.h"
#include "gameplay/weapons/weapon_system.h"

namespace skynet::demos {

namespace {

using campaign::GameSession;

// StateHash's C# Add(float?) for the water surface: absent differs from 0.
void add_optional_float(retroeng::StateHash& hash,
                        const std::optional<float>& value) {
    hash.add(value.has_value());
    hash.add(value.value_or(0.0f));
}

void add_player(retroeng::StateHash& h, GameSession& s) {
    const player::PlayerController& p = s.player();
    h.add(p.position);
    h.add(p.velocity);
    h.add(p.yaw);
    h.add(p.pitch);
    h.add(p.eye);
    h.add(p.on_floor());
    h.add(p.noclip);
    h.add(p.floor_owner());
    h.add(s.soldier().health);
    h.add(s.soldier().armour);
    h.add(s.soldier().god);
    if (campaign::VehicleSaver* ride = s.ride()) {
        if (const std::optional<campaign::SavedVehicle> saved = ride->save()) {
            h.add(static_cast<int>(saved->mode));
            h.add(saved->hull);
            h.add(saved->speed);
            h.add(saved->car_yaw);
            h.add(saved->aim_yaw);
            h.add(saved->aim_pitch);
            h.add(saved->energy);
        }
    }
}

void add_weapons(retroeng::StateHash& h, GameSession& s) {
    weapons::WeaponSystem& weapons = s.weapons();
    const weapons::Inventory& inv = weapons.inventory();
    const weapons::InventoryState kit = inv.save();
    for (bool owned : kit.owned) {
        h.add(owned);
    }
    for (int pool : kit.pools) {
        h.add(pool);
    }
    h.add(kit.primary);
    h.add(kit.thrown);
    h.add(inv.fire_cooldown());
    h.add(inv.throw_cooldown());
    for (const weapons::Projectile& shot : weapons.projectiles()) {
        h.add(shot.weapon().index);
        h.add(shot.position);
        h.add(shot.velocity);
        h.add(shot.age);
        h.add(shot.done);
        h.add(shot.bounces);
        h.add(shot.followed);
    }
}

void add_robots(retroeng::StateHash& h, GameSession& s) {
    enemies::Robots* robots = s.robots();
    if (robots == nullptr) {
        return;
    }

    for (const std::unique_ptr<enemies::Enemy>& r : robots->all()) {
        h.add(r->position());
        h.add(r->yaw());
        h.add(r->hp());
        h.add(r->dead());
        h.add(r->hidden());
        h.add(r->sees());
        h.add(r->sense_count());
        h.add(r->perceived());
        h.add(r->alerted());
        if (robots->ai() == enemies::RobotAi::Improved) {
            // CLASSIC never draws it: its hashes stay DOS's.
            h.add(r->improved_rng_state());
            h.add(static_cast<int>(r->alertness()));
        }
        h.add(r->shots_fired());
        h.add(r->dormant_distance());
        h.add(r->root().yaw);
        h.add(r->root().pitch);
        if (const enemies::AisBrain* b = r->brain()) {
            h.add(b->pc());
            h.add(b->wait_left());
            h.add(b->frame());
        }
    }

    h.add(robots->pending_blasts());
    h.add(robots->wreckage().count());
    for (const enemies::WreckPart& part : robots->wreckage().parts()) {
        h.add(part.live);
        h.add(part.position);
    }
}

void add_level(retroeng::StateHash& h, GameSession& s) {
    if (const behaviour::LevelBehaviour* level = s.behaviour()) {
        level->hash_into(h);
    }

    const water::WaterLevel* water = s.water();
    add_optional_float(h, water != nullptr
                              ? std::optional<float>(water->surface())
                              : std::nullopt);
    h.add(s.breath().under());
}

void add_session(retroeng::StateHash& h, GameSession& s) {
    h.add(s.mission() ? s.mission()->number : 0);
    h.add(s.map_number());
    h.add(static_cast<int>(s.phase()));
    h.add(s.clock());
    h.add(s.progress().left());
    h.add(s.progress().complete());
    h.add(s.progress().failed());
    for (const std::pair<int, retroeng::Vec3>& pickup : s.pickups_left()) {
        h.add(pickup.first);
        h.add(pickup.second);
    }
    for (const DroppedSprite& drop : s.drops()) {
        h.add(drop.id);
        h.add(drop.sprite);
    }

    const missions::TorpedoRide* torpedo = s.torpedo();
    h.add(torpedo != nullptr && torpedo->riding());
}

}  // namespace

const std::array<std::string, SessionHash::component_count>&
SessionHash::components() {
    static const std::array<std::string, component_count> names = {
        "player", "weapons", "robots", "level", "random", "session"};
    return names;
}

const std::array<std::string, SessionHash::probe_count>&
SessionHash::probe_names() {
    static const std::array<std::string, probe_count> names = {
        "x", "y", "z", "yaw", "health", "armour"};
    return names;
}

void SessionHash::compute(campaign::GameSession& session,
                          std::array<std::uint32_t, component_count>& hashes,
                          std::array<float, probe_count>& probes) {
    retroeng::StateHash h;
    add_player(h, session);
    hashes[0] = h.value32();

    h = retroeng::StateHash();
    add_weapons(h, session);
    hashes[1] = h.value32();

    h = retroeng::StateHash();
    add_robots(h, session);
    hashes[2] = h.value32();

    h = retroeng::StateHash();
    add_level(h, session);
    hashes[3] = h.value32();

    h = retroeng::StateHash();
    h.add(session.random().state());
    hashes[4] = h.value32();

    h = retroeng::StateHash();
    add_session(h, session);
    hashes[5] = h.value32();

    const player::PlayerController& p = session.player();
    probes[0] = p.position.x;
    probes[1] = p.position.y;
    probes[2] = p.position.z;
    probes[3] = p.yaw;
    probes[4] = session.soldier().health;
    probes[5] = session.soldier().armour;
}

std::uint64_t SessionHash::fingerprint(campaign::GameSession& session) {
    std::array<std::uint32_t, component_count> hashes{};
    std::array<float, probe_count> probes{};
    compute(session, hashes, probes);
    retroeng::StateHash h;
    for (std::uint32_t word : hashes) {
        h.add(word);
    }
    return h.value();
}

}  // namespace skynet::demos
