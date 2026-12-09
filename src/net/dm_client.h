#pragma once

// Port of SkyNet.Game/Net/DmClient.cs: a client's side of the wire
// (net_game.gd's client half). It says hello once connected, keeps a copy of
// the roster, the items and the clock from what the server sends, and raises it
// as events. It simulates nothing but its own player: its pose, shots and the
// hits it scores go to the server, which answers with health, deaths and
// respawns.
//
// The endpoint is the caller's (the C# client owned it); dispose() still
// destroys its transport, as the C# Dispose does.

#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "retroeng/core/math.h"
#include "retroeng/net/net_endpoint.h"
#include "retroeng/net/net_reader.h"
#include "retroeng/net/net_writer.h"
#include "world/behaviour/level_behaviour.h"
#include "net/dm_level.h"
#include "net/dm_protocol.h"
#include "net/dm_state.h"

namespace skynet::net {

using retroeng::Vec3;

class DmClient {
public:
    /// `password`: the server's password, if it has one (proved on its nonce,
    /// never sent). `avatar`: 1..13; 0 = the class's default.
    DmClient(retroeng::net::NetEndpoint& endpoint, std::string_view name,
             DmClass cls, std::optional<std::string> password = std::nullopt,
             int avatar = 0);

    DmClient(const DmClient&) = delete;
    DmClient& operator=(const DmClient&) = delete;

    const std::string& name() const { return name_; }

    /// The endpoint (a network demo's recorder taps what it receives).
    retroeng::net::NetEndpoint& endpoint() { return endpoint_; }

    DmClass cls() const { return cls_; }

    /// The avatar asked for (1..13, one of cls()).
    int avatar() const { return avatar_; }

    /// True from the welcome until the connection ends.
    bool active() const { return active_; }

    /// This client's player id (from the welcome; 0 before).
    int local_id() const { return local_id_; }

    const std::optional<DmSettings>& settings() const { return settings_; }

    const std::map<int, DmPlayer>& players() const { return players_; }
    const std::map<int, DmPickup>& pickups() const { return pickups_; }

    /// The arena's vehicles as the server last told them.
    const std::map<int, DmVehicle>& vehicles() const { return vehicles_; }

    double time_left() const { return time_left_; }
    bool match_running() const { return match_running_; }

    std::function<void()> welcomed;
    std::function<void(const std::string&)> disconnected;
    std::function<void(int)> player_joined;
    std::function<void(int)> player_left;
    /// (player, feet, view yaw, pitch, flags, car yaw).
    std::function<void(int, const Vec3&, float, float, int, float)>
        pose_received;
    std::function<void(const DmVehicle&, DmVehicleEvent)> vehicle_changed;
    std::function<void(int, int, const Vec3&, const Vec3&)> fired;
    std::function<void(float, float, int)> local_health_changed;
    std::function<void(int, int, int)> died;
    std::function<void(int, const DmSpawn&)> respawned;
    std::function<void(int, int)> pickup_taken;
    std::function<void(int)> pickup_spawned;
    std::function<void(int, const std::string&)> chat_received;
    std::function<void(int)> time_changed;
    std::function<void(const std::string&)> match_over;
    std::function<void()> restarted;
    std::function<void(int, DmClass)> class_changed;
    /// The server's level state: the overlay after the welcome, then the
    /// deltas.
    std::function<void(const LevelUpdate&)> level_state;

    /// One frame: the network, and the round's clock between the server's
    /// ticks.
    void update(double dt);

    /// The arena is loaded here: asks the server for the first spawn.
    void report_level_ready();

    /// The own pose, sent on at DmProtocol::pose_hz.
    void send_pose(const Vec3& pos, float yaw, float pitch, int flags,
                   double dt, float car_yaw = std::numeric_limits<float>::quiet_NaN());

    /// The use key on parked vehicle `key`: the server gives the seat or not.
    void request_vehicle(int key);

    /// Climbs out: the vehicle stays at `pos`, heading `yaw`.
    void leave_vehicle(const Vec3& pos, float yaw);

    void send_fire(int weapon, const Vec3& from, const Vec3& dir);

    /// This client hit `victim` (or itself: drowning, radiation).
    void send_hit(int victim, float damage, int weapon);

    void request_pickup(int key);

    void send_chat(std::string_view text);

    /// A class (and avatar: 0 keeps the current one if it is of the class) for
    /// the next life.
    void set_class(DmClass cls, int avatar = 0);

    /// The use key or a shot on a level record, for the server's level to run.
    void send_level_intent(const behaviour::LevelIntent& i);

    /// Leaves the game (the server sees the peer go).
    void leave();

    void dispose();

private:
    void send(retroeng::net::NetWriter& w, retroeng::net::Channel ch);
    void on_welcome(retroeng::net::NetReader& r);
    void on_pose(retroeng::net::NetReader& r);
    void on_disconnected(retroeng::net::DisconnectCause cause,
                         const std::string& reason);

    retroeng::net::NetEndpoint& endpoint_;
    retroeng::net::NetWriter w_;
    std::map<int, DmPlayer> players_;
    std::map<int, DmPickup> pickups_;
    std::map<int, DmVehicle> vehicles_;
    std::string name_;
    DmClass cls_ = DmClass::Human;
    int avatar_ = 1;
    bool active_ = false;
    int local_id_ = 0;
    std::optional<DmSettings> settings_;
    double time_left_ = 0.0;
    bool match_running_ = true;
    double pose_accum_ = 0.0;
};

}  // namespace skynet::net
