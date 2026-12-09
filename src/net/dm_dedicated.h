#pragma once

// Port of SkyNet.Game/Net/DmDedicated.cs: a dedicated server (docs/multiplayer
// "Dedicated server"): the deathmatch's server with no player of its own, its
// arena's level run by a GameSession that has no window, no renderer and no
// sound (the collision, the doors and the destructibles, the bots), its map
// rotation, its door rules (password, bans, connections per address, idle
// drop) and its console. No clock of its own: whoever owns it calls update()
// (the command-line runner DmDedicatedRunner, or the menu's status screen in
// the game's own loop).

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/net/net_address.h"
#include "net/ban_list.h"
#include "net/dm_protocol.h"
#include "net/dm_run_options.h"
#include "net/dm_state.h"
#include "net/server_config.h"

namespace retroeng {
class NetDemoData;
}

namespace retroeng::net {
class NetEndpoint;
class UdpTransport;
}  // namespace retroeng::net

namespace skynet::formats {
class GameData;
}

namespace skynet::campaign {
class GameSession;
}

namespace skynet::net {
class NetDemoRecorder;
}  // namespace skynet::net

namespace skynet::enemies {
class EnemyModels;
}

namespace skynet::net {

class DmBots;
class DmHost;
class DmLevelServer;
class DmServer;
class ParkedVehicleColliders;

/// The server, its session and its console, as one object.
class DmDedicated {
public:
    /// Log lines kept for the status screen and `status`.
    static constexpr int log_lines = 200;

    ~DmDedicated();

    DmDedicated(const DmDedicated&) = delete;
    DmDedicated& operator=(const DmDedicated&) = delete;

    /// Starts serving `config`'s first map; null (and why) when the port is
    /// taken, the ban file is broken or the map does not load.
    static std::unique_ptr<DmDedicated> start(formats::GameData& data,
                                              const ServerConfig& config,
                                              std::string* error);

    const ServerConfig& config() const { return config_; }
    const BanList& bans() const { return bans_; }

    DmHost& host();
    const DmHost& host() const;
    DmServer& server();
    const DmServer& server() const;

    int port() const;

    /// Where the rotation stands (0-based).
    int rotation_index() const { return index_; }

    /// Rounds finished since the start.
    int rounds() const { return rounds_; }

    /// Maps changed since the start.
    int rotations() const { return rotations_; }

    /// Humans that joined since the start.
    int joins() const { return joins_; }

    /// Seconds since the start (the server's own clock, across maps).
    double uptime() const { return uptime_; }

    /// The arena's name (NETLEVEL.PRS).
    const std::string& arena() const { return arena_; }

    /// Seconds until the next map while a round's end is up; nullopt while a
    /// round runs.
    std::optional<double> intermission() const;

    /// The server asked to stop (`quit`); its owner disposes it.
    bool stopped() const { return stopped_; }

    /// The latest log lines, oldest first.
    const std::vector<std::string>& lines() const { return log_; }

    /// Every log line as it is written (the runner prints them).
    std::function<void(const std::string&)> logged;

    /// One frame of `dt` seconds: the wire, the rules, the level, the bots,
    /// the round's end and the rotation.
    void update(double dt);

    /// The next map of the rotation now (a one-map rotation starts a new
    /// round on it).
    void next();

    /// Switches to `map` now (out of the rotation's order: the rotation goes
    /// on from the entry with that map, else from where it was).
    bool change_map(int map, std::string* error);

    /// The console's commands, in the order `help` lists them.
    static const std::vector<std::string>& commands();

    /// Runs one console line (stdin, the status screen); what it says back.
    std::string execute(const std::string& line);

    /// One line of where the server stands.
    std::string status() const;

    /// The roster: id, name, score, address, idle time.
    std::string players() const;

    /// Everyone told `reason`, the connections closed; stopped().
    void stop(const std::string& reason);

    /// Twice is once (SERVER STATUS's QUIT and its owner may both close it).
    void dispose();

private:
    DmDedicated(formats::GameData& data, ServerConfig config, BanList bans,
                std::unique_ptr<retroeng::net::UdpTransport> transport);

    /// Loads rotation entry `index` (or `map_override` with that entry's
    /// rules) and moves every client there.
    bool load(int index, std::string* error,
              std::optional<int> map_override = std::nullopt);
    /// The round's demo starts (the last one is written): a keyframe of the
    /// round as a client playing as nobody would be told it.
    void begin_demo();
    /// The round's demo written (at the next round, a map change or the stop).
    void end_demo();
    std::vector<std::uint8_t> keyframe();
    void on_match_over(const std::string& reason);
    void on_joined(int id);
    std::string name_of(int id);
    /// The door check before a connection is accepted: a banned address, or
    /// one with too many connections already, is turned away with the reason.
    std::optional<std::string> screen(const retroeng::net::IpEndpoint& from);
    int connections_from(const IpAddress& address);
    void kick_address(const IpAddress& address, const std::string& reason);
    void write(const std::string& line);

    formats::GameData& data_;
    ServerConfig config_;
    BanList bans_;

    /// The endpoint owns the transport; the host and the client dispose it.
    /// The raw pointer is set before the move into the endpoint.
    retroeng::net::UdpTransport* transport_ = nullptr;
    std::unique_ptr<retroeng::net::NetEndpoint> endpoint_;

    std::unique_ptr<campaign::GameSession> session_;
    std::unique_ptr<enemies::EnemyModels> models_;
    std::unique_ptr<ParkedVehicleColliders> parked_;

    std::unique_ptr<DmServer> server_;
    std::unique_ptr<DmLevelServer> level_server_;
    std::unique_ptr<DmHost> host_;
    std::unique_ptr<DmBots> bots_;

    std::vector<std::string> log_;
    double tick_accum_ = 0.0;
    std::optional<double> intermission_until_;
    int index_ = 0;
    bool disposed_ = false;

    /// The round being recorded (ServerConfig::record_demos). The data outlives
    /// the recorder that points into it.
    std::unique_ptr<retroeng::NetDemoData> demo_data_;
    std::unique_ptr<net::NetDemoRecorder> demo_;
    std::optional<std::string> round_over_;

    int rounds_ = 0;
    int rotations_ = 0;
    int joins_ = 0;
    double uptime_ = 0.0;
    std::string arena_;
    bool stopped_ = false;
};

}  // namespace skynet::net
