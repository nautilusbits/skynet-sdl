#pragma once

// What the wire tells a deathmatch: the server's events on the host, its
// messages on a client.

#include <cstddef>
#include <cstdint>
#include <string>

#include "net/dm_level.h"
#include "net/dm_protocol.h"
#include "net/dm_state.h"
#include "retroeng/core/math.h"

namespace skynet::net {

class DmEvents {
public:
    virtual ~DmEvents() = default;

    /// A client was let in (again, on a map rotation or a demo's seek).
    virtual void on_welcome() = 0;
    virtual void on_disconnected(const std::string& reason) = 0;
    /// A message as it came or went, for a network demo.
    virtual void on_message(const std::uint8_t* data, std::size_t size) = 0;

    virtual void on_joined(int id) = 0;
    virtual void on_left(int id) = 0;
    virtual void on_pose(int id, const retroeng::Vec3& pos, float yaw,
                         float pitch, int flags, float car_yaw) = 0;
    virtual void on_fired(int id, int weapon, const retroeng::Vec3& from,
                          const retroeng::Vec3& dir) = 0;
    virtual void on_local_health(float health, float armour, int attacker) = 0;
    virtual void on_died(int victim, int killer, int weapon) = 0;
    virtual void on_respawned(int id, const DmSpawn& spawn) = 0;
    virtual void on_class_changed(int id, DmClass cls) = 0;
    virtual void on_chat(int from, const std::string& text) = 0;

    virtual void on_pickup_taken(int key, int by) = 0;
    /// An item came (back).
    virtual void on_items_changed() = 0;
    virtual void on_vehicle(const DmVehicle& vehicle, DmVehicleEvent why) = 0;
    virtual void on_level_state(const LevelUpdate& update) = 0;

    virtual void on_match_over(const std::string& reason) = 0;
    virtual void on_restarted() = 0;
};

}  // namespace skynet::net
