#pragma once

// Port of SkyNet.Game/Net/DmHost.cs: the server's side of the wire (the Godot
// port's _srv_* and _s_* halves). It admits clients after a hello, checks
// everything they send through DmServer's gates, relays poses and shots, and
// sends the rule events out. The host also plays, as player 1: its own pose,
// shots and hits go straight into the server here, and what happens to it is
// raised as events (the same ones a DmClient raises on a client). A dedicated
// server (no local name) has no player of its own: only the clients and the
// bots play. Client peer N plays as player N + 1.
//
// The endpoint and the server are the caller's (the C# host owned them).

#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/net/lan_discovery.h"
#include "retroeng/net/master/master_announcer.h"
#include "retroeng/net/master/master_protocol.h"
#include "retroeng/net/net_endpoint.h"
#include "retroeng/net/net_reader.h"
#include "retroeng/net/net_writer.h"
#include "retroeng/net/transport.h"
#include "retroeng/net/udp_transport.h"
#include "net/dm_level.h"
#include "net/dm_protocol.h"
#include "net/dm_run_options.h"
#include "net/dm_server.h"
#include "net/dm_state.h"

namespace skynet::net {

class DmBots;

class DmHost {
public:
    /// `local_name` is the host's own player's name; empty: a dedicated
    /// server, no local player. `local_avatar` is the host's own avatar (1..13; 0 = its class's
    /// default).
    DmHost(retroeng::net::NetEndpoint& endpoint, DmServer& server,
           std::optional<std::string> local_name, DmClass local_class,
           int local_avatar = 0);

    DmHost(const DmHost&) = delete;
    DmHost& operator=(const DmHost&) = delete;

    DmServer& server() { return *server_; }
    const DmServer& server() const { return *server_; }

    /// No player of its own (a dedicated server): only clients and bots play.
    bool dedicated() const { return dedicated_; }

    /// The host's own player (DmServer::host_id); 0 on a dedicated server.
    int local_id() const { return dedicated_ ? 0 : DmServer::host_id; }

    /// The door rules of an internet server (password, idle drop); the defaults
    /// let anyone in.
    DmHostPolicy policy;

    int port() const { return endpoint_.transport().local_port(); }

    /// A network demo's tap: every message a client playing as local_id() would
    /// receive from this server (on a dedicated server, one playing as nobody),
    /// as it goes out. The welcome is not among them: the recorder's keyframes
    /// stand in for it.
    std::function<void(const std::vector<std::uint8_t>&)> tap;

    /// A map rotation carried the game to another arena (a recorder's cue for a
    /// keyframe).
    std::function<void()> arena_changed;

    // ---- what happens to the host's own player and what it sees of the
    // others ----

    /// (player, feet, view yaw, pitch, flags, car yaw).
    std::function<void(int, const Vec3&, float, float, int, float)>
        pose_received;
    /// A vehicle's new state (the same the clients get as
    /// DmMsg::vehicle_state).
    std::function<void(const DmVehicle&, DmVehicleEvent)> vehicle_changed;
    std::function<void(int, int, const Vec3&, const Vec3&)> fired;
    /// (health, armour, attacker).
    std::function<void(float, float, int)> local_health_changed;
    std::function<void(const DmSpawn&)> local_respawned;
    std::function<void(int, const std::string&)> chat_received;
    std::function<void(const std::string&)> log;
    /// A client passed the hello (and the password) and was welcomed: its
    /// player id.
    std::function<void(int)> joined;

    /// Answers LAN probes on `port`; false (and no listing) when taken.
    bool start_discovery(int discovery_port = DmProtocol::discovery_port,
                         const retroeng::net::IpAddress* bind = nullptr);
    int discovery_port() const;

    /// The master server's side of a public server (null when not public).
    retroeng::net::master::MasterAnnouncer* master() { return announcer_.get(); }

    /// Announces this server to the master server at `master` ("host:port"):
    /// heartbeats from the game socket, the master's challenge echoed, pings
    /// answered, NAT introductions taken part in. False (not listed) on a
    /// transport without UDP or an address that cannot be read.
    bool start_master(std::string_view master, std::string_view game_id,
                      const retroeng::net::IpAddress* bind = nullptr);

    /// One frame: the network, then the rules' clock, then the stale peers.
    void update(double dt);

    /// Where human player `id` connects from (nullopt: the host's own, a bot,
    /// loopback).
    std::optional<retroeng::net::IpEndpoint> address_of(int id) const;

    /// Seconds since human player `id` last did something (0 when unknown).
    double idle_of(int id) const;

    /// Peers connected but not yet playing (no hello, or no password answer
    /// yet).
    int pending() const {
        return static_cast<int>(hello_deadline_.size());
    }

    /// Closes player `id`'s connection with `reason`; false for the host's own
    /// player, a bot or nobody.
    bool kick_player(int id, const std::string& reason);

    /// A map rotation: `next` (a server on the next arena, its arena set) takes
    /// over. Every connected client is carried over under the same id, name and
    /// class and welcomed again, which loads the new arena on its machine as a
    /// join does; its scores start afresh. The bots are the caller's to start on
    /// the new server (DmBots::start).
    void change_arena(DmServer& next, DmLevelServer* level);

    /// The host's own pose, sent on at DmProtocol::pose_hz.
    void send_pose(const Vec3& pos, float yaw, float pitch, int flags, double dt,
                   float car_yaw = std::numeric_limits<float>::quiet_NaN());

    /// The host's use key on vehicle `key` (the server's rules, as a client's).
    bool request_vehicle(int key);

    /// The host climbs out at `pos`, the vehicle heading `yaw`.
    bool leave_vehicle(const Vec3& pos, float yaw);

    /// A bot's pose (no throttle: the bot brain sends at its own rate);
    /// `car_yaw`: its vehicle's heading, NaN on foot.
    void bot_pose(int id, const Vec3& pos, float yaw, float pitch, int flags,
                  float car_yaw =
                      std::numeric_limits<float>::quiet_NaN());

    void send_fire(int weapon, const Vec3& from, const Vec3& dir);

    /// A bot's shot, drawn by everyone else as a human's is.
    void bot_fire(int id, int weapon, const Vec3& from, const Vec3& dir);

    /// The server's level (step 8): its changes go out every update(), a joiner
    /// gets its overlay after the welcome, the clients' intents run through it.
    /// Null: no level (the headless runner).
    DmLevelServer* level = nullptr;

    /// The server's bots (step 7), stepped by update(); null without bots.
    DmBots* bots = nullptr;

    /// The host's player (or a bot) hit `victim`.
    void hit(int victim, float damage, int weapon,
             int attacker = DmServer::host_id) {
        server_->hit(victim, damage, attacker, weapon);
    }

    void request_pickup(int key, int by = DmServer::host_id) {
        server_->pickup(key, by);
    }

    void send_chat(std::string_view text);

    /// The host has the arena up: its spawn and every bot's.
    void report_level_ready();

    void kick(int peer, const std::string& reason);

    /// Everyone told, then the connections closed.
    void shutdown();

    void dispose();

    /// A line from the server itself (a dedicated server's say): player 0,
    /// shown as SERVER.
    void server_chat(std::string_view text);

    /// A server line to one client only (the message of the day).
    void server_chat_to(int id, std::string_view text);

    static int player_of(int peer) { return peer + 1; }
    static int peer_of(int player) { return player - 1; }

private:
    void wire(DmServer& server);

    // ---- client messages ----
    void on_connected(int peer);
    void on_disconnected(int peer, retroeng::net::DisconnectCause cause,
                         const std::string& reason);
    void on_hello(int peer, retroeng::net::NetReader& r);
    void on_auth(int peer, retroeng::net::NetReader& r);
    /// The hello (and password) passed: the joiner gets its player and the
    /// welcome.
    void admit(int peer, DmClass cls, const std::string& name, int avatar);
    /// The welcome: the joiner's id, the game, the roster, the items, the
    /// clock, the vehicles; then where everyone stands and the map's state.
    void welcome(int peer, int id);
    void on_pose(int peer, retroeng::net::NetReader& r);
    void on_fire(int peer, retroeng::net::NetReader& r);
    void on_hit(int peer, retroeng::net::NetReader& r);
    void on_chat(int peer, retroeng::net::NetReader& r);
    void on_level_intent(int peer, retroeng::net::NetReader& r);
    /// The level's walk-in sweep for the other bodies, then what changed, to
    /// everybody.
    void send_level();

    std::optional<int> admitted(int peer, bool active = false);

    // ---- out ----
    void pose(int id, const Vec3& pos, float yaw, float pitch, int flags,
              float car_yaw = std::numeric_limits<float>::quiet_NaN());
    void fire(int id, int weapon, const Vec3& from, const Vec3& dir);
    void chat(int from, const std::string& text);
    void send_player_add(const DmPlayer& p);
    void on_health_changed(int id, int attacker);
    void on_died(int victim, int killer, int weapon);
    void all(retroeng::net::NetWriter& w, retroeng::net::Channel ch,
             int except = 0);

    retroeng::net::master::ServerInfo master_info();

    struct Challenged {
        std::array<std::uint8_t, DmProtocol::nonce_length> nonce{};
        DmClass cls = DmClass::Human;
        std::string name;
        int avatar = 0;
    };

    struct LastPose {
        Vec3 pos;
        float yaw = 0.0f;
    };

    retroeng::net::NetEndpoint& endpoint_;
    DmServer* server_ = nullptr;
    retroeng::net::NetWriter w_;
    std::map<int, double> hello_deadline_;
    /// Peers that said hello to a passworded server: the nonce they must
    /// answer, what they said.
    std::map<int, Challenged> challenged_;
    /// When each human client last did something (moved, turned, fired,
    /// spoke, used).
    std::map<int, double> active_;
    std::map<int, LastPose> last_pose_;
    std::unique_ptr<retroeng::net::DiscoveryResponder> discovery_;
    std::unique_ptr<retroeng::net::master::MasterAnnouncer> announcer_;
    std::unique_ptr<retroeng::net::master::InfoResponder> responder_;
    std::string game_id_ = "skynet";
    /// The host's own clock (seconds since it started, across arenas).
    double clock_ = 0.0;
    double pose_accum_ = 0.0;
    bool muted_ = false;
    bool dedicated_ = false;
};

}  // namespace skynet::net
